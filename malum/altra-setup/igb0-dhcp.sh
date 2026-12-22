#!/bin/sh
# SPDX-License-Identifier: MIT
# Run once as root on macOS: ssh root@astra-macos sh -s < malum/altra-setup/igb0-dhcp.sh
# macOS doesn't count igb0 (malum-kext/eth_i210_altra.cpp) as a network service, so this installs a job that asks for
# its address by DHCP, and again whenever macOS has taken the address away, as it does with feth0.
set -eu
plist=/Library/LaunchDaemons/local.malum.igb0-dhcp.plist
launchctl bootout system "$plist" 2>/dev/null || true
rm -f "$plist"
plutil -create xml1 "$plist"
plutil -insert Label -string local.malum.igb0-dhcp "$plist"
plutil -insert ProgramArguments -json '["/bin/sh", "-c", "while :; do if ifconfig igb0 && ! ipconfig getifaddr igb0; then ifconfig igb0 up; ipconfig set igb0 DHCP; fi; sleep 15; done >/dev/null 2>&1"]' "$plist"
plutil -insert KeepAlive -bool true "$plist"
chown 0:0 "$plist"
chmod 644 "$plist"
launchctl bootstrap system "$plist"
