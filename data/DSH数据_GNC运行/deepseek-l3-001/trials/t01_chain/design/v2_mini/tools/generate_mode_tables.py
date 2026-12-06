#!/usr/bin/env python3
"""Generate the declarative 42 ADCS mode tables and algorithm bindings.

The generated files target the types declared by the runtime-owned
AcFswTypes.h and AcModeTables.h headers.  Runtime-owned headers are never
created or overwritten by this tool. Mode-aware parameter instances are
expanded into separate per-work-mode profile definitions.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import sys
import tempfile
from pathlib import Path
from typing import Any, Dict, Iterable, List, Sequence, Tuple


TOOL_NAME = "generate_mode_tables.py"
MAX_WORK_MODE_TRANSITIONS = 64
PARAMETER_VALUE_TYPES = {
    "double",
    "int",
    "uint32",
    "bool",
    "vector3",
    "quaternion",
    "matrix3",
    "enum_token",
}

CAUSE_ENUMS = {
    "normal_complete": "GNC_POSE_WORK_MODE_CAUSE_NORMAL_COMPLETE",
    "timeout": "GNC_POSE_WORK_MODE_CAUSE_TIMEOUT",
    "health": "GNC_POSE_WORK_MODE_CAUSE_HEALTH",
    "command": "GNC_POSE_WORK_MODE_CAUSE_COMMAND",
    "fault": "GNC_POSE_WORK_MODE_CAUSE_FAULT",
}

# Declarative transition-action catalogue. A transition rule may declare side
# effects next to its predicate; the runtime dispatches them through the
# generated table so no hand-written C knows which rule latches which
# destination. The names are the runtime encoding of the contract owned by
# gnc_skills/skills/common/scripts/transition_actions.py; a consistency test
# compares both sides (and the C enum in AcModeTables.h).
TRANSITION_ACTION_ENUMS = {
    "latch_slew_destination": "AC_WORK_MODE_ACTION_LATCH_SLEW_DESTINATION",
}

# Declarative transition-gate catalogue. These names and their order are the
# runtime encoding of the contract owned by
# gnc_skills/skills/common/scripts/transition_gates.py; a consistency test
# compares both sides (and the C enumerations in AcConditionGates.h).
GATE_PROGRAM_SCHEMA = "gnc_transition_gates/1.0"
GATE_PRIMITIVES = (
    "threshold",
    "timeout",
    "command",
    "flag",
    "recovery",
    "extension",
)
GATE_COMPARATORS = ("lt", "le", "gt", "ge", "eq", "ne")
# Builtin validity tokens: token ``t`` means the mission publishes a boolean
# signal ``t_valid``. The list is the documented well-known set; a mission may
# publish any other ``<name>_valid`` signal and use ``<name>`` as a token,
# because the runtime reads the token from the signal array.
GATE_VALIDITY_TOKENS = (
    "attitude",
    "rate",
    "gps",
    "sun_vector",
    "magnetic_field",
    "wheel_feedback",
)
GATE_FLAGS = ("maneuver_reference_complete", "momentum_unload_requested")
GATE_FAULT_ENUMS = {
    "sensor": "AC_MISSION_FAULT_SENSOR_LOSS",
    "actuator": "AC_MISSION_FAULT_ACTUATOR_LOSS",
    "configuration": "AC_MISSION_FAULT_CONFIGURATION",
    "execution": "AC_MISSION_FAULT_EXECUTION",
}
FIRST_TASK_CONDITION_BIT = 10
LAST_CONDITION_BIT = 31

DETERMINATION_CLASS_ENUMS = {
    "orbit_entry": "AC_DETERMINATION_ORBIT_ENTRY",
    "normal": "AC_DETERMINATION_NORMAL",
    "observation": "AC_DETERMINATION_OBSERVATION",
}

GUIDANCE_PROVIDER_ENUMS = {
    "none": "GNC_POSE_GUIDANCE_NONE",
    "hold": "GNC_POSE_GUIDANCE_HOLD",
    "vector_frame": "GNC_POSE_GUIDANCE_VECTOR_FRAME",
    "attitude_maneuver": "GNC_POSE_GUIDANCE_ATTITUDE_MANEUVER",
    "direct": "GNC_POSE_GUIDANCE_DIRECT",
    "target_track": "GNC_POSE_GUIDANCE_TARGET_TRACK",
    "task_template": "GNC_POSE_GUIDANCE_DIRECT",
}


class GenerationError(RuntimeError):
    """Raised when the declarative configuration is invalid."""


def parse_args(argv: Sequence[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--work-mode-table",
        default="config/work_mode_table.json",
        help="Agent-owned work-mode table JSON.",
    )
    parser.add_argument(
        "--algorithm-call-table",
        default="config/algorithm_call_table.json",
        help="Agent-owned algorithm call table JSON.",
    )
    parser.add_argument(
        "--algorithm-parameters",
        default="config/algorithm_parameters.json",
        help="Mode-aware algorithm parameter instances JSON.",
    )
    parser.add_argument(
        "--out-root",
        default=".",
        help="Template root receiving include/ and src/ generated files.",
    )
    parser.add_argument(
        "--corelib-root",
        dest="corelib_root",
        default="../GNC_Corelib",
        help="GNC_Corelib root used to derive the materialization closure.",
    )
    parser.add_argument(
        "--catalog",
        default="",
        help="Corelib algorithm catalog. Defaults to <corelib-root>/algorithm_catalog.json.",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Verify that generated files are current instead of writing them.",
    )
    return parser.parse_args(argv)


def load_json(path: Path) -> Dict[str, Any]:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError as exc:
        raise GenerationError(f"JSON file not found: {path}") from exc
    except json.JSONDecodeError as exc:
        raise GenerationError(f"Invalid JSON in {path}: {exc}") from exc
    if not isinstance(value, dict):
        raise GenerationError(f"Top-level JSON value must be an object: {path}")
    return value


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    try:
        return hashlib.sha256(path.read_bytes()).hexdigest()
    except FileNotFoundError as exc:
        raise GenerationError(f"Input file not found: {path}") from exc


def json_text(value: Any) -> str:
    return json.dumps(value, ensure_ascii=False, indent=2, sort_keys=True) + "\n"


def derive_algorithm_stage(domain: str) -> str:
    if domain == "sensing_and_estimation":
        return "determination"
    if domain == "guidance":
        return "guidance"
    if domain == "control":
        return "control"
    if domain == "actuator":
        return "allocation"
    if domain == "math":
        return "math"
    return domain


def select_catalog_implementation(
    entry: Dict[str, Any],
    algorithm_id: str,
) -> Dict[str, Any]:
    """Return the single canonical Corelib implementation for an algorithm."""
    implementations = entry.get("implementations", [])
    if implementations is None:
        implementations = []
    if not isinstance(implementations, list):
        raise GenerationError(f"{algorithm_id}.implementations must be an array")
    if len(implementations) != 1:
        raise GenerationError(
            f"{algorithm_id} must expose exactly one canonical implementation"
        )
    implementation = implementations[0]
    if not isinstance(implementation, dict):
        raise GenerationError(
            f"{algorithm_id}.implementations[0] must be an object"
        )
    return implementation


def build_algorithm_selection(
    call_table: Dict[str, Any],
    catalog_document: Dict[str, Any],
    corelib_root: Path,
    catalog_path: Path,
) -> Dict[str, Any]:
    catalog_entries: Dict[str, Dict[str, Any]] = {}
    for index, item in enumerate(require_list(catalog_document, "algorithms")):
        algorithm_id = require_string(item, "id", f"algorithms[{index}]")
        if algorithm_id in catalog_entries:
            raise GenerationError(f"Duplicate catalog algorithm id: {algorithm_id}")
        catalog_entries[algorithm_id] = item

    referenced: List[str] = []

    def reference(algorithm_id: str) -> None:
        if algorithm_id == "AcMomentumUnloadManager":
            return
        if algorithm_id not in catalog_entries:
            raise GenerationError(
                f"Algorithm call table references unknown Corelib algorithm {algorithm_id!r}"
            )
        if algorithm_id not in referenced:
            referenced.append(algorithm_id)

    for algorithm_id in call_table.get("runtime_algorithm_ids", []):
        if not isinstance(algorithm_id, str) or not algorithm_id:
            raise GenerationError("runtime_algorithm_ids must contain non-empty strings")
        reference(algorithm_id)
    for key in ("determination_modes", "guidance_modes", "control_plans"):
        for index, item in enumerate(require_list(call_table, key)):
            algorithms = item.get("algorithm_ids", [])
            if not isinstance(algorithms, list):
                raise GenerationError(f"{key}[{index}].algorithm_ids must be an array")
            for algorithm_id in algorithms:
                reference(algorithm_id)
            for overlay in item.get("overlays", []):
                reference(overlay)

    closure_ids: List[str] = []

    def add_with_dependencies(algorithm_id: str) -> None:
        if algorithm_id in closure_ids:
            return
        entry = catalog_entries[algorithm_id]
        dependencies = entry.get("dependencies", [])
        if dependencies is None:
            dependencies = []
        if not isinstance(dependencies, list):
            raise GenerationError(f"{algorithm_id}.dependencies must be an array")
        for dependency in dependencies:
            if not isinstance(dependency, str) or dependency not in catalog_entries:
                raise GenerationError(
                    f"{algorithm_id} has unknown dependency {dependency!r}"
                )
            add_with_dependencies(dependency)
        closure_ids.append(algorithm_id)

    for algorithm_id in referenced:
        add_with_dependencies(algorithm_id)

    selected: List[Dict[str, Any]] = []
    dependency_closure: Dict[str, List[str]] = {}
    stage_groups: Dict[str, List[str]] = {}
    for algorithm_id in sorted(closure_ids):
        entry = catalog_entries[algorithm_id]
        implementation = select_catalog_implementation(entry, algorithm_id)
        source = require_string(implementation, "source", algorithm_id)
        header = require_string(implementation, "header", algorithm_id)
        source_path = corelib_root / source
        header_path = corelib_root / header
        if not source_path.is_file():
            raise GenerationError(f"Algorithm source not found: {source_path}")
        if not header_path.is_file():
            raise GenerationError(f"Algorithm header not found: {header_path}")
        stage = derive_algorithm_stage(require_string(entry, "domain", algorithm_id))
        selected.append(
            {
                "id": algorithm_id,
                "stage": stage,
                "enabled": True,
                "required": True,
                "source": source,
                "source_sha256": sha256_file(source_path),
                "header": header,
                "init_symbol": implementation.get(
                    "init_symbol", entry.get("init_symbol")
                ),
                "step_symbol": implementation.get(
                    "step_symbol", entry.get("step_symbol")
                ),
                "inputs": [],
                "outputs": [],
            }
        )
        dependency_closure[algorithm_id] = list(entry.get("dependencies", []) or [])
        stage_groups.setdefault(stage, []).append(algorithm_id)

    release_path = corelib_root / "RELEASE.json"
    release_document = load_json(release_path) if release_path.is_file() else {}
    return {
        "schema_version": "ac_task_algorithm_selection/1.0",
        "task_id": str(call_table.get("mission_id", "42-adcs-template")),
        "baseline_profile": "canonical_corelib",
        # This is provenance metadata, not a lookup path. Keep it independent
        # of the machine and workspace where generation happens.
        "corelib_root_hint": corelib_root.name,
        "source_release": {
            "schema_version": release_document.get("schema_version"),
            "release_id": release_document.get(
                "release_id", catalog_document.get("release_id")
            ),
            "package_version": release_document.get(
                "package_version", catalog_document.get("package_version")
            ),
            "release_sha256": sha256_file(release_path)
            if release_path.is_file()
            else "",
            "catalog_sha256": sha256_file(catalog_path),
            "source_tree_sha256": release_document.get("source_tree_sha256"),
        },
        "selected_algorithms": selected,
        "dependency_closure": dependency_closure,
        "stage_ownership": [
            {"stage": stage, "algorithms": sorted(ids)}
            for stage, ids in sorted(stage_groups.items())
        ],
        "build": {
            "include_dirs": ["include"],
            "task_algorithm_directory": "TaskAlgorithms",
            "manifest": "TaskAlgorithms/TASK_ALGORITHM_BUILD.json",
            "make_fragment": "TaskAlgorithms/build/task_algorithms.mk",
            "derivation_manifest": "TaskAlgorithms/CORELIB_DERIVATION.json",
        },
    }


def require_list(document: Dict[str, Any], key: str) -> List[Dict[str, Any]]:
    value = document.get(key)
    if not isinstance(value, list):
        raise GenerationError(f"{key} must be an array")
    result: List[Dict[str, Any]] = []
    for index, item in enumerate(value):
        if not isinstance(item, dict):
            raise GenerationError(f"{key}[{index}] must be an object")
        result.append(item)
    return result


def require_int(item: Dict[str, Any], key: str, context: str) -> int:
    value = item.get(key)
    if not isinstance(value, int) or isinstance(value, bool):
        raise GenerationError(f"{context}.{key} must be an integer")
    return value


def require_string(item: Dict[str, Any], key: str, context: str) -> str:
    value = item.get(key)
    if not isinstance(value, str) or not value:
        raise GenerationError(f"{context}.{key} must be a non-empty string")
    return value


def unique_ids(items: Iterable[Dict[str, Any]], key: str, context: str) -> Dict[int, Dict[str, Any]]:
    result: Dict[int, Dict[str, Any]] = {}
    for item in items:
        item_id = require_int(item, key, context)
        if item_id in result:
            raise GenerationError(f"Duplicate {context}.{key}: {item_id}")
        result[item_id] = item
    return result


def validate_config(
    mode_config: Dict[str, Any],
    mode_config_path: Path,
    algorithm_selection: Dict[str, Any],
    selection_path: Path,
    algorithm_parameters: Dict[str, Any],
    parameter_path: Path,
) -> Dict[str, Any]:
    if mode_config.get("schema_version") != "ac_mode_architecture/1.0":
        raise GenerationError("Unsupported mode schema_version")
    if algorithm_selection.get("schema_version") != "ac_task_algorithm_selection/1.0":
        raise GenerationError("Unsupported algorithm selection schema_version")
    if algorithm_parameters.get("schema_version") != "ac_algorithm_parameters/1.1":
        raise GenerationError("Unsupported algorithm parameters schema_version")

    work_modes = require_list(mode_config, "work_modes")
    determination_modes = require_list(mode_config, "determination_modes")
    guidance_modes = require_list(mode_config, "guidance_modes")
    control_plans = require_list(mode_config, "control_plans")
    transitions = require_list(mode_config, "transitions")
    signals = require_list(mode_config, "signals")
    parameters = require_list(mode_config, "parameters")
    selected_algorithms = require_list(algorithm_selection, "selected_algorithms")
    parameter_instances = require_list(
        algorithm_parameters, "parameter_instances"
    )

    work_by_id = unique_ids(work_modes, "id", "work_modes")
    determination_by_id = unique_ids(determination_modes, "id", "determination_modes")
    guidance_by_id = unique_ids(guidance_modes, "id", "guidance_modes")
    control_by_id = unique_ids(control_plans, "id", "control_plans")
    signal_by_id = unique_ids(signals, "id", "signals")
    parameter_by_id: Dict[str, Dict[str, Any]] = {}
    for index, item in enumerate(parameters):
        parameter_id = require_string(item, "id", f"parameters[{index}]")
        if parameter_id in parameter_by_id:
            raise GenerationError(f"Duplicate parameter id: {parameter_id}")
        parameter_by_id[parameter_id] = item

    action_bits = mode_config.get("action_bits")
    condition_bits = mode_config.get("condition_bits")
    if not isinstance(action_bits, dict) or not action_bits:
        raise GenerationError("action_bits must be a non-empty object")
    if not isinstance(condition_bits, dict) or not condition_bits:
        raise GenerationError("condition_bits must be a non-empty object")
    for name, bit in action_bits.items():
        if not isinstance(name, str) or not isinstance(bit, int) or bit < 0 or bit > 0xffffffff or (bit and bit & (bit - 1)):
            raise GenerationError(f"Invalid action bit for {name!r}")
    for name, bit in condition_bits.items():
        if not isinstance(name, str) or not isinstance(bit, int) or bit < 0 or bit > 31:
            raise GenerationError(f"Invalid condition bit for {name!r}")

    algorithm_by_id: Dict[str, Dict[str, Any]] = {}
    for index, item in enumerate(selected_algorithms):
        algorithm_id = require_string(item, "id", f"selected_algorithms[{index}]")
        if algorithm_id in algorithm_by_id:
            raise GenerationError(f"Duplicate selected algorithm id: {algorithm_id}")
        if not isinstance(item.get("enabled"), bool):
            raise GenerationError(f"selected_algorithms[{index}].enabled must be boolean")
        require_string(item, "stage", f"selected_algorithms[{index}]")
        require_string(item, "source", f"selected_algorithms[{index}]")
        require_string(item, "source_sha256", f"selected_algorithms[{index}]")
        algorithm_by_id[algorithm_id] = item

    enabled_algorithm_ids = {
        algorithm_id
        for algorithm_id, item in algorithm_by_id.items()
        if item["enabled"]
    }
    closure = algorithm_selection.get("dependency_closure")
    if not isinstance(closure, dict):
        raise GenerationError("dependency_closure must be an object")
    for algorithm_id, dependencies in closure.items():
        if not isinstance(algorithm_id, str) or not isinstance(dependencies, list):
            raise GenerationError("dependency_closure entries must map ids to arrays")
        if algorithm_id not in algorithm_by_id:
            raise GenerationError(f"dependency_closure references unknown algorithm: {algorithm_id}")
        for dependency in dependencies:
            if not isinstance(dependency, str) or dependency not in algorithm_by_id:
                raise GenerationError(f"Unknown dependency {dependency!r} for {algorithm_id}")
            if algorithm_by_id[algorithm_id]["enabled"] and not algorithm_by_id[dependency]["enabled"]:
                raise GenerationError(
                    f"Enabled algorithm {algorithm_id} requires disabled dependency {dependency}"
                )

    initial_work_mode_id = require_int(mode_config, "initial_work_mode_id", "mode_config")
    safe_work_mode_id = require_int(mode_config, "safe_work_mode_id", "mode_config")
    if initial_work_mode_id not in work_by_id:
        raise GenerationError("initial_work_mode_id does not identify a work mode")
    if safe_work_mode_id not in work_by_id:
        raise GenerationError("safe_work_mode_id does not identify a work mode")

    parameter_instance_by_id: Dict[str, Dict[str, Any]] = {}
    referenced_parameter_instances = set()
    for index, item in enumerate(parameter_instances):
        context = f"parameter_instances[{index}]"
        instance_id = require_string(item, "instance_id", context)
        if instance_id in parameter_instance_by_id:
            raise GenerationError(f"Duplicate parameter instance: {instance_id}")
        mode_ids = item.get("mode_ids")
        if not isinstance(mode_ids, list) or not mode_ids:
            raise GenerationError(f"{context}.mode_ids must be a non-empty array")
        normalized_mode_ids: List[int] = []
        for mode_id in mode_ids:
            if not isinstance(mode_id, int) or isinstance(mode_id, bool):
                raise GenerationError(f"{context}.mode_ids entries must be integers")
            if mode_id not in work_by_id:
                raise GenerationError(
                    f"{context}.mode_ids references unknown mode {mode_id}"
                )
            normalized_mode_ids.append(mode_id)
        stage = require_string(item, "stage", context)
        if stage not in {
            "determination",
            "guidance",
            "control",
            "allocation",
            "work_mode",
        }:
            raise GenerationError(f"{context}.stage is unsupported: {stage}")
        algorithm_id = require_string(item, "algorithm_id", context)
        if algorithm_id not in enabled_algorithm_ids:
            raise GenerationError(
                f"{context}.algorithm_id is not enabled: {algorithm_id}"
            )
        if algorithm_by_id[algorithm_id]["stage"] != stage:
            raise GenerationError(
                f"{context}.stage does not match algorithm {algorithm_id}"
            )
        require_string(item, "role", context)
        require_int(item, "profile_id", context)
        values = item.get("values")
        if not isinstance(values, list) or not values:
            raise GenerationError(f"{context}.values must be a non-empty array")
        seen_targets = set()
        for value_index, value_item in enumerate(values):
            value_context = f"{context}.values[{value_index}]"
            target = require_string(value_item, "target", value_context)
            if target in seen_targets:
                raise GenerationError(
                    f"{context} repeats parameter target {target!r}"
                )
            seen_targets.add(target)
            value_type = require_string(value_item, "type", value_context)
            if value_type not in PARAMETER_VALUE_TYPES:
                raise GenerationError(
                    f"{value_context}.type is unsupported: {value_type}"
                )
            if "value" not in value_item:
                raise GenerationError(f"{value_context}.value is required")
            value = value_item["value"]
            if value_type in {"double", "int", "uint32"}:
                if not isinstance(value, (int, float)) or isinstance(value, bool) or not math.isfinite(value):
                    raise GenerationError(
                        f"{value_context}.value must be numeric"
                    )
                if value_type in {"int", "uint32"}:
                    lower, upper = (-2147483648, 2147483647) if value_type == "int" else (0, 4294967295)
                    if not isinstance(value, int) or not lower <= value <= upper:
                        raise GenerationError(f"{value_context}.value must be a representable {value_type}")
            elif value_type == "bool":
                if not isinstance(value, bool):
                    raise GenerationError(
                        f"{value_context}.value must be boolean"
                    )
            elif value_type in {"vector3", "quaternion"}:
                expected_length = 3 if value_type == "vector3" else 4
                if not isinstance(value, list) or len(value) != expected_length:
                    raise GenerationError(
                        f"{value_context}.value must contain "
                        f"{expected_length} numbers"
                    )
                if any(
                    not isinstance(entry, (int, float)) or isinstance(entry, bool) or not math.isfinite(entry)
                    for entry in value
                ):
                    raise GenerationError(
                        f"{value_context}.value must contain numbers"
                    )
            elif value_type == "matrix3":
                if not isinstance(value, list) or len(value) != 9 or any(
                    not isinstance(entry, (int, float)) or isinstance(entry, bool) or not math.isfinite(entry)
                    for entry in value
                ):
                    raise GenerationError(
                        f"{value_context}.value must contain 9 numbers"
                    )
            elif value_type == "enum_token":
                if not isinstance(value, str) or not value:
                    raise GenerationError(
                        f"{value_context}.value must be an enum token"
                    )
            minimum = value_item.get("minimum")
            maximum = value_item.get("maximum")
            if minimum is not None and (
                not isinstance(minimum, (int, float))
                or isinstance(minimum, bool)
                or not math.isfinite(minimum)
            ):
                raise GenerationError(
                    f"{value_context}.minimum must be numeric"
                )
            if maximum is not None and (
                not isinstance(maximum, (int, float))
                or isinstance(maximum, bool)
                or not math.isfinite(maximum)
            ):
                raise GenerationError(
                    f"{value_context}.maximum must be numeric"
                )
            if (
                minimum is not None
                and maximum is not None
                and minimum > maximum
            ):
                raise GenerationError(
                    f"{value_context}.minimum exceeds maximum"
                )
            if value_type in {"double", "int", "uint32", "vector3", "quaternion", "matrix3"}:
                numeric_values = value if isinstance(value, list) else [value]
                if minimum is not None and any(entry < minimum for entry in numeric_values):
                    raise GenerationError(
                        f"{value_context}.value is below minimum"
                    )
                if maximum is not None and any(entry > maximum for entry in numeric_values):
                    raise GenerationError(
                        f"{value_context}.value exceeds maximum"
                    )
        parameter_instance_by_id[instance_id] = item

    instance_keys: Dict[Tuple[int, str, str, str], str] = {}
    mode_targets: Dict[Tuple[int, str, str], str] = {}
    for instance_id, instance in parameter_instance_by_id.items():
        stage = str(instance["stage"])
        algorithm_id = str(instance["algorithm_id"])
        role = str(instance["role"])
        profile_id = int(instance["profile_id"])
        for mode_id in instance["mode_ids"]:
            key = (int(mode_id), stage, algorithm_id, role)
            if key in instance_keys:
                raise GenerationError(
                    f"Duplicate parameter instance key {key}: "
                    f"{instance_keys[key]} and {instance_id}"
                )
            instance_keys[key] = instance_id
            for value_item in instance["values"]:
                target_key = (int(mode_id), stage, str(value_item["target"]))
                if target_key in mode_targets:
                    raise GenerationError(
                        f"Duplicate parameter target {target_key}: "
                        f"{mode_targets[target_key]} and {instance_id}"
                    )
                mode_targets[target_key] = instance_id

    referenced_algorithms = set()
    for index, item in enumerate(work_modes):
        context = f"work_modes[{index}]"
        work_mode_id = require_int(item, "id", context)
        if work_mode_id <= 0 or work_mode_id > 0xFFFFFFFF:
            raise GenerationError(f"{context}.id must be a nonzero uint32; zero is the invalid-mode sentinel")
        require_string(item, "node_id", context)
        require_string(item, "name", context)
        require_string(item, "role", context)
        for key, allowed in (
            ("determination_mode_id", determination_by_id),
            ("guidance_mode_id", guidance_by_id),
            ("control_plan_id", control_by_id),
        ):
            mode_id = require_int(item, key, context)
            if mode_id not in allowed:
                raise GenerationError(f"{context}.{key} references unknown id {mode_id}")
        for action in item.get("entry_actions", []):
            if action not in action_bits:
                raise GenerationError(f"{context} references unknown entry action {action!r}")
        for action in item.get("exit_actions", []):
            if action not in action_bits:
                raise GenerationError(f"{context} references unknown exit action {action!r}")
        instance_ids = item.get("parameter_instance_ids")
        if not isinstance(instance_ids, list) or not instance_ids:
            raise GenerationError(
                f"{context}.parameter_instance_ids must be a non-empty array"
            )
        for instance_id in instance_ids:
            if not isinstance(instance_id, str) or not instance_id:
                raise GenerationError(
                    f"{context}.parameter_instance_ids entries must be strings"
                )
            if instance_id not in parameter_instance_by_id:
                raise GenerationError(
                    f"{context} references unknown parameter instance "
                    f"{instance_id!r}"
                )
            instance = parameter_instance_by_id[instance_id]
            if work_mode_id not in instance["mode_ids"]:
                raise GenerationError(
                    f"{context} is not listed in mode_ids of {instance_id}"
                )
            expected_profile = {
                "determination": item["determination_mode_id"],
                "guidance": item["guidance_mode_id"],
                "control": item["control_plan_id"],
                "allocation": item["control_plan_id"],
                "work_mode": work_mode_id,
            }[instance["stage"]]
            if instance["profile_id"] != expected_profile:
                raise GenerationError(
                    f"{instance_id}.profile_id does not match {context}"
                )
            referenced_parameter_instances.add(instance_id)

    unreferenced_instances = (
        set(parameter_instance_by_id) - referenced_parameter_instances
    )
    if unreferenced_instances:
        raise GenerationError(
            "Unreferenced parameter instances: "
            + ", ".join(sorted(unreferenced_instances))
        )

    for index, item in enumerate(determination_modes):
        context = f"determination_modes[{index}]"
        name = require_string(item, "name", context)
        if name not in DETERMINATION_CLASS_ENUMS:
            raise GenerationError(f"{context}.name is unsupported: {name}")
        require_string(item, "provider", context)
        algorithms = item.get("algorithm_ids")
        if not isinstance(algorithms, list):
            raise GenerationError(f"{context}.algorithm_ids must be an array")
        for algorithm_id in algorithms:
            if algorithm_id not in enabled_algorithm_ids:
                raise GenerationError(f"{context} references unavailable algorithm {algorithm_id!r}")
            referenced_algorithms.add(algorithm_id)

    for index, item in enumerate(guidance_modes):
        context = f"guidance_modes[{index}]"
        name = require_string(item, "name", context)
        if name not in GUIDANCE_PROVIDER_ENUMS:
            raise GenerationError(f"{context}.name is unsupported: {name}")
        if "task_template" in item and not isinstance(
            item["task_template"], bool
        ):
            raise GenerationError(f"{context}.task_template must be boolean")
        algorithms = item.get("algorithm_ids")
        if not isinstance(algorithms, list):
            raise GenerationError(f"{context}.algorithm_ids must be an array")
        for algorithm_id in algorithms:
            if algorithm_id not in enabled_algorithm_ids:
                raise GenerationError(f"{context} references unavailable algorithm {algorithm_id!r}")
            referenced_algorithms.add(algorithm_id)

    for index, item in enumerate(control_plans):
        context = f"control_plans[{index}]"
        require_string(item, "name", context)
        for field in ("magnetic_mode", "wheel_mode", "thruster_mode", "primary_channel"):
            value = require_int(item, field, context)
            if value < 0:
                raise GenerationError(f"{context}.{field} must be non-negative")
        algorithms = item.get("algorithm_ids")
        if not isinstance(algorithms, list):
            raise GenerationError(f"{context}.algorithm_ids must be an array")
        for algorithm_id in algorithms:
            if algorithm_id not in enabled_algorithm_ids:
                raise GenerationError(f"{context} references unavailable algorithm {algorithm_id!r}")
            referenced_algorithms.add(algorithm_id)
        for overlay in item.get("overlays", []):
            if overlay == "AcMomentumUnloadManager":
                continue
            if overlay not in enabled_algorithm_ids:
                raise GenerationError(f"{context} references unavailable overlay {overlay!r}")
            referenced_algorithms.add(overlay)

    transition_ids = set()
    transition_counts = {work_mode_id: 0 for work_mode_id in work_by_id}
    for index, item in enumerate(transitions):
        context = f"transitions[{index}]"
        rule_id = require_int(item, "rule_id", context)
        if rule_id in transition_ids:
            raise GenerationError(f"Duplicate transition rule_id: {rule_id}")
        transition_ids.add(rule_id)
        source = require_int(item, "from_work_mode_id", context)
        target = require_int(item, "to_work_mode_id", context)
        if source not in work_by_id or target not in work_by_id:
            raise GenerationError(f"{context} references an unknown work mode")
        transition_counts[source] += 1
        if transition_counts[source] > MAX_WORK_MODE_TRANSITIONS:
            raise GenerationError(
                f"Work mode {source} exceeds "
                f"{MAX_WORK_MODE_TRANSITIONS} transitions"
            )
        condition_bit = require_int(item, "condition_bit", context)
        if condition_bit not in set(condition_bits.values()):
            raise GenerationError(f"{context}.condition_bit is not declared")
        require_int(item, "priority", context)
        if not isinstance(item.get("dwell_s"), (int, float)) or item["dwell_s"] < 0:
            raise GenerationError(f"{context}.dwell_s must be non-negative")
        cause = require_string(item, "cause", context)
        if cause not in CAUSE_ENUMS:
            raise GenerationError(f"{context}.cause is unsupported: {cause}")
        if not isinstance(item.get("safety_fallback"), bool):
            raise GenerationError(f"{context}.safety_fallback must be boolean")
        actions = item.get("actions") or []
        if not isinstance(actions, list):
            raise GenerationError(f"{context}.actions must be an array")
        normalized_actions = []
        for action_index, action in enumerate(actions):
            action_context = f"{context}.actions[{action_index}]"
            if not isinstance(action, dict):
                raise GenerationError(f"{action_context} must be an object")
            kind = require_string(action, "kind", action_context)
            if kind not in TRANSITION_ACTION_ENUMS:
                raise GenerationError(
                    f"{action_context}.kind is unsupported: {kind}"
                )
            destination = require_int(action, "mode_id", action_context)
            if destination not in work_by_id:
                raise GenerationError(
                    f"{action_context} references an unknown work mode"
                )
            normalized_actions.append({"kind": kind, "mode_id": destination})
        item["actions"] = normalized_actions

    packed_words = mode_config.get("packed_words")
    if not isinstance(packed_words, dict):
        raise GenerationError("packed_words must be an object")
    for key in ("work", "determination", "guidance", "control"):
        if key not in packed_words or not isinstance(packed_words[key], dict):
            raise GenerationError(f"packed_words.{key} must be an object")

    semantic_sets = {
        "work": work_by_id,
        "determination": determination_by_id,
        "guidance": guidance_by_id,
    }
    for key, allowed in semantic_sets.items():
        word = packed_words[key]
        bit_width = require_int(word, "bit_width", f"packed_words.{key}")
        if bit_width <= 0 or bit_width > 32:
            raise GenerationError(f"packed_words.{key}.bit_width must be 1..32")
        entries = word.get("entries")
        if not isinstance(entries, list) or not entries:
            raise GenerationError(f"packed_words.{key}.entries must be a non-empty array")
        seen_ids = set()
        seen_values = set()
        for entry in entries:
            entry_id = require_int(entry, "id", f"packed_words.{key}.entries")
            require_string(entry, "name", f"packed_words.{key}.entries")
            value = require_int(entry, "value", f"packed_words.{key}.entries")
            if entry_id not in allowed:
                raise GenerationError(f"packed_words.{key} references unknown id {entry_id}")
            if entry_id in seen_ids:
                raise GenerationError(f"packed_words.{key} repeats id {entry_id}")
            if value in seen_values:
                raise GenerationError(f"packed_words.{key} repeats value {value}")
            if value < 0 or value >= (1 << bit_width):
                raise GenerationError(f"packed_words.{key} value {value} does not fit")
            seen_ids.add(entry_id)
            seen_values.add(value)
        if seen_ids != set(allowed):
            raise GenerationError(f"packed_words.{key} must cover every declared id")

    control_word = packed_words["control"]
    if require_int(control_word, "bit_width", "packed_words.control") != 32:
        raise GenerationError("packed_words.control.bit_width must be 32")
    fields = control_word.get("fields")
    if not isinstance(fields, list) or not fields:
        raise GenerationError("packed_words.control.fields must be a non-empty array")
    required_control_fields = {
        "magnetic_mode",
        "wheel_mode",
        "thruster_mode",
        "primary_channel",
    }
    seen_control_fields = set()
    used_control_bits = 0
    for field in fields:
        name = require_string(field, "name", "packed_words.control.fields")
        offset = require_int(field, "offset", f"packed_words.control.fields.{name}")
        width = require_int(field, "bit_width", f"packed_words.control.fields.{name}")
        if name not in required_control_fields:
            raise GenerationError(f"Unknown control packed field: {name}")
        if width <= 0 or offset < 0 or offset + width > 32:
            raise GenerationError(f"Invalid range for control packed field {name}")
        mask = ((1 << width) - 1) << offset
        if used_control_bits & mask:
            raise GenerationError(f"Control packed field {name} overlaps another field")
        used_control_bits |= mask
        seen_control_fields.add(name)
    if seen_control_fields != required_control_fields:
        raise GenerationError("Control packed fields must cover magnetic, wheel, thruster, and primary")
    for plan in control_plans:
        for field in required_control_fields:
            field_definition = next(item for item in fields if item["name"] == field)
            value = plan[field]
            if value >= (1 << field_definition["bit_width"]):
                raise GenerationError(
                    f"control plan {plan['id']} field {field} does not fit packed width"
                )

    for index, item in enumerate(signals):
        require_string(item, "name", f"signals[{index}]")
        require_string(item, "unit", f"signals[{index}]")
        require_string(item, "source", f"signals[{index}]")

    validated = {
        "mode_config_path": mode_config_path,
        "initial_work_mode_id": initial_work_mode_id,
        "safe_work_mode_id": safe_work_mode_id,
        "selection_path": selection_path,
        "parameter_path": parameter_path,
        "work_modes": sorted(work_modes, key=lambda item: item["id"]),
        "determination_modes": sorted(determination_modes, key=lambda item: item["id"]),
        "guidance_modes": sorted(guidance_modes, key=lambda item: item["id"]),
        "control_plans": sorted(control_plans, key=lambda item: item["id"]),
        "transitions": sorted(transitions, key=lambda item: item["rule_id"]),
        "signals": sorted(signals, key=lambda item: item["id"]),
        "parameters": parameters,
        "parameter_instances": parameter_instances,
        "action_bits": action_bits,
        "condition_bits": condition_bits,
        "packed_words": packed_words,
        "selected_algorithms": sorted(selected_algorithms, key=lambda item: item["id"]),
        "stage_ownership": algorithm_selection.get("stage_ownership", []),
        "referenced_algorithms": sorted(referenced_algorithms),
    }
    validated["task_policy"] = validate_task_policy(
        mode_config.get("task_policy", {})
    )
    validated["condition_gates"] = resolve_gate_program(
        mode_config.get("condition_gates"),
        validated["signals"],
        condition_bits,
        validated["task_policy"],
    )
    validated["task_extensions"] = resolve_task_extensions(
        mode_config.get("task_extensions")
    )
    return validated


def c_string(value: str) -> str:
    escaped = value.replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


def c_uint(value: int) -> str:
    return f"UINT32_C({value})"


def action_mask(names: Sequence[str], action_bits: Dict[str, int]) -> int:
    mask = 0
    for name in names:
        mask |= action_bits[name]
    return mask


def validate_task_policy(policy: Dict[str, Any]) -> Dict[str, Any]:
    """Defaults for the example C mission strategy, not a general policy DSL."""
    defaults = {
        "star_tracker_variance_rad2": 1.998e-8,
        "attitude_loss_timeout_s": 5.0,
        "mission": {
            "detumble_rate_max_deg_s": 1.0,
            "wheel_speed_error_max_rpm": 5.0,
            "sun_capture_rate_max_deg_s": 0.1,
            "sun_capture_error_max_deg": 2.0,
            "maneuver_rate_max_deg_s": 0.01,
            "maneuver_error_max_deg": 1.0 / 60.0,
            "target_sun_axis_b_unit": [0.0, 0.0, 1.0],
        },
        "maneuver": {"axis_reference_unit": [0.0, 1.0, 0.0], "angle_deg": 30.0},
        # Gate thresholds. Values here are resolved into the generated gate
        # table at generation time; this group is not emitted into the C
        # mission policy struct, which the builtin conditions read.
        "condition": {},
    }
    if not isinstance(policy, dict) or set(policy) - set(defaults):
        raise GenerationError("task_policy has unknown fields or is not an object")
    for key, value in policy.items():
        if isinstance(defaults[key], dict):
            if not isinstance(value, dict):
                raise GenerationError(f"task_policy.{key} must be an object")
            if key == "condition":
                # Gate thresholds: mission-defined names, resolved into the
                # generated gate table.
                defaults[key].update(value)
                continue
            if set(value) - set(defaults[key]):
                raise GenerationError(f"task_policy.{key} has unknown fields")
            defaults[key].update(value)
        else:
            defaults[key] = value
    def number(value: Any) -> bool:
        return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)
    for key in ("star_tracker_variance_rad2", "attitude_loss_timeout_s"):
        if not number(defaults[key]) or defaults[key] <= 0:
            raise GenerationError(f"task_policy.{key} must be positive and finite")
    for group in ("mission", "maneuver"):
        for key, value in defaults[group].items():
            if key.endswith("_unit"):
                if not isinstance(value, list) or len(value) != 3 or not all(number(x) for x in value) or not (1e-12 < sum(x*x for x in value) < float('inf')):
                    raise GenerationError(f"task_policy.{group}.{key} requires a finite nonzero vector")
            elif not number(value) or (key != "angle_deg" and value < 0) or (key.endswith("_deg") and abs(value) > 180):
                raise GenerationError(f"task_policy.{group}.{key} is outside its physical range")
    for key, value in defaults["condition"].items():
        if not isinstance(key, str) or not key or not isinstance(value, (int, float, bool)):
            raise GenerationError(
                f"task_policy.condition.{key} must be a finite number or boolean"
            )
        if isinstance(value, float) and not math.isfinite(value):
            raise GenerationError(f"task_policy.condition.{key} must be finite")
    return defaults


def _policy_number(policy: Dict[str, Any], path: str, context: str) -> float:
    node: Any = policy
    for part in path.split("."):
        if not isinstance(node, dict) or part not in node:
            raise GenerationError(
                f"{context} references unknown task_policy path {path!r}"
            )
        node = node[part]
    if isinstance(node, bool):
        return 1.0 if node else 0.0
    if isinstance(node, (int, float)) and math.isfinite(node):
        return float(node)
    raise GenerationError(f"{context} policy path {path!r} is not a finite number")


def _gate_threshold(
    clause: Dict[str, Any],
    context: str,
    policy: Dict[str, Any],
) -> float:
    # The workflow emits both keys with the unused one null; hand-written
    # mission files usually omit it. Accept either shape.
    has_value = clause.get("value") is not None
    has_policy = clause.get("policy") is not None
    if has_value == has_policy:
        raise GenerationError(f"{context} requires exactly one of value or policy")
    if has_value:
        value = clause["value"]
        if isinstance(value, bool):
            return 1.0 if value else 0.0
        if not isinstance(value, (int, float)) or not math.isfinite(value):
            raise GenerationError(f"{context}.value must be a finite number or boolean")
        return float(value)
    path = clause["policy"]
    if not isinstance(path, str) or not path:
        raise GenerationError(f"{context}.policy must be a dotted policy path")
    return _policy_number(policy, path, context)


def _resolve_clause(
    raw: Any,
    context: str,
    signal_by_name: Dict[str, int],
    policy: Dict[str, Any],
) -> Dict[str, Any]:
    if not isinstance(raw, dict):
        raise GenerationError(f"{context} must be an object")
    metric = require_string(raw, "metric", context)
    comparator = require_string(raw, "comparator", context)
    if comparator not in GATE_COMPARATORS:
        raise GenerationError(f"{context}.comparator is unsupported: {comparator}")
    signal = signal_by_name.get(metric)
    if signal is None:
        raise GenerationError(
            f"{context}.metric {metric!r} is not a declared signal; "
            "publish it as a signal or use a metric the template already "
            "declares"
        )
    return {
        "signal": signal,
        "comparator": GATE_COMPARATORS.index(comparator),
        "threshold": _gate_threshold(raw, context, policy),
    }


def _resolve_gate(
    raw: Any,
    context: str,
    signal_by_name: Dict[str, int],
    condition_bits: Dict[str, int],
    policy: Dict[str, Any],
    resolved_bits: Dict[str, int],
) -> Dict[str, Any]:
    if not isinstance(raw, dict):
        raise GenerationError(f"{context} must be an object")
    name = require_string(raw, "name", context)
    if not re.match(r"^[a-z][a-z0-9_]*$", name):
        raise GenerationError(f"{context}.name must be a snake_case identifier")
    if name in resolved_bits:
        raise GenerationError(f"duplicate gate name: {name}")
    bit = require_int(raw, "bit", context)
    if not FIRST_TASK_CONDITION_BIT <= bit <= LAST_CONDITION_BIT:
        raise GenerationError(
            f"{context}.bit must be in {FIRST_TASK_CONDITION_BIT}..{LAST_CONDITION_BIT}"
        )
    declared = condition_bits.get(name)
    if declared != bit:
        raise GenerationError(
            f"{context}.bit {bit} does not match condition_bits[{name!r}]="
            f"{declared}"
        )
    kind = require_string(raw, "kind", context)
    primitive = require_string(raw, "primitive", context)
    if primitive not in GATE_PRIMITIVES:
        raise GenerationError(f"{context}.primitive is unsupported: {primitive}")
    if (kind == "extension") != (primitive == "extension"):
        raise GenerationError(
            f"{context}: kind extension and primitive extension must agree"
        )
    resolved: Dict[str, Any] = {
        "name": name,
        "bit": bit,
        "primitive": GATE_PRIMITIVES.index(primitive),
        "kind": kind,
        "detail": "",
        "all_of": [],
        "any_of": [],
        "none_of": [],
        "validity": [],
        "requires_all": [],
        "requires_any": [],
        "seconds": 0.0,
        "dwell_s": 0.0,
        "forbidden_faults": [],
        "mode_id": 0,
        "match_destination": 0,
        "required_ready": 0,
        "flag": 0,
        "latch": 0,
        "reset_on_violation": 0,
    }
    if kind == "extension":
        extension = raw.get("extension")
        if not isinstance(extension, dict):
            raise GenerationError(f"{context}.extension is required")
        resolved["detail"] = "extension:%s" % require_string(
            extension, "symbol", f"{context}.extension"
        )
        return resolved
    for key, field in (
        ("all_of", "all_of"),
        ("any_of", "any_of"),
        ("none_of", "none_of"),
    ):
        items = raw.get(key, [])
        if not isinstance(items, list):
            raise GenerationError(f"{context}.{key} must be an array")
        resolved[field] = [
            _resolve_clause(item, f"{context}.{key}[{index}]", signal_by_name, policy)
            for index, item in enumerate(items)
        ]
    validity = raw.get("validity", [])
    if not isinstance(validity, list):
        raise GenerationError(f"{context}.validity must be an array")
    for token in validity:
        if not isinstance(token, str) or not re.match(
            r"^[a-z][a-z0-9_]*$", token
        ):
            raise GenerationError(
                f"{context}.validity token must be a snake_case identifier"
            )
        signal = signal_by_name.get(f"{token}_valid")
        if signal is None:
            raise GenerationError(
                f"{context}.validity token {token!r} needs a declared "
                f"{token}_valid signal the mission publishes"
            )
        resolved["validity"].append(signal)
    for key, field in (("requires_all", "requires_all"), ("requires_any", "requires_any")):
        items = raw.get(key, [])
        if not isinstance(items, list):
            raise GenerationError(f"{context}.{key} must be an array")
        for reference in items:
            if reference not in resolved_bits:
                raise GenerationError(
                    f"{context}.{key} references gate {reference!r} which is "
                    "not declared; every referenced gate must exist"
                )
            resolved[field].append(resolved_bits[reference])
    dwell = raw.get("dwell_s")
    if dwell is not None:
        if isinstance(dwell, str):
            resolved["dwell_s"] = _policy_number(policy, dwell, context)
        elif isinstance(dwell, (int, float)) and not isinstance(dwell, bool) and math.isfinite(dwell):
            resolved["dwell_s"] = float(dwell)
        else:
            raise GenerationError(f"{context}.dwell_s must be a number or policy path")
        resolved["reset_on_violation"] = 1 if raw.get("reset_on_violation", True) else 0
    resolved["latch"] = 1 if raw.get("latch", False) else 0
    params = raw.get("params", {})
    if not isinstance(params, dict):
        raise GenerationError(f"{context}.params must be an object")
    if primitive == "timeout":
        mode_id = require_int(params, "mode_id", f"{context}.params")
        if mode_id <= 0:
            raise GenerationError(f"{context}.params.mode_id must be positive")
        seconds = params.get("seconds")
        if isinstance(seconds, str):
            seconds = _policy_number(policy, seconds, context)
        if not isinstance(seconds, (int, float)) or isinstance(seconds, bool) or not (seconds > 0) or not math.isfinite(seconds):
            raise GenerationError(f"{context}.params.seconds must be positive")
        resolved["mode_id"] = mode_id
        resolved["seconds"] = float(seconds)
        resolved["detail"] = f"timeout:mode={mode_id} seconds={float(seconds):.17g}"
    elif primitive == "command":
        command_id = require_string(params, "command_id", f"{context}.params")
        authentication = params.get("authentication", "required")
        if authentication not in ("required", "none"):
            raise GenerationError(f"{context}.params.authentication is unsupported")
        resolved["detail"] = f"command:{command_id}:{authentication}"
    elif primitive == "flag":
        flag = require_string(params, "flag", f"{context}.params")
        if flag not in GATE_FLAGS:
            raise GenerationError(f"{context}.params.flag is unsupported: {flag}")
        # The workflow writes an explicit null when a flag applies to every
        # destination; null and an absent key both mean "no restriction".
        destination = params.get("match_destination")
        if destination is None:
            destination = 0
        if not isinstance(destination, int) or isinstance(destination, bool) or destination < 0:
            raise GenerationError(f"{context}.params.match_destination must be non-negative")
        resolved["flag"] = GATE_FLAGS.index(flag)
        resolved["match_destination"] = destination
        resolved["detail"] = f"flag:{flag}" + (
            f" destination={destination}" if destination else ""
        )
    elif primitive == "recovery":
        faults = params.get("forbidden_faults", [])
        if not isinstance(faults, list):
            raise GenerationError(f"{context}.params.forbidden_faults must be an array")
        for fault in faults:
            if fault not in GATE_FAULT_ENUMS:
                raise GenerationError(
                    f"{context}.params.forbidden_faults entry is unsupported: {fault}"
                )
        resolved["forbidden_faults"] = [GATE_FAULT_ENUMS[fault] for fault in faults]
        resolved["required_ready"] = 1 if params.get("required_ready", True) else 0
        resolved["detail"] = "recovery:" + ",".join(faults)
    elif primitive == "threshold":
        if not resolved["all_of"] and not resolved["any_of"] and not resolved["none_of"]                 and not resolved["requires_all"] and not resolved["requires_any"]:
            raise GenerationError(
                f"{context} requires at least one clause or referenced gate"
            )
    return resolved


def _evaluation_order(
    raw_gates: Sequence[Any],
) -> List[Tuple[int, Dict[str, Any]]]:
    """Return ``(declaration_index, gate)`` pairs in evaluation order.

    Gates may be declared in any order; a gate that references another one is
    emitted after it, so the generated table can be evaluated in a single
    pass. Cycles and unknown references are rejected here, once, instead of
    being reported as an ordering mistake at the reference site.
    """
    by_name: Dict[str, Tuple[int, Dict[str, Any]]] = {}
    for index, raw in enumerate(raw_gates):
        if not isinstance(raw, dict):
            raise GenerationError(f"condition_gates.gates[{index}] must be an object")
        name = raw.get("name")
        if not isinstance(name, str) or not name:
            raise GenerationError(f"condition_gates.gates[{index}].name is required")
        if name in by_name:
            raise GenerationError(f"duplicate gate name: {name}")
        by_name[name] = (index, raw)
    ordered: List[Tuple[int, Dict[str, Any]]] = []
    done: set = set()
    visiting: List[str] = []

    def visit(name: str) -> None:
        if name in done:
            return
        if name in visiting:
            chain = " -> ".join([*visiting[visiting.index(name):], name])
            raise GenerationError(f"condition_gates has a gate dependency cycle: {chain}")
        if name not in by_name:
            raise GenerationError(f"condition_gates references undeclared gate {name!r}")
        index, raw = by_name[name]
        visiting.append(name)
        for key in ("requires_all", "requires_any"):
            items = raw.get(key, [])
            if not isinstance(items, list):
                raise GenerationError(f"condition_gates.gates[{index}].{key} must be an array")
            for reference in items:
                if not isinstance(reference, str):
                    raise GenerationError(
                        f"condition_gates.gates[{index}].{key} entries must be gate names"
                    )
                visit(reference)
        visiting.pop()
        done.add(name)
        ordered.append((index, raw))

    for name in by_name:
        visit(name)
    return ordered


def resolve_gate_program(
    document: Any,
    signals: Sequence[Dict[str, Any]],
    condition_bits: Dict[str, int],
    task_policy: Dict[str, Any],
) -> Dict[str, Any]:
    """Bind the mission's gate declarations to signals and policy values.

    The runtime evaluates the table in order and lets a gate read the bits of
    the gates it references, so the emitted table is sorted by dependency:
    the mission may declare gates in any order (bit order, review order) and
    the generator compiles them into evaluation order.
    """
    if document is None:
        return {"schema_version": GATE_PROGRAM_SCHEMA, "gates": []}
    if not isinstance(document, dict):
        raise GenerationError("condition_gates must be an object")
    if document.get("schema_version") != GATE_PROGRAM_SCHEMA:
        raise GenerationError(
            f"condition_gates.schema_version must be {GATE_PROGRAM_SCHEMA}"
        )
    raw_gates = document.get("gates")
    if not isinstance(raw_gates, list) or not raw_gates:
        raise GenerationError("condition_gates.gates must be a non-empty array")
    signal_by_name: Dict[str, int] = {}
    for item in signals:
        name = item["name"]
        if name in signal_by_name:
            raise GenerationError(f"duplicate signal name: {name}")
        signal_by_name[name] = item["id"]
    gates: List[Dict[str, Any]] = []
    resolved_bits: Dict[str, int] = {}
    for index, raw in _evaluation_order(raw_gates):
        resolved = _resolve_gate(
            raw,
            f"condition_gates.gates[{index}]",
            signal_by_name,
            condition_bits,
            task_policy,
            resolved_bits,
        )
        resolved_bits[resolved["name"]] = resolved["bit"]
        gates.append(resolved)
    return {"schema_version": GATE_PROGRAM_SCHEMA, "gates": gates}


def emit_task_config(validated: Dict[str, Any]) -> List[str]:
    policy = validated["task_policy"]
    lines = []
    for group, c_type, symbol in (("mission", "AcMissionPolicy", "AcConfiguredMission"),
                                   ("maneuver", "AcManeuverPolicy", "AcConfiguredManeuver")):
        lines.append(f"static const {c_type} {symbol} = {{")
        for key, value in policy[group].items():
            literal = "{ " + ", ".join(format(x, ".17g") for x in value) + " }" if isinstance(value, list) else format(value, ".17g")
            lines.append(f"   .{key} = {literal},")
        lines.extend(["};", ""])
    lines.extend([
        "static const AcFswConfig AcConfiguredFsw = {",
        f"   .star_tracker_variance_rad2 = {policy['star_tracker_variance_rad2']:.17g},",
        f"   .attitude_loss_timeout_s = {policy['attitude_loss_timeout_s']:.17g},",
        f"   .initial_work_mode_id = {c_uint(validated['initial_work_mode_id'])},",
        f"   .safe_work_mode_id = {c_uint(validated['safe_work_mode_id'])},",
        "   .mission_policy = &AcConfiguredMission,",
        "   .maneuver_policy = &AcConfiguredManeuver,",
        "};", "",
        "const AcFswConfig *AcModeTableDefaultConfig(void)",
        "{ return &AcConfiguredFsw; }", "",
    ])
    return lines


def emit_header(
    validated: Dict[str, Any],
    mode_hash: str,
    selection_hash: str,
    parameter_hash: str,
) -> str:
    work_count = len(validated["work_modes"])
    determination_count = len(validated["determination_modes"])
    guidance_count = len(validated["guidance_modes"])
    control_count = len(validated["control_plans"])
    signal_count = len(validated["signals"])
    lines = [
        "/* Generated by generate_mode_tables.py. Do not edit. */",
        "#ifndef AC_MODE_TABLES_GENERATED_H",
        "#define AC_MODE_TABLES_GENERATED_H",
        "",
        '#include "AcFswTypes.h"',
        '#include "AcModeTables.h"',
        "",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        f"#define AC_MODE_TABLE_CONTRACT_SHA256 {c_string(mode_hash)}",
        f"#define AC_MODE_ALGORITHM_SELECTION_SHA256 {c_string(selection_hash)}",
        f"#define AC_ALGORITHM_PARAMETERS_SHA256 {c_string(parameter_hash)}",
        f"#define AC_MODE_WORK_MODE_COUNT {work_count}u",
        f"#define AC_MODE_DETERMINATION_COUNT {determination_count}u",
        f"#define AC_MODE_GUIDANCE_COUNT {guidance_count}u",
        f"#define AC_MODE_CONTROL_PLAN_COUNT {control_count}u",
        f"#define AC_MODE_SIGNAL_COUNT {signal_count}u",
        "",
        "/*",
        " * Optional stable-type adapter macros.  The defaults match the frozen",
        " * template contract.  A runtime header may predefine any macro to adapt",
        " * an otherwise equivalent field name without changing generated files.",
        " */",
        "#ifndef AC_WORK_MODE_DEFINITION_INIT",
        "#define AC_WORK_MODE_DEFINITION_INIT( \\",
        "   mode_id_value, work_word_value, det_id_value, guide_id_value, \\",
        "   control_id_value, det_word_value, guide_word_value, control_word_value, \\",
        "   det_value, guide_value, control_value, transitions_value, \\",
        "   transition_count_value, entry_value, exit_value, wheel_refs, wheel_count) \\",
        "   { .mode_id = (mode_id_value), .work_word = (work_word_value), \\",
        "     .determination_mode_id = (det_id_value), \\",
        "     .guidance_mode_id = (guide_id_value), \\",
        "     .control_plan_id = (control_id_value), \\",
        "     .determination_word = (det_word_value), \\",
        "     .guidance_word = (guide_word_value), \\",
        "     .control_word = (control_word_value), \\",
        "     .determination = (det_value), .guidance = (guide_value), \\",
        "     .control = (control_value), .transitions = (transitions_value), \\",
        "     .transition_count = (transition_count_value), \\",
        "     .entry_actions = (entry_value), .exit_actions = (exit_value), \\",
        "     .wheel_speed_reference_rpm = (wheel_refs), .wheel_speed_reference_count = (wheel_count) }",
        "#endif",
        "#ifndef AC_DETERMINATION_MODE_DEFINITION_INIT",
        "#define AC_DETERMINATION_MODE_DEFINITION_INIT(mode_id_value) { .mode_id = (mode_id_value) }",
        "#endif",
        "#ifndef AC_GUIDANCE_MODE_DEFINITION_INIT",
        "#define AC_GUIDANCE_MODE_DEFINITION_INIT(mode_id_value) { .mode_id = (mode_id_value) }",
        "#endif",
        "#ifndef AC_CONTROL_PLAN_DEFINITION_INIT",
        "#define AC_CONTROL_PLAN_DEFINITION_INIT(mode_id_value, magic_value, wheel_value, thruster_value, primary_value) \\",
        "   { .mode_id = (mode_id_value), .plan = { .magnetic_mode = (magic_value), \\",
        "     .wheel_mode = (wheel_value), .thruster_mode = (thruster_value), \\",
        "     .primary_channel = (primary_value) } }",
        "#endif",
        "#ifndef AC_CONTROL_PLAN_MAGNETIC_VALUE",
        "#define AC_CONTROL_PLAN_MAGNETIC_VALUE(plan_ptr) ((plan_ptr)->magnetic_mode)",
        "#endif",
        "#ifndef AC_CONTROL_PLAN_WHEEL_VALUE",
        "#define AC_CONTROL_PLAN_WHEEL_VALUE(plan_ptr) ((plan_ptr)->wheel_mode)",
        "#endif",
        "#ifndef AC_CONTROL_PLAN_THRUSTER_VALUE",
        "#define AC_CONTROL_PLAN_THRUSTER_VALUE(plan_ptr) ((plan_ptr)->thruster_mode)",
        "#endif",
        "#ifndef AC_CONTROL_PLAN_PRIMARY_VALUE",
        "#define AC_CONTROL_PLAN_PRIMARY_VALUE(plan_ptr) ((plan_ptr)->primary_channel)",
        "#endif",
        "int AcModeTablesValidate(void);",
        "const AcWorkModeDefinition *AcModeTableFindWorkMode(uint32_t work_mode_id);",
        "uint32_t AcModePackControlWord(const AcControlPlan *plan);",
        "const AcWorkModeTransitionAction *AcModeTableTransitionAction(uint32_t rule_id);",
        "",
        "#endif /* AC_MODE_TABLES_GENERATED_H */",
        "",
    ]
    return "\n".join(lines)


def emit_source(validated: Dict[str, Any]) -> str:
    work_modes = validated["work_modes"]
    determination_modes = validated["determination_modes"]
    guidance_modes = validated["guidance_modes"]
    control_plans = validated["control_plans"]
    transitions = validated["transitions"]
    packed_words = validated["packed_words"]
    action_bits = validated["action_bits"]

    control_fields = {
        field["name"]: field for field in packed_words["control"]["fields"]
    }
    work_word_by_id = {
        int(entry["id"]): int(entry["value"])
        for entry in packed_words["work"]["entries"]
    }
    determination_word_by_id = {
        int(entry["id"]): int(entry["value"])
        for entry in packed_words["determination"]["entries"]
    }
    guidance_word_by_id = {
        int(entry["id"]): int(entry["value"])
        for entry in packed_words["guidance"]["entries"]
    }
    determination_by_id = {
        int(item["id"]): item for item in determination_modes
    }
    guidance_by_id = {
        int(item["id"]): item for item in guidance_modes
    }
    control_by_id = {
        int(item["id"]): item for item in control_plans
    }
    instance_by_id = {
        str(item["instance_id"]): item
        for item in validated["parameter_instances"]
    }
    runtime_parameter_value = {
        item["id"]: item.get("value") for item in validated["parameters"]
    }
    control_sample_time = float(
        runtime_parameter_value.get("control.sample_time", 0.2)
    )

    lines: List[str] = [
        "/* Generated by generate_mode_tables.py. Do not edit. */",
        '#include "AcModeTables.generated.h"',
        "",
        "#include <stddef.h>",
        "",
    ]

    lines.extend(emit_task_config(validated))

    def format_parameter_value(item: Dict[str, Any]) -> str:
        value_type = str(item["type"])
        value = item["value"]
        if value_type == "double":
            return format(float(value), ".17g")
        if value_type == "int":
            return str(int(value))
        if value_type == "uint32":
            return f"UINT32_C({int(value)})"
        if value_type == "bool":
            return "1" if value else "0"
        if value_type in {"vector3", "quaternion", "matrix3"}:
            return "{ " + ", ".join(
                format(float(entry), ".17g") for entry in value
            ) + " }"
        if value_type == "enum_token":
            return str(value)
        raise AssertionError(f"Unsupported parameter type: {value_type}")

    def apply_parameter_instances(
        fields: Dict[str, str],
        work: Dict[str, Any],
        stage: str,
        profile_id: int,
    ) -> Dict[str, str]:
        result = dict(fields)
        for instance_id in work["parameter_instance_ids"]:
            instance = instance_by_id[instance_id]
            if instance["stage"] != stage:
                continue
            if int(instance["profile_id"]) != profile_id:
                continue
            for value_item in instance["values"]:
                target = str(value_item["target"])
                result[target] = format_parameter_value(value_item)
        return result

    def emit_definition(
        name: str,
        c_type: str,
        fields: Dict[str, str],
    ) -> None:
        lines.append(f"static const {c_type} {name} = {{")
        for target, value in fields.items():
            lines.append(f"   .{target} = {value},")
        lines.extend(["};", ""])

    def determination_fields(item: Dict[str, Any]) -> Dict[str, str]:
        return {
            "mode_id": c_uint(int(item["id"])),
            "policy": DETERMINATION_CLASS_ENUMS[str(item["name"])],
            "params.target_sun_axis_b_unit": "{ 0.0, 0.0, 1.0 }",
            "params.double_vector.minimum_vector_norm": "1.0e-7",
            "params.double_vector.minimum_sine_squared": "1.0e-6",
            "params.dual_star.maximum_disagreement_rad": "0.25",
            "params.gyro_integrator.sample_time_s":
                format(control_sample_time, ".17g"),
            "params.star_difference.sample_time_s":
                format(control_sample_time, ".17g"),
            "params.mekf.sample_time_s":
                format(control_sample_time, ".17g"),
            "params.mekf.gyro_angle_random_walk_rad_sqrt_s": "1.0e-5",
            "params.mekf.gyro_bias_random_walk_rad_s2_sqrt_hz": "1.0e-7",
            "params.mekf.star_tracker_noise_rad":
                "{ 1.0e-3, 1.0e-3, 1.0e-3 }",
            "params.mekf.initial_attitude_variance_rad2":
                "{ 1.0e-4, 1.0e-4, 1.0e-4 }",
            "params.mekf.initial_bias_variance_rad2_s2":
                "{ 1.0e-8, 1.0e-8, 1.0e-8 }",
        }

    def guidance_fields(item: Dict[str, Any]) -> Dict[str, str]:
        name = str(item["name"])
        fields = {
            "mode_id": c_uint(int(item["id"])),
            "flags":
                "AC_GUIDANCE_FLAG_TASK_TEMPLATE"
                if item.get("task_template", False)
                else "0u",
            "provider": GUIDANCE_PROVIDER_ENUMS[name],
            "params.attitude_maneuver.sample_time_s":
                format(control_sample_time, ".17g"),
            "params.target_track.sample_time_s":
                format(control_sample_time, ".17g"),
            "params.vector_frame.sample_time_s":
                format(control_sample_time, ".17g"),
        }
        if name == "vector_frame":
            fields.update(
                {
                    "params.vector_frame.primary_axis_b":
                        "{ 0.0, 0.0, 1.0 }",
                    "params.vector_frame.secondary_axis_b":
                        "{ 1.0, 0.0, 0.0 }",
                    "params.vector_frame.projection_enter_threshold": "0.01",
                    "params.vector_frame.projection_exit_threshold": "0.02",
                    "params.vector_frame.maximum_reference_rate_rad_s": "0.01",
                    "params.vector_frame.maximum_reference_acceleration_rad_s2":
                        "0.005",
                }
            )
        elif name == "attitude_maneuver":
            fields.update(
                {
                    "params.attitude_maneuver.accel_time_s": "11",
                    "params.attitude_maneuver.coast_time_s": "22",
                }
            )
        elif name == "target_track":
            fields[
                "params.target_track.carrier_c_i2n_row_major"
            ] = "{ 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 }"
        return fields

    def control_fields_for_plan(item: Dict[str, Any]) -> Dict[str, str]:
        name = str(item["name"])
        fields = {
            "mode_id": c_uint(int(item["id"])),
            "plan.magnetic_mode": c_uint(int(item["magnetic_mode"])),
            "plan.wheel_mode": c_uint(int(item["wheel_mode"])),
            "plan.thruster_mode": c_uint(int(item["thruster_mode"])),
            "plan.primary_channel": c_uint(int(item["primary_channel"])),
            "minimum_speed_wheels": "4u",
            "minimum_attitude_wheels": "4u",
            "minimum_thrusters": "1u",
            "enable_magnetic_safe_fallback": "1",
            "momentum_unload.release_gain_per_s": "0.001",
            "momentum_unload.minimum_field_t": "1.0e-7",
            "momentum_unload.alignment_cosine_limit": "0.8660254037844386",
            "momentum_unload.enter_momentum_nms": "0.05",
            "momentum_unload.exit_momentum_nms": "0.03",
            "momentum_unload.enter_dwell_s": "0.0",
            "momentum_unload.exit_dwell_s": "1.0",
            "momentum_unload_enabled":
                "1" if "AcMomentumUnloadManager" in item.get("overlays", [])
                else "0",
            "wheel_allocator.damping": "1.0e-9",
            "wheel_allocator.residual_tolerance_nm": "1.0e-9",
            "thruster_allocator.damping": "1.0e-6",
            "thruster_allocator.residual_tolerance": "1.0e-9",
            "calc_params.magnetic_safe.sample_time_s":
                format(control_sample_time, ".17g"),
            "calc_params.magnetic_safe.dipole_limit_a_m2": "2.0",
            "calc_params.magnetic_safe.feedback_gain_damping": "2.0e6",
            "calc_params.magnetic_safe.reference_rate_gain_damping": "2.0e5",
            "calc_params.magnetic_safe.feedback_gain_capture": "2.0e6",
            "calc_params.magnetic_safe.reference_rate_gain_capture": "2.0e5",
            "calc_params.magnetic_safe.sun_capture_gain": "5.0e3",
            "calc_params.magnetic_safe.target_sun_axis_body":
                "{ 0.0, 0.0, 1.0 }",
            "calc_params.magnetic_safe.angle_gate_low_deg": "60.0",
            "calc_params.magnetic_safe.angle_gate_high_deg": "120.0",
            "calc_params.thruster_rate_damping.rate_enter_rad_s": "0.005",
            "calc_params.thruster_rate_damping.rate_exit_rad_s": "0.002",
            "calc_params.thruster_rate_damping.pulse_high_s": "0.1",
            "calc_params.thruster_rate_damping.pulse_hold_s": "0.05",
            "calc_params.thruster_rate_damping.axis_enabled": "{1, 1, 1}",
            "calc_params.thruster_rate_damping.safety_permit": "{1, 1, 1}",
            "calc_params.thruster_phase_plane.axis_enabled": "{1, 1, 1}",
            "calc_params.thruster_phase_plane.safety_permit": "{1, 1, 1}",
            "calc_params.thruster_phase_plane.attitude_increment_rad": "0.001",
            "calc_params.thruster_phase_plane.attitude_threshold_low_rad": "0.005",
            "calc_params.thruster_phase_plane.attitude_threshold_high_rad": "0.02",
            "calc_params.thruster_phase_plane.rate_deadband_rad_s": "0.001",
            "calc_params.thruster_phase_plane.rate_threshold_low_rad_s": "0.005",
            "calc_params.thruster_phase_plane.rate_threshold_high_rad_s": "0.02",
            "calc_params.thruster_phase_plane.phase_slope_low_s": "0.05",
            "calc_params.thruster_phase_plane.phase_slope_high_s": "0.1",
            "calc_params.thruster_phase_plane.pulse_min_s": "0.02",
            "calc_params.thruster_phase_plane.pulse_max_s": "0.1",
        }
        if int(item["magnetic_mode"]) == 2:
            fields["calc_params.magnetic_speed_damping.p0_a_m2"] = "2.0"
        if int(item["wheel_mode"]) == 1:
            fields.update(
                {
                    "calc_params.wheel_speed.kp_nm_per_rpm": "1.0e-4",
                    "calc_params.wheel_speed.ki_nm_per_rpm_s": "0.0",
                    "calc_params.wheel_speed.integral_limit_rpm_s": "1000.0",
                    "calc_params.wheel_speed.momentum_limit_fraction": "0.9",
                    "calc_params.wheel_speed.project_to_nullspace": "1",
                    "calc_params.wheel_speed.feedback_source":
                        "GNC_WHEEL_SPEED_FEEDBACK_CONTINUOUS_SI",
                }
            )
        elif int(item["wheel_mode"]) == 2:
            fields.update(
                {
                    "calc_params.wheel_attitude.kp_nm": "0.12",
                    "calc_params.wheel_attitude.kd_nms": "0.8",
                }
            )
        if int(item["magnetic_mode"]) == 1:
            fields.update(
                {
                    "calc_params.magnetic_safe.dipole_limit_a_m2": "2.0",
                    "calc_params.magnetic_safe.feedback_gain_damping": "2.0e6",
                    "calc_params.magnetic_safe.reference_rate_gain_damping":
                        "2.0e5",
                    "calc_params.magnetic_safe.feedback_gain_capture": "2.0e6",
                    "calc_params.magnetic_safe.reference_rate_gain_capture":
                        "2.0e5",
                    "calc_params.magnetic_safe.sun_capture_gain": "5.0e3",
                }
            )
        return fields

    for work in work_modes:
        work_id = int(work["id"])
        det = determination_by_id[int(work["determination_mode_id"])]
        guide = guidance_by_id[int(work["guidance_mode_id"])]
        control = control_by_id[int(work["control_plan_id"])]
        det_fields = apply_parameter_instances(
            determination_fields(det), work, "determination", int(det["id"])
        )
        guide_fields = apply_parameter_instances(
            guidance_fields(guide), work, "guidance", int(guide["id"])
        )
        control_fields_for_mode = apply_parameter_instances(
            control_fields_for_plan(control), work, "control", int(control["id"])
        )
        control_fields_for_mode = apply_parameter_instances(
            control_fields_for_mode, work, "allocation", int(control["id"])
        )
        emit_definition(
            f"AcDeterminationMode{work_id}",
            "AcDeterminationModeDefinition",
            det_fields,
        )
        emit_definition(
            f"AcGuidanceMode{work_id}",
            "AcGuidanceModeDefinition",
            guide_fields,
        )
        emit_definition(
            f"AcControlPlanMode{work_id}",
            "AcControlPlanDefinition",
            control_fields_for_mode,
        )

    for guide in guidance_modes:
        if not guide.get("task_template", False):
            continue
        emit_definition(
            f"AcGuidanceTaskTemplate{int(guide['id'])}",
            "AcGuidanceModeDefinition",
            guidance_fields(guide),
        )

    def control_word_value(item: Dict[str, Any]) -> int:
        word = 0
        for field_name in (
            "magnetic_mode",
            "wheel_mode",
            "thruster_mode",
            "primary_channel",
        ):
            field = control_fields[field_name]
            word |= (
                int(item[field_name]) & ((1 << int(field["bit_width"])) - 1)
            ) << int(field["offset"])
        return word

    for work in work_modes:
        mode_id = int(work["id"])
        mode_transitions = [
            item for item in transitions
            if int(item["from_work_mode_id"]) == mode_id
        ]
        if mode_transitions:
            lines.append(
                f"static const gnc_pose_work_mode_transition "
                f"AcTransitions_Mode{mode_id}[] = {{"
            )
            for item in mode_transitions:
                condition_mask = 1 << int(item["condition_bit"])
                lines.append(
                    "   {"
                    f".from_mode = {c_uint(int(item['from_work_mode_id']))}, "
                    f".to_mode = {c_uint(int(item['to_work_mode_id']))}, "
                    f".required_all_flags = UINT64_C({condition_mask}), "
                    f".rule_id = {c_uint(int(item['rule_id']))}, "
                    f".priority = INT32_C({int(item['priority'])}) , "
                    f".cause = {CAUSE_ENUMS[str(item['cause'])]}, "
                    ".required_any_flags = UINT64_C(0), "
                    ".forbidden_flags = UINT64_C(0), "
                    f".dwell_s = {float(item['dwell_s']):.17g}"
                    "},"
                )
            lines.extend(["};", ""])

    default_refs = next((item["value"] for item in validated["parameters"]
                         if item.get("target") == "wheel_speed_reference_rpm"), [])
    work_refs = {}
    for item in work_modes:
        refs = item.get("wheel_speed_reference_rpm", default_refs)
        if not isinstance(refs, list) or len(refs) > 16 or any(
            not isinstance(x, (int, float)) or isinstance(x, bool) or not math.isfinite(x)
            for x in refs
        ):
            raise GenerationError("wheel_speed_reference_rpm requires at most 16 finite values")
        work_refs[item["id"]] = refs
        if refs:
            values = ", ".join(format(x, ".17g") for x in refs)
            lines.append(f"static const double AcWheelReference{item['id']}[] = {{ {values} }};")
    lines.append("")
    lines.append("static const AcWorkModeDefinition AcWorkModeDefinitions[] = {")
    for item in work_modes:
        work_id = int(item["id"])
        det_id = int(item["determination_mode_id"])
        guide_id = int(item["guidance_mode_id"])
        control_id = int(item["control_plan_id"])
        mode_transitions = [
            transition for transition in transitions
            if int(transition["from_work_mode_id"]) == work_id
        ]
        mode_transition_count = len(mode_transitions)
        transitions_value = (
            f"AcTransitions_Mode{work_id}" if mode_transitions else "NULL"
        )
        control = control_by_id[control_id]
        lines.append(
            "   AC_WORK_MODE_DEFINITION_INIT("
            f"{c_uint(work_id)}, {c_uint(work_word_by_id[work_id])}, "
            f"{c_uint(det_id)}, {c_uint(guide_id)}, "
            f"{c_uint(control_id)}, "
            f"{c_uint(determination_word_by_id[det_id])}, "
            f"{c_uint(guidance_word_by_id[guide_id])}, "
            f"{c_uint(control_word_value(control))}, "
            f"&AcDeterminationMode{work_id}, "
            f"&AcGuidanceMode{work_id}, "
            f"&AcControlPlanMode{work_id}, {transitions_value}, "
            f"UINT32_C({mode_transition_count}), "
            f"{c_uint(action_mask(item.get('entry_actions', []), action_bits))}, "
            f"{c_uint(action_mask(item.get('exit_actions', []), action_bits))}, "
            f"{'AcWheelReference' + str(work_id) if work_refs[work_id] else 'NULL'}, "
            f"{c_uint(len(work_refs[work_id]))}),"
        )
    lines.extend(["};", ""])

    action_entries = sorted(
        (int(item["rule_id"]), action)
        for item in transitions
        for action in item.get("actions", [])
    )
    lines.append("/* Transition actions declared by the mission work mode table. */")
    if action_entries:
        lines.append(
            "static const AcWorkModeTransitionAction AcWorkModeActions[] = {"
        )
        for rule_id, action in action_entries:
            lines.append(
                "   {"
                f".rule_id = {c_uint(rule_id)}, "
                f".kind = {TRANSITION_ACTION_ENUMS[action['kind']]}, "
                f".destination_mode_id = {c_uint(int(action['mode_id']))}"
                "},"
            )
        lines.extend(["};", ""])
        lines.extend(
            [
                "const AcWorkModeTransitionAction *AcModeTableTransitionAction(uint32_t rule_id)",
                "{",
                "   size_t i;",
                "   if (rule_id == 0u) return NULL;",
                f"   for (i = 0u; i < {len(action_entries)}u; ++i) {{",
                "      if (AcWorkModeActions[i].rule_id == rule_id) return &AcWorkModeActions[i];",
                "   }",
                "   return NULL;",
                "}",
                "",
            ]
        )
    else:
        lines.extend(
            [
                "const AcWorkModeTransitionAction *AcModeTableTransitionAction(uint32_t rule_id)",
                "{",
                "   /* The mission work mode table declares no transition actions. */",
                "   (void)rule_id;",
                "   return NULL;",
                "}",
                "",
            ]
        )
    lines.extend(
        [
            "int AcModeTablesValidate(void)",
            "{",
            "   size_t i;",
            "   size_t j;",
            "   if (AC_MODE_WORK_MODE_COUNT == 0u || AC_MODE_DETERMINATION_COUNT == 0u ||",
            "       AC_MODE_GUIDANCE_COUNT == 0u || AC_MODE_CONTROL_PLAN_COUNT == 0u) return -1;",
            "   for (i = 0u; i < AC_MODE_WORK_MODE_COUNT; ++i) {",
            "      const AcWorkModeDefinition *work = &AcWorkModeDefinitions[i];",
            "      if (work->mode_id == 0u) return -2;",
            "      if (work->determination == NULL || work->guidance == NULL ||",
            "          work->control == NULL) return -3;",
            "      if (work->determination->mode_id != work->determination_mode_id ||",
            "          work->guidance->mode_id != work->guidance_mode_id ||",
            "          work->control->mode_id != work->control_plan_id) return -4;",
            "      if (work->transition_count > 0u && work->transitions == NULL) return -5;",
            "      for (j = 0u; j < work->transition_count; ++j) {",
            "         if (work->transitions[j].from_mode != work->mode_id) return -6;",
            "         if (AcModeTableFindWorkMode(work->transitions[j].to_mode) == NULL) return -7;",
            "      }",
            "   }",
            "   return 0;",
            "}",
            "",
            "const AcWorkModeDefinition *AcModeTableFindWorkMode(uint32_t work_mode_id)",
            "{",
            "   size_t i;",
            "   for (i = 0u; i < AC_MODE_WORK_MODE_COUNT; ++i) {",
            "      if (AcWorkModeDefinitions[i].mode_id == work_mode_id) return &AcWorkModeDefinitions[i];",
            "   }",
            "   return NULL;",
            "}",
            "",
            "uint32_t AcModePackControlWord(const AcControlPlan *plan)",
            "{",
            "   uint32_t word = UINT32_C(0);",
            "   if (plan == NULL) return UINT32_C(0);",
        ]
    )
    for field_name, macro_name in (
        ("magnetic_mode", "AC_CONTROL_PLAN_MAGNETIC_VALUE"),
        ("wheel_mode", "AC_CONTROL_PLAN_WHEEL_VALUE"),
        ("thruster_mode", "AC_CONTROL_PLAN_THRUSTER_VALUE"),
        ("primary_channel", "AC_CONTROL_PLAN_PRIMARY_VALUE"),
    ):
        field = control_fields[field_name]
        lines.append(
            f"   word |= ((uint32_t){macro_name}(plan) & UINT32_C({(1 << field['bit_width']) - 1})) "
            f"<< {field['offset']}u;"
        )
    lines.extend(
        [
            "   return word;",
            "}",
            "",
        ]
    )
    return "\n".join(lines)


def emit_bindings_header(validated: Dict[str, Any]) -> str:
    stage_names: List[str] = []
    for item in validated["stage_ownership"]:
        stage = item.get("stage") if isinstance(item, dict) else None
        if isinstance(stage, str) and stage not in stage_names:
            stage_names.append(stage)
    algorithm_ids = sorted(
        item["id"] for item in validated["selected_algorithms"]
    )
    lines = [
        "/* Generated by generate_mode_tables.py. Do not edit. */",
        "#ifndef AC_MODE_BINDINGS_GENERATED_H",
        "#define AC_MODE_BINDINGS_GENERATED_H",
        "",
        '#include "AcModeTables.generated.h"',
        "",
        "#include <stdint.h>",
        "",
        "typedef enum AcAlgorithmStageId {",
        "   AC_ALGORITHM_STAGE_INVALID = 0,",
    ]
    for index, stage in enumerate(stage_names, start=1):
        lines.append(
            f"   AC_ALGORITHM_STAGE_{stage.upper()} = {index},"
        )
    lines.extend(["}", "AcAlgorithmStageId;", ""])
    lines.append("typedef enum AcAlgorithmId {")
    lines.append("   AC_ALGORITHM_INVALID = 0,")
    for index, algorithm_id in enumerate(algorithm_ids, start=1):
        token = "".join(
            character if character.isalnum() else "_"
            for character in algorithm_id.upper()
        )
        lines.append(f"   AC_ALGORITHM_{token} = {index},")
    lines.extend(
        [
            "} AcAlgorithmId;",
            "",
            "typedef struct AcAlgorithmBinding {",
            "   AcAlgorithmStageId stage;",
            "   AcAlgorithmId algorithm;",
            "} AcAlgorithmBinding;",
            "",
            "int AcModeBindingsValidate(void);",
            "const AcAlgorithmBinding *AcAlgorithmBindingFind(",
            "   AcAlgorithmStageId stage_id, AcAlgorithmId algorithm_id);",
            "",
            "#endif /* AC_MODE_BINDINGS_GENERATED_H */",
            "",
        ]
    )
    return "\n".join(lines)


def emit_bindings_source(validated: Dict[str, Any]) -> str:
    stage_names: List[str] = []
    for item in validated["stage_ownership"]:
        stage = item.get("stage") if isinstance(item, dict) else None
        if isinstance(stage, str) and stage not in stage_names:
            stage_names.append(stage)
    for item in validated["selected_algorithms"]:
        stage = item["stage"]
        if stage not in stage_names:
            stage_names.append(stage)

    stage_ids = {name: index + 1 for index, name in enumerate(stage_names)}
    binding_by_stage: Dict[str, List[str]] = {name: [] for name in stage_names}
    for item in validated["selected_algorithms"]:
        if item["enabled"]:
            binding_by_stage[item["stage"]].append(item["id"])

    algorithm_ids = sorted(
        item["id"] for item in validated["selected_algorithms"]
    )
    algorithm_enums = {
        algorithm_id: "AC_ALGORITHM_" + "".join(
            character if character.isalnum() else "_"
            for character in algorithm_id.upper()
        )
        for algorithm_id in algorithm_ids
    }
    lines = [
        "/* Generated by generate_mode_tables.py. Do not edit. */",
        '#include "AcModeBindings.generated.h"',
        "",
        "#include <stddef.h>",
        "",
        "typedef struct AcModeBindingEntry {",
        "   AcAlgorithmStageId stage_id;",
        "   AcAlgorithmId algorithm_id;",
        "} AcModeBindingEntry;",
        "",
        "static const AcModeBindingEntry AcModeBindings[] = {",
    ]
    for stage in stage_names:
        for algorithm_id in sorted(set(binding_by_stage[stage])):
            lines.append(
                f"   {{ AC_ALGORITHM_STAGE_{stage.upper()}, "
                f"{algorithm_enums[algorithm_id]} }},"
            )
    lines.extend(
        [
            "};",
            "",
            "int AcModeBindingsValidate(void)",
            "{",
            "   return (sizeof(AcModeBindings) / sizeof(AcModeBindings[0]) > 0u) ? 0 : -1;",
            "}",
            "",
            "const AcAlgorithmBinding *AcAlgorithmBindingFind(",
            "   AcAlgorithmStageId stage_id, AcAlgorithmId algorithm_id)",
            "{",
            "   size_t i;",
            "   for (i = 0u; i < sizeof(AcModeBindings) / sizeof(AcModeBindings[0]); ++i) {",
            "      if (AcModeBindings[i].stage_id == stage_id &&",
            "          AcModeBindings[i].algorithm_id == algorithm_id)",
            "         return (const AcAlgorithmBinding *)&AcModeBindings[i];",
            "   }",
            "   return NULL;",
            "}",
            "",
        ]
    )
    return "\n".join(lines)


def _c_double(value: float) -> str:
    if value == 0.0:
        return "0.0"
    return format(value, ".17g")


TASK_EXTENSION_HOOKS = {
    "condition_producer": "mission",
    "mode_action": "mission",
}
IDENTIFIER_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")


def resolve_task_extensions(document: Any) -> List[Dict[str, str]]:
    """Validate the declared task extensions that need a runtime hook.

    Extensions whose kind is wired through a hook become an explicit call in
    the generated dispatch; everything else is invoked through algorithm
    bindings and only has to be well formed here.
    """
    if document is None:
        return []
    if not isinstance(document, list):
        raise GenerationError("task_extensions must be an array")
    resolved: List[Dict[str, str]] = []
    for index, item in enumerate(document):
        context = f"task_extensions[{index}]"
        if not isinstance(item, dict):
            raise GenerationError(f"{context} must be an object")
        kind = require_string(item, "kind", context)
        symbol = require_string(item, "symbol", context)
        if not IDENTIFIER_RE.match(symbol):
            raise GenerationError(f"{context}.symbol must be a C identifier")
        hook = TASK_EXTENSION_HOOKS.get(kind)
        if hook is None:
            continue
        resolved.append({
            "extension_id": require_string(item, "extension_id", context),
            "kind": kind,
            "hook": hook,
            "symbol": symbol,
            "path": item.get("source", {}).get("path", ""),
        })
    return resolved


def emit_task_extension_header(validated: Dict[str, Any]) -> str:
    extensions = validated["task_extensions"]
    lines = [
        "/* Generated by generate_mode_tables.py. Do not edit. */",
        "#ifndef AC_TASK_EXTENSIONS_GENERATED_H",
        "#define AC_TASK_EXTENSIONS_GENERATED_H",
        "",
        '#include "AcFswTypes.h"',
        "",
        f"#define AC_TASK_EXTENSION_COUNT {len(extensions)}u",
        "",
        "/* Declared task code invoked from the template's extension points, so a",
        " * mission never has to edit a template file to be wired in. */",
        "int AcTaskExtensionsMissionMode(AcFswContext *context);",
        "",
        "#endif /* AC_TASK_EXTENSIONS_GENERATED_H */",
        "",
    ]
    return "\n".join(lines)


def emit_task_extension_source(validated: Dict[str, Any]) -> str:
    extensions = [
        item for item in validated["task_extensions"] if item["hook"] == "mission"
    ]
    lines = [
        "/* Generated by generate_mode_tables.py. Do not edit. */",
        '#include "AcTaskExtensions.generated.h"',
        "",
        '#include "AcFswTypes.h"',
        "",
    ]
    for item in extensions:
        lines.append(
            f"/* {item['extension_id']} ({item['kind']}): {item['path']} */"
        )
        lines.append(f"extern int {item['symbol']}(AcFswContext *context);")
    if extensions:
        lines.append("")
    lines.extend([
        "int AcTaskExtensionsMissionMode(AcFswContext *context)",
        "{",
        "   if (context == NULL) return -1;",
    ])
    for item in extensions:
        lines.append(f"   if ({item['symbol']}(context) != 0) return -1;")
    lines.extend([
        "   return 0;",
        "}",
        "",
    ])
    return "\n".join(lines)


def emit_gate_header(validated: Dict[str, Any]) -> str:
    gates = validated["condition_gates"]["gates"]
    lines = [
        "/* Generated by generate_mode_tables.py. Do not edit. */",
        "#ifndef AC_CONDITION_GATES_GENERATED_H",
        "#define AC_CONDITION_GATES_GENERATED_H",
        "",
        '#include "AcConditionGates.h"',
        "",
        "#include <stddef.h>",
        "",
        f"#define AC_CONDITION_GATE_COUNT {len(gates)}u",
        "",
        "/* Condition bits owned by the gate table. A command gate uses the same",
        " * bit as its caller-owned predicate input; a latching command gate",
        " * consumes that pulse when it latches. Ground interfaces and tests can",
        " * name the bit through these macros. */",
    ]
    for gate in gates:
        lines.append(
            f"#define AC_CONDITION_GATE_BIT_{gate['name'].upper()} {gate['bit']}u"
        )
    lines.extend(["", "#endif /* AC_CONDITION_GATES_GENERATED_H */", ""])
    return "\n".join(lines)


def emit_gate_source(validated: Dict[str, Any]) -> str:
    gates = validated["condition_gates"]["gates"]
    lines = [
        "/* Generated by generate_mode_tables.py. Do not edit. */",
        '#include "AcConditionGates.generated.h"',
        "",
        '#include "AcFswTypes.h"',
        "",
        "/* Every decision below comes from the mission gate program: which signal",
        " * a clause reads, its comparator and threshold, the validity tokens it",
        " * requires, dwell, latch and composition. AcConditionGates.c only",
        " * interprets this table. */",
        "",
    ]
    for index, gate in enumerate(gates):
        prefix = f"AcGate{index}"
        for group in ("all_of", "any_of", "none_of"):
            clauses = gate[group]
            if not clauses:
                continue
            lines.append(f"static const AcConditionClause {prefix}_{group}[] = {{")
            for clause in clauses:
                lines.append(
                    "   { %du, AC_CONDITION_COMPARATOR_%s, 0u, %s },"
                    % (
                        clause["signal"],
                        GATE_COMPARATORS[clause["comparator"]].upper(),
                        _c_double(clause["threshold"]),
                    )
                )
            lines.extend(["};", ""])
        for group in ("validity", "requires_all", "requires_any"):
            entries = gate[group]
            if not entries:
                continue
            lines.append(
                f"static const uint16_t {prefix}_{group}[] = {{ "
                + ", ".join(f"{value}u" for value in entries)
                + " };"
            )
        if any(gate[group] for group in ("validity", "requires_all", "requires_any")):
            lines.append("")
    if not gates:
        lines.extend([
            "const AcConditionGate *AcConditionGateTable(size_t *count)",
            "{",
            "   if (count != NULL) *count = 0u;",
            "   return NULL;",
            "}",
            "",
        ])
        return "\n".join(lines)
    lines.append("static const AcConditionGate AcConditionGates[] = {")
    for index, gate in enumerate(gates):
        prefix = f"AcGate{index}"
        lines.append("   {")
        lines.append(f"      .name = {c_string(gate['name'])},")
        lines.append(f"      .detail = {c_string(gate['detail'])},")
        for group in ("all_of", "any_of", "none_of"):
            if gate[group]:
                lines.append(f"      .{group} = {prefix}_{group},")
        for group in ("validity", "requires_all", "requires_any"):
            if gate[group]:
                lines.append(f"      .{group} = {prefix}_{group},")
        lines.append(f"      .seconds = {_c_double(gate['seconds'])},")
        lines.append(f"      .dwell_s = {_c_double(gate['dwell_s'])},")
        if gate["forbidden_faults"]:
            lines.append(
                "      .forbidden_fault_mask = "
                + " | ".join(gate["forbidden_faults"])
                + ","
            )
        if gate["mode_id"]:
            lines.append(f"      .mode_id = {gate['mode_id']},")
        if gate["match_destination"]:
            lines.append(f"      .match_destination = {gate['match_destination']},")
        for group in ("all_of", "any_of", "none_of", "validity", "requires_all", "requires_any"):
            if gate[group]:
                lines.append(f"      .{group}_count = {len(gate[group])}u,")
        lines.append(f"      .bit = {gate['bit']}u,")
        lines.append(f"      .primitive = AC_CONDITION_PRIMITIVE_{GATE_PRIMITIVES[gate['primitive']].upper()},")
        lines.append(f"      .latch = {gate['latch']}u,")
        lines.append(f"      .reset_on_violation = {gate['reset_on_violation']}u,")
        lines.append(f"      .required_ready = {gate['required_ready']}u,")
        lines.append(f"      .flag = {gate['flag']}u,")
        lines.append("   },")
    lines.extend([
        "};",
        "",
        "const AcConditionGate *AcConditionGateTable(size_t *count)",
        "{",
        f"   if (count != NULL) *count = {len(gates)}u;",
        "   return AcConditionGates;",
        "}",
        "",
    ])
    return "\n".join(lines)


def generated_files(
    validated: Dict[str, Any],
    mode_hash: str,
    selection_hash: str,
    parameter_hash: str,
) -> Dict[Path, str]:
    return {
        Path("include/AcModeTables.generated.h"): emit_header(
            validated, mode_hash, selection_hash, parameter_hash
        ),
        Path("src/AcModeTables.generated.c"): emit_source(validated),
        Path("include/AcModeBindings.generated.h"): emit_bindings_header(validated),
        Path("src/AcModeBindings.generated.c"): emit_bindings_source(validated),
        Path("include/AcConditionGates.generated.h"): emit_gate_header(validated),
        Path("src/AcConditionGates.generated.c"): emit_gate_source(validated),
        Path("include/AcTaskExtensions.generated.h"): emit_task_extension_header(validated),
        Path("src/AcTaskExtensions.generated.c"): emit_task_extension_source(validated),
    }


def write_or_check(out_root: Path, files: Dict[Path, str], check: bool) -> None:
    for relative, content in files.items():
        path = out_root / relative
        if check:
            try:
                existing = path.read_text(encoding="utf-8")
            except FileNotFoundError as exc:
                raise GenerationError(f"Generated file is missing: {path}") from exc
            if existing != content:
                raise GenerationError(f"Generated file is stale: {path}")
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8", newline="\n")


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv)
    work_mode_path = Path(args.work_mode_table).resolve()
    call_table_path = Path(args.algorithm_call_table).resolve()
    parameter_path = Path(args.algorithm_parameters).resolve()
    out_root = Path(args.out_root).resolve()
    corelib_root = Path(args.corelib_root).resolve()
    catalog_path = (
        Path(args.catalog).resolve()
        if args.catalog
        else corelib_root / "algorithm_catalog.json"
    )
    selection_relative = Path("config/task_algorithm_selection.generated.json")
    try:
        work_mode_table = load_json(work_mode_path)
        call_table = load_json(call_table_path)
        catalog_document = load_json(catalog_path)
        algorithm_parameters = load_json(parameter_path)
        mode_config = dict(work_mode_table)
        mode_config["schema_version"] = "ac_mode_architecture/1.0"
        mode_config["determination_modes"] = call_table.get("determination_modes", [])
        mode_config["guidance_modes"] = call_table.get("guidance_modes", [])
        mode_config["control_plans"] = call_table.get("control_plans", [])
        algorithm_selection = build_algorithm_selection(
            call_table, catalog_document, corelib_root, catalog_path
        )
        validated = validate_config(
            mode_config,
            work_mode_path,
            algorithm_selection,
            call_table_path,
            algorithm_parameters,
            parameter_path,
        )
        mode_hash = sha256_bytes(
            work_mode_path.read_bytes() + call_table_path.read_bytes()
        )
        selection_hash = sha256_bytes(json_text(algorithm_selection).encode("utf-8"))
        parameter_hash = sha256_file(parameter_path)
        files = generated_files(
            validated, mode_hash, selection_hash, parameter_hash
        )
        files[selection_relative] = json_text(algorithm_selection)
        write_or_check(out_root, files, args.check)
    except GenerationError as exc:
        print(f"{TOOL_NAME}: {exc}", file=sys.stderr)
        return 1
    action = "Verified" if args.check else "Generated"
    for relative in sorted(files, key=lambda item: item.as_posix()):
        print(f"{action} {out_root / relative}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
