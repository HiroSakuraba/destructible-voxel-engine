#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace dve::player {

// Compare shared visibility against selective continuation at equal path
// budgets. Shared/selective/shared blocks limit drift as the camera moves. Both use the
// same reservoir records, so changing the budget never discards history.
class GiSelector {
public:
    bool select(std::uint64_t frame, unsigned flags, unsigned w, unsigned h) {
        if (frame!=previous_+1 || w!=width_ || h!=height_ || flags!=flags_ || tick_>=240) {
            if (w!=width_ || h!=height_ || flags!=flags_ || frame!=previous_+1) efficient_=false;
            width_=w; height_=h; flags_=flags; tick_=0;
        }
        previous_=frame;
        return probing() ? tick_>=10 && tick_<26 : efficient_;
    }
    bool probing() const { return tick_<34; }
    bool record(double cost) {
        // Allow two frames for initial history and GPU warmup.
        if (tick_>=2 && probing()) {
            unsigned n=tick_-2;
            if (n>=8 && n<24) reduced_[n-8]=cost;
            else shared_[n<8 ? n : n-16]=cost;
        }
        if (++tick_!=34) return false;
        std::sort(shared_.begin(),shared_.end());
        std::sort(reduced_.begin(),reduced_.end());
        efficient_=reduced()>0 && reduced()<shared()*(efficient_ ? .99 : .975);
        return true;
    }
    double shared() const { return .5*(shared_[7]+shared_[8]); }
    double reduced() const { return .5*(reduced_[7]+reduced_[8]); }
    bool efficient() const { return efficient_; }
private:
    std::uint64_t previous_{};
    unsigned tick_{},width_{},height_{},flags_{};
    bool efficient_{};
    std::array<double,16> shared_{},reduced_{};
};
} // namespace dve::player
