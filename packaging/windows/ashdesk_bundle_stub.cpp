#include "ashdesk_bundle_format.h"

#include <fdi.h>
#include <fcntl.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace ashdesk::bundle;

constexpr char kVirtualCabName[] = "<ashdesk_self_cab>";

void ensureConsoleAttached() {
    static bool initialized = false;
    if (initialized) return;
    initialized = true;
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    if ((out == nullptr || out == INVALID_HANDLE_VALUE) && (err == nullptr || err == INVALID_HANDLE_VALUE)) {
        AttachConsole(ATTACH_PARENT_PROCESS);
    }
}

void writeOut(DWORD stdHandleId, const std::wstring &msg) {
    ensureConsoleAttached();
    HANDLE h = GetStdHandle(stdHandleId);
    if (h == nullptr || h == INVALID_HANDLE_VALUE) return;
    DWORD mode = 0;
    if (GetConsoleMode(h, &mode)) {
        DWORD written = 0;
        WriteConsoleW(h, msg.c_str(), static_cast<DWORD>(msg.size()), &written, nullptr);
    } else {
        const std::string utf8 = wideToUtf8(msg);
        DWORD written = 0;
        WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    }
}

void printUsage() {
    writeOut(STD_OUTPUT_HANDLE,
             L"AshDesk Single-File Portable & Installer Bundle\n"
             L"Usage:\n"
             L"  (no arguments)            Launch AshDesk directly in portable mode\n"
             L"  --install                 Open the graphical installer dialog\n"
             L"  --silent [options]        Run headless installation (elevates via UAC if needed)\n"
             L"    -Destination <dir>      Target install directory (default: %ProgramFiles%\\AshDesk)\n"
             L"    -Config <spec>          Pre-seed server configuration (ashcfg1_..., key=val, JSON, or file)\n"
             L"    -Service                Install and start AshDeskSvc\n"
             L"    -ServiceHostArgs <args> Extra host arguments for AshDeskSvc\n"
             L"    -Drivers <list>         Comma-separated drivers: vdisplay, vaudio\n"
             L"    -AllowSas               Enable SoftwareSASGeneration policy\n"
             L"    -ServiceVirtualDisplay <mode>\n"
             L"    -UpdateManifest <url>   Register daily updater task\n"
             L"    -SkipOpenH264           Skip OpenH264 download\n"
             L"    -LogFile <path>         Transcript log path when installing drivers\n"
             L"    -DryRun                 Preview install actions without modifying the system\n"
             L"  --extract <dir>           Extract payload to <dir> and exit\n"
             L"  --verify                  Verify embedded payload integrity and exit\n"
             L"  --help                    Show this help message\n");
}

std::wstring toLowerAscii(std::wstring s) {
    for (wchar_t &c : s) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return s;
}

std::wstring selfExePath() {
    std::vector<wchar_t> buf(32768, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    return (n > 0 && n < buf.size()) ? std::wstring(buf.data(), n) : std::wstring();
}

std::wstring envVar(const wchar_t *name) {
    DWORD need = GetEnvironmentVariableW(name, nullptr, 0);
    if (need == 0) return {};
    std::wstring val(need, L'\0');
    DWORD got = GetEnvironmentVariableW(name, val.data(), need);
    if (got == 0 || got >= need) return {};
    val.resize(got);
    return val;
}

bool isProcessElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elev{};
    DWORD retLen = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &retLen);
    CloseHandle(token);
    return ok && elev.TokenIsElevated != 0;
}

bool isValidDestinationPath(const std::wstring &dest) {
    const std::wstring d = trimWide(dest);
    if (d.size() < 3) return false;
    for (wchar_t c : d) {
        if (c < 0x20 || c == L'"' || c == L'*' || c == L'?' || c == L'<' || c == L'>' || c == L'|') return false;
    }
    // Reject relative paths
    const bool isDrive = ((d[0] >= L'A' && d[0] <= L'Z') || (d[0] >= L'a' && d[0] <= L'z')) && d[1] == L':' &&
                         (d[2] == L'\\' || d[2] == L'/');
    const bool isUnc = d.size() >= 5 && d[0] == L'\\' && d[1] == L'\\';
    if (!isDrive && !isUnc) return false;
    // Reject root paths like C:\ or C:/
    if (isDrive) {
        std::wstring rest = d.substr(3);
        while (!rest.empty() && (rest.back() == L'\\' || rest.back() == L'/')) rest.pop_back();
        if (rest.empty()) return false;
    }
    // Reject .. traversal segments
    size_t i = 0;
    while (i < d.size()) {
        size_t sep = d.find_first_of(L"\\/", i);
        std::wstring seg = (sep == std::wstring::npos) ? d.substr(i) : d.substr(i, sep - i);
        if (seg == L"..") return false;
        if (sep == std::wstring::npos) break;
        i = sep + 1;
    }
    return true;
}

bool isValidHttpUrl(const std::wstring &u) {
    const std::wstring s = trimWide(u);
    if (s.empty()) return false;
    for (wchar_t c : s) {
        if (c <= 0x20 || c >= 0x7F) return false;
    }
    const std::wstring low = toLowerAscii(s);
    return low.rfind(L"https://", 0) == 0 || low.rfind(L"http://", 0) == 0;
}

bool isValidVirtualDisplaySpec(const std::wstring &v) {
    const std::wstring s = trimWide(v);
    if (s.empty()) return false;
    for (wchar_t c : s) {
        if (c <= 0x20 || c >= 0x7F) return false;
    }
    return true;
}

struct VerifiedBundle {
    std::wstring exePath;
    Trailer trailer{};
    std::wstring sha256Hex;
};

bool verifySelfBundle(VerifiedBundle &out, std::wstring &err) {
    out.exePath = selfExePath();
    if (out.exePath.empty()) {
        err = L"Failed to resolve executable path.";
        return false;
    }
    HANDLE f = CreateFileW(out.exePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        err = L"Failed to open executable for verification.";
        return false;
    }
    uint64_t fsize = 0;
    const bool okTrailer = readTrailerFromFile(f, out.trailer, fsize);
    uint8_t hash[32]{};
    const bool okHash = okTrailer && computeFileSliceSha256(f, out.trailer.payloadOffset, out.trailer.payloadSize, hash);
    CloseHandle(f);

    if (!okTrailer || !okHash || std::memcmp(hash, out.trailer.sha256, 32) != 0) {
        err = L"Bundle integrity verification failed (corrupt trailer or payload SHA-256 mismatch).";
        return false;
    }
    out.sha256Hex = toHexLower(hash, 32);
    return true;
}

// -------- FDI CAB Extraction --------

struct VirtualCabHandle {
    bool isCab = false;
    HANDLE hFile = INVALID_HANDLE_VALUE;
    uint64_t baseOffset = 0;
    uint64_t totalSize = 0;
    uint64_t pos = 0;
};

struct FdiExtractContext {
    const VerifiedBundle *bundle = nullptr;
    std::wstring destDir;
    bool failed = false;
    std::wstring error;
};

FdiExtractContext *g_fdiCtx = nullptr;

void *DIAMONDAPI fdiAlloc(ULONG cb) {
    return std::malloc(cb);
}

void DIAMONDAPI fdiFree(void *mem) {
    std::free(mem);
}

INT_PTR DIAMONDAPI fdiOpen(LPSTR pszFile, int oflag, int /*pmode*/) {
    if (pszFile && std::strcmp(pszFile, kVirtualCabName) == 0 && g_fdiCtx && g_fdiCtx->bundle) {
        HANDLE h = CreateFileW(g_fdiCtx->bundle->exePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return -1;
        auto *vh = new VirtualCabHandle{true, h, g_fdiCtx->bundle->trailer.payloadOffset,
                                        g_fdiCtx->bundle->trailer.payloadSize, 0};
        return reinterpret_cast<INT_PTR>(vh);
    }
    const std::wstring wpath = utf8ToWide(pszFile ? pszFile : "");
    DWORD access = GENERIC_READ;
    if ((oflag & _O_RDWR) != 0) access = GENERIC_READ | GENERIC_WRITE;
    else if ((oflag & _O_WRONLY) != 0) access = GENERIC_WRITE;
    DWORD disp = OPEN_EXISTING;
    if ((oflag & _O_CREAT) != 0) disp = ((oflag & _O_TRUNC) != 0) ? CREATE_ALWAYS : OPEN_ALWAYS;
    HANDLE h = CreateFileW(wpath.c_str(), access, FILE_SHARE_READ, nullptr, disp, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return -1;
    auto *vh = new VirtualCabHandle{false, h, 0, 0, 0};
    return reinterpret_cast<INT_PTR>(vh);
}

UINT DIAMONDAPI fdiRead(INT_PTR hf, void *pv, UINT cb) {
    auto *vh = reinterpret_cast<VirtualCabHandle *>(hf);
    if (!vh || vh->hFile == INVALID_HANDLE_VALUE) return static_cast<UINT>(-1);
    if (vh->isCab) {
        if (vh->pos >= vh->totalSize) return 0;
        const uint64_t avail = vh->totalSize - vh->pos;
        const DWORD want = static_cast<DWORD>(std::min<uint64_t>(cb, avail));
        LARGE_INTEGER off{};
        off.QuadPart = static_cast<LONGLONG>(vh->baseOffset + vh->pos);
        if (!SetFilePointerEx(vh->hFile, off, nullptr, FILE_BEGIN)) return static_cast<UINT>(-1);
        DWORD got = 0;
        if (!ReadFile(vh->hFile, pv, want, &got, nullptr)) return static_cast<UINT>(-1);
        vh->pos += got;
        return got;
    }
    DWORD got = 0;
    if (!ReadFile(vh->hFile, pv, cb, &got, nullptr)) return static_cast<UINT>(-1);
    return got;
}

UINT DIAMONDAPI fdiWrite(INT_PTR hf, void *pv, UINT cb) {
    auto *vh = reinterpret_cast<VirtualCabHandle *>(hf);
    if (!vh || vh->hFile == INVALID_HANDLE_VALUE || vh->isCab) return static_cast<UINT>(-1);
    DWORD put = 0;
    if (!WriteFile(vh->hFile, pv, cb, &put, nullptr) || put != cb) return static_cast<UINT>(-1);
    return put;
}

int DIAMONDAPI fdiClose(INT_PTR hf) {
    auto *vh = reinterpret_cast<VirtualCabHandle *>(hf);
    if (!vh) return -1;
    if (vh->hFile != INVALID_HANDLE_VALUE) CloseHandle(vh->hFile);
    delete vh;
    return 0;
}

long DIAMONDAPI fdiSeek(INT_PTR hf, long dist, int seektype) {
    auto *vh = reinterpret_cast<VirtualCabHandle *>(hf);
    if (!vh || vh->hFile == INVALID_HANDLE_VALUE) return -1;
    if (vh->isCab) {
        int64_t nextPos = 0;
        if (seektype == SEEK_SET) nextPos = dist;
        else if (seektype == SEEK_CUR) nextPos = static_cast<int64_t>(vh->pos) + dist;
        else if (seektype == SEEK_END) nextPos = static_cast<int64_t>(vh->totalSize) + dist;
        else return -1;
        if (nextPos < 0 || static_cast<uint64_t>(nextPos) > vh->totalSize) return -1;
        vh->pos = static_cast<uint64_t>(nextPos);
        return static_cast<long>(vh->pos);
    }
    DWORD method = FILE_BEGIN;
    if (seektype == SEEK_CUR) method = FILE_CURRENT;
    else if (seektype == SEEK_END) method = FILE_END;
    LARGE_INTEGER in{};
    in.QuadPart = dist;
    LARGE_INTEGER out{};
    if (!SetFilePointerEx(vh->hFile, in, &out, method)) return -1;
    return static_cast<long>(out.QuadPart);
}

INT_PTR DIAMONDAPI fdiNotify(FDINOTIFICATIONTYPE fdint, PFDINOTIFICATION pfdin) {
    auto *ctx = static_cast<FdiExtractContext *>(pfdin->pv);
    switch (fdint) {
    case fdintCABINET_INFO:
    case fdintPARTIAL_FILE:
    case fdintNEXT_CABINET:
    case fdintENUMERATE:
        return 0;
    case fdintCOPY_FILE: {
        const std::wstring rawRel = utf8ToWide(pfdin->psz1 ? pfdin->psz1 : "");
        std::wstring normRel;
        if (!validateRelativePath(rawRel, &normRel)) {
            ctx->failed = true;
            ctx->error = L"Rejected unsafe path inside cabinet: " + rawRel;
            return -1;
        }
        const std::filesystem::path target = std::filesystem::path(ctx->destDir) / normRel;
        std::error_code ec;
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            ctx->failed = true;
            ctx->error = L"Failed to create directory: " + target.parent_path().wstring();
            return -1;
        }
        HANDLE h = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            ctx->failed = true;
            ctx->error = L"Failed to write file: " + target.wstring();
            return -1;
        }
        auto *vh = new VirtualCabHandle{false, h, 0, 0, 0};
        return reinterpret_cast<INT_PTR>(vh);
    }
    case fdintCLOSE_FILE_INFO: {
        auto *vh = reinterpret_cast<VirtualCabHandle *>(pfdin->hf);
        if (vh && vh->hFile != INVALID_HANDLE_VALUE) {
            FILETIME localFt{};
            FILETIME utcFt{};
            if (DosDateTimeToFileTime(pfdin->date, pfdin->time, &localFt) && LocalFileTimeToFileTime(&localFt, &utcFt)) {
                SetFileTime(vh->hFile, nullptr, nullptr, &utcFt);
            }
            CloseHandle(vh->hFile);
            vh->hFile = INVALID_HANDLE_VALUE;
        }
        delete vh;
        const std::wstring rawRel = utf8ToWide(pfdin->psz1 ? pfdin->psz1 : "");
        std::wstring normRel;
        if (validateRelativePath(rawRel, &normRel)) {
            const std::filesystem::path target = std::filesystem::path(ctx->destDir) / normRel;
            const DWORD attrs = static_cast<DWORD>(pfdin->attribs & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN |
                                                                      FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE));
            if (attrs != 0) SetFileAttributesW(target.c_str(), attrs);
        }
        return TRUE;
    }
    default:
        return 0;
    }
}

bool extractPayloadToDir(const VerifiedBundle &bundle, const std::wstring &destDir, std::wstring &err) {
    std::error_code ec;
    std::filesystem::create_directories(destDir, ec);
    if (ec) {
        err = L"Failed to create target directory: " + destDir;
        return false;
    }

    FdiExtractContext ctx{&bundle, destDir, false, {}};
    g_fdiCtx = &ctx;

    ERF erf{};
    HFDI hfdi = FDICreate(fdiAlloc, fdiFree, fdiOpen, fdiRead, fdiWrite, fdiClose, fdiSeek, cpu80386, &erf);
    if (!hfdi) {
        g_fdiCtx = nullptr;
        err = L"FDICreate failed.";
        return false;
    }

    char cabName[sizeof(kVirtualCabName)];
    std::memcpy(cabName, kVirtualCabName, sizeof(kVirtualCabName));
    char cabPath[] = "";
    const BOOL ok = FDICopy(hfdi, cabName, cabPath, 0, fdiNotify, nullptr, &ctx);
    FDIDestroy(hfdi);
    g_fdiCtx = nullptr;

    if (!ok || ctx.failed) {
        err = ctx.error.empty() ? (L"Cabinet extraction failed (erfOper=" + std::to_wstring(erf.erfOper) + L").") : ctx.error;
        return false;
    }
    return true;
}

std::wstring resolveCacheDirectory(const VerifiedBundle &bundle) {
    const std::wstring overrideDir = envVar(L"ASHDESK_PORTABLE_DIR");
    if (!overrideDir.empty()) {
        return overrideDir;
    }
    PWSTR localAppData = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        base = localAppData;
        CoTaskMemFree(localAppData);
    } else {
        base = envVar(L"LOCALAPPDATA");
    }
    if (base.empty()) {
        wchar_t tmp[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmp);
        base = tmp;
    }
    return (std::filesystem::path(base) / L"AshDesk" / L"Portable" / bundle.sha256Hex.substr(0, 12)).wstring();
}

bool ensureExtractedCache(const VerifiedBundle &bundle, std::wstring &outCacheDir, std::wstring &err) {
    outCacheDir = resolveCacheDirectory(bundle);
    const std::filesystem::path cachePath(outCacheDir);
    const std::filesystem::path readyPath = cachePath / L".ready";

    // Cache hit check: .ready must contain the exact 64-hex SHA-256 of the verified payload
    {
        HANDLE h = CreateFileW(readyPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            char buf[128]{};
            DWORD got = 0;
            const BOOL okRead = ReadFile(h, buf, sizeof(buf) - 1, &got, nullptr);
            CloseHandle(h);
            if (okRead && got > 0) {
                const std::string readyHash = detail::trimAscii(std::string(buf, got));
                const std::string expectedHash = wideToUtf8(bundle.sha256Hex);
                if (readyHash == expectedHash) {
                    return true;
                }
            }
        }
    }

    DeleteFileW(readyPath.c_str());
    if (!extractPayloadToDir(bundle, outCacheDir, err)) {
        return false;
    }

    const std::filesystem::path readyTmp = cachePath / L".ready.tmp";
    HANDLE hTmp = CreateFileW(readyTmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hTmp == INVALID_HANDLE_VALUE) {
        err = L"Failed to write cache ready marker.";
        return false;
    }
    const std::string readyBytes = wideToUtf8(bundle.sha256Hex) + "\n";
    DWORD put = 0;
    const BOOL okWrite = WriteFile(hTmp, readyBytes.data(), static_cast<DWORD>(readyBytes.size()), &put, nullptr) &&
                         put == readyBytes.size();
    CloseHandle(hTmp);
    if (!okWrite || !MoveFileExW(readyTmp.c_str(), readyPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(readyTmp.c_str());
        err = L"Failed to finalize cache ready marker.";
        return false;
    }
    return true;
}

std::wstring findPortableAppExe(const std::wstring &cacheDir) {
    const std::filesystem::path binDir = std::filesystem::path(cacheDir) / L"bin";
    const std::filesystem::path primary = binDir / L"ashdesk.exe";
    if (GetFileAttributesW(primary.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return primary.wstring();
    }
    const std::filesystem::path testPayload = binDir / L"test_installer_payload.exe";
    if (GetFileAttributesW(testPayload.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return testPayload.wstring();
    }
    return primary.wstring();
}

int launchChildProcess(const std::wstring &exePath, const std::wstring &cmdLine, bool waitForExit, bool noWindow) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring mutableCmd = cmdLine;
    DWORD flags = noWindow ? CREATE_NO_WINDOW : 0;
    if (!CreateProcessW(exePath.c_str(), mutableCmd.data(), nullptr, nullptr, waitForExit ? TRUE : FALSE, flags, nullptr,
                        nullptr, &si, &pi)) {
        writeOut(STD_ERROR_HANDLE, L"Failed to start process: " + exePath + L"\n");
        return 1;
    }
    DWORD exitCode = 0;
    if (waitForExit) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &exitCode);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(exitCode);
}

struct TempConfigFileGuard {
    std::wstring path;
    ~TempConfigFileGuard() {
        if (!path.empty()) DeleteFileW(path.c_str());
    }
};

bool buildRestrictiveOwnerAdminSddl(std::wstring &sddlOut) {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    struct TokenGuard {
        HANDLE h;
        ~TokenGuard() { CloseHandle(h); }
    } tokGuard{tok};

    DWORD len = 0;
    GetTokenInformation(tok, TokenUser, nullptr, 0, &len);
    if (len == 0) return false;
    std::vector<uint8_t> buf(len);
    if (!GetTokenInformation(tok, TokenUser, buf.data(), len, &len)) return false;
    const auto *tu = reinterpret_cast<const TOKEN_USER *>(buf.data());
    LPWSTR sidStr = nullptr;
    if (!ConvertSidToStringSidW(tu->User.Sid, &sidStr) || !sidStr) return false;
    struct SidStrGuard {
        LPWSTR p;
        ~SidStrGuard() { LocalFree(p); }
    } sidGuard{sidStr};

    sddlOut = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)";
    if (_wcsicmp(sidStr, L"S-1-5-18") != 0 && _wcsicmp(sidStr, L"S-1-5-32-544") != 0) {
        sddlOut += L"(A;;GA;;;";
        sddlOut += sidStr;
        sddlOut += L")";
    }
    return true;
}

bool materialiseConfigArgForPowerShell(const std::wstring &configSpec, TempConfigFileGuard &guard,
                                       std::wstring &outArg) {
    const std::wstring trimmed = trimWide(configSpec);
    const DWORD attrs = GetFileAttributesW(trimmed.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        outArg = trimmed;
        return true;
    }
    // Pass as a temporary UTF-8 file so PowerShell 5.1 never mangles JSON quotes or commas.
    const std::string utf8 = wideToUtf8(trimmed);
    if (utf8.empty()) return false;

    wchar_t tmpDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tmpDir) == 0) return false;

    std::wstring sddl;
    if (!buildRestrictiveOwnerAdminSddl(sddl)) return false;

    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr)) {
        return false;
    }
    struct SdGuard {
        PSECURITY_DESCRIPTOR p;
        ~SdGuard() {
            if (p) LocalFree(p);
        }
    } sdGuard{sd};

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = sd;
    sa.bInheritHandle = FALSE;

    for (int attempt = 0; attempt < 16; ++attempt) {
        uint8_t rnd[16]{};
        if (BCryptGenRandom(nullptr, rnd, sizeof(rnd), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return false;
        const std::wstring candidate =
            (std::filesystem::path(tmpDir) / (L"acfg_" + toHexLower(rnd, sizeof(rnd)) + L".tmp")).wstring();
        HANDLE h = CreateFileW(candidate.c_str(), GENERIC_WRITE, 0, &sa, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS) continue;
            DeleteFileW(candidate.c_str());
            return false;
        }
        DWORD put = 0;
        const BOOL ok = WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &put, nullptr) && put == utf8.size();
        CloseHandle(h);
        if (!ok) {
            DeleteFileW(candidate.c_str());
            return false;
        }
        guard.path = candidate;
        outArg = candidate;
        return true;
    }
    return false;
}

bool splitArgFlagAndValue(const std::wstring &arg, std::wstring &flagOut, std::wstring &valOut, bool &hasInlineVal) {
    const size_t eq = arg.find(L'=');
    if (eq == std::wstring::npos) {
        flagOut = arg;
        hasInlineVal = false;
        return true;
    }
    flagOut = arg.substr(0, eq);
    valOut = arg.substr(eq + 1);
    hasInlineVal = true;
    return true;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 2;
    struct ArgvGuard {
        LPWSTR *p;
        ~ArgvGuard() { LocalFree(p); }
    } argvGuard{argv};

    enum class Mode { Portable, InstallUi, Silent, Extract, Verify, Help };
    Mode mode = Mode::Portable;
    std::wstring extractDir;
    std::wstring explicitConfig;
    bool hasExplicitConfig = false;

    // Silent options
    std::wstring destination;
    std::wstring serviceHostArgs;
    bool hasServiceHostArgs = false;
    std::wstring drivers;
    std::wstring serviceVirtualDisplay;
    std::wstring updateManifest;
    std::wstring logFile;
    bool optService = false;
    bool optAllowSas = false;
    bool optSkipOpenH264 = false;
    bool optDryRun = false;

    auto takeValue = [&](int &idx, bool hasInline, const std::wstring &inlineVal, std::wstring &out) -> bool {
        if (hasInline) {
            out = inlineVal;
            return true;
        }
        if (idx + 1 >= argc) return false;
        out = argv[++idx];
        return true;
    };

    // First detect primary mode & validate all flags strictly at boundary
    for (int i = 1; i < argc; ++i) {
        std::wstring flag;
        std::wstring inlineVal;
        bool hasInline = false;
        splitArgFlagAndValue(argv[i], flag, inlineVal, hasInline);
        const std::wstring low = toLowerAscii(flag);

        if (low == L"--help" || low == L"-h" || low == L"/?") {
            if (hasInline) {
                writeOut(STD_ERROR_HANDLE, L"Unexpected value for " + flag + L"\n");
                return 2;
            }
            mode = Mode::Help;
        } else if (low == L"--verify") {
            if (hasInline) {
                writeOut(STD_ERROR_HANDLE, L"Unexpected value for --verify\n");
                return 2;
            }
            mode = Mode::Verify;
        } else if (low == L"--extract") {
            if (!takeValue(i, hasInline, inlineVal, extractDir) || trimWide(extractDir).empty()) {
                writeOut(STD_ERROR_HANDLE, L"--extract requires a target directory.\n");
                return 2;
            }
            mode = Mode::Extract;
        } else if (low == L"--install" || low == L"/install") {
            if (hasInline) {
                writeOut(STD_ERROR_HANDLE, L"Unexpected value for " + flag + L"\n");
                return 2;
            }
            mode = Mode::InstallUi;
        } else if (low == L"--silent" || low == L"/s" || low == L"/quiet") {
            if (hasInline) {
                writeOut(STD_ERROR_HANDLE, L"Unexpected value for " + flag + L"\n");
                return 2;
            }
            mode = Mode::Silent;
        } else if (low == L"-config" || low == L"--config") {
            if (!takeValue(i, hasInline, inlineVal, explicitConfig)) {
                writeOut(STD_ERROR_HANDLE, flag + L" requires a configuration value.\n");
                return 2;
            }
            hasExplicitConfig = true;
        } else if (low == L"-destination" || low == L"--destination") {
            if (mode != Mode::Silent) {
                writeOut(STD_ERROR_HANDLE, flag + L" is only valid with --silent.\n");
                return 2;
            }
            if (!takeValue(i, hasInline, inlineVal, destination)) {
                writeOut(STD_ERROR_HANDLE, L"-Destination requires a directory path.\n");
                return 2;
            }
        } else if (low == L"-service" || low == L"--service") {
            if (mode != Mode::Silent || hasInline) {
                writeOut(STD_ERROR_HANDLE, L"Invalid use of -Service.\n");
                return 2;
            }
            optService = true;
        } else if (low == L"-servicehostargs" || low == L"--servicehostargs") {
            if (mode != Mode::Silent || !takeValue(i, hasInline, inlineVal, serviceHostArgs)) {
                writeOut(STD_ERROR_HANDLE, L"-ServiceHostArgs requires a value under --silent.\n");
                return 2;
            }
            hasServiceHostArgs = true;
        } else if (low == L"-drivers" || low == L"--drivers") {
            if (mode != Mode::Silent || !takeValue(i, hasInline, inlineVal, drivers)) {
                writeOut(STD_ERROR_HANDLE, L"-Drivers requires a driver list under --silent.\n");
                return 2;
            }
        } else if (low == L"-allowsas" || low == L"--allowsas") {
            if (mode != Mode::Silent || hasInline) {
                writeOut(STD_ERROR_HANDLE, L"Invalid use of -AllowSas.\n");
                return 2;
            }
            optAllowSas = true;
        } else if (low == L"-servicevirtualdisplay" || low == L"--servicevirtualdisplay") {
            if (mode != Mode::Silent || !takeValue(i, hasInline, inlineVal, serviceVirtualDisplay)) {
                writeOut(STD_ERROR_HANDLE, L"-ServiceVirtualDisplay requires a mode under --silent.\n");
                return 2;
            }
        } else if (low == L"-updatemanifest" || low == L"--updatemanifest") {
            if (mode != Mode::Silent || !takeValue(i, hasInline, inlineVal, updateManifest)) {
                writeOut(STD_ERROR_HANDLE, L"-UpdateManifest requires a URL under --silent.\n");
                return 2;
            }
        } else if (low == L"-skipopenh264" || low == L"--skipopenh264") {
            if (mode != Mode::Silent || hasInline) {
                writeOut(STD_ERROR_HANDLE, L"Invalid use of -SkipOpenH264.\n");
                return 2;
            }
            optSkipOpenH264 = true;
        } else if (low == L"-logfile" || low == L"--logfile") {
            if (mode != Mode::Silent || !takeValue(i, hasInline, inlineVal, logFile)) {
                writeOut(STD_ERROR_HANDLE, L"-LogFile requires a file path under --silent.\n");
                return 2;
            }
        } else if (low == L"-dryrun" || low == L"--dryrun" || low == L"-whatif") {
            if (mode != Mode::Silent || hasInline) {
                writeOut(STD_ERROR_HANDLE, L"Invalid use of -DryRun.\n");
                return 2;
            }
            optDryRun = true;
        } else {
            writeOut(STD_ERROR_HANDLE, L"Unknown or unexpected argument: " + std::wstring(argv[i]) + L"\n");
            return 2;
        }
    }

    if (mode == Mode::Help) {
        printUsage();
        return 0;
    }

    if (hasExplicitConfig) {
        std::wstring cfgErr;
        if (!validateConfigSpec(explicitConfig, &cfgErr)) {
            writeOut(STD_ERROR_HANDLE, cfgErr + L"\n");
            return 2;
        }
    }

    if (mode == Mode::Silent) {
        if (!destination.empty() && !isValidDestinationPath(destination)) {
            writeOut(STD_ERROR_HANDLE, L"-Destination must be an absolute non-root directory path.\n");
            return 2;
        }
        if (!drivers.empty()) {
            std::wstring drvErr;
            if (!validateDriversSpec(drivers, &drvErr)) {
                writeOut(STD_ERROR_HANDLE, drvErr + L"\n");
                return 2;
            }
        } else {
            // Check if -Drivers "" was passed explicitly with empty string
            for (int i = 1; i < argc; ++i) {
                const std::wstring low = toLowerAscii(argv[i]);
                if (low == L"-drivers" || low == L"--drivers" || low.rfind(L"-drivers=", 0) == 0 ||
                    low.rfind(L"--drivers=", 0) == 0) {
                    writeOut(STD_ERROR_HANDLE, L"-Drivers cannot be empty.\n");
                    return 2;
                }
            }
        }
        if (!serviceVirtualDisplay.empty() && !isValidVirtualDisplaySpec(serviceVirtualDisplay)) {
            writeOut(STD_ERROR_HANDLE, L"Invalid -ServiceVirtualDisplay value.\n");
            return 2;
        }
        if (!updateManifest.empty() && !isValidHttpUrl(updateManifest)) {
            writeOut(STD_ERROR_HANDLE, L"-UpdateManifest must be an http:// or https:// URL.\n");
            return 2;
        }
        if (!logFile.empty() && trimWide(logFile).empty()) {
            writeOut(STD_ERROR_HANDLE, L"-LogFile cannot be empty.\n");
            return 2;
        }
    }

    // Verify embedded trailer + SHA-256 before any extraction or elevation
    VerifiedBundle bundle;
    std::wstring verifyErr;
    if (!verifySelfBundle(bundle, verifyErr)) {
        writeOut(STD_ERROR_HANDLE, verifyErr + L"\n");
        return 3;
    }

    if (mode == Mode::Verify) {
        writeOut(STD_OUTPUT_HANDLE, L"Verified payload SHA-256: " + bundle.sha256Hex + L"\n");
        return 0;
    }

    if (mode == Mode::Extract) {
        std::wstring extractErr;
        if (!extractPayloadToDir(bundle, extractDir, extractErr)) {
            writeOut(STD_ERROR_HANDLE, extractErr + L"\n");
            return 3;
        }
        return 0;
    }

    if (mode == Mode::Silent && !optDryRun && !isProcessElevated()) {
        std::wstring relaunchArgs;
        for (int i = 1; i < argc; ++i) {
            if (!relaunchArgs.empty()) relaunchArgs.push_back(L' ');
            relaunchArgs += quoteWindowsArg(argv[i]);
        }
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = L"runas";
        sei.lpFile = bundle.exePath.c_str();
        sei.lpParameters = relaunchArgs.c_str();
        sei.nShow = SW_HIDE;
        if (!ShellExecuteExW(&sei) || !sei.hProcess) {
            const DWORD lastErr = GetLastError();
            writeOut(STD_ERROR_HANDLE, L"UAC elevation failed or was canceled.\n");
            return lastErr == ERROR_CANCELLED ? 1223 : 1;
        }
        WaitForSingleObject(sei.hProcess, INFINITE);
        DWORD exitCode = 1;
        GetExitCodeProcess(sei.hProcess, &exitCode);
        CloseHandle(sei.hProcess);
        return static_cast<int>(exitCode);
    }

    std::wstring cacheDir;
    std::wstring cacheErr;
    if (!ensureExtractedCache(bundle, cacheDir, cacheErr)) {
        writeOut(STD_ERROR_HANDLE, cacheErr + L"\n");
        return 3;
    }

    if (mode == Mode::Silent) {
        wchar_t sysDir[MAX_PATH]{};
        if (GetSystemDirectoryW(sysDir, MAX_PATH) == 0) {
            writeOut(STD_ERROR_HANDLE, L"Failed to locate system directory.\n");
            return 1;
        }
        const std::wstring psExe = std::wstring(sysDir) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
        const std::wstring installScript = (std::filesystem::path(cacheDir) / L"install.ps1").wstring();

        std::wstring psCmd = quoteWindowsArg(psExe) + L" -NoProfile -ExecutionPolicy Bypass -File " +
                             quoteWindowsArg(installScript);
        if (!destination.empty()) psCmd += L" -Destination " + quoteWindowsArg(destination);
        TempConfigFileGuard cfgGuard;
        if (hasExplicitConfig) {
            std::wstring cfgArg;
            if (!materialiseConfigArgForPowerShell(explicitConfig, cfgGuard, cfgArg)) {
                writeOut(STD_ERROR_HANDLE, L"Failed to create temporary configuration file.\n");
                return 1;
            }
            psCmd += L" -Config " + quoteWindowsArg(cfgArg);
        }
        if (optService) psCmd += L" -Service";
        if (hasServiceHostArgs) psCmd += L" -ServiceHostArgs " + quoteWindowsArg(serviceHostArgs);
        if (!drivers.empty()) psCmd += L" -Drivers " + quoteWindowsArg(drivers);
        if (optAllowSas) psCmd += L" -AllowSas";
        if (!serviceVirtualDisplay.empty()) {
            psCmd += L" -ServiceVirtualDisplay " + quoteWindowsArg(serviceVirtualDisplay);
        }
        if (!updateManifest.empty()) psCmd += L" -UpdateManifest " + quoteWindowsArg(updateManifest);
        if (optSkipOpenH264) psCmd += L" -SkipOpenH264";
        if (!logFile.empty()) psCmd += L" -LogFile " + quoteWindowsArg(logFile);
        if (optDryRun) psCmd += L" -DryRun";

        return launchChildProcess(psExe, psCmd, true, true);
    }

    // Portable or --install GUI launch
    SetEnvironmentVariableW(L"ASHDESK_BUNDLE_EXE", bundle.exePath.c_str());
    if (hasExplicitConfig) {
        SetEnvironmentVariableW(L"ASHDESK_BUNDLE_CONFIG", explicitConfig.c_str());
    } else {
        SetEnvironmentVariableW(L"ASHDESK_BUNDLE_CONFIG", nullptr);
    }

    const std::wstring appExe = findPortableAppExe(cacheDir);
    std::wstring cmd = quoteWindowsArg(appExe);
    if (mode == Mode::InstallUi) {
        cmd += L" --install-ui";
    }
    if (hasExplicitConfig) {
        cmd += L" --config " + quoteWindowsArg(explicitConfig);
    }

    // Wait when running the test payload so CTest captures deterministic exit code & output,
    // while launching real Qt GUI asynchronously? Wait: waiting on a launched GUI or test payload:
    // If ASHDESK_BUNDLE_WAIT=1 (or test payload), wait; otherwise return 0 right after CreateProcessW!
    const bool shouldWait = !envVar(L"ASHDESK_BUNDLE_WAIT").empty() ||
                            appExe.find(L"test_installer_payload.exe") != std::wstring::npos;
    return launchChildProcess(appExe, cmd, shouldWait, false);
}
