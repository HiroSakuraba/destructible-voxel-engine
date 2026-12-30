#pragma once
// Grows one snow crystal from a hexagonal seed: the phase field of Demange et al. (2017), arXiv:1611.03394, on a grid.
// phi is +1 in ice and -1 in air, u is the spare water vapour. Lengths are in interface widths W0.
#include "dve/cryo/snowflake_physics.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace dve::cryo {

/// The dials. The same dials give the same crystal.
struct SnowflakeDials {
    float temperature_c{-15.0f};   ///< -30..-1: picks plates, needles and columns, or dendrites
    float humidity{0.7f};          ///< 0..1: spare vapour; low grows plain plates, high grows feathery arms
    float growth{0.8f};            ///< 0.05..1: how far it has grown
    float imperfections{0.15f};    ///< 0..1: uneven air; 0 = perfectly six-fold
    float flutter{0.3f};           ///< 0..1: changes that every arm meets alike, for ridges and side branches
    float lean{0.25f};           ///< how much less vapour the lower face meets than the upper: 0 = both alike
    float facets{1.0f};            ///< 0..1.5: how strongly it keeps flat faces and straight arms
    float later_temperature_c{-15.0f};
    float later_humidity{0.7f};
    float change_at{0.0f};         ///< 0 = never; otherwise the weather becomes the "later" one at this share of the growth
    int detail{320};               ///< grid cells across, 64..400
    std::uint32_t seed{1U};
    bool operator==(const SnowflakeDials&) const = default;
};

/// The finished crystal: phi on the half above its middle plane (the other half mirrors it).
struct SnowflakeField {
    int nx{0}, ny{0}, nz{0};       ///< cells; x and y centred on the middle, z counts up from the middle plane
    float dx{0.8f};
    std::vector<float> phi{};
    bool grown_relief{false};      ///< the ribs and ridges came out of the growth and need not be shaped
    std::vector<float> born{};     ///< for each column (nx * ny): when it first froze, in tau0; -1 = never
    float radius{0.0f};            ///< furthest ice from the c axis, W0
    float half_height{0.0f};       ///< furthest ice from the middle plane, W0
    int steps{0};
    float time{0.0f};              ///< in tau0
    [[nodiscard]] float at(int x, int y, int z) const noexcept { return phi[(static_cast<std::size_t>(z) * ny + y) * nx + x]; }
    /// phi at a point given in W0 from the middle of the crystal; -1 outside the grid
    [[nodiscard]] float sample(float x, float y, float z) const noexcept;
};

/// What one step needs. Each layer is a honeycomb lattice: x along the rows, y across them, every other row half a cell
/// along, so that no one of the six arms is favoured.
struct SnowflakeStep {
    int nx{0}, ny{0}, nz{0};
    int x0{0}, x1{0}, y0{0}, y1{0}, z0{0}, z1{0}; ///< the box that is worked on: the crystal and the air it feeds from
    float gamma{1.0f};        ///< squeeze of the c axis
    float kinetic{1.0f};      ///< how readily the flat faces take up vapour, against the edges
    float half_l_sat{0.5f}, dt{0.02f}, diffusivity{1.88f}, far{0.7f}, lean{0.0f};
};

/// Where the steps are worked out. Both kinds do the same sums.
class SnowflakeStepper {
public:
    virtual ~SnowflakeStepper() = default;
    virtual void start(int nx, int ny, int nz, const std::vector<float>& phi, const std::vector<float>& u) = 0;
    virtual void set_surface(const AnisotropyLut& lut) = 0;
    virtual void set_air(const std::vector<float>& air) = 0; ///< supply for each column, nx * ny
    virtual void run(const SnowflakeStep& step, int steps) = 0; ///< steps is even
    virtual void read(std::vector<float>& phi) = 0;
};
[[nodiscard]] std::unique_ptr<SnowflakeStepper> make_cpu_stepper();
/// Lets a program with a graphics card take over; a factory may return nothing, then the processor does it.
void set_snowflake_stepper_factory(std::function<std::unique_ptr<SnowflakeStepper>()> factory);

[[nodiscard]] SnowflakeField grow_snowflake(const SnowflakeDials& dials);

/// Grows one crystal and hands `stage` the crystal as it stands, `stages` times, at even steps of size from the seed to
/// the finished flake (the last call is the finished one). For films of the growth.
[[nodiscard]] SnowflakeField grow_snowflake_in_stages(const SnowflakeDials& dials, int stages, const std::function<void(const SnowflakeField&, int)>& stage);

/// A plate as photographed: `thickness` squeezes it along c (1 = as grown), and `ridges` raises the rib down each arm
/// and the terraces left by each spell of richer air, which this grid is too coarse to grow by itself. Columns keep their shape.
/// `rime` freezes cloud droplets onto the crystal; `second` > 0 sets a second plate that wide above the first, on a stem,
/// turned by `turn_degrees`.
[[nodiscard]] SnowflakeField shaped_snowflake(const SnowflakeField& grown, float thickness, float ridges, std::uint32_t seed, float rime = 0.0f, float second = 0.0f, float turn_degrees = 30.0f);

/// The same, keeping the last few, so that changing only its size or colour does not grow it again.
[[nodiscard]] std::shared_ptr<const SnowflakeField> grown_snowflake(const SnowflakeDials& dials);

} // namespace dve::cryo
