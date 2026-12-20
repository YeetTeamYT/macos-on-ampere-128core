# macOS on Ampere

Bare-metal macOS 27 on an Ampere Altra Max (System76 Thelio Astra, 128 cores), built on [Project Malum](https://github.com/Cam396/ProjectMalum) (macOS 27 on Raspberry Pi 5).

**Status:** macOS boots unattended from its NVMe to the desktop, on up to 64 CPUs (Apple's kernel is patched past its 32-CPU limit) with 500 GiB of RAM. Login, ssh, USB keyboard, mouse and Ethernet, Finder, the Dock and Safari work; JavaScript runs interpreted for now. Without a GPU, the CPU draws the desktop (Mesa's llvmpipe) to the BMC's VGA output.

**GPU acceleration** works on AMD Polaris-era cards. On the RX 460, WindowServer draws the desktop on the card through Mesa's radeonsi and shows it on the card's HDMI port at 57 fps. Apps get a Metal compute device, and llama.cpp runs on it. The RX 470/480/570/580/590 and RX 560 should work too; [docs/GPUS.md](docs/GPUS.md) lists what is tested. Next: a smooth 60 fps desktop, the RX 580 (M14) and fast llama.cpp (M15). See [ROADMAP.md](ROADMAP.md).

## Goals

1. **Serial single-user mode**: `root#` on the BMC serial console. Done (M4).
2. **Multi-user boot**: full launchd, sshd, networking, APFS root on NVMe. Done (M7).
3. **macOS desktop**: WindowServer on the BMC's VGA, drawn by the CPU. Done (M8).
4. **More than 32 cores**: 64, the most this kernel can address. Done (M11).
5. **GPU acceleration**: a PCIe AMD card draws the desktop, drives its own display and runs Metal compute. Mostly done on the RX 460 (M13); the RX 580 and llama.cpp next (M14, M15).

## Why 64 cores?

![Activity Monitor's CPU History on the Astra, Core 1 to Core 64 busy under HPL](docs/images/activity-monitor-64-cores.jpg)

*Activity Monitor during HPL at 64 CPUs (`m11-desk64-20261218-101219`).*

Apple's kernel for this platform is built for at most 32 CPUs. We patched the compiled kernel to make room for more: its per-CPU tables were moved and enlarged, which got us to 48 and then 64. The Astra has 128 cores, but 64 is as far as this kernel can go, for a reason no patch can fix.

The kernel tracks groups of CPUs (which are running, which may take work, which have something waiting) as a single 64-bit number, one bit per CPU. CPU 0 is bit 0, CPU 63 is bit 63, and there is no bit 64. On arm64, shifting a 1 left by 64 places wraps around to shift 0, so CPU 64 would land on CPU 0's bit and the two would be mistaken for each other. Fixing that means turning every one of those numbers into a wider structure and changing every instruction that reads or writes them. That needs the kernel's source code, and Apple hasn't published the source for this release. Intel Macs stop at 64 cores for the same reason. Details: [docs/KERNEL.md](docs/KERNEL.md#beyond-32-m11).

## How it works

Malum translates Apple's `vma2` (Apple VM platform) kernelcache from arm64e to ARMv8.2 and boots it at EL1 with a tiny EL2 stub. Neoverse N1 is the same CPU class as the Pi 5's Cortex-A76, so the translation carries over. This repo adds what the Altra needs:

- a UEFI loader that reads the ACPI tables and hands Malum's EL2 stub the board's addresses ([docs/BOOT-FLOW.md](docs/BOOT-FLOW.md));
- the Malum files it needs, with an Altra target added ([malum/](malum/README.md));
- a test harness that boots, logs and recovers the Astra unattended over its BMC.

Background: [docs/AUDIT.md](docs/AUDIT.md). Hardware facts and open questions: [docs/HARDWARE.md](docs/HARDWARE.md). Kernel findings: [docs/KERNEL.md](docs/KERNEL.md).

## Layout

| Path | Contents |
|---|---|
| `loader/` | UEFI loader (`MalumAmpere.efi`) |
| `harness/` | Jump-host scripts: power, console logging, boot, recovery |
| `.claude/settings.json` | Claude Code command allow/deny rules |
| `malum/` | Malum files used here, with the Altra target (MIT) |
| `bench/hpl/` | HPL (Linpack) build for macOS ([docs/HPL.md](docs/HPL.md)) |
| `third_party/ProjectMalum/` | Unmodified Malum (submodule, optional, for reference) |
| `docs/` | Audit, boot flow, hardware notes, bring-up log |
| `logs/` | Local serial logs (git-ignored) |

## Machines

| Name | Role |
|---|---|
| **astra** | Thelio Astra. Linux on its own NVMe (build host, recovery); macOS on a dedicated second NVMe. |
| **astra-bmc** | The Astra's BMC: power control and host serial console. |
| **astra-jump** | Raspberry Pi 5 running Claude Code and the harness. Wired to the same network as astra and astra-bmc. |

## Setup

Clone (add `--recurse-submodules` if you also want unmodified Malum for reference):

```bash
git clone https://github.com/geerlingguy/macos-on-ampere.git
```

On **astra-jump** (Pi OS Trixie 64-bit):

```bash
sudo apt update && sudo apt install -y git tmux ipmitool sshpass rsync shellcheck gh gcc clang lld llvm clang-format python3-websocket python3-pil && \
curl -fsSL https://claude.ai/install.sh | bash && \
echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.bashrc && source ~/.bashrc
```

Log in to GitHub with `gh auth login` (HTTPS), then:

```bash
gh auth setup-git && \
git clone https://github.com/geerlingguy/macos-on-ampere.git ~/macos-on-ampere && \
cp ~/macos-on-ampere/harness/altra.env.example ~/macos-on-ampere/harness/altra.env
```

Set up BMC and Astra accounts on astra-jump (kept out of this repo); the BMC account must be created as Administrator for console access. Fill in `harness/altra.env`, then connect to the BMC console once and accept its host key (`sshpass` fails on an unknown key):

```bash
source ~/macos-on-ampere/harness/altra.env && ssh -p "$BMC_CONSOLE_PORT" "$BMC_USER@$BMC_HOST"
```

Then start a session with `cd ~/macos-on-ampere && tmux new -s malum claude`.

On **astra** (Linux), the loader builds natively:

```bash
sudo apt install -y build-essential gnu-efi efibootmgr rsync python3 liblzfse1 python3-cryptography gdisk clang lld llvm
```

Describe the machine once from astra-jump. `astra-machine` runs `machine_conf.py` as root on the machine's Linux, which reads the addresses from ACPI, sysfs and the kernel log, and writes `machines/NAME.conf`. Give it the serial of the NVMe that macOS may erase and the `lspci` address of the USB controller for macOS; it refuses a drive this Linux uses. Set `MACHINE=NAME` in `harness/altra.env` (default `astra`). Everything that boots macOS reads that file, and nothing machine-specific is compiled in:

```bash
harness/astra-machine astra 51IF300SFQH1 0003:04:00.0 0004:01:00.0
```

The last argument is optional: a PCIe GPU for macOS (the RX 460), whose BARs and option ROM the config records from sysfs.

Copy `UniversalMac_27.2.1_26B131_Restore.ipsw` to `/srv/ipsw/` on the Astra, then extract the kernelcache, DeviceTree and TrustCaches once from astra-jump:

```bash
source harness/lib.sh && rsync -a --exclude build malum/ "$ASTRA:malum/" && \
ssh "$ASTRA" 'cd malum && python3 malum-xlate/extract_ipsw.py /srv/ipsw/UniversalMac_27.2.1_26B131_Restore.ipsw --ramdisk'
```

To boot from the NVMe, decrypt Apple's Base System (Apple's key server provides the key), then write it to the macOS drive. `astra-install` picks the drive by the serial in `machines/NAME.conf` and **erases it**:

```bash
ssh "$ASTRA" 'cd malum && python3 malum-xlate/extract_ipsw.py /srv/ipsw/UniversalMac_27.2.1_26B131_Restore.ipsw --images --decrypt && \
  MALUM_LZFSE_SO=/usr/lib/aarch64-linux-gnu/liblzfse.so.1 python3 malum-xlate/dmg_to_raw.py build/macos27-rootfs/022-22150-178.dmg build/work/basesystem.raw'
harness/astra-install build/work/basesystem.raw
```

That is enough for `astra-pack --nvme-root`. For the full system (multi-user macOS), add its volumes, then boot the Base System once to set them up:

```bash
harness/astra-install-macos write
harness/astra-pack --nvme-root
harness/astra-cycle setup build/efi 'SETUP: (DONE|FAILED)|panic\(cpu' 1500
```

When the log shows the `-sh-3.2#` prompt, start the setup from a second terminal. It takes about a minute:

```bash
harness/astra-console-send 'sh -c "$(head -c 65536 /dev/disk0s6)"'
```

After `SETUP: DONE` and the return to Linux, run `harness/astra-install-macos finish`. From then on, `harness/astra-pack --macos` boots the full system (without `--macos` XNU has no root volume to wait for and never mounts one). **Its serial console is a root shell without a password**, and root can log in over SSH (`ssh root@astra-macos`) with the key in `~/.ssh/id_ed25519.pub` (or the file named by `MACOS_SSH_KEY`).

macOS uses the same network adapter and address as Linux on the Astra, but has its own SSH host key. Give it a name in `~/.ssh/config` on astra-jump, with the Astra's address. Connect the first time only once macOS is up, or SSH saves Linux's key under this name:

```
Host astra-macos
  HostName ASTRA_ADDRESS
  HostKeyAlias astra-macos
  User root
```

For the desktop on the BMC's VGA, build the software renderer ([malum/altra-gpu](malum/altra-gpu/README.md)), pack with `--desktop` and boot. Then set up an account once over SSH and boot again:

```bash
ssh "$ASTRA_USER@$ASTRA_HOST" sudo apt install -y meson ninja-build cmake pkg-config flex bison python3-mako python3-yaml python3-packaging zlib1g-dev libexpat1-dev llvm-21-dev libelf-dev
harness/astra-gpu
harness/astra-pack --macos --desktop
harness/astra-desktop
```

`astra-desktop` makes an administrator called `astra` with a random password, kept in `~/.config/astra-macos-user` on astra-jump, and **macOS logs it in without asking**. Run it again whenever the Metal plug-in or the renderer changes: macOS only loads the exact builds that `astra-pack --desktop` trusted, and the screen stays black with an older plug-in. The renderer logs to `/var/log/malum_gpud.log`. It also turns off three of the user's agents that spin forever without an Apple Account here, about 6 CPUs between them: `imagent`, `axassetsd` and `intelligenceflowd`. To turn one back on, run `sudo launchctl enable user/501/com.apple.imagent` on macOS and log in again.

Safari works with two limits. JavaScriptCore's JIT kills WebKit's content processes with `SIGILL` here, so `astra-desktop` installs `local.malum-nojit`, a login agent that sets `__XPC_JSC_useJIT=false` for the session: pages run JavaScript interpreted, slower. Apps started before it runs would keep the JIT, so `astra-desktop` keeps loginwindow's reopen list empty and locked, and macOS doesn't reopen apps at login ([ROADMAP.md](ROADMAP.md#future-work) says how to undo it). OpenGL uses Apple's software renderer, because Apple's OpenGL-on-Metal layer rejects our Metal device.

Apps get Metal too: `astra-desktop` also installs `local.malum-appgpud`, which starts one renderer per app, running as `nobody`, and logs to `/var/log/malum_appgpud.log`. Every app gets a Metal device unless `/Library/GPUBundles/malum-apps` exists; then only the programs named in it do, one name per line or separated by spaces (for example `iconservicesagent Finder Dock`). Apps left out draw nothing where CoreAnimation renders in their own process, such as Activity Monitor's process list, so use it only for debugging. An app's renderer compiles the shaders of new draws on eight helper threads before drawing, and keeps them in `/usr/local/malum-gpu/appcache`. With that cache empty, many app icons take longer than RenderBox waits (5 s), and icon services keeps a grid placeholder for them. So `astra-desktop` also installs `local.malum-iconwarm`. Once per renderer build, after the login, it draws every app's icon until no new shaders appear (a few minutes), then draws each app's icon once more on its own (the Apps icon alone takes longer than 5 s among the others), clears the Dock's own icon cache, and has icon services and the Dock draw them again. It logs to `/var/log/malum_iconwarm.log`. To draw the icons again by hand, run this as root on macOS:

```bash
rm -rf "$(sudo -u astra getconf DARWIN_USER_CACHE_DIR)com.apple.iconservices" /Library/Caches/com.apple.iconservices.store
killall -9 iconservicesd; killall -9 iconservicesagent
```

### The RX 460

With a GPU in the machine config, macOS lists the card (System Information shows "AMD Radeon RX 460 Graphics") and the kext publishes pectin's `PectinPolarisAccelerator` for it. The boot argument `altra_gpu=0` leaves the card alone. The Astra's UEFI doesn't post the card, so it needs pectin's tools once per boot. Build them on the Astra's Linux (once, after `astra-gpu`; needs `meson`, `python3-mako`, `libdrm-dev`, `llvm-21-dev` and `lld-21`; about 15 minutes the first time), then install and start them on the running macOS:

```bash
harness/astra-polaris build
harness/astra-pack --macos --desktop   # trusts the new Metal bundle; boot this payload
harness/astra-polaris install
harness/astra-polaris start
```

`start` runs `pectin-amdgpu post` (the VBIOS's ASIC_Init) and `gfx-init` (firmware through the SMU, then the GFX ring for the kernel), then holds the memory clock at its top level (`clocks --mclk-level max`; at the lowest, HDMI breaks up while the GPU copies). After that any user can run Metal kernels compiled by `pectin-aco` on the card, for example `/usr/local/malum-gpu/polaris/pectin-amdgpu client-run fill.paco --check fill-buffer`. Metal apps reach the card through pectin's `PectinPolaris.bundle`, a compute-only Metal device that `install` puts in `/Library/GPUBundles`: `MTLCopyAllDevices` lists it once `start` has run, as `cd /usr/local/malum-gpu/polaris && ./polaris-metal-test --system` shows (blits, then compute kernels compiled from Metal source by Apple's front end and `pectin-aco`'s compiler). It is headless and removable, so it is never the default device, and WindowServer gets none: WindowServer and the VGA output still use Malum's renderer. Apple's own programs load the bundle only from a payload packed after it was built, because `astra-pack` puts its CDHashes in the trust cache; rebuild the payload whenever you rebuild the bundle.

The GPU also reaches 256 MiB of host RAM below 4 GiB, since its addresses have 40 bits and macOS's RAM lies higher. `astra-machine` picks this window from Linux's memory map (`GPU_DMA_PA`), and the loader refuses to boot unless UEFI leaves it free. The kext turns bus mastering on only if the GPU's SMMU passes DMA through untranslated, and maps the window cached: the Altra's PCIe snoops the CPU's caches, once the kext clears the GPU's Enable No Snoop bit. `cd /usr/local/malum-gpu/polaris && ./host_dma.mac` checks it.

Mesa's radeonsi, the GL and Gallium driver Linux uses for this card, also runs on macOS here: `ac_pectin_drm.c` gives it the kernel interface it expects, over the same accelerator. `build` makes `si_probe.mac`, which tests it, and `malum_gpud.macsi`, the renderer built with it. radeonsi asks the kernel about the card at start, and macOS has no amdgpu to answer, so record amdgpu's answers once while Linux runs, before `build`:

```bash
harness/astra-polaris record   # on the Astra's Linux, with amdgpu bound: writes build/polaris/DEVICE-REV.rec, e.g. 67ef-cf.rec
```

After `install` and `start`, `cd /usr/local/malum-gpu/polaris && ./si_probe.mac /dev/null` clears and copies buffers and textures on the card, checks them from the CPU, and times a GPU copy. It runs as root, because it sets the card's tiling tables as amdgpu does. DCC compression and 2D tiling are off for now, since both still go wrong here; `AC_PECTIN_DCC=1` and `AC_PECTIN_2D=1` turn them back on. radeonsi's GTT buffers live in the host window (128 MiB per process, `AC_PECTIN_GTT_MB`), so reading the GPU's results back runs at about 10 GB/s, against 78 MB/s from VRAM.

To draw the desktop on the card and show it on its HDMI port from boot on, run once after `install`:

```bash
harness/astra-polaris boot MALUM_GPU_SCANOUT=16 MALUM_GPU_SCANOUT_ONLY=1
```

From the next boot on, the boot job `local.malum-polaris` starts the card, sets the HDMI mode and starts WindowServer's renderer on radeonsi, drawing straight into the card's display buffers (GPU direct). It falls back to llvmpipe if the card doesn't start, and `start` then does nothing. Without `MALUM_GPU_SCANOUT_ONLY=1` the VGA output shows the desktop too, at a lower frame rate. `boot-off` goes back to llvmpipe at boot. The job's log is `/var/log/malum_polaris.log`.

`harness/astra-polaris desktop`, after `start`, switches the running renderer to radeonsi, and `desktop-off` switches it back to llvmpipe. Use these for tests only: after a switch, whatever the old renderer drew and WindowServer keeps (icons, glyphs, blurred backgrounds) comes up blank or garbled until it is drawn again. The boot job avoids this, because the card's renderer is the first one WindowServer meets.

The card's HDMI port can show the desktop too, a copy of the VGA picture. As root on macOS, in `/usr/local/malum-gpu/polaris`, run `./pectin-amdgpu modeset --hdmi` (the monitor's preferred mode from its EDID, and a test pattern), then `./pectin-amdgpu mirror`: the kernel then copies every change on the screen to the card as well as to the VGA. `./pectin-amdgpu mirror-off` stops it and `./pectin-amdgpu off` turns the output off. Both screens must have the same size for a full copy; the CPU moves every pixel. The firmware comes from Linux's `linux-firmware` and stays out of git.

Other Polaris 10 and 11 cards (RX 470/480/570/580/590, RX 460/560) should work the same way, but only the RX 460 has run on the Astra so far; [docs/GPUS.md](docs/GPUS.md) lists them by PCI ID, with what is tested. pectin picks the firmware, golden registers and shader-engine count from the PCI ID, and refuses other chips, Polaris 12 (RX 540/550) included. After a swap, under Linux:

```bash
harness/astra-machine astra SERIAL USB GPU   # new IDs and BARs; compare the VRAM BAR with lspci -vv
harness/astra-polaris record                 # this card's recording, build/polaris/DEVICE-REV.rec
harness/astra-polaris build                  # firmware for both families
harness/astra-pack --macos --desktop
```

Then boot, `install` (which refuses if the card has no recording) and `start` as above.

llama.cpp runs on the card through `PectinPolaris.bundle` (as root on macOS, after `start`). Building it needs Apple's Command Line Tools, which `softwareupdate` installs without an Apple ID, and cmake:

```bash
touch /tmp/.com.apple.dt.CommandLineTools.installondemand.in-progress
softwareupdate -i "Command Line Tools for Xcode 27.3-27.3"   # the label softwareupdate -l shows
python3 -m pip install --user cmake && export PATH=$HOME/Library/Python/3.9/bin:$PATH
git clone https://github.com/ggml-org/llama.cpp && cd llama.cpp
git apply /path/to/malum/altra-gpu/pectin/polaris/llama.cpp/ggml-metal-device.patch
cmake -B build -DLLAMA_CURL=OFF -DLLAMA_OPENSSL=OFF && cmake --build build -j32 --target llama-bench llama-simple
GGML_METAL_DEVICE_NAME="RX 460" GGML_METAL_SIMDGROUP_REDUCTION=1 GGML_METAL_SIMDGROUP_MM=1 GGML_METAL_NO_RESIDENCY=1 \
  ./build/bin/llama-bench -m MODEL.gguf -ngl 99
```

`GGML_METAL_SIMDGROUP_MM=1` turns on the matrix-matrix kernels, about 5× faster on prompts. The card is slower than the Altra's CPU for now; [docs/METRICS.md](docs/METRICS.md) has the numbers.

To get the Linux kernel log on the serial console, set this in `/etc/default/grub`, then run `sudo update-grub` and reboot:

```bash
GRUB_CMDLINE_LINUX_DEFAULT="console=tty0 console=ttyAMA0,115200"
```

Create the loader's UEFI entry once, outside the boot order so normal boots still go to Linux. Replace `DISK` with the Linux NVMe (check its serial with `lsblk -o NAME,SERIAL`), then put the new entry's number in `BOOTNEXT_ID` in `harness/altra.env`:

```bash
sudo efibootmgr --create-only --disk /dev/DISK --part 1 --label Malum --loader '\EFI\malum\MalumAmpere.efi'
```

If boot stalls for two minutes on `systemd-networkd-wait-online`, add `optional: true` to each unused interface in `/etc/netplan/*.yaml`, run `sudo netplan generate` and reboot.

## Test loop

```bash
harness/astra-build                     # build the loader on the Astra → build/efi/
harness/astra-pack [OPTIONS]            # translate the kernel and pack payload.bin → build/efi/
harness/astra-cycle NAME ARTIFACT_DIR   # boot once → log serial → power-cycle → wait for Linux (off/on if it stays away)
harness/astra-screenshot OUT.png        # save what the VGA screen shows, through the BMC
```

`ARTIFACT_DIR` (normally `build/efi`) replaces the contents of `EFI/malum/`. `astra-pack` passes its options to `pack_altra.py`: `--with-ramdisk` boots Apple's restore ramdisk in single-user mode, `--nvme-root` boots the Base System on the NVMe the same way, `--macos` boots the full system, `--cpus=N` starts 1 to 64 CPUs (default 64, or the machine's core count if lower; above 32 the kernel's per-CPU arrays are moved, see [docs/KERNEL.md](docs/KERNEL.md#beyond-32-m11)), `--ram=GIB` gives macOS 8 to 508 GiB (default 256; more is less tested, see [docs/HARDWARE.md](docs/HARDWARE.md#open-questions)), `--screen` puts the console on the VGA screen (typing stays on serial; see it with `harness/astra-screenshot`), `--extra-args='...'` adds XNU boot arguments, and `--watch` makes the EL2 stub print where XNU is. With one CPU it does so many times a millisecond at first, then every 5 s, then resets the machine; with several, a spare CPU asks each of XNU's once after 200 s and again 45 s later. Without a `payload.bin`, the loader prints the board inventory.

To use the shell, start `astra-cycle` with a `DONE_REGEX` that matches your last command's output, and type with `harness/astra-console-send 'COMMAND'` once the prompt is in the log. The default pattern power-cycles as soon as the prompt appears.

Each run writes `logs/NAME-YYYYMMDD-HHMMSS.log`. Pieces: `astra-power`, `astra-console-log`, `astra-console-send`, `astra-boot`, `astra-wait-linux`. Results go in [docs/BRINGUP-LOG.md](docs/BRINGUP-LOG.md); frame rates, frame times and latency also go in [docs/METRICS.md](docs/METRICS.md).

## License

GPL-3.0-or-later, except code linked into Apple's kernel or processes, which is MIT. See [LICENSING.md](LICENSING.md) for dependencies and clean-room rules. Malum is MIT (© cam396). macOS itself is not included; you supply your own IPSW.
