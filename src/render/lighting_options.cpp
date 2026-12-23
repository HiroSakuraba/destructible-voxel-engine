#include "dve/render/lighting_options.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>

namespace dve::render {

namespace {

std::string toLowerAscii(std::string_view input) {
    std::string out(input);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

void addDiagnostic(
    ResolvedLightingOptions& resolved,
    InvalidOptionPolicy policy,
    std::string_view code,
    std::string_view field,
    std::string_view message) {
    LightingDiagnostic diag;
    diag.severity = (policy == InvalidOptionPolicy::Reject)
        ? DiagnosticSeverity::Error
        : DiagnosticSeverity::Warning;
    diag.code = std::string(code);
    diag.field = std::string(field);
    diag.message = std::string(message);
    resolved.diagnostics.push_back(std::move(diag));
    if (policy == InvalidOptionPolicy::Reject) {
        resolved.valid = false;
    }
}

std::string escapeJsonString(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    out.push_back('"');
    for (char ch : s) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(ch); break;
        }
    }
    out.push_back('"');
    return out;
}

template <typename EnumT>
bool parseEnumString(
    std::string_view s,
    std::initializer_list<std::pair<std::string_view, EnumT>> entries,
    EnumT& out) {
    for (const auto& [name, val] : entries) {
        if (s == name) {
            out = val;
            return true;
        }
    }
    return false;
}

class StrictJsonCursor {
public:
    explicit StrictJsonCursor(std::string_view input) : src_(input) {}

    void skipWhitespace() {
        while (pos_ < src_.size() &&
               (src_[pos_] == ' ' || src_[pos_] == '\t' ||
                src_[pos_] == '\n' || src_[pos_] == '\r')) {
            ++pos_;
        }
    }

    bool eof() const { return pos_ >= src_.size(); }

    bool consumeChar(char expected) {
        skipWhitespace();
        if (pos_ < src_.size() && src_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool peekChar(char& out) {
        skipWhitespace();
        if (pos_ >= src_.size()) {
            return false;
        }
        out = src_[pos_];
        return true;
    }

    bool parseString(std::string& out, std::string& err) {
        skipWhitespace();
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            err = "Expected string";
            return false;
        }
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char ch = src_[pos_++];
            if (ch == '"') {
                return true;
            }
            if (static_cast<unsigned char>(ch) < 0x20) {
                err = "Unescaped control character in string";
                return false;
            }
            if (ch == '\\') {
                if (pos_ >= src_.size()) {
                    err = "Unterminated escape sequence";
                    return false;
                }
                char esc = src_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    default:
                        err = "Unsupported escape sequence";
                        return false;
                }
            } else {
                out.push_back(ch);
            }
        }
        err = "Unterminated string literal";
        return false;
    }

    bool parseBool(bool& out, std::string& err) {
        skipWhitespace();
        if (src_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out = true;
            return true;
        }
        if (src_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out = false;
            return true;
        }
        err = "Expected boolean";
        return false;
    }

    bool parseUInt32(std::uint32_t& out, std::string& err) {
        skipWhitespace();
        if (pos_ >= src_.size()) {
            err = "Expected unsigned integer";
            return false;
        }
        if (src_[pos_] == '-') {
            err = "Negative integer not allowed";
            return false;
        }
        std::size_t start = pos_;
        while (pos_ < src_.size() &&
               std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
        if (pos_ == start) {
            err = "Expected unsigned integer";
            return false;
        }
        if (pos_ < src_.size() && (src_[pos_] == '.' || src_[pos_] == 'e' || src_[pos_] == 'E')) {
            err = "Floating-point number not allowed for integer field";
            return false;
        }
        std::uint32_t val = 0;
        auto [ptr, ec] = std::from_chars(src_.data() + start, src_.data() + pos_, val);
        if (ec != std::errc{} || ptr != src_.data() + pos_) {
            err = "Integer out of range";
            return false;
        }
        out = val;
        return true;
    }

private:
    std::string_view src_;
    std::size_t pos_ = 0;
};

}  // namespace

DeviceCapabilities DeviceCapabilities::vulkanGtx1080Current() {
    DeviceCapabilities caps;
    caps.backend = TargetBackend::Vulkan;
    caps.supportsRayTracedDirect = false;
    caps.supportsDynamicGI = true;
    caps.supportsReferencePathTrace = false;
    caps.supportsRayTracedSpecular = false;
    caps.supportsRTAO = false;
    caps.supportsFullFrameDenoiser = false;
    caps.hasValidatedDestructionGraph = false;
    caps.isStereoVr = false;
    caps.hasValidatedStereoTemporalHistory = false;
    caps.maxBounces = 2;
    caps.maxReflectionProbes = 4;
    return caps;
}

DeviceCapabilities DeviceCapabilities::vulkanIntelArcB570Xpu() {
    DeviceCapabilities caps;
    caps.backend = TargetBackend::Vulkan;
    caps.supportsRayTracedDirect = true;
    caps.supportsDynamicGI = true;
    caps.supportsReferencePathTrace = true;
    caps.supportsRayTracedSpecular = true;
    caps.supportsRTAO = true;
    caps.supportsFullFrameDenoiser = true;
    caps.hasValidatedDestructionGraph = true;
    caps.isStereoVr = false;
    caps.hasValidatedStereoTemporalHistory = false;
    caps.maxBounces = 4;
    caps.maxReflectionProbes = 16;
    return caps;
}

DeviceCapabilities DeviceCapabilities::cpuReferenceCurrent() {
    DeviceCapabilities caps;
    caps.backend = TargetBackend::CpuReference;
    caps.supportsRayTracedDirect = true;
    caps.supportsDynamicGI = true;
    caps.supportsReferencePathTrace = true;
    caps.supportsRayTracedSpecular = true;
    caps.supportsRTAO = true;
    caps.supportsFullFrameDenoiser = true;
    caps.hasValidatedDestructionGraph = true;
    caps.isStereoVr = false;
    caps.hasValidatedStereoTemporalHistory = false;
    caps.maxBounces = 8;
    caps.maxReflectionProbes = 16;
    return caps;
}

DeviceCapabilities DeviceCapabilities::vrPcStereoCurrent() {
    DeviceCapabilities caps;
    caps.backend = TargetBackend::VrPcStereo;
    caps.supportsRayTracedDirect = false;
    caps.supportsDynamicGI = true;
    caps.supportsReferencePathTrace = false;
    caps.supportsRayTracedSpecular = false;
    caps.supportsRTAO = false;
    caps.supportsFullFrameDenoiser = false;
    caps.hasValidatedDestructionGraph = false;
    caps.isStereoVr = true;
    caps.hasValidatedStereoTemporalHistory = false;
    caps.maxBounces = 1;
    caps.maxReflectionProbes = 2;
    return caps;
}

ResolvedLightingOptions resolveLightingOptions(
    const LightingOptions& requested,
    const DeviceCapabilities& capabilities) {
    ResolvedLightingOptions resolved;
    resolved.options = requested;
    resolved.valid = true;

    const InvalidOptionPolicy policy = requested.invalidOptionPolicy;
    const bool warnFallback = (policy == InvalidOptionPolicy::WarnAndFallback);

    if (requested.schema != kLightingProfileSchema) {
        addDiagnostic(
            resolved,
            policy,
            "SCHEMA_MISMATCH",
            "schema",
            "Schema does not match dve.lighting.profile/1-proposal");
        if (warnFallback) {
            resolved.options.schema = std::string(kLightingProfileSchema);
        }
    }

    if (resolved.options.directMode == DirectMode::RayTraced &&
        !capabilities.supportsRayTracedDirect) {
        addDiagnostic(
            resolved,
            policy,
            "UNSUPPORTED_DIRECT_RT",
            "directMode",
            "Ray-traced direct lighting is not supported by target capabilities");
        if (warnFallback) {
            resolved.options.directMode = DirectMode::ShadowMap;
        }
    }

    if (resolved.options.indirectMode == IndirectMode::ReferencePathTrace &&
        !capabilities.supportsReferencePathTrace) {
        addDiagnostic(
            resolved,
            policy,
            "UNSUPPORTED_REFERENCE_PATH_TRACE",
            "indirectMode",
            "Reference path tracing is not supported by target capabilities");
        if (warnFallback) {
            resolved.options.indirectMode = capabilities.supportsDynamicGI
                ? IndirectMode::DynamicGI
                : IndirectMode::BakedProbes;
        }
    } else if (resolved.options.indirectMode == IndirectMode::DynamicGI &&
               !capabilities.supportsDynamicGI) {
        addDiagnostic(
            resolved,
            policy,
            "UNSUPPORTED_DYNAMIC_GI",
            "indirectMode",
            "Dynamic GI is not supported by target capabilities");
        if (warnFallback) {
            resolved.options.indirectMode = IndirectMode::BakedProbes;
        }
    }

    if (resolved.options.specularMode == SpecularMode::RayTraced &&
        !capabilities.supportsRayTracedSpecular) {
        addDiagnostic(
            resolved,
            policy,
            "UNSUPPORTED_SPECULAR_RT",
            "specularMode",
            "Ray-traced specular is not supported by target capabilities");
        if (warnFallback) {
            resolved.options.specularMode = SpecularMode::ReflectionProbes;
        }
    }

    if (resolved.options.ao == AO::RTAO && !capabilities.supportsRTAO) {
        addDiagnostic(
            resolved,
            policy,
            "UNSUPPORTED_RTAO",
            "ao",
            "Ray-traced AO is not supported by target capabilities");
        if (warnFallback) {
            resolved.options.ao = AO::GTAO;
        }
    }

    // No-double-AO guard for ReferencePathTrace
    if (resolved.options.indirectMode == IndirectMode::ReferencePathTrace &&
        resolved.options.ao != AO::None) {
        addDiagnostic(
            resolved,
            policy,
            "DOUBLE_AO_REFERENCE_PATH_TRACE",
            "ao",
            "Screen/ray AO must be None when IndirectMode is ReferencePathTrace");
        if (warnFallback) {
            resolved.options.ao = AO::None;
        }
    }

    // Bounce cap
    if (resolved.options.bounceCount > capabilities.maxBounces) {
        addDiagnostic(
            resolved,
            policy,
            "BOUNCE_CAP_EXCEEDED",
            "bounceCount",
            "Requested bounceCount exceeds device maxBounces");
        if (warnFallback) {
            resolved.options.bounceCount = capabilities.maxBounces;
        }
    }

    // Reflection probe cap
    if (resolved.options.reflectionProbeCount > capabilities.maxReflectionProbes) {
        addDiagnostic(
            resolved,
            policy,
            "REFLECTION_PROBE_CAP_EXCEEDED",
            "reflectionProbeCount",
            "Requested reflectionProbeCount exceeds device maxReflectionProbes");
        if (warnFallback) {
            resolved.options.reflectionProbeCount = capabilities.maxReflectionProbes;
        }
    }

    // DN-1.1 bounce-only guard
    if (resolved.options.denoiser != Denoiser::None &&
        !capabilities.supportsFullFrameDenoiser &&
        !resolved.options.denoiserBounceOnly) {
        addDiagnostic(
            resolved,
            policy,
            "DN11_SCOPE_MISMATCH",
            "denoiserBounceOnly",
            "DN-1.1 denoiser scope requires denoiserBounceOnly=true on this device");
        if (warnFallback) {
            resolved.options.denoiserBounceOnly = true;
        }
    }

    // Conservative destruction fallback without validated dependency graph
    if ((resolved.options.destructionPolicy == DestructionPolicy::IncrementalUpdate ||
         resolved.options.destructionPolicy == DestructionPolicy::FullDynamic) &&
        !capabilities.hasValidatedDestructionGraph) {
        addDiagnostic(
            resolved,
            policy,
            "UNVALIDATED_DESTRUCTION_GRAPH",
            "destructionPolicy",
            "Dynamic destruction lighting requires a validated dependency graph");
        if (warnFallback) {
            resolved.options.destructionPolicy = DestructionPolicy::ConservativeFallback;
        }
    }

    // VR stereo unvalidated temporal history guard
    const bool isVrTarget =
        capabilities.isStereoVr ||
        resolved.options.targetBackend == TargetBackend::VrPcStereo;
    if (isVrTarget &&
        resolved.options.temporalHistory &&
        !capabilities.hasValidatedStereoTemporalHistory) {
        addDiagnostic(
            resolved,
            policy,
            "VR_UNVALIDATED_TEMPORAL_HISTORY",
            "temporalHistory",
            "VR stereo temporal history is unvalidated and must be disabled");
        if (warnFallback) {
            resolved.options.temporalHistory = false;
            if (resolved.options.denoiser == Denoiser::Temporal ||
                resolved.options.denoiser == Denoiser::SpatioTemporal) {
                resolved.options.denoiser = Denoiser::Spatial;
            }
        }
    }

    resolved.ownership.owner = "dve::render";
    resolved.ownership.sceneOwnsProbes =
        (resolved.options.reflectionProbeCount > 0);
    resolved.ownership.rendererOwnsHistory = resolved.options.temporalHistory;
    resolved.ownership.destructionGraphValidated =
        capabilities.hasValidatedDestructionGraph;

    return resolved;
}

LightingOptions makeLightingPreset(std::string_view presetName) {
    const std::string key = toLowerAscii(presetName);
    LightingOptions opts;
    opts.schema = std::string(kLightingProfileSchema);

    if (key == "performance") {
        opts.targetBackend = TargetBackend::Vulkan;
        opts.directMode = DirectMode::ShadowMap;
        opts.indirectMode = IndirectMode::BakedProbes;
        opts.skySampler = SkySampler::Procedural;
        opts.specularMode = SpecularMode::ScreenSpace;
        opts.lightSelector = LightSelector::DistanceCulled;
        opts.denoiser = Denoiser::None;
        opts.ao = AO::SSAO;
        opts.destructionPolicy = DestructionPolicy::StaticOnly;
        opts.bounceCount = 1;
        opts.reflectionProbeCount = 2;
        opts.denoiserBounceOnly = true;
        opts.temporalHistory = false;
    } else if (key == "cinematic") {
        opts.targetBackend = TargetBackend::Vulkan;
        opts.directMode = DirectMode::RayTraced;
        opts.indirectMode = IndirectMode::DynamicGI;
        opts.skySampler = SkySampler::Cubemap;
        opts.specularMode = SpecularMode::RayTraced;
        opts.lightSelector = LightSelector::Clustered;
        opts.denoiser = Denoiser::SpatioTemporal;
        opts.ao = AO::RTAO;
        opts.destructionPolicy = DestructionPolicy::IncrementalUpdate;
        opts.bounceCount = 4;
        opts.reflectionProbeCount = 8;
        opts.denoiserBounceOnly = false;
        opts.temporalHistory = true;
    } else if (key == "vr") {
        opts.targetBackend = TargetBackend::VrPcStereo;
        opts.directMode = DirectMode::ShadowMap;
        opts.indirectMode = IndirectMode::DynamicGI;
        opts.skySampler = SkySampler::Procedural;
        opts.specularMode = SpecularMode::ReflectionProbes;
        opts.lightSelector = LightSelector::Clustered;
        opts.denoiser = Denoiser::Spatial;
        opts.ao = AO::SSAO;
        opts.destructionPolicy = DestructionPolicy::ConservativeFallback;
        opts.bounceCount = 1;
        opts.reflectionProbeCount = 2;
        opts.denoiserBounceOnly = true;
        opts.temporalHistory = false;
    } else if (key == "reference") {
        opts.targetBackend = TargetBackend::CpuReference;
        opts.directMode = DirectMode::RayTraced;
        opts.indirectMode = IndirectMode::ReferencePathTrace;
        opts.skySampler = SkySampler::Equirectangular;
        opts.specularMode = SpecularMode::RayTraced;
        opts.lightSelector = LightSelector::ImportanceSampled;
        opts.denoiser = Denoiser::Reference;
        opts.ao = AO::None;
        opts.destructionPolicy = DestructionPolicy::FullDynamic;
        opts.bounceCount = 8;
        opts.reflectionProbeCount = 0;
        opts.denoiserBounceOnly = false;
        opts.temporalHistory = false;
    } else {
        // "balanced" (default)
        opts.targetBackend = TargetBackend::Vulkan;
        opts.directMode = DirectMode::ShadowMap;
        opts.indirectMode = IndirectMode::DynamicGI;
        opts.skySampler = SkySampler::Procedural;
        opts.specularMode = SpecularMode::ReflectionProbes;
        opts.lightSelector = LightSelector::Clustered;
        opts.denoiser = Denoiser::SpatioTemporal;
        opts.ao = AO::GTAO;
        opts.destructionPolicy = DestructionPolicy::ConservativeFallback;
        opts.bounceCount = 2;
        opts.reflectionProbeCount = 4;
        opts.denoiserBounceOnly = true;
        opts.temporalHistory = true;
    }
    return opts;
}

std::string toJson(const LightingOptions& options) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schema\": " << escapeJsonString(options.schema) << ",\n"
        << "  \"targetBackend\": " << escapeJsonString(toString(options.targetBackend)) << ",\n"
        << "  \"directMode\": " << escapeJsonString(toString(options.directMode)) << ",\n"
        << "  \"indirectMode\": " << escapeJsonString(toString(options.indirectMode)) << ",\n"
        << "  \"skySampler\": " << escapeJsonString(toString(options.skySampler)) << ",\n"
        << "  \"specularMode\": " << escapeJsonString(toString(options.specularMode)) << ",\n"
        << "  \"lightSelector\": " << escapeJsonString(toString(options.lightSelector)) << ",\n"
        << "  \"denoiser\": " << escapeJsonString(toString(options.denoiser)) << ",\n"
        << "  \"ao\": " << escapeJsonString(toString(options.ao)) << ",\n"
        << "  \"destructionPolicy\": " << escapeJsonString(toString(options.destructionPolicy)) << ",\n"
        << "  \"bounceCount\": " << options.bounceCount << ",\n"
        << "  \"reflectionProbeCount\": " << options.reflectionProbeCount << ",\n"
        << "  \"denoiserBounceOnly\": " << (options.denoiserBounceOnly ? "true" : "false") << ",\n"
        << "  \"temporalHistory\": " << (options.temporalHistory ? "true" : "false") << ",\n"
        << "  \"invalidOptionPolicy\": " << escapeJsonString(toString(options.invalidOptionPolicy)) << "\n"
        << "}";
    return oss.str();
}

std::optional<LightingOptions> fromJson(
    std::string_view json,
    std::string* errorOut) {
    auto fail = [&](std::string_view msg) -> std::optional<LightingOptions> {
        if (errorOut) {
            *errorOut = std::string(msg);
        }
        return std::nullopt;
    };

    StrictJsonCursor cursor(json);
    if (!cursor.consumeChar('{')) {
        return fail("Expected '{' at start of JSON object");
    }

    LightingOptions opts;
    std::unordered_set<std::string> seenKeys;
    constexpr std::size_t kExpectedKeyCount = 15;

    char next = '\0';
    if (!cursor.peekChar(next)) {
        return fail("Unexpected end of JSON");
    }
    if (next == '}') {
        return fail("Empty JSON object; missing required schema and fields");
    }

    std::string err;
    while (true) {
        std::string key;
        if (!cursor.parseString(key, err)) {
            return fail(err);
        }
        if (!seenKeys.insert(key).second) {
            return fail("Duplicate JSON key: " + key);
        }
        if (!cursor.consumeChar(':')) {
            return fail("Expected ':' after key: " + key);
        }

        if (key == "schema") {
            std::string val;
            if (!cursor.parseString(val, err)) {
                return fail(err);
            }
            if (val != kLightingProfileSchema) {
                return fail("Unknown or unsupported schema: " + val);
            }
            opts.schema = std::move(val);
        } else if (key == "targetBackend") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"Vulkan", TargetBackend::Vulkan},
                    {"CpuReference", TargetBackend::CpuReference},
                    {"VrPcStereo", TargetBackend::VrPcStereo}}, opts.targetBackend)) {
                return fail("Invalid targetBackend: " + val);
            }
        } else if (key == "directMode") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"Disabled", DirectMode::Disabled},
                    {"ShadowMap", DirectMode::ShadowMap},
                    {"RayTraced", DirectMode::RayTraced}}, opts.directMode)) {
                return fail("Invalid directMode: " + val);
            }
        } else if (key == "indirectMode") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"Disabled", IndirectMode::Disabled},
                    {"BakedProbes", IndirectMode::BakedProbes},
                    {"DynamicGI", IndirectMode::DynamicGI},
                    {"ReferencePathTrace", IndirectMode::ReferencePathTrace}}, opts.indirectMode)) {
                return fail("Invalid indirectMode: " + val);
            }
        } else if (key == "skySampler") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"Disabled", SkySampler::Disabled},
                    {"Procedural", SkySampler::Procedural},
                    {"Cubemap", SkySampler::Cubemap},
                    {"Equirectangular", SkySampler::Equirectangular}}, opts.skySampler)) {
                return fail("Invalid skySampler: " + val);
            }
        } else if (key == "specularMode") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"Disabled", SpecularMode::Disabled},
                    {"ScreenSpace", SpecularMode::ScreenSpace},
                    {"ReflectionProbes", SpecularMode::ReflectionProbes},
                    {"RayTraced", SpecularMode::RayTraced}}, opts.specularMode)) {
                return fail("Invalid specularMode: " + val);
            }
        } else if (key == "lightSelector") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"All", LightSelector::All},
                    {"DistanceCulled", LightSelector::DistanceCulled},
                    {"Clustered", LightSelector::Clustered},
                    {"ImportanceSampled", LightSelector::ImportanceSampled}}, opts.lightSelector)) {
                return fail("Invalid lightSelector: " + val);
            }
        } else if (key == "denoiser") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"None", Denoiser::None},
                    {"Temporal", Denoiser::Temporal},
                    {"Spatial", Denoiser::Spatial},
                    {"SpatioTemporal", Denoiser::SpatioTemporal},
                    {"Reference", Denoiser::Reference}}, opts.denoiser)) {
                return fail("Invalid denoiser: " + val);
            }
        } else if (key == "ao") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"None", AO::None},
                    {"SSAO", AO::SSAO},
                    {"GTAO", AO::GTAO},
                    {"RTAO", AO::RTAO}}, opts.ao)) {
                return fail("Invalid ao: " + val);
            }
        } else if (key == "destructionPolicy") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"StaticOnly", DestructionPolicy::StaticOnly},
                    {"ConservativeFallback", DestructionPolicy::ConservativeFallback},
                    {"IncrementalUpdate", DestructionPolicy::IncrementalUpdate},
                    {"FullDynamic", DestructionPolicy::FullDynamic}}, opts.destructionPolicy)) {
                return fail("Invalid destructionPolicy: " + val);
            }
        } else if (key == "bounceCount") {
            if (!cursor.parseUInt32(opts.bounceCount, err)) return fail(err);
        } else if (key == "reflectionProbeCount") {
            if (!cursor.parseUInt32(opts.reflectionProbeCount, err)) return fail(err);
        } else if (key == "denoiserBounceOnly") {
            if (!cursor.parseBool(opts.denoiserBounceOnly, err)) return fail(err);
        } else if (key == "temporalHistory") {
            if (!cursor.parseBool(opts.temporalHistory, err)) return fail(err);
        } else if (key == "invalidOptionPolicy") {
            std::string val;
            if (!cursor.parseString(val, err)) return fail(err);
            if (!parseEnumString(val, {
                    {"Reject", InvalidOptionPolicy::Reject},
                    {"WarnAndFallback", InvalidOptionPolicy::WarnAndFallback}}, opts.invalidOptionPolicy)) {
                return fail("Invalid invalidOptionPolicy: " + val);
            }
        } else {
            return fail("Unknown JSON key: " + key);
        }

        if (cursor.consumeChar(',')) {
            continue;
        }
        if (cursor.consumeChar('}')) {
            break;
        }
        return fail("Expected ',' or '}' in JSON object");
    }

    cursor.skipWhitespace();
    if (!cursor.eof()) {
        return fail("Trailing characters after JSON object");
    }

    if (seenKeys.size() != kExpectedKeyCount) {
        return fail("Missing required JSON fields");
    }

    return opts;
}

std::string_view toString(DirectMode value) {
    switch (value) {
        case DirectMode::Disabled: return "Disabled";
        case DirectMode::ShadowMap: return "ShadowMap";
        case DirectMode::RayTraced: return "RayTraced";
    }
    return "Unknown";
}

std::string_view toString(IndirectMode value) {
    switch (value) {
        case IndirectMode::Disabled: return "Disabled";
        case IndirectMode::BakedProbes: return "BakedProbes";
        case IndirectMode::DynamicGI: return "DynamicGI";
        case IndirectMode::ReferencePathTrace: return "ReferencePathTrace";
    }
    return "Unknown";
}

std::string_view toString(SkySampler value) {
    switch (value) {
        case SkySampler::Disabled: return "Disabled";
        case SkySampler::Procedural: return "Procedural";
        case SkySampler::Cubemap: return "Cubemap";
        case SkySampler::Equirectangular: return "Equirectangular";
    }
    return "Unknown";
}

std::string_view toString(SpecularMode value) {
    switch (value) {
        case SpecularMode::Disabled: return "Disabled";
        case SpecularMode::ScreenSpace: return "ScreenSpace";
        case SpecularMode::ReflectionProbes: return "ReflectionProbes";
        case SpecularMode::RayTraced: return "RayTraced";
    }
    return "Unknown";
}

std::string_view toString(LightSelector value) {
    switch (value) {
        case LightSelector::All: return "All";
        case LightSelector::DistanceCulled: return "DistanceCulled";
        case LightSelector::Clustered: return "Clustered";
        case LightSelector::ImportanceSampled: return "ImportanceSampled";
    }
    return "Unknown";
}

std::string_view toString(Denoiser value) {
    switch (value) {
        case Denoiser::None: return "None";
        case Denoiser::Temporal: return "Temporal";
        case Denoiser::Spatial: return "Spatial";
        case Denoiser::SpatioTemporal: return "SpatioTemporal";
        case Denoiser::Reference: return "Reference";
    }
    return "Unknown";
}

std::string_view toString(AO value) {
    switch (value) {
        case AO::None: return "None";
        case AO::SSAO: return "SSAO";
        case AO::GTAO: return "GTAO";
        case AO::RTAO: return "RTAO";
    }
    return "Unknown";
}

std::string_view toString(DestructionPolicy value) {
    switch (value) {
        case DestructionPolicy::StaticOnly: return "StaticOnly";
        case DestructionPolicy::ConservativeFallback: return "ConservativeFallback";
        case DestructionPolicy::IncrementalUpdate: return "IncrementalUpdate";
        case DestructionPolicy::FullDynamic: return "FullDynamic";
    }
    return "Unknown";
}

std::string_view toString(TargetBackend value) {
    switch (value) {
        case TargetBackend::Vulkan: return "Vulkan";
        case TargetBackend::CpuReference: return "CpuReference";
        case TargetBackend::VrPcStereo: return "VrPcStereo";
    }
    return "Unknown";
}

std::string_view toString(InvalidOptionPolicy value) {
    switch (value) {
        case InvalidOptionPolicy::Reject: return "Reject";
        case InvalidOptionPolicy::WarnAndFallback: return "WarnAndFallback";
    }
    return "Unknown";
}

std::string_view toString(DiagnosticSeverity value) {
    switch (value) {
        case DiagnosticSeverity::Info: return "Info";
        case DiagnosticSeverity::Warning: return "Warning";
        case DiagnosticSeverity::Error: return "Error";
    }
    return "Unknown";
}

}  // namespace dve::render
