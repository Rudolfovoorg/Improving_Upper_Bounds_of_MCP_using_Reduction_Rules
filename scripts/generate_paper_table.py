#!/usr/bin/env python3

from __future__ import annotations

import argparse
import re
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path


SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parent

SIZE_TO_RESULTS_DIR = {
    "small": REPO_ROOT / "data/paper_picked_graphs/small_graphs/paper_results",
    "medium": REPO_ROOT / "data/paper_picked_graphs/medium_graphs/paper_results",
}

METHODS = ("Trivial", "Degree", "DSatur", "Lovasz")
METHOD_TABLE_LABELS = {
    "Trivial": r"\texttt{trivial}",
    "Degree": r"\texttt{degree+density}",
    "DSatur": r"\texttt{dsatur}",
    "Lovasz": r"\texttt{sdp}",
}
ALGORITHMS = (
    ("tc", r"\texttt{tc}"),
    ("struc", r"\texttt{rs}"),
    ("tc_struc", r"\texttt{tc+rs}"),
)
THRESHOLDS_SECONDS = (1.0, 60.0, 300.0, 1500.0)
TIME_LIMIT_SECONDS = THRESHOLDS_SECONDS[-1]
OUTPUT_DIR = SCRIPT_DIR / "generated"
COMBINED_OUTPUT = OUTPUT_DIR / "progress_tables.tex"
RE_CURRENT_UB = re.compile(r"Current upperbound is:\s*(\d+).*?at time:[ \t]*(.*)$")
RE_TC_STRUC_UB = re.compile(r"^=+\s*lb:\s*\d+\s*ub:\s*(\d+)\s*=+\s*at time:[ \t]*(.*)$")
RE_CLIQUE = re.compile(r"Clique number:\s*(\d+)")
RE_FINAL_UB = re.compile(r"^Final upper bound:\s*(\d+)\s*$", re.MULTILINE)
RE_EXEC = re.compile(r"Execute time:[ \t]*:[ \t]*([^\n]*)")
RE_TIMEOUT = re.compile(r"\[timeout\].*?time limit of\s*([0-9]+(?:\.[0-9]+)?)s", re.IGNORECASE)
RE_DURATION_TOKEN = re.compile(r"(\d+)\s*(ms|d|h|m|s)")
RE_NUM_CHUNK = re.compile(r"(\d+)")
RE_START_TIME = re.compile(r"^Start time:\s*(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2})\s*$", re.MULTILINE)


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
    initial_bound: int | None
    timed_out: bool = False


def result_path(results_dir: Path, method: str, algorithm: str, graph_name: str) -> Path:
    return results_dir / method / algorithm / f"{graph_name}.out"


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Generate the paper-results LaTeX tables."
    )
    parser.add_argument(
        "size",
        nargs="?",
        choices=("all", *sorted(SIZE_TO_RESULTS_DIR)),
        default="all",
        help="Graph set to read. Default: all.",
    )
    parser.add_argument(
        "--output",
        type=Path,
        help="Output .tex path. Defaults to the corresponding path in scripts/generated/.",
    )
    return parser.parse_args()


def parse_duration_seconds(raw: str) -> float:
    total = 0.0
    for value, unit in RE_DURATION_TOKEN.findall(raw.strip()):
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
    return total


def format_runtime(seconds: float) -> str:
    if seconds < 1.0:
        return r"\textless{}1s"

    rounded = int(round(seconds))
    minutes, seconds_part = divmod(rounded, 60)
    if minutes and seconds_part:
        return f"{minutes}m{seconds_part}s"
    if minutes:
        return f"{minutes}m"
    return f"{seconds_part}s"


def latex_escape(text: str) -> str:
    replacements = {
        "\\": r"\textbackslash{}",
        "_": r"\_",
        "&": r"\&",
        "%": r"\%",
        "#": r"\#",
        "{": r"\{",
        "}": r"\}",
        "$": r"\$",
    }
    return "".join(replacements.get(char, char) for char in text)


def display_graph_name(name: str) -> str:
    return re.sub(r"^evil-N\d+-p\d+-", "evil-", name)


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


def parse_bound_events(text: str) -> tuple[tuple[tuple[float, int], ...], int | None]:
    events: list[tuple[float, int]] = []
    initial_bound: int | None = None
    for line in text.splitlines():
        match = RE_CURRENT_UB.search(line) or RE_TC_STRUC_UB.search(line)
        if match is None:
            continue
        bound = int(match.group(1))
        timestamp = parse_duration_seconds(match.group(2))
        if initial_bound is None:
            initial_bound = bound
        events.append((timestamp, bound))
    return tuple(sorted(events, key=lambda event: event[0])), initial_bound


def observed_runtime_seconds(text: str, events: tuple[tuple[float, int], ...]) -> float:
    # Incomplete logs have no final runtime. Use their last recorded elapsed
    # time, including wall-clock timestamps from work after the last bound.
    elapsed = max((timestamp for timestamp, _ in events), default=0.0)
    timestamps = [datetime.fromisoformat(value) for value in RE_START_TIME.findall(text)]
    if timestamps:
        elapsed = max(elapsed, max((stamp - timestamps[0]).total_seconds() for stamp in timestamps))
    return elapsed


def parse_out_file(path: Path, omega: int | None = None) -> ParsedRun:
    if not path.exists():
        return ParsedRun(events=(), runtime_seconds=0.0, final_bound=None, initial_bound=None)

    text = path.read_text(encoding="utf-8", errors="replace")
    events, initial_bound = parse_bound_events(text)

    # Related methods can finish with a gap between the bounds. Their summary
    # reports an upper bound without claiming to know the clique number.
    final_matches = [int(value) for value in RE_FINAL_UB.findall(text)]
    if not final_matches:
        final_matches = [int(value) for value in RE_CLIQUE.findall(text)]
    final_bound = final_matches[-1] if final_matches else None

    # A recorded upper bound equal to the known optimum also certifies success,
    # even if the final summary was not written.
    optimal_times: list[float] = []
    if final_bound is None and omega is not None:
        optimal_times = [timestamp for timestamp, bound in events if bound == omega]
        if optimal_times:
            final_bound = omega

    timeout_match = RE_TIMEOUT.search(text)
    timed_out = final_bound is None and timeout_match is None
    if timed_out:
        runtime_seconds = observed_runtime_seconds(text, events)
    elif optimal_times:
        runtime_seconds = min(optimal_times)
    elif timeout_match:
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
    if final_bound is not None:
        events = tuple(sorted((*events, (runtime_seconds, final_bound)), key=lambda event: event[0]))
        if initial_bound is None:
            initial_bound = final_bound

    return ParsedRun(
        events=events,
        runtime_seconds=runtime_seconds,
        final_bound=final_bound,
        initial_bound=initial_bound,
        timed_out=timed_out,
    )


def best_bound_at(events: tuple[tuple[float, int], ...], threshold: float) -> int | None:
    candidates = [bound for timestamp, bound in events if timestamp <= threshold]
    if not candidates:
        return None
    return min(candidates)


def format_bound(bound: int | None, omega: int | None) -> str:
    if bound is None:
        return "-"
    if omega is not None and bound == omega:
        return r"\textbf{" + str(bound) + "}"
    return str(bound)


def format_progress_cell(run: ParsedRun, omega: int | None) -> str:
    shown_values: list[int | None] = []
    for threshold in THRESHOLDS_SECONDS:
        # Tables show observed samples only. Plots may carry the final bound
        # forward after an interrupted run, but tables must not do so.
        if run.timed_out and threshold > run.runtime_seconds:
            break
        value = best_bound_at(run.events, threshold)
        shown_values.append(value)
        if omega is not None and value == omega:
            break

    if not any(value is not None for value in shown_values):
        return "-"
    return r" \(\Arrow{.15cm}\) ".join(
        format_bound(value, omega) for value in shown_values
    )


def format_run_runtime(run: ParsedRun) -> str:
    return r"\textsc{T/O}" if run.timed_out else format_runtime(run.runtime_seconds)


def build_table(size: str, results_dir: Path) -> str:
    graph_dir = results_dir.parent
    graphs = load_graphs(graph_dir)

    lines: list[str] = []
    if size == "small":
        # Keep the full table width and let this dedicated float page use some
        # of the upper and lower margins instead of shrinking the table.
        lines.append(r"\begin{table}[p]")
        lines.append(r"    \begin{minipage}[c][\textheight][c]{\linewidth}")
        # Shift the oversized content up by half this spacing so the caption
        # remains clear of the page number.
        lines.append(r"    \vspace*{-1cm}")
    else:
        lines.append(r"\begin{table}[!htbp]")
    lines.append(r"    \centering")
    lines.append(r"    {")
    lines.append(r"        \fontsize{9pt}{9pt}\selectfont")
    lines.append(r"        \setlength{\tabcolsep}{2pt}")
    lines.append(r"        \setlength{\arrayrulewidth}{0.3pt}")
    lines.append("")
    lines.append(r"        \renewcommand{\arraystretch}{0.8}")
    lines.append(r"        \setlength{\extrarowheight}{2pt}")
    lines.append("")
    if size == "small":
        lines.append(r"        \begin{adjustbox}{width=\linewidth}")
    else:
        lines.append(r"        \begin{adjustbox}{max width=\linewidth, max totalheight=0.88\textheight}")
    lines.append(r"            \setlength{\dashlinedash}{0.6pt}")
    lines.append(r"            \setlength{\dashlinegap}{1.5pt}")
    lines.append(r"            \setlength{\arrayrulewidth}{0.4pt}")
    lines.append(
        r"            \begin{tabular}{l l l : l | c: l r |c: l r: |c: l r: |c: l r}"
    )
    lines.append(r"                \hline")
    lines.append(
        r"                Graph & & & Algorithm & "
        + r"\(\omega^u\)"
        + rf" & \multicolumn{{2}}{{:c|}}{{{METHOD_TABLE_LABELS['Trivial']}}} & "
        + r"\(\omega^u\)"
        + rf" & \multicolumn{{2}}{{:c:|}}{{{METHOD_TABLE_LABELS['Degree']}}} & "
        + r"\(\omega^u\)"
        + rf" & \multicolumn{{2}}{{:c:|}}{{{METHOD_TABLE_LABELS['DSatur']}}} & "
        + r"\(\omega^u\)"
        + rf" & \multicolumn{{2}}{{:c}}{{{METHOD_TABLE_LABELS['Lovasz']}}} \\ \hline"
    )

    for graph in graphs:
        cells = {algorithm: [] for algorithm, _ in ALGORITHMS}
        for method in METHODS:
            runs = {}
            for algorithm, _ in ALGORITHMS:
                path = result_path(results_dir, method, algorithm, graph.name)
                if not path.exists():
                    raise FileNotFoundError(f"Missing experiment result: {path}")
                runs[algorithm] = parse_out_file(path, graph.omega)
            initial_bound = next(
                (run.initial_bound for run in runs.values() if run.initial_bound is not None), None
            )

            for algorithm, _ in ALGORITHMS:
                run = runs[algorithm]
                cells[algorithm].extend([
                    format_bound(initial_bound, graph.omega) if algorithm == "tc" else "",
                    format_progress_cell(run, graph.omega),
                    format_run_runtime(run),
                ])

        omega = "-" if graph.omega is None else str(graph.omega)
        graph_name = latex_escape(display_graph_name(graph.name))

        lines.append(
            f"                {graph_name} & \\(n:{graph.n}\\) & \\(m:{graph.m}\\) & \\texttt{{tc}} & "
            + " & ".join(cells["tc"])
            + r" \\"
        )

        lines.append(
            f"                          & \\(\\rho:{graph.density:.2f}\\) & \\(\\omega:{omega}\\) & \\texttt{{rs}} & "
            + " & ".join(cells["struc"])
            + r" \\"
        )

        lines.append(
            r"                          & & & \texttt{tc+rs} & "
            + " & ".join(cells["tc_struc"])
            + r" \\ \hline"
        )

    lines.append(r"            \end{tabular}")
    lines.append(r"        \end{adjustbox}")
    lines.append(r"    }")
    if size == "small":
        lines.append(
            r"    \caption{Progress of upper bounds on small graph instances with at most \(15\,000\) edges. Values are sampled at 1s, 1m, 5m, and 25m seconds, stopping when the optimum or time limit is reached. \textsc{T/O} denotes a run terminated due to insufficient memory.}"
        )
        lines.append(r"    \label{tab:small}")
    else:
        lines.append(
            r"    \caption{Progress of upper bounds on medium graph instances with more than \(15\,000\) and fewer than \(45\,000\) edges. Values are sampled at 1s, 1m, 5m, and 25m seconds, stopping when the optimum or time limit is reached. \textsc{T/O} denotes a run terminated due to insufficient memory.}"
        )
        lines.append(r"    \label{tab:medium}")
    if size == "small":
        lines.append(r"    \end{minipage}")
    lines.append(r"\end{table}")
    lines.append("")
    return "\n".join(lines)


def main() -> None:
    args = parse_args()
    sizes = tuple(SIZE_TO_RESULTS_DIR) if args.size == "all" else (args.size,)
    tables: list[str] = []
    for size in sizes:
        results_dir = SIZE_TO_RESULTS_DIR[size]
        if not results_dir.exists():
            raise FileNotFoundError(f"Results directory does not exist: {results_dir}")
        tables.append(build_table(size, results_dir))

    if args.output is not None:
        output_path = args.output
    elif args.size == "all":
        output_path = COMBINED_OUTPUT
    else:
        output_path = OUTPUT_DIR / f"{args.size}_table.tex"

    table = "\n\n\n".join(tables)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(table, encoding="utf-8")
    print(f"Wrote {output_path}")


if __name__ == "__main__":
    main()
