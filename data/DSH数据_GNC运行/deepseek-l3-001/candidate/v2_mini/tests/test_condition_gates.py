"""End-to-end acceptance for the declarative transition gates.

The workflow fixture declares a twelve-mode mission with an OR gate and a
sensor-degradation path. This test drives it through the real generator and the
real C evaluator, so the accepted shape is what a mission actually ships.
"""
from __future__ import annotations

import importlib.util
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any, Dict, List


ROOT = Path(__file__).resolve().parents[1]
REPO_ROOT = ROOT.parent
TOOLS = ROOT / "tools"
COMMON = REPO_ROOT / "gnc_skills/skills/common/scripts"
FIXTURE = (
    REPO_ROOT
    / "gnc_skills/tests/fixtures/transition_gates/fixture_a_12modes.json"
)
for path in (str(TOOLS), str(COMMON)):
    if path not in sys.path:
        sys.path.insert(0, path)

import transition_gates as TG  # noqa: E402


def load_tool(name: str):
    path = TOOLS / f"{name}.py"
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Cannot load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


GENERATOR = load_tool("generate_mode_tables")


def workflow_program() -> Dict[str, Any]:
    document = json.loads(FIXTURE.read_text(encoding="utf-8"))
    manifest = json.loads(
        (ROOT / "TEMPLATE_MANIFEST.json").read_text(encoding="utf-8")
    )
    # The mission declares its own signals; the template publishes the rest.
    return TG.validate_program(
        document["gates"],
        document["transitions"],
        signals=[*manifest["default_signals"], *document["signals"]],
    )


def gate_metrics(gates: List[Dict[str, Any]]) -> List[str]:
    names: List[str] = []
    for gate in gates:
        for group in ("all_of", "any_of", "none_of"):
            for clause in gate[group]:
                if clause["metric"] not in names:
                    names.append(clause["metric"])
        for token in gate["validity"]:
            signal = f"{token}_valid"
            if signal not in names:
                names.append(signal)
    return names


def gate_policy_values(gates: List[Dict[str, Any]]) -> Dict[str, Any]:
    policy: Dict[str, Any] = {}
    for gate in gates:
        for group in ("all_of", "any_of", "none_of"):
            for clause in gate[group]:
                if clause["policy"]:
                    policy.setdefault(clause["policy"], 3.0)
        if isinstance(gate["dwell_s"], str):
            policy.setdefault(gate["dwell_s"], 30.0)
        seconds = gate["params"].get("seconds")
        if isinstance(seconds, str):
            policy.setdefault(seconds, 90.0)
    nested: Dict[str, Any] = {}
    for path, value in policy.items():
        node = nested
        parts = path.split(".")
        for part in parts[:-1]:
            node = node.setdefault(part, {})
        node[parts[-1]] = value
    return nested


def mission_sections(program: Dict[str, Any]):
    gates = list(TG.compile_gate_table(program))
    manifest = json.loads(
        (ROOT / "TEMPLATE_MANIFEST.json").read_text(encoding="utf-8")
    )
    signals = [
        {
            "id": item["id"],
            "name": item["name"],
            "unit": item["unit"],
            "source": "runtime_signal",
        }
        for item in manifest["default_signals"]
    ]
    known = {item["name"] for item in signals}
    next_id = max(item["id"] for item in signals) + 1
    declared = json.loads(FIXTURE.read_text(encoding="utf-8"))["signals"]
    for item in declared:
        signals.append({
            "id": next_id,
            "name": item["name"],
            "unit": item["unit"],
            "source": "task_signal",
        })
        known.add(item["name"])
        next_id += 1
    primitives = [gate for gate in gates if gate["kind"] == "primitive"]
    for metric in gate_metrics(primitives):
        if metric in known:
            continue
        unit = TG.METRICS.get(metric, {}).get("unit", "1")
        signals.append({
            "id": next_id,
            "name": metric,
            "unit": unit,
            "source": "task_signal",
        })
        known.add(metric)
        next_id += 1
    condition_bits = {gate["name"]: gate["bit"] for gate in gates}
    task_policy = gate_policy_values(primitives)
    condition_gates = {
        "schema_version": TG.PROGRAM_SCHEMA_VERSION,
        "gates": gates,
    }
    return signals, condition_bits, task_policy, condition_gates


class ConditionGateTests(unittest.TestCase):
    def test_catalogue_matches_the_workflow_contract(self):
        header = (ROOT / "include/AcConditionGates.h").read_text(encoding="utf-8")
        for enum_name, catalogue in (
            ("AcConditionPrimitive", GENERATOR.GATE_PRIMITIVES),
            ("AcConditionComparator", GENERATOR.GATE_COMPARATORS),
            ("AcConditionFlag", GENERATOR.GATE_FLAGS),
        ):
            body = header.split(f"typedef enum {enum_name} {{", 1)[1]
            body = body.split("}", 1)[0]
            values = [
                line.split("=")[0].strip()
                for line in body.splitlines()
                if "=" in line
            ]
            self.assertEqual(len(values) - 1, len(catalogue), enum_name)
        self.assertEqual(tuple(TG.PRIMITIVES), GENERATOR.GATE_PRIMITIVES)
        self.assertEqual(tuple(TG.COMPARATORS), GENERATOR.GATE_COMPARATORS)
        self.assertEqual(tuple(TG.FLAGS), GENERATOR.GATE_FLAGS)
        self.assertEqual(
            tuple(TG.VALIDITY_TOKENS), GENERATOR.GATE_VALIDITY_TOKENS
        )
        self.assertEqual(
            tuple(sorted(TG.FAULT_NAMES)), tuple(sorted(GENERATOR.GATE_FAULT_ENUMS))
        )

    def write_mission_config(self, directory: Path) -> Path:
        program = workflow_program()
        signals, condition_bits, task_policy, condition_gates = mission_sections(
            program
        )
        template = json.loads(
            (ROOT / "config/work_mode_table.json").read_text(encoding="utf-8")
        )
        for name, bit in condition_bits.items():
            template["condition_bits"].setdefault(name, bit)
        template["signals"] = signals
        template["task_policy"] = {**template["task_policy"], **task_policy}
        template["condition_gates"] = condition_gates
        work_mode_table = directory / "work_mode_table.json"
        work_mode_table.write_text(
            json.dumps(template, indent=1) + "\n", encoding="utf-8"
        )
        header = directory / "GateTestSignals.h"
        header.write_text(
            "\n".join(
                [
                    "/* Generated by test_condition_gates.py. Do not edit. */",
                    "#ifndef GATE_TEST_SIGNALS_H",
                    "#define GATE_TEST_SIGNALS_H",
                    "",
                ]
                + [
                    f"#define GT_SIG_{item['name'].upper()} {item['id']}u"
                    for item in signals
                ]
                + ["", "#endif /* GATE_TEST_SIGNALS_H */", ""]
            ),
            encoding="utf-8",
        )
        return work_mode_table

    def run_generator(self, directory: Path, work_mode_table: Path, *extra: str):
        directory.mkdir(parents=True, exist_ok=True)
        return subprocess.run(
            [
                sys.executable,
                str(TOOLS / "generate_mode_tables.py"),
                "--work-mode-table",
                str(work_mode_table),
                "--algorithm-call-table",
                str(ROOT / "config/algorithm_call_table.json"),
                "--algorithm-parameters",
                str(ROOT / "config/algorithm_parameters.json"),
                "--corelib-root",
                str(REPO_ROOT / "GNC_Corelib"),
                "--out-root",
                str(directory),
                *extra,
            ],
            capture_output=True,
            text=True,
        )

    def test_generated_table_matches_the_declared_program(self):
        with tempfile.TemporaryDirectory(prefix="gate_gen_") as tmp:
            directory = Path(tmp)
            work_mode_table = self.write_mission_config(directory)
            result = self.run_generator(directory, work_mode_table)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            generated = (
                directory / "src/AcConditionGates.generated.c"
            ).read_text(encoding="utf-8")
            for name in (
                "rate_good_dwell",
                "sun_or_star_fallback",
                "sensor_degraded",
                "manual_recovery_authorized",
                "mission_extension_pulse",
            ):
                self.assertIn(f'"{name}"', generated)
            program = workflow_program()
            bits = {gate["name"]: gate["bit"] for gate in program["gates"]}
            header = (
                directory / "include/AcConditionGates.generated.h"
            ).read_text(encoding="utf-8")
            self.assertIn(
                "#define AC_CONDITION_GATE_BIT_SENSOR_DEGRADED "
                f"{bits['sensor_degraded']}u",
                header,
            )
            # The mission declares the recovery gate after the gate that
            # references it; the emitted table is sorted by dependency so the
            # evaluator can read referenced bits in a single pass.
            self.assertLess(
                generated.index('"cmd_recovery"'),
                generated.index('"manual_recovery_authorized"'),
            )
            checked = self.run_generator(directory, work_mode_table, "--check")
            self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)

    def test_misspelled_declarations_are_rejected(self):
        cases = {
            "unknown_metric": lambda doc: doc["condition_gates"]["gates"][0][
                "all_of"
            ][0].update({"metric": "not_a_signal"}),
            "bit_mismatch": lambda doc: doc["condition_gates"]["gates"][0].update(
                {"bit": 30}
            ),
            "unknown_validity": lambda doc: doc["condition_gates"]["gates"][0].update(
                {"validity": ["magnetic_field"]}
            ),
            "unknown_reference": lambda doc: doc["condition_gates"]["gates"][0].update(
                {"requires_all": ["not_a_gate"]}
            ),
            "dependency_cycle": lambda doc: (
                doc["condition_gates"]["gates"][0].update(
                    {"requires_all": ["wheel_ready_dwell"]}
                ),
                doc["condition_gates"]["gates"][1].update(
                    {"requires_all": ["rate_good_dwell"]}
                ),
            ),
            "unknown_policy": lambda doc: doc["condition_gates"]["gates"][0][
                "all_of"
            ][0].update({"policy": "condition.not_declared"}),
        }
        for name, mutate in cases.items():
            with self.subTest(case=name):
                with tempfile.TemporaryDirectory(prefix="gate_bad_") as tmp:
                    directory = Path(tmp)
                    work_mode_table = self.write_mission_config(directory)
                    document = json.loads(work_mode_table.read_text())
                    mutate(document)
                    work_mode_table.write_text(json.dumps(document, indent=1))
                    result = self.run_generator(directory, work_mode_table)
                    self.assertEqual(result.returncode, 1, name)
                    self.assertIn("generate_mode_tables.py:", result.stderr)

    def test_signal_id_must_be_declared(self):
        with tempfile.TemporaryDirectory(prefix="gate_bad_sig_") as tmp:
            directory = Path(tmp)
            work_mode_table = self.write_mission_config(directory)
            document = json.loads(work_mode_table.read_text())
            document["signals"] = [
                item
                for item in document["signals"]
                if item["name"] != "attitude_error_arcmin"
            ]
            work_mode_table.write_text(json.dumps(document, indent=1))
            result = self.run_generator(directory, work_mode_table)
            self.assertEqual(result.returncode, 1)
            self.assertIn("attitude_error_arcmin", result.stderr)

    def test_template_without_gates_still_generates_its_committed_files(self):
        with tempfile.TemporaryDirectory(prefix="gate_legacy_") as tmp:
            directory = Path(tmp)
            second = Path(tmp) / "second"
            second.mkdir()
            for out in (directory, second):
                result = self.run_generator(
                    out, ROOT / "config/work_mode_table.json"
                )
                self.assertEqual(
                    result.returncode, 0, result.stdout + result.stderr
                )
            # Regeneration is deterministic and leaves the gate/extension
            # artifacts of a mission without gates in the committed shape.
            for relative in (
                "include/AcModeTables.generated.h",
                "src/AcModeTables.generated.c",
                "include/AcConditionGates.generated.h",
                "src/AcConditionGates.generated.c",
                "include/AcTaskExtensions.generated.h",
                "src/AcTaskExtensions.generated.c",
            ):
                self.assertEqual(
                    (directory / relative).read_text(encoding="utf-8"),
                    (second / relative).read_text(encoding="utf-8"),
                    relative,
                )
            for relative in (
                "include/AcConditionGates.generated.h",
                "src/AcConditionGates.generated.c",
                "include/AcTaskExtensions.generated.h",
                "src/AcTaskExtensions.generated.c",
            ):
                self.assertEqual(
                    (directory / relative).read_text(encoding="utf-8"),
                    (ROOT / relative).read_text(encoding="utf-8"),
                    relative,
                )
            empty = (directory / "src/AcConditionGates.generated.c").read_text()
            self.assertIn("*count = 0u;", empty)

    @unittest.skipUnless(
        shutil.which("gcc") or shutil.which("cc"),
        "C compiler required for the gate evaluator",
    )
    def test_generated_table_drives_the_runtime_evaluator(self):
        compiler = shutil.which(os.environ.get("CC", "gcc")) or shutil.which("cc")
        with tempfile.TemporaryDirectory(prefix="gate_c_") as tmp:
            directory = Path(tmp)
            work_mode_table = self.write_mission_config(directory)
            result = self.run_generator(directory, work_mode_table)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            executable = directory / "gate_runtime"
            compile_result = subprocess.run(
                [
                    compiler,
                    "-std=c99",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-I",
                    str(directory),
                    "-I",
                    str(directory / "include"),
                    "-I",
                    str(ROOT / "include"),
                    "-I",
                    str(ROOT / "TaskAlgorithms/include"),
                    "-I",
                    str(REPO_ROOT / "GNC_Corelib/include"),
                    str(ROOT / "tests/test_condition_gate_runtime.c"),
                    str(directory / "src/AcConditionGates.generated.c"),
                    str(ROOT / "src/AcConditionGates.c"),
                    "-lm",
                    "-o",
                    str(executable),
                ],
                capture_output=True,
                text=True,
            )
            self.assertEqual(
                compile_result.returncode,
                0,
                compile_result.stdout + compile_result.stderr,
            )
            run_result = subprocess.run(
                [str(executable)], capture_output=True, text=True
            )
            self.assertEqual(run_result.returncode, 0, run_result.stderr)


if __name__ == "__main__":
    unittest.main()
