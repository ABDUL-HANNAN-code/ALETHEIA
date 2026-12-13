/* SPDX-License-Identifier: GPL-3.0-or-later */
/* verify_worker: hashes an image with SHA-256 and BLAKE2b-256 in parallel. */
#include "common.h"
#include "sha256.h"
#include "blake2b.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop = 0;
static sem_t g_done;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

typedef struct {
    const char *path;
    int progress_fd;
    size_t chunk;
    char sha[65];
    char blake[65];
    uint64_t bytes;
    int error;
    char error_msg[160];
} Verify;

/* Each hasher reads the file independently so the two digests truly run in
 * parallel instead of sharing one read stream. */
static void *sha_thread(void *arg)
{
    Verify *v = arg;
    unsigned char *buf = xmalloc(v->chunk);
    sha256_ctx c;
    sha256_init(&c);
    int fd = open(v->path, O_RDONLY);
    if (fd < 0) {
        snprintf(v->error_msg, sizeof(v->error_msg), "open failed: %s", strerror(errno));
        v->error = 1;
    } else {
        ssize_t r = 0;
        while (!g_stop && (r = read(fd, buf, v->chunk)) > 0) {
            sha256_update(&c, buf, (size_t)r);
            v->bytes += (uint64_t)r;
        }
        if (r < 0) {
            snprintf(v->error_msg, sizeof(v->error_msg), "read failed: %s", strerror(errno));
            v->error = 1;
        }
        close(fd);
    }
    unsigned char raw[32];
    sha256_final(&c, raw);
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        v->sha[i * 2] = hx[raw[i] >> 4];
        v->sha[i * 2 + 1] = hx[raw[i] & 15];
    }
    v->sha[64] = '\0';
    free(buf);
    sem_post(&g_done);
    return NULL;
}

static void *blake_thread(void *arg)
{
    Verify *v = arg;
    unsigned char *buf = xmalloc(v->chunk);
    blake2b_ctx c;
    blake2b_init(&c, 32);
    int fd = open(v->path, O_RDONLY);
    if (fd < 0) {
        snprintf(v->error_msg, sizeof(v->error_msg), "open failed: %s", strerror(errno));
        v->error = 1;
    } else {
        ssize_t r = 0;
        while (!g_stop && (r = read(fd, buf, v->chunk)) > 0)
            blake2b_update(&c, buf, (size_t)r);
        if (r < 0) {
            snprintf(v->error_msg, sizeof(v->error_msg), "read failed: %s", strerror(errno));
            v->error = 1;
        }
        close(fd);
    }
    unsigned char raw[32];
    blake2b_final(&c, raw);
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        v->blake[i * 2] = hx[raw[i] >> 4];
        v->blake[i * 2 + 1] = hx[raw[i] & 15];
    }
    v->blake[64] = '\0';
    free(buf);
    sem_post(&g_done);
    return NULL;
}

int main(int argc, char **argv)
{
    const char *image = NULL;
    int progress_fd = -1;
    size_t chunk = 256 * 1024;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--image") == 0 && i + 1 < argc)
            image = argv[++i];
        else if (strcmp(argv[i], "--progress-fd") == 0 && i + 1 < argc)
            progress_fd = atoi(argv[++i]);
        else if (strcmp(argv[i], "--chunk") == 0 && i + 1 < argc)
            chunk = (size_t)strtoull(argv[++i], NULL, 10);
    }
    if (!image || chunk < 4096)
        die("usage: verify_worker --image PATH [--progress-fd FD]");

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    sem_init(&g_done, 0, 0);
    Verify v;
    memset(&v, 0, sizeof(v));
    v.path = image;
    v.progress_fd = progress_fd;
    v.chunk = chunk;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);

    pthread_t t1, t2;
    if (pthread_create(&t1, &attr, sha_thread, &v) != 0 ||
        pthread_create(&t2, &attr, blake_thread, &v) != 0) {
        die("cannot create hasher threads");
    }
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    pthread_attr_destroy(&attr);

    if (progress_fd >= 0) {
        char line[128];
        int n = snprintf(line, sizeof(line), "PROGRESS|%llu|%llu\n",
                         (unsigned long long)v.bytes, (unsigned long long)v.bytes);
        (void)write_all(progress_fd, line, (size_t)n);
    }

    if (v.error || g_stop) {
        char line[256];
        int n = snprintf(line, sizeof(line), "RESULT|FAIL||||%s\n",
                         g_stop ? "verification interrupted" : v.error_msg);
        if (progress_fd >= 0)
            (void)write_all(progress_fd, line, (size_t)n);
        return 1;
    }

    char line[256];
    int n = snprintf(line, sizeof(line), "RESULT|OK|%s|%s|%llu\n",
                     v.sha, v.blake, (unsigned long long)v.bytes);
    if (progress_fd >= 0)
        (void)write_all(progress_fd, line, (size_t)n);
    else
        fputs(line, stdout);
    return g_stop ? 2 : 0;
}
