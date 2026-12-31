#include "core/engine.hpp"

#include <algorithm>

namespace abvi {

bool Engine::open(Book book, Place from, std::string& why)
{
    book_ = std::move(book);
    audio_.reset();
    if (book_.files.empty()) { why = "the book has no files"; return false; }
    file_ = -1;
    return go(from, why);
}

bool Engine::open_file(int file, std::string& why)
{
    if (audio_ && file == file_) return true;
    auto next = open_audio(book_.files[static_cast<std::size_t>(file)].path, why);
    if (!next) return false;
    audio_ = std::move(next);
    file_ = file;
    return true;
}

bool Engine::go(Place to, std::string& why)
{
    const int last = static_cast<int>(book_.files.size()) - 1;
    to.file = std::clamp(to.file, 0, last);
    for (;;) {
        if (!open_file(to.file, why)) return false;
        if (to.seconds < 0 && to.file > 0) {
            if (!open_file(--to.file, why)) return false;
            to.seconds += audio_->seconds();
        } else if (to.seconds >= audio_->seconds() && to.file < last) {
            to.seconds -= audio_->seconds();
            ++to.file;
        } else break;
    }
    to.seconds = std::clamp(to.seconds, 0.0, std::max(0.0, audio_->seconds()));
    if (!audio_->seek(to.seconds)) { why = "couldn't go to that place"; return false; }
    stretch_.start(audio_->rate(), to.seconds);
    if (!speed_.paused()) stretch_.set_speed(speed_.tenths());
    ready_.clear();
    used_ = 0;
    drained_ = finished_ = false;
    return true;
}

std::size_t Engine::render(float* stereo, std::size_t frames, std::string& why)
{
    std::size_t given = 0;
    while (given < frames && audio_ && !finished_ && !speed_.paused()) {
        if (const std::size_t left = ready_.size() / 2 - used_) {
            const std::size_t n = std::min(left, frames - given);
            std::copy_n(ready_.begin() + static_cast<std::ptrdiff_t>(used_ * 2), n * 2, stereo + given * 2);
            used_ += n;
            given += n;
            continue;
        }
        ready_.clear();
        used_ = 0;
        if (stretch_.take(ready_)) continue;
        if (!drained_) {
            double start = 0;
            if (audio_->read(piece_, start)) stretch_.feed(piece_.data(), piece_.size() / 2);
            else { stretch_.end(); drained_ = true; }
            continue;
        }
        if (file_ + 1 >= static_cast<int>(book_.files.size())) { finished_ = true; break; }
        if (!go({file_ + 1, 0}, why)) finished_ = true;
        break;
    }
    return given;
}

Place Engine::place() const
{
    if (!audio_) return {};
    const double waiting = static_cast<double>(ready_.size() / 2 - used_) / audio_->rate() * speed_.resume_tenths() / 10.0;
    return {file_, std::max(0.0, stretch_.seconds() - waiting)};
}

} // namespace abvi
