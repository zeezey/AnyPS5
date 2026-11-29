#include "prx/libSceAgcDriver/Graphics/include/Draw.hpp"
#include "Recompiler.hpp"
#include "Optimization/ResourceProgram.hpp"
#include "VulkanTestDevice.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace {

using AgcDriver::Graphics::Require;

alignas(256) std::array<std::uint32_t, 64> texels{};
alignas(256) std::array<std::uint32_t, 128> output{};

constexpr std::uint32_t One = 0x3f800000u;
constexpr std::uint32_t Clamping = 0x92u;
constexpr std::uint32_t MirrorOnce = 0xdbu;
constexpr std::uint32_t Unorm8888 = 56u;
constexpr std::uint32_t Float32 = 22u;
constexpr std::uint32_t Uint32 = 20u;
constexpr std::uint32_t Packed111110 = 34u;

enum class Variant { Plain, Nan, Mixed };
enum class Api { Prepared, Recompile };

const char* VariantName(Variant variant) {
    return variant == Variant::Plain ? "sample" : variant == Variant::Nan ? "sample + NaN test" : "sample + storage load";
}

struct Pattern {
    const char* name;
    std::uint32_t format;
    std::uint32_t selectors;
    std::uint32_t sampler;
    bool bound;
    const char* group;
};

// Each group holds bindings of one slot that differ only in their T# component selectors (same format, same sampler),
// so a module that reads the selectors and their constant overrides at run time serves all of them.
const std::array patterns{
    Pattern{"unorm identity", Unorm8888, 0xfacu, Clamping, true, "unorm"},
    Pattern{"unorm alpha one", Unorm8888, 0x3acu, Clamping, true, "unorm"},
    Pattern{"unorm alpha one, mirror-once sampler", Unorm8888, 0x3acu, MirrorOnce, true, "unorm mirror-once"},
    Pattern{"unorm blue zero, alpha one", Unorm8888, 0x22cu, Clamping, true, "unorm"},
    Pattern{"unorm green and blue zero, alpha one", Unorm8888, 0x204u, Clamping, true, "unorm"},
    Pattern{"unorm alpha zero", Unorm8888, 0x1acu, Clamping, true, "unorm"},
    Pattern{"unorm red and blue swapped", Unorm8888, 0xf2eu, Clamping, true, "unorm"},
    Pattern{"unorm reversed", Unorm8888, 0x977u, Clamping, true, "unorm"},
    Pattern{"unorm identity, mirror-once sampler", Unorm8888, 0xfacu, MirrorOnce, true, "unorm mirror-once"},
    Pattern{"unorm all zero", Unorm8888, 0x000u, Clamping, true, "unorm all constant"},
    Pattern{"unorm all one", Unorm8888, 0x249u, Clamping, true, "unorm all constant"},
    Pattern{"unorm zero one one zero", Unorm8888, 0x048u, Clamping, true, "unorm all constant"},
    Pattern{"float identity", Float32, 0xfacu, Clamping, true, "float"},
    Pattern{"float alpha one", Float32, 0x3acu, Clamping, true, "float"},
    Pattern{"float red into alpha", Float32, 0x9acu, Clamping, true, "float"},
    Pattern{"float red one", Float32, 0xfa9u, Clamping, true, "float"},
    Pattern{"uint identity", Uint32, 0xfacu, Clamping, true, "uint"},
    Pattern{"uint alpha one", Uint32, 0x3acu, Clamping, true, "uint"},
    Pattern{"uint red zero", Uint32, 0xfa8u, Clamping, true, "uint"},
    Pattern{"packed red", Packed111110, 0xfacu, Clamping, true, "packed"},
    Pattern{"packed green into red", Packed111110, 0xfadu, Clamping, true, "packed"},
    Pattern{"packed blue into red", Packed111110, 0xfaeu, Clamping, true, "packed"},
    Pattern{"null", 0u, 0u, Clamping, false, "null"},
    Pattern{"unorm identity again", Unorm8888, 0xfacu, Clamping, true, "unorm"},
    Pattern{"unorm alpha one again", Unorm8888, 0x3acu, Clamping, true, "unorm"},
    Pattern{"float alpha one again", Float32, 0x3acu, Clamping, true, "float"},
};

struct Config {
    const char* name;
    std::uint32_t waveSize;
    bool split;
    std::uint32_t pushBytes;
    Api api;
};

const std::array configs{
    Config{"wave32, push data", 32u, false, 128u, Api::Prepared},
    Config{"wave32, storage data", 32u, false, 0u, Api::Prepared},
    Config{"wave32, push data, Recompile", 32u, false, 128u, Api::Recompile},
    Config{"wave64, push data", 64u, false, 128u, Api::Prepared},
    Config{"wave64, storage data", 64u, false, 0u, Api::Prepared},
    Config{"wave64 split into wave32 halves, push data", 64u, true, 128u, Api::Prepared},
    Config{"wave64 split into wave32 halves, storage data", 64u, true, 0u, Api::Prepared},
};

bool IsNan(std::uint32_t bits) {
    return (bits & 0x7f800000u) == 0x7f800000u && (bits & 0x007fffffu) != 0u;
}

std::uint32_t TexelFor(std::uint32_t format, Variant variant) {
    if (format == Float32) return variant == Variant::Nan ? 0x7fc00000u : std::bit_cast<std::uint32_t>(2.5f);
    if (format == Uint32) return variant == Variant::Nan ? 0x7fc00000u : 0x12345u;
    if (format == Packed111110) return 100u | (200u << 11u) | (300u << 22u);
    return 0x00ffff00u;
}

std::uint32_t Expected(const Pattern& pattern, std::uint32_t component, Variant variant) {
    if (!pattern.bound) return 0u;
    const auto selector = (pattern.selectors >> (component * 3u)) & 7u;
    const bool floatClass = pattern.format == Float32 || pattern.format == Unorm8888;
    const auto texel = TexelFor(pattern.format, variant);
    std::array<std::uint32_t, 4> channels{texel, 0u, 0u, floatClass ? One : 1u};
    if (pattern.format == Unorm8888) channels = {0u, One, One, 0u};
    if (pattern.format == Packed111110) channels = {100u, 200u, 300u, 1u};
    const auto value = selector == 0u ? 0u : selector == 1u ? (floatClass ? One : 1u) : channels.at(selector - 4u);
    return variant == Variant::Nan ? (IsNan(value) ? 1u : 0u) : value;
}

bool Runs(const Pattern& pattern, std::uint32_t component, Variant variant) {
    if (pattern.format == Packed111110) return component == 0u && variant == Variant::Plain;
    return true;
}

std::vector<std::uint32_t> MakeCode(Variant variant, std::uint32_t component) {
    // v_mov_b32 v30, 1.25; v_mov_b32 v31, 0.5; image_sample v10, v[30:31], s[4:11], s[12:15] dmask=1<<component
    std::vector<std::uint32_t> code{0x7e3c02ffu, 0x3fa00000u, 0x7e3e02ffu, 0x3f000000u, 0xf0800008u | (0x100u << component), 0x00610a1eu};
    // v_mov_b32 v11, 1; v_cmp_u_f32 vcc, v10, v10; v_cndmask_b32 v10, 0, v11, vcc
    if (variant == Variant::Nan) code.insert(code.end(), {0x7e160281u, 0x7c10150au, 0x02141680u});
    // v_mov_b32 v40, 8; v_mov_b32 v41, 0; image_load v11, v[40:41], s[4:11] dmask=1<<component unorm
    if (variant == Variant::Mixed) code.insert(code.end(), {0x7e500288u, 0x7e520280u, 0xf0001008u | (0x100u << component), 0x00010b28u});
    // v_lshlrev_b32 v3, 2, v0; buffer_store_dword v10, v3, s[0:3] offen
    code.insert(code.end(), {0x34060082u, 0xe0701000u, 0x80000a03u});
    // buffer_store_dword v11, v3, s[0:3] offen offset:256
    if (variant == Variant::Mixed) code.insert(code.end(), {0xe0701100u, 0x80000b03u});
    code.push_back(0xbf810000u);
    return code;
}

struct GroupStats {
    std::set<ShaderRecompiler::PipelineIdentity> identities;
    std::uint32_t dispatches = 0;
    std::uint64_t natives = 0;
    std::uint32_t worstComponentIdentities = 0;
};

struct Totals {
    std::uint64_t dispatches = 0;
    std::uint64_t valueChecks = 0;
    std::uint64_t reprepared = 0;
    std::uint64_t groupsChecked = 0;
    std::uint64_t clampMirrorShared = 0;
    std::uint64_t clampMirrorPairs = 0;
    std::vector<std::string> dataFailures;
    std::vector<std::string> shareFailures;
    std::vector<std::string> errors;
};

void RunComponent(AgcDriver::VulkanDevice& device, Variant variant, const Config& config, std::uint32_t component, const std::vector<std::uint32_t>& code, std::map<std::string, GroupStats>& groups, Totals& totals) {
    const auto where = std::string(VariantName(variant)) + ", " + config.name + ", component " + std::to_string(component);
    std::shared_ptr<const ShaderRecompiler::SourceHandle> source;
    std::map<std::string, std::set<ShaderRecompiler::PipelineIdentity>> componentGroups;
    std::optional<ShaderRecompiler::PipelineIdentity> clamped;
    std::optional<ShaderRecompiler::PipelineIdentity> mirrored;
    const auto target = config.split ? device.ComputeTarget(32u) : device.Target();
    for (const auto& pattern : patterns) {
        if (!Runs(pattern, component, variant)) continue;
        texels.fill(TexelFor(pattern.format, variant));
        output.fill(0xdeadbeefu);
        const auto bufferAddress = reinterpret_cast<std::uintptr_t>(output.data());
        const auto imageAddress = reinterpret_cast<std::uintptr_t>(texels.data());
        std::array<std::uint32_t, 16> userData{static_cast<std::uint32_t>(bufferAddress), static_cast<std::uint32_t>(bufferAddress >> 32u), 512u, 0x31016facu, static_cast<std::uint32_t>(imageAddress >> 8u), static_cast<std::uint32_t>(imageAddress >> 40u) | (pattern.format << 20u) | (3u << 30u), 7u, 0x90000000u | pattern.selectors, 0u, 0u, 0u, 0u, pattern.sampler, 0u, 0u, 0u};
        if (!pattern.bound) std::fill(userData.begin() + 4u, userData.begin() + 12u, 0u);
        const ShaderRecompiler::ShaderComputeStageInfo compute{{config.waveSize, 1u, 1u}, 0u, {false, false, false}, false, 1u};
        ShaderRecompiler::RecompileRequest request{{ShaderRecompiler::ShaderStage::Compute, reinterpret_cast<std::uintptr_t>(code.data()), code, 0u, {}}, {config.waveSize, 0u, userData, compute, std::nullopt, std::nullopt, {}}, target, {0u, 0u, 0u, config.pushBytes}};
        const auto label = where + ", pattern \"" + pattern.name + "\"";
        ShaderRecompiler::PipelineIdentity identity{};
        const auto before = device.ComputePipelineCounts().created;
        if (config.api == Api::Prepared) {
            if (!source) source = ShaderRecompiler::PrepareShader(request);
            auto invocation = ShaderRecompiler::PreparedShaderInvocation::TryCreate(request, source);
            if (!invocation.has_value()) {
                ++totals.reprepared;
                source = ShaderRecompiler::PrepareShader(request);
                invocation = ShaderRecompiler::PreparedShaderInvocation::TryCreate(request, source);
            }
            Require(invocation.has_value(), label + ": the request does not match its own prepared artifact");
            ShaderRecompiler::SrtRuntime runtime;
            runtime.userData = userData;
            runtime.shaderBase = request.shader.codeAddress;
            const auto captured = invocation->Capture(runtime);
            const auto shader = invocation->Materialize(*captured);
            identity = AgcDriver::Graphics::DescribedPipelineIdentity(*shader);
            device.Dispatch(*shader, 1u, 1u, 1u);
        } else {
            const auto shader = ShaderRecompiler::Recompile(request);
            identity = AgcDriver::Graphics::DescribedPipelineIdentity(shader);
            device.Dispatch(shader, 1u, 1u, 1u);
        }
        device.WaitIdle();
        const auto natives = device.ComputePipelineCounts().created - before;
        ++totals.dispatches;
        const auto expected = Expected(pattern, component, variant);
        for (std::uint32_t lane = 0u; lane < config.waveSize; ++lane) {
            ++totals.valueChecks;
            if (output[lane] != expected) {
                totals.dataFailures.push_back(label + " lane " + std::to_string(lane) + ": sample read " + std::to_string(output[lane]) + ", expected " + std::to_string(expected));
                break;
            }
            if (variant != Variant::Mixed) continue;
            ++totals.valueChecks;
            if (output[64u + lane] != expected) {
                totals.dataFailures.push_back(label + " lane " + std::to_string(lane) + ": storage load read " + std::to_string(output[64u + lane]) + ", expected " + std::to_string(expected));
                break;
            }
        }
        auto& group = groups[pattern.group];
        group.identities.insert(identity);
        ++group.dispatches;
        group.natives += natives;
        componentGroups[pattern.group].insert(identity);
        if (pattern.format == Unorm8888 && pattern.selectors == 0x3acu) (pattern.sampler == Clamping ? clamped : mirrored) = identity;
    }
    for (const auto& [name, identities] : componentGroups) {
        auto& group = groups[name];
        group.worstComponentIdentities = std::max<std::uint32_t>(group.worstComponentIdentities, static_cast<std::uint32_t>(identities.size()));
        if (name == std::string("null")) continue;
        ++totals.groupsChecked;
        if (identities.size() != 1u) totals.shareFailures.push_back(where + ": group \"" + name + "\" (bindings that differ only in their component selectors) took " + std::to_string(identities.size()) + " compute pipelines");
    }
    if (clamped && mirrored) {
        ++totals.clampMirrorPairs;
        if (*clamped == *mirrored) ++totals.clampMirrorShared;
    }
}

void Run(AgcDriver::VulkanDevice& device, Totals& totals) {
    std::map<std::pair<Variant, std::uint32_t>, std::vector<std::uint32_t>> codes;
    for (const auto variant : {Variant::Plain, Variant::Nan, Variant::Mixed}) {
        for (std::uint32_t component = 0u; component < 4u; ++component) codes.emplace(std::pair{variant, component}, MakeCode(variant, component));
    }
    for (const auto variant : {Variant::Plain, Variant::Nan, Variant::Mixed}) {
        for (const auto& config : configs) {
            if (config.api == Api::Recompile && variant != Variant::Plain) continue;
            std::map<std::string, GroupStats> groups;
            for (std::uint32_t component = 0u; component < 4u; ++component) {
                try {
                    RunComponent(device, variant, config, component, codes.at({variant, component}), groups, totals);
                } catch (const std::exception& error) {
                    totals.errors.push_back(std::string(VariantName(variant)) + ", " + config.name + ", component " + std::to_string(component) + ": " + error.what());
                }
            }
            std::cout << VariantName(variant) << ", " << config.name << ":";
            for (const auto& [name, group] : groups) std::cout << " [" << name << ": " << group.dispatches << " dispatches, at most " << group.worstComponentIdentities << " pipeline(s) per component, " << group.identities.size() << " in all, " << group.natives << " native]";
            std::cout << '\n';
        }
    }
}

}

int main() {
    try {
        const auto device = OpenVulkanTestDevice();
        if (!device) return VulkanTestSkipped;
        Totals totals;
        Run(*device, totals);
        std::cout << "dispatches " << totals.dispatches << ", value checks " << totals.valueChecks << ", value failures " << totals.dataFailures.size() << ", errors " << totals.errors.size() << ", re-prepared " << totals.reprepared << '\n';
        std::cout << "selector-only groups checked " << totals.groupsChecked << ", groups with more than one pipeline " << totals.shareFailures.size() << '\n';
        std::cout << "unorm alpha one through a clamping and a mirror-once sampler shared a pipeline in " << totals.clampMirrorShared << " of " << totals.clampMirrorPairs << " runs (not required)\n";
        for (std::size_t i = 0; i < totals.errors.size() && i < 40u; ++i) std::cerr << "error: " << totals.errors[i] << '\n';
        for (std::size_t i = 0; i < totals.dataFailures.size() && i < 40u; ++i) std::cerr << "value: " << totals.dataFailures[i] << '\n';
        for (std::size_t i = 0; i < totals.shareFailures.size() && i < 40u; ++i) std::cerr << "sharing: " << totals.shareFailures[i] << '\n';
        Require(totals.errors.empty() && totals.dataFailures.empty(), "runtime image selectors: " + std::to_string(totals.errors.size()) + " errors, " + std::to_string(totals.dataFailures.size()) + " wrong values");
        Require(totals.shareFailures.empty(), "runtime image selectors: " + std::to_string(totals.shareFailures.size()) + " selector-only groups took more than one compute pipeline");
        std::cout << "runtime image selector tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
