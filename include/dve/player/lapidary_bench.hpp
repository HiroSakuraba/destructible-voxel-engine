#pragma once
// The gem cutter's workshop in dve_player (--lapidary): machines on a bench, the stone in front of the eye, keys, and
// a stone that grows again in the background after every cut. The rules are dve::lapidary::Game. docs/LAPIDARY.md

#include <array>
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dve/game_world.hpp"
#include "dve/lapidary.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/rigged_model.hpp"
#include "dve/vegetation.hpp"

namespace dve {

struct LapidaryBenchOptions {
    std::filesystem::path machines{"assets/lapidary"}; // .dverig machines and .dmesh parts
    std::filesystem::path save;                        // progress; empty: nothing is kept
    lapidary::Rules rules{};
    std::string stone;                                 // to begin with; empty: the saved one, or the next in the box
    std::uint32_t seed{1U};
    std::string light;                                 // one of LapidaryBench::lights(); empty: the work lamp
    bool glass{};                                      // the clear guard and hose from close by as well: a tenfold cost
};

class LapidaryBench {
public:
    [[nodiscard]] static std::unique_ptr<LapidaryBench> open(const LapidaryBenchOptions& options, std::string* error = nullptr);
    ~LapidaryBench(); // keeps the progress
    LapidaryBench(const LapidaryBench&) = delete;
    LapidaryBench& operator=(const LapidaryBench&) = delete;

    // The stone, drawn like any plant. Its address stays the same for as long as the bench stands
    [[nodiscard]] vegetation::VegetationField& field() noexcept { return field_; }
    [[nodiscard]] vegetation::VegetationViewpoint view() const;
    void add_objects(std::vector<GameRenderObject>& to) const; // machines, bench and stick

    [[nodiscard]] static std::string lights(); // their names, separated by commas

    // Names as in platform events. True: the key belongs to the bench
    bool key(std::string_view name, bool down);
    void update(double seconds);
    [[nodiscard]] bool busy() const noexcept; // a machine runs, or the stone is still growing
    // Keys one after another, separated by commas, each after the last is done: for pictures and tests.
    // return*3 three times; return~0.5 stops there, halfway through the work
    [[nodiscard]] bool play(std::string_view keys, std::string* error = nullptr);

    [[nodiscard]] const std::string& title() const noexcept { return title_; }
    [[nodiscard]] const lapidary::Game& game() const noexcept { return game_; }
    [[nodiscard]] bool save(std::string* error = nullptr) const;

private:
    struct Grown { std::unique_ptr<vegetation::VegetationField> field; std::string error; };
    struct Pose { Float3 place{}; Quaternion turn{}; };
    LapidaryBench(const LapidaryBenchOptions& options);
    void grow(bool draft);
    bool take_grown(bool wait);
    void put(Grown grown);
    void settle(); // machines, stone and stick for this moment
    [[nodiscard]] Pose rest() const;   // where the stone lies or is held
    [[nodiscard]] Pose at_work() const; // where the machine touches it
    [[nodiscard]] geo::Vec3 side() const; // of the stone that is worked on
    [[nodiscard]] Float3 spot() const;  // on the bench: what the eye looks at
    [[nodiscard]] float nearness() const;
    void say(std::string words);
    // The arm of the faceting machine: where its pivot is, how far the quill leans from upright and how far it is turned (metres, radians)
    struct Arm { Float3 pivot{}; float lean{}, turn{}; Pose stone{}; };
    [[nodiscard]] Arm arm() const;
    // A machine with its bones: docs/rigged-models.md. rpm is what its shaft does now
    struct Rig { std::string name; Float3 place{}; std::unique_ptr<RigInstance> model; float turned{}, rpm{}; };
    static void bend_bone(Rig& rig, std::string_view bone, float degrees, Float3 slide = {}); // about its own y axis; metres
    void turn_machines(double seconds); void pose_machines();
    [[nodiscard]] float down() const noexcept; // 0 in the hand, 1 on the lap

    LapidaryBenchOptions options_; lapidary::Game game_; vegetation::VegetationField field_;
    std::vector<std::pair<std::string, std::shared_ptr<const CookedPolygonAsset>>> parts_;
    std::vector<Rig> rigs_; // saw, cabbing machine, faceting machine
    std::future<Grown> growing_; std::string shown_, asked_; bool shownDraft_{}, askedDraft_{};
    Pose stone_{}; Float3 look_{}; bool fresh_{true};
    double running_{-1.0}, length_{1.0}, idle_{}, held_{-1.0}, sinceSave_{}, inspect_{}, setting_{}; float atSaw_{}, closer_{1.0F}, dark_{}; bool torch_{}, crown_{}, back_{}; float away_{}, bright_{1.0F}; std::size_t light_{}; // held to the stone; seen from above; a step back, to see the whole machine
    geo::Vec3 workedSide_{0, 1, 0}; std::string words_, title_;
};

} // namespace dve
