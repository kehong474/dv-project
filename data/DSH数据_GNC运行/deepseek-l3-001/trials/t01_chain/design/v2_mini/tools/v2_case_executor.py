#!/usr/bin/env python3
"""Reusable execution primitives for one prepared 42 case."""

from __future__ import annotations

import hashlib
import shutil
import subprocess
from pathlib import Path


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def prepare_reference_case(
    source_inout: Path,
    case_dir: Path,
    *,
    duration_s: float,
    sample_output_s: float,
    initial_rate_deg_s: float | None = None,
) -> Path:
    """Copy a reference InOut and apply the small v2 smoke-run overrides."""
    if case_dir.exists():
        shutil.rmtree(case_dir)
    case_dir.mkdir(parents=True)
    for path in source_inout.glob("*.txt"):
        shutil.copy2(path, case_dir / path.name)
    sim = case_dir / "Inp_Sim.txt"
    lines = sim.read_text(encoding="utf-8").splitlines()
    lines[3] = f"{duration_s:.6g} 0.01 ! Sim duration and integrator step [s]"
    lines[4] = f"{sample_output_s:.6g} ! File output interval [s]"
    sim.write_text("\n".join(lines) + "\n", encoding="utf-8")
    if initial_rate_deg_s is not None:
        sc = case_dir / "SC_CfsSat0.txt"
        lines = sc.read_text(encoding="utf-8").splitlines()
        lines[13] = (
            f"{initial_rate_deg_s:.6g} 0.0 0.0 "
            "! Initial angular velocity [deg/s]"
        )
        sc.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return case_dir


def execute_case(
    executable: Path,
    sim_root: Path,
    inout: Path,
    *,
    model_dir: Path | None = None,
    environment: dict[str, str] | None = None,
    timeout_s: int = 300,
) -> subprocess.CompletedProcess:
    command = [str(executable), str(inout)]
    if model_dir is not None:
        command.append(str(model_dir))
    return subprocess.run(
        command,
        cwd=sim_root,
        capture_output=True,
        text=False,
        env=environment,
        timeout=timeout_s,
        check=False,
    )


def collect_outputs(case_dir: Path) -> list[dict[str, object]]:
    outputs = []
    for path in sorted(case_dir.iterdir()):
        if path.is_file() and path.suffix.lower() in {".csv", ".json", ".42"}:
            outputs.append({
                "name": path.name,
                "path": str(path),
                "sha256": sha256_file(path),
                "size": path.stat().st_size,
            })
    return outputs
