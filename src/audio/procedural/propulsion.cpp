// Combustion engines and rotating machinery.
//
// The exhaust waveguide idea (1D pipes with amplitude-dependent steepening) follows Firing Order,
// Copyright (c) 2026 Meenic, MIT License, as adapted in DVE-ProceduralAudio.

#include "model.hpp"

namespace dve::audio::procedural {
namespace {

#define DVE_PROC_ENGINE(X) \
    X(Throttle, "throttle", "Throttle", "Drive", "", 0, 1, 0.5, Linear, "Pedal position: loudness, intake and spool") \
    X(Speed, "speed", "Engine speed", "Drive", "", 0, 1, 0.3, Linear, "0 = idle rpm, 1 = redline rpm") \
    X(Load, "load", "Load", "Drive", "", 0, 1, 0.5, Linear, "Uphill or towing: heavier pulses") \
    X(Cylinders, "cylinders", "Cylinders", "Engine", "", 1, 12, 8, Integer, "Rotors for a rotary") \
    X(TwoStroke, "two_stroke", "Two-stroke", "Engine", "", 0, 1, 0, Integer, "1 = fires every revolution (also rotary)") \
    X(Banks, "banks", "Exhaust banks", "Engine", "", 0, 2, 1, Integer, "0 one pipe, 1 even banks, 2 cross-plane V8 burble") \
    X(FireOffset, "fire_offset", "Firing offset", "Engine", "deg", 0, 180, 0, Linear, "Uneven firing; 45 for a 45 degree V-twin") \
    X(IdleRpm, "idle_rpm", "Idle rpm", "Engine", "rpm", 200, 4000, 750, Logarithmic, "") \
    X(RedlineRpm, "redline_rpm", "Redline rpm", "Engine", "rpm", 1000, 18000, 6500, Logarithmic, "") \
    X(Inertia, "inertia", "Flywheel", "Engine", "s", 0.02, 3, 0.25, Logarithmic, "Time to follow a speed change") \
    X(Roughness, "roughness", "Combustion variation", "Engine", "", 0, 1, 0.3, Linear, "Cycle-to-cycle differences, strongest at idle") \
    X(Lope, "lope", "Idle lope", "Engine", "", 0, 1, 0.15, Linear, "Hunting idle from a big cam") \
    X(Limiter, "limiter", "Rev limiter", "Engine", "", 0, 1, 1, Integer, "Cuts ignition at redline under throttle") \
    X(PulseSharpness, "pulse_sharpness", "Pulse sharpness", "Exhaust", "", 0, 1, 0.5, Linear, "How abruptly the exhaust valve opens") \
    X(HeaderLength, "header_length", "Header length", "Exhaust", "m", 0.1, 2, 0.7, Logarithmic, "Cylinder to collector") \
    X(HeaderSpread, "header_spread", "Unequal headers", "Exhaust", "", 0, 1, 0.12, Linear, "High for a boxer rumble") \
    X(PipeLength, "pipe_length", "Pipe length", "Exhaust", "m", 0.1, 6, 2.2, Logarithmic, "") \
    X(PipeDiameter, "pipe_diameter", "Pipe diameter", "Exhaust", "mm", 15, 180, 60, Logarithmic, "Wide pipes sound darker") \
    X(Muffler, "muffler", "Muffler", "Exhaust", "", 0, 1, 0.4, Linear, "0 = open pipe") \
    X(MufflerLength, "muffler_length", "Muffler length", "Exhaust", "m", 0.1, 1.5, 0.5, Logarithmic, "") \
    X(Rasp, "rasp", "Rasp", "Exhaust", "", 0, 1, 0.35, Linear, "Pressure waves steepening into shocks") \
    X(Turbulence, "turbulence", "Flow noise", "Exhaust", "", 0, 1, 0.3, Linear, "Gas rushing out with each pulse") \
    X(Pops, "pops", "Overrun pops", "Exhaust", "", 0, 1, 0.2, Linear, "Crackle when you lift off at speed") \
    X(ExhaustLevel, "exhaust_level", "Exhaust level", "Mix", "", 0, 2, 1, Linear, "") \
    X(IntakeLevel, "intake_level", "Intake level", "Mix", "", 0, 2, 0.4, Linear, "Induction roar under throttle") \
    X(IntakeLength, "intake_length", "Intake length", "Mix", "m", 0.05, 1.2, 0.35, Logarithmic, "Short = higher pitched") \
    X(MechanicalLevel, "mechanical_level", "Mechanical level", "Mix", "", 0, 2, 0.35, Linear, "Valvetrain and block") \
    X(BlockHz, "block_hz", "Block resonance", "Mix", "Hz", 300, 6000, 1300, Logarithmic, "") \
    X(Knock, "knock", "Diesel knock", "Mix", "", 0, 1, 0, Linear, "Compression-ignition clatter") \
    X(TurboLevel, "turbo_level", "Turbo level", "Turbo", "", 0, 1, 0, Linear, "") \
    X(TurboHz, "turbo_hz", "Turbo pitch", "Turbo", "Hz", 2000, 14000, 8000, Logarithmic, "At full boost") \
    X(TurboLag, "turbo_lag", "Turbo lag", "Turbo", "s", 0.05, 3, 0.7, Logarithmic, "") \
    X(BlowOff, "blow_off", "Blow-off valve", "Turbo", "", 0, 1, 0.5, Linear, "Whoosh when you lift off under boost") \
    X(PropBlades, "prop_blades", "Propeller blades", "Propeller", "", 0, 6, 0, Integer, "0 = no propeller") \
    X(PropRatio, "prop_ratio", "Propeller gearing", "Propeller", "", 0.2, 1, 0.65, Linear, "") \
    X(PropLevel, "prop_level", "Propeller level", "Propeller", "", 0, 2, 0.8, Linear, "")

enum EngineParameter : std::size_t { kEngineBase = kCommonCount - 1, DVE_PROC_ENGINE(DVE_PROC_ENUM) kEngineEnd };
constexpr ProceduralParameterInfo kEngineInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_ENGINE(DVE_PROC_INFO)};
static_assert(std::size(kEngineInfo) == kEngineEnd && kEngineEnd <= kMaxProceduralParameters);

struct Pipe {
    Delay forward, backward;
    OnePole forwardLoss, backwardLoss;
    double delay{10.0}, gain{0.98}, steep{}, shift{};
    double outForward{}, outBackward{};

    void allocate(double maximumSamples) { forward.allocate(maximumSamples); backward.allocate(maximumSamples); }
    void tune(double metres, double speed, double lossHz, double sampleRate) noexcept {
        delay = std::max(1.5, metres / speed * sampleRate);
        gain = std::exp(-0.035 * metres);
        forwardLoss.cutoff(lossHz, sampleRate);
        backwardLoss.cutoff(lossHz, sampleRate);
    }
    void arrive() noexcept {
        // High pressure travels faster, so crests catch up with troughs: the rasp of a hard pull.
        shift += 0.3 * (std::clamp(outForward * steep, -0.12, 0.12) - shift);
        outForward = forwardLoss.low(forward.read(delay * (1.0 - shift))) * gain;
        outBackward = backwardLoss.low(backward.read(delay)) * gain;
    }
};

class EngineModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
        for (auto& header : headers_) header.allocate(sampleRate * 3.4 / 400.0);
        for (auto& bank : banks_) {
            bank.pipe.allocate(sampleRate * 6.5 / 400.0);
            bank.muffler.allocate(sampleRate * 1.8 / 400.0);
            bank.tail.allocate(sampleRate * 1.0 / 400.0);
        }
        for (double& offset : headerOffset_) offset = rng_.white();
        for (double& trim : cylinderTrim_) trim = rng_.gauss();
        for (double& a : amplitude_) a = 1.0;
        crank_ = rng_.uniform() * 360.0;
    }

    void control(const double* p) noexcept override {
        p_ = p;
        cylinders_ = static_cast<std::size_t>(std::clamp(p[Cylinders], 1.0, 12.0));
        cycle_ = p[TwoStroke] > 0.5 ? 360.0 : 720.0;
        const int bankMode = static_cast<int>(p[Banks]);
        bankCount_ = bankMode == 0 || cylinders_ < 2U ? 1U : 2U;
        // Firing sequence of a cross-plane V8 by bank. Each pipe hears 90/180/270 degree gaps.
        static constexpr std::array<std::size_t, 8> crossPlane{0, 1, 1, 0, 1, 0, 0, 1};
        const double gas = 520.0 + 60.0 * p[Throttle];
        const double wallLoss = 9000.0;
        for (std::size_t i = 0; i < cylinders_; ++i) {
            fire_[i] = cycle_ * static_cast<double>(i) / static_cast<double>(cylinders_) -
                       ((i & 1U) != 0U ? p[FireOffset] : 0.0);
            bankOf_[i] = bankCount_ == 1U ? 0U : bankMode == 2 ? crossPlane[i % 8U] : i & 1U;
            // Unequal headers split a bank into short and long runners, like a boxer manifold.
            const double unequal = ((i & 2U) != 0U ? 0.6 : -0.35) * p[HeaderSpread] + 0.08 * headerOffset_[i] * p[HeaderSpread];
            headers_[i].tune(p[HeaderLength] * (1.0 + unequal), gas, wallLoss, rate_);
            headers_[i].steep = 0.02 * p[Rasp];
        }
        bankCylinders_ = {};
        for (std::size_t i = 0; i < cylinders_; ++i) ++bankCylinders_[bankOf_[i]];
        const double absorb = lerp(9000.0, 1500.0, std::sqrt(p[Muffler]));
        chamberArea_ = 1.0 + 9.0 * p[Muffler];
        const double radius = p[PipeDiameter] * 0.0005;
        for (std::size_t b = 0; b < bankCount_; ++b) {
            Bank& bank = banks_[b];
            const double mismatch = b == 0U ? 1.0 : 1.035;
            bank.pipe.tune(p[PipeLength] * 0.85 * mismatch, gas * 0.94, wallLoss, rate_);
            bank.pipe.steep = 0.09 * p[Rasp];
            bank.muffler.tune(p[MufflerLength] * mismatch, gas * 0.88, absorb, rate_);
            bank.tail.tune(std::max(0.12, p[PipeLength] * 0.15), gas * 0.86, wallLoss, rate_);
            bank.mouth.cutoff(std::min(9000.0, 0.45 * 480.0 / (kTau * radius) * 2.0), rate_);
            bank.jet.set(std::clamp(95.0 / (radius * 2.0), 400.0, 7000.0), 0.6, rate_);
        }
        intake_.set(343.0 / (4.0 * p[IntakeLength]), 2.2, rate_);
        intakeAir_.set(std::min(9000.0, 343.0 / p[IntakeLength] * 1.6), 0.7, rate_);
        static constexpr std::array<double, 5> ratios{1.0, 1.71, 2.63, 3.9, 5.6};
        for (std::size_t i = 0; i < block_.size(); ++i) {
            block_[i].set(std::min(rate_ * 0.42, p[BlockHz] * ratios[i]), 260.0 + 210.0 * static_cast<double>(i), rate_);
            block_[i].flush();
        }
        const double blockSeconds = static_cast<double>(kControlFrames) * dt_;
        hunt_ = huntNoise_.tick(rng_, 0.8, blockSeconds);
        const double lifted = lastThrottle_ - p[Throttle];
        lastThrottle_ += (p[Throttle] - lastThrottle_) * std::min(1.0, blockSeconds / 0.08);
        if (lifted > 0.2 && spool_ > 0.3 && vent_ < 0.05) vent_ = spool_;
        ventFilter_.set(1400.0 + 3800.0 * vent_, 0.9, rate_);
    }

    void trigger(double) noexcept override {}

    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const double span = std::max(1.0, p[RedlineRpm] - p[IdleRpm]);
        const double idleWeight = 1.0 - smooth01(p[Speed] * 5.0);
        const double target = p[IdleRpm] + span * p[Speed] + p[IdleRpm] * idleWeight * 0.09 * p[Lope] * hunt_;
        if (!started_) { rpm_ = target; started_ = true; }
        const double follow = std::min(1.0, dt_ / std::max(0.01, p[Inertia]));
        const double sharpness = 25.0 + 120.0 * p[PulseSharpness];
        const bool fourStroke = cycle_ > 500.0;
        const double open = fourStroke ? 138.0 : 95.0;
        const double duration = fourStroke ? 235.0 : 150.0;
        const double strength = (0.16 + 0.84 * p[Throttle]) * (0.65 + 0.7 * p[Load]);
        const double scatter = p[Roughness] * (0.07 + 0.30 * idleWeight);

        for (std::size_t n = 0; n < frames; ++n) {
            rpm_ += (target - rpm_) * follow;
            const double fraction = clamp01((rpm_ - p[IdleRpm]) / span);
            const double step = rpm_ * 6.0 * dt_;
            crank_ += step;
            if (crank_ >= cycle_) crank_ -= cycle_;
            limiterClock_ = std::fmod(limiterClock_ + 14.0 * dt_, 1.0);
            const bool cut = p[Limiter] > 0.5 && fraction > 0.975 && p[Throttle] > 0.5 && limiterClock_ < 0.45;

            for (std::size_t b = 0; b < bankCount_; ++b) banks_[b].sum = 0.0;
            double suction{}, tick{}, knock{};
            for (std::size_t i = 0; i < cylinders_; ++i) {
                double angle = crank_ - fire_[i];
                if (angle < 0.0) angle += cycle_;
                if (angle < step) {
                    amplitude_[i] = std::max(0.05, 1.0 + 0.05 * cylinderTrim_[i] + scatter * rng_.gauss()) * (cut ? 0.08 : 1.0);
                    knock_ += p[Knock] * amplitude_[i] * (0.5 + 0.5 * p[Load]);
                    tick += 0.35;
                }
                double source{}, valve{};
                const double x = (angle - open) / duration;
                if (x > 0.0 && x < 1.0) {
                    valve = std::sin(kPi * x);
                    source = amplitude_[i] * strength *
                             ((1.0 - std::exp(-x * sharpness)) * std::exp(-x * 7.0) * 1.35 + 0.16 * valve);
                    if (x * duration < step) tick += 0.6 + 0.4 * rng_.uniform();
                }
                const double induction = fourStroke ? (angle - 365.0) / 220.0 : (angle - 180.0) / 120.0;
                if (induction > 0.0 && induction < 1.0) suction += std::sin(kPi * induction);

                Pipe& header = headers_[i];
                header.arrive();
                // The port is nearly closed when the valve shuts, so pulses keep ringing in the runner.
                header.forward.write(source + header.outBackward * lerp(0.86, 0.30, valve));
                banks_[bankOf_[i]].sum += header.outForward;
            }

            double exhaust{};
            for (std::size_t b = 0; b < bankCount_; ++b) {
                Bank& bank = banks_[b];
                bank.pipe.arrive();
                bank.muffler.arrive();
                bank.tail.arrive();
                // Lossless scattering where the runners meet the main pipe.
                constexpr double pipeArea = 1.8;
                const double junction = 2.0 * (bank.sum + pipeArea * bank.pipe.outBackward) /
                                        (static_cast<double>(std::max<std::size_t>(1U, bankCylinders_[b])) + pipeArea);
                for (std::size_t i = 0; i < cylinders_; ++i)
                    if (bankOf_[i] == b) headers_[i].backward.write(junction - headers_[i].outForward);

                if (p[Throttle] < 0.12 && fraction > 0.3 && rng_.uniform() < p[Pops] * fraction * 22.0 * dt_)
                    pop_ += rng_.range(0.6, 2.6);
                pop_ *= popKeep_;
                bank.pipe.forward.write(junction - bank.pipe.outBackward + pop_ * (0.6 + 0.4 * rng_.white()) * 0.25);

                // Expansion chamber: two area steps that trap sound inside the muffler.
                const double in = 2.0 * (bank.pipe.outForward + chamberArea_ * bank.muffler.outBackward) / (1.0 + chamberArea_);
                bank.pipe.backward.write(in - bank.pipe.outForward);
                bank.muffler.forward.write(in - bank.muffler.outBackward);
                const double exit = 2.0 * (chamberArea_ * bank.muffler.outForward + bank.tail.outBackward) / (1.0 + chamberArea_);
                bank.muffler.backward.write(exit - bank.muffler.outForward);
                bank.tail.forward.write(exit - bank.tail.outBackward);

                const double reflected = -0.88 * bank.mouth.low(bank.tail.outForward);
                bank.tail.backward.write(reflected);
                const double flow = bank.tail.outForward - reflected;
                // What reaches the ear is the rate of change of the flow leaving the pipe.
                const double radiated = (flow - bank.lastFlow) * rate_ / (kTau * 420.0);
                bank.lastFlow = flow;
                const double speed = std::fabs(flow) + 0.10 * fraction * strength;
                exhaust += radiated + bank.jet.band(rng_.white()) * speed * (0.4 + 1.6 * fraction) * p[Turbulence] * 2.6;
            }
            exhaust /= std::sqrt(static_cast<double>(bankCount_));

            const double air = rng_.white();
            const double pulse = suction - suctionMean_;
            suctionMean_ += (suction - suctionMean_) * 0.0006;
            const double induction = (intake_.band(pulse * 0.9 + air * suction * 0.35) +
                                      intakeAir_.band(air) * suction * 0.22 * fraction) *
                                     (0.06 + 0.94 * p[Throttle] * p[Throttle]) * (0.4 + 0.6 * fraction);

            knock_ *= knockKeep_;
            knock = knock_ * rng_.white();
            double mechanical{};
            const double excitation = tick * (0.10 + 0.22 * fraction) + knock * 0.22 + rng_.white() * 0.004 * (0.3 + fraction);
            for (std::size_t i = 0; i < block_.size(); ++i)
                mechanical += block_[i].tick(excitation) * (1.0 - 0.13 * static_cast<double>(i));

            double turbo{};
            if (p[TurboLevel] > 0.0) {
                const double boost = fraction * (0.15 + 0.85 * p[Throttle]);
                spool_ += (boost - spool_) * dt_ / std::max(0.02, p[TurboLag] * (boost > spool_ ? 1.0 : 0.6));
                whistle_ += kTau * p[TurboHz] * (0.22 + 0.78 * spool_) * dt_;
                if (whistle_ > kTau) whistle_ -= kTau;
                const double wind = turboAir_.low(rng_.white());
                turbo = (std::sin(whistle_ + 0.35 * wind) * 0.10 + wind * 0.05) * spool_ * spool_;
                vent_ *= ventKeep_;
                flutter_ = std::fmod(flutter_ + 17.0 * dt_, 1.0);
                turbo += ventFilter_.band(rng_.white()) * vent_ * p[BlowOff] * (0.75 + 0.25 * std::cos(kTau * flutter_)) * 0.9;
                turbo *= p[TurboLevel];
            }

            double propeller{};
            if (p[PropBlades] > 0.5) {
                propPhase_ += rpm_ / 60.0 * p[PropRatio] * p[PropBlades] * dt_;
                if (propPhase_ >= 1.0) { propPhase_ -= 1.0; propHit_ = 1.0 + 0.12 * rng_.gauss(); }
                const double d = (propPhase_ - 0.5) / 0.085;
                const double chop = std::exp(-d * d);
                propeller = (-d * chop * 0.8 + propAir_.low(rng_.white()) * (0.10 + 0.9 * chop)) * propHit_ *
                            (0.25 + 0.75 * fraction + 0.3 * p[Throttle]) * p[PropLevel];
            }

            out[n] = exhaust * p[ExhaustLevel] + induction * p[IntakeLevel] + mechanical * p[MechanicalLevel] + turbo + propeller;
        }
    }

private:
    struct Bank {
        Pipe pipe, muffler, tail;
        OnePole mouth;
        Svf jet;
        double sum{}, lastFlow{};
    };
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    std::array<Pipe, 12> headers_;
    std::array<Bank, 2> banks_;
    std::array<double, 12> fire_{}, headerOffset_{}, cylinderTrim_{}, amplitude_{};
    std::array<std::size_t, 12> bankOf_{};
    std::array<std::size_t, 2> bankCylinders_{};
    std::size_t cylinders_{8}, bankCount_{1};
    std::array<Mode, 5> block_{};
    Svf intake_, intakeAir_, ventFilter_;
    OnePole turboAir_{0.45, 0.0}, propAir_{0.11, 0.0};
    Gust huntNoise_;
    double cycle_{720.0}, crank_{}, rpm_{}, chamberArea_{1.0}, limiterClock_{}, hunt_{};
    double pop_{}, popKeep_{0.985}, knock_{}, knockKeep_{0.982}, suctionMean_{};
    double spool_{}, whistle_{}, vent_{}, ventKeep_{0.99992}, flutter_{}, lastThrottle_{};
    double propPhase_{}, propHit_{1.0};
    bool started_{};
};

#define DVE_PROC_MACHINE(X) \
    X(Power, "power", "Power", "Drive", "", 0, 1, 0.6, Linear, "Thrust, torque or valve opening") \
    X(MSpeed, "speed", "Speed", "Drive", "", 0, 1, 0.5, Linear, "Between the slow and fast shaft rates") \
    X(MInertia, "inertia", "Spool time", "Drive", "s", 0.01, 6, 0.6, Logarithmic, "") \
    X(Wobble, "wobble", "Speed wander", "Drive", "", 0, 1, 0.2, Linear, "") \
    X(Decay, "decay", "Release time", "Drive", "s", 0, 6, 0, Linear, "0 = runs until stopped; otherwise a one-shot vent") \
    X(ShaftLow, "shaft_low", "Slow shaft rate", "Rotor", "Hz", 0.3, 400, 8, Logarithmic, "") \
    X(ShaftHigh, "shaft_high", "Fast shaft rate", "Rotor", "Hz", 0.3, 900, 20, Logarithmic, "") \
    X(Blades, "blades", "Blades or poles", "Rotor", "", 1, 60, 3, Integer, "Pulses per revolution") \
    X(BladeWidth, "blade_width", "Pulse width", "Rotor", "", 0.01, 0.35, 0.12, Logarithmic, "Narrow = sharp and rich, wide = soft") \
    X(BladeLevel, "blade_level", "Rotor tone", "Rotor", "", 0, 2, 0.6, Linear, "") \
    X(Unevenness, "unevenness", "Blade differences", "Rotor", "", 0, 1, 0.15, Linear, "Adds once-per-turn growl (jet buzz-saw)") \
    X(Slap, "slap", "Blade slap", "Rotor", "", 0, 1, 0, Linear, "Blades cutting their own wake") \
    X(Chop, "chop", "Noise chopping", "Rotor", "", 0, 1, 0.3, Linear, "How much the rotor gates the noise (chuffs)") \
    X(TailRatio, "tail_ratio", "Second rotor ratio", "Rotor", "", 0.5, 12, 5.2, Linear, "") \
    X(TailLevel, "tail_level", "Second rotor", "Rotor", "", 0, 1, 0, Linear, "") \
    X(WhineHz, "whine_hz", "Whine pitch", "Whine", "Hz", 60, 14000, 2800, Logarithmic, "At full speed") \
    X(WhineTrack, "whine_track", "Whine tracking", "Whine", "", 0, 1, 0.6, Linear, "How far the whine falls at low speed") \
    X(WhineLevel, "whine_level", "Whine", "Whine", "", 0, 1, 0.2, Linear, "") \
    X(WhineHarmonics, "whine_harmonics", "Whine harmonics", "Whine", "", 0, 1, 0.3, Linear, "") \
    X(Fm, "fm", "Whine growl", "Whine", "", 0, 6, 0, Linear, "Inharmonic modulation (plasma)") \
    X(CarrierHz, "carrier_hz", "Inverter pitch", "Whine", "Hz", 500, 16000, 8000, Logarithmic, "Electric drive switching") \
    X(CarrierLevel, "carrier_level", "Inverter level", "Whine", "", 0, 1, 0, Linear, "") \
    X(NoiseLevel, "noise_level", "Flow noise", "Flow", "", 0, 2, 0.5, Linear, "") \
    X(NoiseHz, "noise_hz", "Flow noise pitch", "Flow", "Hz", 30, 9000, 500, Logarithmic, "Big nozzles are low") \
    X(NoiseWidth, "noise_width", "Flow noise width", "Flow", "", 0, 1, 0.7, Linear, "0 = a tuned hiss, 1 = broadband") \
    X(Rumble, "rumble", "Rumble", "Flow", "", 0, 2, 0.3, Linear, "") \
    X(Hiss, "hiss", "Hiss", "Flow", "", 0, 1, 0.1, Linear, "") \
    X(Crackle, "crackle", "Shock crackle", "Flow", "", 0, 1, 0, Linear, "Supersonic jet tearing sound") \
    X(Surge, "surge", "Flow surging", "Flow", "", 0, 1, 0.2, Linear, "Slow random swell") \
    X(WhistleLevel, "whistle_level", "Steam whistle", "Whistle", "", 0, 1, 0, Linear, "") \
    X(WhistleHz, "whistle_hz", "Whistle pitch", "Whistle", "Hz", 100, 3000, 390, Logarithmic, "Lowest chime of three") \
    X(Arc, "arc", "Electric arcing", "Whistle", "", 0, 1, 0, Linear, "")

enum MachineParameter : std::size_t { kMachineBase = kCommonCount - 1, DVE_PROC_MACHINE(DVE_PROC_ENUM) kMachineEnd };
constexpr ProceduralParameterInfo kMachineInfo[] = {DVE_PROC_COMMON(DVE_PROC_INFO) DVE_PROC_MACHINE(DVE_PROC_INFO)};
static_assert(std::size(kMachineInfo) == kMachineEnd && kMachineEnd <= kMaxProceduralParameters);

class MachineModel final : public Model {
public:
    void prepare(double sampleRate, std::uint64_t seed) override {
        rate_ = sampleRate;
        dt_ = 1.0 / sampleRate;
        rng_.seed(seed);
        for (double& t : bladeTrim_) t = rng_.gauss();
        shaft_ = rng_.uniform();
    }
    void control(const double* p) noexcept override {
        p_ = p;
        const double seconds = static_cast<double>(kControlFrames) * dt_;
        wander_ = wanderNoise_.tick(rng_, 0.6, seconds);
        surge_ = std::exp(0.35 * p[Surge] * surgeNoise_.tick(rng_, 1.3, seconds));
        const double follow = started_ ? std::min(1.0, seconds / std::max(0.005, p[MInertia])) : 1.0;
        started_ = true;
        speed_ += (p[MSpeed] - speed_) * follow;
        power_ += (p[Power] - power_) * follow;
        const double noiseHz = p[NoiseHz] * (0.55 + 0.6 * power_);
        flow_.set(noiseHz, lerp(5.0, 0.45, p[NoiseWidth]), rate_);
        upper_.set(noiseHz * 3.1, lerp(4.0, 0.5, p[NoiseWidth]), rate_);
        rumble_.set(std::max(25.0, noiseHz * 0.22), 0.7, rate_);
        hiss_.set(5200.0, 0.5, rate_);
        crackleTone_.set(std::max(600.0, noiseHz * 3.5), 0.6, rate_);
        arc_.configure(3800.0, 1.2, 0.9, rate_);
        arc_.flush();
        for (std::size_t i = 0; i < whistleAir_.size(); ++i)
            whistleAir_[i].set(p[WhistleHz] * kChime[i], 24.0, rate_);
    }
    void trigger(double velocity) noexcept override { envelope_ = std::clamp(velocity, 0.05, 1.0); gate_ = 0.0; }
    bool sustained() const noexcept override { return p_ == nullptr || p_[Decay] < 0.01; }

    void render(double* out, std::size_t frames) noexcept override {
        const double* p = p_;
        const bool vent = !sustained();
        const double keep = vent ? std::exp(-6.9 * dt_ / p[Decay]) : 1.0;
        const double shaftHz = p[ShaftLow] * std::pow(p[ShaftHigh] / p[ShaftLow], speed_) * (1.0 + 0.03 * p[Wobble] * wander_);
        const double whineHz = std::min(rate_ * 0.40, p[WhineHz] * lerp(1.0, 0.25 + 0.75 * speed_, p[WhineTrack]) * (1.0 + 0.012 * p[Wobble] * wander_));
        const double blades = p[Blades];
        const double drive = 0.2 + 0.8 * power_;
        const double width = std::max(p[BladeWidth], shaftHz * blades * 2.2 * dt_);
        for (std::size_t n = 0; n < frames; ++n) {
            const double white = rng_.white();
            const double pink = pink_.tick(white);
            shaft_ += shaftHz * dt_;
            if (shaft_ >= 1.0) shaft_ -= std::floor(shaft_);
            const double position = shaft_ * blades;
            const auto blade = static_cast<std::size_t>(position) % bladeTrim_.size();
            const double trim = 1.0 + 0.55 * p[Unevenness] * bladeTrim_[blade];
            const double d = (position - std::floor(position) - 0.5) / width;
            const double pulse = std::exp(-d * d);
            // Loading (one-sided) plus thickness (two-sided) blade noise.
            const double rotor = (pulse - width * 1.7725 - 1.1 * d * pulse) * trim * drive * p[BladeLevel] * 0.55;
            const double wake = (d + 0.9) / 0.22;
            slapWander_ += 0.0004 * (rng_.white() * 3.0 - slapWander_);
            const double slap = -wake * std::exp(-wake * wake) * p[Slap] * (0.9 + 5.0 * slapWander_) * trim * (0.5 + 0.7 * power_);

            double tail{};
            if (p[TailLevel] > 0.0) {
                tailPhase_ += shaftHz * p[TailRatio] * dt_;
                tailPhase_ -= std::floor(tailPhase_);
                const double t = (std::fabs(tailPhase_ * 2.0 - 1.0) * 2.0 - 1.0);
                tail = t * (1.5 - 0.5 * t * t) * p[TailLevel] * 0.3 * drive;
            }

            double whine{};
            if (p[WhineLevel] > 0.0) {
                whinePhase_ += kTau * whineHz * dt_;
                modPhase_ += kTau * whineHz * 1.41421356 * dt_;
                if (whinePhase_ > kTau) whinePhase_ -= kTau;
                if (modPhase_ > kTau) modPhase_ -= kTau;
                const double bent = whinePhase_ + p[Fm] * std::sin(modPhase_) + 0.25 * pink * p[Wobble];
                whine = std::sin(bent);
                if (whineHz * 2.0 < rate_ * 0.45) whine += p[WhineHarmonics] * 0.6 * std::sin(2.0 * bent + 0.4);
                if (whineHz * 3.0 < rate_ * 0.45) whine += p[WhineHarmonics] * 0.4 * std::sin(3.0 * bent + 1.1);
                whine *= p[WhineLevel] * 0.35 * (0.25 + 0.75 * speed_) * (0.6 + 0.4 * power_);
            }
            if (p[CarrierLevel] > 0.0) {
                // Inverter switching appears as sidebands around the carrier, spaced by the motor's field.
                carrier_ += kTau * p[CarrierHz] * dt_;
                if (carrier_ > kTau) carrier_ -= kTau;
                const double field = std::cos(kTau * position);
                whine += std::sin(carrier_ + 1.8 * field) * field * p[CarrierLevel] * 0.22 * drive;
            }

            const double gate = lerp(1.0, std::min(3.0, pulse * trim * 2.4), p[Chop]) * surge_;
            double noise = (flow_.band(pink * 2.2) + 0.45 * upper_.band(white)) * p[NoiseLevel] * drive * drive * 1.6;
            noise += rumble_.low(pink) * p[Rumble] * drive * 2.4;
            noise += hiss_.high(white) * p[Hiss] * drive * 0.35;
            if (p[Crackle] > 0.0) {
                // Skewed pressure: sudden compressions with slow recovery.
                if (rng_.uniform() < (120.0 + 500.0 * power_) * dt_) shock_ += rng_.exponential() * 0.8;
                shock_ *= 0.965;
                noise += crackleTone_.high(shock_) * p[Crackle] * drive * 1.3;
            }

            double whistle{};
            if (p[WhistleLevel] > 0.001) {
                const double breath = p[WhistleLevel] * (0.9 + 0.1 * surge_);
                gate_ += (1.0 - gate_) * dt_ / 0.12;
                for (std::size_t i = 0; i < kChime.size(); ++i) {
                    chimePhase_[i] += kTau * p[WhistleHz] * kChime[i] * (0.94 + 0.06 * gate_) * dt_;
                    if (chimePhase_[i] > kTau) chimePhase_[i] -= kTau;
                    const double tone = std::sin(chimePhase_[i]);
                    whistle += tone * 0.10 + tone * tone * tone * 0.05 + whistleAir_[i].band(white) * 0.55;
                }
                whistle *= breath * gate_;
            }
            if (p[Arc] > 0.0 && rng_.uniform() < p[Arc] * 260.0 * surge_ * dt_) arc_.hit(rng_, 0.35 * rng_.scattered());

            envelope_ *= keep;
            out[n] = (rotor + slap + tail + whine + noise * gate + whistle + arc_.tick()) * (vent ? envelope_ : 1.0);
        }
    }
private:
    static constexpr std::array<double, 3> kChime{1.0, 1.26, 1.498};
    const double* p_{};
    double rate_{48000.0}, dt_{1.0 / 48000.0};
    Rng rng_;
    Pink pink_;
    Gust wanderNoise_, surgeNoise_;
    GrainBank arc_;
    std::array<double, 60> bladeTrim_{};
    std::array<Svf, 3> whistleAir_{};
    std::array<double, 3> chimePhase_{};
    Svf flow_, upper_, rumble_, hiss_, crackleTone_;
    double shaft_{}, tailPhase_{}, whinePhase_{}, modPhase_{}, carrier_{}, speed_{}, power_{}, wander_{}, surge_{1.0};
    double slapWander_{}, shock_{}, envelope_{1.0}, gate_{};
    bool started_{};
};

} // namespace

ModelEntry engine_model() noexcept {
    return {"engine", kEngineInfo, "throttle", [] { return std::unique_ptr<Model>(std::make_unique<EngineModel>()); }};
}
ModelEntry machine_model() noexcept {
    return {"machine", kMachineInfo, "power", [] { return std::unique_ptr<Model>(std::make_unique<MachineModel>()); }};
}

} // namespace dve::audio::procedural
