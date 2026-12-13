/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ALETHEIA_COMMON_H
#define ALETHEIA_COMMON_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define ALETHEIA_VERSION "1.0.0"
#define ALETHEIA_HEX_LEN 64

/* Logging ------------------------------------------------------------- */
void vlog(const char *level, const char *fmt, ...);
void die(const char *fmt, ...);

/* Memory / strings ---------------------------------------------------- */
void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t size);
char *xstrdup(const char *s);
char *path_join(const char *a, const char *b);
char *trim(char *s);

/* Filesystem / time --------------------------------------------------- */
int mkdir_p(const char *path, mode_t mode);
void now_iso(char out[32]);
int file_size(const char *path, uint64_t *size);
int is_block_device(const char *path);
int write_all(int fd, const void *buf, size_t n);
int read_line(int fd, char *buf, size_t cap);
int parse_fields(char *line, char **fields, int max_fields);

#endif /* ALETHEIA_COMMON_H */
