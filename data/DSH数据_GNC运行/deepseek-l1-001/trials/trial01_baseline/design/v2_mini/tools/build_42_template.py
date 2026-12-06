#!/usr/bin/env python3
"""Build the independent 42 ADCS template."""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path
from typing import List, Sequence


class BuildError(RuntimeError):
    """Raised when the independent build cannot be prepared."""


def parse_args(argv: Sequence[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--template-root",
        default="",
        help="Template root. Defaults to this script's parent directory.",
    )
    parser.add_argument(
        "--42-root",
        dest="sim_root",
        default="",
        help="Root 42 directory. Defaults to the sibling named 42.",
    )
    parser.add_argument(
        "--corelib-root",
        default="",
        help="GNC_Corelib root. Defaults to the sibling named GNC_Corelib.",
    )
    parser.add_argument(
        "--output-root",
        default="",
        help="Build output. Defaults to <template>/build/output.",
    )
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--headless", action="store_true", help="Build without GUI.")
    parser.add_argument("--gui", action="store_true", help="Rejected; GUI is not supported.")
    parser.add_argument("--force-rebuild", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--skip-generate", action="store_true")
    parser.add_argument("--skip-materialize", action="store_true")
    parser.add_argument("--trim-algorithms", action="store_true")
    parser.add_argument(
        "--task-manifest", default="",
        help="Optional handwritten task .mk manifest, relative to template root. "
             "Defaults to build/task_sources.mk if present.",
    )
    return parser.parse_args(argv)


def default_template_root() -> Path:
    return Path(__file__).resolve().parents[1]


def require_tool(name: str) -> str:
    path = shutil.which(name)
    if path is None:
        raise BuildError(f"Required tool not found on PATH: {name}")
    return path


def validate_layout(template_root: Path, sim_root: Path) -> None:
    required = [
        template_root / "build" / "42_template.mk",
        template_root / "config" / "work_mode_table.json",
        template_root / "config" / "algorithm_call_table.json",
        template_root / "config" / "algorithm_parameters.json",
        template_root / "tools" / "generate_mode_tables.py",
        template_root / "tools" / "materialize_corelib.py",
        sim_root / "Include" / "42.h",
        sim_root / "Source" / "42main.c",
        sim_root / "Kit" / "Source" / "mathkit.c",
    ]
    missing = [str(path) for path in required if not path.is_file()]
    if missing:
        raise BuildError("Missing required paths:\n  " + "\n  ".join(missing))


def runtime_header_dependencies(template_root: Path) -> List[Path]:
    return [
        template_root / "include" / "AcFswTypes.h",
        template_root / "include" / "AcModeTables.h",
    ]


def run(command: List[str], cwd: Path, dry_run: bool) -> None:
    print(" ".join(command))
    if dry_run:
        return
    subprocess.run(
        command,
        cwd=cwd,
        check=True,
        env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1"},
    )


def build_command(
    make: str,
    makefile: Path,
    output_root: Path,
    template_root: Path,
    sim_root: Path,
    jobs: int,
    force_rebuild: bool,
    task_manifest: Path | None = None,
    corelib_root: Path | None = None,
) -> List[str]:
    command = [make, "-f", str(makefile)]
    if force_rebuild:
        command.append("-B")
    command.extend(
        [
            f"-j{jobs}",
            "ENABLE_GUI=0",
            f"PYTHON3={sys.executable}",
            f"TEMPLATE_ROOT={template_root}",
            f"SIMDIR={sim_root}/",
            f"OBJ_DIR={output_root / 'objects'}",
        ]
    )
    if task_manifest is not None:
        command.append(f"TASK_MANIFEST={task_manifest.as_posix()}")
    if corelib_root is not None:
        command.append(f"COREINC={corelib_root.as_posix()}/include/")
    return command


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv)
    template_root = (
        Path(args.template_root).resolve()
        if args.template_root
        else default_template_root()
    )
    sim_root = (
        Path(args.sim_root).resolve()
        if args.sim_root
        else template_root.parent / "42"
    )
    corelib_root = (
        Path(args.corelib_root).resolve()
        if args.corelib_root
        else template_root.parent / "GNC_Corelib"
    )
    output_root = (
        Path(args.output_root).resolve()
        if args.output_root
        else template_root / "build" / "output"
    )
    makefile = template_root / "build" / "42_template.Makefile"
    try:
        if args.gui:
            raise BuildError(
                "--gui is not supported by this independent template build; "
                "use --headless"
            )
        if args.jobs < 1:
            raise BuildError("--jobs must be at least 1")
        validate_layout(template_root, sim_root)
        if not (corelib_root / "algorithm_catalog.json").is_file():
            raise BuildError(
                f"GNC_Corelib root does not contain algorithm_catalog.json: "
                f"{corelib_root}"
            )
        task_manifest = None
        if args.task_manifest:
            task_manifest = Path(args.task_manifest)
            if not task_manifest.is_absolute():
                task_manifest = template_root / task_manifest
            task_manifest = task_manifest.resolve()
            if not task_manifest.is_file():
                raise BuildError(f"Task manifest does not exist: {task_manifest}")
        make = require_tool("make")

        if not args.skip_generate:
            run(
                [
                    sys.executable,
                    str(template_root / "tools" / "generate_mode_tables.py"),
                    "--work-mode-table",
                    str(template_root / "config" / "work_mode_table.json"),
                    "--algorithm-call-table",
                    str(template_root / "config" / "algorithm_call_table.json"),
                    "--algorithm-parameters",
                    str(template_root / "config" / "algorithm_parameters.json"),
                    "--corelib-root",
                    str(corelib_root),
                    "--out-root",
                    str(template_root),
                ],
                cwd=template_root,
                dry_run=args.dry_run,
            )

        if not args.skip_materialize:
            materialize_command = [
                sys.executable,
                str(template_root / "tools" / "materialize_corelib.py"),
                "--corelib-root",
                str(corelib_root),
                "--selection",
                str(template_root / "config" /
                    "task_algorithm_selection.generated.json"),
                "--output",
                str(template_root / "TaskAlgorithms"),
                "--prune",
            ]
            if args.trim_algorithms:
                materialize_command.append("--trim")
            run(materialize_command, cwd=template_root, dry_run=args.dry_run)

        if not args.dry_run:
            missing_headers = [
                str(path)
                for path in runtime_header_dependencies(template_root)
                if not path.is_file()
            ]
            if missing_headers:
                raise BuildError(
                    "Runtime-owned stable headers are missing. The C runtime "
                    "implementation must provide them before compilation:\n  "
                    + "\n  ".join(missing_headers)
                )
            if args.force_rebuild:
                # Dependency files contain platform-native paths and cannot be
                # reused safely after moving a workspace between operating systems.
                shutil.rmtree(output_root / "objects", ignore_errors=True)
            output_root.mkdir(parents=True, exist_ok=True)

        command = build_command(
            make,
            makefile,
            output_root,
            template_root,
            sim_root,
            args.jobs,
            args.force_rebuild,
            task_manifest,
            corelib_root,
        )
        run(command, cwd=output_root, dry_run=args.dry_run)
    except (BuildError, subprocess.CalledProcessError) as exc:
        print(f"build_42_template.py: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
