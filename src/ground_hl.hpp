#pragma once
// src/ground_hl.hpp — as much HLSL as shaders/common/ground_fields.hlsli needs, so the
// C++ compiler reads the same text the shader compiler does (the paint_wear.cpp pattern).
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dve::ground_hl {
using uint = std::uint32_t;
inline float saturate(float x) { return std::clamp(x, 0.0F, 1.0F); }
inline float clamp(float x, float lo, float hi) { return std::min(std::max(x, lo), hi); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float max(float a, float b) { return std::max(a, b); }
inline float min(float a, float b) { return std::min(a, b); }
inline float sqrt(float x) { return std::sqrt(x); }
inline float pow(float x, float y) { return std::pow(x, y); }
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
namespace { // internal linkage: every translation unit reads its own copy of the one text
#include "../shaders/common/ground_fields.hlsli"
} // namespace
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
} // namespace dve::ground_hl
