/* Strings, files, hashing and HTTPS. All char strings are UTF-8. */
#ifndef HYDRA_UTIL_H
#define HYDRA_UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

#define HY_ERR_MAX 512

/* Growable string. Zero-initialise; free with sb_free. Allocation failure aborts. */
typedef struct {
    char *data;
    size_t len, cap;
} StrBuf;

void sb_append_n(StrBuf *sb, const char *s, size_t n);
void sb_append(StrBuf *sb, const char *s);
void sb_free(StrBuf *sb);
/* Appends one argument quoted by the rules CommandLineToArgvW and the C runtime use. */
void sb_append_arg(StrBuf *sb, const char *arg);

char *str_dup(const char *s);
char *str_format(const char *fmt, ...);
/* Replaces every occurrence of `from`. Returns a new string. */
char *str_replace(const char *s, const char *from, const char *to);

/* Convert between UTF-8 and UTF-16. Results are heap-allocated. */
wchar_t *to_wide(const char *s);
char *from_wide(const wchar_t *s);

char *env_get(const char *name); /* NULL if unset or empty */
bool file_exists(const char *path);
bool make_dirs(const char *path);
bool make_parent_dirs(const char *path);
char *file_read(const char *path, size_t *len); /* NUL-terminated; NULL on failure */
/* Writes to a temporary file, then renames, so readers never see a partial file. */
bool file_write(const char *path, const void *data, size_t len);
/* Moves a file or folder to the Recycle Bin. */
bool file_recycle(const char *path);
bool file_copy(const char *from, const char *to);

bool sha1_hex(const void *data, size_t len, char out[41]);
bool sha256_hex(const void *data, size_t len, char out[65]);
bool file_sha1_matches(const char *path, const char *expected);
/* The UUID an offline-mode server gives this player name. */
bool offline_uuid(const char *name, char out[37]);

/* From now on, downloads on the calling thread give up soon after `flag` becomes nonzero. */
void https_cancel_with(const volatile long *flag);
/* HTTPS only. The result is NUL-terminated. */
char *https_get(const char *url, size_t *len, char err[HY_ERR_MAX]);
/* Downloads unless the file already matches. sha1 is required. */
bool https_download(const char *url, const char *path, const char *sha1, char err[HY_ERR_MAX]);

#endif
