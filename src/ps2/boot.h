#ifndef D2R_BOOT_H
#define D2R_BOOT_H

#define BOOT_MAX_MODULES 16

struct boot_module_result {
    const char *name;
    int id;
    int result;
    int ok;
};

/* Resets the IOP, loads the embedded modules and waits for the USB drive.
 * Returns 0 when every module load succeeded, -1 otherwise.
 * A missing USB drive is not a boot failure; check boot_usb_mounted(). */
int ps2_boot(void);

/* Summary line: "Boot ok" or "Boot error: <module> (<id>/<result>) ..." */
const char *boot_status_text(void);

int boot_ok(void);
int boot_usb_mounted(void);
int boot_module_count(void);
const struct boot_module_result *boot_module(int index);

#endif
