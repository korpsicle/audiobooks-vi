// Faster or slower without changing the voice's pitch: stretches of the recording as it is, joined by short crossfades. Each join is made where the
// sound best goes on from the one before (WSOLA, with most of every piece left unblended). Stereo. At normal speed what comes out is what went in.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace abvi {

class Stretch {
public:
    void start(int rate, double source_seconds)
    {
        rate_ = rate;
        fade_ = rate * fade_ms / 1000;
        reach_ = rate * reach_ms / 1000;
        in_.clear();
        mono_.clear();
        first_ = at_ = 0;
        base_ = source_seconds;
        ideal_ = 0;
        ended_ = false;
    }
    void set_speed(int tenths) { speed_ = std::max(1, tenths); }

    void feed(const float* stereo, std::size_t frames)
    {
        in_.insert(in_.end(), stereo, stereo + frames * 2);
        for (std::size_t i = 0; i < frames; ++i) mono_.push_back(stereo[i * 2] + stereo[i * 2 + 1]);
    }
    void end() { ended_ = true; } // nothing more comes: the rest may be played out

    // Adds a piece to `out`, or gives false: feed more, or it's all been played.
    bool take(std::vector<float>& out)
    {
        const std::int64_t have = first_ + static_cast<std::int64_t>(mono_.size());
        const std::int64_t piece = rate_ * piece_ms(speed_) / 1000;
        if (speed_ == 10) { // goes on from what was played, so nothing is ever skipped to catch up
            const std::int64_t n = std::min(have - at_, piece);
            if (n <= 0) return false;
            plain(out, at_, n);
            at_ += n;
            ideal_ = static_cast<double>(at_);
        } else {
            const std::int64_t wanted = static_cast<std::int64_t>(ideal_);
            if (std::max(wanted + reach_ + piece, at_ + fade_) > have) {
                // The last bit of a file: as it is, from the right place
                if (!ended_ || wanted >= have) return false;
                plain(out, wanted, std::min(have - wanted, piece));
                at_ = std::min(have, wanted + piece);
            } else {
                const std::int64_t from = best(wanted);
                blend(out, at_, from);
                plain(out, from + fade_, piece - fade_);
                at_ = from + piece;
            }
            ideal_ += static_cast<double>(piece) * speed_ / 10;
        }
        drop();
        return true;
    }

    // The place in the source that has been given out.
    double seconds() const { return base_ + std::min(ideal_, static_cast<double>(first_) + static_cast<double>(mono_.size())) / rate_; }

private:
    static constexpr int fade_ms = 8, reach_ms = 15;
    // Long pieces have fewer joins, but skip more at each: at most about 45 ms, or short sounds get lost.
    static int piece_ms(int tenths) { return tenths == 10 ? 20 : std::clamp(450 / std::abs(tenths - 10), 25, 60); }
    int rate_ = 0, fade_ = 0, reach_ = 0, speed_ = 10;
    std::vector<float> in_, mono_;
    std::int64_t first_ = 0, at_ = 0; // which source sample in_ starts with, and which would follow the last piece
    double base_ = 0, ideal_ = 0;     // ideal_: where the speed says we are
    bool ended_ = false;

    const float* source(std::int64_t i) const { return in_.data() + (i - first_) * 2; }
    void plain(std::vector<float>& out, std::int64_t from, std::int64_t n) const { out.insert(out.end(), source(from), source(from) + n * 2); }
    void blend(std::vector<float>& out, std::int64_t from, std::int64_t to) const
    {
        const float *a = source(from), *b = source(to);
        for (int i = 0; i < fade_; ++i) {
            const float in = (static_cast<float>(i) + 0.5f) / static_cast<float>(fade_);
            for (int c = 0; c < 2; ++c) out.push_back(a[i * 2 + c] * (1 - in) + b[i * 2 + c] * in);
        }
    }

    // How well the source at `a` goes on where the last piece stopped, looking at every `step`th sample.
    float match(std::int64_t a, int step) const
    {
        const float* x = mono_.data() + (a - first_);
        const float* y = mono_.data() + (at_ - first_);
        float xy = 0, xx = 1e-6f;
        for (int i = 0; i < fade_; i += step) { xy += x[i] * y[i]; xx += x[i] * x[i]; }
        return xy / std::sqrt(xx);
    }
    std::int64_t best(std::int64_t wanted) const
    {
        const std::int64_t low = std::max(first_, wanted - reach_), high = wanted + reach_;
        constexpr int coarse = 4;
        std::int64_t where = wanted;
        float top = match(where, coarse);
        for (std::int64_t a = low; a <= high; a += coarse)
            if (const float m = match(a, coarse); m > top) { top = m; where = a; }
        const std::int64_t near_low = std::max(low, where - coarse), near_high = std::min(high, where + coarse);
        top = match(where, 1);
        for (std::int64_t a = near_low; a <= near_high; ++a)
            if (const float m = match(a, 1); m > top) { top = m; where = a; }
        return where;
    }

    void drop()
    {
        const std::int64_t keep = std::min(at_, static_cast<std::int64_t>(ideal_) - reach_);
        const std::int64_t gone = std::min(keep - first_, static_cast<std::int64_t>(mono_.size()));
        if (gone < rate_) return; // now and then, not every time
        in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(gone * 2));
        mono_.erase(mono_.begin(), mono_.begin() + static_cast<std::ptrdiff_t>(gone));
        first_ += gone;
    }
};

} // namespace abvi
