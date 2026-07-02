import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT_DIR = Path(__file__).resolve().parents[1]
if str(ROOT_DIR) not in sys.path:
    sys.path.insert(0, str(ROOT_DIR))

from tools.benchmark_cpp_ordering import CASES, PhiOpenWeights, default_cpp_command


ORDERING_RE = re.compile(
    r"info string ordering rank=(?P<rank>\d+) move=(?P<move>\S+) "
    r"total=(?P<total>-?\d+) opening=(?P<opening>-?\d+) "
    r"mphi_score=(?P<mphi_score>-?\d+) capture=(?P<capture>[01]) "
    r"promotion=(?P<promotion>[01]) check=(?P<check>[01]) "
    r"near_king=(?P<near_king>[01]) ran_mphi=(?P<ran_mphi>[01]) "
    r"mphi_status=(?P<mphi_status>\S+) m_phi=(?P<m_phi>-?\d+)"
    r"(?: open_opp=(?P<open_opp>-?\d+) open_self=(?P<open_self>-?\d+) "
    r"open_kappa=(?P<open_kappa>-?\d+) open_castle=(?P<open_castle>-?\d+) "
    r"open_escape=(?P<open_escape>-?\d+) open_attack=(?P<open_attack>-?\d+) "
    r"open_line=(?P<open_line>-?\d+)"
    r"(?: open_future_kappa=(?P<open_future_kappa>-?\d+) "
    r"open_future_escape=(?P<open_future_escape>-?\d+) "
    r"open_future_attack=(?P<open_future_attack>-?\d+) "
    r"open_latent_line=(?P<open_latent_line>-?\d+))?)?"
)


def parse_weights(value: str) -> PhiOpenWeights | None:
    if not value:
        return None
    parts = [int(part) for part in value.split(",")]
    if len(parts) not in {5, 9}:
        raise ValueError(
            "--weights must have five or nine comma-separated integers "
            "(kappa,castle,escape,attack,line[,future_kappa,future_escape,"
            "future_attack,latent_line])"
        )
    return PhiOpenWeights(*parts)


def run_debug_ordering(
    command: list[str],
    position: str,
    limit: int,
    weights: PhiOpenWeights | None,
    opening_threshold: int | None,
    exact_kappa: bool,
    timeout: float,
) -> list[dict[str, str]]:
    commands = [
        "setoption name UseMateAttraction value true",
        "setoption name MateAttractionMaxChecks value 4",
        "setoption name MateAttractionE1Skip value 4",
    ]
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
        commands.append(f"setoption name PhiOpenOrderThreshold value {opening_threshold}")
    if exact_kappa:
        commands.append("setoption name PhiOpenExactKappa value true")
    commands.extend([f"position {position}", f"debug ordering limit {limit}", "quit"])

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

    rows: list[dict[str, str]] = []
    for line in process.stdout.splitlines():
        match = ORDERING_RE.match(line)
        if match is not None:
            rows.append(match.groupdict())
    return rows


def print_case(name: str, rows: list[dict[str, str]]) -> None:
    print(f"{name}:")
    if not rows:
        print("  no ordering rows")
        return
    active = sum(1 for row in rows if int(row["total"]) != 0)
    mphi = sum(1 for row in rows if row["ran_mphi"] == "1")
    print(f"  active_rows={active}/{len(rows)} mphi_rows={mphi}/{len(rows)}")
    for row in rows:
        flags = []
        if row["capture"] == "1":
            flags.append("cap")
        if row["promotion"] == "1":
            flags.append("prom")
        if row["check"] == "1":
            flags.append("check")
        if row["near_king"] == "1":
            flags.append("near")
        flag_text = ",".join(flags) if flags else "-"
        print(
            f"  #{row['rank']:>2} {row['move']:<7} total={row['total']:>6} "
            f"open={row['opening']:>6} mphi={row['mphi_score']:>6} "
            f"flags={flag_text:<15} status={row['mphi_status']:<15} m_phi={row['m_phi']}"
        )
        if row.get("open_opp") is not None:
            print(
                f"      open_parts opp={row['open_opp']:>6} self={row['open_self']:>6} "
                f"kappa={row['open_kappa']:>6} castle={row['open_castle']:>6} "
                f"escape={row['open_escape']:>6} attack={row['open_attack']:>6} "
                f"line={row['open_line']:>6}"
            )
            if row.get("open_future_kappa") is not None:
                print(
                    f"      open_future kappa={row['open_future_kappa']:>6} "
                    f"escape={row['open_future_escape']:>6} "
                    f"attack={row['open_future_attack']:>6} "
                    f"latent_line={row['open_latent_line']:>6}"
                )


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Inspect C++ root ordering score details for benchmark cases."
    )
    parser.add_argument("--limit", type=int, default=8)
    parser.add_argument("--timeout", type=float, default=20.0)
    parser.add_argument(
        "--case",
        action="append",
        default=[],
        help="Case name to inspect. Can be passed multiple times. Defaults to all cases.",
    )
    parser.add_argument(
        "--weights",
        type=str,
        default="",
        help=(
            "Comma-separated Phi_open weights: kappa,castle,escape,attack,line "
            "or kappa,castle,escape,attack,line,future_kappa,future_escape,"
            "future_attack,latent_line."
        ),
    )
    parser.add_argument(
        "--opening-threshold",
        type=int,
        default=None,
        help="Override PhiOpenOrderThreshold.",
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

    selected_names = set(args.case)
    weights = parse_weights(args.weights)
    cases = [case for case in CASES if not selected_names or case.name in selected_names]
    missing = selected_names.difference(case.name for case in cases)
    if missing:
        raise ValueError(f"unknown case name(s): {', '.join(sorted(missing))}")

    for case in cases:
        rows = run_debug_ordering(
            args.cpp_command,
            case.position,
            args.limit,
            weights,
            args.opening_threshold,
            args.exact_kappa,
            args.timeout,
        )
        print_case(case.name, rows)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
