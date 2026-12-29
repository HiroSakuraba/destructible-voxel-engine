#pragma once
// The bark of whole trees as a shape: relief, loose pieces, thorns, burls and fire scars on the lower trunk that the tree generator made.
#include "bark.hpp"
#include "burl.hpp"
#include "opal_heart.hpp"

namespace dve::vegetation {
struct TreeBark {
    std::shared_ptr<const Bark> bark; std::uint32_t material{}; float across{1}, along{1}; // metres of one repeat of the map on this tree
    float relief{1}, high{-1}, fluted{}, burnt{}, burntWide{0.5F}, burlHigh{0.4F}; // relief: 0 leaves the trunk as smooth as it came; high: metres up to which it is a shape, -1 by the size of the tree
    BurlDials burls; OpalHeart heart;
    [[nodiscard]] bool take(std::map<std::string, std::string>& settings, const std::string& name, std::string* error); // the dials for it
    // After the levels are made, before the wind: the trunk's own points are divided and moved, the rest is added
    [[nodiscard]] bool dress(PlantAsset& tree, bool film, std::uint32_t seed, std::string* error) const;
};
} // namespace dve::vegetation
