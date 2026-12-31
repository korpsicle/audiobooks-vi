// What the wheel's buttons do, by the names the script gives them (abvi.button).
#pragma once

#include "core/player.hpp"

#include <string_view>

namespace abvi {

// Playing:  up, down: speed.  left, right: 30 seconds.  left_long, right_long: chapter.  pick: browse
// Browsing: up: next book, down: the one before (user, 2026-12-30).   left, right: author.                                     pick: play the one shown
inline void press(Player& p, const Player::Status& s, std::string_view button)
{
    const int way = button.starts_with("left") || button == "up" ? -1 : 1;
    if (button == "pick") return p.browse(s.browsing ? Player::Browse::pick : Player::Browse::start);
    if (s.browsing) {
        if (button == "up" || button == "down") p.browse(Player::Browse::book, -way);
        else p.browse(Player::Browse::author, way);
    } else if (button == "up" || button == "down") p.step_speed(-way);
    else if (!button.ends_with("_long")) p.skip(30.0 * way);
    else if (s.chapters > 1 || s.files > 1) p.chapter(way);
    else p.skip(300.0 * way); // no chapters: back to "the chapter's start" would be the start of the book
}

} // namespace abvi
