import argparse
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT_DIR = Path(__file__).resolve().parents[1]
if str(ROOT_DIR) not in sys.path:
    sys.path.insert(0, str(ROOT_DIR))

from tools.benchmark_cpp_ordering import PhiOpenWeights, default_cpp_command
from tools.inspect_cpp_ordering import parse_weights, run_debug_ordering


INFO_RE = re.compile(
    r"info depth (?P<depth>\d+) score cp (?P<score>-?\d+) "
    r"nodes (?P<nodes>\d+) time (?P<time>\d+) pv (?P<pv>.*)"
)
BESTMOVE_RE = re.compile(r"bestmove (?P<bestmove>\S+)")


@dataclass(frozen=True)
class OpeningAuditCase:
    name: str
    position: str
    targets: tuple[str, ...]
    note: str


CASES = [
    OpeningAuditCase(
        "startpos",
        "startpos",
        ("7g7f", "2g2f", "5g5f"),
        "First-move natural candidates; Phi_open should usually stay neutral here.",
    ),
    OpeningAuditCase(
        "bishop_opened",
        "startpos moves 7g7f 3c3d",
        ("8h2b+", "8h2b", "2g2f", "6g6f"),
        "Bishop exchange tactic plus common development moves.",
    ),
    OpeningAuditCase(
        "after_common_opening_moves",
        "startpos moves 7g7f 3c3d 2g2f 8c8d 2f2e",
        ("2b8h", "2b8h+", "8d8e", "3a3b", "4a3b"),
        "White to move after early rook-pawn pressure; bishop exchange should not be buried.",
    ),
    OpeningAuditCase(
        "yagura_like_opening",
        "startpos moves 7g7f 3c3d 6g6f 8c8d 7i6h 7a6b 5g5f 5c5d 6i7h 3a4b 5i6i 4a3b",
        ("8h7i", "6h7g", "6h6g", "7f7e", "6f6e", "5f5e"),
        "Castle-development position; avoid over-promoting small pawn pushes.",
    ),
]


def run_bestmove(command: list[str], position: str, depth: int, timeout: float) -> str:
    commands = [f"position {position}", f"go depth {depth}", "quit"]
    process = subprocess.run(
        command,
        input="\n".join(commands) + "\n",
        text=True,
        capture_output=True,
        timeout=timeout,
        check=False,
    )
    if process.returncode != 0:
        raise RuntimeError(
            f"cpp_search failed with code {process.returncode}:\n{process.stderr}"
        )
    match = BESTMOVE_RE.search(process.stdout)
    if match is None:
        raise ValueError(f"could not parse bestmove:\n{process.stdout}")
    return match.group("bestmove")


def rank_map(rows: list[dict[str, str]]) -> dict[str, dict[str, str]]:
    return {row["move"]: row for row in rows}


def format_rank(row: dict[str, str] | None) -> str:
    if row is None:
        return "missing"
    return (
        f"rank={row['rank']} total={row['total']} opening={row['opening']} "
        f"flags=cap:{row['capture']}/prom:{row['promotion']}/near:{row['near_king']}"
    )


def print_case(
    case: OpeningAuditCase,
    rows: list[dict[str, str]],
    baseline_bestmove: str,
    threshold: int | None,
) -> None:
    by_move = rank_map(rows)
    active = sum(1 for row in rows if int(row["total"]) != 0)
    print(f"{case.name}: threshold={threshold if threshold is not None else 'default'}")
    print(f"  note: {case.note}")
    print(f"  active_rows={active}/{len(rows)} off_depth_best={baseline_bestmove}")
    print(f"  off_depth_best_rank: {format_rank(by_move.get(baseline_bestmove))}")
    for target in case.targets:
        print(f"  target {target:<6}: {format_rank(by_move.get(target))}")
    print("  top:")
    for row in rows[:8]:
        print(
            f"    #{row['rank']:>2} {row['move']:<7} total={row['total']:>6} "
            f"opening={row['opening']:>6}"
        )


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Audit whether opening ordering promotes expected root moves."
    )
    parser.add_argument("--depth", type=int, default=5)
    parser.add_argument("--limit", type=int, default=256)
    parser.add_argument("--timeout", type=float, default=20.0)
    parser.add_argument(
        "--opening-threshold",
        type=int,
        default=160,
        help="PhiOpenOrderThreshold used for ordering inspection.",
    )
    parser.add_argument(
        "--exact-kappa",
        action="store_true",
        help="Use exact min-cut kappa for Phi_open ordering inspection.",
    )
    parser.add_argument(
        "--weights",
        type=str,
        default="",
        help="Comma-separated Phi_open weights: kappa,castle,escape,attack,line.",
    )
    parser.add_argument(
        "--cpp-command",
        nargs="+",
        default=default_cpp_command(),
        help="Command used to start cpp_search.",
    )
    args = parser.parse_args()

    weights: PhiOpenWeights | None = parse_weights(args.weights)
    for case in CASES:
        baseline_bestmove = run_bestmove(
            args.cpp_command, case.position, args.depth, args.timeout
        )
        rows = run_debug_ordering(
            args.cpp_command,
            case.position,
            args.limit,
            weights,
            args.opening_threshold,
            args.exact_kappa,
            args.timeout,
        )
        print_case(case, rows, baseline_bestmove, args.opening_threshold)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
