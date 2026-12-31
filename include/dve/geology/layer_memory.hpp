#pragma once
// Layers that grow one on another are copies: each takes over what the last one had, moves it and changes it a little.
// `follow` says how much is handed on: 0 = every layer is new, near 1 = they hardly differ. The spread over many layers
// stays the same whatever `follow` is, so a dial that sets how uneven the layers are keeps its meaning.
#include <algorithm>
#include <cmath>

namespace dve::geology {
// For layers made in order. `fresh` is what a layer would have on its own, from `low` to `high`.
class LayerMemory {
public:
    LayerMemory(float follow, float low, float high) noexcept
        : follow_(std::clamp(std::isfinite(follow) ? follow : 0.0f, 0.0f, 0.98f)), rest_(std::sqrt(1.0f - follow_ * follow_)), middle_(0.5f * (low + high)), low_(low), high_(high) {}
    [[nodiscard]] float next(float fresh) noexcept {
        if (follow_ <= 0.0f) return fresh;
        last_ = started_ ? follow_ * last_ + rest_ * (fresh - middle_) : fresh - middle_;
        started_ = true;
        return std::clamp(middle_ + last_, low_, high_);
    }
private:
    float follow_, rest_, middle_, low_, high_, last_{};
    bool started_{};
};

// For layers looked up by number in any order: `own(i)` gives what layer i would have alone, 0 .. 1.
template <class Own>
[[nodiscard]] float layer_memory_at(int i, float follow, Own&& own) noexcept {
    follow = std::clamp(std::isfinite(follow) ? follow : 0.0f, 0.0f, 0.9f);
    if (follow <= 0.0f) return own(i);
    constexpr int kBack = 8;
    float sum = 0.0f, power = 0.0f, w = 1.0f;
    for (int k = 0; k < kBack; ++k, w *= follow) sum += w * (own(i - k) - 0.5f), power += w * w;
    return std::clamp(0.5f + sum / std::sqrt(power), 0.0f, 1.0f);
}
} // namespace dve::geology
