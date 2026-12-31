// The two small lines the radio wheel shows under a station's name: a stock station has its song and artist there, ours the chapter and the book.
#pragma once

#include "core/player.hpp"

#include <cstdio>
#include <string>
#include <string_view>

namespace abvi {

struct Lines {
    std::string song, artist;
    bool operator==(const Lines&) const = default;
};

inline std::string clock(double seconds)
{
    char text[32];
    const int s = static_cast<int>(seconds > 0 ? seconds : 0);
    std::snprintf(text, sizeof text, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    return text;
}

// The game reads ~x~ and <x> in its texts as orders, not as words. Too long is cut between letters, not inside one (UTF-8).
inline std::string plain(std::string_view words, std::size_t most = 80)
{
    std::string out;
    for (const char c : words) out += c == '~' ? '-' : c == '<' ? '(' : c == '>' ? ')' : static_cast<unsigned char>(c) < 32 ? ' ' : c;
    if (out.size() <= most) return out;
    std::size_t at = most;
    while (at > 0 && (static_cast<unsigned char>(out[at]) & 0xC0) == 0x80) --at;
    return out.substr(0, at) + "\xE2\x80\xA6";
}

inline Lines lines(const Player::Status& s)
{
    Lines l;
    if (!s.loaded) {
        if (s.books == 0) l.song = "No audiobooks found";
        return l;
    }
    if (s.browsing) {
        l.song = plain(s.shown);
        l.artist = plain(s.spot.group, 60) + "  " + std::to_string(s.spot.number) + " of " + std::to_string(s.spot.of);
        return l;
    }
    if (!s.chapter.empty()) l.song = s.chapter;
    else if (s.files > 1) l.song = "Part " + std::to_string(s.place.file + 1) + " of " + std::to_string(s.files);
    else l.song = clock(s.place.seconds) + " of " + clock(s.file_seconds);
    l.song = plain(l.song, 60);
    if (s.finished) l.song = "Finished";
    else if (s.speed != 10) l.song += "  " + std::to_string(s.speed / 10) + "." + std::to_string(s.speed % 10) + "x";
    l.artist = plain(s.title);
    return l;
}

inline std::string json(std::string_view words)
{
    std::string out = "\"";
    for (const char c : words) {
        if (c == '"' || c == '\\') out += '\\';
        out += static_cast<unsigned char>(c) < 32 ? ' ' : c;
    }
    return out + '"';
}

// A page of the list for the script, in parts, as an event holds 32 KiB. The rows are one text, "name<tab>note<line>": a table's values are counted there.
inline std::vector<std::string> parts(const Listing& page, std::size_t room = 16000)
{
    std::vector<std::string> texts(1);
    for (const auto& r : page.rows) {
        const auto name = json(plain(r.name, 120)), note = json(plain(r.note, 20));
        const auto row = name.substr(1, name.size() - 2) + "\\t" + note.substr(1, note.size() - 2) + "\\n";
        if (texts.back().size() + row.size() > room) texts.emplace_back();
        texts.back() += row;
    }
    for (std::size_t i = 0; i < texts.size(); ++i)
        texts[i] = "{\"asked\":" + std::to_string(page.asked) + ",\"author\":" + std::to_string(page.author) + ",\"at\":" + std::to_string(page.at) + ",\"title\":" + json(plain(page.title, 60)) +
                   ",\"part\":" + std::to_string(i + 1) + ",\"of\":" + std::to_string(texts.size()) + ",\"rows\":\"" + texts[i] + "\"}";
    return texts;
}

} // namespace abvi
