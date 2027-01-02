#pragma once

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <optional>

namespace dve::player {

// Opt-in switches are exactly "1" (the DVE_GPU_TIMESTAMPS / DVE_GI_DENOISER
// idiom): unset, "0", "false" and "" all leave the original path in place,
// instead of presence alone enabling an experimental path.
inline bool env_is_one(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && std::strcmp(value, "1") == 0;
}

// Strict boolean toggle: unset takes the fallback, "1" is on and "0" is
// off. Anything else ("false", "off", "2", "") is a typo: it takes the
// fallback and, when valid is given, reports *valid == false so the caller
// can surface it instead of silently flipping the feature either way.
inline bool env_toggle(const char* name, bool fallback, bool* valid = nullptr) {
    const char* value = std::getenv(name);
    if (valid != nullptr) *valid = true;
    if (value == nullptr) return fallback;
    if (std::strcmp(value, "1") == 0) return true;
    if (std::strcmp(value, "0") == 0) return false;
    if (valid != nullptr) *valid = false;
    return fallback;
}

// A directory-valued switch counts only when it names somewhere.
inline bool env_nonempty(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && *value != '\0';
}

// Strict decimal unsigned switch: unset or anything malformed ("abc", "-1",
// "12x", "0x10", "", overflow) yields nullopt so callers take their default
// instead of clamping garbage into a real value.
inline std::optional<unsigned long> env_unsigned(const char* name) {
    const char* value = std::getenv(name);
    if (value == nullptr || value[0] < '0' || value[0] > '9') return std::nullopt;
    errno = 0;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(value, &end, 10);
    if (errno != 0 || *end != '\0') return std::nullopt;
    return parsed;
}

// DVE_TRANSPORT is a decimal feature mask (docs/PATH_TRANSPORT.md). 0 is a
// documented valid mask selecting the compute path with no features; unset
// keeps the original renderer. Anything else -- "abc", "-1", "12x", "0x10",
// overflow, the internally reserved direct-paths bit 8192, or a bit above
// the documented 65536 GI-probe bit -- is treated as unset rather than
// silently selecting a path.
inline std::optional<unsigned> transport_env_flags() {
    const char* value = std::getenv("DVE_TRANSPORT");
    if (value == nullptr || value[0] < '0' || value[0] > '9') return std::nullopt;
    errno = 0;
    char* end = nullptr;
    const unsigned long mask = std::strtoul(value, &end, 10);
    if (errno != 0 || *end != '\0' || mask > 131071UL || (mask & 8192UL) != 0) return std::nullopt;
    return static_cast<unsigned>(mask);
}

} // namespace dve::player
