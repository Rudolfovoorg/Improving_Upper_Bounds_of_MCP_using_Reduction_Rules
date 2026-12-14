#!/usr/bin/env python3

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path

from generate_paper_table import (
    METHODS,
    OUTPUT_DIR,
    SIZE_TO_RESULTS_DIR,
    TIME_LIMIT_SECONDS,
    best_bound_at,
    load_graphs,
    parse_bound_events,
    parse_out_file,
    result_path,
)


ALGORITHMS = (
    ("tc", "tc", "solid"),
    ("struc", "rs", "dotted"),
    ("tc_struc", "tc + rs", "dashed"),
)
RS_METHODS = ("DSatur", "Lovasz")
METHOD_COLORS = {
    "Trivial": "blue",
    "Degree": "red",
    "DSatur": "green!55!black",
    "Lovasz": "magenta!80!black",
}
METHOD_LABELS = {
    "Trivial": r"\texttt{trivial}",
    "Degree": r"\texttt{degree+density}",
    "DSatur": r"\texttt{dsatur}",
    "Lovasz": r"\texttt{sdp}",
}
SAMPLE_INTERVAL_SECONDS = 5
SAMPLE_SECONDS = tuple(
    range(0, int(TIME_LIMIT_SECONDS) + 1, SAMPLE_INTERVAL_SECONDS)
)
MINUTE_TICKS = tuple(range(0, int(TIME_LIMIT_SECONDS // 60) + 1))
DEFAULT_OUTPUT = OUTPUT_DIR / "progress_plots.tex"
SMALL_Y_MAX = 110
MEDIUM_Y_MAX = 250


@dataclass(frozen=True)
class PlotSeries:
    method: str
    algorithm: str
    algorithm_label: str
    line_style: str
    points: tuple[tuple[float, float], ...]
    instance_count: int


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Generate LaTeX pgfplots for upper-bound progress."
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=DEFAULT_OUTPUT,
        help=f"Output .tex path. Default: {DEFAULT_OUTPUT}",
    )
    return parser.parse_args()


def raw_initial_bound(path: Path) -> int | None:
    if not path.exists():
        return None
    text = path.read_text(encoding="utf-8", errors="replace")
    _, initial_bound = parse_bound_events(text)
    return initial_bound


def percentage_gap(bound: int, optimum: int) -> float:
    return max(0.0, 100.0 * (bound - optimum) / optimum)


def current_bound_at(
    events: tuple[tuple[float, int], ...], initial_bound: int, second: int
) -> int:
    if second == 0:
        return initial_bound

    bound = best_bound_at(events, float(second))
    if bound is None:
        return initial_bound
    return bound


def build_series(size: str) -> list[PlotSeries]:
    results_dir = SIZE_TO_RESULTS_DIR[size]
    graphs = load_graphs(results_dir.parent)
    series: list[PlotSeries] = []

    for method in METHODS:
        for algorithm, algorithm_label, line_style in ALGORITHMS:
            if algorithm == "struc" and method not in RS_METHODS:
                continue
            sampled_runs: list[tuple[int, tuple[tuple[float, int], ...], int]] = []

            for graph in graphs:
                if graph.omega is None or graph.omega <= 0:
                    continue

                path = result_path(results_dir, method, algorithm, graph.name)
                initial_bound = raw_initial_bound(path)
                if initial_bound is None:
                    continue

                run = parse_out_file(path, graph.omega)
                # best_bound_at keeps the last known bound after T/O. Sampling
                # through TIME_LIMIT_SECONDS extends it across the full plot.
                sampled_runs.append((graph.omega, run.events, initial_bound))

            if not sampled_runs:
                continue

            points: list[tuple[float, float]] = []
            for second in SAMPLE_SECONDS:
                gaps = [
                    percentage_gap(current_bound_at(events, initial_bound, second), optimum)
                    for optimum, events, initial_bound in sampled_runs
                ]
                points.append((second / 60.0, sum(gaps) / len(gaps)))

            series.append(
                PlotSeries(
                    method=method,
                    algorithm=algorithm,
                    algorithm_label=algorithm_label,
                    line_style=line_style,
                    points=tuple(points),
                    instance_count=len(sampled_runs),
                )
            )

    return series


def format_number(value: float) -> str:
    if abs(value - round(value)) < 0.005:
        return str(int(round(value)))
    return f"{value:.2f}".rstrip("0").rstrip(".")


def format_time_minutes(value: float) -> str:
    if abs(value - round(value)) < 0.00005:
        return str(int(round(value)))
    return f"{value:.4f}".rstrip("0").rstrip(".")


def coordinates(points: tuple[tuple[float, float], ...]) -> str:
    formatted_points = [
        f"({format_time_minutes(minute)},{format_number(value)})"
        for minute, value in points
    ]
    return "\n".join(f"                    {point}" for point in formatted_points)


def minute_ticks() -> str:
    return "{" + ",".join(str(minute) for minute in MINUTE_TICKS) + "}"


def plot_commands(series: list[PlotSeries]) -> list[str]:
    lines: list[str] = []
    for item in series:
        color = METHOD_COLORS[item.method]
        # Keep the existing omission of the large initial trivial/degree bounds.
        points = tuple(
            point for point in item.points
            if point[0] > 0 or item.method not in ("Trivial", "Degree")
        )
        lines.append(
            rf"                \addplot[color={color}, {item.line_style}, mark=none, line width=0.8pt] coordinates {{"
        )
        lines.append(coordinates(points))
        lines.append(r"                };")
        if item.method in ("Trivial", "Degree"):
            continue
        start_x, start_y = item.points[0]
        lines.append(
            rf"                \addplot[color={color}, only marks, mark=*, mark size=1.7pt, mark options={{fill={color}, draw={color}}}] coordinates {{"
        )
        lines.append(
            rf"                    ({format_time_minutes(start_x)},{format_number(start_y)})"
        )
        lines.append(r"                };")
    return lines


def legend_sample(method: str, line_style: str) -> str:
    color = METHOD_COLORS[method]
    return (
        rf"\tikz[baseline=-0.5ex]\draw[color={color}, {line_style}, "
        r"line width=0.8pt] (0,0) -- (0.55cm,0);"
    )


def legend_table() -> list[str]:
    lines: list[str] = []
    lines.append(r"    {\scriptsize")
    lines.append(r"        \setlength{\tabcolsep}{5pt}")
    lines.append(r"        \begin{tabular}{l c c c}")
    lines.append(r"            Upper-bound function & \texttt{tc} & \texttt{rs} & \texttt{tc+rs} \\")
    for method in METHODS:
        lines.append(
            "            "
            + METHOD_LABELS[method]
            + " & "
            + legend_sample(method, "solid")
            + " & "
            + (legend_sample(method, "dotted") if method in RS_METHODS else "")
            + " & "
            + legend_sample(method, "dashed")
            + r" \\"
        )
    lines.append(r"        \end{tabular}")
    lines.append(r"        \par\vspace{0.4em}")
    lines.append(r"    }")
    return lines


def build_tex(small_series: list[PlotSeries], medium_series: list[PlotSeries]) -> str:
    lines: list[str] = []
    lines.append(r"% Requires in the LaTeX preamble:")
    lines.append(r"% \usepackage{pgfplots}")
    lines.append(r"% \usepgfplotslibrary{groupplots}")
    lines.append(r"\begin{figure}[ht]")
    lines.append(r"    \centering")
    lines.extend(legend_table())
    lines.append(r"    \begin{tikzpicture}")
    lines.append(r"        \begin{groupplot}[")
    lines.append(r"            group style={group size=1 by 2, vertical sep=1.7cm},")
    lines.append(r"            width=0.82\textwidth,")
    lines.append(r"            height=0.34\textwidth,")
    lines.append(r"            xmin=0, xmax=25,")
    lines.append(r"            ymin=0,")
    lines.append(rf"            xtick={minute_ticks()},")
    lines.append(r"            grid=major,")
    lines.append(r"            xlabel={},")
    lines.append(r"            tick label style={font=\scriptsize},")
    lines.append(r"            label style={font=\small},")
    lines.append(r"            title style={font=\small},")
    lines.append(r"        ]")
    lines.append(r"            \nextgroupplot[")
    lines.append(r"                title={Small instances},")
    lines.append(rf"                ymax={SMALL_Y_MAX},")
    lines.append(r"            ]")
    lines.extend(plot_commands(small_series))
    lines.append("")
    lines.append(r"            \nextgroupplot[")
    lines.append(r"                title={Medium instances},")
    lines.append(rf"                ymax={MEDIUM_Y_MAX},")
    lines.append(r"            ]")
    lines.extend(plot_commands(medium_series))
    lines.append(r"        \end{groupplot}")
    lines.append(
        r"        \path (group c1r1.north west) -- node[pos=0.5, xshift=-1.0cm, rotate=90, anchor=center] {Average gap above optimum (\%)} (group c1r2.south west);"
    )
    lines.append(
        r"        \path (group c1r2.south west) -- node[below=0.9cm] {Time (minutes)} (group c1r2.south east);"
    )
    lines.append(r"    \end{tikzpicture}")
    lines.append(
        r"    \caption{Average upper-bound gap over time on small and medium instances.}"
    )
    lines.append(r"    \label{plot:progress}")
    lines.append(r"\end{figure}")
    lines.append("")
    return "\n".join(lines)


def main() -> None:
    args = parse_args()

    small_series = build_series("small")
    medium_series = build_series("medium")
    output_path = args.output

    if not small_series:
        raise RuntimeError("No small-instance plot series were generated.")
    if not medium_series:
        raise RuntimeError("No medium-instance plot series were generated.")

    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(build_tex(small_series, medium_series), encoding="utf-8")
    print(f"Wrote {output_path}")


if __name__ == "__main__":
    main()
