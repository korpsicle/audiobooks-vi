// The saved places: one text file, a line a book. Written to a second file and swapped in, with the last good one kept.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace abvi {

struct SavedPlace {
    int file = 0;             // which file of the book
    std::string file_name;    // and its name, in case others were added
    std::uint64_t size = 0;   // and its size: another file isn't resumed at a wrong place
    double seconds = 0;
    int speed = 10;           // tenths. One for all books: the last played one's counts
    bool finished = false;
};

class State {
public:
    explicit State(std::filesystem::path file) : file_(std::move(file)) {}

    // False if there's nothing good to read; it's empty then.
    bool load();
    bool save() const;

    std::map<std::string, SavedPlace> books; // by Book::id
    std::string current;                     // the book that was last played

private:
    std::filesystem::path file_;
    bool read(const std::filesystem::path& from);
};

} // namespace abvi
