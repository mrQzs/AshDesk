/* test_update.c — 自动更新里不碰网络、服务和安装目录的部分（updater/upd_core.c，借鉴设计 A5）：
 * 清单解析与拒收、版本比较与防降级、Ed25519 验签（含 tools/sign_update.py 签出的样例）、安装包大小与 SHA-256 核对，
 * 以及编进 ashdesk_update 的公钥头文件和 packaging/update_pubkey.pem 是否一致 */
#include "upd_core.h"
#include "update_pubkey.h"
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <winver.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail, g_checks;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fail; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* 仅供本测试的密钥对（tools/sign_update.py genkey 生成），不是发布密钥 */
static const uint8_t TEST_ONLY_SEED[32] = {0xd7, 0x32, 0x4a, 0x65, 0x6b, 0x29, 0x41, 0xbe, 0x5d, 0x28, 0xa3, 0xc7, 0x23, 0x8d, 0x7e, 0x51,
                                           0xa3, 0x30, 0x04, 0xd5, 0x11, 0x43, 0xec, 0xf7, 0x42, 0x75, 0xf0, 0x01, 0x76, 0xc2, 0x9b, 0x21};
static const uint8_t TEST_ONLY_PUB[32] = {0xd7, 0xd3, 0x74, 0xc6, 0x3a, 0xca, 0xe0, 0xfa, 0x66, 0x61, 0x1a, 0xc6, 0xe4, 0xe9, 0x50, 0x97,
                                          0x34, 0x1a, 0x31, 0xff, 0x63, 0xed, 0x40, 0x52, 0x9c, 0x6f, 0x68, 0x6c, 0x12, 0x96, 0x81, 0x9c};

#define V "version=1.2.3\n"
#define U "url=https://example.com/AshDesk-1.2.3-win64.zip\n"
#define S "size=3\n"
#define H "sha256=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n"   /* "abc" */
static const char SAMPLE[] = V U S H;
/* tools/sign_update.py sign 用上面的测试私钥对 SAMPLE 签出的签名：Python 签、OpenSSL 验，两边要对得上 */
static const uint8_t SAMPLE_SIG[64] = {0x4f, 0x35, 0xcd, 0x51, 0x03, 0xdb, 0x03, 0x68, 0x4f, 0x81, 0xfb, 0xaa, 0x3f, 0xe8, 0x4e, 0xc4,
                                       0xf9, 0x77, 0xeb, 0xa4, 0x93, 0x17, 0xe9, 0x93, 0xde, 0x54, 0xb8, 0x52, 0x45, 0x07, 0xca, 0x7c,
                                       0x87, 0xb2, 0xe3, 0xd0, 0x27, 0xa9, 0x31, 0x98, 0x45, 0x50, 0xbf, 0xa6, 0x47, 0x68, 0x13, 0x48,
                                       0x39, 0xa3, 0xb8, 0x5e, 0x73, 0x3b, 0x00, 0xa4, 0x64, 0x96, 0xba, 0x3a, 0xaa, 0x8a, 0xd9, 0x02};

static int parses(const char *text) {
    upd_manifest m;
    return upd_manifest_parse(text, strlen(text), &m) == NULL;
}

static upd_version ver(const char *s) {
    upd_version v = {{0, 0, 0}};
    CHECK(upd_version_parse(s, strlen(s), &v) == NULL);
    return v;
}

/* url 值恰好 n 字节的清单能不能过 */
static int url_of_len(size_t n) {
    static const char head[] = V S H "url=https://e/";
    static char text[sizeof head + UPD_URL_MAX + 2];
    const size_t k = n - strlen("https://e/");
    memcpy(text, head, sizeof head - 1);
    memset(text + sizeof head - 1, 'a', k);
    text[sizeof head - 1 + k] = '\n';
    text[sizeof head + k] = 0;
    return parses(text);
}

static void test_manifest(void) {
    upd_manifest m;
    CHECK(upd_manifest_parse(SAMPLE, strlen(SAMPLE), &m) == NULL);
    CHECK(m.version.part[0] == 1 && m.version.part[1] == 2 && m.version.part[2] == 3);
    CHECK(!strcmp(m.url, "https://example.com/AshDesk-1.2.3-win64.zip"));
    CHECK(m.size == 3 && m.sha256[0] == 0xba && m.sha256[31] == 0xad && !m.has_min);
    CHECK(upd_manifest_parse(H S "min_version=1.0.0\n" U V, strlen(H S "min_version=1.0.0\n" U V), &m) == NULL);
    CHECK(m.has_min && m.min_version.part[0] == 1 && m.min_version.part[2] == 0);
    CHECK(parses(V "url=http://127.0.0.1:44395/a.zip?x=1&y=2\n" S H));
    CHECK(parses(V U "size=1073741824\n" H));

    CHECK(!parses(""));
    CHECK(!parses(V U S));                                  /* 缺 sha256 */
    CHECK(!parses(V V U S H));                              /* 重复 */
    CHECK(!parses(V U S H "min_version=1.0.0\nmin_version=1.0.0\n"));
    CHECK(!parses(V U S H "channel=beta\n"));               /* 不认识的键 */
    CHECK(!parses(V U S H "\n"));                           /* 空行 */
    CHECK(!parses(V U S "sha256=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));   /* 末行没换行 */
    CHECK(!parses("version=1.2.3\r\n" U S H));              /* CR */
    CHECK(!parses("version = 1.2.3\n" U S H));              /* 空白 */
    CHECK(!parses("Version=1.2.3\n" U S H));
    CHECK(!parses("version=\n" U S H));
    CHECK(!parses("version=1.2\n" U S H));
    CHECK(!parses(V U S "sha256=BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD\n"));
    CHECK(!parses(V U S "sha256=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015a\n"));
    CHECK(!parses(V U S "sha256=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015adf\n"));
    CHECK(!parses(V U S "sha256=ga7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n"));
    CHECK(!parses(V U "size=0\n" H));
    CHECK(!parses(V U "size=03\n" H));
    CHECK(!parses(V U "size=1073741825\n" H));              /* 超过 1 GiB */
    CHECK(!parses(V U "size=-3\n" H));
    CHECK(!parses(V "url=ftp://example.com/a.zip\n" S H));
    CHECK(!parses(V "url=https://\n" S H));
    CHECK(!parses(V "url=example.com/a.zip\n" S H));
    CHECK(upd_manifest_parse("version=1.2.3\n\0" U S H, sizeof("version=1.2.3\n\0" U S H) - 1, &m) != NULL);   /* NUL */
    CHECK(upd_manifest_parse("version=1.2.\xe4\n" U S H, strlen("version=1.2.\xe4\n" U S H), &m) != NULL);       /* 非 ASCII */
    CHECK(url_of_len(UPD_URL_MAX - 1));
    CHECK(!url_of_len(UPD_URL_MAX));
}

static void test_versions(void) {
    upd_version v, a, b;
    upd_manifest m;
    char s[UPD_VERSION_STR];
    const char *bad[] = {"", "1", "1.2", "1.2.", "1.2.3.", "1.2.3.4", "01.2.3", "1.02.3", "1.2.03", "65536.0.0", "1.2.3a",
                         "a.2.3", "1..3", "-1.2.3", " 1.2.3", "123456.0.0"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) CHECK(upd_version_parse(bad[i], strlen(bad[i]), &v) != NULL);
    v = ver("65535.0.10");
    upd_version_str(&v, s);
    CHECK(!strcmp(s, "65535.0.10"));
    v = ver("65535.65535.65535");
    upd_version_str(&v, s);
    CHECK(!strcmp(s, "65535.65535.65535"));

    a = ver("0.9.0");
    b = ver("0.10.0");
    CHECK(upd_version_cmp(&a, &b) < 0 && upd_version_cmp(&b, &a) > 0 && upd_version_cmp(&a, &a) == 0);   /* 按数值，不按字符串 */
    a = ver("1.0.0");
    b = ver("0.65535.65535");
    CHECK(upd_version_cmp(&a, &b) > 0);
    a = ver("0.1.1");
    b = ver("0.1.0");
    CHECK(upd_version_cmp(&a, &b) > 0);

    /* 只升不降，同版本也不装；已装版本低于 min_version 不直接升 */
    CHECK(upd_manifest_parse(V U S H "min_version=1.1.0\n", strlen(V U S H "min_version=1.1.0\n"), &m) == NULL);
    a = ver("1.1.0");
    CHECK(upd_manifest_allows(&m, &a) == NULL);
    a = ver("1.2.2");
    CHECK(upd_manifest_allows(&m, &a) == NULL);
    a = ver("1.2.3");
    CHECK(upd_manifest_allows(&m, &a) != NULL);
    a = ver("1.10.0");
    CHECK(upd_manifest_allows(&m, &a) != NULL);
    a = ver("2.0.0");
    CHECK(upd_manifest_allows(&m, &a) != NULL);
    a = ver("1.0.9");
    CHECK(upd_manifest_allows(&m, &a) != NULL);
    m.has_min = 0;
    CHECK(upd_manifest_allows(&m, &a) == NULL);
}

static int sign(const void *msg, size_t len, uint8_t sig[64]) {
    EVP_PKEY *key = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, TEST_ONLY_SEED, 32);
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    size_t n = 64;
    const int ok = key && ctx && EVP_DigestSignInit(ctx, NULL, NULL, NULL, key) == 1 && EVP_DigestSign(ctx, sig, &n, msg, len) == 1 && n == 64;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);
    return ok;
}

static void test_signature(void) {
    static const char other[] = V "url=http://localhost:44395/AshDesk-1.2.3-win64.zip\n" S H;
    char text[sizeof SAMPLE];
    uint8_t sig[64], bad[64];
    const size_t len = strlen(SAMPLE);
    CHECK(upd_signature_ok(TEST_ONLY_PUB, SAMPLE, len, SAMPLE_SIG));
    CHECK(sign(SAMPLE, len, sig) && !memcmp(sig, SAMPLE_SIG, 64));   /* Ed25519 是确定性签名 */
    CHECK(sign(other, strlen(other), sig) && upd_signature_ok(TEST_ONLY_PUB, other, strlen(other), sig));

    CHECK(!upd_signature_ok(TEST_ONLY_PUB, other, strlen(other), SAMPLE_SIG));   /* 签名搬到别的清单上 */
    CHECK(!upd_signature_ok(TEST_ONLY_PUB, SAMPLE, len - 1, SAMPLE_SIG));        /* 截短 */
    memcpy(text, SAMPLE, sizeof text);
    text[8] = '3';                                                              /* version=1.2.3 → 3.2.3 */
    CHECK(!upd_signature_ok(TEST_ONLY_PUB, text, len, SAMPLE_SIG));
    memcpy(bad, SAMPLE_SIG, 64);
    bad[63] ^= 1;
    CHECK(!upd_signature_ok(TEST_ONLY_PUB, SAMPLE, len, bad));
    CHECK(!upd_signature_ok(UPD_PUBKEY, SAMPLE, len, SAMPLE_SIG));              /* 别的密钥 */
}

static void write_file(const wchar_t *path, const char *data) {
    FILE *f = _wfopen(path, L"wb");
    CHECK(f != NULL);
    if (!f) return;
    fwrite(data, 1, strlen(data), f);
    fclose(f);
}

static void test_package(void) {
    static const wchar_t path[] = L"test_update.bin";   /* 相对路径：落在 ctest 的工作目录（构建目录） */
    upd_manifest m;
    CHECK(upd_manifest_parse(SAMPLE, strlen(SAMPLE), &m) == NULL);
    write_file(path, "abc");
    CHECK(upd_package_ok(path, &m) == NULL);
    write_file(path, "abd");
    CHECK(upd_package_ok(path, &m) != NULL);   /* SHA-256 不符 */
    write_file(path, "abcd");
    CHECK(upd_package_ok(path, &m) != NULL);   /* 大小不符 */
    m.size = 4;
    CHECK(upd_package_ok(path, &m) != NULL);   /* 大小对上了，哈希还是不符 */
    DeleteFileW(path);
    CHECK(upd_package_ok(path, &m) != NULL);
}

/* update_pubkey.h 由 tools/sign_update.py 从 packaging/update_pubkey.pem 生成：换了密钥忘了重新生成就在这里发现 */
static void test_pubkey_header(void) {
    uint8_t raw[32];
    size_t n = sizeof raw;
    BIO *bio = BIO_new_file(UPD_PUBKEY_PEM, "r");
    EVP_PKEY *key = bio ? PEM_read_bio_PUBKEY(bio, NULL, NULL, NULL) : NULL;
    CHECK(key && EVP_PKEY_get_raw_public_key(key, raw, &n) == 1 && n == 32 && !memcmp(raw, UPD_PUBKEY, 32));
    EVP_PKEY_free(key);
    BIO_free(bio);
}

static void test_url_policy(void) {
    CHECK(upd_url_allowed("https://github.com/mrQzs/AshDesk/releases/latest/download/manifest.json"));
    CHECK(upd_url_allowed("https://example.com:8443/a.zip?x=1"));
    CHECK(upd_url_allowed("http://127.0.0.1:44395/manifest.json"));
    CHECK(upd_url_allowed("http://localhost:8080/package.zip"));
    CHECK(upd_url_allowed("http://LOCALHOST/a.zip"));
    CHECK(!upd_url_allowed("http://192.168.1.5/manifest.json"));
    CHECK(!upd_url_allowed("http://example.com/a.zip"));
    CHECK(!upd_url_allowed("http://127.0.0.1.evil.com/a.zip"));
    CHECK(!upd_url_allowed("http://localhost.evil.com/a.zip"));
    CHECK(!upd_url_allowed("http://user@127.0.0.1/a.zip"));
    CHECK(!upd_url_allowed("https://user:pass@example.com/a.zip"));
    CHECK(!upd_url_allowed("ftp://127.0.0.1/a.zip"));
    CHECK(!upd_url_allowed("http:///a.zip"));
    CHECK(!upd_url_allowed("https://:443/a.zip"));
    CHECK(!upd_url_allowed(""));
    CHECK(!upd_url_allowed(NULL));
}

static void test_proxy_config_policy(void) {
    upd_http_proxy_cfg cfg;
    CHECK(upd_http_proxy_select(NULL, &cfg) && cfg.use_named_proxy == 0 && cfg.proxy[0] == 0);
    CHECK(upd_http_proxy_select(L"", &cfg) && cfg.use_named_proxy == 0 && cfg.proxy[0] == 0);
    CHECK(upd_http_proxy_select(L"127.0.0.1:8080", &cfg) && cfg.use_named_proxy == 1 && !wcscmp(cfg.proxy, L"127.0.0.1:8080"));
    CHECK(upd_http_proxy_select(L"http=127.0.0.1:3128", &cfg) && cfg.use_named_proxy == 1 &&
          !wcscmp(cfg.proxy, L"http=127.0.0.1:3128"));
    CHECK(!upd_http_proxy_select(L"127.0.0.1:8080", NULL));
    CHECK(!upd_http_proxy_select(L"127.0.0.1", &cfg));
    CHECK(!upd_http_proxy_select(L":8080", &cfg));
    CHECK(!upd_http_proxy_select(L"127.0.0.1:", &cfg));
    CHECK(!upd_http_proxy_select(L"127.0.0.1:0", &cfg));
    CHECK(!upd_http_proxy_select(L"127.0.0.1:65536", &cfg));
    CHECK(!upd_http_proxy_select(L"127.0.0.1:80 80", &cfg));
    CHECK(!upd_http_proxy_select(L"127.0.0.1:80\n", &cfg));
}

static void test_range_helpers(void) {
    uint64_t end = 0;
    CHECK(upd_parse_content_range("bytes 0-99/100", 0, 100, &end) && end == 99);
    CHECK(upd_parse_content_range("bytes 0-0/1", 0, 1, &end) && end == 0);
    CHECK(upd_parse_content_range("BYTES 10-19/100", 10, 100, &end) && end == 19);
    CHECK(upd_parse_content_range("bytes 0-9/*", 0, 100, &end) && end == 9);
    CHECK(upd_parse_content_range("bytes 10-19/*", 10, 100, &end) && end == 19);
    CHECK(upd_parse_content_range("bytes 99-99/100", 99, 100, &end) && end == 99);
    CHECK(upd_parse_content_range("bytes 0-18446744073709551614/18446744073709551615", 0, UINT64_MAX, &end) &&
          end == UINT64_MAX - 1ull);
    CHECK(!upd_parse_content_range(NULL, 0, 100, &end));
    CHECK(!upd_parse_content_range("", 0, 100, &end));
    CHECK(!upd_parse_content_range("items 0-9/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes0-9/100", 0, 100, &end));
    CHECK(!upd_parse_content_range(" bytes 0-9/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes  0-9/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-9/100 ", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-9/100 extra", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 01-9/100", 1, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-09/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-9/0100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes -1-9/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes +0-9/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0--9/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-9/-100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 5-4/100", 5, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-100/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 1-99/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-99/101", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-0/0", 0, 0, &end));
    CHECK(!upd_parse_content_range("bytes 0-18446744073709551615/18446744073709551615", 0, UINT64_MAX, &end));
    CHECK(!upd_parse_content_range("bytes 0-18446744073709551615/*", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-18446744073709551616/100", 0, 100, &end));
    CHECK(!upd_parse_content_range("bytes 0-999999999999999999999/100", 0, 100, &end));

    CHECK(upd_etag_compatible("\"abc\"", "\"abc\""));
    CHECK(!upd_etag_compatible("\"abc\"", "\"def\""));
    CHECK(!upd_etag_compatible("\"abc\"", ""));
    CHECK(!upd_etag_compatible("\"abc\"", NULL));
    CHECK(!upd_etag_compatible("W/\"abc\"", "W/\"abc\""));
    CHECK(!upd_etag_compatible("\"abc\"", "W/\"abc\""));
    CHECK(!upd_etag_compatible("", "W/\"abc\""));
    CHECK(!upd_etag_compatible(NULL, "W/\"abc\""));
    CHECK(!upd_etag_compatible("w/\"abc\"", "\"abc\""));
    CHECK(!upd_etag_compatible(NULL, "w/\"abc\""));
    CHECK(upd_etag_compatible("", "\"abc\""));
    CHECK(upd_etag_compatible(NULL, "\"abc\""));
    CHECK(upd_etag_compatible("", ""));
    CHECK(upd_etag_compatible(NULL, NULL));

    {
        upd_manifest m, m2, m_query;
        upd_part_meta meta, loaded;
        static const wchar_t p_part[] = L"test_range_part.bin";
        static const wchar_t p_meta[] = L"test_range_part.bin.meta";
        CHECK(upd_manifest_parse(SAMPLE, strlen(SAMPLE), &m) == NULL);
        CHECK(upd_manifest_parse(V "url=http://127.0.0.1:44395/a.zip?x=1&y=2\n" S H,
                                 strlen(V "url=http://127.0.0.1:44395/a.zip?x=1&y=2\n" S H), &m_query) == NULL);
        memset(&meta, 0, sizeof meta);
        snprintf(meta.url, sizeof meta.url, "%s", m.url);
        meta.size = m.size;
        memcpy(meta.sha256, m.sha256, 32);
        snprintf(meta.etag, sizeof meta.etag, "\"v1\"");
        snprintf(meta.last_modified, sizeof meta.last_modified, "Wed, 21 Oct 2015 07:28:00 GMT");

        CHECK(upd_part_meta_save(p_meta, &meta));
        CHECK(upd_part_meta_load(p_meta, &m, &loaded));
        CHECK(loaded.size == m.size && !strcmp(loaded.url, m.url) && !strcmp(loaded.etag, "\"v1\"") &&
              !strcmp(loaded.last_modified, "Wed, 21 Oct 2015 07:28:00 GMT"));

        /* 清单 URL / size / sha256 不匹配时拒绝 */
        m2 = m;
        m2.size = 4;
        CHECK(!upd_part_meta_load(p_meta, &m2, &loaded));
        m2 = m;
        m2.sha256[0] ^= 1;
        CHECK(!upd_part_meta_load(p_meta, &m2, &loaded));
        m2 = m;
        m2.url[8] = 'z';
        CHECK(!upd_part_meta_load(p_meta, &m2, &loaded));

        /* 含 '=' 与 '&' 的 URL 且省略可选 etag/last_modified：合法 */
        write_file(p_meta, "url=http://127.0.0.1:44395/a.zip?x=1&y=2\nsize=3\n" H);
        CHECK(upd_part_meta_load(p_meta, &m_query, &loaded));
        CHECK(!strcmp(loaded.url, m_query.url) && loaded.etag[0] == 0 && loaded.last_modified[0] == 0);

        /* CRLF、缺少必填字段、超长(>2048)、无结尾换行、尾部垃圾行、重复键、含 NUL：均拒绝 */
        write_file(p_meta, "url=https://example.com/AshDesk-1.2.3-win64.zip\r\nsize=3\r\n"
                           "sha256=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\r\n");
        CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        write_file(p_meta, "url=https://example.com/AshDesk-1.2.3-win64.zip\nsize=3\n");
        CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        write_file(p_meta, "url=https://example.com/AshDesk-1.2.3-win64.zip\n" H);
        CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        write_file(p_meta, "size=3\n" H);
        CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        write_file(p_meta, "url=https://example.com/AshDesk-1.2.3-win64.zip\nsize=3\n"
                           "sha256=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        write_file(p_meta, "url=https://example.com/AshDesk-1.2.3-win64.zip\nsize=3\n" H "trailing_garbage\n");
        CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        write_file(p_meta, "url=https://example.com/AshDesk-1.2.3-win64.zip\nsize=3\nsize=3\n" H);
        CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        {
            char big[UPD_META_MAX + 32];
            int head_n = snprintf(big, sizeof big, "url=%s\nsize=3\n%setag=", m.url, H);
            CHECK(head_n > 0);
            memset(big + head_n, 'a', sizeof big - (size_t)head_n - 1u);
            big[sizeof big - 1u] = '\n';
            FILE *bf = _wfopen(p_meta, L"wb");
            CHECK(bf != NULL);
            if (bf) {
                fwrite(big, 1, sizeof big, bf);
                fclose(bf);
            }
            CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        }
        {
            static const char nul_meta[] = "url=https://example.com/AshDesk-1.2.3-win64.zip\nsize=3\n" H "etag=a\0b\n";
            FILE *nf = _wfopen(p_meta, L"wb");
            CHECK(nf != NULL);
            if (nf) {
                fwrite(nul_meta, 1, sizeof nul_meta - 1u, nf);
                fclose(nf);
            }
            CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        }

        CHECK(upd_part_meta_save(p_meta, &meta));

        /* 合法分片 2 字节（<= 3）可续传；0 字节、超长（4 字节）、缺 meta 均清理并归零 */
        write_file(p_part, "ab");
        CHECK(upd_part_resume_offset(p_part, p_meta, &m, &loaded) == 2);
        write_file(p_part, "abc");
        CHECK(upd_part_resume_offset(p_part, p_meta, &m, &loaded) == 3);
        write_file(p_part, "abcd");
        CHECK(upd_part_resume_offset(p_part, p_meta, &m, &loaded) == 0);
        CHECK(GetFileAttributesW(p_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(p_meta) == INVALID_FILE_ATTRIBUTES);

        write_file(p_part, "");
        CHECK(upd_part_meta_save(p_meta, &meta));
        CHECK(upd_part_resume_offset(p_part, p_meta, &m, &loaded) == 0);
        CHECK(GetFileAttributesW(p_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(p_meta) == INVALID_FILE_ATTRIBUTES);

        write_file(p_part, "ab");
        CHECK(upd_part_resume_offset(p_part, p_meta, &m, &loaded) == 0);
        CHECK(GetFileAttributesW(p_part) == INVALID_FILE_ATTRIBUTES);

        /* 损坏 .meta 格式拒绝 */
        write_file(p_part, "ab");
        write_file(p_meta, "url=https://example.com/AshDesk-1.2.3-win64.zip\nsize=3\nunknown=1\n");
        CHECK(!upd_part_meta_load(p_meta, &m, &loaded));
        CHECK(upd_part_resume_offset(p_part, p_meta, &m, &loaded) == 0);
        CHECK(GetFileAttributesW(p_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(p_meta) == INVALID_FILE_ATTRIBUTES);
    }
}

typedef struct {
    char path[128];
    int status;
    char location[256];
    const uint8_t *body;
    size_t len;
    int hits;
    int support_range;
    char etag[128];
    char last_modified[128];
    int ignore_range_200;
    int force_416_once;
    int bad_cr_mode;
    int bad_cl_delta;
    int omit_etag_on_206;
    int omit_lastmod_on_206;
    int omit_cr_on_206_once;
    int force_206_without_range;
    int bad_200_cl_delta;
    int omit_cl_on_206;
    size_t extra_206_bytes;
    size_t drop_206_after_once;
    char etag_on_206[128];
    char lastmod_on_206[128];
    size_t drop_on_hit1;
    int drop_all_range_hits;
    size_t max_chunk_206;
    int corrupt_206_byte;
    int saw_range_req;
    size_t last_range_start;
    char last_if_range[128];
} http_route;

typedef struct {
    SOCKET lsock;
    uint16_t port;
    volatile LONG stop;
    CRITICAL_SECTION lock;
    http_route routes[64];
    int nroutes;
    HANDLE th;
} local_http;

static http_route *http_find_or_add(local_http *srv, const char *path) {
    for (int i = 0; i < srv->nroutes; ++i) {
        if (!strcmp(srv->routes[i].path, path)) return &srv->routes[i];
    }
    if (srv->nroutes < (int)ARRAYSIZE(srv->routes)) {
        http_route *r = &srv->routes[srv->nroutes++];
        memset(r, 0, sizeof *r);
        snprintf(r->path, sizeof r->path, "%s", path);
        return r;
    }
    return NULL;
}

static void http_set_route(local_http *srv, const char *path, int status, const char *loc, const void *body, size_t len) {
    EnterCriticalSection(&srv->lock);
    http_route *r = http_find_or_add(srv, path);
    if (r) {
        memset(r, 0, sizeof *r);
        snprintf(r->path, sizeof r->path, "%s", path);
        r->status = status;
        snprintf(r->location, sizeof r->location, "%s", loc ? loc : "");
        r->body = (const uint8_t *)body;
        r->len = len;
    }
    LeaveCriticalSection(&srv->lock);
}

static http_route *http_route_cfg(local_http *srv, const char *path, const void *body, size_t len) {
    http_route *r = http_find_or_add(srv, path);
    if (r) {
        memset(r, 0, sizeof *r);
        snprintf(r->path, sizeof r->path, "%s", path);
        r->status = 200;
        r->body = (const uint8_t *)body;
        r->len = len;
        r->support_range = 1;
    }
    return r;
}

static int http_route_hits(local_http *srv, const char *path) {
    int h = -1;
    EnterCriticalSection(&srv->lock);
    for (int i = 0; i < srv->nroutes; ++i)
        if (!strcmp(srv->routes[i].path, path)) { h = srv->routes[i].hits; break; }
    LeaveCriticalSection(&srv->lock);
    return h;
}

static int find_header_value(const char *req, const char *name, char *out, size_t cap) {
    size_t nlen = strlen(name);
    const char *p = req;
    out[0] = 0;
    while ((p = strstr(p, "\r\n")) != NULL) {
        p += 2;
        if (!*p || (*p == '\r' && p[1] == '\n')) break;
        if (!_strnicmp(p, name, nlen) && p[nlen] == ':') {
            const char *v = p + nlen + 1;
            const char *eol = strstr(v, "\r\n");
            while (*v == ' ' || *v == '\t') ++v;
            size_t len = eol ? (size_t)(eol - v) : strlen(v);
            while (len && (v[len - 1] == ' ' || v[len - 1] == '\t')) --len;
            if (len >= cap) len = cap - 1;
            memcpy(out, v, len);
            out[len] = 0;
            return 1;
        }
    }
    return 0;
}

static DWORD WINAPI http_thread(LPVOID arg) {
    local_http *srv = (local_http *)arg;
    while (!srv->stop) {
        fd_set rfds;
        TIMEVAL tv = {0, 50000};
        FD_ZERO(&rfds);
        FD_SET(srv->lsock, &rfds);
        if (select(0, &rfds, NULL, NULL, &tv) <= 0) continue;
        SOCKET cs = accept(srv->lsock, NULL, NULL);
        if (cs == INVALID_SOCKET) continue;
        char req[4096];
        int nr = recv(cs, req, (int)sizeof req - 1, 0);
        if (nr > 0) {
            req[nr] = 0;
            char *sp1 = strchr(req, ' '), *sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
            char path[256] = "/", range_hdr[128], if_range_hdr[128];
            int has_range = 0;
            uint64_t range_start = 0;
            if (sp1 && sp2 && (size_t)(sp2 - (sp1 + 1)) < sizeof path) {
                memcpy(path, sp1 + 1, (size_t)(sp2 - (sp1 + 1)));
                path[sp2 - (sp1 + 1)] = 0;
            }
            if (find_header_value(req, "Range", range_hdr, sizeof range_hdr) && !strncmp(range_hdr, "bytes=", 6)) {
                char *dash = strchr(range_hdr + 6, '-');
                if (dash) {
                    range_start = _strtoui64(range_hdr + 6, NULL, 10);
                    has_range = 1;
                }
            }
            find_header_value(req, "If-Range", if_range_hdr, sizeof if_range_hdr);

            http_route snap;
            int found = 0;
            EnterCriticalSection(&srv->lock);
            for (int i = 0; i < srv->nroutes; ++i) {
                if (!strcmp(srv->routes[i].path, path)) {
                    http_route *r = &srv->routes[i];
                    r->hits++;
                    if (has_range) {
                        r->saw_range_req++;
                        r->last_range_start = (size_t)range_start;
                    }
                    if (if_range_hdr[0]) snprintf(r->last_if_range, sizeof r->last_if_range, "%s", if_range_hdr);
                    snap = *r;
                    if (has_range && r->force_416_once) r->force_416_once = 0;
                    if (has_range && r->omit_cr_on_206_once) r->omit_cr_on_206_once = 0;
                    if (has_range && r->drop_206_after_once) r->drop_206_after_once = 0;
                    found = 1;
                    break;
                }
            }
            LeaveCriticalSection(&srv->lock);

            if (!found) {
                static const char r404[] = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                send(cs, r404, (int)(sizeof r404 - 1u), 0);
            } else if (snap.location[0]) {
                char hdr[1024];
                int hl = snprintf(hdr, sizeof hdr, "HTTP/1.1 %d Found\r\nLocation: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                                  snap.status, snap.location, snap.len);
                if (hl > 0) send(cs, hdr, hl, 0);
            } else if (snap.status != 200) {
                char hdr[256];
                int hl = snprintf(hdr, sizeof hdr, "HTTP/1.1 %d Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", snap.status);
                if (hl > 0) send(cs, hdr, hl, 0);
            } else if (has_range && snap.force_416_once) {
                char hdr[256];
                int hl = snprintf(hdr, sizeof hdr,
                                  "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */%zu\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                                  snap.len);
                if (hl > 0) send(cs, hdr, hl, 0);
            } else if ((has_range && snap.support_range && !snap.ignore_range_200 && range_start < snap.len) ||
                       (!has_range && snap.force_206_without_range)) {
                size_t start = has_range ? (size_t)range_start : 0u;
                size_t end = snap.len - 1u;
                if (snap.max_chunk_206 && start + snap.max_chunk_206 - 1u < end) end = start + snap.max_chunk_206 - 1u;
                size_t span = end - start + 1u;
                size_t cl = (size_t)((int)span + snap.bad_cl_delta);
                size_t cr_start = snap.bad_cr_mode == 1 ? 0u : start;
                size_t cr_total = snap.bad_cr_mode == 2 ? (snap.len + 99u) : snap.len;
                const char *etag = snap.omit_etag_on_206 ? "" : (snap.etag_on_206[0] ? snap.etag_on_206 : snap.etag);
                const char *lm = snap.omit_lastmod_on_206 ? "" : (snap.lastmod_on_206[0] ? snap.lastmod_on_206 : snap.last_modified);
                char cr_line[128] = "", cl_line[128] = "", hdr[1024];
                if (!snap.omit_cr_on_206_once)
                    snprintf(cr_line, sizeof cr_line, "Content-Range: bytes %zu-%zu/%zu\r\n", cr_start, end, cr_total);
                if (!snap.omit_cl_on_206)
                    snprintf(cl_line, sizeof cl_line, "Content-Length: %zu\r\n", cl);
                int hl = snprintf(hdr, sizeof hdr,
                                  "HTTP/1.1 206 Partial Content\r\n%s%s%s%s%s%s%s%sConnection: close\r\n\r\n",
                                  cr_line, cl_line,
                                  etag[0] ? "ETag: " : "", etag[0] ? etag : "", etag[0] ? "\r\n" : "",
                                  lm[0] ? "Last-Modified: " : "", lm[0] ? lm : "", lm[0] ? "\r\n" : "");
                if (hl > 0) send(cs, hdr, hl, 0);
                if (!snap.drop_all_range_hits) {
                    size_t to_send = span;
                    if (snap.drop_206_after_once && snap.drop_206_after_once < to_send) to_send = snap.drop_206_after_once;
                    for (size_t off = 0; off < to_send;) {
                        uint8_t tmp[32768];
                        size_t n = to_send - off > sizeof tmp ? sizeof tmp : to_send - off;
                        memcpy(tmp, snap.body + start + off, n);
                        if (off == 0 && snap.corrupt_206_byte) tmp[0] ^= 1;
                        const int sent = send(cs, (const char *)tmp, (int)n, 0);
                        if (sent <= 0) break;
                        off += (size_t)sent;
                    }
                    for (size_t extra = 0; extra < snap.extra_206_bytes;) {
                        uint8_t pad[64];
                        size_t n = snap.extra_206_bytes - extra > sizeof pad ? sizeof pad : snap.extra_206_bytes - extra;
                        memset(pad, 'X', n);
                        const int sent = send(cs, (const char *)pad, (int)n, 0);
                        if (sent <= 0) break;
                        extra += (size_t)sent;
                    }
                }
            } else {
                size_t cl200 = (size_t)((int)snap.len + snap.bad_200_cl_delta);
                char hdr[1024];
                int hl = snprintf(hdr, sizeof hdr,
                                  "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n%s%s%s%s%s%sConnection: close\r\n\r\n",
                                  cl200,
                                  snap.etag[0] ? "ETag: " : "", snap.etag[0] ? snap.etag : "", snap.etag[0] ? "\r\n" : "",
                                  snap.last_modified[0] ? "Last-Modified: " : "", snap.last_modified[0] ? snap.last_modified : "",
                                  snap.last_modified[0] ? "\r\n" : "");
                if (hl > 0) send(cs, hdr, hl, 0);
                size_t limit = (snap.hits == 1 && snap.drop_on_hit1 && snap.drop_on_hit1 < snap.len) ? snap.drop_on_hit1 : snap.len;
                for (size_t off = 0; off < limit;) {
                    const int chunk = (int)(limit - off > 32768u ? 32768u : limit - off);
                    const int sent = send(cs, (const char *)(snap.body + off), chunk, 0);
                    if (sent <= 0) break;
                    off += (size_t)sent;
                }
            }
        }
        shutdown(cs, SD_SEND);
        closesocket(cs);
    }
    return 0;
}

static int http_start(local_http *srv) {
    WSADATA wsa;
    struct sockaddr_in addr;
    int alen = (int)sizeof addr;
    memset(srv, 0, sizeof *srv);
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 0;
    InitializeCriticalSection(&srv->lock);
    srv->lsock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (srv->lsock == INVALID_SOCKET) return 0;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(srv->lsock, (struct sockaddr *)&addr, sizeof addr) != 0 || listen(srv->lsock, 8) != 0 ||
        getsockname(srv->lsock, (struct sockaddr *)&addr, &alen) != 0) {
        closesocket(srv->lsock);
        return 0;
    }
    srv->port = ntohs(addr.sin_port);
    srv->th = CreateThread(NULL, 0, http_thread, srv, 0, NULL);
    return srv->th != NULL;
}

static void http_stop(local_http *srv) {
    InterlockedExchange(&srv->stop, 1);
    if (srv->th) { WaitForSingleObject(srv->th, 5000); CloseHandle(srv->th); }
    if (srv->lsock && srv->lsock != INVALID_SOCKET) closesocket(srv->lsock);
    DeleteCriticalSection(&srv->lock);
    WSACleanup();
}

typedef struct {
    SOCKET lsock;
    uint16_t port;
    volatile LONG stop;
    volatile LONG mode_407;
    volatile LONG hits;
    volatile LONG abs_uri_hits;
    HANDLE th;
} local_proxy;

static int send_all(SOCKET s, const char *buf, int len) {
    int off = 0;
    while (off < len) {
        int n = send(s, buf + off, len - off, 0);
        if (n <= 0) return 0;
        off += n;
    }
    return 1;
}

static DWORD WINAPI proxy_thread(LPVOID arg) {
    local_proxy *px = (local_proxy *)arg;
    while (!px->stop) {
        fd_set rfds;
        TIMEVAL tv = {0, 50000};
        FD_ZERO(&rfds);
        FD_SET(px->lsock, &rfds);
        if (select(0, &rfds, NULL, NULL, &tv) <= 0) continue;
        SOCKET cs = accept(px->lsock, NULL, NULL);
        if (cs == INVALID_SOCKET) continue;
        char req[4096];
        int nr = recv(cs, req, (int)sizeof req - 1, 0);
        if (nr > 0) {
            req[nr] = 0;
            InterlockedIncrement(&px->hits);
            char *sp1 = strchr(req, ' '), *sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
            char target[512] = "";
            if (sp1 && sp2 && (size_t)(sp2 - (sp1 + 1)) < sizeof target) {
                memcpy(target, sp1 + 1, (size_t)(sp2 - (sp1 + 1)));
                target[sp2 - (sp1 + 1)] = 0;
            }
            if (!strncmp(target, "http://", 7)) InterlockedIncrement(&px->abs_uri_hits);
            if (InterlockedCompareExchange(&px->mode_407, 0, 0) != 0) {
                static const char r407[] =
                    "HTTP/1.1 407 Proxy Authentication Required\r\n"
                    "Proxy-Authenticate: Basic realm=\"ashdesk-test\"\r\n"
                    "Content-Length: 0\r\n"
                    "Connection: close\r\n\r\n";
                (void)send_all(cs, r407, (int)(sizeof r407 - 1u));
            } else if (!strncmp(target, "http://127.0.0.1:", 17) || !strncmp(target, "http://192.0.2.1:", 17)) {
                const char *hp = strchr(target + 7, ':');
                char *slash = strchr(target + 7, '/');
                unsigned long up_port = hp ? strtoul(hp + 1, NULL, 10) : 0ul;
                const char *up_path = slash ? slash : "/";
                SOCKET us = (up_port > 0ul && up_port <= 65535ul) ? socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) : INVALID_SOCKET;
                if (us != INVALID_SOCKET) {
                    struct sockaddr_in dst;
                    memset(&dst, 0, sizeof dst);
                    dst.sin_family = AF_INET;
                    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                    dst.sin_port = htons((u_short)up_port);
                    char fwd[1024];
                    int fl = snprintf(fwd, sizeof fwd, "GET %s HTTP/1.1\r\nHost: 127.0.0.1:%lu\r\nConnection: close\r\n\r\n",
                                      up_path, up_port);
                    if (connect(us, (struct sockaddr *)&dst, sizeof dst) == 0 && fl > 0 && send_all(us, fwd, fl)) {
                        char relay[8192];
                        int rn;
                        while ((rn = recv(us, relay, (int)sizeof relay, 0)) > 0) {
                            if (!send_all(cs, relay, rn)) break;
                        }
                    }
                    closesocket(us);
                }
            } else {
                static const char r502[] = "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                (void)send_all(cs, r502, (int)(sizeof r502 - 1u));
            }
        }
        shutdown(cs, SD_SEND);
        closesocket(cs);
    }
    return 0;
}

static int proxy_start(local_proxy *px) {
    WSADATA wsa;
    struct sockaddr_in addr;
    int alen = (int)sizeof addr;
    memset(px, 0, sizeof *px);
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 0;
    px->lsock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (px->lsock == INVALID_SOCKET) { WSACleanup(); return 0; }
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(px->lsock, (struct sockaddr *)&addr, sizeof addr) != 0 || listen(px->lsock, 8) != 0 ||
        getsockname(px->lsock, (struct sockaddr *)&addr, &alen) != 0) {
        closesocket(px->lsock);
        WSACleanup();
        return 0;
    }
    px->port = ntohs(addr.sin_port);
    px->th = CreateThread(NULL, 0, proxy_thread, px, 0, NULL);
    return px->th != NULL;
}

static void proxy_stop(local_proxy *px) {
    InterlockedExchange(&px->stop, 1);
    if (px->th) { WaitForSingleObject(px->th, 5000); CloseHandle(px->th); }
    if (px->lsock && px->lsock != INVALID_SOCKET) closesocket(px->lsock);
    WSACleanup();
}

static void rm_tree_w(const wchar_t *dir) {
    wchar_t pat[MAX_PATH], sub[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (GetFileAttributesW(dir) == INVALID_FILE_ATTRIBUTES) return;
    swprintf(pat, MAX_PATH, L"%ls\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        swprintf(sub, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) rm_tree_w(sub);
        else { SetFileAttributesW(sub, FILE_ATTRIBUTE_NORMAL); DeleteFileW(sub); }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    RemoveDirectoryW(dir);
}

static void wait_dir_idle(const wchar_t *dir, DWORD max_ms) {
    wchar_t full[MAX_PATH];
    DWORD fn = GetFullPathNameW(dir, MAX_PATH, full, NULL);
    size_t n;
    ULONGLONG start = GetTickCount64();
    while (fn && fn < MAX_PATH && full[fn - 1] == L'\\') full[--fn] = 0;
    n = wcslen(full);
    if (!n) return;
    for (;;) {
        int busy = 0;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32W pe;
        if (snap == INVALID_HANDLE_VALUE) break;
        pe.dwSize = sizeof pe;
        for (BOOL more = Process32FirstW(snap, &pe); more; more = Process32NextW(snap, &pe)) {
            wchar_t image[MAX_PATH];
            DWORD len = MAX_PATH;
            HANDLE h;
            if (pe.th32ProcessID == GetCurrentProcessId()) continue;
            h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
            if (!h) continue;
            if (QueryFullProcessImageNameW(h, 0, image, &len) && (size_t)len > n && image[n] == L'\\' &&
                !_wcsnicmp(image, full, n)) {
                busy = 1;
            }
            CloseHandle(h);
            if (busy) break;
        }
        CloseHandle(snap);
        if (!busy || GetTickCount64() - start >= (ULONGLONG)max_ms) break;
        Sleep(25);
    }
}

static int run_capture(const wchar_t *exe, const wchar_t *args, char *out, size_t cap, DWORD *code) {
    SECURITY_ATTRIBUTES sa = {(DWORD)sizeof sa, NULL, TRUE};
    HANDLE rpipe = NULL, wpipe = NULL, nul = NULL;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t cmd[4096];
    size_t used = 0;
    DWORD nr = 0;
    if (out && cap) out[0] = 0;
    if (!CreatePipe(&rpipe, &wpipe, &sa, 0)) return 0;
    SetHandleInformation(rpipe, HANDLE_FLAG_INHERIT, 0);
    nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    memset(&si, 0, sizeof si);
    memset(&pi, 0, sizeof pi);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = wpipe;
    si.hStdError = nul;
    swprintf(cmd, ARRAYSIZE(cmd), L"\"%ls\" %ls", exe, args);
    const BOOL ok = nul != INVALID_HANDLE_VALUE &&
                    CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(wpipe);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) { CloseHandle(rpipe); return 0; }
    while (1) {
        char sink[256];
        DWORD avail = out && used + 1 < cap ? (DWORD)(cap - 1 - used) : (DWORD)sizeof sink;
        if (!ReadFile(rpipe, out ? out + used : sink, avail, &nr, NULL) || !nr) break;
        if (out && used + 1 < cap) {
            used += nr;
            if (used >= cap) used = cap - 1;
        }
    }
    if (out && cap) out[used] = 0;
    CloseHandle(rpipe);
    WaitForSingleObject(pi.hProcess, 30000);
    GetExitCodeProcess(pi.hProcess, code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

static int read_pe_ver(const wchar_t *exe, upd_version *v) {
    DWORD ignored = 0, sz = GetFileVersionInfoSizeW(exe, &ignored);
    void *blk = sz ? malloc(sz) : NULL, *fx = NULL;
    UINT n = 0;
    int ok = blk && GetFileVersionInfoW(exe, 0, sz, blk) && VerQueryValueW(blk, L"\\", &fx, &n) && n >= sizeof(VS_FIXEDFILEINFO);
    if (ok) {
        const VS_FIXEDFILEINFO *fi = (const VS_FIXEDFILEINFO *)fx;
        v->part[0] = HIWORD(fi->dwFileVersionMS);
        v->part[1] = LOWORD(fi->dwFileVersionMS);
        v->part[2] = HIWORD(fi->dwFileVersionLS);
    }
    free(blk);
    return ok;
}

static int file_sha256_bytes(const wchar_t *path, uint8_t **data_out, size_t *len_out, uint8_t sha[32]) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    LARGE_INTEGER sz;
    DWORD nr = 0;
    uint8_t *buf;
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hh = NULL;
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (16 << 20)) { CloseHandle(f); return 0; }
    buf = (uint8_t *)malloc((size_t)sz.QuadPart);
    const int ok = buf && ReadFile(f, buf, (DWORD)sz.QuadPart, &nr, NULL) && nr == (DWORD)sz.QuadPart &&
                   BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0)) &&
                   BCRYPT_SUCCESS(BCryptCreateHash(alg, &hh, NULL, 0, NULL, 0, 0)) &&
                   BCRYPT_SUCCESS(BCryptHashData(hh, buf, nr, 0)) &&
                   BCRYPT_SUCCESS(BCryptFinishHash(hh, sha, 32, 0));
    if (hh) BCryptDestroyHash(hh);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(f);
    if (!ok) { free(buf); return 0; }
    *data_out = buf;
    *len_out = (size_t)nr;
    return 1;
}

static int build_test_zip(const wchar_t *work, const wchar_t *host_exe, int bad_health, int with_ui,
                          const wchar_t *zip_out, uint8_t **zip_bytes, size_t *zip_len, uint8_t zip_sha[32]) {
    wchar_t src_root[MAX_PATH], pkg_dir[MAX_PATH], bin_dir[MAX_PATH], dst_host[MAX_PATH], dst_ui[MAX_PATH], pad[MAX_PATH], flag[MAX_PATH];
    wchar_t sys[MAX_PATH], tar[MAX_PATH], args[3 * MAX_PATH];
    DWORD code = 1;
    swprintf(src_root, MAX_PATH, L"%ls\\pkg_src", work);
    rm_tree_w(src_root);
    swprintf(pkg_dir, MAX_PATH, L"%ls\\AshDesk-0.2.0-win64", src_root);
    swprintf(bin_dir, MAX_PATH, L"%ls\\bin", pkg_dir);
    CreateDirectoryW(src_root, NULL);
    CreateDirectoryW(pkg_dir, NULL);
    CreateDirectoryW(bin_dir, NULL);
    swprintf(dst_host, MAX_PATH, L"%ls\\adrd_host.exe", bin_dir);
    if (!CopyFileW(host_exe, dst_host, FALSE)) return 0;
    if (with_ui) {
        swprintf(dst_ui, MAX_PATH, L"%ls\\ashdesk.exe", bin_dir);
        if (!CopyFileW(host_exe, dst_ui, FALSE)) return 0;
    }
    swprintf(pad, MAX_PATH, L"%ls\\pad.dat", bin_dir);
    {
        FILE *f = _wfopen(pad, L"wb");
        static uint8_t zeros[220 * 1024];
        for (size_t i = 0; i < sizeof zeros; ++i) zeros[i] = (uint8_t)(i & 0xFFu);
        if (!f) return 0;
        fwrite(zeros, 1, sizeof zeros, f);
        fclose(f);
    }
    if (bad_health) {
        swprintf(flag, MAX_PATH, L"%ls\\fail_health.flag", bin_dir);
        write_file(flag, "fail");
    }
    DeleteFileW(zip_out);
    GetSystemDirectoryW(sys, MAX_PATH);
    swprintf(tar, MAX_PATH, L"%ls\\tar.exe", sys);
    swprintf(args, ARRAYSIZE(args), L"-a -cf \"%ls\" -C \"%ls\" AshDesk-0.2.0-win64", zip_out, src_root);
    if (!run_capture(tar, args, NULL, 0, &code) || code != 0) return 0;
    return file_sha256_bytes(zip_out, zip_bytes, zip_len, zip_sha);
}

static void build_manifest_and_sig(const char *ver, const char *min_ver, const char *url, size_t size, const uint8_t sha[32],
                                   char *man, size_t cap, size_t *man_len, uint8_t sig[64]) {
    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", sha[i]);
    if (min_ver)
        *man_len = (size_t)snprintf(man, cap, "version=%s\nurl=%s\nsize=%zu\nsha256=%s\nmin_version=%s\n",
                                    ver, url, size, hex, min_ver);
    else
        *man_len = (size_t)snprintf(man, cap, "version=%s\nurl=%s\nsize=%zu\nsha256=%s\n", ver, url, size, hex);
    CHECK(sign(man, *man_len, sig));
}

static void test_updater_processes(const wchar_t *prod_upd, const wchar_t *test_upd, const wchar_t *host_v1, const wchar_t *host_v2) {
    local_http srv;
    wchar_t work[MAX_PATH], app[MAX_PATH], app_bin[MAX_PATH], app_host[MAX_PATH], ui_only[MAX_PATH], ui_bin[MAX_PATH], ui_exe[MAX_PATH];
    wchar_t stage_dir[MAX_PATH], stage_bad[MAX_PATH], stage_zip[MAX_PATH], stage_part[MAX_PATH], log_file[MAX_PATH];
    wchar_t zip_good_p[MAX_PATH], zip_bad_p[MAX_PATH], test_mark[96], args[2048];
    uint8_t *zip_good = NULL, *zip_bad = NULL, sha_good[32], sha_bad[32], sig[64], bad_sig[64];
    size_t len_good = 0, len_bad = 0, mlen = 0;
    char man[1024], pkg_url[256], redir_url[256], out[8192];
    upd_version v = {{0, 0, 0}};
    DWORD code = 99;

    swprintf(test_mark, ARRAYSIZE(test_mark), L"Local\\AshDeskSessionActiveTest_%lu", GetCurrentProcessId());
    CHECK(SetEnvironmentVariableW(L"ASHDESK_UPDATE_TEST_SESSION_MARK", test_mark));
    CHECK(http_start(&srv));
    swprintf(work, MAX_PATH, L"test_upd_work_%lu", GetCurrentProcessId());
    rm_tree_w(work);
    CreateDirectoryW(work, NULL);

    swprintf(app, MAX_PATH, L"%ls\\app", work);
    swprintf(app_bin, MAX_PATH, L"%ls\\bin", app);
    swprintf(app_host, MAX_PATH, L"%ls\\adrd_host.exe", app_bin);
    CreateDirectoryW(app, NULL);
    CreateDirectoryW(app_bin, NULL);
    CHECK(CopyFileW(host_v1, app_host, FALSE));

    swprintf(ui_only, MAX_PATH, L"%ls\\uionly", work);
    swprintf(ui_bin, MAX_PATH, L"%ls\\bin", ui_only);
    swprintf(ui_exe, MAX_PATH, L"%ls\\ashdesk.exe", ui_bin);
    CreateDirectoryW(ui_only, NULL);
    CreateDirectoryW(ui_bin, NULL);
    CHECK(CopyFileW(host_v1, ui_exe, FALSE));

    swprintf(zip_good_p, MAX_PATH, L"%ls\\good.zip", work);
    swprintf(zip_bad_p, MAX_PATH, L"%ls\\bad.zip", work);
    CHECK(build_test_zip(work, host_v2, 0, 1, zip_good_p, &zip_good, &len_good, sha_good));
    CHECK(build_test_zip(work, host_v2, 1, 0, zip_bad_p, &zip_bad, &len_bad, sha_bad));

    snprintf(pkg_url, sizeof pkg_url, "http://127.0.0.1:%u/pkg.zip", (unsigned)srv.port);
    snprintf(redir_url, sizeof redir_url, "http://127.0.0.1:%u/redir.zip", (unsigned)srv.port);
    swprintf(log_file, MAX_PATH, L"%ls\\upd.log", work);

    /* 1. 正式公钥版 ashdesk_update.exe：拒收非回环明文 HTTP、拒收测试私钥签的清单（exit 3）、拒收 302 重定向（exit 1） */
    build_manifest_and_sig("0.2.0", NULL, pkg_url, len_good, sha_good, man, sizeof man, &mlen, sig);
    http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
    http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
    http_set_route(&srv, "/redir.json", 302, "http://192.168.1.5/manifest.json", "", 0);
    swprintf(args, ARRAYSIZE(args), L"check --manifest http://192.168.1.5/manifest.json --install-dir \"%ls\" --log \"%ls\"", app, log_file);
    CHECK(run_capture(prod_upd, args, out, sizeof out, &code) && code == 1);
    swprintf(args, ARRAYSIZE(args), L"check --manifest http://127.0.0.1:%u/manifest.json --install-dir \"%ls\" --log \"%ls\"",
             (unsigned)srv.port, app, log_file);
    CHECK(run_capture(prod_upd, args, out, sizeof out, &code) && code == 3);
    swprintf(args, ARRAYSIZE(args), L"check --manifest http://127.0.0.1:%u/redir.json --install-dir \"%ls\" --log \"%ls\"",
             (unsigned)srv.port, app, log_file);
    CHECK(run_capture(prod_upd, args, out, sizeof out, &code) && code == 1);

    /* 2. check：available / latest / downgrade latest / unsupported min_version / bad sig (exit 3) / ashdesk.exe 版本回退 */
    swprintf(args, ARRAYSIZE(args), L"check --manifest http://127.0.0.1:%u/manifest.json --install-dir \"%ls\" --log \"%ls\"",
             (unsigned)srv.port, app, log_file);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0 && !strcmp(out, "available 0.2.0 0.1.0\n"));

    swprintf(args, ARRAYSIZE(args), L"check --manifest http://127.0.0.1:%u/manifest.json --install-dir \"%ls\" --log \"%ls\"",
             (unsigned)srv.port, ui_only, log_file);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0 && !strcmp(out, "available 0.2.0 0.1.0\n"));

    build_manifest_and_sig("0.1.0", NULL, pkg_url, len_good, sha_good, man, sizeof man, &mlen, sig);
    http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
    http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
    swprintf(args, ARRAYSIZE(args), L"check --manifest http://127.0.0.1:%u/manifest.json --install-dir \"%ls\" --log \"%ls\"",
             (unsigned)srv.port, app, log_file);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0 && !strcmp(out, "latest 0.1.0\n"));

    build_manifest_and_sig("0.0.9", NULL, pkg_url, len_good, sha_good, man, sizeof man, &mlen, sig);
    http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
    http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0 && !strcmp(out, "latest 0.1.0\n"));

    build_manifest_and_sig("0.3.0", "0.2.0", pkg_url, len_good, sha_good, man, sizeof man, &mlen, sig);
    http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
    http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0 && !strcmp(out, "unsupported 0.3.0 0.1.0 0.2.0\n"));

    memcpy(bad_sig, sig, 64);
    bad_sig[0] ^= 1;
    http_set_route(&srv, "/manifest.json.sig", 200, NULL, bad_sig, 64);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 3);

    /* 3. stage：递增进度 + 缓存命中 + 篡改 ZIP 删包返回 3 + 302 重定向拒绝返回 1 */
    build_manifest_and_sig("0.2.0", NULL, pkg_url, len_good, sha_good, man, sizeof man, &mlen, sig);
    http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
    http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
    http_set_route(&srv, "/pkg.zip", 200, NULL, zip_good, len_good);
    swprintf(stage_dir, MAX_PATH, L"%ls\\stage", work);
    swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
             (unsigned)srv.port, stage_dir, app, log_file);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0);
    CHECK(strstr(out, "progress 0 ") != NULL && strstr(out, "progress 100 ") != NULL && strstr(out, "staged 0.2.0\n") != NULL);
    CHECK(http_route_hits(&srv, "/pkg.zip") == 1);
    {
        int prev_pct = -1, mono = 1;
        for (const char *line = out; line && *line;) {
            const char *nl = strchr(line, '\n');
            if (!strncmp(line, "progress ", 9)) {
                int pct = atoi(line + 9);
                if (pct < prev_pct || pct > 100) mono = 0;
                prev_pct = pct;
            }
            line = nl ? nl + 1 : NULL;
        }
        CHECK(mono && prev_pct == 100);
    }

    /* 二次 stage 命中缓存：不再向 HTTP 拉 pkg.zip */
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0 && strstr(out, "staged 0.2.0\n") != NULL);
    CHECK(http_route_hits(&srv, "/pkg.zip") == 1);

    /* stage 收到 1 字节篡改 ZIP：返回 3 且 STAGE_DIR 不留坏包 */
    {
        uint8_t *corrupt = (uint8_t *)malloc(len_good);
        CHECK(corrupt != NULL);
        if (corrupt) {
            memcpy(corrupt, zip_good, len_good);
            corrupt[len_good / 2] ^= 1;
            http_set_route(&srv, "/pkg.zip", 200, NULL, corrupt, len_good);
            swprintf(stage_bad, MAX_PATH, L"%ls\\stage_bad", work);
            swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                     (unsigned)srv.port, stage_bad, app, log_file);
            CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 3);
            swprintf(stage_zip, MAX_PATH, L"%ls\\package.zip", stage_bad);
            swprintf(stage_part, MAX_PATH, L"%ls\\package.zip.part", stage_bad);
            CHECK(GetFileAttributesW(stage_zip) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(stage_part) == INVALID_FILE_ATTRIBUTES);
            free(corrupt);
        }
    }

    /* stage 遇到非回环重定向 302：直接拒收（exit 1） */
    build_manifest_and_sig("0.2.0", NULL, redir_url, len_good, sha_good, man, sizeof man, &mlen, sig);
    http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
    http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
    http_set_route(&srv, "/redir.zip", 302, "http://192.168.1.5/evil.zip", "", 0);
    swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
             (unsigned)srv.port, stage_bad, app, log_file);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 1);

    /* 4. 防 TOCTOU：篡改 stage_dir\package.zip 1 字节后 apply --staged 返回 3 且原 app 仍为 0.1.0 */
    swprintf(stage_zip, MAX_PATH, L"%ls\\package.zip", stage_dir);
    {
        HANDLE f = CreateFileW(stage_zip, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        uint8_t b0 = 0;
        DWORD n = 0;
        CHECK(f != INVALID_HANDLE_VALUE && ReadFile(f, &b0, 1, &n, NULL) && n == 1);
        b0 ^= 1;
        SetFilePointer(f, 0, NULL, FILE_BEGIN);
        CHECK(WriteFile(f, &b0, 1, &n, NULL) && n == 1);
        CloseHandle(f);
    }
    swprintf(args, ARRAYSIZE(args), L"apply --staged \"%ls\" --install-dir \"%ls\" --service AshDeskUpdTestNoSvc --log \"%ls\"", stage_dir, app, log_file);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 3);
    CHECK(read_pe_ver(app_host, &v) && v.part[0] == 0 && v.part[1] == 1 && v.part[2] == 0);

    /* 恢复合法暂存包 */
    build_manifest_and_sig("0.2.0", NULL, pkg_url, len_good, sha_good, man, sizeof man, &mlen, sig);
    http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
    http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
    http_set_route(&srv, "/pkg.zip", 200, NULL, zip_good, len_good);
    DeleteFileW(stage_zip);
    swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
             (unsigned)srv.port, stage_dir, app, log_file);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0);

    /* 5. 会话互斥量存在时拒绝升级（exit 1）；非服务进程在安装目录运行：不带 --wait-pid 拒绝升级（exit 1）；带 --wait-pid 等退出后升到 0.2.0，并支持 --relaunch */
    {
        HANDLE hmark = CreateMutexW(NULL, FALSE, test_mark);
        CHECK(hmark != NULL);
        swprintf(args, ARRAYSIZE(args), L"apply --staged \"%ls\" --install-dir \"%ls\" --service AshDeskUpdTestNoSvc --log \"%ls\"", stage_dir, app, log_file);
        CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 1);
        if (hmark) CloseHandle(hmark);
    }
    {
        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        wchar_t sleep_cmd[MAX_PATH + 32];
        memset(&si, 0, sizeof si);
        memset(&pi, 0, sizeof pi);
        si.cb = sizeof si;
        swprintf(sleep_cmd, ARRAYSIZE(sleep_cmd), L"\"%ls\" --sleep-ms 600", app_host);
        CHECK(CreateProcessW(app_host, sleep_cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi));
        swprintf(args, ARRAYSIZE(args), L"apply --staged \"%ls\" --install-dir \"%ls\" --service AshDeskUpdTestNoSvc --log \"%ls\"", stage_dir, app, log_file);
        CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 1);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);

        memset(&si, 0, sizeof si);
        memset(&pi, 0, sizeof pi);
        si.cb = sizeof si;
        swprintf(sleep_cmd, ARRAYSIZE(sleep_cmd), L"\"%ls\" --sleep-ms 600", app_host);
        CHECK(CreateProcessW(app_host, sleep_cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi));
        swprintf(args, ARRAYSIZE(args), L"apply --staged \"%ls\" --install-dir \"%ls\" --wait-pid %lu --relaunch --service AshDeskUpdTestNoSvc --log \"%ls\"",
                 stage_dir, app, (unsigned long)pi.dwProcessId, log_file);
        CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CHECK(read_pe_ver(app_host, &v) && v.part[0] == 0 && v.part[1] == 2 && v.part[2] == 0);
        {
            wchar_t old_host[MAX_PATH];
            swprintf(old_host, MAX_PATH, L"%ls.old\\bin\\adrd_host.exe", app);
            CHECK(read_pe_ver(old_host, &v) && v.part[0] == 0 && v.part[1] == 1 && v.part[2] == 0);
        }
        wait_dir_idle(app, 5000);
    }

    /* 6. rollback 换回 0.1.0，再用自检失败包测 apply 自动回滚回 0.1.0 */
    swprintf(args, ARRAYSIZE(args), L"rollback --install-dir \"%ls\" --service AshDeskUpdTestNoSvc --log \"%ls\"", app, log_file);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0);
    CHECK(read_pe_ver(app_host, &v) && v.part[0] == 0 && v.part[1] == 1 && v.part[2] == 0);

    build_manifest_and_sig("0.2.0", NULL, pkg_url, len_bad, sha_bad, man, sizeof man, &mlen, sig);
    http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
    http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
    http_set_route(&srv, "/pkg.zip", 200, NULL, zip_bad, len_bad);
    swprintf(args, ARRAYSIZE(args), L"apply --manifest http://127.0.0.1:%u/manifest.json --install-dir \"%ls\" --service AshDeskUpdTestNoSvc --log \"%ls\"",
             (unsigned)srv.port, app, log_file);
    CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 1);
    CHECK(read_pe_ver(app_host, &v) && v.part[0] == 0 && v.part[1] == 1 && v.part[2] == 0);

    /* 7. 本地隔离 HTTP 代理（127.0.0.1，目标用 RFC 5737 测试地址 192.0.2.1 防 WinHTTP 绕过回环）：代理转发（check + stage）、302 重定向拦截、407 鉴权失败与正式版忽略测试环境变量 */
    {
        local_proxy px;
        wchar_t px_env[64], px_stage[MAX_PATH], px_stage_zip[MAX_PATH], px_log[MAX_PATH];
        char px_pkg_url[128], px_redir_url[128], log_txt[4096];
        CHECK(proxy_start(&px));
        swprintf(px_env, ARRAYSIZE(px_env), L"127.0.0.1:%u", (unsigned)px.port);
        CHECK(SetEnvironmentVariableW(L"ASHDESK_UPDATE_TEST_PROXY", px_env));
        snprintf(px_pkg_url, sizeof px_pkg_url, "http://192.0.2.1:%u/pkg.zip", (unsigned)srv.port);
        snprintf(px_redir_url, sizeof px_redir_url, "http://192.0.2.1:%u/redir.zip", (unsigned)srv.port);

        build_manifest_and_sig("0.2.0", NULL, px_pkg_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        http_set_route(&srv, "/pkg.zip", 200, NULL, zip_good, len_good);

        swprintf(px_log, MAX_PATH, L"%ls\\upd_proxy.log", work);
        swprintf(args, ARRAYSIZE(args), L"check --manifest http://192.0.2.1:%u/manifest.json --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, app, px_log);
        CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0 && !strcmp(out, "available 0.2.0 0.1.0\n"));

        swprintf(px_stage, MAX_PATH, L"%ls\\stage_proxy", work);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://192.0.2.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, px_stage, app, px_log);
        CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 0 && strstr(out, "staged 0.2.0\n") != NULL);
        CHECK(InterlockedCompareExchange(&px.hits, 0, 0) >= 5);
        CHECK(InterlockedCompareExchange(&px.abs_uri_hits, 0, 0) == InterlockedCompareExchange(&px.hits, 0, 0));
        CHECK(http_route_hits(&srv, "/pkg.zip") == 1);

        /* 经代理转发 302 重定向：必须继续拦截（exit 1） */
        build_manifest_and_sig("0.2.0", NULL, px_redir_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        http_set_route(&srv, "/redir.zip", 302, "http://192.168.1.5/evil.zip", "", 0);
        swprintf(px_stage, MAX_PATH, L"%ls\\stage_proxy_redir", work);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://192.0.2.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, px_stage, app, px_log);
        CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 1);

        /* 代理返回 407 Proxy Authentication Required：干净失败（exit 1），不留坏包并记录 HTTP 407 */
        build_manifest_and_sig("0.2.0", NULL, px_pkg_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        InterlockedExchange(&px.mode_407, 1);
        swprintf(args, ARRAYSIZE(args), L"check --manifest http://192.0.2.1:%u/manifest.json --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, app, px_log);
        CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 1);
        swprintf(px_stage, MAX_PATH, L"%ls\\stage_proxy_407", work);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://192.0.2.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, px_stage, app, px_log);
        CHECK(run_capture(test_upd, args, out, sizeof out, &code) && code == 1);
        swprintf(px_stage_zip, MAX_PATH, L"%ls\\package.zip", px_stage);
        CHECK(GetFileAttributesW(px_stage_zip) == INVALID_FILE_ATTRIBUTES);
        {
            wchar_t px_part[MAX_PATH], px_meta[MAX_PATH];
            swprintf(px_part, MAX_PATH, L"%ls\\package.zip.part", px_stage);
            swprintf(px_meta, MAX_PATH, L"%ls\\package.zip.part.meta", px_stage);
            CHECK(GetFileAttributesW(px_part) == INVALID_FILE_ATTRIBUTES &&
                  GetFileAttributesW(px_meta) == INVALID_FILE_ATTRIBUTES);
        }
        {
            FILE *lf = _wfopen(px_log, L"rb");
            size_t ln = lf ? fread(log_txt, 1, sizeof log_txt - 1u, lf) : 0u;
            if (lf) fclose(lf);
            log_txt[ln] = 0;
            CHECK(strstr(log_txt, "HTTP 407") != NULL);
        }

        /* 正式版 ashdesk_update.exe 不受测试环境变量 ASHDESK_UPDATE_TEST_PROXY 影响（不命中模拟代理，仍按正式公钥拒绝） */
        {
            const LONG hits_before = InterlockedCompareExchange(&px.hits, 0, 0);
            swprintf(args, ARRAYSIZE(args), L"check --manifest http://127.0.0.1:%u/manifest.json --install-dir \"%ls\" --log \"%ls\"",
                     (unsigned)srv.port, app, px_log);
            CHECK(run_capture(prod_upd, args, out, sizeof out, &code) && code == 3);
            CHECK(InterlockedCompareExchange(&px.hits, 0, 0) == hits_before);
        }

        SetEnvironmentVariableW(L"ASHDESK_UPDATE_TEST_PROXY", NULL);
        proxy_stop(&px);
    }

    /* 8. HTTP Range 断点续传全矩阵：进程内重试、跨进程续传、200 忽略 Range、416、Content-Range/ETag/Last-Modified/Content-Length 失配、
     * 尾片损坏验签失败 (exit 3)、版本切换丢弃旧分片、apply --manifest 断点续传、多分片 206 (>4 chunks)、offset==0 404/302 无 0 字节残留 */
    {
        const size_t part40 = (len_good * 2u) / 5u;
        wchar_t r_stage[MAX_PATH], r_zip[MAX_PATH], r_part[MAX_PATH], r_meta[MAX_PATH];
        char r_url[256], r_out[16384];
        upd_manifest m_check;
        uint8_t sha_check[32];
        http_route *rt;

        /* 8a. 进程内 40% 断连 → 自动发 Range + If-Range 206 续传完成并清理 .part/.meta */
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_inproc.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_inproc.zip", zip_good, len_good);
        CHECK(rt != NULL);
        if (rt) {
            snprintf(rt->etag, sizeof rt->etag, "\"v020\"");
            rt->drop_on_hit1 = part40;
        }
        LeaveCriticalSection(&srv.lock);

        swprintf(r_stage, MAX_PATH, L"%ls\\r_inproc", work);
        swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
        swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
        swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
        CHECK(upd_manifest_parse(man, mlen, &m_check) == NULL && upd_package_ok(r_zip, &m_check) == NULL);
        CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_inproc.zip");
        CHECK(rt && rt->hits == 2 && rt->saw_range_req == 1 && rt->last_range_start == part40 &&
              !strcmp(rt->last_if_range, "\"v020\""));
        LeaveCriticalSection(&srv.lock);

        /* 8b. 耗尽进程内重试 → 退出 1 且保留 .part/.meta；二次 stage 从已落盘进度发出 Range 续传完成且首条进度 >= 40% */
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_xproc.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_xproc.zip", zip_good, len_good);
        if (rt) {
            snprintf(rt->etag, sizeof rt->etag, "\"v020x\"");
            rt->drop_on_hit1 = part40;
            rt->drop_all_range_hits = 1;
        }
        LeaveCriticalSection(&srv.lock);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_xproc", work);
        swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
        swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
        swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        {
            WIN32_FILE_ATTRIBUTE_DATA fad;
            CHECK(GetFileAttributesExW(r_part, GetFileExInfoStandard, &fad) && fad.nFileSizeLow == part40);
            CHECK(GetFileAttributesW(r_meta) != INVALID_FILE_ATTRIBUTES);
        }
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_xproc.zip");
        if (rt) {
            rt->drop_on_hit1 = 0;
            rt->drop_all_range_hits = 0;
            rt->saw_range_req = 0;
        }
        LeaveCriticalSection(&srv.lock);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
        {
            const char *p_line = strstr(r_out, "progress ");
            CHECK(p_line != NULL && atoi(p_line + 9) >= 39);
        }
        CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_xproc.zip");
        CHECK(rt && rt->saw_range_req == 1 && rt->last_range_start == part40);
        LeaveCriticalSection(&srv.lock);

        /* 8c. 服务端忽略 Range 返回 200 全量：截断 .part 从头覆盖，绝不拼接出超长文件 */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_200.zip", zip_good, len_good);
        if (rt) { rt->drop_on_hit1 = part40; rt->drop_all_range_hits = 1; }
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_200.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_200", work);
        swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_200.zip");
        if (rt) { rt->drop_on_hit1 = 0; rt->drop_all_range_hits = 0; rt->ignore_range_200 = 1; }
        LeaveCriticalSection(&srv.lock);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
        CHECK(upd_manifest_parse(man, mlen, &m_check) == NULL && upd_package_ok(r_zip, &m_check) == NULL);

        /* 8d. 服务端返回 416 Range Not Satisfiable：清掉旧 .part/.meta 后回退 0 字节重试成功 */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_416.zip", zip_good, len_good);
        if (rt) { rt->drop_on_hit1 = part40; rt->drop_all_range_hits = 1; }
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_416.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_416", work);
        swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_416.zip");
        if (rt) { rt->drop_on_hit1 = 0; rt->drop_all_range_hits = 0; rt->force_416_once = 1; }
        LeaveCriticalSection(&srv.lock);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
        CHECK(upd_manifest_parse(man, mlen, &m_check) == NULL && upd_package_ok(r_zip, &m_check) == NULL);

        /* 8e. Content-Range 失配、ETag 变更/缺失、Last-Modified 变更、Content-Length 跨度不符：拒绝拼接并重下成功 */
        for (int mode = 0; mode < 5; ++mode) {
            char ep[64];
            snprintf(ep, sizeof ep, "/pkg_r_mismatch_%d.zip", mode);
            snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u%s", (unsigned)srv.port, ep);
            build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
            http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
            http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
            EnterCriticalSection(&srv.lock);
            rt = http_route_cfg(&srv, ep, zip_good, len_good);
            if (rt) {
                if (mode == 3) snprintf(rt->last_modified, sizeof rt->last_modified, "Wed, 21 Oct 2015 07:28:00 GMT");
                else snprintf(rt->etag, sizeof rt->etag, "\"v1\"");
                rt->drop_on_hit1 = part40;
                rt->drop_all_range_hits = 1;
            }
            LeaveCriticalSection(&srv.lock);
            swprintf(r_stage, MAX_PATH, L"%ls\\r_mm_%d", work, mode);
            swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
            swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                     (unsigned)srv.port, r_stage, app, log_file);
            CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
            EnterCriticalSection(&srv.lock);
            rt = http_find_or_add(&srv, ep);
            if (rt) {
                rt->drop_on_hit1 = 0;
                rt->drop_all_range_hits = 0;
                if (mode == 0) rt->bad_cr_mode = 1;
                else if (mode == 1) snprintf(rt->etag_on_206, sizeof rt->etag_on_206, "\"v2\"");
                else if (mode == 2) rt->omit_etag_on_206 = 1;
                else if (mode == 3) snprintf(rt->lastmod_on_206, sizeof rt->lastmod_on_206, "Thu, 22 Oct 2015 07:28:00 GMT");
                else rt->bad_cl_delta = 5;
            }
            LeaveCriticalSection(&srv.lock);
            CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
            CHECK(upd_manifest_parse(man, mlen, &m_check) == NULL && upd_package_ok(r_zip, &m_check) == NULL);
        }

        /* 8f. 续传尾片损坏 1 字节：upd_package_ok 失败返回 3 并彻底删除 .part/.meta/package.zip */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_corrupt.zip", zip_good, len_good);
        if (rt) { rt->drop_on_hit1 = part40; rt->drop_all_range_hits = 1; }
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_corrupt.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_corrupt", work);
        swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
        swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
        swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_corrupt.zip");
        if (rt) { rt->drop_on_hit1 = 0; rt->drop_all_range_hits = 0; rt->corrupt_206_byte = 1; }
        LeaveCriticalSection(&srv.lock);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 3);
        CHECK(GetFileAttributesW(r_zip) == INVALID_FILE_ATTRIBUTES &&
              GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES &&
              GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);

        /* 8g. 清单切到 0.2.1：.meta 失配，丢弃 0.2.0.part 并从 0 字节完整下载 0.2.1（不发 Range） */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_v20.zip", zip_good, len_good);
        if (rt) { rt->drop_on_hit1 = part40; rt->drop_all_range_hits = 1; }
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_v20.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_ver", work);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);

        {
            uint8_t *zip_v21 = (uint8_t *)malloc(len_good);
            CHECK(zip_v21 != NULL);
            if (zip_v21) {
                memcpy(zip_v21, zip_good, len_good);
                /* 改 ZIP 末尾注释字节不破坏压缩结构或用同一包改 url：这里只换路由 URL 且包相同也足够触发 .meta url 失配，
                 * 再另算一次 SHA-256（zip_good 本身无末尾注释则保持内容不变仅换 version=0.2.1 + url） */
                memcpy(sha_check, sha_good, 32);
                EnterCriticalSection(&srv.lock);
                rt = http_route_cfg(&srv, "/pkg_r_v21.zip", zip_v21, len_good);
                LeaveCriticalSection(&srv.lock);
                snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_v21.zip", (unsigned)srv.port);
                build_manifest_and_sig("0.2.1", NULL, r_url, len_good, sha_check, man, sizeof man, &mlen, sig);
                http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
                http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
                CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.1\n") != NULL);
                EnterCriticalSection(&srv.lock);
                rt = http_find_or_add(&srv, "/pkg_r_v21.zip");
                CHECK(rt && rt->saw_range_req == 0);
                LeaveCriticalSection(&srv.lock);
                free(zip_v21);
            }
        }

        /* 8h. 有界多分片 206（>4 chunks，验证 max_stalls 不误杀多片 206） */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_chunks.zip", zip_good, len_good);
        if (rt) {
            rt->drop_on_hit1 = len_good / 7u;
            rt->max_chunk_206 = len_good / 7u;
        }
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_chunks.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_chunks", work);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_chunks.zip");
        CHECK(rt && rt->saw_range_req >= 6);
        LeaveCriticalSection(&srv.lock);

        /* 8i. offset == 0 遇到 HTTP 404 / 302：不留 0 字节 .part 或孤立 .meta */
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_missing_404.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_404", work);
        swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
        swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);

        http_set_route(&srv, "/pkg_redir_302.zip", 302, "http://192.168.1.5/evil.zip", "", 0);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_redir_302.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_302", work);
        swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
        swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);

        /* 8i-2. 已落盘完整 .part + .meta：合法直接转正跳过 HTTP，损坏直接返回 3 并清理 */
        {
            upd_part_meta pre_meta;
            EnterCriticalSection(&srv.lock);
            rt = http_route_cfg(&srv, "/pkg_r_fullpart.zip", zip_good, len_good);
            LeaveCriticalSection(&srv.lock);
            snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_fullpart.zip", (unsigned)srv.port);
            build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
            http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
            http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
            swprintf(r_stage, MAX_PATH, L"%ls\\r_fullpart", work);
            CreateDirectoryW(r_stage, NULL);
            swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
            swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
            swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
            memset(&pre_meta, 0, sizeof pre_meta);
            snprintf(pre_meta.url, sizeof pre_meta.url, "%s", r_url);
            pre_meta.size = len_good;
            memcpy(pre_meta.sha256, sha_good, 32);
            CHECK(CopyFileW(zip_good_p, r_part, FALSE) && upd_part_meta_save(r_meta, &pre_meta));
            swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                     (unsigned)srv.port, r_stage, app, log_file);
            CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
            CHECK(http_route_hits(&srv, "/pkg_r_fullpart.zip") == 0);
            CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);

            DeleteFileW(r_zip);
            CHECK(CopyFileW(zip_good_p, r_part, FALSE) && upd_part_meta_save(r_meta, &pre_meta));
            {
                HANDLE pf = CreateFileW(r_part, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
                uint8_t b0 = 0;
                DWORD nrw = 0;
                CHECK(pf != INVALID_HANDLE_VALUE && ReadFile(pf, &b0, 1, &nrw, NULL) && nrw == 1);
                b0 ^= 1;
                SetFilePointer(pf, 0, NULL, FILE_BEGIN);
                CHECK(WriteFile(pf, &b0, 1, &nrw, NULL) && nrw == 1);
                CloseHandle(pf);
            }
            CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 3);
            CHECK(http_route_hits(&srv, "/pkg_r_fullpart.zip") == 0);
            CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES &&
                  GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES &&
                  GetFileAttributesW(r_zip) == INVALID_FILE_ATTRIBUTES);
        }

        /* 8j. apply --manifest 断点续传（remove_leftovers 保留 app.new.zip.part/.meta，二次 apply 续传升级到 0.2.0 再 rollback 回 0.1.0） */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_apply.zip", zip_good, len_good);
        if (rt) {
            snprintf(rt->etag, sizeof rt->etag, "\"apply020\"");
            rt->drop_on_hit1 = part40;
            rt->drop_all_range_hits = 1;
        }
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_apply.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(args, ARRAYSIZE(args), L"apply --manifest http://127.0.0.1:%u/manifest.json --install-dir \"%ls\" --service AshDeskUpdTestNoSvc --log \"%ls\"",
                 (unsigned)srv.port, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        swprintf(r_part, MAX_PATH, L"%ls.new.zip.part", app);
        swprintf(r_meta, MAX_PATH, L"%ls.new.zip.part.meta", app);
        CHECK(GetFileAttributesW(r_part) != INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) != INVALID_FILE_ATTRIBUTES);

        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_apply.zip");
        if (rt) { rt->drop_on_hit1 = 0; rt->drop_all_range_hits = 0; rt->saw_range_req = 0; }
        LeaveCriticalSection(&srv.lock);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0);
        CHECK(read_pe_ver(app_host, &v) && v.part[0] == 0 && v.part[1] == 2 && v.part[2] == 0);
        CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_apply.zip");
        CHECK(rt && rt->saw_range_req == 1 && rt->last_range_start == part40);
        LeaveCriticalSection(&srv.lock);
        wait_dir_idle(app, 5000);
        swprintf(args, ARRAYSIZE(args), L"rollback --install-dir \"%ls\" --service AshDeskUpdTestNoSvc --log \"%ls\"", app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0);
        CHECK(read_pe_ver(app_host, &v) && v.part[0] == 0 && v.part[1] == 1 && v.part[2] == 0);

        /* 8k. 206 缺少 Content-Range 头：拒绝合并并回退 0 字节重下成功 */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_nocr.zip", zip_good, len_good);
        if (rt) { rt->drop_on_hit1 = part40; rt->drop_all_range_hits = 1; }
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_nocr.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_nocr", work);
        swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_nocr.zip");
        if (rt) { rt->drop_on_hit1 = 0; rt->drop_all_range_hits = 0; rt->omit_cr_on_206_once = 1; }
        LeaveCriticalSection(&srv.lock);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
        CHECK(upd_manifest_parse(man, mlen, &m_check) == NULL && upd_package_ok(r_zip, &m_check) == NULL);

        /* 8l. offset == 0 时服务端意外返回 206：直接失败(exit 1)且不留 .part/.meta */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_unsolicited206.zip", zip_good, len_good);
        if (rt) rt->force_206_without_range = 1;
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_unsolicited206.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_u206", work);
        swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
        swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);

        /* 8m. 200 Content-Length 与清单不符（含 offset==0 与从 offset>0 回退 200 两种情况）：均失败并清理 .part/.meta */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_bad200cl.zip", zip_good, len_good);
        if (rt) rt->bad_200_cl_delta = 10;
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_bad200cl.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_bad200cl", work);
        swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
        swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);

        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_bad200cl_fb.zip", zip_good, len_good);
        if (rt) { rt->drop_on_hit1 = part40; rt->drop_all_range_hits = 1; }
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_bad200cl_fb.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_bad200cl_fb", work);
        swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
        swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_bad200cl_fb.zip");
        if (rt) { rt->drop_on_hit1 = 0; rt->drop_all_range_hits = 0; rt->ignore_range_200 = 1; rt->bad_200_cl_delta = -10; }
        LeaveCriticalSection(&srv.lock);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);

        /* 8n. 206 省略 Content-Length 且响应体超出 expected_span：拒收超长数据并清理 .part/.meta */
        EnterCriticalSection(&srv.lock);
        rt = http_route_cfg(&srv, "/pkg_r_oversize206.zip", zip_good, len_good);
        if (rt) { rt->drop_on_hit1 = part40; rt->drop_all_range_hits = 1; }
        LeaveCriticalSection(&srv.lock);
        snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_oversize206.zip", (unsigned)srv.port);
        build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
        http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
        http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
        swprintf(r_stage, MAX_PATH, L"%ls\\r_oversize206", work);
        swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
        swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
        swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                 (unsigned)srv.port, r_stage, app, log_file);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        EnterCriticalSection(&srv.lock);
        rt = http_find_or_add(&srv, "/pkg_r_oversize206.zip");
        if (rt) { rt->drop_on_hit1 = 0; rt->drop_all_range_hits = 0; rt->omit_cl_on_206 = 1; rt->extra_206_bytes = 64u; }
        LeaveCriticalSection(&srv.lock);
        CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
        CHECK(GetFileAttributesW(r_part) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(r_meta) == INVALID_FILE_ATTRIBUTES);

        /* 8o. 206 半途写部分字节后断流：保留已推进偏移并紧接着发下一个 Range 续传完成 */
        {
            const size_t part20 = len_good / 5u;
            EnterCriticalSection(&srv.lock);
            rt = http_route_cfg(&srv, "/pkg_r_206_mid_drop.zip", zip_good, len_good);
            if (rt) { rt->drop_on_hit1 = part40; rt->drop_all_range_hits = 1; }
            LeaveCriticalSection(&srv.lock);
            snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_206_mid_drop.zip", (unsigned)srv.port);
            build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
            http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
            http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
            swprintf(r_stage, MAX_PATH, L"%ls\\r_206_middrop", work);
            swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
            swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                     (unsigned)srv.port, r_stage, app, log_file);
            CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 1);
            EnterCriticalSection(&srv.lock);
            rt = http_find_or_add(&srv, "/pkg_r_206_mid_drop.zip");
            if (rt) {
                rt->drop_on_hit1 = 0;
                rt->drop_all_range_hits = 0;
                rt->saw_range_req = 0;
                rt->drop_206_after_once = part20;
            }
            LeaveCriticalSection(&srv.lock);
            CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
            CHECK(upd_manifest_parse(man, mlen, &m_check) == NULL && upd_package_ok(r_zip, &m_check) == NULL);
            EnterCriticalSection(&srv.lock);
            rt = http_find_or_add(&srv, "/pkg_r_206_mid_drop.zip");
            CHECK(rt && rt->saw_range_req == 2 && rt->last_range_start == part40 + part20);
            LeaveCriticalSection(&srv.lock);
        }

        /* 8p. 预置大于清单大小的 .part：stage 清理超长残留并从 0 字节完整重下（不发 Range） */
        {
            upd_part_meta over_meta;
            EnterCriticalSection(&srv.lock);
            rt = http_route_cfg(&srv, "/pkg_r_oversize_pre.zip", zip_good, len_good);
            LeaveCriticalSection(&srv.lock);
            snprintf(r_url, sizeof r_url, "http://127.0.0.1:%u/pkg_r_oversize_pre.zip", (unsigned)srv.port);
            build_manifest_and_sig("0.2.0", NULL, r_url, len_good, sha_good, man, sizeof man, &mlen, sig);
            http_set_route(&srv, "/manifest.json", 200, NULL, man, mlen);
            http_set_route(&srv, "/manifest.json.sig", 200, NULL, sig, 64);
            swprintf(r_stage, MAX_PATH, L"%ls\\r_oversize_pre", work);
            CreateDirectoryW(r_stage, NULL);
            swprintf(r_zip, MAX_PATH, L"%ls\\package.zip", r_stage);
            swprintf(r_part, MAX_PATH, L"%ls\\package.zip.part", r_stage);
            swprintf(r_meta, MAX_PATH, L"%ls\\package.zip.part.meta", r_stage);
            memset(&over_meta, 0, sizeof over_meta);
            snprintf(over_meta.url, sizeof over_meta.url, "%s", r_url);
            over_meta.size = len_good;
            memcpy(over_meta.sha256, sha_good, 32);
            CHECK(CopyFileW(zip_good_p, r_part, FALSE) && upd_part_meta_save(r_meta, &over_meta));
            {
                HANDLE pf = CreateFileW(r_part, FILE_APPEND_DATA, 0, NULL, OPEN_EXISTING, 0, NULL);
                DWORD nw = 0;
                const char extra[32] = "oversize-trailing-bytes-0123456";
                CHECK(pf != INVALID_HANDLE_VALUE && WriteFile(pf, extra, sizeof extra, &nw, NULL) && nw == sizeof extra);
                if (pf != INVALID_HANDLE_VALUE) CloseHandle(pf);
            }
            swprintf(args, ARRAYSIZE(args), L"stage --manifest http://127.0.0.1:%u/manifest.json --out-dir \"%ls\" --install-dir \"%ls\" --log \"%ls\"",
                     (unsigned)srv.port, r_stage, app, log_file);
            CHECK(run_capture(test_upd, args, r_out, sizeof r_out, &code) && code == 0 && strstr(r_out, "staged 0.2.0\n") != NULL);
            CHECK(upd_manifest_parse(man, mlen, &m_check) == NULL && upd_package_ok(r_zip, &m_check) == NULL);
            EnterCriticalSection(&srv.lock);
            rt = http_find_or_add(&srv, "/pkg_r_oversize_pre.zip");
            CHECK(rt && rt->saw_range_req == 0);
            LeaveCriticalSection(&srv.lock);
        }
    }

    wait_dir_idle(app, 5000);
    SetEnvironmentVariableW(L"ASHDESK_UPDATE_TEST_SESSION_MARK", NULL);
    free(zip_good);
    free(zip_bad);
    rm_tree_w(work);
    http_stop(&srv);
}

int main(void) {
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    wchar_t p1[MAX_PATH], p2[MAX_PATH], p3[MAX_PATH], p4[MAX_PATH];
    const wchar_t *prod_upd = NULL, *test_upd = NULL, *host_v1 = NULL, *host_v2 = NULL;
    if (argv && argc >= 5) {
        prod_upd = argv[1];
        test_upd = argv[2];
        host_v1 = argv[3];
        host_v2 = argv[4];
    } else {
        wchar_t self[MAX_PATH], *sl;
        DWORD n = GetModuleFileNameW(NULL, self, MAX_PATH);
        if (n && n < MAX_PATH && (sl = wcsrchr(self, L'\\')) != NULL) {
            *sl = 0;
            swprintf(p1, MAX_PATH, L"%ls\\ashdesk_update.exe", self);
            swprintf(p2, MAX_PATH, L"%ls\\ashdesk_update_test.exe", self);
            swprintf(p3, MAX_PATH, L"%ls\\test_upd_host_v1.exe", self);
            swprintf(p4, MAX_PATH, L"%ls\\test_upd_host_v2.exe", self);
            prod_upd = p1;
            test_upd = p2;
            host_v1 = p3;
            host_v2 = p4;
        }
    }
    test_manifest();
    test_versions();
    test_signature();
    test_package();
    test_pubkey_header();
    test_url_policy();
    test_proxy_config_policy();
    test_range_helpers();
    CHECK(prod_upd && test_upd && host_v1 && host_v2);
    if (prod_upd && test_upd && host_v1 && host_v2) test_updater_processes(prod_upd, test_upd, host_v1, host_v2);
    if (argv) LocalFree(argv);
    printf("test_update: checks=%d failures=%d\n", g_checks, g_fail);
    return g_fail != 0;
}
