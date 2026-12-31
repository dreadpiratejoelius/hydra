#include "util.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <shellapi.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DOWNLOAD (256u * 1024u * 1024u)

static void *xrealloc(void *p, size_t n)
{
    void *r = realloc(p, n ? n : 1);
    if (!r) {
        fputs("hydra: out of memory\n", stderr);
        abort();
    }
    return r;
}

/* ---- strings ---- */

void sb_append_n(StrBuf *sb, const char *s, size_t n)
{
    if (sb->len + n + 1 > sb->cap) {
        size_t cap = sb->cap ? sb->cap : 64;
        while (cap < sb->len + n + 1)
            cap *= 2;
        sb->data = xrealloc(sb->data, cap);
        sb->cap = cap;
    }
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

void sb_append(StrBuf *sb, const char *s)
{
    sb_append_n(sb, s, strlen(s));
}

void sb_free(StrBuf *sb)
{
    free(sb->data);
    *sb = (StrBuf){0};
}

void sb_append_arg(StrBuf *sb, const char *arg)
{
    if (sb->len)
        sb_append(sb, " ");
    if (*arg && !strpbrk(arg, " \t\n\v\"")) {
        sb_append(sb, arg);
        return;
    }
    sb_append(sb, "\"");
    for (const char *p = arg;; p++) {
        size_t slashes = 0;
        while (*p == '\\') {
            slashes++;
            p++;
        }
        /* Backslashes are only special before a quote, including the closing one. */
        size_t emit = (*p == '\0') ? slashes * 2 : (*p == '"') ? slashes * 2 + 1 : slashes;
        while (emit--)
            sb_append(sb, "\\");
        if (*p == '\0')
            break;
        sb_append_n(sb, p, 1);
    }
    sb_append(sb, "\"");
}

char *str_dup(const char *s)
{
    size_t n = strlen(s) + 1;
    return memcpy(xrealloc(NULL, n), s, n);
}

char *str_format(const char *fmt, ...)
{
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char *out = xrealloc(NULL, n < 0 ? 1 : (size_t)n + 1);
    out[0] = '\0';
    if (n >= 0)
        vsnprintf(out, (size_t)n + 1, fmt, ap2);
    va_end(ap2);
    return out;
}

char *str_replace(const char *s, const char *from, const char *to)
{
    StrBuf sb = {0};
    size_t n = strlen(from);
    sb_append(&sb, "");
    for (const char *hit; n && (hit = strstr(s, from)) != NULL; s = hit + n) {
        sb_append_n(&sb, s, (size_t)(hit - s));
        sb_append(&sb, to);
    }
    sb_append(&sb, s);
    return sb.data;
}

wchar_t *to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = xrealloc(NULL, (size_t)(n > 0 ? n : 1) * sizeof *w);
    w[0] = L'\0';
    if (n > 0)
        MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

char *from_wide(const wchar_t *s)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    char *u = xrealloc(NULL, (size_t)(n > 0 ? n : 1));
    u[0] = '\0';
    if (n > 0)
        WideCharToMultiByte(CP_UTF8, 0, s, -1, u, n, NULL, NULL);
    return u;
}

char *env_get(const char *name)
{
    wchar_t *wname = to_wide(name);
    char *out = NULL;
    DWORD n = GetEnvironmentVariableW(wname, NULL, 0);
    if (n > 1) {
        wchar_t *buf = xrealloc(NULL, n * sizeof *buf);
        DWORD got = GetEnvironmentVariableW(wname, buf, n);
        if (got > 0 && got < n)
            out = from_wide(buf);
        free(buf);
    }
    free(wname);
    return out;
}

/* ---- files ---- */

bool file_exists(const char *path)
{
    wchar_t *w = to_wide(path);
    DWORD attr = GetFileAttributesW(w);
    free(w);
    return attr != INVALID_FILE_ATTRIBUTES;
}

bool make_dirs(const char *path)
{
    wchar_t *w = to_wide(path);
    bool ok = true;
    for (wchar_t *p = w;; p++) {
        if (*p != L'\\' && *p != L'/' && *p != L'\0')
            continue;
        wchar_t saved = *p;
        *p = L'\0';
        if (p > w && p[-1] != L':' && !CreateDirectoryW(w, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            ok = false; /* A parent may exist but be unwritable; only the last result matters. */
        else
            ok = true;
        *p = saved;
        if (saved == L'\0')
            break;
    }
    free(w);
    return ok;
}

bool make_parent_dirs(const char *path)
{
    char *dir = str_dup(path);
    size_t n = strlen(dir);
    while (n && dir[n - 1] != '\\' && dir[n - 1] != '/')
        n--;
    if (n)
        dir[n - 1] = '\0';
    bool ok = n ? make_dirs(dir) : true;
    free(dir);
    return ok;
}

char *file_read(const char *path, size_t *len)
{
    wchar_t *w = to_wide(path);
    HANDLE f = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    free(w);
    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    char *data = NULL;
    LARGE_INTEGER size;
    if (GetFileSizeEx(f, &size) && size.QuadPart < (LONGLONG)MAX_DOWNLOAD) {
        size_t want = (size_t)size.QuadPart, got = 0;
        data = xrealloc(NULL, want + 1);
        while (got < want) {
            DWORD n = 0;
            if (!ReadFile(f, data + got, (DWORD)(want - got), &n, NULL) || n == 0)
                break;
            got += n;
        }
        if (got != want) {
            free(data);
            data = NULL;
        } else {
            data[got] = '\0';
            if (len)
                *len = got;
        }
    }
    CloseHandle(f);
    return data;
}

bool file_write(const char *path, const void *data, size_t len)
{
    if (len > MAX_DOWNLOAD || !make_parent_dirs(path))
        return false;
    char *tmp = str_format("%s.%lu.tmp", path, GetCurrentThreadId());
    wchar_t *wtmp = to_wide(tmp), *wpath = to_wide(path);
    HANDLE f = CreateFileW(wtmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    bool ok = false;
    if (f != INVALID_HANDLE_VALUE) {
        DWORD n = 0;
        ok = WriteFile(f, data, (DWORD)len, &n, NULL) && n == len;
        CloseHandle(f);
        ok = ok && MoveFileExW(wtmp, wpath, MOVEFILE_REPLACE_EXISTING);
        if (!ok)
            DeleteFileW(wtmp);
    }
    free(tmp);
    free(wtmp);
    free(wpath);
    return ok;
}

bool file_recycle(const char *path)
{
    /* Two zeros end the list of paths. Without the last flag, what does not fit in the bin would be gone for good
     * without a question. */
    char *full = str_replace(path, "/", "\\");
    wchar_t *w = to_wide(full), *list = calloc(wcslen(w) + 2, sizeof *list);
    bool ok = false;
    if (list) {
        wcscpy(list, w);
        SHFILEOPSTRUCTW op = {.wFunc = FO_DELETE, .pFrom = list,
                              .fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT | FOF_WANTNUKEWARNING};
        ok = SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
    }
    free(list);
    free(w);
    free(full);
    return ok;
}

bool file_copy(const char *from, const char *to)
{
    size_t len = 0;
    char *data = file_read(from, &len);
    bool ok = data && file_write(to, data, len);
    free(data);
    return ok;
}

/* ---- hashing ---- */

static bool hash(BCRYPT_ALG_HANDLE alg, const void *data, size_t len, unsigned char *out, ULONG out_len)
{
    return len <= MAXDWORD
        && BCRYPT_SUCCESS(BCryptHash(alg, NULL, 0, (PUCHAR)data, (ULONG)len, out, out_len));
}

static bool hash_hex(BCRYPT_ALG_HANDLE alg, const void *data, size_t len, char *out, ULONG hash_len)
{
    unsigned char h[32];
    if (!hash(alg, data, len, h, hash_len))
        return false;
    for (ULONG i = 0; i < hash_len; i++)
        snprintf(out + i * 2, 3, "%02x", h[i]);
    return true;
}

bool sha1_hex(const void *data, size_t len, char out[41])
{
    return hash_hex(BCRYPT_SHA1_ALG_HANDLE, data, len, out, 20);
}

bool sha256_hex(const void *data, size_t len, char out[65])
{
    return hash_hex(BCRYPT_SHA256_ALG_HANDLE, data, len, out, 32);
}

bool file_sha1_matches(const char *path, const char *expected)
{
    size_t len = 0;
    char hex[41], *data = file_read(path, &len);
    bool ok = data && sha1_hex(data, len, hex) && _stricmp(hex, expected) == 0;
    free(data);
    return ok;
}

bool offline_uuid(const char *name, char out[37])
{
    unsigned char h[16];
    char *seed = str_format("OfflinePlayer:%s", name);
    bool ok = hash(BCRYPT_MD5_ALG_HANDLE, seed, strlen(seed), h, sizeof h);
    free(seed);
    if (!ok)
        return false;
    h[6] = (unsigned char)((h[6] & 0x0f) | 0x30);
    h[8] = (unsigned char)((h[8] & 0x3f) | 0x80);
    char *p = out;
    for (int i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            *p++ = '-';
        snprintf(p, 3, "%02x", h[i]);
        p += 2;
    }
    return true;
}

/* ---- HTTPS ---- */

/* One session for the whole process, so its connections are reused between downloads. */
static BOOL CALLBACK open_session(PINIT_ONCE once, void *param, void **session)
{
    (void)once;
    (void)param;
    *session = WinHttpOpen(L"Hydra/" HYDRA_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    return *session != NULL;
}

static __declspec(thread) const volatile long *t_cancel;

void https_cancel_with(const volatile long *flag) { t_cancel = flag; }

char *https_get(const char *url, size_t *len, char err[HY_ERR_MAX])
{
    wchar_t *wurl = to_wide(url), host[256], path[2048];
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    HINTERNET session = NULL, conn = NULL, req = NULL;
    StrBuf body = {0};
    bool ok = false;
    DWORD status = 0, status_len = sizeof status;

    URL_COMPONENTS u = {.dwStructSize = sizeof u,
                        .lpszHostName = host, .dwHostNameLength = 256,
                        .lpszUrlPath = path, .dwUrlPathLength = 2048};
    if (!WinHttpCrackUrl(wurl, 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) {
        snprintf(err, HY_ERR_MAX, "Not a valid HTTPS address: %s", url);
        goto done;
    }
    InitOnceExecuteOnce(&once, open_session, NULL, &session);
    conn = session ? WinHttpConnect(session, host, u.nPort, 0) : NULL;
    req = conn ? WinHttpOpenRequest(conn, L"GET", path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE) : NULL;
    if (!req || !WinHttpSendRequest(req, NULL, 0, NULL, 0, 0, 0) || !WinHttpReceiveResponse(req, NULL)) {
        snprintf(err, HY_ERR_MAX, "Could not reach %s (error %lu)", url, GetLastError());
        goto done;
    }
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL,
                        &status, &status_len, NULL);
    if (status != 200) {
        snprintf(err, HY_ERR_MAX, "%s returned HTTP %lu", url, status);
        goto done;
    }
    sb_append(&body, "");
    for (;;) {
        char buf[16384];
        DWORD n = 0;
        if (t_cancel && *t_cancel) {
            snprintf(err, HY_ERR_MAX, "Cancelled");
            goto done;
        }
        if (!WinHttpReadData(req, buf, sizeof buf, &n)) {
            snprintf(err, HY_ERR_MAX, "Download interrupted: %s (error %lu)", url, GetLastError());
            goto done;
        }
        if (n == 0)
            break;
        if (body.len + n > MAX_DOWNLOAD) {
            snprintf(err, HY_ERR_MAX, "Download too large: %s", url);
            goto done;
        }
        sb_append_n(&body, buf, n);
    }
    ok = true;
    if (len)
        *len = body.len;
done:
    if (req) WinHttpCloseHandle(req);
    if (conn) WinHttpCloseHandle(conn);
    free(wurl);
    if (!ok)
        sb_free(&body);
    return body.data;
}

bool https_download(const char *url, const char *path, const char *sha1, char err[HY_ERR_MAX])
{
    if (file_sha1_matches(path, sha1))
        return true;
    size_t len = 0;
    char hex[41], *data = https_get(url, &len, err);
    if (!data)
        return false;
    bool ok = false;
    if (!sha1_hex(data, len, hex) || _stricmp(hex, sha1) != 0)
        snprintf(err, HY_ERR_MAX, "Checksum mismatch for %s", url);
    else if (!file_write(path, data, len))
        snprintf(err, HY_ERR_MAX, "Could not write %s", path);
    else
        ok = true;
    free(data);
    return ok;
}
