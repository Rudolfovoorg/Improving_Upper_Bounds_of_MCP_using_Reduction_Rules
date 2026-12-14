#!/usr/bin/env python3

from __future__ import annotations

import argparse
import math
import re
from dataclasses import dataclass
from pathlib import Path


SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parent
OUTPUT_DIR = SCRIPT_DIR / "generated"
DEFAULT_OUTPUT = OUTPUT_DIR / "heatmap_comparison.tex"
DEFAULT_BUCKET_COUNT = 10
TIME_LIMIT_SECONDS = 1500.0
MIN_REPORTED_SECONDS = 0.001

SIZE_TO_GRAPH_DIR = {
    "small": REPO_ROOT / "data/paper_picked_graphs/small_graphs",
    "medium": REPO_ROOT / "data/paper_picked_graphs/medium_graphs",
}

RE_CURRENT_UB = re.compile(r"Current upperbound is:\s*(\d+).*?at time:[ \t]*(.*)$")
RE_TC_STRUC_UB = re.compile(r"^=+\s*lb:\s*\d+\s*ub:\s*(\d+)\s*=+\s*at time:[ \t]*(.*)$")
RE_CLIQUE = re.compile(r"Clique number:\s*(\d+)")
RE_EXEC = re.compile(r"Execute time:[ \t]*:[ \t]*([^\n]*)")
RE_TIMEOUT = re.compile(r"\[timeout\].*?time limit of\s*([0-9]+(?:\.[0-9]+)?)s", re.IGNORECASE)
RE_DURATION_TOKEN = re.compile(r"(\d+)\s*(ms|d|h|m|s)")
RE_NUM_CHUNK = re.compile(r"(\d+)")


@dataclass(frozen=True)
class GraphInfo:
    name: str
    n: int
    m: int
    density: float
    omega: int | None


@dataclass(frozen=True)
class ParsedRun:
    events: tuple[tuple[float, int], ...]
    runtime_seconds: float
    final_bound: int | None


@dataclass(frozen=True)
class BucketCount:
    beaten: int = 0
    total: int = 0


@dataclass(frozen=True)
class RatioStats:
    ratio_sum: float = 0.0
    count: int = 0
    lower_bound_count: int = 0


@dataclass(frozen=True)
class ComparisonResult:
    beaten: bool
    lovasz_time: float | None
    lovasz_bound: int | None
    dsatur_time: float | None
    lovasz_runtime: float | None = None
    dsatur_runtime: float | None = None
    fallback_target: int | None = None


@dataclass(frozen=True)
class HeatmapData:
    counts: dict[str, list[BucketCount]]
    speedups: list[RatioStats]
    slowups: list[RatioStats]


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Generate a LaTeX heatmap for DSatur tc+rs wins over Lovasz."
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=DEFAULT_OUTPUT,
        help=f"Output .tex path. Default: {DEFAULT_OUTPUT}",
    )
    parser.add_argument(
        "--bucket-count",
        type=int,
        default=DEFAULT_BUCKET_COUNT,
        help=f"Number of edge-density buckets. Default: {DEFAULT_BUCKET_COUNT}.",
    )
    return parser.parse_args()


def parse_duration_seconds(raw: str) -> float:
    total = 0.0
    matched = False
    for value, unit in RE_DURATION_TOKEN.findall(raw.strip()):
        matched = True
        number = int(value)
        if unit == "ms":
            total += number / 1000.0
        elif unit == "s":
            total += number
        elif unit == "m":
            total += 60.0 * number
        elif unit == "h":
            total += 3600.0 * number
        elif unit == "d":
            total += 86400.0 * number
    if not matched or total <= 0.0:
        return MIN_REPORTED_SECONDS
    return total


def format_seconds(seconds: float | None) -> str:
    if seconds is None:
        return "-"
    seconds = max(seconds, MIN_REPORTED_SECONDS)
    if seconds < 1.0:
        return f"{seconds:.3f}s"

    rounded = int(round(seconds))
    hours, remainder = divmod(rounded, 3600)
    minutes, seconds_part = divmod(remainder, 60)
    if hours:
        return f"{hours}h{minutes}m{seconds_part}s"
    if minutes:
        return f"{minutes}m{seconds_part}s" if seconds_part else f"{minutes}m"
    return f"{seconds_part}s"


def natural_name_key(name: str) -> list[tuple[int, int | str]]:
    key: list[tuple[int, int | str]] = []
    for chunk in RE_NUM_CHUNK.split(name.lower()):
        if not chunk:
            continue
        if chunk.isdigit():
            key.append((0, int(chunk)))
        else:
            key.append((1, chunk))
    return key


def load_lower_bounds(path: Path) -> dict[str, int]:
    lower_bounds: dict[str, int] = {}
    if not path.exists():
        return lower_bounds

    with path.open("r", encoding="utf-8", errors="replace") as handle:
        for line in handle:
            parts = line.split()
            if len(parts) < 2:
                continue
            try:
                lower_bounds[parts[0]] = int(parts[1])
            except ValueError:
                continue
    return lower_bounds


def parse_graph_header(path: Path) -> tuple[int, int]:
    with path.open("r", encoding="utf-8", errors="replace") as handle:
        first_line = handle.readline().split()
    if len(first_line) < 2:
        raise ValueError(f"Invalid graph header in {path}")
    return int(first_line[0]), int(first_line[1])


def load_graphs(graph_dir: Path) -> list[GraphInfo]:
    lower_bounds = load_lower_bounds(graph_dir / "lower_bounds.lbs")
    graphs: list[GraphInfo] = []

    for graph_path in graph_dir.glob("*.txt"):
        n, m = parse_graph_header(graph_path)
        density = 0.0 if n <= 1 else (2.0 * m) / (n * (n - 1))
        graphs.append(
            GraphInfo(
                name=graph_path.stem,
                n=n,
                m=m,
                density=density,
                omega=lower_bounds.get(graph_path.name),
            )
        )

    return sorted(graphs, key=lambda graph: natural_name_key(graph.name))


def parse_bound_events(text: str) -> tuple[tuple[float, int], ...]:
    events: list[tuple[float, int]] = []
    for line in text.splitlines():
        match = RE_CURRENT_UB.search(line) or RE_TC_STRUC_UB.search(line)
        if match is None:
            continue
        events.append((parse_duration_seconds(match.group(2)), int(match.group(1))))
    return tuple(sorted(events, key=lambda event: event[0]))


def parse_out_file(path: Path) -> ParsedRun:
    if not path.exists():
        return ParsedRun(events=(), runtime_seconds=0.0, final_bound=None)

    text = path.read_text(encoding="utf-8", errors="replace")
    events = parse_bound_events(text)
    final_matches = [int(value) for value in RE_CLIQUE.findall(text)]
    final_bound = final_matches[-1] if final_matches else None

    timeout_match = RE_TIMEOUT.search(text)
    if timeout_match:
        runtime_seconds = float(timeout_match.group(1))
    else:
        runtimes = [
            parse_duration_seconds(value)
            for value in RE_EXEC.findall(text)
            if value.strip()
        ]
        if runtimes:
            runtime_seconds = runtimes[-1]
        elif events:
            runtime_seconds = max(timestamp for timestamp, _ in events)
        else:
            runtime_seconds = 0.0

    if events:
        runtime_seconds = max(runtime_seconds, max(timestamp for timestamp, _ in events))
    if final_bound is None and timeout_match is None:
        runtime_seconds = max(runtime_seconds, TIME_LIMIT_SECONDS)
    runtime_seconds = max(runtime_seconds, MIN_REPORTED_SECONDS)
    if final_bound is not None:
        events = tuple(sorted((*events, (runtime_seconds, final_bound)), key=lambda event: event[0]))

    return ParsedRun(
        events=events,
        runtime_seconds=runtime_seconds,
        final_bound=final_bound,
    )


def first_lovasz_bound(results_dir: Path, graph_name: str) -> tuple[float, int] | None:
    path = results_dir / "Lovasz" / "tc" / f"{graph_name}.out"
    if not path.exists():
        return None

    text = path.read_text(encoding="utf-8", errors="replace")
    events = parse_bound_events(text)
    if not events:
        return None
    return events[0]


def earliest_reaches(events: tuple[tuple[float, int], ...], target: int) -> float | None:
    for timestamp, bound in sorted(events, key=lambda event: event[0]):
        if bound <= target:
            return timestamp
    return None


def compare_dsatur_to_lovasz(graph: GraphInfo, results_dir: Path) -> ComparisonResult:
    dsatur_run = parse_out_file(results_dir / "DSatur" / "tc_struc" / f"{graph.name}.out")
    lovasz_path = results_dir / "Lovasz" / "tc" / f"{graph.name}.out"
    lovasz_runtime = parse_out_file(lovasz_path).runtime_seconds if lovasz_path.exists() else None
    lovasz_initial = first_lovasz_bound(results_dir, graph.name)

    if lovasz_initial is None:
        if graph.omega is None:
            return ComparisonResult(
                beaten=False,
                lovasz_time=None,
                lovasz_bound=None,
                dsatur_time=None,
                lovasz_runtime=lovasz_runtime,
                dsatur_runtime=dsatur_run.runtime_seconds,
            )
        dsatur_time = earliest_reaches(dsatur_run.events, graph.omega)
        return ComparisonResult(
            beaten=dsatur_time is not None,
            lovasz_time=None,
            lovasz_bound=None,
            dsatur_time=dsatur_time,
            lovasz_runtime=lovasz_runtime,
            dsatur_runtime=dsatur_run.runtime_seconds,
            fallback_target=graph.omega,
        )

    lovasz_time, lovasz_bound = lovasz_initial
    dsatur_time = earliest_reaches(dsatur_run.events, lovasz_bound)
    return ComparisonResult(
        beaten=dsatur_time is not None and dsatur_time < lovasz_time,
        lovasz_time=lovasz_time,
        lovasz_bound=lovasz_bound,
        dsatur_time=dsatur_time,
        dsatur_runtime=dsatur_run.runtime_seconds,
    )


def dsatur_beats_lovasz(graph: GraphInfo, results_dir: Path) -> bool:
    return compare_dsatur_to_lovasz(graph, results_dir).beaten


def density_bucket_index(density: float, bucket_count: int) -> int:
    bounded_density = min(max(density, 0.0), 1.0 - 1e-12)
    return min(bucket_count - 1, int(math.floor(bounded_density * bucket_count)))


def empty_bucket_counts(bucket_count: int) -> list[BucketCount]:
    return [BucketCount() for _ in range(bucket_count)]


def empty_ratio_stats(bucket_count: int) -> list[RatioStats]:
    return [RatioStats() for _ in range(bucket_count)]


def add_bucket_result(
    buckets: list[BucketCount],
    bucket_index: int,
    beaten: bool,
) -> None:
    current = buckets[bucket_index]
    buckets[bucket_index] = BucketCount(
        beaten=current.beaten + int(beaten),
        total=current.total + 1,
    )


def add_ratio_result(
    ratio_stats: list[RatioStats],
    bucket_index: int,
    ratio: float,
    lower_bound: bool = False,
) -> None:
    current = ratio_stats[bucket_index]
    ratio_stats[bucket_index] = RatioStats(
        ratio_sum=current.ratio_sum + ratio,
        count=current.count + 1,
        lower_bound_count=current.lower_bound_count + int(lower_bound),
    )


def add_comparison_ratio_stats(
    speedups: list[RatioStats],
    slowups: list[RatioStats],
    bucket_index: int,
    comparison: ComparisonResult,
) -> None:
    if comparison.lovasz_time is None:
        if comparison.lovasz_runtime is None or comparison.dsatur_time is None:
            return

        lovasz_runtime = max(comparison.lovasz_runtime, MIN_REPORTED_SECONDS)
        dsatur_time = max(comparison.dsatur_time, MIN_REPORTED_SECONDS)
        if dsatur_time < lovasz_runtime:
            add_ratio_result(
                speedups,
                bucket_index,
                lovasz_runtime / dsatur_time,
                lower_bound=True,
            )
        return

    lovasz_time = max(comparison.lovasz_time, MIN_REPORTED_SECONDS)
    if comparison.dsatur_time is not None:
        dsatur_time = max(comparison.dsatur_time, MIN_REPORTED_SECONDS)
        if dsatur_time < lovasz_time:
            add_ratio_result(speedups, bucket_index, lovasz_time / dsatur_time)
        elif dsatur_time > lovasz_time:
            add_ratio_result(slowups, bucket_index, dsatur_time / lovasz_time)
        return

    if comparison.dsatur_runtime is None:
        return

    dsatur_runtime = max(comparison.dsatur_runtime, MIN_REPORTED_SECONDS)
    if dsatur_runtime > lovasz_time:
        add_ratio_result(
            slowups,
            bucket_index,
            dsatur_runtime / lovasz_time,
            lower_bound=True,
        )


def format_comparison_line(label: str, graph: GraphInfo, comparison: ComparisonResult) -> str:
    if comparison.fallback_target is not None:
        lovasz_text = "Lovasz initial bound unavailable"
        target_text = str(comparison.fallback_target)
    else:
        lovasz_text = (
            f"Lovasz initial {comparison.lovasz_bound} at "
            f"{format_seconds(comparison.lovasz_time)}"
        )
        target_text = str(comparison.lovasz_bound)

    return (
        f"line={label}; instance={graph.name}; density={graph.density:.4f}; "
        f"{lovasz_text}; DSatur tc+rs reached <= {target_text} at "
        f"{format_seconds(comparison.dsatur_time)}"
    )


def print_win_report(reported_lines: list[str]) -> None:
    print("DSatur tc+rs instances that beat the Lovasz initial-bound computation:")
    if not reported_lines:
        print("  none")
        return
    for line in reported_lines:
        print(f"  {line}")


def build_heatmap_data(bucket_count: int) -> HeatmapData:
    counts = {
        "Small": empty_bucket_counts(bucket_count),
        "Medium": empty_bucket_counts(bucket_count),
        "Combined": empty_bucket_counts(bucket_count),
    }
    speedups = empty_ratio_stats(bucket_count)
    slowups = empty_ratio_stats(bucket_count)
    reported_lines: list[str] = []

    for label, graph_dir in (("Small", SIZE_TO_GRAPH_DIR["small"]), ("Medium", SIZE_TO_GRAPH_DIR["medium"])):
        results_dir = graph_dir / "paper_results"
        for graph in load_graphs(graph_dir):
            bucket_index = density_bucket_index(graph.density, bucket_count)
            comparison = compare_dsatur_to_lovasz(graph, results_dir)
            add_bucket_result(counts[label], bucket_index, comparison.beaten)
            add_bucket_result(counts["Combined"], bucket_index, comparison.beaten)
            add_comparison_ratio_stats(speedups, slowups, bucket_index, comparison)
            if comparison.beaten:
                reported_lines.append(format_comparison_line(label, graph, comparison))

    print_win_report(reported_lines)
    return HeatmapData(counts=counts, speedups=speedups, slowups=slowups)


def build_counts(bucket_count: int) -> dict[str, list[BucketCount]]:
    return build_heatmap_data(bucket_count).counts


def bucket_label(index: int, bucket_count: int) -> str:
    lower = index / bucket_count
    upper = (index + 1) / bucket_count
    right = "]" if index == bucket_count - 1 else ")"
    return rf"\([{lower:.1f},{upper:.1f}{right}\)"


def cell_fill(count: BucketCount) -> str:
    if count.total == 0:
        return "gray!15"
    intensity = 10 + round(80 * count.beaten / count.total)
    return f"blue!{intensity}!white"


def cell_text(count: BucketCount) -> str:
    return f"{count.beaten}/{count.total}"


def accumulated_win_text(counts: list[BucketCount]) -> str:
    return f"{sum(count.beaten for count in counts)}/{sum(count.total for count in counts)}"


def format_ratio(stats: RatioStats) -> str:
    if stats.count == 0:
        return "-"

    ratio = stats.ratio_sum / stats.count
    if ratio < 10.0:
        value = f"{ratio:.1f}"
    else:
        value = f"{ratio:.0f}"
        integer_part, dot, decimal_part = value.partition(".")
        value = f"{int(integer_part):,}{dot}{decimal_part}"

    prefix = r"\(>\)" if stats.lower_bound_count else ""
    return rf"{prefix}{value}\(\times\)"


def build_tex(data: HeatmapData, bucket_count: int) -> str:
    cell_width = 1.08
    cell_height = 0.72
    left_offset = 2.0
    top_y = 0.0
    column_label_y = -0.42
    accumulated_wins_x = left_offset + bucket_count * cell_width + 0.52
    corner_radius = "1.7pt"
    row_order = ("Small", "Medium", "Combined")
    ratio_rows = (
        ("Avg. speedup", data.speedups),
        ("Avg. slowdown", data.slowups),
    )

    lines: list[str] = []
    lines.append(r"% Requires in the LaTeX preamble:")
    lines.append(r"% \usepackage{tikz}")
    lines.append(r"\begin{figure}[!htbp]")
    lines.append(r"    \centering")
    lines.append(r"    \begin{adjustbox}{max width=\textwidth}")
    lines.append(r"    \begin{tikzpicture}[")
    lines.append(r"        celltext/.style={font=\scriptsize, text=black, fill=white, fill opacity=0.86, text opacity=1, inner sep=1.1pt},")
    lines.append(r"        rowlabel/.style={font=\small, anchor=east},")
    lines.append(r"        collabel/.style={font=\scriptsize, rotate=45, anchor=west},")
    lines.append(rf"        heatcell/.style={{draw=white, line width=0.45pt, rounded corners={corner_radius}}},")
    lines.append(r"        ratiocell/.style={draw=white, line width=0.45pt, rounded corners=1.7pt, fill=white},")
    lines.append(r"    ]")

    for index in range(bucket_count):
        x = left_offset + index * cell_width + 0.12
        lines.append(
            rf"        \node[collabel] at ({x:.2f},{top_y + column_label_y:.2f}) {{{bucket_label(index, bucket_count)}}};"
        )

    for row_index, row_label in enumerate(row_order):
        y = top_y - (row_index + 1) * cell_height
        lines.append(
            rf"        \node[rowlabel] at ({left_offset - 0.16:.2f},{y - cell_height / 2:.2f}) {{{row_label}}};"
        )
        for column_index, count in enumerate(data.counts[row_label]):
            x = left_offset + column_index * cell_width
            lines.append(
                rf"        \filldraw[heatcell, fill={cell_fill(count)}] "
                rf"({x:.2f},{y:.2f}) rectangle ({x + cell_width:.2f},{y - cell_height:.2f});"
            )
            lines.append(
                rf"        \node[celltext] at ({x + cell_width / 2:.2f},{y - cell_height / 2:.2f}) "
                rf"{{{cell_text(count)}}};"
            )
        lines.append(
            rf"        \node[font=\scriptsize, text=black] at ({accumulated_wins_x:.2f},{y - cell_height / 2:.2f}) "
            rf"{{{accumulated_win_text(data.counts[row_label])}}};"
        )

    for ratio_index, (row_label, ratio_stats) in enumerate(ratio_rows, start=len(row_order)):
        y = top_y - (ratio_index + 1) * cell_height
        lines.append(
            rf"        \node[rowlabel] at ({left_offset - 0.16:.2f},{y - cell_height / 2:.2f}) {{{row_label}}};"
        )
        for column_index, stats in enumerate(ratio_stats):
            x = left_offset + column_index * cell_width
            lines.append(
                rf"        \filldraw[ratiocell] "
                rf"({x:.2f},{y:.2f}) rectangle ({x + cell_width:.2f},{y - cell_height:.2f});"
            )
            lines.append(
                rf"        \node[celltext] at ({x + cell_width / 2:.2f},{y - cell_height / 2:.2f}) "
                rf"{{{format_ratio(stats)}}};"
            )

    legend_y = top_y - (len(row_order) + len(ratio_rows) + 1.45) * cell_height
    legend_x = left_offset
    lines.append(
        rf"        \filldraw[heatcell, fill=blue!10!white] "
        rf"({legend_x:.2f},{legend_y:.2f}) rectangle ({legend_x + 0.55:.2f},{legend_y - 0.20:.2f});"
    )
    lines.append(
        rf"        \filldraw[heatcell, fill=blue!90!white] "
        rf"({legend_x + 0.65:.2f},{legend_y:.2f}) rectangle ({legend_x + 1.20:.2f},{legend_y - 0.20:.2f});"
    )
    lines.append(
        rf"        \node[anchor=west, font=\scriptsize] at ({legend_x + 1.34:.2f},{legend_y - 0.10:.2f}) "
        r"{larger fraction of wins};"
    )
    lines.append(r"    \end{tikzpicture}")
    lines.append(r"    \end{adjustbox}")
    lines.append(
        r"    \caption{Comparison between \texttt{dsatur} with \texttt{tc+rs} and direct computation of the initial \texttt{sdp} bound, grouped by edge-density bucket. The bottom rows report mean speedup and slowdown factors. For speedups, a leading \textgreater{} means that the \texttt{sdp} run did not finish within the time limit, so the reported speedup is only a lower bound. For slowdowns, the same leading symbol means that \texttt{dsatur} with \texttt{tc+rs} did not reach the target bound within the time limit, so the reported slowdown is only a lower bound.}"
    )
    lines.append(r"    \label{plot:heatmap}")
    lines.append(r"\end{figure}")
    lines.append("")
    lines.append("")
    lines.append("")
    lines.append(
        r"%Comparison of \texttt{dsatur} with \texttt{tc+rs} against the direct computation of the initial \texttt{sdp} bound, grouped by edge-density bucket. The bottom rows report the arithmetic mean speedup and slowdown factors over the combined data. Speedups exclude instances for which no initial \texttt{sdp} bound was obtained. A leading \textgreater{} indicates a lower bound caused by a \texttt{dsatur} with \texttt{tc+rs} run that did not reach the target bound."
    )
    return "\n".join(lines) + "\n"


def main() -> None:
    args = parse_args()
    if args.bucket_count <= 0:
        raise SystemExit("--bucket-count must be positive")

    data = build_heatmap_data(args.bucket_count)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(build_tex(data, args.bucket_count), encoding="utf-8")
    print(f"Wrote {args.output}")


if __name__ == "__main__":
    main()
