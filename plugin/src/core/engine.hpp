// A book as one stream of samples at the chosen speed, and which moment of it was given out last. For one thread; Player puts it to the speakers.
#pragma once

#include "core/decoder.hpp"
#include "core/library.hpp"
#include "core/speed.hpp"
#include "core/stretch.hpp"

namespace abvi {

struct Place {
    int file = 0;
    double seconds = 0;
};

class Engine {
public:
    bool open(Book book, Place from, std::string& why);
    bool go(Place to, std::string& why); // past a file's end or before its start: the file next to it
    void set_speed(int tenths) { speed_.set(tenths); if (!speed_.paused()) stretch_.set_speed(speed_.tenths()); }
    // Left and right by turns. Fewer than asked: the file ended (the next may have another rate) or the book is finished.
    std::size_t render(float* stereo, std::size_t frames, std::string& why);

    const Book& book() const { return book_; }
    const Speed& speed() const { return speed_; }
    Place place() const; // of the last sample given out
    int rate() const { return audio_ ? audio_->rate() : 0; }
    double file_seconds() const { return audio_ ? audio_->seconds() : 0; }
    bool finished() const { return finished_; }

private:
    Book book_;
    Speed speed_;
    Stretch stretch_;
    std::unique_ptr<Decoder> audio_;
    int file_ = 0;
    std::vector<float> piece_, ready_;
    std::size_t used_ = 0;
    bool drained_ = false, finished_ = false;

    bool open_file(int file, std::string& why);
};

} // namespace abvi
