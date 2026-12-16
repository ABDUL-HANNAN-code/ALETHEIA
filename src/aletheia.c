/* SPDX-License-Identifier: GPL-3.0-or-later */
/* aletheia: command-line orchestrator.
 *
 * It forks and execs the acquisition worker, the verification worker, the
 * custody daemon and the chain checker, and records results in the case DB. */
#include "common.h"
#include "db.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
    char dir[PATH_MAX];
    char db[PATH_MAX];
    char case_id[64];
} Ctx;

typedef struct {
    char path[PATH_MAX];   /* canonical path from realpath() */
    uint64_t size;         /* bytes: file size or block-device size */
    const char *type;      /* "regular-file" or "block-device" */
    dev_t dev;
    ino_t ino;
} SourceInfo;

static volatile sig_atomic_t g_child = 0;

static void forward_signal(int sig)
{
    (void)sig;
    if (g_child > 0)
        kill((pid_t)g_child, SIGTERM);
}

static char *bin_dir(void)
{
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        char *slash = strrchr(buf, '/');
        if (slash) {
            *slash = '\0';
            return xstrdup(buf);
        }
    }
    return xstrdup(".");
}

static char *sibling(const char *name)
{
    char *dir = bin_dir();
    char *path = path_join(dir, name);
    free(dir);
    return path;
}

static char *gui_script(const char *name)
{
    char *dir = bin_dir();
    char *path = path_join(dir, "../gui");
    char *full = path_join(path, name);
    free(dir);
    free(path);
    if (access(full, R_OK) == 0)
        return full;
    free(full);
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd))) {
        char *p = path_join(cwd, "gui");
        char *f = path_join(p, name);
        free(p);
        if (access(f, R_OK) == 0)
            return f;
        free(f);
    }
    return NULL;
}

static int run_checked(char *const argv[])
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        execv(argv[0], argv);
        _exit(127);
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int resolve_case(const char *dir, Ctx *ctx, Db *db)
{
    char resolved[PATH_MAX];
    if (!realpath(dir, resolved))
        die("case directory not found: %s", dir);
    snprintf(ctx->dir, sizeof(ctx->dir), "%s", resolved);
    snprintf(ctx->db, sizeof(ctx->db), "%s/case.db", resolved);
    if (access(ctx->db, R_OK) != 0)
        die("%s is not an initialized case (missing case.db)", resolved);
    if (db_open(db, ctx->db) != 0)
        die("cannot open case database");
    /* One database holds exactly one case; read its identifier. */
    char *id = db_scalar(db, "SELECT case_id FROM cases LIMIT 1;");
    if (!id) {
        db_close(db);
        die("case database is empty");
    }
    snprintf(ctx->case_id, sizeof(ctx->case_id), "%s", id);
    free(id);
    return 0;
}

static int safe_token(const char *s)
{
    if (!s || !*s)
        return 0;
    for (const char *p = s; *p; p++) {
        if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_' && *p != '.')
            return 0;
    }
    return strstr(s, "..") == NULL;
}

static void sanitize(char *s)
{
    for (; *s; s++) {
        if (*s == '|' || *s == '\n' || *s == '\r')
            *s = ';';
    }
}

static void custody_event(Ctx *ctx, const char *actor, const char *event,
                          const char *subject, const char *detail)
{
    char fifo[PATH_MAX + 32];
    snprintf(fifo, sizeof(fifo), "%s/runtime/custody.fifo", ctx->dir);

    int fd = open(fifo, O_WRONLY | O_NONBLOCK);
    if (fd >= 0) {
        char line[PATH_MAX + 768];
        char det[PATH_MAX + 512];
        snprintf(det, sizeof(det), "%s", detail ? detail : "");
        sanitize(det);
        int n = snprintf(line, sizeof(line), "EVENT|%s|%s|%s|%s\n",
                         actor, event, subject, det);
        if (write_all(fd, line, (size_t)n) == 0) {
            close(fd);
            return;
        }
        close(fd);
    }

    Db db;
    if (db_open(&db, ctx->db) == 0) {
        char det[PATH_MAX + 512];
        snprintf(det, sizeof(det), "%s", detail ? detail : "");
        db_append_event(&db, ctx->case_id, actor, event, subject, det, NULL);
        db_close(&db);
    }
}

static void write_progress(Ctx *ctx, const char *id, const char *status,
                           uint64_t bytes, uint64_t total)
{
    char path[PATH_MAX + 32], tmp[PATH_MAX + 40];
    snprintf(path, sizeof(path), "%s/runtime/progress.json", ctx->dir);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    double pct = total ? (100.0 * (double)bytes / (double)total) : 0.0;
    char ts[32];
    now_iso(ts);
    fprintf(f, "{\"evidence_id\":\"%s\",\"status\":\"%s\",\"bytes\":%llu,"
               "\"total\":%llu,\"percent\":%.1f,\"updated\":\"%s\"}\n",
            id, status, (unsigned long long)bytes, (unsigned long long)total, pct, ts);
    fclose(f);
    rename(tmp, path);
}

static const char *protection_state(const char *source, int is_block,
                                    char *buf, size_t cap)
{
    if (!is_block) {
        snprintf(buf, cap, "regular-file");
        return buf;
    }
    if (strncmp(source, "/dev/", 5) != 0) {
        snprintf(buf, cap, "unsupported");
        return buf;
    }
    const char *base = strrchr(source, '/');
    base = base ? base + 1 : source;
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "/sys/block/%s/aletheia_protected", base);
    FILE *f = fopen(path, "r");
    if (!f) {
        snprintf(buf, cap, "unsupported");
        return buf;
    }
    char state[16] = "";
    if (!fgets(state, sizeof(state), f))
        snprintf(state, sizeof(state), "unknown");
    fclose(f);
    state[strcspn(state, "\n")] = '\0';
    snprintf(buf, cap, "%s", strcmp(state, "1") == 0 ? "protected" : "unprotected");
    return buf;
}

static int inspect_source(const char *source, SourceInfo *info,
                          char *err, size_t errcap)
{
    char resolved[PATH_MAX];
    struct stat st;

    if (!realpath(source, resolved)) {
        snprintf(err, errcap, "cannot resolve source: %s", strerror(errno));
        return -1;
    }
    if (stat(resolved, &st) != 0) {
        snprintf(err, errcap, "cannot stat source: %s", strerror(errno));
        return -1;
    }
    snprintf(info->path, sizeof(info->path), "%s", resolved);
    info->dev = st.st_dev;
    info->ino = st.st_ino;

    if (S_ISREG(st.st_mode)) {
        info->type = "regular-file";
        info->size = (uint64_t)st.st_size;
    } else if (S_ISBLK(st.st_mode)) {
        info->type = "block-device";
        if (file_size(resolved, &info->size) != 0) {
            snprintf(err, errcap, "cannot determine block device size: %s",
                     strerror(errno));
            return -1;
        }
    } else {
        snprintf(err, errcap,
                 "unsupported source type (not a regular file or block device)");
        return -1;
    }
    return 0;
}

/* Return 1 when dest is the same file as src or resolves to the same
 * canonical path, including when dest does not exist yet. */
static int source_is_destination(const SourceInfo *src, const char *dest)
{
    struct stat st;
    char resolved[PATH_MAX];

    if (stat(dest, &st) == 0) {
        if (st.st_dev == src->dev && st.st_ino == src->ino)
            return 1;
        if (realpath(dest, resolved) && strcmp(resolved, src->path) == 0)
            return 1;
    }

    /* Dest does not exist yet: resolve its parent directory and append the
     * final file name, so a symlinked parent directory is also caught. */
    char parent[PATH_MAX];
    int n = snprintf(parent, sizeof(parent), "%s", dest);
    if (n < 0 || (size_t)n >= sizeof(parent))
        return 0;
    char *slash = strrchr(parent, '/');
    if (!slash)
        return 0;
    *slash = '\0';
    const char *base = slash + 1;
    if (!realpath(parent, resolved))
        return 0;
    char candidate[PATH_MAX];
    n = snprintf(candidate, sizeof(candidate), "%s/%s", resolved, base);
    if (n < 0 || (size_t)n >= sizeof(candidate))
        return 0;
    return strcmp(candidate, src->path) == 0;
}

static int cmd_init(int argc, char **argv)
{
    const char *dir = NULL, *case_id = NULL, *examiner = NULL;
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--case-id") == 0 && i + 1 < argc)
            case_id = argv[++i];
        else if (strcmp(argv[i], "--examiner") == 0 && i + 1 < argc)
            examiner = argv[++i];
        else if (!dir)
            dir = argv[i];
    }
    if (!dir || !case_id || !examiner || !safe_token(case_id) ||
        strlen(case_id) >= sizeof(((Ctx *)0)->case_id))
        die("usage: aletheia init <case-dir> --case-id ID --examiner NAME");

    if (mkdir_p(dir, 0750) != 0)
        die("cannot create %s: %s", dir, strerror(errno));
    char sub[PATH_MAX];
    const char *parts[] = { "evidence", "runtime", "reports" };
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        snprintf(sub, sizeof(sub), "%s/%s", dir, parts[i]);
        if (mkdir_p(sub, 0750) != 0)
            die("cannot create %s: %s", sub, strerror(errno));
    }

    char resolved[PATH_MAX];
    if (!realpath(dir, resolved))
        die("cannot resolve %s", dir);
    char dbpath[PATH_MAX];
    snprintf(dbpath, sizeof(dbpath), "%s/case.db", resolved);

    Db db;
    if (db_open(&db, dbpath) != 0 || db_init_schema(&db) != 0)
        die("cannot initialize case database");
    char *existing_id = db_scalar(&db, "SELECT case_id FROM cases LIMIT 1;");
    if (existing_id && strcmp(existing_id, case_id) != 0)
        die("case directory already belongs to %s", existing_id);
    free(existing_id);
    if (db_case_init(&db, case_id, examiner, resolved) != 0)
        die("cannot write case record");
    db_close(&db);

    printf("CASE|initialized|%s|%s|%s\n", case_id, examiner, resolved);
    return 0;
}

static int cmd_acquire(int argc, char **argv)
{
    const char *dir = NULL, *source = NULL, *id = NULL, *label = "";
    const char *algo = "B";
    int allow_unprotected = 0;
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--id") == 0 && i + 1 < argc)
            id = argv[++i];
        else if (strcmp(argv[i], "--label") == 0 && i + 1 < argc)
            label = argv[++i];
        else if (strcmp(argv[i], "--algo") == 0 && i + 1 < argc)
            algo = argv[++i];
        else if (strcmp(argv[i], "--allow-unprotected") == 0)
            allow_unprotected = 1;
        else if (!dir)
            dir = argv[i];
        else if (!source)
            source = argv[i];
    }
    if (!dir || !source || !id || !safe_token(id))
        die("usage: aletheia acquire <case-dir> <source> --id ID [--label TEXT] [--algo A|B]");
    if (strcmp(algo, "A") != 0 && strcmp(algo, "B") != 0)
        die("--algo must be A or B");

    Ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    Db db;
    resolve_case(dir, &ctx, &db);

    /* Resolve the source first so symlinks and relative paths cannot bypass
     * the /dev/... protection check and the recorded identity is canonical. */
    SourceInfo srcinfo;
    char src_err[160];
    if (inspect_source(source, &srcinfo, src_err, sizeof(src_err)) != 0) {
        db_close(&db);
        die("cannot use source %s: %s", source, src_err);
    }

    int is_block = strcmp(srcinfo.type, "block-device") == 0;
    char pstate[64];
    protection_state(srcinfo.path, is_block, pstate, sizeof(pstate));
    if (is_block && strcmp(pstate, "protected") != 0 && !allow_unprotected) {
        db_close(&db);
        die("refusing unprotected block source (%s); use --allow-unprotected only for tests", pstate);
    }

    uint64_t total = srcinfo.size;

    char dest[PATH_MAX];
    int dn = snprintf(dest, sizeof(dest), "%s/evidence/%s.raw", ctx.dir, id);
    if (dn < 0 || (size_t)dn >= sizeof(dest)) {
        db_close(&db);
        die("destination path too long");
    }
    if (db_evidence_get(&db, ctx.case_id, id, &(Evidence){0}) == 0) {
        db_close(&db);
        die("evidence ID already exists: %s", id);
    }
    /* Check same-file aliases before the generic destination-exists test so
     * symlink and hard-link collisions get a specific error and no copy starts. */
    if (source_is_destination(&srcinfo, dest)) {
        db_close(&db);
        die("refusing: source resolves to the destination: %s", dest);
    }
    struct stat dst_st;
    if (lstat(dest, &dst_st) == 0) {
        db_close(&db);
        die("destination already exists: %s", dest);
    }
    if (errno != ENOENT) {
        db_close(&db);
        die("cannot check destination %s: %s", dest, strerror(errno));
    }

    char *worker = sibling("acq_worker");
    if (access(worker, X_OK) != 0) {
        free(worker);
        db_close(&db);
        die("acq_worker not found next to aletheia");
    }

    int p[2];
    if (pipe(p) != 0) {
        free(worker);
        db_close(&db);
        die("pipe failed");
    }

    pid_t pid = fork();
    if (pid < 0) {
        free(worker);
        db_close(&db);
        die("fork failed");
    }
    if (pid == 0) {
        close(p[0]);
        if (p[1] != 3) {
            dup2(p[1], 3);
            close(p[1]);
        }
        char sizebuf[32], fdbuf[8];
        snprintf(sizebuf, sizeof(sizebuf), "%llu", (unsigned long long)total);
        snprintf(fdbuf, sizeof(fdbuf), "3");
        char *args[] = {
            worker, "--source", (char *)source, "--dest", dest,
            "--size", sizebuf, "--algo", (char *)algo,
            "--progress-fd", fdbuf, NULL
        };
        execv(worker, args);
        _exit(127);
    }
    free(worker);
    close(p[1]);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = forward_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    g_child = pid;

    write_progress(&ctx, id, "running", 0, total);

    char line[1024], result[16] = "", sha[65] = "", dest_out[PATH_MAX] = "";
    uint64_t copied = 0;
    int last_pct = -1;
    while (read_line(p[0], line, sizeof(line)) > 0) {
        char *f[7];
        int n = parse_fields(line, f, 7);
        if (n >= 3 && strcmp(f[0], "PROGRESS") == 0) {
            copied = strtoull(f[1], NULL, 10);
            int pct = total ? (int)(100.0 * (double)copied / (double)total) : 0;
            if (pct != last_pct) {
                last_pct = pct;
                fprintf(stdout, "ACQ %3d%%  %llu / %llu bytes\n", pct,
                        (unsigned long long)copied, (unsigned long long)total);
                fflush(stdout);
            }
            write_progress(&ctx, id, "running", copied, total);
        } else if (n >= 2 && strcmp(f[0], "RESULT") == 0) {
            snprintf(result, sizeof(result), "%s", f[1]);
            if (strcmp(f[1], "OK") == 0 && n >= 5) {
                snprintf(sha, sizeof(sha), "%s", f[2]);
                copied = strtoull(f[3], NULL, 10);
                snprintf(dest_out, sizeof(dest_out), "%s", f[4]);
            } else if (n >= 6) {
                snprintf(dest_out, sizeof(dest_out), "%s", f[5]);
            }
        }
    }
    close(p[0]);

    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    g_child = 0;

    Evidence ev;
    memset(&ev, 0, sizeof(ev));
    snprintf(ev.id, sizeof(ev.id), "%s", id);
    snprintf(ev.label, sizeof(ev.label), "%s", label);
    snprintf(ev.source, sizeof(ev.source), "%s", srcinfo.path);
    snprintf(ev.dest, sizeof(ev.dest), "%s", dest);
    ev.size = copied;
    snprintf(ev.sha256, sizeof(ev.sha256), "%s", sha);
    now_iso(ev.acquired_at);

    int ok = strcmp(result, "OK") == 0 && sha[0];
    snprintf(ev.status, sizeof(ev.status), "%s", ok ? "complete" :
             (strcmp(result, "PARTIAL") == 0 ? "partial" : "failed"));
    db_evidence_add(&db, ctx.case_id, &ev);

    char detail[PATH_MAX + 512];
    snprintf(detail, sizeof(detail),
             "sha256=%s;bytes=%llu;algo=%s;source=%s;source_size=%llu;source_type=%s;protection=%s",
             sha, (unsigned long long)copied, algo, srcinfo.path,
             (unsigned long long)srcinfo.size, srcinfo.type, pstate);
    custody_event(&ctx, "aletheia", ok ? "EVIDENCE_ACQUIRED" :
                  (strcmp(result, "PARTIAL") == 0 ? "ACQUISITION_PARTIAL" : "ACQUISITION_FAILED"),
                  id, detail);

    write_progress(&ctx, id, ev.status, copied, total);
    db_close(&db);

    if (!ok) {
        fprintf(stderr, "acquisition %s: %s\n", ev.status, dest_out);
        return strcmp(result, "PARTIAL") == 0 ? 2 : 1;
    }
    printf("ACQUIRED|%s|%s|%llu|%s\n", id, sha, (unsigned long long)copied, dest_out);
    return 0;
}

static int cmd_verify(int argc, char **argv)
{
    const char *dir = NULL, *id = NULL;
    for (int i = 0; i < argc; i++) {
        if (!dir)
            dir = argv[i];
        else if (!id)
            id = argv[i];
    }
    if (!dir || !id)
        die("usage: aletheia verify <case-dir> <evidence-id>");

    Ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    Db db;
    resolve_case(dir, &ctx, &db);

    Evidence ev;
    if (db_evidence_get(&db, ctx.case_id, id, &ev) != 0) {
        db_close(&db);
        die("unknown evidence id: %s", id);
    }
    if (access(ev.dest, R_OK) != 0) {
        db_close(&db);
        die("image not found: %s", ev.dest);
    }

    char *worker = sibling("verify_worker");
    int p[2];
    if (pipe(p) != 0) {
        free(worker);
        db_close(&db);
        die("pipe failed");
    }
    pid_t pid = fork();
    if (pid < 0) {
        free(worker);
        db_close(&db);
        die("fork failed");
    }
    if (pid == 0) {
        close(p[0]);
        if (p[1] != 3) {
            dup2(p[1], 3);
            close(p[1]);
        }
        char *args[] = { worker, "--image", ev.dest, "--progress-fd", "3", NULL };
        execv(worker, args);
        _exit(127);
    }
    free(worker);
    close(p[1]);

    char line[1024], result[16] = "", sha[65] = "", blake[65] = "";
    uint64_t bytes = 0;
    while (read_line(p[0], line, sizeof(line)) > 0) {
        char *f[7];
        int n = parse_fields(line, f, 7);
        if (n >= 2 && strcmp(f[0], "RESULT") == 0) {
            snprintf(result, sizeof(result), "%s", f[1]);
            if (strcmp(f[1], "OK") == 0 && n >= 5) {
                snprintf(sha, sizeof(sha), "%s", f[2]);
                snprintf(blake, sizeof(blake), "%s", f[3]);
                bytes = strtoull(f[4], NULL, 10);
            }
        }
    }
    close(p[0]);

    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;

    int match = strcmp(result, "OK") == 0 && strcmp(sha, ev.sha256) == 0 &&
                bytes == ev.size;
    const char *status = match ? "verified" : "mismatch";
    db_evidence_set_status(&db, ctx.case_id, id, status, ev.sha256, blake);

    char detail[1024];
    snprintf(detail, sizeof(detail), "expected=%s;actual=%s;blake2b=%s;bytes=%llu",
             ev.sha256, sha, blake, (unsigned long long)bytes);
    custody_event(&ctx, "aletheia", match ? "EVIDENCE_VERIFIED" : "VERIFICATION_MISMATCH",
                  id, detail);
    db_close(&db);

    printf("VERIFY|%s|%s|expected=%s|actual=%s\n", id, status, ev.sha256, sha);
    return match ? 0 : 1;
}

static int cmd_custody_check(int argc, char **argv)
{
    if (argc < 1)
        die("usage: aletheia custody-check <case-dir>");
    Ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    Db db;
    resolve_case(argv[0], &ctx, &db);
    db_close(&db);
    char *checker = sibling("chain_check");
    char *args[] = { checker, "--db", ctx.db, "--case", ctx.case_id, NULL };
    execv(checker, args);
    die("cannot run chain_check");
    return 1;
}

static int cmd_daemon(int argc, char **argv)
{
    const char *dir = NULL;
    int interval = 30;
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--interval") == 0 && i + 1 < argc)
            interval = atoi(argv[++i]);
        else if (!dir)
            dir = argv[i];
    }
    if (!dir)
        die("usage: aletheia daemon <case-dir> [--interval SECONDS]");

    Ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    Db db;
    resolve_case(dir, &ctx, &db);
    db_close(&db);

    char runtime[PATH_MAX];
    snprintf(runtime, sizeof(runtime), "%s/runtime", ctx.dir);
    mkdir_p(runtime, 0750);
    char fifo[PATH_MAX];
    snprintf(fifo, sizeof(fifo), "%s/custody.fifo", runtime);
    char iv[16];
    snprintf(iv, sizeof(iv), "%d", interval);

    char *daemon = sibling("custodyd");
    char *args[] = { daemon, "--db", ctx.db, "--case", ctx.case_id,
                     "--fifo", fifo, "--interval", iv, NULL };
    execv(daemon, args);
    die("cannot run custodyd");
    return 1;
}

static int cmd_status(int argc, char **argv)
{
    if (argc < 1)
        die("usage: aletheia status <case-dir>");
    Ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    Db db;
    resolve_case(argv[0], &ctx, &db);

    CaseInfo info;
    db_case_get(&db, ctx.case_id, &info);
    int ev = db_count(&db, ctx.case_id, "evidence");
    int cu = db_count(&db, ctx.case_id, "custody");
    char chk_sql[512];
    char *q = db_quote(ctx.case_id);
    snprintf(chk_sql, sizeof(chk_sql),
             "SELECT COUNT(*) FROM checkpoints WHERE case_id=%s;", q);
    char *chk = db_scalar(&db, chk_sql);
    snprintf(chk_sql, sizeof(chk_sql),
             "SELECT ts||'|'||result FROM checkpoints WHERE case_id=%s ORDER BY id DESC LIMIT 1;", q);
    free(q);
    char *last = db_scalar(&db, chk_sql);

    printf("CASE|%s|%s|%s\n", info.case_id, info.examiner, info.created_at);
    printf("COUNTS|evidence=%d|custody=%d|checkpoints=%s\n", ev, cu, chk ? chk : "0");
    if (last)
        printf("CHECKPOINT|%s\n", last);
    free(chk);
    free(last);
    db_close(&db);
    return 0;
}

static int cmd_report(int argc, char **argv)
{
    const char *dir = NULL, *format = "html", *out = NULL;
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--format") == 0 && i + 1 < argc)
            format = argv[++i];
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (!dir)
            dir = argv[i];
    }
    if (!dir)
        die("usage: aletheia report <case-dir> [--format html|json] [--out FILE]");

    char *script = gui_script("report.py");
    if (!script)
        die("cannot locate gui/report.py");

    char *args[8];
    int n = 0;
    args[n++] = "python3";
    args[n++] = script;
    args[n++] = "--case-dir";
    args[n++] = (char *)dir;
    args[n++] = "--format";
    args[n++] = (char *)format;
    if (out) {
        args[n++] = "--out";
        args[n++] = (char *)out;
    }
    args[n] = NULL;

    pid_t pid = fork();
    if (pid == 0) {
        execvp("python3", args);
        _exit(127);
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    free(script);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}

static int cmd_gui(int argc, char **argv)
{
    const char *root = "cases";
    const char *port = "8484";
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--cases-root") == 0 && i + 1 < argc)
            root = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)
            port = argv[++i];
    }
    char *script = gui_script("server.py");
    if (!script)
        die("cannot locate gui/server.py");

    char *args[] = { "python3", script, "--cases-root", (char *)root,
                     "--port", (char *)port, NULL };
    execvp("python3", args);
    die("cannot start python3");
    return 1;
}

static int cmd_protect(int argc, char **argv)
{
    if (argc < 2)
        die("usage: aletheia protect <device> on|off|status");
    char *tool = sibling("protect_ctl");
    char *args[] = { tool, argv[0], argv[1], NULL };
    int rc = run_checked(args);
    free(tool);
    return rc;
}

static void usage(void)
{
    fprintf(stderr,
        "ALETHEIA %s - minimal forensic acquisition and custody toolkit\n\n"
        "  aletheia init <case-dir> --case-id ID --examiner NAME\n"
        "  aletheia acquire <case-dir> <source> --id ID [--label TEXT] [--algo A|B]\n"
        "  aletheia verify <case-dir> <evidence-id>\n"
        "  aletheia custody-check <case-dir>\n"
        "  aletheia daemon <case-dir> [--interval SECONDS]\n"
        "  aletheia status <case-dir>\n"
        "  aletheia report <case-dir> [--format html|json] [--out FILE]\n"
        "  aletheia protect <device> on|off|status\n"
        "  aletheia gui [--cases-root DIR] [--port PORT]\n",
        ALETHEIA_VERSION);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        usage();
        return 1;
    }
    const char *cmd = argv[1];
    int rest = 2;
    if (strcmp(cmd, "case") == 0 && argc >= 3) {
        cmd = argv[2];
        rest = 3;
    }
    if (strcmp(cmd, "init") == 0)
        return cmd_init(argc - rest, argv + rest);
    if (strcmp(cmd, "acquire") == 0)
        return cmd_acquire(argc - rest, argv + rest);
    if (strcmp(cmd, "verify") == 0)
        return cmd_verify(argc - rest, argv + rest);
    if (strcmp(cmd, "custody-check") == 0 || strcmp(cmd, "custody") == 0)
        return cmd_custody_check(argc - rest, argv + rest);
    if (strcmp(cmd, "daemon") == 0)
        return cmd_daemon(argc - rest, argv + rest);
    if (strcmp(cmd, "status") == 0)
        return cmd_status(argc - rest, argv + rest);
    if (strcmp(cmd, "report") == 0)
        return cmd_report(argc - rest, argv + rest);
    if (strcmp(cmd, "gui") == 0 || strcmp(cmd, "dashboard") == 0)
        return cmd_gui(argc - rest, argv + rest);
    if (strcmp(cmd, "protect") == 0)
        return cmd_protect(argc - rest, argv + rest);
    if (strcmp(cmd, "version") == 0 || strcmp(cmd, "--version") == 0) {
        printf("aletheia %s\n", ALETHEIA_VERSION);
        return 0;
    }
    usage();
    return 1;
}
