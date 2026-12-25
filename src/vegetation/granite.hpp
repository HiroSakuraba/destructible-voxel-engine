#pragma once
// What granite, gneiss, quartzite, quartz and marble look like inside, from a millimetre to several metres: crystals that grew
// into each other, layers that were folded, melt that pushed in between, cracks that filled up. A solid field, so a
// slab, a boulder and a cliff can all be cut from the same stone.
#include "plant_builder.hpp"

namespace dve::vegetation {
class Marble;
class Granite {
public:
    struct Look { Float3 color; float rough{0.3F}; float height{}; float clear{}; }; // height in metres, for a face that was not polished; clear: light goes in
    // Settings that are used are removed. metres: how large the piece is; texel: how fine it will be drawn
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, float metres, float texel, std::uint32_t seed, std::string* error);
    [[nodiscard]] Look at(Float3 p, Float3 out) const; // out: away from the stone; clear quartz is looked into the other way
    // For rock faces, where one map repeats: `broad` is the colour of a hand's breadth without its crystals, `grains` only the crystals of the main rock
    [[nodiscard]] Float3 broad(Float3 p) const { return look(p, {0, 0, 1}, true).color; }
    [[nodiscard]] Look grains(Float3 p) const;
    [[nodiscard]] Float3 mean() const noexcept; // of what `grains` gives
    [[nodiscard]] bool plain() const noexcept { return r_.lay2.share <= 0 && r_.lay3.share <= 0 && r_.vein[0].form == 0 && !marble_; } // no layers, islands or veins
    [[nodiscard]] float soak() const noexcept { return soak_; }
    [[nodiscard]] float grain() const noexcept { return main_.grain; }
    [[nodiscard]] float massive() const noexcept { return main_.massive; } // 1: no crystals to be seen

    struct Mineral { std::uint32_t color{}; float share{}; char kind{'f'}; Float3 tone{}; }; // feldspar, quartz, dark mica, needle-like hornblende, massive
    struct Rock { std::array<Mineral, 5> m{}; float grain{0.004F}; float stretch{1}; float clump{0.3F}; float clumps{0.12F}; float along{2}; float lines{}; float spacing{0.03F}; std::uint32_t line{0x1C1C20}; float massive{}; Float3 lineTone{}; };
    // How a second rock lies in the first: in layers or as islands
    struct Lay { float share{}; float size{0.4F}; float along{3}; float ragged{0.4F}; std::uint32_t rim{}; float rimWide{}; std::uint32_t rim2{}; float rim2Wide{}; float rims{0.8F}; Float3 tone{}, tone2{}; };
    // f: broad bands that split and join, w: a net of cracks, s: single ragged seams
    struct Vein { char form{}; std::uint32_t color{}, second{}; float wide{0.01F}; float apart{0.5F}; float along{2}; float share{0.5F}; float ragged{0.3F}; std::uint32_t haze{}; float hazeWide{}; float broken{}; Float3 tone{}, tone2{}, hazeTone{}; };
    struct Recipe {
        const char* name; const char* says; float angle{}; float fold{}; float foldSize{0.8F}; float swirl{}; float crumple{};
        Rock main{}, second{}, third{}; Lay lay2{}, lay3{}; std::array<Vein, 3> vein{};
        bool netThird{}; std::uint32_t net{}; float netShare{}; float netSize{0.05F};          // fine cracks that healed white, everywhere
        std::uint32_t shard{}; float shards{}; float shardSize{0.02F};        // patches crushed to splinters
        std::uint32_t rust{}; float rusts{}; float rustSize{0.3F};
        std::uint32_t blade{}; float blades{}; float bladeSize{0.4F}; float runes{}; // giant feldspar, with quartz grown through it like writing
        std::uint32_t needle{}; float needles{}; float needleSize{0.03F}; float slender{8}; float sprays{0.5F};
        std::uint32_t garnet{}; float garnets{}; float garnetSize{0.006F};
        float soak{};
    };
private:
    struct Even { float middle{0.5F}, wide{0.2F}; [[nodiscard]] float operator()(float v) const noexcept; }; // from a cloud to equal shares
    struct Pick { Float3 color; float rough{}, clear{}, stand{}; };
    [[nodiscard]] Float3 flow(Float3 p) const noexcept;
    [[nodiscard]] float layer(Float3 f, float size, float along, std::uint32_t salt) const noexcept;
    [[nodiscard]] Look look(Float3 p, Float3 out, bool broad) const;
    [[nodiscard]] Pick crystals(const Rock& r, Float3 f, Float3 p, Float3 out, std::uint32_t salt, const Even& even, bool broad) const;
    [[nodiscard]] Float3 depth(Float3 color, Float3 p, Float3 out, float size) const noexcept;
    void vein(const Vein& v, Float3 f, Float3 p, std::uint32_t salt, const Even& even, Look& look, float& near, bool broad) const;
    std::shared_ptr<const Marble> marble_;
    Recipe r_{}; Rock main_{}, second_{}, third_{}; Even clump_[3]{}, lay2_{}, lay3_{}, vein_[3]{}, rust_{}, shard_{}, spray_{};
    Float3 bed_{0, 1, 0}, run_{1, 0, 0}, side_{0, 0, 1}, netTone_{}, shardTone_{}, rustTone_{}, bladeTone_{}, needleTone_{}, garnetTone_{};
    float scale_{1}, texel_{0.001F}, contrast_{1}, tint_{}, soak_{}; Float3 tintTone_{1, 1, 1}; std::uint32_t salt_{};
};
[[nodiscard]] std::vector<std::string> granite_names();
[[nodiscard]] std::string granite_says(const std::string& name);
} // namespace dve::vegetation
