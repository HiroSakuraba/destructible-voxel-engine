#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace dve::render {

using LightId = std::uint64_t;
inline constexpr LightId kInvalidLightId = 0;

struct LightingVec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    [[nodiscard]] constexpr LightingVec3 operator+(const LightingVec3& rhs) const noexcept {
        return {x + rhs.x, y + rhs.y, z + rhs.z};
    }
    [[nodiscard]] constexpr LightingVec3 operator-(const LightingVec3& rhs) const noexcept {
        return {x - rhs.x, y - rhs.y, z - rhs.z};
    }
    [[nodiscard]] constexpr LightingVec3 operator-() const noexcept {
        return {-x, -y, -z};
    }
    [[nodiscard]] constexpr LightingVec3 operator*(float s) const noexcept {
        return {x * s, y * s, z * s};
    }
    [[nodiscard]] constexpr LightingVec3 operator/(float s) const noexcept {
        return {x / s, y / s, z / s};
    }
};

[[nodiscard]] constexpr LightingVec3 operator*(float s, const LightingVec3& v) noexcept {
    return v * s;
}

[[nodiscard]] constexpr float dot(const LightingVec3& a, const LightingVec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] constexpr LightingVec3 cross(const LightingVec3& a, const LightingVec3& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

[[nodiscard]] constexpr float lengthSq(const LightingVec3& v) noexcept {
    return dot(v, v);
}

[[nodiscard]] float length(const LightingVec3& v) noexcept;
[[nodiscard]] LightingVec3 normalize(const LightingVec3& v) noexcept;

struct LinearRgb {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;

    [[nodiscard]] constexpr LinearRgb operator+(const LinearRgb& rhs) const noexcept {
        return {r + rhs.r, g + rhs.g, b + rhs.b};
    }
    [[nodiscard]] constexpr LinearRgb operator-(const LinearRgb& rhs) const noexcept {
        return {r - rhs.r, g - rhs.g, b - rhs.b};
    }
    [[nodiscard]] constexpr LinearRgb operator*(const LinearRgb& rhs) const noexcept {
        return {r * rhs.r, g * rhs.g, b * rhs.b};
    }
    [[nodiscard]] constexpr LinearRgb operator*(float s) const noexcept {
        return {r * s, g * s, b * s};
    }
    [[nodiscard]] constexpr LinearRgb operator/(float s) const noexcept {
        return {r / s, g / s, b / s};
    }
    constexpr LinearRgb& operator+=(const LinearRgb& rhs) noexcept {
        r += rhs.r;
        g += rhs.g;
        b += rhs.b;
        return *this;
    }

    [[nodiscard]] constexpr float luminance() const noexcept {
        return 0.2126f * r + 0.7152f * g + 0.0722f * b;
    }
};

[[nodiscard]] constexpr LinearRgb operator*(float s, const LinearRgb& c) noexcept {
    return c * s;
}

enum class LightKind : std::uint8_t {
    Point = 0,
    Spot = 1,
    QuadArea = 2,
    DiscArea = 3,
    EmissiveVoxelFace = 4,
    EmissiveTriangle = 5
};

enum class RadiometricUnit : std::uint8_t {
    RadiantIntensity = 0,
    Radiance = 1
};

struct LightRecord {
    LightId id = kInvalidLightId;
    LightKind kind = LightKind::Point;
    RadiometricUnit unit = RadiometricUnit::RadiantIntensity;

    LightingVec3 position{};
    LightingVec3 normal{0.0f, -1.0f, 0.0f};
    LightingVec3 tangent{1.0f, 0.0f, 0.0f};
    LightingVec3 bitangent{0.0f, 0.0f, 1.0f};

    float radius = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float cosInnerCone = 1.0f;
    float cosOuterCone = 0.0f;

    LinearRgb emission{1.0f, 1.0f, 1.0f};
    bool twoSided = false;
    bool active = true;

    [[nodiscard]] float surfaceArea() const noexcept;
    [[nodiscard]] float emittedPower() const noexcept;
};

struct ActiveLightSnapshot {
    std::uint64_t generation = 0;
    std::vector<LightRecord> lights;

    [[nodiscard]] const LightRecord* findById(LightId id) const noexcept;
    [[nodiscard]] std::optional<std::size_t> indexOf(LightId id) const noexcept;
};

class LightRegistry {
public:
    LightId addLight(LightRecord record);
    bool updateLight(LightId id, const LightRecord& record);
    bool removeLight(LightId id);
    bool setActive(LightId id, bool active);

    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
    [[nodiscard]] std::size_t totalCount() const noexcept { return lights_.size(); }
    [[nodiscard]] std::size_t activeCount() const noexcept;
    [[nodiscard]] std::optional<LightRecord> getLight(LightId id) const;
    [[nodiscard]] ActiveLightSnapshot snapshot() const;

private:
    LightId nextId_ = 1;
    std::uint64_t generation_ = 0;
    std::vector<LightRecord> lights_;
};

struct RegionalPdf {
    std::uint32_t regionId = 0;
    std::uint64_t generation = 0;
    std::vector<float> pmf;

    [[nodiscard]] bool empty() const noexcept { return pmf.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return pmf.size(); }
};

[[nodiscard]] std::optional<RegionalPdf> buildRegionalPdf(
    std::span<const float> estimatedVisibleEnergy,
    std::span<const float> q,
    float exploration,
    std::uint64_t generation,
    std::uint32_t regionId);

class AliasTable {
public:
    bool build(std::span<const float> weightsOrPmf);

    [[nodiscard]] std::pair<std::size_t, float> sample(float u) const noexcept;
    [[nodiscard]] float pmf(std::size_t index) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return pmf_.size(); }
    [[nodiscard]] bool empty() const noexcept { return pmf_.empty(); }

private:
    std::vector<double> prob_;
    std::vector<std::size_t> alias_;
    std::vector<float> pmf_;
};

struct SurfaceHit {
    LightingVec3 position{};
    LightingVec3 normal{0.0f, 1.0f, 0.0f};
    LightingVec3 wo{0.0f, 1.0f, 0.0f};
    LinearRgb albedo{1.0f, 1.0f, 1.0f};
};

struct LightSample {
    LightId lightId = kInvalidLightId;
    std::size_t lightIndex = 0;
    LightingVec3 wi{};
    float distance = 0.0f;
    float pdf = 0.0f;
    float discretePdf = 0.0f;
    LinearRgb li{};
    bool valid = false;
};

[[nodiscard]] LightSample sampleLightLi(
    const LightRecord& light,
    std::size_t lightIndex,
    float discretePdf,
    const SurfaceHit& hit,
    float u1,
    float u2) noexcept;

[[nodiscard]] float powerHeuristic(float pdfA, float pdfB, float beta = 2.0f) noexcept;

class SplitMix64 {
public:
    explicit constexpr SplitMix64(std::uint64_t seed = 0) noexcept : state_(seed) {}

    [[nodiscard]] constexpr std::uint64_t nextU64() noexcept {
        std::uint64_t z = (state_ += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }

    [[nodiscard]] constexpr double nextDouble01() noexcept {
        return static_cast<double>(nextU64() >> 11) * (1.0 / 9007199254740992.0);
    }

    [[nodiscard]] constexpr float nextFloat01() noexcept {
        return static_cast<float>(nextU64() >> 40) * (1.0f / 16777216.0f);
    }

private:
    std::uint64_t state_ = 0;
};

[[nodiscard]] std::uint64_t stableSampleSeed(
    std::uint32_t regionId,
    std::uint64_t generation,
    std::uint64_t pixelOrHitId,
    std::uint32_t sampleIndex) noexcept;

struct NeeSampleResult {
    LinearRgb contribution{};
    LightId lightId = kInvalidLightId;
    float pdf = 0.0f;
    bool valid = false;
    bool staleGeneration = false;
};

using VisibilityCallback = std::function<bool(const LightingVec3& origin, const LightingVec3& dir, float maxDist)>;

[[nodiscard]] NeeSampleResult evaluateOneSampleNee(
    const ActiveLightSnapshot& snapshot,
    const AliasTable& table,
    std::uint64_t tableGeneration,
    const SurfaceHit& hit,
    std::uint64_t seed,
    const VisibilityCallback& isVisible);

}  // namespace dve::render
