/* SPDX-License-Identifier: GPL-3.0-or-later */
/* acq_worker: copies a source into a raw evidence image.
 *
 * Algorithm A: one thread, read -> write.
 * Algorithm B: reader thread + writer thread over a semaphore-guarded ring.
 *
 * Protocol (pipe to the parent, fd given by --progress-fd):
 *   PROGRESS|<bytes>|<total>
 *   RESULT|OK|PARTIAL|FAIL|<sha256>|<bytes>|<dest-or-error>
 */
#include "common.h"
#include "sha256.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

typedef struct {
    unsigned char *data;
    size_t len;
} Slot;

typedef struct {
    int src_fd;
    int dst_fd;
    int progress_fd;
    uint64_t total;
    uint64_t copied;
    int nslots;
    size_t slot_size;
    Slot *slots;
    int head;
    int tail;
    sem_t sem_empty;
    sem_t sem_full;
    pthread_mutex_t lock;
    int eof;
    int error;
    char error_msg[160];
    sha256_ctx sha;
} Acq;

static void emit(int fd, const char *fmt, ...)
{
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n > 0)
        (void)write_all(fd, line, (size_t)n);
}

static int wait_slot(sem_t *sem)
{
    struct timespec ts;
    while (!g_stop) {
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 200 * 1000 * 1000L;
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec += 1;
            ts.tv_nsec -= 1000000000L;
        }
        if (sem_timedwait(sem, &ts) == 0)
            return 0;
        if (errno != EINTR && errno != ETIMEDOUT)
            return -1;
    }
    return -1;
}

static void *reader_thread(void *arg)
{
    Acq *a = arg;

    while (!g_stop) {
        if (wait_slot(&a->sem_empty) != 0)
            break;

        Slot *slot = &a->slots[a->head];
        ssize_t r = read(a->src_fd, slot->data, a->slot_size);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            snprintf(a->error_msg, sizeof(a->error_msg), "read failed: %s", strerror(errno));
            a->error = 1;
            g_stop = 1;
            break;
        }
        if (r == 0) {
            slot->len = 0;
            a->eof = 1;
            sem_post(&a->sem_full);
            break;
        }

        slot->len = (size_t)r;
        a->head = (a->head + 1) % a->nslots;
        sem_post(&a->sem_full);
    }

    /* Wake the writer if the reader stopped without producing a slot. */
    if (!a->eof) {
        if (sem_trywait(&a->sem_empty) == 0) {
            Slot *slot = &a->slots[a->head];
            slot->len = 0;
            a->head = (a->head + 1) % a->nslots;
            sem_post(&a->sem_full);
        }
    }
    return NULL;
}

static void *writer_thread(void *arg)
{
    Acq *a = arg;
    char last_progress = 0;
    time_t last = 0;

    while (1) {
        if (wait_slot(&a->sem_full) != 0)
            break;

        Slot *slot = &a->slots[a->tail];
        if (slot->len == 0) {
            a->tail = (a->tail + 1) % a->nslots;
            sem_post(&a->sem_empty);
            break;
        }

        if (write_all(a->dst_fd, slot->data, slot->len) != 0) {
            snprintf(a->error_msg, sizeof(a->error_msg), "write failed: %s", strerror(errno));
            a->error = 1;
            g_stop = 1;
            sem_post(&a->sem_empty);
            break;
        }

        sha256_update(&a->sha, slot->data, slot->len);
        a->copied += slot->len;
        a->tail = (a->tail + 1) % a->nslots;
        sem_post(&a->sem_empty);

        time_t now = time(NULL);
        if (now != last || (!last_progress && a->copied > 0)) {
            last = now;
            last_progress = 1;
            emit(a->progress_fd, "PROGRESS|%llu|%llu\n",
                 (unsigned long long)a->copied, (unsigned long long)a->total);
        }
    }
    return NULL;
}

static int run_single(Acq *a)
{
    unsigned char *buf = xmalloc(a->slot_size);
    time_t last = 0;

    while (!g_stop) {
        ssize_t r = read(a->src_fd, buf, a->slot_size);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            snprintf(a->error_msg, sizeof(a->error_msg), "read failed: %s", strerror(errno));
            a->error = 1;
            break;
        }
        if (r == 0)
            break;
        if (write_all(a->dst_fd, buf, (size_t)r) != 0) {
            snprintf(a->error_msg, sizeof(a->error_msg), "write failed: %s", strerror(errno));
            a->error = 1;
            break;
        }
        sha256_update(&a->sha, buf, (size_t)r);
        a->copied += (uint64_t)r;

        time_t now = time(NULL);
        if (now != last) {
            last = now;
            emit(a->progress_fd, "PROGRESS|%llu|%llu\n",
                 (unsigned long long)a->copied, (unsigned long long)a->total);
        }
    }
    free(buf);
    return a->error ? -1 : 0;
}

int main(int argc, char **argv)
{
    const char *src = NULL, *dst = NULL;
    const char *algo = "B";
    uint64_t total = 0;
    int progress_fd = -1;
    size_t slot_size = 1024 * 1024;
    int nslots = 4;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--source") == 0 && i + 1 < argc)
            src = argv[++i];
        else if (strcmp(argv[i], "--dest") == 0 && i + 1 < argc)
            dst = argv[++i];
        else if (strcmp(argv[i], "--size") == 0 && i + 1 < argc)
            total = strtoull(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--algo") == 0 && i + 1 < argc)
            algo = argv[++i];
        else if (strcmp(argv[i], "--progress-fd") == 0 && i + 1 < argc)
            progress_fd = atoi(argv[++i]);
        else if (strcmp(argv[i], "--block-size") == 0 && i + 1 < argc)
            slot_size = (size_t)strtoull(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--ring-slots") == 0 && i + 1 < argc)
            nslots = atoi(argv[++i]);
    }

    if (!src || !dst || progress_fd < 0 || slot_size < 4096 || nslots < 2)
        die("usage: acq_worker --source S --dest D --size N --progress-fd FD [--algo A|B]");

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    Acq a;
    memset(&a, 0, sizeof(a));
    a.progress_fd = progress_fd;
    a.total = total;
    a.nslots = nslots;
    a.slot_size = slot_size;
    sha256_init(&a.sha);

    a.src_fd = open(src, O_RDONLY);
    if (a.src_fd < 0) {
        emit(progress_fd, "RESULT|FAIL||||%s\n", strerror(errno));
        return 1;
    }
    /* Defense in depth: the worker may be started directly, and the source
     * path could change between the CLI checks and this process starting. */
    struct stat src_st, dst_st;
    if (fstat(a.src_fd, &src_st) != 0) {
        emit(progress_fd, "RESULT|FAIL||||%s\n", strerror(errno));
        close(a.src_fd);
        return 1;
    }
    if (!S_ISREG(src_st.st_mode) && !S_ISBLK(src_st.st_mode)) {
        emit(progress_fd, "RESULT|FAIL||||unsupported source type\n");
        close(a.src_fd);
        return 1;
    }
    if (stat(dst, &dst_st) == 0 &&
        dst_st.st_dev == src_st.st_dev && dst_st.st_ino == src_st.st_ino) {
        emit(progress_fd, "RESULT|FAIL||||source resolves to destination\n");
        close(a.src_fd);
        return 1;
    }
    if (lstat(dst, &dst_st) == 0) {
        emit(progress_fd, "RESULT|FAIL||||destination already exists\n");
        close(a.src_fd);
        return 1;
    }
    a.dst_fd = open(dst, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (a.dst_fd < 0) {
        emit(progress_fd, "RESULT|FAIL||||%s\n", strerror(errno));
        close(a.src_fd);
        return 1;
    }

    int failed = 0;
    if (strcmp(algo, "A") == 0) {
        failed = run_single(&a);
    } else {
        a.slots = xcalloc((size_t)nslots, sizeof(Slot));
        for (int i = 0; i < nslots; i++)
            a.slots[i].data = xmalloc(slot_size);
        sem_init(&a.sem_empty, 0, (unsigned)nslots);
        sem_init(&a.sem_full, 0, 0);
        pthread_mutex_init(&a.lock, NULL);

        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 1024 * 1024);

        pthread_t reader, writer;
        if (pthread_create(&reader, &attr, reader_thread, &a) != 0 ||
            pthread_create(&writer, NULL, writer_thread, &a) != 0) {
            snprintf(a.error_msg, sizeof(a.error_msg), "cannot create worker threads");
            a.error = 1;
            failed = -1;
        } else {
            pthread_join(reader, NULL);
            pthread_join(writer, NULL);
        }
        pthread_attr_destroy(&attr);
    }

    if (a.error)
        failed = -1;

    int partial = g_stop || a.copied < total || failed;
    fsync(a.dst_fd);
    close(a.dst_fd);
    close(a.src_fd);

    char digest[65];
    /* Recompute from the image so the reported value always describes the
     * bytes that actually reached disk. */
    {
        sha256_ctx check;
        unsigned char buf[256 * 1024];
        int fd = open(dst, O_RDONLY);
        sha256_init(&check);
        if (fd >= 0) {
            ssize_t r;
            while ((r = read(fd, buf, sizeof(buf))) > 0)
                sha256_update(&check, buf, (size_t)r);
            close(fd);
        }
        unsigned char raw[32];
        sha256_final(&check, raw);
        static const char hx[] = "0123456789abcdef";
        for (int i = 0; i < 32; i++) {
            digest[i * 2] = hx[raw[i] >> 4];
            digest[i * 2 + 1] = hx[raw[i] & 15];
        }
        digest[64] = '\0';
    }

    if (partial) {
        char *part = xmalloc(strlen(dst) + 9);
        sprintf(part, "%s.partial", dst);
        rename(dst, part);
        emit(progress_fd, "RESULT|%s|%s|%llu|%s\n",
             a.error ? "FAIL" : "PARTIAL", digest,
             (unsigned long long)a.copied, a.error ? a.error_msg : part);
        free(part);
        return a.error ? 1 : 2;
    }

    emit(progress_fd, "RESULT|OK|%s|%llu|%s\n", digest,
         (unsigned long long)a.copied, dst);
    return 0;
}
