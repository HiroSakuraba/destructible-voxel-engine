#include "dve/game_hud.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <unordered_map>

#include "dve/text3d.hpp"

namespace dve::ui {
namespace {

constexpr float kEm = 56.0F;     // texels of an em in the texture
constexpr float kReach = 7.0F;   // texels round an edge over which the distance is known
constexpr std::array<std::string_view, 9> kAnchors{"top-left", "top", "top-right", "left", "center", "right", "bottom-left", "bottom", "bottom-right"};

// Five dots by seven, for games without a font of their own.
[[nodiscard]] std::array<std::uint8_t, 7> dots(char c) {
    switch (c) {
#define G(C, A, B, D, E, F, H, I) case C: return {A, B, D, E, F, H, I};
        G('A',14,17,17,31,17,17,17) G('B',30,17,17,30,17,17,30) G('C',14,17,16,16,16,17,14) G('D',30,17,17,17,17,17,30)
        G('E',31,16,16,30,16,16,31) G('F',31,16,16,30,16,16,16) G('G',14,17,16,23,17,17,15) G('H',17,17,17,31,17,17,17)
        G('I',14,4,4,4,4,4,14) G('J',7,2,2,2,18,18,12) G('K',17,18,20,24,20,18,17) G('L',16,16,16,16,16,16,31)
        G('M',17,27,21,21,17,17,17) G('N',17,25,21,19,17,17,17) G('O',14,17,17,17,17,17,14) G('P',30,17,17,30,16,16,16)
        G('Q',14,17,17,17,21,18,13) G('R',30,17,17,30,20,18,17) G('S',15,16,16,14,1,1,30) G('T',31,4,4,4,4,4,4)
        G('U',17,17,17,17,17,17,14) G('V',17,17,17,17,17,10,4) G('W',17,17,17,21,21,21,10) G('X',17,17,10,4,10,17,17)
        G('Y',17,17,10,4,4,4,4) G('Z',31,1,2,4,8,16,31) G('0',14,17,19,21,25,17,14) G('1',4,12,4,4,4,4,14)
        G('2',14,17,1,2,4,8,31) G('3',30,1,1,14,1,1,30) G('4',2,6,10,18,31,2,2) G('5',31,16,16,30,1,1,30)
        G('6',14,16,16,30,17,17,14) G('7',31,1,2,4,8,8,8) G('8',14,17,17,14,17,17,14) G('9',14,17,17,15,1,1,14)
        G(':',0,4,4,0,4,4,0) G('/',1,2,2,4,8,8,16) G('-',0,0,0,31,0,0,0) G('.',0,0,0,0,0,4,4) G(',',0,0,0,0,4,4,8)
        G('>',16,8,4,2,4,8,16) G('<',1,2,4,8,4,2,1) G('!',4,4,4,4,4,0,4) G('?',14,17,1,2,4,0,4) G('+',0,4,4,31,4,4,0)
        G('%',25,25,2,4,8,19,19) G('\'',4,4,8,0,0,0,0) G('(',2,4,8,8,8,4,2) G(')',8,4,2,2,2,4,8) G('=',0,0,31,0,31,0,0) G('&',12,18,20,8,21,18,13)
#undef G
        default: return {};
    }
}

[[nodiscard]] std::vector<std::uint32_t> letters(std::string_view text) {
    std::vector<std::uint32_t> out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<std::uint8_t>(text[i]);
        const std::size_t n = c < 0x80U ? 1U : (c & 0xE0U) == 0xC0U ? 2U : (c & 0xF0U) == 0xE0U ? 3U : (c & 0xF8U) == 0xF0U ? 4U : 0U;
        std::uint32_t point = n == 1U ? c : n == 2U ? c & 0x1FU : n == 3U ? c & 0x0FU : c & 0x07U;
        bool whole = n > 0U && i + n <= text.size();
        for (std::size_t k = 1; whole && k < n; ++k) {
            const auto d = static_cast<std::uint8_t>(text[i + k]);
            whole = (d & 0xC0U) == 0x80U;
            point = point << 6U | (d & 0x3FU);
        }
        out.push_back(whole ? point : 0xFFFDU);
        i += whole ? n : 1U;
    }
    return out;
}

struct Segment { Float2 a, b; };

[[nodiscard]] std::uint64_t next_revision() { static std::atomic<std::uint64_t> last{}; return ++last; }
[[nodiscard]] bool finite(const HudColor& c) { return std::isfinite(c.r) && std::isfinite(c.g) && std::isfinite(c.b) && std::isfinite(c.a); }
[[nodiscard]] std::array<float, 4> faded(const HudColor& c, float opacity) { return {c.r, c.g, c.b, std::clamp(c.a * opacity, 0.0F, 1.0F)}; }
[[nodiscard]] std::array<float, 4> mixed(const std::array<float, 4>& a, const std::array<float, 4>& b, float t) {
    t = std::clamp(t, 0.0F, 1.0F);
    return {std::lerp(a[0], b[0], t), std::lerp(a[1], b[1], t), std::lerp(a[2], b[2], t), std::lerp(a[3], b[3], t)};
}

} // namespace

std::optional<HudAnchor> find_hud_anchor(std::string_view name) noexcept {
    const auto at = std::find(kAnchors.begin(), kAnchors.end(), name);
    if (at == kAnchors.end()) return std::nullopt;
    return static_cast<HudAnchor>(at - kAnchors.begin());
}

bool HudCanvas::set(std::string_view id, HudElement e, std::string* error) {
    const auto fail = [&](const char* what) { if (error) *error = "'" + std::string(id) + "': " + what; return false; };
    if (id.empty() || id.size() > 128U) return fail("a name of 1 to 128 bytes is needed");
    for (const float v : {e.x, e.y, e.width, e.height, e.size, e.spacing, e.weight, e.value, e.border, e.shadow, e.radius, e.opacity})
        if (!std::isfinite(v) || std::abs(v) > 1.0e5F) return fail("a number is out of range");
    if (!finite(e.color) || !finite(e.back) || !finite(e.borderColor) || !finite(e.shadowColor) || (e.color2 && !finite(*e.color2))) return fail("a colour is not finite");
    if (e.text.size() > kMaximumHudTextBytes) return fail("the text is too long");
    if (e.font.size() > 128U) return fail("the font name is too long");
    e.size = std::clamp(e.size, 1.0F, 1000.0F); e.weight = std::clamp(e.weight, -0.05F, 0.06F); e.value = std::clamp(e.value, 0.0F, 1.0F); e.opacity = std::clamp(e.opacity, 0.0F, 1.0F);
    e.border = std::max(e.border, 0.0F); e.radius = std::max(e.radius, 0.0F); e.shadow = std::max(e.shadow, 0.0F);
    const auto at = elements_.find(id);
    if (at == elements_.end()) {
        if (elements_.size() >= kMaximumHudElements) return fail("too many things on the display");
        elements_.emplace(std::string(id), std::move(e));
    } else if (at->second == e) return true;
    else at->second = std::move(e);
    revision_ = next_revision();
    return true;
}
bool HudCanvas::remove(std::string_view id) {
    const auto at = elements_.find(id);
    if (at == elements_.end()) return false;
    elements_.erase(at); revision_ = next_revision();
    return true;
}
void HudCanvas::clear() { if (!elements_.empty()) { elements_.clear(); revision_ = next_revision(); } }
const HudElement* HudCanvas::find(std::string_view id) const { const auto at = elements_.find(id); return at == elements_.end() ? nullptr : &at->second; }

struct HudPainter::Impl {
    struct Letter { float advance{}; std::array<float, 4> box{}; std::array<float, 4> uv{}; bool drawn{}; }; // box in ems: left, bottom, right, top
    struct Font { std::unique_ptr<FontOutlines> outlines; std::unordered_map<std::uint32_t, Letter> letters; float ascender{0.8F}, line{1.2F}; };
    std::map<std::string, Font, std::less<>> fonts;
    std::vector<std::uint8_t> atlas = std::vector<std::uint8_t>(static_cast<std::size_t>(kAtlasWidth) * kAtlasHeight);
    std::uint64_t atlasRevision{1};
    std::uint32_t penX{1}, penY{1}, row{};
    std::vector<HudQuad> quads;
    const HudCanvas* of{}; std::uint64_t revision{}; std::uint32_t width{}, height{};

    Impl() { fonts[""].line = 1.35F; }

    Font& font(std::string_view name) { const auto at = fonts.find(name); return at == fonts.end() ? fonts.find("")->second : at->second; }

    // Signed distances to the outline, by the rule that what the outline winds round is inside.
    void draw(Letter& letter, const std::vector<Segment>& outline) {
        letter.drawn = true;
        if (outline.empty()) return;
        Float2 low{1.0e9F, 1.0e9F}, high{-1.0e9F, -1.0e9F};
        for (const Segment& s : outline) for (const Float2& p : {s.a, s.b}) { low.x = std::min(low.x, p.x); low.y = std::min(low.y, p.y); high.x = std::max(high.x, p.x); high.y = std::max(high.y, p.y); }
        if (!(high.x - low.x < 18.0F) || !(high.y - low.y < 18.0F)) return; // wider than the texture could hold, or not finite
        const auto w = static_cast<std::uint32_t>(std::ceil((high.x - low.x) * kEm + 2.0F * kReach)) + 1U, h = static_cast<std::uint32_t>(std::ceil((high.y - low.y) * kEm + 2.0F * kReach)) + 1U;
        if (w + 2U > kAtlasWidth) return;
        if (penX + w + 1U > kAtlasWidth) { penX = 1U; penY += row + 1U; row = 0U; }
        if (penY + h + 1U > kAtlasHeight) return; // full: the letter stays away
        const Float2 from{low.x - kReach / kEm, high.y + kReach / kEm}; // of the upper left corner
        for (std::uint32_t y = 0; y < h; ++y) for (std::uint32_t x = 0; x < w; ++x) {
            const Float2 p{from.x + (static_cast<float>(x) + 0.5F) / kEm, from.y - (static_cast<float>(y) + 0.5F) / kEm};
            float nearest = 1.0e9F; int turns = 0;
            for (const Segment& s : outline) {
                const Float2 d{s.b.x - s.a.x, s.b.y - s.a.y}, q{p.x - s.a.x, p.y - s.a.y};
                const float t = std::clamp((q.x * d.x + q.y * d.y) / std::max(d.x * d.x + d.y * d.y, 1.0e-12F), 0.0F, 1.0F), u = q.x - t * d.x, v = q.y - t * d.y;
                nearest = std::min(nearest, u * u + v * v);
                if ((s.a.y <= p.y) != (s.b.y <= p.y)) { const float side = d.x * q.y - d.y * q.x; if (s.b.y > s.a.y ? side > 0.0F : side < 0.0F) turns += s.b.y > s.a.y ? 1 : -1; }
            }
            const float distance = std::sqrt(nearest) * kEm * (turns != 0 ? 1.0F : -1.0F);
            atlas[static_cast<std::size_t>(penY + y) * kAtlasWidth + penX + x] = static_cast<std::uint8_t>(std::clamp(std::lround(127.5F + distance / kReach * 127.5F), 0L, 255L));
        }
        letter.box = {from.x, from.y - static_cast<float>(h) / kEm, from.x + static_cast<float>(w) / kEm, from.y};
        letter.uv = {static_cast<float>(penX) / kAtlasWidth, static_cast<float>(penY) / kAtlasHeight, static_cast<float>(penX + w) / kAtlasWidth, static_cast<float>(penY + h) / kAtlasHeight};
        penX += w + 1U; row = std::max(row, h); ++atlasRevision;
    }

    const Letter& letter(Font& f, std::uint32_t point) {
        const auto [at, isNew] = f.letters.try_emplace(point);
        Letter& l = at->second;
        if (!isNew) return l;
        std::vector<Segment> outline;
        if (f.outlines) {
            std::optional<Text3DGlyphGeometry> g = f.outlines->glyph(point);
            if (!g && point != '?') g = f.outlines->glyph('?');
            if (!g) return l;
            l.advance = g->advanceEm;
            for (const Text3DContour& c : g->contours) for (const Text3DQuadraticCurve& q : c.curves) {
                const bool straight = q.p2.x == q.p3.x && q.p2.y == q.p3.y; const int steps = straight ? 1 : 8;
                Float2 last = q.p1;
                for (int i = 1; i <= steps; ++i) {
                    const float t = static_cast<float>(i) / static_cast<float>(steps), a = (1.0F - t) * (1.0F - t), b = 2.0F * t * (1.0F - t), c2 = t * t;
                    const Float2 next = straight ? q.p3 : Float2{a * q.p1.x + b * q.p2.x + c2 * q.p3.x, a * q.p1.y + b * q.p2.y + c2 * q.p3.y};
                    outline.push_back({last, next}); last = next;
                }
            }
        } else {
            constexpr float dot = 0.105F;
            char c = point < 128U ? static_cast<char>(point) : '?';
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            l.advance = 6.0F * dot;
            const auto rows = dots(c);
            for (std::size_t y = 0; y < 7U; ++y) for (int x = 0; x < 5; ++x) if ((rows[y] >> (4 - x) & 1) != 0) {
                // a little larger than a dot, so that neighbours join
                const float x0 = static_cast<float>(x) * dot - 0.004F, x1 = x0 + dot + 0.008F, y1 = static_cast<float>(7U - y) * dot + 0.004F, y0 = y1 - dot - 0.008F;
                outline.insert(outline.end(), {{{x0, y0}, {x1, y0}}, {{x1, y0}, {x1, y1}}, {{x1, y1}, {x0, y1}}, {{x0, y1}, {x0, y0}}});
            }
        }
        draw(l, outline);
        return l;
    }

    struct Line { std::vector<std::uint32_t> text; float width{}; }; // ems
    [[nodiscard]] float step(Font& f, const HudElement& e, std::uint32_t point, std::uint32_t next) {
        return letter(f, point).advance + e.spacing + (f.outlines && next != 0U ? f.outlines->kerning(point, next) : 0.0F);
    }
    std::vector<Line> lines(Font& f, const HudElement& e) {
        std::vector<Line> out(1U);
        const auto width_of = [&](const std::vector<std::uint32_t>& t) { float w = 0.0F; for (std::size_t i = 0; i < t.size(); ++i) w += step(f, e, t[i], i + 1U < t.size() ? t[i + 1U] : 0U); return t.empty() ? 0.0F : w - e.spacing; };
        const float most = e.width > 0.0F ? e.width / e.size : 1.0e9F;
        std::vector<std::uint32_t> word;
        const auto end_word = [&] {
            if (word.empty()) return;
            std::vector<std::uint32_t> tried = out.back().text;
            if (!tried.empty()) tried.push_back(' ');
            tried.insert(tried.end(), word.begin(), word.end());
            if (!out.back().text.empty() && width_of(tried) > most) out.push_back({word, 0.0F}); else out.back().text = std::move(tried);
            word.clear();
        };
        if (e.width <= 0.0F) { // spaces are kept as they are
            for (const std::uint32_t c : letters(e.text)) { if (c == '\n') out.emplace_back(); else if (c >= 32U) out.back().text.push_back(c); }
        } else {
            for (const std::uint32_t c : letters(e.text)) { if (c == '\n') { end_word(); out.emplace_back(); } else if (c == ' ') end_word(); else if (c > 32U) word.push_back(c); }
            end_word();
        }
        for (Line& l : out) l.width = width_of(l.text);
        return out;
    }

    void add(const HudElement& e, float scale, float w, float h) {
        const auto column = static_cast<std::size_t>(e.anchor) % 3U, rowOf = static_cast<std::size_t>(e.anchor) / 3U;
        const auto place = [&](float wide, float high) { // upper left corner
            return Float2{column == 0U ? e.x * scale : column == 1U ? 0.5F * (w - wide) + e.x * scale : w - wide - e.x * scale,
                          rowOf == 0U ? e.y * scale : rowOf == 1U ? 0.5F * (h - high) + e.y * scale : h - high - e.y * scale};
        };
        const auto color = faded(e.color, e.opacity), color2 = e.color2 ? faded(*e.color2, e.opacity) : color, shade = faded(e.shadowColor, e.opacity);
        if (e.kind != HudKind::Text) {
            const float wide = e.width > 0.0F ? e.width * scale : w, high = e.height > 0.0F ? e.height * scale : h, radius = std::min(e.radius * scale, 0.5F * std::min(wide, high));
            const Float2 p = place(wide, high); const std::array<float, 4> rect{p.x, p.y, p.x + wide, p.y + high};
            if (e.shadow > 0.0F && shade[3] > 0.0F) { const float s = e.shadow * scale; quads.push_back({{rect[0] - s, rect[1] - s, rect[2] + s, rect[3] + s}, {}, shade, shade, {}, {radius + s, 0.0F, 2.0F * s, 0.0F}}); }
            const auto border = faded(e.borderColor, e.opacity); const float edge = e.border * scale;
            if (e.kind == HudKind::Panel) { quads.push_back({rect, {}, color, color2, border, {radius, edge, 1.0F, 0.0F}}); return; }
            const auto back = faded(e.back, e.opacity);
            if (back[3] > 0.0F || edge > 0.0F) quads.push_back({rect, {}, back, back, border, {radius, edge, 1.0F, 0.0F}});
            const float inner = edge; const std::array<float, 4> room{rect[0] + inner, rect[1] + inner, rect[2] - inner, rect[3] - inner};
            const float filled = (room[2] - room[0]) * e.value; // the colours belong to the whole bar, not to its filled part
            if (filled > 0.25F) quads.push_back({{room[0], room[1], room[0] + filled, room[3]}, {}, color, mixed(color, color2, e.value), {}, {std::min(std::max(radius - inner, 0.0F), 0.5F * filled), 0.0F, 1.0F, 1.0F}});
            return;
        }
        if (e.text.empty()) return;
        Font& f = font(e.font); const float em = e.size * scale; const auto all = lines(f, e);
        float widest = 0.0F; for (const Line& l : all) widest = std::max(widest, l.width);
        const float box = e.width > 0.0F ? e.width * scale : widest * em; const Float2 p = place(box, static_cast<float>(all.size()) * f.line * em);
        for (int pass = e.shadow > 0.0F && shade[3] > 0.0F ? 0 : 1; pass < 2; ++pass) {
            float y = p.y + (0.5F * (f.line - 1.0F) + f.ascender) * em; // the base line
            for (const Line& l : all) {
                float x = p.x + (column == 0U ? 0.0F : column == 1U ? 0.5F * (box - l.width * em) : box - l.width * em);
                for (std::size_t i = 0; i < l.text.size(); ++i) {
                    const Letter& g = letter(f, l.text[i]);
                    if (g.uv[2] > 0.0F) {
                        HudQuad q; q.rect = {x + g.box[0] * em, y - g.box[3] * em, x + g.box[2] * em, y - g.box[1] * em}; q.uv = g.uv;
                        const float spans = 2.0F * kReach / kEm * em; q.border[1] = 0.5F * e.weight * em;
                        if (pass == 0) { q.from = q.to = shade; q.shape = {0.0F, 0.0F, spans, 3.0F}; q.border[0] = std::clamp(e.shadow * scale, 0.5F, 0.5F * spans); q.rect[1] += 0.03F * em; q.rect[3] += 0.03F * em; }
                        else {
                            const float top = y - 0.75F * em, tall = 0.75F * em; // from the top of a capital to the base line
                            q.from = mixed(color, color2, (q.rect[1] - top) / tall); q.to = mixed(color, color2, (q.rect[3] - top) / tall); q.shape = {0.0F, 0.0F, spans, 2.0F};
                        }
                        quads.push_back(q);
                    }
                    x += step(f, e, l.text[i], i + 1U < l.text.size() ? l.text[i + 1U] : 0U) * em;
                }
                y += f.line * em;
            }
        }
    }
};

HudPainter::HudPainter() : impl_(std::make_unique<Impl>()) {}
HudPainter::~HudPainter() = default;

bool HudPainter::add_font(std::string name, std::span<const std::byte> file, std::string* error) {
    auto outlines = FontOutlines::read({file.begin(), file.end()}, error);
    if (!outlines) return false;
    Impl::Font f; const Text3DFontInfo& info = outlines->info();
    const float em = static_cast<float>(info.unitsPerEm), up = static_cast<float>(info.ascender) / em, down = -static_cast<float>(info.descender) / em;
    f.line = std::clamp(up + down + static_cast<float>(info.lineGap) / em, 0.8F, 2.5F); f.ascender = up - 0.5F * (up + down - 1.0F);
    f.outlines = std::move(outlines);
    impl_->fonts.insert_or_assign(std::move(name), std::move(f)); impl_->of = nullptr;
    return true;
}
bool HudPainter::has_font(std::string_view name) const { return impl_->fonts.contains(name); }

std::span<const HudQuad> HudPainter::paint(const HudCanvas& canvas, std::uint32_t width, std::uint32_t height) {
    Impl& m = *impl_;
    if (m.of == &canvas && m.revision == canvas.revision() && m.width == width && m.height == height) return m.quads;
    m.of = &canvas; m.revision = canvas.revision(); m.width = width; m.height = height; m.quads.clear();
    if (width == 0U || height == 0U) return m.quads;
    std::vector<const HudElement*> order; order.reserve(canvas.elements().size());
    for (const auto& [id, e] : canvas.elements()) if (e.opacity > 0.0F) order.push_back(&e);
    std::stable_sort(order.begin(), order.end(), [](const HudElement* a, const HudElement* b) { return a->layer != b->layer ? a->layer < b->layer : a->kind > b->kind; }); // panels, bars, text
    for (const HudElement* e : order) m.add(*e, static_cast<float>(height) / kHudUnits, static_cast<float>(width), static_cast<float>(height));
    return m.quads;
}

Float2 HudPainter::measure(const HudElement& e) {
    Impl::Font& f = impl_->font(e.font); float widest = 0.0F; const auto all = impl_->lines(f, e);
    for (const auto& l : all) widest = std::max(widest, l.width);
    return {widest * e.size, static_cast<float>(all.size()) * f.line * e.size};
}
std::span<const std::uint8_t> HudPainter::atlas() const noexcept { return impl_->atlas; }
std::uint64_t HudPainter::atlas_revision() const noexcept { return impl_->atlasRevision; }

// The same sums as shaders/player_hud_ps.hlsl
void draw_hud(std::span<const HudQuad> quads, std::span<const std::uint8_t> atlas, std::span<std::uint8_t> rgba, std::uint32_t width, std::uint32_t height) {
    if (rgba.size() != static_cast<std::size_t>(width) * height * 4U) return;
    const auto texel = [&](int x, int y) {
        x = std::clamp(x, 0, static_cast<int>(HudPainter::kAtlasWidth) - 1); y = std::clamp(y, 0, static_cast<int>(HudPainter::kAtlasHeight) - 1);
        return static_cast<float>(atlas[static_cast<std::size_t>(y) * HudPainter::kAtlasWidth + static_cast<std::size_t>(x)]) / 255.0F;
    };
    for (const HudQuad& q : quads) {
        const auto x0 = std::max(static_cast<int>(std::floor(q.rect[0])), 0), y0 = std::max(static_cast<int>(std::floor(q.rect[1])), 0);
        const auto x1 = std::min(static_cast<int>(std::ceil(q.rect[2])), static_cast<int>(width)), y1 = std::min(static_cast<int>(std::ceil(q.rect[3])), static_cast<int>(height));
        const float w = q.rect[2] - q.rect[0], h = q.rect[3] - q.rect[1]; const int kind = static_cast<int>(q.shape[3]);
        if (!(w > 0.0F && h > 0.0F) || (kind >= 2 && atlas.size() != static_cast<std::size_t>(HudPainter::kAtlasWidth) * HudPainter::kAtlasHeight)) continue;
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            const float px = static_cast<float>(x) + 0.5F - q.rect[0], py = static_cast<float>(y) + 0.5F - q.rect[1], u = px / w, v = py / h; float cover; std::array<float, 4> c = mixed(q.from, q.to, kind == 1 ? u : v);
            if (kind >= 2) {
                const float s = std::lerp(q.uv[0], q.uv[2], u) * static_cast<float>(HudPainter::kAtlasWidth) - 0.5F, t = std::lerp(q.uv[1], q.uv[3], v) * static_cast<float>(HudPainter::kAtlasHeight) - 0.5F;
                const int i = static_cast<int>(std::floor(s)), j = static_cast<int>(std::floor(t)); const float fs = s - static_cast<float>(i), ft = t - static_cast<float>(j);
                const float d = (std::lerp(std::lerp(texel(i, j), texel(i + 1, j), fs), std::lerp(texel(i, j + 1), texel(i + 1, j + 1), fs), ft) - 0.5F) * q.shape[2] + q.border[1];
                if (kind == 2) cover = std::clamp(d + 0.5F, 0.0F, 1.0F); else { cover = std::clamp(d / q.border[0] + 1.0F, 0.0F, 1.0F); cover *= cover; }
            } else {
                const float r = q.shape[0], ax = std::abs(px - 0.5F * w) - 0.5F * w + r, ay = std::abs(py - 0.5F * h) - 0.5F * h + r;
                const float d = std::hypot(std::max(ax, 0.0F), std::max(ay, 0.0F)) + std::min(std::max(ax, ay), 0.0F) - r;
                cover = std::clamp(0.5F - d / std::max(q.shape[2], 1.0F), 0.0F, 1.0F);
                if (q.shape[2] > 1.5F) { cover = std::clamp(-d / q.shape[2], 0.0F, 1.0F); cover = cover * cover * (3.0F - 2.0F * cover); }
                if (q.shape[1] > 0.0F) {
                    const float edge = std::clamp(d + q.shape[1] + 0.5F, 0.0F, 1.0F) * q.border[3], alpha = edge + c[3] * (1.0F - edge);
                    for (std::size_t k = 0; k < 3U; ++k) c[k] = alpha > 0.0F ? (q.border[k] * edge + c[k] * c[3] * (1.0F - edge)) / alpha : 0.0F;
                    c[3] = alpha;
                }
            }
            const float a = std::clamp(c[3] * cover, 0.0F, 1.0F); if (a <= 0.0F) continue;
            std::uint8_t* to = &rgba[(static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)) * 4U];
            for (std::size_t k = 0; k < 3U; ++k) to[k] = static_cast<std::uint8_t>(std::clamp(std::lround(std::lerp(static_cast<float>(to[k]), std::clamp(c[k], 0.0F, 1.0F) * 255.0F, a)), 0L, 255L));
            to[3] = 255U;
        }
    }
}

} // namespace dve::ui
