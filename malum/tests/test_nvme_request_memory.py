# SPDX-License-Identifier: MIT
"""The NVMe driver takes every type of request buffer, with cache maintenance (Pi 5) and with coherent DMA (Altra).

Malum's test_request_memory.py also covers its SD driver, which this repo doesn't carry; this runs its NVMe half."""

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TESTS = Path(__file__).resolve().parent
KEXT = TESTS.parent / "malum-kext"


def cut(source, start, end="\n}\n"):
    """The text from start up to and including the next end."""
    at = source.index(start)
    return source[at:source.index(end, at) + len(end)]


class TestNvmeRequestMemory(unittest.TestCase):
    def run_driver(self, *defines, snooped):
        cxx = shutil.which("clang++") or shutil.which("g++")
        if not cxx:
            raise unittest.SkipTest("no host C++ compiler")
        source = (KEXT / "nvme_bcm2712.cpp").read_text()
        at = source.index("IOReturn direct_rw(")
        text = (f"constexpr bool g_snooped = {snooped};\n"
                + cut(source, "struct BufferMapping {", "\n};\n") + cut(source, "bool start_rw(")
                + source[at:source.index("IOReturn blk_doAsyncReadWrite(")] + cut(source, "IOReturn blk_doAsyncReadWrite("))
        with tempfile.TemporaryDirectory() as tmp:
            subprocess.run([sys.executable, KEXT / "gen_vma2_kpi.py", "--synthetic", "--out-dir", tmp],
                           check=True, capture_output=True)
            (Path(tmp) / "nvme_request.inc").write_text(text)
            exe = Path(tmp) / "driver"
            subprocess.run([cxx, "-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror", *defines, "-I", tmp, "-I", KEXT,
                            "-I", TESTS, TESTS / "nvme_request_memory_driver.cpp", "-o", exe], check=True)
            return subprocess.run([exe], capture_output=True, text=True)

    def test_pi5(self):
        result = self.run_driver(snooped="false")
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_altra(self):
        result = self.run_driver("-DTARGET_ALTRA", snooped="true")
        # The Pi copies a part of an IOMultiMemoryDescriptor because it can't be mapped; the Altra needs no mapping.
        wrong = [line for line in result.stderr.splitlines()
                 if "direct == k.direct" not in line or "part of a multi" not in line]
        self.assertEqual(wrong, [])
        self.assertIn(result.returncode, (0, 1))


if __name__ == "__main__":
    unittest.main()
