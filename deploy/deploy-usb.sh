#!/bin/bash
# Write the TDA-OS ISO to a USB stick and add a persistent TDA-DATA
# partition in the free space that remains on the stick.
#
#   sudo deploy/deploy-usb.sh [/dev/sdX] [iso-path]
#
# Options:
#   --size SIZE   size of the TDA-DATA partition (default 512M)
#   --yes         do not ask for confirmation
#
# WARNING: the target device is completely overwritten.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ISO="${TDA_ISO:-}"
DEV=""
DATA_SIZE="512M"
ASSUME_YES=0

die() { echo "error: $*" >&2; exit 1; }

usage() {
    sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
    exit "${1:-0}"
}

while [ $# -gt 0 ]; do
    case "$1" in
        --size) DATA_SIZE="${2:?--size needs a value}"; shift 2 ;;
        --yes|-y) ASSUME_YES=1; shift ;;
        --help|-h) usage 0 ;;
        -*) die "unknown option $1" ;;
        *)
            if [ -z "$DEV" ]; then DEV="$1"; else ISO="$1"; fi
            shift ;;
    esac
done

[ -n "$DEV" ] || usage 1
[ "$(id -u)" -eq 0 ] || die "run as root (sudo)"
[ -b "$DEV" ] || die "$DEV is not a block device"
if [ -z "$ISO" ]; then
    # Pick the newest tda-os-*.iso in dist/.
    ISO="$(ls -1 "$ROOT"/dist/tda-os-*-x86_64.iso 2>/dev/null | sort -V | tail -1 || true)"
fi
[ -n "$ISO" ] || die "no tda-os ISO found in $ROOT/dist; run 'make iso' or pass the ISO path"
[ -f "$ISO" ] || die "ISO not found: $ISO"
for tool in dd sgdisk partprobe mkfs.vfat blockdev lsblk stat; do
    command -v "$tool" >/dev/null || die "missing tool: $tool"
done

# Refuse to touch a disk that is in use.
if lsblk -lnpo NAME,MOUNTPOINT "$DEV" 2>/dev/null | awk '$2 != "" {found=1} END {exit !found}'; then
    lsblk -o NAME,SIZE,TYPE,MOUNTPOINT "$DEV"
    die "$DEV (or one of its partitions) is mounted; unmount it first"
fi
if grep -q "^$DEV" /proc/mounts 2>/dev/null; then
    die "$DEV is mounted"
fi

ISO_SIZE=$(stat -c %s "$ISO")
DEV_SIZE=$(blockdev --getsize64 "$DEV")
[ "$DEV_SIZE" -gt $((ISO_SIZE + 64 * 1024 * 1024)) ] || \
    die "device is too small: ISO is $((ISO_SIZE / 1024 / 1024)) MiB and at least 64 MiB free space is required"

echo "Target : $DEV  ($((DEV_SIZE / 1024 / 1024)) MiB)"
echo "Image  : $ISO  ($((ISO_SIZE / 1024 / 1024)) MiB)"
echo "Data   : TDA-DATA, $DATA_SIZE"
lsblk -o NAME,SIZE,TYPE,MODEL,MOUNTPOINT "$DEV" || true
echo
echo "ALL DATA ON $DEV WILL BE DESTROYED."
if [ "$ASSUME_YES" -ne 1 ]; then
    read -r -p "Type YES to continue: " answer
    [ "$answer" = "YES" ] || { echo "aborted"; exit 1; }
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# Keep the GRUB hybrid-MBR boot code.  Partition-table tools rewrite the
# 512-byte system area; restoring the first 440 bytes keeps BIOS boot intact.
dd if="$ISO" of="$TMP/mbr-code.bin" bs=440 count=1 status=none

echo "== writing ISO"
dd if="$ISO" of="$DEV" bs=4M conv=fsync,notrunc status=progress
sync

echo "== enlarging GPT to the end of the device"
sgdisk --move-second-header "$DEV" >/dev/null

echo "== creating TDA-DATA partition"
LAST=$(sgdisk -p "$DEV" | awk '/^ +[0-9]+ +[0-9]+/ { if ($1 > m) m = $1 } END { print m + 0 }')
PARTNUM=$((LAST + 1))
sgdisk --new="$PARTNUM":0:"+$DATA_SIZE" --typecode="$PARTNUM":0700 \
       --change-name="$PARTNUM":TDA-DATA "$DEV" >/dev/null
dd if="$TMP/mbr-code.bin" of="$DEV" bs=440 count=1 conv=notrunc,fsync status=none
partprobe "$DEV" 2>/dev/null || true
udevadm settle 2>/dev/null || true

[ "$(sgdisk -p "$DEV" | awk -v n="$PARTNUM" '$1 == n {print $NF}')" = "TDA-DATA" ] || \
    die "the TDA-DATA partition was not created"
case "$DEV" in
    *[0-9]) PARTDEV="${DEV}p${PARTNUM}" ;;
    *)      PARTDEV="${DEV}${PARTNUM}" ;;
esac
[ -b "$PARTDEV" ] || { sleep 1; partprobe "$DEV" 2>/dev/null || true; sleep 1; }
[ -b "$PARTDEV" ] || die "partition device $PARTDEV did not appear"

echo "== formatting $PARTDEV as FAT32 (label TDA-DATA)"
mkfs.vfat -F 32 -n TDA-DATA "$PARTDEV" >/dev/null
sync

# Prepare the directory tree so administrators can copy logos before first
# boot.  The application creates it as well.
if command -v mmd >/dev/null; then
    mmd -i "$PARTDEV" ::/tda ::/tda/logo 2>/dev/null || true
fi

echo
echo "Done.  Boot the stick in BIOS/CSM or UEFI mode."
echo "Device information is stored on $PARTDEV (/tda/config.ini on the FAT volume)."
