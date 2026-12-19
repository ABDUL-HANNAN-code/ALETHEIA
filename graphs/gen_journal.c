/* SPDX-License-Identifier: GPL-3.0-or-later */
/* gen_journal: build a synthetic custody journal for the Member 6 chain
 * experiment.  It uses the production database layer (db_append_event) so
 * the chain links are exactly the ones chain_check verifies.
 *
 *   gen_journal <case.db> <case-id> <A|B> <extra-entries>
 *
 * db_case_init() writes CASE_OPENED as entry 1; the remaining <extra-entries>
 * are NOTE rows with deterministic details.  This helper is only a data
 * generator for graphs/; it is never used by the production services.
 */
#include "common.h"
#include "db.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 5) {
        fprintf(stderr, "usage: %s DB CASE-ID A|B EXTRA-ENTRIES\n", argv[0]);
        return 2;
    }
    const char *path = argv[1];
    const char *case_id = argv[2];
    const char *algo = argv[3];
    long extra = strtol(argv[4], NULL, 10);
    if ((strcmp(algo, "A") != 0 && strcmp(algo, "B") != 0) || extra < 0) {
        fprintf(stderr, "gen_journal: bad algorithm or entry count\n");
        return 2;
    }

    Db db;
    if (db_open(&db, path) != 0 || db_init_schema(&db) != 0) {
        fprintf(stderr, "gen_journal: cannot open %s\n", path);
        return 1;
    }
    /* Generation speed only: journal entries are still written through the
     * normal appender and transaction-per-event path. */
    if (db_exec(&db, "PRAGMA synchronous=OFF;") != 0) {
        db_close(&db);
        return 1;
    }
    if (db_case_init(&db, case_id, "Experiment", path, algo) != 0) {
        fprintf(stderr, "gen_journal: case init failed\n");
        db_close(&db);
        return 1;
    }
    for (long i = 0; i < extra; i++) {
        char detail[96];
        snprintf(detail, sizeof(detail), "generated entry %ld", i);
        if (db_append_event(&db, case_id, "experiment", "NOTE", "EV-GEN",
                            detail, NULL) != 0) {
            fprintf(stderr, "gen_journal: append failed at %ld: %s\n", i,
                    strerror(errno));
            db_close(&db);
            return 1;
        }
    }
    db_close(&db);
    return 0;
}
