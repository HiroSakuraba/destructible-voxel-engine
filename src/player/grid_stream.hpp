#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <span>
#include <optional>
#include <vector>

#include "dve/render/scene_voxel_grid.hpp"

namespace dve::player {

// A generation includes both the fine cells and the coarse occupancy table.
// Keep the producer's mutable cache separate from the immutable upload.
struct GridImage {
    render::SceneVoxelGrid grid;
    std::vector<std::uint8_t> bytes;
    float gridLayout{}; // positive coarse word offset, negative sparse mode
    std::size_t paletteOffset{};
    std::vector<std::size_t> order;
    std::size_t page{}, within{};

    static constexpr std::size_t pageSize = 4096;

    void prioritize(Float3 focus) {
        // Sparse pages are in Morton child order within each brick, not world rows.
        // Publish only after the entire table, payload and palette are resident.
        if (gridLayout < 0) {
            for (std::size_t start=0; start<bytes.size(); start+=pageSize) order.push_back(start);
            return;
        }
        const auto dims = grid.dimensions();
        const auto origin = grid.origin();
        const float cell = grid.cell_meters();
        std::vector<std::pair<float, std::size_t>> pages;
        for (std::size_t start = 0; start < bytes.size(); start += pageSize) {
            const std::size_t index = std::min(start + pageSize / 2, grid.cells().size() - 1);
            const auto x = index % dims[0];
            const auto y = index / dims[0] % dims[1];
            const auto z = index / (dims[0] * dims[1]);
            const float dx = origin.x + float(x) * cell - focus.x;
            const float dy = origin.y + float(y) * cell - focus.y;
            const float dz = origin.z + float(z) * cell - focus.z;
            const float distance = start < grid.cells().size() ? dx*dx + dy*dy + dz*dz : -1.0F;
            pages.emplace_back(distance, start);
        }
        std::sort(pages.begin(), pages.end());
        for (const auto& entry : pages) order.push_back(entry.second);
    }

    // Each callback receives a contiguous portion of exactly one GPU buffer.
    // A failed write leaves the cursor at that portion for a safe retry.
    template<class Write>
    bool stage(std::size_t budget, Write&& write) {
        while (page < order.size() && budget) {
            const auto offset = order[page] + within;
            const auto end = std::min(order[page] + pageSize, bytes.size());
            const auto boundary = offset < paletteOffset ? std::min(end, paletteOffset) : end;
            const auto count = std::min(budget, boundary - offset);
            if (!write(offset, std::as_bytes(std::span(bytes).subspan(offset, count)))) return false;
            within += count;
            budget -= count;
            if (offset + count == end) { ++page; within = 0; }
        }
        return true;
    }
    bool complete() const { return page == order.size(); }
};

// Finish a started image even when the camera moves every frame. Coalesce the
// backlog to the newest request so old work cannot grow without bound.
struct GridStream {
    render::SceneVoxelGrid requested;
    std::optional<GridImage> active, latest;

    void enqueue(GridImage image) {
        if (active) latest = std::move(image);
        else active = std::move(image);
    }
    void advance() {
        active = std::move(latest);
        latest.reset();
    }
};

} // namespace dve::player
