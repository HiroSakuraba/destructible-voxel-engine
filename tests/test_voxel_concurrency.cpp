#include "dve/derived_jobs.hpp"
#include "dve/job_system.hpp"
#include "dve/surface.hpp"
#include "dve/voxel_object.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <latch>
#include <thread>
#include <vector>

namespace {

int failures = 0;

#define CHECK(...)                                                                 \
    do {                                                                           \
        if (!(__VA_ARGS__)) {                                                      \
            std::cerr << "FAIL " << __FILE__ << ':' << __LINE__ << "  " #__VA_ARGS__ "\n"; \
            ++failures;                                                            \
        }                                                                          \
    } while (false)

void fill_object(dve::VoxelObject& object, int extent) {
    for (int z = 0; z < extent; ++z) {
        for (int y = 0; y < extent; ++y) {
            for (int x = 0; x < extent; ++x) {
                object.fill_brick({x, y, z}, static_cast<dve::MaterialId>(1 + (x + y + z) % 3));
                if (((x + y + z) & 1) == 0) {
                    object.set_voxel(dve::global_from_local({x, y, z}, {1, 2, 3}), dve::kAirMaterial);
                }
            }
        }
    }
}

void test_concurrent_derived_queries() {
    // Expected values come from a separate reference object so the object
    // under test stays cold: every thread races the first derived-cache
    // refresh after the edits, not just reads of a pre-warmed cache.
    dve::VoxelObject reference(41);
    fill_object(reference, 4);
    const auto expectedExtent = reference.brick_extent_bounds();
    const auto expectedOccupied = reference.occupied_bounds();
    const auto expectedCount = reference.occupied_voxel_count();

    for (int round = 0; round < 16; ++round) {
    dve::VoxelObject object(41);
    fill_object(object, 4);
    std::atomic<int> mismatches{0};
    std::latch start(4);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&] {
            start.arrive_and_wait();
            for (int i = 0; i < 400; ++i) {
                const auto extent = object.brick_extent_bounds();
                const auto occupied = object.occupied_bounds();
                const auto count = object.occupied_voxel_count();
                if (extent.minimum.x != expectedExtent.minimum.x ||
                    extent.maximum.z != expectedExtent.maximum.z ||
                    occupied.minimum.y != expectedOccupied.minimum.y ||
                    occupied.maximum.x != expectedOccupied.maximum.x ||
                    count != expectedCount) {
                    mismatches.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }
    for (auto& thread : threads) thread.join();
    CHECK(mismatches.load() == 0);
    }
}

void test_parallel_meshing_matches_serial() {
    dve::VoxelObject object(42);
    fill_object(object, 6);
    const auto keys = object.bricks().sorted_keys();
    dve::JobSystem jobs(4);
    const auto parallel = dve::extract_surfaces_parallel(object, keys, jobs);
    CHECK(parallel.size() == keys.size());
    for (const auto& result : parallel) {
        CHECK(result.quads == dve::extract_brick_surface_reference(object, result.key));
    }
}

void test_concurrent_independent_object_meshing() {
    constexpr int kObjects = 4;
    std::vector<dve::VoxelObject> objects;
    objects.reserve(kObjects);
    for (int i = 0; i < kObjects; ++i) {
        objects.emplace_back(100 + i);
        fill_object(objects.back(), 3);
    }

    std::atomic<int> mismatches{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < kObjects; ++i) {
        threads.emplace_back([&, i] {
            dve::JobSystem jobs(2);
            const auto keys = objects[static_cast<std::size_t>(i)].bricks().sorted_keys();
            for (int pass = 0; pass < 8; ++pass) {
                const auto meshed = dve::extract_surfaces_parallel(objects[static_cast<std::size_t>(i)], keys, jobs);
                if (meshed.size() != keys.size()) {
                    mismatches.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                for (const auto& result : meshed) {
                    if (result.quads != dve::extract_brick_surface_reference(
                            objects[static_cast<std::size_t>(i)], result.key)) {
                        mismatches.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            }
        });
    }
    for (auto& thread : threads) thread.join();
    CHECK(mismatches.load() == 0);
}

void test_edit_then_concurrent_mesh() {
    dve::VoxelObject object(77);
    fill_object(object, 4);
    dve::JobSystem jobs(3);
    for (int edit = 0; edit < 12; ++edit) {
        object.set_voxel({edit, 1, 1}, edit % 2 == 0 ? dve::kAirMaterial : static_cast<dve::MaterialId>(4));
        const auto keys = object.bricks().sorted_keys();
        const auto first = dve::extract_surfaces_parallel(object, keys, jobs);
        const auto second = dve::extract_face_masks_parallel(object, keys, jobs);
        CHECK(first.size() == keys.size());
        CHECK(second.size() == keys.size());
        for (std::size_t i = 0; i < first.size(); ++i) {
            CHECK(first[i].quads == dve::extract_brick_surface_reference(object, first[i].key));
        }
    }
}

} // namespace

int main() {
    test_concurrent_derived_queries();
    test_parallel_meshing_matches_serial();
    test_concurrent_independent_object_meshing();
    test_edit_then_concurrent_mesh();
    if (failures != 0) {
        std::cerr << failures << " voxel concurrency checks failed\n";
        return 1;
    }
    return 0;
}
