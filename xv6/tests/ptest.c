// SPDX-License-Identifier: GPL-3.0-or-later
// ptest: mark a file protected and confirm that all mutations fail.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fcntl.h"

int main(void)
{
    const char *path = "ptest.file";
    int fd = open(path, O_CREATE | O_RDWR);
    if (fd < 0) {
        fprintf(2, "ptest: cannot create %s\n", path);
        exit(1);
    }
    write(fd, "original", 8);
    close(fd);

    if (protect((char *)path) < 0) {
        fprintf(2, "ptest: protect failed\n");
        exit(1);
    }

    fd = open(path, O_WRONLY);
    if (fd >= 0) {
        if (write(fd, "X", 1) >= 0) {
            fprintf(2, "ptest: write unexpectedly succeeded\n");
            exit(1);
        }
        close(fd);
    }

    if (open(path, O_TRUNC) >= 0) {
        fprintf(2, "ptest: truncate unexpectedly succeeded\n");
        exit(1);
    }
    if (unlink((char *)path) >= 0) {
        fprintf(2, "ptest: unlink unexpectedly succeeded\n");
        exit(1);
    }

    printf("ptest: protected, write/truncate/unlink blocked\n");
    exit(0);
}
