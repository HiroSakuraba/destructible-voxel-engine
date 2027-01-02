// src/ground_fields.cpp
#include "dve/ground_fields.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>

#include "ground_hl.hpp"

namespace dve {
namespace {
namespace hl = ground_hl;

// Integer rates, Q16 per second; they are the one-text DVE_GROUND_* constants times 65535.
constexpr std::uint64_t kFilmGain = 3277U, kFilmDry = 728U, kSoakGain = 109U, kSoakDry = 18U;
constexpr std::uint64_t kTrafficRecoverPerHour = 2731U;   // a full lane fades in a day of world time
constexpr std::uint32_t kTrafficDeposit = 4096U;          // each step closes 1/16 of the gap to 1
constexpr float kSinkScaleMeters = 0.32F;                 // tile sink Q8: 1.25 mm per unit
constexpr float kRimScaleMeters = 0.04F;
constexpr float kRimWidthMeters = 0.03F;
constexpr std::uint16_t kNoTile = 0xFFFFU;

std::uint16_t q16(float v) { return static_cast<std::uint16_t>(std::lround(std::clamp(v, 0.0F, 1.0F) * 65535.0F)); }
float unq16(std::uint32_t v) { return static_cast<float>(v) / 65535.0F; }
std::uint8_t q8(float v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0F, 1.0F) * 255.0F)); }
BrickKey brick_of(Int3 v) { return {floor_div(v.x, kBrickDim), floor_div(v.y, kBrickDim), floor_div(v.z, kBrickDim)}; }
std::uint16_t local_of(Int3 v) {
    return static_cast<std::uint16_t>(floor_mod(v.x, kBrickDim) + kBrickDim * (floor_mod(v.y, kBrickDim) + kBrickDim * floor_mod(v.z, kBrickDim)));
}
Int3 voxel_of(BrickKey b, std::uint16_t l) {
    return {b.x * kBrickDim + l % 8, b.y * kBrickDim + (l / 8) % 8, b.z * kBrickDim + l / 64};
}
Int3 face_normal(std::uint8_t face) {
    static constexpr Int3 n[6]{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    return n[face < 6U ? face : 2U];
}
Int3 add(Int3 a, Int3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
float dist2(Float3 a, Float3 b) { const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return x * x + y * y + z * z; }
// The two in-plane axes of a face: u, v as indices 0 x, 1 y, 2 z.
void face_axes(std::uint8_t face, int& u, int& v) { if (face < 2U) { u = 2; v = 1; } else if (face < 4U) { u = 0; v = 2; } else { u = 0; v = 1; } }
float axis(Float3 p, int a) { return a == 0 ? p.x : a == 1 ? p.y : p.z; }
int axis(Int3 p, int a) { return a == 0 ? p.x : a == 1 ? p.y : p.z; }
std::uint16_t ramp(std::uint32_t value, std::uint32_t target, std::uint64_t up, std::uint64_t down) {
    if (target >= value) return static_cast<std::uint16_t>(value + std::min<std::uint64_t>(target - value, up));
    return static_cast<std::uint16_t>(value - std::min<std::uint64_t>(value - target, down));
}
bool present(const GroundPage& p, std::uint16_t local) { return ((p.present[local >> 6U] >> (local & 63U)) & 1U) != 0U; }
std::uint64_t fnv(std::uint64_t h, const void* data, std::size_t size) {
    const auto* b = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i) { h ^= b[i]; h *= 1099511628211ULL; }
    return h;
}
bool key_less(const GroundPageKey& a, const GroundPageKey& b) {
    if (a.objectId != b.objectId) return a.objectId < b.objectId;
    if (a.brick != b.brick) return a.brick < b.brick;
    return a.face < b.face;
}
} // namespace

std::size_t GroundPageKeyHash::operator()(const GroundPageKey& k) const noexcept {
    const auto lo = static_cast<std::uint32_t>(k.objectId), hi = static_cast<std::uint32_t>(k.objectId >> 32U);
    return hl::GroundHash(lo, hl::GroundPackXZ(k.brick.x, k.brick.z), hl::GroundPackYFace(k.brick.y, k.face) ^ hi);
}

GroundFields::GroundFields(GroundFieldSettings settings) : settings_(settings) {
    pages_.reserve(settings_.maximumPages);   // page indices stay valid; cells are found again after every touch
    tiles_.reserve(settings_.maximumTiles);
}

void GroundFields::set_weather(const GroundWorld& world, const GroundWeatherSegment& segment) {
    if (!weather_.empty() && segment.startSecond < weather_.back().startSecond) return; // the log only grows
    if (!weather_.empty()) {
        const auto& last = weather_.back();
        if (last.rain == segment.rain && last.snowfall == segment.snowfall &&
            last.airCelsius == segment.airCelsius && last.sun == segment.sun) return;
    }
    if (!weather_.empty() && segment.startSecond == weather_.back().startSecond) weather_.back() = segment;
    else weather_.push_back(segment);
    while (weather_.size() > settings_.maximumWeatherSegments) {
        // Checkpoint before pruning: a cell last advanced before the oldest segment ends has not
        // lived through it yet, so erasing the segment first would silently drop its rain/snow.
        // Advance every such cell to the next segment's start, then the segment can go.
        const std::uint64_t horizon = weather_.size() >= 2U ? weather_[1].startSecond : now_;
        for (GroundPage& page : pages_) {
            bool changed = false;
            for (GroundCell& c : page.cells) {
                if (c.lastSecond >= horizon) continue;
                advance_in_place(c, world.step_data(page.key.objectId, c.material), horizon);
                changed = true;
            }
            if (changed) page.gpuDirty = true;
        }
        weather_.erase(weather_.begin());
    }
}

// --- lazy aging: everything a cell would have lived through since it was last advanced -------
void GroundFields::advance_in_place(GroundCell& o, const StepData& step, std::uint64_t until) const {
    if (until <= o.lastSecond) return;
    // Difference of cumulative amounts preserves sub-unit changes across contacts.
    const auto recovered = [](std::uint64_t s) { return s * kTrafficRecoverPerHour / 3600U; };
    o.traffic = static_cast<std::uint16_t>(o.traffic - std::min<std::uint64_t>(o.traffic, recovered(until) - recovered(o.lastSecond)));
    std::uint64_t t = o.lastSecond;
    auto it = std::upper_bound(weather_.begin(), weather_.end(), t, [](std::uint64_t s, const GroundWeatherSegment& w) { return s < w.startSecond; });
    while (t < until) {
        GroundWeatherSegment seg{};                       // before the first entry: dry, mild
        std::uint64_t end = until;
        if (it != weather_.begin()) seg = *(it - 1);
        if (it != weather_.end()) end = std::min<std::uint64_t>(end, it->startSecond);
        const std::uint64_t T = end - t;   // closed form: any stretch costs O(1), so no step cap
        // Wet: film follows rain on open, snow-free ground; pores fill only while film lasts.
        const bool open = (o.flags & kGroundSheltered) == 0U && o.snowDepthMm == 0U;
        const std::uint32_t target = open ? seg.rain * 257U : 0U;
        const std::uint64_t dry = kFilmDry * (255U + seg.sun) / 255U;
        const std::uint32_t film0 = o.film;
        o.film = ramp(film0, target, T * kFilmGain, T * dry);
        const std::uint32_t pores = q16(step.porosity * (1.0F - 0.5F * unq16(o.compaction))); // packed paths drink less
        const std::uint64_t wetSeconds = target > 0U ? T : std::min<std::uint64_t>(T, (film0 + dry - 1U) / dry);
        o.soak = ramp(o.soak, pores, wetSeconds * kSoakGain, wetSeconds * kSoakDry);
        o.soak = ramp(o.soak, 0U, 0U, (T - wetSeconds) * kSoakDry);
        // Snow layer: falls when freezing, melts by degree-hours, changes state by what it lives through.
        const auto age = end - seg.startSecond;
        const auto prior = t - seg.startSecond;
        const auto fall = [&](std::uint64_t seconds) {
            return !(o.flags & kGroundSheltered) && seg.airCelsius <= 0
                ? std::uint64_t{seg.snowfall} * seconds * 100U / (255U * 3600U) : 0U;
        };
        const auto fresh = fall(age) - fall(prior);
        const auto clock = o.snowClock + (age / 600U - prior / 600U);
        const auto before = static_cast<SnowState>(o.snow);
        SnowState state = before;
        if (fresh > 0U) o.snowDepthMm = static_cast<std::uint16_t>(std::min<std::uint64_t>(65535U, o.snowDepthMm + fresh));
        if (seg.airCelsius > 0 && o.snowDepthMm > 0U) {
            const auto rate = static_cast<std::uint64_t>(seg.airCelsius) * (255U + seg.sun);
            const auto melt = age * rate / (255U * 2400U) - prior * rate / (255U * 2400U);
            o.snowDepthMm = static_cast<std::uint16_t>(o.snowDepthMm - std::min<std::uint64_t>(o.snowDepthMm, melt));
            if (age >= 600U && state != SnowState::NoSnow) state = SnowState::Wet;
        }
        if (fall(age) >= 10U && fresh > 0U) state = SnowState::Fresh;
        else if (state == SnowState::Wet && seg.airCelsius <= -1 && age >= 900U) state = SnowState::Icy;
        else if (state == SnowState::Fresh && seg.snowfall == 0U && clock >= 36U) state = SnowState::Settled;
        if (o.snowDepthMm == 0U) state = SnowState::NoSnow;
        else if (state == SnowState::NoSnow) state = SnowState::Settled;
        o.snowClock = state == before && fresh == 0U ? static_cast<std::uint8_t>(std::min<std::uint64_t>(255U, clock)) : 0U;
        o.snow = static_cast<std::uint8_t>(state);
        t = end;
        if (it != weather_.end() && t >= it->startSecond) ++it;
    }
    o.lastSecond = static_cast<std::uint32_t>(until);
}

GroundCell GroundFields::advanced(const GroundCell& c, const StepData& step) const {
    GroundCell o = c;
    advance_in_place(o, step);
    return o;
}

// --- storage ---------------------------------------------------------------------------------
std::optional<GroundFields::Located> GroundFields::find(const GroundCellKey& key) const {
    const auto it = index_.find(GroundPageKey{key.objectId, brick_of(key.voxel), key.face});
    if (it == index_.end()) return std::nullopt;
    const GroundPage& p = pages_[it->second];
    const std::uint16_t local = local_of(key.voxel);
    if (!present(p, local)) return std::nullopt;
    const auto at = std::lower_bound(p.cells.begin(), p.cells.end(), local, [](const GroundCell& c, std::uint16_t l) { return c.local < l; });
    return Located{it->second, static_cast<std::uint32_t>(at - p.cells.begin())};
}

bool GroundFields::still_ground(const GroundWorld& world, const GroundPage& p, const GroundCell& c) const {
    const Int3 v = voxel_of(p.key.brick, c.local);
    return world.material_at(p.key.objectId, v) == c.material &&
           world.material_at(p.key.objectId, add(v, face_normal(p.key.face))) == kAirMaterial;
}

void GroundFields::drop_page(std::uint32_t index) {
    GroundPage& p = pages_[index];
    for (const GroundCell& c : p.cells)
        if (c.tile != kNoTile) { freeTiles_.push_back(c.tile); --tilesUsed_; }
    cellCount_ -= p.cells.size();
    index_.erase(p.key);
    p = GroundPage{};
    freePages_.push_back(index);
}

bool GroundFields::evict_oldest() {
    std::optional<std::uint32_t> oldest;
    for (const auto& [key, index] : index_) {
        const GroundPage& p = pages_[index];
        if (std::any_of(p.cells.begin(), p.cells.end(), [](const GroundCell& c) {
            return (c.flags & kGroundSeeded) != 0;
        })) continue;
        if (p.lastTouch >= now_) continue;                 // never evict what this second wrote
        if (!oldest || p.lastTouch < pages_[*oldest].lastTouch ||
            (p.lastTouch == pages_[*oldest].lastTouch && key_less(p.key, pages_[*oldest].key))) oldest = index;
    }
    if (!oldest) return false;
    drop_page(*oldest);
    return true;
}

std::optional<GroundFields::Located> GroundFields::touch(const GroundWorld& world, const GroundCellKey& key, Float3 worldHint) {
    if (const auto found = find(key)) {
        auto& page = pages_[found->page];
        if (still_ground(world, page, page.cells[found->slot])) return found;
        page.suspect = true;
        validate(world, page);
    }
    const MaterialId material = world.material_at(key.objectId, key.voxel);
    if (material == kAirMaterial || world.material_at(key.objectId, add(key.voxel, face_normal(key.face))) != kAirMaterial) return std::nullopt;
    if (cellCount_ >= settings_.maximumCells && !evict_oldest()) return std::nullopt;
    const GroundPageKey pageKey{key.objectId, brick_of(key.voxel), key.face};
    auto it = index_.find(pageKey);
    if (it == index_.end()) {
        if (index_.size() >= settings_.maximumPages && !evict_oldest()) return std::nullopt;
        std::uint32_t index;
        if (!freePages_.empty()) { index = freePages_.back(); freePages_.pop_back(); }
        else { index = static_cast<std::uint32_t>(pages_.size()); pages_.emplace_back(); }
        GroundPage& p = pages_[index];
        p.key = pageKey;
        p.stamp = world.brick_stamp(key.objectId, pageKey.brick);
        p.aboveStamp = world.brick_stamp(key.objectId, brick_of(add(key.voxel, face_normal(key.face))));
        it = index_.emplace(pageKey, index).first;
    }
    GroundPage& p = pages_[it->second];
    GroundCell c;
    c.local = local_of(key.voxel);
    c.material = material;
    c.flags = world.sheltered(key.objectId, key.voxel) ? kGroundSheltered : 0U;
    c.snowDepthMm = static_cast<std::uint16_t>(std::clamp(world.authored_snow_meters(key.objectId, key.voxel) * 1000.0F, 0.0F, 65535.0F));
    c.snow = static_cast<std::uint8_t>(c.snowDepthMm > 0U ? SnowState::Settled : SnowState::NoSnow);
    // New contacts inherit the rain and snow since weather recording began.
    c.lastSecond = static_cast<std::uint32_t>(weather_.empty() ? now_ : weather_.front().startSecond);
    advance_in_place(c, world.step_data(key.objectId, material));
    const auto at = std::lower_bound(p.cells.begin(), p.cells.end(), c.local, [](const GroundCell& a, std::uint16_t l) { return a.local < l; });
    const auto slot = static_cast<std::uint32_t>(at - p.cells.begin());
    p.cells.insert(at, c);
    p.present[c.local >> 6U] |= std::uint64_t{1} << (c.local & 63U);
    p.worldCenter = worldHint;
    p.lastTouch = static_cast<std::uint32_t>(now_);
    p.gpuDirty = true;
    ++cellCount_;
    return Located{it->second, slot};
}

std::uint16_t GroundFields::take_tile() {
    if (!freeTiles_.empty()) { const std::uint16_t t = freeTiles_.back(); freeTiles_.pop_back(); tiles_[t] = GroundTile{}; ++tilesUsed_; return t; }
    if (tiles_.size() >= settings_.maximumTiles || tiles_.size() >= kNoTile) return kNoTile;
    tiles_.emplace_back(); ++tilesUsed_;
    return static_cast<std::uint16_t>(tiles_.size() - 1U);
}

// --- validation: destruction invalidates by identity ------------------------------------------
void GroundFields::validate(const GroundWorld& world, GroundPage& p) {
    const std::uint32_t stamp = world.brick_stamp(p.key.objectId, p.key.brick);
    const Int3 lookInto = face_normal(p.key.face);
    const BrickKey aboveBrick{p.key.brick.x + lookInto.x, p.key.brick.y + lookInto.y, p.key.brick.z + lookInto.z};
    const std::uint32_t above = world.brick_stamp(p.key.objectId, aboveBrick);
    if (stamp == p.stamp && above == p.aboveStamp && !p.suspect) return;
    p.drainage.reset();
    const std::size_t before = p.cells.size();
    std::vector<GroundCell> kept;
    kept.reserve(before);
    p.present = {};
    for (GroundCell& c : p.cells) {
        if (stamp == 0U || !still_ground(world, p, c)) { if (c.tile != kNoTile) { freeTiles_.push_back(c.tile); --tilesUsed_; } continue; }
        if (p.suspect) { // shelter may have been built or blown away
            const bool sheltered = world.sheltered(p.key.objectId, voxel_of(p.key.brick, c.local));
            c.flags = static_cast<std::uint8_t>(sheltered ? (c.flags | kGroundSheltered) : (c.flags & ~kGroundSheltered));
        }
        p.present[c.local >> 6U] |= std::uint64_t{1} << (c.local & 63U);
        kept.push_back(c);
    }
    cellCount_ -= before - kept.size();
    p.cells = std::move(kept);
    p.stamp = stamp; p.aboveStamp = above; p.suspect = false; p.gpuDirty = true;
}

void GroundFields::on_damage(std::uint64_t, Float3 worldCenter, float radiusMeters) {
    const float reach = (radiusMeters + 2.0F) * (radiusMeters + 2.0F);   // any object: roofs over other objects' ground too
    for (const auto& [key, index] : index_)
        if (dist2(pages_[index].worldCenter, worldCenter) <= reach) pages_[index].suspect = true;
}

void GroundFields::remove_object(std::uint64_t objectId) {
    std::vector<std::uint32_t> doomed;
    for (const auto& [key, index] : index_) if (key.objectId == objectId) doomed.push_back(index);
    std::sort(doomed.begin(), doomed.end());
    for (const std::uint32_t index : doomed) drop_page(index);
}

void GroundFields::tick(const GroundWorld& world, std::span<const Float3> viewers) {
    std::vector<std::uint32_t> live;
    live.reserve(index_.size());
    for (const auto& [key, index] : index_) live.push_back(index);
    std::sort(live.begin(), live.end());                       // deterministic order, whatever the hash map does
    bool teleported = false;
    if (lastViewers_.size() == viewers.size())
        for (std::size_t i = 0; i < viewers.size(); ++i)
            teleported = teleported || dist2(viewers[i], lastViewers_[i]) > settings_.teleportMeters * settings_.teleportMeters;
    lastViewers_.assign(viewers.begin(), viewers.end());
    const float retire = settings_.retireMeters * settings_.retireMeters;
    for (const std::uint32_t index : live) {
        GroundPage& p = pages_[index];
        validate(world, p);
        const bool seeded = std::any_of(p.cells.begin(), p.cells.end(), [](const GroundCell& c) { return (c.flags & kGroundSeeded) != 0U; });
        bool far = !viewers.empty();
        for (const Float3 v : viewers) far = far && dist2(v, p.worldCenter) > retire;
        if (p.cells.empty() || (!seeded && (far || teleported))) drop_page(index);
    }
}

// --- writes ----------------------------------------------------------------------------------
void GroundFields::track_surface(const GroundWorld& world, const GroundSample& s, int seam) {
    if (!s.hit) return;
    const auto at = touch(world, s.cell, s.position);
    if (at && seam >= 0) {
        auto& flags = pages_[at->page].cells[at->slot].flags;
        flags = static_cast<std::uint8_t>((flags & 7U) | (std::min(seam,31) << 3));
    }
}

void GroundFields::seed_traffic(const GroundWorld& world, const GroundCellKey& key, float traffic) {
    const auto at = touch(world, key, Float3{});
    if (!at) return;
    GroundCell& c = pages_[at->page].cells[at->slot];
    advance_in_place(c, world.step_data(key.objectId, c.material));
    c.traffic = std::max(c.traffic, q16(traffic));
    c.flags |= kGroundSeeded;
}

void GroundFields::deposit_step(const GroundWorld& world, const GroundSample& s, const GroundStep& step) {
    if (!s.hit) return;
    const auto at = touch(world, s.cell, s.position);
    if (!at) return;
    {
        GroundPage& p = pages_[at->page];
        GroundCell& c = p.cells[at->slot];
        advance_in_place(c, s.step);
        c.traffic = static_cast<std::uint16_t>(c.traffic + ((65535U - c.traffic) * kTrafficDeposit >> 16U));
        // Heading, angle-doubled so opposite directions agree (a lane walked both ways is one lane)
        int u = 0, v = 2; face_axes(s.cell.face, u, v);
        const auto origin = world.to_voxel_space(s.cell.objectId, step.worldPosition);
        const Float3 forward{step.worldPosition.x + step.heading.x, step.worldPosition.y + step.heading.y,
                             step.worldPosition.z + step.heading.z};
        const auto ahead = world.to_voxel_space(s.cell.objectId, forward);
        const float hu = origin && ahead ? axis(*ahead, u) - axis(*origin, u) : 0.F;
        const float hv = origin && ahead ? axis(*ahead, v) - axis(*origin, v) : 0.F;
        const float len2 = hu * hu + hv * hv;
        if (len2 > 1.0e-8F) {
            const int c2 = static_cast<int>(std::lround((hu * hu - hv * hv) / len2 * 127.0F)), s2 = static_cast<int>(std::lround(2.0F * hu * hv / len2 * 127.0F));
            c.headX = static_cast<std::int8_t>(c.headX + (c2 - c.headX) / 8);
            c.headY = static_cast<std::int8_t>(c.headY + (s2 - c.headY) / 8);
        }
        p.lastTouch = static_cast<std::uint32_t>(now_); p.worldCenter = s.position; p.gpuDirty = true;
    }
    const auto found = find(s.cell);
    if (!found) return;
    const GroundCell& c = pages_[found->page].cells[found->slot];
    if (s.step.printable() || c.snowDepthMm > 0U) stamp(world, s, step);
}

// Alvarado et al. 2022 force -> stress -> plastic compression, rasterised into 8x8 texels per voxel
// face; displaced volume goes to a rim on unmarked texels only.
void GroundFields::stamp(const GroundWorld& world, const GroundSample& s, const GroundStep& step) {
    const auto centre = world.to_voxel_space(s.cell.objectId, step.worldPosition);
    const auto ahead = world.to_voxel_space(s.cell.objectId, Float3{step.worldPosition.x + step.heading.x, step.worldPosition.y + step.heading.y, step.worldPosition.z + step.heading.z});
    if (!centre || !ahead) return;
    const float vm = world.voxel_meters(s.cell.objectId);
    int u = 0, v = 2; face_axes(s.cell.face, u, v);
    float hu = axis(*ahead, u) - axis(*centre, u), hv = axis(*ahead, v) - axis(*centre, v);
    const float hl0 = std::sqrt(hu * hu + hv * hv);
    if (hl0 > 1.0e-6F) { hu /= hl0; hv /= hl0; } else { hu = 0.0F; hv = 1.0F; }
    const Float3 n = s.normal;
    const float into = -(step.worldVelocity.x * n.x + step.worldVelocity.y * n.y + step.worldVelocity.z * n.z);
    const float force = step.massKg * 9.81F * std::clamp(step.support, 0.0F, 1.0F) + step.massKg * std::max(into, 0.0F) / std::max(step.impactSeconds, 1.0e-3F);
    const float area = step.footLength * step.footWidth * 0.86F;   // rounded ends
    const float radius = step.footWidth * 0.5F, halfLong = step.footLength * 0.5F - radius;
    if (!(vm > 0.0F) || !(area > 0.0F) || !std::isfinite(force)) return;
    const int reach = static_cast<int>(std::clamp(std::ceil((std::max(step.footWidth,step.footLength) * 0.5F + kRimWidthMeters) / vm), 0.0F, 32.0F));
    struct Texel { GroundCellKey key; std::size_t index; float sdf; };
    std::vector<Texel> texels;
    std::vector<GroundCellKey> keys;
    for (int dv = -reach; dv <= reach; ++dv)
        for (int du = -reach; du <= reach; ++du) {
            // The ground under this column: the contact voxel's level, or one up or down (steps, slopes)
            for (const int dy : {0, 1, -1}) {
                Int3 voxel = s.cell.voxel;
                const Int3 normal = face_normal(s.cell.face);
                if (u == 0) voxel.x += du; else if (u == 1) voxel.y += du; else voxel.z += du;
                if (v == 0) voxel.x += dv; else if (v == 1) voxel.y += dv; else voxel.z += dv;
                voxel = add(voxel, Int3{normal.x * dy, normal.y * dy, normal.z * dy});
                const GroundCellKey key{s.cell.objectId, voxel, s.cell.face};
                if (world.material_at(key.objectId, voxel) == kAirMaterial || world.material_at(key.objectId, add(voxel, normal)) != kAirMaterial) continue;
                keys.push_back(key);
                break;
            }
        }
    // Pass 1: compression under the sole (only ever deeper), cell by cell.
    double displaced = 0.0;
    const float texelMeters = vm * 0.125F;
    for (const GroundCellKey& key : keys) {
        const auto at = touch(world, key, s.position);
        if (!at) continue;
        GroundCell& c = pages_[at->page].cells[at->slot];
        const StepData& data = world.step_data(key.objectId, c.material);
        advance_in_place(c, data);
        const bool snowy = c.snowDepthMm > 0U;
        if (!snowy && !data.printable()) continue;
        const StepData& snow = step_data_default(StepKind::Snow);
        const float young = snowy ? snow.youngModulusPa * hl::GroundSnowStiffness(c.snow) : data.youngModulusPa * hl::GroundSoakSoftening(unq16(c.soak));
        const float loose = snowy ? static_cast<float>(c.snowDepthMm) * 0.001F : data.looseDepthMeters;
        const float depth = hl::GroundPrintDepth(force, area, young, loose);
        if (c.tile == kNoTile) { c.tile = take_tile(); if (c.tile == kNoTile) continue; }
        GroundTile& tile = tiles_[c.tile];
        bool pressed = false;
        for (std::size_t i = 0; i < 64U; ++i) {
            const float pu = (static_cast<float>(axis(key.voxel, u)) + (static_cast<float>(i % 8) + 0.5F) * 0.125F - axis(*centre, u)) * vm;
            const float pv = (static_cast<float>(axis(key.voxel, v)) + (static_cast<float>(i / 8) + 0.5F) * 0.125F - axis(*centre, v)) * vm;
            const float along = pu * hu + pv * hv, across = -pu * hv + pv * hu;
            const float qa = std::abs(along) - halfLong, qc = std::abs(across);
            float sdf = std::sqrt(std::max(qa, 0.0F) * std::max(qa, 0.0F) + qc * qc) - radius;
            if (step.drag) {
                // A flat skidding edge sweeps a continuous trough without tire lugs.
                sdf=std::max(qc-radius,std::abs(along)-step.footLength*.5F);
            } else if (step.tire) {
                // Anchor chevrons in terrain coordinates so successive wheel samples agree.
                const float run = along + vm*(axis(*centre,u)*hu + axis(*centre,v)*hv);
                const float lug = std::abs(std::remainder(run + qc*0.55F, 0.095F));
                sdf = std::max({qc-radius, std::abs(along)-step.footLength*0.5F,
                                std::min(0.014F-lug, std::abs(qc-radius*0.72F)-0.012F)});
            }
            if (sdf < 0.0F) {
                const std::uint8_t next = q8(depth / kSinkScaleMeters);
                if (next > tile.sink[i]) { displaced += (next - tile.sink[i]) / 255.0 * kSinkScaleMeters * texelMeters * texelMeters; tile.sink[i] = next; }
                pressed = true;
            } else if (sdf < kRimWidthMeters && tile.sink[i] == 0U && tile.rim[i] == 0U) {
                texels.push_back(Texel{key, i, sdf});
            }
        }
        if (pressed) {
            c.flags |= kGroundPrinted;
            c.compaction = static_cast<std::uint16_t>(c.compaction + ((65535U - c.compaction) >> 2U));
            const auto state = static_cast<SnowState>(c.snow);
            if ((state == SnowState::Fresh || state == SnowState::Settled) && (depth > 0.15F * loose || c.compaction > q16(0.4F))) c.snow = static_cast<std::uint8_t>(SnowState::Compacted);
            if (state == SnowState::Wet && c.traffic > q16(0.7F)) c.snow = static_cast<std::uint8_t>(SnowState::Churned);
            pages_[at->page].gpuDirty = true;
        }
    }
    // Pass 2: the displaced volume times 2 nu rises as a rim, never on an existing print or rim.
    // Found again by key: inserting cells in pass 1 moves slots. Eviction skips pages written this second.
    if (texels.empty() || displaced <= 0.0) return;
    const StepData& base = s.step.printable() ? s.step : step_data_default(StepKind::Snow);
    const double rimVolume = displaced * std::clamp(2.0F * base.poisson, 0.0F, 1.0F);
    const float height = static_cast<float>(rimVolume / (static_cast<double>(texels.size()) * texelMeters * texelMeters));
    for (const Texel& t : texels) {
        const auto at = find(t.key);
        if (!at) continue;
        const GroundCell& c = pages_[at->page].cells[at->slot];
        if (c.tile == kNoTile) continue;
        GroundTile& tile = tiles_[c.tile];
        if (tile.sink[t.index] == 0U) tile.rim[t.index] = std::max(tile.rim[t.index], q8(height * (1.0F - t.sdf / kRimWidthMeters) * 2.0F / kRimScaleMeters));
    }
}

// --- reads -----------------------------------------------------------------------------------
std::optional<GroundCell> GroundFields::cell(const GroundWorld& world, const GroundCellKey& key) const {
    const auto at = find(key);
    if (!at) return std::nullopt;
    const GroundPage& p = pages_[at->page];
    const GroundCell& c = p.cells[at->slot];
    if (!still_ground(world, p, c)) return std::nullopt;    // dug away since: reads as bare, tick() drops it
    return advanced(c, world.step_data(key.objectId, c.material));
}

namespace {
// A two-brick apron lets water spill across page boundaries. Only retain the
// 64 surface profiles, so animated water levels need no additional floods.
float standing_water(const GroundWorld& world, const GroundPage& page, Int3 v, float film) {
    if (page.key.face != 2 || film <= 0.0F) return 0.0F;
    const Int3 origin = voxel_of(page.key.brick, 0);
    if (!page.drainage) {
        constexpr int apron = 2 * kBrickDim;
        constexpr int width = kBrickDim + 2 * apron;
        const auto grid = build_puddle_grid(world, page.key.objectId, {origin.x-apron,0,origin.z-apron},
                                             width,width,origin.y-4,origin.y+11);
        const auto basins = find_puddle_basins(grid);
        // Clang + libstdc++ rejects optional<array<T,N>>::emplace() because
        // is_constructible_v<array<T,N>> is false in this standard library.
        page.drainage = std::array<GroundPage::Drainage, 64>{};
        auto& columns = *page.drainage;
        for (int z = 0; z < 8; ++z) {
            for (int x = 0; x < 8; ++x) {
                const int column = (z+apron)*width + x+apron;
                const auto label = basins.label[column];
                if (!label) continue;
                const auto& basin = basins.basins[label-1];
                columns[z*8+x] = {static_cast<std::int8_t>(grid.top[column]-origin.y),
                                  static_cast<std::int8_t>(basin.bottom-origin.y),
                                  static_cast<std::int8_t>(basin.spill-origin.y)};
            }
        }
    }
    const auto& profile = (*page.drainage)[(v.z-origin.z)*8 + v.x-origin.x];
    if (profile.top != v.y-origin.y+1) return 0.0F;
    const float level = profile.bottom + film * (profile.spill-profile.bottom);
    return std::max(0.0F, level-profile.top) * world.voxel_meters(page.key.objectId);
}
} // namespace

void GroundFields::fill_sample(const GroundWorld& world, GroundSample& s, Float3 probe) const {
    auto c = cell(world, s.cell);
    if (!c) {
        s.snowDepthMeters = world.authored_snow_meters(s.cell.objectId, s.cell.voxel);
        if (weather_.empty()) return;
        GroundCell fresh;
        fresh.lastSecond = static_cast<std::uint32_t>(weather_.front().startSecond);
        fresh.snowDepthMm = static_cast<std::uint16_t>(std::clamp(s.snowDepthMeters * 1000.F, 0.F, 65535.F));
        if (world.sheltered(s.cell.objectId, s.cell.voxel)) fresh.flags |= kGroundSheltered;
        c = advanced(fresh, s.step);
    }
    s.film = unq16(c->film); s.soak = unq16(c->soak);
    s.traffic = unq16(c->traffic); s.compaction = unq16(c->compaction);
    s.headingCos2 = static_cast<float>(c->headX) / 127.0F; s.headingSin2 = static_cast<float>(c->headY) / 127.0F;
    s.snow = static_cast<SnowState>(c->snow); s.snowDepthMeters = static_cast<float>(c->snowDepthMm) * 0.001F;
    if (s.film > 0.0F && s.normal.y > 0.999F) {
        const GroundPageKey key{s.cell.objectId, brick_of(s.cell.voxel), s.cell.face};
        const auto page = index_.find(key);
        GroundPage temporary;
        temporary.key = key;
        s.puddleMeters = standing_water(world, page == index_.end() ? temporary : pages_[page->second],
                                        s.cell.voxel, s.film);
    }
    s.wet = hl::GroundWetAudio(hl::GroundWet{s.film, s.soak}, s.puddleMeters);
    if (c->tile == kNoTile) return;
    const auto local = world.to_voxel_space(s.cell.objectId, probe);
    if (!local) return;
    int u = 0, v = 2; face_axes(s.cell.face, u, v);
    const int iu = std::clamp(static_cast<int>((axis(*local, u) - static_cast<float>(axis(s.cell.voxel, u))) * 8.0F), 0, 7);
    const int iv = std::clamp(static_cast<int>((axis(*local, v) - static_cast<float>(axis(s.cell.voxel, v))) * 8.0F), 0, 7);
    s.sinkMeters = tiles_[c->tile].sink[static_cast<std::size_t>(iu + 8 * iv)] / 255.0F * kSinkScaleMeters;
}

// --- GPU mirror and hashing ------------------------------------------------------------------
void GroundFields::build_gpu_mirror(const GroundWorld& world, GroundGpuMirror& m) const {
    std::uint32_t size = 1U;
    while (size < std::max<std::size_t>(16U, index_.size() * 2U)) size <<= 1U;
    m.table.assign(size, {0U, 0U, 0U, 0U});
    m.pages.clear(); m.cells.clear(); m.tiles.clear();
    std::vector<std::uint32_t> live;
    for (const auto& [key, index] : index_) live.push_back(index);
    std::sort(live.begin(), live.end(), [&](std::uint32_t a, std::uint32_t b) { return key_less(pages_[a].key, pages_[b].key); });
    for (const std::uint32_t index : live) {
        const GroundPage& p = pages_[index];
        // The packed shader key has signed 16/14/16-bit brick coordinates.
        const auto b = p.key.brick;
        if (b.x < -32768 || b.x > 32767 || b.y < -8192 || b.y > 8191 || b.z < -32768 || b.z > 32767) continue;
        const auto lo = static_cast<std::uint32_t>(p.key.objectId), hi = static_cast<std::uint32_t>(p.key.objectId >> 32U);
        const std::uint32_t xz = hl::GroundPackXZ(p.key.brick.x, p.key.brick.z), yf = hl::GroundPackYFace(p.key.brick.y, p.key.face);
        const auto slot = static_cast<std::uint32_t>(m.pages.size() / 5U);
        std::uint32_t h = hl::GroundHash(lo, xz, yf ^ hi) & (size - 1U);
        bool placed = false;
        for (std::uint32_t probe = 0; probe < kGroundProbe && !placed; ++probe, h = (h + 1U) & (size - 1U))
            if (m.table[h][3] == 0U) { m.table[h] = {lo, hi, xz, yf | ((slot + 1U) << 17U)}; placed = true; }
        if (!placed) continue;                                   // reads as bare ground on the GPU; counted by tests
        m.pages.push_back({static_cast<std::uint32_t>(m.cells.size()), static_cast<std::uint32_t>(p.cells.size()), p.stamp, 0U});
        for (std::size_t q = 0; q < 4U; ++q)
            m.pages.push_back({static_cast<std::uint32_t>(p.present[2 * q]), static_cast<std::uint32_t>(p.present[2 * q] >> 32U),
                               static_cast<std::uint32_t>(p.present[2 * q + 1]), static_cast<std::uint32_t>(p.present[2 * q + 1] >> 32U)});
        for (const GroundCell& raw : p.cells) {
            const GroundCell c = advanced(raw, world.step_data(p.key.objectId, raw.material));
            std::uint32_t tile = 0xFFFFU;
            if (c.tile != kNoTile) {
                tile = static_cast<std::uint32_t>(m.tiles.size() / 8U);
                const auto first = m.tiles.size();
                m.tiles.resize(first + 8);
                std::memcpy(m.tiles[first].data(), tiles_[c.tile].sink.data(), 64U);
                std::memcpy(m.tiles[first+4].data(), tiles_[c.tile].rim.data(), 64U);
            }
            m.cells.push_back({static_cast<std::uint32_t>(c.traffic >> 8U) | static_cast<std::uint32_t>(c.film >> 8U) << 8U | static_cast<std::uint32_t>(c.soak >> 8U) << 16U | static_cast<std::uint32_t>(c.compaction >> 8U) << 24U,
                               static_cast<std::uint32_t>(static_cast<std::uint8_t>(c.headX)) | static_cast<std::uint32_t>(static_cast<std::uint8_t>(c.headY)) << 8U | static_cast<std::uint32_t>(c.snow) << 16U | std::min<std::uint32_t>(c.snowDepthMm / 4U, 255U) << 24U,
                               tile | static_cast<std::uint32_t>(c.flags) << 16U | static_cast<std::uint32_t>(world.step_data(p.key.objectId,c.material).kind) << 24U,
                               std::bit_cast<std::uint32_t>(standing_water(world, p, voxel_of(p.key.brick, c.local), unq16(c.film)))});
        }
    }
}

std::uint64_t GroundFields::state_hash() const {
    std::vector<std::uint32_t> live;
    for (const auto& [key, index] : index_) live.push_back(index);
    std::sort(live.begin(), live.end(), [&](std::uint32_t a, std::uint32_t b) { return key_less(pages_[a].key, pages_[b].key); });
    std::uint64_t h = 1469598103934665603ULL;
    for (const std::uint32_t index : live) {
        const GroundPage& p = pages_[index];
        h = fnv(h, &p.key.objectId, 8U); h = fnv(h, &p.key.brick, sizeof(BrickKey)); h = fnv(h, &p.key.face, 1U);
        for (GroundCell c : p.cells) {
            const std::uint16_t tile = c.tile; c.tile = 0U;      // tile slots depend on allocation order; contents do not
            h = fnv(h, &c, sizeof(GroundCell));
            if (tile != kNoTile) h = fnv(h, &tiles_[tile], sizeof(GroundTile));
        }
    }
    return h;
}

} // namespace dve
