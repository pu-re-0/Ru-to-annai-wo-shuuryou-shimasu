#include "position.hpp"

#include <cctype>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace ruto {

namespace {

constexpr const char* STARTPOS_SFEN =
    "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL";

Color opposite(Color color) {
    return color == Black ? White : Black;
}

}  // namespace

std::vector<std::string> split_tokens(const std::string& text) {
    std::istringstream stream(text);
    std::vector<std::string> tokens;
    std::string token;
    while (stream >> token) {
        tokens.push_back(token);
    }
    return tokens;
}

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

bool Position::set_position_command(const std::string& command) {
    const auto tokens = split_tokens(command);
    if (tokens.empty()) {
        return false;
    }

    Position next;
    next.clear();

    std::size_t move_index = 0;
    if (tokens[0] == "startpos") {
        next.set_startpos();
        move_index = 1;
    } else if (tokens[0] == "sfen") {
        if (tokens.size() < 5) {
            return false;
        }
        if (!next.set_sfen(tokens[1], tokens[2], tokens[3])) {
            return false;
        }
        move_index = 5;
    } else {
        return false;
    }

    if (move_index < tokens.size()) {
        if (tokens[move_index] != "moves") {
            return false;
        }
        ++move_index;
        for (; move_index < tokens.size(); ++move_index) {
            if (!next.apply_usi_move(tokens[move_index])) {
                return false;
            }
        }
    }

    *this = next;
    return true;
}

bool Position::set_sfen(const std::string& board_part, const std::string& side_part,
                        const std::string& hand_part) {
    clear();
    if (!parse_board(board_part)) {
        return false;
    }
    if (side_part == "b") {
        side_to_move_ = Black;
    } else if (side_part == "w") {
        side_to_move_ = White;
    } else {
        return false;
    }
    return parse_hands(hand_part);
}

bool Position::parse_board(const std::string& board_part) {
    int rank = 0;
    int file_index = 0;
    bool promoted = false;

    for (char ch : board_part) {
        if (ch == '/') {
            if (file_index != 9) {
                return false;
            }
            ++rank;
            file_index = 0;
            if (rank >= 9) {
                return false;
            }
            continue;
        }

        if (ch == '+') {
            promoted = true;
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(ch))) {
            file_index += ch - '0';
            promoted = false;
            if (file_index > 9) {
                return false;
            }
            continue;
        }

        PieceType type = piece_type_from_sfen(ch);
        if (type == Empty || file_index >= 9) {
            return false;
        }
        if (promoted) {
            type = promote(type);
        }

        const Color color = std::isupper(static_cast<unsigned char>(ch)) ? Black : White;
        board_[rank * 9 + file_index] = Piece{color, type};
        material_score_ += (color == Black ? 1 : -1) * piece_value(type);
        if (type == King) {
            if (color == Black) {
                black_king_square_ = rank * 9 + file_index;
            } else {
                white_king_square_ = rank * 9 + file_index;
            }
        }
        ++file_index;
        promoted = false;
    }

    return rank == 8 && file_index == 9;
}

bool Position::parse_hands(const std::string& hand_part) {
    if (hand_part == "-") {
        return true;
    }

    int count = 0;
    for (char ch : hand_part) {
        if (std::isdigit(static_cast<unsigned char>(ch))) {
            count = count * 10 + (ch - '0');
            continue;
        }

        PieceType type = piece_type_from_sfen(ch);
        int index = hand_index(type);
        if (type == Empty || index < 0) {
            return false;
        }
        int amount = count == 0 ? 1 : count;
        if (std::isupper(static_cast<unsigned char>(ch))) {
            if (amount < 0 || black_hand_[index] + amount > 255) {
                return false;
            }
            black_hand_[index] = static_cast<std::uint8_t>(black_hand_[index] + amount);
            material_score_ += amount * piece_value(type);
        } else {
            if (amount < 0 || white_hand_[index] + amount > 255) {
                return false;
            }
            white_hand_[index] = static_cast<std::uint8_t>(white_hand_[index] + amount);
            material_score_ -= amount * piece_value(type);
        }
        count = 0;
    }

    return count == 0;
}

bool Position::apply_usi_move(const std::string& move) {
    if (move.size() < 4) {
        return false;
    }
    if (move[1] == '*') {
        return apply_drop_move(move);
    }
    return apply_normal_move(move);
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

bool Position::apply_normal_move(const std::string& move) {
    const int from = square_from_usi(move.substr(0, 2));
    const int to = square_from_usi(move.substr(2, 2));
    if (from < 0 || to < 0) {
        return false;
    }

    Piece moving = board_[from];
    if (moving.type() == Empty || moving.color() != side_to_move_) {
        return false;
    }

    return apply_move(Move{from, to, Empty, move.size() == 5 && move[4] == '+'});
}

bool Position::apply_drop_move(const std::string& move) {
    const PieceType type = piece_type_from_drop(move[0]);
    const int to = square_from_usi(move.substr(2, 2));
    const int index = hand_index(type);
    if (type == Empty || to < 0 || index < 0 || board_[to].type() != Empty) {
        return false;
    }

    auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
    if (hand[index] <= 0) {
        return false;
    }

    return apply_move(Move{-1, to, type, false});
}

int Position::square_from_usi(const std::string& square) const {
    if (square.size() != 2) {
        return -1;
    }
    if (square[0] < '1' || square[0] > '9' || square[1] < 'a' || square[1] > 'i') {
        return -1;
    }
    const int file = square[0] - '0';
    const int rank = square[1] - 'a';
    return rank * 9 + (9 - file);
}

std::string Position::square_to_usi(int square) const {
    if (square < 0 || square >= 81) {
        return "??";
    }
    const int file_index = square % 9;
    const int rank = square / 9;
    const char file = static_cast<char>('9' - file_index);
    const char rank_char = static_cast<char>('a' + rank);
    return std::string{file, rank_char};
}


MoveList Position::generate_pseudo_legal_moves() const {
    MoveList moves;

    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.type() == Empty || piece.color() != side_to_move_) {
            continue;
        }

        const int forward = piece.color() == Black ? -1 : 1;
        switch (piece.type()) {
            case Pawn:
                add_step_move(moves, square, 0, forward);
                break;
            case Lance:
                add_slide_moves(moves, square, 0, forward);
                break;
            case Knight:
                add_step_move(moves, square, -1, forward * 2);
                add_step_move(moves, square, 1, forward * 2);
                break;
            case Silver:
                add_step_move(moves, square, -1, forward);
                add_step_move(moves, square, 0, forward);
                add_step_move(moves, square, 1, forward);
                add_step_move(moves, square, -1, -forward);
                add_step_move(moves, square, 1, -forward);
                break;
            case Gold:
            case PromPawn:
            case PromLance:
            case PromKnight:
            case PromSilver:
                add_step_move(moves, square, -1, forward);
                add_step_move(moves, square, 0, forward);
                add_step_move(moves, square, 1, forward);
                add_step_move(moves, square, -1, 0);
                add_step_move(moves, square, 1, 0);
                add_step_move(moves, square, 0, -forward);
                break;
            case Bishop:
            case PromBishop:
                add_slide_moves(moves, square, -1, -1);
                add_slide_moves(moves, square, -1, 1);
                add_slide_moves(moves, square, 1, -1);
                add_slide_moves(moves, square, 1, 1);
                if (piece.type() == PromBishop) {
                    add_step_move(moves, square, -1, 0);
                    add_step_move(moves, square, 1, 0);
                    add_step_move(moves, square, 0, -1);
                    add_step_move(moves, square, 0, 1);
                }
                break;
            case Rook:
            case PromRook:
                add_slide_moves(moves, square, -1, 0);
                add_slide_moves(moves, square, 1, 0);
                add_slide_moves(moves, square, 0, -1);
                add_slide_moves(moves, square, 0, 1);
                if (piece.type() == PromRook) {
                    add_step_move(moves, square, -1, -1);
                    add_step_move(moves, square, -1, 1);
                    add_step_move(moves, square, 1, -1);
                    add_step_move(moves, square, 1, 1);
                }
                break;
            case King:
                add_step_move(moves, square, -1, -1);
                add_step_move(moves, square, -1, 0);
                add_step_move(moves, square, -1, 1);
                add_step_move(moves, square, 0, -1);
                add_step_move(moves, square, 0, 1);
                add_step_move(moves, square, 1, -1);
                add_step_move(moves, square, 1, 0);
                add_step_move(moves, square, 1, 1);
                break;
            default:
                break;
        }
    }

    add_drop_moves(moves);
    return moves;
}

MoveList Position::generate_legal_moves() {
    return generate_legal_moves(true);
}

MoveList Position::generate_legal_moves(bool enforce_pawn_drop_mate) {
    MoveList legal_moves;
    const auto pseudo_moves = generate_pseudo_legal_moves();
    const KingSafety safety = king_safety(side_to_move_);

    for (int i = 0; i < pseudo_moves.count; ++i) {
        const Move& move = pseudo_moves.moves[i];
        const bool legal = safety.in_check
            ? is_legal_candidate(move, enforce_pawn_drop_mate)
            : is_legal_candidate_fast(move, enforce_pawn_drop_mate, safety.pinned);
        if (legal) {
            legal_moves.push(move);
        }
    }

    return legal_moves;
}

bool Position::is_legal_candidate(const Move& move, bool enforce_pawn_drop_mate) {
    const Color mover = side_to_move_;
    if (!move.is_drop()) {
        if (move.to < 0 || move.to >= 81 || move.from < 0 || move.from >= 81) {
            return false;
        }

        const Piece moving = board_[move.from];
        const Piece target = board_[move.to];
        if (moving.type() == Empty || moving.color() != side_to_move_) {
            return false;
        }
        if (target.type() == King) {
            return false;
        }
        if (!move.promote && must_promote(moving.type(), moving.color(), move.to)) {
            return false;
        }
        if (moving.type() == King) {
            return is_legal_king_move(move, moving, target);
        }
    }

    UndoState undo;
    if (!make_move(move, undo)) {
        return false;
    }

    const bool leaves_king_in_check = is_in_check(mover);
    unmake_move(move, undo);
    if (leaves_king_in_check) {
        return false;
    }

    if (enforce_pawn_drop_mate && is_pawn_drop_mate(move)) {
        return false;
    }

    return true;
}

bool Position::is_legal_candidate_fast(const Move& move, bool enforce_pawn_drop_mate,
                                       const std::array<bool, 81>& pinned) {
    if (move.is_drop()) {
        if (enforce_pawn_drop_mate && is_pawn_drop_mate(move)) {
            return false;
        }
        return true;
    }

    if (move.to < 0 || move.to >= 81 || move.from < 0 || move.from >= 81) {
        return false;
    }

    const Piece moving = board_[move.from];
    const Piece target = board_[move.to];
    if (moving.type() == Empty || moving.color() != side_to_move_) {
        return false;
    }
    if (target.type() == King) {
        return false;
    }
    if (!move.promote && must_promote(moving.type(), moving.color(), move.to)) {
        return false;
    }

    if (moving.type() == King) {
        return is_legal_king_move(move, moving, target);
    }

    if (pinned[move.from] && !is_pinned_move_aligned(move.from, move.to, moving.color())) {
        return false;
    }

    return true;
}

bool Position::is_legal_king_move(const Move& move, Piece moving, Piece target) {
    if (move.is_drop() || move.from < 0 || move.from >= 81 ||
        move.to < 0 || move.to >= 81) {
        return false;
    }
    if (target.type() != Empty && target.color() == moving.color()) {
        return false;
    }
    if (target.type() == King) {
        return false;
    }

    const int old_black_king = black_king_square_;
    const int old_white_king = white_king_square_;
    board_[move.from] = Piece{};
    board_[move.to] = moving;
    if (moving.color() == Black) {
        black_king_square_ = move.to;
    } else {
        white_king_square_ = move.to;
    }

    const bool legal = !is_in_check(moving.color());

    board_[move.from] = moving;
    board_[move.to] = target;
    black_king_square_ = old_black_king;
    white_king_square_ = old_white_king;
    return legal;
}

bool Position::violates_drop_rules(const Move& move) const {
    if (!move.is_drop() || move.to < 0 || move.to >= 81) {
        return true;
    }

    const int rank = move.to / 9;
    if ((move.drop_type == Pawn || move.drop_type == Lance) &&
        ((side_to_move_ == Black && rank == 0) || (side_to_move_ == White && rank == 8))) {
        return true;
    }
    if (move.drop_type == Knight &&
        ((side_to_move_ == Black && rank <= 1) || (side_to_move_ == White && rank >= 7))) {
        return true;
    }

    if (move.drop_type != Pawn) {
        return false;
    }

    const int file = move.to % 9;
    for (int scan_rank = 0; scan_rank < 9; ++scan_rank) {
        const Piece piece = board_[scan_rank * 9 + file];
        if (piece.color() == side_to_move_ && piece.type() == Pawn) {
            return true;
        }
    }

    return false;
}

bool Position::must_promote(PieceType type, Color color, int to) const {
    const int rank = to / 9;
    switch (type) {
        case Pawn:
        case Lance:
            return color == Black ? rank == 0 : rank == 8;
        case Knight:
            return color == Black ? rank <= 1 : rank >= 7;
        default:
            return false;
    }
}

bool Position::is_pawn_drop_mate(const Move& move) const {
    if (!move.is_drop() || move.drop_type != Pawn) {
        return false;
    }

    const int defender_king = king_square(opposite(side_to_move_));
    const int forward = side_to_move_ == Black ? -1 : 1;
    if (defender_king < 0 || move.to + forward * 9 != defender_king) {
        return false;
    }

    Position child = *this;
    if (!child.apply_move(move)) {
        return false;
    }

    const Color defender = child.side_to_move_;
    if (!child.is_in_check(defender)) {
        return false;
    }

    return child.generate_legal_moves(false).empty();
}

Position::KingSafety Position::king_safety(Color color) const {
    KingSafety safety;
    const int king = king_square(color);
    if (king < 0) {
        return safety;
    }

    const Color attacker = opposite(color);
    const int king_file = king % 9;
    const int king_rank = king / 9;
    const int forward = attacker == Black ? -1 : 1;

    auto piece_at = [&](int file, int rank) -> Piece {
        if (!is_inside(file, rank)) {
            return Piece{};
        }
        return board_[rank * 9 + file];
    };

    auto has_attacker = [&](int attack_file_delta, int attack_rank_delta,
                            auto matches) -> bool {
        const Piece piece = piece_at(
            king_file - attack_file_delta,
            king_rank - attack_rank_delta
        );
        return piece.type() != Empty && piece.color() == attacker && matches(piece.type());
    };

    auto is_gold_like = [](PieceType type) {
        return type == Gold || type == PromPawn || type == PromLance ||
               type == PromKnight || type == PromSilver;
    };

    if (has_attacker(0, forward, [](PieceType type) { return type == Pawn; }) ||
        has_attacker(-1, forward * 2, [](PieceType type) { return type == Knight; }) ||
        has_attacker(1, forward * 2, [](PieceType type) { return type == Knight; })) {
        safety.in_check = true;
    }

    const int silver_deltas[][2] = {
        {-1, forward}, {0, forward}, {1, forward},
        {-1, -forward}, {1, -forward},
    };
    for (const auto& delta : silver_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == Silver; })) {
            safety.in_check = true;
        }
    }

    const int gold_deltas[][2] = {
        {-1, forward}, {0, forward}, {1, forward},
        {-1, 0}, {1, 0}, {0, -forward},
    };
    for (const auto& delta : gold_deltas) {
        if (has_attacker(delta[0], delta[1], is_gold_like)) {
            safety.in_check = true;
        }
    }

    const int king_deltas[][2] = {
        {-1, -1}, {-1, 0}, {-1, 1},
        {0, -1}, {0, 1},
        {1, -1}, {1, 0}, {1, 1},
    };
    for (const auto& delta : king_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == King; })) {
            safety.in_check = true;
        }
    }

    const int horse_step_deltas[][2] = {
        {-1, 0}, {1, 0}, {0, -1}, {0, 1},
    };
    for (const auto& delta : horse_step_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == PromBishop; })) {
            safety.in_check = true;
        }
    }

    const int dragon_step_deltas[][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1},
    };
    for (const auto& delta : dragon_step_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == PromRook; })) {
            safety.in_check = true;
        }
    }

    const int directions[][2] = {
        {-1, -1}, {-1, 0}, {-1, 1},
        {0, -1}, {0, 1},
        {1, -1}, {1, 0}, {1, 1},
    };

    for (const auto& direction : directions) {
        const int file_delta = direction[0];
        const int rank_delta = direction[1];
        int file = king_file + file_delta;
        int rank = king_rank + rank_delta;
        int candidate = -1;

        while (is_inside(file, rank)) {
            const int square = rank * 9 + file;
            const Piece piece = board_[square];
            if (piece.type() != Empty) {
                if (piece.color() == color) {
                    if (candidate >= 0) {
                        break;
                    }
                    candidate = square;
                } else {
                    const bool slider = is_pin_slider(
                        piece.type(), piece.color(), file_delta, rank_delta
                    );
                    if (slider) {
                        if (candidate >= 0) {
                            safety.pinned[candidate] = true;
                        } else {
                            safety.in_check = true;
                        }
                    }
                    break;
                }
            }

            file += file_delta;
            rank += rank_delta;
        }
    }

    return safety;
}

bool Position::is_pinned_move_aligned(int from, int to, Color color) const {
    const int king = king_square(color);
    if (king < 0) {
        return false;
    }

    const int king_file = king % 9;
    const int king_rank = king / 9;
    const int from_file = from % 9;
    const int from_rank = from / 9;
    const int to_file = to % 9;
    const int to_rank = to / 9;
    const int from_file_delta = from_file - king_file;
    const int from_rank_delta = from_rank - king_rank;
    const int to_file_delta = to_file - king_file;
    const int to_rank_delta = to_rank - king_rank;

    const int file_direction = (from_file_delta > 0) - (from_file_delta < 0);
    const int rank_direction = (from_rank_delta > 0) - (from_rank_delta < 0);
    if (file_direction == 0 && rank_direction == 0) {
        return false;
    }

    if (file_direction == 0) {
        return to_file_delta == 0 &&
               ((to_rank_delta > 0) - (to_rank_delta < 0)) == rank_direction;
    }
    if (rank_direction == 0) {
        return to_rank_delta == 0 &&
               ((to_file_delta > 0) - (to_file_delta < 0)) == file_direction;
    }
    return std::abs(to_file_delta) == std::abs(to_rank_delta) &&
           ((to_file_delta > 0) - (to_file_delta < 0)) == file_direction &&
           ((to_rank_delta > 0) - (to_rank_delta < 0)) == rank_direction;
}

bool Position::is_pin_slider(PieceType type, Color attacker, int file_delta,
                             int rank_delta) const {
    const bool diagonal = file_delta != 0 && rank_delta != 0;
    if (diagonal) {
        return type == Bishop || type == PromBishop;
    }

    if (type == Rook || type == PromRook) {
        return true;
    }

    const int forward = attacker == Black ? -1 : 1;
    return file_delta == 0 && rank_delta == -forward && type == Lance;
}

bool Position::is_in_check(Color color) const {
    const int king = king_square(color);
    if (king < 0) {
        return false;
    }
    return is_square_attacked(king, opposite(color));
}

bool Position::is_square_attacked(int square, Color by_color) const {
    const int target_file = square % 9;
    const int target_rank = square / 9;
    const int forward = by_color == Black ? -1 : 1;

    auto piece_at = [&](int file, int rank) -> Piece {
        if (!is_inside(file, rank)) {
            return Piece{};
        }
        return board_[rank * 9 + file];
    };

    auto has_attacker = [&](int attack_file_delta, int attack_rank_delta,
                            auto matches) -> bool {
        const Piece piece = piece_at(
            target_file - attack_file_delta,
            target_rank - attack_rank_delta
        );
        return piece.type() != Empty && piece.color() == by_color && matches(piece.type());
    };

    auto is_gold_like = [](PieceType type) {
        return type == Gold || type == PromPawn || type == PromLance ||
               type == PromKnight || type == PromSilver;
    };

    if (has_attacker(0, forward, [](PieceType type) { return type == Pawn; })) {
        return true;
    }

    if (has_attacker(-1, forward * 2, [](PieceType type) { return type == Knight; }) ||
        has_attacker(1, forward * 2, [](PieceType type) { return type == Knight; })) {
        return true;
    }

    const int silver_deltas[][2] = {
        {-1, forward}, {0, forward}, {1, forward},
        {-1, -forward}, {1, -forward},
    };
    for (const auto& delta : silver_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == Silver; })) {
            return true;
        }
    }

    const int gold_deltas[][2] = {
        {-1, forward}, {0, forward}, {1, forward},
        {-1, 0}, {1, 0}, {0, -forward},
    };
    for (const auto& delta : gold_deltas) {
        if (has_attacker(delta[0], delta[1], is_gold_like)) {
            return true;
        }
    }

    const int king_deltas[][2] = {
        {-1, -1}, {-1, 0}, {-1, 1},
        {0, -1}, {0, 1},
        {1, -1}, {1, 0}, {1, 1},
    };
    for (const auto& delta : king_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == King; })) {
            return true;
        }
    }

    const int horse_step_deltas[][2] = {
        {-1, 0}, {1, 0}, {0, -1}, {0, 1},
    };
    for (const auto& delta : horse_step_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == PromBishop; })) {
            return true;
        }
    }

    const int dragon_step_deltas[][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1},
    };
    for (const auto& delta : dragon_step_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == PromRook; })) {
            return true;
        }
    }

    auto scan = [&](int file_delta, int rank_delta) -> bool {
        int file = target_file + file_delta;
        int rank = target_rank + rank_delta;
        while (is_inside(file, rank)) {
            const Piece piece = board_[rank * 9 + file];
            if (piece.type() != Empty) {
                if (piece.color() != by_color) {
                    return false;
                }

                const bool diagonal = file_delta != 0 && rank_delta != 0;
                if (diagonal) {
                    return piece.type() == Bishop || piece.type() == PromBishop;
                }

                if (piece.type() == Rook || piece.type() == PromRook) {
                    return true;
                }

                const bool lance_direction = file_delta == 0 && rank_delta == -forward;
                return lance_direction && piece.type() == Lance;
            }

            file += file_delta;
            rank += rank_delta;
        }
        return false;
    };

    const int slide_deltas[][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1},
        {-1, 0}, {1, 0}, {0, -1}, {0, 1},
    };
    for (const auto& delta : slide_deltas) {
        if (scan(delta[0], delta[1])) {
            return true;
        }
    }

    return false;
}

bool Position::attacks_square_from(int from, Piece piece, int target) const {
    const int forward = piece.color() == Black ? -1 : 1;
    switch (piece.type()) {
        case Pawn:
            return attacks_step(from, target, 0, forward);
        case Lance:
            return attacks_slide(from, target, 0, forward);
        case Knight:
            return attacks_step(from, target, -1, forward * 2) ||
                   attacks_step(from, target, 1, forward * 2);
        case Silver:
            return attacks_step(from, target, -1, forward) ||
                   attacks_step(from, target, 0, forward) ||
                   attacks_step(from, target, 1, forward) ||
                   attacks_step(from, target, -1, -forward) ||
                   attacks_step(from, target, 1, -forward);
        case Gold:
        case PromPawn:
        case PromLance:
        case PromKnight:
        case PromSilver:
            return attacks_step(from, target, -1, forward) ||
                   attacks_step(from, target, 0, forward) ||
                   attacks_step(from, target, 1, forward) ||
                   attacks_step(from, target, -1, 0) ||
                   attacks_step(from, target, 1, 0) ||
                   attacks_step(from, target, 0, -forward);
        case Bishop:
            return attacks_slide(from, target, -1, -1) ||
                   attacks_slide(from, target, -1, 1) ||
                   attacks_slide(from, target, 1, -1) ||
                   attacks_slide(from, target, 1, 1);
        case PromBishop:
            return attacks_slide(from, target, -1, -1) ||
                   attacks_slide(from, target, -1, 1) ||
                   attacks_slide(from, target, 1, -1) ||
                   attacks_slide(from, target, 1, 1) ||
                   attacks_step(from, target, -1, 0) ||
                   attacks_step(from, target, 1, 0) ||
                   attacks_step(from, target, 0, -1) ||
                   attacks_step(from, target, 0, 1);
        case Rook:
            return attacks_slide(from, target, -1, 0) ||
                   attacks_slide(from, target, 1, 0) ||
                   attacks_slide(from, target, 0, -1) ||
                   attacks_slide(from, target, 0, 1);
        case PromRook:
            return attacks_slide(from, target, -1, 0) ||
                   attacks_slide(from, target, 1, 0) ||
                   attacks_slide(from, target, 0, -1) ||
                   attacks_slide(from, target, 0, 1) ||
                   attacks_step(from, target, -1, -1) ||
                   attacks_step(from, target, -1, 1) ||
                   attacks_step(from, target, 1, -1) ||
                   attacks_step(from, target, 1, 1);
        case King:
            return attacks_step(from, target, -1, -1) ||
                   attacks_step(from, target, -1, 0) ||
                   attacks_step(from, target, -1, 1) ||
                   attacks_step(from, target, 0, -1) ||
                   attacks_step(from, target, 0, 1) ||
                   attacks_step(from, target, 1, -1) ||
                   attacks_step(from, target, 1, 0) ||
                   attacks_step(from, target, 1, 1);
        default:
            return false;
    }
}

bool Position::attacks_step(int from, int target, int file_delta, int rank_delta) const {
    const int file = from % 9 + file_delta;
    const int rank = from / 9 + rank_delta;
    return is_inside(file, rank) && target == rank * 9 + file;
}

bool Position::attacks_slide(int from, int target, int file_delta, int rank_delta) const {
    int file = from % 9 + file_delta;
    int rank = from / 9 + rank_delta;
    while (is_inside(file, rank)) {
        const int square = rank * 9 + file;
        if (square == target) {
            return true;
        }
        if (board_[square].type() != Empty) {
            return false;
        }
        file += file_delta;
        rank += rank_delta;
    }
    return false;
}

int Position::king_square(Color color) const {
    return color == Black ? black_king_square_ : white_king_square_;
}

std::string Position::move_to_usi(const Move& move) const {
    if (move.is_drop()) {
        char piece = 'P';
        switch (move.drop_type) {
            case Pawn: piece = 'P'; break;
            case Lance: piece = 'L'; break;
            case Knight: piece = 'N'; break;
            case Silver: piece = 'S'; break;
            case Gold: piece = 'G'; break;
            case Bishop: piece = 'B'; break;
            case Rook: piece = 'R'; break;
            default: piece = '?'; break;
        }
        return std::string(1, piece) + "*" + square_to_usi(move.to);
    }

    std::string usi = square_to_usi(move.from) + square_to_usi(move.to);
    if (move.promote) {
        usi += "+";
    }
    return usi;
}

void Position::add_step_move(MoveList& moves, int from, int file_delta,
                             int rank_delta) const {
    const int file = from % 9;
    const int rank = from / 9;
    const int to_file = file + file_delta;
    const int to_rank = rank + rank_delta;
    if (!is_inside(to_file, to_rank)) {
        return;
    }

    const int to = to_rank * 9 + to_file;
    const Piece target = board_[to];
    if (target.type() != Empty && target.color() == side_to_move_) {
        return;
    }
    add_move_with_optional_promotion(moves, from, to);
}

void Position::add_slide_moves(MoveList& moves, int from, int file_delta,
                               int rank_delta) const {
    int file = from % 9 + file_delta;
    int rank = from / 9 + rank_delta;
    while (is_inside(file, rank)) {
        const int to = rank * 9 + file;
        const Piece target = board_[to];
        if (target.type() != Empty && target.color() == side_to_move_) {
            break;
        }

        add_move_with_optional_promotion(moves, from, to);
        if (target.type() != Empty) {
            break;
        }

        file += file_delta;
        rank += rank_delta;
    }
}

void Position::add_move_with_optional_promotion(MoveList& moves, int from,
                                                int to) const {
    const Piece moving = board_[from];
    const bool promotion_available = can_promote(moving.type()) &&
        (is_promotion_zone(moving.color(), from) || is_promotion_zone(moving.color(), to));

    moves.push(Move{from, to, Empty, false});
    if (promotion_available) {
        moves.push(Move{from, to, Empty, true});
    }
}

void Position::add_drop_moves(MoveList& moves) const {
    const auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
    constexpr PieceType hand_types[] = {Pawn, Lance, Knight, Silver, Gold, Bishop, Rook};
    bool has_hand = false;
    for (int i = 0; i < 7; ++i) {
        if (hand[i] > 0) {
            has_hand = true;
            break;
        }
    }
    if (!has_hand) {
        return;
    }

    std::array<std::int8_t, 81> empty_squares;
    int empty_count = 0;
    bool pawn_file[9] = {};

    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.type() == Empty) {
            empty_squares[empty_count++] = static_cast<std::int8_t>(square);
        } else if (piece.color() == side_to_move_ && piece.type() == Pawn) {
            pawn_file[square % 9] = true;
        }
    }

    for (int i = 0; i < 7; ++i) {
        if (hand[i] <= 0) {
            continue;
        }

        const PieceType type = hand_types[i];
        for (int j = 0; j < empty_count; ++j) {
            const int to = empty_squares[j];
            const int rank = to / 9;
            if ((type == Pawn || type == Lance) &&
                ((side_to_move_ == Black && rank == 0) ||
                 (side_to_move_ == White && rank == 8))) {
                continue;
            }
            if (type == Knight &&
                ((side_to_move_ == Black && rank <= 1) ||
                 (side_to_move_ == White && rank >= 7))) {
                continue;
            }
            if (type == Pawn && pawn_file[to % 9]) {
                continue;
            }
            moves.push(Move{-1, to, type, false});
        }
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
