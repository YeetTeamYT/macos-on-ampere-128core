# shellcheck shell=bash disable=SC2034
# SPDX-License-Identifier: GPL-3.0-or-later
# Sourced by harness scripts.
set -euo pipefail
HARNESS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(dirname "$HARNESS_DIR")"
LOG_DIR="$REPO_DIR/logs"
if [[ ! -f "$HARNESS_DIR/altra.env" ]]; then
  echo "missing $HARNESS_DIR/altra.env (copy altra.env.example)" >&2
  exit 2
fi
# shellcheck source=altra.env.example
source "$HARNESS_DIR/altra.env"
ASTRA="$ASTRA_USER@$ASTRA_HOST"
# The machine's addresses and the macOS drive's serial: machines/NAME.conf, written by astra-machine.
MACHINE_CONF="$REPO_DIR/machines/${MACHINE:-astra}.conf"
machine_value() {
  local v
  v="$(sed -n "s/^$1=//p" "$MACHINE_CONF")"
  [[ -n "$v" ]] || { echo "no $1 in $MACHINE_CONF" >&2; exit 2; }
  echo "$v"
}
# The BMC console takes a password, not a key; sshpass -e reads it from SSHPASS.
bmc_console() { SSHPASS="$IPMI_PASSWORD" sshpass -e ssh -T -p "$BMC_CONSOLE_PORT" "$BMC_USER@$BMC_HOST" "$@"; }
# Prints the running Linux boot ID, or nothing if Linux is unreachable.
astra_boot_id() { ssh -o ConnectTimeout=5 -o BatchMode=yes "$ASTRA" cat /proc/sys/kernel/random/boot_id 2>/dev/null || true; }
