/* SPDX-License-Identifier: GPL-3.0-or-later */
/* verify_worker: hash an evidence image with SHA-256 and BLAKE2b-256.
 *
 * Algorithm A: both digests one after another in one thread.
 * Algorithm B: both digests in parallel in two threads.
 * Both non-default threads use 512 KB stacks (pthread_attr_setstacksize).
 * The main thread waits on sem_done for every hash thread and joins it.
 * A mutex protects the shared result struct (digests, bytes, status).
 *
 * Pipe P2 protocol:
 *   PROGRESS|<bytes>|<total>
 *   RESULT|OK|<sha256>|<blake2b-256>|<bytes>
 *   RESULT|FAIL||||<error>
 */
#include "blake2b.h"
#include "common.h"
#include "sha256.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define HASH_STACK (512 * 1024)

static volatile sig_atomic_t g_stop = 0;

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
    uint64_t bytes_sha;
    uint64_t bytes_blake;
    int error;
    char error_msg[192];
    pthread_mutex_t lock;
    sem_t done;
} Verify;

static void set_error(Verify *v, const char *msg)
{
    pthread_mutex_lock(&v->lock);
    if (!v->error) {
        v->error = 1;
        snprintf(v->error_msg, sizeof(v->error_msg), "%s", msg);
    }
    pthread_mutex_unlock(&v->lock);
}

static void emit_progress(Verify *v, uint64_t bytes, uint64_t total)
{
    if (v->progress_fd < 0)
        return;
    char line[128];
    int n = snprintf(line, sizeof(line), "PROGRESS|%llu|%llu\n",
                     (unsigned long long)bytes, (unsigned long long)total);
    if (n > 0)
        (void)write_all(v->progress_fd, line, (size_t)n);
}

static void bytes_to_hex(const unsigned char *raw, char out[65])
{
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hx[raw[i] >> 4];
        out[i * 2 + 1] = hx[raw[i] & 15];
    }
    out[64] = '\0';
}

/* which: 0 = SHA-256, 1 = BLAKE2b-256 */
static int hash_pass(Verify *v, int which, char out[65], uint64_t *bytes,
                     uint64_t total, int emit)
{
    unsigned char *buf = xmalloc(v->chunk);
    sha256_ctx sc;
    blake2b_ctx bc;
    if (which == 0)
        sha256_init(&sc);
    else
        blake2b_init(&bc, 32);

    int fd = open(v->path, O_RDONLY);
    if (fd < 0) {
        char msg[192];
        snprintf(msg, sizeof(msg), "open failed: %s", strerror(errno));
        set_error(v, msg);
        free(buf);
        return -1;
    }

    uint64_t n = 0;
    time_t last = 0;
    int rc = 0;
    while (!g_stop) {
        ssize_t r = read(fd, buf, v->chunk);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            char msg[192];
            snprintf(msg, sizeof(msg), "read failed: %s", strerror(errno));
            set_error(v, msg);
            rc = -1;
            break;
        }
        if (r == 0)
            break;
        if (which == 0)
            sha256_update(&sc, buf, (size_t)r);
        else
            blake2b_update(&bc, buf, (size_t)r);
        n += (uint64_t)r;

        if (emit && v->progress_fd >= 0) {
            time_t now = time(NULL);
            if (now != last || (last == 0 && n > 0)) {
                last = now;
                emit_progress(v, n, total);
            }
        }
    }
    close(fd);

    if (g_stop) {
        set_error(v, "verification interrupted");
        free(buf);
        return -2;
    }
    /* Always finish the context so the thread leaves a well-defined state. */
    unsigned char raw[32];
    if (which == 0)
        sha256_final(&sc, raw);
    else
        blake2b_final(&bc, raw);
    bytes_to_hex(raw, out);
    *bytes = n;
    free(buf);
    return rc;
}

static void store_digest(Verify *v, int which, const char *hex, uint64_t bytes)
{
    pthread_mutex_lock(&v->lock);
    if (which == 0) {
        snprintf(v->sha, sizeof(v->sha), "%s", hex);
        v->bytes_sha = bytes;
    } else {
        snprintf(v->blake, sizeof(v->blake), "%s", hex);
        v->bytes_blake = bytes;
    }
    pthread_mutex_unlock(&v->lock);
}

static void *sha_thread(void *arg)
{
    Verify *v = arg;
    char hex[65] = "";
    uint64_t bytes = 0;
    uint64_t total = 0;
    /* Total is only used for progress; the caller passes it through chunk 0. */
    total = v->bytes_sha;
    if (hash_pass(v, 0, hex, &bytes, total, 1) == 0)
        store_digest(v, 0, hex, bytes);
    sem_post(&v->done);
    return NULL;
}

static void *blake_thread(void *arg)
{
    Verify *v = arg;
    char hex[65] = "";
    uint64_t bytes = 0;
    if (hash_pass(v, 1, hex, &bytes, 0, 0) == 0)
        store_digest(v, 1, hex, bytes);
    sem_post(&v->done);
    return NULL;
}

static void *sequential_thread(void *arg)
{
    Verify *v = arg;
    char hex[65] = "";
    uint64_t bytes = 0;
    if (hash_pass(v, 0, hex, &bytes, v->bytes_sha, 1) == 0) {
        store_digest(v, 0, hex, bytes);
        if (hash_pass(v, 1, hex, &bytes, 0, 0) == 0)
            store_digest(v, 1, hex, bytes);
    }
    sem_post(&v->done);
    return NULL;
}

static int wait_done(sem_t *sem)
{
    while (sem_wait(sem) != 0) {
        if (errno == EINTR)
            continue;
        return -1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *image = NULL;
    const char *algo = "B";
    int progress_fd = -1;
    size_t chunk = 256 * 1024;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--image") == 0 && i + 1 < argc)
            image = argv[++i];
        else if (strcmp(argv[i], "--progress-fd") == 0 && i + 1 < argc)
            progress_fd = atoi(argv[++i]);
        else if (strcmp(argv[i], "--algo") == 0 && i + 1 < argc)
            algo = argv[++i];
        else if (strcmp(argv[i], "--chunk") == 0 && i + 1 < argc)
            chunk = (size_t)strtoull(argv[++i], NULL, 10);
    }
    if (!image || chunk < 4096 || (strcmp(algo, "A") != 0 && strcmp(algo, "B") != 0))
        die("usage: verify_worker --image PATH --progress-fd FD [--algo A|B]");

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    Verify v;
    memset(&v, 0, sizeof(v));
    v.path = image;
    v.progress_fd = progress_fd;
    v.chunk = chunk;
    pthread_mutex_init(&v.lock, NULL);
    sem_init(&v.done, 0, 0);

    uint64_t total = 0;
    if (file_size(image, &total) == 0)
        v.bytes_sha = total; /* progress total for the first pass */

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, HASH_STACK);

    int threads_expected = 0;
    if (strcmp(algo, "A") == 0) {
        pthread_t t;
        if (pthread_create(&t, &attr, sequential_thread, &v) != 0)
            die("cannot create verification thread");
        threads_expected = 1;
        if (wait_done(&v.done) == 0)
            pthread_join(t, NULL);
    } else {
        pthread_t t1, t2;
        if (pthread_create(&t1, &attr, sha_thread, &v) != 0 ||
            pthread_create(&t2, &attr, blake_thread, &v) != 0)
            die("cannot create verification threads");
        threads_expected = 2;
        for (int i = 0; i < threads_expected; i++)
            wait_done(&v.done);
        pthread_join(t1, NULL);
        pthread_join(t2, NULL);
    }
    pthread_attr_destroy(&attr);

    uint64_t bytes = 0;
    pthread_mutex_lock(&v.lock);
    bytes = v.bytes_sha;
    int error = v.error;
    char msg[192];
    snprintf(msg, sizeof(msg), "%s", v.error_msg);
    if (!error && v.bytes_sha != v.bytes_blake) {
        error = 1;
        snprintf(msg, sizeof(msg), "image changed while hashing");
    }
    pthread_mutex_unlock(&v.lock);

    if (error || g_stop) {
        if (progress_fd >= 0) {
            char line[320];
            int n = snprintf(line, sizeof(line), "RESULT|FAIL||||%s\n",
                             msg[0] ? msg : "verification failed");
            (void)write_all(progress_fd, line, (size_t)n);
        } else {
            fprintf(stderr, "verify_worker: %s\n", msg[0] ? msg : "failed");
        }
        sem_destroy(&v.done);
        return g_stop ? 2 : 1;
    }

    if (progress_fd >= 0) {
        emit_progress(&v, bytes, bytes);
        char line[256];
        int n = snprintf(line, sizeof(line), "RESULT|OK|%s|%s|%llu\n",
                         v.sha, v.blake, (unsigned long long)bytes);
        (void)write_all(progress_fd, line, (size_t)n);
    } else {
        printf("RESULT|OK|%s|%s|%llu\n", v.sha, v.blake, (unsigned long long)bytes);
    }
    sem_destroy(&v.done);
    return 0;
}
