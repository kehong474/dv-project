#!/usr/bin/env python3
"""Generate the task telemetry column contract and generic writer."""

from __future__ import annotations

import argparse
import json
import re
from pathlib import Path


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime-plan", required=True, type=Path)
    parser.add_argument("--out-root", required=True, type=Path)
    parser.add_argument("--check", action="store_true")
    return parser.parse_args()


def identifier(name: str) -> str:
    value = re.sub(r"[^A-Za-z0-9]+", "_", name).strip("_").upper()
    if not value or value[0].isdigit():
        value = f"SIGNAL_{value}"
    return value


# Columns the v2 runtime publishes for mode-transition events. These are
# fixed by the writer, not mission data, so they are authoritative here.
MODE_EVENT_COLUMNS = ("TimeSec", "Entered", "EnteredModeId", "RuleId", "TransitionCause")


def render_publisher_catalog(
    runtime_plan: dict,
    telemetry_contract: dict,
) -> dict:
    """Describe what each evidence publisher can actually produce.

    ``authoritative`` columns come from the generated telemetry contract or a
    fixed writer definition; ``declared`` columns are only known because a
    verification binding used them. A verification plan may only reference
    authoritative columns, which is what stops a plan from inventing telemetry
    that no publisher emits.
    """
    declared: dict[str, set[str]] = {}
    for binding in runtime_plan.get("verification_bindings") or []:
        if not isinstance(binding, dict):
            continue
        for field in binding.get("field_bindings") or []:
            if not isinstance(field, dict):
                continue
            artifact_id = field.get("artifact_id")
            column = field.get("column")
            if isinstance(artifact_id, str) and artifact_id and isinstance(column, str) and column:
                declared.setdefault(artifact_id, set()).add(column)

    publishers: dict[str, dict] = {
        "task_telemetry": {
            "artifact_id": "task_telemetry",
            "producer": "",
            "column_source": "authoritative",
            "columns": list(telemetry_contract["columns"]),
        },
        "mode_events": {
            "artifact_id": "mode_events",
            "producer": "",
            "column_source": "authoritative",
            "columns": list(MODE_EVENT_COLUMNS),
        },
    }
    for artifact in runtime_plan.get("evidence_artifacts") or []:
        if not isinstance(artifact, dict):
            continue
        artifact_id = artifact.get("artifact_id")
        if not isinstance(artifact_id, str) or not artifact_id:
            continue
        entry = publishers.setdefault(
            artifact_id,
            {
                "artifact_id": artifact_id,
                "producer": "",
                "column_source": "declared",
                "columns": sorted(declared.get(artifact_id, set())),
            },
        )
        entry["producer"] = artifact.get("producer", "")
    for artifact_id, columns in declared.items():
        publishers.setdefault(
            artifact_id,
            {
                "artifact_id": artifact_id,
                "producer": "",
                "column_source": "declared",
                "columns": sorted(columns),
            },
        )

    # Bindings that used a column the authoritative set does not contain are a
    # producer/consumer mismatch. Record them instead of silently widening the
    # catalog so a --check run can surface the drift.
    for artifact_id, entry in publishers.items():
        if entry["column_source"] != "authoritative":
            continue
        authoritative = set(entry["columns"])
        unresolved = sorted(declared.get(artifact_id, set()) - authoritative)
        if unresolved:
            entry["unresolved_declared_columns"] = unresolved

    return {
        "schema_version": "gnc_publisher_catalog/1.0",
        "generated_from_runtime_plan_sha256": telemetry_contract.get(
            "generated_from_runtime_plan_sha256", ""
        ),
        "publishers": [
            publishers[artifact_id] for artifact_id in sorted(publishers)
        ],
    }


def render(runtime_plan: dict) -> dict[Path, bytes]:
    signals = runtime_plan.get("signals", [])
    if not isinstance(signals, list):
        raise ValueError("runtime plan signals must be an array")
    normalized = []
    for index, item in enumerate(signals):
        if not isinstance(item, dict):
            raise ValueError(f"signal {index} must be an object")
        name = item.get("name")
        unit = item.get("unit")
        if not isinstance(name, str) or not name:
            raise ValueError(f"signal {index} has no name")
        if not isinstance(unit, str) or not unit:
            raise ValueError(f"signal {name} has no unit")
        normalized.append({
            "index": index,
            "id": item.get("id", index),
            "name": name,
            "column": name.replace(",", "_").replace('"', ""),
            "unit": unit,
            "producer": item.get("producer", "task"),
            "published_by": item.get("published_by", ""),
            "evidence_layer": item.get(
                "evidence_layer",
                "measurement" if item.get("producer") == "builtin" else "derived",
            ),
        })
    contract = {
        "schema_version": "gnc_task_telemetry_contract/1.0",
        "generated_from_runtime_plan_sha256": __import__("hashlib").sha256(
            json.dumps(
                runtime_plan, sort_keys=True, separators=(",", ":")
            ).encode("utf-8")
        ).hexdigest(),
        "signals": normalized,
        "columns": ["Time", "ModeId", *(item["column"] for item in normalized)],
    }
    lines = [
        "#ifndef AC_TASK_TELEMETRY_GENERATED_H",
        "#define AC_TASK_TELEMETRY_GENERATED_H",
        "",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "#include <stdio.h>",
        "",
        f"#define AC_TASK_TELEMETRY_SIGNAL_COUNT {len(normalized)}u",
        "",
        "enum AcTaskTelemetrySignal {",
    ]
    if normalized:
        for item in normalized:
            lines.append(
                f"   AC_TASK_TELEMETRY_{identifier(item['name'])} = {item['index']},"
            )
    else:
        lines.append("   AC_TASK_TELEMETRY_EMPTY = 0,")
    lines.extend([
        "};",
        "",
        "void AcTaskTelemetryWriteHeader(FILE *file);",
        "void AcTaskTelemetryWriteRow(",
        "   FILE *file,",
        "   double time_j2000_s,",
        "   uint32_t work_mode_id,",
        "   const double *values,",
        "   size_t value_count);",
        "",
        "#endif /* AC_TASK_TELEMETRY_GENERATED_H */",
        "",
    ])
    c_lines = [
        '#include "AcTaskTelemetry.generated.h"',
        "",
        "void AcTaskTelemetryWriteHeader(FILE *file)",
        "{",
        "   size_t index;",
        '   if (file == NULL) return;',
        '   fputs("Time,ModeId", file);',
    ]
    for item in normalized:
        column = item["column"]
        c_lines.append(f'   fputs(",{column}", file);')
    c_lines.extend([
        '   fputc(\'\\n\', file);',
        "   (void)index;",
        "}",
        "",
        "void AcTaskTelemetryWriteRow(",
        "   FILE *file,",
        "   double time_j2000_s,",
        "   uint32_t work_mode_id,",
        "   const double *values,",
        "   size_t value_count)",
        "{",
        "   size_t index;",
        "   if (file == NULL) return;",
        '   fprintf(file, "%.17g,%u", time_j2000_s, (unsigned)work_mode_id);',
        "   for (index = 0u; index < AC_TASK_TELEMETRY_SIGNAL_COUNT; ++index)",
        "   {",
        "      const double value =",
        "         values != NULL && index < value_count ? values[index] : 0.0;",
        '      fprintf(file, ",%.17g", value);',
        "   }",
        '   fputc(\'\\n\', file);',
        "}",
        "",
    ])
    return {
        Path("config/task_telemetry_contract.generated.json"):
            (json.dumps(contract, indent=2, sort_keys=True) + "\n").encode("utf-8"),
        Path("contracts/publisher_catalog.json"):
            (
                json.dumps(
                    render_publisher_catalog(runtime_plan, contract),
                    indent=2,
                    sort_keys=True,
                )
                + "\n"
            ).encode("utf-8"),
        Path("include/AcTaskTelemetry.generated.h"):
            "\n".join(lines).encode("utf-8"),
        Path("src/AcTaskTelemetry.generated.c"):
            "\n".join(c_lines).encode("utf-8"),
    }


def main() -> int:
    args = parse_args()
    runtime_plan = json.loads(args.runtime_plan.read_text(encoding="utf-8"))
    outputs = render(runtime_plan)
    signal_count = len(runtime_plan.get("signals", []))
    stale = []
    for relative, payload in outputs.items():
        target = args.out_root / relative
        if args.check:
            if not target.is_file() or target.read_bytes() != payload:
                stale.append(relative.as_posix())
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(payload)
    if stale:
        raise SystemExit("Generated telemetry contract is stale: " + ", ".join(stale))
    print(json.dumps({
        "status": "passed",
        "signal_count": signal_count,
    }, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
