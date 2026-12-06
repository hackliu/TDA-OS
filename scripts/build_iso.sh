#!/bin/bash
# Build the hybrid BIOS+UEFI ISO image.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

KVER="${KVER:-$(uname -r)}"
VERSION="${VERSION:-1.3.1}"
DEV="${DEV:-0}"

KERNEL=""
for cand in "$ROOT/tools/root/boot/vmlinuz-$KVER" "/boot/vmlinuz-$KVER" "/boot/vmlinuz"; do
    if [ -r "$cand" ]; then
        KERNEL="$cand"
        break
    fi
done
if [ -z "$KERNEL" ]; then
    echo "no readable kernel for $KVER; install linux-image-$KVER or copy it to tools/root/boot/" >&2
    exit 1
fi
echo "== kernel: $KERNEL"

TOOLS="$ROOT/tools/root"
if [ -d "$TOOLS/usr/bin" ]; then
    export PATH="$TOOLS/usr/bin:$PATH"
fi
if [ -d "$TOOLS/usr/lib/x86_64-linux-gnu" ]; then
    export LD_LIBRARY_PATH="$TOOLS/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi

GRUB_BIOS="$TOOLS/usr/lib/grub/i386-pc"
[ -d "$GRUB_BIOS" ] || GRUB_BIOS="/usr/lib/grub/i386-pc"
GRUB_EFI="/usr/lib/grub/x86_64-efi"
if [ ! -d "$GRUB_EFI" ]; then
    GRUB_EFI="$TOOLS/usr/lib/grub/x86_64-efi"
fi
FONT="/usr/share/grub/unicode.pf2"
[ -f "$FONT" ] || FONT="$TOOLS/usr/share/grub/unicode.pf2"

# DEV changes preprocessor flags; always rebuild objects so a DEV=1 test
# build cannot leak debug code into a release image.
make -s clean
make -s app install init modules DEV="$DEV"
KVER="$KVER" scripts/check_usb_support.sh "$ROOT/build/modules"

rm -rf build/initramfs build/iso build/grub build/install
mkdir -p build/initramfs/{app,install,modules,proc,sys,dev,tmp,run,data}
mkdir -p build/iso/boot/grub/fonts build/iso/EFI/BOOT build/grub build/install dist
cat > build/iso/EFI/BOOT/README.TXT <<'EOF'
TDA-OS UEFI boot files live in the GPT EFI System Partition (ESP) and in the
El Torito UEFI image.  This ISO9660 directory intentionally contains no
fallback BOOTX64.EFI: write the image with Rufus in DD mode so that the
tested hybrid MBR and GPT ESP are preserved.  See README.md.
EOF

install -m 0755 build/init/init build/initramfs/init
install -m 0755 build/app/tda-ui build/initramfs/app/tda-ui
install -m 0755 build/app/tda-install build/initramfs/app/tda-install
install -m 0644 assets/TdaSans.otf build/initramfs/app/TdaSans.otf
install -m 0644 assets/pinyin.bin build/initramfs/app/pinyin.bin
install -m 0644 assets/Logo.png build/initramfs/app/Logo.png
install -m 0644 assets/GB.png build/initramfs/app/GB.png
install -m 0644 assets/Login.png build/initramfs/app/Login.png
install -m 0644 assets/logo.png build/initramfs/app/logo.png
cp -f build/modules/*.ko build/initramfs/modules/

CMDLINE="quiet loglevel=0 consoleblank=0 panic=10 oops=panic vt.global_cursor_default=0"
if [ "$DEV" = "1" ]; then
    CMDLINE="$CMDLINE console=ttyS0,115200 loglevel=7"
fi

cat > build/grub/early.cfg <<EOF
set timeout=0
set timeout_style=hidden
set default=0
set pager=0
set color_normal=black/black
set color_highlight=black/black
insmod all_video
set gfxmode=1920x1080,1600x900,1440x900,1366x768,1280x1024,1024x768,800x600,auto
set gfxpayload=keep
search --no-floppy --file --set=root /boot/vmlinuz
insmod gfxterm
loadfont /boot/grub/fonts/unicode.pf2
terminal_output gfxterm
menuentry "TDA-OS" {
    linux /boot/vmlinuz $CMDLINE
    initrd /boot/initrd.img
}
EOF
cp build/grub/early.cfg build/iso/boot/grub/grub.cfg

MODULES_COMMON="normal linux search search_fs_file search_label part_gpt part_msdos iso9660 fat configfile echo test reboot halt sleep all_video gfxterm font terminal"
MODULES_BIOS="$MODULES_COMMON biosdisk vbe video"
MODULES_EFI="$MODULES_COMMON"

echo "== building GRUB BIOS core"
grub-mkimage -O i386-pc -d "$GRUB_BIOS" -o build/grub/core-bios.img \
    -p /boot/grub -c build/grub/early.cfg $MODULES_BIOS
cat "$GRUB_BIOS/cdboot.img" build/grub/core-bios.img > build/iso/boot/grub/eltorito.img

echo "== building GRUB EFI core"
grub-mkimage -O x86_64-efi -d "$GRUB_EFI" -o build/grub/BOOTX64.EFI \
    -p /boot/grub -c build/grub/early.cfg $MODULES_EFI

echo "== building disk-install payload"
install -m 0644 "$KERNEL" build/install/vmlinuz
install -m 0644 build/grub/BOOTX64.EFI build/install/BOOTX64.EFI
install -m 0644 build/grub/early.cfg build/install/grub.cfg
install -m 0644 "$GRUB_BIOS/boot.img" build/install/bios-boot.img
[ -f "$FONT" ] && install -m 0644 "$FONT" build/install/unicode.pf2
grub-mkimage -O i386-pc -d "$GRUB_BIOS" -o build/install/bios-core.img \
    -p "(hd0,gpt2)/boot/grub" -c build/grub/early.cfg $MODULES_BIOS
CORE_SIZE=$(stat -c %s build/install/bios-core.img)
if [ "$CORE_SIZE" -gt 1048576 ]; then
    echo "GRUB BIOS core is ${CORE_SIZE} bytes, larger than the 1 MiB BIOS boot partition" >&2
    exit 1
fi
for f in vmlinuz BOOTX64.EFI grub.cfg bios-boot.img bios-core.img; do
    install -m 0644 "build/install/$f" "build/initramfs/install/$f"
done
[ -f build/install/unicode.pf2 ] && \
    install -m 0644 build/install/unicode.pf2 build/initramfs/install/unicode.pf2

echo "== building initramfs"
pack_initramfs() {
    (cd build/initramfs && find . -print0 | cpio --null -o --format=newc 2>/dev/null | gzip -9) \
        > build/initrd.img
}
pack_initramfs
# The disk installer ships the base initramfs as its payload.  Nested once,
# it lets a disk-installed system write a complete ESP on another disk.
install -m 0644 build/initrd.img build/initramfs/install/initrd.img
pack_initramfs
ls -lh build/initrd.img

install -m 0644 "$KERNEL" build/iso/boot/vmlinuz
install -m 0644 build/initrd.img build/iso/boot/initrd.img
[ -f "$FONT" ] && install -m 0644 "$FONT" build/iso/boot/grub/fonts/unicode.pf2

echo "== building EFI system partition image"
rm -f build/efi.img
truncate -s 16M build/efi.img
mkfs.vfat -F 16 -n TDA-EFI build/efi.img >/dev/null
mmd -i build/efi.img ::/EFI ::/EFI/BOOT ::/boot ::/boot/grub
mcopy -i build/efi.img build/grub/BOOTX64.EFI ::/EFI/BOOT/BOOTX64.EFI
mcopy -i build/efi.img build/grub/early.cfg ::/boot/grub/grub.cfg
# Keep the UEFI FAT image under a name that does not look like Rufus'
# "efi*.img" ISO-mode marker.  Rufus then treats this hybrid image as a
# pure DD image (write_as_image), preserving the tested BIOS MBR and GPT
# ESP byte-for-byte instead of installing its own version-specific GRUB
# core.  ISO Image mode cannot provide BIOS boot for an image whose GRUB
# modules come from a different GRUB release than Rufus' embedded core.
cp build/efi.img build/iso/boot/grub/uefi.img

if [ -d docs ]; then
    mkdir -p build/iso/docs/images
    cp -f docs/*.md build/iso/docs/ 2>/dev/null || true
    cp -f docs/images/*.png build/iso/docs/images/ 2>/dev/null || true
fi
for f in README.md LICENSE LICENSE-NOTICE.md CHANGELOG.md SECURITY.md CONTRIBUTING.md; do
    [ -f "$f" ] && install -m 0644 "$f" "build/iso/$f"
done
if [ -d config ]; then
    mkdir -p build/iso/config
    cp -f config/* build/iso/config/ 2>/dev/null || true
fi
cat > build/iso/README.txt <<EOF
TDA-OS ${VERSION}
Disabled-device warning system for x86_64 (BIOS + UEFI).

Boot the image from CD/DVD, USB or a virtual optical drive.  On Windows,
write it with Rufus 4.x in DD Image mode: ISO Image mode rebuilds the boot
records and may break BIOS/Legacy boot.  To enable persistent device
information, create a FAT32 partition labelled TDA-DATA on the boot USB
(see docs/01-deployment.md or run deploy/deploy-usb.sh).

Administrators can also install the system to an internal hard disk or SSD:
log in, open "About -> Install to disk", select the target disk and confirm.
After installation the boot medium can be removed and the disk boots in both
BIOS and UEFI mode (see docs/06-install-to-disk.md).
EOF

echo "== building hybrid ISO"
# Guard the Rufus DD-only contract: any of these markers makes Rufus offer
# ISO Image mode, which cannot preserve our BIOS GRUB core across versions.
if find build/iso -type f -iname 'efi*.img' | grep -q .; then
    echo "Rufus ISO-mode marker efi*.img found in ISO tree" >&2
    exit 1
fi
if find build/iso/EFI/BOOT -type f -iname '*.efi' 2>/dev/null | grep -q .; then
    echo "Rufus ISO-mode marker EFI/BOOT/*.efi found in ISO tree" >&2
    exit 1
fi
if [ -d build/iso/boot/grub/i386-pc ]; then
    echo "Rufus ISO-mode GRUB module tree found in ISO tree" >&2
    exit 1
fi
ISO="dist/tda-os-${VERSION}-x86_64.iso"
rm -f "$ISO"
xorriso -as mkisofs \
    -r -J -joliet-long \
    -V TDAOS \
    -b boot/grub/eltorito.img \
    -no-emul-boot -boot-load-size 4 -boot-info-table --grub2-boot-info \
    -eltorito-alt-boot \
    -e boot/grub/uefi.img -no-emul-boot \
    --grub2-mbr "$GRUB_BIOS/boot_hybrid.img" \
    --protective-msdos-label \
    -efi-boot-part --efi-boot-image \
    -o "$ISO" build/iso
ls -lh "$ISO"
( cd dist && sha256sum "$(basename "$ISO")" ) | tee "$ISO.sha256"
echo "ISO ready: $ROOT/$ISO"
