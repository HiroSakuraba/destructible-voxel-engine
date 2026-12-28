#pragma once

#include "dve/types.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace dve::render {

// Object-local distances in metres. The caller supplies a signed distance
// oracle with a known absolute error, including sample position rounding.
struct ObjectSdf {
    static constexpr int side = 8;
    static constexpr int padded = side + 2;
    using Brick = std::array<std::int16_t, padded * padded * padded>;
    static constexpr std::int32_t empty = -1;
    static constexpr std::int32_t unavailable = -2;

    Float3 origin{};
    Int3 dimensions{};
    float pitch{};
    double truncation{};
    double errorBound{};
    std::vector<std::int32_t> pages;
    std::vector<Brick> bricks;
};

using SignedDistance = std::function<double(double, double, double)>;

// The grid must enclose the complete surface. Empty pages can be skipped.
// A failed cook returns no field so the caller can keep the mesh resident.
[[nodiscard]] std::optional<ObjectSdf> bake_object_sdf(
    Float3 origin, Int3 brickDimensions, float pitch, double oracleError,
    const SignedDistance& distance, std::size_t maximumBricks);

// An unavailable page or exhausted budget must use the mesh fallback.
// A near-surface interval requires an exact intersection, even at grazing angles.
enum class FieldTraceResult { Miss, Refine, Unresolved };
struct FieldTrace {
    FieldTraceResult result{FieldTraceResult::Unresolved};
    double startMeters{};
    double endMeters{};
    std::uint32_t samples{};
};

// Local ray with unit direction, clipped to the grid and opaque depth.
// The caller can resume at endMeters after proving a refinement interval clear.
[[nodiscard]] FieldTrace trace_object_sdf(const ObjectSdf& field, Float3 origin,
    Float3 unitDirection, double startMeters, double endMeters, std::uint32_t budget);
} // namespace dve::render
