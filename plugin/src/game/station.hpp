// Our station in the running game: checks the game's code, then adds the station and puts it back when the game made its list anew.
#pragma once

#include "core/station_table.hpp"

#include <vise.hpp>
#include <windows.h>

#include <cstdio>
#include <string_view>

namespace abvi {

class Station {
public:
    static constexpr std::uint32_t hash = 0x5ABB00C5; // the same in every session

    void want(const vise::Host& api) { if (state_ == Off) state_ = find_game(api) ? Watching : Broken; }

    // The tile's picture, by VISE's key. It's put back when the game has made its table anew.
    void show(std::uint64_t picture) { picture_ = picture; wait_ = 0; }
    bool on_wheel() const { return named_; }
    std::uint64_t shown() const { return shown_; } // what the tile has, as last seen

    // Every tick, on the script thread.
    void tick(const vise::Host& api, double dt)
    {
        count_threads(api);
        if (state_ != Watching || (wait_ -= dt) > 0) return;
        // On a thread without the game's data its allocator faults: try the next tick.
        if (!game_thread()) { wait_ = 0; ++skipped_; return; }
        wait_ = 1.0;
        radio::Look now;
        const Result r = guarded(now);
        if (r == Result::fault) {
            // Addresses as in the exe (base 0x140000000), so they can be looked up in Ghidra.
            char text[240];
            std::snprintf(text, sizeof text, "audiobooks-vi: fault %08lX while %s, at %llX, touching %llX; no station (%u stations, %u on the wheel)",
                          fault_.code, step_, in_exe(fault_.at), static_cast<unsigned long long>(fault_.touched), now.count, now.on_wheel);
            api.log(VISE_LOG_WARN, text);
            state_ = Broken;
        } else if (r == Result::unknown) {
            say(api, VISE_LOG_WARN, "audiobooks-vi: the station list isn't as we know it; no station (%u stations, %u on the wheel)", now);
            state_ = Broken;
        } else if (r == Result::added) {
            say(api, VISE_LOG_INFO, "audiobooks-vi: station added after the stock ones (%u stations, %u on the wheel before)", now);
            told_ = false;
            if (skipped_) {
                char text[120];
                std::snprintf(text, sizeof text, "audiobooks-vi: %d ticks skipped first, on a thread without the game's data", skipped_);
                api.log(VISE_LOG_INFO, text);
            }
        } else if (r == Result::named) {
            api.log(VISE_LOG_INFO, "audiobooks-vi: our station has its name on the wheel");
        } else if (r == Result::there && !told_ && now.place < now.on_wheel) {
            say(api, VISE_LOG_INFO, "audiobooks-vi: our station is on the wheel (%u stations, %u on the wheel)", now);
            told_ = true;
        }
    }

private:
    enum { Off, Watching, Broken } state_ = Off;
    enum class Result { nothing, there, added, named, unknown, fault };
    double wait_ = 0;
    bool told_ = false, named_ = false;
    std::uint64_t picture_ = 0, shown_ = 0;
    int steady_ = 0;
    std::uint32_t count_ = 0;
    struct Fault { unsigned long code; std::uintptr_t at, touched; } fault_{};
    const char* step_ = "reading the list";
    std::uintptr_t base_ = 0;
    int ticks_ = 0, unfit_ = 0, skipped_ = 0;
    void** list_ = nullptr;
    void* (*alloc_)(std::uint64_t) = nullptr;
    void* (*construct_)(void*, const void*) = nullptr;
    void (*init_)(void*) = nullptr;

    unsigned long long in_exe(std::uintptr_t a) const { return a - base_ < 0xB06D000 ? a - base_ + 0x140000000ull : a; }

    int note(const EXCEPTION_POINTERS* e)
    {
        const auto& x = *e->ExceptionRecord;
        fault_ = {x.ExceptionCode, reinterpret_cast<std::uintptr_t>(x.ExceptionAddress), x.NumberParameters > 1 ? x.ExceptionInformation[1] : 0};
        return EXCEPTION_EXECUTE_HANDLER;
    }

public:
    // Whether this thread has the game's thread data in full: some that run scripts don't. After VISE's has_valid_title_thread_tls.
    static bool game_thread()
    {
        const auto* slots = reinterpret_cast<const std::uintptr_t*>(__readgsqword(0x58));
        const std::uintptr_t data = slots ? slots[0] : 0;
        MEMORY_BASIC_INFORMATION m{};
        if (!data || !VirtualQuery(reinterpret_cast<const void*>(data + 0x13A8), &m, sizeof m) || m.State != MEM_COMMIT ||
            (m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || reinterpret_cast<std::uintptr_t>(m.BaseAddress) + m.RegionSize < data + 0x1458)
            return false;
        return radio::read<std::uint32_t>(reinterpret_cast<const void*>(data), 0x1454) != 0xFFFFFFFFu;
    }

private:
    // Once per load: how many of the first ticks came on a thread that won't do.
    void count_threads(const vise::Host& api)
    {
        if (ticks_ >= 300) return;
        unfit_ += !game_thread();
        if (++ticks_ < 300) return;
        char text[120];
        std::snprintf(text, sizeof text, "audiobooks-vi: %d of the first %d ticks were on a thread without the game's data", unfit_, ticks_);
        api.log(VISE_LOG_INFO, text);
    }

    static void say(const vise::Host& api, vise_log_level_t level, const char* format, const radio::Look& l)
    {
        char text[200];
        std::snprintf(text, sizeof text, format, l.count, l.on_wheel);
        api.log(level, text);
    }

    // Addresses and bytes: docs/research/radio.md. After VISE's game_ui.cpp (MIT, third_party/LICENSE-VISE.txt).
    bool find_game(const vise::Host& api)
    {
        static constexpr std::uint8_t alloc[] = {0xBA, 0x10, 0, 0, 0, 0xE9, 0x36, 0x50, 0xE0, 0xFF};
        static constexpr std::uint8_t construct[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0x48, 0x89, 0xD7};
        static constexpr std::uint8_t init[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x80, 0, 0, 0, 0xC5, 0xF9, 0x7F};
        static constexpr std::uint8_t update[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x88, 0, 0, 0,
                                                  0xC6, 0x81, 0x7B, 0x09, 0, 0, 0};
        vise_target_image_info_v1 image{};
        if (api.target_image(&image) != VISE_OK || std::string_view(image.build.data, image.build.len) != "1.0.2.1" || image.image_size < 0xAB5CE00) {
            api.log(VISE_LOG_WARN, "audiobooks-vi: this isn't game build 1.0.2.1; no station");
            return false;
        }
        auto* const base = reinterpret_cast<std::uint8_t*>(image.base_address);
        base_ = image.base_address;
        if (!same(base + 0x4F97130, alloc, sizeof alloc) || !same(base + 0x1984410, construct, sizeof construct) ||
            !same(base + 0x242ECB0, init, sizeof init) || !same(base + 0x245D970, update, sizeof update)) {
            api.log(VISE_LOG_WARN, "audiobooks-vi: the game's radio code isn't what we know; no station");
            return false;
        }
        list_ = reinterpret_cast<void**>(base + 0xAB5CDF8);
        alloc_ = reinterpret_cast<decltype(alloc_)>(base + 0x4F97130);
        construct_ = reinterpret_cast<decltype(construct_)>(base + 0x1984410);
        init_ = reinterpret_cast<decltype(init_)>(base + 0x242ECB0);
        return true;
    }

    static bool same(const void* at, const std::uint8_t* want, std::size_t n)
    {
        __try { return std::memcmp(at, want, n) == 0; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    Result guarded(radio::Look& now)
    {
        __try { return check(now); }
        __except (note(GetExceptionInformation())) { return Result::fault; }
    }

    Result name(void* list)
    {
        step_ = "reading the names";
        if (read_vtable(list) != base_ + 0x61DA110) return Result::there;
        const auto names = radio::look_names(list, hash);
        if (names.state == radio::State::there) {
            step_ = "setting the picture";
            if (picture_ && radio::picture_on(names, hash) != picture_) radio::set_picture(list, names, hash, picture_);
            shown_ = radio::picture_on(names, hash);
            named_ = true;
        }
        if (names.state != radio::State::ready) return Result::there;
        step_ = "adding the name";
        // From the game's allocator, as the game may free it when it loads its table again.
        return radio::add_name(list, names, alloc_(names.new_size()), hash, picture_) ? Result::named : Result::there;
    }
    static std::uintptr_t read_vtable(const void* list) { return radio::read<std::uintptr_t>(list, 0); }

    Result check(radio::Look& now)
    {
        step_ = "reading the list";
        void* const list = *list_;
        if (!list) { steady_ = 0; return Result::nothing; }
        now = radio::look(list, hash);
        // The same for three looks in a row before anything is decided: the game fills the list on a thread of its own.
        steady_ = now.count == count_ && now.state != radio::State::not_yet ? steady_ + 1 : 0;
        count_ = now.count;
        if (now.state == radio::State::there) return name(list);
        if (steady_ < 3) return Result::nothing;
        if (now.state == radio::State::not_as_known) return Result::unknown;
        // The station keeps this pointer for as long as the game runs, also after this copy of the plugin is gone: never freed.
        void* const info = HeapAlloc(GetProcessHeap(), 0, now.info.size());
        step_ = "making room";
        void* const station = info ? alloc_(radio::station_size) : nullptr;
        if (!station) return Result::nothing;
        std::memcpy(info, now.info.data(), now.info.size());
        step_ = "building the station";
        construct_(station, info);
        step_ = "filling the station";
        init_(station);
        step_ = "adding to the list";
        steady_ = 0;
        return *list_ == list && radio::append(list, now, station) ? Result::added : Result::nothing;
    }
};

} // namespace abvi
