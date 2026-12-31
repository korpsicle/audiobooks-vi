// audiobooks-vi: the plugin half of Audiobooks VI (a VISE plugin, game build 1.0.2.1).
//
// It puts our station on the radio wheel, beside the stock ones, and plays a book while the script says so. The player is src/core, on a thread of its
// own; everything that touches VISE stays in src/game.
//
// Events (VISE event bus, JSON payloads):
//   abvi.hello    in   any: answered with abvi.ready
//   abvi.ready    out  {"version":"..","station":<our station's hash>,"buttons":"auto", "xbox" or "playstation"}
//   abvi.station  in   any: the script has set the station's name, so put it on the wheel
//   abvi.play     in   {"gain":0..1}: play for the next moment. The script repeats it while a book should be heard; without it the book waits
//   abvi.hold     in   any: wait, at once
//   abvi.wheel    out  {"open":bool}: the radio wheel is up, on our station
//   abvi.button.<name>  in  any: a button on that wheel, core/controls.hpp
//   abvi.list     in   {"asked":n,"author":n}: a page of the book list, author -1 for the authors. Answered with abvi.page
//   abvi.page     out  {"asked":n,"author":n,"at":n,"title":"..","part":n,"of":n,"rows":".."}: core/lines.hpp, parts()
//   abvi.pick     in   {"author":n,"book":n}: open that book, by its rows in those pages, from 0
//   abvi.lines    out  {"song":"..","artist":"..","song_key":n,"artist_key":n}: words for the wheel's two small lines
//   abvi.lines_set in  any: those words are under those keys now, so the wheel may have them
#include <vise.hpp>

#include "core/controls.hpp"
#include "core/lines.hpp"
#include "core/player.hpp"
#include "core/settings.hpp"
#include "game/paths.hpp"
#include "game/pictures.hpp"
#include "game/radio_sound.hpp"
#include "game/station.hpp"
#include "game/volume.hpp"
#include "game/wheel.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <system_error>

namespace {

vise::Host g_api(nullptr);
abvi::Station g_station;
vise_handle_t g_tick{};
bool g_ticking = false;
std::unique_ptr<abvi::Player> g_player;
abvi::Player::Status g_was;
abvi::GameVolume g_volume;
abvi::Sliders g_sliders;
abvi::Follow g_follow = abvi::Follow::media;
abvi::Buttons g_buttons = abvi::Buttons::by_pad;
double g_volume_in = 0;
float g_gain = 1.0f; // how near the sound is: a car left running is quieter from further away
float g_slider_level = 1.0f;
abvi::Lines g_lines;
std::uint32_t g_line_keys = 0, g_lines_sent = 0; // the keys on their way to the script; 0: none
double g_lines_wait = 0, g_lines_age = 0;
bool g_wheel_open = false;
constexpr double lease = 0.8; // seconds; the script asks four times a second

void VISE_CALL on_hello(void*, vise_str_view_t, vise_str_view_t)
{
    char text[128];
    std::snprintf(text, sizeof text, "{\"version\":\"" ABVI_VERSION "\",\"station\":%u,\"buttons\":\"%s\"}", abvi::Station::hash, abvi::name_of(g_buttons));
    g_api.emit_event("abvi.ready", text, VISE_EVENT_EMIT_DEFERRED);
}

void VISE_CALL on_station(void*, vise_str_view_t, vise_str_view_t) { g_station.want(g_api); }
void VISE_CALL on_play(void*, vise_str_view_t, vise_str_view_t payload)
{
    if (!g_player) return;
    const std::string text(payload.data ? payload.data : "", payload.data ? payload.len : 0);
    const auto at = text.find("\"gain\":");
    const float gain = at == std::string::npos ? 1.0f : std::clamp(std::strtof(text.c_str() + at + 7, nullptr), 0.0f, 1.0f);
    if (gain != g_gain) g_player->set_volume(g_slider_level * (g_gain = gain));
    g_player->play_for(lease);
}
void VISE_CALL on_hold(void*, vise_str_view_t, vise_str_view_t) { if (g_player) g_player->hold(); }

int number(vise_str_view_t payload, const char* name, int otherwise)
{
    const std::string text(payload.data ? payload.data : "", payload.data ? payload.len : 0), key = std::string("\"") + name + "\":";
    const auto at = text.find(key);
    return at == std::string::npos ? otherwise : static_cast<int>(std::strtod(text.c_str() + at + key.size(), nullptr));
}
void VISE_CALL on_list(void*, vise_str_view_t, vise_str_view_t p) { if (g_player) g_player->list(number(p, "asked", 0), number(p, "author", -1)); }
void VISE_CALL on_pick(void*, vise_str_view_t, vise_str_view_t p) { if (g_player) g_player->pick(number(p, "author", -1), number(p, "book", -1)); }

// One part a tick
void send_page()
{
    static std::shared_ptr<const abvi::Listing> sent;
    static std::vector<std::string> rest;
    if (g_was.listing != sent) {
        sent = g_was.listing;
        rest = abvi::parts(*sent);
        std::reverse(rest.begin(), rest.end());
    }
    if (rest.empty()) return;
    g_api.emit_event("abvi.page", rest.back().c_str(), VISE_EVENT_EMIT_DEFERRED);
    rest.pop_back();
}

double g_since_press = -1; // seconds; under 0: told already
void VISE_CALL on_button(void* button, vise_str_view_t, vise_str_view_t)
{
    if (!g_player) return;
    const auto s = g_player->status();
    const char* name = static_cast<const char*>(button);
    const std::string at = abvi::clock(s.place.seconds);
    g_api.log(VISE_LOG_INFO, (std::string("audiobooks-vi: button ") + name + (g_wheel_open ? "" : ", but the wheel is closed") + (s.browsing ? ", browsing, at " : ", at ") + at).c_str());
    if (!g_wheel_open) return;
    abvi::press(*g_player, s, name);
    g_since_press = 0;
}
void VISE_CALL on_lines_set(void*, vise_str_view_t, vise_str_view_t)
{
    if (g_line_keys) abvi::Wheel::show(g_line_keys, g_line_keys + 1);
    g_line_keys = 0;
}

// Other words get other keys, eight pairs in turn, as the wheel may keep the words it has read for a key.
void send_lines(double dt)
{
    if (g_line_keys && (g_lines_wait -= dt) > 0) return; // the last ones first
    // Nobody sees them while the wheel is closed: then only now and then, so it opens with words that are nearly right.
    if (!g_line_keys && !g_wheel_open && g_lines_sent && (g_lines_age += dt) < 5) return;
    g_lines_age = 0;
    const auto now = abvi::lines(g_was);
    if (!g_line_keys && now == g_lines) return;
    g_lines = now;
    g_line_keys = 0x5ABB1000 + 2 * (g_lines_sent++ % 8);
    g_lines_wait = 2;
    const auto text = "{\"song\":" + abvi::json(now.song) + ",\"artist\":" + abvi::json(now.artist) + ",\"song_key\":" + std::to_string(g_line_keys) +
                      ",\"artist_key\":" + std::to_string(g_line_keys + 1) +
                      ",\"browsing\":" + (g_was.browsing ? "true" : "false") + ",\"chapters\":" + (g_was.chapters > 1 || g_was.files > 1 ? "true" : "false") + "}";
    g_api.emit_event("abvi.lines", text.c_str(), VISE_EVENT_EMIT_DEFERRED);
}

// Says when the wheel opens on our station and closes again. Closed: browsing is over, and the book that was on stays.
void watch_wheel(double dt)
{
    // where a press got to, once the player has done it
    if (g_since_press >= 0 && (g_since_press += dt) > 0.3) {
        g_since_press = -1;
        const auto s = g_player->status();
        const auto text = "audiobooks-vi: now at " + abvi::clock(s.place.seconds) + ", speed " + std::to_string(s.speed) + "/10" + (s.browsing ? ", looking at " + s.shown : "");
        g_api.log(VISE_LOG_INFO, text.c_str());
    }
    const bool now = abvi::Wheel::open(dt);
    if (now == g_wheel_open) return;
    g_wheel_open = now;
    if (!now) g_player->browse(abvi::Player::Browse::stop);
    g_api.emit_event("abvi.wheel", now ? "{\"open\":true}" : "{\"open\":false}", VISE_EVENT_EMIT_DEFERRED);
}

// What the player does, in vise.log
void tell()
{
    const auto s = g_player->status();
    const auto say = [](vise_log_level_t level, const std::string& text) { g_api.log(level, ("audiobooks-vi: " + text).c_str()); };
    if (s.books != g_was.books) say(s.books ? VISE_LOG_INFO : VISE_LOG_WARN, s.books ? std::to_string(s.books) + " book(s) found" : "no audiobooks found: put them in the folder named in audiobooks-vi.ini");
    if (s.errors != g_was.errors) say(VISE_LOG_WARN, "can't play it: " + s.error);
    if (s.loaded && s.book != g_was.book) say(VISE_LOG_INFO, "book: " + s.title);
    if (s.way != g_was.way && s.way != abvi::Player::Way::none)
        say(VISE_LOG_INFO, s.way == abvi::Player::Way::game ? "heard through the game's radio" : "the game's radio doesn't take it: heard through Windows");
    if (s.playing != g_was.playing) {
        char text[96];
        const int at = static_cast<int>(s.place.seconds);
        std::snprintf(text, sizeof text, "%s at %d:%02d:%02d, %d.%dx", s.playing ? "playing" : s.finished ? "finished" : "waiting", at / 3600, at / 60 % 60, at % 60, s.speed / 10, s.speed % 10);
        say(VISE_LOG_INFO, text);
    }
    g_was = s;
}

void follow_volume(double dt)
{
    if ((g_volume_in -= dt) > 0) return;
    g_volume_in = 0.2;
    static bool first = true;
    const auto now = g_volume.read(g_api);
    if (!first && now == g_sliders) return;
    first = false;
    g_sliders = now;
    const int slider = g_follow == abvi::Follow::media ? now.media : g_follow == abvi::Follow::music ? now.music : -1;
    g_slider_level = abvi::level(slider);
    g_player->set_volume(g_slider_level * g_gain);
    char text[120];
    std::snprintf(text, sizeof text, "audiobooks-vi: the game's volume: music %d, media %d; the book follows %s", now.music, now.media,
                  slider < 0 ? "neither" : g_follow == abvi::Follow::media ? "media" : "music");
    g_api.log(VISE_LOG_INFO, text);
}

// The book's cover on our tile. Two names in turn, so another cover has another key: the wheel may hold on to what it has for one.
void send_cover(double dt)
{
    static std::shared_ptr<const abvi::Picture> sent;
    static double wait = 0;
    static bool off = false;
    if (off || g_was.picture == sent || !g_was.picture || !g_station.on_wheel() || (wait -= dt) > 0 || !abvi::Station::game_thread()) return;
    wait = 0.5;
    const auto start = std::chrono::steady_clock::now();
    std::uint64_t key = 0;
    vise_status_t st = VISE_OK;
    for (const char* name : {"audiobooks_vi_cover_1", "audiobooks_vi_cover_2"}) {
        st = abvi::give_picture(name, abvi::Picture::side, g_was.picture->rgba.data(), key);
        if (st != VISE_OK || key != g_station.shown()) break;
    }
    if (st == VISE_ERR_UNAVAILABLE) return; // not now
    char text[140];
    if (st != VISE_OK) {
        off = true;
        std::snprintf(text, sizeof text, "audiobooks-vi: VISE didn't take the cover (%d); the tile stays blank", static_cast<int>(st));
        g_api.log(VISE_LOG_WARN, text);
        return;
    }
    sent = g_was.picture;
    g_station.show(key);
    std::snprintf(text, sizeof text, "audiobooks-vi: %s on the wheel, in %.1f ms", sent->drawn ? "our own picture" : "the book's cover",
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    g_api.log(VISE_LOG_INFO, text);
}

void VISE_CALL on_tick(void*, double dt)
{
    g_station.tick(g_api, dt);
    abvi::RadioSound::tick(g_api);
    if (!g_player) return;
    follow_volume(dt);
    tell();
    watch_wheel(dt);
    send_lines(dt);
    send_page();
    send_cover(dt);
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info)
{
    const vise::Host api(host);
    if (const auto st = api.check(); st != VISE_OK) return st;
    if (const auto st = vise::fill_info(info, "audiobooks-vi", ABVI_VERSION, "Audiobooks VI: plays your audiobooks");
        st != VISE_OK)
        return st;
    g_api = api;
    if (!api.has_events()) {
        api.log(VISE_LOG_WARN, "audiobooks-vi: this VISE has no events; the mod is off");
        return VISE_OK;
    }
    const auto data = abvi::data_folder();
    std::error_code err;
    if (!data.empty()) std::filesystem::create_directories(data, err);
    if (data.empty() || err) api.log(VISE_LOG_WARN, "audiobooks-vi: its folder in plugins couldn't be made");
    else {
        g_player = std::make_unique<abvi::Player>(data / L"places.txt", abvi::RadioSound::hook(api));
        const auto settings = abvi::read_settings(data);
        if (settings.books == data / L"books") std::filesystem::create_directories(settings.books, err); // a new player sees where they go
        g_follow = settings.volume;
        g_buttons = settings.buttons;
        g_player->boost(settings.boost);
        g_player->load_library(settings.books);
    }

    vise_handle_t h{};
    if (const auto st = api.subscribe_event("abvi.hello", &on_hello, nullptr, &h); st != VISE_OK) {
        api.log(VISE_LOG_WARN, "audiobooks-vi: couldn't listen for the script; the mod is off");
        return VISE_OK;
    }
    if (api.subscribe_event("abvi.station", &on_station, nullptr, &h) != VISE_OK || api.subscribe_event("abvi.play", &on_play, nullptr, &h) != VISE_OK ||
        api.subscribe_event("abvi.hold", &on_hold, nullptr, &h) != VISE_OK || !(g_ticking = api.register_tick(&on_tick, nullptr, &g_tick) == VISE_OK))
        api.log(VISE_LOG_WARN, "audiobooks-vi: no ticks or events from VISE; no station");
    if (api.subscribe_event("abvi.lines_set", &on_lines_set, nullptr, &h) == VISE_OK && api.has_hooks()) abvi::Wheel::hook(api);
    if (api.subscribe_event("abvi.list", &on_list, nullptr, &h) != VISE_OK || api.subscribe_event("abvi.pick", &on_pick, nullptr, &h) != VISE_OK)
        api.log(VISE_LOG_WARN, "audiobooks-vi: no book list");
    static const char* const buttons[] = {"up", "down", "left", "right", "left_long", "right_long", "pick"};
    for (const char* b : buttons)
        if (api.subscribe_event((std::string("abvi.button.") + b).c_str(), &on_button, const_cast<char*>(b), &h) != VISE_OK) api.log(VISE_LOG_WARN, "audiobooks-vi: a button couldn't be listened for");
    on_hello(nullptr, {}, {}); // a script that was there first
    api.log(VISE_LOG_INFO, "audiobooks-vi " ABVI_VERSION " loaded");
    return VISE_OK;
}

// Threads of ours have to be stopped and joined here before it returns: the old copy of a swapped plugin stays in memory.
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1*)
{
    if (g_ticking) g_api.unregister_tick(g_tick);
    abvi::RadioSound::stop();
    g_ticking = false;
    g_player.reset(); // saves the place and joins the thread
    g_api = vise::Host(nullptr);
}
