#include "dve/render/regional_light_importance.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace dve::render {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kFourPi = 12.56637061435917295385f;
constexpr float kInvPi = 0.31830988618379067154f;

void buildOrthonormalBasis(const LightingVec3& n, LightingVec3& t, LightingVec3& b) noexcept {
    const LightingVec3 up = (std::abs(n.z) < 0.999f)
        ? LightingVec3{0.0f, 0.0f, 1.0f}
        : LightingVec3{1.0f, 0.0f, 0.0f};
    t = normalize(cross(up, n));
    b = cross(n, t);
}

[[nodiscard]] float clamp01(float v) noexcept {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

}  // namespace

float length(const LightingVec3& v) noexcept {
    return std::sqrt(lengthSq(v));
}

LightingVec3 normalize(const LightingVec3& v) noexcept {
    const float len = length(v);
    if (len <= 1e-12f) {
        return {0.0f, 0.0f, 0.0f};
    }
    const float inv = 1.0f / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

float LightRecord::surfaceArea() const noexcept {
    switch (kind) {
        case LightKind::Point:
        case LightKind::Spot:
            return 0.0f;
        case LightKind::DiscArea:
            return (radius > 0.0f) ? (kPi * radius * radius) : 0.0f;
        case LightKind::QuadArea:
        case LightKind::EmissiveVoxelFace:
            return (width > 0.0f && height > 0.0f) ? (width * height) : 0.0f;
        case LightKind::EmissiveTriangle:
            return 0.5f * length(cross(tangent, bitangent));
    }
    return 0.0f;
}

float LightRecord::emittedPower() const noexcept {
    const float lum = (std::max)(0.0f, emission.luminance());
    if (lum <= 0.0f) {
        return 0.0f;
    }
    switch (kind) {
        case LightKind::Point:
            return kFourPi * lum;
        case LightKind::Spot: {
            const float cosOuter = std::clamp(cosOuterCone, -1.0f, 1.0f);
            return kTwoPi * (std::max)(0.0f, 1.0f - cosOuter) * lum;
        }
        case LightKind::DiscArea:
        case LightKind::QuadArea:
        case LightKind::EmissiveVoxelFace:
        case LightKind::EmissiveTriangle: {
            const float area = surfaceArea();
            if (area <= 0.0f) {
                return 0.0f;
            }
            if (unit == RadiometricUnit::Radiance) {
                const float hemisphereFactor = twoSided ? kTwoPi : kPi;
                return hemisphereFactor * area * lum;
            }
            return (twoSided ? kFourPi : kTwoPi) * lum;
        }
    }
    return 0.0f;
}

const LightRecord* ActiveLightSnapshot::findById(LightId id) const noexcept {
    const auto idx = indexOf(id);
    if (!idx.has_value()) {
        return nullptr;
    }
    return &lights[*idx];
}

std::optional<std::size_t> ActiveLightSnapshot::indexOf(LightId id) const noexcept {
    auto it = std::lower_bound(
        lights.begin(),
        lights.end(),
        id,
        [](const LightRecord& rec, LightId target) { return rec.id < target; });
    if (it != lights.end() && it->id == id) {
        return static_cast<std::size_t>(it - lights.begin());
    }
    return std::nullopt;
}

LightId LightRegistry::addLight(LightRecord record) {
    record.id = nextId_++;
    lights_.push_back(record);
    ++generation_;
    return record.id;
}

bool LightRegistry::updateLight(LightId id, const LightRecord& record) {
    auto it = std::lower_bound(
        lights_.begin(),
        lights_.end(),
        id,
        [](const LightRecord& rec, LightId target) { return rec.id < target; });
    if (it == lights_.end() || it->id != id) {
        return false;
    }
    LightRecord updated = record;
    updated.id = id;
    *it = updated;
    ++generation_;
    return true;
}

bool LightRegistry::removeLight(LightId id) {
    auto it = std::lower_bound(
        lights_.begin(),
        lights_.end(),
        id,
        [](const LightRecord& rec, LightId target) { return rec.id < target; });
    if (it == lights_.end() || it->id != id) {
        return false;
    }
    lights_.erase(it);
    ++generation_;
    return true;
}

bool LightRegistry::setActive(LightId id, bool active) {
    auto it = std::lower_bound(
        lights_.begin(),
        lights_.end(),
        id,
        [](const LightRecord& rec, LightId target) { return rec.id < target; });
    if (it == lights_.end() || it->id != id) {
        return false;
    }
    if (it->active != active) {
        it->active = active;
        ++generation_;
    }
    return true;
}

std::size_t LightRegistry::activeCount() const noexcept {
    return static_cast<std::size_t>(std::count_if(
        lights_.begin(),
        lights_.end(),
        [](const LightRecord& rec) { return rec.active; }));
}

std::optional<LightRecord> LightRegistry::getLight(LightId id) const {
    auto it = std::lower_bound(
        lights_.begin(),
        lights_.end(),
        id,
        [](const LightRecord& rec, LightId target) { return rec.id < target; });
    if (it != lights_.end() && it->id == id) {
        return *it;
    }
    return std::nullopt;
}

ActiveLightSnapshot LightRegistry::snapshot() const {
    ActiveLightSnapshot snap;
    snap.generation = generation_;
    snap.lights.reserve(lights_.size());
    for (const auto& rec : lights_) {
        if (rec.active) {
            snap.lights.push_back(rec);
        }
    }
    return snap;
}

std::optional<RegionalPdf> buildRegionalPdf(
    std::span<const float> estimatedVisibleEnergy,
    std::span<const float> q,
    float exploration,
    std::uint64_t generation,
    std::uint32_t regionId) {
    if (estimatedVisibleEnergy.size() != q.size() || q.empty()) {
        return std::nullopt;
    }
    if (!std::isfinite(exploration) || exploration < 0.0f || exploration > 1.0f) {
        return std::nullopt;
    }

    double sumVis = 0.0;
    double sumQ = 0.0;
    for (std::size_t i = 0; i < q.size(); ++i) {
        const float e = estimatedVisibleEnergy[i];
        const float qi = q[i];
        if (!std::isfinite(e) || e < 0.0f || !std::isfinite(qi) || qi < 0.0f) {
            return std::nullopt;
        }
        sumVis += static_cast<double>(e);
        sumQ += static_cast<double>(qi);
    }

    if (sumQ <= 0.0) {
        return std::nullopt;
    }

    RegionalPdf result;
    result.regionId = regionId;
    result.generation = generation;
    result.pmf.resize(q.size());

    const double eps = static_cast<double>(exploration);
    double sumPmf = 0.0;
    if (sumVis <= 0.0) {
        for (std::size_t i = 0; i < q.size(); ++i) {
            const double val = static_cast<double>(q[i]) / sumQ;
            result.pmf[i] = static_cast<float>(val);
            sumPmf += static_cast<double>(result.pmf[i]);
        }
    } else {
        for (std::size_t i = 0; i < q.size(); ++i) {
            const double pVis = static_cast<double>(estimatedVisibleEnergy[i]) / sumVis;
            const double qNorm = static_cast<double>(q[i]) / sumQ;
            const double mixed = (1.0 - eps) * pVis + eps * qNorm;
            result.pmf[i] = static_cast<float>(mixed);
            sumPmf += static_cast<double>(result.pmf[i]);
        }
    }

    if (sumPmf <= 0.0 || !std::isfinite(sumPmf)) {
        return std::nullopt;
    }
    const double invSum = 1.0 / sumPmf;
    for (float& p : result.pmf) {
        p = static_cast<float>(static_cast<double>(p) * invSum);
    }
    return result;
}

bool AliasTable::build(std::span<const float> weightsOrPmf) {
    if (weightsOrPmf.empty()) {
        prob_.clear();
        alias_.clear();
        pmf_.clear();
        return false;
    }

    double total = 0.0;
    for (float w : weightsOrPmf) {
        if (!std::isfinite(w) || w < 0.0f) {
            return false;
        }
        total += static_cast<double>(w);
    }
    if (total <= 0.0 || !std::isfinite(total)) {
        return false;
    }

    const std::size_t n = weightsOrPmf.size();
    prob_.assign(n, 0.0);
    alias_.assign(n, 0);
    pmf_.assign(n, 0.0f);

    std::vector<double> scaled(n, 0.0);
    std::vector<std::size_t> small;
    std::vector<std::size_t> large;
    small.reserve(n);
    large.reserve(n);

    const double invTotal = 1.0 / total;
    const double nDouble = static_cast<double>(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double p = static_cast<double>(weightsOrPmf[i]) * invTotal;
        pmf_[i] = static_cast<float>(p);
        scaled[i] = p * nDouble;
        if (scaled[i] < 1.0) {
            small.push_back(i);
        } else {
            large.push_back(i);
        }
    }

    while (!small.empty() && !large.empty()) {
        const std::size_t s = small.back();
        small.pop_back();
        const std::size_t l = large.back();
        large.pop_back();

        prob_[s] = scaled[s];
        alias_[s] = l;
        scaled[l] = (scaled[l] + scaled[s]) - 1.0;

        if (scaled[l] < 1.0) {
            small.push_back(l);
        } else {
            large.push_back(l);
        }
    }

    while (!large.empty()) {
        const std::size_t l = large.back();
        large.pop_back();
        prob_[l] = 1.0;
        alias_[l] = l;
    }
    while (!small.empty()) {
        const std::size_t s = small.back();
        small.pop_back();
        prob_[s] = 1.0;
        alias_[s] = s;
    }

    return true;
}

std::pair<std::size_t, float> AliasTable::sample(float u) const noexcept {
    if (pmf_.empty()) {
        return {0, 0.0f};
    }
    const double uClamped = std::clamp(static_cast<double>(u), 0.0, 0.9999999403953552);
    const double nDouble = static_cast<double>(pmf_.size());
    const double scaled = uClamped * nDouble;
    std::size_t idx = static_cast<std::size_t>(scaled);
    if (idx >= pmf_.size()) {
        idx = pmf_.size() - 1;
    }
    const double frac = scaled - static_cast<double>(idx);
    const std::size_t chosen = (frac < prob_[idx]) ? idx : alias_[idx];
    return {chosen, pmf_[chosen]};
}

float AliasTable::pmf(std::size_t index) const noexcept {
    if (index >= pmf_.size()) {
        return 0.0f;
    }
    return pmf_[index];
}

LightSample sampleLightLi(
    const LightRecord& light,
    std::size_t lightIndex,
    float discretePdf,
    const SurfaceHit& hit,
    float u1,
    float u2) noexcept {
    LightSample out;
    out.lightId = light.id;
    out.lightIndex = lightIndex;
    out.discretePdf = discretePdf;

    if (!light.active || !std::isfinite(discretePdf) || discretePdf <= 0.0f) {
        return out;
    }

    const float su1 = clamp01(u1);
    const float su2 = clamp01(u2);

    switch (light.kind) {
        case LightKind::Point: {
            const LightingVec3 delta = light.position - hit.position;
            const float distSq = lengthSq(delta);
            if (distSq <= 1e-12f) {
                return out;
            }
            const float dist = std::sqrt(distSq);
            out.wi = delta / dist;
            out.distance = dist;
            out.pdf = discretePdf;
            out.li = light.emission / distSq;
            out.valid = true;
            return out;
        }
        case LightKind::Spot: {
            const LightingVec3 delta = light.position - hit.position;
            const float distSq = lengthSq(delta);
            if (distSq <= 1e-12f) {
                return out;
            }
            const float dist = std::sqrt(distSq);
            out.wi = delta / dist;
            out.distance = dist;
            out.pdf = discretePdf;

            const LightingVec3 spotDir = normalize(light.normal);
            const float cosTheta = dot(spotDir, -out.wi);
            float coneAtten = 0.0f;
            if (cosTheta >= light.cosInnerCone) {
                coneAtten = 1.0f;
            } else if (cosTheta > light.cosOuterCone) {
                const float denom = (std::max)(1e-6f, light.cosInnerCone - light.cosOuterCone);
                const float t = (cosTheta - light.cosOuterCone) / denom;
                coneAtten = t * t * (3.0f - 2.0f * t);
            }
            out.li = (light.emission * coneAtten) / distSq;
            out.valid = true;
            return out;
        }
        case LightKind::DiscArea: {
            const float area = light.surfaceArea();
            if (area <= 1e-12f) {
                return out;
            }
            const LightingVec3 n = normalize(light.normal);
            if (lengthSq(n) <= 1e-12f) {
                return out;
            }
            LightingVec3 t{};
            LightingVec3 b{};
            buildOrthonormalBasis(n, t, b);

            const float r = light.radius * std::sqrt(su1);
            const float phi = kTwoPi * su2;
            const LightingVec3 lightPos = light.position + (r * std::cos(phi)) * t + (r * std::sin(phi)) * b;

            const LightingVec3 delta = lightPos - hit.position;
            const float distSq = lengthSq(delta);
            if (distSq <= 1e-12f) {
                return out;
            }
            const float dist = std::sqrt(distSq);
            out.wi = delta / dist;
            out.distance = dist;

            float cosLight = dot(n, -out.wi);
            if (light.twoSided) {
                cosLight = std::abs(cosLight);
            }
            if (cosLight <= 1e-6f) {
                return out;
            }

            const float pdfSolidAngle = distSq / (cosLight * area);
            out.pdf = discretePdf * pdfSolidAngle;
            out.li = light.emission;
            out.valid = std::isfinite(out.pdf) && out.pdf > 0.0f;
            return out;
        }
        case LightKind::QuadArea:
        case LightKind::EmissiveVoxelFace: {
            const float area = light.surfaceArea();
            if (area <= 1e-12f) {
                return out;
            }
            const LightingVec3 t = normalize(light.tangent);
            const LightingVec3 b = normalize(light.bitangent);
            const LightingVec3 n = (lengthSq(light.normal) > 1e-12f)
                ? normalize(light.normal)
                : normalize(cross(t, b));
            if (lengthSq(n) <= 1e-12f) {
                return out;
            }

            const LightingVec3 lightPos = light.position
                + ((su1 - 0.5f) * light.width) * t
                + ((su2 - 0.5f) * light.height) * b;

            const LightingVec3 delta = lightPos - hit.position;
            const float distSq = lengthSq(delta);
            if (distSq <= 1e-12f) {
                return out;
            }
            const float dist = std::sqrt(distSq);
            out.wi = delta / dist;
            out.distance = dist;

            float cosLight = dot(n, -out.wi);
            if (light.twoSided) {
                cosLight = std::abs(cosLight);
            }
            if (cosLight <= 1e-6f) {
                return out;
            }

            const float pdfSolidAngle = distSq / (cosLight * area);
            out.pdf = discretePdf * pdfSolidAngle;
            out.li = light.emission;
            out.valid = std::isfinite(out.pdf) && out.pdf > 0.0f;
            return out;
        }
        case LightKind::EmissiveTriangle: {
            const LightingVec3 crossEdge = cross(light.tangent, light.bitangent);
            const float area = 0.5f * length(crossEdge);
            if (area <= 1e-12f) {
                return out;
            }
            const LightingVec3 n = (lengthSq(light.normal) > 1e-12f)
                ? normalize(light.normal)
                : normalize(crossEdge);

            const float s = std::sqrt(su1);
            const float b1 = 1.0f - s;
            const float b2 = su2 * s;
            const LightingVec3 lightPos = light.position + b1 * light.tangent + b2 * light.bitangent;

            const LightingVec3 delta = lightPos - hit.position;
            const float distSq = lengthSq(delta);
            if (distSq <= 1e-12f) {
                return out;
            }
            const float dist = std::sqrt(distSq);
            out.wi = delta / dist;
            out.distance = dist;

            float cosLight = dot(n, -out.wi);
            if (light.twoSided) {
                cosLight = std::abs(cosLight);
            }
            if (cosLight <= 1e-6f) {
                return out;
            }

            const float pdfSolidAngle = distSq / (cosLight * area);
            out.pdf = discretePdf * pdfSolidAngle;
            out.li = light.emission;
            out.valid = std::isfinite(out.pdf) && out.pdf > 0.0f;
            return out;
        }
    }
    return out;
}

float powerHeuristic(float pdfA, float pdfB, float beta) noexcept {
    if (!std::isfinite(pdfA) || pdfA <= 0.0f) {
        return 0.0f;
    }
    if (!std::isfinite(pdfB) || pdfB <= 0.0f) {
        return 1.0f;
    }
    const float a = std::pow(pdfA, beta);
    const float b = std::pow(pdfB, beta);
    const float denom = a + b;
    if (denom <= 0.0f || !std::isfinite(denom)) {
        return 0.0f;
    }
    return a / denom;
}

std::uint64_t stableSampleSeed(
    std::uint32_t regionId,
    std::uint64_t generation,
    std::uint64_t pixelOrHitId,
    std::uint32_t sampleIndex) noexcept {
    SplitMix64 mixer(0x9e3779b97f4a7c15ULL ^ static_cast<std::uint64_t>(regionId));
    std::uint64_t acc = mixer.nextU64() ^ generation;
    mixer = SplitMix64(acc);
    acc = mixer.nextU64() ^ pixelOrHitId;
    mixer = SplitMix64(acc);
    acc = mixer.nextU64() ^ static_cast<std::uint64_t>(sampleIndex);
    mixer = SplitMix64(acc);
    return mixer.nextU64();
}

NeeSampleResult evaluateOneSampleNee(
    const ActiveLightSnapshot& snapshot,
    const AliasTable& table,
    std::uint64_t tableGeneration,
    const SurfaceHit& hit,
    std::uint64_t seed,
    const VisibilityCallback& isVisible) {
    NeeSampleResult result;
    if (snapshot.generation != tableGeneration) {
        result.staleGeneration = true;
        return result;
    }
    if (snapshot.lights.empty() || table.size() != snapshot.lights.size()) {
        return result;
    }

    SplitMix64 rng(seed);
    const float uSelect = rng.nextFloat01();
    const float u1 = rng.nextFloat01();
    const float u2 = rng.nextFloat01();

    const auto [lightIndex, discretePdf] = table.sample(uSelect);
    if (lightIndex >= snapshot.lights.size() || discretePdf <= 0.0f) {
        return result;
    }

    const LightRecord& light = snapshot.lights[lightIndex];
    const LightSample sample = sampleLightLi(light, lightIndex, discretePdf, hit, u1, u2);
    result.lightId = light.id;
    result.pdf = sample.pdf;

    if (!sample.valid || sample.pdf <= 0.0f) {
        return result;
    }

    const LightingVec3 hitNormal = normalize(hit.normal);
    const float cosHit = dot(hitNormal, sample.wi);
    if (cosHit <= 0.0f) {
        result.valid = true;
        return result;
    }

    if (isVisible && !isVisible(hit.position, sample.wi, sample.distance)) {
        result.valid = true;
        return result;
    }

    const LinearRgb brdf = hit.albedo * kInvPi;
    result.contribution = brdf * sample.li * (cosHit / sample.pdf);
    result.valid = true;
    return result;
}

}  // namespace dve::render
