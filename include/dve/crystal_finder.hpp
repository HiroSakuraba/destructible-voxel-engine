#pragma once

// Finds the clear crystal at a point of an object with CrystalOptics. Used when cooking crystals whose own faces are
// lost (cut, broken or turned into voxels) and by renderers that draw such voxels.

#include <map>
#include <memory>
#include <vector>

#include "dve/crystal_optics.hpp"
#include "dve/geology/mineral_specimens.hpp"

namespace dve {

class CrystalFinder {
public:
    explicit CrystalFinder(const std::vector<CrystalPlacement>& placements) {
        for (const CrystalPlacement& c : placements) {
            auto& field = fields_[c.scene.get()];
            if (!field) field = std::make_shared<const geo::SpecimenField>(*c.scene);
            const float scale = std::sqrt(c.x.x * c.x.x + c.x.y * c.x.y + c.x.z * c.x.z);
            places_.push_back({c, field, scale});
        }
    }
    // `p` in object metres. Returns a CrystalOptics id, or kNone where no clear crystal is near.
    [[nodiscard]] std::uint32_t at(Float3 p) const {
        float best = 1.0e9F;
        std::uint32_t found = CrystalOptics::kNone;
        for (std::size_t i = 0; i < places_.size(); ++i) {
            const Place& c = places_[i];
            const Float3 r{p.x - c.place.at.x, p.y - c.place.at.y, p.z - c.place.at.z};
            const float k = 1.0F / (c.scale * c.scale);
            const auto along = [&](Float3 a) { return (r.x * a.x + r.y * a.y + r.z * a.z) * k; };
            const auto n = c.field->nearest({along(c.place.x), along(c.place.y), along(c.place.z)});
            const geo::SpecimenScene& scene = c.field->scene();
            if (n.crystal == nullptr || n.d * c.scale >= best || scene.materials[n.crystal->material].kind != geo::OpticKind::Clear) continue;
            best = n.d * c.scale;
            found = static_cast<std::uint32_t>(i) << CrystalOptics::kCrystalBits | static_cast<std::uint32_t>(n.crystal - scene.crystals.data());
        }
        return found;
    }

private:
    struct Place { CrystalPlacement place; std::shared_ptr<const geo::SpecimenField> field; float scale; };
    std::map<const geo::SpecimenScene*, std::shared_ptr<const geo::SpecimenField>> fields_;
    std::vector<Place> places_;
};

} // namespace dve
