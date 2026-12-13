/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ALETHEIA_DB_H
#define ALETHEIA_DB_H

#include <stdint.h>

#if defined(__has_include)
#  if __has_include(<sqlite3.h>)
#    include <sqlite3.h>
#    define ALETHEIA_HAVE_SQLITE3_H 1
#  endif
#endif

#ifndef ALETHEIA_HAVE_SQLITE3_H
/* Minimal declarations so the project also builds on systems that ship the
 * SQLite runtime library without the development header. */
typedef struct sqlite3 sqlite3;
typedef int (*sqlite3_callback)(void *, int, char **, char **);
extern int sqlite3_open(const char *, sqlite3 **);
extern int sqlite3_close(sqlite3 *);
extern int sqlite3_exec(sqlite3 *, const char *, sqlite3_callback, void *, char **);
extern void sqlite3_free(void *);
extern const char *sqlite3_errmsg(sqlite3 *);
extern int sqlite3_busy_timeout(sqlite3 *, int);
#endif

typedef struct {
    sqlite3 *h;
} Db;

typedef struct {
    char case_id[64];
    char examiner[128];
    char created_at[32];
    char root[512];
} CaseInfo;

typedef struct {
    char id[64];
    char label[128];
    char source[512];
    char dest[512];
    char status[32];
    char sha256[65];
    char blake2b[65];
    char acquired_at[32];
    uint64_t size;
} Evidence;

int db_open(Db *db, const char *path);
void db_close(Db *db);
int db_exec(Db *db, const char *sql);
char *db_quote(const char *s);
int db_init_schema(Db *db);

int db_case_init(Db *db, const char *case_id, const char *examiner, const char *root);
int db_case_exists(Db *db, const char *case_id);
int db_case_get(Db *db, const char *case_id, CaseInfo *out);

int db_append_event(Db *db, const char *case_id, const char *actor,
                    const char *event, const char *subject, const char *detail,
                    char out_hash[65]);
int db_tail_hash(Db *db, const char *case_id, char out[65]);
void db_chain_hash(const char *prev, const char *ts, const char *actor,
                   const char *event, const char *subject, const char *detail,
                   char out[65]);

int db_evidence_add(Db *db, const char *case_id, const Evidence *ev);
int db_evidence_get(Db *db, const char *case_id, const char *id, Evidence *out);
int db_evidence_set_status(Db *db, const char *case_id, const char *id,
                           const char *status, const char *sha, const char *blake);

int db_checkpoint_add(Db *db, const char *case_id, const char *chain_hash,
                      const char *result);
int db_protection_set(Db *db, const char *device, const char *state);

int db_count(Db *db, const char *case_id, const char *table);
char *db_scalar(Db *db, const char *sql);

#endif /* ALETHEIA_DB_H */
