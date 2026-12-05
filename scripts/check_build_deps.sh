#!/bin/bash
# Check host build prerequisites for TDA-OS.
set -u

ok=0
missing=0

check_cmd() {
    if command -v "$1" >/dev/null 2>&1; then
        printf '  [ok]   %s\n' "$1"
    else
        printf '  [miss] %s\n' "$1"
        missing=1
    fi
}

check_pkg() {
    if pkg-config --exists "$1" 2>/dev/null; then
        printf '  [ok]   pkg-config %s %s\n' "$1" "$(pkg-config --modversion "$1")"
    else
        printf '  [miss] pkg-config %s\n' "$1"
        missing=1
    fi
}

echo "== commands"
for c in gcc make pkg-config python3 grub-mkimage xorriso cpio gzip zstd \
         mkfs.vfat mcopy mmd sgdisk modprobe; do
    check_cmd "$c"
done

echo "== libraries"
for p in freetype2 libpng zlib libbrotlidec; do
    check_pkg "$p"
done

echo "== kernel"
if [ -r "tools/root/boot/vmlinuz-$(uname -r)" ] || [ -r "/boot/vmlinuz-$(uname -r)" ] || [ -r /boot/vmlinuz ]; then
    echo "  [ok]   kernel $(uname -r)"
else
    echo "  [miss] /boot/vmlinuz-$(uname -r)"
    missing=1
fi

if [ "$missing" -ne 0 ]; then
    cat <<'EOF'

Install the missing packages (Ubuntu/Debian):
  sudo apt install build-essential pkg-config libfreetype6-dev libpng-dev \
    zlib1g-dev libbrotli-dev python3 python3-pil grub-pc-bin \
    grub-efi-amd64-bin xorriso mtools dosfstools gdisk cpio gzip zstd kmod \
    linux-image-$(uname -r)
EOF
    exit 1
fi
echo "All build prerequisites found."
