import argparse
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT_DIR = Path(__file__).resolve().parents[1]
if str(ROOT_DIR) not in sys.path:
    sys.path.insert(0, str(ROOT_DIR))

import cshogi

from engine.guided import GuidedSearchConfig, GuidedSearcher
from engine.search import SearchLimits, SearchResult, Searcher


@dataclass(frozen=True)
class PositionCase:
    name: str
    position: str
    expected_bestmoves: set[str] = field(default_factory=set)
    note: str = ""


CASES = [
    PositionCase(
        name="startpos",
        position="startpos",
        note="Initial position; only checks that search returns a legal move.",
    ),
    PositionCase(
        name="bishop_capture_after_pawn_pushes",
        position="startpos moves 7g7f 3c3d",
        expected_bestmoves={"8h2b+"},
        note="Obvious bishop capture after both bishop diagonals open.",
    ),
    PositionCase(
        name="rook_captures_loose_pawn",
        position="sfen 4k4/9/9/9/9/9/9/4p4/4R4 b - 1",
        expected_bestmoves={"5i5h"},
        note="Rook should prefer taking the loose pawn over quiet moves.",
    ),
    PositionCase(
        name="after_common_opening_moves",
        position="startpos moves 7g7f 3c3d 2g2f 8c8d 2f2e",
        note="Small opening sequence; checks stability on a normal non-tactical position.",
    ),
]


def move_to_usi(move: int) -> str:
    if move == cshogi.MOVE_NONE:
        return "resign"
    return cshogi.move_to_usi(move)


def pv_to_usi(pv: list[int]) -> str:
    return " ".join(move_to_usi(move) for move in pv)


def search_normal(board: cshogi.Board, depth: int, time_limit: float) -> SearchResult:
    return Searcher().search(board, SearchLimits(time_limit=time_limit, max_depth=depth))


def search_guided(board: cshogi.Board, depth: int, time_limit: float) -> SearchResult:
    searcher = GuidedSearcher(
        GuidedSearchConfig(
            root_width=5,
            branch_width=2,
            verify_depth=2,
            shallow_depth=1,
        )
    )
    return searcher.search(board, SearchLimits(time_limit=time_limit, max_depth=depth))


def check_result(case: PositionCase, board: cshogi.Board, result: SearchResult) -> list[str]:
    failures: list[str] = []
    legal_moves = set(board.legal_moves)
    bestmove = move_to_usi(result.best_move)

    if result.best_move not in legal_moves:
        failures.append("bestmove is not legal")

    if result.depth <= 0:
        failures.append("search did not complete any depth")

    if result.nodes <= 0:
        failures.append("search visited no nodes")

    if case.expected_bestmoves and bestmove not in case.expected_bestmoves:
        expected = ", ".join(sorted(case.expected_bestmoves))
        failures.append(f"expected one of {{{expected}}}, got {bestmove}")

    return failures


def run_case(case: PositionCase, depth: int, time_limit: float, include_guided: bool) -> bool:
    board = cshogi.Board()
    board.set_position(case.position)
    normal = search_normal(board.copy(), depth, time_limit)
    normal_failures = check_result(case, board, normal)

    normal_best = move_to_usi(normal.best_move)
    status = "PASS" if not normal_failures else "FAIL"
    print(
        f"{status} normal {case.name}: "
        f"best={normal_best} score={normal.score} depth={normal.depth} "
        f"nodes={normal.nodes} time_ms={normal.elapsed_ms} pv={pv_to_usi(normal.pv)}"
    )
    if normal_failures:
        for failure in normal_failures:
            print(f"  - {failure}")
    if case.note:
        print(f"  note: {case.note}")

    guided_ok = True
    if include_guided:
        guided = search_guided(board.copy(), depth, time_limit)
        guided_failures = check_result(
            PositionCase(case.name, case.position), board, guided
        )
        guided_best = move_to_usi(guided.best_move)
        guided_status = "PASS" if not guided_failures else "FAIL"
        print(
            f"{guided_status} guided {case.name}: "
            f"best={guided_best} score={guided.score} depth={guided.depth} "
            f"nodes={guided.nodes} time_ms={guided.elapsed_ms} pv={pv_to_usi(guided.pv)}"
        )
        if guided_best != normal_best:
            print(f"  compare: guided differs from normal ({guided_best} vs {normal_best})")
        if guided_failures:
            guided_ok = False
            for failure in guided_failures:
                print(f"  - {failure}")

    return not normal_failures and guided_ok


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run small sanity benchmarks for the shogi search baseline."
    )
    parser.add_argument("--depth", type=int, default=3)
    parser.add_argument("--time", type=float, default=2.0)
    parser.add_argument("--guided", action="store_true")
    args = parser.parse_args()

    ok = True
    for case in CASES:
        if not run_case(case, args.depth, args.time, args.guided):
            ok = False

    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
