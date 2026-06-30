import unittest

import cshogi

from engine.evaluate import evaluate


class EvaluateTest(unittest.TestCase):
    def test_startpos_is_even(self) -> None:
        board = cshogi.Board()

        self.assertEqual(evaluate(board), 0)

    def test_symmetric_pawn_pushes_are_even(self) -> None:
        board = cshogi.Board()
        board.push_usi("7g7f")
        board.push_usi("3c3d")

        self.assertEqual(evaluate(board), 0)

    def test_material_gain_dominates_small_position_bonus(self) -> None:
        board = cshogi.Board()
        board.set_position("startpos moves 7g7f 3c3d 8h2b+")

        self.assertGreater(evaluate(board), 600)


if __name__ == "__main__":
    unittest.main()
