// What an audio file says about itself: names, chapters, and where its cover picture is. ID3v2 (MP3) and MP4 (m4b, m4a) by ourselves, names in other
// kinds (flac, wma, wav, old MP3 tags) through Windows. Reads, never writes.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace abvi {

struct Chapter {
    double start = 0; // seconds in the file
    std::string title;
};
struct Cover {
    std::uint64_t at = 0, size = 0; // in the file; size 0: none
};
// Where an author can be named, best first. The album's artist comes before the file's: audiobooks often have the reader in the latter too.
enum class By { author, album_artist, artist, text_writer, first_artist, composer, nobody };
struct Tags {
    std::string title, album, author; // UTF-8
    By by = By::nobody; // where the author was found
    int track = 0;
    std::vector<Chapter> chapters;
    Cover cover;
};

// Keeps the best one named, and leaves out words that name nobody ("Unknown artist").
void name_author(Tags& t, By where, std::string who);
Tags read_tags(const std::filesystem::path& file);

} // namespace abvi
