#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# TB-J607F: install the gdm3 wait-for-graphics drop-in (idempotent).
# Usage (on device, as root): bash install.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"

install -m 0755 "$HERE/tbj-gdm-wait-graphics.sh" /usr/local/sbin/tbj-gdm-wait-graphics.sh
install -d /etc/systemd/system/gdm.service.d
install -m 0644 "$HERE/10-tbj-wait-graphics.conf" \
    /etc/systemd/system/gdm.service.d/10-tbj-wait-graphics.conf

systemctl daemon-reload
echo "== installed =="
ls -l /usr/local/sbin/tbj-gdm-wait-graphics.sh \
      /etc/systemd/system/gdm.service.d/10-tbj-wait-graphics.conf
echo "== gdm ExecStartPre =="
systemctl show gdm -p ExecStartPre --no-pager