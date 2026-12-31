// The picture for a book's tile on the radio wheel: its own cover, or a drawn open book when it has none.
#pragma once

#include "core/library.hpp"

#include <memory>

namespace abvi {

struct Picture {
    static constexpr int side = 256;
    std::vector<std::uint8_t> rgba; // side * side * 4, from the top left
    bool drawn = false;             // ours, not the book's
};

// Never null. For a thread with COM started (MediaSession); a large cover takes a moment.
std::shared_ptr<const Picture> picture_of(const Book& book);

} // namespace abvi
