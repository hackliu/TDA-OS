#!/bin/bash
# Collect the kernel modules needed for USB keyboards, USB storage, SATA,
# SAS/SCSI, NVMe, eMMC, virtio and VMware virtual storage, decompress them
# and emit modules.h used by the static init.
set -euo pipefail

KVER="${1:?kernel version required}"
OUTDIR="${2:?output module dir required}"
HEADER="${3:?modules.h path required}"

# USB host controllers (xHCI for USB 3.x, EHCI/OHCI/UHCI for USB 2.0/1.1),
# the USB core, mass-storage class drivers, and the SCSI disk layer used by
# usb-storage.  Without these the guest cannot enumerate any USB device even
# when usb-storage itself is present.  modprobe --show-depends expands the
# remaining dependencies in load order.
MODS=(usbcore usb_common xhci_hcd xhci_pci ehci_hcd ehci_pci
      ohci_hcd ohci_pci uhci_hcd
      usb-storage uas usbhid hid hid_generic
      scsi_mod sd_mod
      vfat fat msdos exfat ntfs3 ntfs nls_utf8 nls_iso8859_1 nls_cp437 nls_ascii nls_base
      ahci
      ata_piix nvme vmd mmc_block sdhci sdhci_pci
      virtio_blk virtio_scsi virtio_pci
      vmw_pvscsi mptspi mptsas mpt3sas mpt2sas megaraid_sas hpsa aacraid
      sym53c8xx isci pm80xx mvsas)

mkdir -p "$OUTDIR" "$(dirname "$HEADER")"
TMP="$(mktemp)"
trap 'rm -f "$TMP"' EXIT

for m in "${MODS[@]}"; do
    modprobe -S "$KVER" --show-depends "$m" 2>/dev/null || true
done | awk '$1 == "insmod" { print $2 }' | awk '!seen[$0]++' > "$TMP"

{
    echo '#ifndef TDA_MODULES_H'
    echo '#define TDA_MODULES_H'
    echo 'static const char *const TDA_MODULES[] = {'
    while IFS= read -r path; do
        [ -z "$path" ] && continue
        base="$(basename "$path")"
        case "$path" in
            *.zst) base="${base%.zst}"; zstd -q -d -c "$path" > "$OUTDIR/$base" ;;
            *.xz)  base="${base%.xz}";  xz -dc "$path" > "$OUTDIR/$base" ;;
            *.gz)  base="${base%.gz}";  gzip -dc "$path" > "$OUTDIR/$base" ;;
            *)     cp -f "$path" "$OUTDIR/$base" ;;
        esac
        printf '    "%s",\n' "$base"
    done < "$TMP"
    echo '    NULL'
    echo '};'
    echo '#endif'
} > "$HEADER"

echo "kernel modules prepared in $OUTDIR"
