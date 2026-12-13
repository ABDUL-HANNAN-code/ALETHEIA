/* SPDX-License-Identifier: GPL-3.0-or-later */
/* protect_ctl: user-space side of the kernel evidence-protection flag.
 * The kernel module/driver exposes /sys/block/<disk>/aletheia_protected. */
#include "common.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void disk_name(const char *device, char *out, size_t cap)
{
    const char *base = strrchr(device, '/');
    base = base ? base + 1 : device;
    snprintf(out, cap, "%s", base);
}

int main(int argc, char **argv)
{
    if (argc < 3)
        die("usage: protect_ctl <device> on|off|status");

    char disk[128], path[512];
    disk_name(argv[1], disk, sizeof(disk));
    snprintf(path, sizeof(path), "/sys/block/%s/aletheia_protected", disk);

    if (strcmp(argv[2], "status") == 0) {
        char state[16] = "unknown";
        FILE *f = fopen(path, "r");
        if (f) {
            if (fgets(state, sizeof(state), f))
                state[strcspn(state, "\n")] = '\0';
            fclose(f);
        } else {
            printf("PROTECT|%s|unsupported|%s\n", disk, strerror(errno));
            return 1;
        }
        printf("PROTECT|%s|%s\n", disk, strcmp(state, "1") == 0 ? "protected" : "unprotected");
        return 0;
    }

    if (strcmp(argv[2], "on") != 0 && strcmp(argv[2], "off") != 0)
        die("second argument must be on, off or status");

    int fd = open(path, O_WRONLY);
    if (fd < 0) {
        printf("PROTECT|%s|error|%s\n", disk, strerror(errno));
        return 1;
    }
    const char *value = strcmp(argv[2], "on") == 0 ? "1" : "0";
    int rc = write_all(fd, value, 1);
    int err = errno;
    close(fd);
    if (rc != 0) {
        printf("PROTECT|%s|error|%s\n", disk, strerror(err));
        return 1;
    }
    printf("PROTECT|%s|%s\n", disk, strcmp(value, "1") == 0 ? "protected" : "unprotected");
    return 0;
}
