// The game's list of radio stations, and adding one of ours after the stock ones (docs/research/radio.md). No game calls: the caller gives
// the list's address and a function that makes a station. No stock station is changed or replaced.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace abvi::radio {

inline constexpr std::size_t table_at = 0x40, count_at = 0x840, on_wheel_at = 0x964, rebuild_at = 0x978;
inline constexpr std::size_t station_size = 0x660, info_ptr_at = 0x360;
inline constexpr std::uint32_t room = 256;
// A station's description: class (u8), flags (u32, not aligned), hash, order key, ..., then its track lists, 12 bytes each.
inline constexpr std::size_t flags_at = 1, hash_at = 8, order_at = 12, lists_at = 0x3C, info_size = 0x40;
inline constexpr std::uint8_t info_class = 0x10;
inline constexpr std::int32_t order_limit = 100000; // the game adds this to a hidden station's key

using Info = std::array<std::uint8_t, info_size>;

template <class T> T read(const void* base, std::size_t at)
{
    T v{};
    std::memcpy(&v, static_cast<const std::uint8_t*>(base) + at, sizeof v);
    return v;
}
template <class T> void write(void* base, std::size_t at, T v) { std::memcpy(static_cast<std::uint8_t*>(base) + at, &v, sizeof v); }

// The game's own test for what's on the wheel (0x14245D970).
inline bool visible(std::uint32_t flags) { return (flags & 0x30) != 0x10 && (flags & 0xC) != 4; }

enum class State {
    there,       // ours is in the list
    ready,       // it isn't, and `info` describes one that fits
    not_yet,     // the game hasn't filled the list, or is changing it
    not_as_known // the list isn't what we know: leave it alone
};

struct Look {
    State state = State::not_yet;
    std::uint32_t count = 0, on_wheel = 0;
    std::uint32_t place = 0; // where ours is, when it's there
    Info info{};
};

// Ours is described like the last stock station on the wheel, but with no track lists: the game then never starts a sound on it (0x144F22990).
inline Look look(const void* list, std::uint32_t hash)
{
    Look r;
    r.count = read<std::uint32_t>(list, count_at);
    r.on_wheel = read<std::uint32_t>(list, on_wheel_at);
    if (r.count == 0 || r.on_wheel == 0) return r;
    r.state = State::not_as_known;
    if (r.count > room || r.on_wheel > r.count) return r;

    const std::uint8_t* like = nullptr;
    std::int32_t last = 0;
    std::uint32_t seen = 0;
    for (std::uint32_t i = 0; i < r.count; ++i) {
        const auto* station = read<const std::uint8_t*>(list, table_at + i * sizeof(void*));
        const auto* info = station ? read<const std::uint8_t*>(station, info_ptr_at) : nullptr;
        if (!info || info[0] != info_class) return r;
        if (read<std::uint32_t>(info, hash_at) == hash) {
            r.place = i;
            r.state = State::there;
            return r;
        }
        if (!visible(read<std::uint32_t>(info, flags_at))) continue;
        ++seen;
        const auto order = read<std::int32_t>(info, order_at);
        if (order > last) {
            last = order;
            like = info;
        }
    }
    if (seen != r.on_wheel) { r.state = State::not_yet; return r; } // the game's next update puts that right
    if (r.count == room || !like || last <= 0 || last >= order_limit - 500) return r;
    std::memcpy(r.info.data(), like, r.info.size());
    write(r.info.data(), hash_at, hash);
    write(r.info.data(), order_at, last + 500);
    write<std::uint32_t>(r.info.data(), lists_at, 0);
    r.state = State::ready;
    return r;
}

// Puts a finished station after the last one. The game's next update sees one more to show, sorts the list and counts the wheel again.
// Only for a list that still is what look() saw.
inline bool append(void* list, const Look& seen, void* station)
{
    auto& count = *reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(list) + count_at);
    std::atomic_ref<std::uint32_t> shared(count);
    if (seen.state != State::ready || !station || seen.count >= room || read<std::uint32_t>(list, on_wheel_at) != seen.on_wheel) return false;
    std::uint32_t expected = seen.count;
    if (shared.load() != expected) return false;
    write(list, table_at + seen.count * sizeof(void*), station);
    if (!shared.compare_exchange_strong(expected, seen.count + 1)) return false;
    write<std::uint8_t>(list, rebuild_at, 1);
    return true;
}

// Our station, or null. For every tick: it only reads.
inline const void* find(const void* list, std::uint32_t hash)
{
    const auto count = read<std::uint32_t>(list, count_at);
    for (std::uint32_t i = 0; count <= room && i < count; ++i) {
        const auto* station = read<const std::uint8_t*>(list, table_at + i * sizeof(void*));
        const auto* info = station ? read<const std::uint8_t*>(station, info_ptr_at) : nullptr;
        if (info && read<std::uint32_t>(info, hash_at) == hash) return station;
    }
    return nullptr;
}

// Where a station is playing: the game gives it a slot while a car or headphones want it, tracks or not. A speaker's state: 0 off, 1 starting,
// 2 and 3 playing, 4 held, 5 stopping.
struct OnAir {
    std::int32_t slot = -1;
    std::uint32_t speakers = 0, playing = 0, state = 0; // state: the first speaker's that isn't off
    bool operator==(const OnAir&) const = default;
};
inline OnAir on_air(const void* station)
{
    OnAir r;
    r.slot = read<std::int32_t>(station, 0x61C);
    if (r.slot < 0 || r.slot > 7) r.slot = -1;
    r.speakers = read<std::uint32_t>(station, 0x354);
    const auto* const* all = read<const void* const*>(station, 0x358);
    for (std::uint32_t i = 0; all && r.speakers <= 1024 && i < r.speakers; ++i) {
        const auto state = all[i] ? read<std::uint32_t>(all[i], 0x38C) : 0;
        if (r.state == 0) r.state = state;
        r.playing += state == 2 || state == 3;
    }
    return r;
}

// One of the mixer's submixes: 0x820 bytes each, their number at +0x14 and the array at +0x18.
inline constexpr std::size_t submix_buffers_at = 0x670;
inline const void* submix(const void* mixer, std::int32_t index)
{
    const auto count = read<std::uint32_t>(mixer, 0x14);
    const auto* all = read<const std::uint8_t*>(mixer, 0x18);
    if (!all || index < 0 || static_cast<std::uint32_t>(index) >= count) return nullptr;
    const auto* s = all + static_cast<std::size_t>(index) * 0x820;
    return read<std::int32_t>(s, 0x7D4) == index ? s : nullptr;
}
// Two channels, and samples in them rather than frequencies.
inline bool plain_stereo(const void* submix) { return read<std::uint32_t>(submix, 0x7D0) == 2 && read<std::uint32_t>(submix, 0x7FC) == 0; }

// The second table: where the wheel gets a station's name and picture. A station that isn't in it is a blank tile.
inline constexpr std::size_t names_ptr_at = 0x8, names_count_at = 0x10, names_room_at = 0x12, name_size = 0x18;

struct Names {
    State state = State::not_yet;
    const std::uint8_t* table = nullptr;
    std::uint16_t count = 0;
    std::size_t new_size() const { return (count + std::size_t{1}) * name_size; }
};

inline Names look_names(const void* list, std::uint32_t hash)
{
    Names n;
    n.table = read<const std::uint8_t*>(list, names_ptr_at);
    n.count = read<std::uint16_t>(list, names_count_at);
    if (!n.table || n.count == 0) return n;
    n.state = State::not_as_known;
    if (n.count > room || read<std::uint16_t>(list, names_room_at) < n.count) return n;
    for (std::size_t i = 0; i < n.count; ++i)
        if (read<std::uint32_t>(n.table, i * name_size) == hash) {
            n.state = State::there;
            return n;
        }
    n.state = State::ready;
    return n;
}

// Gives the game a longer copy, made in `copy` (new_size() bytes), with ours last: {station, its text's hash, picture, 0, 0}. The words are
// under the station's own hash, as for the stock ones. The old table isn't changed or freed: the wheel may be reading it.
inline bool add_name(void* list, const Names& seen, void* copy, std::uint32_t hash, std::uint64_t picture = 0)
{
    if (seen.state != State::ready || !copy) return false;
    std::memcpy(copy, seen.table, seen.count * name_size);
    const std::size_t at = seen.count * name_size;
    std::memset(static_cast<std::uint8_t*>(copy) + at, 0, name_size);
    write(copy, at, hash);
    write(copy, at + 4, hash);
    write(copy, at + 8, picture);
    if (read<const std::uint8_t*>(list, names_ptr_at) != seen.table || read<std::uint16_t>(list, names_count_at) != seen.count) return false;
    // The pointer first: the count of before is right for the copy too.
    std::atomic_ref<void*>(*reinterpret_cast<void**>(static_cast<std::uint8_t*>(list) + names_ptr_at)).store(copy);
    const auto count = static_cast<std::uint16_t>(seen.count + 1);
    write(list, names_room_at, count);
    std::atomic_ref<std::uint16_t>(*reinterpret_cast<std::uint16_t*>(static_cast<std::uint8_t*>(list) + names_count_at)).store(count);
    return true;
}

// The picture on our own tile, in the copy of ours that add_name() made. Others are never touched. 0: ours isn't there, or it has none.
inline std::uint64_t picture_on(const Names& seen, std::uint32_t hash)
{
    for (std::size_t i = 0; seen.state == State::there && i < seen.count; ++i)
        if (read<std::uint32_t>(seen.table, i * name_size) == hash) return read<std::uint64_t>(seen.table, i * name_size + 8);
    return 0;
}
inline bool set_picture(void* list, const Names& seen, std::uint32_t hash, std::uint64_t picture)
{
    for (std::size_t i = 0; seen.state == State::there && i < seen.count; ++i) {
        if (read<std::uint32_t>(seen.table, i * name_size) != hash) continue;
        auto* const at = const_cast<std::uint8_t*>(seen.table) + i * name_size + 8;
        std::atomic_ref<std::uint64_t>(*reinterpret_cast<std::uint64_t*>(at)).store(picture);
        write<std::uint8_t>(list, rebuild_at, 1);
        return true;
    }
    return false;
}

} // namespace abvi::radio
