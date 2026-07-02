#pragma once

#include "position.hpp"

namespace ruto {

inline Color opposite(Color color) {
    return color == Black ? White : Black;
}

}  // namespace ruto
