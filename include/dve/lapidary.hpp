#pragma once
// Gem cutting as a game: rough opal, four machines, a score, and opalized wood as the prize for patience.
// The rules only: no window and no drawing. The player (dve_player --lapidary) and tests use the same class.
// docs/LAPIDARY.md

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dve/geology/gem_cutting.hpp"

namespace dve::lapidary {

// A gem as it lies on the bench. grow_plant() leaves one in PlantAsset::gem for every stone that can be worked.
struct GemOnBench {
    geo::GemWorkpiece piece;                    // shaped by its work= steps
    geo::OpalSeam seam;                         // where the colour lies
    std::function<float(geo::Vec3)> opal;       // above 0 in opal, below in rock; empty: opal through and through
    bool precious{true};                        // false: common opal, without play of colour
    std::array<float, 3> middle{};              // where the middle of `piece` lies in the grown stone, metres
    float unit{};                               // metres in one half width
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
};

enum class Machine : std::uint8_t { Saw, Grinder, Dome, Polish };
[[nodiscard]] const char* machine_name(Machine) noexcept;

struct Stone { std::string name, about, make; bool wood{}; }; // `make` holds no work yet
// Every rough of the opal presets, opalized wood last
[[nodiscard]] std::vector<Stone> stones(std::string* error = nullptr);

struct Score { float points{}, face{}, weight{}, polish{}, shape{}, left{}, clean{1.0F}, carats{}, dollars{}, colour{}; bool rare{}; bool pro{}; std::string words; }; // parts from 0 to 1; left: share of the rough that is still there; clean: 1 without a crack or speck on the face; rare: a pro cut that is large as well; colour: share of the face with fire (common opal: of opal)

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
    // Runs the machine once. False, and nothing changed, when it cannot be done
    [[nodiscard]] bool work(std::string* error = nullptr);

    [[nodiscard]] Score judge() const;
    // Into the drawer: counts a pro cut if it is one. The bench is empty afterwards
    Score finish();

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
    double seconds_{}, earned_{}; int pro_{}, finished_{}, rare_{}; float best_{};
};

} // namespace dve::lapidary
