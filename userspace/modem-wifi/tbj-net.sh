#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# TB-J607F Debian: firmware partition + rmtfs/tqftpserv + modem start, then WiFi bring-up in background (systemd oneshot)
# 2026-12-18: LUN4/LUN5 的 sdX 字母会随探测顺序互换（已实测 LUN4=sde/LUN5=sdf 与 LUN4=sdf/LUN5=sde 两种）
#   → 通过 /sys/class/scsi_device/0:0:0:N/device/block 动态定位，不再硬编码 sde/sdf。
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
say() { echo "<6>TBJNET: $*" > /dev/kmsg 2>/dev/null; }
mkdir -p /dev/disk/by-partlabel /mnt/fw /var/lib/tqftpserv /tmp/wpa_ctrl

lun_disk() {
  i=0
  while [ $i -lt 30 ]; do
    d=$(ls /sys/class/scsi_device/0:0:0:$1/device/block 2>/dev/null | head -n1)
    if [ -n "$d" ]; then echo "$d"; return 0; fi
    sleep 0.5; i=$((i+1))
  done
  return 1
}
LUN4=$(lun_disk 4) || { say "FATAL no LUN4 disk"; exit 1; }
LUN5=$(lun_disk 5) || { say "FATAL no LUN5 disk"; exit 1; }
say "LUN4=/dev/$LUN4 LUN5=/dev/$LUN5"

# ---- firmware partition (modem_a = LUN4 #5 = vendor firmware_mnt) ----
FW=/dev/${LUN4}5
i=0; while [ ! -b "$FW" ] && [ $i -lt 30 ]; do sleep 0.5; i=$((i+1)); done
if grep -q ' /mnt/fw ' /proc/mounts; then
  say "fw already mounted"
elif mount -t vfat -o ro "$FW" /mnt/fw; then
  say "fw mounted($FW): $(ls /mnt/fw/image/modem.mdt /mnt/fw/image/wlanmdsp.mbn 2>&1 | tr '\n' ' ')"
else
  say "fw mount FAIL($FW)"
fi
# Debian usrmerge: /lib/firmware -> /usr/lib/firmware; our files live in /usr/lib/firmware
ln -sfn /mnt/fw/image /usr/lib/firmware/qcom/lagoon

# ---- rmtfs partlabel symlinks (LUN5 #2..#5) ----
i=0; while [ ! -b /dev/${LUN5}5 ] && [ $i -lt 30 ]; do sleep 0.5; i=$((i+1)); done
ln -sfn /dev/${LUN5}2 /dev/disk/by-partlabel/modemst1
ln -sfn /dev/${LUN5}3 /dev/disk/by-partlabel/modemst2
ln -sfn /dev/${LUN5}4 /dev/disk/by-partlabel/fsg
ln -sfn /dev/${LUN5}5 /dev/disk/by-partlabel/fsc

# ---- rmtfs / tqftpserv ----
/usr/bin/rmtfs -P -r -v > /tmp/rmtfs.log 2>&1 &
sleep 1
say "rmtfs pid=$!"
/usr/bin/tqftpserv -d > /tmp/tqftpserv.log 2>&1 &
sleep 1
say "tqftp pid=$!"

# ---- start modem (q6v5_pas auto_boot=false) ----
for r in /sys/class/remoteproc/remoteproc*; do
  [ -d "$r" ] || continue
  nm=$(cat "$r/name" 2>/dev/null)
  if [ "$nm" = "modem" ]; then
    echo start > "$r/state" 2>/tmp/rproc.err
    say "modem start rc=$? state=$(cat $r/state 2>/dev/null) $(cat /tmp/rproc.err 2>/dev/null)"
  fi
done

# ---- wifi bring-up in background ----
# disabled for NetworkManager: setsid /usr/local/sbin/tbj-wifi.sh > /tmp/tbj-wifi.log 2>&1 < /dev/null &
say "wifi launched pid=$!"
exit 0
