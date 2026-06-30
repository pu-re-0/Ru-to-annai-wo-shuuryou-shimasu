import sys
import unittest

import cshogi

from engine.cpp_search import CppSearcher
from engine.search import SearchInfo


class CppSearchAdapterTest(unittest.TestCase):
    def test_search_best_move_parses_cpp_protocol(self) -> None:
        command = [
            sys.executable,
            "-u",
            "-c",
            (
                "import sys\n"
                "for line in sys.stdin:\n"
                "    if line.startswith('go'):\n"
                "        print('info depth 2 score cp 0 nodes 10 time 1 pv 7g7f', flush=True)\n"
                "        print('bestmove 7g7f', flush=True)\n"
                "    elif line.strip() == 'quit':\n"
                "        break\n"
            ),
        ]
        board = cshogi.Board()
        infos: list[SearchInfo] = []

        searcher = CppSearcher(command=command)
        try:
            move = searcher.search_best_move(
                board,
                time_limit=1.0,
                info_callback=infos.append,
                max_depth=2,
            )
        finally:
            searcher.close()

        self.assertEqual(cshogi.move_to_usi(move), "7g7f")
        self.assertEqual(len(infos), 1)
        self.assertEqual(infos[0].depth, 2)
        self.assertEqual(infos[0].score, 0)
        self.assertEqual(infos[0].nodes, 10)
        self.assertEqual([cshogi.move_to_usi(move) for move in infos[0].pv], ["7g7f"])

    def test_search_best_move_reuses_persistent_process(self) -> None:
        command = [
            sys.executable,
            "-u",
            "-c",
            (
                "import sys\n"
                "count = 0\n"
                "for line in sys.stdin:\n"
                "    if line.startswith('go'):\n"
                "        count += 1\n"
                "        print(f'info depth 1 score cp 0 nodes {count} time 1 pv 7g7f', flush=True)\n"
                "        print('bestmove 7g7f', flush=True)\n"
                "    elif line.strip() == 'quit':\n"
                "        break\n"
            ),
        ]
        board = cshogi.Board()
        infos: list[SearchInfo] = []
        searcher = CppSearcher(command=command)
        try:
            first = searcher.search_best_move(board, info_callback=infos.append, max_depth=1)
            second = searcher.search_best_move(board, info_callback=infos.append, max_depth=1)
        finally:
            searcher.close()

        self.assertEqual(cshogi.move_to_usi(first), "7g7f")
        self.assertEqual(cshogi.move_to_usi(second), "7g7f")
        self.assertEqual([info.nodes for info in infos], [1, 2])

    def test_search_best_move_falls_back_to_python_on_failure(self) -> None:
        command = [sys.executable, "-c", "import sys; sys.exit(2)"]
        board = cshogi.Board()
        messages: list[str] = []

        searcher = CppSearcher(command=command, string_callback=messages.append)
        try:
            move = searcher.search_best_move(
                board,
                time_limit=1.0,
                max_depth=1,
            )
        finally:
            searcher.close()

        self.assertIn(cshogi.move_to_usi(move), {cshogi.move_to_usi(m) for m in board.legal_moves})
        self.assertTrue(messages)
        self.assertIn("falling back to python", messages[0])


if __name__ == "__main__":
    unittest.main()
