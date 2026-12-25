/* upd_core.c — 见 upd_core.h */
#include "upd_core.h"
#include <windows.h>
#include <bcrypt.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <string.h>

enum { K_VERSION, K_URL, K_SIZE, K_SHA256, K_MIN, K_COUNT };
static const char *const KEYS[K_COUNT] = {"version", "url", "size", "sha256", "min_version"};
#define REQUIRED ((1u << K_VERSION) | (1u << K_URL) | (1u << K_SIZE) | (1u << K_SHA256))

static int key_of(const char *s, size_t n);
static const char *set_value(upd_manifest *m, int key, const char *v, size_t n);
static const char *parse_size(const char *v, size_t n, uint64_t *out);
static const char *parse_hex(const char *v, size_t n, uint8_t out[32]);
static int sha256_file(HANDLE f, uint8_t out[32]);

const char *upd_manifest_parse(const char *text, size_t len, upd_manifest *m) {
    unsigned seen = 0;
    memset(m, 0, sizeof *m);
    if (!len || len > UPD_MANIFEST_MAX || text[len - 1] != '\n') return "清单为空、超过 4096 字节或最后一行没有换行";
    for (size_t at = 0; at < len;) {
        const char *line = text + at;
        const size_t n = (size_t)((const char *)memchr(line, '\n', len - at) - line);
        const char *eq = memchr(line, '=', n);
        const int key = eq ? key_of(line, (size_t)(eq - line)) : -1;
        const char *err;
        if (key < 0) return "清单里有不是 key=value 的行，或不认识的键";
        if (seen & (1u << key)) return "清单里有重复的键";
        seen |= 1u << key;
        if ((err = set_value(m, key, eq + 1, n - (size_t)(eq - line) - 1))) return err;
        at += n + 1;
    }
    if ((seen & REQUIRED) != REQUIRED) return "清单缺少 version、url、size 或 sha256";
    m->has_min = (int)((seen >> K_MIN) & 1u);
    return NULL;
}

const char *upd_manifest_allows(const upd_manifest *m, const upd_version *installed) {
    if (upd_version_cmp(&m->version, installed) <= 0) return "清单的版本不比已装的新（不降级，也不重装同一版本）";
    if (m->has_min && upd_version_cmp(installed, &m->min_version) < 0) return "已装版本低于清单的 min_version，不能直接升级，请手动安装新版";
    return NULL;
}

const char *upd_package_ok(const wchar_t *path, const upd_manifest *m) {
    LARGE_INTEGER size;
    uint8_t got[32];
    const char *err = NULL;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) return "打不开安装包";
    if (!GetFileSizeEx(f, &size) || (uint64_t)size.QuadPart != m->size) err = "安装包的大小和清单不符";
    else if (!sha256_file(f, got)) err = "算不出安装包的 SHA-256";
    else if (memcmp(got, m->sha256, sizeof got)) err = "安装包的 SHA-256 和清单不符";
    CloseHandle(f);
    return err;
}

int upd_signature_ok(const uint8_t pub[32], const void *msg, size_t len, const uint8_t sig[UPD_SIG_LEN]) {
    EVP_PKEY *key = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, pub, 32);
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    const int ok = key && ctx && EVP_DigestVerifyInit(ctx, NULL, NULL, NULL, key) == 1 &&
                   EVP_DigestVerify(ctx, sig, UPD_SIG_LEN, msg, len) == 1;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);
    return ok;
}

const char *upd_version_parse(const char *s, size_t n, upd_version *v) {
    size_t at = 0;
    for (int i = 0; i < 3; ++i) {
        unsigned value = 0;
        const size_t start = at;
        while (at < n && s[at] >= '0' && s[at] <= '9' && at - start < 5) value = value * 10u + (unsigned)(s[at++] - '0');
        if (at == start || value > 0xFFFFu || (s[start] == '0' && at - start > 1)) return "版本号要写成 X.Y.Z，每段 0–65535，不带前导零";
        v->part[i] = (uint16_t)value;
        if (i < 2) {
            if (at >= n || s[at] != '.') return "版本号要写成 X.Y.Z，每段 0–65535，不带前导零";
            ++at;
        }
    }
    return at == n ? NULL : "版本号要写成 X.Y.Z，每段 0–65535，不带前导零";
}

int upd_version_cmp(const upd_version *a, const upd_version *b) {
    for (int i = 0; i < 3; ++i)
        if (a->part[i] != b->part[i]) return a->part[i] < b->part[i] ? -1 : 1;
    return 0;
}

void upd_version_str(const upd_version *v, char out[UPD_VERSION_STR]) {
    snprintf(out, UPD_VERSION_STR, "%u.%u.%u", (unsigned)v->part[0], (unsigned)v->part[1], (unsigned)v->part[2]);
}

static int ascii_ieq(const char *a, size_t n, const char *b) {
    if (strlen(b) != n) return 0;
    for (size_t i = 0; i < n; ++i) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + ('a' - 'A'));
        if (ca != cb) return 0;
    }
    return 1;
}

int upd_url_allowed(const char *url) {
    int is_https = 0;
    const char *p, *auth_end, *host_end;
    size_t host_len;
    if (!url) return 0;
    if (!strncmp(url, "https://", 8)) { is_https = 1; p = url + 8; }
    else if (!strncmp(url, "http://", 7)) { is_https = 0; p = url + 7; }
    else return 0;
    for (const char *q = url; *q; ++q)
        if ((unsigned char)*q < 0x21u || (unsigned char)*q > 0x7Eu) return 0;
    auth_end = p;
    while (*auth_end && *auth_end != '/' && *auth_end != '?' && *auth_end != '#') {
        if (*auth_end == '@') return 0;
        ++auth_end;
    }
    host_end = p;
    while (host_end < auth_end && *host_end != ':') ++host_end;
    host_len = (size_t)(host_end - p);
    if (!host_len || host_len >= 256u) return 0;
    if (host_end < auth_end) {
        size_t port_digits = 0;
        unsigned port = 0;
        for (const char *q = host_end + 1; q < auth_end; ++q) {
            if (*q < '0' || *q > '9' || port_digits >= 5u) return 0;
            port = port * 10u + (unsigned)(*q - '0');
            ++port_digits;
        }
        if (!port_digits || !port || port > 65535u) return 0;
    }
    if (is_https) return 1;
    return ascii_ieq(p, host_len, "127.0.0.1") || ascii_ieq(p, host_len, "localhost");
}

int upd_http_proxy_select(const wchar_t *override_proxy, upd_http_proxy_cfg *cfg) {
    const wchar_t *p, *colon = NULL, *q;
    size_t len, port_digits = 0u;
    unsigned port = 0u;
    if (!cfg) return 0;
    memset(cfg, 0, sizeof *cfg);
    if (!override_proxy || !override_proxy[0]) return 1;
    len = wcslen(override_proxy);
    if (len >= UPD_PROXY_MAX) return 0;
    for (size_t i = 0u; i < len; ++i)
        if (override_proxy[i] < 0x21u || override_proxy[i] > 0x7Eu) return 0;
    p = override_proxy;
    if (!wcsncmp(p, L"http=", 5u)) p += 5;
    if (!*p) return 0;
    for (q = p; *q; ++q)
        if (*q == L':') colon = q;
    if (!colon || colon == p || !colon[1]) return 0;
    for (q = colon + 1; *q; ++q) {
        if (*q < L'0' || *q > L'9' || port_digits >= 5u) return 0;
        port = port * 10u + (unsigned)(*q - L'0');
        ++port_digits;
    }
    if (!port_digits || !port || port > 65535u) return 0;
    cfg->use_named_proxy = 1;
    wmemcpy(cfg->proxy, override_proxy, len + 1u);
    return 1;
}

static int is_weak_etag(const char *etag) {
    return etag && (etag[0] == 'W' || etag[0] == 'w') && etag[1] == '/';
}

static int parse_u64_strict(const char *s, const char **end_out, uint64_t *out) {
    uint64_t v = 0;
    size_t n = 0;
    if (!s || s[0] < '0' || s[0] > '9') return 0;
    if (s[0] == '0' && s[1] >= '0' && s[1] <= '9') return 0;
    while (s[n] >= '0' && s[n] <= '9') {
        const uint64_t d = (uint64_t)(s[n] - '0');
        if (v > (UINT64_MAX - d) / 10ull) return 0;
        v = v * 10ull + d;
        ++n;
    }
    *end_out = s + n;
    *out = v;
    return 1;
}

int upd_parse_content_range(const char *hdr, uint64_t expected_start, uint64_t expected_total, uint64_t *out_end) {
    const char *p = hdr;
    uint64_t start = 0, end = 0, total = 0;
    int has_total = 0;
    if (!hdr || !expected_total) return 0;
    if (!ascii_ieq(p, 5u, "bytes") || p[5] != ' ') return 0;
    p += 6;
    if (!parse_u64_strict(p, &p, &start) || *p != '-') return 0;
    ++p;
    if (!parse_u64_strict(p, &p, &end) || *p != '/') return 0;
    ++p;
    if (*p == '*') {
        ++p;
        has_total = 0;
    } else {
        if (!parse_u64_strict(p, &p, &total)) return 0;
        has_total = 1;
    }
    if (*p != '\0') return 0;
    if (start != expected_start || end < start || end >= expected_total) return 0;
    if (has_total && total != expected_total) return 0;
    if (out_end) *out_end = end;
    return 1;
}

int upd_etag_compatible(const char *saved_etag, const char *resp_etag) {
    if (saved_etag && saved_etag[0]) {
        if (is_weak_etag(saved_etag)) return 0;
        if (!resp_etag || !resp_etag[0] || is_weak_etag(resp_etag)) return 0;
        return strcmp(saved_etag, resp_etag) == 0;
    }
    if (resp_etag && resp_etag[0] && is_weak_etag(resp_etag)) return 0;
    return 1;
}

static int valid_header_ascii(const char *s, size_t n, size_t cap) {
    if (n >= cap) return 0;
    for (size_t i = 0; i < n; ++i) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x20u || c > 0x7Eu) return 0;
    }
    return 1;
}

int upd_part_meta_load(const wchar_t *meta_path, const upd_manifest *m, upd_part_meta *out) {
    enum { MK_URL, MK_SIZE, MK_SHA256, MK_ETAG, MK_LASTMOD, MK_COUNT };
    static const char *const MKEYS[MK_COUNT] = {"url", "size", "sha256", "etag", "last_modified"};
    char buf[UPD_META_MAX];
    upd_part_meta parsed;
    HANDLE f;
    LARGE_INTEGER sz;
    DWORD nr = 0;
    unsigned seen = 0;
    const unsigned req = (1u << MK_URL) | (1u << MK_SIZE) | (1u << MK_SHA256);

    if (!meta_path || !m) return 0;
    memset(&parsed, 0, sizeof parsed);
    f = CreateFileW(meta_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart <= 0 || (uint64_t)sz.QuadPart > UPD_META_MAX ||
        !ReadFile(f, buf, (DWORD)sz.QuadPart, &nr, NULL) || nr != (DWORD)sz.QuadPart) {
        CloseHandle(f);
        return 0;
    }
    CloseHandle(f);
    if (!nr || buf[nr - 1] != '\n') return 0;

    for (size_t at = 0; at < (size_t)nr;) {
        const char *line = buf + at;
        const char *nl = (const char *)memchr(line, '\n', (size_t)nr - at);
        const size_t n = nl ? (size_t)(nl - line) : 0u;
        const char *eq = nl ? (const char *)memchr(line, '=', n) : NULL;
        int key = -1;
        if (!nl || !eq) return 0;
        for (int k = 0; k < MK_COUNT; ++k) {
            if (strlen(MKEYS[k]) == (size_t)(eq - line) && !memcmp(MKEYS[k], line, (size_t)(eq - line))) {
                key = k;
                break;
            }
        }
        if (key < 0 || (seen & (1u << key))) return 0;
        seen |= 1u << key;
        const char *v = eq + 1;
        const size_t vn = n - (size_t)(eq - line) - 1u;
        if (key == MK_URL) {
            if (!vn || vn >= UPD_URL_MAX || !valid_header_ascii(v, vn, UPD_URL_MAX)) return 0;
            for (size_t i = 0; i < vn; ++i)
                if (v[i] == ' ') return 0;
            memcpy(parsed.url, v, vn);
            parsed.url[vn] = 0;
        } else if (key == MK_SIZE) {
            if (!vn || parse_size(v, vn, &parsed.size) != NULL) return 0;
        } else if (key == MK_SHA256) {
            if (!vn || parse_hex(v, vn, parsed.sha256) != NULL) return 0;
        } else if (key == MK_ETAG) {
            if (!valid_header_ascii(v, vn, UPD_ETAG_MAX)) return 0;
            memcpy(parsed.etag, v, vn);
            parsed.etag[vn] = 0;
        } else {
            if (!valid_header_ascii(v, vn, UPD_LASTMOD_MAX)) return 0;
            memcpy(parsed.last_modified, v, vn);
            parsed.last_modified[vn] = 0;
        }
        at += n + 1u;
    }

    if ((seen & req) != req) return 0;
    if (parsed.size != m->size || memcmp(parsed.sha256, m->sha256, sizeof parsed.sha256) != 0 ||
        strcmp(parsed.url, m->url) != 0)
        return 0;
    if (out) *out = parsed;
    return 1;
}

int upd_part_meta_save(const wchar_t *meta_path, const upd_part_meta *meta) {
    char buf[UPD_META_MAX];
    char hex[65];
    wchar_t tmp[MAX_PATH];
    HANDLE f;
    DWORD nw = 0;
    int len;
    size_t path_len;
    if (!meta_path || !meta || !meta->url[0] || !meta->size || meta->size > UPD_PACKAGE_MAX) return 0;
    if (!valid_header_ascii(meta->url, strlen(meta->url), UPD_URL_MAX)) return 0;
    if (!valid_header_ascii(meta->etag, strlen(meta->etag), UPD_ETAG_MAX)) return 0;
    if (!valid_header_ascii(meta->last_modified, strlen(meta->last_modified), UPD_LASTMOD_MAX)) return 0;
    for (int i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3u, "%02x", meta->sha256[i]);
    len = snprintf(buf, sizeof buf, "url=%s\nsize=%llu\nsha256=%s\netag=%s\nlast_modified=%s\n",
                   meta->url, (unsigned long long)meta->size, hex, meta->etag, meta->last_modified);
    if (len <= 0 || (size_t)len >= sizeof buf) return 0;

    path_len = wcslen(meta_path);
    if (path_len + 5u <= MAX_PATH) {
        swprintf(tmp, MAX_PATH, L"%ls.tmp", meta_path);
        f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) return 0;
        const int ok = WriteFile(f, buf, (DWORD)len, &nw, NULL) && nw == (DWORD)len && FlushFileBuffers(f);
        CloseHandle(f);
        if (!ok || !MoveFileExW(tmp, meta_path, MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(tmp);
            return 0;
        }
        return 1;
    }

    f = CreateFileW(meta_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    const int ok = WriteFile(f, buf, (DWORD)len, &nw, NULL) && nw == (DWORD)len && FlushFileBuffers(f);
    CloseHandle(f);
    return ok;
}

uint64_t upd_part_resume_offset(const wchar_t *part_path, const wchar_t *meta_path, const upd_manifest *m,
                                upd_part_meta *meta_out) {
    upd_part_meta loaded;
    HANDLE f;
    LARGE_INTEGER sz = {0};
    int size_ok = 0;
    if (meta_out) memset(meta_out, 0, sizeof *meta_out);
    if (!part_path || !meta_path || !m) return 0;
    if (!upd_part_meta_load(meta_path, m, &loaded)) {
        DeleteFileW(part_path);
        DeleteFileW(meta_path);
        return 0;
    }
    f = CreateFileW(part_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        size_ok = GetFileSizeEx(f, &sz) && sz.QuadPart > 0 && (uint64_t)sz.QuadPart <= m->size;
        CloseHandle(f);
    }
    if (!size_ok) {
        DeleteFileW(part_path);
        DeleteFileW(meta_path);
        return 0;
    }
    if (meta_out) *meta_out = loaded;
    return (uint64_t)sz.QuadPart;
}

static int key_of(const char *s, size_t n) {
    for (int k = 0; k < K_COUNT; ++k)
        if (strlen(KEYS[k]) == n && !memcmp(KEYS[k], s, n)) return k;
    return -1;
}

static const char *set_value(upd_manifest *m, int key, const char *v, size_t n) {
    for (size_t i = 0; i < n; ++i)
        if (v[i] < 0x21 || v[i] > 0x7E) return "清单的值里有空白、控制字符或非 ASCII 字符";
    if (!n) return "清单里有空值";
    switch (key) {
    case K_VERSION: return upd_version_parse(v, n, &m->version);
    case K_MIN: return upd_version_parse(v, n, &m->min_version);
    case K_SIZE: return parse_size(v, n, &m->size);
    case K_SHA256: return parse_hex(v, n, m->sha256);
    default:
        if (n >= UPD_URL_MAX || !((n > 8 && !memcmp(v, "https://", 8)) || (n > 7 && !memcmp(v, "http://", 7))))
            return "url 要是 1024 字节以内的 http(s) 绝对网址";
        memcpy(m->url, v, n);
        m->url[n] = 0;
        return NULL;
    }
}

static const char *parse_size(const char *v, size_t n, uint64_t *out) {
    uint64_t value = 0;
    if (n > 10 || v[0] == '0') return "size 要是 1 到 1 GiB 之间、不带前导零的十进制数";
    for (size_t i = 0; i < n; ++i) {
        if (v[i] < '0' || v[i] > '9') return "size 要是 1 到 1 GiB 之间、不带前导零的十进制数";
        value = value * 10u + (uint64_t)(v[i] - '0');
    }
    if (value > UPD_PACKAGE_MAX) return "size 要是 1 到 1 GiB 之间、不带前导零的十进制数";
    *out = value;
    return NULL;
}

static const char *parse_hex(const char *v, size_t n, uint8_t out[32]) {
    if (n != 64) return "sha256 要是 64 位小写十六进制";
    for (size_t i = 0; i < 64; ++i) {
        unsigned d;
        if (v[i] >= '0' && v[i] <= '9') d = (unsigned)(v[i] - '0');
        else if (v[i] >= 'a' && v[i] <= 'f') d = (unsigned)(v[i] - 'a') + 10u;
        else return "sha256 要是 64 位小写十六进制";
        out[i / 2] = (uint8_t)(((unsigned)out[i / 2] << 4) | d);
    }
    return NULL;
}

static int sha256_file(HANDLE f, uint8_t out[32]) {
    static uint8_t buf[1 << 16];
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE h = NULL;
    DWORD n = 0;
    int ok = BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0)) &&
             BCRYPT_SUCCESS(BCryptCreateHash(alg, &h, NULL, 0, NULL, 0, 0));
    while (ok && (ok = ReadFile(f, buf, sizeof buf, &n, NULL)) != 0 && n) ok = BCRYPT_SUCCESS(BCryptHashData(h, buf, n, 0));
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(h, out, 32, 0));
    if (h) BCryptDestroyHash(h);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}
