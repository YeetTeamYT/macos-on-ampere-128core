#!/bin/bash
# SPDX-License-Identifier: MIT
# On macOS, as root: rosetta.sh on | on-nocheck | off | status. Moves Rosetta's four files in or out of Apple's folder.
# Safe to repeat, also from the serial console or single-user mode once the Data volume is mounted. "on" then runs an
# x86_64 program and takes the files out again if that fails; on-nocheck is for single-user mode, where it can't run.
A=${A:-/Library/Apple/usr/libexec/oah} B=${B:-/var/root/rosetta-off}
F="debugserver libRosettaRuntime runtime translate_tool"
has() { [ -e "$1" ] || [ -L "$1" ]; }
state() {
  in=0 out=0 both=0
  for f in $F; do
    if has "$A/$f" && has "$B/$f"; then both=$((both+1)); elif has "$A/$f"; then in=$((in+1)); elif has "$B/$f"; then out=$((out+1)); fi
  done
  case $in/$out/$both in 4/0/0) s=ON ;; 0/4/0) s=OFF ;; *) s="MIXED (in $in, out $out, in both $both, of 4)" ;; esac
  echo "ROSETTA-STATE: $s"
}
move() { # FROM TO
  for f in $F; do
    if has "$1/$f"; then
      if has "$2/$f"; then echo "$f is in both folders; left alone"; else mv "$1/$f" "$2/" || echo "cannot move $f"; fi
    fi
  done
  sync; state
}
if [ ! -d "$A" ] || [ ! -d "$(dirname "$B")" ]; then
  echo "ROSETTA-STATE: UNKNOWN, no $A or $(dirname "$B"): is the Data volume mounted?"; exit 1
fi
mkdir -p "$B"
case ${1:-status} in
  status) state ;;
  off) move "$A" "$B"; [ "$s" = OFF ] ;;
  on | on-nocheck)
    move "$B" "$A"; [ "$s" = ON ] || exit 1
    [ "$1" = on ] || exit 0
    r=$(mktemp /tmp/rosetta.XXXXXX)
    (trap "" HUP; ${X-/usr/bin/arch -x86_64} /usr/bin/true > "$r.out" 2>&1; echo "$?" > "$r") </dev/null >/dev/null 2>&1 &
    for _ in $(seq 40); do [ -s "$r" ] && break; sleep 1; done
    rc=$(cat "$r"); [ "$rc" = 0 ] && { echo "ROSETTA-CHECK: ok"; rm -f "$r" "$r.out"; exit 0; }
    echo "ROSETTA-CHECK: failed (exit code ${rc:-none after 40 s}): $(head -c 200 "$r.out")"
    move "$A" "$B"; exit 1 ;;
  *) echo "usage: $0 on|on-nocheck|off|status"; exit 2 ;;
esac
