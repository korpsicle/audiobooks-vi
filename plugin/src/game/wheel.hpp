// The radio wheel's two small lines, for our station: the game asks 0x144C0BBD0 for the song's text and 0x144C0BD00 for the artist's, by the car.
// Ours has no track, so the answer would be "none". Then, and only then, ours is given. Stock stations keep theirs: docs/research/radio.md.
#pragma once

#include "game/station.hpp"

#include <vise.hpp>

#include <atomic>
#include <cstdint>
#include <cstdio>

namespace abvi {

// Static, and never freed: a game thread may still be in here when the plugin is swapped.
class Wheel {
public:
    static void hook(const vise::Host& api)
    {
        vise_target_image_info_v1 image{};
        if (api.target_image(&image) != VISE_OK || std::string_view(image.build.data, image.build.len) != "1.0.2.1" || image.image_size < 0x4C0BD20) return;
        static constexpr std::uint8_t station[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x89, 0xCE, 0x48, 0x8B, 0x02, 0x48, 0x8B, 0x4A, 0x08};
        static constexpr std::uint8_t song[] = {0x56, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0x49, 0x08, 0x48, 0x89, 0x44, 0x24, 0x28,
                                                0x48, 0x89, 0x4C, 0x24, 0x30, 0x48, 0x85, 0xC0, 0x74, 0x74};
        auto* const at = reinterpret_cast<const std::uint8_t*>(image.base_address) + 0x4C08790;
        if (std::memcmp(at, station, sizeof station) != 0) {
            api.log(VISE_LOG_WARN, "audiobooks-vi: the wheel's code isn't what we know; the book's name won't show there");
            return;
        }
        station_ = reinterpret_cast<StationFn*>(image.base_address + 0x4C08790);
        vise_handle_t h{};
        const auto a = api.register_hook<TextFn>(0x4C0BBD0, &on_song, &song_was_, &h, song);
        const auto b = api.register_hook<TextFn>(0x4C0BD00, &on_artist, &artist_was_, &h, song); // the two start alike
        char text[120];
        std::snprintf(text, sizeof text, "audiobooks-vi: the wheel's lines: song %d, artist %d (0 is good)", static_cast<int>(a), static_cast<int>(b));
        api.log(a == VISE_OK && b == VISE_OK ? VISE_LOG_INFO : VISE_LOG_WARN, text);
    }

    // Text keys whose words the script has set. 0: none.
    static void show(std::uint32_t song, std::uint32_t artist) { song_ = song; artist_ = artist; }

    static std::uint32_t asked() { return asked_; }      // how often the game asked about any station
    // The game asks about 17 times a second while the wheel is up, and never else (in game, 2026-12-30). Every tick.
    static bool open(double dt)
    {
        const std::uint32_t n = answered_;
        quiet_ = n == seen_ ? quiet_ + dt : 0;
        seen_ = n;
        return quiet_ < 0.25;
    }
    static std::uint32_t answered() { return answered_; } // and got one of ours

private:
    using TextFn = std::uint64_t(const std::uint64_t* entity);
    using StationFn = void(std::uint32_t* out, const std::uint64_t* entity);
    static inline TextFn* song_was_ = nullptr;
    static inline TextFn* artist_was_ = nullptr;
    static inline StationFn* station_ = nullptr;
    static inline std::uint32_t seen_ = 0;
    static inline double quiet_ = 1;
    static inline std::atomic<std::uint32_t> song_{0}, artist_{0}, asked_{0}, answered_{0};

    static std::uint64_t answer(std::uint64_t games, const std::uint64_t* entity, const std::atomic<std::uint32_t>& ours)
    {
        ++asked_;
        const std::uint32_t key = ours;
        if (games != 0 || key == 0 || !entity) return games;
        std::uint32_t on = 0;
        station_(&on, entity); // what _GET_ENTITY_RADIO_STATION calls, for the same kind of handle
        if (on != Station::hash) return games;
        ++answered_;
        return key;
    }
    static std::uint64_t on_song(const std::uint64_t* entity) { return answer(song_was_(entity), entity, song_); }
    static std::uint64_t on_artist(const std::uint64_t* entity) { return answer(artist_was_(entity), entity, artist_); }
};

} // namespace abvi
