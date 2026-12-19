/* Standalone BLKDISCARD attempt helper for the protection matrix.
 * Exit 0 if the ioctl succeeded, non-zero otherwise. */
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    uint64_t range[2] = {0, 0};
    int fd;

    if (argc != 2) {
        fprintf(stderr, "usage: %s DEVICE\n", argv[0]);
        return 2;
    }
    fd = open(argv[1], O_WRONLY);
    if (fd < 0) {
        fprintf(stderr, "discard attempt: open failed: %s\n", strerror(errno));
        return 1;
    }
    if (ioctl(fd, BLKGETSIZE64, &range[1]) != 0) {
        fprintf(stderr, "discard attempt: BLKGETSIZE64 failed: %s\n", strerror(errno));
        close(fd);
        return 1;
    }
    if (ioctl(fd, BLKDISCARD, range) != 0) {
        fprintf(stderr, "discard attempt: BLKDISCARD failed: %s\n", strerror(errno));
        close(fd);
        return 1;
    }
    close(fd);
    return 0;
}
