"""Smoke-test related batch runs on temporary small and medium graph sets."""

import argparse
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

CODE_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(CODE_DIR / "scripts"))
from generate_paper_table import parse_out_file


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--check-regular", action="store_true",
        help="Also check regular experiment outputs; their resume skips must be disabled.",
    )
    args = parser.parse_args()
    binary = CODE_DIR / "build/bin/main"
    with TemporaryDirectory(prefix="related-algorithms-") as temporary:
        working_directory = Path(temporary)
        root = working_directory / "data/paper_picked_graphs"
        for graph_set, n in (("small", 4), ("medium", 5)):
            directory = root / f"{graph_set}_graphs"
            directory.mkdir(parents=True)
            edges = [(v + 1, (v + 1) % n + 1) for v in range(n)]
            (directory / "cycle.txt").write_text(
                f"{n} {n}\n" + "".join(f"{u} {v}\n" for u, v in edges)
            )
        command = [str(binary)]
        result = subprocess.run(command, cwd=working_directory, capture_output=True, text=True, timeout=60)
        assert result.returncode == 0, result.stdout + result.stderr
        outputs = list(root.glob("*_graphs/related_algorithms_results/*/*/*.out"))
        assert len(outputs) == 24, f"Expected 24 graph/bound/algorithm runs, got {len(outputs)}."
        assert {path.parent.parent.name for path in outputs} == {"Trivial", "Degree", "DSatur", "Lovasz"}
        for path in outputs:
            text = path.read_text()
            run = parse_out_file(path)
            assert run.final_bound is not None and run.final_bound >= 2, path
            assert not run.timed_out and run.events, path
            lower = int(re.search(r"^Final lower bound: (\d+)$", text, re.M).group(1))
            upper = int(re.search(r"^Final upper bound: (\d+)$", text, re.M).group(1))
            assert run.final_bound == upper, path
            assert ("Clique number:" in text) == (lower == upper), path
            bounds = [int(value) for value in re.findall(r"lb: \d+ ub: (\d+)", text)]
            assert bounds and bounds[-1] == upper, path
            assert all(b < a for a, b in zip(bounds, bounds[1:])), path
        if args.check_regular:
            regular_outputs = list(root.glob("*_graphs/results/Lovasz/*/*.out"))
            assert len(regular_outputs) == 6, f"Expected six regular experiment runs, got {len(regular_outputs)}."
            assert {path.parents[3].name for path in regular_outputs} == {"small_graphs", "medium_graphs"}
            for path in regular_outputs:
                assert "Clique number: 2" in path.read_text(), path
        for graph_set in ("small", "medium"):
            assert not (root / f"{graph_set}_graphs/paper_results").exists()
            assert not (root / f"{graph_set}_graphs/related_algorithms_results/Annihilation").exists()

        # The runner must count and report child errors, independently of how
        # main() uses its return value before running other experiments.
        (root / "small_graphs/lower_bounds.lbs").write_text("cycle.txt 99\n")
        result = subprocess.run(
            command, cwd=working_directory, capture_output=True, text=True, timeout=60,
        )
        assert "Related algorithm runs: 24, failed or timed out: 12" in result.stdout, result.stdout
        path = root / "small_graphs/related_algorithms_results/Trivial/sea/cycle.out"
        assert "[error]" not in path.read_text(), "Child errors should stay out of result files."
        assert "Error processing graph" in result.stderr, "Child error was not reported on stderr."

    print("Batch runner passed both graph sets, 24 related combinations, output parsing, and child-error checks.")


if __name__ == "__main__":
    main()
