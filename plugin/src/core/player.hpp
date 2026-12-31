// Plays a book in the game's radio, or on Windows' default output, and keeps its saved place. All work is on a thread of its own: every call here returns at once.
#pragma once

#include "core/cover.hpp"
#include "core/engine.hpp"
#include "core/feed.hpp"
#include "core/loudness.hpp"
#include "core/shelf.hpp"
#include "core/state.hpp"

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace abvi {

// A page of the book list: the authors, or one author's books. note: how many books, or how far you are.
struct Listing {
    struct Row { std::string name, note; };
    int asked = 0, author = -1, at = 0; // asked: the number it was asked with. author: -1 for the page of authors. at: the row of the book that's on
    std::string title;
    std::vector<Row> rows;
};

class Player {
public:
    enum class Way { none, game, windows };
    struct Status {
        bool loaded = false, playing = false, finished = false;
        std::string book, title, file_title, chapter, error;
        Place place;              // what's heard, not what's ready ahead
        double file_seconds = 0;
        int files = 0, chapter_index = -1, chapters = 0; // chapters of this file
        int speed = 10;
        int errors = 0;           // counts up, so a new one can be told
        int books = -1;           // in the library; -1: not looked yet
        bool browsing = false;    // looking for another book, while this one goes on
        std::string shown;        // the title of the book being looked at
        Shelf::Spot spot;
        Way way = Way::none;      // where it's heard
        std::shared_ptr<const Listing> listing; // the page last asked for
        std::shared_ptr<const Picture> picture; // of the book that's on; another one, another picture
    };

    // With a feed the game's radio plays the book, and has the last word on when: Windows' output is only for one that's on and never took any.
    explicit Player(std::filesystem::path state_file, Feed* feed = nullptr);
    ~Player(); // saves, and waits for the thread

    void load(Book book, bool from_start = false); // goes on where it was, held until play()
    void load_library(std::filesystem::path folder); // and the book that was last played, or the first
    void play();
    void play_for(double seconds); // as play(), but holds by itself if it isn't called again in time: a game that stops ticking falls silent
    void hold(); // waits, without touching the speed
    void set_speed(int tenths);
    void step_speed(int by);
    void skip(double seconds);
    void go(Place to);
    void chapter(int by); // or the file next to it, in a book without chapters
    enum class Browse { start, book, author, pick, stop };
    void browse(Browse what, int by = 1);
    void list(int asked, int author); // answered in the status
    void pick(int author, int book);  // by their rows in those pages
    void set_volume(float volume); // of Windows' output
    void boost(float db);          // more or less than the radio's loudness, in the game
    Status status() const;

private:
    struct Output;
    mutable std::mutex lock_;
    std::condition_variable wake_;
    std::vector<std::function<void()>> todo_;
    Status status_;
    bool stop_ = false;

    // The thread's own
    State state_;
    Engine engine_;
    std::unique_ptr<Output> out_;
    Feed* feed_;
    Resampler resampler_;
    Loudness loudness_;
    std::vector<float> piece_, piece48_;
    Way way_ = Way::none;
    bool game_worked_ = false;
    bool playing_ = false, loaded_ = false, unsaved_ = false, leased_ = false;
    std::chrono::steady_clock::time_point until_{};
    std::vector<Book> books_;
    Shelf shelf_;
    bool browsing_ = false;
    std::shared_ptr<const Listing> listing_;
    int book_count_ = -1;
    std::shared_ptr<const Picture> picture_;
    float volume_ = 1.0f, level_ = 1.0f; // asked for, and where it is on its way there
    std::string error_;
    int errors_ = 0;
    std::thread thread_;

    void ask(std::function<void()> what);
    void run();
    void open(Book book, bool from_start);
    void start();
    void wait();
    void fail(const std::string& why);
    void choose_way();
    void run_output(bool on);
    void empty_output();
    double waiting() const; // seconds of sound that's ready but not heard yet
    void feed_game();
    void feed_windows();
    void jump(Place to);
    Place heard() const;
    void save();
    void tell();
};

} // namespace abvi
