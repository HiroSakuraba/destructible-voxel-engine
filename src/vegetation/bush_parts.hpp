#pragma once
// Parts that desert plants, crops and sea life share: ribbed columns with spines, thick leaves, ruffled sheets, strands.
#include "bush.hpp"

namespace dve::vegetation::parts {
using namespace flowers;
using B = BushKit;
inline constexpr float kPi = std::numbers::pi_v<float>;
inline constexpr Float3 kUp{0, 1, 0};

inline Blade oval(float length, float width, Float3 color, float detail = 0.32F, float widest = 0.42F, float round = 0.15F, float foot = 0.25F) { Blade p; p.length = length; p.width = width; p.color = color; p.detail = detail; p.widest = widest; p.round = round; p.foot = foot; p.fold = 0.35F; p.bend = 0.45F; return p; }
inline Petal petal_of(float length, float width, float foot, float widest, float round, float rise, float bend, float cup) { Petal p; p.length = length; p.width = width; p.foot = foot; p.widest = widest; p.round = round; p.rise = rise; p.bend = bend; p.cup = cup; return p; }
inline int part(const B& k, int n) { return k.tier < 2 ? n : k.tier == 2 ? std::max(1, n / 2) : std::max(1, n / 5); } // of a crowd of small things
inline Float3 around(Float3 way, float a) { const Float3 x = unit3(cross3(way, std::abs(way.y) > 0.95F ? Float3{1, 0, 0} : kUp)), z = cross3(way, x); return x * std::cos(a) + z * std::sin(a); }
inline Line curve(int steps, const std::function<Float3(float)>& at) { Line l; for (int i = 0; i <= steps; ++i) l.points.push_back(at(static_cast<float>(i) / static_cast<float>(steps))); return l; }
inline float length_of(const Line& l) { float s = 0.0F; for (std::size_t i = 1; i < l.points.size(); ++i) s += length3(l.points[i] - l.points[i - 1U]); return s; }

struct Spines { int each{8}; float length{0.02F}, width{0.0011F}, spread{1.0F}, down{0.2F}; Float3 color{}, felt{}; float feltSize{0.003F}; };
struct Column { // a cactus stem
    float radius{0.1F}; int ribs{14}; float ridge{0.25F}, foot{0.8F}, dome{1.0F}; Float3 low{}, high{}, crest{}; float cork{}, every{0.025F}; Spines spines;
};
void column(B& k, const Line& line, const Column& c);
void spines(B& k, Float3 at, Float3 out, const Spines& s, Rolls& r);

struct Flesh { // a thick leaf that holds water
    float length{0.3F}, width{0.05F}, thick{0.016F}, bend{0.4F}, channel{0.6F}, taper{0.8F}; int teeth{}; float tooth{0.003F}; Float3 low{}, high{}, toothColor{0.75F, 0.72F, 0.55F}; float spots{}, detail{1.0F}, light{0.18F};
};
void flesh(B& k, const Frame& f, const Flesh& p); // y to the tip, z from the upper side

struct Frill { // a soft sheet whose edge is longer than its middle
    float length{0.15F}, width{0.12F}, foot{0.3F}, widest{0.6F}, round{0.9F}, bend{0.4F}, late{1.4F}, cup{0.2F}, ruffle{0.1F}, waves{5}, crumple{0.03F}, twist{}; Float3 low{}, high{}, rib{}, edge{}; float ribs{}, ribWidth{0.12F}, edges{}, light{0.7F}, detail{1.0F}, tile{0.10F}; bool fan{}; // fan: a round leaf that spreads from its foot
};
void frill(B& k, const Frame& f, const Frill& p);

void strand(B& k, Float3 at, Float3 way, Float3 pull, float length, float width, std::uint32_t color, Rolls& r, int steps = 4); // a long soft hair
} // namespace dve::vegetation::parts
