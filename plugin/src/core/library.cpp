#include "core/library.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <map>

namespace abvi {
namespace {

namespace fs = std::filesystem;
constexpr std::uint64_t whole_book = 30u << 20; // an untagged file over this is a book by itself, not a chapter

std::wstring lower(std::wstring s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return s;
}
// "Part 1" and "Part 2" are the same but for this
std::wstring without_digits(const fs::path& p)
{
    std::wstring s = lower(p.stem().wstring());
    s.erase(std::remove_if(s.begin(), s.end(), [](wchar_t c) { return iswdigit(c) || c == L' '; }), s.end());
    return s;
}
struct Found {
    fs::path path;
    std::uint64_t size;
    Tags tags;
};

Book make_book(const fs::path& root, const fs::path& id, std::vector<Found> parts)
{
    std::stable_sort(parts.begin(), parts.end(), [](const Found& a, const Found& b) { return StrCmpLogicalW(a.path.filename().c_str(), b.path.filename().c_str()) < 0; });
    Book b;
    std::string name = utf8(fs::relative(id, root));
    b.id = std::move(name);
    const Tags& first = parts.front().tags;
    By by = By::nobody; // the best of all parts
    for (const auto& p : parts) if (p.tags.by < by) { by = p.tags.by; b.author = p.tags.author; }
    b.title = parts.size() == 1 && !first.title.empty() ? first.title : first.album;
    if (b.title.empty()) b.title = utf8(fs::is_directory(id) ? id.filename() : id.stem());
    for (auto& p : parts) {
        if (b.cover.size == 0 && p.tags.cover.size) { b.cover = p.tags.cover; b.cover_file = p.path; }
        std::string title = p.tags.title.empty() ? utf8(p.path.stem()) : std::move(p.tags.title);
        b.files.push_back({p.path, p.size, std::move(title), std::move(p.tags.chapters)});
    }
    return b;
}

} // namespace

std::string utf8(const fs::path& p)
{
    const auto s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

bool playable_name(const fs::path& p)
{
    static const wchar_t* const kinds[] = {L".mp3", L".m4b", L".m4a", L".mp4", L".aac", L".flac", L".wav", L".wma"};
    const auto kind = lower(p.extension().wstring());
    return std::any_of(std::begin(kinds), std::end(kinds), [&](const wchar_t* k) { return kind == k; });
}

std::vector<Book> find_books(const fs::path& folder)
{
    std::map<fs::path, std::vector<Found>> folders;
    std::error_code err;
    const auto look = [&](const fs::directory_entry& e) {
        std::error_code bad;
        if (e.is_regular_file(bad) && playable_name(e.path())) folders[e.path().parent_path()].push_back({e.path(), e.file_size(bad), read_tags(e.path())});
    };
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, err), end; !err && it != end; it.increment(err)) look(*it);

    std::vector<Book> books;
    for (auto& [dir, files] : folders) {
        std::map<std::wstring, std::vector<Found>> groups;
        for (auto& f : files) {
            const auto kind = lower(f.path.extension().wstring());
            const bool alone = dir == folder || (f.tags.album.empty() && f.size > whole_book);
            std::wstring key = alone ? L"file " + f.path.filename().wstring() : L"album " + std::wstring(f.tags.album.begin(), f.tags.album.end());
            // A series of m4b books can share an album: parts of one book also have the same name but for the number.
            if (!alone && kind == L".m4b") key += L"\n" + without_digits(f.path);
            groups[key].push_back(std::move(f));
        }
        for (auto& [key, parts] : groups) {
            // The folder is the book's name if all of it is one book. Else that of its first file, which stays the same when others are added.
            const auto first = std::min_element(parts.begin(), parts.end(), [](const Found& a, const Found& b) { return StrCmpLogicalW(a.path.c_str(), b.path.c_str()) < 0; })->path;
            const bool all = groups.size() == 1 && parts.size() > 1;
            books.push_back(make_book(folder, all ? dir : first, std::move(parts)));
        }
    }
    std::stable_sort(books.begin(), books.end(), [](const Book& a, const Book& b) {
        return StrCmpLogicalW(fs::path(std::u8string(a.id.begin(), a.id.end())).c_str(), fs::path(std::u8string(b.id.begin(), b.id.end())).c_str()) < 0;
    });
    return books;
}

} // namespace abvi
