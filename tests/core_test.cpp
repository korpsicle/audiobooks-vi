// Tests for src/core, without the game or VISE. Must end "N passed, 0 failed".
#include "core/feed.hpp"
#include "core/lines.hpp"
#include "core/loudness.hpp"
#include "core/shelf.hpp"
#include "core/speed.hpp"
#include "core/station_table.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

static int g_passed = 0, g_failed = 0;
#define CHECK(what) ((what) ? (void)++g_passed : (void)(++g_failed, std::printf("FAILED line %d: %s\n", __LINE__, #what)))

static void speed()
{
    abvi::Speed s;
    CHECK(s.label() == "1.0x");
    s.set(0);
    int steps = 0;
    for (int before = -1; s.tenths() != before; ++steps) { before = s.tenths(); s.step(1); }
    CHECK(steps == 31); // 30 steps from 0 to 3.0, and one that changes nothing
    CHECK(s.label() == "3.0x");

    s.set(17);
    s.pause();
    CHECK(s.paused() && s.label() == "0.0x");
    s.resume();
    CHECK(s.tenths() == 17);

    s.set(1);
    s.step(-1); // stepping down to 0 pauses too
    CHECK(s.paused() && s.resume_tenths() == 1);
    s.step(-1);
    CHECK(s.tenths() == 0);
    s.set(99);
    CHECK(s.tenths() == 30);
}

// A made-up copy of the game's list, with the numbers read from the running game: 22 on the wheel, 119 hidden.
struct FakeRadio {
    struct Station { alignas(8) std::uint8_t bytes[abvi::radio::station_size]{}; alignas(8) std::uint8_t info[0x40 + 12 * 90]{}; };
    alignas(8) std::uint8_t list[0x980]{};
    std::vector<std::unique_ptr<Station>> all;

    void add(std::uint32_t hash, std::uint32_t flags, std::int32_t order, std::uint32_t lists)
    {
        using namespace abvi::radio;
        auto s = std::make_unique<Station>();
        s->info[0] = info_class;
        write(s->info, flags_at, flags);
        write(s->info, hash_at, hash);
        write(s->info, order_at, order);
        write(s->info, lists_at, lists);
        write<void*>(s->bytes, info_ptr_at, s->info);
        const auto n = read<std::uint32_t>(list, count_at);
        write<void*>(list, table_at + n * 8, s->bytes);
        write(list, count_at, n + 1);
        all.push_back(std::move(s));
    }
    FakeRadio()
    {
        for (int i = 1; i <= 22; ++i) add(0x1000u + i, 0xaaaaa000u, i * 1000, i == 13 || i == 22 ? 1 : 7);
        for (int i = 0; i < 119; ++i) add(0x2000u + i, i ? 0xaaaaa010u : 0xaaaaa006u, i ? 1000 : 17000, 1);
        update();
    }
    const std::uint8_t* info(std::uint32_t i) const
    {
        using namespace abvi::radio;
        return read<const std::uint8_t*>(read<const std::uint8_t*>(list, table_at + i * 8), info_ptr_at);
    }
    std::uint32_t hash(std::uint32_t i) const { return abvi::radio::read<std::uint32_t>(info(i), abvi::radio::hash_at); }
    // What the game does each update (0x14245D970, 0x141046100).
    void update()
    {
        using namespace abvi::radio;
        const auto n = read<std::uint32_t>(list, count_at);
        std::uint32_t shown = 0;
        for (std::uint32_t i = 0; i < n; ++i) shown += visible(read<std::uint32_t>(info(i), flags_at));
        if (shown == read<std::uint32_t>(list, on_wheel_at) && !list[rebuild_at]) return;
        auto key = [](const std::uint8_t* station) {
            const auto* d = read<const std::uint8_t*>(station, info_ptr_at);
            const auto f = read<std::uint32_t>(d, flags_at);
            const auto o = read<std::int32_t>(d, order_at);
            return (f & 0xC) == 4 ? o + 100000 : (f & 0x30) == 0x10 ? o + 2000000 : o;
        };
        auto** t = reinterpret_cast<const std::uint8_t**>(list + table_at);
        std::stable_sort(t, t + n, [&](auto* a, auto* b) { return key(a) < key(b); });
        write(list, on_wheel_at, shown);
        list[rebuild_at] = 0;
    }
};

static void station()
{
    using namespace abvi::radio;
    constexpr std::uint32_t ours = 0x5ABB00C5;
    FakeRadio game;
    std::vector<std::uint32_t> stock;
    for (std::uint32_t i = 0; i < 22; ++i) stock.push_back(game.hash(i));

    const Look before = look(game.list, ours);
    CHECK(before.state == State::ready && before.count == 141 && before.on_wheel == 22);
    CHECK(read<std::int32_t>(before.info.data(), order_at) == 22500);
    CHECK(read<std::uint32_t>(before.info.data(), lists_at) == 0); // no tracks, so no stock sound
    CHECK(read<std::uint32_t>(game.info(21), lists_at) == 1); // the one it was copied from keeps its own

    FakeRadio::Station made;
    std::memcpy(made.info, before.info.data(), before.info.size());
    write<void*>(made.bytes, info_ptr_at, made.info);
    CHECK(append(game.list, before, made.bytes));
    CHECK(!append(game.list, before, made.bytes)); // the list has changed since
    game.update();

    bool kept = true;
    for (std::uint32_t i = 0; i < 22; ++i) kept = kept && game.hash(i) == stock[i];
    CHECK(kept); // every stock station where it was
    CHECK(game.hash(22) == ours && read<std::uint32_t>(game.list, on_wheel_at) == 23);
    const Look after = look(game.list, ours);
    CHECK(after.state == State::there && after.place == 22 && after.count == 142);

    FakeRadio empty, changing, strange, full;
    write<std::uint32_t>(empty.list, count_at, 0);
    CHECK(look(empty.list, ours).state == State::not_yet);
    write<std::uint32_t>(changing.list, on_wheel_at, 21);
    CHECK(look(changing.list, ours).state == State::not_yet);
    strange.all[5]->info[0] = 9;
    CHECK(look(strange.list, ours).state == State::not_as_known);
    for (int i = 141; i < 256; ++i) full.add(0x3000u + i, 0xaaaaa010u, 1000, 1);
    CHECK(look(full.list, ours).state == State::not_as_known);
    FakeRadio same;
    const Look late = look(same.list, ours);
    same.add(0x4000, 0xaaaaa010u, 1000, 1);
    CHECK(!append(same.list, late, made.bytes)); // another mod was first
}

// Where our station plays, and the feed the game's sound thread takes from
static void on_the_air()
{
    using namespace abvi::radio;
    std::vector<std::uint8_t> station(station_size), mixer(0x100), mixes(0x820 * 5), a(0x400), b(0x400), c(0x400);
    write<std::int32_t>(station.data(), 0x61C, -1);
    CHECK(on_air(station.data()) == OnAir{}); // nobody listens
    const void* speakers[] = {a.data(), nullptr, b.data(), c.data()};
    write<std::uint32_t>(station.data(), 0x354, 4);
    write<const void*>(station.data(), 0x358, speakers);
    write<std::int32_t>(station.data(), 0x61C, 3);
    write<std::uint32_t>(b.data(), 0x38C, 1);
    CHECK((on_air(station.data()) == OnAir{3, 4, 0, 1})); // starting
    write<std::uint32_t>(c.data(), 0x38C, 2);
    CHECK((on_air(station.data()) == OnAir{3, 4, 1, 1}));
    write<std::int32_t>(station.data(), 0x61C, 99);
    CHECK(on_air(station.data()).slot == -1);

    write<std::uint32_t>(mixer.data(), 0x14, 5);
    write<const void*>(mixer.data(), 0x18, mixes.data());
    auto* two = mixes.data() + 2 * 0x820;
    write<std::int32_t>(two, 0x7D4, 2);
    write<std::uint32_t>(two, 0x7D0, 2);
    CHECK(submix(mixer.data(), 2) == two && plain_stereo(two));
    CHECK(!submix(mixer.data(), 5) && !submix(mixer.data(), -1) && !submix(mixer.data(), 1)); // out of it, or not the one it says
    write<std::uint32_t>(two, 0x7FC, 1);
    CHECK(!plain_stereo(two));
    FakeRadio game;
    CHECK(find(game.list, game.hash(4)) == game.all[4]->bytes && !find(game.list, 0x5ABB00C5));
}

static void feed()
{
    using abvi::Feed;
    Feed f;
    std::vector<float> in(Feed::full * 2), l(256), r(256);
    for (std::size_t i = 0; i < in.size(); ++i) in[i] = i % 2 ? -0.5f : 0.5f;
    CHECK(!f.live() && f.space() == Feed::full && !f.add(l.data(), r.data(), 256));
    CHECK(f.live());
    f.put(in.data(), Feed::full);
    CHECK(f.space() == 0 && !f.add(l.data(), r.data(), 256) && f.waiting() == Feed::full); // held: nothing is taken
    f.run(true);
    for (int i = 0; i < 3; ++i) { std::fill(l.begin(), l.end(), 0.25f); std::fill(r.begin(), r.end(), 0.0f); f.add(l.data(), r.data(), 256); }
    CHECK(l[255] == 0.75f && r[255] == -0.5f); // added to what the game has there, left and right as they were
    CHECK(f.waiting() == Feed::full - 3 * 256);
    f.run(false);
    for (int i = 0; i < 5; ++i) f.add(l.data(), r.data(), 256);
    const auto left = f.waiting();
    CHECK(left > Feed::full - 6 * 256 && !f.add(l.data(), r.data(), 256) && f.waiting() == left); // fades, then waits
    for (int i = 0; i < 8; ++i) { f.empty(); f.put(in.data(), f.space()); } // skipping about while nobody takes it
    CHECK(f.waiting() <= Feed::full);
    f.empty();
    f.run(true);
    CHECK(f.waiting() == 0 && !f.add(l.data(), r.data(), 256) && f.space() == Feed::full);

    // 1 kHz comes out as 1 kHz, as long and as loud, from any rate and in uneven pieces
    for (const int rate : {22050, 32000, 44100, 48000, 96000}) {
        abvi::Resampler to;
        to.set(rate, Feed::rate);
        std::vector<float> all, out;
        for (int at = 0, n = 1; at < rate; at += n, n = n % 997 + 100) {
            n = std::min(n, rate - at);
            std::vector<float> piece(static_cast<std::size_t>(n) * 2);
            for (int i = 0; i < n; ++i) piece[i * 2] = piece[i * 2 + 1] = static_cast<float>(std::sin(2 * 3.14159265358979 * 1000 * (at + i) / rate));
            to.run(piece.data(), static_cast<std::size_t>(n), out);
            all.insert(all.end(), out.begin(), out.end());
        }
        double worst = 0;
        for (std::size_t i = 200; i + 200 < all.size() / 2; ++i) worst = std::max(worst, std::fabs(all[i * 2] - std::sin(2 * 3.14159265358979 * 1000 * static_cast<double>(i) / Feed::rate)));
        CHECK(std::abs(static_cast<int>(all.size() / 2) - Feed::rate) < 60);
        CHECK(worst < 0.01);
    }
}

// A quiet voice comes out at the target, pauses don't change that, and no peak gets past the ceiling
static void pages()
{
    abvi::Listing page{3, -1, 1, "Audio\"books", {{"A \"quoted\" name\n", "2"}, {"Zo\xC3\xAB", ""}}};
    const auto one = abvi::parts(page);
    CHECK(one.size() == 1 && one[0].find(R"("asked":3,"author":-1,"at":1,"title":"Audio\"books","part":1,"of":1,"rows":"A \"quoted\" name \t2\nZo)") != std::string::npos);
    CHECK(one[0].ends_with("Zo\xC3\xAB\\t\\n\"}"));
    page.rows.assign(3000, {"A book with a title of a usual length", "1:02:03"});
    const auto many = abvi::parts(page);
    std::size_t rows = 0;
    bool fits = true;
    for (const auto& m : many) {
        fits = fits && m.size() < 32000;
        for (std::size_t at = 0; (at = m.find("\\n", at)) != std::string::npos; ++at) ++rows;
    }
    CHECK(many.size() > 5 && fits && rows == 3000);
}

static void loudness()
{
    for (const float quiet : {0.02f, 0.04f, 0.1f, 0.6f}) {
        abvi::Loudness l;
        l.new_book();
        std::vector<float> all;
        for (int i = 0; i < abvi::Feed::rate * 20; ++i) {
            const double t = static_cast<double>(i) / abvi::Feed::rate;
            const float v = std::fmod(t, 2) > 1.5 ? 0.0f : quiet * static_cast<float>(std::sin(2 * 3.14159265358979 * 200 * t)) * (i % 48000 < 100 ? 3.0f : 1.0f);
            all.push_back(v);
            all.push_back(v);
        }
        for (std::size_t at = 0; at < all.size(); at += 1000) l.run(all.data() + at, std::min<std::size_t>(1000, all.size() - at) / 2);
        double power = 0;
        float peak = 0;
        for (const float s : all) peak = std::max(peak, std::fabs(s));
        const std::size_t from = 18 * 48000 + 4800; // voice, away from the peaks
        for (std::size_t i = from; i < from + 24000; ++i) power += static_cast<double>(all[i * 2]) * all[i * 2] * 2 / 24000;
        const double is = 10 * std::log10(power) - 0.7;
        if (quiet == 0.02f) CHECK(std::fabs(l.gain_db() - abvi::Loudness::most) < 0.5); // 26 dB short: as far as it goes
        else CHECK(std::fabs(is - abvi::Loudness::target) < 1.5);
        CHECK(peak <= abvi::Loudness::ceiling + 0.001f);
    }
}

static void names()
{
    using namespace abvi::radio;
    constexpr std::uint32_t ours = 0x5ABB00C5;
    alignas(8) std::uint8_t list[0x980]{}, stock[24 * name_size]{}, copy[25 * name_size];
    CHECK(look_names(list, ours).state == State::not_yet);
    for (std::uint32_t i = 0; i < 24; ++i) {
        write(stock, i * name_size, 0x1000u + i);
        write(stock, i * name_size + 4, 0x1000u + i);
        write(stock, i * name_size + 8, 0xA9F0C7E3951A62E2ull + i);
    }
    write<void*>(list, names_ptr_at, stock);
    write<std::uint16_t>(list, names_count_at, 24);
    write<std::uint16_t>(list, names_room_at, 24);
    std::uint8_t before[sizeof stock];
    std::memcpy(before, stock, sizeof stock);

    const Names seen = look_names(list, ours);
    CHECK(seen.state == State::ready && seen.new_size() == sizeof copy);
    CHECK(!add_name(list, seen, nullptr, ours));
    CHECK(add_name(list, seen, copy, ours));
    CHECK(std::memcmp(stock, before, sizeof stock) == 0 && std::memcmp(copy, before, sizeof stock) == 0);
    CHECK(read<void*>(list, names_ptr_at) == copy && read<std::uint16_t>(list, names_count_at) == 25 && read<std::uint16_t>(list, names_room_at) == 25);
    CHECK(read<std::uint32_t>(copy, 24 * name_size) == ours && read<std::uint32_t>(copy, 24 * name_size + 4) == ours);
    CHECK(read<std::uint64_t>(copy, 24 * name_size + 8) == 0 && read<std::uint64_t>(copy, 24 * name_size + 16) == 0);
    CHECK(look_names(list, ours).state == State::there);
    const Names there = look_names(list, ours);
    CHECK(picture_on(there, ours) == 0 && picture_on(seen, ours) == 0 && !set_picture(list, seen, ours, 7) && !set_picture(list, there, 0x5ABB00C6, 7));
    CHECK(set_picture(list, there, ours, 7) && picture_on(there, ours) == 7 && list[rebuild_at] == 1 && std::memcmp(copy, before, sizeof stock) == 0);
    CHECK(!add_name(list, seen, copy, ours)); // the table has changed since
    write<std::uint16_t>(list, names_room_at, 3);
    CHECK(look_names(list, ours).state == State::not_as_known);
}

static void words()
{
    using namespace abvi;
    Player::Status s;
    s.books = 0;
    CHECK(lines(s).song == "No audiobooks found" && lines(s).artist.empty());
    s.loaded = true; s.books = 1; s.files = 1; s.title = "A ~r~ <b> \"Book\""; s.place.seconds = 3 * 3600 + 7 * 60 + 59; s.file_seconds = 36000;
    CHECK(lines(s).song == "3:07:59 of 10:00:00" && lines(s).artist == "A -r- (b) \"Book\"");
    s.files = 12; s.place.file = 2; s.speed = 15;
    CHECK(lines(s).song == "Part 3 of 12  1.5x");
    s.chapter = "The Boy";
    CHECK(lines(s).song == "The Boy  1.5x");
    s.finished = true;
    CHECK(lines(s).song == "Finished");
    s.browsing = true; s.shown = "Dune"; s.spot = {4, "Frank Herbert", 2, 6};
    CHECK(lines(s).song == "Dune" && lines(s).artist == "Frank Herbert  2 of 6");
    CHECK(plain("abc\xC3\xA9xyz", 4) == "abc\xE2\x80\xA6"); // not half a letter
    CHECK(json("a\"b\\c\n") == "\"a\\\"b\\\\c \"");
}

static void shelf()
{
    using namespace abvi;
    CHECK(writer("Written By J. K. Rowling, Narrated By Jim Dale") == "J. K. Rowling" && writer("J.K. Rowling, Narrated By Jim Dale") == "J.K. Rowling");
    CHECK(writer("Byron") == "Byron" && writer("Ann Leckie") == "Ann Leckie" && writer("").empty() && writer("Narrated by X").empty());
    std::vector<Book> books(7);
    const char* const about[][2] = {{"a/1", "Written By J. K. Rowling, Narrated By Jim Dale"}, {"a/2", "Zadie Smith"}, {"a/3", "Rowling, J.K."}, {"b/Old Tapes/x", ""}, {"loose", ""}, {"c/5", "frank herbert"}, {"c/6", "Frank Herbert"}};
    for (std::size_t i = 0; i < books.size(); ++i) { books[i].id = about[i][0]; books[i].author = about[i][1]; }
    CHECK(author_folder("Frank Herbert/Dune/1.mp3") == "Frank Herbert" && author_folder("Audiobooks/Le Guin/x") == "Le Guin" && author_folder("x.mp3").empty());
    CHECK(author_in_name("Dune by Frank Herbert [Unabridged].m4b") == "Frank Herbert" && author_in_name("Frank Herbert - Dune.m4b") == "Frank Herbert");
    CHECK(author_in_name("01 - Intro.mp3").empty() && author_in_name("Dune.mp3").empty());
    Book one; one.id = "Folder/A by B.mp3"; one.author = "Tag";
    CHECK(author_of(one) == "Tag"); one.author.clear(); CHECK(author_of(one) == "Folder"); one.id = "A by B.mp3"; CHECK(author_of(one) == "B"); one.id = "A.mp3"; CHECK(author_of(one) == "Unknown author");
    Tags t;
    name_author(t, By::composer, "The Reader"); CHECK(t.author == "The Reader");
    name_author(t, By::artist, "Writer, Reader"); name_author(t, By::album_artist, "Writer"); name_author(t, By::artist, "Other"); CHECK(t.author == "Writer");
    name_author(t, By::author, "Unknown Artist"); name_author(t, By::author, ""); CHECK(t.author == "Writer" && t.by == By::album_artist);
    Shelf s;
    CHECK(s.now().book == -1);
    s.step(1); s.jump(1); s.jump(-1);
    s.fill(books); // b 3, Herbert 5 6, Rowling 0 2, Unknown author 4, Zadie Smith 1
    s.jump(1);
    CHECK(s.now().book == 5 && s.now().group == "frank herbert" && s.now().number == 1 && s.now().of == 2);
    s.step(1); CHECK(s.now().book == 6 && s.now().group == "frank herbert" && s.now().number == 2);
    s.jump(1); CHECK(s.now().book == 0 && s.now().group == "J. K. Rowling" && s.now().of == 2);
    s.step(1); CHECK(s.now().book == 2);
    s.jump(1); CHECK(s.now().book == 4 && s.now().group == "Unknown author");
    s.jump(1); CHECK(s.now().book == 1);
    s.jump(1); CHECK(s.now().book == 3 && s.now().group == "b"); // round
    s.jump(-1); CHECK(s.now().book == 1);
    s.step(1); CHECK(s.now().book == 3);
    s.find(2); CHECK(s.now().book == 2);
    s.jump(-1); CHECK(s.now().book == 5);
}

int main()
{
    words();
    shelf();
    speed();
    station();
    names();
    on_the_air();
    feed();
    loudness();
    pages();
    std::printf("%d passed, %d failed\n", g_passed, g_failed);
    return g_failed ? 1 : 0;
}
