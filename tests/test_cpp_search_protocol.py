import re
import shutil
import subprocess
import unittest
from pathlib import Path


ROOT_DIR = Path(__file__).resolve().parents[1]
CPP_DIR = ROOT_DIR / "cpp"
CPP_EXE = CPP_DIR / "cpp_search"


@unittest.skipIf(shutil.which("g++") is None, "g++ is required")
class CppSearchProtocolTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        subprocess.run(
            ["make"],
            cwd=CPP_DIR,
            check=True,
            text=True,
            capture_output=True,
        )

    def run_cpp_search(self, commands: list[str]) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [str(CPP_EXE)],
            input="\n".join(commands) + "\n",
            text=True,
            capture_output=True,
            timeout=5,
            check=False,
        )

    def test_usi_and_isready(self) -> None:
        process = self.run_cpp_search(["usi", "isready", "quit"])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("id name Ru-to Cpp Search Prototype", process.stdout)
        self.assertIn("usiok", process.stdout)
        self.assertIn("readyok", process.stdout)

    def test_position_and_go_returns_bestmove(self) -> None:
        process = self.run_cpp_search([
            "position startpos moves 7g7f 3c3d",
            "go depth 3",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("info depth 3", process.stdout)
        self.assertRegex(process.stdout, r"bestmove [1-9][a-i][1-9][a-i]\+?")

    def test_search_reports_quiescence_node_counts(self) -> None:
        process = self.run_cpp_search([
            "position startpos",
            "go depth 2",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        match = re.search(
            r"info string search_nodes depth=2 nodes=(\d+) qnodes=(\d+) total_nodes=(\d+)",
            process.stdout,
        )
        self.assertIsNotNone(match, process.stdout)
        assert match is not None
        nodes = int(match.group(1))
        qnodes = int(match.group(2))
        total_nodes = int(match.group(3))
        self.assertGreater(nodes, 0)
        self.assertGreater(qnodes, 0)
        self.assertEqual(total_nodes, nodes + qnodes)

    def test_depth_two_search_expands_more_than_depth_one(self) -> None:
        depth_one = self.run_cpp_search([
            "position startpos moves 7g7f 3c3d",
            "go depth 1",
            "quit",
        ])
        depth_two = self.run_cpp_search([
            "position startpos moves 7g7f 3c3d",
            "go depth 2",
            "quit",
        ])

        self.assertEqual(depth_one.returncode, 0, depth_one.stderr)
        self.assertEqual(depth_two.returncode, 0, depth_two.stderr)
        self.assertIn("info depth 2", depth_two.stdout)

        depth_one_nodes = re.findall(r"nodes (\d+)", depth_one.stdout)
        depth_two_nodes = re.findall(r"nodes (\d+)", depth_two.stdout)
        self.assertTrue(depth_one_nodes, depth_one.stdout)
        self.assertTrue(depth_two_nodes, depth_two.stdout)
        self.assertGreater(int(depth_two_nodes[-1]), int(depth_one_nodes[-1]))

    def test_movetime_returns_completed_iterative_deepening_result(self) -> None:
        process = self.run_cpp_search([
            "position startpos",
            "go depth 16 movetime 100",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("bestmove", process.stdout)
        depths = re.findall(r"info depth (\d+)", process.stdout)
        self.assertTrue(depths, process.stdout)
        self.assertGreaterEqual(int(depths[-1]), 1)
        self.assertLess(int(depths[-1]), 16)

    def test_rook_capture_smoke_position(self) -> None:
        process = self.run_cpp_search([
            "position sfen 4k4/9/9/9/9/9/9/4p4/4R4 b - 1",
            "go depth 2",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertRegex(process.stdout, r"bestmove [1-9][a-i][1-9][a-i]\+?")

    def test_search_does_not_resign_with_legal_moves_in_reported_position(self) -> None:
        process = self.run_cpp_search([
            (
                "position sfen "
                "lnsg4s/4k4/p1pp1p3/6pPp/4r4/P8/2PPPPP1P/1pS1G4/"
                "LN1GKGSNL b Pr2bnl2p 52"
            ),
            "go depth 3 movetime 1",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertNotIn("bestmove resign", process.stdout)
        self.assertRegex(
            process.stdout,
            r"bestmove ([1-9][a-i][1-9][a-i]\+?|[PLNSGBR]\*[1-9][a-i])",
        )

    def test_depth_one_search_reports_score(self) -> None:
        process = self.run_cpp_search([
            "position startpos moves 7g7f 3c3d",
            "go depth 1",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertRegex(process.stdout, r"score cp -?\d+")
        self.assertIn("bestmove", process.stdout)

    def test_depth_one_search_prefers_rook_capture(self) -> None:
        process = self.run_cpp_search([
            "position sfen 4k4/9/9/9/9/9/9/4p4/4R4 b - 1",
            "go depth 1",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertRegex(process.stdout, r"score cp -?\d+")
        self.assertIn("bestmove 5i5h", process.stdout)

    def test_white_to_move_score_uses_side_to_move_perspective(self) -> None:
        process = self.run_cpp_search([
            "position startpos moves 7g7f 3c3d 8h2b+",
            "go depth 1",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertRegex(process.stdout, r"score cp -?\d+")
        self.assertIn("bestmove", process.stdout)
        self.assertIn("bestmove 3a2b", process.stdout)

    def test_mate_in_one_is_scored_as_decisive(self) -> None:
        process = self.run_cpp_search([
            "position sfen 4k4/4G4/4R4/9/9/9/9/9/4K4 b - 1",
            "go depth 1",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("score cp 100000000", process.stdout)

    def test_debug_moves_generates_startpos_moves(self) -> None:
        process = self.run_cpp_search([
            "position startpos",
            "debug moves",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("info string moves", process.stdout)
        self.assertIn("7g7f", process.stdout)
        self.assertIn("2g2f", process.stdout)

    def test_debug_moves_include_capture_and_promotion(self) -> None:
        process = self.run_cpp_search([
            "position startpos moves 7g7f 3c3d",
            "debug moves",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("8h2b+", process.stdout)

    def test_debug_moves_exclude_nifu_pawn_drop(self) -> None:
        process = self.run_cpp_search([
            "position sfen 4k4/9/9/9/9/9/4P4/9/4K4 b P 1",
            "debug moves",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertNotIn("P*5e", process.stdout)

    def test_debug_moves_exclude_dead_piece_drop(self) -> None:
        process = self.run_cpp_search([
            "position sfen 4k4/9/9/9/9/9/9/9/4K4 b P 1",
            "debug moves",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertNotIn("P*1a", process.stdout)

    def test_debug_moves_exclude_king_remaining_in_check(self) -> None:
        process = self.run_cpp_search([
            "position sfen 4r4/9/9/9/9/9/9/9/4K4 b - 1",
            "debug moves",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertNotIn("5i5h", process.stdout)
        self.assertIn("5i6i", process.stdout)

    def test_debug_moves_exclude_pinned_piece_moving_off_pin_line(self) -> None:
        process = self.run_cpp_search([
            "position sfen 4r4/9/9/9/9/9/9/4G4/4K4 b - 1",
            "debug moves",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertNotIn("5h4h", process.stdout)
        self.assertNotIn("5h6h", process.stdout)
        self.assertIn("5h5g", process.stdout)

    def test_debug_moves_require_forced_promotion(self) -> None:
        process = self.run_cpp_search([
            "position sfen 9/4P4/9/9/9/9/9/9/4K4 b - 1",
            "debug moves",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("5b5a+", process.stdout)
        self.assertNotIn("5b5a ", process.stdout)

    def test_debug_eval_matches_python_material_evaluate(self) -> None:
        cases = {
            "startpos": 0,
            "startpos moves 7g7f 3c3d": 0,
            "startpos moves 7g7f 3c3d 8h2b+": 1900,
            "startpos moves 7g7f 3c3d 8h2b+ 3a2b B*5e": 0,
            "sfen 4k4/9/9/9/9/9/9/4p4/4R4 b - 1": 900,
            "sfen 4k4/9/9/9/9/9/9/9/4+R3K b - 1": 1300,
            "sfen 4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 1": 3600,
        }

        for position, expected in cases.items():
            with self.subTest(position=position):
                process = self.run_cpp_search([
                    f"position {position}",
                    "debug eval",
                    "quit",
                ])

                self.assertEqual(process.returncode, 0, process.stderr)
                match = re.search(r"info string eval (-?\d+)", process.stdout)
                self.assertIsNotNone(match, process.stdout)
                self.assertEqual(int(match.group(1)), expected)

if __name__ == "__main__":
    unittest.main()
