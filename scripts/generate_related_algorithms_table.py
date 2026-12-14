#!/usr/bin/env python3
"""Generate the paper's related-method comparison table from saved experiment logs."""

from __future__ import annotations

import argparse
import re
from collections import Counter
from dataclasses import dataclass
from itertools import product
from pathlib import Path

from generate_paper_table import (
    METHODS,
    METHOD_TABLE_LABELS,
    RE_CLIQUE,
    RE_CURRENT_UB,
    RE_DURATION_TOKEN,
    RE_EXEC,
    RE_FINAL_UB,
    RE_TC_STRUC_UB,
    RE_TIMEOUT,
    natural_name_key,
)


CODE_DIR = Path(__file__).resolve().parents[1]
DATA_DIR = CODE_DIR / "data/paper_picked_graphs"
PAPER_DIR = CODE_DIR.parent / "latex/paper_v2"
DEFAULT_OUTPUT = PAPER_DIR / "related_algorithms_comparison.tex"
OWN = ("tc", "struc", "tc_struc")
RELATED = ("sea", "rsea", "discarding")
LIMIT_MS = 1_500_000
UNIT_MS = {"ms": 1, "s": 1000, "m": 60_000, "h": 3_600_000, "d": 86_400_000}
OWN_LABELS = {"tc": r"\texttt{tc}", "struc": r"\texttt{rs}", "tc_struc": r"\texttt{tc+rs}"}
RELATED_LABELS = {"sea": "SEA", "rsea": "R-SEA", "discarding": "DISC"}
SPEED_PANEL_TITLE = "(b) Time to a shared upper bound"


@dataclass(frozen=True)
class Run:
    events: tuple[tuple[int, int], ...]
    stop_ms: int | None
    status: str


def duration_ms(text: str) -> int:
    # Legacy logs write an empty duration for zero milliseconds.
    return sum(int(value) * UNIT_MS[unit] for value, unit in RE_DURATION_TOKEN.findall(text))


def load_run(path: Path) -> Run:
    if not path.exists():
        return Run((), None, "missing")
    text = path.read_text(encoding="utf-8")
    events = []
    for line in text.splitlines():
        match = RE_CURRENT_UB.search(line) or RE_TC_STRUC_UB.search(line)
        if match:
            events.append((duration_ms(match.group(2)), int(match.group(1))))
    if "[error]" in text:
        return Run(tuple(sorted(events)), None, "error")

    summaries = list(RE_FINAL_UB.finditer(text)) or list(RE_CLIQUE.finditer(text))
    if summaries:
        summary = summaries[-1]
        runtimes = RE_EXEC.findall(text, summary.end())
        if runtimes:
            stop = max(duration_ms(runtimes[-1]), max((time for time, _ in events), default=0))
            # Some original algorithms report their last improvement only in the
            # final summary. Its recorded achievement time is the final runtime.
            events.append((stop, int(summary.group(1))))
            return Run(tuple(sorted(events)), stop, "completed")
    timeout = RE_TIMEOUT.search(text)
    if timeout:
        return Run(tuple(sorted(events)), int(round(float(timeout.group(1)) * 1000)), "timeout")
    return Run(tuple(sorted(events)), None, "interrupted")


def bound_at(run: Run, time_ms: int, n: int) -> tuple[int, int]:
    # The same universally valid starting certificate is available to both
    # algorithms, including while their selected upper bound is being computed.
    bound, reached = n, 0
    for timestamp, value in run.events:
        if timestamp <= time_ms and value < bound:
            bound, reached = value, timestamp
    return bound, reached


def first_time_to_bound(run: Run, target: int, n: int) -> int:
    if n <= target:
        return 0
    for timestamp, bound in run.events:
        if timestamp <= LIMIT_MS and bound <= target:
            return timestamp
    raise ValueError("The run did not reach the shared target within 25 minutes.")


def winner(left: int, right: int) -> str:
    return "ours" if left < right else "related" if right < left else "tie"


def compare(own: Run, related: Run, n: int) -> dict:
    invalid = {"missing", "interrupted", "error"}
    reasons = [f"{side}: {run.status}" for side, run in (("ours", own), ("related", related)) if run.status in invalid]
    if reasons:
        return {"excluded_reason": "; ".join(reasons)}
    own_runtime = min(LIMIT_MS, own.stop_ms)
    related_runtime = min(LIMIT_MS, related.stop_ms)
    own_25, _ = bound_at(own, LIMIT_MS, n)
    related_25, _ = bound_at(related, LIMIT_MS, n)
    own_final, own_finish = bound_at(own, own_runtime, n)
    related_final, related_finish = bound_at(related, related_runtime, n)
    common = min(own_finish, related_finish)
    own_bound, own_time = bound_at(own, common, n)
    related_bound, related_time = bound_at(related, common, n)
    # A method that finishes earlier with a tighter bound also reaches the
    # larger of the final bounds first.
    target_bound = max(own_final, related_final)
    own_target_time = first_time_to_bound(own, target_bound, n)
    related_target_time = first_time_to_bound(related, target_bound, n)
    return {
        "excluded_reason": "",
        "our_bound_25min": own_25,
        "related_bound_25min": related_25,
        "bound_winner": winner(own_25, related_25),
        "comparison_time_ms": common,
        "our_bound_at_comparison": own_bound,
        "related_bound_at_comparison": related_bound,
        "our_first_reached_ms": own_time,
        "related_first_reached_ms": related_time,
        "speed_target_bound": target_bound,
        "our_target_reached_ms": own_target_time,
        "related_target_reached_ms": related_target_time,
        "speed_winner": winner(own_target_time, related_target_time),
    }


def collect_comparisons(data_dir: Path = DATA_DIR) -> tuple[list[dict], list[dict]]:
    """Read the output logs and return per-graph and aggregate comparisons."""
    details = []
    summaries = []
    fields = (
        "total_graphs", "compared", "excluded", "bound_ours", "bound_related", "bound_tie",
        "bound_ours_total_gap", "bound_related_total_gap",
        "speed_ours", "speed_related", "speed_tie", "speed_ours_total_lead_ms", "speed_related_total_lead_ms",
    )
    for size in ("small", "medium"):
        root = data_dir / f"{size}_graphs"
        if not root.is_dir():
            raise FileNotFoundError(f"Graph directory not found: {root}")
        graphs = sorted(root.glob("*.txt"), key=lambda path: natural_name_key(path.stem))
        if not graphs:
            raise ValueError(f"No graph files found in {root}")
        runs = {}
        for graph in graphs:
            for method, algorithm in product(METHODS, OWN + RELATED):
                folder = "paper_results" if algorithm in OWN else "related_algorithms_results"
                runs[method, algorithm, graph.stem] = load_run(root / folder / method / algorithm / (graph.stem + ".out"))
        for method, our_algorithm, related_algorithm in product(METHODS, OWN, RELATED):
            counts = Counter()
            for graph in graphs:
                with graph.open() as handle:
                    n = int(handle.readline().split()[0])
                own = runs[method, our_algorithm, graph.stem]
                related = runs[method, related_algorithm, graph.stem]
                result = compare(own, related, n)
                details.append({
                    "graph_set": size, "upper_bound": method, "our_algorithm": our_algorithm,
                    "related_algorithm": related_algorithm, "graph": graph.stem, "vertices": n,
                    "our_status": own.status, "related_status": related.status,
                    "our_stop_ms": own.stop_ms, "related_stop_ms": related.stop_ms, **result,
                })
                counts["total_graphs"] += 1
                if result["excluded_reason"]:
                    counts["excluded"] += 1
                else:
                    counts["compared"] += 1
                    bound_winner = result["bound_winner"]
                    counts[f"bound_{bound_winner}"] += 1
                    if bound_winner != "tie":
                        gap = abs(result["our_bound_25min"] - result["related_bound_25min"])
                        counts[f"bound_{bound_winner}_total_gap"] += gap
                    speed_winner = result["speed_winner"]
                    counts[f"speed_{speed_winner}"] += 1
                    if speed_winner != "tie":
                        lead = result["related_target_reached_ms"] - result["our_target_reached_ms"]
                        counts[f"speed_{speed_winner}_total_lead_ms"] += lead if speed_winner == "ours" else -lead
            summaries.append({
                "graph_set": size, "upper_bound": method, "our_algorithm": our_algorithm,
                "related_algorithm": related_algorithm, **{field: counts[field] for field in fields},
            })

    for method, our_algorithm, related_algorithm in product(METHODS, OWN, RELATED):
        selected = [row for row in summaries if row["upper_bound"] == method and row["our_algorithm"] == our_algorithm and row["related_algorithm"] == related_algorithm]
        summaries.append({
            "graph_set": "combined", "upper_bound": method, "our_algorithm": our_algorithm,
            "related_algorithm": related_algorithm,
            **{field: sum(row[field] for row in selected) for field in fields},
        })
    return details, summaries


def score_cells(row: dict, metric: str) -> list[str]:
    wins, losses, ties = (row[f"{metric}_{label}"] for label in ("ours", "related", "tie"))
    if wins + losses + ties != row["compared"]:
        raise ValueError("The score counts do not match the eligible sample size.")
    left = rf"\mathbf{{{wins}}}" if wins > losses else str(wins)
    right = rf"\mathbf{{{losses}}}" if losses > wins else str(losses)
    scores = [left, right, str(ties)]
    if metric == "bound":
        field, unit_scale, decimal_places = "total_gap", 1, 1
    else:
        field, unit_scale, decimal_places = "total_lead_ms", 1000, 3
    for index, (side, count) in enumerate((("ours", wins), ("related", losses))):
        if count:
            mean = row[f"{metric}_{side}_{field}"] / count / unit_scale
            scores[index] = rf"\underset{{\text{{\scriptsize {mean:.{decimal_places}f}}}}}{{{scores[index]}}}"
    return ["$" + score + "$" for score in scores]


def render_rows(lookup: dict[tuple[str, str, str], dict], metric: str) -> list[str]:
    lines = []
    for our_algorithm in OWN:
        for related_algorithm in RELATED:
            cells = [OWN_LABELS[our_algorithm], RELATED_LABELS[related_algorithm]]
            for method in METHODS:
                cells.extend(score_cells(lookup[method, our_algorithm, related_algorithm], metric))
            lines.append(" & ".join(cells) + r" \\")
        if our_algorithm != OWN[-1]:
            lines[-1] += "[3pt]"
    return lines


def render_latex(summaries: list[dict]) -> str:
    combined = [row for row in summaries if row["graph_set"] == "combined"]
    lookup = {(row["upper_bound"], row["our_algorithm"], row["related_algorithm"]): row for row in combined}
    if len(lookup) != len(METHODS) * len(OWN) * len(RELATED):
        raise ValueError("Expected all 36 algorithm-pair/upper-bound comparisons.")

    method_labels = [METHOD_TABLE_LABELS[method] for method in METHODS]
    grouped_labels = [
        rf"\multicolumn{{3}}{{{alignment}}}{{{label}}}"
        for label, alignment in zip(method_labels, ["c:"] * (len(method_labels) - 1) + ["c"])
    ]
    header = " & ".join(["Proposed", "Related", *grouped_labels]) + r" \\"
    score_group = r"c@{\(\:/\:\)}c@{\(\:/\:\)}c"
    columns = "ll|" + ":".join([score_group] * len(method_labels))
    column_count = 2 + 3 * len(method_labels)
    lines = [
        "% Generated directly from paper_results and related_algorithms_results.",
        "% Regenerate: python3 code/scripts/generate_related_algorithms_table.py",
        r"\begin{table}[H]",
        r"\centering",
        r"\small",
        r"\setlength{\tabcolsep}{6pt}",
        r"\setlength{\dashlinedash}{0.6pt}",
        r"\setlength{\dashlinegap}{1.5pt}",
        r"\setlength{\doublerulesep}{5pt}",
        r"\begin{adjustbox}{max width=\textwidth}",
        r"\begin{tabular}{" + columns + "}",
        r"\toprule",
        rf"\multicolumn{{{column_count}}}{{l}}{{\textbf{{(a) Upper-bound values after 25 minutes}}}} \\",
        header,
        # arydshln tracks \hline and row breaks with spacing for its vertical rules.
        r"\hline",
        *render_rows(lookup, "bound"),
        r"\hline\hline",
        rf"\multicolumn{{{column_count}}}{{l}}{{\textbf{{{SPEED_PANEL_TITLE}}}}} \\",
        header,
        r"\hline",
        *render_rows(lookup, "speed"),
        r"\specialrule{\heavyrulewidth}{0pt}{0pt}",
        r"\end{tabular}",
        r"\end{adjustbox}",
        r"\caption{Pairwise comparison on the combined small and medium graph sets. "
        r"Each entry gives wins, losses, and ties (\(W/L/T\)) for the proposed method, with the larger of \(W\) and \(L\) in bold. "
        r"DISC denotes DISCARDING. Panel (a) compares solution quality after \(25\) minutes, while panel (b) compares how fast the algorithms are. "
        r"Below each nonzero win or loss count, panel (a) gives the mean upper-bound difference in vertices, and panel (b) gives the mean time lead in seconds. "
        r"Each mean is calculated over the instances won by the corresponding method. The number of eligible graphs is \(N=W+L+T\).}",
        r"\label{tab:related_algorithms_comparison}",
        r"\end{table}",
        "",
    ]

    return "\n".join(lines)


def highlight_changes(document: str, previous: str) -> str:
    """Mark changed score cells in blue."""
    panel_start = re.compile(r"\\multicolumn\{\d+\}\{l\}\{\\textbf\{(\([ab]\)) ")
    count = r"(\\mathbf\{\d+\}|\d+)"
    triplet = re.compile(r"\\comparisontriplet" + (r"\{" + count + r"\}") * 3)
    blue = r"\textcolor{blue}{"

    def rows(lines: list[str]):
        panel = ""
        for index, line in enumerate(lines):
            heading = panel_start.match(line)
            if heading:
                panel = heading[1]
            elif line.startswith(r"\texttt{"):
                values, separator, spacing = line.rpartition(r" \\")
                if separator:
                    proposed, related, *cells = values.split(" & ")
                    yield index, (panel, proposed, "DISC" if related == "DISCARDING" else related), cells, separator + spacing

    def previous_cells(cells: list[str]) -> list[str]:
        if len(cells) != len(METHODS):
            return cells
        # Older tables put the three counts in one math cell.
        reformatted = []
        for cell in cells:
            marked = cell.startswith(blue)
            value = cell[len(blue):-1] if marked else cell
            match = triplet.fullmatch(value)
            if match:
                scores = match.groups()
            elif value.startswith("$"):
                scores = value[1:-1].split("/")
            else:
                reformatted.append(cell)
                continue
            entries = ["$" + part + "$" for part in scores]
            reformatted.extend(blue + entry + "}" if marked else entry for entry in entries)
        return reformatted

    old_rows = {key: previous_cells(cells) for _, key, cells, _ in rows(previous.splitlines())}
    lines = document.splitlines()
    for line_index, key, cells, line_end in rows(lines):
        old = old_rows.get(key, [])
        for index, cell in enumerate(cells):
            if index >= len(old) or old[index] != cell:
                cells[index] = blue + cell + "}"
        lines[line_index] = " & ".join([*key[1:], *cells]) + line_end
    return "\n".join(lines) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data-dir", type=Path, default=DATA_DIR, help="Root containing small_graphs and medium_graphs.")
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT, help="Generated LaTeX table.")
    parser.add_argument("--highlight-changes-from", type=Path, help="Previous LaTeX table used to mark changed scores in blue.")
    args = parser.parse_args()
    details, summaries = collect_comparisons(args.data_dir)
    document = render_latex(summaries)
    if args.highlight_changes_from:
        document = highlight_changes(document, args.highlight_changes_from.read_text(encoding="utf-8"))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(document, encoding="utf-8")
    print(f"Wrote {args.output}")
    print(f"Read {len(details)} graph-pair comparisons directly from the output logs.")


if __name__ == "__main__":
    main()
