#include "core/tags.hpp"

#include <windows.h>
#include <propvarutil.h>
#include <shobjidl.h>
#include <propkey.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <initializer_list>

namespace abvi {
namespace {

using Bytes = std::vector<std::uint8_t>;

// A piece of memory that can't be read past its end: a damaged file gives zeros, not a crash.
struct View {
    const std::uint8_t* p = nullptr;
    std::size_t n = 0;
    View sub(std::size_t at, std::size_t size = SIZE_MAX) const { return at >= n ? View{} : View{p + at, std::min(size, n - at)}; }
    std::uint32_t u8(std::size_t at) const { return at < n ? p[at] : 0; }
    std::uint32_t u16(std::size_t at) const { return u8(at) << 8 | u8(at + 1); }
    std::uint32_t u32(std::size_t at) const { return u16(at) << 16 | u16(at + 2); }
    std::uint64_t u64(std::size_t at) const { return static_cast<std::uint64_t>(u32(at)) << 32 | u32(at + 4); }
    bool is(std::size_t at, const char* word) const { return at + std::strlen(word) <= n && std::memcmp(p + at, word, std::strlen(word)) == 0; }
};

void put(std::string& s, std::uint32_t c)
{
    if (c < 0x80) s += static_cast<char>(c);
    else if (c < 0x800) { s += static_cast<char>(0xC0 | c >> 6); s += static_cast<char>(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { s += static_cast<char>(0xE0 | c >> 12); s += static_cast<char>(0x80 | (c >> 6 & 0x3F)); s += static_cast<char>(0x80 | (c & 0x3F)); }
    else { s += static_cast<char>(0xF0 | c >> 18); s += static_cast<char>(0x80 | (c >> 12 & 0x3F)); s += static_cast<char>(0x80 | (c >> 6 & 0x3F)); s += static_cast<char>(0x80 | (c & 0x3F)); }
}

std::string clean(std::string s)
{
    if (const auto end = s.find('\0'); end != std::string::npos) s.resize(end);
    for (char& c : s) if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    const auto from = s.find_first_not_of(' '), to = s.find_last_not_of(" ;");
    return from == std::string::npos || to == std::string::npos || to < from ? std::string() : s.substr(from, to - from + 1);
}

std::string utf16(View v, bool big)
{
    std::string s;
    for (std::size_t i = 0; i + 1 < v.n; i += 2) {
        std::uint32_t c = big ? v.u16(i) : v.u8(i + 1) << 8 | v.u8(i);
        if (c == 0) break;
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < v.n) {
            const std::uint32_t low = big ? v.u16(i + 2) : v.u8(i + 3) << 8 | v.u8(i + 2);
            if (low >= 0xDC00 && low < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00); i += 2; }
        }
        put(s, c);
    }
    return clean(s);
}

// ID3's text: a byte for the kind, then the words
std::string id3_text(View v)
{
    const auto kind = v.u8(0);
    const View words = v.sub(1);
    if (kind == 1) return words.u8(0) == 0xFE && words.u8(1) == 0xFF ? utf16(words.sub(2), true) : utf16(words.u8(0) == 0xFF ? words.sub(2) : words, false);
    if (kind == 2) return utf16(words, true);
    std::string s;
    for (std::size_t i = 0; i < words.n && words.p[i]; ++i) kind == 3 ? s.push_back(static_cast<char>(words.p[i])) : put(s, words.p[i]);
    return clean(s);
}

// "name", then "words", in one frame (TXXX)
std::pair<std::string, std::string> id3_pair(View v)
{
    const auto kind = v.u8(0);
    const std::size_t wide = kind == 1 || kind == 2 ? 2 : 1;
    std::size_t end = 1;
    while (end + wide <= v.n && (v.u8(end) || (wide == 2 && v.u8(end + 1)))) end += wide;
    if (end + wide > v.n) return {};
    Bytes words{static_cast<std::uint8_t>(kind)};
    words.insert(words.end(), v.p + end + wide, v.p + v.n);
    return {id3_text(v.sub(0, end)), id3_text({words.data(), words.size()})};
}

bool same_word(std::string a, const char* b)
{
    for (char& c : a) if (c >= 'A' && c <= 'Z') c += 32;
    return a == b;
}

std::uint32_t seven(View v, std::size_t at) { return (v.u8(at) & 0x7F) << 21 | (v.u8(at + 1) & 0x7F) << 14 | (v.u8(at + 2) & 0x7F) << 7 | (v.u8(at + 3) & 0x7F); }

template <class Each> void id3_frames(View v, int version, Each&& each)
{
    const std::size_t head = version == 2 ? 6 : 10;
    std::size_t at = 0;
    while (at + head < v.n && v.p[at] != 0) {
        const std::size_t size = version == 2 ? v.u16(at + 3) << 8 | v.u8(at + 5) : version == 4 ? seven(v, at + 4) : v.u32(at + 4);
        if (size == 0 || at + head + size > v.n) return;
        each(std::string(reinterpret_cast<const char*>(v.p + at), version == 2 ? 3 : 4), v.sub(at + head, size), at + head);
        at += head + size;
    }
}

void read_id3(std::ifstream& f, std::uint64_t size, Tags& t)
{
    Bytes head(10);
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(head.data()), 10)) return;
    const View h{head.data(), head.size()};
    if (!h.is(0, "ID3")) return;
    const int version = static_cast<int>(h.u8(3));
    const std::uint64_t length = seven(h, 6);
    if (version < 2 || version > 4 || length > size || length > (64u << 20)) return;
    Bytes all(static_cast<std::size_t>(length));
    if (!f.read(reinterpret_cast<char*>(all.data()), static_cast<std::streamsize>(length))) return;
    View v{all.data(), all.size()};
    std::size_t skipped = 0;
    if ((h.u8(5) & 0x40) && version >= 3) skipped = version == 4 ? seven(v, 0) : v.u32(0) + 4;
    const bool mixed = (h.u8(5) & 0x80) != 0; // zeros put in between: sizes and places are off, so no picture
    id3_frames(v.sub(skipped), version, [&](const std::string& id, View b, std::size_t at) {
        if (id == "TIT2" || id == "TT2") t.title = id3_text(b);
        else if (id == "TALB" || id == "TAL") t.album = id3_text(b);
        else if (id == "TPE2" || id == "TP2") name_author(t, By::album_artist, id3_text(b));
        else if (id == "TPE1" || id == "TP1") name_author(t, By::artist, id3_text(b));
        else if (id == "TEXT" || id == "TXT") name_author(t, By::text_writer, id3_text(b));
        else if (id == "TOPE" || id == "TOA") name_author(t, By::first_artist, id3_text(b));
        else if (id == "TCOM" || id == "TCM") name_author(t, By::composer, id3_text(b));
        else if (id == "TXXX" || id == "TXX") {
            auto [name, words] = id3_pair(b);
            if (same_word(name, "author") || same_word(name, "authors")) name_author(t, By::author, std::move(words));
        }
        else if (id == "TRCK" || id == "TRK") t.track = std::atoi(id3_text(b).c_str());
        else if (id == "APIC" && !mixed && t.cover.size == 0) {
            std::size_t i = 1;
            while (i < b.n && b.p[i]) ++i; // type of picture, as text
            i += 2;                        // and what it shows
            const auto kind = b.u8(0);
            if (kind == 1 || kind == 2) { while (i + 1 < b.n && (b.p[i] || b.p[i + 1])) i += 2; i += 2; }
            else { while (i < b.n && b.p[i]) ++i; ++i; }
            if (i < b.n) t.cover = {10 + skipped + at + i, b.n - i};
        } else if (id == "CHAP") {
            std::size_t i = 0;
            while (i < b.n && b.p[i]) ++i;
            ++i;
            Chapter c{b.u32(i) / 1000.0, {}};
            id3_frames(b.sub(i + 16), version, [&](const std::string& sub, View text, std::size_t) { if (sub == "TIT2") c.title = id3_text(text); });
            t.chapters.push_back(std::move(c));
        }
    });
}

// MP4 is boxes in boxes: a size, four letters, what's in it.
template <class Each> void boxes(View v, Each&& each)
{
    std::size_t at = 0;
    while (at + 8 <= v.n) {
        std::uint64_t size = v.u32(at);
        std::size_t head = 8;
        if (size == 1) { size = v.u64(at + 8); head = 16; }
        else if (size == 0) size = v.n - at;
        if (size < head || size > v.n - at) return;
        each(std::string(reinterpret_cast<const char*>(v.p + at + 4), 4), v.sub(at + head, static_cast<std::size_t>(size) - head));
        at += static_cast<std::size_t>(size);
    }
}
View inside(View v, std::initializer_list<const char*> path)
{
    for (const char* want : path) {
        View found;
        boxes(v, [&](const std::string& name, View b) { if (!found.p && name == want) found = b; });
        v = found;
    }
    return v;
}

// Chapters as a track of short texts, the usual way in an m4b
std::vector<Chapter> chapter_track(View moov, std::ifstream& f)
{
    std::uint32_t id = 0;
    boxes(moov, [&](const std::string& name, View trak) {
        if (name == "trak" && id == 0) id = inside(trak, {"tref", "chap"}).u32(0);
    });
    std::vector<Chapter> list;
    if (id == 0) return list;
    boxes(moov, [&](const std::string& name, View trak) {
        const View tkhd = name == "trak" ? inside(trak, {"tkhd"}) : View{};
        if (!tkhd.p || tkhd.u32(tkhd.u8(0) == 1 ? 20 : 12) != id || !list.empty()) return;
        const View mdhd = inside(trak, {"mdia", "mdhd"}), table = inside(trak, {"mdia", "minf", "stbl"});
        const double scale = mdhd.u32(mdhd.u8(0) == 1 ? 20 : 12);
        const View stts = inside(table, {"stts"}), stsz = inside(table, {"stsz"}), stsc = inside(table, {"stsc"}), stco = inside(table, {"stco"}), co64 = inside(table, {"co64"});
        const std::uint32_t count = stsz.u32(8), chunks = (stco.p ? stco : co64).u32(4);
        if (scale <= 0 || count == 0 || count > 10000 || chunks == 0) return;
        std::vector<double> starts;
        double at = 0;
        for (std::uint32_t i = 0; i < stts.u32(4) && starts.size() < count; ++i)
            for (std::uint32_t k = 0; k < stts.u32(8 + i * 8) && starts.size() < count; ++k) { starts.push_back(at / scale); at += stts.u32(12 + i * 8); }
        std::uint32_t sample = 0, run = 0;
        for (std::uint32_t chunk = 1; chunk <= chunks && sample < count; ++chunk) {
            while (run + 1 < stsc.u32(4) && stsc.u32(8 + (run + 1) * 12) <= chunk) ++run;
            std::uint64_t place = stco.p ? stco.u32(8 + (chunk - 1) * 4) : co64.u64(8 + (chunk - 1) * std::size_t{8});
            for (std::uint32_t k = 0; k < stsc.u32(12 + run * 12) && sample < count; ++k, ++sample) {
                const std::uint32_t size = stsz.u32(4) ? stsz.u32(4) : stsz.u32(12 + sample * 4);
                Bytes text(std::min<std::uint32_t>(size, 4096));
                f.clear();
                f.seekg(static_cast<std::streamoff>(place));
                place += size;
                if (sample >= starts.size() || !f.read(reinterpret_cast<char*>(text.data()), static_cast<std::streamsize>(text.size()))) return;
                const View v{text.data(), text.size()};
                const View words = v.sub(2, v.u16(0));
                std::string title = words.u16(0) == 0xFEFF ? utf16(words.sub(2), true) : clean(std::string(reinterpret_cast<const char*>(words.p), words.n));
                list.push_back({starts[sample], std::move(title)});
            }
        }
    });
    return list;
}

void read_mp4(std::ifstream& f, std::uint64_t size, Tags& t)
{
    std::uint64_t at = 0;
    while (at + 8 <= size) {
        std::uint8_t head[16]{};
        f.clear();
        f.seekg(static_cast<std::streamoff>(at));
        f.read(reinterpret_cast<char*>(head), 16);
        const View h{head, 16};
        std::uint64_t length = h.u32(0);
        const std::uint64_t skip = length == 1 ? 16 : 8;
        if (length == 1) length = h.u64(8);
        else if (length == 0) length = size - at;
        if (length < skip || length > size - at) return;
        if (!h.is(4, "moov")) { at += length; continue; }
        if (length > (256u << 20)) return;
        Bytes all(static_cast<std::size_t>(length - skip));
        f.clear();
        f.seekg(static_cast<std::streamoff>(at + skip));
        if (!f.read(reinterpret_cast<char*>(all.data()), static_cast<std::streamsize>(all.size()))) return;
        const View moov{all.data(), all.size()};
        boxes(inside(moov, {"udta", "meta"}).sub(4), [&](const std::string& name, View ilst) {
            if (name != "ilst") return;
            boxes(ilst, [&](const std::string& tag, View b) {
                const View data = inside(b, {"data"}).sub(8);
                if (!data.p) return;
                const auto words = [](View v) { return v.p ? clean(std::string(reinterpret_cast<const char*>(v.p), v.n)) : std::string(); };
                const auto text = [&] { return words(data); };
                if (tag == "\xA9nam") t.title = text();
                else if (tag == "\xA9" "alb") t.album = text();
                else if (tag == "\xA9" "aut" || tag == "auth") name_author(t, By::author, text());
                else if (tag == "aART") name_author(t, By::album_artist, text());
                else if (tag == "\xA9" "ART") name_author(t, By::artist, text());
                else if (tag == "\xA9" "wrt") name_author(t, By::composer, text());
                else if (tag == "----") { // a name of the tagger's own
                    const auto name = words(inside(b, {"name"}).sub(4));
                    if (same_word(name, "author") || same_word(name, "authors")) name_author(t, By::author, text());
                }
                else if (tag == "trkn") t.track = static_cast<int>(data.u16(2));
                else if (tag == "covr") t.cover = {at + skip + static_cast<std::uint64_t>(data.p - all.data()), data.n};
            });
        });
        t.chapters = chapter_track(moov, f);
        if (t.chapters.empty()) { // Nero's list: at most 255
            const View chpl = inside(moov, {"udta", "chpl"});
            std::size_t i = 9;
            for (std::uint32_t k = 0; k < chpl.u8(8) && i + 9 <= chpl.n; ++k) {
                const std::size_t words = chpl.u8(i + 8);
                const View w = chpl.sub(i + 9, words);
                t.chapters.push_back({static_cast<double>(chpl.u64(i)) / 1e7, w.p ? clean(std::string(reinterpret_cast<const char*>(w.p), w.n)) : std::string()});
                i += 9 + words;
            }
        }
        return;
    }
}

// The oldest MP3 tags: the last 128 bytes, 30 letters each
void read_id3v1(std::ifstream& f, std::uint64_t size, Tags& t)
{
    Bytes end(128);
    if (size < end.size()) return;
    f.clear();
    f.seekg(static_cast<std::streamoff>(size - end.size()));
    if (!f.read(reinterpret_cast<char*>(end.data()), 128) || std::memcmp(end.data(), "TAG", 3) != 0) return;
    const auto text = [&](std::size_t at) {
        std::string s;
        for (std::size_t i = at; i < at + 30 && end[i]; ++i) put(s, end[i]);
        return clean(s);
    };
    if (t.title.empty()) t.title = text(3);
    if (t.album.empty()) t.album = text(63);
    name_author(t, By::artist, text(33));
}

// What Windows itself reads, for the kinds of file we don't
void ask_windows(const std::filesystem::path& file, Tags& t)
{
    Microsoft::WRL::ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreFromParsingName(file.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&store)))) return;
    const auto get = [&](const PROPERTYKEY& key) {
        PROPVARIANT v;
        PropVariantInit(&v);
        std::string out;
        wchar_t words[1024]{};
        if (SUCCEEDED(store->GetValue(key, &v)) && v.vt != VT_EMPTY && SUCCEEDED(PropVariantToString(v, words, 1024))) {
            char narrow[4096]{};
            WideCharToMultiByte(CP_UTF8, 0, words, -1, narrow, sizeof narrow - 1, nullptr, nullptr);
            out = clean(narrow);
        }
        PropVariantClear(&v);
        return out;
    };
    if (t.title.empty()) t.title = get(PKEY_Title);
    if (t.album.empty()) t.album = get(PKEY_Music_AlbumTitle);
    name_author(t, By::album_artist, get(PKEY_Music_AlbumArtist));
    name_author(t, By::artist, get(PKEY_Music_Artist));
    name_author(t, By::text_writer, get(PKEY_Media_Writer));
    name_author(t, By::composer, get(PKEY_Music_Composer));
}

} // namespace

void name_author(Tags& t, By where, std::string who)
{
    if (where >= t.by || who.empty()) return;
    for (const char* nobody : {"unknown", "unknown artist", "unknown author", "various", "various artists", "various authors", "audible", "audible studios", "audiobook", "audiobooks", "artist", "author", "n/a", "none"})
        if (same_word(who, nobody)) return;
    t.by = where;
    t.author = std::move(who);
}

Tags read_tags(const std::filesystem::path& file)
{
    Tags t;
    std::error_code err;
    const auto size = std::filesystem::file_size(file, err);
    std::ifstream f(file, std::ios::binary);
    if (err || !f) return t;
    char head[8]{};
    f.read(head, 8);
    f.clear();
    if (std::memcmp(head, "ID3", 3) == 0) read_id3(f, size, t);
    else if (std::memcmp(head + 4, "ftyp", 4) == 0) read_mp4(f, size, t);
    if (t.author.empty() && std::memcmp(head + 4, "ftyp", 4) != 0) read_id3v1(f, size, t);
    if (t.author.empty() || t.title.empty()) ask_windows(file, t);
    std::stable_sort(t.chapters.begin(), t.chapters.end(), [](const Chapter& a, const Chapter& b) { return a.start < b.start; });
    return t;
}

} // namespace abvi
