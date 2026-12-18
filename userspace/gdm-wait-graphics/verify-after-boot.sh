#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# TB-J607F: check a fresh cold boot for the gdm3 slow-udev crash.
# Run as root over SSH after booting; output is meant to be saved verbatim.
echo "== system =="
date; uptime -s; uname -a; echo "uptime_s: $(cut -d' ' -f1 /proc/uptime)"
echo "== gdm unit =="
systemctl is-active gdm
systemctl show gdm -p MainPID -p NRestarts -p ExecMainStartTimestamp -p ExecMainStartTimestampMonotonic --no-pager
echo "== gdm journal this boot (short-monotonic) =="
journalctl -b -o short-monotonic -u gdm --no-pager
echo "== gdm crash count this boot ('no session desktop files') =="
journalctl -b -u gdm --no-pager | grep -c "no session desktop files" || true
echo "== sessions =="
loginctl list-sessions --no-pager
echo "== seat0 CanGraphical =="
busctl get-property org.freedesktop.login1 /org/freedesktop/login1/seat/seat0 org.freedesktop.login1.Seat CanGraphical
echo "== udev block device units ActiveEnterTimestampMonotonic (us) =="
for u in dev-sde5.device dev-sde50.device dev-sde62.device; do
  echo "$u=$(systemctl show $u -p ActiveEnterTimestampMonotonic --value)"
done
echo "== dri state =="
grep -E 'plane-0|allocated by|crtc=|fb=' /sys/kernel/debug/dri/1/state | head -6
echo "== dri clients =="
cat /sys/kernel/debug/dri/1/clients
echo "== gnome-shell procs =="
pgrep -a -f 'gnome-shell' | cut -c1-120
echo "== gnome-shell key journal lines =="
journalctl -b --no-pager | grep -E 'gnome-shell\[' | grep -E 'Running GNOME Shell|Added device|Will monitor session|GNOME Shell started|Registering session' | cut -c1-200
echo "== power key / network coherency =="
systemctl is-active powerkeyd ssh NetworkManager 2>&1
iw dev wlan0 get power_save 2>&1 | tail -1