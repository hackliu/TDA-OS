#define _GNU_SOURCE
#include "usb.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mount.h>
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

static int detect_fs(const char *dev, UsbVolume *v, char *err, size_t errn)
{
    int fd = open(dev, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        snprintf(err, errn, "无法打开 %s：%s", dev, strerror(errno));
        return -1;
    }
    unsigned char b[512];
    ssize_t r = pread(fd, b, sizeof(b), 0);
    close(fd);
    if (r != (ssize_t)sizeof(b) || b[510] != 0x55 || b[511] != 0xAA) {
        return -1;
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
        snprintf(v->fs_label, sizeof(v->fs_label), fat32 ? "FAT32" : "FAT12/16");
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
    return -1;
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
    char first_err[256] = "";
    for (size_t i = 0; i < n && count < max; i++) {
        char dev[64];
        char e[256] = "";
        if (ensure_dev_node(items[i].name, dev, sizeof(dev), e, sizeof(e)) < 0) {
            if (!first_err[0]) snprintf(first_err, sizeof(first_err), "%s", e);
            continue;
        }
        if (exclude_dev && exclude_dev[0] && strcmp(dev, exclude_dev) == 0) {
            continue;
        }
        UsbVolume v;
        memset(&v, 0, sizeof(v));
        snprintf(v.name, sizeof(v.name), "%s", items[i].name);
        snprintf(v.dev, sizeof(v.dev), "%s", dev);
        if (detect_fs(dev, &v, e, sizeof(e)) < 0) {
            if (!first_err[0] && e[0]) {
                snprintf(first_err, sizeof(first_err), "%s", e);
            }
            continue;
        }
        v.bytes = block_bytes(items[i].name);
        out[count++] = v;
    }
    free(items);
    if (count == 0) {
        if (first_err[0]) {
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
        snprintf(err, errn, "挂载 %s（%s）失败：%s", v->dev, v->fs_label,
                 strerror(saved));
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
