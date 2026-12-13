/* SPDX-License-Identifier: GPL-3.0-or-later */
/* custodyd: listens on a FIFO, appends hash-linked custody events, and writes
 * periodic checkpoints by forking chain_check. */
#include "common.h"
#include "db.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop = 0;
static volatile sig_atomic_t g_status = 0;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static sem_t g_ck_done;
static Db g_db;
static char g_dbpath[1024];
static char g_case[64];
static int g_interval = 30;

static void on_signal(int sig)
{
    if (sig == SIGUSR1)
        g_status = 1;
    else
        g_stop = 1;
}

static int run_chain_check(char *out, size_t cap)
{
    int p[2];
    if (pipe(p) != 0)
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(p[0]);
        close(p[1]);
        return -1;
    }
    if (pid == 0) {
        close(p[0]);
        dup2(p[1], STDOUT_FILENO);
        close(p[1]);
        char checker[PATH_MAX];
        ssize_t n = readlink("/proc/self/exe", checker, sizeof(checker) - 1);
        if (n > 0) {
            checker[n] = '\0';
            char *slash = strrchr(checker, '/');
            if (slash) {
                snprintf(slash + 1, (size_t)(sizeof(checker) - (size_t)(slash + 1 - checker)),
                         "chain_check");
                execl(checker, "chain_check", "--db", g_dbpath, "--case", g_case, (char *)NULL);
            }
        }
        execlp("chain_check", "chain_check", "--db", g_dbpath,
               "--case", g_case, (char *)NULL);
        _exit(127);
    }
    close(p[1]);
    size_t used = 0;
    ssize_t r;
    while ((r = read(p[0], out + used, cap - 1 - used)) > 0) {
        used += (size_t)r;
        if (used >= cap - 1)
            break;
    }
    out[used] = '\0';
    close(p[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return -1;
}

static void do_checkpoint(void)
{
    char tail[65], out[512];
    pthread_mutex_lock(&g_lock);
    db_tail_hash(&g_db, g_case, tail);
    int rc = run_chain_check(out, sizeof(out));
    const char *result = rc == 0 ? "valid" : (rc == 1 ? "broken" : "error");
    if (db_checkpoint_add(&g_db, g_case, tail, result) != 0)
        vlog("ERROR", "cannot persist checkpoint");
    pthread_mutex_unlock(&g_lock);

    vlog("INFO", "checkpoint: %s (tail %.12s...) %s", result, tail,
         strstr(out, "CHAIN|broken") ? out : "");
}

static void *checkpoint_thread(void *arg)
{
    (void)arg;
    while (!g_stop) {
        struct timespec ts = { .tv_sec = 0, .tv_nsec = 200 * 1000 * 1000L };
        int elapsed = 0;
        while (!g_stop && elapsed < g_interval * 5) {
            nanosleep(&ts, NULL);
            elapsed++;
        }
        if (g_stop)
            break;
        do_checkpoint();
    }
    sem_post(&g_ck_done);
    return NULL;
}

static void handle_line(char *line)
{
    char *f[5];
    int n = parse_fields(line, f, 5);
    if (n < 4)
        return;
    pthread_mutex_lock(&g_lock);
    if (db_append_event(&g_db, g_case, trim(f[1]), trim(f[2]), trim(f[3]),
                        n >= 5 ? trim(f[4]) : "", NULL) != 0)
        vlog("ERROR", "cannot append custody event");
    pthread_mutex_unlock(&g_lock);
}

static void *listener_thread(void *arg)
{
    int fd = *(int *)arg;
    char buf[65536];
    size_t used = 0;

    while (!g_stop) {
        struct pollfd pfd = { .fd = fd, .events = POLLIN };
        int pr = poll(&pfd, 1, 500);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (pr == 0)
            continue;

        ssize_t r = read(fd, buf + used, sizeof(buf) - 1 - used);
        if (r < 0) {
            if (errno == EINTR || errno == EAGAIN)
                continue;
            break;
        }
        if (r == 0)
            continue;
        used += (size_t)r;
        buf[used] = '\0';

        char *start = buf;
        char *nl;
        while ((nl = strchr(start, '\n')) != NULL) {
            *nl = '\0';
            handle_line(start);
            start = nl + 1;
        }
        size_t left = strlen(start);
        memmove(buf, start, left);
        used = left;
    }
    return NULL;
}

int main(int argc, char **argv)
{
    const char *fifo = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--db") == 0 && i + 1 < argc)
            snprintf(g_dbpath, sizeof(g_dbpath), "%s", argv[++i]);
        else if (strcmp(argv[i], "--case") == 0 && i + 1 < argc)
            snprintf(g_case, sizeof(g_case), "%s", argv[++i]);
        else if (strcmp(argv[i], "--fifo") == 0 && i + 1 < argc)
            fifo = argv[++i];
        else if (strcmp(argv[i], "--interval") == 0 && i + 1 < argc)
            g_interval = atoi(argv[++i]);
    }
    if (!fifo || !g_dbpath[0] || !g_case[0])
        die("usage: custodyd --db PATH --case ID --fifo PATH [--interval SECONDS]");
    if (g_interval < 1)
        g_interval = 1;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGUSR1, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    if (mkfifo(fifo, 0660) != 0 && errno != EEXIST)
        die("cannot create fifo %s: %s", fifo, strerror(errno));

    struct stat st;
    if (stat(fifo, &st) != 0 || !S_ISFIFO(st.st_mode))
        die("%s is not a fifo", fifo);

    int fd = open(fifo, O_RDWR | O_NONBLOCK);
    if (fd < 0)
        die("cannot open fifo: %s", strerror(errno));

    if (db_open(&g_db, g_dbpath) != 0 || db_init_schema(&g_db) != 0)
        die("cannot open database");

    sem_init(&g_ck_done, 0, 0);

    pthread_t listener;
    if (pthread_create(&listener, NULL, listener_thread, &fd) != 0)
        die("cannot start listener thread");

    sem_t ck_sem;
    sem_init(&ck_sem, 0, 0);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    pthread_t checkpoint;
    if (pthread_create(&checkpoint, &attr, checkpoint_thread, &ck_sem) != 0)
        die("cannot start checkpoint thread");
    pthread_attr_destroy(&attr);

    vlog("INFO", "custodyd ready: case=%s fifo=%s interval=%ds", g_case, fifo, g_interval);

    while (!g_stop) {
        struct timespec ts = { .tv_sec = 1, .tv_nsec = 0 };
        nanosleep(&ts, NULL);
        if (g_status) {
            g_status = 0;
            char tail[65];
            pthread_mutex_lock(&g_lock);
            db_tail_hash(&g_db, g_case, tail);
            pthread_mutex_unlock(&g_lock);
            vlog("INFO", "SIGUSR1: journal tail %.16s...", tail);
        }
    }

    pthread_join(listener, NULL);
    while (sem_wait(&g_ck_done) != 0 && errno == EINTR)
        ;
    do_checkpoint();
    vlog("INFO", "final checkpoint written; shutting down");

    db_close(&g_db);
    close(fd);
    return 0;
}
