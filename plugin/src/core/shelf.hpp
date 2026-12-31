// The library as it's browsed on the radio wheel: by author, and in the library's own order within one.
// Every book gets one, by the first of these that says something: its tags (By in tags.hpp gives their order), the folder it's in, its file's name,
// "Unknown author".
#pragma once

#include "core/library.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace abvi {

// Case and punctuation don't count: "J.K. Rowling" is "J. K. ROWLING". Letters outside ASCII are kept as they are.
inline std::string sort_name(std::string_view s)
{
    std::string out;
    for (const char c : s) {
        if (c >= 'A' && c <= 'Z') out += static_cast<char>(c + 32);
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 128) out += c;
    }
    return out;
}

// "Written By J. K. Rowling, Narrated By Jim Dale" is by J. K. Rowling.
inline std::string writer(std::string_view tag)
{
    std::string low(tag);
    std::transform(low.begin(), low.end(), low.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    std::size_t from = 0, to = low.size();
    for (const std::string_view start : {"written by ", "author: ", "by "}) if (low.starts_with(start)) { from = start.size(); break; }
    for (const std::string_view reader : {"narrated by", "read by", "narrator:", "performed by"})
        if (const auto at = low.find(reader, from); at != std::string::npos) to = std::min(to, at);
    if (const auto at = low.find(';', from); at != std::string::npos) to = std::min(to, at);
    while (to > from && std::string_view(" ,;/-(&").find(low[to - 1]) != std::string_view::npos) --to;
    while (from < to && low[from] == ' ') ++from;
    return std::string(tag.substr(from, to - from));
}

// The library's first folder, as in Author/Series/Book. One that's only called "Audiobooks" says nothing: then the next.
inline std::string author_folder(std::string_view id)
{
    for (std::size_t from = 0, end; (end = id.find('/', from)) != std::string_view::npos; from = end + 1) {
        const std::string name(id.substr(from, end - from)), key = sort_name(name);
        bool says = !key.empty() && key.find_first_not_of("0123456789") != std::string::npos;
        for (const std::string_view empty : {"audiobooks", "audiobook", "books", "book", "audio", "mp3", "m4b", "downloads", "newfolder", "unknown", "unsorted", "misc", "other"}) says = says && key != empty;
        if (says) return name;
    }
    return {};
}

// "Dune by Frank Herbert [Unabridged].m4b", "Frank Herbert - Dune.m4b"
inline std::string author_in_name(std::string_view id)
{
    if (const auto slash = id.rfind('/'); slash != std::string_view::npos) id.remove_prefix(slash + 1);
    for (const std::string_view kind : {".mp3", ".m4b", ".m4a", ".mp4", ".aac", ".flac", ".wav", ".wma"})
        if (id.size() > kind.size() && sort_name(id.substr(id.size() - kind.size())) == sort_name(kind)) { id.remove_suffix(kind.size()); break; }
    if (const auto by = id.rfind(" by "); by != std::string_view::npos) {
        id.remove_prefix(by + 4);
        return writer(id.substr(0, id.find_first_of("[(")));
    }
    if (const auto dash = id.find(" - "); dash != std::string_view::npos && sort_name(id.substr(0, dash)).find_first_not_of("0123456789") != std::string::npos) return writer(id.substr(0, dash));
    return {};
}

inline std::string author_of(const Book& b)
{
    for (auto name : {writer(b.author), author_folder(b.id), author_in_name(b.id)}) if (!sort_name(name).empty()) return name;
    return "Unknown author";
}

class Shelf {
public:
    struct Spot { int book = -1; std::string group; int number = 0, of = 0; }; // the book's place in `books`, and "number of" within its group

    void fill(const std::vector<Book>& books)
    {
        rows_.clear();
        for (std::size_t i = 0; i < books.size(); ++i) {
            std::string group = author_of(books[i]);
            std::string key = sort_name(group);
            rows_.push_back({static_cast<int>(i), std::move(key), std::move(group)});
        }
        // "Rowling, J.K." goes with "J.K. Rowling", if that's there too
        for (auto& r : rows_) {
            const auto comma = r.group.find(',');
            if (comma == std::string::npos) continue;
            const auto turned = sort_name(r.group.substr(comma + 1) + r.group.substr(0, comma));
            for (const auto& o : rows_) if (o.key == turned) { r.group = o.group; r.key = turned; break; }
        }
        std::stable_sort(rows_.begin(), rows_.end(), [](const Row& a, const Row& b) { return a.key < b.key; });
        at_ = 0;
    }
    void find(int book)
    {
        for (std::size_t i = 0; i < rows_.size(); ++i) if (rows_[i].book == book) at_ = static_cast<int>(i);
    }
    struct Group { std::string name; int first = 0, count = 0; };
    std::vector<Group> groups() const
    {
        std::vector<Group> all;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            if (i == 0 || rows_[i].key != rows_[i - 1].key) all.push_back({rows_[i].group, static_cast<int>(i), 0});
            ++all.back().count;
        }
        return all;
    }
    int book(int row) const { return rows_[static_cast<std::size_t>(row)].book; }

    // Round at the ends
    void step(int by)
    {
        const int n = static_cast<int>(rows_.size());
        if (n) at_ = ((at_ + by) % n + n) % n;
    }
    // To the first book of the next author, or of the one before
    void jump(int by)
    {
        if (rows_.empty()) return;
        const auto same = [&](int a, int b) { return rows_[static_cast<std::size_t>(a)].key == rows_[static_cast<std::size_t>(b)].key; };
        const int n = static_cast<int>(rows_.size());
        if (by > 0) {
            int i = at_;
            while (i < n && same(i, at_)) ++i;
            at_ = i < n ? i : 0;
        } else {
            int i = first(at_) - 1;
            if (i < 0) i = n - 1;
            at_ = first(i);
        }
    }
    Spot now() const
    {
        if (rows_.empty()) return {};
        const auto& r = rows_[static_cast<std::size_t>(at_)];
        const int start = first(at_);
        int end = at_;
        while (end < static_cast<int>(rows_.size()) && rows_[static_cast<std::size_t>(end)].key == r.key) ++end;
        return {r.book, rows_[static_cast<std::size_t>(start)].group, at_ - start + 1, end - start};
    }

private:
    struct Row { int book; std::string key, group; };
    std::vector<Row> rows_;
    int at_ = 0;

    int first(int i) const
    {
        while (i > 0 && rows_[static_cast<std::size_t>(i - 1)].key == rows_[static_cast<std::size_t>(i)].key) --i;
        return i;
    }
};

} // namespace abvi
