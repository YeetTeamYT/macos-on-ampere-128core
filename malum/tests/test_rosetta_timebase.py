# SPDX-License-Identifier: MIT
"""rosetta_timebase.h on synthetic pages, and inject_el1_shim.py --rosetta-timebase's kernel hook."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

XLATE = Path(__file__).resolve().parents[1] / "malum-xlate"
SOURCE = Path(__file__).with_suffix(".c")
sys.path.insert(0, str(XLATE))

import inject_el1_shim as ij  # noqa: E402


class TestRosettaTimebase(unittest.TestCase):
    @unittest.skipUnless(shutil.which("cc"), "no host C compiler")
    def test_pages(self):
        with tempfile.TemporaryDirectory() as td:
            exe = Path(td) / "t"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2", "-I", str(XLATE), str(SOURCE),
                            "-o", str(exe)], check=True)
            out = subprocess.run([str(exe)], capture_output=True, text=True)
        self.assertEqual(out.returncode, 0, out.stdout + out.stderr)

    @unittest.skipUnless(shutil.which("aarch64-linux-gnu-gcc"), "no cross compiler")
    def test_hook(self):
        with tempfile.TemporaryDirectory() as td:
            plain, plain_syms = ij.compile_shim(Path(td))
            shim, syms = ij.compile_shim(Path(td), ij.ROSETTA_TIMEBASE_FLAGS)
        self.assertNotIn("rosetta_cs_exit", plain_syms)
        word = lambda va: struct.unpack_from("<I", shim, va - ij.SHIM_VA)[0]  # noqa: E731
        entry = syms["rosetta_cs_exit"]
        self.assertEqual(word(entry + 12), ij.CS_EXIT_ORIG[0])
        self.assertEqual(ij.branch_target(entry + 16, word(entry + 16)), ij.CS_EXIT_VA + 4)

        kc = bytearray(ij.off(ij.CS_EXIT_VA) + 0x100)
        struct.pack_into("<7I", kc, ij.off(ij.CS_EXIT_VA), *ij.CS_EXIT_ORIG)
        self.assertTrue(ij.ensure_rosetta_timebase(kc, syms))
        self.assertEqual(ij.branch_target(ij.CS_EXIT_VA, ij.rd32(kc, ij.CS_EXIT_VA)), entry)
        self.assertFalse(ij.ensure_rosetta_timebase(kc, syms, allow_already_patched=True))
        with self.assertRaises(RuntimeError):
            ij.ensure_rosetta_timebase(kc, syms)


if __name__ == "__main__":
    unittest.main()
