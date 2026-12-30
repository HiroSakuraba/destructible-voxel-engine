#include "dve/audio/firing_order.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4244 4267 4458)
#elif defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#endif

namespace dve::audio {
namespace fo {

constexpr double PI   = 3.14159265358979323846;
constexpr int    RATE = 48000;
constexpr double SR   = RATE * 2.0;
constexpr double DT   = 1.0 / SR;
constexpr double PATM = 101325.0;
constexpr double RGAS = 287.0;
constexpr double GAM  = 1.33;

static double clampd(double x, double lo, double hi) { return !(x >= lo) ? lo : (x > hi ? hi : x); } // NaN -> lo
static double smooth01(double x) { x = clampd(x, 0, 1); return x * x * (3 - 2 * x); }
static double lpCoef(double fc, double sr = SR) { return 1.0 - std::exp(-2 * PI * fc / sr); }

struct Rng {
    uint32_t s = 0x9E3779B9u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    double uni()   { return next() * (1.0 / 4294967296.0); }       // 0..1
    double bi()    { return uni() * 2.0 - 1.0; }                    // -1..1
    double gauss() { return (uni() + uni() + uni() + uni() - 2.0) * 1.732; }
};

struct OnePole {                                                    // 6 dB/oct low-pass
    double a = 1, z = 0;
    void   set(double fc, double sr = SR) { a = lpCoef(fc, sr); }
    double lp(double x) { z += a * (x - z); return z; }
    double hp(double x) { z += a * (x - z); return x - z; }
};

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void bandpass(double f, double q, double sr) {
        double w = 2 * PI * f / sr, al = std::sin(w) / (2 * q), a0 = 1 + al;
        b0 = al / a0; b1 = 0; b2 = -b0; a1 = -2 * std::cos(w) / a0; a2 = (1 - al) / a0;
    }
    void lowpass(double f, double q, double sr) {
        double w = 2 * PI * f / sr, al = std::sin(w) / (2 * q), a0 = 1 + al, c = std::cos(w);
        b1 = (1 - c) / a0; b0 = b2 = b1 / 2; a1 = -2 * c / a0; a2 = (1 - al) / a0;
    }
    double run(double x) {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

struct Delay {
    std::vector<float> buf;
    size_t mask = 0, w = 0;
    void init(double maxSamples) {
        size_t n = 16;
        while (n < static_cast<size_t>(maxSamples) + 8) n <<= 1;
        buf.assign(n, 0.0f); mask = n - 1; w = 0;
    }
    void write(double x) { buf[w & mask] = static_cast<float>(x); ++w; }
    double read(double d) const {                                   // d >= 1
        size_t i = static_cast<size_t>(d);
        double f = d - static_cast<double>(i);
        return buf[(w - i) & mask] * (1 - f) + buf[(w - i - 1) & mask] * f;
    }
};

// =============================================================================
//  2. PIPES: one-dimensional pressure waves running in both directions
// =============================================================================

struct Pipe {
    Delay fwd, bwd;                 // fwd runs away from the engine, bwd runs back
    OnePole lossF, lossB;           // wall friction eats the high frequencies
    double D = 10;                  // travel time in samples
    double S = 1e-3, Z = 1, Y = 1;  // area, impedance, admittance
    double g = 1;                   // broadband loss
    double steep = 0, shF = 0;      // wave steepening (loud peaks travel faster)
    double outF = 0, outB = 0;      // what arrives at the far end / the engine end

    void init(double len, double area, double c, double rho, double lossHz, double gain, double steepness) {
        S = area; Z = rho * c / S; Y = 1 / Z;
        D = std::max(3.0, len / c * SR);
        fwd.init(D * 1.5 + 8); bwd.init(D * 1.5 + 8);
        lossF.set(lossHz); lossB.set(lossHz);
        g = gain; steep = steepness;
    }
    void arrive(double speed) {     // speed: relative speed of sound (hot gas is faster)
        double d = D / speed;
        // Finite-amplitude waves: crests catch up with troughs and form shock fronts.
        double k = clampd(outF * 8.9e-6 * steep, -0.14, 0.14);
        shF += 0.25 * (k - shF);
        outF = lossF.lp(fwd.read(std::max(1.0, d * (1 - shF)))) * g;
        outB = lossB.lp(bwd.read(std::max(1.0, d))) * g;
    }
    void send(double inF, double inB) { fwd.write(inF); bwd.write(inB); }
};

// Gas flow through a valve between a volume (cylinder) and the end of a pipe.
// Solved implicitly, so it stays stable no matter how far the valve is open.
// Returns mass flow out of the volume in kg/s; Upipe is the flow entering the pipe.
static inline double valveFlow(double Pc, double Tc, double V, double Pp, double Tp,
                               double Z, double A, double& Upipe) {
    if (Pp < 0.1 * PATM) Pp = 0.1 * PATM;
    const double d    = Pc - Pp;
    const bool   out  = d >= 0;
    const double Pu   = out ? Pc : Pp, Pd = out ? Pp : Pc, Tu = out ? Tc : Tp;
    const double rho  = Pu / (RGAS * Tu);
    // Volume change on the way through: the gas expands, and takes on the pipe's temperature.
    const double rat  = std::min(6.0, Pu / Pd) * (out ? Tp / Tc : 1.0);
    const double comp = GAM * Pc * DT / V;
    const double Zt   = out ? Z * rat + comp : Z + comp * rat;
    const double k    = 2 * A * A / rho;
    double U = 0.5 * (-k * Zt + std::sqrt(k * k * Zt * Zt + 4 * k * std::fabs(d)));
    U = std::min(U, 0.67 * A * std::sqrt(RGAS * Tu));               // choked at sonic speed
    if (!out) {                                                     // density at the actual port pressure
        Upipe = -U;
        return -U * std::max(0.1 * PATM, Pp - Z * U) / (RGAS * Tp);
    }
    Upipe = U * rat;
    return U * rho;
}

// =============================================================================
//  3. ENGINE DESCRIPTION
// =============================================================================

enum class Kind  { FourStroke, TwoStroke, Rotary };
enum class Blown { None, Turbo, Roots };
enum class Valve { None, BlowOff, Flutter };

struct CylSpec  { double fireDeg; int bank; double headerLen; int header; }; // header -1 = its own
struct PipeSpec { double len, dia, lossHz, gain; };                          // metres, metres, Hz, 0..1

struct EngineSpec {
    std::string name, blurb;
    Kind   kind = Kind::FourStroke;
    bool   diesel = false;
    std::vector<CylSpec> cyl;

    double litres = 2, boreStroke = 1.0, compression = 10.5, rodRatio = 1.7;
    double idle = 850, redline = 6500, inertia = 0.12;
    double breath = 1.0;                         // valve area multiplier
    double evo = 128, evc = 374, ivo = 346, ivc = 588;   // valve timing, deg after firing TDC
    double friction = 1.0;
    double burnVar = 0.03;                       // how much each combustion differs
    double burnDur = 52;
    bool   flap = false;                         // the sound comes from a loose flap, see flapSound()

    double headerDia = 0.042;
    std::vector<PipeSpec> exhaust;               // per bank, collector to tip
    int    crossAfter = -1;                      // X-pipe after this exhaust section
    double crossMix = 0;
    double steep = 1.0;                          // exhaust rasp
    double exNoise = 1.0;                        // turbulence hiss
    double airHz = 11000;                        // distance to the listener dulls the exhaust

    double runnerLen = 0.32, plenum = 3.0;       // metres, litres
    double ductLen = 0.45;

    Blown  blown = Blown::None;
    double boostBar = 0, spool = 1.0, whistle = 1.0;
    Valve  bov = Valve::None;

    double crackle = 0.0;                        // pops on the overrun, 0..1
    double exLevel = 1, inLevel = 0.35, mechLevel = 0.18, gearWhine = 0;
    std::array<double, 3> block{{850, 1900, 3600}};      // structure resonances, Hz

    double mass = 1400, vmax = 260;              // vehicle
    int    gears = 6;
    double spread = 4.2, shiftTime = 0.22;       // first-to-top ratio spread; under 0.1 s = quick-shift
    double grip = 0.9;                           // tyre grip through the driven wheels, in g
    double squeal = 1.0;                         // tyre noise (0 on dirt)
    double pedalTime = 0.20;                     // seconds for the foot to push the gas right down
    bool   propeller = false;                    // propeller load instead of a car
    double propGear = 1.0; int propBlades = 3; double propLevel = 0.5;
};

// =============================================================================
//  4. THE ENGINE SIMULATION
// =============================================================================

struct Telemetry {
    double rpm = 0, throttle = 0, pedal = 0, brake = 0, clutch = 1, map = 1, boost = 0, kmh = 0, kw = 0, nm = 0, slip = 0, g = 0;
    int  gear = 0;
    bool running = false, limiter = false, shifting = false, clutchSlip = false, traction = false, launch = false;
    bool automatic = false, tcOn = true;
};

class Engine {
public:
    EngineSpec spec;

    explicit Engine(const EngineSpec& s, bool calibrate = true) : spec(s) {
        build();
        if (calibrate) calibrateLevels();
    }

    // ---- controls ------------------------------------------------------------
    // The pedals are targets: a foot needs a moment to travel, see pedals().
    void setThrottle(double t) { gasTarget = clampd(t, 0, 1); }
    void setBrake(double b)    { brakeTarget = clampd(b, 0, 1); }
    void setClutch(double c)   { clutchTarget = clampd(c, 0, 1); }              // 1 = pedal pushed down
    void setAutomatic(bool on) { automatic = on && !spec.propeller; }
    void setTraction(bool on)  { tcOn = on; }
    void toggleIgnition()      { if (ignition) ignition = false; else start(); }
    void start()               { ignition = true; starter = 5.0; catchT = 0.45 + 0.5 * rng.uni(); }
    void warmStart()           { ignition = true; catchT = 0; omega = spec.idle * 2 * PI / 60; }

    enum class Shift { Ok, AtEnd, TooFast };
    Shift shift(int dir) {
        if (spec.propeller || dir == 0) return Shift::AtEnd;
        dir = dir > 0 ? 1 : -1;
        const int from = shifting ? shiftTo : gear;
        int to = std::max(0, std::min(spec.gears, from + dir));
        if (to == from) return Shift::AtEnd;
        // From neutral while rolling, pick the gear that suits the speed.
        if (from == 0) while (to < spec.gears && gearRpm(to) > spec.redline * 0.85) ++to;
        if (dir < 0 && to > 0 && gearRpm(to) > spec.redline * 1.02) return Shift::TooFast;   // would over-rev
        if (shifting && swapped) { queued = dir; return Shift::Ok; }                       // finish this one first
        if (shifting) { shiftTo = to; return Shift::Ok; }
        beginShift(to);
        return Shift::Ok;
    }
    Shift userShift(int dir) { userHold = 2.5; return shift(dir); }     // the automatic leaves the driver's choice alone for a bit
    void neutral() { if (gear || shifting) { queued = 0; beginShift(0); } }
    double gearRpm(int g) const { return wheel * ratio(g) * 60 / (2 * PI); }              // rpm the wheels would ask for

    Telemetry telemetry() const {
        Telemetry t;
        t.rpm = rpm(); t.throttle = thr; t.pedal = pedal; t.brake = brake; t.clutch = 1 - clutchPedal;
        t.map = pPlenum / PATM; t.boost = boost / 1e5;
        t.kmh = vel * 3.6; t.nm = showT; t.kw = std::max(0.0, showT * omega / 1000);
        t.gear = shifting && swapped ? shiftTo : gear;
        t.running = ignition && rpm() > spec.idle * 0.5; t.limiter = limiting;
        t.shifting = shifting; t.clutchSlip = gear > 0 && !shifting && !locked && pedal > 0.03 && ignition;
        t.slip = slip; t.g = accel / 9.81; t.traction = tcCut > 0.08; t.launch = launchHold; t.automatic = automatic; t.tcOn = tcOn;
        return t;
    }
    double rpm() const { return omega * 60 / (2 * PI); }

    double road = 0;             // tyres and wind, a fifth microphone signal written by step()

    // One simulation step. Fills the exhaust (stereo), intake and mechanical signals.
    void step(double& exL, double& exR, double& in, double& mech) {
        pedals();
        gearbox();
        controls();
        const double dTheta = omega * DT;                               // crank radians this step
        thetaDeg += dTheta * (180 / PI);
        if (thetaDeg >= cycle) thetaDeg -= cycle;

        const double gasSpeed = 0.86 + 0.18 * heat;
        for (auto& h : headers) { h.pipe.arrive(gasSpeed); h.U = 0; }
        for (auto& b : banks) for (auto& p : b.pipes) p.arrive(gasSpeed);

        double torque = 0, knock = 0, runnerFlow = 0;
        for (auto& c : cyls) {
            if (spec.kind == Kind::TwoStroke) stepTwoStroke(c, dTheta, torque, knock, runnerFlow);
            else                              stepFourStroke(c, dTheta, torque, knock, runnerFlow);
        }

        stepIntake(runnerFlow, in);
        stepExhaust(exL, exR);
        if (spec.flap) exL = exR = flapSound();
        stepCrank(torque);
        stepMechanical(knock, mech);
        road = roadSound();

        exL *= gEx * spec.exLevel; exR *= gEx * spec.exLevel;
        in = in * gIn * spec.inLevel + blowerSound();
        if (spec.propeller) { double p = propSound(); exL += p; exR += p; }
    }

private:
    struct Cylinder {
        CylSpec s{};
        int header = 0;
        double V = 0, P = PATM, T = 400, m = 0, mf = 0;   // volume, pressure, temp, mass, fresh mass
        double back = 0;                                   // burnt gas pushed back into the intake
        double Q = 0, xb = 0, burnStart = 0, burnDur = 50; // heat release
        bool   armed = true, burning = false;
        double Ux = 0;                                     // last exhaust flow
        double trim = 1;                                   // each cylinder is a little different
        double Pcc = PATM;                                 // crankcase pressure (two-stroke)
        double lastPh = 0;
        Pipe   runner;
    };
    struct Header { Pipe pipe; int bank = 0; double U = 0, Ulast = 0; };
    struct Bank {
        std::vector<Pipe> pipes;
        std::vector<int>  heads;
        OnePole tip, n1, n2, air;
        double fuel = 0, popEnv = 0, popTail = 0, popAmp = 0, popRise = 0, popTau = 0.002, panL = 0.7, panR = 0.7;
        double pj = 0, fIn = 0;
    };

    std::vector<Cylinder> cyls;
    std::vector<Header>   headers;
    std::vector<Bank>     banks;
    Pipe duct;
    OnePole ductTip, inNoise;
    Rng rng;

    double cycle = 720, norm = 1;             // shaft degrees per cycle; scale to 4-stroke degrees
    double Vd = 0, Vc = 0, crankR = 0, rodL = 0, pistonA = 0;
    double Aex = 0, Ain = 0, Athr = 0, Vpl = 0;

    double omega = 0, thetaDeg = 0;
    double pedal = 0, thr = 0, thrLP = 0, idleTrim = 0.02, idleAir = 0, idleSpark = 1, rateLP = 0, lastRpm = 0, brake = 0;
    double gasTarget = 0, brakeTarget = 0, clutchTarget = 0, clutchPedal = 0, want = 0, alpha = 0, lastOmega = 0;
    double pPlenum = PATM, boost = 0, turbo = 0, exFlow = 0, exFlowRef = 1, throttleFlow = 0;
    double heat = 0.4, torqueLP = 0, peakTorque = 100;
    bool   ignition = false;
    double catchT = 0, starter = 0, fuelCut = 0, limitHold = 0;
    bool   limiting = false, overrun = false, cutSpark = false;
    bool   holdRpm = false;
    // gearbox and clutch
    int    gear = 0, shiftFrom = 0, shiftTo = 0, queued = 0;
    bool   shifting = false, swapped = false, quick = false, locked = false, automatic = false, launchHold = false;
    double shiftT = 0, bite = 1, twist = 0, shaftT = 0, autoWait = 0, userHold = 0, matchedT = 0;
    // car
    double vel = 0, accel = 0, wheel = 0, slip = 0, tyreF = 0, gTop = 1, tcCut = 0, tcHeld = 0, showT = 0;
    bool   tcOn = true;
    double bovPhase = 0, bovT = 0, bovAmp = 0, lastThr = 0;
    double phTurbo = 0, phBlower = 0, phGear = 0, phStart = 0, phProp = 0;
    OnePole bovLp, bovHp, propLp, propHp, whLp, roadLp, windLp, windHp, scrubLp;
    Biquad sq1, sq2;
    double sqEnv = 0, clunk = 0;
    double wob = 0;

    // loose flap
    double push = 0, gut = 0, tank = 1, flapX = -1, flapV = 0, flowWas = 0, leak = 0, grip = 1;
    OnePole sway, soft, wet;
    Biquad cheeks;

    Biquad res[3];
    double tick = 0; OnePole tickLp, knockHp, mechLp;

    double gEx = 1, gIn = 1, gMech = 1;

    // ---- construction --------------------------------------------------------
    void build() {
        const int n = static_cast<int>(spec.cyl.size());
        cycle = spec.kind == Kind::Rotary ? 1080 : (spec.kind == Kind::TwoStroke ? 360 : 720);
        norm  = spec.kind == Kind::Rotary ? 720.0 / 1080.0 : 1.0;
        Vd = spec.litres * 1e-3 / n;
        if (spec.kind == Kind::Rotary) Vd = spec.litres * 1e-3 / (n / 3.0);     // three faces per rotor
        Vc = Vd / (spec.compression - 1);
        const double bore = std::cbrt(4 * Vd * spec.boreStroke / PI);
        pistonA = PI * bore * bore / 4;
        crankR = Vd / pistonA / 2;
        rodL = crankR * 2 * spec.rodRatio;
        Aex = 0.120 * pistonA * spec.breath;
        Ain = 0.155 * pistonA * spec.breath;
        const int breathers = spec.kind == Kind::Rotary ? n / 3 : n;
        // Few cylinders share a throttle poorly (their intake strokes do not overlap), so it must be larger.
        Athr = 0.085 * pistonA * breathers * spec.breath * std::pow(std::max(1.0, 4.0 / breathers), 0.7);
        if (spec.kind == Kind::TwoStroke) Athr *= 1.4;
        Vpl = spec.plenum * 1e-3;

        const double cEx = 575, rhoEx = 0.40, cIn = 345, rhoIn = 1.19;

        int nb = 0;
        for (auto& c : spec.cyl) nb = std::max(nb, c.bank + 1);
        banks.resize(nb);
        const double Sh = PI * spec.headerDia * spec.headerDia / 4;

        cyls.resize(n);
        for (int i = 0; i < n; ++i) {
            Cylinder& c = cyls[i];
            c.s = spec.cyl[i];
            c.trim = 1 + 0.012 * rng.bi();
            c.V = volume(0); c.m = PATM * c.V / (RGAS * 400);
            const double Sr = 0.28 * pistonA * spec.breath;
            c.runner.init(spec.runnerLen * (1 + 0.008 * rng.bi()), Sr, cIn, rhoIn, 6500, 1.0, 0);   // no broadband loss: it would act as an air leak
            int h = c.s.header;
            if (h < 0) h = static_cast<int>(headers.size());
            if (h >= static_cast<int>(headers.size())) {
                headers.resize(h + 1);
                headers[h].bank = c.s.bank;
                headers[h].pipe.init(c.s.headerLen * (1 + 0.004 * rng.bi()), Sh, cEx * 1.06, rhoEx, 14000, 0.985, spec.steep);
                banks[c.s.bank].heads.push_back(h);
            }
            c.header = h;
        }
        for (int b = 0; b < nb; ++b) {
            Bank& bk = banks[b];
            for (auto& p : spec.exhaust) {
                bk.pipes.emplace_back();
                // small left/right length differences keep the two tips from sounding cloned
                bk.pipes.back().init(p.len * (1 + 0.035 * b / std::max(1, nb)), PI * p.dia * p.dia / 4,
                                     cEx * 0.95, rhoEx, p.lossHz, p.gain, spec.steep);
            }
            const double rTip = spec.exhaust.back().dia / 2;
            bk.tip.set(clampd(0.18 * cEx / rTip, 800, 9000));
            bk.n1.set(3200); bk.n2.set(260); bk.air.set(spec.airHz);
            const double pan = nb == 1 ? 0 : (2.0 * b / (nb - 1) - 1) * 0.55;
            bk.panL = std::cos((pan + 1) * PI / 4); bk.panR = std::sin((pan + 1) * PI / 4);
        }

        duct.init(spec.ductLen, Athr * 1.7, cIn, rhoIn, 7000, 0.97, 0);
        ductTip.set(clampd(0.18 * cIn / std::sqrt(Athr * 1.7 / PI), 500, 6000));
        inNoise.set(3500);

        for (int i = 0; i < 3; ++i) res[i].bandpass(spec.block[i], i == 0 ? 2.2 : 3.0, SR);
        tickLp.set(5500); knockHp.set(700); mechLp.set(9000);
        kOpen = lpCoef(25); kClose = lpCoef(spec.shiftTime < 0.1 ? 18 : 11);
        bovLp.set(5200); bovHp.set(900); propLp.set(700); propHp.set(60); whLp.set(9000);
        roadLp.set(260); windLp.set(900); windHp.set(250); scrubLp.set(2600);
        sway.set(2.5); soft.set(2600); wet.set(3500); cheeks.bandpass(250, 1.1, SR);
        sq1.bandpass(815, 14, SR); sq2.bandpass(1240, 11, SR);

        const double perCycle = spec.kind == Kind::TwoStroke ? 2 : 1;
        const double shown = spec.litres * (spec.kind == Kind::Rotary ? 2 : 1);
        peakTorque = 95 * shown * perCycle * (1 + 0.8 * spec.boostBar);
        exFlowRef = shown * 1e-3 * perCycle * 1.1 * spec.redline / 120 * 0.42;
        gTop = spec.redline * 2 * PI / 60 / (spec.vmax / 3.6);
    }

    // Run on a virtual dyno once per preset name (cached) and set each microphone to the same
    // level so exLevel / inLevel / mechLevel mean the same thing for every engine without
    // repeating 81,600 warm-up steps every time another instance of the same preset spawns.
    void calibrateLevels() {
        struct Gains { double ex, in, mech; };
        static std::mutex cacheMutex;
        static std::vector<std::pair<std::string, Gains>> cache;
        if (!spec.name.empty()) {
            std::lock_guard<std::mutex> lock(cacheMutex);
            for (const auto& entry : cache) {
                if (entry.first == spec.name) {
                    gEx = entry.second.ex; gIn = entry.second.in; gMech = entry.second.mech;
                    return;
                }
            }
        }
        Engine t(spec, false);
        t.ignition = true; t.holdRpm = true; t.gasTarget = t.pedal = 1; t.heat = 1; t.turbo = 1;
        t.omega = spec.redline * 0.7 * 2 * PI / 60;
        double e = 0, i = 0, m = 0; int k = 0;
        OnePole hL, hR, hI; hL.set(35); hR.set(35); hI.set(35);
        const int warm = static_cast<int>(SR * 0.45), total = static_cast<int>(SR * 0.85);
        t.spec.exLevel = t.spec.inLevel = t.spec.mechLevel = 1; t.muteExtras = true;
        for (int s = 0; s < total; ++s) {
            double a, b, c, d; t.step(a, b, c, d);
            a = hL.hp(a); b = hR.hp(b); c = hI.hp(c);
            if (s > warm) { e += a * a + b * b; i += c * c; m += d * d; ++k; }
        }
        gEx = 1 / std::sqrt(e / k + 1e-12);
        gIn = 1 / std::sqrt(i / k + 1e-12);
        gMech = 1 / std::sqrt(m / k + 1e-12);
        if (!spec.name.empty()) {
            std::lock_guard<std::mutex> lock(cacheMutex);
            cache.push_back({spec.name, {gEx, gIn, gMech}});
        }
    }
    bool muteExtras = false;

    // ---- geometry ------------------------------------------------------------
    double volume(double deg) const {
        const double a = deg * PI / 180;
        if (spec.kind == Kind::Rotary) return Vc + Vd * 0.5 * (1 - std::cos(a));
        const double s = crankR * std::sin(a);
        return Vc + pistonA * (crankR + rodL - crankR * std::cos(a) - std::sqrt(rodL * rodL - s * s));
    }
    // Opening of a valve (smooth cam) or port (quick, square-ish) at an angle, 0..1.
    double opening(double ph, double open, double close) const {
        double u = (ph - open) / (close - open);
        if (u <= 0 || u >= 1) return 0;
        double s = std::sin(PI * u);
        return spec.kind == Kind::FourStroke ? s * s * (1.35 - 0.35 * s * s) : std::sqrt(s);
    }

    // ---- the driver's feet ----------------------------------------------------------
    static double travel(double now, double to, double secondsUp, double secondsDown) {
        return now + clampd(to - now, -DT / secondsDown, DT / secondsUp);
    }
    void pedals() {
        pedal       = travel(pedal, gasTarget, spec.pedalTime, spec.pedalTime * 0.55);
        brake       = travel(brake, brakeTarget, 0.25, 0.12);
        clutchPedal = travel(clutchPedal, clutchTarget, 0.09, 0.11);
    }

    // ---- gearbox: what the driver's hand, foot and the gearbox do during a shift ----------
    void beginShift(int to) {
        shiftFrom = gear; shiftTo = to; shifting = true; swapped = false; shiftT = matchedT = 0;
        quick = spec.shiftTime < 0.1 && gear > 0 && to > gear;
        if (gear == 0) { bite = 0; locked = false; }
    }
    void swapGear() {
        gear = shiftTo; swapped = true; twist = 0;
        clunk = 6.0 + 9.0 * clampd(std::fabs(shaftT) / peakTorque, 0, 1);              // dogs / synchros engaging
    }
    void finishShift() {
        shifting = false; autoWait = std::max(0.30, userHold); userHold = 0;
        if (queued) { const int q = queued; queued = 0; shift(q); }
    }
    void gearbox() {
        alpha += ((omega - lastOmega) / DT - alpha) * DT * 70; lastOmega = omega;          // crank acceleration
        want = pedal; cutSpark = false;
        double biteTo = 1, open = 0.045, close = 0.12;
        launchHold = spec.crackle >= 0.3 && !spec.diesel && ignition && gear == 1 && !shifting
                     && brake > 0.35 && pedal > 0.75 && vel < 0.7;

        if (shifting) {
            shiftT += DT;
            const double S = spec.shiftTime, idleW = spec.idle * 2 * PI / 60, redW = spec.redline * 2 * PI / 60;
            const double wt = std::max(wheel * ratio(shiftTo), idleW);                     // crank speed the new gear needs
            if (shiftTo == 0) {                                                            // out of gear
                biteTo = 0; open = 0.025;
                if (bite < 0.05 || gear == 0) { swapGear(); bite = 1; locked = false; finishShift(); }
            } else if (quick) {                                                            // sequential / dual clutch, foot stays down
                cutSpark = !(swapped && omega < wt * 1.05) && shiftT < S * 1.2 + 0.15;
                open = S * 0.3; close = S * 0.6;
                biteTo = swapped ? 1 : 0;
                if (!swapped && bite < 0.1 && shiftT > S * 0.5) { swapGear(); locked = true; }
                if (swapped && bite > 0.99 && !cutSpark) finishShift();
            } else if (shiftTo > shiftFrom && shiftFrom > 0) {                              // foot lifts, clutch, lever, clutch, foot down
                want = swapped ? pedal * smooth01((bite - 0.25) / 0.6) : 0;
                biteTo = swapped || shiftT < 0.03 ? 1 : 0;
                close = S * 0.8;
                if (!swapped && bite < 0.05 && shiftT > S * 0.6) { swapGear(); locked = wt > idleW * 1.1; }
                if (swapped && bite > 0.99) finishShift();
            } else {                                                                       // down: blip the gas to match revs
                if (!swapped && bite < 0.05 && shiftT > S * 0.5) { swapGear(); locked = wt > idleW * 1.1; bite = 0; }
                const double ahead = omega + alpha * 0.050;                                 // where the revs are heading
                if (std::fabs(omega - wt) < 0.030 * redW) matchedT += DT;
                const bool ready = swapped && (matchedT > 0.012 || shiftT > S + 0.50);
                biteTo = ready ? 1 : 0; close = 0.10;
                const double blip = clampd(9.0 * (wt * 1.01 - ahead) / redW + 0.05, 0, 0.95);
                want = ready ? std::max(pedal * smooth01((bite - 0.2) / 0.6), blip * (1 - bite) * 0.4) : blip;
                if (ready && bite > 0.99) finishShift();
            }
        } else if (automatic) automaticShifts();
        bite = travel(bite, biteTo, close, open);

        // Traction control: closes the throttle a little and drops the odd spark.
        if (tcOn && gear > 0 && !launchHold && pedal > 0.03) {
            const double over = slip - 0.17;                                            // aim for the peak of the tyre's grip
            tcHeld = clampd(tcHeld + over * DT * (over > 0 ? 9 : 14), 0, 0.8);
            tcCut = clampd(tcHeld + 0.6 * over, 0, 0.9) * (tcHeld > 0 ? 1 : 0);
        } else tcHeld = tcCut = 0;
        want *= 1 - 0.8 * tcCut;
    }
    void automaticShifts() {
        if (autoWait > 0) { autoWait -= DT; return; }
        const double red = spec.redline, r = rpm();
        if (!ignition || r < spec.idle * 0.7) return;
        if (gear == 0) { if (pedal > 0.03) shift(+1); return; }
        const double up = std::max(spec.idle * 1.8, red * (0.29 + 0.685 * pedal));
        const double down = red * std::max(0.17 + 0.55 * pedal, brake > 0.1 ? 0.32 + 0.34 * brake : 0.0);
        if (gear < spec.gears && locked && pedal > 0.02 && r > up && std::fabs(slip) < 0.25) shift(+1);
        else if (gear > 1 && gearRpm(gear - 1) < down) shift(-1);
    }

    // ---- idle control, limiter, turbo --------------------------------------------------
    void controls() {
        const double r = rpm(), red = spec.redline;
        thrLP += (want > thrLP ? kOpen : kClose) * (want - thrLP);

        // Idle governor: bleeds in just enough air (diesel: fuel) to keep the engine turning.
        const double err = clampd((spec.idle - r) / spec.idle, -1, 1);
        rateLP += ((r - lastRpm) / (DT * spec.idle) - rateLP) * DT * 12;    // idle speeds gained per second
        lastRpm = r;
        if (ignition && !holdRpm && r < spec.idle * 2.2 && thrLP < 0.03 && catchT <= 0 && !(gear > 0 && locked))
            idleTrim = clampd(idleTrim + clampd(err, -0.3, 0.4) * DT * (spec.diesel ? 0.35 : 0.014), 0.0005, spec.diesel ? 0.45 : 0.08);
        if (spec.diesel) { thr = clampd(std::max(thrLP, clampd(idleTrim + 0.30 * err, 0, 0.5)), 0, 1); idleAir = 0; }
        else             { thr = clampd(thrLP, 0, 1); idleAir = clampd(idleTrim + 0.012 * err - 0.002 * rateLP, 0, 0.12); }
        idleSpark = r < spec.idle * 1.5 && thr < 0.05 ? clampd(1 + 2.5 * err, 0.45, 1.25) : 1;
        if (!ignition) thr = idleAir = 0;

        // Rev limiter: cuts the spark until the revs have dropped a little. Holding the brake
        // and the gas in first gear uses it as launch control, at a lower speed.
        const double lim = launchHold ? spec.idle + 0.42 * (red - spec.idle) : red;
        if (limiting) { limitHold -= DT; if (limitHold <= 0 && r < lim * 0.978) limiting = false; }
        else if (r > lim && !holdRpm) { limiting = true; limitHold = 0.012; }

        // Overrun: most injected engines stop fuelling when you lift off, and ease it back in near idle.
        overrun = want < 0.02 && thrLP < 0.08 && !spec.diesel && r > spec.idle * (overrun ? 1.5 : 2.0);
        fuelCut = clampd(fuelCut + DT * (overrun ? 7.0 : (want > 0.02 ? -40.0 : -4.0)), 0, 1);
        if (catchT > 0) catchT -= DT;                                   // still cranking, not caught yet
        spark = ignition && !cutSpark && !limiting && catchT <= 0;

        if (starter > 0) { starter -= DT; if (r > spec.idle * 0.7) starter = 0; }
        else if (ignition && !holdRpm && r < spec.idle * 0.35) starter = 2.0;          // about to stall: crank it again

        // Forced induction
        if (spec.blown == Blown::Turbo) {
            double drive = clampd(exFlow / exFlowRef, 0, 1.6);
            double target = std::min(1.0, std::pow(drive, 0.8) * (0.25 + 0.75 * thr));
            double tau = (target > turbo ? 0.55 : 0.85) * spec.spool;
            turbo += (target - turbo) * DT / tau;
            boost = spec.boostBar * 1e5 * turbo * turbo;
            if (lastThr - thrLP > 0.35 && boost > 0.22e5 && bovT <= 0 && spec.bov != Valve::None) {
                bovT = spec.bov == Valve::BlowOff ? 0.55 : 0.95;
                bovAmp = clampd(boost / (spec.boostBar * 1e5), 0, 1); bovPhase = 0;
                if (spec.bov == Valve::BlowOff) turbo *= 0.8;
            }
            lastThr += (thrLP - lastThr) * DT * 9;
        } else if (spec.blown == Blown::Roots) {
            boost = spec.boostBar * 1e5 * smooth01(thr * 1.3) * clampd(r / red * 1.8, 0, 1);
        }
        double load = clampd(exFlow / exFlowRef, 0, 1);
        heat += (load - heat) * DT * 1.2;
    }
    bool spark = false;
    double kOpen = 0, kClose = 0;                                       // throttle plate speed

    // ---- combustion ------------------------------------------------------------
    // Called once per cycle: decides how much heat this charge will release and when.
    void armCombustion(Cylinder& c) {
        const double n = clampd(rpm() / spec.redline, 0, 1);
        const double fresh = clampd(c.mf / std::max(c.m, 1e-9), 0, 1), residual = 1 - fresh;
        const double fuelMix = 2.55e6;                                   // J per kg of mixture
        double eff = 1, late = 0;
        c.burning = false;

        if (spec.diesel) {
            if (!ignition || limiting || catchT > 0) return;
            double full = c.mf * 1.75e6;
            c.Q = full * std::min(1.0, thr) * (1 + spec.burnVar * rng.gauss()) * c.trim;
            if (rpm() > spec.redline * 0.97) c.Q *= clampd((spec.redline * 1.03 - rpm()) / (spec.redline * 0.06), 0, 1);
            c.burnStart = -9 - 7 * n; c.burnDur = 62;
            c.burning = c.Q > 0; c.xb = 0;
            c.mf *= 1 - 0.9 * clampd(c.Q / std::max(full, 1e-9), 0, 1);      // oxygen used up
            return;
        }
        // Exhaust gas left in the cylinder slows and sometimes kills the burn -> lumpy idle.
        double dil = clampd((residual - 0.16) / 0.40, 0, 1);
        // Combustion is steadier at full load than at idle.
        const double steady = 1 - 0.65 * clampd(pPlenum / PATM, 0, 1);
        eff = 1 - 0.45 * dil + (spec.burnVar * steady * 1.4 + 0.16 * dil) * rng.gauss();
        bool fire = spark && !(rng.uni() < (dil - 0.62) * 0.9) && !(rng.uni() < tcCut * 0.5);

        if (fire && fuelCut > 0) {
            // On the overrun a crackle tune fires a few cylinders very late, straight into the exhaust.
            if (rng.uni() < spec.crackle * 0.45 * fuelCut) { late = 48 + 25 * rng.uni(); eff *= 0.95; }
            else if (rng.uni() < fuelCut) { banks[c.s.bank].fuel += c.mf * spec.crackle * 0.6; return; }
        }
        if (!fire) {
            if (catchT <= 0) banks[c.s.bank].fuel += c.mf * (0.25 + spec.crackle);        // unburnt mixture leaves
            return;
        }
        c.Q = c.mf * fuelMix * clampd(eff, 0.1, 1.25) * c.trim * idleSpark;
        double adv = 9 + 17 * n + 6 * (1 - clampd(pPlenum / PATM, 0, 1)) - 6 * dil;
        if (spec.boostBar > 0) adv -= 5 * boost / (spec.boostBar * 1e5);
        c.burnStart = -adv + late;
        c.burnDur = spec.burnDur * (1 + 0.55 * dil) * (1 + 0.08 * steady * rng.gauss());
        c.burning = true; c.xb = 0;
        c.mf *= 0.02;                                                    // burnt: no longer fresh mixture
    }

    double burnHeat(Cylinder& c, double ph) {                            // ph: -360..360 around TDC
        if (!c.burning || ph < c.burnStart) return 0;
        double u = (ph - c.burnStart) / c.burnDur, x;
        if (u >= 1) { x = 1; c.burning = false; }
        else {
            x = 1 - std::exp(-6 * u * u * u);
            if (spec.diesel) {                                           // premixed "clack", then the slow burn
                double p = clampd(u / 0.085, 0, 1);
                double share = 0.34 - 0.20 * thr;
                x = share * p * p * (3 - 2 * p) + (1 - share) * (1 - std::exp(-4.6 * u));
            }
        }
        double dq = c.Q * std::max(0.0, x - c.xb);
        c.xb = std::max(c.xb, x);
        return dq;
    }

    // Shared by all engine types: compression/expansion, heat release, wall losses, crank torque.
    void compress(Cylinder& c, double Vn, double ph, double dTheta, double under, double& torque, double& knock) {
        const double P0 = c.P, r = (Vn - c.V) / Vn;
        c.P *= 1 - GAM * r + 0.5 * GAM * (GAM - 1) * r * r;
        double dq = burnHeat(c, ph);
        c.T = c.P * Vn / (c.m * RGAS);
        const double hA = 1500 * pistonA * (0.25 + c.P * 4e-7) * (0.4 + omega * 2.2e-3);
        dq -= hA * (c.T - 460) * DT * 2.2;
        c.P += (GAM - 1) * dq / Vn;
        if (c.P < 3000) c.P = 3000;
        if (dTheta > 1e-7) torque += (0.5 * (P0 + c.P) - under) * (Vn - c.V) / dTheta;
        knock += c.P - P0;
        c.V = Vn;
    }

    void exhaustFlow(Cylinder& c, double A) {
        Header& h = headers[c.header];
        if (A <= 1e-9) { c.Ux = 0; return; }
        double Up;
        const double Pp = PATM + 2 * h.pipe.outB + h.pipe.Z * (h.Ulast - c.Ux);
        const double md = valveFlow(c.P, c.T, c.V, Pp, 850, h.pipe.Z, A, Up);
        moveMass(c, md, 850, 0);
        Up *= (1 + 0.04 * spec.exNoise * rng.bi());               // turbulent jet at the valve
        c.Ux = Up; h.U += Up;
        exFlow += std::max(0.0, md) * DT * 6;
    }

    // Move mass across a cylinder boundary (md > 0 leaves). fresh: share of incoming gas that can burn.
    void moveMass(Cylinder& c, double md, double Tin, double fresh) {
        const double dm = md * DT;
        if (dm >= 0) {
            double f = std::min(0.5, dm / c.m);
            c.P -= GAM * RGAS * c.T * dm / c.V;
            // Two-stroke ports aim the fresh charge away from the exhaust, so mostly burnt gas leaves first.
            const double lost = spec.kind == Kind::TwoStroke ? 0.3 : 1.0;
            c.m *= 1 - f; c.mf = std::min(c.mf * (1 - f * lost), c.m * 0.97);
        } else {
            c.P -= GAM * RGAS * Tin * dm / c.V;
            c.m -= dm; c.mf -= dm * fresh;
        }
        c.P = std::max(c.P, 3000.0);
        c.T = c.P * c.V / (c.m * RGAS);
    }

    // ---- four-stroke piston and rotary -------------------------------------------
    void stepFourStroke(Cylinder& c, double dTheta, double& torque, double& knock, double& runnerFlow) {
        double sh = thetaDeg - c.s.fireDeg;
        if (sh < 0) sh += cycle;
        const double a = sh * norm;                                      // 0..720, 0 = firing TDC
        const double ph = a > 360 ? a - 720 : a;
        if (c.lastPh < -75 && ph >= -75) armCombustion(c);
        valveTicks(c, a);
        c.lastPh = ph;

        compress(c, volume(a), ph, dTheta, PATM, torque, knock);
        exhaustFlow(c, Aex * opening(a, spec.evo, spec.evc));

        c.runner.arrive(1.0);
        double Up = 0;
        const double Aiv = Ain * opening(a, spec.ivo, spec.ivc);
        if (Aiv > 1e-9) {
            const double Pp = PATM + 2 * c.runner.outB;
            const double md = valveFlow(c.P, c.T, c.V, Pp, 315, c.runner.Z, Aiv, Up);
            intakeMass(c, md);
        }
        finishRunner(c, Up, runnerFlow);
    }

    void intakeMass(Cylinder& c, double md) {
        if (md >= 0) { c.back += md * DT * (1 - c.mf / c.m); moveMass(c, md, 315, 1); }
        else {
            double burnt = std::min(c.back, -md * DT);                    // re-breathes its own exhaust first
            c.back -= burnt;
            moveMass(c, md, 315 + 250 * burnt / std::max(1e-12, -md * DT), 1 - burnt / std::max(1e-12, -md * DT));
        }
    }
    void finishRunner(Cylinder& c, double Up, double& runnerFlow) {
        const double plen = pPlenum - PATM;
        const double inF = c.runner.outB + c.runner.Z * Up;
        const double inB = plen - c.runner.outF;
        runnerFlow += (c.runner.outF - inB) * c.runner.Y;
        c.runner.send(inF, inB);
    }

    // ---- two-stroke: ports plus crankcase pumping ----------------------------------
    void stepTwoStroke(Cylinder& c, double dTheta, double& torque, double& knock, double& runnerFlow) {
        double a = thetaDeg - c.s.fireDeg;
        if (a < 0) a += 360;
        const double ph = a > 180 ? a - 360 : a;
        if (c.lastPh < -75 && ph >= -75) armCombustion(c);
        c.lastPh = ph;

        const double Vn = volume(a);
        const double Vcc = 2.5 * Vd - (Vn - Vc), VccOld = 2.5 * Vd - (c.V - Vc);
        c.Pcc *= std::pow(VccOld / Vcc, 1.35);
        compress(c, Vn, ph, dTheta, c.Pcc, torque, knock);
        exhaustFlow(c, Aex * 2.3 * opening(a, spec.evo, 360 - spec.evo));

        // transfer ports: crankcase -> cylinder
        const double At = Ain * 1.9 * opening(a, spec.ivo, 360 - spec.ivo);
        if (At > 1e-9) {
            double U;
            const double md = valveFlow(c.P, c.T, c.V, c.Pcc, 330, GAM * c.Pcc * DT / Vcc, At, U);
            intakeMass(c, md);
            c.Pcc += GAM * RGAS * 330 * md * DT / Vcc;
        }
        // reed valve: intake -> crankcase, one way only
        c.runner.arrive(1.0);
        double Up = 0;
        const double Pp = PATM + 2 * c.runner.outB;
        if (Pp > c.Pcc) {
            const double md = valveFlow(c.Pcc, 330, Vcc, Pp, 305, c.runner.Z, Ain * 1.1, Up);
            c.Pcc -= GAM * RGAS * 305 * md * DT / Vcc;
        }
        finishRunner(c, Up, runnerFlow);
    }

    // ---- intake manifold, throttle and air inlet -------------------------------------
    void stepIntake(double runnerFlow, double& in) {
        duct.arrive(1.0);
        // The duct's engine end is at the throttle, its far end is the open inlet.
        const double open = spec.diesel ? 1.0 : std::min(1.0, 0.0004 + idleAir + std::pow(thr, 1.7));
        double Ud = 0;
        const double md = valveFlow(pPlenum, 320, Vpl, PATM + boost + 2 * duct.outB, 310, duct.Z, Athr * open, Ud);
        const double Pup = md >= 0 ? pPlenum : PATM + boost + 2 * duct.outB;
        pPlenum += 1.4 * DT / Vpl * (runnerFlow * pPlenum - md / std::max(1e-3, Pup) * RGAS * 312 * Pup);
        if (omega < 5) pPlenum += (PATM - pPlenum) * DT * 3;
        pPlenum = clampd(pPlenum, 0.12 * PATM, 6 * PATM);
        throttleFlow += 0.02 * (-md - throttleFlow);

        const double hiss = inNoise.lp(rng.bi()) * std::fabs(Ud) * duct.Z * 0.05;
        const double back = -ductTip.lp(duct.outF) * 0.96;
        in = duct.outF + back + hiss;
        duct.send(duct.outB + duct.Z * Ud, back);
    }

    // ---- exhaust system ----------------------------------------------------------------
    void stepExhaust(double& exL, double& exR) {
        exL = exR = 0;
        exFlow -= exFlow * DT * 6;
        for (auto& b : banks) {                                            // headers meet at the collector
            Pipe& p0 = b.pipes[0];
            double num = p0.Y * p0.outB, den = p0.Y;
            for (int h : b.heads) { num += headers[h].pipe.Y * headers[h].pipe.outF; den += headers[h].pipe.Y; }
            b.pj = (2 * num + afterfire(b)) / den;
        }
        const size_t np = banks[0].pipes.size();
        for (auto& b : banks) for (int h : b.heads) {
            Header& H = headers[h];
            H.pipe.send(H.pipe.outB + H.pipe.Z * H.U, b.pj - H.pipe.outF);
            H.Ulast = H.U;
        }
        for (auto& b : banks) b.fIn = b.pj - b.pipes[0].outB;

        for (size_t k = 0; k < np; ++k) {
            if (k + 1 < np) {
                double avg = 0;
                for (auto& b : banks) {
                    Pipe &p = b.pipes[k], &q = b.pipes[k + 1];
                    b.pj = 2 * (p.Y * p.outF + q.Y * q.outB) / (p.Y + q.Y);
                    avg += b.pj;
                }
                avg /= static_cast<double>(banks.size());
                const double mix = static_cast<int>(k) == spec.crossAfter ? spec.crossMix : 0;
                for (auto& b : banks) {
                    Pipe &p = b.pipes[k], &q = b.pipes[k + 1];
                    const double pj = b.pj + mix * (avg - b.pj);
                    const double nextIn = pj - q.outB;
                    p.send(b.fIn, pj - p.outF);
                    b.fIn = nextIn;
                }
            } else {
                for (auto& b : banks) {                                    // the tailpipe tip
                    Pipe& p = b.pipes[k];
                    const double back = -b.tip.lp(p.outF) * 0.88;
                    double rad = p.outF + back;
                    const double flow = std::fabs(p.outF - back);
                    double nz = b.n1.lp(rng.bi()); nz -= b.n2.lp(nz);
                    rad += nz * flow * 0.022 * spec.exNoise;
                    p.send(b.fIn, back);
                    rad = b.air.lp(rad);
                    exL += rad * b.panL; exR += rad * b.panR;
                }
            }
        }
    }

    // Unburnt mixture lighting up in the hot exhaust: the pops and bangs.
    double afterfire(Bank& b) {
        b.fuel -= b.fuel * DT * 1.6;
        if (b.popEnv < 0.02) {
            const double unit = Vd * 1.2;
            const double f = b.fuel / unit;
            if (f > 0.15 && heat > 0.12 && rng.uni() < DT * std::min(f, 6.0) * 7.0 * (0.15 + spec.crackle)) {
                b.popAmp = std::min(f, 4.0) * (0.25 + rng.uni()) * unit * 55000;
                b.popEnv = b.popTail = 1; b.popRise = 0; b.popTau = 0.0010 + 0.0022 * rng.uni();
                b.fuel *= 0.35;
            }
        }
        if (b.popTail <= 1e-4) return 0;
        b.popEnv  -= b.popEnv * DT / b.popTau;
        b.popTail -= b.popTail * DT / (b.popTau * 4);
        b.popRise += (1 - b.popRise) * DT / 0.00012;
        // The burning pocket swells, then shrinks again as it cools: a crack, not a thud.
        // Limited so it never exceeds a strong blowdown pulse.
        const double swell = (b.popEnv - 0.25 * b.popTail) * b.popRise;
        return clampd(b.popAmp * 1.25 * swell, -0.25, 0.60) * (1 + 0.5 * rng.bi());
    }

    // ---- a loose flap ---------------------------------------------------------------------
    // Gas pressure pushes the flap open, the pressure drops, the flap slaps shut, and again.
    // Nothing times it: the pitch comes from its tension, which is never steady.
    double flapSound() {
        const double n = clampd(rpm() / spec.redline, 0, 1);
        tank += DT * (thr > 0.05 ? (0.25 - tank) / 3.0 : (1 - tank) / 1.2);               // a long one runs out of pressure
        if (leak > 0) leak -= DT; else if (thr < 0.05 && rng.uni() < DT * 0.35) leak = 0.05 + 0.15 * rng.uni();
        const double to = std::sqrt(thr) * (1.3 + 1.7 * tank) * (spark ? 1 : 0.3) + (leak > 0 ? 1.25 : 0);
        push += (to - push) * DT / (to > push ? 0.02 : 0.25);

        const double tune = (50 + 45 * n) * (0.45 + 0.35 * std::min(push, 3.0)) * std::exp(30 * sway.lp(rng.bi()));      // Hz
        const double w = 2 * PI * tune, open = 0.1 * std::tanh(25 * std::max(0.0, flapX)), flow = open * std::sqrt(gut);
        gut = std::max(0.0, gut + DT * (90 * (push - gut) - 3500 * flow));
        const bool shut = flapX < 0;
        flapV += DT * (w * w * (gut - grip - flapX * (shut ? 4 : 1)) - w * (shut ? 1.6 : 0.25) * flapV);
        flapX += DT * flapV;
        if (!shut && flapX < 0) grip = 1 + 0.22 * rng.uni() * (rng.uni() < 0.12 * (1.6 - tank) ? 2 : 1);                  // sticks a little differently each time

        const double jet = flow * (1 + 0.10 * wet.lp(rng.bi()));                           // the air is turbulent
        const double y = soft.lp((jet - flowWas) * SR / 2000); flowWas = jet;
        return y + 0.7 * cheeks.run(y);
    }

    // ---- crankshaft, clutch, gearbox, car -----------------------------------------------
    double ratio(int g) const {
        if (g <= 0) return 0;
        if (spec.gears == 1) return gTop;
        double u = static_cast<double>(spec.gears - g) / (spec.gears - 1);
        return gTop * std::pow(spec.spread, std::pow(u, 1.12));
    }
    void stepCrank(double gasTorque) {
        const double n = omega * 60 / (2 * PI) / spec.redline;
        const double vol = spec.litres * 1e-3 * (spec.kind == Kind::Rotary ? 2 : 1);
        const double fmep = (0.55 + 0.45 * n + 0.75 * n * n) * 1e5 * spec.friction;
        const double strokes = spec.kind == Kind::TwoStroke ? 2 * PI : 4 * PI;
        double T = gasTorque;
        double drag = fmep * vol / strokes;
        if (spec.blown == Blown::Roots) drag += 0.10 * boost * vol / strokes * 4;
        T -= omega > 0.5 ? drag : drag * omega * 2;

        if (starter > 0) {
            const double cranking = 27.0;                                   // rad/s, about 260 rpm
            T += std::max(0.0, cranking * 1.25 - omega) * peakTorque * 0.09;
        }
        torqueLP += (T - torqueLP) * DT * 14;
        showT += (T - showT) * DT * 5;

        double load = 0;
        if (spec.propeller) {
            const double wr = spec.redline * 0.97 * 2 * PI / 60;
            load = peakTorque * 0.92 * (omega / wr) * (omega / wr);
        } else {
            load = clutchTorque();
            stepCar(load * ratio(gear) * 0.94);
        }
        if (!holdRpm) omega = std::max(0.0, omega + (T - load) / spec.inertia * DT);
    }

    // The clutch is a friction plate in series with a springy driveline. It locks once both
    // sides turn together, and slips when asked for more torque than it is clamped for.
    double clutchTorque() {
        if (gear == 0) { twist = shaftT = 0; locked = false; return 0; }
        const double idleW = spec.idle * 2 * PI / 60, redW = spec.redline * 2 * PI / 60;
        const double wg = wheel * ratio(gear), d = omega - wg;
        double engage = bite * (1 - smooth01(clutchPedal * 1.15));
        if (locked && !shifting && (wg < idleW * 0.90 || (pedal < 0.03 && wg < idleW * 1.12))) locked = false;
        if (!locked) {                                                    // pulling away: hold the revs up and let it slip
            const double lift = std::pow(pedal, 1.3);
            const double bitePoint = idleW * 1.42 * (1 - lift) + (idleW + 0.34 * (redW - idleW)) * lift;
            engage *= launchHold ? 0 : smooth01((omega - 0.82 * bitePoint) / (0.55 * bitePoint));
            if (std::fabs(d) < 0.012 * redW && wg > idleW * 1.15 && bite > 0.9 && clutchPedal < 0.1) locked = true;
        }
        const double cap = peakTorque * 2.3 * engage * std::sqrt(engage);
        if (cap < 1e-6) { twist = shaftT = 0; return 0; }
        const double wn = 2 * PI * (3.6 + 0.9 * gear), K = spec.inertia * wn * wn, C = 2 * 0.24 * spec.inertia * wn;
        twist += d * DT;
        double Ts = K * twist + C * d;
        if (std::fabs(Ts) > cap) { Ts = Ts > 0 ? cap : -cap; twist = (Ts - C * d) / K; }
        shaftT = Ts;
        return Ts;
    }

    // Driven wheels and car are separate, joined by tyre grip, so the wheels can spin or lock.
    void stepCar(double drive) {
        const double m = spec.mass, mw = m * 0.05;
        slip = (wheel - vel) / std::max(1.5, std::max(wheel, vel));
        tyreF = m * 9.81 * spec.grip * std::sin(1.5 * std::atan(8.5 * slip));
        const double stop = brake * std::min(9.0, spec.grip * 10.5) * m;
        const double top = spec.vmax / 3.6, dragK = peakTorque * 0.85 * gTop / (top * top);
        const double before = vel;
        wheel += DT / mw * (drive - tyreF - 0.35 * stop * clampd(wheel * 8, 0, 1));
        vel   += DT / m * (tyreF - 0.65 * stop * clampd(vel * 8, 0, 1) - 0.12 * m * clampd(vel * 4, 0, 1) - dragK * vel * vel);
        if (wheel < 0) wheel = 0;
        if (vel < 0) vel = 0;
        accel += ((vel - before) / DT - accel) * DT * 12;                  // smoothed for the g-meter
    }

    // ---- valve train, block, starter, gears -----------------------------------------------
    void valveTicks(Cylinder& c, double a) {
        const double prev = c.lastPh < 0 ? c.lastPh + 720 : c.lastPh;
        if (spec.kind != Kind::FourStroke) return;
        const double n = 0.25 + rpm() / spec.redline;
        if (prev < spec.ivc && a >= spec.ivc) tick += n * n * (0.7 + 0.5 * rng.uni());
        if (prev < spec.evc && a >= spec.evc && prev > 90) tick += n * n * (0.5 + 0.5 * rng.uni());
    }
    void stepMechanical(double knock, double& mech) {
        const double k = knockHp.hp(knock) * 2.2e-4;
        clunk -= clunk * DT * 420;
        const double ex = k + tickLp.lp(tick * (0.6 + rng.bi())) * 2.0 + clunk * (0.7 + 0.6 * rng.bi());
        tick -= tick * DT * 2600;
        double y = res[0].run(ex) * 1.2 + res[1].run(ex) + res[2].run(ex) * 0.8;
        mech = mechLp.lp(y) * gMech * spec.mechLevel;
        if (muteExtras) return;

        if (starter > 0 && !spec.flap) {                                    // starter motor pinion whine
            phStart += omega * 11.5 * DT; if (phStart > 2 * PI) phStart -= 2 * PI;
            const double s = std::sin(phStart * 1.0) + 0.6 * std::sin(phStart * 2 + 0.4) + 0.35 * std::sin(phStart * 5) + 0.25 * rng.bi();
            mech += s * 0.05 * clampd(omega / 20, 0, 1);
        }
        if (spec.gearWhine > 0 && gear > 0 && !spec.propeller) {            // straight-cut gears
            phGear += wheel * gTop * (1.6 + 0.12 * gear) * 7.0 * DT;
            if (phGear > 2 * PI) phGear -= 2 * PI * std::floor(phGear / (2 * PI));
            const double l = 0.3 + clampd(std::fabs(shaftT) / peakTorque, 0, 1);
            mech += (std::sin(phGear) + 0.4 * std::sin(2 * phGear)) * spec.gearWhine * l * 0.05 * clampd(vel / 25, 0, 1);
        }
    }
    double roadSound() {
        if (muteExtras || spec.propeller) return 0;
        const double n = rng.bi(), sp = vel / 40;
        double y = roadLp.lp(n) * 3.0 * std::min(1.5, sp) + windHp.hp(windLp.lp(n)) * 0.95 * sp * sp;
        // Tyres past their grip: scrub plus a wavering squeal.
        const double over = clampd((std::fabs(slip) - 0.16) * 4, 0, 1) * clampd(std::fabs(wheel - vel) / 2.0, 0, 1);
        sqEnv += (over - sqEnv) * DT * (over > sqEnv ? 25 : 12);
        if (sqEnv > 0.002) y += sqEnv * ((sq1.run(n) * 17.0 + sq2.run(n) * 9.0) * spec.squeal + scrubLp.lp(n) * 1.3);
        return y;
    }

    // ---- turbo, blow-off valve, supercharger, propeller ----------------------------------------
    double blowerSound() {
        if (muteExtras || spec.blown == Blown::None) return 0;
        wob += 0.0006 * (rng.bi() - wob);
        double y = 0;
        if (spec.blown == Blown::Turbo) {
            const double rps = (250 + 2150 * turbo) / std::sqrt(spec.spool);      // turbo shaft speed
            phTurbo += rps * (1 + 0.05 * wob) * DT; phTurbo -= std::floor(phTurbo);
            const double lvl = std::pow(turbo, 1.6) * (0.35 + 0.65 * thr);
            y += (std::sin(2 * PI * phTurbo) * 0.55 + 0.30 * std::sin(4 * PI * phTurbo)) * lvl * 0.075 * spec.whistle;
            y += whLp.lp(rng.bi()) * lvl * turbo * 0.045 * spec.whistle;            // compressor rush
            if (bovT > 0) {
                bovT -= DT;
                double nz = bovLp.lp(rng.bi()); nz = bovHp.hp(nz);
                if (spec.bov == Valve::BlowOff) {
                    const double t = 0.55 - bovT;
                    y += nz * bovAmp * std::exp(-t * 8.5) * (1 - std::exp(-t * 220)) * 0.95;
                } else {                                                            // compressor surge: "stu-tu-tu"
                    const double t = 0.95 - bovT;
                    bovPhase += (27 - 15 * t) * DT; bovPhase -= std::floor(bovPhase);
                    const double chop = std::exp(-bovPhase * 5.5) * (1 - std::exp(-bovPhase * 60));
                    y += nz * bovAmp * chop * std::exp(-t * 2.6) * 1.5;
                    y += std::sin(2 * PI * phTurbo * 0.5) * chop * bovAmp * std::exp(-t * 3) * 0.10;
                }
            }
        } else {
            // Meshing rotors: pitch locked to the crank, loudness follows boost.
            phBlower += omega / (2 * PI) * 2.15 * 6 * (1 + 0.004 * wob) * DT; phBlower -= std::floor(phBlower);
            const double p = 2 * PI * phBlower;
            const double lvl = (0.10 + 0.9 * boost / (spec.boostBar * 1e5)) * clampd(rpm() / spec.redline * 1.5, 0, 1);
            y += (std::sin(p) + 0.55 * std::sin(2 * p + 0.7) + 0.32 * std::sin(3 * p + 1.9) + 0.15 * std::sin(4 * p)) * lvl * 0.13 * spec.whistle;
        }
        return y;
    }
    double propSound() {
        if (muteExtras) return 0;
        const double n = rpm() / spec.redline;
        phProp += omega / (2 * PI) * spec.propGear * spec.propBlades * DT;
        if (phProp >= 1) { phProp -= std::floor(phProp); wob = 0.18 * rng.bi(); }
        const double w = 0.11 - 0.05 * clampd(n, 0, 1);                              // sharper near sonic tips
        const double x = (phProp - 0.5) / w, bump = -x * std::exp(-0.5 * x * x);
        const double swish = propHp.hp(propLp.lp(rng.bi())) * (0.35 + 1.4 * std::exp(-0.5 * x * x));
        return (bump * (1 + wob) + swish * 1.6) * std::pow(clampd(n, 0, 1.1), 2.1) * spec.propLevel * 1.3;
    }
};

// =============================================================================
//  5. THE ENGINES       (add your own at the end of the list)
// =============================================================================

// Evenly or unevenly spaced firing: angles in crank degrees, one bank index per cylinder.
static std::vector<CylSpec> layout(const std::vector<double>& deg, const std::vector<int>& bank,
                                   const std::vector<double>& headerLen) {
    std::vector<CylSpec> v;
    for (size_t i = 0; i < deg.size(); ++i)
        v.push_back({deg[i], bank[i % bank.size()], headerLen[i % headerLen.size()], -1});
    return v;
}
static std::vector<double> even(int n, double cycle = 720) {
    std::vector<double> d;
    for (int i = 0; i < n; ++i) d.push_back(i * cycle / n);
    return d;
}

static std::vector<EngineSpec> makeEngines() {
    std::vector<EngineSpec> list;
    auto add = [&](const std::string& name, const std::string& blurb, const std::function<void(EngineSpec&)>& f) {
        EngineSpec s; s.name = name; s.blurb = blurb; f(s); list.push_back(s);
    };

    add("Muscle V8", "6.2 L cross-plane, X-pipe, street mufflers", [](EngineSpec& s) {
        // Firing order 1-8-4-3-6-5-7-2: each bank fires unevenly, and that is the burble.
        s.cyl = layout(even(8), {0, 1, 1, 0, 1, 0, 0, 1}, {0.62, 0.78, 0.55, 0.85, 0.70, 0.60, 0.90, 0.66});
        s.litres = 6.2; s.boreStroke = 1.12; s.idle = 680; s.redline = 6600; s.inertia = 0.38;
        s.evo = 118; s.evc = 384; s.ivo = 338; s.ivc = 598; s.burnVar = 0.05;
        s.headerDia = 0.046;
        s.exhaust = {{1.3, 0.070, 8000, 0.97}, {0.9, 0.068, 7000, 0.97}, {0.50, 0.150, 2600, 0.93}, {0.75, 0.066, 7000, 0.97}};
        s.crossAfter = 0; s.crossMix = 0.45; s.crackle = 0.35; s.steep = 0.9;
        s.mass = 1700; s.vmax = 285; s.gears = 6; s.inLevel = 0.30;
        s.grip = 0.80;
    });

    add("Supercharged V8", "6.6 L drag car, open headers, Roots blower", [](EngineSpec& s) {
        s.cyl = layout(even(8), {0, 1, 1, 0, 1, 0, 0, 1}, {0.75, 0.80, 0.70, 0.85, 0.78, 0.72, 0.88, 0.76});
        s.litres = 6.6; s.boreStroke = 1.15; s.compression = 8.8; s.idle = 950; s.redline = 7200; s.inertia = 0.42;
        s.evo = 108; s.evc = 392; s.ivo = 328; s.ivc = 604; s.burnVar = 0.09;
        s.headerDia = 0.052;
        s.exhaust = {{0.45, 0.089, 12000, 0.99}, {0.35, 0.089, 12000, 0.99}};
        s.steep = 1.25; s.exNoise = 1.3; s.crackle = 0.55;
        s.blown = Blown::Roots; s.boostBar = 0.8; s.inLevel = 0.5; s.whistle = 1.3;
        s.mass = 1450; s.vmax = 300; s.gears = 4; s.spread = 2.9; s.shiftTime = 0.16;
        s.grip = 1.30;                             // drag slicks
    });

    add("Flat-plane V8", "4.5 L exotic, 9000 rpm scream", [](EngineSpec& s) {
        s.cyl = layout(even(8), {0, 1}, {0.620, 0.624, 0.628, 0.618, 0.622, 0.630, 0.625, 0.619});
        s.litres = 4.5; s.boreStroke = 1.16; s.compression = 12.3; s.idle = 950; s.redline = 9000; s.inertia = 0.17;
        s.breath = 1.2; s.evo = 122; s.evc = 380; s.ivo = 340; s.ivc = 600;
        s.headerDia = 0.044;
        s.exhaust = {{0.85, 0.064, 11000, 0.98}, {0.30, 0.115, 5500, 0.95}, {0.45, 0.058, 11000, 0.98}};
        s.crossAfter = 0; s.crossMix = 0.25; s.steep = 1.15; s.crackle = 0.45;
        s.runnerLen = 0.24; s.inLevel = 0.42; s.mass = 1450; s.vmax = 325; s.gears = 7; s.shiftTime = 0.08;
        s.grip = 0.95; s.pedalTime = 0.16;
    });

    add("Exotic V10", "5.2 L, even-firing, two five-cylinder banks", [](EngineSpec& s) {
        s.cyl = layout(even(10), {0, 1}, {0.600, 0.606, 0.612, 0.597, 0.609, 0.603, 0.598, 0.614, 0.607, 0.601});
        s.litres = 5.2; s.boreStroke = 0.91; s.compression = 12.5; s.idle = 900; s.redline = 8700; s.inertia = 0.19;
        s.breath = 1.2; s.evo = 122; s.evc = 380; s.ivo = 342; s.ivc = 600;
        s.headerDia = 0.042;
        s.exhaust = {{1.0, 0.066, 10000, 0.98}, {0.35, 0.125, 4500, 0.94}, {0.5, 0.060, 10000, 0.98}};
        s.crossAfter = 0; s.crossMix = 0.35; s.steep = 1.1; s.crackle = 0.6;
        s.inLevel = 0.42; s.mass = 1500; s.vmax = 325; s.gears = 7; s.shiftTime = 0.08;
        s.grip = 1.15; s.pedalTime = 0.16;           // all-wheel drive
    });

    add("Grand Tourer V12", "6.5 L, silky, six cylinders per side", [](EngineSpec& s) {
        s.cyl = layout(even(12), {0, 1}, {0.575, 0.580, 0.586, 0.572, 0.588, 0.581, 0.577, 0.585, 0.583, 0.574, 0.590, 0.579});
        s.litres = 6.5; s.boreStroke = 1.2; s.compression = 12; s.idle = 850; s.redline = 8500; s.inertia = 0.24;
        s.breath = 1.15; s.evo = 124; s.evc = 378; s.ivo = 344; s.ivc = 596;
        s.headerDia = 0.042;
        s.exhaust = {{1.1, 0.066, 10000, 0.98}, {0.40, 0.130, 4500, 0.94}, {0.55, 0.060, 10000, 0.98}};
        s.crossAfter = 0; s.crossMix = 0.2; s.steep = 1.1; s.crackle = 0.4;
        s.inLevel = 0.45; s.mass = 1600; s.vmax = 340; s.gears = 7; s.shiftTime = 0.10;
        s.grip = 0.95; s.pedalTime = 0.17;
    });

    add("Grand Prix V10", "3.0 L race engine, 18,500 rpm", [](EngineSpec& s) {
        s.cyl = layout(even(10), {0, 1}, {0.420, 0.421, 0.422, 0.419, 0.420, 0.422, 0.421, 0.419, 0.422, 0.420});
        s.litres = 3.0; s.boreStroke = 2.3; s.compression = 13; s.rodRatio = 2.6; s.idle = 4200; s.redline = 18500; s.inertia = 0.036;
        s.breath = 1.35; s.evo = 112; s.evc = 396; s.ivo = 324; s.ivc = 612; s.burnVar = 0.05; s.burnDur = 60; s.friction = 1.7;
        s.headerDia = 0.050;
        s.exhaust = {{0.22, 0.074, 18000, 0.99}, {0.18, 0.078, 18000, 0.99}};
        s.steep = 1.4; s.exNoise = 0.8; s.crackle = 0.5; s.runnerLen = 0.13; s.plenum = 9; s.ductLen = 0.25;
        s.inLevel = 0.40; s.mechLevel = 0.14; s.gearWhine = 0.9; s.mass = 620; s.vmax = 350; s.gears = 7; s.spread = 3.1; s.shiftTime = 0.045;
        s.block = {{1400, 2900, 5200}};
        s.grip = 1.60; s.pedalTime = 0.12;
    });

    add("Air-cooled Flat-six", "3.6 L sports car, raspy, fan and valve clatter", [](EngineSpec& s) {
        s.cyl = layout(even(6), {0, 1}, {0.40, 0.44, 0.52, 0.42, 0.47, 0.50});
        s.litres = 3.6; s.boreStroke = 1.31; s.compression = 11.3; s.idle = 850; s.redline = 7600; s.inertia = 0.15;
        s.evo = 122; s.evc = 380; s.ivo = 342; s.ivc = 596; s.burnVar = 0.045;
        s.headerDia = 0.044;
        s.exhaust = {{0.55, 0.060, 9000, 0.97}, {0.32, 0.130, 3600, 0.93}, {0.35, 0.062, 9000, 0.97}};
        s.crossAfter = 1; s.crossMix = 0.6; s.steep = 1.1; s.crackle = 0.4;
        s.inLevel = 0.45; s.mechLevel = 0.30; s.mass = 1370; s.vmax = 300; s.gears = 6; s.shiftTime = 0.18;
        s.block = {{1100, 2400, 4300}};
        s.grip = 1.00;                             // engine over the driven wheels
    });

    add("Turbo Straight-six", "3.0 L big single turbo, blow-off valve", [](EngineSpec& s) {
        s.cyl = layout(even(6), {0}, {0.45, 0.42, 0.50, 0.44, 0.52, 0.47});
        s.litres = 3.0; s.boreStroke = 1.0; s.compression = 8.8; s.idle = 820; s.redline = 7800; s.inertia = 0.2;
        s.headerDia = 0.044;
        s.exhaust = {{0.18, 0.055, 3500, 0.82}, {1.8, 0.089, 7000, 0.97}, {0.45, 0.170, 3000, 0.94}, {0.55, 0.089, 8000, 0.97}};
        s.steep = 1.0; s.crackle = 0.7; s.exNoise = 1.2;
        s.blown = Blown::Turbo; s.boostBar = 1.4; s.spool = 1.35; s.bov = Valve::BlowOff; s.whistle = 1.2;
        s.inLevel = 0.40; s.mass = 1550; s.vmax = 300; s.gears = 6;
        s.grip = 0.85;
    });

    add("Rally Five-cylinder", "2.2 L turbo, offbeat warble, flutter, bangs", [](EngineSpec& s) {
        s.cyl = layout(even(5), {0}, {0.40, 0.52, 0.46, 0.58, 0.43});
        s.litres = 2.2; s.boreStroke = 0.94; s.compression = 8.0; s.idle = 1050; s.redline = 8000; s.inertia = 0.11;
        s.evo = 116; s.evc = 386; s.ivo = 334; s.ivc = 600; s.burnVar = 0.07;
        s.headerDia = 0.044;
        s.exhaust = {{0.16, 0.055, 5000, 0.86}, {1.7, 0.080, 10000, 0.98}, {0.5, 0.076, 10000, 0.98}};
        s.steep = 1.25; s.crackle = 1.0; s.exNoise = 1.2;
        s.blown = Blown::Turbo; s.boostBar = 1.5; s.spool = 1.2; s.bov = Valve::Flutter; s.whistle = 1.2;
        s.inLevel = 0.45; s.gearWhine = 0.7; s.mass = 1150; s.vmax = 220; s.gears = 6; s.spread = 3.6; s.shiftTime = 0.12;
        s.grip = 0.95; s.squeal = 0.2; s.pedalTime = 0.14;
    });

    add("Hot Hatch Four", "2.0 L naturally aspirated, 8400 rpm", [](EngineSpec& s) {
        s.cyl = layout(even(4), {0}, {0.60, 0.64, 0.62, 0.66});
        s.litres = 2.0; s.boreStroke = 1.0; s.compression = 11.5; s.idle = 850; s.redline = 8400; s.inertia = 0.105;
        s.breath = 1.15; s.evo = 124; s.evc = 378; s.ivo = 344; s.ivc = 598;
        s.headerDia = 0.042;
        s.exhaust = {{1.9, 0.060, 8000, 0.97}, {0.45, 0.150, 3000, 0.93}, {0.40, 0.056, 8000, 0.97}};
        s.steep = 1.0; s.crackle = 0.3; s.inLevel = 0.60; s.mass = 1250; s.vmax = 235; s.gears = 6;
        s.grip = 0.65;                             // front-wheel drive
    });

    add("Boxer Four Turbo", "2.5 L, unequal headers, that off-beat rumble", [](EngineSpec& s) {
        // One side's pulses travel almost a metre further before they reach the collector.
        s.cyl = layout(even(4), {0}, {0.50, 0.58, 1.35, 1.48});
        s.litres = 2.5; s.boreStroke = 1.26; s.compression = 8.4; s.idle = 780; s.redline = 6900; s.inertia = 0.165;
        s.burnVar = 0.06; s.headerDia = 0.044;
        s.exhaust = {{0.22, 0.055, 3500, 0.88}, {1.9, 0.076, 6500, 0.97}, {0.45, 0.165, 2600, 0.94}, {0.45, 0.076, 7000, 0.97}};
        s.steep = 0.9; s.crackle = 0.6;
        s.blown = Blown::Turbo; s.boostBar = 1.0; s.spool = 0.9; s.bov = Valve::BlowOff;
        s.inLevel = 0.32; s.mass = 1450; s.vmax = 250; s.gears = 6;
        s.grip = 1.05;                             // all-wheel drive
    });

    add("Twin-rotor Rotary", "1.3 L peripheral port, brapping idle", [](EngineSpec& s) {
        s.kind = Kind::Rotary;
        // Two rotors, three faces each. All faces of a rotor share one exhaust port.
        for (int r = 0; r < 2; ++r) for (int f = 0; f < 3; ++f)
            s.cyl.push_back({r * 180.0 + f * 360.0, 0, r ? 0.62 : 0.56, r});
        std::sort(s.cyl.begin(), s.cyl.end(), [](const CylSpec& a, const CylSpec& b) { return a.header < b.header; });
        s.litres = 1.3; s.compression = 9.4; s.idle = 1150; s.redline = 9200; s.inertia = 0.082; s.breath = 1.1;
        s.evo = 112; s.evc = 380; s.ivo = 338; s.ivc = 592; s.burnVar = 0.08; s.burnDur = 66;
        s.headerDia = 0.050;
        s.exhaust = {{1.7, 0.070, 11000, 0.98}, {0.35, 0.120, 6000, 0.95}, {0.35, 0.070, 11000, 0.98}};
        s.steep = 1.4; s.crackle = 0.8; s.exNoise = 1.2; s.inLevel = 0.45; s.mechLevel = 0.08;
        s.mass = 1200; s.vmax = 260; s.gears = 5; s.spread = 3.6;
        s.grip = 0.85; s.pedalTime = 0.16;
    });

    add("Cruiser V-twin", "1.8 L, 45 degree, uneven potato-potato beat", [](EngineSpec& s) {
        // A shared crankpin gives firing gaps of 315 and 405 degrees.
        s.cyl = layout({0, 315}, {0, 0}, {0.45, 0.62});
        s.litres = 1.8; s.boreStroke = 0.9; s.compression = 9.6; s.idle = 780; s.redline = 5600; s.inertia = 0.18;
        s.evo = 116; s.evc = 388; s.ivo = 332; s.ivc = 604; s.burnVar = 0.09;
        s.headerDia = 0.046;
        s.exhaust = {{0.50, 0.050, 12000, 0.98}, {0.45, 0.070, 9000, 0.96}, {0.08, 0.054, 12000, 0.99}};
        s.steep = 1.4; s.exNoise = 1.5; s.crackle = 0.35; s.inLevel = 0.35; s.mechLevel = 0.22;
        s.runnerLen = 0.16; s.plenum = 0.7; s.mass = 400; s.vmax = 185; s.gears = 6; s.spread = 3.3;
        s.block = {{700, 1500, 3100}};
        s.grip = 0.85; s.squeal = 0.7;
    });

    add("Superbike Four", "1.0 L, 14,000 rpm, race can", [](EngineSpec& s) {
        s.cyl = layout(even(4), {0}, {0.480, 0.484, 0.478, 0.486});
        s.litres = 1.0; s.boreStroke = 1.55; s.compression = 13; s.rodRatio = 2.0; s.idle = 1300; s.redline = 14000; s.inertia = 0.023;
        s.breath = 1.3; s.evo = 118; s.evc = 386; s.ivo = 334; s.ivc = 606; s.friction = 1.4;
        s.headerDia = 0.036;
        s.exhaust = {{0.70, 0.052, 13000, 0.98}, {0.30, 0.085, 6500, 0.95}, {0.08, 0.052, 13000, 0.99}};
        s.steep = 1.25; s.crackle = 0.6; s.runnerLen = 0.15; s.plenum = 2.2; s.ductLen = 0.3;
        s.inLevel = 0.55; s.mass = 270; s.vmax = 299; s.gears = 6; s.spread = 2.6; s.shiftTime = 0.055;
        s.block = {{1300, 2700, 4800}};
        s.grip = 1.00; s.squeal = 0.7; s.pedalTime = 0.13;
    });

    add("Two-stroke Dirt Bike", "200 cc single with an expansion chamber", [](EngineSpec& s) {
        s.kind = Kind::TwoStroke;
        s.cyl = layout({0}, {0}, {0.18});
        s.litres = 0.20; s.friction = 1.5; s.boreStroke = 0.92; s.compression = 8.5; s.idle = 1700; s.redline = 9200; s.inertia = 0.011;
        s.breath = 1.6; s.evo = 86; s.ivo = 116; s.burnVar = 0.10; s.burnDur = 46;
        s.headerDia = 0.040;
        // header, diffuser, belly, baffle cone, stinger, silencer
        s.exhaust = {{0.20, 0.052, 12000, 0.99}, {0.16, 0.078, 12000, 0.99}, {0.22, 0.110, 12000, 0.99},
                     {0.10, 0.060, 12000, 0.99}, {0.22, 0.026, 12000, 0.98}, {0.24, 0.036, 6500, 0.95}};
        s.steep = 1.2; s.crackle = 0.25; s.runnerLen = 0.12; s.plenum = 0.6; s.ductLen = 0.25;
        s.inLevel = 0.40; s.mechLevel = 0.20; s.mass = 180; s.vmax = 125; s.gears = 5; s.spread = 2.7; s.shiftTime = 0.09;
        s.block = {{1300, 2800, 5000}};
        s.grip = 0.60; s.squeal = 0; s.pedalTime = 0.12;
    });

    add("Semi-truck Diesel", "13 L turbo six, clatter and whistle", [](EngineSpec& s) {
        s.diesel = true;
        s.cyl = layout(even(6), {0}, {0.40, 0.45, 0.50, 0.42, 0.48, 0.52});
        s.litres = 13; s.boreStroke = 0.81; s.compression = 16.5; s.idle = 600; s.redline = 2150; s.inertia = 3.4;
        s.evo = 126; s.evc = 372; s.ivo = 348; s.ivc = 580; s.burnVar = 0.05; s.friction = 1.3;
        s.headerDia = 0.055;
        s.exhaust = {{0.25, 0.080, 2600, 0.85}, {2.2, 0.127, 5000, 0.97}, {0.9, 0.260, 2200, 0.93}, {1.6, 0.127, 5000, 0.97}};
        s.steep = 0.8; s.blown = Blown::Turbo; s.boostBar = 1.9; s.spool = 1.9; s.whistle = 1.8; s.plenum = 12;
        s.inLevel = 0.30; s.mechLevel = 0.62; s.mass = 17000; s.vmax = 105; s.gears = 9; s.spread = 7.5; s.shiftTime = 0.45;
        s.block = {{620, 1450, 2700}};
        s.grip = 0.35; s.pedalTime = 0.30;
    });

    add("Radial Aircraft", "30 L nine-cylinder and a big propeller", [](EngineSpec& s) {
        // Fires every second cylinder around the circle: 1-3-5-7-9-2-4-6-8.
        s.cyl = layout(even(9), {0}, {0.35, 0.48, 0.62, 0.75, 0.90, 0.42, 0.55, 0.70, 0.82});
        s.litres = 30; s.boreStroke = 0.89; s.compression = 6.7; s.idle = 520; s.redline = 2400; s.inertia = 11;
        s.evo = 112; s.evc = 390; s.ivo = 338; s.ivc = 600; s.burnVar = 0.13;
        s.headerDia = 0.072;
        s.exhaust = {{0.60, 0.120, 9000, 0.98}, {0.40, 0.120, 9000, 0.98}};
        s.steep = 1.1; s.crackle = 0.3; s.exNoise = 0.7; s.airHz = 3200; s.plenum = 14; s.runnerLen = 0.6;
        s.inLevel = 0.2; s.mechLevel = 0.22; s.propeller = true; s.propGear = 0.5625; s.propBlades = 3; s.propLevel = 0.75;
        s.block = {{520, 1200, 2400}};
        s.pedalTime = 0.9;                            // a big lever, moved with care
    });

    add("Fighter-plane V12", "27 L supercharged, twelve open stub exhausts", [](EngineSpec& s) {
        // Every cylinder exhales through its own short stack: twelve separate "banks".
        s.cyl = layout(even(12), {0, 11, 4, 7, 2, 9, 5, 6, 1, 10, 3, 8}, {0.16});
        s.litres = 27; s.boreStroke = 0.9; s.compression = 6.0; s.idle = 600; s.redline = 3000; s.inertia = 8;
        s.evo = 114; s.evc = 384; s.ivo = 340; s.ivc = 598; s.burnVar = 0.10;
        s.headerDia = 0.062;
        s.exhaust = {{0.16, 0.066, 14000, 0.99}};
        s.steep = 1.3; s.crackle = 0.35; s.exNoise = 0.35; s.airHz = 1600; s.plenum = 14; s.runnerLen = 0.4;
        s.blown = Blown::Roots; s.boostBar = 0.6; s.whistle = 0.35;
        s.inLevel = 0.25; s.mechLevel = 0.20; s.propeller = true; s.propGear = 0.477; s.propBlades = 4; s.propLevel = 0.5;
        s.block = {{600, 1300, 2600}};
        s.pedalTime = 0.8;
    });

    return list;
}

// =============================================================================
//  6. MICROPHONES, SPACE AND MASTERING
// =============================================================================

enum class Mic { Outside = 0, EngineBay = 1, Cabin = 2 };

} // namespace fo

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace {

const std::vector<fo::EngineSpec>& specs() {
    static const std::vector<fo::EngineSpec> kSpecs = fo::makeEngines();
    return kSpecs;
}

const std::vector<FiringOrderPresetInfo>& preset_table() {
    static const std::vector<FiringOrderPresetInfo> kTable = [] {
        std::vector<FiringOrderPresetInfo> out;
        out.reserve(specs().size());
        for (const auto& s : specs()) {
            FiringOrderPresetInfo info;
            info.name = s.name;
            info.description = s.blurb;
            info.idleRpm = static_cast<float>(s.idle);
            info.redlineRpm = static_cast<float>(s.redline);
            info.cylinders = static_cast<int>(s.cyl.size());
            info.gears = s.gears;
            info.propeller = s.propeller;
            out.push_back(info);
        }
        return out;
    }();
    return kTable;
}

float soft_limit(double x) noexcept {
    const double t = std::tanh(x * 0.45);
    return static_cast<float>(t * 0.92);
}

} // namespace

struct FiringOrderEngine::Impl {
    std::size_t index{};
    fo::Engine engine;
    fo::OnePole dcL, dcR, dcI, aaL, aaR;

    Impl(std::size_t idx, bool calibrate)
        : index(std::min(idx, specs().size() - 1U)),
          engine(specs()[index], calibrate) {
        dcL.set(22.0);
        dcR.set(22.0);
        dcI.set(28.0);
        aaL.set(19000.0);
        aaR.set(19000.0);
    }
};

std::span<const FiringOrderPresetInfo> firing_order_presets() {
    return preset_table();
}

std::size_t find_firing_order_preset(std::string_view name) {
    const auto& table = preset_table();
    for (std::size_t i = 0; i < table.size(); ++i) {
        if (table[i].name == name) return i;
    }
    return table.size();
}

FiringOrderEngine::FiringOrderEngine(std::size_t presetIndex, bool calibrate)
    : impl_(std::make_unique<Impl>(presetIndex, calibrate)) {}

FiringOrderEngine::~FiringOrderEngine() = default;
FiringOrderEngine::FiringOrderEngine(FiringOrderEngine&&) noexcept = default;
FiringOrderEngine& FiringOrderEngine::operator=(FiringOrderEngine&&) noexcept = default;

std::size_t FiringOrderEngine::preset_index() const noexcept { return impl_ ? impl_->index : 0U; }
std::string_view FiringOrderEngine::name() const noexcept { return impl_ ? impl_->engine.spec.name : std::string_view{}; }

void FiringOrderEngine::start() { if (impl_) impl_->engine.start(); }
void FiringOrderEngine::warm_start() { if (impl_) impl_->engine.warmStart(); }
void FiringOrderEngine::set_throttle(double value) noexcept { if (impl_) impl_->engine.setThrottle(value); }
void FiringOrderEngine::set_brake(double value) noexcept { if (impl_) impl_->engine.setBrake(value); }
void FiringOrderEngine::set_clutch(double value) noexcept { if (impl_) impl_->engine.setClutch(value); }
void FiringOrderEngine::set_automatic(bool on) noexcept { if (impl_) impl_->engine.setAutomatic(on); }
void FiringOrderEngine::set_traction_control(bool on) noexcept { if (impl_) impl_->engine.setTraction(on); }
void FiringOrderEngine::set_neutral() noexcept { if (impl_) impl_->engine.neutral(); }

FiringOrderShiftResult FiringOrderEngine::shift(int direction) noexcept {
    if (!impl_) return FiringOrderShiftResult::AtEnd;
    const auto r = impl_->engine.userShift(direction);
    if (r == fo::Engine::Shift::AtEnd) return FiringOrderShiftResult::AtEnd;
    if (r == fo::Engine::Shift::TooFast) return FiringOrderShiftResult::TooFast;
    return FiringOrderShiftResult::Ok;
}

void FiringOrderEngine::render(float* left, float* right, std::size_t frames) noexcept {
    if (left == nullptr || right == nullptr) return;
    if (!impl_) {
        for (std::size_t i = 0; i < frames; ++i) left[i] = right[i] = 0.0F;
        return;
    }
    for (std::size_t i = 0; i < frames; ++i) {
        double outL = 0.0, outR = 0.0;
        for (int os = 0; os < 2; ++os) {
            double exL = 0.0, exR = 0.0, in = 0.0, mech = 0.0;
            impl_->engine.step(exL, exR, in, mech);
            const double inClean = impl_->dcI.hp(in);
            const double mixL = impl_->dcL.hp(exL) + 0.55 * inClean + 0.55 * mech + 0.25 * impl_->engine.road;
            const double mixR = impl_->dcR.hp(exR) + 0.55 * inClean + 0.55 * mech + 0.25 * impl_->engine.road;
            outL = impl_->aaL.lp(mixL);
            outR = impl_->aaR.lp(mixR);
        }
        left[i] = soft_limit(outL);
        right[i] = soft_limit(outR);
    }
}

FiringOrderTelemetry FiringOrderEngine::telemetry() const noexcept {
    if (!impl_) return {};
    const auto t = impl_->engine.telemetry();
    FiringOrderTelemetry out;
    out.rpm = t.rpm;
    out.throttle = t.throttle;
    out.pedal = t.pedal;
    out.brake = t.brake;
    out.clutch = t.clutch;
    out.manifoldAtm = t.map;
    out.boostBar = t.boost;
    out.speedKmh = t.kmh;
    out.powerKw = t.kw;
    out.torqueNm = t.nm;
    out.wheelSlip = t.slip;
    out.accelG = t.g;
    out.gear = t.gear;
    out.running = t.running;
    out.revLimiter = t.limiter;
    out.shifting = t.shifting;
    out.launchControl = t.launch;
    out.automatic = t.automatic;
    out.tractionControl = t.tcOn;
    return out;
}

DecodedAudioAsset bake_firing_order_clip(std::size_t presetIndex,
                                         float durationSeconds,
                                         double throttle,
                                         bool warmStart) {
    const float clamped = std::clamp(std::isfinite(durationSeconds) ? durationSeconds : 1.0F, 0.05F, 30.0F);
    const std::size_t frames = static_cast<std::size_t>(std::lround(clamped * static_cast<float>(kFiringOrderSampleRate)));
    FiringOrderEngine engine(presetIndex, true);
    if (warmStart) engine.warm_start();
    else engine.start();
    engine.set_throttle(std::isfinite(throttle) ? std::clamp(throttle, 0.0, 1.0) : 0.0);

    std::vector<float> left(frames), right(frames);
    engine.render(left.data(), right.data(), frames);

    DecodedAudioAsset asset;
    asset.metadata.name = std::string(engine.name());
    asset.metadata.sampleRate = kFiringOrderSampleRate;
    asset.metadata.channels = 2U;
    asset.metadata.frameCount = frames;
    asset.metadata.durationSeconds = static_cast<double>(frames) / static_cast<double>(kFiringOrderSampleRate);
    asset.samples.resize(frames * 2U);
    float peak = 0.0F;
    double sumSq = 0.0;
    for (std::size_t i = 0; i < frames; ++i) {
        asset.samples[i * 2U + 0U] = left[i];
        asset.samples[i * 2U + 1U] = right[i];
        peak = std::max(peak, std::max(std::abs(left[i]), std::abs(right[i])));
        sumSq += static_cast<double>(left[i]) * left[i] + static_cast<double>(right[i]) * right[i];
    }
    asset.metadata.peakLinear = peak;
    asset.metadata.rmsLinear = static_cast<float>(std::sqrt(sumSq / static_cast<double>(std::max<std::size_t>(frames * 2U, 1U))));
    return asset;
}

} // namespace dve::audio
