/* SPDX-License-Identifier: GPL-3.0-or-later */
/* chain_check: recompute the hash-linked custody journal and report whether
 * the chain is intact. Algorithm A links with SHA-256, algorithm B with
 * BLAKE2b-256 (from cases.chain_algo unless --algo overrides it).
 * Exit status: 0 valid, 1 broken, 2 error. */
#include "common.h"
#include "db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *db_path = NULL, *case_id = NULL, *algo = NULL;
    int json = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--db") == 0 && i + 1 < argc)
            db_path = argv[++i];
        else if (strcmp(argv[i], "--case") == 0 && i + 1 < argc)
            case_id = argv[++i];
        else if (strcmp(argv[i], "--algo") == 0 && i + 1 < argc)
            algo = argv[++i];
        else if (strcmp(argv[i], "--json") == 0)
            json = 1;
    }
    if (!db_path || !case_id)
        die("usage: chain_check --db PATH --case ID [--algo A|B] [--json]");

    Db db;
    if (db_open(&db, db_path) != 0)
        return 2;
    if (db_init_schema(&db) != 0) {
        db_close(&db);
        return 2;
    }
    if (!db_case_exists(&db, case_id)) {
        vlog("ERROR", "unknown case: %s", case_id);
        db_close(&db);
        return 2;
    }

    ChainStatus st;
    if (db_chain_verify(&db, case_id, algo, &st) != 0) {
        db_close(&db);
        return 2;
    }

    if (json) {
        if (st.valid)
            printf("{\"valid\":true,\"entries\":%d,\"algo\":\"%s\",\"tail\":\"%s\"}\n",
                   st.entries, st.algo, st.tail);
        else
            printf("{\"valid\":false,\"entries\":%d,\"algo\":\"%s\",\"broken_seq\":%lld,"
                   "\"expected\":\"%s\",\"found\":\"%s\"}\n",
                   st.entries, st.algo, st.broken_seq, st.expected, st.found);
    } else {
        if (st.valid)
            printf("CHAIN|valid|%d|%s|algo=%s\n", st.entries, st.tail, st.algo);
        else
            printf("CHAIN|broken|%lld|%s|%s|algo=%s\n",
                   st.broken_seq, st.expected, st.found, st.algo);
    }
    db_close(&db);
    return st.valid ? 0 : 1;
}
