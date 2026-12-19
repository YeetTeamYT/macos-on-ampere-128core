#!/bin/bash
# SPDX-License-Identifier: MIT
# Usage: desktop.sh USER, with the password's hash and its kcpassword form, both base64, on two lines of input
# Runs in macOS as root, from harness/astra-desktop.
set -euo pipefail
user="${1:?usage: $0 USER}"
IFS= read -r hash
IFS= read -r autologin
record=/var/db/dslocal/nodes/Default/users/$user.plist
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
# loginwindow locks an automatic login again if the last session ended locked, which only a person at the screen can undo
defaults delete /Library/Preferences/com.apple.loginwindow autoLoginUserScreenLocked 2>/dev/null || true
# No Setup Assistant, for the Mac or for the new user, and no question about keyboards it doesn't know (40 is ANSI).
touch /var/db/.AppleSetupDone
sudo -u "$user" touch "/Users/$user/.skipbuddy"
for keyboard in 9-13188-0 11-13188-0 50504-1133-0 260-7531-0; do # product-vendor-country; the last is the BMC's
  defaults write /Library/Preferences/com.apple.keyboardtype keyboardtype -dict-add "$keyboard" -int 40
done
pmset -a displaysleep 0 sleep 0 >/dev/null 2>&1 || true
launchctl enable system/com.apple.WindowServer
# Agents that retry forever without an Apple Account here, about 6 CPUs between them and 15% of the frame rate.
# The user domain shares the GUI session's list and exists before a login. Undo with launchctl enable.
uid=$(id -u "$user")
for agent in com.apple.imagent com.apple.accessibility.axassetsd com.apple.intelligenceflowd; do
  launchctl disable "user/$uid/$agent"
  launchctl bootout "gui/$uid/$agent" 2>/dev/null || true
done
# JavaScriptCore's JIT dies with SIGILL here, so WebKit's content processes (Safari) run it interpreted. launchd hands
# __XPC_ variables to XPC services without the prefix, for apps started after this agent runs at login.
cat > /Library/LaunchAgents/local.malum-nojit.plist <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>local.malum-nojit</string>
<key>ProgramArguments</key><array><string>/bin/launchctl</string><string>setenv</string>
<string>__XPC_JSC_useJIT</string><string>false</string></array>
<key>RunAtLoad</key><true/>
<key>LimitLoadToSessionType</key><string>Aqua</string>
</dict></plist>
EOF
chown root:wheel /Library/LaunchAgents/local.malum-nojit.plist
chmod 644 /Library/LaunchAgents/local.malum-nojit.plist
# Apps reopened at login start alongside that agent and keep the JIT. loginwindow reopens what this list names, so keep
# it empty and locked (LoginwindowLaunchesRelaunchApps doesn't stop it). Undo with chflags nouchg; see ROADMAP.md, Future work.
apps="/Users/$user/Library/Group Containers/group.com.apple.loginwindow.persistent-apps"
mkdir -p "$apps"
chown "$user:staff" "$apps"
chmod 700 "$apps"
chflags nouchg "$apps/persistantApps" 2>/dev/null || true
plutil -create xml1 "$apps/persistantApps"
plutil -insert PersistentApps -array "$apps/persistantApps"
chown "$user:staff" "$apps/persistantApps"
chflags uchg "$apps/persistantApps"
launchctl asuser "$uid" launchctl setenv __XPC_JSC_useJIT false 2>/dev/null || true
sync
