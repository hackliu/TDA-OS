#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "font.h"
#include "gfx.h"
#include "input.h"
#include "util.h"

/*
 * Disk installer for TDA-OS.
 *
 * Creates a GPT with:
 *   p1  BIOS boot partition (1 MiB, GRUB core image)
 *   p2  EFI system partition (64 MiB FAT32, label TDA-EFI)
 *   p3  TDA-DATA (FAT32, label TDA-DATA, up to 2 GiB)
 *
 * The ESP receives GRUB EFI, kernel, initramfs and grub.cfg.  The MBR gets
 * GRUB boot.img patched to load core.img from p1, so the disk boots in both
 * BIOS and UEFI mode without the ISO.
 */

#define DESIGN_W 1920
#define DESIGN_H 1080

#define BIOS_START 2048ULL
#define BIOS_SECTORS 2048ULL
#define ESP_START 4096ULL
#define ESP_SECTORS (128ULL * 1024 * 1024 / 512)
#define DATA_START (ESP_START + ESP_SECTORS)
#define DATA_MAX_SECTORS (2ULL * 1024 * 1024 * 1024 / 512)
#define DATA_MIN_SECTORS (256ULL * 1024 * 1024 / 512)
#define MIN_DISK_SECTORS (512ULL * 1024 * 1024 / 512)

#define COL_BG_TOP 0xFF080D16u
#define COL_BG_BOTTOM 0xFF04070Cu
#define COL_PANEL 0xFF101827u
#define COL_PANEL2 0xFF16233Bu
#define COL_BORDER 0xFF26364Fu
#define COL_TEXT 0xFFF2F5FAu
#define COL_MUTED 0xFF8C99ACu
#define COL_DIM 0xFF5D6B80u
#define COL_ACCENT 0xFFE5484Du
#define COL_AMBER 0xFFF5A524u
#define COL_GREEN 0xFF35C28Fu
#define COL_BLUE 0xFF3B82F6u
#define COL_WHITE_DIM 0xFFCBD5E1u

typedef struct {
    char name[64];
    char dev[80];
    uint64_t sectors;
    char model[128];
    char iface[64];
    char table[16];
    int nparts;
    char parts[256];
} Disk;

typedef enum {
    INST_LIST = 0,
    INST_CONFIRM,
    INST_PROGRESS,
    INST_DONE,
    INST_ERROR
} InstScreen;

typedef struct {
    Gfx g;
    Font *font;
    Input *input;
    const char *asset_dir;
    const char *install_dir;
    double scale;
    int ox, oy;
    int quit;
    int rc;
    InstScreen screen;
    Disk *disks;
    int ndisks;
    int sel;
    int scroll;
    char confirm[8];
    int confirm_len;
    char status[512];
    char error[512];
    char log_path[256];
    int progress_step;
} Inst;

static int TX(const Inst *in, int v)
{
    return in->ox + (int)(v * in->scale);
}

static int TY(const Inst *in, int v)
{
    return in->oy + (int)(v * in->scale);
}

static int TS(const Inst *in, int v)
{
    int n = (int)(v * in->scale);
    return n < 1 ? 1 : n;
}

static void text(Inst *in, int x, int y, int px, uint32_t color, const char *s)
{
    font_draw(&in->g, in->font, TX(in, x), TY(in, y), TS(in, px), color, s);
}

static void text_clip(Inst *in, int x, int y, int px, uint32_t color,
                      const char *s, int xmin, int xmax)
{
    int pxsz = TS(in, px);
    int cx = TX(in, x);
    int limit = TX(in, xmax);
    int start = TX(in, xmin);
    uint32_t cp;
    while (*s) {
        int n = utf8_decode(s, &cp);
        if (n <= 0) {
            s++;
            continue;
        }
        int w = font_char_width(in->font, cp, pxsz);
        if (cx >= start && cx + w <= limit) {
            font_draw_char(&in->g, in->font, cx, TY(in, y), pxsz, color, cp);
        }
        cx += w;
        if (cx > limit + w) {
            break;
        }
        s += n;
    }
}

static uint32_t crc32_bytes(const void *data, size_t len)
{
    const uint8_t *p = data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1)));
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put_u64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static void text_wrap(Inst *in, int x, int y, int px, uint32_t color,
                      const char *s, int maxw, int maxlines)
{
    char **lines = NULL;
    int n = font_wrap(in->font, s, TS(in, px), TS(in, maxw), &lines, maxlines, "…");
    int step = (int)(px * 1.38);
    for (int i = 0; i < n; i++) {
        text(in, x, y + i * step, px, color, lines[i]);
        free(lines[i]);
    }
    free(lines);
}

static int pwrite_all(int fd, const void *buf, size_t len, uint64_t off)
{
    const uint8_t *p = buf;
    while (len > 0) {
        ssize_t n = pwrite(fd, p, len, (off_t)off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        p += n;
        off += (uint64_t)n;
        len -= (size_t)n;
    }
    return 0;
}

static int copy_file(const char *src, const char *dst)
{
    int in = open(src, O_RDONLY | O_CLOEXEC);
    if (in < 0) {
        return -1;
    }
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (out < 0) {
        close(in);
        return -1;
    }
    uint8_t buf[65536];
    int rc = 0;
    for (;;) {
        ssize_t n = read(in, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            rc = -1;
            break;
        }
        if (n == 0) {
            break;
        }
        ssize_t off = 0;
        while (off < n) {
            ssize_t w = write(out, buf + off, (size_t)(n - off));
            if (w < 0) {
                if (errno == EINTR) {
                    continue;
                }
                rc = -1;
                break;
            }
            off += w;
        }
        if (rc != 0) {
            break;
        }
    }
    if (rc == 0 && fsync(out) < 0) {
        rc = -1;
    }
    close(out);
    close(in);
    return rc;
}

static int read_sys_u64(const char *path, uint64_t *out)
{
    size_t len = 0;
    char *s = read_file(path, &len, 4096);
    if (!s) {
        return -1;
    }
    char *end = NULL;
    errno = 0;
    unsigned long long v = strtoull(s, &end, 10);
    free(s);
    if (errno != 0 || end == s) {
        return -1;
    }
    *out = (uint64_t)v;
    return 0;
}

static void read_trim(const char *path, char *out, size_t n)
{
    out[0] = '\0';
    size_t len = 0;
    char *s = read_file(path, &len, 4096);
    if (!s) {
        return;
    }
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r' || s[len - 1] == ' ')) {
        s[--len] = '\0';
    }
    snprintf(out, n, "%s", s);
    free(s);
}

static void init_log(Inst *in)
{
    if (access("/data/tda", F_OK) == 0) {
        snprintf(in->log_path, sizeof(in->log_path), "/data/tda/install.log");
    } else {
        ensure_dir("/run");
        ensure_dir("/run/tda");
        snprintf(in->log_path, sizeof(in->log_path), "/run/tda/install.log");
    }
}

static void inst_log(Inst *in, const char *fmt, ...)
{
    if (!in->log_path[0]) {
        return;
    }
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    char stamp[64];
    format_time_now(stamp, sizeof(stamp));
    char line[1200];
    snprintf(line, sizeof(line), "%s [INSTALL] %s\n", stamp, msg);
    append_file(in->log_path, line, strlen(line));
    fputs(line, stderr);
}

static int skip_block(const char *name)
{
    static const char *const prefixes[] = {
        "loop", "ram", "zram", "sr", "dm-", "md", "fd", "nbd"
    };
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        if (strncmp(name, prefixes[i], strlen(prefixes[i])) == 0) {
            return 1;
        }
    }
    return 0;
}

static void disk_for_partition(const char *part, char *out, size_t n)
{
    char tmp[128];
    snprintf(tmp, sizeof(tmp), "%s", part);
    char *slash = strrchr(tmp, '/');
    char *name = slash ? slash + 1 : tmp;
    size_t len = strlen(name);
    if (strncmp(name, "nvme", 4) == 0 || strncmp(name, "mmcblk", 6) == 0) {
        char *p = strrchr(name, 'p');
        if (p && p[1] >= '0' && p[1] <= '9') {
            len = (size_t)(p - name);
        }
    } else {
        while (len > 0 && name[len - 1] >= '0' && name[len - 1] <= '9') {
            len--;
        }
    }
    snprintf(out, n, "%.*s", (int)len, name);
}

static char running_disk[64];
static char boot_disk[64];

static void find_running_disk(void)
{
    size_t len = 0;
    char *data = read_file("/proc/mounts", &len, 1 << 20);
    if (!data) {
        return;
    }
    char *save = NULL;
    for (char *line = strtok_r(data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char dev[256], mnt[256];
        if (sscanf(line, "%255s %255s", dev, mnt) != 2) {
            continue;
        }
        if (strcmp(mnt, "/data") == 0 && strncmp(dev, "/dev/", 5) == 0) {
            disk_for_partition(dev, running_disk, sizeof(running_disk));
            break;
        }
    }
    free(data);
}

static int disk_is_mounted(const char *name)
{
    size_t len = 0;
    char *data = read_file("/proc/mounts", &len, 1 << 20);
    if (!data) {
        return 0;
    }
    int found = 0;
    char *save = NULL;
    for (char *line = strtok_r(data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char dev[256], mnt[256];
        if (sscanf(line, "%255s %255s", dev, mnt) != 2 ||
            strncmp(dev, "/dev/", 5) != 0) {
            continue;
        }
        char disk[64];
        disk_for_partition(dev, disk, sizeof(disk));
        if (strcmp(disk, name) == 0) {
            found = 1;
            break;
        }
    }
    free(data);
    return found;
}

/* A hybrid ISO written to a USB stick still carries its ISO 9660 primary
 * volume descriptor on the whole-disk device.  Recognise the TDA-OS
 * volume so the running boot stick can never be offered as an install
 * target, even when it has no TDA-DATA partition. */
static int disk_has_iso_label(const char *name)
{
    char path[128];
    snprintf(path, sizeof(path), "/dev/%s", name);
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        return 0;
    }
    uint8_t pvd[2048];
    ssize_t n = pread(fd, pvd, sizeof(pvd), 16 * 2048);
    close(fd);
    if (n != (ssize_t)sizeof(pvd) || pvd[0] != 1 || memcmp(pvd + 1, "CD001", 5) != 0) {
        return 0;
    }
    char label[33];
    memcpy(label, pvd + 40, 32);
    label[32] = '\0';
    for (int i = 31; i >= 0 && (label[i] == ' ' || label[i] == '\0'); i--) {
        label[i] = '\0';
    }
    return strcmp(label, "TDAOS") == 0;
}

static void find_boot_disk(void)
{
    DIR *d = opendir("/sys/class/block");
    if (!d) {
        return;
    }
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        const char *name = de->d_name;
        if (name[0] == '.' || skip_block(name)) {
            continue;
        }
        char path[256];
        snprintf(path, sizeof(path), "/sys/class/block/%s/partition", name);
        if (access(path, F_OK) == 0) {
            continue;
        }
        snprintf(path, sizeof(path), "/sys/class/block/%s/size", name);
        uint64_t sectors = 0;
        if (read_sys_u64(path, &sectors) < 0 || sectors < 1024) {
            continue;
        }
        if (disk_has_iso_label(name)) {
            snprintf(boot_disk, sizeof(boot_disk), "%s", name);
            break;
        }
    }
    closedir(d);
}

static void detect_interface(const char *name, char *out, size_t n)
{
    char path[256], target[1024];
    target[0] = '\0';
    snprintf(path, sizeof(path), "/sys/class/block/%s", name);
    ssize_t len = readlink(path, target, sizeof(target) - 1);
    if (len > 0) {
        target[len] = '\0';
    }

    /* The block driver of a SCSI disk is always "sd"; the actual host
     * adapter (ahci, mptspi, vmw_pvscsi, sym53c8xx, ...) is described by
     * its scsi_host.  This distinguishes VMware LSI/PVSCSI from generic
     * SCSI in the target list. */
    char host_driver[64] = "";
    char *hp = strstr(target, "/host");
    if (hp) {
        int host = atoi(hp + 5);
        snprintf(path, sizeof(path), "/sys/class/scsi_host/host%d/proc_name", host);
        read_trim(path, host_driver, sizeof(host_driver));
    }

    if (strstr(target, "/usb")) {
        snprintf(out, n, "USB");
    } else if (strstr(target, "/nvme")) {
        snprintf(out, n, "NVMe");
    } else if (strstr(target, "/mmc")) {
        snprintf(out, n, "eMMC/SD");
    } else if (strstr(target, "virtio")) {
        snprintf(out, n, "VirtIO");
    } else if (strcmp(host_driver, "ahci") == 0 ||
               strcmp(host_driver, "ata_piix") == 0) {
        snprintf(out, n, "SATA");
    } else if (strcmp(host_driver, "vmw_pvscsi") == 0) {
        snprintf(out, n, "VMware PVSCSI");
    } else if (strcmp(host_driver, "mptspi") == 0 ||
               strcmp(host_driver, "mptsas") == 0 ||
               strcmp(host_driver, "mpt3sas") == 0 ||
               strcmp(host_driver, "mpt2sas") == 0 ||
               strcmp(host_driver, "isci") == 0 ||
               strcmp(host_driver, "pm80xx") == 0) {
        snprintf(out, n, "SAS/SCSI");
    } else if (strcmp(host_driver, "megaraid_sas") == 0 ||
               strcmp(host_driver, "aacraid") == 0) {
        snprintf(out, n, "RAID");
    } else if (strcmp(host_driver, "hpsa") == 0) {
        snprintf(out, n, "SAS (HPSA)");
    } else if (strcmp(host_driver, "sym53c8xx") == 0) {
        snprintf(out, n, "SCSI (LSI)");
    } else if (host_driver[0]) {
        snprintf(out, n, "SCSI (%s)", host_driver);
    } else {
        char driver[256];
        driver[0] = '\0';
        snprintf(path, sizeof(path), "/sys/class/block/%s/device/driver", name);
        len = readlink(path, driver, sizeof(driver) - 1);
        if (len > 0) {
            driver[len] = '\0';
            char *slash = strrchr(driver, '/');
            if (slash) {
                memmove(driver, slash + 1, strlen(slash + 1) + 1);
            }
        }
        if (strcmp(driver, "virtio_blk") == 0) {
            snprintf(out, n, "VirtIO");
        } else if (strstr(target, "/ata")) {
            snprintf(out, n, "SATA/ATA");
        } else if (driver[0]) {
            snprintf(out, n, "SCSI (%s)", driver);
        } else {
            snprintf(out, n, "Block");
        }
    }
}

static void fmt_part_size(uint64_t sectors, char *out, size_t n)
{
    double mib = (double)sectors * 512.0 / (1024.0 * 1024.0);
    if (mib >= 1024.0) {
        snprintf(out, n, "%.1fG", mib / 1024.0);
    } else {
        snprintf(out, n, "%.0fM", mib);
    }
}

static void describe_partitions(const char *name, Disk *dk)
{
    dk->nparts = 0;
    dk->parts[0] = '\0';
    /* Partition table type (informational only; the installer rewrites it). */
    char dev[96];
    snprintf(dev, sizeof(dev), "/dev/%s", name);
    int fd = open(dev, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd >= 0) {
        uint8_t b[1024];
        ssize_t r = pread(fd, b, sizeof(b), 0);
        close(fd);
        if (r == (ssize_t)sizeof(b) && memcmp(b + 512, "EFI PART", 8) == 0) {
            snprintf(dk->table, sizeof(dk->table), "GPT");
        } else if (r == (ssize_t)sizeof(b) && b[510] == 0x55 && b[511] == 0xAA) {
            snprintf(dk->table, sizeof(dk->table), "MBR");
        } else {
            snprintf(dk->table, sizeof(dk->table), "raw");
        }
    } else {
        snprintf(dk->table, sizeof(dk->table), "?");
    }

    char dir[256];
    snprintf(dir, sizeof(dir), "/sys/class/block/%s", name);
    DIR *d = opendir(dir);
    struct {
        int num;
        char name[64];
        uint64_t sectors;
    } parts[64];
    int n = 0;
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL && n < 64) {
            if (de->d_name[0] == '.') {
                continue;
            }
            char p[512];
            snprintf(p, sizeof(p), "%s/%s/partition", dir, de->d_name);
            uint64_t pnum = 0;
            if (read_sys_u64(p, &pnum) < 0 || pnum < 1 || pnum > 128) {
                continue;
            }
            parts[n].num = (int)pnum;
            snprintf(parts[n].name, sizeof(parts[n].name), "%s", de->d_name);
            snprintf(p, sizeof(p), "%s/%s/size", dir, de->d_name);
            uint64_t sectors = 0;
            read_sys_u64(p, &sectors);
            parts[n].sectors = sectors;
            n++;
        }
        closedir(d);
    }
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            if (parts[j].num < parts[i].num) {
                int tn = parts[i].num;
                char tname[64];
                snprintf(tname, sizeof(tname), "%s", parts[i].name);
                uint64_t ts = parts[i].sectors;
                parts[i].num = parts[j].num;
                snprintf(parts[i].name, sizeof(parts[i].name), "%s", parts[j].name);
                parts[i].sectors = parts[j].sectors;
                parts[j].num = tn;
                snprintf(parts[j].name, sizeof(parts[j].name), "%s", tname);
                parts[j].sectors = ts;
            }
        }
    }
    dk->nparts = n;
    size_t off = 0;
    for (int i = 0; i < n && off + 1 < sizeof(dk->parts); i++) {
        char sz[32];
        fmt_part_size(parts[i].sectors, sz, sizeof(sz));
        int w = snprintf(dk->parts + off, sizeof(dk->parts) - off,
                         "%sp%d %s", i ? " · " : "", parts[i].num, sz);
        if (w < 0) {
            break;
        }
        off += (size_t)w;
        if (i == 3 && i + 1 < n) {
            snprintf(dk->parts + off, sizeof(dk->parts) - off, " · +%d", n - i - 1);
            break;
        }
    }
    if (n == 0) {
        snprintf(dk->parts, sizeof(dk->parts), "无分区 / unpartitioned");
    }
}

static int cmp_disk(const void *a, const void *b)
{
    return strcmp(((const Disk *)a)->name, ((const Disk *)b)->name);
}

static int scan_disks(Inst *in)
{
    free(in->disks);
    in->disks = NULL;
    in->ndisks = 0;
    in->sel = 0;
    in->scroll = 0;

    DIR *d = opendir("/sys/class/block");
    if (!d) {
        return -1;
    }
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        const char *name = de->d_name;
        if (name[0] == '.' || skip_block(name)) {
            continue;
        }
        char path[256];
        snprintf(path, sizeof(path), "/sys/class/block/%s/partition", name);
        if (access(path, F_OK) == 0) {
            continue;
        }
        snprintf(path, sizeof(path), "/sys/class/block/%s/size", name);
        uint64_t sectors = 0;
        if (read_sys_u64(path, &sectors) < 0 || sectors < MIN_DISK_SECTORS) {
            continue;
        }
        snprintf(path, sizeof(path), "/sys/class/block/%s/queue/logical_block_size", name);
        uint64_t lbs = 512;
        if (read_sys_u64(path, &lbs) == 0 && lbs != 512) {
            continue; /* 4Kn disks need a different on-disk layout */
        }
        if (running_disk[0] && strcmp(name, running_disk) == 0) {
            continue; /* never install onto the running system disk */
        }
        if (boot_disk[0] && strcmp(name, boot_disk) == 0) {
            continue; /* never overwrite the ISO/USB medium we booted from */
        }
        if (disk_is_mounted(name)) {
            continue;
        }
        snprintf(path, sizeof(path), "/sys/class/block/%s/ro", name);
        uint64_t ro = 0;
        read_sys_u64(path, &ro);
        if (ro == 1) {
            continue;
        }
        in->disks = xrealloc(in->disks, ((size_t)in->ndisks + 1) * sizeof(Disk));
        Disk *dk = &in->disks[in->ndisks++];
        memset(dk, 0, sizeof(*dk));
        snprintf(dk->name, sizeof(dk->name), "%s", name);
        snprintf(dk->dev, sizeof(dk->dev), "/dev/%s", name);
        dk->sectors = sectors;
        snprintf(path, sizeof(path), "/sys/class/block/%s/device/model", name);
        read_trim(path, dk->model, sizeof(dk->model));
        if (!dk->model[0]) {
            snprintf(path, sizeof(path), "/sys/class/block/%s/device/vendor", name);
            read_trim(path, dk->model, sizeof(dk->model));
        }
        if (!dk->model[0]) {
            snprintf(dk->model, sizeof(dk->model), "Disk %s", name);
        }
        detect_interface(name, dk->iface, sizeof(dk->iface));
        if (!dk->model[0] || (dk->model[0] == '0' && dk->model[1] == 'x')) {
            snprintf(dk->model, sizeof(dk->model), "%s disk", dk->iface);
        }
        describe_partitions(name, dk);
    }
    closedir(d);
    if (in->ndisks > 1) {
        qsort(in->disks, (size_t)in->ndisks, sizeof(Disk), cmp_disk);
    }
    return 0;
}

static void fmt_gib(uint64_t sectors, char *out, size_t n)
{
    double gib = (double)sectors * 512.0 / (1024.0 * 1024.0 * 1024.0);
    snprintf(out, n, "%.1f GiB", gib);
}

static void render(Inst *in)
{
    char line[512];
    gfx_gradient(&in->g, 0, 0, in->g.w, in->g.h, COL_BG_TOP, COL_BG_BOTTOM);
    gfx_fill(&in->g, 0, 0, in->g.w, TS(in, 8), COL_ACCENT);

    if (in->screen == INST_LIST) {
        text(in, 140, 110, 52, COL_TEXT, "安装 TDA-OS 到硬盘");
        text(in, 140, 158, 26, COL_MUTED, "Install TDA-OS to a hard disk or SSD");
        text(in, 140, 232, 22, COL_AMBER,
             "安装将清除目标磁盘上的全部分区与数据。请先确认已选择正确的磁盘。");
        text(in, 140, 264, 20, COL_DIM,
             "The selected disk will be repartitioned and all data on it will be erased.");

        if (in->ndisks == 0) {
            gfx_fill_round(&in->g, TX(in, 140), TY(in, 340), TS(in, 1640), TS(in, 220),
                           TS(in, 16), COL_PANEL);
            gfx_outline_round(&in->g, TX(in, 140), TY(in, 340), TS(in, 1640), TS(in, 220),
                              TS(in, 16), TS(in, 2), COL_BORDER);
            text(in, 180, 405, 28, COL_AMBER, "未找到可安装的磁盘。");
            text(in, 180, 445, 22, COL_MUTED,
                 "支持 SATA / SAS / SCSI / NVMe / USB / eMMC / virtio / VMware PVSCSI。");
            text(in, 180, 480, 20, COL_DIM,
                 "请检查 BIOS 中 SATA 模式（AHCI）、磁盘是否已挂载，或按 R 刷新。");
        } else {
            int visible = 5;
            if (in->sel < in->scroll) {
                in->scroll = in->sel;
            }
            if (in->sel >= in->scroll + visible) {
                in->scroll = in->sel - visible + 1;
            }
            text(in, 180, 314, 17, COL_DIM, "设备 / Device");
            text(in, 400, 314, 17, COL_DIM, "型号 / Model");
            text(in, 1030, 314, 17, COL_DIM, "接口 / Interface");
            text(in, 1340, 314, 17, COL_DIM, "容量 / Capacity");
            text(in, 1600, 314, 17, COL_DIM, "分区 / Partitions");
            for (int i = in->scroll; i < in->ndisks && i < in->scroll + visible; i++) {
                int y = 336 + (i - in->scroll) * 122;
                int selected = (i == in->sel);
                gfx_fill_round(&in->g, TX(in, 140), TY(in, y), TS(in, 1640), TS(in, 106),
                               TS(in, 12), selected ? COL_PANEL2 : COL_PANEL);
                if (selected) {
                    gfx_outline_round(&in->g, TX(in, 140), TY(in, y), TS(in, 1640),
                                      TS(in, 106), TS(in, 12), TS(in, 2), COL_BLUE);
                }
                text(in, 180, y + 38, 26, selected ? COL_TEXT : COL_WHITE_DIM,
                     in->disks[i].dev);
                text_clip(in, 400, y + 38, 22, COL_MUTED, in->disks[i].model,
                          400, 1000);
                text(in, 1030, y + 38, 20, COL_WHITE_DIM, in->disks[i].iface);
                fmt_gib(in->disks[i].sectors, line, sizeof(line));
                text(in, 1340, y + 38, 23, selected ? COL_TEXT : COL_WHITE_DIM, line);
                snprintf(line, sizeof(line), "%d", in->disks[i].nparts);
                text(in, 1600, y + 38, 23, selected ? COL_TEXT : COL_WHITE_DIM, line);
                snprintf(line, sizeof(line), "%s · %s", in->disks[i].table,
                         in->disks[i].parts);
                text_clip(in, 400, y + 82, 17, COL_DIM, line, 400, 1810);
            }
        }
        text(in, 140, 1010, 22, COL_DIM,
             "↑↓ 选择 · Enter 确认目标 · R 刷新磁盘 · Esc 取消 / Select, Enter, R to refresh, Esc to cancel");
    } else if (in->screen == INST_CONFIRM) {
        Disk *dk = &in->disks[in->sel];
        char size[64];
        fmt_gib(dk->sectors, size, sizeof(size));
        gfx_fill_round(&in->g, TX(in, 260), TY(in, 150), TS(in, 1400), TS(in, 780),
                       TS(in, 22), COL_PANEL);
        gfx_outline_round(&in->g, TX(in, 260), TY(in, 150), TS(in, 1400), TS(in, 780),
                          TS(in, 22), TS(in, 2), COL_ACCENT);
        text(in, 320, 250, 40, COL_ACCENT, "确认清除磁盘 / Confirm disk erase");
        snprintf(line, sizeof(line), "%s  ·  %s  ·  %s", dk->dev, dk->model, size);
        text_clip(in, 320, 310, 27, COL_TEXT, line, 320, 1680);
        snprintf(line, sizeof(line), "接口 %s · %s · %d 个分区", dk->iface,
                 dk->table, dk->nparts);
        text(in, 320, 348, 20, COL_MUTED, line);
        snprintf(line, sizeof(line), "现有分区：%s", dk->parts);
        text_clip(in, 320, 378, 18, COL_DIM, line, 320, 1680);
        text(in, 320, 420, 22, COL_MUTED,
             "将创建：BIOS 引导分区 1 MiB、EFI 系统分区 128 MiB、TDA-DATA 数据分区。");
        text(in, 320, 452, 21, COL_MUTED,
             "Creates a BIOS boot partition, an EFI system partition and TDA-DATA.");
        text(in, 320, 500, 22, COL_AMBER,
             "该磁盘上的所有现有分区、操作系统和数据都将被永久删除！");
        text(in, 320, 532, 20, COL_AMBER,
             "All existing partitions, operating systems and data will be destroyed.");
        text(in, 320, 600, 24, COL_TEXT,
             "如确认，请输入 YES 后按 Enter / Type YES and press Enter:");
        int bx = 320, by = 636;
        gfx_fill_round(&in->g, TX(in, bx), TY(in, by), TS(in, 620), TS(in, 74),
                       TS(in, 10), 0xFF0A111Du);
        gfx_outline_round(&in->g, TX(in, bx), TY(in, by), TS(in, 620), TS(in, 74),
                          TS(in, 10), TS(in, 2), COL_BLUE);
        text(in, bx + 24, by + 50, 30, COL_TEXT, in->confirm);
        if (input_caps_lock(in->input)) {
            text(in, 970, 680, 18, COL_AMBER,
                 "Caps Lock 已开启；确认字母自动大写 / Caps Lock ON; letters are capitalised");
        }
        text(in, 320, 770, 18, COL_DIM, "安装日志 / Install log:");
        text_clip(in, 560, 770, 18, COL_DIM, in->log_path, 560, 1680);
        text(in, 320, 830, 21, COL_DIM,
             "Esc 取消 / Cancel · Enter 开始安装 / Start installation");
    } else if (in->screen == INST_PROGRESS) {
        text(in, 140, 110, 52, COL_TEXT, "正在安装 / Installing");
        text(in, 140, 158, 26, COL_MUTED, "Do not power off the machine.");
        gfx_fill_round(&in->g, TX(in, 140), TY(in, 320), TS(in, 1640), TS(in, 300),
                       TS(in, 18), COL_PANEL);
        gfx_outline_round(&in->g, TX(in, 140), TY(in, 320), TS(in, 1640), TS(in, 300),
                          TS(in, 18), TS(in, 1), COL_BORDER);
        text(in, 190, 400, 28, COL_TEXT, in->status);
        char prog[64];
        snprintf(prog, sizeof(prog), "步骤 %d / 5", in->progress_step);
        text(in, 190, 470, 22, COL_DIM, prog);
        gfx_fill_round(&in->g, TX(in, 190), TY(in, 520), TS(in, 1500), TS(in, 18),
                       TS(in, 9), 0xFF1B2A44u);
        int w = (int)(1500.0 * in->progress_step / 5.0);
        if (w > 0) {
            gfx_fill_round(&in->g, TX(in, 190), TY(in, 520), TS(in, w), TS(in, 18),
                           TS(in, 9), COL_BLUE);
        }
        text(in, 190, 620, 18, COL_DIM, "安装日志 / Install log:");
        text_clip(in, 450, 620, 18, COL_DIM, in->log_path, 450, 1800);
    } else if (in->screen == INST_DONE) {
        text(in, 140, 110, 52, COL_GREEN, "安装完成 / Installation complete");
        text(in, 140, 180, 26, COL_TEXT,
             "已写入分区表、BIOS 引导记录、EFI 系统分区与 TDA-DATA 数据分区。");
        text(in, 140, 220, 22, COL_MUTED,
             "GPT, BIOS boot code, ESP, kernel, initramfs and the data partition are ready.");
        text(in, 140, 300, 24, COL_AMBER,
             "请移除 ISO/U 盘启动介质，从目标硬盘启动。");
        text(in, 140, 340, 22, COL_AMBER,
             "Remove the ISO/USB boot media and boot from the target disk.");
        text(in, 140, 420, 22, COL_MUTED,
             "UEFI 固件如未自动添加启动项，请在开机启动菜单中选择该硬盘。");
        text(in, 140, 460, 20, COL_MUTED,
             "If UEFI does not add a boot entry automatically, select the disk in the boot menu.");
        text(in, 140, 540, 18, COL_DIM, "安装日志 / Install log:");
        text_clip(in, 400, 540, 18, COL_DIM, in->log_path, 400, 1860);
        text(in, 140, 1010, 22, COL_DIM, "按 Enter 重启 / Press Enter to reboot");
    } else {
        text(in, 140, 110, 52, COL_ACCENT, "安装失败 / Installation failed");
        gfx_fill_round(&in->g, TX(in, 140), TY(in, 290), TS(in, 1640), TS(in, 320),
                       TS(in, 18), COL_PANEL);
        gfx_outline_round(&in->g, TX(in, 140), TY(in, 290), TS(in, 1640), TS(in, 320),
                          TS(in, 18), TS(in, 2), COL_ACCENT);
        text_wrap(in, 190, 370, 24, COL_TEXT, in->error, 1540, 3);
        text(in, 190, 500, 21, COL_MUTED,
             "磁盘可能处于未完成状态，请重新运行安装或使用其他磁盘。");
        text(in, 190, 536, 19, COL_DIM,
             "The disk may be left in an incomplete state; re-run the installer or use another disk.");
        text(in, 140, 680, 18, COL_DIM, "安装日志 / Install log:");
        text_clip(in, 400, 680, 18, COL_DIM, in->log_path, 400, 1860);
        text(in, 140, 1010, 22, COL_DIM, "按 Enter 返回 / Press Enter to return");
    }
    gfx_present(&in->g);
}

/* ------------------------------------------------------------------ */
/* GPT / FAT32 / installation                                          */
/* ------------------------------------------------------------------ */

static const uint8_t guid_bios[16] = {
    0x48, 0x61, 0x68, 0x21, 0x49, 0x64, 0x6f, 0x6e,
    0x74, 0x4e, 0x65, 0x65, 0x64, 0x45, 0x46, 0x49
};
static const uint8_t guid_esp[16] = {
    0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11,
    0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b
};
static const uint8_t guid_data[16] = {
    0xa2, 0xa0, 0xd0, 0xeb, 0xe5, 0xb9, 0x33, 0x44,
    0x87, 0xc0, 0x68, 0xb6, 0xb7, 0x26, 0x99, 0xc7
};

static void gpt_entry(uint8_t *e, const uint8_t type[16], uint64_t first,
                      uint64_t last, const char *name)
{
    memset(e, 0, 128);
    memcpy(e, type, 16);
    random_bytes(e + 16, 16);
    e[16] = (uint8_t)((e[16] & 0x0F) | 0x40); /* random UUID version 4 */
    e[19] = (uint8_t)((e[19] & 0x3F) | 0x80);
    put_u64(e + 32, first);
    put_u64(e + 40, last);
    uint8_t *n = e + 56;
    int i = 0;
    for (; name[i] && i < 35; i++) {
        n[i * 2] = (uint8_t)name[i];
        n[i * 2 + 1] = 0;
    }
    (void)i;
}

static void gpt_header(uint8_t *h, uint64_t current, uint64_t backup,
                       uint64_t first_usable, uint64_t last_usable,
                       const uint8_t disk_guid[16], uint64_t entries_lba,
                       uint32_t entries_crc)
{
    memset(h, 0, 92);
    memcpy(h, "EFI PART", 8);
    put_u32(h + 8, 0x00010000u);
    put_u32(h + 12, 92);
    put_u64(h + 24, current);
    put_u64(h + 32, backup);
    put_u64(h + 40, first_usable);
    put_u64(h + 48, last_usable);
    memcpy(h + 56, disk_guid, 16);
    put_u64(h + 72, entries_lba);
    put_u32(h + 80, 128);
    put_u32(h + 84, 128);
    put_u32(h + 88, entries_crc);
    put_u32(h + 16, crc32_bytes(h, 92));
}

static uint64_t choose_data_sectors(uint64_t disk_sectors)
{
    if (disk_sectors <= DATA_START + 2048) {
        return 0;
    }
    uint64_t avail = disk_sectors - DATA_START - 2048;
    uint64_t want = DATA_MAX_SECTORS;
    if (avail < want) {
        want = avail;
    }
    if (want < DATA_MIN_SECTORS) {
        return 0;
    }
    return want;
}

static int format_fat32(int fd, uint64_t start, uint64_t total, const char *label)
{
    if (total < 65536) {
        return -1;
    }
    uint64_t spc = 1;
    while (total / spc > 1000000ULL) {
        spc <<= 1;
    }
    uint64_t reserved = 32;
    uint64_t fat = 1;
    for (int guard = 0; guard < 32; guard++) {
        if (total <= reserved + 2 * fat) {
            return -1;
        }
        uint64_t clusters = (total - reserved - 2 * fat) / spc;
        uint64_t need = ((clusters + 2) * 4 + 511) / 512;
        if (need <= fat) {
            break;
        }
        fat = need;
    }
    if (total <= reserved + 2 * fat) {
        return -1;
    }
    uint64_t clusters = (total - reserved - 2 * fat) / spc;
    if (clusters < 65525 || clusters > 0x0FFFFFF5ULL) {
        return -1;
    }

    uint8_t bs[512];
    memset(bs, 0, sizeof(bs));
    bs[0] = 0xEB; bs[1] = 0x58; bs[2] = 0x90;
    memcpy(bs + 3, "MSWIN4.1", 8);
    put_u16(bs + 11, 512);
    bs[13] = (uint8_t)spc;
    put_u16(bs + 14, (uint16_t)reserved);
    bs[16] = 2;
    put_u16(bs + 17, 0);
    put_u16(bs + 19, total > 0xFFFF ? 0 : (uint16_t)total);
    bs[21] = 0xF8;
    put_u16(bs + 22, 0);
    put_u16(bs + 24, 63);
    put_u16(bs + 26, 255);
    put_u32(bs + 28, (uint32_t)start);
    put_u32(bs + 32, total > 0xFFFFFFFFULL ? 0 : (uint32_t)total);
    put_u32(bs + 36, (uint32_t)fat);
    put_u32(bs + 40, 0);
    put_u32(bs + 44, 2);
    put_u16(bs + 48, 1);
    put_u16(bs + 50, 6);
    bs[64] = 0x80;
    bs[66] = 0x29;
    uint32_t volid = 0;
    random_bytes(&volid, sizeof(volid));
    put_u32(bs + 67, volid);
    char lab[11];
    memset(lab, ' ', sizeof(lab));
    size_t ln = strlen(label);
    if (ln > 11) {
        ln = 11;
    }
    memcpy(lab, label, ln);
    memcpy(bs + 71, lab, 11);
    memcpy(bs + 82, "FAT32   ", 8);
    bs[510] = 0x55;
    bs[511] = 0xAA;

    uint8_t fsinfo[512];
    memset(fsinfo, 0, sizeof(fsinfo));
    put_u32(fsinfo, 0x41615252u);
    put_u32(fsinfo + 484, 0x61417272u);
    put_u32(fsinfo + 488, (uint32_t)(clusters - 1));
    put_u32(fsinfo + 492, 3);
    put_u32(fsinfo + 508, 0xAA550000u);

    if (pwrite_all(fd, bs, sizeof(bs), start * 512) < 0 ||
        pwrite_all(fd, fsinfo, sizeof(fsinfo), start * 512 + 512) < 0 ||
        pwrite_all(fd, bs, sizeof(bs), start * 512 + 6 * 512) < 0 ||
        pwrite_all(fd, fsinfo, sizeof(fsinfo), start * 512 + 7 * 512) < 0) {
        return -1;
    }

    uint8_t *zeros = xcalloc(1 << 20, 1);
    uint64_t fat_bytes = fat * 512;
    for (int f = 0; f < 2; f++) {
        uint64_t base = (start + reserved + (uint64_t)f * fat) * 512;
        uint64_t left = fat_bytes;
        uint64_t off = base;
        while (left > 0) {
            size_t chunk = left > (1 << 20) ? (1 << 20) : (size_t)left;
            if (pwrite_all(fd, zeros, chunk, off) < 0) {
                free(zeros);
                return -1;
            }
            off += chunk;
            left -= chunk;
        }
        uint8_t first[12];
        put_u32(first, 0x0FFFFFF8u);
        put_u32(first + 4, 0x0FFFFFFFu);
        put_u32(first + 8, 0x0FFFFFFFu);
        if (pwrite_all(fd, first, sizeof(first), base) < 0) {
            free(zeros);
            return -1;
        }
    }
    uint64_t data_off = (start + reserved + 2 * fat) * 512;
    uint64_t root_bytes = spc * 512;
    uint64_t off = data_off;
    while (root_bytes > 0) {
        size_t chunk = root_bytes > (1 << 20) ? (1 << 20) : (size_t)root_bytes;
        if (pwrite_all(fd, zeros, chunk, off) < 0) {
            free(zeros);
            return -1;
        }
        off += chunk;
        root_bytes -= chunk;
    }
    free(zeros);
    return 0;
}

static int write_gpt(int fd, const char *dir, uint64_t disk_sectors,
                     uint64_t data_sectors)
{
    uint8_t mbr[512];
    size_t blen = 0;
    char bootpath[512];
    snprintf(bootpath, sizeof(bootpath), "%s/bios-boot.img", dir);
    char *boot = read_file(bootpath, &blen, 4096);
    if (!boot || blen < 512) {
        free(boot);
        return -1;
    }
    memcpy(mbr, boot, 512);
    free(boot);
    put_u64(mbr + 0x5c, BIOS_START);
    memset(mbr + 446, 0, 66);
    mbr[446] = 0x00;
    mbr[447] = 0x02;
    mbr[448] = 0x00;
    mbr[450] = 0xEE;
    mbr[451] = 0xFF;
    mbr[452] = 0xFF;
    mbr[453] = 0xFF;
    put_u32(mbr + 454, 1);
    uint64_t prot = disk_sectors - 1;
    if (prot > 0xFFFFFFFFULL) {
        prot = 0xFFFFFFFFULL;
    }
    put_u32(mbr + 458, (uint32_t)prot);
    mbr[510] = 0x55;
    mbr[511] = 0xAA;

    uint8_t entries[128 * 128];
    memset(entries, 0, sizeof(entries));
    uint64_t esp_last = ESP_START + ESP_SECTORS - 1;
    uint64_t data_start = ESP_START + ESP_SECTORS;
    uint64_t data_last = data_start + data_sectors - 1;
    gpt_entry(entries + 0 * 128, guid_bios, BIOS_START, BIOS_START + BIOS_SECTORS - 1,
              "BIOS boot");
    gpt_entry(entries + 1 * 128, guid_esp, ESP_START, esp_last, "TDA-EFI");
    gpt_entry(entries + 2 * 128, guid_data, data_start, data_last, "TDA-DATA");
    uint32_t ecrc = crc32_bytes(entries, sizeof(entries));

    uint8_t disk_guid[16];
    random_bytes(disk_guid, sizeof(disk_guid));
    disk_guid[6] = (uint8_t)((disk_guid[6] & 0x0F) | 0x40);
    disk_guid[8] = (uint8_t)((disk_guid[8] & 0x3F) | 0x80);

    uint64_t last = disk_sectors - 1;
    uint8_t hdr[92];
    gpt_header(hdr, 1, last, 34, disk_sectors - 34, disk_guid, 2, ecrc);
    uint8_t bhdr[92];
    gpt_header(bhdr, last, 1, 34, disk_sectors - 34, disk_guid, last - 32, ecrc);

    if (pwrite_all(fd, mbr, sizeof(mbr), 0) < 0 ||
        pwrite_all(fd, hdr, sizeof(hdr), 512) < 0 ||
        pwrite_all(fd, entries, sizeof(entries), 2 * 512) < 0 ||
        pwrite_all(fd, entries, sizeof(entries), (last - 32) * 512) < 0 ||
        pwrite_all(fd, bhdr, sizeof(bhdr), last * 512) < 0) {
        return -1;
    }
    return 0;
}

static int write_bios_core(int fd, const char *dir)
{
    size_t len = 0;
    char path[512];
    snprintf(path, sizeof(path), "%s/bios-core.img", dir);
    char *core = read_file(path, &len, 4 * 1024 * 1024);
    if (!core) {
        return -1;
    }
    int rc = 0;
    if (len > BIOS_SECTORS * 512) {
        rc = -1;
    } else {
        /* diskboot's first blocklist entry: start sector for the rest of
         * the core image.  boot.img loads sector BIOS_START; the remaining
         * sectors start at BIOS_START + 1 (see diskboot.S). */
        if (len >= 0x200) {
            put_u64(core + 0x1f4, BIOS_START + 1);
        }
        if (pwrite_all(fd, core, len, BIOS_START * 512) < 0) {
            rc = -1;
        }
    }
    free(core);
    return rc;
}

static void part_name(const char *disk, int num, char *out, size_t n)
{
    size_t len = strlen(disk);
    if (len > 0 && disk[len - 1] >= '0' && disk[len - 1] <= '9') {
        snprintf(out, n, "%sp%d", disk, num);
    } else {
        snprintf(out, n, "%s%d", disk, num);
    }
}

static int wait_partition(const char *disk, int partnum)
{
    char pname[96];
    part_name(disk, partnum, pname, sizeof(pname));
    char path[128];
    snprintf(path, sizeof(path), "/dev/%s", pname);
    for (int i = 0; i < 50; i++) {
        if (access(path, F_OK) == 0) {
            return 0;
        }
        usleep(100 * 1000);
    }
    /* devtmpfs may lag; create the node from sysfs if possible. */
    char sys[256];
    snprintf(sys, sizeof(sys), "/sys/class/block/%s/dev", pname);
    size_t len = 0;
    char *s = read_file(sys, &len, 64);
    if (!s) {
        return -1;
    }
    unsigned maj = 0, min = 0;
    int ok = sscanf(s, "%u:%u", &maj, &min) == 2;
    free(s);
    if (!ok) {
        return -1;
    }
    unlink(path);
    if (mknod(path, S_IFBLK | 0600, makedev(maj, min)) < 0) {
        return -1;
    }
    return 0;
}

static int populate_esp(const char *dir, const char *disk)
{    char pname[96];
    part_name(disk, 2, pname, sizeof(pname));
    char part[128];
    snprintf(part, sizeof(part), "/dev/%s", pname);
    if (ensure_dir("/mnt") < 0) {
        return -1;
    }
    if (mount(part, "/mnt", "vfat", 0, "utf8=1,flush") < 0 &&
        mount(part, "/mnt", "vfat", 0, NULL) < 0) {
        return -1;
    }
    int rc = 0;
    if (ensure_dir("/mnt/EFI") < 0 || ensure_dir("/mnt/EFI/BOOT") < 0 ||
        ensure_dir("/mnt/boot") < 0 || ensure_dir("/mnt/boot/grub") < 0 ||
        ensure_dir("/mnt/boot/grub/fonts") < 0) {
        rc = -1;
    }
    char src[512];
    if (rc == 0) {
        snprintf(src, sizeof(src), "%s/BOOTX64.EFI", dir);
        if (copy_file(src, "/mnt/EFI/BOOT/BOOTX64.EFI") < 0) rc = -1;
    }
    if (rc == 0) {
        snprintf(src, sizeof(src), "%s/vmlinuz", dir);
        if (copy_file(src, "/mnt/boot/vmlinuz") < 0) rc = -1;
    }
    if (rc == 0) {
        snprintf(src, sizeof(src), "%s/initrd.img", dir);
        if (copy_file(src, "/mnt/boot/initrd.img") < 0) rc = -1;
    }
    if (rc == 0) {
        snprintf(src, sizeof(src), "%s/unicode.pf2", dir);
        if (copy_file(src, "/mnt/boot/grub/fonts/unicode.pf2") < 0) rc = -1;
    }
    if (rc == 0) {
        snprintf(src, sizeof(src), "%s/grub.cfg", dir);
        if (copy_file(src, "/mnt/boot/grub/grub.cfg") < 0) rc = -1;
    }
    sync();
    if (umount("/mnt") < 0) {
        rc = -1;
    }
    return rc;
}

static void persist_install_log(Inst *in, const char *disk)
{
    char pname[96], part[128];
    part_name(disk, 3, pname, sizeof(pname));
    snprintf(part, sizeof(part), "/dev/%s", pname);
    if (ensure_dir("/mnt") < 0) {
        return;
    }
    if (mount(part, "/mnt", "vfat", 0, "utf8=1,flush") < 0 &&
        mount(part, "/mnt", "vfat", 0, NULL) < 0) {
        inst_log(in, "无法挂载目标 TDA-DATA 以保存安装日志");
        return;
    }
    if (ensure_dir("/mnt/tda") == 0 &&
        copy_file(in->log_path, "/mnt/tda/install.log") == 0) {
        sync();
        inst_log(in, "安装日志已保存到目标磁盘：TDA-DATA:/tda/install.log");
    } else {
        inst_log(in, "写入目标磁盘安装日志失败");
    }
    sync();
    umount("/mnt");
}

static void set_status(Inst *in, const char *msg, int step)
{
    snprintf(in->status, sizeof(in->status), "%s", msg);
    in->progress_step = step;
    inst_log(in, "步骤 %d/5：%s", step, msg);
    render(in);
}

static void finish_error(Inst *in, const char *msg)
{
    snprintf(in->error, sizeof(in->error), "%s", msg);
    inst_log(in, "失败：%s", msg);
    in->screen = INST_ERROR;
    render(in);
}

static void run_install(Inst *in)
{
    Disk *dk = &in->disks[in->sel];
    char line[512];
    fmt_gib(dk->sectors, line, sizeof(line));
    inst_log(in, "开始安装：%s %s（%s，%s，%s，%d 个分区）",
             dk->dev, dk->model, dk->iface, dk->table, line, dk->nparts);
    uint64_t data_sectors = choose_data_sectors(dk->sectors);
    if (data_sectors == 0) {
        finish_error(in, "目标磁盘空间不足：至少需要 512 MiB。");
        return;
    }
    /* Preflight: a disk-installed system does not carry a nested initrd.
     * Refuse before erasing anything if the payload is incomplete. */
    static const char *const payload[] = {
        "vmlinuz", "initrd.img", "BOOTX64.EFI", "bios-core.img",
        "bios-boot.img", "unicode.pf2", "grub.cfg"
    };
    for (size_t i = 0; i < sizeof(payload) / sizeof(payload[0]); i++) {
        char path[640];
        snprintf(path, sizeof(path), "%s/%s", in->install_dir, payload[i]);
        if (access(path, R_OK) != 0) {
            inst_log(in, "缺少安装负载：%s", path);
            finish_error(in, "安装负载不完整，请从 ISO/U 盘启动安装程序。");
            return;
        }
    }
    in->screen = INST_PROGRESS;
    set_status(in, "正在写入 GPT 分区表与引导记录…", 1);

    char path[128];
    snprintf(path, sizeof(path), "/dev/%s", dk->name);
    int fd = open(path, O_RDWR | O_EXCL | O_CLOEXEC);
    if (fd < 0) {
        snprintf(line, sizeof(line),
                 "无法以独占方式打开 %s（%s），磁盘可能已被挂载。", path, strerror(errno));
        finish_error(in, line);
        return;
    }

    int rc = 0;
    int fail_errno = 0;
    if (write_gpt(fd, in->install_dir, dk->sectors, data_sectors) < 0) {
        rc = -1;
        fail_errno = errno;
    }
    if (rc == 0 && write_bios_core(fd, in->install_dir) < 0) {
        rc = -1;
        fail_errno = errno;
    }
    if (rc == 0) {
        set_status(in, "正在创建 EFI 系统分区…", 2);
        if (format_fat32(fd, ESP_START, ESP_SECTORS, "TDA-EFI") < 0) {
            rc = -1;
            fail_errno = errno;
        }
    }
    if (rc == 0) {
        set_status(in, "正在创建 TDA-DATA 数据分区…", 3);
        if (format_fat32(fd, ESP_START + ESP_SECTORS, data_sectors, "TDA-DATA") < 0) {
            rc = -1;
            fail_errno = errno;
        }
    }
    if (rc == 0) {
        sync();
        if (fsync(fd) < 0) {
            rc = -1;
            fail_errno = errno;
        }
    }
    close(fd);
    if (rc != 0) {
        snprintf(line, sizeof(line),
                 "写入分区或文件系统失败（%s）。请检查磁盘是否只读、容量不足或存在坏道。",
                 fail_errno ? strerror(fail_errno) : "未知错误");
        finish_error(in, line);
        return;
    }

    set_status(in, "正在重新读取分区表…", 4);
    snprintf(path, sizeof(path), "/dev/%s", dk->name);
    int rfd = open(path, O_RDONLY | O_CLOEXEC);
    if (rfd >= 0) {
        ioctl(rfd, BLKRRPART, 0);
        close(rfd);
    }
    usleep(300 * 1000);
    if (wait_partition(dk->name, 2) < 0) {
        finish_error(in, "目标磁盘的 EFI 分区设备节点未出现（内核未重新读取分区表）。");
        return;
    }

    set_status(in, "正在复制内核、initramfs 与 EFI 引导文件…", 5);
    if (populate_esp(in->install_dir, dk->name) < 0) {
        finish_error(in, "写入 EFI 系统分区失败（无法挂载或复制文件）。");
        return;
    }
    sync();

    inst_log(in, "安装完成：%s 已写入 GPT、BIOS 引导、ESP 与 TDA-DATA。", dk->dev);
    persist_install_log(in, dk->name);
    in->screen = INST_DONE;
    render(in);
}

static void refresh_disks(Inst *in)
{
    char keep[64] = "";
    if (in->ndisks > 0 && in->sel >= 0 && in->sel < in->ndisks) {
        snprintf(keep, sizeof(keep), "%s", in->disks[in->sel].name);
    }
    scan_disks(in);
    if (keep[0]) {
        for (int i = 0; i < in->ndisks; i++) {
            if (strcmp(in->disks[i].name, keep) == 0) {
                in->sel = i;
                break;
            }
        }
    }
    inst_log(in, "刷新磁盘列表：找到 %d 个可安装磁盘", in->ndisks);
    render(in);
}

static void handle_key(Inst *in, KeyEvent *ev)
{
    if (in->screen == INST_LIST) {
        if (ev->type == KE_ESC) {
            inst_log(in, "用户在磁盘选择界面取消安装");
            in->quit = 1;
            in->rc = 0;
        } else if (ev->type == KE_CHAR &&
                   (ev->ch == 'r' || ev->ch == 'R')) {
            refresh_disks(in);
        } else if (ev->type == KE_UP) {
            if (in->sel > 0) {
                in->sel--;
            }
            render(in);
        } else if (ev->type == KE_DOWN) {
            if (in->sel + 1 < in->ndisks) {
                in->sel++;
            }
            render(in);
        } else if (ev->type == KE_ENTER && in->ndisks > 0) {
            inst_log(in, "选择目标磁盘：%s %s", in->disks[in->sel].dev,
                     in->disks[in->sel].model);
            in->screen = INST_CONFIRM;
            in->confirm[0] = '\0';
            in->confirm_len = 0;
            render(in);
        }
        return;
    }
    if (in->screen == INST_CONFIRM) {
        if (ev->type == KE_ESC) {
            inst_log(in, "用户取消清除磁盘确认");
            in->screen = INST_LIST;
            render(in);
        } else if (ev->type == KE_BACKSPACE) {
            if (in->confirm_len > 0) {
                in->confirm[--in->confirm_len] = '\0';
            }
            render(in);
        } else if (ev->type == KE_CHAR && in->confirm_len < 3) {
            char c = (char)ev->ch;
            if (c >= 'a' && c <= 'z') {
                c = (char)(c - 'a' + 'A');
            }
            if (c >= 'A' && c <= 'Z') {
                in->confirm[in->confirm_len++] = c;
                in->confirm[in->confirm_len] = '\0';
            }
            render(in);
        } else if (ev->type == KE_ENTER) {
            if (strcmp(in->confirm, "YES") == 0) {
                run_install(in);
            } else {
                inst_log(in, "确认文本不正确，未开始安装");
            }
        }
        return;
    }
    if (in->screen == INST_DONE) {
        if (ev->type == KE_ENTER) {
            inst_log(in, "安装完成，用户选择重启");
            in->quit = 1;
            in->rc = 42;
        }
        return;
    }
    if (in->screen == INST_ERROR) {
        if (ev->type == KE_ENTER || ev->type == KE_ESC) {
            in->quit = 1;
            in->rc = 1;
        }
        return;
    }
}

int main(int argc, char **argv)
{
    const char *assets = "/app";
    const char *payload = "/install";
    const char *fb = "/dev/fb0";
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--assets") == 0 && i + 1 < argc) {
            assets = argv[++i];
        } else if (strcmp(argv[i], "--install") == 0 && i + 1 < argc) {
            payload = argv[++i];
        } else if (strcmp(argv[i], "--fb") == 0 && i + 1 < argc) {
            fb = argv[++i];
        }
    }

    Inst in;
    memset(&in, 0, sizeof(in));
    in.asset_dir = assets;
    in.install_dir = payload;
    in.rc = 0;

    if (gfx_open(&in.g, fb) < 0) {
        fprintf(stderr, "cannot open framebuffer %s\n", fb);
        return 1;
    }
    double sx = (double)in.g.w / DESIGN_W;
    double sy = (double)in.g.h / DESIGN_H;
    in.scale = sx < sy ? sx : sy;
    in.ox = (int)((in.g.w - DESIGN_W * in.scale) / 2.0);
    in.oy = (int)((in.g.h - DESIGN_H * in.scale) / 2.0);

    char fontpath[512];
    snprintf(fontpath, sizeof(fontpath), "%s/TdaSans.otf", assets);
    if (font_init(&in.font, fontpath) < 0) {
        fprintf(stderr, "cannot load font %s\n", fontpath);
        gfx_close(&in.g);
        return 1;
    }
    if (input_init(&in.input) < 0) {
        font_shutdown(in.font);
        gfx_close(&in.g);
        return 1;
    }

    find_running_disk();
    init_log(&in);
    find_boot_disk();
    inst_log(&in, "安装程序启动：运行盘=%s，启动盘=%s",
             running_disk[0] ? running_disk : "(none)",
             boot_disk[0] ? boot_disk : "(none)");
    if (scan_disks(&in) < 0) {
        inst_log(&in, "无法扫描 /sys/class/block");
        fprintf(stderr, "cannot scan disks\n");
    }
    inst_log(&in, "磁盘扫描完成：%d 个候选目标", in.ndisks);
    render(&in);

    while (!in.quit) {
        KeyEvent ev;
        int rc = input_poll(in.input, &ev, 100);
        if (rc > 0) {
            handle_key(&in, &ev);
        }
    }

    input_shutdown(in.input);
    font_shutdown(in.font);
    gfx_close(&in.g);
    free(in.disks);
    return in.rc;
}
