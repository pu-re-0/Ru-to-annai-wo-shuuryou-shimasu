import unittest

import cshogi

from main import DEFAULT_GO_DEPTH, DEPTH_ONLY_TIME_LIMIT, GoLimits, parse_go_limits


class ParseGoLimitsTest(unittest.TestCase):
    def setUp(self) -> None:
        self.board = cshogi.Board()

    def test_depth(self) -> None:
        self.assertEqual(
            parse_go_limits("go depth 3", self.board),
            GoLimits(DEPTH_ONLY_TIME_LIMIT, 3, True),
        )

    def test_movetime_uses_default_depth(self) -> None:
        self.assertEqual(
            parse_go_limits("go movetime 250", self.board),
            GoLimits(0.2, DEFAULT_GO_DEPTH),
        )

    def test_malformed_values_stop_search(self) -> None:
        commands = [
            "go depth",
            "go depth abc",
            "go movetime",
            "go movetime abc",
            "go byoyomi",
            "go btime",
            "go binc abc",
            "go winc abc",
            "go byoyomi -1",
            "go btime -1",
        ]

        for command in commands:
            with self.subTest(command=command):
                self.assertIsNone(parse_go_limits(command, self.board))

    def test_remaining_time(self) -> None:
        self.assertEqual(
            parse_go_limits("go btime 120000 wtime 120000", self.board),
            GoLimits(3.95, DEFAULT_GO_DEPTH),
        )

    def test_depth_with_time_control_uses_both_limits(self) -> None:
        self.assertEqual(
            parse_go_limits("go depth 4 btime 120000 wtime 120000", self.board),
            GoLimits(3.95, 4, True),
        )

    def test_byoyomi(self) -> None:
        self.assertEqual(
            parse_go_limits("go byoyomi 1000", self.board),
            GoLimits(0.85, DEFAULT_GO_DEPTH),
        )

    def test_increment_is_added_to_time_plan(self) -> None:
        self.assertEqual(
            parse_go_limits("go btime 30000 wtime 30000 binc 2000 winc 2000", self.board),
            GoLimits(2.55, DEFAULT_GO_DEPTH),
        )


if __name__ == "__main__":
    unittest.main()
