#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dve::player {

// A family of raster passes must agree on coverage. Change the strategy
// only at frame boundaries and leave ray visibility and shadow masks alone.
class VisibilitySelector {
public:
    enum Mode : unsigned { Direct, Frustum, HiZ, Meshlets };
    static const char* name(Mode mode) {
        constexpr const char* names[]{"direct","frustum","hiz","meshlets"};
        return names[mode];
    }
    Mode select(unsigned width, unsigned height, std::size_t draws, bool indirect, bool clusters) {
        const unsigned modes = indirect ? (clusters ? 4u : 3u) : 2u;
        if (width!=width_ || height!=height_ || modes!=modes_ ||
            draws>count_*2+32 || count_>draws*2+32) {
            *this={};
            width_=width; height_=height; modes_=modes; count_=draws;
        }
        // Very small submissions cannot amortize two more GPU passes.
        if (draws<4) { active_=false; return Direct; }
        active_=true;
        if (probe_>=modes_ && held_>=240) restart();
        return probe_<modes_ ? static_cast<Mode>(probe_) : winner_;
    }
    bool probing() const { return active_ && probe_<modes_; }
    bool sampleIndirect() const { return probing() && probe_>=HiZ && step_==1; }
    // Return true on the frame a complete comparison becomes available.
    bool record(double ms, unsigned tested, unsigned rejected, unsigned gpuTested, unsigned gpuRejected) {
        if (!active_) return false;
        if (!probing()) {
            ++held_;
            // Re-evaluate if a large visibility change persists.
            if (tested && std::abs(double(rejected)/tested-frustum_)>.28) ++shift_;
            else shift_=0;
            if (shift_>=12 && held_>=48) restart();
            return false;
        }
        if (sampleIndirect()) {
            valid_[probe_]=gpuTested!=0;
            rates_[probe_]=gpuTested ? double(gpuRejected)/gpuTested : 0;
        }
        // Discard the switch and counter readback. Keep five timing samples.
        if (step_>=2) samples_[step_-2]=ms;
        if (++step_<7) return false;
        step_=0;
        std::sort(samples_.begin(),samples_.end());
        costs_[probe_]=samples_[2];
        if (probe_==Frustum) frustum_=tested ? double(rejected)/tested : 0;
        if (probe_==Frustum) rates_[probe_]=frustum_;
        if (++probe_<modes_) return false;
        Mode best=Direct;
        for (unsigned i=1;i<modes_;++i) {
            // Rejection is evidence, not a timing substitute. Require a larger
            // win when there was little to cull, and avoid switching on noise.
            const double margin=rates_[i]<.03 ? .10 : .035;
            if (valid_[i] && costs_[i]>0 && costs_[i]<costs_[best]*(1-margin)) best=static_cast<Mode>(i);
        }
        if (winner_<modes_ && valid_[winner_] && costs_[winner_]>0 && costs_[winner_]<=costs_[best]*1.04) best=winner_;
        winner_=best;
        return true;
    }
    Mode winner() const { return winner_; }
    double cost(Mode i) const { return costs_[i]; }
    double rejection(Mode i) const { return rates_[i]; }
private:
    void restart() { probe_=step_=held_=shift_=0; }
    unsigned width_{},height_{},modes_{},probe_{},step_{},held_{},shift_{};
    std::size_t count_{};
    bool active_{};
    std::array<bool,4> valid_{true,true,false,false};
    Mode winner_{Frustum};
    double frustum_{};
    std::array<double,5> samples_{};
    std::array<double,4> costs_{},rates_{};
};
} // namespace dve::player
