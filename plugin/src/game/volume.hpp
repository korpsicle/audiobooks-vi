// The game's own volume sliders (Settings, Audio), read a few times a second. Only read, never written: docs/research/radio.md.
#pragma once

#include <vise.hpp>
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <string_view>

namespace abvi {

struct Sliders {
    int music = -1, media = -1; // 0 to 10; -1: not known
    bool operator==(const Sliders&) const = default;
};

class GameVolume {
public:
    // Every time from the start, as the game may make its settings anew. Not as we know them: -1, and the book plays at its own level.
    Sliders read(const vise::Host& api)
    {
        if (!looked_) { looked_ = true; base_ = find(api); }
        Sliders s;
        if (base_ && !guarded(s)) s = {};
        return s;
    }

private:
    bool looked_ = false;
    const std::uint8_t* base_ = nullptr;

    static const std::uint8_t* find(const vise::Host& api)
    {
        vise_target_image_info_v1 image{};
        if (api.target_image(&image) != VISE_OK || std::string_view(image.build.data, image.build.len) != "1.0.2.1" || image.image_size < 0xAAD3CE8) return nullptr;
        return reinterpret_cast<const std::uint8_t*>(image.base_address);
    }
    template <class T> static T at(const std::uint8_t* p, std::size_t offset)
    {
        T v;
        std::memcpy(&v, p + offset, sizeof v);
        return v;
    }
    bool guarded(Sliders& s) const
    {
        __try { return look(s); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    bool look(Sliders& s) const
    {
        using Ptr = const std::uint8_t*;
        static constexpr std::uint8_t getter[] = {0x48, 0x8D, 0x81, 0x48, 0x08, 0, 0, 0xC3}; // "the settings are at +0x848"
        const auto manager = at<Ptr>(base_, 0xAAD3CE0);
        const auto object = manager ? at<Ptr>(manager, 8) : nullptr;
        if (!object || at<Ptr>(object, 0) != base_ + 0x6194CC0) return false;
        if (at<Ptr>(at<Ptr>(object, 0), 0x48) != base_ + 0x5073A10 || std::memcmp(base_ + 0x5073A10, getter, sizeof getter) != 0) return false;
        s.music = at<int>(object, 0x848 + 0x40);
        s.media = at<int>(object, 0x848 + 0x44);
        return s.music >= 0 && s.music <= 10 && s.media >= 0 && s.media <= 10;
    }
};

} // namespace abvi
