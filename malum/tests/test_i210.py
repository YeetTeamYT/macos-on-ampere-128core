# SPDX-License-Identifier: MIT
"""The I210's config space as Apple's driver sees it (malum-kext/i210_pci.hpp), on a model of the card."""
import subprocess
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

TESTS = Path(__file__).resolve().parent


class TestI210(unittest.TestCase):
    def test_config_space(self) -> None:
        with TemporaryDirectory() as td:
            exe = f"{td}/config"
            subprocess.run(["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", f"-I{TESTS.parent / 'malum-kext'}",
                            "-fsanitize=address,undefined", str(TESTS / "i210_pci_test.cpp"), "-o", exe], check=True)
            r = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual((r.returncode, r.stdout), (0, "PASS\n"), r.stderr)


if __name__ == "__main__":
    unittest.main()
