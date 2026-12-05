#define _GNU_SOURCE
#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <ucontext.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "storage.h"
#include "ui.h"
#include "util.h"

#if TDA_DEV
static void crash_handler(int sig, siginfo_t *si, void *ctx)
{
    (void)ctx;
    void *bt[32];
    int n = backtrace(bt, 32);
    int fd = open("/dev/ttyS0", O_WRONLY | O_NOCTTY | O_CLOEXEC);
    if (fd >= 0) {
        dprintf(fd, "tda-ui: signal %d addr=%p\r\n", sig, si->si_addr);
        backtrace_symbols_fd(bt, n, fd);
        close(fd);
    }
    _exit(139);
}
#endif

static void usage(const char *argv0)
{
    fprintf(stderr,
            "usage: %s [--fb /dev/fb0] [--assets /app]\n", argv0);
}

int main(int argc, char **argv)
{
    const char *fb = "/dev/fb0";
    const char *assets = "/app";
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--fb") == 0 && i + 1 < argc) {
            fb = argv[++i];
        } else if (strcmp(argv[i], "--assets") == 0 && i + 1 < argc) {
            assets = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else {
            usage(argv[0]);
            return 2;
        }
    }

    umask(022);
#if TDA_DEV
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = crash_handler;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL);
#endif
    setenv("TZ", "CST-8", 1);
    tzset();
    struct rlimit rl = {0, 0};
    setrlimit(RLIMIT_CORE, &rl);

    Config cfg;
    config_defaults(&cfg);
    Storage st;
    int persistent = storage_setup(&cfg, &st, 6);

    char dir[512];
    int ram = cfg.ram_mode;
    snprintf(dir, sizeof(dir), "%s", cfg.data_dir);

    int first_run = 0;
    if (!path_exists(cfg.config_path)) {
        first_run = 1;
        int src = config_save(&cfg);
        size_t vlen = 0;
        char *vdata = read_file(cfg.config_path, &vlen, 65536);
        storage_log(&cfg, "初始配置写入 rc=%d，回读 %zu 字节%s", src, vlen,
                    vdata ? "" : " (缺失)");
        free(vdata);
        if (src < 0) {
            fprintf(stderr, "cannot write initial config %s\n", cfg.config_path);
        }
    } else if (config_load(&cfg, cfg.config_path) < 0) {
        char bad[640];
        snprintf(bad, sizeof(bad), "%s.bad", cfg.config_path);
        rename(cfg.config_path, bad);
        config_defaults(&cfg);
        config_set_datadir(&cfg, dir, ram ? 0 : 1);
        config_save(&cfg);
        storage_log(&cfg, "配置文件损坏，已备份为 %s 并恢复默认值", bad);
    }

    storage_log(&cfg,
                "TDA-OS %s 启动：持久化存储=%s%s%s%s，配置=%s",
                TDA_VERSION,
                persistent ? "是" : "否",
                persistent ? "（" : "",
                persistent ? st.device : "",
                persistent ? "）" : "",
                cfg.config_path);
    if (persistent) {
        storage_log(&cfg, "持久化分区设备 %s 已挂载到 /data", st.device);
    } else {
        storage_log(&cfg, "警告：%s；修改仅在本次运行有效", st.error);
    }
    if (first_run) {
        storage_log(&cfg, "首次启动：已写入默认配置与默认管理密码");
    }

    int rc = ui_run(&cfg, &st, assets, fb);
    config_free(&cfg);
    return rc;
}
