/* SPDX-License-Identifier: GPL-3.0-or-later */
/* acq_worker: copy a source into a raw evidence image.
 *
 * Algorithm A: single-thread read -> write loop.
 * Algorithm B: reader thread -> semaphore-guarded ring -> writer thread.
 *              The reader thread uses a 1 MB stack (pthread_attr_setstacksize).
 * A mutex protects the ring head, tail and byte counter.
 *
 * Pipe P1 protocol (--progress-fd):
 *   PROGRESS|<bytes>|<total>
 *   RESULT|OK|<sha256>|<bytes>|<dest>
 *   RESULT|PARTIAL|<sha256>|<bytes>|<partial-path>
 *   RESULT|FAIL||||<error>
 *
 * SIGINT/SIGTERM: the worker stops, flushes, closes the destination and
 * renames it to <dest>.partial. A partial image is never reported complete.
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

#define READER_STACK (1024 * 1024)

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
    char error_msg[192];
    sha256_ctx sha;
} Acq;

static void emit(int fd, const char *fmt, ...)
{
    if (fd < 0)
        return;
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n > 0)
        (void)write_all(fd, line, (size_t)n);
}

static void emit_progress(Acq *a)
{
    uint64_t copied;
    pthread_mutex_lock(&a->lock);
    copied = a->copied;
    pthread_mutex_unlock(&a->lock);
    emit(a->progress_fd, "PROGRESS|%llu|%llu\n",
         (unsigned long long)copied, (unsigned long long)a->total);
}

static void set_error(Acq *a, const char *fmt, ...)
{
    pthread_mutex_lock(&a->lock);
    if (!a->error) {
        a->error = 1;
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(a->error_msg, sizeof(a->error_msg), fmt, ap);
        va_end(ap);
    }
    pthread_mutex_unlock(&a->lock);
    g_stop = 1;
}

static int wait_slot(Acq *a, sem_t *sem)
{
    (void)a;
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

/* Algorithm B: reader thread (source -> ring buffer) */
static void *reader_thread(void *arg)
{
    Acq *a = arg;

    while (!g_stop) {
        if (wait_slot(a, &a->sem_empty) != 0)
            break;

        pthread_mutex_lock(&a->lock);
        int idx = a->head;
        pthread_mutex_unlock(&a->lock);
        Slot *slot = &a->slots[idx];

        ssize_t r = read(a->src_fd, slot->data, a->slot_size);
        if (r < 0) {
            if (errno == EINTR) {
                sem_post(&a->sem_empty);
                continue;
            }
            set_error(a, "read failed: %s", strerror(errno));
            sem_post(&a->sem_empty);
            break;
        }

        if (r == 0) {
            slot->len = 0;
            pthread_mutex_lock(&a->lock);
            a->head = (a->head + 1) % a->nslots;
            a->eof = 1;
            pthread_mutex_unlock(&a->lock);
            sem_post(&a->sem_full);
            break;
        }

        slot->len = (size_t)r;
        pthread_mutex_lock(&a->lock);
        a->head = (a->head + 1) % a->nslots;
        pthread_mutex_unlock(&a->lock);
        sem_post(&a->sem_full);
    }
    return NULL;
}

/* Algorithm B: writer thread (ring buffer -> image file) */
static void *writer_thread(void *arg)
{
    Acq *a = arg;
    time_t last = 0;

    while (!g_stop) {
        if (wait_slot(a, &a->sem_full) != 0)
            break;

        pthread_mutex_lock(&a->lock);
        int idx = a->tail;
        pthread_mutex_unlock(&a->lock);
        Slot *slot = &a->slots[idx];

        if (slot->len == 0) {
            pthread_mutex_lock(&a->lock);
            a->tail = (a->tail + 1) % a->nslots;
            pthread_mutex_unlock(&a->lock);
            sem_post(&a->sem_empty);
            break;
        }

        if (write_all(a->dst_fd, slot->data, slot->len) != 0) {
            set_error(a, "write failed: %s", strerror(errno));
            sem_post(&a->sem_empty);
            break;
        }
        sha256_update(&a->sha, slot->data, slot->len);

        pthread_mutex_lock(&a->lock);
        a->copied += slot->len;
        a->tail = (a->tail + 1) % a->nslots;
        pthread_mutex_unlock(&a->lock);
        sem_post(&a->sem_empty);

        time_t now = time(NULL);
        if (now != last) {
            last = now;
            emit_progress(a);
        }
    }
    return NULL;
}

/* Algorithm A: single-thread read -> write loop */
static int run_single(Acq *a)
{
    unsigned char *buf = xmalloc(a->slot_size);
    time_t last = 0;

    while (!g_stop) {
        ssize_t r = read(a->src_fd, buf, a->slot_size);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            set_error(a, "read failed: %s", strerror(errno));
            break;
        }
        if (r == 0)
            break;
        if (write_all(a->dst_fd, buf, (size_t)r) != 0) {
            set_error(a, "write failed: %s", strerror(errno));
            break;
        }
        sha256_update(&a->sha, buf, (size_t)r);
        pthread_mutex_lock(&a->lock);
        a->copied += (uint64_t)r;
        pthread_mutex_unlock(&a->lock);

        time_t now = time(NULL);
        if (now != last) {
            last = now;
            emit_progress(a);
        }
    }
    free(buf);
    return a->error ? -1 : 0;
}

static void bytes_to_hex(const unsigned char raw[32], char out[65])
{
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hx[raw[i] >> 4];
        out[i * 2 + 1] = hx[raw[i] & 15];
    }
    out[64] = '\0';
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
    if (!src || !dst || progress_fd < 0 || slot_size < 4096 || nslots < 2 ||
        (strcmp(algo, "A") != 0 && strcmp(algo, "B") != 0))
        die("usage: acq_worker --source S --dest D --size N --progress-fd FD "
            "[--algo A|B]");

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
    pthread_mutex_init(&a.lock, NULL);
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

    if (strcmp(algo, "A") == 0) {
        run_single(&a);
    } else {
        a.slots = xcalloc((size_t)nslots, sizeof(Slot));
        for (int i = 0; i < nslots; i++)
            a.slots[i].data = xmalloc(slot_size);
        sem_init(&a.sem_empty, 0, (unsigned)nslots);
        sem_init(&a.sem_full, 0, 0);

        pthread_attr_t attr;
        pthread_attr_init(&attr);
        /* Non-default: the reader thread gets a 1 MB stack. */
        pthread_attr_setstacksize(&attr, READER_STACK);

        pthread_t reader, writer;
        if (pthread_create(&reader, &attr, reader_thread, &a) != 0) {
            set_error(&a, "cannot create reader thread");
        } else if (pthread_create(&writer, NULL, writer_thread, &a) != 0) {
            set_error(&a, "cannot create writer thread");
            pthread_join(reader, NULL);
        } else {
            pthread_join(reader, NULL);
            pthread_join(writer, NULL);
        }
        pthread_attr_destroy(&attr);
    }

    int error;
    char msg[192];
    uint64_t copied;
    pthread_mutex_lock(&a.lock);
    error = a.error;
    snprintf(msg, sizeof(msg), "%s", a.error_msg);
    copied = a.copied;
    pthread_mutex_unlock(&a.lock);

    int flush_rc = fsync(a.dst_fd);
    close(a.dst_fd);
    close(a.src_fd);
    if (flush_rc != 0 && !error) {
        error = 1;
        snprintf(msg, sizeof(msg), "fsync failed: %s", strerror(errno));
    }

    unsigned char raw[32];
    char digest[65];
    sha256_final(&a.sha, raw);
    bytes_to_hex(raw, digest);

    int partial = error || copied < total;
    emit_progress(&a);

    if (partial) {
        char *part = xasprintf("%s.partial", dst);
        unlink(part);
        if (rename(dst, part) != 0)
            vlog("WARN", "cannot rename %s to %s: %s", dst, part, strerror(errno));
        if (error)
            emit(progress_fd, "RESULT|FAIL||||%s\n", msg[0] ? msg : "acquisition failed");
        else
            emit(progress_fd, "RESULT|PARTIAL|%s|%llu|%s\n", digest,
                 (unsigned long long)copied, part);
        int rc = error ? 1 : 2;
        free(part);
        return rc;
    }

    emit(progress_fd, "RESULT|OK|%s|%llu|%s\n", digest,
         (unsigned long long)copied, dst);
    return 0;
}
