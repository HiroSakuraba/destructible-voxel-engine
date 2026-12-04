#include "dve/render/lighting_options.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace dve::render;

int gFailures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++gFailures;
    }
}

bool hasDiagnosticCode(
    const ResolvedLightingOptions& resolved,
    std::string_view code,
    DiagnosticSeverity severity) {
    return std::any_of(
        resolved.diagnostics.begin(),
        resolved.diagnostics.end(),
        [&](const LightingDiagnostic& diag) {
            return diag.code == code && diag.severity == severity;
        });
}

void testAllFivePresets() {
    const std::vector<std::string_view> presetNames{
        "performance",
        "balanced",
        "cinematic",
        "vr",
        "reference"
    };

    for (std::string_view name : presetNames) {
        const LightingOptions opts = makeLightingPreset(name);
        check(opts.schema == kLightingProfileSchema, "Preset schema must match kLightingProfileSchema");
    }

    check(makeLightingPreset("performance").indirectMode == IndirectMode::BakedProbes,
          "performance preset should use BakedProbes");
    check(makeLightingPreset("balanced").indirectMode == IndirectMode::DynamicGI,
          "balanced preset should use DynamicGI");
    check(makeLightingPreset("cinematic").directMode == DirectMode::RayTraced,
          "cinematic preset should request RayTraced direct");
    check(makeLightingPreset("vr").targetBackend == TargetBackend::VrPcStereo,
          "vr preset should target VrPcStereo");
    check(makeLightingPreset("reference").indirectMode == IndirectMode::ReferencePathTrace,
          "reference preset should use ReferencePathTrace");
    check(makeLightingPreset("reference").ao == AO::None,
          "reference preset should disable screen AO");
}

void testWarnAndFallbackVsReject() {
    const DeviceCapabilities gtx1080 = DeviceCapabilities::vulkanGtx1080Current();

    LightingOptions warnOpts = makeLightingPreset("cinematic");
    warnOpts.invalidOptionPolicy = InvalidOptionPolicy::WarnAndFallback;
    const ResolvedLightingOptions warnResolved = resolveLightingOptions(warnOpts, gtx1080);

    check(warnResolved.valid, "WarnAndFallback should remain valid after applying fallbacks");
    check(warnResolved.options.directMode == DirectMode::ShadowMap,
          "WarnAndFallback should fall back RayTraced direct to ShadowMap on GTX 1080");
    check(warnResolved.options.specularMode == SpecularMode::ReflectionProbes,
          "WarnAndFallback should fall back RayTraced specular to ReflectionProbes");
    check(warnResolved.options.ao == AO::GTAO,
          "WarnAndFallback should fall back RTAO to GTAO");
    check(warnResolved.options.destructionPolicy == DestructionPolicy::ConservativeFallback,
          "WarnAndFallback should fall back IncrementalUpdate to ConservativeFallback without validated graph");
    check(warnResolved.options.bounceCount == gtx1080.maxBounces,
          "WarnAndFallback should clamp bounceCount to device maxBounces");

    LightingOptions rejectOpts = makeLightingPreset("cinematic");
    rejectOpts.invalidOptionPolicy = InvalidOptionPolicy::Reject;
    const ResolvedLightingOptions rejectResolved = resolveLightingOptions(rejectOpts, gtx1080);

    check(!rejectResolved.valid, "Reject policy should mark incompatible options invalid");
    check(hasDiagnosticCode(rejectResolved, "UNSUPPORTED_DIRECT_RT", DiagnosticSeverity::Error),
          "Reject policy should emit Error for unsupported ray-traced direct");
}

void testDn11ScopeMismatch() {
    const DeviceCapabilities gtx1080 = DeviceCapabilities::vulkanGtx1080Current();

    LightingOptions opts = makeLightingPreset("balanced");
    opts.denoiser = Denoiser::SpatioTemporal;
    opts.denoiserBounceOnly = false;
    opts.invalidOptionPolicy = InvalidOptionPolicy::Reject;

    const ResolvedLightingOptions rejected = resolveLightingOptions(opts, gtx1080);
    check(!rejected.valid, "DN-1.1 scope mismatch should fail under Reject");
    check(hasDiagnosticCode(rejected, "DN11_SCOPE_MISMATCH", DiagnosticSeverity::Error),
          "DN-1.1 scope mismatch should emit DN11_SCOPE_MISMATCH Error");

    opts.invalidOptionPolicy = InvalidOptionPolicy::WarnAndFallback;
    const ResolvedLightingOptions fallback = resolveLightingOptions(opts, gtx1080);
    check(fallback.valid, "DN-1.1 scope mismatch should succeed with warning under WarnAndFallback");
    check(fallback.options.denoiserBounceOnly,
          "DN-1.1 guard should force denoiserBounceOnly=true when full-frame denoiser is unsupported");
    check(hasDiagnosticCode(fallback, "DN11_SCOPE_MISMATCH", DiagnosticSeverity::Warning),
          "DN-1.1 guard should emit DN11_SCOPE_MISMATCH Warning");
}

void testDoubleAoGuard() {
    const DeviceCapabilities cpuRef = DeviceCapabilities::cpuReferenceCurrent();

    LightingOptions opts = makeLightingPreset("reference");
    opts.ao = AO::GTAO;
    opts.invalidOptionPolicy = InvalidOptionPolicy::Reject;

    const ResolvedLightingOptions rejected = resolveLightingOptions(opts, cpuRef);
    check(!rejected.valid, "ReferencePathTrace with non-None AO should fail under Reject");
    check(hasDiagnosticCode(rejected, "DOUBLE_AO_REFERENCE_PATH_TRACE", DiagnosticSeverity::Error),
          "Double-AO guard should emit DOUBLE_AO_REFERENCE_PATH_TRACE Error");

    opts.invalidOptionPolicy = InvalidOptionPolicy::WarnAndFallback;
    const ResolvedLightingOptions fallback = resolveLightingOptions(opts, cpuRef);
    check(fallback.valid, "ReferencePathTrace double-AO should fall back under WarnAndFallback");
    check(fallback.options.ao == AO::None,
          "Double-AO guard should force AO::None for ReferencePathTrace");
}

void testReflectionProbeCap() {
    const DeviceCapabilities gtx1080 = DeviceCapabilities::vulkanGtx1080Current();

    LightingOptions opts = makeLightingPreset("balanced");
    opts.reflectionProbeCount = 32;
    opts.invalidOptionPolicy = InvalidOptionPolicy::WarnAndFallback;

    const ResolvedLightingOptions resolved = resolveLightingOptions(opts, gtx1080);
    check(resolved.valid, "Reflection probe cap fallback should remain valid");
    check(resolved.options.reflectionProbeCount == gtx1080.maxReflectionProbes,
          "Reflection probe count should be clamped to maxReflectionProbes");
    check(hasDiagnosticCode(resolved, "REFLECTION_PROBE_CAP_EXCEEDED", DiagnosticSeverity::Warning),
          "Reflection probe cap should emit REFLECTION_PROBE_CAP_EXCEEDED Warning");
}

void testVrTemporalGuard() {
    const DeviceCapabilities vrCaps = DeviceCapabilities::vrPcStereoCurrent();

    LightingOptions opts = makeLightingPreset("vr");
    opts.temporalHistory = true;
    opts.denoiser = Denoiser::SpatioTemporal;
    opts.invalidOptionPolicy = InvalidOptionPolicy::Reject;

    const ResolvedLightingOptions rejected = resolveLightingOptions(opts, vrCaps);
    check(!rejected.valid, "VR with unvalidated temporal history should fail under Reject");
    check(hasDiagnosticCode(rejected, "VR_UNVALIDATED_TEMPORAL_HISTORY", DiagnosticSeverity::Error),
          "VR temporal guard should emit VR_UNVALIDATED_TEMPORAL_HISTORY Error");

    opts.invalidOptionPolicy = InvalidOptionPolicy::WarnAndFallback;
    const ResolvedLightingOptions fallback = resolveLightingOptions(opts, vrCaps);
    check(fallback.valid, "VR temporal guard should fall back under WarnAndFallback");
    check(!fallback.options.temporalHistory,
          "VR temporal guard should disable temporalHistory");
    check(fallback.options.denoiser == Denoiser::Spatial,
          "VR temporal guard should downgrade SpatioTemporal denoiser to Spatial");
    check(!fallback.ownership.rendererOwnsHistory,
          "OwnershipContract should reflect disabled temporal history");
}

void testJsonRoundTripAllPresets() {
    const std::vector<std::string_view> presetNames{
        "performance",
        "balanced",
        "cinematic",
        "vr",
        "reference"
    };

    for (std::string_view name : presetNames) {
        const LightingOptions original = makeLightingPreset(name);
        const std::string json = toJson(original);
        std::string err;
        const std::optional<LightingOptions> parsed = fromJson(json, &err);
        check(parsed.has_value(), "fromJson should parse serialized preset without error: " + err);
        if (parsed.has_value()) {
            check(*parsed == original, "Round-tripped preset should equal original");
        }
    }
}

void testInvalidAndUnknownSchemaJsonRejected() {
    std::string err;

    // Unknown schema
    LightingOptions badSchema = makeLightingPreset("balanced");
    badSchema.schema = "dve.lighting.profile/999-unknown";
    check(!fromJson(toJson(badSchema), &err).has_value(),
          "fromJson must reject unknown schema");

    // Unknown field
    const std::string validJson = toJson(makeLightingPreset("balanced"));
    const std::size_t bracePos = validJson.rfind('}');
    check(bracePos != std::string::npos, "Serialized JSON must contain closing brace");
    if (bracePos != std::string::npos) {
        std::string extraKeyJson = validJson.substr(0, bracePos) + ", \"unknownKey\": 123\n}";
        check(!fromJson(extraKeyJson, &err).has_value(),
              "fromJson must reject unknown keys");
    }

    // Malformed JSON
    check(!fromJson("{not valid json", &err).has_value(),
          "fromJson must reject malformed JSON");

    // Empty object
    check(!fromJson("{}", &err).has_value(),
          "fromJson must reject empty JSON object");
}

}  // namespace

int main() {
    testAllFivePresets();
    testWarnAndFallbackVsReject();
    testDn11ScopeMismatch();
    testDoubleAoGuard();
    testReflectionProbeCap();
    testVrTemporalGuard();
    testJsonRoundTripAllPresets();
    testInvalidAndUnknownSchemaJsonRejected();

    if (gFailures != 0) {
        std::cerr << gFailures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "All UX-1 lighting options tests passed.\n";
    return 0;
}
