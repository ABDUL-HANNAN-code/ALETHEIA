/* Standalone write() attempt helper for the protection matrix.
 * Exit 0 if the device accepted a 512-byte write, non-zero otherwise. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    char buf[512] = {0};
    int fd;

    if (argc != 2) {
        fprintf(stderr, "usage: %s DEVICE\n", argv[0]);
        return 2;
    }
    fd = open(argv[1], O_WRONLY);
    if (fd < 0) {
        fprintf(stderr, "write attempt: open failed: %s\n", strerror(errno));
        return 1;
    }
    if (write(fd, buf, sizeof(buf)) != (ssize_t)sizeof(buf)) {
        fprintf(stderr, "write attempt: write failed: %s\n", strerror(errno));
        close(fd);
        return 1;
    }
    if (fsync(fd) != 0) {
        fprintf(stderr, "write attempt: fsync failed: %s\n", strerror(errno));
        close(fd);
        return 1;
    }
    close(fd);
    return 0;
}
