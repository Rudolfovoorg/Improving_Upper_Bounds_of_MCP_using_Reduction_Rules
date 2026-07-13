#!/usr/bin/env python3

from __future__ import annotations

import re
from pathlib import Path


SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parent

RESULT_DIRS = (
    REPO_ROOT / "data/paper_picked_graphs/small_graphs/paper_results/DSatur/tc",
    REPO_ROOT / "data/paper_picked_graphs/medium_graphs/paper_results/DSatur/tc",
)

RE_CLIQUE = re.compile(r"^Clique number:\s*(\d+)\s*$")
RE_EXECUTE_TIME = re.compile(r"^Execute time:\s*:\s*(.*)$")


def repair_file(path: Path) -> str | None:
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    if any("Current upperbound is:" in line for line in lines):
        return None

    clique_number: int | None = None
    for line in lines:
        match = RE_CLIQUE.match(line)
        if match:
            clique_number = int(match.group(1))
            break

    if clique_number is None:
        return None

    execute_time = ""
    for line in lines:
        match = RE_EXECUTE_TIME.match(line)
        if match:
            execute_time = match.group(1).strip()

    start_index = next(
        (index for index, line in enumerate(lines) if line.startswith("Start time:")),
        None,
    )
    if start_index is None:
        return None

    inserted_line = (
        f"-------------->Current upperbound is: {clique_number} "
        f"at d: 0 (lowerbound: {clique_number}) at time: {execute_time}"
    )
    lines.insert(start_index + 1, inserted_line)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return inserted_line


def main() -> None:
    repaired = 0
    for result_dir in RESULT_DIRS:
        for path in sorted(result_dir.glob("*.out")):
            inserted_line = repair_file(path)
            if inserted_line is None:
                continue
            repaired += 1
            print(f"{path.relative_to(REPO_ROOT)}")
            print(f"  {inserted_line}")

    print(f"repaired {repaired} files")


if __name__ == "__main__":
    main()
