#define _GNU_SOURCE
#include "storage.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "util.h"

#define DATA_MOUNT "/data"
#define DATA_LABEL "TDA-DATA"

static int already_mounted(char *dev, size_t devn)
{
    size_t len = 0;
    char *data = read_file("/proc/mounts", &len, 1 << 20);
    if (!data) {
        return 0;
    }
    int found = 0;
    char *save = NULL;
    for (char *line = strtok_r(data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char d[256], m[256];
        if (sscanf(line, "%255s %255s", d, m) == 2 && strcmp(m, DATA_MOUNT) == 0) {
            snprintf(dev, devn, "%s", d);
            found = 1;
            break;
        }
    }
    free(data);
    return found;
}

static int volume_label(const char *dev, char *label, size_t n)
{
    int fd = open(dev, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        return 0;
    }
    uint8_t b[512];
    ssize_t r = pread(fd, b, sizeof(b), 0);
    close(fd);
    if (r != (ssize_t)sizeof(b) || b[510] != 0x55 || b[511] != 0xAA) {
        return 0;
    }
    int is_fat32 = memcmp(b + 0x52, "FAT32   ", 8) == 0;
    if (!is_fat32 && memcmp(b + 0x36, "FAT", 3) != 0) {
        return 0;
    }
    size_t off = is_fat32 ? 0x47 : 0x2B;
    char raw[12];
    memcpy(raw, b + off, 11);
    raw[11] = '\0';
    size_t end = 11;
    while (end > 0 && (raw[end - 1] == ' ' || raw[end - 1] == '\0')) {
        raw[--end] = '\0';
    }
    if (end == 0) {
        return 0;
    }
    snprintf(label, n, "%s", raw);
    return strcasecmp(label, DATA_LABEL) == 0;
}

struct dev_entry {
    char name[128];
};

static int cmp_entry(const void *a, const void *b)
{
    return strcmp(((const struct dev_entry *)a)->name, ((const struct dev_entry *)b)->name);
}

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

static int find_volume(char *dev, size_t devn)
{
    DIR *d = opendir("/sys/class/block");
    if (!d) {
        return 0;
    }
    struct dev_entry *items = NULL;
    size_t n = 0, cap = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.' || skip_name(de->d_name)) {
            continue;
        }
        if (n == cap) {
            cap = cap ? cap * 2 : 32;
            items = xrealloc(items, cap * sizeof(*items));
        }
        snprintf(items[n].name, sizeof(items[n].name), "%s", de->d_name);
        n++;
    }
    closedir(d);
    if (n > 1) {
        qsort(items, n, sizeof(*items), cmp_entry);
    }
    int found = 0;
    for (size_t i = 0; i < n && !found; i++) {
        char uevent_path[256];
        snprintf(uevent_path, sizeof(uevent_path),
                 "/sys/class/block/%s/uevent", items[i].name);
        size_t len = 0;
        char *uevent = read_file(uevent_path, &len, 65536);
        if (!uevent) {
            continue;
        }
        char devname[128] = "";
        char *save = NULL;
        for (char *line = strtok_r(uevent, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
            if (strncmp(line, "DEVNAME=", 8) == 0) {
                snprintf(devname, sizeof(devname), "%s", line + 8);
                break;
            }
        }
        free(uevent);
        if (!devname[0]) {
            continue;
        }
        char path[256];
        snprintf(path, sizeof(path), "/dev/%s", devname);
        char label[64];
        if (volume_label(path, label, sizeof(label))) {
            snprintf(dev, devn, "%s", path);
            found = 1;
        }
    }
    free(items);
    return found;
}

static int try_mount(const char *dev)
{
    if (ensure_dir(DATA_MOUNT) < 0) {
        return -1;
    }
    if (mount(dev, DATA_MOUNT, "vfat", MS_NOSUID | MS_NODEV | MS_NOEXEC,
              "utf8=1,flush") == 0) {
        return 0;
    }
    if (mount(dev, DATA_MOUNT, "vfat", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL) == 0) {
        return 0;
    }
    return -1;
}

int storage_setup(Config *cfg, Storage *st, int wait_seconds)
{
    memset(st, 0, sizeof(*st));
    char dev[64] = "";
    int mounted = already_mounted(dev, sizeof(dev));
    if (!mounted) {
        uint64_t deadline = mono_ms() + (uint64_t)wait_seconds * 1000u;
        do {
            if (find_volume(dev, sizeof(dev))) {
                break;
            }
            usleep(200 * 1000);
        } while (mono_ms() < deadline);
        if (dev[0]) {
            if (try_mount(dev) == 0) {
                mounted = 1;
            } else {
                snprintf(st->error, sizeof(st->error),
                         "无法挂载 %s: %s", dev, strerror(errno));
            }
        }
    }
    if (mounted) {
        st->persistent = 1;
        snprintf(st->device, sizeof(st->device), "%s", dev);
        if (ensure_dir(DATA_MOUNT "/tda") < 0 ||
            ensure_dir(DATA_MOUNT "/tda/logo") < 0) {
            st->persistent = 0;
            snprintf(st->error, sizeof(st->error), "无法创建数据目录");
        }
    }
    if (st->persistent) {
        config_set_datadir(cfg, DATA_MOUNT "/tda", 1);
    } else {
        ensure_dir("/run");
        ensure_dir("/run/tda");
        ensure_dir("/run/tda/logo");
        config_set_datadir(cfg, "/run/tda", 0);
        if (st->error[0] == '\0') {
            snprintf(st->error, sizeof(st->error),
                     "未检测到 TDA-DATA 持久化分区");
        }
    }
    return st->persistent;
}

void storage_log(Config *cfg, const char *fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    char stamp[64];
    format_time_now(stamp, sizeof(stamp));
    char line[1200];
    snprintf(line, sizeof(line), "%s [INFO] %s\n", stamp, msg);
    if (cfg && cfg->log_path[0]) {
        struct stat st;
        if (stat(cfg->log_path, &st) == 0 && st.st_size > 512 * 1024) {
            char old[600];
            snprintf(old, sizeof(old), "%s.1", cfg->log_path);
            rename(cfg->log_path, old);
        }
        append_file(cfg->log_path, line, strlen(line));
    }
    fputs(line, stderr);
}
