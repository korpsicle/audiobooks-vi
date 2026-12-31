// The book in the game's own radio. A station that's on somewhere has one of the game's eight radio slots, and each slot mixes in a stereo submix
// ("Radio_S_0" to "_7") that the car's speakers and the player's headphones play. The game's sound thread asks of every submix, for every block,
// whether it's silent. For our station's, our samples are added there and the answer is no. The rest is the game's: docs/research/radio.md.
#pragma once

#include "core/feed.hpp"
#include "core/station_table.hpp"
#include "game/station.hpp"

#include <vise.hpp>
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>

namespace abvi {

// Static, and the feed is never freed: the game's sound thread may still be in here when the plugin is swapped.
class RadioSound {
public:
    // The feed for the player, or null: then the game's radio isn't what we know, and Windows' output it is.
    static Feed* hook(const vise::Host& api)
    {
        static constexpr std::uint8_t silent[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x83, 0xB9, 0xDC, 0x07, 0, 0, 0};
        vise_target_image_info_v1 image{};
        if (!api.has_hooks() || api.target_image(&image) != VISE_OK || std::string_view(image.build.data, image.build.len) != "1.0.2.1" || image.image_size < 0xAB5CE00) return nullptr;
        vise_handle_t h{};
        const auto st = api.register_hook<SilentFn>(0x4E597A0, &on_silent, &silent_was_, &h, silent);
        char text[120];
        std::snprintf(text, sizeof text, "audiobooks-vi: the game's radio sound: %d (0 is good)", static_cast<int>(st));
        api.log(st == VISE_OK ? VISE_LOG_INFO : VISE_LOG_WARN, text);
        if (st != VISE_OK) return nullptr;
        base_ = image.base_address;
        return feed_ = new Feed;
    }

    // Every tick, on the script thread: where our station plays now.
    static void tick(const vise::Host& api)
    {
        if (!feed_ || broken_) return;
        Now now;
        if (!guarded(now)) {
            broken_ = true;
            submix_ = 0;
            feed_->wanted(true); // so Windows takes over, if it never worked
            api.log(VISE_LOG_WARN, "audiobooks-vi: the game's radio couldn't be read; the book isn't played through it any more");
            return;
        }
        submix_ = now.on.playing ? now.submix : 0;
        feed_->wanted(now.on.playing != 0);
        if (now.on == was_.on && (now.submix != 0) == (was_.submix != 0)) return;
        was_ = now;
        char text[160];
        std::snprintf(text, sizeof text, "audiobooks-vi: the game's radio: slot %d, %u speaker(s), %u playing, state %u%s", now.on.slot, now.on.speakers, now.on.playing, now.on.state,
                      now.on.slot >= 0 && !now.submix ? ", but its submix isn't as known" : "");
        api.log(VISE_LOG_INFO, text);
    }

    static void stop() { submix_ = 0; }

private:
    using SilentFn = std::uint64_t(std::uintptr_t submix);
    struct Now { radio::OnAir on; std::uintptr_t submix = 0; };
    static inline SilentFn* silent_was_ = nullptr;
    static inline Feed* feed_ = nullptr;
    static inline std::uintptr_t base_ = 0;
    static inline bool broken_ = false;
    static inline Now was_{};
    static inline std::atomic<std::uintptr_t> submix_{0};

    static std::uint64_t on_silent(std::uintptr_t submix)
    {
        const std::uint64_t games = silent_was_(submix);
        if (submix == 0 || submix != submix_.load(std::memory_order_relaxed)) return games;
        const auto* s = reinterpret_cast<const void*>(submix);
        auto* const left = radio::read<float*>(s, radio::submix_buffers_at);
        auto* const right = radio::read<float*>(s, radio::submix_buffers_at + 8);
        if (!left || !right || !radio::plain_stereo(s)) return games;
        return feed_->add(left, right, 256) ? 0 : games;
    }

    static bool guarded(Now& now)
    {
        __try { look(now); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    static void look(Now& now)
    {
        const auto* list = radio::read<const void*>(reinterpret_cast<const void*>(base_), 0xAB5CDF8);
        const auto* mixer = radio::read<const void*>(reinterpret_cast<const void*>(base_), 0xA924088);
        const void* station = list ? radio::find(list, Station::hash) : nullptr;
        if (!station || !mixer) return;
        now.on = radio::on_air(station);
        if (now.on.slot < 0) return;
        const auto index = radio::read<std::int16_t>(reinterpret_cast<const void*>(base_), 0xAA341D8 + static_cast<std::size_t>(now.on.slot) * 2);
        const auto* submix = radio::submix(mixer, index);
        if (submix && radio::plain_stereo(submix)) now.submix = reinterpret_cast<std::uintptr_t>(submix);
    }
};

} // namespace abvi
