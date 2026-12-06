#ifndef TDA_USB_H
#define TDA_USB_H

#include <stddef.h>
#include <stdint.h>

#define USB_VOLUME_MAX 16
#define USB_ENTRY_MAX 512

typedef struct {
    char name[32];       /* kernel block name, e.g. sdb1 */
    char dev[64];        /* /dev/sdb1 */
    char fs[16];         /* vfat, exfat, ntfs3 */
    char fs_label[24];   /* human-readable filesystem type */
    char label[64];      /* FAT volume label when available */
    char model[48];      /* USB disk vendor/model, e.g. "SanDisk Ultra" */
    char speed[24];      /* link speed, e.g. "USB 3.0 5Gbps" */
    uint64_t bytes;
} UsbVolume;

typedef struct {
    char name[256];
    int is_dir;
    uint64_t size;
} UsbEntry;

/* USB host/storage inventory used for diagnostics shown in the import
 * wizard and written to admin.log. */
typedef struct {
    int hcd_xhci;
    int hcd_ehci;
    int hcd_ohci;
    int hcd_uhci;
    int hcd_other;
    int usb_devices;       /* non-root-hub USB devices */
    int usb_block_devices; /* USB-attached whole disks */
    int storage_bound;     /* interfaces bound to usb-storage/uas */
} UsbDiag;

/* Enumerate supported filesystems on USB-attached block devices.  exclude_dev
 * (e.g. /dev/sdb3) is skipped so the running TDA-DATA partition is never
 * offered as an import source.  Returns the number of volumes. */
int usb_scan(UsbVolume *out, int max, const char *exclude_dev,
             char *err, size_t errn);

/* Mount a volume read-only under /run/tda/usb and return the mount point. */
int usb_mount(const UsbVolume *v, char *mnt, size_t mntn,
              char *err, size_t errn);
int usb_umount(const char *mnt, char *err, size_t errn);

/* List a directory relative to the mount root.  Symlinks, special files and
 * unsupported image extensions are skipped.  *truncated is set when more than
 * max entries exist. */
int usb_list(const char *mnt, const char *rel, UsbEntry *out, int max,
             int *truncated, char *err, size_t errn);

/* Read a regular file without following symlinks or escaping the mount. */
int usb_read(const char *mnt, const char *rel, size_t max,
             unsigned char **out, size_t *outlen, char *err, size_t errn);

/* True when the name has a supported logo image extension. */
int usb_logo_extension(const char *name);

/* Fill in host-controller, USB device and storage-driver counts. */
void usb_diag(UsbDiag *d);

/* One-line Chinese summary of *d (always NUL-terminated). */
void usb_diag_summary(const UsbDiag *d, char *out, size_t n);

/* Drain pending kernel uevents and return 1 when a USB block add/remove
 * was seen.  Uses NETLINK_KOBJECT_UEVENT; no udev daemon is required. */
int usb_hotplug_pending(void);

#endif
