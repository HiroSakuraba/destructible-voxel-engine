#pragma once
// Gem cutting as a game: rough opal and four machines, clear stones and the faceting machine, a torch, a score, and opalized wood as the prize for patience.
// The rules only: no window and no drawing. The player (dve_player --lapidary) and tests use the same class.
// docs/LAPIDARY.md

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dve/geology/gem_cutting.hpp"
#include "dve/lapidary_facets.hpp"

namespace dve::lapidary {

// A gem as it lies on the bench. grow_plant() leaves one in PlantAsset::gem for every stone that can be worked.
struct GemOnBench {
    geo::GemWorkpiece piece;                    // shaped by its work= steps
    geo::OpalSeam seam;                         // where the colour lies
    std::function<float(geo::Vec3)> opal;       // above 0 in opal, below in rock; empty: opal through and through
    bool precious{true};                        // false: common opal, without play of colour
    std::array<float, 3> middle{};              // where the middle of `piece` lies in the grown stone, metres
    float unit{};                               // metres in one half width
    float index{};                              // how much it bends light
    std::function<float(geo::Vec3)> crust;      // above 0 where rock covers the uncut stone, in half widths; empty: bare
    geo::CrystalForm uncut;                     // before any work
    struct Look { float colour{}, opal{}, volume{}, crack{}, speck{}; }; // seen from above: share of the face with play of colour, of opal, of cracks and of dark inclusions; volume in cubic half widths
    [[nodiscard]] Look look(const geo::GemWorkpiece& worked, int n = 48) const;
};

struct Rules {
    double unlockHours{20.0}; // opalized wood opens after this much time at the bench ...
    int unlockProCuts{25};    // ... or this many pro cuts, whichever comes first
    float proScore{85.0F};    // points out of 100 that make a pro cut
    float sizeMeters{0.030F};  // width of a rough stone; from the box they come 0.65 to 1.5 times as wide
    float caratPrice{1500.0F}; // US dollars for a carat of a face without fault; less for anything less, and far less without fire
    float rareCarats{10.0F};  // a pro cut of this weight is a rare one
    float clearMeters{0.032F}, rareClearCarats{100.0F}, proClearScore{92.0F}; // the same for clear stones, which are found larger
    float clearYield{0.30F};  // share of a clear rough that is full marks
    float torchReach{1.1F};   // how far the torch shines into opal, in half widths
    float passMatch{0.80F}, passPolish{0.90F}, passLight{0.80F}, passRatio{0.03F}, passTilt{0.70F}, passAngle{1.5F}; // challenge: what a cut needs at least; ratio: of length to width; tilt and angle in degrees
    std::array<float, 3> trialStars{0.30F, 0.55F, 0.80F}; // opal trial: share of what the best cut would be worth, for one, two and three stars
    float glueTilt{0.25F}, waxTilt{3.0F}; // how crooked a stone may sit after a transfer, degrees
};

// The cut challenge: these plans, one after another or in any order
inline constexpr std::array<int, 9> kChallenge{0, 3, 4, 6, 7, 5, 8, 9, 10};
struct Check { const char* name; bool good; std::string words; }; // one thing a judge looks at
// The opal trial: the same roughs for everybody. The aim is the heaviest and best opal that hides in them
struct TrialStone { const char* title; const char* preset; std::uint32_t seed; float size; };
inline constexpr std::array<TrialStone, 6> kTrials{{{"the grey nobby", "opal-rough-black", 41U, 0.034F}, {"the seam", "opal-seam-sandstone", 17U, 0.044F}, {"the clear one", "opal-rough-crystal", 23U, 0.036F},
    {"the boulder", "opal-boulder-seam", 8U, 0.050F}, {"the nut", "opal-yowah-nut", 5U, 0.046F}, {"the big lump", "opal-rough-honeycomb", 77U, 0.056F}}};
struct BestOpal { float dollars{}, carats{}, points{}; std::string steps; };

enum class Machine : std::uint8_t { Saw, Grinder, Dome, Polish, Facet };
[[nodiscard]] const char* machine_name(Machine) noexcept;

struct Stone { std::string name, about, make; bool wood{}; bool clear{}; }; // `make` holds no work yet
// Every rough of the opal presets, then clear stones for the faceting machine, opalized wood last
[[nodiscard]] std::vector<Stone> stones(std::string* error = nullptr);

struct Score { float points{}, face{}, weight{}, polish{}, shape{}, left{}, clean{1.0F}, carats{}, dollars{}, colour{}, light{}, match{}; bool rare{}; bool pro{}; std::string words; int stars{}; float share{}; }; // parts from 0 to 1; left: share of the rough that is still there; clean: 1 without a crack or speck on the face; rare: a pro cut that is large as well; colour: share of the face with fire (common opal: of opal); stars and share: of a challenge or trial, once finished; clear stones: light: against what the design can do, match: how well the facets meet

// A finished stone in the display case
struct Kept { std::string name, cut, day, make; float points{}, carats{}, dollars{}; double hours{}; bool pro{}, rare{}; int stars{}; }; // day: as the caller gave it; hours: at the bench by then; stars: of its challenge or trial; make: for grow_plant()

[[nodiscard]] Score judge_opal(const GemOnBench& gem, const geo::GemWorkpiece& piece, float whole, const Rules& rules, int n = 48); // whole: volume of the uncut stone
// Tries some thousand cuts and keeps the one that is worth most. The same for the same stone; takes a second or two on all cores
[[nodiscard]] BestOpal best_opal(const GemOnBench& gem, const Rules& rules);

// A digital scale. The reading climbs, swings and settles like that of a real one; docs/LAPIDARY.md
class Scale {
public:
    enum class Unit : std::uint8_t { Carats, Grams, Grains, Ounces }; // troy ounces
    static constexpr double kMost = 400.0, kStep = 0.002; // grams: more than kMost is too much for it; it counts in steps of a hundredth of a carat
    void load(double grams) noexcept { load_ = grams > 0.0 ? grams : 0.0; } // what lies on the pan
    void tick(double seconds) noexcept;
    void zero() noexcept { zero_ = load_; at_ = zero_; speed_ = 0.0; since_ = 1.0; } // what lies there now counts as nothing
    void clear() noexcept { zero_ = 0.0; }
    void next_unit(int by = 1) noexcept { unit_ = static_cast<Unit>((static_cast<int>(unit_) + (by > 0 ? 1 : 3)) % 4); }
    [[nodiscard]] Unit unit() const noexcept { return unit_; }
    [[nodiscard]] const char* unit_name() const noexcept;
    [[nodiscard]] bool settled() const noexcept { return at_ == load_; }
    [[nodiscard]] bool too_much() const noexcept { return load_ > kMost; }
    [[nodiscard]] bool zeroed() const noexcept { return zero_ != 0.0; }
    [[nodiscard]] double grams() const noexcept; // as shown
    [[nodiscard]] std::string text() const;      // as on the display, without the unit

private:
    double load_{}, zero_{}, at_{}, speed_{}, since_{}, shown_{}; Unit unit_{Unit::Carats};
};

class Game {
public:
    explicit Game(Rules rules = {}, std::vector<Stone> from = {}, std::uint32_t seed = 1U);

    // Takes a stone out of the box: by name, or the next one that is open
    [[nodiscard]] bool take(std::string_view name, std::string* error = nullptr);
    void take_next();
    // What the grown stone knows about itself; needed before a machine can work on it
    void lay_down(std::shared_ptr<const GemOnBench> gem);
    [[nodiscard]] bool ready() const noexcept { return gem_ != nullptr; }
    [[nodiscard]] const Stone* stone() const noexcept { return at_ < stones_.size() ? &stones_[at_] : nullptr; }
    // Text for grow_plant(): the stone as it is now
    [[nodiscard]] std::string make() const;
    [[nodiscard]] const std::string& steps() const noexcept { return steps_; }

    void choose(Machine m) noexcept { machine_ = m; }
    [[nodiscard]] Machine machine() const noexcept { return machine_; }
    // Saw and grinder: where the machine meets the stone, degrees; tilt 90 is from above
    void aim(float turn, float tilt) noexcept;
    // Saw and grinder: how much comes off; dome: how long the oval is
    void more(float by) noexcept;
    void next_outline() noexcept { outline_ = (outline_ + 1) % 3; }
    [[nodiscard]] float size() const noexcept; // width of this rough, metres
    void next_grit() noexcept { grit_ = (grit_ + 1) % 8; }
    [[nodiscard]] int grit() const noexcept { return grit_; } // 0 the coarsest wheel, 7 the finest
    [[nodiscard]] geo::Vec3 way() const noexcept; // the side the machine works on
    [[nodiscard]] float blade_at() const;         // where the saw will cut, along way()
    // The torch, held against the side of way(): what it shows, as the picture does. Lit: light got in
    struct Glimpse { bool lit{}, crack{}, dark{}; float colour{-1.0F}, deep{}; std::string words; }; // colour: millimetres down to the first play of colour, below 0: none seen; deep: how far the light went
    [[nodiscard]] Glimpse shine() const;
    [[nodiscard]] geo::Vec3 touch() const; // where the torch touches, in half widths from the middle

    // The faceting machine. The pavilion is cut first, then the stone goes onto another stick for the crown
    [[nodiscard]] bool clear() const noexcept { return stone() != nullptr && stone()->clear; }
    [[nodiscard]] const Sheet& sheet() const noexcept { return sheet_; }
    void next_sheet(); // ends a challenge
    void use_sheet(int which);
    [[nodiscard]] int sheet_at() const noexcept { return which_; }
    [[nodiscard]] const Round& round() const noexcept { return sheet_.rounds[static_cast<std::size_t>(round_)]; }
    [[nodiscard]] int round_at() const noexcept { return round_; }
    void next_round(int by) noexcept { round_ = std::clamp(round_ + by, 0, static_cast<int>(sheet_.rounds.size()) - 1); arm_ = 0.0F; }
    void next_lap(int by) noexcept { lap_ = std::clamp(lap_ + by, 0, static_cast<int>(kLaps.size()) - 1); }
    [[nodiscard]] int lap() const noexcept { return lap_; }
    void cheat(float teeth) noexcept { cheat_ = std::clamp(cheat_ + teeth, -6.0F, 6.0F); }      // the cheater knob: turns the stone between two teeth
    void bend(float degrees) noexcept { arm_ = std::clamp(arm_ + degrees, -10.0F, 10.0F); }     // away from the angle on the sheet
    [[nodiscard]] float arm(int facet = 0) const noexcept { return arm(*round().at(facet).cut); }
    [[nodiscard]] float arm(const Cut& c) const noexcept { return std::clamp(std::abs(c.angle) + arm_, 0.0F, 90.0F); }
    [[nodiscard]] float tooth(int facet = 0) const noexcept; // of the index wheel, 0 to 96
    [[nodiscard]] geo::Vec3 facet_at(int k) const { const auto at = round().at(k); return piece_.tier_way(arm(*at.cut), at.cut->start + cheat_, kTeeth, at.cut->count, at.k, at.cut->angle < 0.0F, at.cut->fan); }
    [[nodiscard]] float to_go() const; // until the facets of this round meet the design, half widths
    [[nodiscard]] const geo::GemWorkpiece& piece() const noexcept { return piece_; }
    [[nodiscard]] bool crown_out() const noexcept { return piece_.dops() > 0; }
    // Onto the second stick. Glue is slow and true; wax is quick, but the stone may shift in it. A crooked stone cannot be set right, a turned one can: cheat()
    [[nodiscard]] bool transfer(bool wax, std::string* error = nullptr);
    void soak() noexcept { loose_ = true; } // off the stick, to look at it

    // Runs the machine once. False, and nothing changed, when it cannot be done
    [[nodiscard]] bool work(std::string* error = nullptr);

    [[nodiscard]] Score judge() const;
    [[nodiscard]] double grams() const; // of the stone as it lies there, without its stick; agrees with the carats of judge()
    // Into the display case: counts a pro cut if it is one, and passes or fails a challenge. The bench is empty afterwards. `day`: any one word
    Score finish(std::string_view day = {});
    [[nodiscard]] const std::vector<Kept>& shelf() const noexcept { return shelf_; } // oldest first

    // The cut challenge: the next cut that has no star yet, then on through the others, then none. Clear stones only
    void next_challenge();
    [[nodiscard]] int challenge() const noexcept { return challenge_; } // place in kChallenge; -1 none
    [[nodiscard]] const std::array<int, kChallenge.size()>& challenge_stars() const noexcept { return challengeStars_; }
    [[nodiscard]] std::vector<Check> check_cut() const; // the stone on the bench against the plan
    // The opal trial: takes the stone of the next one out of its own box; after the last, the usual box again
    bool next_trial(std::string* error = nullptr);
    [[nodiscard]] int trial() const noexcept { return trial_; } // place in kTrials; -1 none
    [[nodiscard]] const std::array<float, kTrials.size()>& trial_shares() const noexcept { return trialShares_; } // the best try so far, against best_opal()
    void know(BestOpal best) { best_opal_ = std::move(best); } // worked out elsewhere; finish() does it itself otherwise
    [[nodiscard]] std::shared_ptr<const GemOnBench> gem() const noexcept { return gem_; }

    void tick(double seconds) noexcept; // time at the bench; only runs while a stone lies there
    [[nodiscard]] double hours() const noexcept { return seconds_ / 3600.0; }
    [[nodiscard]] int pro_cuts() const noexcept { return pro_; }
    [[nodiscard]] int finished() const noexcept { return finished_; }
    [[nodiscard]] int rare_cuts() const noexcept { return rare_; }
    [[nodiscard]] double earned() const noexcept { return earned_; } // what the finished stones are worth, US dollars
    [[nodiscard]] float best() const noexcept { return best_; }
    [[nodiscard]] bool wood_open() const noexcept { return hours() >= rules_.unlockHours || pro_ >= rules_.unlockProCuts; }
    [[nodiscard]] const Rules& rules() const noexcept { return rules_; }
    [[nodiscard]] std::string status() const; // one line for the title of the window

    // Progress and the stone on the bench as text. A damaged text changes nothing
    [[nodiscard]] std::string save() const;
    [[nodiscard]] bool load(std::string_view text, std::string* error = nullptr);

private:
    Rules rules_; std::vector<Stone> stones_; std::size_t at_{static_cast<std::size_t>(-1)}; std::uint32_t seed_{1U}, taken_{};
    std::shared_ptr<const GemOnBench> gem_; geo::GemWorkpiece piece_{geo::CrystalForm{}}; float whole_{};
    std::string steps_; Machine machine_{Machine::Saw}; float turn_{0.0F}, tilt_{90.0F}, saw_{0.30F}, grind_{0.05F}, ratio_{1.3F}; int outline_{0}, grit_{0};
    Sheet sheet_{make_sheet(0, 1.544F)}; int which_{}, round_{}, lap_{}; float cheat_{}, arm_{}; bool loose_{}, waxed_{};
    geo::GemWorkpiece before_{geo::CrystalForm{}}; std::string lately_; // the last round and the stone before it: touches with the same lap become one step
    [[nodiscard]] Score judge_clear() const; [[nodiscard]] bool facet(std::string* error); [[nodiscard]] const ClearStone* kind() const noexcept;
    [[nodiscard]] std::string own_make() const; // the rough, without size and work
    int challenge_{-1}, trial_{-1}; std::array<int, kChallenge.size()> challengeStars_{}; std::array<float, kTrials.size()> trialShares_{}; std::optional<BestOpal> best_opal_; std::vector<Kept> shelf_; std::size_t latelyFrom_{}; int latelyPasses_{};
    double seconds_{}, earned_{}; int pro_{}, finished_{}, rare_{}; float best_{};
};

} // namespace dve::lapidary
