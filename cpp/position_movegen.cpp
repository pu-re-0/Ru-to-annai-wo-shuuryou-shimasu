#include "position.hpp"

#include "position_common.hpp"

#include <array>
#ifdef RUTO_SEARCH_PROFILE
#include <chrono>
#endif
#include <cstdlib>

namespace ruto {

#ifdef RUTO_SEARCH_PROFILE
namespace {

MovegenProfile movegen_profile_data;

long long movegen_ns_since(std::chrono::steady_clock::time_point started) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - started
    ).count();
}

}  // namespace

void reset_movegen_profile() {
    movegen_profile_data = MovegenProfile{};
}

const MovegenProfile& movegen_profile() {
    return movegen_profile_data;
}
#endif

MoveList Position::generate_pseudo_legal_moves() const {
#ifdef RUTO_SEARCH_PROFILE
    const auto pseudo_started = std::chrono::steady_clock::now();
#endif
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
#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.pseudo_ns += movegen_ns_since(pseudo_started);
    ++movegen_profile_data.pseudo_calls;
    movegen_profile_data.pseudo_moves += moves.count;
#endif
    return moves;
}

MoveList Position::generate_legal_moves() {
    return generate_legal_moves(true);
}

MoveList Position::generate_legal_moves(bool enforce_pawn_drop_mate) {
#ifdef RUTO_SEARCH_PROFILE
    ++movegen_profile_data.legal_calls;
#endif
    MoveList legal_moves;
    const auto pseudo_moves = generate_pseudo_legal_moves();
#ifdef RUTO_SEARCH_PROFILE
    const auto safety_started = std::chrono::steady_clock::now();
#endif
    const KingSafety safety = king_safety(side_to_move_);
#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.king_safety_ns += movegen_ns_since(safety_started);
    ++movegen_profile_data.king_safety_calls;
#endif

    for (int i = 0; i < pseudo_moves.count; ++i) {
        const Move& move = pseudo_moves.moves[i];
#ifdef RUTO_SEARCH_PROFILE
        bool legal = false;
        if (safety.in_check) {
            const auto candidate_started = std::chrono::steady_clock::now();
            legal = is_legal_candidate(move, enforce_pawn_drop_mate);
            movegen_profile_data.candidate_full_ns += movegen_ns_since(candidate_started);
            ++movegen_profile_data.candidate_full_calls;
        } else {
            const auto candidate_started = std::chrono::steady_clock::now();
            legal = is_legal_candidate_fast(move, enforce_pawn_drop_mate, safety.pinned);
            movegen_profile_data.candidate_fast_ns += movegen_ns_since(candidate_started);
            ++movegen_profile_data.candidate_fast_calls;
        }
#else
        const bool legal = safety.in_check
            ? is_legal_candidate(move, enforce_pawn_drop_mate)
            : is_legal_candidate_fast(move, enforce_pawn_drop_mate, safety.pinned);
#endif
        if (legal) {
            legal_moves.push(move);
        }
    }

#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.legal_moves += legal_moves.count;
#endif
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
        if (enforce_pawn_drop_mate && move.drop_type == Pawn && is_pawn_drop_mate(move)) {
            return false;
        }
        return true;
    }

    const Piece moving = board_[move.from];
    const Piece target = board_[move.to];
    if (target.type() == King) {
        return false;
    }

    if (moving.type() == King) {
        return is_legal_king_move(move, moving, target);
    }

    if (pinned[move.from] && !is_pinned_move_aligned(move.from, move.to, side_to_move_)) {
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
#ifdef RUTO_SEARCH_PROFILE
    const auto pawn_drop_started = std::chrono::steady_clock::now();
    ++movegen_profile_data.pawn_drop_mate_calls;
#endif
    if (!move.is_drop() || move.drop_type != Pawn) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.pawn_drop_mate_ns += movegen_ns_since(pawn_drop_started);
#endif
        return false;
    }

    const int defender_king = king_square(opposite(side_to_move_));
    const int forward = side_to_move_ == Black ? -1 : 1;
    if (defender_king < 0 || move.to + forward * 9 != defender_king) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.pawn_drop_mate_ns += movegen_ns_since(pawn_drop_started);
#endif
        return false;
    }

    Position child = *this;
    if (!child.apply_move(move)) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.pawn_drop_mate_ns += movegen_ns_since(pawn_drop_started);
#endif
        return false;
    }

    const Color defender = child.side_to_move_;
    if (!child.is_in_check(defender)) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.pawn_drop_mate_ns += movegen_ns_since(pawn_drop_started);
#endif
        return false;
    }

#ifdef RUTO_SEARCH_PROFILE
    ++movegen_profile_data.pawn_drop_mate_recursive_calls;
#endif
    const bool mate = child.generate_legal_moves(false).empty();
#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.pawn_drop_mate_ns += movegen_ns_since(pawn_drop_started);
#endif
    return mate;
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
    const bool promotion_required = must_promote(moving.type(), moving.color(), to);

    if (!promotion_required) {
        moves.push(Move{from, to, Empty, false});
    }
    if (promotion_available) {
        moves.push(Move{from, to, Empty, true});
    }
}

void Position::add_drop_moves(MoveList& moves) const {
#ifdef RUTO_SEARCH_PROFILE
    const auto drop_started = std::chrono::steady_clock::now();
    ++movegen_profile_data.drop_generation_calls;
#endif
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
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.drop_generation_ns += movegen_ns_since(drop_started);
#endif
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
#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.drop_generation_ns += movegen_ns_since(drop_started);
#endif
}


}  // namespace ruto
