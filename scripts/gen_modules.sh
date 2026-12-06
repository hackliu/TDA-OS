#!/bin/bash
# Collect the kernel modules needed for USB keyboards, USB storage, SATA,
# SAS/SCSI, NVMe, eMMC, virtio and VMware virtual storage, decompress them
# and emit modules.h used by the static init.
set -euo pipefail

KVER="${1:?kernel version required}"
OUTDIR="${2:?output module dir required}"
HEADER="${3:?modules.h path required}"

MODS=(usbhid hid_generic usb-storage uas
      vfat fat msdos exfat ntfs3 ntfs nls_utf8 nls_iso8859_1 nls_cp437 nls_ascii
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
        base="${base%.zst}"
        if [[ "$path" == *.zst ]]; then
            zstd -q -d -c "$path" > "$OUTDIR/$base"
        else
            cp -f "$path" "$OUTDIR/$base"
        fi
        printf '    "%s",\n' "$base"
    done < "$TMP"
    echo '    NULL'
    echo '};'
    echo '#endif'
} > "$HEADER"

echo "kernel modules prepared in $OUTDIR"
