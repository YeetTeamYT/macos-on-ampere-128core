# SPDX-License-Identifier: MIT
"""The I210 driver. Its hardware side (malum-kext/i210.hpp) against a model of the card, for faults (i210_model.cpp), and
on QEMU's igb card (i210_qemu.cpp); the whole of it on that card, with stand-ins for the kernel (i210_kext_qemu.cpp).
The last two need clang, lld and qemu-system-aarch64 8.0 or newer."""
import shutil
import socket
import subprocess
import sys
import threading
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

TESTS = Path(__file__).resolve().parent
KEXT = TESTS.parent / "malum-kext"
WARN = ["-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", f"-I{KEXT}"]

QEMU = all(map(shutil.which, ("qemu-system-aarch64", "clang++", "ld.lld")))


def peer(sock: socket.socket) -> None:
    """The other end of the wire: returns each frame to its sender with the pattern inverted."""
    while True:
        try:
            frame, sender = sock.recvfrom(4096)
        except OSError:
            return  # closed: the test is over
        number = int.from_bytes(frame[14:18], "little")
        if frame[12:14] != b"\x88\xb5" or number == 0xFFFFFFFF:
            continue
        mac, body = frame[6:12], frame[12:18] + bytes(b ^ 0xFF for b in frame[18:])
        if number >= 0x1000000:
            sock.sendto(mac[:5] + bytes([mac[5] ^ 1]) + frame[:6] + body, sender)
        sock.sendto(mac + frame[:6] + body, sender)


class TestI210(unittest.TestCase):
    def test_model(self) -> None:
        with TemporaryDirectory() as td:
            exe = f"{td}/model"
            subprocess.run(["g++", *WARN, "-fsanitize=address,undefined", str(TESTS / "i210_model.cpp"), "-o", exe],
                           check=True)
            r = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual((r.returncode, r.stdout), (0, "PASS\n"), r.stderr)

    def test_config_space_for_apples_driver(self) -> None:
        with TemporaryDirectory() as td:
            exe = f"{td}/config"
            subprocess.run(["g++", *WARN, "-fsanitize=address,undefined", str(TESTS / "i210_pci_test.cpp"), "-o", exe],
                           check=True)
            r = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual((r.returncode, r.stdout), (0, "PASS\n"), r.stderr)

    def run_qemu(self, sources: list[str], flags: list[str] = []) -> None:
        with TemporaryDirectory() as td, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            subprocess.run([sys.executable, str(KEXT / "gen_vma2_kpi.py"), "--out-dir", td, "--synthetic"], check=True,
                           stdout=subprocess.DEVNULL)  # vma2_kpi_slots.hpp, which vma2_kpi.hpp includes
            elf = f"{td}/i210.elf"
            subprocess.run(["clang++", "--target=aarch64-none-elf", *WARN, "-ffreestanding", "-nostdlib", "-fno-exceptions",
                            "-fno-rtti", "-fno-threadsafe-statics", "-mstrict-align", "-mgeneral-regs-only", "-fno-pic",
                            "-DI210_TEST_82576", *flags, f"-I{td}", "-fuse-ld=lld", "-Wl,-Ttext=0x40080000",
                            "-Wl,-e,_start", *sources, "-o", elf], check=True)
            sock.bind(("127.0.0.1", 0))
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as free:
                free.bind(("127.0.0.1", 0))
                guest = free.getsockname()[1]
            threading.Thread(target=peer, args=(sock,), daemon=True).start()
            r = subprocess.run(
                ["qemu-system-aarch64", "-M", "virt,highmem=off", "-cpu", "neoverse-n1", "-m", "256", "-nographic",
                 "-nodefaults", "-serial", "stdio", "-kernel", elf, "-device", "igb,netdev=n,mac=02:11:22:33:44:54",
                 "-netdev", f"dgram,id=n,local.type=inet,local.host=127.0.0.1,local.port={guest},"
                            f"remote.type=inet,remote.host=127.0.0.1,remote.port={sock.getsockname()[1]}"],
                capture_output=True, text=True, timeout=60, stdin=subprocess.DEVNULL)
            self.assertIn("\nPASS", "\n" + r.stdout, r.stdout + r.stderr)

    @unittest.skipUnless(QEMU, "needs QEMU, clang and lld")
    def test_hardware_side(self) -> None:
        self.run_qemu([str(TESTS / "i210_qemu.cpp")])

    @unittest.skipUnless(QEMU, "needs QEMU, clang and lld")
    def test_whole_driver(self) -> None:
        self.run_qemu([str(TESTS / "i210_kext_qemu.cpp"), str(KEXT / "eth_i210_altra.cpp")], ["-DTARGET_ALTRA"])


if __name__ == "__main__":
    unittest.main()
