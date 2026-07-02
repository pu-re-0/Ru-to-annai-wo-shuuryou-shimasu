import argparse
import os
import re
import shutil
import subprocess
import sys
import time
from itertools import product
from dataclasses import dataclass, field
from pathlib import Path

ROOT_DIR = Path(__file__).resolve().parents[1]
if str(ROOT_DIR) not in sys.path:
    sys.path.insert(0, str(ROOT_DIR))


@dataclass(frozen=True)
class PositionCase:
    name: str
    position: str
    expected_bestmoves: set[str] = field(default_factory=set)
    note: str = ""


@dataclass(frozen=True)
class CppRun:
    bestmove: str
    score: int
    depth: int
    nodes: int
    elapsed_ms: int
    wall_ms: int
    pv: str


@dataclass(frozen=True)
class PhiOpenWeights:
    kappa: int
    castle: int
    escape: int
    attack: int
    line: int
    future_kappa: int = 0
    future_escape: int = 0
    future_attack: int = 0
    latent_line: int = 0


CASES = [
    PositionCase("startpos", "startpos", note="Opening baseline."),
    PositionCase(
        "bishop_capture_after_pawn_pushes",
        "startpos moves 7g7f 3c3d",
        {"8h2b+"},
        "Tactical bishop capture; depth can change the selected move.",
    ),
    PositionCase(
        "rook_captures_loose_pawn",
        "sfen 4k4/9/9/9/9/9/9/4p4/4R4 b - 1",
        {"5i5h"},
        "Simple material tactic.",
    ),
    PositionCase(
        "after_common_opening_moves",
        "startpos moves 7g7f 3c3d 2g2f 8c8d 2f2e",
        note="Small normal opening position.",
    ),
    PositionCase(
        "yagura_like_opening",
        "startpos moves 7g7f 3c3d 6g6f 8c8d 7i6h 7a6b 5g5f 5c5d 6i7h 3a4b 5i6i 4a3b",
        note="Opening castle-development position.",
    ),
    PositionCase(
        "bishop_exchange_midgame",
        "startpos moves 7g7f 3c3d 2g2f 8c8d 8h2b+ 3a2b B*5e 2b3c 5e8b+",
        note="Synthetic midgame with promoted bishop pressure.",
    ),
    PositionCase(
        "rook_pawn_midgame",
        "startpos moves 2g2f 8c8d 2f2e 8d8e 7g7f 3c3d 2e2d 2c2d 2h2d",
        note="Synthetic midgame after rook pawn exchange.",
    ),
    PositionCase(
        "mate_now_like",
        "sfen 4k4/4G4/4R4/9/9/9/9/9/4K4 b - 1",
        note="Endgame position with a mate-like checking move.",
    ),
    PositionCase(
        "rook_pressure",
        "sfen 4k4/9/9/9/9/9/9/9/4R3K b - 1",
        note="Sparse rook pressure against king.",
    ),
    PositionCase(
        "defender_hand",
        "sfen 4k4/9/4G4/9/9/9/9/9/4R3K b G2P 1",
        note="Endgame with drops and defender resources.",
    ),
]


INFO_RE = re.compile(
    r"info depth (?P<depth>\d+) score cp (?P<score>-?\d+) "
    r"nodes (?P<nodes>\d+) time (?P<time>\d+) pv (?P<pv>.*)"
)
BESTMOVE_RE = re.compile(r"bestmove (?P<bestmove>\S+)")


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

    if shutil.which("wsl.exe") is not None:
        root = windows_path_to_wsl(ROOT_DIR)
        return ["wsl.exe", "bash", "-lc", f"cd '{root}/cpp' && ./cpp_search"]

    return [str(ROOT_DIR / "cpp" / "cpp_search")]


def parse_cpp_result(stdout: str, wall_ms: int) -> CppRun:
    info_match = INFO_RE.search(stdout)
    bestmove_match = BESTMOVE_RE.search(stdout)
    if info_match is None or bestmove_match is None:
        raise ValueError(f"could not parse cpp_search output:\n{stdout}")
    return CppRun(
        bestmove=bestmove_match.group("bestmove"),
        score=int(info_match.group("score")),
        depth=int(info_match.group("depth")),
        nodes=int(info_match.group("nodes")),
        elapsed_ms=int(info_match.group("time")),
        wall_ms=wall_ms,
        pv=info_match.group("pv").strip(),
    )


def run_cpp(
    command: list[str],
    case: PositionCase,
    depth: int,
    movetime_ms: int,
    use_mate_attraction: bool,
    weights: PhiOpenWeights | None,
    opening_threshold: int | None,
    exact_kappa: bool,
    timeout: float,
    future_probe_limit: int | None = None,
    future_depth: int | None = None,
) -> CppRun:
    commands: list[str] = []
    if use_mate_attraction:
        commands.extend(
            [
                "setoption name UseMateAttraction value true",
                "setoption name MateAttractionMaxChecks value 4",
                "setoption name MateAttractionE1Skip value 4",
            ]
        )
        if weights is not None:
            commands.extend(
                [
                    f"setoption name PhiOpenKappaWeight value {weights.kappa}",
                    f"setoption name PhiOpenCastleWeight value {weights.castle}",
                    f"setoption name PhiOpenEscapeWeight value {weights.escape}",
                    f"setoption name PhiOpenAttackWeight value {weights.attack}",
                    f"setoption name PhiOpenLineWeight value {weights.line}",
                    f"setoption name PhiOpenFutureKappaWeight value {weights.future_kappa}",
                    f"setoption name PhiOpenFutureEscapeWeight value {weights.future_escape}",
                    f"setoption name PhiOpenFutureAttackWeight value {weights.future_attack}",
                    f"setoption name PhiOpenLatentLineWeight value {weights.latent_line}",
                ]
            )
        if opening_threshold is not None:
            commands.append(
                f"setoption name PhiOpenOrderThreshold value {opening_threshold}"
            )
        if future_probe_limit is not None:
            commands.append(
                f"setoption name PhiOpenFutureProbeLimit value {future_probe_limit}"
            )
        if future_depth is not None:
            commands.append(f"setoption name PhiOpenFutureDepth value {future_depth}")
        if exact_kappa:
            commands.append("setoption name PhiOpenExactKappa value true")
    commands.append(f"position {case.position}")
    go = f"go depth {depth}"
    if movetime_ms > 0:
        go += f" movetime {movetime_ms}"
    commands.extend([go, "quit"])

    start = time.perf_counter()
    process = subprocess.run(
        command,
        input="\n".join(commands) + "\n",
        text=True,
        capture_output=True,
        timeout=timeout,
        check=False,
    )
    wall_ms = max(1, int((time.perf_counter() - start) * 1000))
    if process.returncode != 0:
        raise RuntimeError(
            f"cpp_search failed with code {process.returncode}:\n{process.stderr}"
        )
    return parse_cpp_result(process.stdout, wall_ms)


def ratio(before: int, after: int) -> float:
    return after / max(1, before)


def nps(run: CppRun) -> int:
    return int(run.nodes * 1000 / max(1, run.elapsed_ms))


def result_status(case: PositionCase, run: CppRun) -> str:
    if not case.expected_bestmoves:
        return "PASS"
    return "PASS" if run.bestmove in case.expected_bestmoves else "WARN"


def run_case(
    case: PositionCase,
    command: list[str],
    depth: int,
    movetime_ms: int,
    timeout: float,
    weights: PhiOpenWeights | None = None,
    opening_threshold: int | None = None,
    exact_kappa: bool = False,
) -> None:
    off = run_cpp(command, case, depth, movetime_ms, False, None, None, False, timeout)
    on = run_cpp(
        command, case, depth, movetime_ms, True, weights, opening_threshold, exact_kappa, timeout
    )
    best = "same" if off.bestmove == on.bestmove else "diff"

    print(
        f"{case.name}: best={best} nodes_ratio={ratio(off.nodes, on.nodes):.3f} "
        f"wall_ratio={ratio(off.wall_ms, on.wall_ms):.3f} "
        f"reported_time_ratio={ratio(off.elapsed_ms, on.elapsed_ms):.3f} "
        f"nps_ratio={ratio(nps(off), nps(on)):.3f}"
    )
    print(
        f"  OFF {result_status(case, off)}: best={off.bestmove} score={off.score} "
        f"depth={off.depth} nodes={off.nodes} time_ms={off.elapsed_ms} "
        f"wall_ms={off.wall_ms} nps={nps(off)} pv={off.pv}"
    )
    print(
        f"  ON  {result_status(case, on)}: best={on.bestmove} score={on.score} "
        f"depth={on.depth} nodes={on.nodes} time_ms={on.elapsed_ms} "
        f"wall_ms={on.wall_ms} nps={nps(on)} pv={on.pv}"
    )
    if case.expected_bestmoves:
        print(f"  expected: {', '.join(sorted(case.expected_bestmoves))}")
    if case.note:
        print(f"  note: {case.note}")


def grid_weight_sets() -> list[PhiOpenWeights]:
    return [
        PhiOpenWeights(*values)
        for values in product(
            (1, 3, 5),
            (0, 2, 4),
            (0, 1, 2),
            (0, 1, 2, 3),
            (0, 1, 2, 4),
        )
    ]


def run_grid(
    command: list[str],
    depth: int,
    movetime_ms: int,
    timeout: float,
    top: int,
    opening_threshold: int | None,
    exact_kappa: bool,
) -> None:
    baselines = {
        case.name: run_cpp(command, case, depth, movetime_ms, False, None, None, False, timeout)
        for case in CASES
    }
    rows = []
    for weights in grid_weight_sets():
        node_ratios = []
        wall_ratios = []
        best_diffs = 0
        warnings = 0
        for case in CASES:
            baseline = baselines[case.name]
            run = run_cpp(
                command,
                case,
                depth,
                movetime_ms,
                True,
                weights,
                opening_threshold,
                exact_kappa,
                timeout,
            )
            node_ratios.append(ratio(baseline.nodes, run.nodes))
            wall_ratios.append(ratio(baseline.wall_ms, run.wall_ms))
            if baseline.bestmove != run.bestmove:
                best_diffs += 1
            if result_status(case, run) == "WARN":
                warnings += 1

        avg_nodes = sum(node_ratios) / len(node_ratios)
        max_nodes = max(node_ratios)
        avg_wall = sum(wall_ratios) / len(wall_ratios)
        score = avg_nodes + max(0.0, max_nodes - 1.0) * 2.0 + best_diffs * 0.05 + warnings * 0.02
        rows.append((score, avg_nodes, max_nodes, avg_wall, best_diffs, warnings, weights))

    rows.sort(key=lambda row: row[0])
    print(
        "grid summary: lower score is better; "
        "score penalizes avg/max nodes_ratio, bestmove diffs, and expected-move warnings"
    )
    for rank, row in enumerate(rows[:top], 1):
        score, avg_nodes, max_nodes, avg_wall, best_diffs, warnings, weights = row
        print(
            f"rank={rank} score={score:.4f} avg_nodes={avg_nodes:.4f} "
            f"max_nodes={max_nodes:.4f} avg_wall={avg_wall:.4f} "
            f"best_diffs={best_diffs} warnings={warnings} "
            f"weights=kappa:{weights.kappa},castle:{weights.castle},"
            f"escape:{weights.escape},attack:{weights.attack},line:{weights.line}"
        )


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Benchmark root move ordering efficiency for C++ search."
    )
    parser.add_argument("--depth", type=int, default=4)
    parser.add_argument("--movetime-ms", type=int, default=0)
    parser.add_argument("--timeout", type=float, default=20.0)
    parser.add_argument("--grid", action="store_true")
    parser.add_argument("--top", type=int, default=10)
    parser.add_argument(
        "--weights",
        type=str,
        default="",
        help="Comma-separated Phi_open weights: kappa,castle,escape,attack,line.",
    )
    parser.add_argument(
        "--opening-threshold",
        type=int,
        default=None,
        help="Override PhiOpenOrderThreshold for Mate Attraction ON runs.",
    )
    parser.add_argument(
        "--exact-kappa",
        action="store_true",
        help="Use exact min-cut kappa for Phi_open instead of the current approximation.",
    )
    parser.add_argument(
        "--cpp-command",
        nargs="+",
        default=default_cpp_command(),
        help="Command used to start cpp_search. Defaults to cpp/cpp_search, or WSL from Windows.",
    )
    args = parser.parse_args()

    if args.grid:
        run_grid(
            args.cpp_command,
            args.depth,
            args.movetime_ms,
            args.timeout,
            args.top,
            args.opening_threshold,
            args.exact_kappa,
        )
    else:
        weights = None
        if args.weights:
            parts = [int(part) for part in args.weights.split(",")]
            if len(parts) not in {5, 9}:
                raise ValueError("--weights must have five or nine comma-separated integers")
            weights = PhiOpenWeights(*parts)
        for case in CASES:
            run_case(
                case,
                args.cpp_command,
                args.depth,
                args.movetime_ms,
                args.timeout,
                weights,
                args.opening_threshold,
                args.exact_kappa,
            )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
