"""Compile and execute the production bridge/math implementation."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

class PlatformContractTest(unittest.TestCase):
    def test_production_c(self):
        compiler = shutil.which(os.environ.get("CC", "gcc"))
        self.assertIsNotNone(compiler, "C compiler required for platform regression")
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "platform_contract"
            subprocess.run([compiler, "-std=c99", "-Wall", "-Wextra", "-Werror",
                            "-I", str(ROOT / "include"),
                            str(ROOT / "tests/test_platform_contract.c"),
                            str(ROOT / "src/AcPlatformEphemeris.c"),
                            str(ROOT / "src/AcFswMath.c"), "-lm", "-o", str(executable)], check=True)
            subprocess.run([str(executable)], check=True)
