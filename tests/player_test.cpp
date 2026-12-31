// The player's parts on made-up books: opening, finding a place, speeds, tags, saved places. Needs ffmpeg to make the books (without it: skipped, and said so).
// Each book is a tone that rises 5 Hz a second from 300 Hz, so its pitch tells the time in the book, at any speed.
#include "core/controls.hpp"
#include "core/player.hpp"
#include "core/settings.hpp"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <thread>

using namespace abvi;
namespace fs = std::filesystem;

static int passed, failed;
static void check(bool ok, const std::string& what)
{
    static std::mutex one;
    std::lock_guard g(one);
    ok ? ++passed : ++failed;
    if (!ok) std::printf("FAILED: %s\n", what.c_str());
}

// Where in the book this piece was, by its pitch
static double heard(const std::vector<float>& s, int rate)
{
    std::size_t first = 0, last = 0;
    int waves = 0;
    bool low = false; // only real waves: the padding before a file's first sound has tiny ones
    for (std::size_t i = 1; i < s.size() / 2; ++i) {
        if (s[i * 2] < -0.1f) low = true;
        if (low && s[i * 2] >= 0) { low = false; if (!first) first = i; else ++waves; last = i; }
    }
    return waves ? (waves * static_cast<double>(rate) / static_cast<double>(last - first) - 300) / 5 : -1;
}
static std::vector<float> hear(Engine& e, double seconds)
{
    std::string why;
    std::vector<float> s(static_cast<std::size_t>(seconds * e.rate()) * 2);
    s.resize(e.render(s.data(), s.size() / 2, why) * 2);
    return s;
}
static void write(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }
static int run(const std::wstring& line) { return _wsystem((L"\"" + line + L"\"").c_str()); }

static void saved_places(const fs::path& dir)
{
    const auto file = dir / "places.txt";
    State a(file);
    check(!a.load(), "no file: nothing is loaded");
    a.books["one/\xC3\xA9"] = {2, "part 3.mp3", 123456789012ull, 45678.125, 17, false};
    a.books["two"] = {0, "two.m4b", 5, 0, 30, true};
    a.current = "two";
    check(a.save(), "places are saved");
    State b(file);
    check(b.load() && b.books.size() == 2 && b.current == "two", "and loaded");
    const auto& s = b.books["one/\xC3\xA9"];
    check(s.file == 2 && s.file_name == "part 3.mp3" && s.size == 123456789012ull && s.seconds == 45678.125 && s.speed == 17 && !s.finished, "exactly as they were");
    check(b.books["two"].finished, "a finished book stays finished");
    b.books["two"].speed = 5;
    check(b.save(), "saved again");
    write(file, "audiobooks-vi places 1\nbook\tone"); // cut off, as by a crash
    State c(file);
    check(c.load() && c.books["two"].speed == 30, "a damaged file: the backup is used");
    check(c.save(), "saved over the damaged one");
    write(file, "");
    check(c.load() && c.books.size() == 2, "a damaged file never becomes the backup");
}

static void one_book(const Book& book, const char* name)
{
    std::string why;
    Engine e;
    const bool opened = e.open(book, {}, why);
    check(opened, std::string(name) + " opens: " + why);
    if (!opened) return;
    check(std::fabs(e.file_seconds() - 600) < 0.2, std::string(name) + " length");
    for (const double at : {0.0, 1.0, 123.4, 300.0, 431.7, 597.0}) {
        check(e.go({0, at}, why), "goes there");
        const double t = heard(hear(e, 0.5), e.rate());
        check(std::fabs(t - (at + 0.25)) < 0.3, std::string(name) + " at " + std::to_string(at) + " plays " + std::to_string(t));
    }
    for (int speed = 1; speed <= 30; ++speed) {
        e.set_speed(speed);
        e.go({0, 200}, why);
        const double seconds = 4;
        hear(e, seconds);
        const Place p = e.place();
        const std::string which = std::string(name) + " at speed " + std::to_string(speed);
        check(std::fabs(p.seconds - (200 + seconds * speed / 10)) < 0.1, which + ": place " + std::to_string(p.seconds));
        const double t = heard(hear(e, 0.3), e.rate()); // the pitch stays, and is that of the place it says
        check(std::fabs(t - (p.seconds + 0.15 * speed / 10)) < 0.4, which + ": plays " + std::to_string(t) + " at " + std::to_string(p.seconds));
        // Kept, and opened again as after a restart
        Engine again;
        again.set_speed(10);
        check(again.open(book, p, why), "opens again");
        const double back = heard(hear(again, 0.5), again.rate());
        check(std::fabs(back - (p.seconds + 0.25)) < 0.3, which + ": resumes at " + std::to_string(back) + " for " + std::to_string(p.seconds));
    }
    e.set_speed(0);
    check(hear(e, 0.1).empty(), "0 is a pause");
    e.set_speed(30);
    e.go({0, 590}, why);
    const auto rest = hear(e, 20);
    check(e.finished() && std::fabs(rest.size() / 2.0 / e.rate() - 10 / 3.0) < 0.2, std::string(name) + " ends when it's out: " + std::to_string(rest.size() / 2.0 / e.rate()));
}

// These tests use the real sound output: always muted, as somebody may be listening to something.
struct QuietPlayer : Player {
    explicit QuietPlayer(const std::filesystem::path& state) : Player(state) { set_volume(0); }
};

// The real output, at volume 0: what's kept is what was heard, and it goes on there.
static void speakers(const Book& book, const fs::path& dir)
{
    using namespace std::chrono_literals;
    const auto file = dir / "heard.txt";
    const auto until = [](auto&& ok) { for (int i = 0; i < 300 && !ok(); ++i) std::this_thread::sleep_for(10ms); return ok(); };
    Place left;
    {
        QuietPlayer p(file);
        p.load(book);
        check(until([&] { return p.status().loaded; }), "the player opens a book");
        check(!p.status().playing, "and waits");
        p.go({0, 100});
        p.set_speed(20);
        p.play();
        if (!until([&] { return p.status().place.seconds > 100.2; })) { std::printf("no sound output here: the speakers weren't tried\n"); return; }
        const double a = p.status().place.seconds;
        std::this_thread::sleep_for(1500ms);
        const double went = p.status().place.seconds - a;
        check(went > 2.5 && went < 3.5, "1.5 s at 2.0x is 3 s of the book: " + std::to_string(went));
        p.set_speed(0);
        check(until([&] { return !p.status().playing; }), "0 pauses");
        std::this_thread::sleep_for(100ms);
        const double held = p.status().place.seconds;
        std::this_thread::sleep_for(300ms);
        check(p.status().place.seconds == held, "and stays there");
        p.step_speed(5);
        p.chapter(1);
        check(until([&] { return p.status().chapter_index == 1 && p.status().place.seconds > 200.2; }), "the next chapter plays");
        p.skip(-30);
        check(until([&] { const double t = p.status().place.seconds; return t > 170 && t < 172; }), "30 s back");
        p.hold();
        check(until([&] { return !p.status().playing; }), "held");
        left = p.status().place;
    } // closed, as when the game quits
    {
        QuietPlayer p(file);
        p.load(book);
        check(until([&] { return p.status().loaded; }), "opens again");
        check(std::fabs(p.status().place.seconds - left.seconds) < 0.01 && p.status().speed == 5, "at the same place and speed: " + std::to_string(p.status().place.seconds - left.seconds));
        p.set_speed(10);
        p.play_for(0.5);
        check(until([&] { return p.status().playing; }), "asked for half a second: plays");
        std::this_thread::sleep_for(900ms);
        check(!p.status().playing && p.status().place.seconds < left.seconds + 1, "and falls silent by itself");
        for (int i = 0; i < 5; ++i) { p.play_for(0.5); std::this_thread::sleep_for(200ms); }
        check(p.status().playing, "asked again and again: goes on");
        p.hold();
        check(until([&] { return !p.status().playing; }), "held at once");
        left = p.status().place;
        p.load_library(dir / "nothing here");
        check(until([&] { return p.status().books == 0; }) && p.status().loaded, "an empty library is said, and changes nothing");
        p.load_library(dir / "books");
        check(until([&] { return p.status().books == 4; }), "a library is found");
        check(until([&] { return p.status().book == book.id && std::fabs(p.status().place.seconds - left.seconds) < 0.01; }), "with the last book, where it was");
        Book gone = book;
        gone.files[0].path += "x";
        p.load(gone);
        check(until([&] { return p.status().errors == 1; }) && !p.status().loaded, "a file that's gone is an error, not a crash");
    }
    State s(file);
    check(s.load() && std::fabs(s.books[book.id].seconds - left.seconds) < 0.01, "a missing file leaves the saved place alone");
}

// The game's radio, played by a thread here: silent for the speakers. The place moves only while it takes the sound.
static void game_radio(const Book& book, const fs::path& dir)
{
    using namespace std::chrono_literals;
    Feed feed;
    std::atomic<bool> on{false}, done{false};
    std::mutex one;
    std::vector<float> got;
    std::thread game([&] {
        const auto start = std::chrono::steady_clock::now();
        for (int block = 0; !done; ++block) {
            std::this_thread::sleep_until(start + block * std::chrono::microseconds(5333));
            std::vector<float> l(256), r(256);
            if (!on || !feed.add(l.data(), r.data(), 256)) continue;
            std::lock_guard g(one);
            for (int i = 0; i < 256; ++i) { got.push_back(l[i]); got.push_back(r[i]); }
        }
    });
    {
        Player p(dir / "radio.txt", &feed);
        p.set_volume(0); // also if it wrongly went to Windows
        const auto until = [&](auto&& ok) { for (int i = 0; i < 300 && !ok(p.status()); ++i) std::this_thread::sleep_for(10ms); return ok(p.status()); };
        using S = const Player::Status&;
        p.load(book);
        p.go({0, 100});
        p.play();
        std::this_thread::sleep_for(2500ms);
        check(p.status().way == Player::Way::none && p.status().place.seconds == 100, "a radio that's off from the start: it waits");
        feed.wanted(true);
        check(until([](S s) { return s.way == Player::Way::windows; }), "on, but it takes nothing: Windows");
        on = true;
        check(until([](S s) { return s.playing && s.way == Player::Way::game && s.place.seconds > 100.3; }), "the game's radio takes the book");
        const double a = p.status().place.seconds;
        std::this_thread::sleep_for(1500ms);
        const double went = p.status().place.seconds - a;
        check(went > 1.3 && went < 1.7, "as fast as it's heard: " + std::to_string(went));
        double pitch;
        {
            std::lock_guard g(one);
            const std::vector<float> last(got.end() - 9600 * 2, got.end());
            pitch = heard(last, Feed::rate);
        }
        const double now = p.status().place.seconds;
        check(std::fabs(pitch - now) < 0.5, "and what's heard is the place that's kept: " + std::to_string(pitch) + ", " + std::to_string(now));
        on = false; // the radio is switched off
        std::this_thread::sleep_for(400ms);
        const double off = p.status().place.seconds;
        std::this_thread::sleep_for(2500ms);
        check(p.status().place.seconds == off && p.status().way == Player::Way::game, "off: it waits, and doesn't move to Windows");
        on = true;
        check(until([&](S s) { return s.place.seconds > off + 0.2; }) && p.status().place.seconds < off + 1, "on: goes on where it was");
        p.skip(-30);
        check(until([&](S s) { return s.place.seconds < off - 25; }), "30 s back");
        p.hold();
        check(until([](S s) { return !s.playing; }), "held");
    }
    done = true;
    game.join();
}

// The wheel's buttons on a small library
static void choosing(const fs::path& dir)
{
    using namespace std::chrono_literals;
    QuietPlayer p(dir / "choosing.txt");
    const auto until = [&](auto&& ok) { for (int i = 0; i < 300 && !ok(p.status()); ++i) std::this_thread::sleep_for(10ms); return ok(p.status()); };
    const auto push = [&](const char* b) { press(p, p.status(), b); };
    using S = const Player::Status&;
    p.load_library(dir / "books");
    check(until([](S s) { return s.loaded && s.books == 4; }), "the library opens");
    const auto first = p.status().book;
    p.list(7, -1);
    check(until([](S s) { return s.listing && s.listing->asked == 7; }) && p.status().listing->author == -1 && !p.status().listing->rows.empty(), "the page of authors");
    int found = 0;
    std::pair<int, int> other{-1, -1};
    const int authors = static_cast<int>(p.status().listing->rows.size());
    for (int a = 0; a < authors; ++a) {
        p.list(10 + a, a);
        until([&](S s) { return s.listing->asked == 10 + a; });
        const auto page = p.status().listing;
        found += static_cast<int>(page->rows.size());
        for (int b = 0; b < static_cast<int>(page->rows.size()); ++b) if (page->rows[static_cast<std::size_t>(b)].note != "Current") other = {a, b};
    }
    check(found == 4 && other.first >= 0, "every book is under an author");
    p.pick(other.first, other.second);
    check(until([&](S s) { return s.loaded && s.book != first; }), "picked from the list");
    p.pick(99, 0);
    p.browse(Player::Browse::start);
    until([](S s) { return s.browsing; });
    for (int i = 0; i < 4 && p.status().book != first; ++i) { p.browse(Player::Browse::start); p.browse(Player::Browse::book, 1); p.browse(Player::Browse::pick); std::this_thread::sleep_for(300ms); }
    check(until([&](S s) { return s.loaded && !s.browsing && s.book == first; }), "and back to the first");
    push("up");
    check(until([](S s) { return s.speed == 11; }), "up is faster");
    push("down");
    check(until([](S s) { return s.speed == 10; }), "down is slower");
    push("pick");
    check(until([](S s) { return s.browsing; }) && p.status().shown == p.status().title, "browsing starts at this book");
    const auto from = p.status().spot;
    const int start = from.book;
    push("up");
    check(until([&](S s) { return s.spot.book != start && s.spot.number == (from.number < from.of ? from.number + 1 : 1); }), "up is the next book");
    push("down");
    check(until([&](S s) { return s.spot.book == start; }), "down is the one before");
    push("up");
    check(until([&](S s) { return s.browsing && s.spot.book != start; }) && p.status().book == first && p.status().speed == 10, "another is shown, this one stays");
    p.browse(Player::Browse::stop);
    check(until([](S s) { return !s.browsing; }) && p.status().book == first, "closed: nothing changes");
    p.set_speed(13);
    check(until([](S s) { return s.speed == 13; }), "a speed");
    for (int i = 0; i < 4 && p.status().title != "Parted"; ++i) {
        const auto was = p.status().book;
        push("pick");
        until([](S s) { return s.browsing; });
        push("down");
        std::this_thread::sleep_for(50ms);
        push("pick");
        check(until([&](S s) { return !s.browsing && s.loaded && s.book != was; }), "picked: the next book");
    }
    check(p.status().speed == 13, "the speed goes along to another book");
    push("right_long");
    check(p.status().files == 3 && until([](S s) { return s.place.file == 1; }), "a long one is the next part");
    push("left_long");
    check(until([](S s) { return s.place.file == 0; }), "and back");
    for (int i = 0; i < 4 && p.status().book != "plain.mp3"; ++i) { push("pick"); until([](S s) { return s.browsing; }); push("down"); std::this_thread::sleep_for(50ms); push("pick"); until([](S s) { return !s.browsing; }); }
    check(until([](S s) { return s.book == "plain.mp3" && s.loaded; }), "the book without chapters");
    push("right_long");
    check(until([](S s) { return std::fabs(s.place.seconds - 300) < 0.1; }), "without chapters a long one is five minutes");
    push("left");
    check(until([](S s) { return std::fabs(s.place.seconds - 270) < 0.1; }), "a short one 30 seconds");
    p.set_speed(0); // paused, and another book: that one plays, as fast as before
    push("pick"); until([](S s) { return s.browsing; }); push("up"); std::this_thread::sleep_for(50ms); push("pick");
    check(until([](S s) { return !s.browsing && s.loaded && s.book != "plain.mp3" && s.speed == 13; }), "from a pause: at the speed before it");
}

int main()
{
    const auto dir = fs::temp_directory_path() / (L"abvi-test-" + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(dir / "books" / "Parts");
    saved_places(dir);
    check(read_settings(dir).books == dir / "books", "books beside the settings, unless told");
    check(fs::exists(dir / "audiobooks-vi.ini") && read_settings(dir).books == dir / "books", "the settings file is made, and says the same");
    write(dir / "audiobooks-vi.ini", "\xEF\xBB\xBF; books = x\r\nbooks = \"C:\\My B\xC3\xB6oks\"\r\nvolume = music\r\n");
    check(read_settings(dir).volume == Follow::music, "the slider to follow");
    check(level(10) == 1 && level(0) == 0 && level(-1) == 1 && level(5) == 0.25f, "sliders as levels");
    check(read_settings(dir).books == fs::path(L"C:\\My B\u00f6oks"), "a folder of the player's own");
    check(read_settings(dir).buttons == Buttons::by_pad, "a file from 0.1.0: buttons by the controller");
    for (const auto b : {Buttons::by_pad, Buttons::xbox, Buttons::playstation}) {
        write(dir / "audiobooks-vi.ini", std::string("buttons = ") + name_of(b) + "\r\n");
        check(read_settings(dir).buttons == b, std::string("buttons as set: ") + name_of(b));
    }
    if (run(L"ffmpeg -version >nul 2>nul") != 0) std::printf("ffmpeg isn't here: the books weren't tried\n");
    else {
        MediaSession media;
        check(media.ok(), "Media Foundation starts");
        write(dir / "about.txt", ";FFMETADATA1\ntitle=The Book\nartist=A. Writer\n[CHAPTER]\nTIMEBASE=1/1000\nSTART=0\nEND=200000\ntitle=One\n"
                                 "[CHAPTER]\nTIMEBASE=1/1000\nSTART=200000\nEND=600000\ntitle=Two \xC3\xA9\n");
        write(dir / "cover.ppm", "P6 2 2 255\n\xDC(P\xDC(P\xDC(P\xDC(P");
        const std::wstring d = dir.wstring(), tone = L"-f lavfi -i \"aevalsrc=0.4*sin(2*PI*(300*t+2.5*t*t)):s=44100:d=600\" ", quiet = L"ffmpeg -v error -y ";
        const std::wstring about = L"-i \"" + d + L"\\about.txt\" ", books = d + L"\\books\\";
        int bad = run(quiet + tone + about + L"-i \"" + d + L"\\cover.ppm\" -map 0 -map 2 -map_metadata 1 -map_chapters 1 -c:v mjpeg -disposition:v attached_pic -ac 1 -b:a 64k \"" + d + L"\\book.m4a\"");
        fs::rename(dir / "book.m4a", dir / "books" / "book.m4b");
        bad += run(quiet + tone + about + L"-map 0 -map_metadata 1 -map_chapters 1 -q:a 6 \"" + books + L"vbr.mp3\"");
        bad += run(quiet + tone + L"-write_xing 0 -b:a 64k -ac 1 -ar 22050 \"" + books + L"plain.mp3\"");
        for (const wchar_t* n : {L"1", L"2", L"10"}) bad += run(quiet + L"-f lavfi -i sine=440:d=3 -metadata album=Parted \"" + books + L"Parts\\Part " + n + L".mp3\"");
        check(bad == 0, "the books are made");

        // Every place an author can be in: the kinds of file we read, and those Windows does
        fs::create_directories(dir / "who");
        const std::wstring who = d + L"\\who\\", blip = L"-f lavfi -i sine=440:d=1 ";
        struct { const wchar_t* args; const char* file; const char* author; By by; } const named[] = {
            {L"-metadata artist=\"W, Reader\" -metadata album_artist=W", "a.mp3", "W", By::album_artist},
            {L"-metadata artist=R -metadata AUTHOR=W", "b.mp3", "W", By::author},
            {L"-metadata composer=W", "c.mp3", "W", By::composer},
            {L"-metadata artist=\"Unknown Artist\" -metadata composer=W", "d.mp3", "W", By::composer},
            {L"-metadata artist=R -metadata album_artist=W", "e.m4a", "W", By::album_artist},
            {L"-metadata composer=W", "f.m4a", "W", By::composer},
            {L"-metadata artist=W -metadata title=T", "g.flac", "W", By::artist},
            {L"-metadata artist=W -metadata title=T", "h.wma", "W", By::artist},
            {L"-id3v2_version 0", "i.mp3", "W", By::artist},
            {L"", "j.mp3", "", By::nobody}};
        for (const auto& n : named) {
            const std::string name = n.file;
            bad += run(quiet + blip + n.args + L" \"" + who + std::wstring(name.begin(), name.end()) + L"\"");
            if (name == "i.mp3") { // ID3v1, which ffmpeg leaves out
                std::string old = "TAG" + std::string(125, '\0');
                old.replace(3, 4, "Song");
                old.replace(33, 1, "W");
                std::ofstream(dir / "who" / name, std::ios::binary | std::ios::app) << old;
            }
            const auto t = read_tags(dir / "who" / name);
            check(t.author == n.author && (t.by == n.by || name == "g.flac"), "author of " + name + ": " + t.author + ", " + std::to_string(static_cast<int>(t.by)));
        }
        const auto found = find_books(dir / "books");
        check(found.size() == 4, "four books: " + std::to_string(found.size()));
        std::vector<std::thread> tries;
        for (const auto& b : found) {
            if (b.id == "book.m4b" || b.id == "vbr.mp3") {
                check(b.title == "The Book" && b.author == "A. Writer", b.id + " title and author: " + b.title + ", " + b.author);
                const auto& c = b.files[0].chapters;
                check(c.size() == 2 && c[1].start == 200 && c[1].title == "Two \xC3\xA9", b.id + " chapters: " + std::to_string(c.size()));
                if (b.id == "book.m4b") check(b.cover.size > 100, "m4b cover");
                if (b.id == "book.m4b") {
                    MediaSession own;
                    auto p = picture_of(b);
                    const auto* mid = p->rgba.data() + (128 * 256 + 128) * 4; // red: 220, 40, 80
                    check(!p->drawn && p->rgba.size() == 256 * 256 * 4 && std::abs(mid[0] - 220) < 12 && std::abs(mid[1] - 40) < 12 && std::abs(mid[2] - 80) < 12 && mid[3] == 255, "its cover in pixels");
                    Book broken = b;
                    broken.cover.size = 50;
                    check(picture_of(broken)->drawn && picture_of(Book{})->drawn, "a broken cover, or none: ours");
                }
            }
            if (b.files.size() == 1) tries.emplace_back([&b] { MediaSession own; one_book(b, b.id.c_str()); });
            else {
                check(b.id == "Parts" && b.title == "Parted" && b.files.size() == 3 && b.files[2].path.stem() == "Part 10", "parts are one book, 2 before 10");
                Engine e;
                std::string why;
                check(e.open(b, {0, 2.5}, why), "parts open");
                double all = 0;
                for (int i = 0; i < 10 && !e.finished(); ++i) all += static_cast<double>(hear(e, 5).size()) / 2 / e.rate();
                check(std::fabs(all - 6.5) < 0.3 && e.place().file == 2, "one part after the other: " + std::to_string(all));
                check(e.go({2, -1}, why) && e.place().file == 1 && e.place().seconds > 1.8, "back past a part's start");
            }
        }
        tries.emplace_back([&] { choosing(dir); });
        for (const auto& b : found) if (b.id == "book.m4b") { tries.emplace_back([&] { speakers(b, dir); }); tries.emplace_back([&] { game_radio(b, dir); }); }
        for (auto& t : tries) t.join();
        write(dir / "bad.mp3", "not sound at all, but long enough to look at for a moment or two");
        write(dir / "bad.m4b", "nor is this one");
        std::string why;
        check(!open_audio(dir / "bad.mp3", why) && !why.empty() && !open_audio(dir / "bad.m4b", why), "damaged files are refused, with a reason");
        check(!open_audio(dir / "x.aax", why) && why.find("protected") != std::string::npos, "Audible files say why");
    }
    std::error_code err;
    fs::remove_all(dir, err);
    std::printf("player: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
