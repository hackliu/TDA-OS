#ifndef TDA_STORAGE_H
#define TDA_STORAGE_H

#include <stddef.h>

#include "config.h"

typedef struct {
    int persistent;
    char device[64];
    char error[256];
} Storage;

/* Locate a FAT volume labelled TDA-DATA, mount it on /data and point cfg at
 * /data/tda.  Falls back to a tmpfs-backed directory when no volume is
 * available.  Returns 1 for persistent storage, 0 for RAM mode. */
int storage_setup(Config *cfg, Storage *st, int wait_seconds);
void storage_log(Config *cfg, const char *fmt, ...);

#endif
