// Animals and man-made signals.

#include "model.hpp"

namespace dve::audio::procedural {
namespace {

#define DVE_PROC_CREATURE(X) \
    X(Effort, "effort", "Effort", "Call", "", 0, 1, 0.7, Linear, "Louder, higher and rougher") \
    X(PitchHz, "pitch", "Pitch", "Call", "Hz", 15, 9000, 2500, Logarithmic, "") \
    X(PitchStart, "pitch_start", "Start bend", "Call", "oct", -2, 2, -0.2, Linear, "Pitch at the start of a syllable") \
    X(PitchMiddle, "pitch_middle", "Middle bend", "Call", "oct", -2, 2, 0.4, Linear, "") \
    X(PitchEnd, "pitch_end", "End bend", "Call", "oct", -2, 2, -0.3, Linear, "") \
    X(PitchSpread, "pitch_spread", "Syllable variety", "Call", "oct", 0, 2, 0.3, Linear, "Different syllables in one phrase") \
    X(Syllable, "syllable", "Syllable length", "Timing", "s", 0.01, 8, 0.12, Logarithmic, "") \
    X(SyllableGap, "syllable_gap", "Syllable gap", "Timing", "s", 0, 4, 0.06, Linear, "") \
    X(Syllables, "syllables", "Syllables", "Timing", "", 1, 24, 5, Integer, "Per phrase") \
    X(PhraseGap, "phrase_gap", "Phrase gap", "Timing", "s", 0, 20, 1.6, Linear, "") \
    X(Timing, "timing", "Loose timing", "Timing", "", 0, 1, 0.4, Linear, "") \
    X(Animals, "animals", "Animals", "Timing", "", 1, 10, 1, Integer, "A group, each with its own voice and place") \
    X(Harmonics, "harmonics", "Harmonics", "Voice", "", 0, 0.95, 0.15, Linear, "0 = pure whistle, high = growl or croak") \
    X(TrillRate, "trill_rate", "Trill rate", "Voice", "Hz", 1, 250, 28, Logarithmic, "") \
    X(TrillPitch, "trill_pitch", "Trill depth", "Voice", "oct", 0, 1, 0.05, Linear, "") \
    X(TrillLevel, "trill_level", "Trill pulsing", "Voice", "", 0, 1, 0, Linear, "1 = separate pulses (crickets, cicadas)") \
    X(Rough, "roughness", "Roughness", "Voice", "", 0, 1, 0.1, Linear, "Irregular vocal folds") \
    X(Breath, "breath", "Breath", "Voice", "", 0, 1, 0.05, Linear, "") \
    X(FormantA, "formant_1", "Throat resonance", "Body", "Hz", 60, 8000, 900, Logarithmic, "") \
    X(FormantB, "formant_2", "Mouth resonance", "Body", "Hz", 100, 12000, 2600, Logarithmic, "") \
    X(FormantFocus, "formant_focus", "Resonance focus", "Body", "", 0.7, 25, 4, Logarithmic, "") \
    X(FormantMix, "formant_mix", "Resonance amount", "Body", "", 0, 1, 0.3, Linear, "") \
    X(MouthOpen, "mouth_open", "Mouth opening", "Body", "oct", -1, 2, 0.3, Linear, "Resonance rises through each syllable")

enum CreatureParameter : std::size_t { kCreatureBase = kCommonCount - 1, DVE_PROC_CREATURE(DVE_PROC_ENUM) kCreatureEnd };
constexpr ProceduralParameterInfo kCreatureInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_CREATURE(DVE_PROC_INFO)};
static_assert(std::size(kCreatureInfo) == kCreatureEnd && kCreatureEnd <= kMaxProceduralParameters);

class CreatureModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
        for (std::size_t i = 0; i < animals_.size(); ++i) {
            Animal& a = animals_[i];
            a.tune = i == 0U ? 0.0 : rng_.gauss();
            a.loud = i == 0U ? 1.0 : rng_.range(0.12, 0.7);
            a.wait = i == 0U ? 0.0 : rng_.uniform();
            a.trill = rng_.uniform();
            for (double& note : a.song) note = rng_.white();
        }
    }
    void control(const double* p) noexcept override {
        p_ = p;
        count_ = static_cast<std::size_t>(std::clamp(p[Animals], 1.0, 10.0));
        const double seconds = static_cast<double>(kControlFrames) * dt_;
        for (std::size_t i = 0; i < count_; ++i) {
            Animal& a = animals_[i];
            if (!a.calling) {
                a.wait -= seconds;
                if (a.wait <= 0.0) next_syllable(a);
            }
            const double t = a.calling ? a.age / a.length : 0.0;
            // Smooth curve through the three bends.
            const double bend = t < 0.5 ? lerp(p[PitchStart], p[PitchMiddle], smooth01(t * 2.0)) : lerp(p[PitchMiddle], p[PitchEnd], smooth01(t * 2.0 - 1.0));
            a.wander = a.wanderNoise.tick(rng_, 5.0, seconds);
            a.hz = p[PitchHz] * std::exp2(bend + a.note + 0.10 * a.tune + 0.25 * (p[Effort] - 0.7) + 0.02 * a.wander * (0.3 + p[Rough]));
            const double open = std::exp2(p[MouthOpen] * std::sin(kPi * t) - 0.08 * a.tune);
            a.throat.set(p[FormantA] * open, p[FormantFocus], rate_);
            a.mouth.set(p[FormantB] * open, p[FormantFocus] * 1.2, rate_);
        }
    }
    void trigger(double) noexcept override {
        animals_[0].calling = false;
        animals_[0].wait = 0.0;
        animals_[0].index = 0;
    }
    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double effort = 0.2 + 0.8 * p[Effort];
        const double bright = p[Harmonics] * (0.75 + 0.35 * p[Effort]);
        for (std::size_t n = 0; n < frames; ++n) {
            double sum{};
            for (std::size_t i = 0; i < count_; ++i) {
                Animal& a = animals_[i];
                if (!a.calling && a.level < 1.0e-5) continue;
                const double t = clamp01(a.age / a.length);
                const double envelope = a.calling ? std::min(1.0, t / 0.18) * std::min(1.0, (1.0 - t) / 0.28) : 0.0;
                a.level += (envelope * envelope * (3.0 - 2.0 * envelope) - a.level) * follow_;
                if (a.calling && (a.age += dt_) >= a.length) finish_syllable(a);
                a.trill += p[TrillRate] * (1.0 + 0.02 * a.tune) * dt_;
                if (a.trill >= 1.0) a.trill -= 1.0;
                const double wobble = std::sin(kTau * a.trill);
                const double hz = std::min(rate_ * 0.42, a.hz * std::exp2(p[TrillPitch] * wobble));
                a.phase += hz * dt_;
                if (a.phase >= 1.0) {
                    a.phase -= 1.0;
                    // Folds never close the same way twice; every other cycle weak = growl.
                    a.odd = !a.odd;
                    a.cycle = 1.0 + p[Rough] * (0.45 * rng_.gauss() * 0.6 + (a.odd ? 0.35 : -0.35));
                }
                const double white = rng_.white();
                double voice{};
                double weight = 1.0;
                const double base = kTau * a.phase;
                for (int k = 1; k <= 14 && weight > 0.01 && hz * k < rate_ * 0.45; ++k) {
                    voice += std::sin(base * k + 0.5 * (k - 1)) * weight;
                    weight *= bright;
                }
                voice = voice * a.cycle * (1.0 - 0.45 * bright) + white * p[Breath] * 0.8;
                // Tymbal and file-and-scraper pulses are sharp-edged, not sinusoidal.
                const double pulse = std::exp(-a.trill * 5.0) * std::min(1.0, a.trill * 30.0) * 1.7;
                voice *= lerp(1.0, pulse, p[TrillLevel]);
                const double shaped = a.throat.band(voice) * 1.5 + a.mouth.band(voice) * 1.1;
                sum += lerp(voice, shaped, p[FormantMix]) * a.level * a.loud * a.accent;
            }
            out[n] = sum * effort * 0.5;
        }
        follow_ = std::min(1.0, dt_ / std::min(0.004, p[Syllable] * 0.1));
    }
private:
    struct Animal {
        bool calling{}, odd{};
        int index{};
        double age{}, length{0.1}, wait{}, note{}, tune{}, loud{1.0}, accent{1.0}, level{}, hz{1000.0}, phase{}, cycle{1.0}, trill{}, wander{};
        std::array<double, 24> song{};
        Gust wanderNoise;
        Svf throat, mouth;
    };
    void next_syllable(Animal& a) noexcept {
        const double* p = p_;
        if (a.index == 0)
            // Birds repeat their phrases, with small edits.
            for (double& note : a.song) if (rng_.uniform() < 0.25 * p[Variation]) note = rng_.white();
        a.note = a.song[static_cast<std::size_t>(a.index) % a.song.size()] * p[PitchSpread] + 0.03 * p[Variation] * rng_.gauss();
        a.length = p[Syllable] * std::exp2(0.5 * p[Timing] * rng_.white());
        a.accent = 1.0 + 0.25 * p[Variation] * rng_.white();
        a.age = 0.0;
        a.calling = true;
    }
    void finish_syllable(Animal& a) noexcept {
        const double* p = p_;
        a.calling = false;
        const int syllables = std::max(1, static_cast<int>(p[Syllables] + p[Timing] * 1.5 * rng_.white() + 0.5));
        const bool last = ++a.index >= syllables;
        if (last) a.index = 0;
        a.wait = (last ? p[PhraseGap] : p[SyllableGap]) * std::exp2(p[Timing] * rng_.gauss() * 0.6);
    }
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0}, follow_{0.005};
    Rng rng_;
    std::array<Animal, 10> animals_{};
    std::size_t count_{1};
};

#define DVE_PROC_SIGNAL(X) \
    X(Level, "level", "Level", "Drive", "", 0, 1, 0.8, Linear, "") \
    X(ToneLevel, "tone_level", "Tone", "Tone", "", 0, 2, 1, Linear, "") \
    X(PitchLow, "pitch_low", "Low pitch", "Tone", "Hz", 20, 5000, 600, Logarithmic, "") \
    X(PitchHigh, "pitch_high", "High pitch", "Tone", "Hz", 20, 8000, 1400, Logarithmic, "Same as low for a steady tone") \
    X(SweepTime, "sweep_time", "Sweep time", "Tone", "s", 0.03, 12, 4, Logarithmic, "Up and back") \
    X(SweepShape, "sweep_shape", "Sweep shape", "Tone", "", 0, 2, 0, Integer, "0 smooth wail, 1 motor siren, 2 two-tone") \
    X(Partner, "partner", "Second horn", "Tone", "", 0, 1, 0, Linear, "") \
    X(PartnerRatio, "partner_ratio", "Second horn pitch", "Tone", "", 0.5, 2.5, 1.26, Linear, "") \
    X(Brass, "brass", "Brassiness", "Tone", "", 0, 1, 0.4, Linear, "Grows brighter as it is blown harder") \
    X(Flutter2, "flutter", "Air flutter", "Tone", "", 0, 1, 0.15, Linear, "Unsteady air supply") \
    X(HornHz, "horn_hz", "Horn resonance", "Tone", "Hz", 60, 6000, 1100, Logarithmic, "") \
    X(HornAmount, "horn_amount", "Horn amount", "Tone", "", 0, 1, 0.5, Linear, "") \
    X(BreathLevel, "breath", "Breath noise", "Tone", "", 0, 1, 0.05, Linear, "") \
    X(OnTime, "on_time", "On time", "Pattern", "s", 0.02, 20, 20, Logarithmic, "") \
    X(OffTime, "off_time", "Off time", "Pattern", "s", 0, 30, 0, Linear, "0 = continuous") \
    X(AttackTime, "attack", "Attack", "Pattern", "s", 0.001, 2, 0.05, Logarithmic, "") \
    X(ReleaseTime, "release", "Release", "Pattern", "s", 0.005, 4, 0.12, Logarithmic, "") \
    X(ClickRate, "click_rate", "Random clicks", "Clicks", "/s", 0, 400, 0, Linear, "Radiation counter") \
    X(ClickHz, "click_hz", "Click pitch", "Clicks", "Hz", 200, 9000, 2600, Logarithmic, "Small speaker resonance") \
    X(ClickLevel, "click_level", "Click level", "Clicks", "", 0, 2, 1, Linear, "") \
    X(StaticLevel, "static_level", "Static", "Clicks", "", 0, 1, 0, Linear, "") \
    X(BeatRate, "beat_rate", "Beats", "Pulse", "/min", 0, 220, 0, Linear, "Heartbeat or machine thump") \
    X(BeatHz, "beat_hz", "Beat pitch", "Pulse", "Hz", 20, 300, 48, Logarithmic, "") \
    X(BeatRing, "beat_ring", "Beat ring", "Pulse", "s", 0.02, 0.8, 0.13, Logarithmic, "") \
    X(BeatSecond, "beat_second", "Second beat", "Pulse", "", 0, 1, 0.7, Linear, "Lub-dub") \
    X(BeatLevel, "beat_level", "Beat level", "Pulse", "", 0, 2, 1, Linear, "")

enum SignalParameter : std::size_t { kSignalBase = kCommonCount - 1, DVE_PROC_SIGNAL(DVE_PROC_ENUM) kSignalEnd };
constexpr ProceduralParameterInfo kSignalInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_SIGNAL(DVE_PROC_INFO)};
static_assert(std::size(kSignalInfo) == kSignalEnd && kSignalEnd <= kMaxProceduralParameters);

class SignalModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
    }
    void control(const double* p) noexcept override {
        p_ = p;
        const double seconds = static_cast<double>(kControlFrames) * dt_;
        flutter_ = 1.0 + 0.012 * p[Flutter2] * flutterNoise_.tick(rng_, 6.0, seconds);
        horn_.set(p[HornHz], 1.4, rate_);
        horn2_.set(p[HornHz] * 2.4, 1.8, rate_);
        // Two resonances of a cheap speaker or counter tube.
        speaker_.set(p[ClickHz], 900.0, rate_);
        speaker2_.set(std::min(rate_ * 0.42, p[ClickHz] * 1.9), 1500.0, rate_);
        static_.set(p[ClickHz], 0.6, rate_);
        const double chest = 6.9 / p[BeatRing];
        beat_.set(p[BeatHz], chest, rate_);
        beat2_.set(p[BeatHz] * 1.75, chest * 1.5, rate_);
        beat_.flush();
        beat2_.flush();
        speaker_.flush();
        speaker2_.flush();
        if (p[BeatRate] > 0.5) {
            untilBeat_ -= seconds;
            untilSecond_ -= seconds;
            const double period = 60.0 / p[BeatRate];
            if (untilBeat_ <= 0.0) {
                thump_ = 1.0 + 0.12 * p[Variation] * rng_.gauss();
                untilBeat_ += period * (1.0 + 0.05 * p[Variation] * rng_.gauss());
                untilSecond_ = std::min(0.32, period * 0.38);
                secondDue_ = true;
            }
            if (secondDue_ && untilSecond_ <= 0.0) { thump_ = p[BeatSecond]; secondDue_ = false; }
        }
    }
    void trigger(double) noexcept override { pattern_ = 0.0; sweep_ = 0.0; untilBeat_ = 0.0; }
    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double cycle = p[OnTime] + p[OffTime];
        const int shape = static_cast<int>(p[SweepShape]);
        const double low = std::min(p[PitchLow], p[PitchHigh]), ratio = std::max(p[PitchLow], p[PitchHigh]) / low;
        for (std::size_t n = 0; n < frames; ++n) {
            pattern_ += dt_;
            if (pattern_ >= cycle) pattern_ -= cycle;
            const bool on = p[OffTime] <= 0.0 || pattern_ < p[OnTime];
            blow_ += ((on ? 1.0 : 0.0) - blow_) * std::min(1.0, dt_ * 3.0 / (on ? p[AttackTime] : p[ReleaseTime]));
            sweep_ += dt_ / p[SweepTime];
            if (sweep_ >= 1.0) sweep_ -= 1.0;
            double position{};
            if (shape == 0) position = 0.5 - 0.5 * std::cos(kTau * sweep_);
            // A motor siren spins up quickly and coasts down.
            else if (shape == 1) position = sweep_ < 0.4 ? 1.0 - std::exp(-sweep_ * 9.0) : (1.0 - std::exp(-3.6)) * std::exp(-(sweep_ - 0.4) * 4.0);
            else position = sweep_ < 0.5 ? 0.0 : 1.0;
            const double white = rng_.white();
            double tone{};
            if (p[ToneLevel] > 0.0 && blow_ > 1.0e-5) {
                // Air pressure builds before the reed reaches pitch.
                const double hz = low * std::pow(ratio, position) * flutter_ * (0.93 + 0.07 * std::min(1.0, blow_ * 1.05));
                tone = reed(phase_, hz, p[Brass] * blow_);
                if (p[Partner] > 0.0) tone += p[Partner] * reed(phase2_, hz * p[PartnerRatio] * 1.0015, p[Brass] * blow_);
                tone += white * p[BreathLevel] * 0.8;
                const double shaped = horn_.band(tone) * 1.6 + horn2_.band(tone) * 1.1;
                tone = lerp(tone, shaped, p[HornAmount]) * blow_ * p[ToneLevel] * 0.45;
            }
            double click{};
            if (rng_.uniform() < p[ClickRate] * p[Level] * dt_) click = p[ClickLevel] * rng_.range(0.75, 1.0);
            const double clicks = speaker_.tick(click) + 0.5 * speaker2_.tick(click) + click * 0.3;
            chestForce_ += (thump_ - chestForce_) * 0.02;
            thump_ *= 0.985;
            const double beats = (beat_.tick(chestForce_) + 0.35 * beat2_.tick(chestForce_)) * p[BeatLevel] * 0.02;
            out[n] = (tone + clicks + static_.band(white) * p[StaticLevel] * 0.7 + beats) * (0.1 + 0.9 * p[Level]);
        }
    }
private:
    // Phase distortion: blowing harder tips the wave from a sine towards a buzz.
    double reed(double& phase, double hz, double brass) noexcept {
        phase += hz * dt_;
        phase -= std::floor(phase);
        double sum{}, weight = 1.0;
        const double slope = 0.30 + 0.62 * brass;
        for (int k = 1; k <= 24 && hz * k < rate_ * 0.45 && weight > 0.006; ++k) {
            sum += std::sin(kTau * phase * k) * weight;
            weight *= slope;
        }
        return sum * (1.0 - 0.55 * slope);
    }
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    Gust flutterNoise_;
    Svf horn_, horn2_, static_;
    Mode speaker_, speaker2_, beat_, beat2_;
    double flutter_{1.0}, pattern_{}, blow_{}, sweep_{}, phase_{}, phase2_{}, untilBeat_{}, untilSecond_{}, thump_{}, chestForce_{};
    bool secondDue_{};
};

} // namespace

ModelEntry creature_model() noexcept {
    return {"creature", kCreatureInfo, "effort", [] { return std::unique_ptr<Model>(std::make_unique<CreatureModel>()); }};
}
ModelEntry signal_model() noexcept {
    return {"signal", kSignalInfo, "level", [] { return std::unique_ptr<Model>(std::make_unique<SignalModel>()); }};
}

} // namespace dve::audio::procedural
