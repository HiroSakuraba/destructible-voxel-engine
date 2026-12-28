// Thunder comes late, from the right side, deeper and longer from afar (dve/thunder.hpp).
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

#include "dve/thunder.hpp"

namespace {
using namespace dve;
using namespace dve::audio;
void require(bool ok, const char* what) { if (!ok) throw std::runtime_error(what); }

struct Heard { double low{}, half{}, most{}, loud{}; }; // share below 100 Hz; seconds until half and 95 % of it has come; energy
Heard hear(const LightningFlash& f, float meters) {
    constexpr std::size_t rate = 48000U; ProceduralVoice voice(thunder_patch(f, meters), rate, f.id); voice.trigger(1.0F); std::vector<float> all(rate * 14U);
    for (std::size_t i = 0; i < all.size(); i += 256U) voice.render(all.data() + i, std::min<std::size_t>(256U, all.size() - i));
    Heard h; double a = 0.0, b = 0.0, low = 0.0, sum = 0.0; const double k = 1.0 - std::exp(-6.2832 * 100.0 / rate);
    for (const float s : all) { require(std::isfinite(s), "thunder is a number"); const double x = s; a += k * (x - a); b += k * (a - b); low += b * b; sum += x * x; }
    double gone = 0.0; for (std::size_t i = 0; i < all.size(); ++i) { gone += static_cast<double>(all[i]) * all[i]; if (gone < 0.5 * sum) h.half = static_cast<double>(i) / rate; if (gone < 0.95 * sum) h.most = static_cast<double>(i) / rate; }
    h.low = low / sum; h.loud = sum; return h;
}
}

int main() try {
    LightningStorm storm = lightning_storm(::rtp::atmo::WeatherPreset::Lightning, WeatherSettings{}); std::optional<LightningFlash> f;
    for (int k = 0; !f || f->kind != LightningKind::Ground || f->strokes.size() < 3U; ++k) f = lightning_flash(storm, k, 0U, {});
    const Heard near = hear(*f, 60.0F), middle = hear(*f, 1500.0F), far = hear(*f, 8000.0F);
    std::printf("below 100 Hz %.2f %.2f %.2f, half after %.2f %.2f %.2f s, 95 %% after %.2f %.2f %.2f s\n", near.low, middle.low, far.low, near.half, middle.half, far.half, near.most, middle.most, far.most);
    require(far.low > near.low + 0.05, "far thunder is deeper"); require(near.half < 0.8 && far.half > 1.0, "a crack near by, a roll from afar"); require(far.most > 3.0, "it rolls for seconds"); require(near.loud > middle.loud && middle.loud > far.loud, "quieter from afar");
    require(thunder_level(500.0F) == 1.0F && thunder_level(12000.0F) > 0.0F && thunder_level(17000.0F) == 0.0F, "nothing beyond 16 km");

    AudioMixer mixer; Thunder thunder; const float away = 1029.0F; thunder.add(*f, away); thunder.add(*f, 20000.0F); require(thunder.waiting() == 1U, "too far to be heard");
    const double due = f->start + static_cast<double>(away) / 343.0; require(std::abs(due - f->start - 3.0) < 0.001, "three seconds a kilometre");
    require(thunder.update(mixer, due - 0.05, {}, {0.0F, 0.0F, -1.0F}, 1.0F) == 0 && thunder.waiting() == 1U, "not before its time");
    require(thunder.update(mixer, due + 0.01, {}, {0.0F, 0.0F, -1.0F}, 1.0F) == 1 && thunder.waiting() == 0U, "and then at once");
    thunder.add(*f, away); require(thunder.update(mixer, due + 0.01, {}, {0.0F, 0.0F, -1.0F}, 0.0F) == 0 && thunder.waiting() == 0U, "silent with the dial at 0");
    std::puts("thunder tests passed"); return 0;
} catch (const std::exception& e) { std::fprintf(stderr, "FAIL: %s\n", e.what()); return 1; }
