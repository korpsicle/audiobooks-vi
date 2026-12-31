// Any supported audio file to stereo float samples, and seeking. Windows' Media Foundation does the decoding.
// For the player's own thread: opening and seeking read the disk.
#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace abvi {

// COM and Media Foundation for one thread, for as long as it decodes.
class MediaSession {
public:
    MediaSession();
    ~MediaSession();
    MediaSession(const MediaSession&) = delete;
    MediaSession& operator=(const MediaSession&) = delete;
    bool ok() const { return started_; }

private:
    bool com_ = false, started_ = false;
};

class Decoder {
public:
    virtual ~Decoder() = default;
    // The next piece: left and right by turns, from `start` seconds in the file. False at the end or on an error.
    virtual bool read(std::vector<float>& stereo, double& start) = 0;
    // The next piece starts at exactly this place, or at the end of the file.
    virtual bool seek(double seconds) = 0;
    int rate() const { return rate_; }
    double seconds() const { return seconds_; }

protected:
    int rate_ = 0;
    double seconds_ = 0;
};

// Null, with a reason in `why`, if it can't be played.
std::unique_ptr<Decoder> open_audio(const std::filesystem::path& file, std::string& why);

} // namespace abvi
