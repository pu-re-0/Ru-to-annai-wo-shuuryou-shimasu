import argparse
import statistics
import sys
from dataclasses import dataclass
from itertools import product
from pathlib import Path

ROOT_DIR = Path(__file__).resolve().parents[1]
if str(ROOT_DIR) not in sys.path:
    sys.path.insert(0, str(ROOT_DIR))

from tools.benchmark_cpp_ordering import (  # noqa: E402
    CppRun,
    PhiOpenWeights,
    PositionCase,
    default_cpp_command,
    run_cpp,
)


OPENING_CASES = [
    PositionCase("startpos", "startpos", note="Initial position."),
    PositionCase(
        "bishop_opened",
        "startpos moves 7g7f 3c3d",
        note="Early bishop diagonal opened.",
    ),
    PositionCase(
        "after_common_opening_moves",
        "startpos moves 7g7f 3c3d 2g2f 8c8d 2f2e",
        note="Early rook-pawn pressure.",
    ),
    PositionCase(
        "yagura_like_opening",
        "startpos moves 7g7f 3c3d 6g6f 8c8d 7i6h 7a6b 5g5f 5c5d 6i7h 3a4b 5i6i 4a3b",
        note="Castle-development position.",
    ),
]


@dataclass(frozen=True)
class RunSummary:
    bestmoves: tuple[str, ...]
    nodes_median: int
    reported_ms_median: int
    wall_ms_median: int


def median_int(values: list[int]) -> int:
    return int(statistics.median(values))


def summarize(runs: list[CppRun]) -> RunSummary:
    return RunSummary(
        bestmoves=tuple(run.bestmove for run in runs),
        nodes_median=median_int([run.nodes for run in runs]),
        reported_ms_median=median_int([run.elapsed_ms for run in runs]),
        wall_ms_median=median_int([run.wall_ms for run in runs]),
    )


def ratio(baseline: int, value: int) -> float:
    return value / max(1, baseline)


def bestmove_text(summary: RunSummary) -> str:
    counts: dict[str, int] = {}
    for bestmove in summary.bestmoves:
        counts[bestmove] = counts.get(bestmove, 0) + 1
    return ",".join(f"{move}:{count}" for move, count in sorted(counts.items()))


def collect(
    command: list[str],
    case: PositionCase,
    depth: int,
    repeat: int,
    use_mate_attraction: bool,
    weights: PhiOpenWeights | None,
    opening_threshold: int | None,
    exact_kappa: bool,
    timeout: float,
    future_probe_limit: int | None,
    future_depth: int | None,
) -> RunSummary:
    runs = [
        run_cpp(
            command,
            case,
            depth,
            0,
            use_mate_attraction,
            weights,
            opening_threshold,
            exact_kappa,
            timeout,
            future_probe_limit,
            future_depth,
        )
        for _ in range(repeat)
    ]
    return summarize(runs)


def grid_weight_sets() -> list[PhiOpenWeights]:
    return [
        PhiOpenWeights(*values)
        for values in product(
            (1, 2, 3, 4, 5),
            (0, 1, 2, 3),
            (0, 1, 2),
            (0, 1, 2),
            (0, 1, 2),
        )
    ]


def run_grid(
    command: list[str],
    depth: int,
    repeat: int,
    opening_threshold: int,
    exact_kappa: bool,
    timeout: float,
    top: int,
) -> None:
    baselines = {
        case.name: collect(command, case, depth, repeat, False, None, None, False,
                           timeout, None, None)
        for case in OPENING_CASES
    }
    rows = []
    for weights in grid_weight_sets():
        node_ratios = []
        reported_ratios = []
        wall_ratios = []
        best_diffs = 0
        best_texts = []
        for case in OPENING_CASES:
            baseline = baselines[case.name]
            runs = [
                run_cpp(
                    command,
                    case,
                    depth,
                    0,
                    True,
                    weights,
                    opening_threshold,
                    exact_kappa,
                    timeout,
                )
                for _ in range(repeat)
            ]
            summary = summarize(runs)
            node_ratios.append(ratio(baseline.nodes_median, summary.nodes_median))
            reported_ratios.append(
                ratio(baseline.reported_ms_median, summary.reported_ms_median)
            )
            wall_ratios.append(ratio(baseline.wall_ms_median, summary.wall_ms_median))
            if summary.bestmoves != baseline.bestmoves:
                best_diffs += 1
            best_texts.append(f"{case.name}:{bestmove_text(summary)}")

        avg_nodes = sum(node_ratios) / len(node_ratios)
        max_nodes = max(node_ratios)
        avg_reported = sum(reported_ratios) / len(reported_ratios)
        avg_wall = sum(wall_ratios) / len(wall_ratios)
        score = avg_nodes + max(0.0, max_nodes - 1.0) * 2.0 + best_diffs * 0.03
        rows.append(
            (
                score,
                avg_nodes,
                max_nodes,
                avg_reported,
                avg_wall,
                best_diffs,
                weights,
                ";".join(best_texts),
            )
        )

    rows.sort(key=lambda row: row[0])
    print(
        "opening grid summary: lower score is better; "
        "score primarily follows avg/max nodes_ratio with a small bestmove-diff penalty"
    )
    for rank, row in enumerate(rows[:top], 1):
        score, avg_nodes, max_nodes, avg_reported, avg_wall, best_diffs, weights, bests = row
        print(
            f"rank={rank} score={score:.4f} avg_nodes={avg_nodes:.4f} "
            f"max_nodes={max_nodes:.4f} avg_reported={avg_reported:.4f} "
            f"avg_wall={avg_wall:.4f} best_diffs={best_diffs} "
            f"weights=kappa:{weights.kappa},castle:{weights.castle},"
            f"escape:{weights.escape},attack:{weights.attack},line:{weights.line}"
        )
        print(f"  bests {bests}")


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Benchmark opening pruning efficiency for current C++ root ordering."
    )
    parser.add_argument("--depth", type=int, default=5)
    parser.add_argument("--repeat", type=int, default=5)
    parser.add_argument("--timeout", type=float, default=20.0)
    parser.add_argument("--opening-threshold", type=int, default=160)
    parser.add_argument(
        "--weights",
        type=str,
        default="",
        help=(
            "Comma-separated PhiOpen weights: kappa,castle,escape,attack,line "
            "or kappa,castle,escape,attack,line,future_kappa,future_escape,"
            "future_attack,latent_line."
        ),
    )
    parser.add_argument("--grid", action="store_true")
    parser.add_argument("--future-probe-limit", type=int, default=None)
    parser.add_argument("--future-depth", type=int, default=None)
    parser.add_argument("--top", type=int, default=12)
    parser.add_argument(
        "--grid-approx-kappa",
        action="store_true",
        help="Use approximate kappa instead of exact kappa for grid mode.",
    )
    parser.add_argument(
        "--cpp-command",
        nargs="+",
        default=default_cpp_command(),
        help="Command used to start cpp_search.",
    )
    args = parser.parse_args()

    repeat = max(1, args.repeat)
    if args.grid:
        run_grid(
            args.cpp_command,
            args.depth,
            repeat,
            args.opening_threshold,
            not args.grid_approx_kappa,
            args.timeout,
            args.top,
        )
        return 0

    print(
        "opening pruning benchmark: median over "
        f"{repeat} runs, depth={args.depth}, threshold={args.opening_threshold}"
    )
    print("variant ratios are versus OFF; lower nodes_ratio means better pruning")
    weights = None
    if args.weights:
        parts = [int(part) for part in args.weights.split(",")]
        if len(parts) not in {5, 9}:
            raise ValueError("--weights must have five or nine comma-separated integers")
        weights = PhiOpenWeights(*parts)

    for case in OPENING_CASES:
        off = collect(
            args.cpp_command, case, args.depth, repeat, False, None, None, False,
            args.timeout, None, None
        )
        approx = collect(
            args.cpp_command,
            case,
            args.depth,
            repeat,
            True,
            weights,
            args.opening_threshold,
            False,
            args.timeout,
            args.future_probe_limit,
            args.future_depth,
        )
        exact = collect(
            args.cpp_command,
            case,
            args.depth,
            repeat,
            True,
            weights,
            args.opening_threshold,
            True,
            args.timeout,
            args.future_probe_limit,
            args.future_depth,
        )

        print(f"{case.name}: {case.note}")
        print(
            f"  OFF    nodes={off.nodes_median} reported_ms={off.reported_ms_median} "
            f"wall_ms={off.wall_ms_median} best={bestmove_text(off)}"
        )
        for name, summary in (("approx", approx), ("exact ", exact)):
            print(
                f"  {name} nodes={summary.nodes_median} "
                f"nodes_ratio={ratio(off.nodes_median, summary.nodes_median):.3f} "
                f"reported_ratio={ratio(off.reported_ms_median, summary.reported_ms_median):.3f} "
                f"wall_ratio={ratio(off.wall_ms_median, summary.wall_ms_median):.3f} "
                f"best={bestmove_text(summary)}"
            )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
