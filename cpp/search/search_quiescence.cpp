#include "search.hpp"

#include <array>
#include <chrono>

namespace ruto {

namespace {

// 静止探索の実装。通常探索本体から呼ばれる葉の安定化だけをここに集約する。
constexpr int MATE_SCORE = 100'000'000;
constexpr int QUIESCENCE_MAX_PLY = 5;
constexpr int STABILITY_QUIET_MAX_PLY = 1;

}  // namespace

int Searcher::quiescence(Position& position, int alpha, int beta, int ply,
                         bool in_check_known, bool known_in_check) {
    // 捕獲・成りに加え、玉周辺の最小破綻コストを下げる静かな手を少数読む。
#ifdef RUTO_SEARCH_PROFILE
    const auto quiescence_started = std::chrono::steady_clock::now();
#endif
    ++qnodes_;
#ifdef RUTO_SEARCH_PROFILE
    ++search_profile_data.leaf_nodes;
    ++search_profile_data.quiescence_calls;
#endif
    if (should_stop()) {
        return 0;
    }

    const Color side = position.side_to_move();
#if defined(RUTO_SEARCH_PROFILE) && defined(RUTO_PROFILE_QSTANDPAT_BREAKDOWN)
    const auto stand_pat_setup_finished = std::chrono::steady_clock::now();
    const auto in_check_started = std::chrono::steady_clock::now();
#endif
    const bool in_check = in_check_known ? known_in_check : position.is_in_check(side);
#if defined(RUTO_SEARCH_PROFILE) && defined(RUTO_PROFILE_QSTANDPAT_BREAKDOWN)
    const auto in_check_finished = std::chrono::steady_clock::now();
#endif
#ifdef RUTO_SEARCH_PROFILE
    if (in_check) {
        ++search_profile_data.quiescence_in_check_calls;
    }
#endif
    if (!in_check) {
#if defined(RUTO_SEARCH_PROFILE) && defined(RUTO_PROFILE_QSTANDPAT_BREAKDOWN)
        const auto static_score_started = std::chrono::steady_clock::now();
#endif
        const int stand_pat = static_score_for_side_to_move(position);
#if defined(RUTO_SEARCH_PROFILE) && defined(RUTO_PROFILE_QSTANDPAT_BREAKDOWN)
        const auto static_score_finished = std::chrono::steady_clock::now();
#endif
        if (stand_pat >= beta) {
#ifdef RUTO_SEARCH_PROFILE
            ++search_profile_data.quiescence_stand_pat_cutoffs;
            search_profile_data.quiescence_stand_pat_cutoff_ns +=
                profile_elapsed_ns(quiescence_started);
#ifdef RUTO_PROFILE_QSTANDPAT_BREAKDOWN
            search_profile_data.quiescence_stand_pat_setup_ns +=
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    stand_pat_setup_finished - quiescence_started
                ).count();
            search_profile_data.quiescence_stand_pat_in_check_ns +=
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    in_check_finished - in_check_started
                ).count();
            search_profile_data.quiescence_stand_pat_static_score_ns +=
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    static_score_finished - static_score_started
                ).count();
#endif
#endif
            return stand_pat;
        }
        if (stand_pat > alpha) {
            alpha = stand_pat;
        }
    }
    if (ply >= QUIESCENCE_MAX_PLY) {
#ifdef RUTO_SEARCH_PROFILE
        ++search_profile_data.quiescence_max_ply_returns;
#endif
        return in_check ? score_for_side_to_move(position) : alpha;
    }

    if (!in_check) {
        const Position::KingSafety safety = position.king_safety(side);
        bool searched = false;
        int cutoff_score = 0;
        if (!search_quiescence_tactical_moves(position, alpha, beta, ply,
                                              safety.in_check, safety.pinned,
                                              searched, cutoff_score)) {
            return stopped_ ? 0 : cutoff_score;
        }
#ifdef RUTO_SEARCH_PROFILE
        if (!searched) {
            ++search_profile_data.quiescence_tactical_no_moves;
        }
#endif
    } else {
#ifndef RUTO_DISABLE_EVASION_GENERATION
        MoveList pseudo_moves = position.generate_evasion_pseudo_legal_moves();
#else
        MoveList pseudo_moves = position.generate_pseudo_legal_moves();
#endif
#ifdef RUTO_SEARCH_PROFILE
        search_profile_data.quiescence_tactical_generated += pseudo_moves.count;
#endif
        const Position::KingSafety safety = position.king_safety(side);

        bool searched = false;
        for (int i = 0; i < pseudo_moves.count; ++i) {
            const Move& move = pseudo_moves.moves[i];
            const bool legal = safety.in_check
                ? position.is_legal_candidate(move, true)
                : position.is_legal_candidate_fast(move, true, safety.pinned);
            if (!legal) {
                continue;
            }
#ifdef RUTO_SEARCH_PROFILE
            ++search_profile_data.quiescence_tactical_legal;
#endif

            UndoState undo;
            if (!position.make_move(move, undo)) {
                continue;
            }
            searched = true;
#ifdef RUTO_SEARCH_PROFILE
            ++search_profile_data.quiescence_tactical_searched;
#endif
            const bool child_in_check = move_gives_check_after_make(position, move);
            const int score = -quiescence(position, -beta, -alpha, ply + 1,
                                          true, child_in_check);
            position.unmake_move(move, undo);
            if (stopped_) {
                return 0;
            }
            if (score >= beta) {
#ifdef RUTO_SEARCH_PROFILE
                ++search_profile_data.quiescence_tactical_beta_cutoffs;
#endif
                return score;
            }
            if (score > alpha) {
                alpha = score;
            }
        }
        if (!searched) {
#ifdef RUTO_SEARCH_PROFILE
            ++search_profile_data.quiescence_checkmates;
#endif
            return -MATE_SCORE;
        }
    }

    if (!in_check && ply < STABILITY_QUIET_MAX_PLY) {
        const MoveList quiet_moves = position.generate_quiet_pseudo_legal_moves();
#ifdef RUTO_SEARCH_PROFILE
        search_profile_data.quiescence_quiet_generated += quiet_moves.count;
#endif
        const Position::KingSafety quiet_safety = position.king_safety(side);
        for (int i = 0; i < quiet_moves.count; ++i) {
            const Move& move = quiet_moves.moves[i];
            const bool legal = quiet_safety.in_check
                ? position.is_legal_candidate(move, true)
                : position.is_legal_candidate_fast(move, true, quiet_safety.pinned);
            if (!legal) {
                continue;
            }
#ifdef RUTO_SEARCH_PROFILE
            ++search_profile_data.quiescence_quiet_legal;
#endif
            if (!is_stability_extension_move(position, move, -1, -1)) {
                continue;
            }
#ifdef RUTO_SEARCH_PROFILE
            ++search_profile_data.quiescence_quiet_accepted;
#endif

            UndoState undo;
            if (!position.make_move(move, undo)) {
                continue;
            }
#ifdef RUTO_SEARCH_PROFILE
            ++search_profile_data.quiescence_quiet_searched;
#endif
            const bool child_in_check = move_gives_check_after_make(position, move);
            const int score = -quiescence(position, -beta, -alpha, ply + 1,
                                          true, child_in_check);
            position.unmake_move(move, undo);
            if (stopped_) {
                return 0;
            }
            if (score >= beta) {
#ifdef RUTO_SEARCH_PROFILE
                ++search_profile_data.quiescence_quiet_beta_cutoffs;
#endif
                return score;
            }
            if (score > alpha) {
                alpha = score;
            }
        }
    }

    return alpha;
}

bool Searcher::search_quiescence_tactical_moves(Position& position, int& alpha, int beta,
                                                int ply, bool safety_in_check,
                                                const std::array<bool, 81>& pinned,
                                                bool& searched, int& cutoff_score) {
    // 静止探索専用の遅延生成。旧生成順を保ち、beta cutoffで残りの生成を止める。
    for (int square = 0; square < 81; ++square) {
        const Piece piece = position.board_[square];
        if (piece.type() == Empty || piece.color() != position.side_to_move_) {
            continue;
        }

        const int forward = piece.color() == Black ? -1 : 1;
        switch (piece.type()) {
            case Pawn:
                if (!search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 0, forward)) {
                    return false;
                }
                break;
            case Lance:
                if (!search_quiescence_tactical_slide(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 0, forward)) {
                    return false;
                }
                break;
            case Knight:
                if (!search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, -1, forward * 2) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 1, forward * 2)) {
                    return false;
                }
                break;
            case Silver:
                if (!search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, -1, forward) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 0, forward) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 1, forward) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, -1, -forward) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 1, -forward)) {
                    return false;
                }
                break;
            case Gold:
            case PromPawn:
            case PromLance:
            case PromKnight:
            case PromSilver:
                if (!search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, -1, forward) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 0, forward) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 1, forward) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, -1, 0) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 1, 0) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 0, -forward)) {
                    return false;
                }
                break;
            case Bishop:
            case PromBishop:
                if (!search_quiescence_tactical_slide(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, -1, -1) ||
                    !search_quiescence_tactical_slide(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, -1, 1) ||
                    !search_quiescence_tactical_slide(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 1, -1) ||
                    !search_quiescence_tactical_slide(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 1, 1)) {
                    return false;
                }
                if (piece.type() == PromBishop &&
                    (!search_quiescence_tactical_step(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, -1, 0) ||
                     !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 1, 0) ||
                     !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 0, -1) ||
                     !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 0, 1))) {
                    return false;
                }
                break;
            case Rook:
            case PromRook:
                if (!search_quiescence_tactical_slide(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, -1, 0) ||
                    !search_quiescence_tactical_slide(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 1, 0) ||
                    !search_quiescence_tactical_slide(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 0, -1) ||
                    !search_quiescence_tactical_slide(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 0, 1)) {
                    return false;
                }
                if (piece.type() == PromRook &&
                    (!search_quiescence_tactical_step(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, -1, -1) ||
                     !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, -1, 1) ||
                     !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 1, -1) ||
                     !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                      safety_in_check, pinned, searched,
                                                      cutoff_score, square, 1, 1))) {
                    return false;
                }
                break;
            case King:
                if (!search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, -1, -1) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, -1, 0) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, -1, 1) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 0, -1) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 0, 1) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 1, -1) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 1, 0) ||
                    !search_quiescence_tactical_step(position, alpha, beta, ply,
                                                     safety_in_check, pinned, searched,
                                                     cutoff_score, square, 1, 1)) {
                    return false;
                }
                break;
            default:
                break;
        }
    }
    return true;
}

bool Searcher::search_quiescence_tactical_step(Position& position, int& alpha, int beta,
                                               int ply, bool safety_in_check,
                                               const std::array<bool, 81>& pinned,
                                               bool& searched, int& cutoff_score,
                                               int from, int file_delta,
                                               int rank_delta) {
    const int file = from % 9;
    const int rank = from / 9;
    const int to_file = file + file_delta;
    const int to_rank = rank + rank_delta;
    if (!position.is_inside(to_file, to_rank)) {
        return true;
    }

    const int to = to_rank * 9 + to_file;
    const Piece target = position.board_[to];
    if (target.type() != Empty && target.color() == position.side_to_move_) {
        return true;
    }
    return search_quiescence_tactical_move(position, alpha, beta, ply, safety_in_check,
                                           pinned, searched, cutoff_score, from, to);
}

bool Searcher::search_quiescence_tactical_slide(Position& position, int& alpha, int beta,
                                                int ply, bool safety_in_check,
                                                const std::array<bool, 81>& pinned,
                                                bool& searched, int& cutoff_score,
                                                int from, int file_delta,
                                                int rank_delta) {
    int file = from % 9 + file_delta;
    int rank = from / 9 + rank_delta;
    while (position.is_inside(file, rank)) {
        const int to = rank * 9 + file;
        const Piece target = position.board_[to];
        if (target.type() != Empty && target.color() == position.side_to_move_) {
            break;
        }

        if (!search_quiescence_tactical_move(position, alpha, beta, ply, safety_in_check,
                                             pinned, searched, cutoff_score, from, to)) {
            return false;
        }
        if (target.type() != Empty) {
            break;
        }

        file += file_delta;
        rank += rank_delta;
    }
    return true;
}

bool Searcher::search_quiescence_tactical_move(Position& position, int& alpha, int beta,
                                               int ply, bool safety_in_check,
                                               const std::array<bool, 81>& pinned,
                                               bool& searched, int& cutoff_score,
                                               int from, int to) {
    const Piece moving = position.board_[from];
    const Piece target = position.board_[to];
    const bool is_capture = target.type() != Empty;
    const bool promotion_available = position.can_promote(moving.type()) &&
        (position.is_promotion_zone(moving.color(), from) ||
         position.is_promotion_zone(moving.color(), to));
    const bool promotion_required = position.must_promote(moving.type(), moving.color(), to);

    if (is_capture && !promotion_required &&
        !search_quiescence_tactical_candidate(position, alpha, beta, ply, safety_in_check,
                                              pinned, searched, cutoff_score,
                                              Move{from, to, Empty, false})) {
        return false;
    }
    if (promotion_available &&
        !search_quiescence_tactical_candidate(position, alpha, beta, ply, safety_in_check,
                                              pinned, searched, cutoff_score,
                                              Move{from, to, Empty, true})) {
        return false;
    }
    return true;
}

bool Searcher::search_quiescence_tactical_candidate(Position& position, int& alpha,
                                                    int beta, int ply,
                                                    bool safety_in_check,
                                                    const std::array<bool, 81>& pinned,
                                                    bool& searched, int& cutoff_score,
                                                    const Move& move) {
#ifdef RUTO_SEARCH_PROFILE
    ++search_profile_data.quiescence_tactical_generated;
#endif
    const bool legal = safety_in_check
        ? position.is_legal_candidate(move, true)
        : position.is_legal_candidate_fast(move, true, pinned);
    if (!legal) {
        return true;
    }
#ifdef RUTO_SEARCH_PROFILE
    ++search_profile_data.quiescence_tactical_legal;
#endif

    UndoState undo;
    if (!position.make_move(move, undo)) {
        return true;
    }
    searched = true;
#ifdef RUTO_SEARCH_PROFILE
    ++search_profile_data.quiescence_tactical_searched;
#endif
    const bool child_in_check = move_gives_check_after_make(position, move);
    const int score = -quiescence(position, -beta, -alpha, ply + 1, true, child_in_check);
    position.unmake_move(move, undo);
    if (stopped_) {
        return false;
    }
    if (score >= beta) {
#ifdef RUTO_SEARCH_PROFILE
        ++search_profile_data.quiescence_tactical_beta_cutoffs;
#endif
        cutoff_score = score;
        return false;
    }
    if (score > alpha) {
        alpha = score;
    }
    return true;
}

}  // namespace ruto
