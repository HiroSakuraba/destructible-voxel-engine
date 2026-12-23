#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dve::render {

inline constexpr std::string_view kLightingProfileSchema = "dve.lighting.profile/1-proposal";

enum class DirectMode {
    Disabled,
    ShadowMap,
    RayTraced
};

enum class IndirectMode {
    Disabled,
    BakedProbes,
    DynamicGI,
    ReferencePathTrace
};

enum class SkySampler {
    Disabled,
    Procedural,
    Cubemap,
    Equirectangular
};

enum class SpecularMode {
    Disabled,
    ScreenSpace,
    ReflectionProbes,
    RayTraced
};

enum class LightSelector {
    All,
    DistanceCulled,
    Clustered,
    ImportanceSampled
};

enum class Denoiser {
    None,
    Temporal,
    Spatial,
    SpatioTemporal,
    Reference
};

enum class AO {
    None,
    SSAO,
    GTAO,
    RTAO
};

enum class DestructionPolicy {
    StaticOnly,
    ConservativeFallback,
    IncrementalUpdate,
    FullDynamic
};

enum class TargetBackend {
    Vulkan,
    CpuReference,
    VrPcStereo
};

enum class InvalidOptionPolicy {
    Reject,
    WarnAndFallback
};

enum class DiagnosticSeverity {
    Info,
    Warning,
    Error
};

struct LightingOptions {
    std::string schema{kLightingProfileSchema};
    TargetBackend targetBackend = TargetBackend::Vulkan;
    DirectMode directMode = DirectMode::ShadowMap;
    IndirectMode indirectMode = IndirectMode::DynamicGI;
    SkySampler skySampler = SkySampler::Procedural;
    SpecularMode specularMode = SpecularMode::ReflectionProbes;
    LightSelector lightSelector = LightSelector::Clustered;
    Denoiser denoiser = Denoiser::SpatioTemporal;
    AO ao = AO::GTAO;
    DestructionPolicy destructionPolicy = DestructionPolicy::ConservativeFallback;
    std::uint32_t bounceCount = 2;
    std::uint32_t reflectionProbeCount = 4;
    bool denoiserBounceOnly = true;
    bool temporalHistory = true;
    InvalidOptionPolicy invalidOptionPolicy = InvalidOptionPolicy::WarnAndFallback;

    bool operator==(const LightingOptions&) const = default;
};

struct DeviceCapabilities {
    TargetBackend backend = TargetBackend::Vulkan;
    bool supportsRayTracedDirect = false;
    bool supportsDynamicGI = true;
    bool supportsReferencePathTrace = false;
    bool supportsRayTracedSpecular = false;
    bool supportsRTAO = false;
    bool supportsFullFrameDenoiser = false;
    bool hasValidatedDestructionGraph = false;
    bool isStereoVr = false;
    bool hasValidatedStereoTemporalHistory = false;
    std::uint32_t maxBounces = 2;
    std::uint32_t maxReflectionProbes = 4;

    static DeviceCapabilities vulkanGtx1080Current();
    static DeviceCapabilities vulkanIntelArcB570Xpu();
    static DeviceCapabilities cpuReferenceCurrent();
    static DeviceCapabilities vrPcStereoCurrent();
};

struct LightingDiagnostic {
    DiagnosticSeverity severity = DiagnosticSeverity::Info;
    std::string code;
    std::string field;
    std::string message;
};

struct OwnershipContract {
    std::string owner = "dve::render";
    bool sceneOwnsProbes = true;
    bool rendererOwnsHistory = true;
    bool destructionGraphValidated = false;
};

struct ResolvedLightingOptions {
    LightingOptions options{};
    OwnershipContract ownership{};
    std::vector<LightingDiagnostic> diagnostics{};
    bool valid = true;
};

ResolvedLightingOptions resolveLightingOptions(
    const LightingOptions& requested,
    const DeviceCapabilities& capabilities);

LightingOptions makeLightingPreset(std::string_view presetName);

std::string toJson(const LightingOptions& options);

std::optional<LightingOptions> fromJson(
    std::string_view json,
    std::string* errorOut = nullptr);

std::string_view toString(DirectMode value);
std::string_view toString(IndirectMode value);
std::string_view toString(SkySampler value);
std::string_view toString(SpecularMode value);
std::string_view toString(LightSelector value);
std::string_view toString(Denoiser value);
std::string_view toString(AO value);
std::string_view toString(DestructionPolicy value);
std::string_view toString(TargetBackend value);
std::string_view toString(InvalidOptionPolicy value);
std::string_view toString(DiagnosticSeverity value);

}  // namespace dve::render
