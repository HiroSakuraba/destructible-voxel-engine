// tests/test_ground_fields.cpp — DVE test style: require() + run(), one executable.
#include "dve/ground_fields.hpp"
#include "dve/ground_query.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "../src/ground_hl.hpp"
#include "earth_mix_generated.hpp"

using namespace dve;
namespace hl = dve::ground_hl;
namespace {
void require(bool good, const std::string& what) { if (!good) throw std::runtime_error(what); }
bool near(float a, float b, float eps) { return std::abs(a - b) <= eps; }

// A voxel world small enough to reason about: objects of 10 cm voxels, rays straight down.
struct MockWorld final : GroundWorld {
    using Key = std::tuple<std::uint64_t, int, int, int>;
    std::map<Key, MaterialId> voxels;
    std::map<Key, std::uint32_t> generations;
    std::map<Key, float> snow;
    std::vector<StepData> materials{step_data_default(StepKind::Stone), step_data_default(StepKind::Stone), step_data_default(StepKind::Soil),
                                    step_data_default(StepKind::Sand), step_data_default(StepKind::Concrete)};
    float meters{0.1F};
    void set(std::uint64_t o, Int3 v, MaterialId m) {
        if (m == kAirMaterial) voxels.erase({o, v.x, v.y, v.z}); else voxels[{o, v.x, v.y, v.z}] = m;
        ++generations[{o, floor_div(v.x, 8), floor_div(v.y, 8), floor_div(v.z, 8)}];
    }
    void slab(std::uint64_t o, int x0, int x1, int y, int z0, int z1, MaterialId m) { for (int z = z0; z < z1; ++z) for (int x = x0; x < x1; ++x) set(o, {x, y, z}, m); }
    std::optional<Hit> ground_ray(Float3 origin, Float3 dir, float maxDistance) const override {
        if (!(dir.y < 0.0F)) return std::nullopt;
        const int x = static_cast<int>(std::floor(origin.x / meters)), z = static_cast<int>(std::floor(origin.z / meters));
        const int y0 = static_cast<int>(std::floor(origin.y / meters)), steps = static_cast<int>(maxDistance / meters) + 1;
        for (int y = y0; y > y0 - steps; --y)
            for (const auto& [key, m] : voxels)
                if (std::get<1>(key) == x && std::get<2>(key) == y && std::get<3>(key) == z)
                    return Hit{std::get<0>(key), {x, y, z}, {0, 1, 0}, {origin.x, static_cast<float>(y + 1) * meters, origin.z}, {0, 1, 0}, m};
        return std::nullopt;
    }
    MaterialId material_at(std::uint64_t o, Int3 v) const override { const auto it = voxels.find({o, v.x, v.y, v.z}); return it == voxels.end() ? kAirMaterial : it->second; }
    std::uint32_t brick_stamp(std::uint64_t o, BrickKey b) const override { const auto it = generations.find({o, b.x, b.y, b.z}); return it == generations.end() ? 0U : it->second + 1U; }
    std::optional<Float3> to_voxel_space(std::uint64_t, Float3 w) const override { return Float3{w.x / meters, w.y / meters, w.z / meters}; }
    float voxel_meters(std::uint64_t) const override { return meters; }
    const StepData& step_data(std::uint64_t, MaterialId m) const override { return materials[m < materials.size() ? m : 0U]; }
    bool sheltered(std::uint64_t o, Int3 v) const override { for (int y = v.y + 2; y < v.y + 64; ++y) if (material_at(o, {v.x, y, v.z}) != kAirMaterial) return true; return false; }
    float authored_snow_meters(std::uint64_t o, Int3 v) const override { const auto it = snow.find({o, v.x, v.y, v.z}); return it == snow.end() ? 0.0F : it->second; }
};
constexpr MaterialId kStone = 1, kSoil = 2, kSand = 3;

GroundSample probe(const MockWorld& w, const GroundFields* f, float x, float y, float z) { return ground_at(w, f, Float3{x, y, z}); }
GroundStep walker(float x, float y, float z, float mass = 75.0F) { GroundStep s; s.worldPosition = {x, y, z}; s.massKg = mass; s.worldVelocity = {0, -0.3F, 1.2F}; return s; }

void registry() {
    for (int k = 0; k < static_cast<int>(StepKind::Count); ++k) {
        const StepData& d = step_data_default(static_cast<StepKind>(k));
        require(static_cast<int>(d.kind) == k, "default table order");
        require(d.hardness >= 0.0F && d.hardness <= 1.0F && d.porosity >= 0.0F && d.porosity <= 1.0F, "default ranges");
    }
    require(std::size(kEarthRows) == 31U, "31 earth kinds in earth.cpp");
    std::map<std::string, StepKind> got;
    for (const EarthRow& e : kEarthRows) {
        const StepData d = step_data_from_soil(e.name, e.mix);
        require(d.porosity > 0.0F && d.porosity < 1.0F, std::string("porosity for ") + e.name);
        got[e.name] = d.kind;
    }
    require(got["asphalt"] == StepKind::Asphalt && got["chalk-bedrock"] == StepKind::Stone && got["builders-sand"] == StepKind::Sand, "earth names");
    require(got["black-mud"] == StepKind::Mud && got["river-mud"] == StepKind::Mud && got["crushed-stone"] == StepKind::Gravel, "earth mixes");
}

void flag_off_and_identity() {
    MockWorld w; w.slab(1, 0, 16, 0, 0, 16, kSoil);
    const GroundSample s = probe(w, nullptr, 0.55F, 0.5F, 0.55F);
    require(s.hit && s.cell.voxel == Int3{5, 0, 5} && s.cell.face == 2U && s.step.kind == StepKind::Soil, "identity");
    require(s.traffic == 0.0F && s.wet == 0.0F && s.sinkMeters == 0.0F && s.snow == SnowState::NoSnow, "flag off: authored defaults only");
}

void traffic_and_heading() {
    MockWorld w; w.slab(1, 0, 16, 0, 0, 16, kStone);
    GroundFields f;
    float last = 0.0F;
    for (int i = 0; i < 64; ++i) {
        GroundStep st = walker(0.55F, 0.1F, 0.55F); st.heading = (i % 2) ? Float3{0, 0, 1} : Float3{0, 0, -1};
        f.deposit_step(w, probe(w, &f, 0.55F, 0.5F, 0.55F), st);
        const float t = probe(w, &f, 0.55F, 0.5F, 0.55F).traffic;
        require(t >= last, "traffic only rises while walked"); last = t;
    }
    require(last > 0.95F && last <= 1.0F, "traffic saturates instead of blowing out");
    const GroundSample s = probe(w, &f, 0.55F, 0.5F, 0.55F);
    require(s.headingCos2 < -0.8F, "a lane walked both ways along z is one lane (angle doubling)");
    f.set_now(12U * 3600U);
    require(near(probe(w, &f, 0.55F, 0.5F, 0.55F).traffic, last - 0.5F, 0.02F), "half a day fades half the lane");
    f.set_now(48U * 3600U);
    require(probe(w, &f, 0.55F, 0.5F, 0.55F).traffic == 0.0F, "desire paths fade where nobody walks");
}

void destruction() {
    MockWorld w; w.slab(1, 0, 16, 7, 0, 16, kStone);      // ground on the top row of its bricks
    GroundFields f;
    for (int i = 0; i < 8; ++i) f.deposit_step(w, probe(w, &f, 0.55F, 1.5F, 0.55F), walker(0.55F, 0.8F, 0.55F));
    require(probe(w, &f, 0.55F, 1.5F, 0.55F).traffic > 0.3F, "worn");
    w.set(1, {5, 8, 5}, kStone);                            // build on it: that edits the brick ABOVE
    require(!f.cell(w, GroundCellKey{1, {5, 7, 5}, 2}).has_value(), "covered cell reads bare at once");
    f.tick(w, {});
    require(f.cell_count() == 0U, "tick drops the covered cell (above-brick stamp)");
    w.set(1, {5, 8, 5}, kAirMaterial);
    require(probe(w, &f, 0.55F, 1.5F, 0.55F).traffic == 0.0F, "uncovered ground starts fresh");
    for (int i = 0; i < 8; ++i) f.deposit_step(w, probe(w, &f, 0.55F, 1.5F, 0.55F), walker(0.55F, 0.8F, 0.55F));
    w.set(1, {5, 7, 5}, kAirMaterial); w.set(1, {5, 7, 5}, kStone); // dig and rebuild in fresh stone
    w.set(1, {5, 7, 5}, kSoil);                              // rebuilt in another material
    require(probe(w, &f, 0.55F, 1.5F, 0.55F).traffic == 0.0F, "rebuilt-in-other-material ground carries no wear");
    f.on_damage(1, {0.55F, 0.8F, 0.55F}, 0.5F); f.tick(w, {});
    f.remove_object(1);
    require(f.cell_count() == 0U && f.page_count() == 0U, "destroyed object leaves nothing");
}

void overhangs_and_floors() {
    MockWorld w; w.slab(1, 0, 16, 0, 0, 16, kStone); w.slab(1, 0, 16, 20, 0, 16, kStone);  // two storeys
    GroundFields f;
    f.set_weather(w, GroundWeatherSegment{0, 255, 0, 10, 0});
    for (int i = 0; i < 10; ++i) f.deposit_step(w, probe(w, &f, 0.55F, 2.5F, 0.55F), walker(0.55F, 2.1F, 0.55F));
    f.set_now(600U);
    const GroundSample upper = probe(w, &f, 0.55F, 2.5F, 0.55F), lower = probe(w, &f, 0.55F, 1.0F, 0.55F);
    require(upper.cell.voxel.y == 20 && lower.cell.voxel.y == 0, "same x,z, different keys");
    require(upper.traffic > 0.3F && lower.traffic == 0.0F, "walking upstairs does not wear the floor below");
    f.deposit_step(w, lower, walker(0.55F, 0.1F, 0.55F));
    require(probe(w, &f, 0.55F, 1.0F, 0.55F).film == 0.0F && probe(w, &f, 0.55F, 2.5F, 0.55F).film > 0.9F, "the roof keeps the lower floor dry");
}

void wetness() {
    MockWorld w; w.slab(1, 0, 4, 0, 0, 4, kSoil);
    GroundFields f;
    f.set_weather(w, GroundWeatherSegment{0, 255, 0, 10, 0});
    f.set_weather(w, GroundWeatherSegment{900, 0, 0, 10, 0});
    f.deposit_step(w, probe(w, &f, 0.15F, 0.5F, 0.15F), walker(0.15F, 0.1F, 0.15F));
    hl::GroundWet one{0.0F, 0.0F};
    const float porosity = w.materials[kSoil].porosity * (1.0F - 0.5F * probe(w, &f, 0.15F, 0.5F, 0.15F).compaction); // packed by the step
    for (std::uint32_t t = 60; t <= 3600; t += 60) {
        f.set_now(t);
        const GroundSample s = probe(w, &f, 0.15F, 0.5F, 0.15F);
        for (std::uint32_t k = 0; k < 60U; ++k) one = hl::GroundWetStep(one, (t - 60U + k) < 900U ? 1.0F : 0.0F, 1.0F, porosity, 1.0F);
        require(near(s.film, one.film, 0.02F) && near(s.soak, one.soak, 0.03F),
                "CPU closed form tracks the one-text step at t=" + std::to_string(t) + ": " + std::to_string(s.soak) + " vs " + std::to_string(one.soak));
        if (t == 120) require(s.film > 0.9F && s.soak < 0.25F, "film is quick, pores are slow");
        if (t == 1200) require(s.film < 0.01F && s.soak > 0.3F, "after the rain: surface dry, ground still dark");
    }
}

void snow_states() {
    MockWorld w; w.slab(1, 0, 4, 0, 0, 4, kStone);
    GroundFields f;
    f.set_weather(w, GroundWeatherSegment{0, 0, 255, -4, 0});           // 2 h of heavy snow
    f.set_weather(w, GroundWeatherSegment{7200, 0, 0, -4, 0});          // calm, frozen
    f.set_weather(w, GroundWeatherSegment{7200 + 8 * 3600, 0, 0, 3, 0}); // thaw for an hour
    f.set_weather(w, GroundWeatherSegment{7200 + 9 * 3600, 0, 0, -6, 0});// hard frost
    f.deposit_step(w, probe(w, &f, 0.15F, 0.5F, 0.15F), walker(0.15F, 0.1F, 0.15F));
    auto at = [&](std::uint64_t t) { f.set_now(t); return probe(w, &f, 0.15F, 0.5F, 0.15F); };
    const auto key = at(0).cell;
    auto advance = [&](std::uint64_t start, std::uint64_t stop) {
        for (auto t = start; t <= stop; t += 7) {
            f.set_now(t);
            f.seed_traffic(w, key, 0.0F);
        }
    };
    advance(0, 7200);
    require(std::abs(at(7200).snowDepthMeters - 0.2F) < 0.0001F, "short contacts preserve snowfall");
    require(at(7200).snow == SnowState::Fresh && at(7200).snowDepthMeters > 0.15F, "fresh snow");
    advance(7200, 7200 + 7 * 3600);
    require(at(7200 + 7 * 3600).snow == SnowState::Settled, "fresh settles after six calm hours");
    advance(7200 + 7 * 3600, 7200 + 9 * 3600);
    require(at(7200 + 9 * 3600).snow == SnowState::Wet, "thaw wets it");
    advance(7200 + 9 * 3600, 7200 + 11 * 3600);
    require(at(7200 + 11 * 3600).snow == SnowState::Icy, "frost turns wet snow to ice");
    const StepAudio a = step_audio_for(at(7200 + 11 * 3600), 0.7F, 0.6F);
    require(a.family == StepKind::Ice, "icy snow over stone sounds like ice, not stone");
}

void weather_prune_checkpoints_cells() {
    // Pruning the oldest weather segment must not drop snow an un-aged cell has not lived
    // through yet: a capped log and an uncapped one must agree on the cell afterwards.
    MockWorld w; w.slab(1, 0, 4, 0, 0, 4, kStone);
    GroundFieldSettings capped; capped.maximumWeatherSegments = 4;
    GroundFields pruned(capped), kept;
    for (GroundFields* f : {&pruned, &kept}) {
        f->set_weather(w, GroundWeatherSegment{0, 0, 255, -4, 0});      // 2 h of heavy snow
        f->deposit_step(w, probe(w, f, 0.15F, 0.5F, 0.15F), walker(0.15F, 0.1F, 0.15F));
        f->set_weather(w, GroundWeatherSegment{7200, 0, 0, -4, 0});     // calm, frozen
        f->set_weather(w, GroundWeatherSegment{7201, 0, 0, -4, 1});
        f->set_weather(w, GroundWeatherSegment{7202, 0, 0, -4, 2});
        f->set_weather(w, GroundWeatherSegment{7203, 0, 0, -4, 3});     // 5th segment: capped log prunes the snow
        f->set_now(7203);
    }
    const GroundSample a = probe(w, &pruned, 0.15F, 0.5F, 0.15F), b = probe(w, &kept, 0.15F, 0.5F, 0.15F);
    require(std::abs(a.snowDepthMeters - 0.2F) < 0.0001F, "pruned log keeps the snow it checkpointed: " + std::to_string(a.snowDepthMeters));
    require(a.snow == b.snow && a.snowDepthMeters == b.snowDepthMeters && a.film == b.film && a.soak == b.soak,
            "pruned and unpruned logs agree on the cell");
}

int printed_texels(const MockWorld& w, const GroundFields& f) {
    int n = 0;
    for (int x = 0; x < 16; ++x) for (int z = 0; z < 16; ++z)
        for (int i = 0; i < 64; ++i) {
            GroundSample s = ground_at(w, &f, Float3{x * 0.1F + (i % 8 + 0.5F) * 0.0125F, 0.5F, z * 0.1F + (i / 8 + 0.5F) * 0.0125F});
            n += s.sinkMeters > 0.0F ? 1 : 0;
        }
    return n;
}

void impressions() {
    MockWorld w; w.slab(1, 0, 16, 0, 0, 16, kSoil);
    GroundFields light, heavy;
    light.deposit_step(w, probe(w, &light, 0.8F, 0.5F, 0.8F), walker(0.8F, 0.1F, 0.8F, 60.0F));
    heavy.deposit_step(w, probe(w, &heavy, 0.8F, 0.5F, 0.8F), walker(0.8F, 0.1F, 0.8F, 120.0F));
    const float dl = probe(w, &light, 0.8F, 0.5F, 0.8F).sinkMeters, dh = probe(w, &heavy, 0.8F, 0.5F, 0.8F).sinkMeters;
    require(dl > 0.0F && dh > dl * 1.5F, "heavier walker sinks deeper: " + std::to_string(dl) + " " + std::to_string(dh));
    const int area = printed_texels(w, heavy);
    std::cout << "  soil print 60 kg " << dl * 1000.0F << " mm, 120 kg " << dh * 1000.0F << " mm, sole texels " << area << "\n";
    require(area >= 130 && area <= 200, "a 27x10 cm sole covers ~160 texels of 1.25 cm: " + std::to_string(area));
    heavy.deposit_step(w, probe(w, &heavy, 0.8F, 0.5F, 0.8F), walker(0.8F, 0.1F, 0.8F, 40.0F));
    require(probe(w, &heavy, 0.8F, 0.5F, 0.8F).sinkMeters == dh, "plastic: a lighter step never raises a print");
    // Snow: deep and soft when fresh, barely a mark when icy; never deeper than the layer.
    MockWorld s; s.slab(1, 0, 16, 0, 0, 16, kStone);
    for (int x = 0; x < 16; ++x) for (int z = 0; z < 16; ++z) s.snow[{1, x, 0, z}] = 0.20F;
    GroundFields fresh;
    fresh.set_weather(s, GroundWeatherSegment{0, 0, 255, -5, 0});
    fresh.set_now(3600);
    fresh.deposit_step(s, probe(s, &fresh, 0.8F, 0.5F, 0.8F), walker(0.8F, 0.1F, 0.8F));
    const GroundSample fs = probe(s, &fresh, 0.8F, 0.5F, 0.8F);
    std::cout << "  fresh snow (0.20 m) print " << fs.sinkMeters * 1000.0F << " mm\n";
    require(fs.snow == SnowState::Compacted, "a print compacts fresh snow under it");
    require(fs.sinkMeters > 0.03F && fs.sinkMeters <= fs.snowDepthMeters + 0.002F, "fresh snow prints deep, never past the layer: " + std::to_string(fs.sinkMeters));
}

void caps_and_determinism() {
    auto run = [](std::uint64_t& hash, std::size_t& peakCells, std::size_t& peakTiles) {
        MockWorld w; w.slab(1, 0, 96, 0, 0, 96, kSand);
        GroundFieldSettings settings; settings.maximumCells = 600; settings.maximumTiles = 300; settings.maximumPages = 64;
        GroundFields f(settings);
        peakCells = peakTiles = 0;
        for (int i = 0; i < 1500; ++i) {
            f.set_now(static_cast<std::uint64_t>(i));
            const float x = 0.3F + 0.6F * static_cast<float>(i % 15), z = 0.3F + 0.45F * static_cast<float>((i / 15) % 20);
            GroundStep st = walker(x, 0.1F, z); st.heading = {1, 0, 0};
            f.deposit_step(w, probe(w, &f, x, 0.5F, z), st);
            peakCells = std::max(peakCells, f.cell_count()); peakTiles = std::max(peakTiles, f.tile_count());
            if (i % 50 == 0) { const Float3 viewer{x, 1.7F, z}; f.tick(w, std::span<const Float3>(&viewer, 1)); }
        }
        hash = f.state_hash();
    };
    std::uint64_t a = 0, b = 0; std::size_t ca = 0, ta = 0, cb = 0, tb = 0;
    run(a, ca, ta); run(b, cb, tb);
    require(ca <= 600U && ta <= 300U, "memory never exceeds the caps under a long walk: " + std::to_string(ca) + " cells, " + std::to_string(ta) + " tiles");
    std::cout << "  long walk peak: " << ca << " cells, " << ta << " tiles (caps 600 / 300)\n";
    require(a == b, "same inputs, same state hash");
}

void gpu_mirror() {
    MockWorld w; w.slab(1, -24, 24, 0, -24, 24, kSoil); w.slab(7, 0, 8, 3, 0, 8, kStone);
    GroundFields f;
    for (int i = 0; i < 300; ++i) {
        const float x = -2.3F + 0.016F * static_cast<float>(i), z = -2.3F + 0.0151F * static_cast<float>(i * 7 % 300);
        f.deposit_step(w, probe(w, &f, x, 0.5F, z), walker(x, 0.1F, z));
    }
    GroundGpuMirror m;
    f.build_gpu_mirror(w, m);
    // Emulate the shader's probe (shaders/common/ground_lookup.hlsli) on the uploaded arrays.
    const auto size = static_cast<std::uint32_t>(m.table.size());
    std::size_t found = 0, cells = 0;
    for (int x = -24; x < 24; ++x) for (int z = -24; z < 24; ++z) {
        const Int3 v{x, 0, z};
        const auto cpu = f.cell(w, GroundCellKey{1, v, 2});
        if (!cpu) continue;
        ++cells;
        const BrickKey b{floor_div(v.x, 8), floor_div(v.y, 8), floor_div(v.z, 8)};
        const std::uint32_t xz = hl::GroundPackXZ(b.x, b.z), yf = hl::GroundPackYFace(b.y, 2U);
        std::uint32_t h = hl::GroundHash(1U, xz, yf ^ 0U) & (size - 1U);
        for (std::uint32_t p = 0; p < kGroundProbe; ++p, h = (h + 1U) & (size - 1U)) {
            const auto& e = m.table[h];
            if (e[3] == 0U) break;
            if (e[0] != 1U || e[1] != 0U || e[2] != xz || (e[3] & 0x1FFFFU) != yf) continue;
            const std::uint32_t page = (e[3] >> 17U) - 1U;
            const auto local = static_cast<std::uint32_t>(floor_mod(v.x, 8) + 8 * (floor_mod(v.y, 8) + 8 * floor_mod(v.z, 8)));
            std::uint32_t before = 0;
            for (std::uint32_t word = 0; word < 16U; ++word) {
                const std::uint32_t bits = m.pages[page * 5U + 1U + word / 4U][word % 4U];
                if (word < local / 32U) before += static_cast<std::uint32_t>(std::popcount(bits));
                else if (word == local / 32U) before += static_cast<std::uint32_t>(std::popcount(bits & ((1U << (local % 32U)) - 1U)));
            }
            const auto& c = m.cells[m.pages[page * 5U][0] + before];
            require((c[0] & 0xFFU) == (cpu->traffic >> 8U), "GPU cell matches CPU cell");
            ++found;
            break;
        }
    }
    std::cout << "  GPU mirror: " << found << "/" << cells << " cells reachable, table " << m.table.size() << " entries\n";
    require(cells > 50U && found == cells, "every CPU cell is reachable through the one-text hash: " + std::to_string(found) + "/" + std::to_string(cells));
}

void puddle_page_boundary() {
    MockWorld world;
    world.slab(1, -12, 28, 3, -16, 16, kSoil);
    for (int x = 5; x <= 15; ++x) for (int z = -5; z <= 5; ++z) {
        world.set(1, {x,3,z}, kAirMaterial);
        world.set(1, {x,2,z}, kSoil);
    }
    GroundFields fields;
    fields.set_weather(world, {0,255,0,8,0});
    fields.set_now(30);
    for (int x = 5; x <= 15; ++x) {
        const auto sample = probe(world, &fields, (x+0.5F)*0.1F, 0.6F, 0.05F);
        require(near(sample.puddleMeters,0.1F,0.001F), "a basin crossing a brick boundary stays level");
    }
}

void puddles() {
    MockWorld w; w.slab(1, 0, 20, 4, 0, 20, kSoil);
    for (int x = 6; x < 13; ++x) for (int z = 6; z < 13; ++z) w.set(1, {x, 4, z}, kAirMaterial);      // a pit one voxel deep
    for (int x = 6; x < 13; ++x) for (int z = 6; z < 13; ++z) w.set(1, {x, 3, z}, kSoil);
    w.set(1, {9, 3, 9}, kAirMaterial); w.set(1, {9, 2, 9}, kSoil);                                   // and a deeper hole inside
    PuddleGrid g = build_puddle_grid(w, 1, {0, 0, 0}, 20, 20, 0, 10);
    PuddleBasins b = find_puddle_basins(g);
    require(b.basins.size() == 1U && b.basins[0].bottom == 3 && b.basins[0].spill == 5, "one basin, bottom 3, spills at 5");
    GroundFields fields;
    fields.set_weather(w, {0,255,0,8,0});
    fields.set_now(30);
    const auto pool = probe(w, &fields, 0.95F, 0.55F, 0.95F);
    require(near(pool.puddleMeters,0.2F,0.001F), "rain fills an untouched depression");
    fields.track_surface(w, pool);
    GroundGpuMirror mirror;
    fields.build_gpu_mirror(w,mirror);
    require(mirror.cells.size() == 1 && near(std::bit_cast<float>(mirror.cells[0][3]),pool.puddleMeters,0.001F),
            "GPU water depth agrees with the footstep query");
    const std::uint32_t deep = 9U * 20U + 9U, shelf = 7U * 20U + 7U, outside = 2U * 20U + 2U;
    require(puddle_depth_voxels(g, b, deep, 0.3F) > 0.0F && puddle_depth_voxels(g, b, shelf, 0.3F) == 0.0F, "a little water sits only in the deepest point");
    require(puddle_depth_voxels(g, b, shelf, 0.9F) > 0.0F && puddle_depth_voxels(g, b, outside, 1.0F) == 0.0F, "more water spreads outward, never past the rim");
    w.set(1, {11, 2, 11}, kAirMaterial); w.set(1, {11, 3, 11}, kAirMaterial); w.set(1, {11, 1, 11}, kSoil); // dig deeper elsewhere
    g = build_puddle_grid(w, 1, {0, 0, 0}, 20, 20, 0, 10); b = find_puddle_basins(g);
    require(b.basins[0].lowest == 11U * 20U + 11U, "digging deeper moves the puddle");
    for (int z = 6; z < 13; ++z) w.set(1, {13, 4, z}, kAirMaterial), w.set(1, {14, 4, z}, kAirMaterial);
    for (int x = 13; x < 20; ++x) for (int z = 6; z < 13; ++z) { w.set(1, {x, 4, z}, kAirMaterial); w.set(1, {x, 3, z}, kSoil); }
    g = build_puddle_grid(w, 1, {0, 0, 0}, 20, 20, 0, 10); b = find_puddle_basins(g);
    require(puddle_depth_voxels(g, b, shelf, 1.0F) == 0.0F, "a trench to the edge drains the shelf");
}

void untiled_contrast() {
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> u(0.05F, 0.95F);
    const float mean = 0.5F;
    double vIn = 0.0, vAvg = 0.0, vVp = 0.0;
    const int n = 20000;
    for (int i = 0; i < n; ++i) {
        float t[4]; for (float& x : t) x = u(rng);
        const hl::UntiledVp v = hl::UntiledVpWeights(0.25F, 0.25F, 0.25F, 0.25F, 1.0F);
        const float avg = v.w0 * t[0] + v.w1 * t[1] + v.w2 * t[2] + v.w3 * t[3];
        const float out = avg + hl::UntiledVpLift(avg, mean, v.gain);
        vIn += (t[0] - mean) * (t[0] - mean); vAvg += (avg - mean) * (avg - mean); vVp += (out - mean) * (out - mean);
    }
    std::cout << "  variance ratio at a tile corner: average " << vAvg / vIn << ", preserving " << vVp / vIn << "\n";
    require(vAvg / vIn < 0.3, "today's average loses most of the contrast at a tile corner");
    require(vVp / vIn > 0.85 && vVp / vIn < 1.1, "variance-preserving combine keeps it: " + std::to_string(vVp / vIn));
    const hl::UntiledVp one = hl::UntiledVpWeights(1.0F, 0.0F, 0.0F, 0.0F, 2.0F);
    require(one.gain == 1.0F && hl::UntiledVpLift(0.731F, 0.5F, one.gain) == 0.0F, "one tap: untouched, bit for bit");
}

void audio_mapping() {
    GroundSample s; s.hit = true; s.step = step_data_default(StepKind::Stone);
    s.snowDepthMeters = 0.12F; s.snow = SnowState::Fresh;
    require(step_audio_for(s, 0.7F, 0.6F).family == StepKind::Snow && step_audio_for(s, 0.7F, 0.6F).squeak > 1.0F, "deep fresh snow over stone squeaks");
    s.snowDepthMeters = 0.01F;
    require(step_audio_for(s, 0.7F, 0.6F).family == StepKind::Stone, "a dusting only modulates");
    GroundSample m; m.hit = true; m.step = step_data_default(StepKind::Soil); m.soak = 0.9F; m.traffic = 1.0F;
    const StepAudio a = step_audio_for(m, 0.7F, 0.6F);
    require(a.family == StepKind::Soil && a.blendFamily == StepKind::Mud && a.blend > 0.7F, "a soaked, trodden path morphs to mud");
}

void run() {
    registry(); flag_off_and_identity(); traffic_and_heading(); destruction(); overhangs_and_floors(); wetness();
    snow_states(); weather_prune_checkpoints_cells(); impressions(); caps_and_determinism(); gpu_mirror(); puddles(); puddle_page_boundary(); untiled_contrast(); audio_mapping();
}
} // namespace

int main() {
    try { run(); } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << "\n"; return 1; }
    std::cout << "ground field tests passed\n";
    return 0;
}
