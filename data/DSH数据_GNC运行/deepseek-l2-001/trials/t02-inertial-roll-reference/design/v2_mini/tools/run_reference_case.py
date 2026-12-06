#!/usr/bin/env python3
"""Run one reference 42 case for the v2_mini template."""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
from pathlib import Path

from v2_case_executor import collect_outputs, execute_case, prepare_reference_case


ROOT = Path(__file__).resolve().parents[1]


def default_executable() -> Path:
    return ROOT / "build" / "output" / "42"


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--42-root", default=str(ROOT.parent / "42"))
    parser.add_argument(
        "--executable",
        type=Path,
        default=default_executable(),
        help="42 executable. Defaults to the platform-specific template build output.",
    )
    parser.add_argument("--output", default=str(ROOT / "build/mini_runs/reference"))
    parser.add_argument("--duration", type=float, default=120.0)
    parser.add_argument("--sample-output-s", type=float, default=0.2)
    parser.add_argument("--initial-rate-deg-s", type=float, default=None)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    out = Path(args.output).resolve()
    case = out / "InOut"
    source = ROOT / "reference/InOut"
    out.mkdir(parents=True, exist_ok=True)
    prepare_reference_case(
        source,
        case,
        duration_s=args.duration,
        sample_output_s=args.sample_output_s,
        initial_rate_deg_s=args.initial_rate_deg_s,
    )

    executable = args.executable.resolve()
    if not executable.is_file():
        raise SystemExit(
            f"42 executable not found: {executable}. "
            "Run tools/build_42_template.py --headless first."
        )
    result = execute_case(
        executable,
        Path(args.__dict__["42_root"]).resolve(),
        case,
        timeout_s=300,
    )
    (out / "run.log").write_bytes(result.stdout + result.stderr)
    result.check_returncode()

    with (case / "FswModeWords.csv").open() as stream:
        mode_rows = list(csv.DictReader(stream))
    with (case / "FswSensorTelemetry.csv").open() as stream:
        sensor_rows = list(csv.DictReader(stream))
    summary = {
        "duration_s": args.duration,
        "mode_samples": len(mode_rows),
        "sensor_samples": len(sensor_rows),
        "modes": sorted({row["WorkMode"] for row in mode_rows}),
        "last_mode": mode_rows[-1]["WorkMode"],
        "faults": sorted({row["Fault"] for row in mode_rows}),
        "truth_files": sorted(path.name for path in case.glob("AcTruth*.csv")),
        "exe_sha256": hashlib.sha256(executable.read_bytes()).hexdigest(),
        "outputs": collect_outputs(case),
    }
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
