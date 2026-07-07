#pragma once

#include "position.hpp"

namespace ruto {

inline Color opposite(Color color) {
    // 手番や攻撃側を反対色へ切り替える小さな共通関数。
    return color == Black ? White : Black;
}

}  // namespace ruto
