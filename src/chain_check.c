/* SPDX-License-Identifier: GPL-3.0-or-later */
/* chain_check: recomputes the hash-linked custody journal and reports whether
 * the chain is intact. Exit status: 0 valid, 1 broken, 2 error. */
#include "common.h"
#include "db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char prev[65];
    int count;
    int broken;
    long bad_seq;
    char expect[65];
    char actual[65];
} ChainCtx;

static int chain_cb(void *arg, int argc, char **argv, char **cols)
{
    (void)cols;
    ChainCtx *c = arg;
    if (argc < 8)
        return 0;
    c->count++;

    if (strcmp(argv[6] ? argv[6] : "", c->prev) != 0) {
        c->broken = 1;
        c->bad_seq = atol(argv[0] ? argv[0] : "0");
        snprintf(c->expect, sizeof(c->expect), "%s", c->prev);
        snprintf(c->actual, sizeof(c->actual), "%s", argv[6] ? argv[6] : "");
        return 1;
    }

    db_chain_hash(c->prev, argv[1] ? argv[1] : "", argv[2] ? argv[2] : "",
                  argv[3] ? argv[3] : "", argv[4] ? argv[4] : "",
                  argv[5] ? argv[5] : "", c->expect);
    if (strcmp(c->expect, argv[7] ? argv[7] : "") != 0) {
        c->broken = 1;
        c->bad_seq = atol(argv[0] ? argv[0] : "0");
        snprintf(c->actual, sizeof(c->actual), "%s", argv[7] ? argv[7] : "");
        return 1;
    }
    snprintf(c->prev, sizeof(c->prev), "%s", argv[7]);
    return 0;
}

int main(int argc, char **argv)
{
    const char *db_path = NULL, *case_id = NULL;
    int json = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--db") == 0 && i + 1 < argc)
            db_path = argv[++i];
        else if (strcmp(argv[i], "--case") == 0 && i + 1 < argc)
            case_id = argv[++i];
        else if (strcmp(argv[i], "--json") == 0)
            json = 1;
    }
    if (!db_path || !case_id)
        die("usage: chain_check --db PATH --case ID [--json]");

    Db db;
    if (db_open(&db, db_path) != 0)
        return 2;
    if (db_init_schema(&db) != 0) {
        db_close(&db);
        return 2;
    }

    ChainCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    memset(ctx.prev, '0', 64);
    ctx.prev[64] = '\0';

    char *q = db_quote(case_id);
    char sql[1024];
    snprintf(sql, sizeof(sql),
             "SELECT seq,ts,actor,event,subject,detail,prev_hash,hash"
             " FROM custody WHERE case_id=%s ORDER BY seq ASC;", q);
    free(q);

    char *err = NULL;
    int rc = sqlite3_exec(db.h, sql, chain_cb, &ctx, &err);
    if (rc != 0 && !ctx.broken) {
        vlog("ERROR", "query failed: %s", err ? err : "unknown");
        sqlite3_free(err);
        db_close(&db);
        return 2;
    }
    sqlite3_free(err);
    db_close(&db);

    if (json) {
        if (ctx.broken)
            printf("{\"valid\":false,\"entries\":%d,\"broken_seq\":%ld,"
                   "\"expected\":\"%s\",\"found\":\"%s\"}\n",
                   ctx.count, ctx.bad_seq, ctx.expect, ctx.actual);
        else
            printf("{\"valid\":true,\"entries\":%d,\"tail\":\"%s\"}\n",
                   ctx.count, ctx.prev);
    } else {
        if (ctx.broken)
            printf("CHAIN|broken|%ld|%s|%s\n", ctx.bad_seq, ctx.expect, ctx.actual);
        else
            printf("CHAIN|valid|%d|%s\n", ctx.count, ctx.prev);
    }
    return ctx.broken ? 1 : 0;
}
