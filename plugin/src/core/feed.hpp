// Samples on their way into the game's own radio: the player's thread puts them in, the game's sound thread takes them out, and neither ever waits.
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

namespace abvi {

class Feed {
public:
    static constexpr int rate = 48000; // the game mixes at this rate, 256 samples at a time
    static constexpr std::size_t room = 32768, full = 9600; // frames; full: 0.2 s, so a button is heard soon

    // The player's side
    std::size_t waiting() const { return static_cast<std::size_t>(in_.load() - std::max(out_.load(), dropped_.load())); }
    std::size_t space() const
    {
        const auto n = waiting(), held = static_cast<std::size_t>(in_.load() - out_.load()); // held: also what was dropped but is still in there
        return n < full ? std::min(full - n, room - held) : 0;
    }
    void put(const float* stereo, std::size_t frames)
    {
        auto at = in_.load(std::memory_order_relaxed);
        frames = std::min<std::size_t>(frames, room - static_cast<std::size_t>(at - out_.load(std::memory_order_acquire)));
        for (std::size_t i = 0; i < frames; ++i, ++at) {
            ring_[at % room * 2] = stereo[i * 2];
            ring_[at % room * 2 + 1] = stereo[i * 2 + 1];
        }
        in_.store(at, std::memory_order_release);
    }
    void empty() { dropped_.store(in_.load()); }
    void run(bool on) { on_.store(on); }
    // Whether the game is taking our station's sound: its radio is on somewhere, and its sound thread was here a moment ago.
    bool live() const { return now() - taken_.load() < 250; }
    // Whether the game says a speaker plays our station. If it does, and for two seconds nothing is taken, the game's radio isn't what we know.
    void wanted(bool yes)
    {
        if (!yes) wanted_ = 0;
        else if (wanted_ == 0) wanted_ = now();
    }
    bool stuck() const { const auto since = wanted_.load(); return since != 0 && now() - since > 2000 && !live(); }

    // The game's sound thread: adds the next samples to a block. False: nothing to hear.
    bool add(float* left, float* right, std::size_t frames)
    {
        taken_.store(now());
        auto at = out_.load(std::memory_order_relaxed);
        if (const auto dropped = dropped_.load(); at < dropped) { at = dropped; level_ = 0; }
        const auto end = in_.load(std::memory_order_acquire);
        const bool on = on_.load();
        bool heard = false;
        constexpr float step = 1.0f / 480; // 10 ms from nothing to full: no clicks
        for (std::size_t i = 0; i < frames && at < end; ++i, ++at) {
            level_ = std::clamp(level_ + (on ? step : -step), 0.0f, 1.0f);
            if (!on && level_ <= 0) break; // held: what's left waits here
            left[i] += ring_[at % room * 2] * level_;
            right[i] += ring_[at % room * 2 + 1] * level_;
            heard = true;
        }
        out_.store(at, std::memory_order_release);
        return heard;
    }

private:
    static std::int64_t now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    std::vector<float> ring_ = std::vector<float>(room * 2);
    std::atomic<std::uint64_t> in_{0}, out_{0}, dropped_{0}; // counted from the start, never wrapped
    std::atomic<std::int64_t> taken_{-100000}, wanted_{0};
    std::atomic<bool> on_{false};
    float level_ = 0;
};

// Any rate to the game's: a windowed sinc over 32 samples.
class Resampler {
public:
    void set(int from, int to)
    {
        if (from == from_ && to == to_) return;
        from_ = from;
        to_ = to;
        const double cut = std::min(1.0, static_cast<double>(to) / from);
        table_.assign((steps + 1) * taps, 0);
        for (int s = 0; s <= steps; ++s) {
            double sum = 0;
            for (int t = 0; t < taps; ++t) {
                const double x = t - (taps / 2 - 1) - static_cast<double>(s) / steps, y = std::numbers::pi * x;
                const double w = 0.5 + 0.5 * std::cos(y / (taps / 2));
                sum += at(s, t) = static_cast<float>((std::abs(x) < 1e-9 ? cut : std::sin(y * cut) / y) * w);
            }
            for (int t = 0; t < taps; ++t) at(s, t) /= static_cast<float>(sum);
        }
        clear();
    }
    void clear() { held_.assign((taps / 2 - 1) * 2, 0); where_ = 0; }

    void run(const float* stereo, std::size_t frames, std::vector<float>& out)
    {
        out.clear();
        if (from_ == to_) { out.assign(stereo, stereo + frames * 2); return; }
        held_.insert(held_.end(), stereo, stereo + frames * 2);
        const double by = static_cast<double>(from_) / to_;
        std::size_t first = static_cast<std::size_t>(where_);
        for (; (first + taps) * 2 <= held_.size(); where_ += by, first = static_cast<std::size_t>(where_)) {
            const double part = (where_ - static_cast<double>(first)) * steps;
            const int s = static_cast<int>(part);
            const float f = static_cast<float>(part - s);
            float l = 0, r = 0;
            for (int t = 0; t < taps; ++t) {
                const float k = at(s, t) + (at(s + 1, t) - at(s, t)) * f;
                l += held_[(first + t) * 2] * k;
                r += held_[(first + t) * 2 + 1] * k;
            }
            out.push_back(l);
            out.push_back(r);
        }
        const std::size_t done = std::min(first, held_.size() / 2);
        held_.erase(held_.begin(), held_.begin() + static_cast<std::ptrdiff_t>(done * 2));
        where_ -= static_cast<double>(done);
    }

private:
    static constexpr int taps = 32, steps = 256;
    int from_ = 0, to_ = 0;
    double where_ = 0;
    std::vector<float> table_, held_;
    float& at(int step, int tap) { return table_[static_cast<std::size_t>(step * taps + tap)]; }
};

} // namespace abvi
