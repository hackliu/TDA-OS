#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/kd.h>
#include <linux/fb.h>
#include <linux/vt.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/klog.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "modules.h"

static void kmsg(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        if (n > 0) {
            write(fd, buf, (size_t)n);
            write(fd, "\n", 1);
        }
        close(fd);
    }
#if TDA_DEV
    /* Direct serial mirror for headless development builds. */
    fd = open("/dev/ttyS0", O_WRONLY | O_NOCTTY | O_CLOEXEC);
    if (fd >= 0) {
        if (n > 0) {
            write(fd, "tda-init: ", 11);
            write(fd, buf, (size_t)n);
            write(fd, "\r\n", 2);
        }
        close(fd);
    }
#endif
}

static void write_str(const char *path, const char *value)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        write(fd, value, strlen(value));
        close(fd);
    }
}

static void mount_ignore(const char *src, const char *tgt, const char *fstype,
                         unsigned long flags, const char *data)
{
    if (mount(src, tgt, fstype, flags, data) < 0 && errno != EBUSY) {
        kmsg("tda-init: mount %s -> %s failed: %s", src, tgt, strerror(errno));
    }
}

static void load_modules(void)
{
    for (int i = 0; TDA_MODULES[i]; i++) {
        char path[512];
        snprintf(path, sizeof(path), "/modules/%s", TDA_MODULES[i]);
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            kmsg("tda-init: module %s missing", TDA_MODULES[i]);
            continue;
        }
        int rc = (int)syscall(SYS_finit_module, fd, "", 0);
        int err = errno;
        close(fd);
        if (rc < 0 && err != EEXIST) {
            kmsg("tda-init: load %s failed: %s", TDA_MODULES[i], strerror(err));
        } else {
            kmsg("tda-init: loaded %s", TDA_MODULES[i]);
        }
    }
}

static int all_digits(const char *s)
{
    if (!*s) {
        return 0;
    }
    for (; *s; s++) {
        if (*s < '0' || *s > '9') {
            return 0;
        }
    }
    return 1;
}

static int usb_disk_count(void)
{
    DIR *d = opendir("/sys/class/block");
    if (!d) {
        return 0;
    }
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') {
            continue;
        }
        char link[PATH_MAX], real[PATH_MAX];
        snprintf(link, sizeof(link), "/sys/class/block/%s", de->d_name);
        if (!realpath(link, real) || !strstr(real, "/usb")) {
            continue;
        }
        char part[PATH_MAX];
        snprintf(part, sizeof(part), "/sys/class/block/%s/partition", de->d_name);
        if (access(part, F_OK) == 0) {
            continue;
        }
        n++;
    }
    closedir(d);
    return n;
}

static int usb_mass_storage_interface(void)
{
    DIR *d = opendir("/sys/bus/usb/devices");
    if (!d) {
        return 0;
    }
    int found = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (!strchr(de->d_name, ':')) {
            continue;
        }
        char path[PATH_MAX], cls[8];
        snprintf(path, sizeof(path), "/sys/bus/usb/devices/%s/bInterfaceClass",
                 de->d_name);
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        ssize_t r = read(fd, cls, sizeof(cls) - 1);
        close(fd);
        if (r > 0) {
            cls[r] = '\0';
            if (strncmp(cls, "08", 2) == 0) {
                found = 1;
                break;
            }
        }
    }
    closedir(d);
    return found;
}

/* Record the USB inventory in the kernel log so a failed enumeration can be
 * told apart from a missing controller or storage driver. */
static void log_usb_state(void)
{
    int roots = 0, devices = 0;
    int xhci = 0, ehci = 0, ohci = 0, uhci = 0, other = 0;
    DIR *d = opendir("/sys/bus/usb/devices");
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            const char *name = de->d_name;
            if (strncmp(name, "usb", 3) == 0 && all_digits(name + 3)) {
                roots++;
                char path[PATH_MAX], target[PATH_MAX];
                snprintf(path, sizeof(path), "/sys/bus/usb/devices/%s/../driver", name);
                ssize_t r = readlink(path, target, sizeof(target) - 1);
                if (r > 0) {
                    target[r] = '\0';
                    const char *base = strrchr(target, '/');
                    base = base ? base + 1 : target;
                    if (strcmp(base, "xhci_hcd") == 0 ||
                        strcmp(base, "xhci-hcd") == 0) {
                        xhci++;
                    } else if (strcmp(base, "ehci_hcd") == 0 ||
                               strcmp(base, "ehci-pci") == 0) {
                        ehci++;
                    } else if (strcmp(base, "ohci_hcd") == 0 ||
                               strcmp(base, "ohci-pci") == 0) {
                        ohci++;
                    } else if (strcmp(base, "uhci_hcd") == 0 ||
                               strcmp(base, "uhci-pci") == 0) {
                        uhci++;
                    } else {
                        other++;
                    }
                } else {
                    other++;
                }
            } else if (strchr(name, '-') && !strchr(name, ':')) {
                devices++;
            }
        }
        closedir(d);
    }
    int disks = usb_disk_count();
    int has_msd = usb_mass_storage_interface();
    /* usb-storage probes asynchronously; give a mass-storage device up to two
       seconds to appear before logging the inventory. */
    if (devices > 0 && disks == 0 && has_msd) {
        for (int i = 0; i < 20 && disks == 0; i++) {
            usleep(100 * 1000);
            disks = usb_disk_count();
        }
    }
    kmsg("tda-init: USB controllers=%d (xhci=%d ehci=%d ohci=%d uhci=%d other=%d) devices=%d storage=%d",
         roots, xhci, ehci, ohci, uhci, other, devices, disks);
    if (roots == 0) {
        kmsg("tda-init: no USB host controller found; check BIOS XHCI/USB settings or the VM USB controller");
    } else if (devices == 0) {
        kmsg("tda-init: USB controller present but no USB device enumerated; check port/power or connect the device to the VM");
    } else if (disks == 0 && has_msd) {
        kmsg("tda-init: USB mass-storage interface present but no block disk after 2s; check usb-storage/usb_storage");
    }
}

static void setup_console(void)
{
    write_str("/proc/sys/kernel/printk", "1 1 1 1\n");
    write_str("/proc/sys/kernel/sysrq", "0\n");
    write_str("/proc/sys/kernel/panic_on_oops", "1\n");
    write_str("/sys/class/graphics/fbcon/cursor_blink", "0\n");
    int tty = open("/dev/tty0", O_RDWR | O_CLOEXEC);
    if (tty >= 0) {
        ioctl(tty, VT_ACTIVATE, 1);
        ioctl(tty, VT_WAITACTIVE, 1);
        ioctl(tty, KDSETMODE, KD_GRAPHICS);
        ioctl(tty, VT_LOCKSWITCH, 1);
        close(tty);
    }
}

#if TDA_DEV
static void debug_probe(void)
{
    size_t n = 0;
    char *cmdline = NULL;
    int fd = open("/proc/cmdline", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        char buf[512];
        ssize_t r = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (r > 0) {
            buf[r] = '\0';
            kmsg("cmdline=%s", buf);
        }
    }
    (void)cmdline;
    fd = open("/proc/filesystems", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        char buf[4096];
        ssize_t r = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (r > 0) {
            buf[r] = '\0';
            kmsg("filesystems vfat=%s", strstr(buf, "vfat") ? "yes" : "no");
        }
    }
    fd = open("/dev/vda", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        uint8_t b[512];
        ssize_t r = read(fd, b, sizeof(b));
        close(fd);
        kmsg("vda read=%zd label=%.11s", r, r == 512 ? (char *)b + 0x47 : "?");
    } else {
        kmsg("vda open failed: %s", strerror(errno));
    }
    mkdir("/mnt", 0755);
    errno = 0;
    int rc = mount("/dev/vda", "/mnt", "vfat", 0, "utf8=1,flush");
    kmsg("probe mount vda opts rc=%d errno=%s", rc, strerror(errno));
    if (rc != 0) {
        errno = 0;
        rc = mount("/dev/vda", "/mnt", "vfat", 0, NULL);
        kmsg("probe mount vda rc=%d errno=%s", rc, strerror(errno));
    }
    if (rc != 0) {
        errno = 0;
        rc = mount("/dev/vda", "/mnt", "vfat", 0, "iocharset=ascii");
        kmsg("probe ascii rc=%d errno=%s", rc, strerror(errno));
    }
    if (rc != 0) {
        errno = 0;
        rc = mount("/dev/vda", "/mnt", "vfat", 0, "iocharset=iso8859-1");
        kmsg("probe latin1 rc=%d errno=%s", rc, strerror(errno));
    }
    if (rc == 0) {
        char payload[643];
        memset(payload, 'A', sizeof(payload));
        int wfd = open("/mnt/probe.txt", O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0644);
        if (wfd >= 0) {
            ssize_t wr = write(wfd, payload, sizeof(payload));
            int fr = fsync(wfd);
            close(wfd);
            kmsg("probe write=%zd fsync=%d", wr, fr);
        } else {
            kmsg("probe write open failed: %s", strerror(errno));
        }
        int tfd = open("/mnt/probe.tmp", O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0644);
        if (tfd >= 0) {
            write(tfd, payload, 100);
            fsync(tfd);
            close(tfd);
            int rr = rename("/mnt/probe.tmp", "/mnt/probe2.txt");
            kmsg("probe rename=%d errno=%s", rr, strerror(errno));
            int dfd = open("/mnt", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (dfd >= 0) {
                fsync(dfd);
                close(dfd);
            }
        }
        int lfd = open("/mnt/config.ini.tmp.999", O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0644);
        if (lfd >= 0) {
            ssize_t wr = write(lfd, payload, sizeof(payload));
            int fr = fsync(lfd);
            close(lfd);
            int rr = rename("/mnt/config.ini.tmp.999", "/mnt/probe_long.ini");
            kmsg("probe longtmp write=%zd fsync=%d rename=%d errno=%s",
                 wr, fr, rr, strerror(errno));
            int dfd = open("/mnt", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (dfd >= 0) {
                fsync(dfd);
                close(dfd);
            }
        } else {
            kmsg("probe longtmp open failed: %s", strerror(errno));
        }
        sync();
        int ur = umount("/mnt");
        kmsg("probe umount=%d errno=%s", ur, strerror(errno));
    }
    char *log = malloc(65536);
    if (!log) {
        return;
    }
    int len = klogctl(3, log, 65536);
    if (len > 0) {
        log[len < 65535 ? len : 65535] = '\0';
        char *save = NULL;
        for (char *line = strtok_r(log, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
            if (strcasestr(line, "fat") || strcasestr(line, "utf8") ||
                strcasestr(line, "vda")) {
                kmsg("dmesg: %s", line);
            }
        }
    }
    free(log);
    (void)n;
}
#endif

#if TDA_DEV
static void fb_probe(void)
{
    int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        kmsg("fb open failed: %s", strerror(errno));
        return;
    }
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0 ||
        ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0) {
        kmsg("fb ioctl failed: %s", strerror(errno));
        close(fd);
        return;
    }
    struct stat st;
    fstat(fd, &st);
    kmsg("fb %ux%u virt %ux%u off %u,%u bpp=%u stride=%u smem=%lx len=%u rdev=%u:%u",
         var.xres, var.yres, var.xres_virtual, var.yres_virtual,
         var.xoffset, var.yoffset, var.bits_per_pixel, fix.line_length,
         (unsigned long)fix.smem_start, fix.smem_len,
         major(st.st_rdev), minor(st.st_rdev));
    ioctl(fd, FBIOBLANK, FB_BLANK_UNBLANK);
    size_t len = (size_t)fix.line_length * var.yres;
    void *map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map != MAP_FAILED) {
        uint32_t *p = map;
        for (size_t i = 0; i < len / 4; i++) {
            p[i] = 0x00203080u;
        }
        msync(map, len, MS_SYNC);
        munmap(map, len);
        kmsg("fb filled %zu bytes", len);
    } else {
        kmsg("fb mmap failed: %s", strerror(errno));
    }
    close(fd);
    sleep(5);
}
#endif

#if TDA_DEV
static void fb_readback(void)
{
    int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        kmsg("fb readback open failed: %s", strerror(errno));
        return;
    }
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0 ||
        ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0) {
        close(fd);
        return;
    }
    size_t len = (size_t)fix.line_length * var.yres;
    void *map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map != MAP_FAILED) {
        const uint32_t *row = (const uint32_t *)((uint8_t *)map + 100 * fix.line_length);
        kmsg("fb readback pixel=%08x", row[100]);
        for (int y = 200; y < 300; y++) {
            uint32_t *r = (uint32_t *)((uint8_t *)map + (size_t)y * fix.line_length);
            for (int x = 200; x < 300; x++) r[x] = 0x0000FF00u;
        }
        msync(map, len, MS_SYNC);
        kmsg("fb wrote green block");
        munmap(map, len);
    }
    close(fd);
}
#endif

static void reap_orphans(void)
{
    int st;
    while (waitpid(-1, &st, WNOHANG) > 0) {
    }
}

static void run_installer(void)
{
    pid_t pid = fork();
    if (pid == 0) {
        setenv("TZ", "CST-8", 1);
        execl("/app/tda-install", "tda-install",
              "--assets", "/app", "--install", "/install", "--fb", "/dev/fb0",
              (char *)NULL);
        kmsg("tda-init: exec installer failed: %s", strerror(errno));
        _exit(127);
    }
    if (pid < 0) {
        kmsg("tda-init: fork installer failed: %s", strerror(errno));
        return;
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0) {
        if (errno != EINTR) {
            break;
        }
    }
    reap_orphans();
    if (WIFEXITED(st) && WEXITSTATUS(st) == 42) {
        kmsg("tda-init: installer requested reboot");
        sync();
        reboot(RB_AUTOBOOT);
        sleep(2);
    }
}

int main(void)
{
    signal(SIGTERM, SIG_IGN);
    signal(SIGINT, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    umask(022);
    sethostname("tda-os", 6);
    setenv("TZ", "CST-8", 1);
    tzset();

    mount_ignore("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
    mount_ignore("sysfs", "/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
    mount_ignore("devtmpfs", "/dev", "devtmpfs", MS_NOSUID, "mode=0755");
    mkdir("/tmp", 0777);
    mkdir("/run", 0755);
    mkdir("/data", 0755);
    mount_ignore("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=64m,mode=1777");
    mount_ignore("tmpfs", "/run", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=64m,mode=0755");
    mount_ignore("tmpfs", "/dev/shm", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=64m,mode=1777");

    kmsg("tda-init: starting");
    load_modules();
    log_usb_state();
#if TDA_DEV
    debug_probe();
#endif
    setup_console();
#if TDA_DEV
    // fb_probe();
#endif

    for (int i = 0; i < 100 && access("/dev/fb0", F_OK) != 0; i++) {
        usleep(50 * 1000);
    }
    if (access("/dev/fb0", F_OK) != 0) {
        kmsg("tda-init: framebuffer /dev/fb0 not present");
    }

    for (;;) {
        pid_t pid = fork();
        if (pid == 0) {
            setenv("TZ", "CST-8", 1);
            execl("/app/tda-ui", "tda-ui", "--assets", "/app", "--fb", "/dev/fb0",
                  (char *)NULL);
            kmsg("tda-init: exec failed: %s", strerror(errno));
            _exit(127);
        }
        if (pid < 0) {
            kmsg("tda-init: fork failed: %s", strerror(errno));
            sleep(1);
            continue;
        }
#if TDA_DEV
        {
            static int done_readback = 0;
            if (!done_readback) {
                done_readback = 1;
                sleep(3);
                fb_readback();
            }
        }
#endif
        int st = 0;
        while (waitpid(pid, &st, 0) < 0) {
            if (errno != EINTR) {
                break;
            }
        }
        reap_orphans();
        if (WIFEXITED(st) && WEXITSTATUS(st) == 43) {
            kmsg("tda-init: starting disk installer");
            run_installer();
            kmsg("tda-init: installer finished, returning to UI");
            sleep(1);
            continue;
        }
        if (WIFEXITED(st) && WEXITSTATUS(st) == 42) {
            kmsg("tda-init: reboot requested");
            sync();
            reboot(RB_AUTOBOOT);
            sleep(2);
        }
        if (WIFEXITED(st) && WEXITSTATUS(st) == 44) {
            kmsg("tda-init: power-off requested");
            sync();
            reboot(RB_POWER_OFF);
            sleep(2);
        }
        kmsg("tda-init: UI exited (status 0x%x), restarting", st);
        sleep(1);
    }
}
