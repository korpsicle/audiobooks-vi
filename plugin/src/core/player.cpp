#include "core/player.hpp"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>

namespace abvi {

using Microsoft::WRL::ComPtr;

// Windows' shared output. It converts the rate, so every file goes out as it is.
struct Player::Output {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    UINT32 room = 0;
    int rate = 0;
    bool running = false;

    ~Output() { close(); CloseHandle(ready); }
    void close()
    {
        if (client && running) client->Stop();
        running = false;
        render.Reset();
        client.Reset();
        rate = 0;
    }
    bool open(int for_rate)
    {
        if (client && rate == for_rate) return true;
        close();
        ComPtr<IMMDeviceEnumerator> all;
        ComPtr<IMMDevice> device;
        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        f.nChannels = 2;
        f.nSamplesPerSec = static_cast<DWORD>(for_rate);
        f.wBitsPerSample = 32;
        f.nBlockAlign = 8;
        f.nAvgBytesPerSec = f.nSamplesPerSec * 8;
        constexpr DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all))) || FAILED(all->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)) ||
            FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) || FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2000000, 0, &f, nullptr)) ||
            FAILED(client->SetEventHandle(ready)) || FAILED(client->GetBufferSize(&room)) || FAILED(client->GetService(IID_PPV_ARGS(&render)))) {
            close();
            return false;
        }
        rate = for_rate;
        return true;
    }
    UINT32 waiting() const
    {
        UINT32 n = 0;
        return client && SUCCEEDED(client->GetCurrentPadding(&n)) ? n : 0;
    }
    void run(bool on)
    {
        if (!client || on == running) return;
        on ? client->Start() : client->Stop();
        running = on;
    }
    void empty()
    {
        run(false);
        if (client) client->Reset();
    }
};

Player::Player(std::filesystem::path state_file, Feed* feed) : state_(std::move(state_file)), feed_(feed) { thread_ = std::thread([this] { run(); }); }

Player::~Player()
{
    {
        std::lock_guard g(lock_);
        stop_ = true;
    }
    wake_.notify_one();
    thread_.join();
}

void Player::run_output(bool on)
{
    out_->run(on && way_ == Way::windows);
    if (feed_) feed_->run(on && way_ == Way::game);
}
void Player::empty_output()
{
    out_->empty();
    if (feed_) feed_->empty();
    resampler_.clear();
    loudness_.clear();
}
double Player::waiting() const
{
    if (way_ == Way::game) return static_cast<double>(feed_->waiting()) / Feed::rate;
    return out_ && out_->rate ? static_cast<double>(out_->waiting()) / out_->rate : 0;
}

// The game's radio as soon as it takes our sound. A radio that's off is off: the book waits. Windows only when it's on and never took any.
void Player::choose_way()
{
    Way to = way_;
    if (!feed_) to = Way::windows;
    else if (feed_->live()) { to = Way::game; game_worked_ = true; }
    else if (!game_worked_ && feed_->stuck()) to = Way::windows;
    if (to == way_) return;
    const Place at = heard();
    const bool ready = waiting() > 0;
    run_output(false);
    way_ = to;
    if (ready) jump(at); // what was ready for the other one goes again
}

void Player::ask(std::function<void()> what)
{
    {
        std::lock_guard g(lock_);
        todo_.push_back(std::move(what));
    }
    wake_.notify_one();
}

void Player::load(Book book, bool from_start)
{
    ask([this, book = std::move(book), from_start]() mutable { open(std::move(book), from_start); });
}
void Player::load_library(std::filesystem::path folder)
{
    ask([this, folder = std::move(folder)] {
        books_ = find_books(folder);
        book_count_ = static_cast<int>(books_.size());
        shelf_.fill(books_);
        browsing_ = false;
        if (books_.empty()) return;
        const auto last = std::find_if(books_.begin(), books_.end(), [&](const Book& b) { return b.id == state_.current; });
        open(last != books_.end() ? *last : books_.front(), false);
    });
}

void Player::open(Book book, bool from_start)
{
    save();
    empty_output();
    playing_ = loaded_ = false;
    error_.clear();
    Place from;
    if (const auto it = state_.books.find(book.id); it != state_.books.end()) {
        const SavedPlace& s = it->second;
        // By its name first: with files added before it, the number is another file's.
        for (int i = 0; i < static_cast<int>(book.files.size()) && !from_start && !s.finished; ++i) {
            const auto& f = book.files[static_cast<std::size_t>(i)];
            if (utf8(f.path.filename()) == s.file_name && f.size == s.size) from = {i, s.seconds};
        }
    }
    std::string why;
    engine_.set_speed(engine_.speed().resume_tenths()); // the player's, not the book's (user, 2026-12-30)
    if (!engine_.open(std::move(book), from, why)) return fail(why);
    loaded_ = unsaved_ = true;
    loudness_.new_book();
    if (!picture_ || state_.current != engine_.book().id) picture_ = picture_of(engine_.book());
    state_.current = engine_.book().id;
}
void Player::start()
{
    if (loaded_ && !playing_ && engine_.finished()) jump({0, 0});
    playing_ = loaded_;
}
void Player::wait()
{
    playing_ = false;
    run_output(false);
    save();
}
void Player::play() { ask([this] { leased_ = false; start(); }); }
void Player::play_for(double seconds)
{
    ask([this, until = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000))] {
        if (until <= std::chrono::steady_clock::now()) return; // it waited behind something slow, like a book being opened
        leased_ = true;
        until_ = until;
        if (!engine_.finished()) start(); // asked again and again: a finished book would never end
    });
}
void Player::hold() { ask([this] { wait(); }); }
void Player::set_speed(int tenths) { ask([this, tenths] { engine_.set_speed(tenths); unsaved_ = true; }); }
void Player::step_speed(int by) { ask([this, by] { engine_.set_speed(engine_.speed().tenths() + by); unsaved_ = true; }); }
void Player::skip(double seconds) { ask([this, seconds] { Place p = heard(); p.seconds += seconds; jump(p); }); }
void Player::go(Place to) { ask([this, to] { jump(to); }); }
void Player::browse(Browse what, int by)
{
    ask([this, what, by] {
        if (books_.empty()) return;
        const auto playing = std::find_if(books_.begin(), books_.end(), [&](const Book& b) { return b.id == state_.current; });
        if (what == Browse::start) {
            if (playing != books_.end()) shelf_.find(static_cast<int>(playing - books_.begin()));
            browsing_ = true;
        } else if (!browsing_) return;
        else if (what == Browse::book) shelf_.step(by);
        else if (what == Browse::author) shelf_.jump(by);
        else {
            browsing_ = false;
            const auto& book = books_[static_cast<std::size_t>(shelf_.now().book)];
            if (what == Browse::pick && !(loaded_ && playing != books_.end() && book.id == playing->id)) open(book, false);
        }
    });
}
void Player::list(int asked, int author)
{
    ask([this, asked, author] {
        auto page = std::make_shared<Listing>();
        page->asked = asked;
        const auto groups = shelf_.groups();
        if (author < 0 || author >= static_cast<int>(groups.size())) {
            page->title = "Audiobooks";
            for (const auto& g : groups) {
                for (int i = g.first; i < g.first + g.count; ++i)
                    if (books_[static_cast<std::size_t>(shelf_.book(i))].id == state_.current) page->at = static_cast<int>(page->rows.size());
                page->rows.push_back({g.name, std::to_string(g.count)});
            }
        } else {
            const auto& g = groups[static_cast<std::size_t>(author)];
            page->author = author;
            page->title = g.name;
            for (int i = g.first; i < g.first + g.count; ++i) {
                const auto& b = books_[static_cast<std::size_t>(shelf_.book(i))];
                std::string note;
                const auto was = state_.books.find(b.id);
                if (b.id == state_.current) {
                    page->at = i - g.first;
                    note = "Current";
                } else if (was != state_.books.end()) {
                    const int s = static_cast<int>(was->second.seconds);
                    char at[32];
                    std::snprintf(at, sizeof at, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
                    if (was->second.finished) note = "Finished";
                    else if (was->second.file > 0) note = "Part " + std::to_string(was->second.file + 1);
                    else if (s > 0) note = at;
                }
                page->rows.push_back({b.title, note});
            }
        }
        listing_ = page;
    });
}
void Player::pick(int author, int book)
{
    ask([this, author, book] {
        const auto groups = shelf_.groups();
        if (author < 0 || author >= static_cast<int>(groups.size()) || book < 0 || book >= groups[static_cast<std::size_t>(author)].count) return;
        const auto& b = books_[static_cast<std::size_t>(shelf_.book(groups[static_cast<std::size_t>(author)].first + book))];
        browsing_ = false;
        if (!loaded_ || b.id != engine_.book().id) open(b, false);
    });
}
void Player::boost(float db) { ask([this, db] { loudness_.boost(db); }); }
void Player::set_volume(float volume) { ask([this, volume] {
    volume_ = std::clamp(volume, 0.0f, 1.0f);
    if (!playing_) level_ = volume_;
});  }

void Player::chapter(int by)
{
    ask([this, by] {
        if (!loaded_) return;
        const Place now = heard();
        const auto& chapters = engine_.book().files[static_cast<std::size_t>(now.file)].chapters;
        int at = -1;
        for (const auto& c : chapters) if (c.start <= now.seconds + 0.05) ++at;
        const double start = at >= 0 ? chapters[static_cast<std::size_t>(at)].start : 0;
        int to = at + by;
        if (by < 0 && now.seconds - start > 3) ++to; // back to this one's start first, as music players do
        if (to < 0 && now.file > 0 && now.seconds <= 3) {
            const auto& before = engine_.book().files[static_cast<std::size_t>(now.file - 1)].chapters;
            jump({now.file - 1, before.empty() ? 0 : before.back().start});
        } else if (to < 0) jump({now.file, 0});
        else if (to < static_cast<int>(chapters.size())) jump({now.file, chapters[static_cast<std::size_t>(to)].start});
        else if (now.file + 1 < static_cast<int>(engine_.book().files.size())) jump({now.file + 1, 0});
    });
}

Player::Status Player::status() const
{
    std::lock_guard g(lock_);
    return status_;
}

void Player::fail(const std::string& why)
{
    error_ = why;
    ++errors_;
    playing_ = false;
    run_output(false);
}

void Player::jump(Place to)
{
    if (!loaded_) return;
    empty_output();
    std::string why;
    if (!engine_.go(to, why)) fail(why);
    unsaved_ = true;
}

Place Player::heard() const
{
    Place p = engine_.place();
    p.seconds = std::max(0.0, p.seconds - waiting() * engine_.speed().resume_tenths() / 10.0);
    return p;
}

void Player::save()
{
    if (!loaded_ || !unsaved_) return;
    const Place p = heard();
    const auto& f = engine_.book().files[static_cast<std::size_t>(p.file)];
    state_.books[engine_.book().id] = {p.file, utf8(f.path.filename()), f.size, p.seconds, engine_.speed().resume_tenths(), engine_.finished()};
    unsaved_ = !state_.save();
}

void Player::tell()
{
    Status s;
    s.error = error_;
    s.errors = errors_;
    s.loaded = loaded_;
    s.books = book_count_;
    s.listing = listing_;
    if (browsing_) {
        s.browsing = true;
        s.spot = shelf_.now();
        s.shown = books_[static_cast<std::size_t>(s.spot.book)].title;
    }
    if (loaded_) {
        s.place = heard();
        const auto& b = engine_.book();
        const auto& f = b.files[static_cast<std::size_t>(s.place.file)];
        s.playing = playing_ && !engine_.speed().paused();
        s.finished = engine_.finished();
        s.book = b.id;
        s.title = b.title;
        s.picture = picture_;
        s.file_title = f.title;
        s.files = static_cast<int>(b.files.size());
        s.chapters = static_cast<int>(f.chapters.size());
        for (const auto& c : f.chapters) if (c.start <= s.place.seconds + 0.05) { ++s.chapter_index; s.chapter = c.title; }
        s.file_seconds = engine_.file_seconds();
        s.speed = engine_.speed().tenths();
        s.way = s.playing ? way_ : Way::none;
    }
    std::lock_guard g(lock_);
    status_ = std::move(s);
}

// The file's rate to the game's, a little ahead. When the game stops taking it, what's ready stays ready and the place stays.
void Player::feed_game()
{
    feed_->run(true);
    const std::size_t space = feed_->space();
    if (space < Feed::rate / 100 || !feed_->live()) { Sleep(5); return; }
    resampler_.set(engine_.rate(), Feed::rate);
    const auto ask_for = static_cast<std::size_t>(static_cast<double>(space) * engine_.rate() / Feed::rate);
    piece_.resize(ask_for * 2);
    std::string why;
    const std::size_t n = engine_.render(piece_.data(), ask_for, why);
    resampler_.run(piece_.data(), n, piece48_);
    loudness_.run(piece48_.data(), piece48_.size() / 2);
    feed_->put(piece48_.data(), piece48_.size() / 2);
    if (!why.empty()) fail(why);
    unsaved_ = true;
}

void Player::feed_windows()
{
    if (engine_.rate() != out_->rate && out_->waiting() > 0) { Sleep(5); return; } // the last file's end first
    if (!out_->open(engine_.rate())) { Sleep(100); return; } // no output now: the place waits. Unplugged headphones come back as another device.
    UINT32 queued = 0;
    BYTE* to = nullptr;
    HRESULT hr = out_->client->GetCurrentPadding(&queued);
    const UINT32 space = SUCCEEDED(hr) ? out_->room - queued : 0;
    if (SUCCEEDED(hr) && space > 0 && SUCCEEDED(hr = out_->render->GetBuffer(space, &to))) {
        std::string why;
        auto* samples = reinterpret_cast<float*>(to);
        const std::size_t n = engine_.render(samples, space, why);
        const float step = 20.0f / static_cast<float>(out_->rate); // from nothing to full in 50 ms: no clicks
        for (std::size_t i = 0; i < n; ++i) {
            level_ += std::clamp(volume_ - level_, -step, step);
            for (std::size_t c = 0; c < 2; ++c) samples[i * 2 + c] = std::clamp(samples[i * 2 + c] * level_, -1.0f, 1.0f);
        }
        out_->render->ReleaseBuffer(static_cast<UINT32>(n), 0);
        if (!why.empty()) fail(why);
        unsaved_ = true;
    }
    if (FAILED(hr)) out_->close(); // the device went away
    else { out_->run(playing_); WaitForSingleObject(out_->ready, 50); }
}

void Player::run()
{
    using clock = std::chrono::steady_clock;
    MediaSession media;
    out_ = std::make_unique<Output>();
    state_.load();
    if (const auto last = state_.books.find(state_.current); last != state_.books.end()) engine_.set_speed(last->second.speed);
    auto saved = clock::now();
    for (;;) {
        std::vector<std::function<void()>> now;
        const bool active = playing_ && !engine_.speed().paused();
        {
            std::unique_lock g(lock_);
            if (!active) wake_.wait(g, [&] { return stop_ || !todo_.empty(); });
            if (stop_) break;
            now.swap(todo_);
        }
        for (const auto& what : now) what();
        if (playing_ && leased_ && clock::now() > until_) wait();
        if (playing_ && !engine_.speed().paused()) {
            choose_way();
            if (engine_.finished()) {
                if (waiting() <= 0) { playing_ = false; run_output(false); unsaved_ = true; save(); }
                else Sleep(10);
            } else if (way_ == Way::game) feed_game();
            else if (way_ == Way::windows) feed_windows();
            else Sleep(10);
        } else run_output(false);
        if (clock::now() - saved > std::chrono::seconds(5) || (!now.empty() && !playing_)) { save(); saved = clock::now(); }
        tell();
    }
    save();
    out_.reset();
    engine_ = Engine();
}

} // namespace abvi
