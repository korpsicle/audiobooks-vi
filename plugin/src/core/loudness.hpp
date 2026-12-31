// Brings a book to the loudness of the radio's music. Audiobooks are made much quieter: the user's measure -20 to -23 LUFS, music is about -10.
// One slow gain for the voice, so quiet and loud passages keep their difference, and a limiter that looks 5 ms ahead for the peaks.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace abvi {

class Loudness {
public:
    static constexpr float target = -8.0f, most = 22.0f, least = -6.0f; // dB: where to, and how far it may go for it
    static constexpr float ceiling = 0.9f;

    void boost(float db) { boost_ = std::clamp(db, -12.0f, 12.0f); }
    void new_book() { power_ = 0.01; weight_ = 0.5; } // a guess of -20.7, soon outweighed by what's heard
    void clear() { late_.fill(0); need_.fill(1); env_.fill(1); sum_ = ahead; held_ = 1; at_ = 0; } // after a jump: nothing of the old place

    // Interleaved stereo at 48 kHz, in place. What comes out is 5 ms later than what went in.
    void run(float* s, std::size_t frames)
    {
        for (std::size_t i = 0; i < frames; ++i, s += 2) {
            listen(s[0], s[1]);
            gain_ += (wanted_ - gain_) * 0.00005f; // 0.4 s
            const float l = s[0] * gain_, r = s[1] * gain_, peak = std::max(std::fabs(l), std::fabs(r));
            need_[at_] = peak > ceiling ? ceiling / peak : 1.0f;
            const float low = *std::min_element(need_.begin(), need_.end());
            held_ = std::min(low, held_ + (1 - held_) * 0.0003f); // down at once, back up in 70 ms
            sum_ += static_cast<double>(held_) - env_[at_];
            env_[at_] = held_;
            late_[at_ * 2] = l;
            late_[at_ * 2 + 1] = r;
            at_ = (at_ + 1) % ahead; // now the oldest
            const float turn = static_cast<float>(sum_ / ahead);
            s[0] = std::clamp(late_[at_ * 2] * turn, -1.0f, 1.0f);
            s[1] = std::clamp(late_[at_ * 2 + 1] * turn, -1.0f, 1.0f);
        }
    }
    float gain_db() const { return 20 * std::log10(gain_); }

private:
    static constexpr std::size_t ahead = 240, piece = 4800;
    double power_ = 0.01, weight_ = 0.5, piece_power_ = 0;
    std::size_t pieces_ = 0, at_ = 0;
    float boost_ = 0, gain_ = 2.0f, wanted_ = 2.0f, held_ = 1;
    double sum_ = ahead;
    std::array<float, ahead * 2> late_{};
    std::array<float, ahead> need_ = ones(), env_ = ones();
    static std::array<float, ahead> ones() { std::array<float, ahead> a; a.fill(1); return a; }

    // Tenths of a second, silence and pauses left out; the last half minute of voice counts.
    void listen(float l, float r)
    {
        piece_power_ += static_cast<double>(l) * l + static_cast<double>(r) * r;
        if (++pieces_ < piece) return;
        const double p = piece_power_ / piece;
        piece_power_ = 0;
        pieces_ = 0;
        if (p > 0.00002 && p > power_ * 0.01) {
            weight_ = std::min(weight_ + 0.1, 30.0);
            power_ += (p - power_) * 0.1 / weight_;
        }
        const float is = static_cast<float>(10 * std::log10(power_)) - 0.7f;
        wanted_ = std::pow(10.0f, (std::clamp(target - is, least, most) + boost_) / 20);
    }
};

} // namespace abvi
