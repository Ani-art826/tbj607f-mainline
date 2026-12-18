#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# TB-J607F: delay gdm3 until udev coldplug has finished and logind reports
# seat0 CanGraphical=yes.
#
# Why: on this board udev coldplug takes ~35 s (UFS LUN/partition events),
# while gdm3 starts at ~6 s. GdmLocalDisplayFactory waits
# SEAT0_GRAPHICS_CHECK_TIMEOUT (10 s), then "Assumes we can use seat0 for X11"
# and forces the legacy x11 session-type list. Debian 13 ships no
# /usr/share/xsessions and no /usr/bin/Xorg, so GdmSession finds no .desktop
# files and g_error()s:
#   "GdmSession: no session desktop files installed, aborting..." -> SIGTRAP.
# gdm3's own restart (~29 s) then succeeds because udev/seat0 are ready by
# then, which is why the GUI only failed on some boots.
#
# As an ExecStartPre this runs before gdm3's 10 s timer starts. Typical boot:
# waits ~30 s (the same time the 3rd gdm attempt used to lose), then exits 0.

PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

# 1) Wait for the udev event queue to drain (coldplug). Bounded: 50 s.
/usr/bin/udevadm settle --timeout=50 >/dev/null 2>&1 || true

# 2) Wait until logind reports seat0 as graphical (bounded: 15 s).
i=0
while [ "$i" -lt 30 ]; do
    if /usr/bin/busctl get-property org.freedesktop.login1 \
        /org/freedesktop/login1/seat/seat0 \
        org.freedesktop.login1.Seat CanGraphical 2>/dev/null | grep -q true; then
        exit 0
    fi
    i=$((i + 1))
    sleep 0.5
done
exit 0