#pragma once
// What makes a marble: white rock that broke into pieces, was squeezed and healed again. Pieces within pieces with a dark
// paste between them, veins that fork and send out side veins, sets of fine straight cracks, and mists of colour.
// A layer over `Granite`, which knows the folds, the crystals, the dust and the dials that all stones share.
#include "granite.hpp"

namespace dve::vegetation {
class Marble {
public:
    using Tone = std::function<Float3(std::uint32_t)>;
    // t: long veins that fork, with side veins; l: fine cracks, each nearly straight, in one direction
    struct Vein { char form{}; std::uint32_t color{}, second{}; float wide{0.01F}; float apart{0.6F}; float along{3}; float share{0.6F}; float turn{}; float branch{0.6F}; float melt{0.2F}; float knots{0.4F}; std::uint32_t edge{}; std::uint32_t haze{}; float hazeWide{}; float dark{1}; Float3 tone{}, tone2{}, edgeTone{}, hazeTone{}; };
    // A breath of colour: in soft patches, or as specks and tufts
    struct Mist { std::uint32_t color{}; float share{}; float size{0.5F}; float speck{0.5F}; float along{2}; float deep{0.7F}; Float3 tone{}; };
    struct Piece { std::uint32_t color{}; float share{}; float lines{}; Float3 tone{}; }; // lines: fine white cracks inside it
    struct Recipe {
        const char* name; const char* says; Granite::Recipe stone{};
        // The breaking: how much of the stone is crushed, the largest pieces, and how flat pieces were pressed where it is worst
        float broken{}; float piece{0.6F}; float along{1.4F}; float shear{1.4F}; float zone{0.7F}; float zoneAlong{3}; float gap{0.02F}; float round{0.16F}; int steps{5}; float ragged{1};
        std::array<Piece, 5> pieces{}; std::array<std::uint32_t, 3> paste{}; std::array<float, 2> pastes{0.4F, 0.25F}; float chips{0.4F}; float pasteStreaks{0.5F};
        std::uint32_t seam{}; float seams{}; std::uint32_t halo{}; float halos{}; std::uint32_t heart{}; float hearts{};
        std::array<Vein, 4> veins{}; std::array<Mist, 3> mists{};
    };
    [[nodiscard]] static std::vector<std::string> names();
    [[nodiscard]] static std::string says(const std::string& name);
    [[nodiscard]] static const Granite::Recipe* base(const std::string& name);
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, float scale, float texel, std::uint32_t salt, float veins, float veinWide, const Tone& tone, std::string* error);
    void ink(Float3 c) noexcept; // the colour of all veins and of the paste
    void tune(const std::vector<Float3>& spots); // f: along the layers, across them, and into the stone
    void paint(Float3 f, Float3 p, Granite::Look& look, bool broad) const;
private:
    struct Even { float middle{}, wide{1}; [[nodiscard]] float operator()(float v) const noexcept { return 1.0F / (1.0F + std::exp(-1.75F * (v - middle) / wide)); } };
    struct Bit { float in{9}; float open{}; float size{}, heart{9}; std::uint32_t code{}, block{}; }; // in: metres from the edge of the piece; below 0 is paste
    [[nodiscard]] float cloud(Float3 f, float size, float along, std::uint32_t salt) const noexcept;
    [[nodiscard]] Bit bit(Float3 f) const noexcept;
    void tree(const Vein& v, Float3 f, std::uint32_t salt, float& d, float& wide) const noexcept;
    void lines(const Vein& v, Float3 f, std::uint32_t salt, float& d, float& wide) const noexcept;
    void stroke(const Vein& v, Float3 f, Float3 p, std::uint32_t salt, float d, float wide, Granite::Look& look, bool broad) const;
    Recipe r_{}; Even zone_{}; std::array<Even, 3> mist_{}; std::array<Float3, 3> paste_{}; Float3 seam_{}, halo_{}, heart_{}; float scale_{1}, texel_{0.001F}; std::uint32_t salt_{};
};
} // namespace dve::vegetation
