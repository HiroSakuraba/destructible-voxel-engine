#pragma once
#include "dve/cryo/snowflake_grow.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace dve::cryo {
/// Grows snowflakes on the graphics card from here on. False, with the reason, when there is no card to use.
bool use_snowflake_gpu(std::string* why = nullptr);

/// A macro photograph of a crystal as clear ice, seen from `toward_camera` (in the field's own axes, c axis = z).
struct IcePicture {
    int width{900}, height{900};
    int samples{3};                  ///< samples along each side of a pixel
    float view_height{100.0f};       ///< grid cells from the top to the bottom of the picture
    float toward_camera[3]{0.32f, 0.30f, 1.0f};
    float backdrop[3]{0.16f, 0.30f, 0.62f}; ///< linear light; near black gives a dark-field picture
    bool gem{false};                 ///< the gem shot: velvet of the backdrop's colour below, coloured lamps, caustics
    float fire{0.5f};                ///< gem shot: how far the colours are split, 0..1
};
/// Draws into `rgb` (8 bit sRGB, width * height * 3). Throws when the card cannot.
void picture_snowflake(const SnowflakeField& field, const IcePicture& view, std::vector<std::uint8_t>& rgb);
} // namespace dve::cryo
