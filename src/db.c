/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "db.h"

#include "common.h"
#include "sha256.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int db_execf(Db *db, const char *fmt, ...)
{
    char sql[16384];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(sql, sizeof(sql), fmt, ap);
    va_end(ap);
    return db_exec(db, sql);
}

int db_open(Db *db, const char *path)
{
    db->h = NULL;
    if (sqlite3_open(path, &db->h) != 0) {
        vlog("ERROR", "cannot open database %s: %s", path,
             db->h ? sqlite3_errmsg(db->h) : "unknown error");
        if (db->h)
            sqlite3_close(db->h);
        db->h = NULL;
        return -1;
    }
    sqlite3_busy_timeout(db->h, 5000);
    if (db_exec(db, "PRAGMA journal_mode=WAL;") != 0 ||
        db_exec(db, "PRAGMA synchronous=FULL;") != 0 ||
        db_exec(db, "PRAGMA foreign_keys=ON;") != 0) {
        db_close(db);
        return -1;
    }
    return 0;
}

void db_close(Db *db)
{
    if (db && db->h) {
        sqlite3_close(db->h);
        db->h = NULL;
    }
}

int db_exec(Db *db, const char *sql)
{
    char *err = NULL;
    if (sqlite3_exec(db->h, sql, NULL, NULL, &err) != 0) {
        vlog("ERROR", "sqlite: %s", err ? err : "unknown error");
        sqlite3_free(err);
        return -1;
    }
    return 0;
}

char *db_quote(const char *s)
{
    if (!s)
        s = "";
    size_t n = 2;
    for (const char *p = s; *p; p++) {
        if (*p == '\'')
            n += 2;
        else
            n += 1;
    }
    char *out = xmalloc(n + 1);
    char *w = out;
    *w++ = '\'';
    for (const char *p = s; *p; p++) {
        if (*p == '\'')
            *w++ = '\'';
        *w++ = *p;
    }
    *w++ = '\'';
    *w = '\0';
    return out;
}

int db_init_schema(Db *db)
{
    return db_exec(db,
        "CREATE TABLE IF NOT EXISTS cases("
        " case_id TEXT PRIMARY KEY,"
        " examiner TEXT NOT NULL,"
        " created_at TEXT NOT NULL,"
        " root TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS evidence("
        " case_id TEXT NOT NULL,"
        " id TEXT NOT NULL,"
        " label TEXT NOT NULL DEFAULT '',"
        " source TEXT NOT NULL DEFAULT '',"
        " dest TEXT NOT NULL DEFAULT '',"
        " size INTEGER NOT NULL DEFAULT 0,"
        " status TEXT NOT NULL DEFAULT 'pending',"
        " sha256 TEXT NOT NULL DEFAULT '',"
        " blake2b TEXT NOT NULL DEFAULT '',"
        " acquired_at TEXT NOT NULL DEFAULT '',"
        " PRIMARY KEY(case_id, id));"
        "CREATE TABLE IF NOT EXISTS custody("
        " seq INTEGER PRIMARY KEY AUTOINCREMENT,"
        " case_id TEXT NOT NULL,"
        " ts TEXT NOT NULL,"
        " actor TEXT NOT NULL,"
        " event TEXT NOT NULL,"
        " subject TEXT NOT NULL DEFAULT '',"
        " detail TEXT NOT NULL DEFAULT '',"
        " prev_hash TEXT NOT NULL,"
        " hash TEXT NOT NULL);"
        "CREATE INDEX IF NOT EXISTS idx_custody_case ON custody(case_id, seq);"
        "CREATE TABLE IF NOT EXISTS checkpoints("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " case_id TEXT NOT NULL,"
        " ts TEXT NOT NULL,"
        " entries INTEGER NOT NULL DEFAULT 0,"
        " chain_hash TEXT NOT NULL,"
        " result TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS protection("
        " device TEXT PRIMARY KEY,"
        " state TEXT NOT NULL,"
        " updated_at TEXT NOT NULL);");
}

void db_chain_hash(const char *prev, const char *ts, const char *actor,
                       const char *event, const char *subject, const char *detail,
                       char out[65])
{
    size_t n = strlen(prev) + strlen(ts) + strlen(actor) + strlen(event) +
               strlen(subject) + strlen(detail) + 6;
    char *buf = xmalloc(n);
    snprintf(buf, n, "%s|%s|%s|%s|%s|%s", prev, ts, actor, event, subject, detail);
    sha256_hex(buf, strlen(buf), out);
    free(buf);
}

int db_tail_hash(Db *db, const char *case_id, char out[65])
{
    memset(out, '0', 64);
    out[64] = '\0';

    char *q = db_quote(case_id);
    char sql[1024];
    snprintf(sql, sizeof(sql),
             "SELECT hash FROM custody WHERE case_id=%s ORDER BY seq DESC LIMIT 1;", q);
    free(q);

    char *value = db_scalar(db, sql);
    if (value && strlen(value) == 64)
        memcpy(out, value, 65);
    free(value);
    return 0;
}

int db_append_event(Db *db, const char *case_id, const char *actor,
                    const char *event, const char *subject, const char *detail,
                    char out_hash[65])
{
    if (db_exec(db, "BEGIN IMMEDIATE;") != 0)
        return -1;

    char prev[65], hash[65], ts[32];
    db_tail_hash(db, case_id, prev);
    now_iso(ts);
    db_chain_hash(prev, ts, actor ? actor : "", event ? event : "",
               subject ? subject : "", detail ? detail : "", hash);

    char *q_case = db_quote(case_id);
    char *q_ts = db_quote(ts);
    char *q_actor = db_quote(actor);
    char *q_event = db_quote(event);
    char *q_subject = db_quote(subject);
    char *q_detail = db_quote(detail);
    char *q_prev = db_quote(prev);
    char *q_hash = db_quote(hash);

    int rc = db_execf(db,
        "INSERT INTO custody(case_id, ts, actor, event, subject, detail, prev_hash, hash)"
        " VALUES(%s,%s,%s,%s,%s,%s,%s,%s);",
        q_case, q_ts, q_actor, q_event, q_subject, q_detail, q_prev, q_hash);

    free(q_case); free(q_ts); free(q_actor); free(q_event);
    free(q_subject); free(q_detail); free(q_prev); free(q_hash);

    if (rc != 0 || db_exec(db, "COMMIT;") != 0) {
        db_exec(db, "ROLLBACK;");
        return -1;
    }
    if (out_hash)
        memcpy(out_hash, hash, 65);
    return 0;
}

int db_case_init(Db *db, const char *case_id, const char *examiner, const char *root)
{
    char ts[32];
    now_iso(ts);
    char *q_id = db_quote(case_id);
    char *q_ex = db_quote(examiner);
    char *q_ts = db_quote(ts);
    char *q_root = db_quote(root);
    int rc = db_execf(db,
        "INSERT OR IGNORE INTO cases(case_id, examiner, created_at, root)"
        " VALUES(%s,%s,%s,%s);", q_id, q_ex, q_ts, q_root);
    free(q_id); free(q_ex); free(q_ts); free(q_root);
    if (rc != 0)
        return -1;

    if (db_count(db, case_id, "custody") == 0) {
        char detail[256];
        snprintf(detail, sizeof(detail), "examiner=%s", examiner ? examiner : "");
        if (db_append_event(db, case_id, examiner ? examiner : "system",
                            "CASE_OPENED", case_id, detail, NULL) != 0)
            return -1;
    }
    return 0;
}

int db_case_exists(Db *db, const char *case_id)
{
    return db_count(db, case_id, "cases") > 0;
}

typedef struct {
    CaseInfo *info;
    int found;
} CaseRow;

static int case_cb(void *arg, int argc, char **argv, char **cols)
{
    (void)cols;
    CaseRow *row = arg;
    if (argc < 4)
        return 0;
    snprintf(row->info->case_id, sizeof(row->info->case_id), "%s", argv[0] ? argv[0] : "");
    snprintf(row->info->examiner, sizeof(row->info->examiner), "%s", argv[1] ? argv[1] : "");
    snprintf(row->info->created_at, sizeof(row->info->created_at), "%s", argv[2] ? argv[2] : "");
    snprintf(row->info->root, sizeof(row->info->root), "%s", argv[3] ? argv[3] : "");
    row->found = 1;
    return 0;
}

int db_case_get(Db *db, const char *case_id, CaseInfo *out)
{
    memset(out, 0, sizeof(*out));
    char *q = db_quote(case_id);
    char sql[512];
    snprintf(sql, sizeof(sql),
             "SELECT case_id, examiner, created_at, root FROM cases WHERE case_id=%s;", q);
    free(q);

    CaseRow row = { .info = out, .found = 0 };
    char *err = NULL;
    if (sqlite3_exec(db->h, sql, case_cb, &row, &err) != 0) {
        sqlite3_free(err);
        return -1;
    }
    return row.found ? 0 : -1;
}

int db_evidence_add(Db *db, const char *case_id, const Evidence *ev)
{
    char *q_id = db_quote(ev->id);
    char *q_label = db_quote(ev->label);
    char *q_source = db_quote(ev->source);
    char *q_dest = db_quote(ev->dest);
    char *q_status = db_quote(ev->status);
    char *q_sha = db_quote(ev->sha256);
    char *q_blake = db_quote(ev->blake2b);
    char *q_time = db_quote(ev->acquired_at);
    char *q_caseid = db_quote(case_id);
    int rc = db_execf(db,
        "INSERT INTO evidence"
        "(case_id,id,label,source,dest,size,status,sha256,blake2b,acquired_at)"
        " VALUES(%s,%s,%s,%s,%s,%llu,%s,%s,%s,%s);",
        q_caseid, q_id, q_label, q_source, q_dest,
        (unsigned long long)ev->size, q_status, q_sha, q_blake, q_time);
    free(q_id); free(q_label); free(q_source); free(q_dest);
    free(q_status); free(q_sha); free(q_blake); free(q_time); free(q_caseid);
    return rc;
}

typedef struct {
    Evidence *ev;
    int found;
} EvidenceRow;

static int evidence_cb(void *arg, int argc, char **argv, char **cols)
{
    (void)cols;
    EvidenceRow *row = arg;
    if (argc < 10)
        return 0;
    snprintf(row->ev->id, sizeof(row->ev->id), "%s", argv[0] ? argv[0] : "");
    snprintf(row->ev->label, sizeof(row->ev->label), "%s", argv[1] ? argv[1] : "");
    snprintf(row->ev->source, sizeof(row->ev->source), "%s", argv[2] ? argv[2] : "");
    snprintf(row->ev->dest, sizeof(row->ev->dest), "%s", argv[3] ? argv[3] : "");
    row->ev->size = (uint64_t)strtoull(argv[4] ? argv[4] : "0", NULL, 10);
    snprintf(row->ev->status, sizeof(row->ev->status), "%s", argv[5] ? argv[5] : "");
    snprintf(row->ev->sha256, sizeof(row->ev->sha256), "%s", argv[6] ? argv[6] : "");
    snprintf(row->ev->blake2b, sizeof(row->ev->blake2b), "%s", argv[7] ? argv[7] : "");
    snprintf(row->ev->acquired_at, sizeof(row->ev->acquired_at), "%s", argv[8] ? argv[8] : "");
    /* argv[9] is case_id */
    row->found = 1;
    return 0;
}

int db_evidence_get(Db *db, const char *case_id, const char *id, Evidence *out)
{
    memset(out, 0, sizeof(*out));
    char *q_case = db_quote(case_id);
    char *q_id = db_quote(id);
    char sql[1024];
    snprintf(sql, sizeof(sql),
             "SELECT id,label,source,dest,size,status,sha256,blake2b,acquired_at,case_id"
             " FROM evidence WHERE case_id=%s AND id=%s;", q_case, q_id);
    free(q_case); free(q_id);

    EvidenceRow row = { .ev = out, .found = 0 };
    char *err = NULL;
    if (sqlite3_exec(db->h, sql, evidence_cb, &row, &err) != 0) {
        sqlite3_free(err);
        return -1;
    }
    return row.found ? 0 : -1;
}

int db_evidence_set_status(Db *db, const char *case_id, const char *id,
                           const char *status, const char *sha, const char *blake)
{
    char *q_case = db_quote(case_id);
    char *q_id = db_quote(id);
    char *q_status = db_quote(status);
    char *q_sha = db_quote(sha);
    char *q_blake = db_quote(blake);
    int rc = db_execf(db,
        "UPDATE evidence SET status=%s, sha256=%s, blake2b=%s"
        " WHERE case_id=%s AND id=%s;",
        q_status, q_sha, q_blake, q_case, q_id);
    free(q_case); free(q_id); free(q_status); free(q_sha); free(q_blake);
    return rc;
}

int db_checkpoint_add(Db *db, const char *case_id, const char *chain_hash,
                      const char *result)
{
    char ts[32];
    now_iso(ts);
    int entries = db_count(db, case_id, "custody");
    char *q_case = db_quote(case_id);
    char *q_ts = db_quote(ts);
    char *q_hash = db_quote(chain_hash);
    char *q_result = db_quote(result);
    int rc = db_execf(db,
        "INSERT INTO checkpoints(case_id, ts, entries, chain_hash, result)"
        " VALUES(%s,%s,%d,%s,%s);", q_case, q_ts, entries, q_hash, q_result);
    free(q_case); free(q_ts); free(q_hash); free(q_result);
    return rc;
}

int db_protection_set(Db *db, const char *device, const char *state)
{
    char ts[32];
    now_iso(ts);
    char *q_dev = db_quote(device);
    char *q_state = db_quote(state);
    char *q_ts = db_quote(ts);
    int rc = db_execf(db,
        "INSERT OR REPLACE INTO protection(device,state,updated_at) VALUES(%s,%s,%s);",
        q_dev, q_state, q_ts);
    free(q_dev); free(q_state); free(q_ts);
    return rc;
}

int db_count(Db *db, const char *case_id, const char *table)
{
    char sql[512];
    if (strcmp(table, "cases") == 0) {
        char *q = db_quote(case_id);
        snprintf(sql, sizeof(sql), "SELECT COUNT(*) FROM cases WHERE case_id=%s;", q);
        free(q);
    } else if (strcmp(table, "evidence") == 0 || strcmp(table, "custody") == 0) {
        char *q = db_quote(case_id);
        snprintf(sql, sizeof(sql), "SELECT COUNT(*) FROM %s WHERE case_id=%s;", table, q);
        free(q);
    } else {
        return -1;
    }
    char *value = db_scalar(db, sql);
    int n = value ? atoi(value) : 0;
    free(value);
    return n;
}

typedef struct {
    char *value;
} ScalarRow;

static int scalar_cb(void *arg, int argc, char **argv, char **cols)
{
    (void)cols;
    ScalarRow *row = arg;
    if (argc > 0 && argv[0] && !row->value)
        row->value = xstrdup(argv[0]);
    return 0;
}

char *db_scalar(Db *db, const char *sql)
{
    ScalarRow row = { .value = NULL };
    char *err = NULL;
    if (sqlite3_exec(db->h, sql, scalar_cb, &row, &err) != 0) {
        sqlite3_free(err);
        free(row.value);
        return NULL;
    }
    return row.value;
}
