// Where every moment of an MP3 file is, by walking its frames. Decoders guess this for a variable bit rate and can be minutes off in a long book.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace abvi {

struct Mp3Frame {
    int version = 0; // 1, 2, or 25 for 2.5
    int rate = 0, channels = 0, samples = 0, bytes = 0, bitrate = 0;
};

// A layer 3 header, or false. Free format (no bit rate given) isn't supported.
inline bool mp3_header(const std::uint8_t* p, Mp3Frame& f)
{
    static constexpr int kbps1[] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    static constexpr int kbps2[] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
    static constexpr int rates[] = {44100, 48000, 32000};
    if (p[0] != 0xFF || (p[1] & 0xE0) != 0xE0 || ((p[1] >> 1) & 3) != 1) return false;
    const int version = (p[1] >> 3) & 3, bits = p[2] >> 4, rate = (p[2] >> 2) & 3;
    if (version == 1 || bits == 0 || bits == 15 || rate == 3) return false;
    f.version = version == 3 ? 1 : version == 2 ? 2 : 25;
    f.rate = rates[rate] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
    f.channels = (p[3] >> 6) == 3 ? 1 : 2;
    f.samples = version == 3 ? 1152 : 576;
    f.bitrate = (version == 3 ? kbps1 : kbps2)[bits] * 1000;
    f.bytes = f.samples / 8 * f.bitrate / f.rate + ((p[2] >> 1) & 1);
    return true;
}

class Mp3Index {
public:
    static constexpr std::uint64_t every = 32; // a remembered place each so many frames; the rest is walked from there

    // `read(offset, buffer, size)` gives how many bytes it could read.
    template <class Read> bool build(Read&& read, std::uint64_t size)
    {
        marks_.clear();
        frames_ = 0;
        std::vector<std::uint8_t> buf(std::size_t{1} << 20);
        std::uint64_t at = 0, buf_at = 0;
        std::size_t have = 0;
        const auto need = [&](std::uint64_t where, std::size_t n) -> const std::uint8_t* {
            if (where < buf_at || where + n > buf_at + have) {
                buf_at = where;
                have = read(where, buf.data(), buf.size());
                if (have < n) return nullptr;
            }
            return buf.data() + (where - buf_at);
        };
        // ID3v2 tags at the front can hold pictures that look like frames
        while (const auto* p = need(at, 10)) {
            if (std::memcmp(p, "ID3", 3) != 0) break;
            at += 10 + ((p[6] & 0x7Fu) << 21 | (p[7] & 0x7Fu) << 14 | (p[8] & 0x7Fu) << 7 | (p[9] & 0x7Fu)) + ((p[5] & 0x10) ? 10 : 0);
        }
        bool in_step = false;
        while (at + 4 <= size) {
            const auto* p = need(at, 4);
            if (!p) break;
            Mp3Frame f;
            bool good = mp3_header(p, f) && (frames_ == 0 || (f.rate == first_.rate && f.samples == first_.samples));
            if (good && !in_step && at + f.bytes + 4 <= size) { // finding the way in: the next one has to be there too
                Mp3Frame next;
                const auto* q = need(at + f.bytes, 4);
                good = q && mp3_header(q, next) && next.rate == f.rate && next.samples == f.samples;
            }
            if (!good) { in_step = false; ++at; continue; }
            in_step = true;
            if (frames_ == 0) {
                first_ = f;
                // The first may hold no sound but a table ("Xing", "Info", "VBRI"): decoders skip it, so it has no time.
                if (const auto* q = need(at, 64)) {
                    const int side = f.version == 1 ? (f.channels == 1 ? 17 : 32) : (f.channels == 1 ? 9 : 17);
                    if (!first_seen_ && (std::memcmp(q + 4 + side, "Xing", 4) == 0 || std::memcmp(q + 4 + side, "Info", 4) == 0 || std::memcmp(q + 36, "VBRI", 4) == 0)) {
                        first_seen_ = true;
                        at += f.bytes;
                        continue;
                    }
                }
            }
            if (frames_ % every == 0) marks_.push_back(at);
            ++frames_;
            at += f.bytes;
        }
        return frames_ > 0;
    }

    const Mp3Frame& first() const { return first_; }
    std::uint64_t frames() const { return frames_; }
    double seconds() const { return first_.rate ? static_cast<double>(frames_) * first_.samples / first_.rate : 0; }
    std::uint64_t mark(std::uint64_t frame) const { return marks_[static_cast<std::size_t>(frame / every)]; } // offset of frame - frame % every

private:
    std::vector<std::uint64_t> marks_;
    std::uint64_t frames_ = 0;
    Mp3Frame first_{};
    bool first_seen_ = false;
};

} // namespace abvi
