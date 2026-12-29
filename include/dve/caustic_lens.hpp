#pragma once
// A clear plate that throws a picture. One face is flat; the other rises and falls by a millimetre or so, and bends the light
// that goes through it so that more of it lands where the picture is bright and less where it is dark. Any picture works.
// docs/CAUSTIC_GLASS.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "dve/types.hpp"

namespace dve {

struct CausticLensSettings {
    float widthMeters{0.10F};          // of the plate
    bool round{true};                  // a disc, or a square
    float pictureMeters{0.10F};        // width of the picture where the light lands
    float distanceMeters{0.20F};       // from the shaped face to the picture, along the light
    float thicknessMeters{0.005F};     // at the thinnest place
    float indexOfRefraction{1.5F};
    // Where the light comes from, seen from the plate, whose flat face looks along +z: 0,0,1 straight above it.
    Float3 lightFrom{0.0F, 0.0F, 1.0F};
    float lampMeters{0.0F};            // how far away the lamp is; 0: the sun
    // The way up of the ground that the picture falls on, in the same axes. 0,0,1: the ground lies as the plate does.
    Float3 groundUp{0.0F, 0.0F, 1.0F};
    bool roundPicture{true};           // only the disc of the picture, or all of it
    bool negative{false};
    float contrast{1.0F};              // exponent on the picture's light
    float darkest{0.02F};              // light left in black places, as a share of white: 0.01 .. 1
    float rim{0.10F};                  // light along the edge of the picture at least, which keeps the edge clean; 0: none
    float turnDegrees{0.0F};           // of the picture
    std::uint32_t cells{512U};         // across, a power of two: 64 .. 2048
    std::uint32_t rounds{3U};          // how often the thrown picture is looked at and corrected: 0 .. 8
};

// Light by row from the top, 0 .. any, linear
struct CausticPicture { std::uint32_t width{}, height{}; std::vector<float> light; };

struct CausticLens {
    CausticLensSettings settings{};
    std::uint32_t cells{};
    // (cells + 1)^2 corners by row; x to the right, y up the plate, height along +z of the shaped face below the flat one
    // (which is at z = 0): -thickness and lower. `inside`: this cell is glass.
    std::vector<float> depth;           // metres of glass under the flat face at each corner
    std::vector<std::uint8_t> inside;
    float relief{};                     // metres between the deepest and the highest place
    float error{};                      // of the picture that rays through the plate make, against the wanted one: 0 .. 1
    float steepestDegrees{};
};

// `progress` is told how far it is, 0 .. 1; false stops.
[[nodiscard]] bool make_caustic_lens(const CausticPicture& picture, const CausticLensSettings& settings, CausticLens& out,
                                     std::string* error = nullptr, const std::function<bool(float)>& progress = {});
// What rays through the plate throw on the ground: `size` pixels across an area `width` metres wide round the middle of the picture;
// 1 = as bright as without the plate. `blur`: tangent of the lamp's radius (the sun: 0.0047).
[[nodiscard]] CausticPicture throw_caustic_picture(const CausticLens& lens, std::uint32_t size, float width, float blur = 0.0F);
// The wanted picture on the same pixels, with the same total light
[[nodiscard]] CausticPicture wanted_caustic_picture(const CausticPicture& picture, const CausticLensSettings& settings, std::uint32_t size, float width);

// A plate held above a level table in sunlight. The picture lies on the table, its middle at the origin, y up, and reads the right
// way round for whoever looks towards the sun.
struct CausticStand {
    float sunHeightDegrees{42.0F}, sunAzimuthDegrees{215.0F}; // clockwise from north (-z), as in .veg files
    float tiltDegrees{20.0F};                                 // of the plate, towards the sun
    float distanceMeters{0.20F};                              // from the plate to the picture, along the light
};
struct CausticPlace { Float3 middle{}, right{}, up{}, axis{}, toLight{}; }; // of the plate; right and up are the picture's, axis the way its flat face looks
[[nodiscard]] CausticPlace place_caustic_lens(const CausticStand& stand) noexcept;
void stand_caustic_lens(const CausticStand& stand, CausticLensSettings& settings) noexcept; // lightFrom, groundUp and distanceMeters

// Pictures: .png, and .ppm or .pgm in their binary forms. Transparent places are black. JPEG files: dve/asset_cooker.hpp
[[nodiscard]] bool read_caustic_picture(const std::filesystem::path& path, CausticPicture& out, std::string* error = nullptr);
[[nodiscard]] bool decode_caustic_picture(std::span<const std::byte> bytes, CausticPicture& out, std::string* error = nullptr);
[[nodiscard]] CausticPicture caustic_picture_from_rgba8(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> rgba);
// As shades of gray, for looking at: `white` is the light that comes out white
[[nodiscard]] float bright_place(const CausticPicture& picture); // the light that only one pixel in two hundred has more of
[[nodiscard]] std::vector<std::uint8_t> caustic_picture_to_rgba8(const CausticPicture& picture, float white = 1.0F);

// A solved plate in a file, so that games need not solve it again
[[nodiscard]] bool save_caustic_lens(const std::filesystem::path& path, const CausticLens& lens, std::string* error = nullptr);
[[nodiscard]] bool load_caustic_lens(const std::filesystem::path& path, CausticLens& out, std::string* error = nullptr);

// The whole plate as one closed body, y towards its flat face, x to the right of the picture and z towards its foot; metres
struct CausticMesh { std::vector<Float3> positions, normals; std::vector<std::uint32_t> triangles; };
[[nodiscard]] CausticMesh caustic_lens_mesh(const CausticLens& lens);
[[nodiscard]] bool write_caustic_stl(const std::filesystem::path& path, const CausticLens& lens, std::string* error = nullptr); // millimetres, z up

} // namespace dve
