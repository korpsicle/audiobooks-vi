// abplay: the player without the game, for trying books and speeds. Not part of the mod.
//   abplay list <folder>                          the books in it, with chapters
//   abplay play <file or folder> [speed]          keys are shown; goes on where it was
//   abplay covers <folder> <out.rgba>            every book's picture and our own, 256 wide
//   abplay wav <file> <from s> <length s> <speed> <out.wav>
#include "core/player.hpp"

#include <windows.h>
#include <conio.h>
#include <shellapi.h>

#include <cmath>
#include <cstdio>
#include <fstream>

using namespace abvi;
namespace fs = std::filesystem;

static std::string clock_text(double s)
{
    char t[32];
    const int n = static_cast<int>(s);
    std::snprintf(t, sizeof t, "%d:%02d:%02d", n / 3600, n / 60 % 60, n % 60);
    return t;
}

static std::vector<Book> books_at(const fs::path& p)
{
    if (fs::is_directory(p)) return find_books(p);
    const Tags t = read_tags(p);
    Book b;
    b.id = utf8(p.filename());
    b.title = t.title.empty() ? utf8(p.stem()) : t.title;
    b.author = t.author;
    b.files.push_back({p, fs::file_size(p), b.title, t.chapters});
    return {b};
}

static int list(const fs::path& folder)
{
    for (const auto& b : find_books(folder)) {
        std::size_t chapters = 0;
        for (const auto& f : b.files) chapters += f.chapters.size();
        std::printf("%s | %s | %zu file(s), %zu chapter(s), %s\n    %s\n", b.title.c_str(), b.author.c_str(), b.files.size(), chapters, b.cover.size ? "cover" : "no cover", b.id.c_str());
    }
    return 0;
}

static int wav(const fs::path& in, double from, double length, int speed, const fs::path& to)
{
    MediaSession media;
    Engine e;
    std::string why;
    e.set_speed(speed);
    if (!e.open(books_at(in).at(0), {0, from}, why)) { std::printf("%s\n", why.c_str()); return 1; }
    std::vector<float> all(static_cast<std::size_t>(length * e.rate()) * 2);
    const std::size_t n = e.render(all.data(), all.size() / 2, why);
    std::vector<std::int16_t> pcm(n * 2);
    for (std::size_t i = 0; i < pcm.size(); ++i) pcm[i] = static_cast<std::int16_t>(std::lround(std::clamp(all[i], -1.0f, 1.0f) * 32767));
    std::ofstream f(to, std::ios::binary);
    const auto put = [&](std::uint32_t v, int bytes) { f.write(reinterpret_cast<const char*>(&v), bytes); };
    const auto size = static_cast<std::uint32_t>(pcm.size() * 2), rate = static_cast<std::uint32_t>(e.rate());
    f.write("RIFF", 4); put(36 + size, 4); f.write("WAVEfmt ", 8); put(16, 4); put(1, 2); put(2, 2); put(rate, 4); put(rate * 4, 4); put(4, 2); put(16, 2);
    f.write("data", 4); put(size, 4);
    f.write(reinterpret_cast<const char*>(pcm.data()), size);
    return f ? 0 : 1;
}

static int play(const fs::path& in, int speed)
{
    auto books = books_at(in);
    if (books.empty()) { std::printf("no books there\n"); return 1; }
    std::size_t which = 0;
    if (books.size() > 1) {
        for (std::size_t i = 0; i < books.size(); ++i) std::printf("%2zu  %s\n", i + 1, books[i].title.c_str());
        std::printf("Number: ");
        if (scanf_s("%zu", &which) != 1 || which < 1 || which > books.size()) return 1;
        --which;
    }
    wchar_t self[2048];
    GetModuleFileNameW(nullptr, self, 2048);
    std::printf("%s\nspace pause | left/right 30 s | up/down speed | PgUp/PgDn chapter | q quit\n", books[which].title.c_str());
    Player p(fs::path(self).parent_path() / L"abplay-places.txt");
    p.load(books[which]);
    if (speed > 0) p.set_speed(speed);
    p.play();
    bool held = false;
    for (int errors = 0;;) {
        while (_kbhit()) {
            const int k = _getch();
            if (k == 'q') { std::printf("\n"); return 0; }
            if (k == ' ') { held = !held; held ? p.hold() : p.play(); }
            if (k == 0 || k == 224) switch (_getch()) {
                case 75: p.skip(-30); break;
                case 77: p.skip(30); break;
                case 72: p.step_speed(1); break;
                case 80: p.step_speed(-1); break;
                case 73: p.chapter(1); break;
                case 81: p.chapter(-1); break;
            }
        }
        const auto s = p.status();
        if (s.errors != errors) { std::printf("\n%s\n", s.error.c_str()); return 1; }
        std::printf("\r%s / %s  %d.%dx  %-40.40s %s", clock_text(s.place.seconds).c_str(), clock_text(s.file_seconds).c_str(), s.speed / 10, s.speed % 10,
                    (s.chapter.empty() ? s.file_title : s.chapter).c_str(), !s.loaded ? "opening " : s.finished ? "finished" : s.playing ? "        " : "paused  ");
        std::fflush(stdout);
        Sleep(100);
    }
}

int main()
{
    SetConsoleOutputCP(CP_UTF8);
    int n = 0;
    wchar_t** a = CommandLineToArgvW(GetCommandLineW(), &n);
    const auto speed = [&](int i) { return i < n ? static_cast<int>(std::lround(_wtof(a[i]) * 10)) : 0; };
    try {
        if (n == 3 && !wcscmp(a[1], L"list")) return list(a[2]);
        if (n >= 3 && !wcscmp(a[1], L"play")) return play(a[2], speed(3));
        if (n == 7 && !wcscmp(a[1], L"wav")) return wav(a[2], _wtof(a[3]), _wtof(a[4]), speed(5), a[6]);
    } catch (const std::exception& e) { std::printf("%s\n", e.what()); return 1; }
    if (n == 4 && !wcscmp(a[1], L"covers")) { // raw RGBA, one under the other
        MediaSession media;
        std::ofstream out(a[3], std::ios::binary);
        auto books = find_books(a[2]);
        books.push_back({}); // no cover: ours
        for (const auto& b : books) {
            const auto p = picture_of(b);
            out.write(reinterpret_cast<const char*>(p->rgba.data()), static_cast<std::streamsize>(p->rgba.size()));
        }
        return 0;
    }
    std::printf("abplay list <folder>\nabplay play <file or folder> [speed]\nabplay wav <file> <from s> <length s> <speed> <out.wav>\n");
    return 1;
}
