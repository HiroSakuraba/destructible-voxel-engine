#include "dve/editor_tasks.hpp"
#include "dve/job_system.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <latch>
#include <memory>
#include <thread>
#include <vector>

namespace {
void require(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::abort();
    }
}

void test_jobs() {
    dve::JobSystem pool(3);
    std::weak_ptr<int> payload;
    try {
        pool.parallel_for(32, [&](std::size_t i) {
            if (i == 5) {
                auto value = std::make_shared<int>(42);
                payload = value;
                throw value;
            }
        });
        require(false, "batch failure was swallowed");
    } catch (const std::shared_ptr<int>& value) {
        require(*value == 42, "wrong exception payload");
    }
    require(payload.expired(), "pool retained exception payload after catch");

    // Reuse the same workers across competing submissions and nested calls.
    auto submit = [&] {
        for (int batch = 0; batch < 32; ++batch) {
            std::vector<int> items(128);
            pool.parallel_for(items.size(), [&](std::size_t i) {
                pool.parallel_for(3, [&](std::size_t) { ++items[i]; });
            });
            for (int value : items) require(value == 3, "lost or duplicated work");
        }
    };
    std::jthread other(submit);
    submit();
}

void test_tasks() {
    using namespace dve::editor;
    std::latch started(1);
    std::atomic_bool ran{};
    auto data = std::make_shared<int>(17);
    std::weak_ptr<int> retained = data;
    EditorTaskManager manager(1, 4);
    const auto first = manager.submit("active", [&](EditorTaskContext& ctx) {
        started.count_down();
        while (!ctx.cancelled()) {
            ctx.report(0.5F, "working");
            std::this_thread::yield();
        }
    });
    require(first.has_value(), "active task rejected");
    started.wait();
    const auto second = manager.submit("queued", [data, &ran](EditorTaskContext&) {
        ran = *data == 17;
    });
    data.reset();
    require(second && manager.cancel(*second), "queued cancellation failed");
    for (int i = 0; i < 100; ++i) {
        const auto state = manager.snapshot(*first);
        require(state && state->state == EditorTaskState::Running, "missing active task");
    }
    require(manager.cancel(*first), "active cancellation failed");
    manager.wait_idle();
    require(!ran && retained.expired(), "cancelled task ran or retained its capture");
    for (auto id : {*first, *second}) {
        const auto state = manager.snapshot(id);
        require(state && state->state == EditorTaskState::Cancelled, "cancellation lost");
    }
}

void test_shutdown() {
    std::latch started(1);
    std::atomic_bool finished{};
    {
        dve::editor::EditorTaskManager manager(2);
        const auto id = manager.submit("shutdown", [&](dve::editor::EditorTaskContext& ctx) {
            started.count_down();
            while (!ctx.cancelled()) std::this_thread::yield();
            finished = true;
        });
        require(id.has_value(), "shutdown task rejected");
        started.wait();
    }
    require(finished, "manager did not cancel and join its worker");
}
} // namespace

int main() {
    test_jobs();
    test_tasks();
    test_shutdown();
}
