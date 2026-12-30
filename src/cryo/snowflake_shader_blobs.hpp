#pragma once
#include <cstddef>
#include <span>
namespace dve::cryo::shader_blobs { // written by cmake/DveEmbedSpirv.cmake
std::span<const std::byte> snowflake_flux() noexcept;
std::span<const std::byte> snowflake_update() noexcept;
std::span<const std::byte> snowflake_picture() noexcept;
} // namespace dve::cryo::shader_blobs
