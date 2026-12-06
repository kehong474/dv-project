"""Small behavior contracts for the three-mode Agent learning template."""
from __future__ import annotations

import importlib.util
import json
import sys
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / "tools"
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

from run_reference_case import default_executable  # noqa: E402
CORELIB = ROOT.parent / "GNC_Corelib"


def load_tool(name: str):
    path = TOOLS / f"{name}.py"
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Cannot load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


GENERATOR = load_tool("generate_mode_tables")


class MiniConfigTests(unittest.TestCase):
    def test_reference_runner_uses_linux_executable(self):
        self.assertEqual(default_executable().name, "42")
        self.assertTrue((ROOT / "reference/InOut/Inp_Sim.txt").is_file())

    def test_only_three_work_modes_are_active(self) -> None:
        work = json.loads((ROOT / "config/work_mode_table.json").read_text())
        call = json.loads((ROOT / "config/algorithm_call_table.json").read_text())
        parameters = json.loads(
            (ROOT / "config/algorithm_parameters.json").read_text()
        )
        composed = dict(work)
        composed["schema_version"] = "ac_mode_architecture/1.0"
        composed["determination_modes"] = call["determination_modes"]
        composed["guidance_modes"] = call["guidance_modes"]
        composed["control_plans"] = call["control_plans"]
        selection = GENERATOR.build_algorithm_selection(
            call,
            json.loads((CORELIB / "algorithm_catalog.json").read_text()),
            CORELIB,
            CORELIB / "algorithm_catalog.json",
        )
        self.assertEqual(selection["corelib_root_hint"], "GNC_Corelib")
        self.assertFalse(Path(selection["corelib_root_hint"]).is_absolute())
        validated = GENERATOR.validate_config(
            composed,
            ROOT / "config/work_mode_table.json",
            selection,
            ROOT / "config/algorithm_call_table.json",
            parameters,
            ROOT / "config/algorithm_parameters.json",
        )
        self.assertEqual(3, len(validated["work_modes"]))
        self.assertEqual(
            ["detumble", "sun_pointing", "safe"],
            [item["node_id"] for item in validated["work_modes"]],
        )
        self.assertEqual(5, len(validated["transitions"]))
        self.assertEqual(2, len(validated["determination_modes"]))
        self.assertEqual(2, len(validated["guidance_modes"]))
        self.assertEqual(3, len(validated["control_plans"]))
        selected = {
            item["id"]: item for item in selection["selected_algorithms"]
        }
        self.assertEqual(
            "gnc_ad_doublevectordetermine_step",
            selected["AD_DoubleVectorDetermine"]["step_symbol"],
        )
        self.assertEqual(
            "gnc_ac_wheel_pd_step",
            selected["AC_Wheel_PD"]["step_symbol"],
        )

    def test_active_control_plans_are_magnetic_and_wheel_only(self) -> None:
        work = json.loads((ROOT / "config/work_mode_table.json").read_text())
        call = json.loads((ROOT / "config/algorithm_call_table.json").read_text())
        plans = {item["id"]: item for item in call["control_plans"]}
        self.assertEqual(0, plans[1]["wheel_mode"])
        self.assertEqual(2, plans[1]["magnetic_mode"])
        self.assertEqual(2, plans[2]["wheel_mode"])
        self.assertEqual(0, plans[2]["magnetic_mode"])
        self.assertEqual(1, plans[3]["magnetic_mode"])
        self.assertNotIn("AcMomentumUnloadManager",
                         [overlay for item in plans.values()
                          for overlay in item.get("overlays", [])])
        self.assertEqual(1, work["initial_work_mode_id"])
        self.assertEqual(3, work["safe_work_mode_id"])

    def test_template_control_path_has_no_task_specific_mode_ids(self) -> None:
        source = (ROOT / "src/AcControlCalc.c").read_text(encoding="utf-8")
        self.assertNotIn("ApplyAxisDamping", source)
        self.assertNotIn("AcModeTableFindWorkMode(6u)", source)
        self.assertNotIn("AcModeTableFindWorkMode(7u)", source)


if __name__ == "__main__":
    unittest.main()
