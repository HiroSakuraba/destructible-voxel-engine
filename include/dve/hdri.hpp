#pragma once
#include "dve/environment_lighting.hpp"
#include <memory>

namespace dve {

// Linear RGB panorama, +Y up, centre +X. Positive yaw moves +X towards +Z.
// The image is stored in world orientation with strength already applied.
class Hdri {
    EnvironmentImage2D radiance_, filtered_, diffuse_;
    std::uint64_t key_=14695981039346656037ULL;
    Hdri() = default;
public:
    static std::shared_ptr<const Hdri> make(EnvironmentImage2D image, float strength=1, float yawDegrees=0);
    std::uint64_t content_key() const noexcept { return key_; }
    const EnvironmentImage2D& image() const noexcept { return radiance_; }
    Float3 filtered(Float3 direction) const noexcept;
    Float3 radiance(Float3 direction) const noexcept;
    // Lambertian convolution divided by pi, so a uniform world returns the same RGB.
    Float3 diffuse(Float3 normal) const noexcept;
};

// Reads Radiance RGBE files. Throws on malformed or unsupported data.
EnvironmentImage2D read_radiance_hdr(std::span<const std::byte> bytes);
} // namespace dve
