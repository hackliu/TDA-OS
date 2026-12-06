#define _GNU_SOURCE
#include "usb.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/netlink.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <unistd.h>

#include "util.h"

#define USB_ROOT "/run/tda/usb"

struct block_item {
    char name[64];
};

static int skip_name(const char *name)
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

static int is_usb_block(const char *name)
{
    char link[PATH_MAX];
    char real[PATH_MAX];
    snprintf(link, sizeof(link), "/sys/class/block/%s", name);
    if (!realpath(link, real)) {
        return 0;
    }
    return strstr(real, "/usb") != NULL;
}

static int block_is_partition(const char *name)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "/sys/class/block/%s/partition", name);
    return access(path, F_OK) == 0;
}

static int cmp_item(const void *a, const void *b)
{
    return strcmp(((const struct block_item *)a)->name,
                  ((const struct block_item *)b)->name);
}

static int ensure_dev_node(const char *name, char *dev, size_t devn,
                           char *err, size_t errn)
{
    char uevent_path[256];
    snprintf(uevent_path, sizeof(uevent_path), "/sys/class/block/%s/uevent", name);
    size_t len = 0;
    char *uevent = read_file(uevent_path, &len, 65536);
    if (!uevent) {
        snprintf(err, errn, "无法读取设备信息 %s", name);
        return -1;
    }
    char devname[64] = "";
    int major = -1, minor = -1;
    char *save = NULL;
    for (char *line = strtok_r(uevent, "\n", &save); line;
         line = strtok_r(NULL, "\n", &save)) {
        if (strncmp(line, "DEVNAME=", 8) == 0) {
            snprintf(devname, sizeof(devname), "%s", line + 8);
        } else if (strncmp(line, "MAJOR=", 6) == 0) {
            major = atoi(line + 6);
        } else if (strncmp(line, "MINOR=", 6) == 0) {
            minor = atoi(line + 6);
        }
    }
    free(uevent);
    if (!devname[0]) {
        snprintf(err, errn, "设备 %s 缺少设备节点信息", name);
        return -1;
    }
    snprintf(dev, devn, "/dev/%s", devname);
    struct stat st;
    if (stat(dev, &st) == 0 && S_ISBLK(st.st_mode)) {
        return 0;
    }
    /* devtmpfs normally creates the node.  mknod is a fallback for kernels
       booted without devtmpfs auto-mount. */
    if (major < 0 || minor < 0 ||
        mknod(dev, S_IFBLK | 0600, makedev((unsigned)major, (unsigned)minor)) < 0) {
        snprintf(err, errn, "无法创建设备节点 %s：%s", dev, strerror(errno));
        return -1;
    }
    return 0;
}

static void trim_label(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
    char *p = s;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (p != s) {
        memmove(s, p, strlen(p) + 1);
    }
}

static void read_attr(const char *path, char *out, size_t n)
{
    out[0] = '\0';
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return;
    }
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    if (r <= 0) {
        out[0] = '\0';
        return;
    }
    out[r] = '\0';
    while (r > 0 && (out[r - 1] == '\n' || out[r - 1] == '\r' ||
                     out[r - 1] == ' ' || out[r - 1] == '\t')) {
        out[--r] = '\0';
    }
    char *start = out;
    while (*start == ' ' || *start == '\t') {
        start++;
    }
    if (start != out) {
        memmove(out, start, strlen(start) + 1);
    }
}

static int is_usb_dev_name(const char *name)
{
    if (name[0] < '0' || name[0] > '9') {
        return 0;
    }
    int dash = 0;
    for (const char *p = name; *p; p++) {
        if (*p == '-') {
            dash = 1;
        } else if ((*p < '0' || *p > '9') && *p != '.') {
            return 0;
        }
    }
    return dash;
}

static void speed_label(const char *raw, char *out, size_t n)
{
    out[0] = '\0';
    if (!raw[0]) {
        return;
    }
    double speed = atof(raw);
    if (speed >= 20000.0) {
        snprintf(out, n, "USB 3.2 20Gbps");
    } else if (speed >= 10000.0) {
        snprintf(out, n, "USB 3.1 10Gbps");
    } else if (speed >= 5000.0) {
        snprintf(out, n, "USB 3.0 5Gbps");
    } else if (speed >= 480.0) {
        snprintf(out, n, "USB 2.0 高速");
    } else if (speed >= 12.0) {
        snprintf(out, n, "USB 1.1 全速");
    } else if (speed > 0.0) {
        snprintf(out, n, "USB 1.1 低速");
    }
}

/* Walk up from .../block/sdX to the USB device directory (e.g. 2-1) and read
 * its negotiated link speed. */
static void usb_link_speed(const char *block_real, char *out, size_t n)
{
    out[0] = '\0';
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s", block_real);
    for (;;) {
        char *slash = strrchr(path, '/');
        if (!slash || slash == path) {
            break;
        }
        *slash = '\0';
        const char *base = strrchr(path, '/');
        base = base ? base + 1 : path;
        if (is_usb_dev_name(base)) {
            char speed_path[PATH_MAX + 8];
            char raw[32];
            snprintf(speed_path, sizeof(speed_path), "%s/speed", path);
            read_attr(speed_path, raw, sizeof(raw));
            speed_label(raw, out, n);
            return;
        }
    }
}

static void volume_identity(const char *block_name, UsbVolume *v)
{
    char link[PATH_MAX];
    char real[PATH_MAX];
    snprintf(link, sizeof(link), "/sys/class/block/%s", block_name);
    if (!realpath(link, real)) {
        return;
    }
    char disk[64] = "";
    const char *mark = strstr(real, "/block/");
    if (mark) {
        mark += 7;
        const char *end = strchr(mark, '/');
        size_t len = end ? (size_t)(end - mark) : strlen(mark);
        if (len > 0 && len < sizeof(disk)) {
            memcpy(disk, mark, len);
            disk[len] = '\0';
        }
    }
    if (!disk[0]) {
        snprintf(disk, sizeof(disk), "%s", block_name);
    }
    char vendor[32] = "";
    char model[48] = "";
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "/sys/class/block/%s/device/vendor", disk);
    read_attr(path, vendor, sizeof(vendor));
    snprintf(path, sizeof(path), "/sys/class/block/%s/device/model", disk);
    read_attr(path, model, sizeof(model));
    size_t vlen = strlen(vendor);
    int model_has_vendor = vendor[0] && model[0] && vlen > 0 &&
                           strncasecmp(model, vendor, vlen) == 0 &&
                           (model[vlen] == '\0' || model[vlen] == ' ');
    if (vendor[0] && model[0] && !model_has_vendor) {
        snprintf(v->model, sizeof(v->model), "%s %s", vendor, model);
    } else if (model[0]) {
        snprintf(v->model, sizeof(v->model), "%s", model);
    } else {
        snprintf(v->model, sizeof(v->model), "%s", vendor);
    }
    usb_link_speed(real, v->speed, sizeof(v->speed));
}

static int mbr_has_partitions(const unsigned char *b)
{
    for (int i = 0; i < 4; i++) {
        if (b[446 + i * 16 + 4] != 0) {
            return 1;
        }
    }
    return 0;
}

/* Decode the on-disk signature.  Returns 0 for a supported filesystem and
 * fills *v, 1 for a recognized-but-unsupported layout (kind is set) and -1
 * when the device could not be read. */
static int detect_fs(const char *dev, UsbVolume *v, char *kind, size_t kindn,
                     char *err, size_t errn)
{
    if (kind && kindn) {
        kind[0] = '\0';
    }
    int fd = open(dev, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        snprintf(err, errn, "无法打开 %s：%s", dev, strerror(errno));
        return -1;
    }
    unsigned char b[4096];
    ssize_t r = pread(fd, b, sizeof(b), 0);
    if (r < 512) {
        close(fd);
        if (r < 0) {
            snprintf(err, errn, "无法读取 %s：%s", dev, strerror(errno));
            return -1;
        }
        snprintf(err, errn, "无法读取 %s 的分区表", dev);
        return -1;
    }
    size_t len = (size_t)r;
    unsigned char iso[6];
    ssize_t ir = pread(fd, iso, sizeof(iso), 32769);
    close(fd);
    if (ir == (ssize_t)sizeof(iso) && memcmp(iso, "CD001", 5) == 0) {
        snprintf(kind, kindn, "ISO9660 镜像");
        return 1;
    }
    if (memcmp(b, "LUKS\xba\xbe", 6) == 0) {
        snprintf(kind, kindn, "LUKS 加密分区");
        return 1;
    }
    if (memcmp(b, "XFSB", 4) == 0) {
        snprintf(kind, kindn, "XFS");
        return 1;
    }
    if (len >= 36 && memcmp(b + 32, "NXSB", 4) == 0) {
        snprintf(kind, kindn, "APFS");
        return 1;
    }
    if (b[510] != 0x55 || b[511] != 0xAA) {
        snprintf(kind, kindn, "未格式化或未知布局");
        return 1;
    }
    if (memcmp(b + 3, "-FVE-FS-", 8) == 0) {
        snprintf(kind, kindn, "BitLocker 加密分区");
        return 1;
    }
    if (memcmp(b + 3, "EXFAT   ", 8) == 0) {
        snprintf(v->fs, sizeof(v->fs), "exfat");
        snprintf(v->fs_label, sizeof(v->fs_label), "exFAT");
        return 0;
    }
    if (memcmp(b + 3, "NTFS    ", 8) == 0) {
        snprintf(v->fs, sizeof(v->fs), "ntfs3");
        snprintf(v->fs_label, sizeof(v->fs_label), "NTFS");
        return 0;
    }
    int fat32 = memcmp(b + 82, "FAT32   ", 8) == 0;
    int fat = memcmp(b + 54, "FAT", 3) == 0;
    if (fat32 || fat) {
        snprintf(v->fs, sizeof(v->fs), "vfat");
        snprintf(v->fs_label, sizeof(v->fs_label), "FAT12/16");
        if (fat32) {
            snprintf(v->fs_label, sizeof(v->fs_label), "FAT32");
        }
        size_t off = fat32 ? 0x47 : 0x2B;
        char raw[12];
        memcpy(raw, b + off, 11);
        raw[11] = '\0';
        trim_label(raw);
        if (strcasecmp(raw, "NO NAME") != 0) {
            snprintf(v->label, sizeof(v->label), "%s", raw);
        }
        return 0;
    }
    /* ext2/3/4 superblock magic lives at 0x438.  Check it after the FAT /
       exFAT / NTFS signatures because FAT boot code also occupies that
       offset and could contain the same bytes by coincidence. */
    if (len >= 0x43A && b[0x438] == 0x53 && b[0x439] == 0xEF) {
        snprintf(kind, kindn, "ext2/3/4");
        return 1;
    }
    if (mbr_has_partitions(b)) {
        snprintf(kind, kindn, "分区表");
        return 1;
    }
    snprintf(kind, kindn, "未格式化或未知文件系统");
    return 1;
}

static uint64_t block_bytes(const char *name)
{
    char path[256];
    char buf[64];
    snprintf(path, sizeof(path), "/sys/class/block/%s/size", name);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return 0;
    }
    ssize_t r = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (r <= 0) {
        return 0;
    }
    buf[r] = '\0';
    unsigned long long sectors = strtoull(buf, NULL, 10);
    return (uint64_t)sectors * 512u;
}

static int count_dir_entries(const char *path, int need_colon)
{
    DIR *d = opendir(path);
    if (!d) {
        return 0;
    }
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') {
            continue;
        }
        if (need_colon && !strchr(de->d_name, ':')) {
            continue;
        }
        n++;
    }
    closedir(d);
    return n;
}

static int root_hub_name(const char *name)
{
    if (strncmp(name, "usb", 3) != 0 || name[3] == '\0') {
        return 0;
    }
    for (const char *p = name + 3; *p; p++) {
        if (*p < '0' || *p > '9') {
            return 0;
        }
    }
    return 1;
}

void usb_diag(UsbDiag *d)
{
    memset(d, 0, sizeof(*d));
    DIR *dir = opendir("/sys/bus/usb/devices");
    if (dir) {
        struct dirent *de;
        while ((de = readdir(dir)) != NULL) {
            const char *name = de->d_name;
            if (root_hub_name(name)) {
                char link[PATH_MAX];
                char target[PATH_MAX];
                /* usbN's own driver is "hub"; the host-controller driver is
                   the parent platform/PCI device's driver. */
                snprintf(link, sizeof(link), "/sys/bus/usb/devices/%s/../driver", name);
                ssize_t r = readlink(link, target, sizeof(target) - 1);
                const char *drv = "";
                if (r > 0) {
                    target[r] = '\0';
                    const char *slash = strrchr(target, '/');
                    drv = slash ? slash + 1 : target;
                }
                if (strcmp(drv, "xhci_hcd") == 0 || strcmp(drv, "xhci-hcd") == 0) {
                    d->hcd_xhci++;
                } else if (strcmp(drv, "ehci_hcd") == 0 || strcmp(drv, "ehci-pci") == 0) {
                    d->hcd_ehci++;
                } else if (strcmp(drv, "ohci_hcd") == 0 || strcmp(drv, "ohci-pci") == 0) {
                    d->hcd_ohci++;
                } else if (strcmp(drv, "uhci_hcd") == 0) {
                    d->hcd_uhci++;
                } else {
                    d->hcd_other++;
                }
            } else if (strchr(name, '-') && !strchr(name, ':')) {
                d->usb_devices++;
            }
        }
        closedir(dir);
    }
    d->storage_bound = count_dir_entries("/sys/bus/usb/drivers/usb-storage", 1) +
                       count_dir_entries("/sys/bus/usb/drivers/uas", 1);
    DIR *blocks = opendir("/sys/class/block");
    if (blocks) {
        struct dirent *de;
        while ((de = readdir(blocks)) != NULL) {
            if (de->d_name[0] == '.' || skip_name(de->d_name) ||
                block_is_partition(de->d_name) || !is_usb_block(de->d_name)) {
                continue;
            }
            d->usb_block_devices++;
        }
        closedir(blocks);
    }
}

void usb_diag_summary(const UsbDiag *d, char *out, size_t n)
{
    int hcds = d->hcd_xhci + d->hcd_ehci + d->hcd_ohci +
               d->hcd_uhci + d->hcd_other;
    if (hcds == 0) {
        snprintf(out, n, "主机控制器：未检测到 / no USB host controller");
        return;
    }
    char extra[32] = "";
    if (d->hcd_other) {
        snprintf(extra, sizeof(extra), " / 其他 %d", d->hcd_other);
    }
    snprintf(out, n,
             "主机控制器 xHCI %d / EHCI %d / OHCI %d / UHCI %d%s；USB 设备 %d；USB 存储 %d；usb-storage %s",
             d->hcd_xhci, d->hcd_ehci, d->hcd_ohci, d->hcd_uhci,
             extra, d->usb_devices, d->usb_block_devices,
             d->storage_bound || d->usb_block_devices ? "已绑定" : "未绑定");
}

int usb_scan(UsbVolume *out, int max, const char *exclude_dev,
             char *err, size_t errn)
{
    if (err && errn) {
        err[0] = '\0';
    }
    DIR *d = opendir("/sys/class/block");
    if (!d) {
        snprintf(err, errn, "无法读取块设备列表：%s", strerror(errno));
        return 0;
    }
    struct block_item *items = NULL;
    size_t n = 0, cap = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.' || skip_name(de->d_name) ||
            !is_usb_block(de->d_name)) {
            continue;
        }
        if (strlen(de->d_name) >= sizeof(items[0].name)) {
            continue;
        }
        if (n == cap) {
            cap = cap ? cap * 2 : 16;
            items = xrealloc(items, cap * sizeof(*items));
        }
        snprintf(items[n].name, sizeof(items[n].name), "%s", de->d_name);
        n++;
    }
    closedir(d);
    if (n > 1) {
        qsort(items, n, sizeof(*items), cmp_item);
    }
    int count = 0;
    int scanned = 0;
    char first_err[200] = "";
    char unsupported[160] = "";
    for (size_t i = 0; i < n && count < max; i++) {
        char dev[64];
        char e[200] = "";
        if (ensure_dev_node(items[i].name, dev, sizeof(dev), e, sizeof(e)) < 0) {
            if (!first_err[0]) snprintf(first_err, sizeof(first_err), "%s", e);
            continue;
        }
        if (exclude_dev && exclude_dev[0] && strcmp(dev, exclude_dev) == 0) {
            continue;
        }
        scanned++;
        UsbVolume v;
        memset(&v, 0, sizeof(v));
        snprintf(v.name, sizeof(v.name), "%s", items[i].name);
        snprintf(v.dev, sizeof(v.dev), "%s", dev);
        char kind[48] = "";
        int pr = detect_fs(dev, &v, kind, sizeof(kind), e, sizeof(e));
        if (pr < 0) {
            if (!first_err[0] && e[0]) {
                snprintf(first_err, sizeof(first_err), "%s", e);
            }
            continue;
        }
        if (pr > 0) {
            if (kind[0] && strcmp(kind, "分区表") != 0 &&
                !strstr(unsupported, kind)) {
                size_t used = strlen(unsupported);
                if (used + strlen(kind) + 4 < sizeof(unsupported)) {
                    if (used) {
                        snprintf(unsupported + used, sizeof(unsupported) - used,
                                 "、%s", kind);
                    } else {
                        snprintf(unsupported, sizeof(unsupported), "%s", kind);
                    }
                }
            }
            continue;
        }
        v.bytes = block_bytes(items[i].name);
        volume_identity(items[i].name, &v);
        out[count++] = v;
    }
    free(items);
    if (count == 0) {
        if (scanned == 0) {
            UsbDiag diag;
            usb_diag(&diag);
            int hcds = diag.hcd_xhci + diag.hcd_ehci + diag.hcd_ohci +
                       diag.hcd_uhci + diag.hcd_other;
            if (hcds == 0) {
                snprintf(err, errn,
                         "未检测到 USB 主机控制器；请检查 BIOS 的 XHCI/USB 设置，"
                         "或在虚拟机中启用 USB 控制器。");
            } else if (diag.usb_devices == 0) {
                snprintf(err, errn,
                         "已检测到 USB 主机控制器，但未检测到 USB 设备；"
                         "请更换端口/线缆，VMware 需启动 USB 仲裁服务并连接设备。");
            } else if (diag.usb_block_devices == 0 && diag.storage_bound == 0) {
                snprintf(err, errn,
                         "已检测到 USB 设备，但未枚举出存储设备；"
                         "请确认设备为 U 盘/移动硬盘，并检查 usb-storage 驱动。");
            } else {
                snprintf(err, errn,
                         "USB 存储设备正在初始化或无法读取；请稍候按 R 刷新，"
                         "或重新插拔设备。");
            }
        } else if (unsupported[0]) {
            snprintf(err, errn,
                     "检测到 %d 个 USB 存储分区，但文件系统不受支持：%s。"
                     "支持 FAT12/16/32、exFAT、NTFS。",
                     scanned, unsupported);
        } else if (first_err[0]) {
            snprintf(err, errn, "未检测到可用 USB 分区：%s", first_err);
        } else {
            snprintf(err, errn,
                     "未检测到支持的 USB 分区（FAT12/16/32、exFAT、NTFS）。"
                     "请插入 U 盘后按 R 刷新。");
        }
    }
    return count;
}

static int path_safe(const char *rel)
{
    if (!rel || !rel[0]) {
        return 1;
    }
    if (strlen(rel) >= 480 || rel[0] == '/' || strstr(rel, "//") ||
        strstr(rel, "\\")) {
        return 0;
    }
    const char *p = rel;
    while (*p) {
        const char *slash = strchr(p, '/');
        size_t n = slash ? (size_t)(slash - p) : strlen(p);
        if (n == 0 || (n == 1 && p[0] == '.') ||
            (n == 2 && p[0] == '.' && p[1] == '.')) {
            return 0;
        }
        if (!slash) {
            break;
        }
        p = slash + 1;
    }
    return 1;
}

static int open_dir_rel(const char *mnt, const char *rel,
                        char *err, size_t errn)
{
    if (!path_safe(rel)) {
        snprintf(err, errn, "非法路径 / Invalid path");
        return -1;
    }
    int fd = open(mnt, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        snprintf(err, errn, "无法打开挂载点：%s", strerror(errno));
        return -1;
    }
    if (!rel || !rel[0]) {
        return fd;
    }
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", rel);
    char *save = NULL;
    for (char *part = strtok_r(tmp, "/", &save); part;
         part = strtok_r(NULL, "/", &save)) {
        int nfd = openat(fd, part,
                         O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int e = errno;
        close(fd);
        if (nfd < 0) {
            snprintf(err, errn, "无法进入目录 %s：%s", part, strerror(e));
            return -1;
        }
        fd = nfd;
    }
    return fd;
}

static const char *mount_reason(int e)
{
    switch (e) {
    case EACCES:
    case EPERM:
        return "权限不足";
    case ENODEV:
    case ENXIO:
        return "设备已移除";
    case EINVAL:
    case ENODATA:
        return "文件系统不受内核支持";
    case EIO:
        return "设备读取错误";
    case EBUSY:
        return "设备忙";
    case ENOMEM:
        return "内存不足";
    default:
        return "挂载失败";
    }
}

int usb_mount(const UsbVolume *v, char *mnt, size_t mntn,
              char *err, size_t errn)
{
    if (!v) {
        return -1;
    }
    if (ensure_dir(USB_ROOT) < 0) {
        snprintf(err, errn, "无法创建挂载目录：%s", strerror(errno));
        return -1;
    }
    snprintf(mnt, mntn, "%s/%s", USB_ROOT, v->name);
    umount2(mnt, MNT_DETACH);
    rmdir(mnt);
    if (mkdir(mnt, 0700) < 0 && errno != EEXIST) {
        snprintf(err, errn, "无法创建挂载点：%s", strerror(errno));
        return -1;
    }
    unsigned long flags = MS_RDONLY | MS_NOSUID | MS_NODEV |
                          MS_NOEXEC | MS_NOATIME;
    const char *opts = NULL;
    const char *fstype = v->fs;
    if (strcmp(v->fs, "vfat") == 0) {
        opts = "utf8=1";
    } else if (strcmp(v->fs, "exfat") == 0) {
        /* exFAT does not accept the vfat utf8= option. */
        opts = NULL;
    } else if (strcmp(v->fs, "ntfs3") == 0) {
        opts = "iocharset=utf8";
    }
    int rc = mount(v->dev, mnt, fstype, flags, opts);
    int saved = errno;
    if (rc < 0 && opts) {
        rc = mount(v->dev, mnt, fstype, flags, NULL);
        saved = errno;
    }
    if (rc < 0 && strcmp(v->fs, "ntfs3") == 0) {
        rc = mount(v->dev, mnt, "ntfs", flags, "iocharset=utf8");
        saved = errno;
        if (rc < 0) {
            rc = mount(v->dev, mnt, "ntfs", flags, NULL);
            saved = errno;
        }
    }
    if (rc < 0) {
        snprintf(err, errn, "挂载 %s（%s）失败：%s，%s",
                 v->dev, v->fs_label, mount_reason(saved), strerror(saved));
        rmdir(mnt);
        mnt[0] = '\0';
        return -1;
    }
    struct statvfs sv;
    if (statvfs(mnt, &sv) < 0 || !(sv.f_flag & ST_RDONLY)) {
        snprintf(err, errn, "分区未能以只读方式挂载，已拒绝导入");
        umount2(mnt, MNT_DETACH);
        rmdir(mnt);
        mnt[0] = '\0';
        return -1;
    }
    err[0] = '\0';
    return 0;
}

int usb_umount(const char *mnt, char *err, size_t errn)
{
    if (!mnt || !mnt[0]) {
        return 0;
    }
    int rc = umount2(mnt, 0);
    int saved = errno;
    if (rc < 0 && saved == EBUSY) {
        rc = umount2(mnt, MNT_DETACH);
        saved = errno;
    }
    rmdir(mnt);
    if (rc < 0) {
        snprintf(err, errn, "卸载 USB 失败：%s", strerror(saved));
        return -1;
    }
    return 0;
}

int usb_logo_extension(const char *name)
{
    return has_suffix_nocase(name, ".png") ||
           has_suffix_nocase(name, ".jpg") ||
           has_suffix_nocase(name, ".jpeg") ||
           has_suffix_nocase(name, ".ico") ||
           has_suffix_nocase(name, ".bmp");
}

static int entry_cmp(const void *a, const void *b)
{
    const UsbEntry *x = a;
    const UsbEntry *y = b;
    if (x->is_dir != y->is_dir) {
        return y->is_dir - x->is_dir;
    }
    return strcasecmp(x->name, y->name);
}

int usb_list(const char *mnt, const char *rel, UsbEntry *out, int max,
             int *truncated, char *err, size_t errn)
{
    if (truncated) *truncated = 0;
    char e[256] = "";
    int fd = open_dir_rel(mnt, rel, e, sizeof(e));
    if (fd < 0) {
        snprintf(err, errn, "%s", e);
        return -1;
    }
    int dfd = dup(fd);
    close(fd);
    if (dfd < 0) {
        snprintf(err, errn, "无法读取目录：%s", strerror(errno));
        return -1;
    }
    DIR *d = fdopendir(dfd);
    if (!d) {
        int e = errno;
        close(dfd);
        snprintf(err, errn, "无法读取目录：%s", strerror(e));
        return -1;
    }
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        if (!utf8_valid(de->d_name)) {
            continue;
        }
        struct stat st;
        if (fstatat(dirfd(d), de->d_name, &st, AT_SYMLINK_NOFOLLOW) < 0) {
            continue;
        }
        int is_dir = S_ISDIR(st.st_mode);
        int is_file = S_ISREG(st.st_mode);
        if (!is_dir && !is_file) {
            continue;
        }
        if (is_file && !usb_logo_extension(de->d_name)) {
            continue;
        }
        if (n == max) {
            if (truncated) *truncated = 1;
            break;
        }
        snprintf(out[n].name, sizeof(out[n].name), "%s", de->d_name);
        out[n].is_dir = is_dir;
        out[n].size = is_file ? (uint64_t)st.st_size : 0;
        n++;
    }
    closedir(d);
    if (n > 1) {
        qsort(out, (size_t)n, sizeof(*out), entry_cmp);
    }
    err[0] = '\0';
    return n;
}

int usb_read(const char *mnt, const char *rel, size_t max,
             unsigned char **out, size_t *outlen, char *err, size_t errn)
{
    *out = NULL;
    *outlen = 0;
    if (!path_safe(rel)) {
        snprintf(err, errn, "非法路径 / Invalid path");
        return -1;
    }
    char parent[512];
    const char *name;
    const char *slash = strrchr(rel, '/');
    if (slash) {
        size_t n = (size_t)(slash - rel);
        if (n >= sizeof(parent)) {
            snprintf(err, errn, "路径过长 / Path too long");
            return -1;
        }
        memcpy(parent, rel, n);
        parent[n] = '\0';
        name = slash + 1;
    } else {
        parent[0] = '\0';
        name = rel;
    }
    if (!name[0] || strchr(name, '/')) {
        snprintf(err, errn, "非法文件名 / Invalid file name");
        return -1;
    }
    char e[256] = "";
    int dfd = open_dir_rel(mnt, parent, e, sizeof(e));
    if (dfd < 0) {
        snprintf(err, errn, "%s", e);
        return -1;
    }
    int fd = openat(dfd, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    int saved = errno;
    close(dfd);
    if (fd < 0) {
        snprintf(err, errn, "无法打开文件 %s：%s", name, strerror(saved));
        return -1;
    }
    struct stat st;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        snprintf(err, errn, "不是普通文件 / Not a regular file");
        return -1;
    }
    if (st.st_size <= 0) {
        close(fd);
        snprintf(err, errn, "文件为空 / Empty file");
        return -1;
    }
    if ((uint64_t)st.st_size > max) {
        close(fd);
        snprintf(err, errn, "文件超过大小限制（10 MB） / File exceeds 10 MB");
        return -1;
    }
    size_t len = (size_t)st.st_size;
    unsigned char *data = malloc(len);
    if (!data) {
        close(fd);
        snprintf(err, errn, "内存不足 / Out of memory");
        return -1;
    }
    size_t got = 0;
    while (got < len) {
        ssize_t r = read(fd, data + got, len - got);
        if (r < 0 && errno == EINTR) {
            continue;
        }
        if (r <= 0) {
            break;
        }
        got += (size_t)r;
    }
    close(fd);
    if (got != len) {
        free(data);
        snprintf(err, errn, "读取失败，USB 可能已被拔出 / Read failed; USB may be removed");
        return -1;
    }
    *out = data;
    *outlen = len;
    err[0] = '\0';
    return 0;
}

int usb_hotplug_pending(void)
{
    static int fd = -2;
    if (fd == -2) {
        fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK,
                    NETLINK_KOBJECT_UEVENT);
        struct sockaddr_nl sa;
        memset(&sa, 0, sizeof(sa));
        sa.nl_family = AF_NETLINK;
        sa.nl_groups = 1; /* kernel uevent multicast */
        if (fd < 0 || bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
            if (fd >= 0) {
                close(fd);
            }
            fd = -1;
        }
    }
    if (fd < 0) {
        return 0;
    }
    int hit = 0;
    char buf[4096];
    for (;;) {
        ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);
        if (n <= 0) {
            break;
        }
        buf[n] = '\0';
        if (!strstr(buf, "/usb") ||
            (!strstr(buf, "ACTION=add") && !strstr(buf, "ACTION=remove"))) {
            continue;
        }
        if (strstr(buf, "SUBSYSTEM=block") || strstr(buf, "SUBSYSTEM=usb")) {
            hit = 1;
        }
    }
    return hit;
}
