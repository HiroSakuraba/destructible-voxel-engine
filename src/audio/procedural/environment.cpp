// Footsteps and granular ground, water, wind and fire.

#include "model.hpp"

namespace dve::audio::procedural {
namespace {

#define DVE_PROC_SURFACE(X) \
    X(Weight, "weight", "Step weight", "Motion", "", 0, 1, 0.7, Linear, "Force of the step or amount sliding") \
    X(Pace, "pace", "Pace", "Motion", "steps/min", 0, 240, 0, Linear, "0 = one step per trigger; 110 walks, 170 runs") \
    X(StepTime, "step_time", "Step length", "Motion", "s", 0.08, 1.2, 0.42, Logarithmic, "Heel strike to toe-off") \
    X(Heel, "heel", "Heel or toe", "Motion", "", 0, 1, 0.6, Linear, "1 = hard heel, 0 = creeping on toes") \
    X(Scuff, "scuff", "Scuff", "Motion", "", 0, 1, 0.2, Linear, "Foot dragging as it leaves") \
    X(Flow, "flow", "Continuous flow", "Motion", "", 0, 1, 0, Linear, "Pouring, sliding, avalanching") \
    X(FlowSurge, "flow_surge", "Flow surging", "Motion", "", 0, 1, 0.4, Linear, "") \
    X(GrainRate, "grain_rate", "Grain rate", "Grains", "/s", 5, 20000, 2500, Logarithmic, "Sand is dense, gravel is sparse") \
    X(GrainHz, "grain_hz", "Grain pitch", "Grains", "Hz", 100, 12000, 3500, Logarithmic, "") \
    X(GrainSpread, "grain_spread", "Grain variety", "Grains", "oct", 0, 4, 1.4, Linear, "") \
    X(GrainRing, "grain_ring", "Grain ring", "Grains", "ms", 0.2, 120, 2, Logarithmic, "Shells ring, soil does not") \
    X(GrainLevel, "grain_level", "Grain level", "Grains", "", 0, 2, 1, Linear, "") \
    X(ChunkRate, "chunk_rate", "Chunk rate", "Chunks", "/s", 0, 400, 0, Linear, "Bigger stones, twigs or crust") \
    X(ChunkHz, "chunk_hz", "Chunk pitch", "Chunks", "Hz", 60, 6000, 900, Logarithmic, "") \
    X(ChunkRing, "chunk_ring", "Chunk ring", "Chunks", "ms", 1, 200, 12, Logarithmic, "") \
    X(ChunkLevel, "chunk_level", "Chunk level", "Chunks", "", 0, 2, 0.6, Linear, "") \
    X(HissLevel, "hiss_level", "Shear hiss", "Ground", "", 0, 2, 0.3, Linear, "") \
    X(HissHz, "hiss_hz", "Shear pitch", "Ground", "Hz", 200, 12000, 5000, Logarithmic, "") \
    X(ThudLevel, "thud_level", "Thud", "Ground", "", 0, 2, 0.5, Linear, "") \
    X(ThudHz, "thud_hz", "Thud pitch", "Ground", "Hz", 30, 400, 85, Logarithmic, "Hollow floors are higher") \
    X(ThudRing, "thud_ring", "Thud ring", "Ground", "s", 0.02, 0.8, 0.06, Logarithmic, "") \
    X(Squeak, "squeak", "Squeak", "Special", "", 0, 2, 0, Linear, "Cold snow, singing sand, wet rubber") \
    X(SqueakHz, "squeak_hz", "Squeak pitch", "Special", "Hz", 60, 5000, 1500, Logarithmic, "") \
    X(SqueakRough, "squeak_roughness", "Squeak roughness", "Special", "", 0, 1, 0.4, Linear, "") \
    X(Wet, "wet", "Wetness", "Special", "", 0, 2, 0, Linear, "Squelch and suction bubbles")

enum SurfaceParameter : std::size_t { kSurfaceBase = kCommonCount - 1, DVE_PROC_SURFACE(DVE_PROC_ENUM) kSurfaceEnd };
constexpr ProceduralParameterInfo kSurfaceInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_SURFACE(DVE_PROC_INFO)};
static_assert(std::size(kSurfaceInfo) == kSurfaceEnd && kSurfaceEnd <= kMaxProceduralParameters);

struct Bubble {
    double phase{}, hz{}, rise{}, amplitude{}, decay{}, age{};
    bool active{};
};
// Minnaert bubbles: pitch and damping both follow from the radius; pitch climbs as a bubble
// nears the surface.
struct BubblePool {
    std::array<Bubble, 48> bubbles{};
    void spawn(Rng& rng, double millimetres, double amplitude, double rise) noexcept {
        Bubble* slot = &bubbles[0];
        for (Bubble& bubble : bubbles) {
            if (!bubble.active) { slot = &bubble; break; }
            if (bubble.amplitude < slot->amplitude) slot = &bubble;
        }
        const double radius = std::max(0.15, millimetres) * 0.001;
        *slot = {};
        slot->active = true;
        slot->hz = 3.0 / radius;
        slot->decay = 0.13 / radius + 0.0072 * std::pow(radius, -1.5);
        slot->rise = rise * slot->decay * rng.uniform() * 0.22;
        slot->amplitude = amplitude;
    }
    double tick(double dt) noexcept {
        double sum{};
        for (Bubble& bubble : bubbles) {
            if (!bubble.active) continue;
            bubble.age += dt;
            const double hz = bubble.hz * (1.0 + bubble.rise * bubble.age);
            bubble.phase += hz * dt;
            if (bubble.phase >= 1.0) bubble.phase -= std::floor(bubble.phase);
            const double attack = std::min(1.0, bubble.age * bubble.hz * 0.7);
            sum += std::sin(kTau * bubble.phase) * bubble.amplitude * attack;
            bubble.amplitude *= 1.0 - std::min(0.5, bubble.decay * dt);
            if (bubble.amplitude < 1.0e-5 || hz * dt > 0.45) bubble.active = false;
        }
        return sum;
    }
    [[nodiscard]] bool busy() const noexcept {
        return std::any_of(bubbles.begin(), bubbles.end(), [](const Bubble& b) { return b.active; });
    }
};

class SurfaceModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
    }
    void control(const double* p) noexcept override {
        p_ = p;
        const double seconds = static_cast<double>(kControlFrames) * dt_;
        grains_.configure(p[GrainHz] * pitchTrim_, p[GrainSpread], p[GrainRing], rate_);
        chunks_.configure(p[ChunkHz] * pitchTrim_, 1.5, p[ChunkRing], rate_);
        hiss_.set(p[HissHz], 0.55, rate_);
        thud_.set(p[ThudHz] * pitchTrim_, 6.9 / p[ThudRing], rate_);
        squeakBand_.set(p[SqueakHz] * squeakTrim_, 7.0, rate_);
        surge_ = std::exp(0.8 * p[FlowSurge] * surgeNoise_.tick(rng_, 1.1, seconds) - 0.2 * p[FlowSurge]);
        grains_.flush();
        chunks_.flush();
        thud_.flush();
        if (p[Pace] > 1.0) {
            sinceStep_ += seconds;
            if (sinceStep_ >= stepGap_) {
                sinceStep_ = 0.0;
                stepGap_ = 60.0 / p[Pace] * (1.0 + 0.09 * p[Variation] * rng_.gauss() + (left_ ? 0.03 : -0.03));
                begin_step(1.0);
            }
        }
    }
    void trigger(double velocity) noexcept override {
        sinceStep_ = 0.0;
        stepGap_ = 60.0 / std::max(1.0, p_[Pace]);
        begin_step(velocity);
    }
    bool sustained() const noexcept override { return p_ == nullptr || p_[Pace] > 1.0 || p_[Flow] > 0.001; }
    bool pending() const noexcept override { return step_ < 1.0 || bubbles_.busy(); }

    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double flow = p[Flow] * p[Weight] * surge_;
        for (std::size_t n = 0; n < frames; ++n) {
            double press{}, change{};
            if (step_ < 1.0) {
                press = ground_force(step_) * stepWeight_;
                change = std::fabs(press - lastPress_) / (dt_ / stepTime_) * 0.06;
                step_ += dt_ / stepTime_;
            }
            lastPress_ = press;
            // Material crunches while the load is changing, and a little while it is held.
            activity_ += (std::min(1.6, 0.12 * press + change) - activity_) * activityFollow_;
            const double active = activity_ + flow;
            const double white = rng_.white();
            if (active > 1.0e-4) {
                const double drive = std::min(1.5, active);
                if (rng_.uniform() < p[GrainRate] * drive * dt_) grains_.hit(rng_, rng_.scattered() * (0.35 + 0.65 * drive) * p[GrainLevel] * grainScale_);
                if (rng_.uniform() < p[ChunkRate] * drive * dt_) chunks_.hit(rng_, rng_.scattered() * (0.3 + 0.7 * drive) * p[ChunkLevel] * 0.7);
                if (p[Wet] > 0.0 && rng_.uniform() < p[Wet] * drive * 220.0 * dt_)
                    bubbles_.spawn(rng_, 1.2 + 9.0 * rng_.uniform() * rng_.uniform(), 0.22 * p[Wet] * drive * rng_.scattered(), 0.8);
            }
            double hiss = hiss_.band(white) * active * p[HissLevel] * 0.7;
            if (p[Wet] > 0.0) {
                // Suction: a sticky low slurp as the sole lifts.
                const double pull = step_ > 0.55 && step_ < 1.0 ? std::sin(kPi * (step_ - 0.55) / 0.45) * stepWeight_ : 0.0;
                hiss += slurp_.band(white) * (pull + 0.7 * activity_) * p[Wet] * 0.8;
            }
            double squeak{};
            if (p[Squeak] > 0.0) {
                squeakPhase_ += p[SqueakHz] * squeakTrim_ * (1.0 + 0.18 * press + 0.05 * p[SqueakRough] * white) * dt_;
                squeakPhase_ -= std::floor(squeakPhase_);
                // The squeak catches and lets go at random within one step.
                if (rng_.uniform() < 40.0 * dt_) squeakTarget_ = rng_.range(0.1, 1.5);
                squeakGate_ += (squeakTarget_ - squeakGate_) * 0.002;
                const double tone = std::sin(kTau * squeakPhase_) + 0.4 * std::sin(2.0 * kTau * squeakPhase_);
                squeak = (tone * (1.0 - 0.7 * p[SqueakRough]) * 0.30 + squeakBand_.band(white) * (0.3 + 1.6 * p[SqueakRough])) *
                         std::min(1.2, active) * p[Squeak] * squeakGate_;
            }
            out[n] = grains_.tick() + chunks_.tick() + hiss + squeak + bubbles_.tick(dt_) + thud_.tick(thudForce_) * 1.6;
            thudForce_ = 0.0;
        }
        slurp_.set(260.0 + 240.0 * step_, 1.6, rate_);
        activityFollow_ = std::min(1.0, dt_ / 0.004);
        // Dense textures overlap; keep loudness roughly constant as density changes.
        grainScale_ = 1.4 / std::sqrt(1.0 + p[GrainRate] * p[GrainRing] * 0.0006);
    }
private:
    void begin_step(double velocity) noexcept {
        const double* p = p_;
        const double vary = p[Variation];
        left_ = !left_;
        step_ = 0.0;
        stepTime_ = p[StepTime] * (1.0 + 0.14 * vary * rng_.gauss());
        stepWeight_ = std::clamp(p[Weight] * velocity * (1.0 + 0.18 * vary * rng_.gauss() + (left_ ? 0.04 : -0.04)), 0.02, 1.4);
        heelTrim_ = clamp01(p[Heel] + 0.2 * vary * rng_.gauss());
        pitchTrim_ = std::exp2(0.10 * vary * rng_.gauss());
        squeakTrim_ = std::exp2(0.12 * vary * rng_.gauss());
        toeAt_ = 0.62 + 0.06 * vary * rng_.white();
        thudForce_ = p[ThudLevel] * stepWeight_ * (0.35 + 0.65 * heelTrim_);
        lastPress_ = 0.0;
    }
    // Two-peaked ground reaction force: heel strike, roll through, toe push-off.
    [[nodiscard]] double ground_force(double t) const noexcept {
        const auto peak = [](double x, double centre, double width) { const double d = (x - centre) / width; return std::exp(-d * d); };
        const double scuffed = t > 0.7 ? p_[Scuff] * 0.8 * std::sin(kPi * clamp01((t - 0.7) / 0.3)) : 0.0;
        return heelTrim_ * peak(t, 0.10, 0.07) + (1.1 - 0.4 * heelTrim_) * 0.75 * peak(t, toeAt_, 0.16) + 0.25 * std::sin(kPi * t) + scuffed;
    }
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    GrainBank grains_, chunks_;
    BubblePool bubbles_;
    Svf hiss_, squeakBand_, slurp_;
    Mode thud_;
    Gust surgeNoise_;
    double surge_{1.0}, step_{1.0}, stepTime_{0.4}, stepWeight_{}, stepGap_{0.05}, sinceStep_{}, lastPress_{}, activity_{};
    double activityFollow_{0.005}, grainScale_{0.5}, heelTrim_{0.6}, toeAt_{0.62}, pitchTrim_{1.0}, squeakTrim_{1.0}, thudForce_{};
    double squeakPhase_{}, squeakGate_{}, squeakTarget_{1.0};
    bool left_{};
};

#define DVE_PROC_WATER(X) \
    X(Amount, "amount", "Amount", "Drive", "", 0, 1, 0.6, Linear, "Flow, rain rate or sea state") \
    X(Unrest, "unrest", "Unrest", "Drive", "", 0, 1, 0.4, Linear, "Slow random swelling") \
    X(BubbleRate, "bubble_rate", "Bubble rate", "Bubbles", "/s", 0, 1500, 0, Linear, "") \
    X(BubbleSmall, "bubble_small", "Smallest bubble", "Bubbles", "mm", 0.2, 10, 0.6, Logarithmic, "Small = high plinks") \
    X(BubbleLarge, "bubble_large", "Largest bubble", "Bubbles", "mm", 0.5, 40, 6, Logarithmic, "Large = deep glugs") \
    X(BubbleRise, "bubble_rise", "Bubble rise", "Bubbles", "", 0, 1, 0.4, Linear, "Upward chirp") \
    X(BubbleLevel, "bubble_level", "Bubble level", "Bubbles", "", 0, 2, 1, Linear, "") \
    X(DropRate, "drop_rate", "Drop rate", "Drops", "/s", 0, 6000, 0, Linear, "") \
    X(DropHz, "drop_hz", "Drop pitch", "Drops", "Hz", 200, 12000, 4500, Logarithmic, "Leaves are dull, stone is bright") \
    X(DropRing, "drop_ring", "Drop ring", "Drops", "ms", 0.2, 30, 1.2, Logarithmic, "") \
    X(DropLevel, "drop_level", "Drop level", "Drops", "", 0, 2, 1, Linear, "") \
    X(DropPlink, "drop_plink", "Drops on water", "Drops", "", 0, 1, 0, Linear, "Share of drops that trap a bubble") \
    X(PanelLevel, "panel_level", "Panel level", "Roof", "", 0, 2, 0, Linear, "Rain drumming on a sheet") \
    X(PanelSize, "panel_size", "Panel size", "Roof", "m", 0.1, 4, 0.9, Logarithmic, "") \
    X(PanelDamping, "panel_damping", "Panel damping", "Roof", "", 0.001, 0.2, 0.02, Logarithmic, "Tin 0.01, tent 0.15") \
    X(PanelStiff, "panel_stiffness", "Panel stiffness", "Roof", "", 0.0005, 0.02, 0.002, Logarithmic, "Thickness as a share of its size") \
    X(WashLevel, "wash_level", "Wash noise", "Wash", "", 0, 2, 0.4, Linear, "Distant rain, foam, spray") \
    X(WashHz, "wash_hz", "Wash pitch", "Wash", "Hz", 200, 12000, 3500, Logarithmic, "") \
    X(PlungeLevel, "plunge_level", "Plunge", "Wash", "", 0, 2, 0, Linear, "Weight of falling water") \
    X(PlungeHz, "plunge_hz", "Plunge pitch", "Wash", "Hz", 30, 600, 140, Logarithmic, "") \
    X(WaveLevel, "wave_level", "Waves", "Waves", "", 0, 2, 0, Linear, "") \
    X(WavePeriod, "wave_period", "Wave period", "Waves", "s", 1.5, 20, 8, Logarithmic, "") \
    X(WaveIrregular, "wave_irregularity", "Wave irregularity", "Waves", "", 0, 1, 0.6, Linear, "Sets of large and small waves") \
    X(WavePlunge, "wave_plunge", "Breaker type", "Waves", "", 0, 1, 0.5, Linear, "0 = spilling, 1 = dumping on the beach") \
    X(Backwash, "backwash", "Backwash", "Waves", "", 0, 1, 0.5, Linear, "Water dragging back over sand or shingle")

enum WaterParameter : std::size_t { kWaterBase = kCommonCount - 1, DVE_PROC_WATER(DVE_PROC_ENUM) kWaterEnd };
constexpr ProceduralParameterInfo kWaterInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_WATER(DVE_PROC_INFO)};
static_assert(std::size(kWaterInfo) == kWaterEnd && kWaterEnd <= kMaxProceduralParameters);

class WaterModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
        panel_.roll_object(rng_);
        panel_.roll_strike(rng_, 0.37, 0.5);
    }
    void control(const double* p) noexcept override {
        p_ = p;
        const double seconds = static_cast<double>(kControlFrames) * dt_;
        swell_ = std::exp(0.45 * p[Unrest] * swellNoise_.tick(rng_, 0.35, seconds));
        drops_.configure(p[DropHz], 1.5, p[DropRing], rate_);
        drops_.flush();
        if (p[PanelLevel] > 0.0)
            panel_.configure({1, p[PanelSize], p[PanelStiff], 5000.0, p[PanelDamping], -0.1, 10.0, 0.05, 5.0, 26}, rate_);
        panel_.flush();
        wash_.set(p[WashHz], 0.4, rate_);
        plunge_.set(p[PlungeHz], 0.6, rate_);
        if (p[WaveLevel] > 0.0) run_waves(p, seconds);
        const double brightness = clamp01(waveBreak_ * 1.2 + 0.25);
        breaker_.set(lerp(350.0, 1500.0, brightness), 0.35, rate_);
        foam_.set(lerp(2600.0, 6500.0, clamp01(waveFoam_)), 0.4, rate_);
        drag_.configure(2300.0, 1.8, 1.2, rate_);
        drag_.flush();
    }
    void trigger(double) noexcept override {
        if (p_[WaveLevel] > 0.0) { waves_ = {}; untilWave_ = 0.0; }
    }
    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double amount = p[Amount] * swell_;
        const double loud = 0.15 + 0.85 * p[Amount];
        const double bubbleChance = p[BubbleRate] * amount * dt_;
        const double dropChance = p[DropRate] * amount * dt_;
        const double dropScale = 1.0 / std::sqrt(1.0 + p[DropRate] * p[Amount] * p[DropRing] * 0.0006);
        for (std::size_t n = 0; n < frames; ++n) {
            const double white = rng_.white();
            const double pink = pink_.tick(white);
            if (bubbleChance > 0.0 && rng_.uniform() < bubbleChance) spawn_bubble(p, 0.5);
            double strike{};
            if (dropChance > 0.0 && rng_.uniform() < dropChance) {
                const double size = rng_.scattered();
                drops_.hit(rng_, size * p[DropLevel] * 0.55 * dropScale);
                strike = size * rng_.range(0.5, 1.0);
                if (rng_.uniform() < p[DropPlink]) spawn_bubble(p, 0.35 * size);
            }
            double sum = bubbles_.tick(dt_) * p[BubbleLevel] + drops_.tick();
            if (p[PanelLevel] > 0.0) {
                panelForce_ += (strike - panelForce_) * 0.35;
                sum += panel_.tick(panelForce_) * p[PanelLevel] * 0.8;
            }
            sum += wash_.band(white) * p[WashLevel] * loud * swell_ * 0.55;
            sum += plunge_.low(pink) * p[PlungeLevel] * loud * swell_ * 1.8;
            if (p[WaveLevel] > 0.0) {
                breakNow_ += (waveBreak_ - breakNow_) * 0.002;
                foamNow_ += (waveFoam_ - foamNow_) * 0.002;
                dragNow_ += (waveDrag_ - dragNow_) * 0.002;
                // Breaking water is a crowd of collapsing air pockets, so the noise is lumpy.
                lump_ += 0.012 * (rng_.exponential() - lump_);
                if (rng_.uniform() < (dragNow_ * 900.0 + foamNow_ * 260.0) * dt_) drag_.hit(rng_, 0.14 * rng_.scattered());
                const double body = breaker_.band(pink * 2.0) * (0.5 + 0.5 * lump_) + roll_.low(pink) * 7.0;
                sum += (body * breakNow_ * 1.5 + foam_.band(white) * foamNow_ * 0.55 + drag_.tick()) * p[WaveLevel] * loud;
            }
            out[n] = sum;
        }
        roll_.cutoff(110.0, rate_);
    }
private:
    struct Wave { bool active{}; double age{}, height{}, rise{}, fall{}; };

    void spawn_bubble(const double* p, double amplitude) noexcept {
        const double small = std::min(p[BubbleSmall], p[BubbleLarge]), large = std::max(p[BubbleSmall], p[BubbleLarge]);
        const double radius = small * std::pow(large / small, std::pow(rng_.uniform(), 1.6));
        // Large bubbles are rarer but louder.
        bubbles_.spawn(rng_, radius, amplitude * std::pow(radius / large, 0.55) * rng_.range(0.2, 1.0), p[BubbleRise] * (rng_.uniform() < 0.7 ? 1.0 : 0.1));
    }
    void run_waves(const double* p, double seconds) noexcept {
        untilWave_ -= seconds;
        if (untilWave_ <= 0.0) {
            const double wild = p[WaveIrregular];
            Wave* slot = &waves_[0];
            for (Wave& wave : waves_) { if (!wave.active) { slot = &wave; break; } if (wave.age > slot->age) slot = &wave; }
            // Rayleigh-distributed heights, as in a real sea.
            const double rayleigh = std::sqrt(rng_.exponential()) * 0.95;
            *slot = {true, 0.0, std::min(1.8, lerp(0.85, 0.25 + rayleigh, wild)),
                     lerp(1.7, 0.30, p[WavePlunge]) * rng_.range(0.8, 1.2), rng_.range(0.8, 1.3)};
            untilWave_ = p[WavePeriod] * std::max(0.3, 1.0 + 0.35 * wild * rng_.gauss());
        }
        waveBreak_ = waveFoam_ = waveDrag_ = 0.0;
        const double scale = std::sqrt(p[WavePeriod] / 8.0);
        for (Wave& wave : waves_) {
            if (!wave.active) continue;
            wave.age += seconds;
            const double crash = wave.age - wave.rise * scale;
            const double build = crash < 0.0 ? std::pow(clamp01(wave.age / (wave.rise * scale)), 2.5) : std::exp(-crash / (0.9 * wave.fall * scale));
            const double foam = crash < 0.0 ? 0.0 : (1.0 - std::exp(-crash / 0.35)) * std::exp(-crash / (2.1 * wave.fall * scale));
            const double drag = crash < 1.2 ? 0.0 : smooth01((crash - 1.2) / (1.4 * scale)) * std::exp(-(crash - 1.2) / (2.4 * scale));
            waveBreak_ += build * wave.height;
            waveFoam_ += foam * wave.height;
            waveDrag_ += drag * wave.height * p[Backwash];
            if (crash > 16.0 * scale) wave.active = false;
        }
    }
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    Pink pink_;
    Gust swellNoise_;
    BubblePool bubbles_;
    GrainBank drops_, drag_;
    ModalBody panel_;
    Svf wash_, plunge_, breaker_, foam_;
    OnePole roll_;
    std::array<Wave, 4> waves_{};
    double swell_{1.0}, panelForce_{}, untilWave_{}, waveBreak_{}, waveFoam_{}, waveDrag_{};
    double breakNow_{}, foamNow_{}, dragNow_{}, lump_{1.0};
};

#define DVE_PROC_WIND(X) \
    X(WindSpeed, "wind_speed", "Wind speed", "Drive", "", 0, 1, 0.5, Linear, "0 = calm, 1 = storm") \
    X(Gustiness, "gustiness", "Gustiness", "Drive", "", 0, 1, 0.5, Linear, "") \
    X(GustRate, "gust_rate", "Gust rate", "Drive", "Hz", 0.02, 3, 0.18, Logarithmic, "") \
    X(AirLevel, "air_level", "Air level", "Air", "", 0, 2, 0.8, Linear, "Broad rush of air") \
    X(AirHz, "air_hz", "Air pitch", "Air", "Hz", 60, 4000, 420, Logarithmic, "Rises with the wind") \
    X(LowLevel, "low_level", "Buffeting", "Air", "", 0, 2, 0.5, Linear, "Low pressure swings") \
    X(HowlLevel, "howl_level", "Howl", "Howl", "", 0, 2, 0.4, Linear, "Wind across gaps, eaves and canyons") \
    X(HowlHz, "howl_hz", "Howl pitch", "Howl", "Hz", 60, 3000, 420, Logarithmic, "") \
    X(HowlFocus, "howl_focus", "Howl focus", "Howl", "", 1, 60, 14, Logarithmic, "Low = breathy, high = moaning tone") \
    X(HowlGlide, "howl_glide", "Howl glide", "Howl", "", 0, 1, 0.5, Linear, "How far gusts bend the pitch") \
    X(WhistleAmount, "whistle_level", "Wire whistle", "Howl", "", 0, 1, 0, Linear, "Thin wires and cracks in strong wind") \
    X(WireHz, "whistle_hz", "Whistle pitch", "Howl", "Hz", 300, 8000, 1800, Logarithmic, "") \
    X(LeafLevel, "leaf_level", "Leaves", "Foliage", "", 0, 2, 0, Linear, "") \
    X(LeafHz, "leaf_hz", "Leaf pitch", "Foliage", "Hz", 500, 10000, 4200, Logarithmic, "Pine is soft and low, dry oak is bright") \
    X(LeafDensity, "leaf_density", "Leaf density", "Foliage", "/s", 20, 9000, 2500, Logarithmic, "") \
    X(LeafCrisp, "leaf_crispness", "Leaf crispness", "Foliage", "", 0, 1, 0.4, Linear, "0 = soft rustle, 1 = dry rattle") \
    X(Creaks, "creaks", "Branch creaks", "Foliage", "", 0, 1, 0, Linear, "") \
    X(FlapLevel, "flap_level", "Flapping cloth", "Cloth", "", 0, 2, 0, Linear, "Flags, tents, sails") \
    X(FlapHz, "flap_hz", "Flap rate", "Cloth", "Hz", 0.5, 25, 6, Logarithmic, "")

enum WindParameter : std::size_t { kWindBase = kCommonCount - 1, DVE_PROC_WIND(DVE_PROC_ENUM) kWindEnd };
constexpr ProceduralParameterInfo kWindInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_WIND(DVE_PROC_INFO)};
static_assert(std::size(kWindInfo) == kWindEnd && kWindEnd <= kMaxProceduralParameters);

class WindModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
        for (int i = 0; i < 4000; ++i) (void)gust_.tick(rng_, 0.2, 0.01); // start mid-weather
    }
    void control(const double* p) noexcept override {
        p_ = p;
        const double seconds = static_cast<double>(kControlFrames) * dt_;
        const double turbulence = gust_.tick(rng_, p[GustRate], seconds);
        speedTarget_ = p[WindSpeed] * std::clamp(1.0 + 0.55 * p[Gustiness] * turbulence, 0.05, 2.2);
        // Leaves answer a gust late and settle slowly.
        leafWind_ += (speedTarget_ - leafWind_) * std::min(1.0, seconds / (speedTarget_ > leafWind_ ? 0.25 : 0.9));
        const double v = speedTarget_;
        air_.set(p[AirHz] * (0.35 + 1.3 * v), 0.45, rate_);
        airTop_.set(p[AirHz] * (1.6 + 4.0 * v), 0.4, rate_);
        low_.set(38.0 + 45.0 * v, 0.8, rate_);
        static constexpr std::array<double, 3> gaps{1.0, 1.47, 2.23};
        for (std::size_t i = 0; i < howl_.size(); ++i) {
            const double local = howlNoise_[i].tick(rng_, 0.5, seconds);
            const double bend = std::exp2(p[HowlGlide] * (1.4 * (v - 0.5) + 0.16 * local));
            howl_[i].set(p[HowlHz] * gaps[i] * bend, p[HowlFocus] * (1.0 - 0.18 * static_cast<double>(i)), rate_);
            howl2_[i].set(p[HowlHz] * gaps[i] * bend * 1.01, p[HowlFocus] * 0.6, rate_);
            // Each opening only sings in its own range of wind speeds.
            const double lock = std::exp(-std::pow((v - (0.45 + 0.25 * static_cast<double>(i))) / 0.38, 2.0));
            howlGain_[i] = lock * std::exp(0.4 * local) * std::sqrt(p[HowlFocus]) * 1.3;
        }
        wire_.set(p[WireHz] * std::exp2(0.8 * (v - 0.6)), 45.0, rate_);
        leaf_.configure(p[LeafHz], 1.5, lerp(0.8, 3.0, p[LeafCrisp]), rate_);
        leaf_.flush();
        leafBed_.set(p[LeafHz] * 0.9, 0.45, rate_);
        if (p[Creaks] > 0.0 && rng_.uniform() < p[Creaks] * v * v * seconds * 0.9 && creakLeft_ <= 0.0) {
            creakLeft_ = creakTotal_ = rng_.range(0.3, 1.1);
            creakHz_ = rng_.range(35.0, 95.0);
            static constexpr std::array<double, 3> wood{430.0, 910.0, 1720.0};
            const double tree = rng_.range(0.7, 1.3);
            for (std::size_t i = 0; i < creak_.size(); ++i) creak_[i].set(wood[i] * tree, 70.0 + 50.0 * static_cast<double>(i), rate_);
        }
        for (Mode& mode : creak_) mode.flush();
        flap_.set(500.0 + 1500.0 * v, 0.6, rate_);
    }
    void trigger(double) noexcept override {}
    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double density = p[LeafDensity] * leafWind_ * leafWind_ * 1.6 * dt_;
        for (std::size_t n = 0; n < frames; ++n) {
            speed_ += (speedTarget_ - speed_) * 0.0015;
            const double power = speed_ * speed_ * 1.7 + 0.08 * speed_;
            const double white = rng_.white();
            const double pink = pink_.tick(white);
            double sum = (air_.band(pink * 2.0) + 0.25 * airTop_.band(white) * speed_) * p[AirLevel] * power * 1.7;
            sum += low_.low(pink) * p[LowLevel] * power * 3.2;
            for (std::size_t i = 0; i < howl_.size(); ++i) {
                howlLevel_[i] += (howlGain_[i] - howlLevel_[i]) * 0.0004;
                sum += howl2_[i].band(howl_[i].band(white)) * howlLevel_[i] * p[HowlLevel] * power * 1.5;
            }
            if (p[WhistleAmount] > 0.0) sum += wire_.band(white) * p[WhistleAmount] * power * std::max(0.0, speed_ - 0.35) * 9.0;
            if (p[LeafLevel] > 0.0) {
                if (rng_.uniform() < density) leaf_.hit(rng_, rng_.scattered() * (0.2 + 0.5 * p[LeafCrisp]) * p[LeafLevel] * 0.6);
                sum += leaf_.tick() + leafBed_.band(white) * p[LeafLevel] * leafWind_ * leafWind_ * (1.1 - 0.7 * p[LeafCrisp]) * 0.8;
            }
            if (creakLeft_ > 0.0) {
                const double t = 1.0 - creakLeft_ / creakTotal_;
                creakPhase_ += creakHz_ * (0.6 + 0.9 * std::sin(kPi * t)) * dt_ * (1.0 + 0.2 * white);
                double impulse{};
                if (creakPhase_ >= 1.0) { creakPhase_ -= 1.0; impulse = std::sin(kPi * t) * rng_.range(0.5, 1.0); }
                for (std::size_t i = 0; i < creak_.size(); ++i) sum += creak_[i].tick(impulse) * 0.10 * p[Creaks] / static_cast<double>(i + 1U);
                creakLeft_ -= dt_;
            }
            if (p[FlapLevel] > 0.0) {
                flapPhase_ += p[FlapHz] * (0.4 + speed_) * flapTrim_ * dt_;
                if (flapPhase_ >= 1.0) { flapPhase_ -= 1.0; flapTrim_ = std::exp2(0.45 * rng_.gauss()); flapHit_ = rng_.range(0.3, 1.0); }
                const double snap = std::exp(-flapPhase_ * 16.0) * flapHit_;
                sum += (flap_.band(white) * (0.12 + 2.2 * snap) + 0.5 * snap * std::sin(kTau * flapPhase_ * 9.0)) * p[FlapLevel] * power;
            }
            out[n] = sum;
        }
    }
private:
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    Pink pink_;
    Gust gust_;
    std::array<Gust, 3> howlNoise_{};
    std::array<Svf, 3> howl_{}, howl2_{};
    std::array<double, 3> howlGain_{}, howlLevel_{};
    std::array<Mode, 3> creak_{};
    GrainBank leaf_;
    Svf air_, airTop_, low_, wire_, leafBed_, flap_;
    double speedTarget_{}, speed_{}, leafWind_{};
    double creakLeft_{}, creakTotal_{1.0}, creakHz_{60.0}, creakPhase_{};
    double flapPhase_{}, flapTrim_{1.0}, flapHit_{0.6};
};

#define DVE_PROC_FIRE(X) \
    X(Heat, "heat", "Intensity", "Drive", "", 0, 1, 0.5, Linear, "") \
    X(FireSize, "fire_size", "Fire size", "Drive", "m", 0.05, 40, 0.8, Logarithmic, "Bigger fires flicker slower and roar lower") \
    X(FireWind, "fire_wind", "Draught", "Drive", "", 0, 1, 0.3, Linear, "Gusts feeding the fire") \
    X(RoarLevel, "roar_level", "Roar", "Flames", "", 0, 2, 0.6, Linear, "") \
    X(FireRoarHz, "roar_hz", "Roar pitch", "Flames", "Hz", 40, 1500, 260, Logarithmic, "") \
    X(Flutter, "flutter", "Flame flutter", "Flames", "", 0, 1, 0.5, Linear, "Flames lapping") \
    X(HissAmount, "hiss_level", "Hiss", "Flames", "", 0, 2, 0.25, Linear, "Steam and sap") \
    X(FireHissHz, "hiss_hz", "Hiss pitch", "Flames", "Hz", 1000, 12000, 5500, Logarithmic, "") \
    X(CrackleRate, "crackle_rate", "Crackle rate", "Crackle", "/s", 0, 400, 14, Linear, "") \
    X(CrackleHz, "crackle_hz", "Crackle pitch", "Crackle", "Hz", 300, 10000, 3200, Logarithmic, "") \
    X(CrackleSpread, "crackle_spread", "Crackle variety", "Crackle", "oct", 0, 4, 2, Linear, "") \
    X(CrackleRing, "crackle_ring", "Crackle ring", "Crackle", "ms", 0.3, 20, 1.6, Logarithmic, "") \
    X(CrackleCluster, "crackle_cluster", "Clustering", "Crackle", "", 0, 0.95, 0.6, Linear, "Each crack sets off more") \
    X(CrackleLevel, "crackle_level", "Crackle level", "Crackle", "", 0, 2, 1, Linear, "") \
    X(PopRate, "pop_rate", "Pop rate", "Crackle", "/s", 0, 20, 0.7, Linear, "Big sap pockets bursting") \
    X(PopHz, "pop_hz", "Pop pitch", "Crackle", "Hz", 80, 2500, 550, Logarithmic, "") \
    X(PopLevel, "pop_level", "Pop level", "Crackle", "", 0, 2, 0.8, Linear, "")

enum FireParameter : std::size_t { kFireBase = kCommonCount - 1, DVE_PROC_FIRE(DVE_PROC_ENUM) kFireEnd };
constexpr ProceduralParameterInfo kFireInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_FIRE(DVE_PROC_INFO)};
static_assert(std::size(kFireInfo) == kFireEnd && kFireEnd <= kMaxProceduralParameters);

class FireModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
    }
    void control(const double* p) noexcept override {
        p_ = p;
        const double seconds = static_cast<double>(kControlFrames) * dt_;
        // Pool fires puff at about 1.5/sqrt(diameter) Hz.
        const double puff = 1.5 / std::sqrt(p[FireSize]);
        const double flicker = flickerNoise_.tick(rng_, puff * 1.5, seconds);
        const double draught = draughtNoise_.tick(rng_, 0.22, seconds);
        const double lap = lapNoise_.tick(rng_, 9.0 + 3.0 * puff, seconds);
        heat_ = p[Heat] * std::exp(0.4 * p[FireWind] * draught);
        flame_ = heat_ * std::exp(p[Flutter] * (0.40 * flicker + 0.45 * lap) - 0.15 * p[Flutter]);
        roar_.set(p[FireRoarHz] * (0.6 + 0.6 * heat_ + 0.15 * flicker * p[Flutter]), 0.5, rate_);
        deep_.set(p[FireRoarHz] * 0.32, 0.6, rate_);
        hiss_.set(p[FireHissHz], 0.6, rate_);
        const double sizzle = sizzleNoise_.tick(rng_, 0.7, seconds);
        sizzle_ = std::max(0.0, 0.3 + 0.7 * sizzle);
        crackle_.configure(p[CrackleHz], p[CrackleSpread], p[CrackleRing], rate_);
        pops_.configure(p[PopHz], 1.4, 14.0, rate_);
        crackle_.flush();
        pops_.flush();
        excite_ *= std::exp(-seconds / 0.09);
    }
    void trigger(double) noexcept override {}
    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double background = p[CrackleRate] * heat_ * (1.0 - p[CrackleCluster]);
        for (std::size_t n = 0; n < frames; ++n) {
            const double white = rng_.white();
            const double pink = pink_.tick(white);
            level_ += (flame_ - level_) * 0.004;
            hissNow_ += (sizzle_ - hissNow_) * 0.001;
            double sum = (roar_.band(pink * 2.0) + deep_.low(pink) * 1.6) * level_ * p[RoarLevel] * 1.8;
            sum += hiss_.band(white) * hissNow_ * heat_ * p[HissAmount] * 0.5;
            // Self-exciting process: cracks come in flurries with quiet between them.
            if (rng_.uniform() < (background + excite_) * dt_) {
                const double size = std::min(7.0, 0.3 / std::sqrt(rng_.uniform() + 0.002));
                crackle_.hit(rng_, size * p[CrackleLevel] * 0.45);
                click_ += size * p[CrackleLevel] * 0.12;
                excite_ += p[CrackleCluster] / 0.09;
                excite_ = std::min(excite_, 600.0);
            }
            if (rng_.uniform() < p[PopRate] * heat_ * dt_) {
                const double size = rng_.range(0.4, 1.0);
                pops_.hit(rng_, size * p[PopLevel] * 0.9);
                click_ += size * p[PopLevel] * 0.4;
                excite_ += 40.0;
            }
            click_ *= 0.86;
            out[n] = sum + crackle_.tick() + pops_.tick() + click_ * white;
        }
    }
private:
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    Pink pink_;
    Gust flickerNoise_, draughtNoise_, lapNoise_, sizzleNoise_;
    GrainBank crackle_, pops_;
    Svf roar_, deep_, hiss_;
    double heat_{}, flame_{}, level_{}, sizzle_{}, hissNow_{}, excite_{}, click_{};
};

} // namespace

ModelEntry surface_model() noexcept {
    return {"surface", kSurfaceInfo, "weight", [] { return std::unique_ptr<Model>(std::make_unique<SurfaceModel>()); }};
}
ModelEntry water_model() noexcept {
    return {"water", kWaterInfo, "amount", [] { return std::unique_ptr<Model>(std::make_unique<WaterModel>()); }};
}
ModelEntry wind_model() noexcept {
    return {"wind", kWindInfo, "wind_speed", [] { return std::unique_ptr<Model>(std::make_unique<WindModel>()); }};
}
ModelEntry fire_model() noexcept {
    return {"fire", kFireInfo, "heat", [] { return std::unique_ptr<Model>(std::make_unique<FireModel>()); }};
}

} // namespace dve::audio::procedural
