import threading
import time
import unittest

import cshogi

from engine.search import SearchLimits, SearchResult, Searcher


class SearchStopTest(unittest.TestCase):
    def test_request_stop_finishes_search(self) -> None:
        board = cshogi.Board()
        searcher = Searcher()
        result: list[SearchResult] = []

        def run_search() -> None:
            result.append(
                searcher.search(
                    board.copy(),
                    SearchLimits(time_limit=30.0, max_depth=8),
                )
            )

        thread = threading.Thread(target=run_search)
        thread.start()
        time.sleep(0.02)

        searcher.request_stop()
        thread.join(timeout=2.0)

        self.assertFalse(thread.is_alive())
        self.assertEqual(len(result), 1)
        self.assertNotEqual(result[0].best_move, cshogi.MOVE_NONE)


if __name__ == "__main__":
    unittest.main()
