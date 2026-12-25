/* update_main.c — AshDesk 自动更新（借鉴设计 A5，docs/安装与打包.md「自动更新」）。单独的进程，不在主机和界面里跑：
 *   ashdesk_update check --manifest URL
 *       标准输出一行：available <新版本> <已装版本> | latest <已装版本> | unsupported <新版本> <已装版本> <最低版本>
 *   ashdesk_update stage --manifest URL --out-dir STAGE_DIR
 *       流式下载暂存至 STAGE_DIR，实时输出 progress <0..100> <got> <total>，验签与 SHA-256 通过后输出 staged <新版本>
 *   ashdesk_update apply (--manifest URL | --staged STAGE_DIR) [--install-dir DIR] [--wait-pid PID] [--relaunch] [--dry-run]
 *       验清单签名 → 安装包下载或复制到受保护的 DIR.new.zip 并二次核对大小和 SHA-256 → 解压到 DIR.new
 *       → 等待界面退出并确认无会话/无非服务进程后停服务 → DIR 改名 DIR.old、DIR.new 改名 DIR → 新版自检、起服务、刷新卸载版本号
 *       → 可选降权拉起新版界面；哪步失败就换回旧目录。--dry-run 解压完就停
 *   ashdesk_update rollback [--install-dir DIR]
 *       把 DIR.old（上次更新前的版本）换回 DIR
 * 选项：--service NAME 要停、起的服务（默认 AshDeskSvc，没装就跳过）；--log FILE（默认 %ProgramData%\AshDesk\update.log）。
 * 不给 --install-dir 时取本程序所在 bin 目录的上一级。退出码：0 成功，1 失败/拦截，2 用法不对，3 签名/格式/校验不通过 */
#include "upd_core.h"
#include "update_pubkey.h"
#include "ashdesk_version.h"
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <winver.h>
#include <fcntl.h>
#include <io.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* 主机在有客户端会话期间持有的全局互斥量（主机崩溃时系统自动释放）。名字是和引擎的约定，见 docs/核心接口.md */
#define SESSION_MARK L"Global\\AshDeskSessionActive"
#define DIR_MAX (MAX_PATH - 40)            /* 安装目录路径上限：后面还要接 .new\bin\adrd_host.exe */

enum { RC_OK = 0, RC_ERR = 1, RC_USAGE = 2, RC_VERIFY = 3 };

typedef enum { CMD_CHECK, CMD_STAGE, CMD_APPLY, CMD_ROLLBACK } command;

typedef struct {
    command cmd;
    const wchar_t *manifest, *staged, *out_dir, *dir, *service, *log;
    DWORD wait_pid;
    int dry_run, relaunch;
} options;

/* 安装目录 DIR 和它旁边的 DIR.new（新版解压处）、DIR.old（上一版）、DIR.new.zip（下载或复制复验的安装包）：同一个卷，改名即换 */
typedef struct {
    wchar_t dir[MAX_PATH], next[MAX_PATH], old[MAX_PATH], zip[MAX_PATH];
} paths;

typedef enum { SVC_ABSENT, SVC_IDLE, SVC_STOPPED } svc_was;   /* 服务没装 / 装了没在跑 / 本程序停掉的 */

typedef struct {
    uint64_t total;
    int last_pct;
    ULONGLONG last_tick;
} progress_ctx;

static wchar_t g_log[MAX_PATH], g_sys[MAX_PATH];

static const uint8_t *active_pubkey(void) {
#ifdef UPD_USE_TEST_PUBKEY
    static const uint8_t test_pub[32] = {0xd7, 0xd3, 0x74, 0xc6, 0x3a, 0xca, 0xe0, 0xfa, 0x66, 0x61, 0x1a, 0xc6, 0xe4, 0xe9, 0x50, 0x97,
                                         0x34, 0x1a, 0x31, 0xff, 0x63, 0xed, 0x40, 0x52, 0x9c, 0x6f, 0x68, 0x6c, 0x12, 0x96, 0x81, 0x9c};
    return test_pub;
#else
    return UPD_PUBKEY;
#endif
}

static int cmd_check(const options *o, const paths *p);
static int cmd_stage(const options *o, const paths *p);
static int cmd_apply(const options *o, const paths *p);
static int cmd_rollback(const options *o, const paths *p);
static int parse_args(int argc, wchar_t **argv, options *o);
static void usage(void);
static void open_log(const wchar_t *given);
static int install_paths(const wchar_t *given, paths *p);
static int fetch_manifest_raw(const wchar_t *url, upd_manifest *m, uint8_t raw_text[UPD_MANIFEST_MAX], size_t *raw_len,
                              uint8_t raw_sig[UPD_SIG_LEN]);
static int load_staged_manifest(const wchar_t *stage_dir, upd_manifest *m, wchar_t stage_zip[MAX_PATH]);
static int download(const upd_manifest *m, const wchar_t *zip);
static int download_resumable(const upd_manifest *m, const wchar_t *final_zip, const wchar_t *part_path,
                              const wchar_t *meta_path, progress_ctx *prog);
static int copy_to_protected(const wchar_t *src, const wchar_t *dst);
static int crack_url(const wchar_t *url, URL_COMPONENTS *u, wchar_t host[256]);
static HINTERNET open_http_session(void);
static int http_get(const wchar_t *url, uint8_t *buf, uint64_t cap, uint64_t *got);
static int extract(const paths *p);
static int carry_over(const wchar_t *from, const wchar_t *to);
static int swap_in(const paths *p, const wchar_t *svc, int wait_children);
static void swap_back(const paths *p, const wchar_t *svc, svc_was was);
static int swap_dirs(const wchar_t *dir, const wchar_t *aside, const wchar_t *from);
static int quiesce(const wchar_t *dir, const wchar_t *svc, int wait_children, svc_was *was);
static int wait_pid_exit(DWORD pid, DWORD timeout_ms);
static int session_active(void);
static DWORD service_pid(const wchar_t *name);
static int running_from_ex(const wchar_t *dir, DWORD skip_pid, const wchar_t *only_exe);
static int service_stop(const wchar_t *name, svc_was *was);
static int service_resume(const wchar_t *name, svc_was was);
static int healthy(const wchar_t *dir);
static int exe_version(const wchar_t *dir, upd_version *v);
static void sync_uninstall_version(const wchar_t *dir, const char *ver_u8);
static void relaunch_ui(const wchar_t *dir);
static int ensure_dir_tree(const wchar_t *dir);
static int write_exact_file(const wchar_t *path, const void *data, size_t len);
static int read_file_cap(const wchar_t *path, void *buf, size_t cap, size_t *got);
static int remove_leftovers(const paths *p);
static int remove_tree(const wchar_t *dir);
static int rename_dir(const wchar_t *from, const wchar_t *to);
static void logmsg(const char *fmt, ...);
static int fail(const char *what, const wchar_t *path);
static const char *u8(const wchar_t *w);

int main(void) {
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    static wchar_t out_dir_abs[MAX_PATH], staged_abs[MAX_PATH];
    options o;
    paths p;
    UINT n;
    SetConsoleOutputCP(CP_UTF8);
    if (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) != FILE_TYPE_CHAR) (void)_setmode(_fileno(stdout), _O_BINARY);
    /* 子进程继承这个模式：坏掉的新版自检时缺 DLL / 映像损坏只返回错误码，不在桌面弹系统错误框卡住等人点 */
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    if (!argv || !parse_args(argc, argv, &o)) {
        usage();
        return 2;
    }
    open_log(o.log);
    if (!install_paths(o.dir, &p)) return 1;
    if (o.out_dir) {
        DWORD len = GetFullPathNameW(o.out_dir, MAX_PATH, out_dir_abs, NULL);
        if (!len || len >= MAX_PATH) out_dir_abs[0] = 0;
        o.out_dir = out_dir_abs;
    }
    if (o.staged) {
        DWORD len = GetFullPathNameW(o.staged, MAX_PATH, staged_abs, NULL);
        if (!len || len >= MAX_PATH) staged_abs[0] = 0;
        o.staged = staged_abs;
    }
    /* 进程的当前目录在安装目录里时整个目录改不了名：挪到系统目录（tar 也从这里找） */
    n = GetSystemDirectoryW(g_sys, MAX_PATH - 16);
    if (!n || n >= MAX_PATH - 16 || !SetCurrentDirectoryW(g_sys)) {
        fail("进入", L"系统目录");
        return 1;
    }
    switch (o.cmd) {
    case CMD_CHECK: return cmd_check(&o, &p);
    case CMD_STAGE: return cmd_stage(&o, &p);
    case CMD_APPLY: return cmd_apply(&o, &p);
    default: return cmd_rollback(&o, &p);
    }
}

static int cmd_check(const options *o, const paths *p) {
    static uint8_t raw_text[UPD_MANIFEST_MAX], raw_sig[UPD_SIG_LEN];
    size_t raw_len = 0;
    upd_version have;
    upd_manifest m;
    char now[UPD_VERSION_STR], next[UPD_VERSION_STR], min_s[UPD_VERSION_STR];
    const char *err;
    int rc;
    if (!exe_version(p->dir, &have)) return RC_ERR;
    if ((rc = fetch_manifest_raw(o->manifest, &m, raw_text, &raw_len, raw_sig)) != RC_OK) return rc;
    upd_version_str(&have, now);
    upd_version_str(&m.version, next);
    if (upd_version_cmp(&m.version, &have) <= 0) {
        printf("latest %s\n", now);
    } else if (m.has_min && upd_version_cmp(&have, &m.min_version) < 0) {
        upd_version_str(&m.min_version, min_s);
        printf("unsupported %s %s %s\n", next, now, min_s);
    } else if ((err = upd_manifest_allows(&m, &have)) != NULL) {
        logmsg("有新版 %s，但%s", next, err);
        return RC_ERR;
    } else {
        printf("available %s %s\n", next, now);
    }
    fflush(stdout);
    return RC_OK;
}

static void stage_clean(const wchar_t *man, const wchar_t *sig, const wchar_t *zip, const wchar_t *part,
                        const wchar_t *meta) {
    DeleteFileW(meta);
    DeleteFileW(part);
    DeleteFileW(zip);
    DeleteFileW(sig);
    DeleteFileW(man);
}

static int stage_cache_hit(const wchar_t *stage_man, const wchar_t *stage_sig, const wchar_t *stage_zip, const upd_manifest *want) {
    static uint8_t text[UPD_MANIFEST_MAX], sig[UPD_SIG_LEN];
    size_t tlen = 0, slen = 0;
    upd_manifest cached;
    if (!read_file_cap(stage_man, text, sizeof text, &tlen) || !read_file_cap(stage_sig, sig, sizeof sig, &slen)) return 0;
    if (slen != UPD_SIG_LEN || !upd_signature_ok(active_pubkey(), text, tlen, sig)) return 0;
    if (upd_manifest_parse((const char *)text, tlen, &cached) != NULL) return 0;
    if (upd_version_cmp(&cached.version, &want->version) != 0 || cached.size != want->size ||
        memcmp(cached.sha256, want->sha256, sizeof want->sha256) != 0)
        return 0;
    return upd_package_ok(stage_zip, want) == NULL;
}

static int cmd_stage(const options *o, const paths *p) {
    static uint8_t raw_text[UPD_MANIFEST_MAX], raw_sig[UPD_SIG_LEN];
    size_t raw_len = 0;
    wchar_t out_dir[MAX_PATH], stage_man[MAX_PATH], stage_sig[MAX_PATH], stage_zip[MAX_PATH], stage_part[MAX_PATH],
        stage_meta[MAX_PATH];
    upd_version have;
    upd_manifest m;
    char now[UPD_VERSION_STR], next[UPD_VERSION_STR];
    const char *err;
    progress_ctx prog;
    DWORD n;
    int rc;

    n = GetFullPathNameW(o->out_dir, MAX_PATH, out_dir, NULL);
    while (n && n < MAX_PATH && out_dir[n - 1] == L'\\') out_dir[--n] = 0;
    if (!n || n >= MAX_PATH - 28) {
        logmsg("暂存目录路径不对或过长");
        return RC_ERR;
    }
    swprintf(stage_man, MAX_PATH, L"%ls\\manifest.json", out_dir);
    swprintf(stage_sig, MAX_PATH, L"%ls\\manifest.json.sig", out_dir);
    swprintf(stage_zip, MAX_PATH, L"%ls\\package.zip", out_dir);
    swprintf(stage_part, MAX_PATH, L"%ls\\package.zip.part", out_dir);
    swprintf(stage_meta, MAX_PATH, L"%ls\\package.zip.part.meta", out_dir);

    if (!exe_version(p->dir, &have)) return RC_ERR;
    rc = fetch_manifest_raw(o->manifest, &m, raw_text, &raw_len, raw_sig);
    if (rc == RC_VERIFY) {
        stage_clean(stage_man, stage_sig, stage_zip, stage_part, stage_meta);
        return RC_VERIFY;
    }
    if (rc != RC_OK) return rc;

    upd_version_str(&have, now);
    upd_version_str(&m.version, next);
    if ((err = upd_manifest_allows(&m, &have)) != NULL) {
        logmsg("不暂存（已装 %s，清单 %s）：%s", now, next, err);
        return RC_ERR;
    }
    if (!ensure_dir_tree(out_dir)) return RC_ERR;

    if (stage_cache_hit(stage_man, stage_sig, stage_zip, &m)) {
        DeleteFileW(stage_part);
        DeleteFileW(stage_meta);
        logmsg("命中已暂存的 %s 安装包，跳过重复下载", next);
        printf("progress 100 %llu %llu\nstaged %s\n", (unsigned long long)m.size, (unsigned long long)m.size, next);
        fflush(stdout);
        return RC_OK;
    }

    DeleteFileW(stage_zip);
    prog.total = m.size;
    prog.last_pct = 0;
    prog.last_tick = GetTickCount64();
    rc = download_resumable(&m, stage_zip, stage_part, stage_meta, &prog);
    if (rc == RC_VERIFY) {
        stage_clean(stage_man, stage_sig, stage_zip, stage_part, stage_meta);
        return RC_VERIFY;
    }
    if (rc != RC_OK) return rc;

    if (!write_exact_file(stage_man, raw_text, raw_len) || !write_exact_file(stage_sig, raw_sig, UPD_SIG_LEN) ||
        !MoveFileExW(stage_part, stage_zip, MOVEFILE_REPLACE_EXISTING)) {
        fail("写入暂存文件", stage_zip);
        DeleteFileW(stage_part);
        DeleteFileW(stage_meta);
        return RC_ERR;
    }
    DeleteFileW(stage_meta);
    if (prog.last_pct < 100) printf("progress 100 %llu %llu\n", (unsigned long long)m.size, (unsigned long long)m.size);
    printf("staged %s\n", next);
    fflush(stdout);
    logmsg("已暂存 %s（%llu 字节）到 %s", next, (unsigned long long)m.size, u8(out_dir));
    return RC_OK;
}

static int cmd_apply(const options *o, const paths *p) {
    static uint8_t raw_text[UPD_MANIFEST_MAX], raw_sig[UPD_SIG_LEN];
    size_t raw_len = 0;
    wchar_t stage_zip[MAX_PATH];
    upd_version have, got;
    upd_manifest m;
    char now[UPD_VERSION_STR], next[UPD_VERSION_STR];
    const char *err;
    int rc;

    if (!exe_version(p->dir, &have)) return RC_ERR;
    rc = o->staged ? load_staged_manifest(o->staged, &m, stage_zip)
                   : fetch_manifest_raw(o->manifest, &m, raw_text, &raw_len, raw_sig);
    if (rc != RC_OK) return rc;
    upd_version_str(&have, now);
    upd_version_str(&m.version, next);
    if ((err = upd_manifest_allows(&m, &have)) != NULL) {
        logmsg("不更新（已装 %s，清单 %s）：%s", now, next, err);
        return RC_ERR;
    }
    logmsg("%s：%s → %s", u8(p->dir), now, next);
    if (!remove_leftovers(p)) return RC_ERR;
    if (o->staged) {
        if (!copy_to_protected(stage_zip, p->zip)) {
            DeleteFileW(p->zip);
            return RC_ERR;
        }
        if ((err = upd_package_ok(p->zip, &m)) != NULL) {
            logmsg("暂存包复制到受保护目录后复验失败（疑似 TOCTOU 篡改）：%s", err);
            DeleteFileW(p->zip);
            return RC_VERIFY;
        }
    } else {
        rc = download(&m, p->zip);
        if (rc != RC_OK) return rc;
    }
    if (!extract(p)) {
        DeleteFileW(p->zip);
        remove_tree(p->next);
        return RC_ERR;
    }
    DeleteFileW(p->zip);
    if (!exe_version(p->next, &got)) {
        remove_tree(p->next);
        return RC_ERR;
    }
    if (upd_version_cmp(&got, &m.version)) {
        logmsg("安装包里的程序版本不是清单写的 %s", next);
        remove_tree(p->next);
        return RC_VERIFY;
    }
    if (!carry_over(p->dir, p->next)) {
        remove_tree(p->next);
        return RC_ERR;
    }
    if (o->dry_run) {
        logmsg("演练：新版已解压到 %s，安装目录没动", u8(p->next));
        return RC_OK;
    }
    if (o->wait_pid && !wait_pid_exit(o->wait_pid, 15000)) {
        if (o->relaunch && !running_from_ex(p->dir, 0, L"ashdesk.exe")) relaunch_ui(p->dir);
        return RC_ERR;
    }
    if (!swap_in(p, o->service, o->wait_pid != 0)) {
        if (o->relaunch && !running_from_ex(p->dir, 0, L"ashdesk.exe")) relaunch_ui(p->dir);
        return RC_ERR;
    }
    sync_uninstall_version(p->dir, next);
    logmsg("已更新到 %s；上一版留在 %s（rollback 可换回），下次更新时删除", next, u8(p->old));
    if (o->relaunch) relaunch_ui(p->dir);
    return RC_OK;
}

static int cmd_rollback(const options *o, const paths *p) {
    upd_version v;
    char ver[UPD_VERSION_STR];
    svc_was was;
    int ok;
    if (GetFileAttributesW(p->old) == INVALID_FILE_ATTRIBUTES) {
        logmsg("没有可换回的上一版：%s 不存在", u8(p->old));
        return RC_ERR;
    }
    if (!exe_version(p->old, &v)) return RC_ERR;
    upd_version_str(&v, ver);
    if (!remove_tree(p->next)) {
        fail("删除", p->next);
        return RC_ERR;
    }
    if (!quiesce(p->dir, o->service, 0, &was)) return RC_ERR;
    /* 上次换回时第二次改名失败会留下没有 DIR 的状态：这时直接把 DIR.old 改回来 */
    ok = GetFileAttributesW(p->dir) == INVALID_FILE_ATTRIBUTES ? rename_dir(p->old, p->dir) : swap_dirs(p->dir, p->next, p->old);
    ok = service_resume(o->service, was) && ok;
    if (ok) {
        sync_uninstall_version(p->dir, ver);
        logmsg("已换回 %s；换下来的版本在 %s", ver, u8(p->next));
    }
    return ok ? RC_OK : RC_ERR;
}

static int parse_pid(const wchar_t *s, DWORD *out) {
    wchar_t *end = NULL;
    unsigned long v;
    if (!s || s[0] < L'0' || s[0] > L'9') return 0;
    v = wcstoul(s, &end, 10);
    if (!end || *end != 0 || v == 0 || v > 0xFFFFFFFFul) return 0;
    *out = (DWORD)v;
    return 1;
}

static int parse_args(int argc, wchar_t **argv, options *o) {
    memset(o, 0, sizeof *o);
    o->service = L"AshDeskSvc";
    if (argc < 2) return 0;
    if (!wcscmp(argv[1], L"check")) o->cmd = CMD_CHECK;
    else if (!wcscmp(argv[1], L"stage")) o->cmd = CMD_STAGE;
    else if (!wcscmp(argv[1], L"apply")) o->cmd = CMD_APPLY;
    else if (!wcscmp(argv[1], L"rollback")) o->cmd = CMD_ROLLBACK;
    else return 0;
    for (int i = 2; i < argc; ++i) {
        const wchar_t *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!wcscmp(a, L"--dry-run")) {
            o->dry_run = 1;
            continue;
        }
        if (!wcscmp(a, L"--relaunch")) {
            o->relaunch = 1;
            continue;
        }
        if (!v) return 0;
        if (!wcscmp(a, L"--manifest")) o->manifest = v;
        else if (!wcscmp(a, L"--staged")) o->staged = v;
        else if (!wcscmp(a, L"--out-dir")) o->out_dir = v;
        else if (!wcscmp(a, L"--install-dir")) o->dir = v;
        else if (!wcscmp(a, L"--service")) o->service = v;
        else if (!wcscmp(a, L"--log")) o->log = v;
        else if (!wcscmp(a, L"--wait-pid")) {
            if (!parse_pid(v, &o->wait_pid)) return 0;
        } else {
            return 0;
        }
        ++i;
    }
    if (o->cmd == CMD_CHECK) return o->manifest && !o->staged && !o->out_dir && !o->dry_run && !o->relaunch && !o->wait_pid;
    if (o->cmd == CMD_STAGE) return o->manifest && o->out_dir && !o->staged && !o->dry_run && !o->relaunch && !o->wait_pid;
    if (o->cmd == CMD_APPLY) return (o->manifest != NULL) != (o->staged != NULL) && !o->out_dir;
    return !o->manifest && !o->staged && !o->out_dir && !o->dry_run && !o->relaunch && !o->wait_pid;
}

static void usage(void) {
    fputs("用法：ashdesk_update check --manifest URL [--install-dir DIR]\n"
          "      ashdesk_update stage --manifest URL --out-dir STAGE_DIR [--install-dir DIR]\n"
          "      ashdesk_update apply (--manifest URL | --staged STAGE_DIR) [--install-dir DIR] [--wait-pid PID] [--relaunch] [--dry-run]\n"
          "      ashdesk_update rollback [--install-dir DIR]\n"
          "选项：--service NAME  要停、起的服务（默认 AshDeskSvc，没装就跳过）\n"
          "      --log FILE      日志（默认 %ProgramData%\\AshDesk\\update.log）\n",
          stderr);
}

/* 日志文件：--log 给的路径，或 %ProgramData%\AshDesk\update.log；都放不了就只打到标准错误 */
static void open_log(const wchar_t *given) {
    DWORD n;
    if (given) {
        n = GetFullPathNameW(given, MAX_PATH, g_log, NULL);
        if (!n || n >= MAX_PATH) g_log[0] = 0;
        return;
    }
    n = GetEnvironmentVariableW(L"ProgramData", g_log, MAX_PATH);
    if (!n || n > MAX_PATH - 24) {
        g_log[0] = 0;
        return;
    }
    wcscat(g_log, L"\\AshDesk");
    CreateDirectoryW(g_log, NULL);
    wcscat(g_log, L"\\update.log");
}

/* 安装目录整理成不带结尾反斜杠的绝对路径；不给时本程序须在 DIR\bin 下 */
static int install_paths(const wchar_t *given, paths *p) {
    wchar_t *d = p->dir;
    DWORD n = given ? GetFullPathNameW(given, MAX_PATH, d, NULL) : GetModuleFileNameW(NULL, d, MAX_PATH);
    if (!given && n && n < MAX_PATH) {
        wchar_t *slash = wcsrchr(d, L'\\');
        if (slash) *slash = 0;
        slash = wcsrchr(d, L'\\');
        if (!slash || _wcsicmp(slash + 1, L"bin")) {
            logmsg("本程序不在安装目录的 bin 下：用 --install-dir 指定安装目录");
            return 0;
        }
        *slash = 0;
        n = (DWORD)wcslen(d);
    }
    while (n && n < MAX_PATH && d[n - 1] == L'\\') d[--n] = 0;
    if (!n || n > DIR_MAX || !wcschr(d, L'\\')) {
        logmsg("安装目录不对（不能是盘符根目录，路径不超过 %d 个字符）", DIR_MAX);
        return 0;
    }
    swprintf(p->next, MAX_PATH, L"%ls.new", d);
    swprintf(p->old, MAX_PATH, L"%ls.old", d);
    swprintf(p->zip, MAX_PATH, L"%ls.new.zip", d);
    return 1;
}

/* 下载清单和它的签名（清单网址后加 .sig），先验签名再解析 */
static int fetch_manifest_raw(const wchar_t *url, upd_manifest *m, uint8_t raw_text[UPD_MANIFEST_MAX], size_t *raw_len,
                              uint8_t raw_sig[UPD_SIG_LEN]) {
    wchar_t sig_url[UPD_URL_MAX + 8];
    uint64_t n = 0, ns = 0;
    const char *err;
    if (wcslen(url) >= UPD_URL_MAX) {
        logmsg("清单网址超过 %u 个字符", UPD_URL_MAX);
        return RC_ERR;
    }
    swprintf(sig_url, UPD_URL_MAX + 8, L"%ls.sig", url);
    if (!http_get(url, raw_text, UPD_MANIFEST_MAX, &n) ||
        !http_get(sig_url, raw_sig, UPD_SIG_LEN, &ns))
        return RC_ERR;
    *raw_len = (size_t)n;
    if (ns != UPD_SIG_LEN || !upd_signature_ok(active_pubkey(), raw_text, (size_t)n, raw_sig)) {
        logmsg("清单的签名不对：不是发布密钥签的，或清单被改过");
        return RC_VERIFY;
    }
    if ((err = upd_manifest_parse((const char *)raw_text, (size_t)n, m)) != NULL) {
        logmsg("清单格式不对：%s", err);
        return RC_VERIFY;
    }
    return RC_OK;
}

static int load_staged_manifest(const wchar_t *stage_dir, upd_manifest *m, wchar_t stage_zip[MAX_PATH]) {
    static uint8_t raw_text[UPD_MANIFEST_MAX], raw_sig[UPD_SIG_LEN];
    size_t raw_len = 0, sig_len = 0;
    wchar_t dir[MAX_PATH], stage_man[MAX_PATH], stage_sig[MAX_PATH];
    DWORD n = GetFullPathNameW(stage_dir, MAX_PATH, dir, NULL);
    const char *err;
    while (n && n < MAX_PATH && dir[n - 1] == L'\\') dir[--n] = 0;
    if (!n || n >= MAX_PATH - 24) {
        logmsg("暂存目录路径不对或过长");
        return RC_ERR;
    }
    swprintf(stage_man, MAX_PATH, L"%ls\\manifest.json", dir);
    swprintf(stage_sig, MAX_PATH, L"%ls\\manifest.json.sig", dir);
    swprintf(stage_zip, MAX_PATH, L"%ls\\package.zip", dir);
    if (!read_file_cap(stage_man, raw_text, sizeof raw_text, &raw_len) ||
        !read_file_cap(stage_sig, raw_sig, sizeof raw_sig, &sig_len))
        return RC_ERR;
    if (sig_len != UPD_SIG_LEN || !upd_signature_ok(active_pubkey(), raw_text, raw_len, raw_sig)) {
        logmsg("暂存清单的签名不对：不是发布密钥签的，或清单被改过");
        return RC_VERIFY;
    }
    if ((err = upd_manifest_parse((const char *)raw_text, raw_len, m)) != NULL) {
        logmsg("暂存清单格式不对：%s", err);
        return RC_VERIFY;
    }
    return RC_OK;
}

static int copy_to_protected(const wchar_t *src, const wchar_t *dst) {
    static uint8_t buf[1 << 16];
    HANDLE in = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    HANDLE out = INVALID_HANDLE_VALUE;
    DWORD nr = 0, nw = 0;
    int ok = 1;
    if (in == INVALID_HANDLE_VALUE) return fail("打开", src);
    out = CreateFileW(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE) {
        fail("创建", dst);
        CloseHandle(in);
        return 0;
    }
    while (ok && (ok = ReadFile(in, buf, sizeof buf, &nr, NULL)) != 0 && nr) {
        ok = WriteFile(out, buf, nr, &nw, NULL) && nw == nr;
        if (!ok) fail("写入", dst);
    }
    if (!ok && GetLastError() != 0) fail("复制", src);
    CloseHandle(out);
    CloseHandle(in);
    return ok;
}

static int query_http_header_ascii(HINTERNET r, DWORD info_level, char *out, size_t cap) {
    wchar_t wbuf[512];
    DWORD wbytes = sizeof wbuf;
    int len;
    const wchar_t *start, *end;
    if (!out || !cap) return 0;
    out[0] = 0;
    if (!WinHttpQueryHeaders(r, info_level, WINHTTP_HEADER_NAME_BY_INDEX, wbuf, &wbytes, WINHTTP_NO_HEADER_INDEX)) return 0;
    wbytes /= (DWORD)sizeof(wchar_t);
    if (wbytes >= ARRAYSIZE(wbuf)) return 0;
    wbuf[wbytes] = 0;
    start = wbuf;
    while (*start == L' ' || *start == L'\t') ++start;
    end = start + wcslen(start);
    while (end > start && (end[-1] == L' ' || end[-1] == L'\t')) --end;
    if (end == start) return 0;
    len = WideCharToMultiByte(CP_UTF8, 0, start, (int)(end - start), out, (int)cap - 1, NULL, NULL);
    if (len <= 0 || (size_t)len >= cap) {
        out[0] = 0;
        return 0;
    }
    out[len] = 0;
    return 1;
}

static int parse_content_length_hdr(const char *s, uint64_t *out) {
    uint64_t v = 0;
    size_t n = 0;
    if (!s || s[0] < '0' || s[0] > '9') return 0;
    while (s[n] >= '0' && s[n] <= '9') {
        const uint64_t d = (uint64_t)(s[n] - '0');
        if (v > (UINT64_MAX - d) / 10ull) return 0;
        v = v * 10ull + d;
        ++n;
    }
    if (s[n] != '\0') return 0;
    *out = v;
    return 1;
}

static void emit_progress_val(progress_ctx *prog, uint64_t got, int force) {
    int pct;
    ULONGLONG now_t;
    if (!prog) return;
    pct = prog->total ? (int)((got * 100ull) / prog->total) : 100;
    if (pct > 100) pct = 100;
    now_t = GetTickCount64();
    if (force || pct > prog->last_pct || now_t - prog->last_tick >= 100) {
        prog->last_pct = pct;
        prog->last_tick = now_t;
        printf("progress %d %llu %llu\n", pct, (unsigned long long)got, (unsigned long long)prog->total);
        fflush(stdout);
    }
}

static int download_resumable(const upd_manifest *m, const wchar_t *final_zip, const wchar_t *part_path,
                              const wchar_t *meta_path, progress_ctx *prog) {
    enum { MAX_STALLS = 4, MAX_CHUNKS = 256 };
    static const DWORD BACKOFF_MS[MAX_STALLS] = {200, 500, 1000, 1000};
    static uint8_t chunk[1 << 16];
    wchar_t url[UPD_URL_MAX];
    URL_COMPONENTS u;
    wchar_t host[256];
    upd_part_meta meta;
    uint64_t offset;
    int stalls = 0, chunks = 0, did_416_reset = 0, restarts = 0;
    const char *err;

    MultiByteToWideChar(CP_UTF8, 0, m->url, -1, url, (int)UPD_URL_MAX);
    if (!crack_url(url, &u, host)) return RC_ERR;

    offset = upd_part_resume_offset(part_path, meta_path, m, &meta);
    if (offset == m->size) {
        if ((err = upd_package_ok(part_path, m)) != NULL) {
            logmsg("已暂存的分片包校验失败：%s", err);
            DeleteFileW(part_path);
            DeleteFileW(meta_path);
            DeleteFileW(final_zip);
            return RC_VERIFY;
        }
        emit_progress_val(prog, m->size, 1);
        return RC_OK;
    }

    if (prog) {
        emit_progress_val(prog, offset, 1);
    }

    while (offset < m->size && chunks < MAX_CHUNKS) {
        HINTERNET s = NULL, c = NULL, r = NULL;
        DWORD status = 0, slen = sizeof status, redir;
        wchar_t req_hdrs[UPD_ETAG_MAX + 96];
        DWORD req_hdr_len = 0;
        int ok;

        ++chunks;
        redir = u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP
                                                 : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        req_hdrs[0] = 0;
        if (offset > 0) {
            int hl = swprintf(req_hdrs, ARRAYSIZE(req_hdrs), L"Range: bytes=%llu-\r\n", (unsigned long long)offset);
            if (hl > 0 && (size_t)hl < ARRAYSIZE(req_hdrs)) {
                const char *if_range = NULL;
                if (meta.etag[0] && !((meta.etag[0] == 'W' || meta.etag[0] == 'w') && meta.etag[1] == '/'))
                    if_range = meta.etag;
                else if (meta.last_modified[0])
                    if_range = meta.last_modified;
                if (if_range) {
                    wchar_t wval[UPD_ETAG_MAX];
                    if (MultiByteToWideChar(CP_UTF8, 0, if_range, -1, wval, (int)ARRAYSIZE(wval)) > 0) {
                        int hl2 = swprintf(req_hdrs + hl, ARRAYSIZE(req_hdrs) - (size_t)hl, L"If-Range: %ls\r\n", wval);
                        if (hl2 > 0) hl += hl2;
                    }
                }
                req_hdr_len = (DWORD)hl;
            }
        }

        ok = (s = open_http_session()) != NULL &&
             WinHttpSetTimeouts(s, 10000, 10000, 30000, 30000) &&
             (c = WinHttpConnect(s, host, u.nPort, 0)) != NULL &&
             (r = WinHttpOpenRequest(c, L"GET", u.lpszUrlPath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                     u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)) != NULL &&
             WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof redir) &&
             WinHttpSendRequest(r, req_hdr_len ? req_hdrs : WINHTTP_NO_ADDITIONAL_HEADERS, req_hdr_len,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
             WinHttpReceiveResponse(r, NULL) &&
             WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                 &status, &slen, WINHTTP_NO_HEADER_INDEX);

        if (!ok) {
            fail("下载", url);
            if (r) WinHttpCloseHandle(r);
            if (c) WinHttpCloseHandle(c);
            if (s) WinHttpCloseHandle(s);
            if (offset == 0) {
                DeleteFileW(part_path);
                DeleteFileW(meta_path);
            }
            if (stalls >= MAX_STALLS) return RC_ERR;
            Sleep(BACKOFF_MS[stalls++]);
            continue;
        }

        if (status == 206) {
            char cr_hdr[128], etag_hdr[UPD_ETAG_MAX], lastmod_hdr[UPD_LASTMOD_MAX], cl_hdr[64];
            int has_cr, has_etag, has_lastmod, has_cl, compat = 1;
            uint64_t range_end = 0, cl_val = 0, expected_span = 0, chunk_got = 0, got = offset;
            HANDLE f = INVALID_HANDLE_VALUE;
            LARGE_INTEGER li;
            int read_err = 0;

            if (offset == 0) {
                logmsg("下载 %s 失败：未请求 Range 却收到 HTTP 206", u8(url));
                WinHttpCloseHandle(r);
                WinHttpCloseHandle(c);
                WinHttpCloseHandle(s);
                DeleteFileW(part_path);
                DeleteFileW(meta_path);
                return RC_ERR;
            }

            has_cr = query_http_header_ascii(r, WINHTTP_QUERY_CONTENT_RANGE, cr_hdr, sizeof cr_hdr);
            has_etag = query_http_header_ascii(r, WINHTTP_QUERY_ETAG, etag_hdr, sizeof etag_hdr);
            has_lastmod = query_http_header_ascii(r, WINHTTP_QUERY_LAST_MODIFIED, lastmod_hdr, sizeof lastmod_hdr);
            has_cl = query_http_header_ascii(r, WINHTTP_QUERY_CONTENT_LENGTH, cl_hdr, sizeof cl_hdr);

            if (!has_cr || !upd_parse_content_range(cr_hdr, offset, m->size, &range_end)) compat = 0;
            if (compat && !upd_etag_compatible(meta.etag, has_etag ? etag_hdr : "")) compat = 0;
            if (compat && !meta.etag[0] && meta.last_modified[0] &&
                (!has_lastmod || strcmp(meta.last_modified, lastmod_hdr) != 0))
                compat = 0;
            if (compat && has_cl && (!parse_content_length_hdr(cl_hdr, &cl_val) || cl_val != (range_end - offset + 1ull)))
                compat = 0;

            if (!compat) {
                logmsg("断点续传响应校验不兼容（HTTP 206），从头重新下载");
                WinHttpCloseHandle(r);
                WinHttpCloseHandle(c);
                WinHttpCloseHandle(s);
                DeleteFileW(part_path);
                DeleteFileW(meta_path);
                memset(&meta, 0, sizeof meta);
                offset = 0;
                if (prog) prog->last_pct = 0;
                if (++restarts > MAX_STALLS) return RC_ERR;
                continue;
            }

            f = CreateFileW(part_path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            li.QuadPart = (LONGLONG)offset;
            if (f == INVALID_HANDLE_VALUE || !SetFilePointerEx(f, li, NULL, FILE_BEGIN) || !SetEndOfFile(f)) {
                if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
                WinHttpCloseHandle(r);
                WinHttpCloseHandle(c);
                WinHttpCloseHandle(s);
                DeleteFileW(part_path);
                DeleteFileW(meta_path);
                memset(&meta, 0, sizeof meta);
                offset = 0;
                if (prog) prog->last_pct = 0;
                if (++restarts > MAX_STALLS) return RC_ERR;
                continue;
            }

            expected_span = range_end - offset + 1ull;
            while (1) {
                DWORD n = 0, written = 0;
                if (!WinHttpReadData(r, chunk, sizeof chunk, &n)) {
                    (void)fail("接收", url);
                    read_err = 1;
                    break;
                }
                if (!n) break;
                if ((uint64_t)n > expected_span - chunk_got || (uint64_t)n > m->size - got) {
                    logmsg("%s 返回了超出范围的字节数", u8(url));
                    FlushFileBuffers(f);
                    CloseHandle(f);
                    WinHttpCloseHandle(r);
                    WinHttpCloseHandle(c);
                    WinHttpCloseHandle(s);
                    DeleteFileW(part_path);
                    DeleteFileW(meta_path);
                    return RC_ERR;
                }
                if (!WriteFile(f, chunk, n, &written, NULL) || written != n) {
                    (void)fail("保存", url);
                    read_err = 1;
                    break;
                }
                chunk_got += n;
                got += n;
                emit_progress_val(prog, got, 0);
            }
            FlushFileBuffers(f);
            CloseHandle(f);
            WinHttpCloseHandle(r);
            WinHttpCloseHandle(c);
            WinHttpCloseHandle(s);

            if (got > offset) {
                offset = got;
                stalls = 0;
            } else if (read_err || chunk_got < expected_span) {
                if (stalls >= MAX_STALLS) return RC_ERR;
                Sleep(BACKOFF_MS[stalls++]);
            }
            continue;
        }

        if (status == 200) {
            char cl_hdr[64], etag_hdr[UPD_ETAG_MAX], lastmod_hdr[UPD_LASTMOD_MAX];
            int has_cl, has_etag, has_lastmod, read_err = 0;
            uint64_t cl_val = 0, got = 0;
            const uint64_t prev_offset = offset;
            upd_part_meta new_meta;
            HANDLE f;

            has_cl = query_http_header_ascii(r, WINHTTP_QUERY_CONTENT_LENGTH, cl_hdr, sizeof cl_hdr);
            if (has_cl && (!parse_content_length_hdr(cl_hdr, &cl_val) || cl_val != m->size)) {
                logmsg("%s 响应大小 %s 与清单 %llu 不符", u8(url), cl_hdr, (unsigned long long)m->size);
                WinHttpCloseHandle(r);
                WinHttpCloseHandle(c);
                WinHttpCloseHandle(s);
                DeleteFileW(part_path);
                DeleteFileW(meta_path);
                return RC_ERR;
            }

            has_etag = query_http_header_ascii(r, WINHTTP_QUERY_ETAG, etag_hdr, sizeof etag_hdr);
            has_lastmod = query_http_header_ascii(r, WINHTTP_QUERY_LAST_MODIFIED, lastmod_hdr, sizeof lastmod_hdr);
            memset(&new_meta, 0, sizeof new_meta);
            snprintf(new_meta.url, sizeof new_meta.url, "%s", m->url);
            new_meta.size = m->size;
            memcpy(new_meta.sha256, m->sha256, sizeof new_meta.sha256);
            if (has_etag) snprintf(new_meta.etag, sizeof new_meta.etag, "%s", etag_hdr);
            if (has_lastmod) snprintf(new_meta.last_modified, sizeof new_meta.last_modified, "%s", lastmod_hdr);

            f = CreateFileW(part_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (f == INVALID_HANDLE_VALUE) {
                (void)fail("创建", part_path);
                WinHttpCloseHandle(r);
                WinHttpCloseHandle(c);
                WinHttpCloseHandle(s);
                return RC_ERR;
            }
            (void)upd_part_meta_save(meta_path, &new_meta);
            meta = new_meta;
            offset = 0;
            if (prog && prev_offset > 0) prog->last_pct = 0;

            while (1) {
                DWORD n = 0, written = 0;
                if (!WinHttpReadData(r, chunk, sizeof chunk, &n)) {
                    (void)fail("接收", url);
                    read_err = 1;
                    break;
                }
                if (!n) break;
                if ((uint64_t)n > m->size - got) {
                    logmsg("%s 超过了预期的 %llu 字节", u8(url), (unsigned long long)m->size);
                    FlushFileBuffers(f);
                    CloseHandle(f);
                    WinHttpCloseHandle(r);
                    WinHttpCloseHandle(c);
                    WinHttpCloseHandle(s);
                    DeleteFileW(part_path);
                    DeleteFileW(meta_path);
                    return RC_ERR;
                }
                if (!WriteFile(f, chunk, n, &written, NULL) || written != n) {
                    (void)fail("保存", url);
                    read_err = 1;
                    break;
                }
                got += n;
                emit_progress_val(prog, got, 0);
            }
            FlushFileBuffers(f);
            CloseHandle(f);
            WinHttpCloseHandle(r);
            WinHttpCloseHandle(c);
            WinHttpCloseHandle(s);

            if (got == 0) {
                DeleteFileW(part_path);
                DeleteFileW(meta_path);
                memset(&meta, 0, sizeof meta);
                offset = 0;
                if (stalls >= MAX_STALLS) return RC_ERR;
                Sleep(BACKOFF_MS[stalls++]);
                continue;
            }
            offset = got;
            if (offset == m->size && !read_err) break;
            if (offset > prev_offset) {
                stalls = 0;
            } else {
                if (stalls >= MAX_STALLS) return RC_ERR;
                Sleep(BACKOFF_MS[stalls++]);
            }
            continue;
        }

        WinHttpCloseHandle(r);
        WinHttpCloseHandle(c);
        WinHttpCloseHandle(s);

        if (status == 416) {
            if (offset > 0 && !did_416_reset) {
                did_416_reset = 1;
                DeleteFileW(part_path);
                DeleteFileW(meta_path);
                memset(&meta, 0, sizeof meta);
                offset = 0;
                if (prog) prog->last_pct = 0;
                continue;
            }
            logmsg("下载 %s 失败：HTTP 416", u8(url));
            DeleteFileW(part_path);
            DeleteFileW(meta_path);
            return RC_ERR;
        }

        logmsg("下载 %s 失败：HTTP %lu", u8(url), status);
        if (offset == 0) {
            DeleteFileW(part_path);
            DeleteFileW(meta_path);
        }
        if (status >= 500 && status <= 599) {
            if (stalls >= MAX_STALLS) return RC_ERR;
            Sleep(BACKOFF_MS[stalls++]);
            continue;
        }
        return RC_ERR;
    }

    if (offset != m->size) {
        if (offset == 0) {
            DeleteFileW(part_path);
            DeleteFileW(meta_path);
        }
        return RC_ERR;
    }
    if ((err = upd_package_ok(part_path, m)) != NULL) {
        logmsg("下载的安装包不对：%s", err);
        DeleteFileW(part_path);
        DeleteFileW(meta_path);
        DeleteFileW(final_zip);
        return RC_VERIFY;
    }
    return RC_OK;
}

static int download(const upd_manifest *m, const wchar_t *zip) {
    wchar_t zip_part[MAX_PATH], zip_meta[MAX_PATH];
    int rc;
    if (swprintf(zip_part, MAX_PATH, L"%ls.part", zip) < 0 || swprintf(zip_meta, MAX_PATH, L"%ls.part.meta", zip) < 0) {
        logmsg("安装包临时路径过长");
        return RC_ERR;
    }
    rc = download_resumable(m, zip, zip_part, zip_meta, NULL);
    if (rc != RC_OK) return rc;
    if (!MoveFileExW(zip_part, zip, MOVEFILE_REPLACE_EXISTING)) {
        fail("写入安装包", zip);
        DeleteFileW(zip_part);
        DeleteFileW(zip_meta);
        return RC_ERR;
    }
    DeleteFileW(zip_meta);
    logmsg("已下载并核对安装包（%llu 字节）", (unsigned long long)m->size);
    return RC_OK;
}

/* 拆网址并核对协议：https，或本机（127.0.0.1 / localhost）的 http（测试用），拒收 userinfo */
static int crack_url(const wchar_t *url, URL_COMPONENTS *u, wchar_t host[256]) {
    memset(u, 0, sizeof *u);
    u->dwStructSize = sizeof *u;
    u->dwSchemeLength = u->dwHostNameLength = u->dwUserNameLength = u->dwPasswordLength =
        u->dwUrlPathLength = u->dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(url, 0, 0, u) || !u->dwHostNameLength || u->dwHostNameLength >= 256 ||
        u->dwUserNameLength || u->dwPasswordLength) {
        logmsg("网址不对：%s", u8(url));
        return 0;
    }
    wmemcpy(host, u->lpszHostName, u->dwHostNameLength);
    host[u->dwHostNameLength] = 0;
    if (u->nScheme == INTERNET_SCHEME_HTTPS ||
        (u->nScheme == INTERNET_SCHEME_HTTP && (!_wcsicmp(host, L"127.0.0.1") || !_wcsicmp(host, L"localhost"))))
        return 1;
#ifdef UPD_USE_TEST_PUBKEY
    /* WinHTTP 对 127.0.0.1/localhost 固定直连绕过代理；仅在测试构建且显式启用测试代理时放行 RFC 5737 测试地址 192.0.2.1 */
    if (u->nScheme == INTERNET_SCHEME_HTTP && !_wcsicmp(host, L"192.0.2.1") &&
        GetEnvironmentVariableW(L"ASHDESK_UPDATE_TEST_PROXY", NULL, 0) > 0u)
        return 1;
#endif
    logmsg("只接受 https 网址（http 只许 127.0.0.1 和 localhost）：%s", u8(url));
    return 0;
}

static HINTERNET open_http_session(void) {
    upd_http_proxy_cfg pcfg;
    const wchar_t *override_proxy = NULL;
#ifdef UPD_USE_TEST_PUBKEY
    wchar_t env_proxy[UPD_PROXY_MAX];
    const DWORD n = GetEnvironmentVariableW(L"ASHDESK_UPDATE_TEST_PROXY", env_proxy, UPD_PROXY_MAX);
    if (n >= UPD_PROXY_MAX) {
        logmsg("测试代理配置过长");
        return NULL;
    }
    if (n > 0u) override_proxy = env_proxy;
#endif
    if (!upd_http_proxy_select(override_proxy, &pcfg)) {
        logmsg("测试代理配置无效");
        return NULL;
    }
    return WinHttpOpen(L"AshDeskUpdate/" ASHDESK_VERSION_STRING,
                       pcfg.use_named_proxy ? WINHTTP_ACCESS_TYPE_NAMED_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                       pcfg.use_named_proxy ? pcfg.proxy : WINHTTP_NO_PROXY_NAME,
                       WINHTTP_NO_PROXY_BYPASS, 0);
}

/* GET，要 200；内容写进 buf；超过 cap 字节就放弃。禁用回环 HTTP 重定向与 HTTPS→HTTP 降级重定向 */
static int http_get(const wchar_t *url, uint8_t *buf, uint64_t cap, uint64_t *got) {
    static uint8_t chunk[1 << 16];
    URL_COMPONENTS u;
    wchar_t host[256];
    HINTERNET s = NULL, c = NULL, r = NULL;
    DWORD status = 0, len = sizeof status, n = 0, redir;
    int ok;
    *got = 0;
    if (!crack_url(url, &u, host)) return 0;
    redir = u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP
                                             : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    ok = (s = open_http_session()) != NULL &&
         WinHttpSetTimeouts(s, 10000, 10000, 30000, 30000) && (c = WinHttpConnect(s, host, u.nPort, 0)) != NULL &&
         (r = WinHttpOpenRequest(c, L"GET", u.lpszUrlPath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)) != NULL &&
         WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof redir) &&
         WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, NULL) &&
         WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len,
                             WINHTTP_NO_HEADER_INDEX);
    if (!ok) {
        fail("下载", url);
    } else if (status != 200) {
        logmsg("下载 %s 失败：HTTP %lu", u8(url), status);
        ok = 0;
    }
    while (ok) {
        if (!WinHttpReadData(r, chunk, sizeof chunk, &n)) {
            ok = fail("接收", url);
        } else if (!n) {
            break;
        } else if (n > cap - *got) {
            logmsg("%s 超过了预期的 %llu 字节", u8(url), (unsigned long long)cap);
            ok = 0;
        } else {
            memcpy(buf + (size_t)*got, chunk, n);
            *got += n;
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return ok;
}

/* 不开窗口跑一个子进程（输入输出都接空设备），等它退出，超时就结束它 */
static int run(const wchar_t *app, wchar_t *cmd, DWORD timeout_ms, DWORD *code) {
    SECURITY_ATTRIBUTES sa = {(DWORD)sizeof sa, NULL, TRUE};
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    int ok;
    memset(&si, 0, sizeof si);
    memset(&pi, 0, sizeof pi);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = si.hStdOutput = si.hStdError = nul;
    ok = nul != INVALID_HANDLE_VALUE && CreateProcessW(app, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    if (!ok) fail("启动", app);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) return 0;
    if (WaitForSingleObject(pi.hProcess, timeout_ms) == WAIT_OBJECT_0) {
        ok = GetExitCodeProcess(pi.hProcess, code);
    } else {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
        logmsg("%s 超过 %lu 秒没结束", u8(app), timeout_ms / 1000);
        ok = 0;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok;
}

/* 用系统自带的 tar（bsdtar，Windows 10 1803 起）解 ZIP；包里的文件都在 AshDesk-<版本>-win64\ 下，剥掉这一层。
 * bsdtar 默认拒绝绝对路径和带 .. 的条目，解不到 DIR.new 外面 */
static int extract(const paths *p) {
    wchar_t tar[MAX_PATH], cmd[3 * MAX_PATH];
    DWORD code = 0;
    swprintf(tar, MAX_PATH, L"%ls\\tar.exe", g_sys);
    swprintf(cmd, ARRAYSIZE(cmd), L"\"%ls\" -xf \"%ls\" --strip-components 1 -C \"%ls\"", tar, p->zip, p->next);
    if (!CreateDirectoryW(p->next, NULL)) return fail("创建", p->next);
    if (!run(tar, cmd, 600000, &code)) return 0;
    if (code) {
        logmsg("解压 %s 失败：tar 退出码 %lu", u8(p->zip), code);
        return 0;
    }
    return 1;
}

/* 旧目录里有、新包里没有的文件照搬进 DIR.new：install.ps1 下载的 OpenH264 DLL、主机写在 bin 里的 resume.bin、
 * 用户自己放的文件。不跟链接。新版删掉的文件也会被当成用户文件留下 */
static int carry_over(const wchar_t *from, const wchar_t *to) {
    wchar_t pattern[MAX_PATH], src[MAX_PATH], dst[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int ok = 1;
    if (swprintf(pattern, MAX_PATH, L"%ls\\*", from) < 0 || (h = FindFirstFileW(pattern, &fd)) == INVALID_HANDLE_VALUE) return fail("列出", from);
    do {
        const DWORD a = fd.dwFileAttributes;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..") || (a & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (swprintf(src, MAX_PATH, L"%ls\\%ls", from, fd.cFileName) < 0 || swprintf(dst, MAX_PATH, L"%ls\\%ls", to, fd.cFileName) < 0)
            ok = fail("拼接路径", fd.cFileName);
        else if (a & FILE_ATTRIBUTE_DIRECTORY)
            ok = (CreateDirectoryW(dst, NULL) || GetLastError() == ERROR_ALREADY_EXISTS) ? carry_over(src, dst) : fail("创建", dst);
        else if (GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES)
            continue;
        else if (CopyFileW(src, dst, TRUE))
            logmsg("保留 %s", u8(src));
        else
            ok = fail("复制", src);
    } while (ok && FindNextFileW(h, &fd));
    FindClose(h);
    return ok;
}

/* 停下 → 两次改名换上新版 → 自检、起服务；自检或服务没过就换回旧版 */
static int swap_in(const paths *p, const wchar_t *svc, int wait_children) {
    svc_was was;
    if (!quiesce(p->dir, svc, wait_children, &was)) return 0;
    if (!swap_dirs(p->dir, p->old, p->next)) {
        service_resume(svc, was);
        return 0;
    }
    if (healthy(p->dir) && service_resume(svc, was)) return 1;
    logmsg("新版没通过检查，换回旧版");
    swap_back(p, svc, was);
    return 0;
}

/* 停掉新版可能半起来的服务，DIR 挪回 DIR.new、DIR.old 换回 DIR，旧版服务照原样起 */
static void swap_back(const paths *p, const wchar_t *svc, svc_was was) {
    svc_was ignored;
    if (service_stop(svc, &ignored) && swap_dirs(p->dir, p->next, p->old)) {
        if (service_resume(svc, was)) logmsg("已换回旧版");
        return;
    }
    logmsg("回滚没完成：关掉占着安装目录的程序后运行 ashdesk_update rollback --install-dir \"%s\"", u8(p->dir));
}

/* 两次改名：dir 挪到 aside，from 改名为 dir；第二次失败就把第一次改回去，安装目录不会空着 */
static int swap_dirs(const wchar_t *dir, const wchar_t *aside, const wchar_t *from) {
    if (!rename_dir(dir, aside)) return 0;
    if (rename_dir(from, dir)) return 1;
    rename_dir(aside, dir);
    return 0;
}

static int wait_pid_exit(DWORD pid, DWORD timeout_ms) {
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    DWORD wr;
    if (!h) {
        if (GetLastError() == ERROR_INVALID_PARAMETER) return 1;   /* 已经退了 */
        return fail("等待进程", L"pid");
    }
    wr = WaitForSingleObject(h, timeout_ms);
    CloseHandle(h);
    if (wr == WAIT_OBJECT_0) return 1;
    logmsg("等待进程 %lu 退出超时（%lu ms）", (unsigned long)pid, (unsigned long)timeout_ms);
    return 0;
}

static DWORD service_pid(const wchar_t *name) {
    SC_HANDLE m = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    SC_HANDLE s = m ? OpenServiceW(m, name, SERVICE_QUERY_STATUS) : NULL;
    SERVICE_STATUS_PROCESS ssp;
    DWORD need = 0, pid = 0;
    if (s && QueryServiceStatusEx(s, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof ssp, &need) &&
        ssp.dwCurrentState != SERVICE_STOPPED)
        pid = ssp.dwProcessId;
    if (s) CloseServiceHandle(s);
    if (m) CloseServiceHandle(m);
    return pid;
}

/* 停服务之前先验会话与非服务进程（防计划任务无谓停启 AshDeskSvc）；停服务后再验全目录无残留 */
static int quiesce(const wchar_t *dir, const wchar_t *svc, int wait_children, svc_was *was) {
    DWORD spid;
    int busy;
    if (session_active()) {
        logmsg("有远程会话进行中，先不动安装目录");
        return 0;
    }
    spid = service_pid(svc);
    busy = running_from_ex(dir, spid, NULL);
    for (int i = 0; busy && wait_children && i < 20; ++i) {
        Sleep(100);
        busy = running_from_ex(dir, spid, NULL);
    }
    if (busy) return 0;
    if (session_active()) {
        logmsg("有远程会话进行中，先不动安装目录");
        return 0;
    }
    if (!service_stop(svc, was)) return 0;
    if (!running_from_ex(dir, 0, NULL)) return 1;
    service_resume(svc, *was);
    return 0;
}

/* 会话标记在：别的用户建的互斥量可能打不开（拒绝访问），但存在就算 */
static int session_active(void) {
    const wchar_t *name = SESSION_MARK;
#ifdef UPD_USE_TEST_PUBKEY
    wchar_t env_mark[128];
    const DWORD n = GetEnvironmentVariableW(L"ASHDESK_UPDATE_TEST_SESSION_MARK", env_mark, ARRAYSIZE(env_mark));
    if (n > 0u && n < ARRAYSIZE(env_mark)) name = env_mark;
#endif
    HANDLE mark = OpenMutexW(SYNCHRONIZE, FALSE, name);
    const DWORD e = GetLastError();
    if (mark) CloseHandle(mark);
    return mark || e != ERROR_FILE_NOT_FOUND;
}

/* 还有程序从安装目录里跑着（本程序及可选的 skip_pid 服务进程除外）；only_exe 非空时只看该文件名；列不出进程时按有算 */
static int running_from_ex(const wchar_t *dir, DWORD skip_pid, const wchar_t *only_exe) {
    PROCESSENTRY32W pe;
    const size_t n = wcslen(dir);
    int found = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        (void)fail("列出", L"进程");
        return 1;
    }
    pe.dwSize = sizeof pe;
    for (BOOL more = Process32FirstW(snap, &pe); more; more = Process32NextW(snap, &pe)) {
        wchar_t image[MAX_PATH];
        DWORD len = MAX_PATH;
        HANDLE h;
        if (pe.th32ProcessID == GetCurrentProcessId() || (skip_pid && pe.th32ProcessID == skip_pid)) continue;
        h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (!h) continue;
        if (QueryFullProcessImageNameW(h, 0, image, &len) && len > n && image[n] == L'\\' && !_wcsnicmp(image, dir, n)) {
            const wchar_t *base = wcsrchr(image, L'\\');
            if (!only_exe || (base && !_wcsicmp(base + 1, only_exe))) {
                logmsg("%s（进程 %lu）还在运行，先关掉它", u8(image), pe.th32ProcessID);
                found = 1;
            }
        }
        CloseHandle(h);
    }
    CloseHandle(snap);
    return found;
}

/* 等服务到 want 状态，最多 30 秒；等 RUNNING 时它停了就不再等 */
static int wait_state(SC_HANDLE s, DWORD want) {
    SERVICE_STATUS st;
    for (int i = 0; i < 300; ++i) {
        if (!QueryServiceStatus(s, &st)) return 0;
        if (st.dwCurrentState == want) return 1;
        if (want == SERVICE_RUNNING && st.dwCurrentState == SERVICE_STOPPED) return 0;
        Sleep(100);
    }
    return 0;
}

/* 服务在跑就停掉并等它停稳；没装这个服务就跳过 */
static int service_stop(const wchar_t *name, svc_was *was) {
    SERVICE_STATUS st;
    SC_HANDLE m = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT), s = NULL;
    int ok = 0;
    *was = SVC_ABSENT;
    if (m) s = OpenServiceW(m, name, SERVICE_QUERY_STATUS);
    if (m && !s && GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST) {
        ok = 1;
    } else if (s && QueryServiceStatus(s, &st)) {
        if (st.dwCurrentState == SERVICE_STOPPED) {
            *was = SVC_IDLE;
            ok = 1;
        } else {
            CloseServiceHandle(s);
            s = OpenServiceW(m, name, SERVICE_STOP | SERVICE_QUERY_STATUS);
            if (s && QueryServiceStatus(s, &st)) {
                *was = st.dwCurrentState == SERVICE_STOPPED ? SVC_IDLE : SVC_STOPPED;
                ok = *was == SVC_IDLE || ((ControlService(s, SERVICE_CONTROL_STOP, &st) || GetLastError() == ERROR_SERVICE_NOT_ACTIVE) &&
                                          wait_state(s, SERVICE_STOPPED));
            }
        }
    }
    if (!ok) fail("停服务", name);
    else if (*was == SVC_ABSENT) logmsg("没装服务 %s，不用停", u8(name));
    else if (*was == SVC_STOPPED) logmsg("已停服务 %s", u8(name));
    if (s) CloseServiceHandle(s);
    if (m) CloseServiceHandle(m);
    return ok;
}

/* 服务原来在跑才重新起；起来 3 秒后还在跑才算数（新版一起来就崩的情况） */
static int service_resume(const wchar_t *name, svc_was was) {
    SERVICE_STATUS st;
    SC_HANDLE m, s;
    int ok;
    if (was != SVC_STOPPED) return 1;
    m = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    s = m ? OpenServiceW(m, name, SERVICE_START | SERVICE_QUERY_STATUS) : NULL;
    ok = s && (StartServiceW(s, 0, NULL) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING) && wait_state(s, SERVICE_RUNNING);
    if (ok) {
        Sleep(3000);
        ok = QueryServiceStatus(s, &st) && st.dwCurrentState == SERVICE_RUNNING;
    }
    if (ok) logmsg("已起服务 %s", u8(name));
    else fail("起服务（或起来后又停了）", name);
    if (s) CloseServiceHandle(s);
    if (m) CloseServiceHandle(m);
    return ok;
}

/* 新版自检：adrd_host --list 能启动（导入的 DLL 齐全、能加载）并正常退出 */
static int healthy(const wchar_t *dir) {
    wchar_t exe[MAX_PATH], cmd[MAX_PATH + 16];
    DWORD code = 0;
    swprintf(exe, MAX_PATH, L"%ls\\bin\\adrd_host.exe", dir);
    swprintf(cmd, MAX_PATH + 16, L"\"%ls\" --list", exe);
    if (!run(exe, cmd, 30000, &code)) return 0;
    if (code) {
        logmsg("新版自检没过：adrd_host --list 退出码 0x%lX", code);
        return 0;
    }
    logmsg("新版自检通过");
    return 1;
}

/* 读单个 exe 版本资源的前三段 */
static int read_pe_version(const wchar_t *exe, upd_version *v) {
    DWORD ignored = 0, size = 0;
    void *block = NULL, *fixed = NULL;
    UINT n = 0;
    int ok = (size = GetFileVersionInfoSizeW(exe, &ignored)) != 0 && (block = malloc(size)) != NULL &&
             GetFileVersionInfoW(exe, 0, size, block) && VerQueryValueW(block, L"\\", &fixed, &n) && n >= sizeof(VS_FIXEDFILEINFO);
    if (ok) {
        const VS_FIXEDFILEINFO *fi = fixed;
        v->part[0] = HIWORD(fi->dwFileVersionMS);
        v->part[1] = LOWORD(fi->dwFileVersionMS);
        v->part[2] = HIWORD(fi->dwFileVersionLS);
    }
    free(block);
    return ok;
}

/* DIR\bin\adrd_host.exe（无引擎包时回退 DIR\bin\ashdesk.exe）版本资源的前三段 */
static int exe_version(const wchar_t *dir, upd_version *v) {
    wchar_t host_exe[MAX_PATH], ui_exe[MAX_PATH];
    swprintf(host_exe, MAX_PATH, L"%ls\\bin\\adrd_host.exe", dir);
    if (read_pe_version(host_exe, v)) return 1;
    swprintf(ui_exe, MAX_PATH, L"%ls\\bin\\ashdesk.exe", dir);
    if (read_pe_version(ui_exe, v)) return 1;
    logmsg("读不到 %s（或 ashdesk.exe）的版本号（不是 AshDesk 的安装目录？）", u8(host_exe));
    return 0;
}

static void sync_uninstall_version(const wchar_t *dir, const char *ver_u8) {
    const HKEY roots[2] = { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
    wchar_t wver[UPD_VERSION_STR], loc[MAX_PATH];
    MultiByteToWideChar(CP_UTF8, 0, ver_u8, -1, wver, (int)ARRAYSIZE(wver));
    for (int i = 0; i < 2; ++i) {
        HKEY k = NULL;
        DWORD type = 0, cb = sizeof loc;
        if (RegOpenKeyExW(roots[i], L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\AshDesk", 0,
                          KEY_QUERY_VALUE | KEY_SET_VALUE, &k) != ERROR_SUCCESS)
            continue;
        if (RegQueryValueExW(k, L"InstallLocation", NULL, &type, (LPBYTE)loc, &cb) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ) && cb >= sizeof(wchar_t)) {
            loc[ARRAYSIZE(loc) - 1] = 0;
            size_t len = wcslen(loc);
            while (len && loc[len - 1] == L'\\') loc[--len] = 0;
            if (!_wcsicmp(loc, dir)) {
                const DWORD bytes = (DWORD)((wcslen(wver) + 1u) * sizeof(wchar_t));
                if (RegSetValueExW(k, L"DisplayVersion", 0, REG_SZ, (const BYTE *)wver, bytes) == ERROR_SUCCESS)
                    logmsg("已同步卸载项版本号：%s", ver_u8);
            }
        }
        RegCloseKey(k);
    }
}

static int token_is_elevated(void) {
    HANDLE tok = NULL;
    TOKEN_ELEVATION te;
    DWORD len = 0;
    int elevated = 0;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        if (GetTokenInformation(tok, TokenElevation, &te, sizeof te, &len)) elevated = te.TokenIsElevated != 0;
        CloseHandle(tok);
    }
    return elevated;
}

static int launch_from_shell_token(const wchar_t *exe, wchar_t *cmd, const wchar_t *workdir) {
    HWND shell = GetShellWindow();
    DWORD shell_pid = 0;
    HANDLE proc = NULL, tok = NULL, dup = NULL;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    int ok = 0;
    if (!shell) return 0;
    GetWindowThreadProcessId(shell, &shell_pid);
    if (!shell_pid) return 0;
    proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, shell_pid);
    if (!proc) return 0;
    if (OpenProcessToken(proc, TOKEN_DUPLICATE, &tok) &&
        DuplicateTokenEx(tok, TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID,
                         NULL, SecurityImpersonation, TokenPrimary, &dup)) {
        memset(&si, 0, sizeof si);
        memset(&pi, 0, sizeof pi);
        si.cb = sizeof si;
        ok = CreateProcessWithTokenW(dup, 0, exe, cmd, 0, NULL, workdir, &si, &pi) != 0;
        if (ok) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    if (dup) CloseHandle(dup);
    if (tok) CloseHandle(tok);
    CloseHandle(proc);
    return ok;
}

static void relaunch_ui(const wchar_t *dir) {
    wchar_t exe[MAX_PATH], bin[MAX_PATH], cmd[MAX_PATH + 8];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    swprintf(bin, MAX_PATH, L"%ls\\bin", dir);
    swprintf(exe, MAX_PATH, L"%ls\\ashdesk.exe", bin);
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) return;
    swprintf(cmd, MAX_PATH + 8, L"\"%ls\"", exe);
    if (token_is_elevated()) {
        wchar_t cmd_tok[MAX_PATH + 8];
        wcscpy(cmd_tok, cmd);
        if (launch_from_shell_token(exe, cmd_tok, bin)) {
            logmsg("已降权重新启动 %s", u8(exe));
            return;
        }
        logmsg("降权启动 %s 没成功（错误 %lu），改用当前令牌启动", u8(exe), GetLastError());
    }
    memset(&si, 0, sizeof si);
    memset(&pi, 0, sizeof pi);
    si.cb = sizeof si;
    if (CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, bin, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        logmsg("已重新启动 %s", u8(exe));
    } else {
        fail("重新启动", exe);
    }
}

static int ensure_dir_tree(const wchar_t *dir) {
    wchar_t cur[MAX_PATH];
    size_t len = wcslen(dir);
    if (!len || len >= MAX_PATH) return 0;
    wcscpy(cur, dir);
    for (wchar_t *p = cur + (len >= 2 && cur[1] == L':' ? 3 : 1); *p; ++p) {
        if (*p == L'\\' || *p == L'/') {
            const wchar_t ch = *p;
            *p = 0;
            if (!CreateDirectoryW(cur, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return fail("创建", cur);
            *p = ch;
        }
    }
    if (!CreateDirectoryW(cur, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return fail("创建", cur);
    return 1;
}

static int write_exact_file(const wchar_t *path, const void *data, size_t len) {
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD nw = 0;
    int ok;
    if (f == INVALID_HANDLE_VALUE) return fail("创建", path);
    ok = WriteFile(f, data, (DWORD)len, &nw, NULL) && nw == (DWORD)len;
    if (!ok) fail("写入", path);
    CloseHandle(f);
    return ok;
}

static int read_file_cap(const wchar_t *path, void *buf, size_t cap, size_t *got) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    LARGE_INTEGER sz;
    DWORD nr = 0;
    int ok;
    *got = 0;
    if (f == INVALID_HANDLE_VALUE) return 0;
    ok = GetFileSizeEx(f, &sz) && sz.QuadPart >= 0 && (uint64_t)sz.QuadPart <= (uint64_t)cap &&
         ReadFile(f, buf, (DWORD)sz.QuadPart, &nr, NULL) && nr == (DWORD)sz.QuadPart;
    CloseHandle(f);
    if (ok) *got = (size_t)nr;
    return ok;
}

/* 上次留下的 DIR.old、DIR.new、DIR.new.zip（保留 .part / .meta 供断点续传） */
static int remove_leftovers(const paths *p) {
    if (!DeleteFileW(p->zip) && GetLastError() != ERROR_FILE_NOT_FOUND) return fail("删除", p->zip);
    if (!remove_tree(p->old)) return fail("删除", p->old);
    if (!remove_tree(p->next)) return fail("删除", p->next);
    return 1;
}

/* 删掉整棵目录树，不存在也算成功；目录联接、符号链接只删链接本身，不跟进去 */
static int remove_tree(const wchar_t *dir) {
    wchar_t pattern[MAX_PATH], sub[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int ok = 1;
    if (GetFileAttributesW(dir) == INVALID_FILE_ATTRIBUTES) return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    if (swprintf(pattern, MAX_PATH, L"%ls\\*", dir) < 0 || (h = FindFirstFileW(pattern, &fd)) == INVALID_HANDLE_VALUE) return 0;
    do {
        const DWORD a = fd.dwFileAttributes;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (swprintf(sub, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName) < 0) ok = 0;
        else if ((a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT)) ok = remove_tree(sub);
        else if (a & FILE_ATTRIBUTE_DIRECTORY) ok = RemoveDirectoryW(sub);
        else ok = SetFileAttributesW(sub, FILE_ATTRIBUTE_NORMAL) && DeleteFileW(sub);
    } while (ok && FindNextFileW(h, &fd));
    FindClose(h);
    return ok && RemoveDirectoryW(dir);
}

static int rename_dir(const wchar_t *from, const wchar_t *to) {
    DWORD e = 0;
    for (int tries = 0; tries < 6; ++tries) {
        if (MoveFileExW(from, to, 0)) {
            logmsg("%s → %s", u8(from), u8(to));
            return 1;
        }
        e = GetLastError();
        if ((e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) || tries == 5) break;
        Sleep(200);
    }
    logmsg("%s 改名为 %s 失败：错误 %lu%s", u8(from), u8(to), e,
           e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION ? "（目录里有打开的文件、是某个程序的当前目录，或资源管理器开着它）" : "");
    return 0;
}

/* 一行日志：带时间和进程号追加进日志文件（每次打开、写完就关，不占着文件），同时打到标准错误 */
static void logmsg(const char *fmt, ...) {
    char line[8192];
    SYSTEMTIME t;
    va_list ap;
    size_t head, len;
    HANDLE f;
    DWORD written;
    GetLocalTime(&t);
    head = (size_t)snprintf(line, sizeof line, "%04d-%02d-%02d %02d:%02d:%02d [%lu] ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                            t.wSecond, GetCurrentProcessId());
    va_start(ap, fmt);
    vsnprintf(line + head, sizeof line - head - 1, fmt, ap);
    va_end(ap);
    len = strlen(line);
    line[len++] = '\n';
    fwrite(line + head, 1, len - head, stderr);
    if (!g_log[0]) return;
    f = CreateFileW(g_log, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    WriteFile(f, line, (DWORD)len, &written, NULL);
    CloseHandle(f);
}

/* 记“<做什么> <路径> 失败：错误 N”，返回 0 */
static int fail(const char *what, const wchar_t *path) {
    const DWORD e = GetLastError();
    logmsg("%s %s 失败：错误 %lu", what, u8(path), e);
    return 0;
}

/* 宽字符串转 UTF-8 给日志用；轮换几块静态缓冲，一条日志里能用好几次 */
static const char *u8(const wchar_t *w) {
    static char buf[4][4 * UPD_URL_MAX];
    static unsigned next;
    char *b = buf[next++ % 4u];
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, b, (int)sizeof buf[0], NULL, NULL)) b[0] = 0;
    return b;
}
