#!/usr/bin/env python3

from __future__ import annotations

import argparse
import math
import re
from dataclasses import dataclass
from pathlib import Path

from generate_paper_table import (
    OUTPUT_DIR,
    SIZE_TO_RESULTS_DIR,
    best_bound_at,
    load_graphs,
    parse_duration_seconds,
    parse_out_file,
    result_path,
)


DEFAULT_OUTPUT = OUTPUT_DIR / "first_minute_progress_plots.tex"
SECONDS = tuple(range(0, 61))
LABEL_SECONDS = tuple(range(0, 61, 5))
Y_MAX_STEP = 50
Y_MAX_HEADROOM = 1.05
ALGORITHMS = (
    ("tc", "tc", "solid"),
    ("struc", "rs", "dotted"),
    ("tc_struc", "tc+rs", "dashed"),
)
RE_TC_UB_WITH_D = re.compile(
    r"Current upperbound is:\s*(\d+).*?at d:\s*(\d+).*?at time:[ \t]*(.*)$"
)


@dataclass(frozen=True)
class RunSample:
    optimum: int
    events: tuple[tuple[float, int], ...]
    initial_bound: int
    d_events: tuple[tuple[float, int], ...]


@dataclass(frozen=True)
class PlotCurve:
    algorithm: str
    algorithm_label: str
    line_style: str
    points: tuple[tuple[int, float], ...]
    instance_count: int


@dataclass(frozen=True)
class PlotPanel:
    size: str
    method: str
    title: str
    color: str
    curves: tuple[PlotCurve, ...]
    d_labels: tuple[tuple[int, float], ...]


PANEL_SPECS = (
    ("small", "Trivial", r"Small: \texttt{trivial}", "blue"),
    ("small", "Degree", r"Small: \texttt{degree+density}", "red"),
    ("medium", "Trivial", r"Medium: \texttt{trivial}", "blue"),
    ("medium", "Degree", r"Medium: \texttt{degree+density}", "red"),
)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Generate first-minute LaTeX pgfplots for upper-bound progress."
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=DEFAULT_OUTPUT,
        help=f"Output .tex path. Default: {DEFAULT_OUTPUT}",
    )
    return parser.parse_args()


def parse_d_events(path: Path) -> tuple[tuple[float, int], ...]:
    if not path.exists():
        return ()

    text = path.read_text(encoding="utf-8", errors="replace")
    events: list[tuple[float, int]] = []
    for line in text.splitlines():
        match = RE_TC_UB_WITH_D.search(line)
        if match is None:
            continue
        d_value = int(match.group(2))
        timestamp = parse_duration_seconds(match.group(3))
        events.append((timestamp, d_value))
    return tuple(sorted(events, key=lambda event: event[0]))


def percentage_gap(bound: int, optimum: int) -> float:
    return max(0.0, 100.0 * (bound - optimum) / optimum)


def current_bound_at(sample: RunSample, second: int) -> int:
    if second == 0:
        return sample.initial_bound

    bound = best_bound_at(sample.events, float(second))
    if bound is None:
        return sample.initial_bound
    return bound


def current_d_at(sample: RunSample, second: int) -> int:
    if not sample.d_events:
        return 0

    current_d = sample.d_events[0][1]
    for timestamp, d_value in sample.d_events:
        if timestamp > second:
            break
        current_d = d_value
    return current_d


def load_samples(size: str, method: str, algorithm: str) -> list[RunSample]:
    results_dir = SIZE_TO_RESULTS_DIR[size]
    graphs = load_graphs(results_dir.parent)
    samples: list[RunSample] = []

    for graph in graphs:
        if graph.omega is None or graph.omega <= 0:
            continue

        path = result_path(results_dir, method, algorithm, graph.name)
        run = parse_out_file(path, graph.omega)
        if run.initial_bound is None:
            continue

        samples.append(
            RunSample(
                optimum=graph.omega,
                events=run.events,
                initial_bound=run.initial_bound,
                d_events=parse_d_events(path) if algorithm == "tc" else (),
            )
        )

    return samples


def build_curve(
    samples: list[RunSample], algorithm: str, algorithm_label: str, line_style: str
) -> PlotCurve:
    points: list[tuple[int, float]] = []
    for second in SECONDS:
        gaps = [
            percentage_gap(current_bound_at(sample, second), sample.optimum)
            for sample in samples
        ]
        points.append((second, sum(gaps) / len(gaps)))

    return PlotCurve(
        algorithm=algorithm,
        algorithm_label=algorithm_label,
        line_style=line_style,
        points=tuple(points),
        instance_count=len(samples),
    )


def build_panel(size: str, method: str, title: str, color: str) -> PlotPanel:
    tc_samples = load_samples(size, method, "tc")
    if not tc_samples:
        raise RuntimeError(f"No samples found for {size} {method} tc.")

    curves: list[PlotCurve] = []
    for algorithm, algorithm_label, line_style in ALGORITHMS:
        samples = tc_samples if algorithm == "tc" else load_samples(size, method, algorithm)
        if not samples:
            raise RuntimeError(f"No samples found for {size} {method} {algorithm}.")
        curves.append(build_curve(samples, algorithm, algorithm_label, line_style))

    d_labels: list[tuple[int, float]] = []
    for second in LABEL_SECONDS:
        d_values = [current_d_at(sample, second) for sample in tc_samples]
        d_labels.append((second, sum(d_values) / len(d_values)))

    return PlotPanel(
        size=size,
        method=method,
        title=title,
        color=color,
        curves=tuple(curves),
        d_labels=tuple(d_labels),
    )


def format_number(value: float, precision: int = 2) -> str:
    tolerance = 0.5 * (10 ** -precision)
    if abs(value - round(value)) < tolerance:
        return str(int(round(value)))
    return f"{value:.{precision}f}".rstrip("0").rstrip(".")


def coordinates(points: tuple[tuple[int, float], ...]) -> str:
    formatted_points = [
        f"({second},{format_number(value)})" for second, value in points
    ]
    return "\n".join(f"                    {point}" for point in formatted_points)


def xtick_values() -> str:
    return "{" + ",".join(str(second) for second in LABEL_SECONDS) + "}"


def xtick_labels(panel: PlotPanel) -> str:
    labels = [
        r"{\shortstack{"
        + str(second)
        + r"\\{\tiny "
        + format_number(d_value, 1)
        + r"}}}"
        for second, d_value in panel.d_labels
    ]
    return "{" + ",".join(labels) + "}"


def shared_y_axis_max(panels: list[PlotPanel]) -> int:
    highest_value = max(
        value for panel in panels for curve in panel.curves for _, value in curve.points
    )
    return int(math.ceil((highest_value * Y_MAX_HEADROOM) / Y_MAX_STEP) * Y_MAX_STEP)


def panel_commands(panel: PlotPanel) -> list[str]:
    lines: list[str] = []
    lines.append(r"            \nextgroupplot[")
    lines.append("                title={" + panel.title + "},")
    lines.append(rf"                xticklabels={xtick_labels(panel)},")
    lines.append(r"            ]")
    for curve in panel.curves:
        lines.append(
            rf"                \addplot[color={panel.color}, {curve.line_style}, mark=none, line width=0.8pt] coordinates {{"
        )
        lines.append(coordinates(curve.points))
        lines.append(r"                };")
        start_y = curve.points[0][1]
        lines.append(
            rf"                \addplot[color={panel.color}, only marks, mark=*, mark size=1.7pt, mark options={{fill={panel.color}, draw={panel.color}}}] coordinates {{"
        )
        lines.append(rf"                    (0,{format_number(start_y)})")
        lines.append(r"                };")
    return lines


def legend_sample(line_style: str) -> str:
    return (
        rf"\tikz[baseline=-0.5ex]\draw[black, {line_style}, "
        r"line width=0.8pt] (0,0) -- (0.55cm,0);"
    )


def legend_table() -> list[str]:
    lines: list[str] = []
    lines.append(r"    {\scriptsize")
    lines.append(r"        \setlength{\tabcolsep}{5pt}")
    lines.append(r"        \begin{tabular}{c c c}")
    lines.append(r"            \texttt{tc} & \texttt{rs} & \texttt{tc+rs} \\")
    lines.append(
        "            "
        + legend_sample("solid")
        + " & "
        + legend_sample("dotted")
        + " & "
        + legend_sample("dashed")
        + r" \\"
    )
    lines.append(r"        \end{tabular}")
    lines.append(r"        \par\vspace{0.4em}")
    lines.append(r"    }")
    return lines


def build_tex(panels: list[PlotPanel]) -> str:
    y_max = shared_y_axis_max(panels)
    lines: list[str] = []
    lines.append(r"% Requires in the LaTeX preamble:")
    lines.append(r"% \usepackage{pgfplots}")
    lines.append(r"% \usepgfplotslibrary{groupplots}")
    lines.append(r"\begin{figure}[!htbp]")
    lines.append(r"    \centering")
    lines.extend(legend_table())
    lines.append(r"    \begin{tikzpicture}")
    lines.append(r"        \begin{groupplot}[")
    lines.append(
        r"            group style={group size=2 by 2, horizontal sep=1.0cm, vertical sep=1.85cm},"
    )
    lines.append(r"            width=0.47\textwidth,")
    lines.append(r"            height=0.31\textwidth,")
    lines.append(r"            xmin=0, xmax=60,")
    lines.append(r"            ymin=0,")
    lines.append(rf"            ymax={y_max},")
    lines.append(rf"            xtick={xtick_values()},")
    lines.append(r"            grid=major,")
    lines.append(r"            xlabel={},")
    lines.append(r"            tick label style={font=\scriptsize},")
    lines.append(r"            xticklabel style={align=center},")
    lines.append(r"            label style={font=\small},")
    lines.append(r"            title style={font=\small},")
    lines.append(r"        ]")

    for panel in panels:
        lines.extend(panel_commands(panel))
        lines.append("")

    lines.append(r"        \end{groupplot}")
    lines.append(
        r"        \path (group c1r1.north west) -- node[pos=0.5, xshift=-1.0cm, rotate=90, anchor=center] {Average gap above optimum (\%)} (group c1r2.south west);"
    )
    lines.append(
        r"        \path (group c1r2.south west) -- node[pos=0.5, below=1.05cm, anchor=north] {Time (s); lower row: average \(d\) for \texttt{tc}} (group c2r2.south east);"
    )
    lines.append(r"    \end{tikzpicture}")
    lines.append(
        r"    \caption{Average upper-bound gap during the first minute for \texttt{trivial} and \texttt{degree+density} on small and medium instances. At each \(x\)-axis tick, the upper entry gives time in seconds and the lower entry gives the average current \(d\) for \texttt{tc}.}"
    )
    lines.append(r"    \label{plot:minute_progress}")
    lines.append(r"\end{figure}")
    lines.append("")
    return "\n".join(lines)


def main() -> None:
    args = parse_args()
    panels = [build_panel(*spec) for spec in PANEL_SPECS]

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(build_tex(panels), encoding="utf-8")
    print(f"Wrote {args.output}")


if __name__ == "__main__":
    main()
