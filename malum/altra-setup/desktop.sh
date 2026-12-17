#!/bin/bash
# SPDX-License-Identifier: MIT
# Usage: desktop.sh USER, with the password's hash and its kcpassword form, both base64, on two lines of input
# Runs in macOS as root, from harness/astra-desktop.
set -euo pipefail
user="${1:?usage: $0 USER}"
IFS= read -r hash
IFS= read -r autologin
record=/var/db/dslocal/nodes/Default/users/$user.plist
prefs=/Users/$user/Library/Preferences
# macOS can't hash the password itself: that needs the key store, which has no SEP here.
[[ -f "$record" ]] || sysadminctl -addUser "$user" -fullName "$user" -admin 2>&1 | tail -1
[[ -f "$record" ]]
plutil -remove ShadowHashData "$record" >/dev/null 2>&1 || true
plutil -insert ShadowHashData -json '[]' "$record"
plutil -insert ShadowHashData.0 -data "$hash" "$record"
plutil -replace authentication_authority -json '[";ShadowHash;HASHLIST:<SALTED-SHA512-PBKDF2>"]' "$record"
killall opendirectoryd
(umask 077; base64 -d <<< "$autologin" > /etc/kcpassword)
defaults write /Library/Preferences/com.apple.loginwindow autoLoginUser "$user"
# No Setup Assistant, for the Mac or for the user, and no question about keyboards it doesn't know (40 is ANSI).
touch /var/db/.AppleSetupDone
mkdir -p "$prefs"
setup=$prefs/com.apple.SetupAssistant.plist
rm -f "$setup"
plutil -create binary1 "$setup"
plutil -insert LastSeenCloudProductVersion -string "$(sw_vers -productVersion)" "$setup"
plutil -insert LastSeenBuddyBuildVersion -string "$(sw_vers -buildVersion)" "$setup"
plutil -insert DidSeeCloudSetup -bool true "$setup"
# Unless it is there already, the first login sets this to true and opens Setup Assistant.
login=$prefs/com.apple.loginwindow.plist
[[ -f "$login" ]] || plutil -create binary1 "$login"
plutil -replace MiniBuddyLaunch -bool false "$login"
killall cfprefsd || true
chown -R "$user:staff" "$prefs"
for keyboard in 9-13188-0 11-13188-0 50504-1133-0 260-7531-0; do # product-vendor-country; the last is the BMC's
  defaults write /Library/Preferences/com.apple.keyboardtype keyboardtype -dict-add "$keyboard" -int 40
done
pmset -a displaysleep 0 sleep 0 >/dev/null 2>&1 || true
launchctl enable system/com.apple.WindowServer
sync
