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
bmc_console() { ssh -T -p "$BMC_CONSOLE_PORT" "$BMC_USER@$BMC_HOST" "$@"; }
