#!/bin/bash
# Verify that the kernel used for the ISO provides the USB host controllers,
# USB mass-storage support and filesystem drivers required by the logo import
# wizard.  Built-in (y) options are accepted; modular (m) options must have
# their .ko file collected into the initramfs module directory.
#
#   KVER=$(uname -r) scripts/check_usb_support.sh [module-dir]
#
# The script prints one line per option and exits non-zero when a required
# capability is missing, so a build cannot silently ship without USB.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
KVER="${KVER:-$(uname -r)}"
MODDIR="${1:-$ROOT/build/modules}"

CONFIG=""
for cand in "$ROOT/tools/root/boot/config-$KVER" "/boot/config-$KVER" \
            "/lib/modules/$KVER/build/.config"; do
    if [ -r "$cand" ]; then
        CONFIG="$cand"
        break
    fi
done

have_module() {
    local name="$1"
    compgen -G "$MODDIR/$name.ko*" >/dev/null
}

# option|module-file-stem|required(1/0)|description
CHECKS=(
    "CONFIG_USB|usbcore|1|USB core"
    "CONFIG_USB_XHCI_HCD|xhci-hcd|1|USB 3.x xHCI host controller"
    "CONFIG_USB_STORAGE|usb-storage|1|USB mass-storage class driver"
    "CONFIG_SCSI|scsi_mod|1|SCSI core"
    "CONFIG_BLK_DEV_SD|sd_mod|1|SCSI disk (/dev/sdX)"
    "CONFIG_VFAT_FS|vfat|1|FAT12/16/32"
    "CONFIG_USB_EHCI_HCD|ehci-hcd|0|USB 2.0 EHCI"
    "CONFIG_USB_OHCI_HCD|ohci-hcd|0|USB 1.1/2.0 OHCI"
    "CONFIG_USB_UHCI_HCD|uhci-hcd|0|USB 1.1 UHCI"
    "CONFIG_USB_UAS|uas|0|USB Attached SCSI"
    "CONFIG_EXFAT_FS|exfat|0|exFAT"
    "CONFIG_NTFS3_FS|ntfs3|0|NTFS (ntfs3)"
    "CONFIG_NLS_UTF8|nls_utf8|0|UTF-8 filename conversion"
)

if [ -z "$CONFIG" ]; then
    echo "WARN: kernel config for $KVER not readable; skipping config checks" >&2
fi

fail=0
for entry in "${CHECKS[@]}"; do
    IFS='|' read -r opt mod required desc <<<"$entry"
    value="missing"
    if [ -n "$CONFIG" ]; then
        value="$(sed -n "s/^$opt=//p" "$CONFIG" | head -1)"
        [ -n "$value" ] || value="n"
    fi
    state="ok"
    case "$value" in
        y)
            detail="built-in"
            ;;
        m)
            if have_module "$mod"; then
                detail="module $mod.ko collected"
            else
                detail="module $mod.ko NOT collected"
                state="bad"
            fi
            ;;
        *)
            detail="not enabled"
            state="bad"
            ;;
    esac
    if [ "$state" = "bad" ] && [ "$required" = "0" ]; then
        state="warn"
    fi
    printf '%-7s %-26s %-8s %s\n' "$state" "$opt" "$value" "$detail ($desc)"
    if [ "$state" = "bad" ]; then
        fail=1
    fi
done

if [ "$fail" -ne 0 ]; then
    echo "error: kernel lacks required USB support; install a kernel with USB xHCI/storage and FAT, or enable them as modules" >&2
    exit 1
fi
