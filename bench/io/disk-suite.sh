#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Usage: disk-suite.sh DISK_BINARY DEVICE
# The disk tests in docs/BENCHMARKS.md, the same on Linux and macOS. WRITES OVER DEVICE: give it the bench partition.
# First fills the 32 GiB span, so reads hit written blocks (an SSD answers unwritten ones without reading flash).
set -eu
disk=$1 dev=$2 span=32768 secs=30
"$disk" "$dev" seqwrite 1024 "$span" 60 4 >/dev/null # fill
for t in "seqread 1024 4" "seqwrite 1024 4" "randread 4 1" "randread 4 32" "randwrite 4 1" "randwrite 4 32"; do
  # shellcheck disable=SC2086 # split "MODE BLOCK THREADS" into arguments
  set -- $t
  "$disk" "$dev" "$1" "$2" "$span" "$secs" "$3"
done
