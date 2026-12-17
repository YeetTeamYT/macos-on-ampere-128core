# shellcheck shell=bash
# SPDX-License-Identifier: MIT
# Runs inside macOS: the Base System's single-user shell, started as sh -c "$(head -c 65536 /dev/disk0s6)".
# Turns the partitions astra-install-macos wrote into a bootable system. The steps follow Malum's
# build_nvme_image.py, which needs a Mac. astra-install-macos puts GROW_SIZE, ETHERNET_SIZE and SSH_KEY above this line.
# Needs no temporary files until /Volumes is a tmpfs: the Base System's root is read-only.
set -eu
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
apfs_util=/System/Library/Filesystems/apfs.fs/Contents/Resources/apfs.util
v=/Volumes
say() { echo "SETUP: $*"; }
trap 'say "FAILED (status $?)"' EXIT

# volume UUID: prints the device of the APFS volume with that UUID
volume() {
  for d in /dev/disk[1-9]*s[0-9]*; do
    case "$("$apfs_util" -k "$d" 2>/dev/null)" in *"$1"*) echo "$d"; return ;; esac
  done
  say "no volume $1" >&2
  return 1
}

for t in "$apfs_util" /bin/cp /bin/mkdir /usr/bin/ditto /usr/bin/plutil /usr/sbin/chown /sbin/newfs_apfs; do
  [ -x "$t" ] || { say "missing $t"; exit 1; }
done
system=$(volume 368C57E1-2C56-4EE3-8238-AA5CA2E8187D)
os_cryptex=$(volume 51F8109B-44E1-4A9F-A6F5-E39DD7F6229E)
app_cryptex=$(volume 01F8C0AD-E340-4E06-B815-C5B8031EBD0B)
container=${system%s*}
say "System $system, Cryptexes $os_cryptex $app_cryptex"
[ ! -e "${container}s2" ] || { say "$container already has more volumes"; exit 1; }

mount_tmpfs -s 64m $v
mkdir $v/system $v/data $v/preboot $v/os $v/app
tail -c +65537 /dev/disk0s6 | head -c "$GROW_SIZE" > $v/apfs_grow
chmod 755 $v/apfs_grow

say "growing $container"
$v/apfs_grow resize "${container#/dev/}" 0
say "adding volumes"
newfs_apfs -A -v Data -R d "$container"
newfs_apfs -A -v Preboot -R b "$container"
newfs_apfs -A -v VM -R v "$container"
say "pairing System and Data"
$v/apfs_grow vgadd "${system#/dev/}" 0 1

say "creating the iSC container"
before=$(echo /dev/disk*)
newfs_apfs -v iSCPreboot -R b /dev/disk0s3
isc=""
for _ in 1 2 3 4 5 6 7 8 9 10; do # newfs_apfs may return before the new container's device appears
  for d in /dev/disk*; do
    case "$d" in *s[0-9]*) continue ;; esac
    case " $before " in *" $d "*) ;; *) isc=$d ;; esac
  done
  [ -z "$isc" ] || break
  sleep 1
done
[ -n "$isc" ] || { say "no new container for iSC"; exit 1; }
newfs_apfs -A -v xART "$isc"
newfs_apfs -A -v Hardware -R h "$isc"

mount_apfs -o ro "$system" $v/system
mount_apfs "${container}s2" $v/data
mount_apfs "${container}s3" $v/preboot
mount_apfs -o ro "$os_cryptex" $v/os
mount_apfs -o ro "$app_cryptex" $v/app
say "filling Data"
ditto $v/system/System/Library/Templates/Data $v/data
say "copying the Cryptexes"
mkdir -p $v/preboot/Cryptexes/OS $v/preboot/Cryptexes/App
ditto $v/os $v/preboot/Cryptexes/OS
ditto $v/app $v/preboot/Cryptexes/App

say "configuring"
disabled=$v/data/private/var/db/com.apple.xpc.launchd/disabled.plist
mkdir -p "${disabled%/*}"
[ -f "$disabled" ] || plutil -create xml1 "$disabled"
# These crash in a loop here: no GPU, no Apple hardware to activate. A plutil key path needs its dots escaped.
plutil -replace 'com\.apple\.WindowServer' -bool true "$disabled"
plutil -replace 'com\.apple\.DumpPanic' -bool true "$disabled"
plutil -replace 'com\.apple\.mobileactivationd' -bool true "$disabled"
plutil -replace 'com\.openssh\.sshd' -bool false "$disabled"
chown 0:0 "$disabled"
mkdir -p $v/data/private/var/root/.ssh $v/data/private/etc/ssh/sshd_config.d
echo "$SSH_KEY" > $v/data/private/var/root/.ssh/authorized_keys
chown -R 0:0 $v/data/private/var/root/.ssh
chmod 700 $v/data/private/var/root/.ssh
chmod 600 $v/data/private/var/root/.ssh/authorized_keys
echo 'UsePAM no' > $v/data/private/etc/ssh/sshd_config.d/000-malum.conf

# A root shell on the serial console, for anyone with access to the port: there is no password.
shell=$v/data/Library/LaunchDaemons/local.malum.console.plist
plutil -create xml1 "$shell"
plutil -insert Label -string local.malum.console "$shell"
plutil -insert ProgramArguments -json '["/bin/sh","-i"]' "$shell"
for k in StandardInPath StandardOutPath StandardErrorPath; do plutil -insert $k -string /dev/console "$shell"; done
plutil -insert KeepAlive -bool true "$shell"
chown 0:0 "$shell"
chmod 644 "$shell"

# macOS has no driver for the Astra's USB network adapter; ours runs as a service.
mkdir -p $v/data/usr/local/libexec
tail -c +$((65537 + GROW_SIZE)) /dev/disk0s6 | head -c "$ETHERNET_SIZE" > $v/data/usr/local/libexec/usb_ethernet
chmod 755 $v/data/usr/local/libexec/usb_ethernet
net=$v/data/Library/LaunchDaemons/local.malum.usb-ethernet.plist
plutil -create xml1 "$net"
plutil -insert Label -string local.malum.usb-ethernet "$net"
plutil -insert ProgramArguments -json '["/usr/local/libexec/usb_ethernet"]' "$net"
for k in StandardOutPath StandardErrorPath; do plutil -insert $k -string /var/log/usb_ethernet.log "$net"; done
plutil -insert KeepAlive -bool true "$net"
chown 0:0 "$net" $v/data/usr/local/libexec/usb_ethernet
chmod 644 "$net"

# launchd panics if this self-test fails, and it does: it hashes code pages that Malum translates. This breaks the
# System volume's seal, which the translated kernel doesn't check.
mount -uw $v/system
fips=$v/system/usr/libexec/cc_fips_test
cp -p "$fips" "$fips.orig"
cat $v/system/usr/bin/true > "$fips"

df -h | grep $v
for d in system data preboot os app; do umount $v/$d; done
sync
trap - EXIT
say DONE
