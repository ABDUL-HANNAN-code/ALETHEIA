// SPDX-License-Identifier: GPL-3.0-or-later
// vcheck: ask the kernel for the CRC32 of a file.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(2, "usage: vcheck file\n");
        exit(1);
    }

    uint crc = 0;
    if (fcrc(argv[1], &crc) < 0) {
        fprintf(2, "vcheck: fcrc failed for %s\n", argv[1]);
        exit(1);
    }

    printf("vcheck: %s crc32=0x%x\n", argv[1], crc);
    exit(0);
}
