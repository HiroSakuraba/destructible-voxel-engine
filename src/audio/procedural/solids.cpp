// Struck, breaking, scraped and exploding solids.

#include "model.hpp"

namespace dve::audio::procedural {

void ModalBody::configure(const Settings& s, double rate) noexcept {
    if (configured && s == applied) return;
    applied = s;
    configured = true;
    const double length = std::max(0.004, s.size);
    const double height = length * s.thickness;
    std::array<double, 400> hz{};
    std::size_t found{};
    const auto add = [&](double value) { if (found < hz.size()) hz[found++] = value; };
    switch (s.shape) {
        case 1: { // thin plate, simply supported
            const double k = 0.453 * s.soundSpeed * height;
            for (int m = 1; m <= 20; ++m) for (int n = 1; n <= 20; ++n) {
                const double a = m / length, b = n / (length * 0.72);
                add(k * (a * a + b * b));
            }
            break;
        }
        case 2: { // solid block, longitudinal standing waves
            const double k = s.soundSpeed / (2.0 * length);
            for (int l = 0; l <= 5; ++l) for (int m = 0; m <= 5; ++m) for (int n = 0; n <= 5; ++n) {
                if (l + m + n == 0) continue;
                const double a = l * 0.62, b = m / 1.2, c = n / 0.93;
                add(k * std::sqrt(a * a + b * b + c * c));
            }
            break;
        }
        case 3: { // bell or bowl: tuned partials with split pairs that beat
            static constexpr std::array<double, 12> partials{0.5, 1.0, 1.183, 1.506, 2.0, 2.514, 2.662, 3.011, 4.166, 5.433, 6.796, 8.215};
            const double base = 1.9 * s.soundSpeed * height / (length * length);
            for (const double partial : partials) { add(base * partial); add(base * partial * (1.0 + 0.0025 + 0.02 * s.irregularity)); }
            break;
        }
        default: { // free bar; a tube bends like a much thicker bar
            const double k = 1.028 * s.soundSpeed * height / (length * length) * (s.shape == 4 ? 1.35 : 1.0);
            for (int m = 1; m <= 12; ++m) {
                const double ratio = (2.0 * m + 1.0) / 3.0112;
                add(k * ratio * ratio);
                // Bending across the narrower side.
                add(k * ratio * ratio * (s.shape == 4 ? 1.006 : 1.63));
            }
        }
    }
    std::sort(hz.begin(), hz.begin() + static_cast<std::ptrdiff_t>(found));
    const double ceiling = std::min(16000.0, rate * 0.40);
    const auto* low = std::lower_bound(hz.data(), hz.data() + found, 25.0);
    const auto* high = std::upper_bound(low, static_cast<const double*>(hz.data() + found), ceiling);
    const std::size_t audible = static_cast<std::size_t>(high - low);
    count = 0U;
    double norm{};
    const std::size_t wanted = static_cast<std::size_t>(std::clamp(s.modes, 1, static_cast<int>(kModes)));
    double first{};
    // The lowest modes give the pitch and are all kept; the crowded upper ones are sampled so a
    // large thin sheet still reaches the treble.
    const std::size_t dense = audible <= wanted ? audible : wanted * 2U / 5U;
    for (std::size_t i = 0; i < std::max<std::size_t>(1U, std::min(audible, wanted)); ++i) {
        std::size_t pick = i;
        if (i >= dense) {
            const double t = static_cast<double>(i - dense + 1U) / static_cast<double>(wanted - dense);
            pick = std::max(i, static_cast<std::size_t>(static_cast<double>(dense) * std::pow(static_cast<double>(audible - 1U) / static_cast<double>(std::max<std::size_t>(1U, dense)), t)));
        }
        const double f = (audible == 0U ? ceiling : low[std::min(pick, audible - 1U)]) * (1.0 + s.irregularity * detune[count]);
        const double safe = std::min(f, rate * 0.42);
        if (count == 0U) first = safe;
        const double loss = kPi * s.damping * safe * std::pow(std::max(0.2, safe / 1000.0), s.dampingTilt) + s.support;
        modes[count].set(safe, loss, rate);
        // A body much smaller than the wavelength barely moves the air around it.
        const double wavelengths = kTau * safe / 343.0 * length * 0.5;
        const double radiation = wavelengths / std::sqrt(1.0 + wavelengths * wavelengths);
        gains[count] = std::pow(safe / first, s.brightness / 6.0206 - 0.25) * radiation;
        norm += gains[count] * gains[count];
        ++count;
    }
    norm = norm > 0.0 ? 1.0 / std::sqrt(norm) : 0.0;
    for (std::size_t i = 0; i < count; ++i) gains[i] *= norm;
    for (std::size_t i = count; i < kModes; ++i) { modes[i].re = modes[i].im = 0.0; gains[i] = 0.0; }
}

void ShardPool::start(Rng& rng, int pieces, double delaySeconds) noexcept {
    remaining = total = pieces;
    untilNext = delaySeconds + spread * 0.02 * rng.exponential();
}

void ShardPool::spawn(Rng& rng, double rate) noexcept {
    Shard* slot = &shards[0];
    double quietest = 1.0e300;
    for (Shard& shard : shards) {
        if (!shard.active) { slot = &shard; break; }
        const double loudness = shard.modes[0].energy() + shard.velocity * shard.velocity * 0.05;
        if (loudness < quietest) { quietest = loudness; slot = &shard; }
    }
    *slot = {};
    slot->active = true;
    // Small pieces vastly outnumber large ones; large ones are lower and louder.
    const double size = std::pow(rng.uniform() + 0.02, 0.5);
    const double pitch = hz * std::exp2(sizeRange * (0.5 - (1.0 - size)) * -1.0) * std::exp2(0.25 * rng.gauss());
    static constexpr std::array<double, 3> ratios{1.0, 1.83, 2.71};
    for (std::size_t i = 0; i < 3; ++i) {
        const double f = std::clamp(pitch * ratios[i] * (1.0 + 0.12 * rng.white()), 60.0, rate * 0.42);
        slot->modes[i].set(f, 6.9 / std::max(0.002, ring * rng.range(0.5, 1.6)) * (1.0 + 0.5 * static_cast<double>(i)), rate);
        slot->gains[i] = rng.range(0.4, 1.0) / (1.0 + 0.7 * static_cast<double>(i));
    }
    slot->velocity = level * (1.15 - size) * rng.range(0.25, 1.0) + level * 0.08;
    slot->bounce = std::clamp(restitution * rng.range(0.7, 1.15), 0.0, 0.92);
    slot->gap = rng.range(0.05, 0.22) * (0.4 + spread * 0.5);
    slot->bouncesLeft = slot->bounce < 0.05 ? 1 : 9;
}

double ShardPool::tick(Rng& rng, double rate) noexcept {
    const double dt = 1.0 / rate;
    if (remaining > 0) {
        untilNext -= dt;
        while (untilNext <= 0.0 && remaining > 0) {
            spawn(rng, rate);
            --remaining;
            // Exponentially thinning arrivals: dense at first, then stragglers.
            untilNext += spread * rng.exponential() * 0.42 / static_cast<double>(remaining + 1);
        }
    }
    double sum{};
    for (Shard& shard : shards) {
        if (!shard.active) continue;
        double hit{};
        if (shard.bouncesLeft > 0) {
            shard.wait -= dt;
            if (shard.wait <= 0.0) {
                hit = shard.velocity;
                shard.velocity *= shard.bounce;
                shard.gap *= shard.bounce * rng.range(0.85, 1.1);
                shard.wait = shard.gap;
                if (--shard.bouncesLeft == 0 || shard.gap < 0.004) shard.bouncesLeft = 0;
            }
        }
        for (std::size_t i = 0; i < 3; ++i)
            sum += shard.modes[i].tick(hit == 0.0 ? 0.0 : hit * rng.range(0.6, 1.0)) * shard.gains[i];
    }
    return sum;
}

void ShardPool::flush() noexcept {
    for (Shard& shard : shards) {
        if (!shard.active || shard.bouncesLeft > 0) continue;
        double energy{};
        for (const Mode& mode : shard.modes) energy += mode.energy();
        if (energy < 1.0e-12) shard.active = false;
    }
}

bool ShardPool::busy() const noexcept {
    if (remaining > 0) return true;
    return std::any_of(shards.begin(), shards.end(), [](const Shard& s) { return s.active; });
}

namespace {

#define DVE_PROC_BODY(X) \
    X(Shape, "shape", "Shape", "Object", "", 0, 4, 2, Integer, "0 bar, 1 plate, 2 block, 3 bell, 4 tube") \
    X(Size, "size", "Size", "Object", "m", 0.01, 8, 0.3, Logarithmic, "Longest side: bigger is lower") \
    X(Thickness, "thickness", "Thickness", "Object", "", 0.002, 0.5, 0.05, Logarithmic, "Fraction of the size") \
    X(SoundSpeed, "sound_speed", "Stiffness", "Object", "m/s", 100, 7000, 4000, Logarithmic, "Speed of sound in the material: steel 5200, stone 4000, wood 3500, brick 2800") \
    X(Damping, "damping", "Damping", "Object", "", 0.0002, 0.3, 0.012, Logarithmic, "Material loss: bronze 0.0005, steel 0.002, stone 0.01, wood 0.03, mud 0.2") \
    X(DampingTilt, "damping_tilt", "Treble damping", "Object", "", -0.5, 1.5, 0.2, Linear, "How much faster high tones die") \
    X(Support, "support", "Held or resting", "Object", "1/s", 0, 200, 8, Linear, "0 = hanging free, high = lying on soft ground") \
    X(Irregularity, "irregularity", "Irregularity", "Object", "", 0, 0.3, 0.03, Linear, "Cracks and uneven shape detune the modes") \
    X(Brightness, "brightness", "Brightness", "Object", "dB/oct", -12, 12, 0, Linear, "") \
    X(Modes, "modes", "Modes", "Object", "", 1, 32, 24, Integer, "Detail versus CPU")

#define DVE_PROC_IMPACT(X) \
    X(Strength, "strength", "Impact strength", "Strike", "", 0.02, 1, 0.8, Linear, "Harder hits are louder and brighter") \
    X(Hardness, "hardness", "Striker hardness", "Strike", "", 0, 1, 0.7, Linear, "0 = rubber mallet, 1 = steel on steel") \
    X(Position, "position", "Strike position", "Strike", "", 0, 1, 0.3, Linear, "0.5 = centre") \
    X(Click, "click", "Contact click", "Strike", "", 0, 1, 0.25, Linear, "") \
    X(Repeats, "repeats", "Bounces", "Strike", "", 0, 12, 0, Integer, "The whole object bounces") \
    X(RepeatGap, "repeat_gap", "First bounce", "Strike", "s", 0.03, 1, 0.25, Logarithmic, "") \
    DVE_PROC_BODY(X) \
    X(BodyLevel, "body_level", "Ring level", "Object", "", 0, 2, 1, Linear, "") \
    X(Crack, "crack", "Cracking", "Fracture", "", 0, 2, 0, Linear, "Tearing and splitting before it gives way") \
    X(CrackTime, "crack_time", "Cracking time", "Fracture", "s", 0.005, 3, 0.08, Logarithmic, "") \
    X(CrackDensity, "crack_density", "Crack density", "Fracture", "/s", 20, 8000, 900, Logarithmic, "Wood is sparse, glass is dense") \
    X(CrackHz, "crack_hz", "Crack pitch", "Fracture", "Hz", 150, 12000, 2500, Logarithmic, "") \
    X(Shards, "shards", "Pieces", "Debris", "", 0, 250, 0, Integer, "") \
    X(ShardHz, "shard_hz", "Piece pitch", "Debris", "Hz", 100, 12000, 3000, Logarithmic, "") \
    X(ShardRange, "shard_range", "Piece size range", "Debris", "oct", 0, 5, 2, Linear, "") \
    X(ShardRing, "shard_ring", "Piece ring", "Debris", "s", 0.004, 1.5, 0.04, Logarithmic, "Glass rings, concrete does not") \
    X(ShardBounce, "shard_bounce", "Piece bounce", "Debris", "", 0, 0.9, 0.4, Linear, "") \
    X(ShardTime, "shard_time", "Scatter time", "Debris", "s", 0.03, 8, 0.8, Logarithmic, "") \
    X(ShardLevel, "shard_level", "Piece level", "Debris", "", 0, 2, 0.6, Linear, "") \
    X(Thump, "thump", "Ground thump", "Weight", "", 0, 2, 0.3, Linear, "Mass felt through the ground") \
    X(ThumpHz, "thump_hz", "Thump pitch", "Weight", "Hz", 20, 250, 70, Logarithmic, "") \
    X(ThumpTime, "thump_time", "Thump length", "Weight", "s", 0.02, 1.5, 0.12, Logarithmic, "") \
    X(Falls, "falls", "Falling weights", "Weight", "", 0, 24, 0, Integer, "Heavy pieces landing one after another") \
    X(Dust, "dust", "Dust and grit", "Weight", "", 0, 2, 0.1, Linear, "Soft tail of fine material") \
    X(DustTime, "dust_time", "Dust time", "Weight", "s", 0.03, 6, 0.4, Logarithmic, "") \
    X(DustHz, "dust_hz", "Dust pitch", "Weight", "Hz", 150, 10000, 1800, Logarithmic, "")

enum ImpactParameter : std::size_t { kImpactBase = kCommonCount - 1, DVE_PROC_IMPACT(DVE_PROC_ENUM) kImpactEnd };
constexpr ProceduralParameterInfo kImpactInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_IMPACT(DVE_PROC_INFO)};
static_assert(std::size(kImpactInfo) == kImpactEnd && kImpactEnd <= kMaxProceduralParameters);

class ImpactModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
        body_.roll_object(rng_);
        body_.roll_strike(rng_, 0.3, 0.0);
    }
    void control(const double* p) noexcept override {
        p_ = p;
        body_.configure({static_cast<int>(p[Shape]), p[Size] * sizeTrim_, p[Thickness], p[SoundSpeed], p[Damping],
                         p[DampingTilt], p[Support], p[Irregularity], p[Brightness], static_cast<int>(p[Modes])}, rate_);
        crack_.configure(p[CrackHz], 1.8, 3.5, rate_);
        dustTone_.set(p[DustHz], 0.6, rate_);
        fallThuds_.configure(p[ThumpHz] * 1.25, 0.8, p[ThumpTime] * 700.0, rate_);
        fallThuds_.flush();
        shards_.hz = p[ShardHz];
        shards_.sizeRange = p[ShardRange];
        shards_.ring = p[ShardRing];
        shards_.restitution = p[ShardBounce];
        shards_.spread = p[ShardTime];
        shards_.level = p[ShardLevel] * hitStrength_ * 0.5;
        body_.flush();
        crack_.flush();
        shards_.flush();
        if (thumpAmp_ < 1.0e-7) thumpAmp_ = 0.0;
        if (dustAmp_ < 1.0e-7) dustAmp_ = 0.0;
        if (crackAmp_ < 1.0e-5) crackAmp_ = 0.0;
    }
    void trigger(double velocity) noexcept override {
        const double* p = p_;
        const double vary = p[Variation];
        hitStrength_ = std::clamp(velocity * p[Strength] * (1.0 + 0.15 * vary * rng_.gauss()), 0.01, 1.3);
        // Something that shatters is a new object every time; something that rings is the same one.
        const bool breaks = p[Shards] > 0.5 || p[Crack] > 0.3;
        sizeTrim_ = std::exp2((breaks ? 0.30 : 0.015) * vary * rng_.gauss());
        if (breaks && vary > 0.0) body_.roll_object(rng_);
        strike(hitStrength_);
        repeatsLeft_ = static_cast<int>(p[Repeats]);
        repeatGap_ = p[RepeatGap] * (1.0 + 0.2 * vary * rng_.white());
        repeatWait_ = repeatGap_;
        repeatStrength_ = hitStrength_;
        crackAmp_ = p[Crack] * hitStrength_;
        dustAmp_ = p[Dust] * hitStrength_;
        fallsLeft_ = static_cast<int>(p[Falls]);
        fallWait_ = p[ShardTime] * 0.10 * rng_.exponential();
        dustRise_ = 0.0;
        shards_.level = p[ShardLevel] * hitStrength_ * 0.5;
        const double pieces = p[Shards] * (0.35 + 0.65 * hitStrength_) * (1.0 + 0.25 * vary * rng_.white());
        shards_.start(rng_, static_cast<int>(pieces + 0.5), std::min(0.3, p[CrackTime] * 0.4) * (p[Crack] > 0.0 ? 1.0 : 0.0));
        control(p);
    }
    bool sustained() const noexcept override { return false; }
    bool pending() const noexcept override { return repeatsLeft_ > 0 || fallsLeft_ > 0 || shards_.busy() || crackAmp_ > 1.0e-4; }

    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double crackKeep = std::exp(-3.0 * dt_ / p[CrackTime]);
        const double thumpKeep = std::exp(-6.9 * dt_ / (p[ThumpTime] * thumpLength_));
        const double dustKeep = std::exp(-6.9 * dt_ / p[DustTime]);
        const double dustAttack = std::min(1.0, dt_ / (0.02 + 0.06 * p[DustTime]));
        for (std::size_t n = 0; n < frames; ++n) {
            if (repeatsLeft_ > 0 && (repeatWait_ -= dt_) <= 0.0) {
                repeatStrength_ *= 0.62;
                repeatGap_ *= 0.68;
                repeatWait_ = repeatGap_;
                --repeatsLeft_;
                strike(repeatStrength_);
            }
            double force{};
            if (fallsLeft_ > 0 && (fallWait_ -= dt_) <= 0.0) {
                const double weight = rng_.range(0.2, 0.9) * hitStrength_;
                fallThuds_.hit(rng_, 1.6 * p[Thump] * weight);
                force += weight * 0.02 * rng_.white();
                dustAmp_ = std::min(p[Dust] * hitStrength_, dustAmp_ + p[Dust] * weight * 0.15);
                --fallsLeft_;
                fallWait_ = p[ShardTime] * 0.5 / p[Falls] * rng_.exponential() * 1.4;
            }
            if (contact_ < 1.0) {
                // Hertzian contact: the pulse is the hammer's low-pass filter.
                force += std::pow(std::sin(kPi * contact_), 1.5) * contactArea_ * contactForce_;
                contact_ += contactStep_;
            }
            double grain{};
            if (crackAmp_ > 0.0) {
                if (rng_.uniform() < p[CrackDensity] * dt_ * (0.25 + 0.75 * crackAmp_ / (p[Crack] + 1.0e-6))) {
                    // Heavy-tailed: mostly ticks, now and then a real snap that shakes the body.
                    const double snap = std::min(6.0, 0.35 / std::sqrt(rng_.uniform() + 0.003)) * crackAmp_;
                    crack_.hit(rng_, snap * 0.35);
                    grain = snap * 0.30 * rng_.white();
                }
                crackAmp_ *= crackKeep;
            }
            const double ring = body_.tick(force + grain) * p[BodyLevel];
            const double click = clickTone_.high(force) * contactClick_ * p[Click];
            // Pitch droops as the ground gives way.
            thumpPhase_ += kTau * p[ThumpHz] * thumpTrim_ * (0.8 + 0.7 * thumpAmp_ / (thumpPeak_ + 1.0e-9)) * dt_;
            if (thumpPhase_ > kTau) thumpPhase_ -= kTau;
            thumpRise_ += (1.0 - thumpRise_) * std::min(1.0, dt_ / 0.0025);
            // Ground is not a drum skin: part of the thump is soil and floor crumpling.
            const double crumple = thumpAmp_ > 0.0 ? thumpNoise_.low(rng_.white()) * 5.0 : 0.0;
            // The softer the contact, the more of it is crumpling rather than a clean tone.
            const double soft = 1.0 - p[Hardness];
            const double thump = (0.75 * (1.0 - 0.75 * soft * soft) * std::sin(thumpPhase_) + (1.0 + soft * soft) * crumple) * thumpAmp_ * thumpRise_;
            thumpAmp_ *= thumpKeep;
            double dust{};
            if (dustAmp_ > 0.0) {
                dustRise_ += (1.0 - dustRise_) * dustAttack;
                grit_ += 0.02 * (rng_.exponential() - grit_);
                dust = dustTone_.band(rng_.white()) * dustAmp_ * dustRise_ * (0.35 + 0.65 * grit_) * 0.8;
                dustAmp_ *= dustKeep;
            }
            out[n] = ring + click + crack_.tick() + shards_.tick(rng_, rate_) + thump + fallThuds_.tick() + dust;
        }
    }
private:
    void strike(double strength) noexcept {
        const double* p = p_;
        body_.roll_strike(rng_, p[Position], p[Variation]);
        // Contact shortens with stiffness and (weakly) with speed: hard, fast hits are bright.
        const double milliseconds = 9.0 * std::pow(0.011, p[Hardness]) * std::pow(std::max(0.03, strength), -0.2);
        contactStep_ = std::min(0.5, 1.0 / (milliseconds * 0.001 * rate_));
        contactArea_ = contactStep_ * 1.79; // unit-area pulse, whatever its length
        contactForce_ = strength * 1.5;
        contactClick_ = 0.5 / std::max(0.02, contactArea_);
        contact_ = 0.0;
        clickTone_.cutoff(1500.0, rate_);
        // With several weights to come, the first to land is just one of them.
        thumpAmp_ = thumpPeak_ = p[Thump] * strength * (p[Falls] >= 1.0 ? rng_.range(0.15, 0.8) : 1.0);
        const double vary = p[Variation];
        thumpTrim_ = std::exp2(0.22 * vary * rng_.gauss());
        thumpLength_ = std::exp2(0.35 * vary * rng_.gauss());
        thumpPhase_ = 0.9 * vary * rng_.white();
        thumpRise_ = 0.0;
        thumpNoise_.set(p[ThumpHz] * 1.7, 0.7, rate_);
    }
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    ModalBody body_;
    GrainBank crack_, fallThuds_;
    ShardPool shards_;
    Svf dustTone_, thumpNoise_;
    OnePole clickTone_;
    double contact_{1.0}, contactStep_{}, contactArea_{}, contactForce_{}, contactClick_{};
    double hitStrength_{1.0}, sizeTrim_{1.0}, crackAmp_{}, grit_{1.0};
    double thumpAmp_{}, thumpPeak_{}, thumpPhase_{}, thumpRise_{}, dustAmp_{}, dustRise_{};
    double thumpTrim_{1.0}, thumpLength_{1.0};
    double repeatGap_{}, repeatWait_{}, repeatStrength_{};
    int repeatsLeft_{}, fallsLeft_{};
    double fallWait_{};
};

#define DVE_PROC_FRICTION(X) \
    X(Motion, "motion", "Sliding speed", "Motion", "", 0, 1, 0.5, Linear, "0 = still and silent") \
    X(Pressure, "pressure", "Pressure", "Motion", "", 0, 1, 0.6, Linear, "") \
    X(Unsteady, "unsteady", "Unsteady hand", "Motion", "", 0, 1, 0.4, Linear, "Random changes in speed and pressure") \
    X(Stroke, "stroke", "Stroke time", "Motion", "s", 0, 6, 0, Linear, "0 = continuous; otherwise separate drags or door swings") \
    X(Stick, "stick", "Stick-slip", "Contact", "", 0, 1, 0.5, Linear, "0 = rough scrape, 1 = squeal or creak") \
    X(SlipLow, "slip_low", "Slow slip rate", "Contact", "Hz", 1, 3000, 60, Logarithmic, "") \
    X(SlipHigh, "slip_high", "Fast slip rate", "Contact", "Hz", 1, 5000, 220, Logarithmic, "") \
    X(SlipJitter, "slip_jitter", "Slip jitter", "Contact", "", 0, 1, 0.25, Linear, "") \
    X(SlipSharpness, "slip_sharpness", "Slip sharpness", "Contact", "", 0, 1, 0.6, Linear, "") \
    X(Grit, "grit", "Grit", "Contact", "", 0, 2, 0.5, Linear, "Separate asperities catching") \
    X(GritRate, "grit_rate", "Grit density", "Contact", "/s", 5, 12000, 1500, Logarithmic, "") \
    X(GritHz, "grit_hz", "Grit pitch", "Contact", "Hz", 100, 10000, 2200, Logarithmic, "") \
    X(ScrapeLevel, "scrape_level", "Scrape noise", "Contact", "", 0, 2, 0.4, Linear, "") \
    DVE_PROC_BODY(X) \
    X(FrictionBody, "body_level", "Ring level", "Object", "", 0, 2, 1, Linear, "")

namespace friction {
enum FrictionParameter : std::size_t { kFrictionBase = kCommonCount - 1, DVE_PROC_FRICTION(DVE_PROC_ENUM) kFrictionEnd };
constexpr ProceduralParameterInfo kFrictionInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_FRICTION(DVE_PROC_INFO)};
static_assert(std::size(kFrictionInfo) == kFrictionEnd && kFrictionEnd <= kMaxProceduralParameters);

class FrictionModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
        body_.roll_object(rng_);
        body_.roll_strike(rng_, 0.37, 0.0);
    }
    void control(const double* p) noexcept override {
        p_ = p;
        const double seconds = static_cast<double>(kControlFrames) * dt_;
        const double hand = std::exp(0.55 * p[Unsteady] * hand_.tick(rng_, 1.6, seconds));
        double swing = 1.0;
        if (p[Stroke] > 0.02) {
            stroke_ += seconds / (p[Stroke] * strokeTrim_);
            if (stroke_ >= 1.0) { stroke_ -= 1.0; strokeTrim_ = 1.0 + 0.35 * p[Variation] * rng_.white(); }
            swing = std::pow(std::max(0.0, std::sin(kPi * std::min(1.0, stroke_ / 0.8))), 0.7);
        }
        speed_ = clamp01(p[Motion] * hand * swing);
        moving_ = smooth01(p[Motion] * swing * 6.0);
        body_.configure({static_cast<int>(p[Shape]), p[Size], p[Thickness], p[SoundSpeed], p[Damping], p[DampingTilt],
                         p[Support] + 30.0 * p[Pressure], p[Irregularity], p[Brightness], static_cast<int>(p[Modes])}, rate_);
        grit_.configure(p[GritHz] * (0.6 + 0.7 * speed_), 1.6, 1.6, rate_);
        scrape_.set(p[GritHz] * (0.45 + 0.8 * speed_), 0.6, rate_);
        body_.flush();
        grit_.flush();
    }
    void trigger(double) noexcept override { stroke_ = 0.0; }
    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double slipHz = p[SlipLow] * std::pow(p[SlipHigh] / p[SlipLow], speed_);
        const double press = 0.25 + 0.75 * p[Pressure];
        const double release = lerp(0.4, 0.02, p[SlipSharpness]);
        for (std::size_t n = 0; n < frames; ++n) {
            level_ += (moving_ - level_) * dt_ * 90.0;
            phase_ += slipHz * period_ * dt_;
            if (phase_ >= 1.0) {
                phase_ -= std::floor(phase_);
                period_ = std::exp2(p[SlipJitter] * 0.7 * rng_.gauss());
                hold_ = 0.75 + 0.35 * rng_.uniform();
            }
            // Friction loads the object slowly, then lets go: a sawtooth force.
            const double saw = phase_ < 1.0 - release ? phase_ / (1.0 - release) : (1.0 - phase_) / release;
            const double slip = (saw - lastSaw_) * hold_;
            lastSaw_ = saw;
            const double white = rng_.white();
            const double rough = scrape_.band(white) * (0.25 + 0.75 * speed_);
            double catchForce{};
            if (rng_.uniform() < p[GritRate] * (0.1 + 0.9 * speed_) * dt_) {
                catchForce = rng_.scattered() * 0.4;
                grit_.hit(rng_, catchForce * p[Grit] * 0.35 * press * level_);
            }
            const double force = (slip * p[Stick] * 0.9 + rough * (1.0 - 0.7 * p[Stick]) * 0.10 + catchForce * p[Grit] * 0.12 * white) * press * level_;
            out[n] = body_.tick(force) * p[FrictionBody] + rough * p[ScrapeLevel] * press * level_ * 0.8 + grit_.tick();
        }
    }
private:
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    ModalBody body_;
    GrainBank grit_;
    Svf scrape_;
    Gust hand_;
    double speed_{}, moving_{}, level_{}, phase_{}, period_{1.0}, hold_{1.0}, lastSaw_{}, stroke_{}, strokeTrim_{1.0};
};
} // namespace friction

#define DVE_PROC_BLAST(X) \
    X(Energy, "energy", "Energy", "Blast", "", 0.02, 1, 0.8, Linear, "") \
    X(Shock, "shock", "Shock level", "Blast", "", 0, 2, 1, Linear, "The first crack of pressure") \
    X(ShockTime, "shock_time", "Shock length", "Blast", "ms", 0.1, 60, 6, Logarithmic, "Rifle 0.5, grenade 3, bomb 20") \
    X(Boom, "boom", "Boom", "Body", "", 0, 2, 0.8, Linear, "") \
    X(BoomHz, "boom_hz", "Boom pitch", "Body", "Hz", 15, 200, 48, Logarithmic, "") \
    X(BoomTime, "boom_time", "Boom length", "Body", "s", 0.03, 4, 0.7, Logarithmic, "") \
    X(Roar, "roar", "Fireball roar", "Body", "", 0, 2, 0.7, Linear, "") \
    X(RoarHz, "roar_hz", "Roar pitch", "Body", "Hz", 60, 6000, 700, Logarithmic, "Falls as the fireball grows") \
    X(RoarTime, "roar_time", "Roar length", "Body", "s", 0.03, 6, 0.9, Logarithmic, "") \
    X(GroundDelay, "ground_delay", "Ground reflection", "Echoes", "ms", 0, 60, 6, Linear, "Second crack off the ground") \
    X(Echoes, "echoes", "Echoes", "Echoes", "", 0, 60, 14, Integer, "Hills, buildings, treelines") \
    X(EchoTime, "echo_time", "Echo time", "Echoes", "s", 0.05, 8, 1.6, Logarithmic, "") \
    X(EchoLevel, "echo_level", "Echo level", "Echoes", "", 0, 2, 0.5, Linear, "") \
    X(Channel, "channel", "Lightning channel", "Thunder", "km", 0, 8, 0, Linear, "0 = point blast; otherwise the length of the bolt") \
    X(ChannelNear, "channel_near", "Bolt distance", "Thunder", "km", 0.02, 6, 0.3, Logarithmic, "Close cracks, far rolls") \
    X(Tortuosity, "tortuosity", "Bolt crookedness", "Thunder", "", 0, 1, 0.6, Linear, "Claps versus a smooth roll") \
    X(Strokes, "strokes", "Return strokes", "Thunder", "", 1, 5, 2, Integer, "") \
    X(Debris, "debris", "Debris pieces", "Debris", "", 0, 250, 0, Integer, "") \
    X(DebrisHz, "debris_hz", "Debris pitch", "Debris", "Hz", 100, 8000, 1400, Logarithmic, "") \
    X(DebrisRing, "debris_ring", "Debris ring", "Debris", "s", 0.004, 0.8, 0.025, Logarithmic, "") \
    X(DebrisDelay, "debris_delay", "Debris delay", "Debris", "s", 0, 4, 0.5, Linear, "Time in the air") \
    X(DebrisTime, "debris_time", "Debris time", "Debris", "s", 0.05, 8, 1.8, Logarithmic, "") \
    X(DebrisLevel, "debris_level", "Debris level", "Debris", "", 0, 2, 0.5, Linear, "")

namespace blast {
enum BlastParameter : std::size_t { kBlastBase = kCommonCount - 1, DVE_PROC_BLAST(DVE_PROC_ENUM) kBlastEnd };
constexpr ProceduralParameterInfo kBlastInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_BLAST(DVE_PROC_INFO)};
static_assert(std::size(kBlastInfo) == kBlastEnd && kBlastEnd <= kMaxProceduralParameters);

class BlastModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
    }
    void control(const double* p) noexcept override {
        p_ = p;
        shards_.hz = p[DebrisHz];
        shards_.sizeRange = 2.6;
        shards_.ring = p[DebrisRing];
        shards_.restitution = 0.35;
        shards_.spread = p[DebrisTime];
        shards_.level = p[DebrisLevel] * power_ * 0.5;
        shards_.flush();
        const double t = clock_ / std::max(0.01, p[RoarTime]);
        roarTone_.set(p[RoarHz] * (0.25 + 1.6 * std::exp(-4.0 * t)), 0.5, rate_);
        roarLow_.set(p[RoarHz] * 0.28 * (0.5 + std::exp(-3.0 * t)), 0.6, rate_);
        flicker_ = std::exp(0.45 * flickerNoise_.tick(rng_, 5.0, static_cast<double>(kControlFrames) * dt_));
        if (boomAmp_ < 1.0e-6) boomAmp_ = 0.0;
        if (roarAmp_ < 1.0e-6) roarAmp_ = 0.0;
        // Three distance classes: the further a wave has come, the duller it is.
        static constexpr std::array<double, kPaths> cutoffs{16000.0, 2600.0, 700.0, 190.0};
        for (std::size_t i = 0; i < kPaths; ++i) { pathA_[i].cutoff(cutoffs[i], rate_); pathB_[i].cutoff(cutoffs[i] * 1.6, rate_); }
    }
    bool sustained() const noexcept override { return false; }
    bool pending() const noexcept override { return next_ < arrivals_ || shards_.busy() || boomAmp_ > 1.0e-4 || roarAmp_ > 1.0e-4; }

    void trigger(double velocity) noexcept override {
        const double* p = p_;
        const double vary = p[Variation];
        power_ = std::clamp(velocity * p[Energy] * (1.0 + 0.1 * vary * rng_.gauss()), 0.01, 1.2);
        clock_ = 0.0;
        arrivals_ = next_ = 0U;
        if (p[Channel] > 0.01) schedule_thunder(); else schedule_blast();
        std::sort(arrival_.begin(), arrival_.begin() + static_cast<std::ptrdiff_t>(arrivals_),
                  [](const Arrival& a, const Arrival& b) { return a.time < b.time; });
        boomAmp_ = p[Boom] * power_;
        boomPhase_ = 0.0;
        roarAmp_ = p[Roar] * power_;
        rise_ = 0.0;
        boomTrim_ = std::exp2(0.12 * vary * rng_.gauss());
        shards_.level = p[DebrisLevel] * power_ * 0.5;
        shards_.start(rng_, static_cast<int>(p[Debris] * (0.4 + 0.6 * power_) * (1.0 + 0.2 * vary * rng_.white())), p[DebrisDelay]);
    }

    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double boomKeep = std::exp(-6.9 * dt_ / p[BoomTime]);
        const double roarKeep = std::exp(-6.9 * dt_ / p[RoarTime]);
        for (std::size_t n = 0; n < frames; ++n) {
            while (next_ < arrivals_ && arrival_[next_].time <= clock_) launch(arrival_[next_++]);
            std::array<double, kPaths> path{};
            for (Pulse& pulse : pulses_) {
                if (pulse.position >= 1.0) continue;
                // Friedlander wave: instant rise, decay through zero into a longer suction phase.
                const double x = pulse.position * 4.0;
                path[pulse.path] += pulse.amplitude * (1.0 - x) * std::exp(-1.3 * x);
                pulse.position += pulse.step;
            }
            double sum{};
            for (std::size_t i = 0; i < kPaths; ++i) sum += pathB_[i].low(pathA_[i].low(path[i]));
            rise_ += (1.0 - rise_) * std::min(1.0, dt_ / 0.006);
            if (boomAmp_ > 0.0) {
                boomPhase_ += kTau * p[BoomHz] * boomTrim_ * (0.75 + 1.1 * std::exp(-clock_ * 9.0)) * dt_;
                if (boomPhase_ > kTau) boomPhase_ -= kTau;
                const double low = std::sin(boomPhase_) + 0.35 * std::sin(2.0 * boomPhase_ + 0.7);
                sum += low * boomAmp_ * rise_ * (0.8 + 0.2 * flicker_) * 0.7;
                boomAmp_ *= boomKeep;
            }
            if (roarAmp_ > 0.0) {
                const double white = rng_.white();
                sum += (roarTone_.band(white) + roarLow_.low(pink_.tick(white)) * 1.6) * roarAmp_ * rise_ * flicker_ * 1.5;
                roarAmp_ *= roarKeep;
            }
            out[n] = sum + shards_.tick(rng_, rate_);
            clock_ += dt_;
        }
    }
private:
    static constexpr std::size_t kPaths = 4;
    struct Arrival { double time{}, amplitude{}, milliseconds{}; std::size_t path{}; };
    struct Pulse { double position{1.0}, step{}, amplitude{}; std::size_t path{}; };

    void add(double time, double amplitude, double milliseconds, std::size_t path) noexcept {
        if (arrivals_ < arrival_.size()) arrival_[arrivals_++] = {time, amplitude, milliseconds, path};
    }
    void launch(const Arrival& a) noexcept {
        Pulse* slot = &pulses_[0];
        for (Pulse& pulse : pulses_) {
            if (pulse.position >= 1.0) { slot = &pulse; break; }
            if (pulse.position > slot->position) slot = &pulse;
        }
        *slot = {0.0, 1.0 / std::max(8.0, a.milliseconds * 0.004 * rate_), a.amplitude, a.path};
    }
    void schedule_blast() noexcept {
        const double* p = p_;
        const double level = p[Shock] * power_ * 1.4;
        // Stronger blasts have longer positive phases.
        const double length = p[ShockTime] * std::cbrt(power_ / 0.8);
        add(0.0, level, length, 0U);
        if (p[GroundDelay] > 0.05) add(p[GroundDelay] * 0.001, level * 0.65, length * 1.15, 0U);
        const int echoes = static_cast<int>(p[Echoes]);
        for (int i = 0; i < echoes; ++i) {
            const double t = p[EchoTime] * std::pow(rng_.uniform(), 1.4);
            const double far = t / p[EchoTime];
            const double amplitude = level * p[EchoLevel] * rng_.range(0.15, 0.6) * std::exp(-2.6 * far);
            // Rough surfaces smear an echo into a small cluster.
            for (int k = 0; k < 3; ++k)
                add(0.02 + t + 0.012 * rng_.exponential(), amplitude * rng_.range(0.4, 1.0) * (rng_.uniform() < 0.3 ? -1.0 : 1.0),
                    length * (1.2 + 2.0 * far), far < 0.25 ? 1U : far < 0.65 ? 2U : 3U);
        }
    }
    void schedule_thunder() noexcept {
        // Every short piece of a crooked lightning channel is its own shock source. The sound of a
        // clap or a roll is just when each piece's wave arrives and which way the piece points.
        const double* p = p_;
        constexpr int kSegments = 340;
        const double length = p[Channel] * 1000.0 / kSegments;
        double x = p[ChannelNear] * 1000.0, y = 0.0, z = 2.0, along = 0.35 * rng_.white(), across = 0.35 * rng_.white();
        double nearest = 1.0e9;
        const std::size_t first = arrivals_;
        for (int i = 0; i < kSegments; ++i) {
            const double kink = 0.25 + 1.5 * p[Tortuosity];
            along = 0.82 * along + kink * 0.55 * rng_.gauss() * 0.6;
            across = 0.82 * across + kink * 0.55 * rng_.gauss() * 0.6;
            double dx = along, dy = across, dz = z < 3500.0 ? 1.0 : 0.15;
            const double norm = length / std::sqrt(dx * dx + dy * dy + dz * dz);
            dx *= norm; dy *= norm; dz *= norm;
            x += dx; y += dy; z += dz;
            const double r = std::sqrt(x * x + y * y + z * z);
            nearest = std::min(nearest, r);
            // Shock pieces radiate broadside: loud when the piece lies across the line of sight.
            const double facing = std::fabs(dx * x + dy * y + dz * z) / (r * length);
            const double beam = std::pow(std::max(0.0, 1.0 - facing * facing), 2.0);
            const double amplitude = p[Shock] * power_ * (0.10 + 0.90 * beam) * std::pow(300.0 / (r + 60.0), 0.6) * rng_.range(0.4, 1.2) * 0.6;
            add(r / 340.0, amplitude, p[ShockTime] * (0.8 + r / 1500.0), r < 220.0 ? 0U : r < 700.0 ? 1U : r < 2200.0 ? 2U : 3U);
        }
        for (std::size_t i = first; i < arrivals_; ++i) arrival_[i].time -= nearest / 340.0;
        // Later strokes re-use the same channel a few tens of milliseconds apart.
        const std::size_t channel = arrivals_;
        double offset{};
        for (int s = 1; s < static_cast<int>(p[Strokes]); ++s) {
            offset += rng_.range(0.03, 0.14);
            const double weaker = rng_.range(0.3, 0.75);
            for (std::size_t i = first; i < channel; i += 2U)
                add(arrival_[i].time + offset, arrival_[i].amplitude * weaker, arrival_[i].milliseconds, arrival_[i].path);
        }
    }

    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    Pink pink_;
    Gust flickerNoise_;
    ShardPool shards_;
    std::array<Arrival, 1100> arrival_{};
    std::array<Pulse, 96> pulses_{};
    std::size_t arrivals_{}, next_{};
    std::array<OnePole, kPaths> pathA_{}, pathB_{};
    Svf roarTone_, roarLow_;
    double power_{1.0}, clock_{}, boomAmp_{}, boomPhase_{}, boomTrim_{1.0}, roarAmp_{}, rise_{}, flicker_{1.0};
};
} // namespace blast

} // namespace

ModelEntry impact_model() noexcept {
    return {"impact", kImpactInfo, "strength", [] { return std::unique_ptr<Model>(std::make_unique<ImpactModel>()); }};
}
ModelEntry friction_model() noexcept {
    return {"friction", friction::kFrictionInfo, "motion", [] { return std::unique_ptr<Model>(std::make_unique<friction::FrictionModel>()); }};
}
ModelEntry blast_model() noexcept {
    return {"blast", blast::kBlastInfo, "energy", [] { return std::unique_ptr<Model>(std::make_unique<blast::BlastModel>()); }};
}

} // namespace dve::audio::procedural
