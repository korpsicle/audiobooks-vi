// The player's settings: audiobooks-vi.ini in our folder, "name = value" lines. Ours writes it once, when it isn't there.
#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace abvi {

enum class Follow { media, music, nothing }; // which of the game's volume sliders
enum class Buttons { by_pad, xbox, playstation }; // which controller's buttons the hints show

// As in the file, and as the script gets it
inline const char* name_of(Buttons b) { return b == Buttons::xbox ? "xbox" : b == Buttons::playstation ? "playstation" : "auto"; }

// A slider of 0 to 10 as a level: squared, as the ear hears it. Unknown (-1): full.
inline float level(int slider)
{
    return slider < 0 ? 1.0f : static_cast<float>(slider * slider) / 100.0f;
}

struct Settings {
    std::filesystem::path books; // always a full path
    Follow volume = Follow::media;
    float boost = 0; // dB
    Buttons buttons = Buttons::by_pad;
};

inline Settings read_settings(const std::filesystem::path& our_folder)
{
    const auto file = our_folder / L"audiobooks-vi.ini";
    std::error_code err;
    if (!std::filesystem::exists(file, err))
        std::ofstream(file, std::ios::binary) << "; Audiobooks VI\r\n; Where your audiobooks are: a folder, also with folders in it. They're only read, never changed.\r\nbooks = books\r\n"
                                                       "\r\n; The book is as loud as the game's radio. Only if it has to play through Windows instead: the game's slider it follows, media, music or none\r\nvolume = media\r\n"
                                                       "\r\n; Books are made as loud as the radio's music. Louder or quieter than that, in dB: -12 to 12\r\nboost = 0\r\n"
                                                       "\r\n; The buttons in the hints: auto, xbox or playstation. auto goes by the controller, but some setups don't say which it is: then they're an Xbox's\r\nbuttons = auto\r\n";
    Settings s;
    std::ifstream in(file, std::ios::binary);
    const auto trim = [](std::string t) {
        const auto a = t.find_first_not_of(" \t\r\""), b = t.find_last_not_of(" \t\r\"");
        return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
    };
    bool first = true;
    for (std::string line; std::getline(in, line); first = false) {
        if (first && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
        const auto at = line.find('=');
        if (at == std::string::npos || trim(line).starts_with(";")) continue;
        const std::string value = trim(line.substr(at + 1));
        const std::string name = trim(line.substr(0, at));
        if (name == "volume") s.volume = value == "music" ? Follow::music : value == "none" ? Follow::nothing : Follow::media;
        if (name == "boost") s.boost = std::strtof(value.c_str(), nullptr);
        if (name == "buttons") s.buttons = value == "playstation" ? Buttons::playstation : value == "xbox" ? Buttons::xbox : Buttons::by_pad;
        if (name == "books" && !value.empty()) s.books = std::filesystem::path(std::u8string(value.begin(), value.end()));
    }
    if (s.books.empty()) s.books = L"books";
    if (s.books.is_relative()) s.books = our_folder / s.books;
    return s;
}

} // namespace abvi
