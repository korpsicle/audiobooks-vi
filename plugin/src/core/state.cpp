#include "core/state.hpp"

#include <windows.h>

#include <charconv>
#include <cmath>
#include <vector>

namespace abvi {
namespace {

constexpr const char* head = "audiobooks-vi places 1";

std::vector<std::string> split(const std::string& s, char by)
{
    std::vector<std::string> parts;
    std::size_t from = 0;
    for (std::size_t at; (at = s.find(by, from)) != std::string::npos; from = at + 1) parts.push_back(s.substr(from, at - from));
    parts.push_back(s.substr(from));
    return parts;
}
template <class T> bool number(const std::string& s, T& to)
{
    const auto r = std::from_chars(s.data(), s.data() + s.size(), to);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
}
bool plain(const std::string& s) { return s.find_first_of("\t\r\n") == std::string::npos; }

std::filesystem::path beside(std::filesystem::path p, const wchar_t* more) { p += more; return p; }

} // namespace

bool State::load()
{
    if (read(file_) || read(beside(file_, L".bak"))) return true;
    books.clear();
    current.clear();
    return false;
}

bool State::read(const std::filesystem::path& from)
{
    const HANDLE h = CreateFileW(from.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    std::string text;
    DWORD got = 0;
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart < (16 << 20);
    if (ok) {
        text.resize(static_cast<std::size_t>(size.QuadPart));
        ok = ReadFile(h, text.data(), static_cast<DWORD>(text.size()), &got, nullptr) && got == text.size();
    }
    CloseHandle(h);
    const auto lines = split(text, '\n');
    // The last line counts the others: a file that was cut off doesn't pass.
    if (!ok || lines.size() < 3 || lines[0] != head || lines[lines.size() - 2] != "end " + std::to_string(lines.size() - 3) || !lines.back().empty()) return false;
    std::map<std::string, SavedPlace> found;
    std::string now;
    for (std::size_t i = 1; i + 2 < lines.size(); ++i) {
        const auto p = split(lines[i], '\t');
        if (p[0] == "current" && p.size() == 2) { now = p[1]; continue; }
        SavedPlace s;
        int finished = 0;
        if (p[0] != "book" || p.size() != 8 || !number(p[2], s.file) || !number(p[4], s.size) || !number(p[5], s.seconds) || !number(p[6], s.speed) ||
            !number(p[7], finished) || s.file < 0 || !std::isfinite(s.seconds) || s.seconds < 0 || s.speed < 1 || s.speed > 30)
            return false;
        s.file_name = p[3];
        s.finished = finished != 0;
        found[p[1]] = std::move(s);
    }
    books = std::move(found);
    current = std::move(now);
    return true;
}

bool State::save() const
{
    std::string text = std::string(head) + "\n";
    std::size_t lines = 0;
    if (!current.empty() && plain(current)) { text += "current\t" + current + "\n"; ++lines; }
    for (const auto& [id, s] : books) {
        if (!plain(id) || !plain(s.file_name)) continue;
        char seconds[40];
        const auto end = std::to_chars(seconds, seconds + sizeof seconds, s.seconds, std::chars_format::fixed, 3).ptr;
        text += "book\t" + id + "\t" + std::to_string(s.file) + "\t" + s.file_name + "\t" + std::to_string(s.size) + "\t" + std::string(seconds, end) + "\t" +
                std::to_string(s.speed) + "\t" + (s.finished ? "1" : "0") + "\n";
        ++lines;
    }
    text += "end " + std::to_string(lines) + "\n";

    const auto fresh = beside(file_, L".new"), old = beside(file_, L".bak");
    const HANDLE h = CreateFileW(fresh.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool ok = WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &put, nullptr) && put == text.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) return false;
    // A damaged file never takes the good one's place as the backup.
    State check(file_);
    if (check.read(file_) && !MoveFileExW(file_.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
    return MoveFileExW(fresh.c_str(), file_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

} // namespace abvi
