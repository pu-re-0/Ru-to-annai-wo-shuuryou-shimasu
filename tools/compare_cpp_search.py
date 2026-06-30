import argparse
import os
import re
import shutil
import subprocess
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path

ROOT_DIR = Path(__file__).resolve().parents[1]
if str(ROOT_DIR) not in sys.path:
    sys.path.insert(0, str(ROOT_DIR))

import cshogi

from engine.search import SearchLimits, SearchResult, Searcher


@dataclass(frozen=True)
class PositionCase:
    name: str
    position: str
    expected_bestmoves: set[str] = field(default_factory=set)
    note: str = ""


@dataclass(frozen=True)
class CppSearchResult:
    bestmove: str
    score: int
    depth: int
    nodes: int
    elapsed_ms: int
    wall_ms: int
    pv: str


CASES = [
    PositionCase(
        name="startpos",
        position="startpos",
        note="Initial position; only checks that search returns a legal move.",
    ),
    PositionCase(
        name="bishop_capture_after_pawn_pushes",
        position="startpos moves 7g7f 3c3d",
        note="Bishop capture is tactically visible, but depth can change the selected move.",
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


INFO_RE = re.compile(
    r"info depth (?P<depth>\d+) score cp (?P<score>-?\d+) "
    r"nodes (?P<nodes>\d+) time (?P<time>\d+) pv (?P<pv>\S+)"
)
BESTMOVE_RE = re.compile(r"bestmove (?P<bestmove>\S+)")


def move_to_usi(move: int) -> str:
    if move == cshogi.MOVE_NONE:
        return "resign"
    return cshogi.move_to_usi(move)


def pv_to_usi(pv: list[int]) -> str:
    return " ".join(move_to_usi(move) for move in pv)


def windows_path_to_wsl(path: Path) -> str:
    resolved = path.resolve()
    drive = resolved.drive.rstrip(":").lower()
    rest = resolved.as_posix().split(":", 1)[1]
    return f"/mnt/{drive}{rest}"


def default_cpp_command() -> list[str]:
    if os.name != "nt":
        return [str(ROOT_DIR / "cpp" / "cpp_search")]

    cpp_exe = ROOT_DIR / "cpp" / "cpp_search.exe"
    if cpp_exe.exists():
        return [str(cpp_exe)]

    if shutil.which("wsl.exe") is None:
        return [str(ROOT_DIR / "cpp" / "cpp_search")]

    root = windows_path_to_wsl(ROOT_DIR)
    return ["wsl.exe", "bash", "-lc", f"cd '{root}/cpp' && ./cpp_search"]


def parse_cpp_result(stdout: str, wall_ms: int) -> CppSearchResult:
    info_match = INFO_RE.search(stdout)
    bestmove_match = BESTMOVE_RE.search(stdout)
    if info_match is None or bestmove_match is None:
        raise ValueError(f"could not parse cpp_search output:\n{stdout}")

    return CppSearchResult(
        bestmove=bestmove_match.group("bestmove"),
        score=int(info_match.group("score")),
        depth=int(info_match.group("depth")),
        nodes=int(info_match.group("nodes")),
        elapsed_ms=int(info_match.group("time")),
        wall_ms=wall_ms,
        pv=info_match.group("pv"),
    )


def run_cpp_search(command: list[str], position: str, depth: int, timeout: float) -> CppSearchResult:
    start = time.perf_counter()
    process = subprocess.run(
        command,
        input=f"position {position}\ngo depth {depth}\nquit\n",
        text=True,
        capture_output=True,
        timeout=timeout,
        check=False,
    )
    elapsed_ms = max(1, int((time.perf_counter() - start) * 1000))
    if process.returncode != 0:
        raise RuntimeError(
            f"cpp_search failed with code {process.returncode}:\n{process.stderr}"
        )
    return parse_cpp_result(process.stdout, elapsed_ms)


def nps(nodes: int, elapsed_ms: int) -> int:
    return int(nodes * 1000 / max(1, elapsed_ms))


def speed_ratio(cpp_nodes: int, cpp_ms: int, python_nodes: int, python_ms: int) -> float:
    return nps(cpp_nodes, cpp_ms) / max(1, nps(python_nodes, python_ms))


def run_python_search(board: cshogi.Board, depth: int, time_limit: float) -> SearchResult:
    return Searcher().search(board, SearchLimits(time_limit=time_limit, max_depth=depth))


def legal_usi_moves(board: cshogi.Board) -> set[str]:
    return {cshogi.move_to_usi(move) for move in board.legal_moves}


def check_bestmove(
    case: PositionCase,
    legal_moves: set[str],
    engine_name: str,
    bestmove: str,
    depth: int,
    nodes: int,
    strict_expected: bool,
) -> list[str]:
    failures: list[str] = []
    if bestmove not in legal_moves:
        failures.append(f"{engine_name} bestmove is not legal: {bestmove}")
    if depth <= 0:
        failures.append(f"{engine_name} did not complete any depth")
    if nodes <= 0:
        failures.append(f"{engine_name} visited no nodes")
    if strict_expected and case.expected_bestmoves and bestmove not in case.expected_bestmoves:
        expected = ", ".join(sorted(case.expected_bestmoves))
        failures.append(f"{engine_name} expected one of {{{expected}}}, got {bestmove}")
    return failures


def expected_warning(case: PositionCase, engine_name: str, bestmove: str) -> str | None:
    if not case.expected_bestmoves or bestmove in case.expected_bestmoves:
        return None
    expected = ", ".join(sorted(case.expected_bestmoves))
    return f"{engine_name} expected one of {{{expected}}}, got {bestmove}"


def run_case(
    case: PositionCase,
    depth: int,
    time_limit: float,
    cpp_command: list[str],
    strict_expected: bool,
) -> bool:
    board = cshogi.Board()
    board.set_position(case.position)
    legal_moves = legal_usi_moves(board)

    python_result = run_python_search(board.copy(), depth, time_limit)
    cpp_result = run_cpp_search(cpp_command, case.position, depth, time_limit + 5.0)

    python_best = move_to_usi(python_result.best_move)
    failures = []
    failures.extend(
        check_bestmove(
            case,
            legal_moves,
            "python",
            python_best,
            python_result.depth,
            python_result.nodes,
            strict_expected,
        )
    )
    failures.extend(
        check_bestmove(
            case,
            legal_moves,
            "cpp",
            cpp_result.bestmove,
            cpp_result.depth,
            cpp_result.nodes,
            strict_expected,
        )
    )

    status = "PASS" if not failures else "FAIL"
    same_best = "same" if python_best == cpp_result.bestmove else "diff"
    score_delta = cpp_result.score - python_result.score
    ratio = speed_ratio(
        cpp_result.nodes,
        cpp_result.elapsed_ms,
        python_result.nodes,
        python_result.elapsed_ms,
    )
    print(
        f"{status} {case.name}: best={same_best} "
        f"score_delta={score_delta:+d} speed={ratio:.2f}x"
    )
    print(
        f"  python: best={python_best} score={python_result.score} "
        f"depth={python_result.depth} nodes={python_result.nodes} "
        f"time_ms={python_result.elapsed_ms} nps={nps(python_result.nodes, python_result.elapsed_ms)} "
        f"pv={pv_to_usi(python_result.pv)}"
    )
    print(
        f"  cpp:    best={cpp_result.bestmove} score={cpp_result.score} "
        f"depth={cpp_result.depth} nodes={cpp_result.nodes} "
        f"time_ms={cpp_result.elapsed_ms} nps={nps(cpp_result.nodes, cpp_result.elapsed_ms)} "
        f"wall_ms={cpp_result.wall_ms} pv={cpp_result.pv}"
    )
    if case.note:
        print(f"  note: {case.note}")
    for warning in (
        expected_warning(case, "python", python_best),
        expected_warning(case, "cpp", cpp_result.bestmove),
    ):
        if warning is not None:
            print(f"  warn: {warning}")
    for failure in failures:
        print(f"  - {failure}")

    return not failures


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Compare Python normal search with the C++ search prototype."
    )
    parser.add_argument("--depth", type=int, default=3)
    parser.add_argument("--time", type=float, default=2.0)
    parser.add_argument(
        "--cpp-command",
        nargs="+",
        default=default_cpp_command(),
        help="Command used to start cpp_search. Defaults to cpp/cpp_search, or WSL from Windows.",
    )
    parser.add_argument(
        "--strict-expected",
        action="store_true",
        help="Fail when an engine does not pick the expected tactical move.",
    )
    args = parser.parse_args()

    ok = True
    for case in CASES:
        if not run_case(
            case,
            args.depth,
            args.time,
            args.cpp_command,
            args.strict_expected,
        ):
            ok = False

    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
