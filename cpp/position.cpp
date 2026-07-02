#include "position.hpp"

#include "position_common.hpp"

#include <cctype>

namespace ruto {
namespace {

constexpr const char* STARTPOS_SFEN =
    "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL";

}  // namespace

Position::Position() {
    set_startpos();
}

void Position::clear() {
    for (auto& piece : board_) {
        piece = Piece{};
    }
    black_hand_.fill(0);
    white_hand_.fill(0);
    side_to_move_ = Black;
    black_king_square_ = -1;
    white_king_square_ = -1;
    material_score_ = 0;
}

void Position::set_startpos() {
    clear();
    parse_board(STARTPOS_SFEN);
    side_to_move_ = Black;
}

bool Position::apply_move(const Move& move) {
    const int side_sign = side_to_move_ == Black ? 1 : -1;

    if (move.is_drop()) {
        if (move.to < 0 || move.to >= 81 || board_[move.to].type() != Empty) {
            return false;
        }

        const int index = hand_index(move.drop_type);
        if (index < 0) {
            return false;
        }

        auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
        if (hand[index] <= 0) {
            return false;
        }

        --hand[index];
        board_[move.to] = Piece{side_to_move_, move.drop_type};
        side_to_move_ = opposite(side_to_move_);
        return true;
    }

    if (move.from < 0 || move.from >= 81 || move.to < 0 || move.to >= 81) {
        return false;
    }

    Piece moving = board_[move.from];
    if (moving.type() == Empty || moving.color() != side_to_move_) {
        return false;
    }

    Piece captured = board_[move.to];
    if (captured.type() != Empty) {
        if (captured.color() == side_to_move_) {
            return false;
        }
        const PieceType hand_type = unpromote(captured.type());
        const int index = hand_index(hand_type);
        if (index < 0) {
            return false;
        }
        auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
        ++hand[index];
        material_score_ -= (captured.color() == Black ? 1 : -1) * piece_value(captured.type());
        material_score_ += side_sign * piece_value(hand_type);
    }

    if (move.promote) {
        material_score_ += side_sign * (piece_value(promote(moving.type())) - piece_value(moving.type()));
        moving.set_type(promote(moving.type()));
    }

    board_[move.from] = Piece{};
    board_[move.to] = moving;
    if (moving.type() == King) {
        if (moving.color() == Black) {
            black_king_square_ = move.to;
        } else {
            white_king_square_ = move.to;
        }
    }
    side_to_move_ = opposite(side_to_move_);
    return true;
}

bool Position::make_move(const Move& move, UndoState& undo) {
    if (move.is_drop()) {
        if (move.to < 0 || move.to >= 81 || board_[move.to].type() != Empty) {
            return false;
        }
        const int index = hand_index(move.drop_type);
        if (index < 0) {
            return false;
        }
        auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
        if (hand[index] <= 0) {
            return false;
        }

        undo.from_piece = Piece{};
        undo.to_piece = board_[move.to];
        undo.hand_index = hand_index(move.drop_type);
        undo.hand_is_black = side_to_move_ == Black;
        undo.hand_count = hand[undo.hand_index];
        undo.side_to_move = side_to_move_;
        undo.black_king_square = black_king_square_;
        undo.white_king_square = white_king_square_;
        undo.material_score = material_score_;

        --hand[index];
        board_[move.to] = Piece{side_to_move_, move.drop_type};
        side_to_move_ = opposite(side_to_move_);
        return true;
    }

    if (move.from < 0 || move.from >= 81 || move.to < 0 || move.to >= 81) {
        return false;
    }

    Piece moving = board_[move.from];
    if (moving.type() == Empty || moving.color() != side_to_move_) {
        return false;
    }

    const int side_sign = side_to_move_ == Black ? 1 : -1;
    Piece captured = board_[move.to];
    int captured_hand_index = -1;
    PieceType captured_hand_type = Empty;
    if (captured.type() != Empty) {
        if (captured.color() == side_to_move_) {
            return false;
        }
        captured_hand_type = unpromote(captured.type());
        captured_hand_index = hand_index(captured_hand_type);
        if (captured_hand_index < 0) {
            return false;
        }
    }

    undo.from_piece = moving;
    undo.to_piece = captured;
    undo.hand_index = static_cast<std::int8_t>(captured_hand_index);
    undo.hand_is_black = side_to_move_ == Black;
    undo.hand_count = captured_hand_index >= 0
        ? (side_to_move_ == Black ? black_hand_ : white_hand_)[captured_hand_index]
        : 0;
    undo.side_to_move = side_to_move_;
    undo.black_king_square = black_king_square_;
    undo.white_king_square = white_king_square_;
    undo.material_score = material_score_;

    if (captured_hand_index >= 0) {
        auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
        ++hand[captured_hand_index];
        material_score_ -= (captured.color() == Black ? 1 : -1) * piece_value(captured.type());
        material_score_ += side_sign * piece_value(captured_hand_type);
    }

    if (move.promote) {
        material_score_ += side_sign * (piece_value(promote(moving.type())) - piece_value(moving.type()));
        moving.set_type(promote(moving.type()));
    }

    board_[move.from] = Piece{};
    board_[move.to] = moving;
    if (moving.type() == King) {
        if (moving.color() == Black) {
            black_king_square_ = move.to;
        } else {
            white_king_square_ = move.to;
        }
    }
    side_to_move_ = opposite(side_to_move_);
    return true;
}

void Position::unmake_move(const Move& move, const UndoState& undo) {
    side_to_move_ = undo.side_to_move;
    black_king_square_ = undo.black_king_square;
    white_king_square_ = undo.white_king_square;
    material_score_ = undo.material_score;
    if (undo.hand_index >= 0) {
        auto& hand = undo.hand_is_black ? black_hand_ : white_hand_;
        hand[undo.hand_index] = undo.hand_count;
    }

    if (move.is_drop()) {
        if (move.to >= 0 && move.to < 81) {
            board_[move.to] = undo.to_piece;
        }
        return;
    }

    if (move.from >= 0 && move.from < 81) {
        board_[move.from] = undo.from_piece;
    }
    if (move.to >= 0 && move.to < 81) {
        board_[move.to] = undo.to_piece;
    }
}

bool Position::can_promote(PieceType type) const {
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
    const int rank = square / 9;
    return color == Black ? rank <= 2 : rank >= 6;
}

bool Position::is_inside(int file, int rank) const {
    return file >= 0 && file < 9 && rank >= 0 && rank < 9;
}

int Position::material_score() const {
    return material_score_;
}

int Position::hand_index(PieceType type) const {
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
