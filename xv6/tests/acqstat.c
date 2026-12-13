// SPDX-License-Identifier: GPL-3.0-or-later
// acqstat: show block-cache misses caused by reading a file.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fcntl.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(2, "usage: acqstat file\n");
        exit(1);
    }

    int before = diskreads();
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) {
        fprintf(2, "acqstat: cannot open %s\n", argv[1]);
        exit(1);
    }

    char buf[512];
    int total = 0, n;
    while ((n = read(fd, buf, sizeof(buf))) > 0)
        total += n;
    close(fd);

    int after = diskreads();
    printf("acqstat: bytes=%d diskreads before=%d after=%d delta=%d\n",
           total, before, after, after - before);
    exit(0);
}
