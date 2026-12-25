#pragma once
// Burls: swellings where a tree has overgrown a wound or a mass of buds. They sit on any trunk, log, stump or whole tree.
#include "bark.hpp"

namespace dve::vegetation {
struct BurlDials {
    float count{}, size{0.8F}, out{0.7F}, low{0.3F}, moss{}, at{-1.0F}; Float3 color{-1.0F, 0, 0}; std::string kind; // size: of the trunk's radius; out: how far they stand out; low: more of them near the foot; at: all round one height, 0..1
    [[nodiscard]] bool take(std::map<std::string, std::string>& settings, const std::string& bark, std::string* error); // burls=, burl=, burl_size= ...
};
class Burls {
public:
    struct Spot { float u{}, v{}, radius{}; std::uint32_t code{}; }; // on the unrolled trunk, 0..1 both ways
    // Where they are, before the bark is grown: its grain runs round them
    void spread(const BurlDials& dials, float around, float along, std::uint32_t seed);
    [[nodiscard]] const std::vector<Spot>& spots() const noexcept { return spots_; }
    [[nodiscard]] bool empty() const noexcept { return spots_.empty(); }
    void knots(Bark& bark) const; // for a bark that covers the trunk once
    [[nodiscard]] float swell(float u, float v) const noexcept; // metres by which the trunk itself bulges below them
    void taper(const std::function<float(float)>& of); // smaller where the trunk is thinner: of(v), 1 at the foot
    // `surface(u, v)`: the trunk; `outwards(u, v)`: its normal
    void seat(const std::function<Float3(float, float)>& surface, const std::function<Float3(float, float)>& outwards, const Bark& bark);
    void build(Builder& b, std::uint32_t part, int level, bool film) const;
    [[nodiscard]] PlantMaterial material(bool film, std::uint32_t salt) const;
    [[nodiscard]] static std::vector<std::string> names();
private:
    struct Body { Float3 at{}, n{}, across{}, up{}; float r{}, out{}, wide{1}, tall{1}, lean{}; std::uint32_t code{}; };
    struct Skin { float height{}, crevice{}, fresh{}, bare{}, ring{}; };
    [[nodiscard]] Skin skin(const Body& q, Float3 d) const noexcept;
    [[nodiscard]] Float3 point(const Body& q, Float3 d, float height) const noexcept;
    BurlDials d_; float around_{1}, along_{1}; std::vector<Spot> spots_; std::vector<Body> bodies_; Float3 outer_{}, inner_{}, deep_{}, wood_{}, core_{}; int kind_{};
};
} // namespace dve::vegetation
