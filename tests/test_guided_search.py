import threading
import time
import unittest

import cshogi

from engine.evaluate import evaluate
from engine.guided import GuidedSearchConfig, GuidedSearcher
from engine.search import (
    TT_EXACT,
    TT_LOWER,
    TT_UPPER,
    MoveOrdering,
    SearchContext,
    SearchLimits,
    SearchResult,
    Searcher,
    TranspositionEntry,
)


class MoveOrderingTest(unittest.TestCase):
    def test_orders_captures_and_promotions_before_quiet_moves(self) -> None:
        board = cshogi.Board()
        board.set_position("startpos moves 7g7f 3c3d")
        ordering = MoveOrdering()

        ordered_moves = [
            cshogi.move_to_usi(move)
            for move in ordering.order(board, list(board.legal_moves))
        ]

        self.assertEqual(ordered_moves[0], "8h2b+")
        self.assertLess(ordered_moves.index("8h2b+"), ordered_moves.index("1g1f"))

    def test_orders_transposition_best_move_first(self) -> None:
        board = cshogi.Board()
        ordering = MoveOrdering()
        moves = list(board.legal_moves)
        tt_move = next(move for move in moves if cshogi.move_to_usi(move) == "1g1f")

        ordered_moves = ordering.order(board, moves, tt_move=tt_move)

        self.assertEqual(ordered_moves[0], tt_move)

    def test_orders_killer_move_before_other_quiet_moves(self) -> None:
        board = cshogi.Board()
        ordering = MoveOrdering()
        moves = list(board.legal_moves)
        killer = next(move for move in moves if cshogi.move_to_usi(move) == "1g1f")
        other_quiet = next(move for move in moves if cshogi.move_to_usi(move) == "9g9f")

        ordered_moves = ordering.order(board, moves, killer_moves=(killer,))

        self.assertLess(ordered_moves.index(killer), ordered_moves.index(other_quiet))


class TranspositionTableTest(unittest.TestCase):
    def test_exact_entry_reuses_score_without_searching_children(self) -> None:
        board = cshogi.Board()
        searcher = Searcher()
        move = next(iter(board.legal_moves))
        searcher.transposition_table[board.zobrist_hash()] = TranspositionEntry(
            depth=2,
            score=123,
            bound=TT_EXACT,
            best_move=move,
        )
        context = SearchContext(SearchLimits(time_limit=1.0, max_depth=2))

        score = searcher._negamax(board, 2, -1000, 1000, context, evaluate(board), 0)

        self.assertEqual(score, 123)
        self.assertEqual(context.nodes, 1)

    def test_lower_and_upper_entries_cut_when_bounds_match_window(self) -> None:
        board = cshogi.Board()
        move = next(iter(board.legal_moves))

        lower_searcher = Searcher()
        lower_searcher.transposition_table[board.zobrist_hash()] = TranspositionEntry(
            depth=2,
            score=50,
            bound=TT_LOWER,
            best_move=move,
        )
        lower_context = SearchContext(SearchLimits(time_limit=1.0, max_depth=2))
        lower_score = lower_searcher._negamax(
            board,
            2,
            -100,
            40,
            lower_context,
            evaluate(board),
            0,
        )

        upper_searcher = Searcher()
        upper_searcher.transposition_table[board.zobrist_hash()] = TranspositionEntry(
            depth=2,
            score=-50,
            bound=TT_UPPER,
            best_move=move,
        )
        upper_context = SearchContext(SearchLimits(time_limit=1.0, max_depth=2))
        upper_score = upper_searcher._negamax(
            board,
            2,
            -40,
            100,
            upper_context,
            evaluate(board),
            0,
        )

        self.assertEqual(lower_score, 50)
        self.assertEqual(upper_score, -50)
        self.assertEqual(lower_context.nodes, 1)
        self.assertEqual(upper_context.nodes, 1)


class MaterialDeltaTest(unittest.TestCase):
    def test_move_material_delta_matches_full_evaluate(self) -> None:
        positions = [
            "startpos",
            "startpos moves 7g7f 3c3d",
            "startpos moves 7g7f 3c3d 8h2b+ 3a2b",
            "sfen 4k4/9/9/9/9/9/9/4p4/4R4 b - 1",
        ]
        searcher = Searcher()

        for position in positions:
            board = cshogi.Board()
            board.set_position(position)
            base_score = evaluate(board)

            for move in list(board.legal_moves):
                with self.subTest(position=position, move=cshogi.move_to_usi(move)):
                    delta_score = base_score + searcher._move_material_delta(board, move)
                    board.push(move)
                    try:
                        self.assertEqual(delta_score, evaluate(board))
                    finally:
                        board.pop()


class GuidedSearchTest(unittest.TestCase):
    def test_search_returns_legal_move(self) -> None:
        board = cshogi.Board()
        searcher = GuidedSearcher(
            GuidedSearchConfig(
                root_width=3,
                branch_width=1,
                verify_depth=1,
                shallow_depth=0,
            )
        )

        result = searcher.search(board, SearchLimits(time_limit=1.0, max_depth=4))

        self.assertIn(result.best_move, list(board.legal_moves))
        self.assertGreaterEqual(result.depth, 1)

    def test_request_stop_finishes_search(self) -> None:
        board = cshogi.Board()
        searcher = GuidedSearcher(
            GuidedSearchConfig(
                root_width=5,
                branch_width=2,
                verify_depth=1,
                shallow_depth=1,
            )
        )
        result: list[SearchResult] = []

        def run_search() -> None:
            result.append(
                searcher.search(
                    board.copy(),
                    SearchLimits(time_limit=30.0, max_depth=10),
                )
            )

        thread = threading.Thread(target=run_search)
        thread.start()
        time.sleep(0.02)

        searcher.request_stop()
        thread.join(timeout=2.0)

        self.assertFalse(thread.is_alive())
        self.assertEqual(len(result), 1)
        self.assertIn(result[0].best_move, list(board.legal_moves))

    def test_tactical_root_moves_include_capture_and_promotion(self) -> None:
        board = cshogi.Board()
        board.set_position("startpos moves 7g7f 3c3d")
        searcher = GuidedSearcher()

        tactical_moves = {
            cshogi.move_to_usi(move) for move in searcher._tactical_root_moves(board)
        }

        self.assertIn("8h2b+", tactical_moves)

    def test_tactical_root_moves_include_check(self) -> None:
        board = cshogi.Board("4k4/9/9/9/9/9/9/9/4R4 b - 1")
        searcher = GuidedSearcher()

        tactical_moves = {
            cshogi.move_to_usi(move) for move in searcher._tactical_root_moves(board)
        }

        self.assertIn("5i5h", tactical_moves)


class RootCandidatesTest(unittest.TestCase):
    def test_search_root_candidates_returns_scored_moves(self) -> None:
        board = cshogi.Board()
        candidates = Searcher().search_root_candidates(
            board,
            SearchLimits(time_limit=1.0, max_depth=1),
            candidate_count=3,
        )

        self.assertEqual(len(candidates), 3)
        self.assertTrue(all(candidate.pv for candidate in candidates))
        self.assertTrue(
            all(candidate.move in list(board.legal_moves) for candidate in candidates)
        )


class SearchPvTest(unittest.TestCase):
    def test_search_result_contains_multi_move_pv(self) -> None:
        board = cshogi.Board()

        result = Searcher().search(board, SearchLimits(time_limit=1.0, max_depth=3))

        self.assertGreaterEqual(len(result.pv), 2)
        self.assertEqual(result.best_move, result.pv[0])


if __name__ == "__main__":
    unittest.main()
