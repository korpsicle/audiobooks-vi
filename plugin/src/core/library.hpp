// The books in a folder: which files make a book, in what order, and what it's called. Reads, never writes.
#pragma once

#include "core/tags.hpp"

namespace abvi {

struct BookFile {
    std::filesystem::path path;
    std::uint64_t size = 0;
    std::string title;             // of this part
    std::vector<Chapter> chapters; // in this file
};
struct Book {
    std::string id; // its place in the library, with /: how its saved place is found again
    std::string title, author;
    std::vector<BookFile> files;
    std::filesystem::path cover_file;
    Cover cover;
};

std::string utf8(const std::filesystem::path& p);
bool playable_name(const std::filesystem::path& p);

// Each file by itself, or all of a folder that belong together: the same album, or without albums many short files.
std::vector<Book> find_books(const std::filesystem::path& folder);

} // namespace abvi
