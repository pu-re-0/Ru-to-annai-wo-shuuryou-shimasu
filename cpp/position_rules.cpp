#include "position.hpp"

#include <cctype>

namespace ruto {

bool Position::can_promote(PieceType type) const {
    // 王と金、既に成っている駒は成れない。
    switch (type) {
        case Pawn:
        case Lance:
        case Knight:
        case Silver:
        case Bishop:
        case Rook:
            return true;
        default:
            return false;
    }
}

bool Position::is_promotion_zone(Color color, int square) const {
    // 先手は上3段、後手は下3段が成りゾーン。
    const int rank = square / 9;
    return color == Black ? rank <= 2 : rank >= 6;
}

bool Position::is_inside(int file, int rank) const {
    // file/rankが9x9盤の内側かどうか。
    return file >= 0 && file < 9 && rank >= 0 && rank < 9;
}

int Position::hand_index(PieceType type) const {
    // 持ち駒配列の添字へ変換する。成駒は持ち駒では元の駒に戻る。
    switch (unpromote(type)) {
        case Pawn: return 0;
        case Lance: return 1;
        case Knight: return 2;
        case Silver: return 3;
        case Gold: return 4;
        case Bishop: return 5;
        case Rook: return 6;
        default: return -1;
    }
}

PieceType Position::piece_type_from_sfen(char piece) const {
    // SFEN文字を駒種へ変換する。大文字/小文字は色なのでここでは無視する。
    switch (std::toupper(static_cast<unsigned char>(piece))) {
        case 'P': return Pawn;
        case 'L': return Lance;
        case 'N': return Knight;
        case 'S': return Silver;
        case 'G': return Gold;
        case 'B': return Bishop;
        case 'R': return Rook;
        case 'K': return King;
        default: return Empty;
    }
}

PieceType Position::piece_type_from_drop(char piece) const {
    return piece_type_from_sfen(piece);
}

PieceType Position::promote(PieceType type) const {
    // 駒種を成駒へ変換する。成れない駒はそのまま返す。
    switch (type) {
        case Pawn: return PromPawn;
        case Lance: return PromLance;
        case Knight: return PromKnight;
        case Silver: return PromSilver;
        case Bishop: return PromBishop;
        case Rook: return PromRook;
        default: return type;
    }
}

PieceType Position::unpromote(PieceType type) const {
    // 捕獲時など、成駒を元の駒種へ戻す。
    switch (type) {
        case PromPawn: return Pawn;
        case PromLance: return Lance;
        case PromKnight: return Knight;
        case PromSilver: return Silver;
        case PromBishop: return Bishop;
        case PromRook: return Rook;
        default: return type;
    }
}

int Position::piece_value(PieceType type) const {
    // 現在の評価関数は駒得だけを見るため、駒ごとの価値を返す。
    switch (type) {
        case Pawn: return 100;
        case Lance: return 300;
        case Knight: return 300;
        case Silver: return 500;
        case Gold: return 600;
        case Bishop: return 800;
        case Rook: return 1000;
        case King: return 0;
        case PromPawn: return 600;
        case PromLance: return 600;
        case PromKnight: return 600;
        case PromSilver: return 600;
        case PromBishop: return 1100;
        case PromRook: return 1300;
        default: return 0;
    }
}

}  // namespace ruto
