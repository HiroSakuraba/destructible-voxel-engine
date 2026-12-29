#pragma once
// What a game writes over its picture: text, bars and panels, set by name from a script (world.hud_text and friends,
// docs/GAME_SCRIPT_HUD_SOUND_LEVELS.md). A HudCanvas is only the list; HudPainter turns it into rectangles for a picture of a
// given size, with the letters of its fonts in one texture. Both renderers draw those rectangles.
//
// Sizes and places are in units of a picture 1080 high, so that a display looks alike in every window. Places are counted from
// the anchor towards the middle of the picture.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dve/types.hpp"

namespace dve::ui {

inline constexpr float kHudUnits = 1080.0F;
inline constexpr std::size_t kMaximumHudElements = 512U;
inline constexpr std::size_t kMaximumHudTextBytes = 4096U;

enum class HudKind : std::uint8_t { Text, Bar, Panel };
enum class HudAnchor : std::uint8_t { TopLeft, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight };
[[nodiscard]] std::optional<HudAnchor> find_hud_anchor(std::string_view name) noexcept; // "top-left", "top", ... "center"

struct HudColor {
    float r{1.0F}, g{1.0F}, b{1.0F}, a{1.0F};
    bool operator==(const HudColor&) const = default;
};

struct HudElement {
    HudKind kind{HudKind::Text};
    HudAnchor anchor{HudAnchor::TopLeft};
    float x{}, y{};
    float width{}, height{};   // bars and panels; 0: the whole picture. Text: lines longer than `width` are broken
    std::string text, font;    // font: a name given with HudPainter::add_font, "" the built-in letters
    float size{32.0F};         // of an em
    float spacing{};           // between letters, in ems
    float weight{};            // ems by which strokes are thicker (or thinner, below 0) than the font has them, -0.05..0.06
    float value{1.0F};         // bars: 0..1
    HudColor color{};
    std::optional<HudColor> color2;              // text and panels: at the lower edge; bars: at the right end
    HudColor back{0.0F, 0.0F, 0.0F, 0.0F};                             // bars: behind the filled part
    HudColor borderColor{}; float border{};      // panels and bars
    HudColor shadowColor{0.0F, 0.0F, 0.0F, 0.0F}; float shadow{}; // how far a soft shadow reaches round letters and panels
    float radius{};            // of the corners
    float opacity{1.0F};
    int layer{};               // higher ones lie over lower ones
    bool operator==(const HudElement&) const = default;
};

class HudCanvas {
public:
    // False (+ *error): values that are not finite, too much text or too many elements.
    [[nodiscard]] bool set(std::string_view id, HudElement element, std::string* error = nullptr);
    bool remove(std::string_view id);
    void clear();
    [[nodiscard]] const HudElement* find(std::string_view id) const;
    [[nodiscard]] const std::map<std::string, HudElement, std::less<>>& elements() const noexcept { return elements_; }
    [[nodiscard]] bool empty() const noexcept { return elements_.empty(); }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; } // changes with every change
private:
    std::map<std::string, HudElement, std::less<>> elements_;
    std::uint64_t revision_{}; // 0: nothing yet; else from one counter for all canvases, so that two are never mistaken
};

// One rectangle, as shaders/player_hud_vs.hlsl reads it. Pixels, from the top left; colours are not multiplied by alpha.
struct HudQuad {
    std::array<float, 4> rect{};     // left, top, right, bottom
    std::array<float, 4> uv{};       // letters: where in the texture, 0..1
    std::array<float, 4> from{}, to{};  // colours at the top and the bottom, or at the left and the right
    std::array<float, 4> border{};   // colour; letters: how far the shadow reaches, how much thicker (pixels)
    std::array<float, 4> shape{};    // corner radius, border width, edge softness (pixels; letters: pixels of distance the
                                     // texture spans), kind: 0 box, 1 box coloured from left to right, 2 letter
};
static_assert(sizeof(HudQuad) == 96U);

class HudPainter {
public:
    static constexpr std::uint32_t kAtlasWidth = 1024U, kAtlasHeight = 1024U;
    HudPainter();
    ~HudPainter();
    HudPainter(const HudPainter&) = delete;
    HudPainter& operator=(const HudPainter&) = delete;
    // A TrueType file (outlines in `glyf`). The same name again replaces the font.
    [[nodiscard]] bool add_font(std::string name, std::span<const std::byte> file, std::string* error = nullptr);
    [[nodiscard]] bool has_font(std::string_view name) const;
    // Letters met for the first time are drawn into the texture.
    [[nodiscard]] std::span<const HudQuad> paint(const HudCanvas& canvas, std::uint32_t width, std::uint32_t height);
    [[nodiscard]] Float2 measure(const HudElement& text); // units
    // One byte a texel: 128 on the edge of a letter, more inside it
    [[nodiscard]] std::span<const std::uint8_t> atlas() const noexcept;
    [[nodiscard]] std::uint64_t atlas_revision() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Draws them over a finished picture of the size they were made for.
void draw_hud(std::span<const HudQuad> quads, std::span<const std::uint8_t> atlas, std::span<std::uint8_t> rgba, std::uint32_t width, std::uint32_t height);

} // namespace dve::ui
