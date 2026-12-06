#!/usr/bin/env python3
"""Materialize a deterministic GNC_Corelib runtime derivative for this template.

This tool is standalone. It reads the root GNC_Corelib release, resolves the
selected algorithm closure, copies source/header/include dependencies, and
writes deterministic build metadata under TaskAlgorithms/.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path
from typing import Any, Dict, Iterable, List, Sequence, Set, Tuple


TOOL_NAME = "materialize_corelib.py"
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)


class MaterializeError(RuntimeError):
    """Raised when materialization cannot proceed safely."""


def parse_args(argv: Sequence[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--corelib-root",
        dest="corelib_root",
        required=True,
        help="Root GNC_Corelib release directory.",
    )
    parser.add_argument(
        "--selection",
        default="config/task_algorithm_selection.generated.json",
        help="Task algorithm selection JSON.",
    )
    parser.add_argument(
        "--output",
        default="TaskAlgorithms",
        help="Materialized TaskAlgorithms directory.",
    )
    parser.add_argument(
        "--trim",
        action="store_true",
        help="Drop selected non-required algorithms that are not dependencies.",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Verify that the existing derivative is current instead of writing.",
    )
    parser.add_argument(
        "--prune",
        action="store_true",
        help="Remove undeclared files below TaskAlgorithms after materialization.",
    )
    return parser.parse_args(argv)


def load_json(path: Path) -> Dict[str, Any]:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError as exc:
        raise MaterializeError(f"JSON file not found: {path}") from exc
    except json.JSONDecodeError as exc:
        raise MaterializeError(f"Invalid JSON in {path}: {exc}") from exc
    if not isinstance(value, dict):
        raise MaterializeError(f"Top-level JSON value must be an object: {path}")
    return value


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    try:
        return sha256_bytes(path.read_bytes())
    except FileNotFoundError as exc:
        raise MaterializeError(f"Required file not found: {path}") from exc


def stable_json(value: Any) -> str:
    return json.dumps(value, indent=2, sort_keys=True) + "\n"


def require_dict(value: Any, context: str) -> Dict[str, Any]:
    if not isinstance(value, dict):
        raise MaterializeError(f"{context} must be an object")
    return value


def require_list(value: Any, context: str) -> List[Any]:
    if not isinstance(value, list):
        raise MaterializeError(f"{context} must be an array")
    return value


def require_string(value: Any, context: str) -> str:
    if not isinstance(value, str) or not value:
        raise MaterializeError(f"{context} must be a non-empty string")
    return value


def catalog_index(catalog: Dict[str, Any]) -> Dict[str, Dict[str, Any]]:
    algorithms = require_list(catalog.get("algorithms"), "catalog.algorithms")
    result: Dict[str, Dict[str, Any]] = {}
    for index, item in enumerate(algorithms):
        item = require_dict(item, f"catalog.algorithms[{index}]")
        algorithm_id = require_string(item.get("id"), f"catalog.algorithms[{index}].id")
        if algorithm_id in result:
            raise MaterializeError(f"Duplicate catalog algorithm id: {algorithm_id}")
        result[algorithm_id] = item
    return result


def selection_index(selection: Dict[str, Any]) -> Dict[str, Dict[str, Any]]:
    algorithms = require_list(
        selection.get("selected_algorithms"), "selection.selected_algorithms"
    )
    result: Dict[str, Dict[str, Any]] = {}
    for index, item in enumerate(algorithms):
        item = require_dict(item, f"selection.selected_algorithms[{index}]")
        algorithm_id = require_string(
            item.get("id"), f"selection.selected_algorithms[{index}].id"
        )
        if algorithm_id in result:
            raise MaterializeError(f"Duplicate selected algorithm id: {algorithm_id}")
        if not isinstance(item.get("enabled"), bool):
            raise MaterializeError(f"{algorithm_id}.enabled must be boolean")
        if not isinstance(item.get("required"), bool):
            raise MaterializeError(f"{algorithm_id}.required must be boolean")
        require_string(item.get("stage"), f"{algorithm_id}.stage")
        require_string(item.get("source"), f"{algorithm_id}.source")
        require_string(item.get("source_sha256"), f"{algorithm_id}.source_sha256")
        require_string(item.get("header"), f"{algorithm_id}.header")
        result[algorithm_id] = item
    return result


def selection_closure(selection: Dict[str, Any]) -> Dict[str, List[str]]:
    raw = require_dict(selection.get("dependency_closure"), "selection.dependency_closure")
    result: Dict[str, List[str]] = {}
    for algorithm_id, dependencies in raw.items():
        if not isinstance(algorithm_id, str) or not algorithm_id:
            raise MaterializeError("dependency_closure keys must be non-empty strings")
        if not isinstance(dependencies, list):
            raise MaterializeError(f"dependency_closure.{algorithm_id} must be an array")
        clean: List[str] = []
        for dependency in dependencies:
            clean.append(require_string(dependency, f"dependency_closure.{algorithm_id}"))
        result[algorithm_id] = clean
    return result


def catalog_dependencies(item: Dict[str, Any], algorithm_id: str) -> List[str]:
    dependencies = item.get("dependencies", [])
    if not isinstance(dependencies, list):
        raise MaterializeError(f"catalog.{algorithm_id}.dependencies must be an array")
    return [
        require_string(dependency, f"catalog.{algorithm_id}.dependencies")
        for dependency in dependencies
    ]


def transitive_closure(
    roots: Iterable[str],
    selected: Dict[str, Dict[str, Any]],
    closure: Dict[str, List[str]],
    catalog: Dict[str, Dict[str, Any]],
) -> Set[str]:
    result: Set[str] = set()
    pending = list(roots)
    while pending:
        algorithm_id = pending.pop()
        if algorithm_id in result:
            continue
        if algorithm_id not in selected:
            raise MaterializeError(f"Closure references disabled algorithm: {algorithm_id}")
        if algorithm_id not in closure:
            raise MaterializeError(f"Closure is missing algorithm: {algorithm_id}")
        if algorithm_id not in catalog:
            raise MaterializeError(
                f"Algorithm is absent from Corelib catalog: {algorithm_id}"
            )

        declared = closure[algorithm_id]
        catalog_deps = catalog_dependencies(catalog[algorithm_id], algorithm_id)
        if set(declared) != set(catalog_deps):
            raise MaterializeError(
                f"Dependency closure mismatch for {algorithm_id}: "
                f"selection={sorted(declared)} catalog={sorted(catalog_deps)}"
            )
        result.add(algorithm_id)
        pending.extend(declared)
    return result


def select_enabled(
    selected: Dict[str, Dict[str, Any]],
    closure: Dict[str, List[str]],
    catalog: Dict[str, Dict[str, Any]],
    trim: bool,
) -> Set[str]:
    if not trim:
        roots = {algorithm_id for algorithm_id, item in selected.items() if item["enabled"]}
    else:
        roots = {
            algorithm_id
            for algorithm_id, item in selected.items()
            if item["enabled"] and item["required"]
        }
        if not roots:
            raise MaterializeError("Trim mode selected no required algorithms")

    enabled = transitive_closure(roots, selected, closure, catalog)
    for algorithm_id in sorted(enabled):
        if not selected[algorithm_id]["enabled"]:
            raise MaterializeError(
                f"Algorithm {algorithm_id} is required by closure but disabled"
            )
    return enabled


def validate_source_record(
    corelib_root: Path,
    algorithm_id: str,
    item: Dict[str, Any],
    catalog_item: Dict[str, Any],
) -> Tuple[Path, Path]:
    source = require_string(item.get("source"), f"{algorithm_id}.source")
    header = require_string(item.get("header"), f"{algorithm_id}.header")
    expected_source_hash = require_string(
        item.get("source_sha256"), f"{algorithm_id}.source_sha256"
    )
    implementations = catalog_item.get("implementations", [])
    if not isinstance(implementations, list):
        raise MaterializeError(
            f"{algorithm_id}.implementations must be an array in Corelib catalog"
        )
    allowed_sources = {
        implementation.get("source")
        for implementation in implementations
        if isinstance(implementation, dict)
    }
    allowed_headers = {
        implementation.get("header")
        for implementation in implementations
        if isinstance(implementation, dict)
    }
    allowed_sources.add(catalog_item.get("source"))
    allowed_headers.add(catalog_item.get("header"))
    if source not in allowed_sources:
        raise MaterializeError(
            f"{algorithm_id}.source disagrees with Corelib catalog"
        )
    if header not in allowed_headers:
        raise MaterializeError(
            f"{algorithm_id}.header disagrees with Corelib catalog"
        )
    source_path = corelib_root / source
    header_path = corelib_root / header
    if not source_path.is_file():
        raise MaterializeError(f"Algorithm source not found: {source_path}")
    if not header_path.is_file():
        raise MaterializeError(f"Algorithm header not found: {header_path}")
    actual_source_hash = sha256_file(source_path)
    if actual_source_hash != expected_source_hash:
        raise MaterializeError(
            f"Source hash mismatch for {algorithm_id}: "
            f"expected {expected_source_hash}, found {actual_source_hash}"
        )
    return source_path, header_path


def read_include_closure(
    corelib_root: Path,
    initial_files: Iterable[Path],
) -> Set[Path]:
    include_root = corelib_root / "include"
    copied: Set[Path] = set()
    pending = list(initial_files)
    while pending:
        path = pending.pop()
        if path in copied:
            continue
        if not path.is_file():
            raise MaterializeError(f"Include closure source is missing: {path}")
        copied.add(path)
        text = path.read_text(encoding="utf-8", errors="replace")
        for included in INCLUDE_RE.findall(text):
            candidates: List[Path] = []
            if included.startswith("gnc/"):
                candidates.append(include_root / included)
            candidates.append(path.parent / included)
            candidates.append(include_root / included)
            for candidate in candidates:
                if candidate.is_file():
                    pending.append(candidate)
                    break
    return copied


def task_manifest(
    selection: Dict[str, Any],
    selected: Dict[str, Dict[str, Any]],
    enabled: Set[str],
    corelib_root: Path,
) -> Dict[str, Any]:
    source_release = require_dict(
        selection.get("source_release"), "selection.source_release"
    )
    sources = []
    for algorithm_id in sorted(enabled):
        item = selected[algorithm_id]
        source = corelib_root / item["source"]
        sources.append(
            {
                "algorithm_id": algorithm_id,
                "path": item["source"],
                "sha256": sha256_file(source),
            }
        )
    return {
        "schema_version": "gnc_task_algorithm_build/1.0",
        "source_release": {
            "schema_version": source_release.get("schema_version"),
            "package_version": source_release.get("package_version"),
            "release_id": source_release.get("release_id"),
            "release_sha256": source_release.get("release_sha256"),
            "catalog_sha256": source_release.get("catalog_sha256"),
            "source_tree_sha256": source_release.get("source_tree_sha256"),
        },
        "algorithm_ids": sorted(enabled),
        "include_dirs": ["include"],
        "sources": sources,
        "make_fragment": {
            "path": "build/task_algorithms.mk",
            "sha256": "",
        },
    }


def make_fragment(manifest: Dict[str, Any]) -> str:
    lines = [
        "# Generated by materialize_corelib.py. Keep the source list explicit.",
        "TASKALGCFILES := \\",
    ]
    sources = manifest["sources"]
    for index, source in enumerate(sources):
        suffix = " \\" if index + 1 < len(sources) else ""
        lines.append(f"   $(TASKALGSRC){source['path'][4:]}{suffix}")
    lines.append("")
    return "\n".join(lines)


def derivation_manifest(
    selection: Dict[str, Any],
    corelib_root: Path,
    materialized_paths: Dict[Path, Path],
    enabled: Set[str],
) -> Dict[str, Any]:
    source_release = require_dict(
        selection.get("source_release"), "selection.source_release"
    )
    release_path = corelib_root / "RELEASE.json"
    source_manifest_path = corelib_root / "SOURCE_MANIFEST.json"
    release = load_json(release_path) if release_path.is_file() else {}
    entries = []
    for relative_output in sorted(materialized_paths, key=lambda item: item.as_posix()):
        source = materialized_paths[relative_output]
        data = source.read_bytes()
        entries.append(
            {
                "path": relative_output.as_posix(),
                "source_sha256": sha256_bytes(data),
                "materialized_sha256": sha256_bytes(data),
                "bytes": len(data),
            }
        )
    return {
        "schema_version": "gnc_corelib_derivation/1.0",
        "package_role": "task_algorithm_runtime_derivative",
        "root_corelib_is_only_release_authority": True,
        "executable_release_tools_copied": False,
        "runtime_source_resolution_allowed": False,
        "workspace_sources_may_be_task_modified": False,
        "source_release": {
            "schema_version": "gnc_corelib_release/1.0",
            "package_version": source_release.get("package_version"),
            "release_id": source_release.get("release_id"),
            "release_sha256": source_release.get("release_sha256"),
            "source_manifest_sha256": sha256_file(source_manifest_path)
            if source_manifest_path.is_file()
            else None,
            "contract_sha256": release.get(
                "contract_sha256", source_release.get("contract_sha256")
            ),
            "catalog_sha256": release.get(
                "catalog_sha256", source_release.get("catalog_sha256")
            ),
            "source_tree_sha256": release.get("source_tree_sha256"),
        },
        "materialized_source_files": entries,
        "task_owned_files": [],
        "allowed_files": sorted(
            [entry["path"] for entry in entries]
            + [
                "CORELIB_DERIVATION.json",
                "README.md",
                "TASK_ALGORITHM_BUILD.json",
                "build/task_algorithms.mk",
            ]
        ),
        "selected_algorithm_ids": sorted(enabled),
    }


def readme_text(enabled: Set[str]) -> str:
    return "\n".join(
        [
            "# TaskAlgorithms runtime derivative",
            "",
            "Generated by `tools/materialize_corelib.py` from the repository-root",
            "`GNC_Corelib` release. This directory is not a GNC_Corelib release.",
            "",
            f"Selected algorithms: {len(enabled)}.",
            "",
            "Do not edit copied algorithm sources or generated build metadata by hand.",
            "Change the Agent work-mode/algorithm tables, rerun generate_mode_tables.py,",
            "then rerun the materializer and review the updated derivation and build manifests.",
            "",
            "This directory contains only the canonical headers, sources, and build",
            "manifests needed by the template build.",
            "",
        ]
    )


def build_outputs(
    corelib_root: Path,
    selection_path: Path,
    trim: bool,
) -> Tuple[Dict[Path, bytes], Set[str]]:
    selection = load_json(selection_path)
    if selection.get("schema_version") != "ac_task_algorithm_selection/1.0":
        raise MaterializeError("Unsupported selection schema_version")
    catalog_path = corelib_root / "algorithm_catalog.json"
    catalog = load_json(catalog_path)
    catalog_by_id = catalog_index(catalog)
    selected = selection_index(selection)
    closure = selection_closure(selection)
    enabled = select_enabled(selected, closure, catalog_by_id, trim)

    materialized_paths: Dict[Path, Path] = {}
    initial_header_files: List[Path] = []
    for algorithm_id in sorted(enabled):
        source, header = validate_source_record(
            corelib_root, algorithm_id, selected[algorithm_id], catalog_by_id[algorithm_id]
        )
        materialized_paths[Path(selected[algorithm_id]["source"])] = source
        materialized_paths[Path(selected[algorithm_id]["header"])] = header
        initial_header_files.extend([source, header])

    for dependency_path in read_include_closure(corelib_root, initial_header_files):
        relative = dependency_path.relative_to(corelib_root)
        materialized_paths[relative] = dependency_path

    manifest = task_manifest(selection, selected, enabled, corelib_root)
    make_text = make_fragment(manifest)
    manifest["make_fragment"]["sha256"] = sha256_bytes(make_text.encode("utf-8"))
    manifest_text = stable_json(manifest)

    derivation = derivation_manifest(
        selection, corelib_root, materialized_paths, enabled
    )
    outputs: Dict[Path, bytes] = {
        relative: source.read_bytes()
        for relative, source in materialized_paths.items()
    }
    outputs[Path("TASK_ALGORITHM_BUILD.json")] = manifest_text.encode("utf-8")
    outputs[Path("build/task_algorithms.mk")] = make_text.encode("utf-8")
    outputs[Path("README.md")] = readme_text(enabled).encode("utf-8")

    derivation["task_owned_files"] = [
        {"path": "README.md", "sha256": sha256_bytes(outputs[Path("README.md")])},
        {
            "path": "TASK_ALGORITHM_BUILD.json",
            "sha256": sha256_bytes(outputs[Path("TASK_ALGORITHM_BUILD.json")]),
        },
        {
            "path": "build/task_algorithms.mk",
            "sha256": sha256_bytes(outputs[Path("build/task_algorithms.mk")]),
        },
    ]
    outputs[Path("CORELIB_DERIVATION.json")] = stable_json(derivation).encode("utf-8")
    return outputs, enabled


def ensure_safe_prune_root(output: Path, template_root: Path) -> None:
    resolved_output = output.resolve()
    resolved_template = template_root.resolve()
    if resolved_output.name != "TaskAlgorithms":
        raise MaterializeError("--prune requires the output directory to be named TaskAlgorithms")
    if resolved_template == resolved_output or resolved_template not in resolved_output.parents:
        raise MaterializeError("--prune output must be inside the template root")


def prune_output(output: Path, expected: Set[Path], template_root: Path) -> None:
    ensure_safe_prune_root(output, template_root)
    for path in sorted(output.rglob("*"), reverse=True):
        if path.is_dir():
            if path != output:
                try:
                    path.rmdir()
                except OSError:
                    pass
            continue
        relative = path.relative_to(output)
        if relative not in expected:
            path.unlink()


def write_outputs(
    output: Path,
    outputs: Dict[Path, bytes],
    check: bool,
    prune: bool,
    template_root: Path,
) -> None:
    for relative, content in sorted(outputs.items(), key=lambda item: item[0].as_posix()):
        path = output / relative
        if check:
            if not path.is_file():
                raise MaterializeError(f"Materialized file is missing: {path}")
            if path.read_bytes() != content:
                raise MaterializeError(f"Materialized file is stale: {path}")
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)
    if prune and not check:
        prune_output(output, set(outputs), template_root)


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv)
    selection_path = Path(args.selection).resolve()
    corelib_root = Path(args.corelib_root).resolve()
    output = Path(args.output).resolve()
    template_root = selection_path.parent.parent
    try:
        if not (corelib_root / "algorithm_catalog.json").is_file():
            raise MaterializeError(
                f"Corelib root does not contain algorithm_catalog.json: {corelib_root}"
            )
        if output.exists() and not output.is_dir():
            raise MaterializeError(f"Output path is not a directory: {output}")
        outputs, enabled = build_outputs(corelib_root, selection_path, args.trim)
        if not args.check:
            output.mkdir(parents=True, exist_ok=True)
        write_outputs(output, outputs, args.check, args.prune, template_root)
    except MaterializeError as exc:
        print(f"{TOOL_NAME}: {exc}", file=sys.stderr)
        return 1
    action = "Verified" if args.check else "Materialized"
    print(f"{action} {len(enabled)} algorithm(s) into {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
