#pragma once

#include "ashdesk_bundle_format.h"

#include <fci.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace ashdesk::cab {

struct CabEntry {
    std::wstring diskPath;
    std::string cabNameUtf8; // relative path or MSI File key inside CAB
};

namespace detail {

struct FciContext {
    std::wstring tempDir;
    uint32_t tempSeq = 0;
};

inline void *DIAMONDAPI fciAlloc(ULONG cb) {
    return std::malloc(cb);
}

inline void DIAMONDAPI fciFree(void *mem) {
    std::free(mem);
}

inline INT_PTR DIAMONDAPI fciOpen(LPSTR pszFile, int oflag, int /*pmode*/, int *err, void * /*pv*/) {
    const std::wstring wpath = ashdesk::bundle::utf8ToWide(pszFile ? pszFile : "");
    DWORD access = GENERIC_READ;
    if ((oflag & _O_RDWR) != 0) access = GENERIC_READ | GENERIC_WRITE;
    else if ((oflag & _O_WRONLY) != 0) access = GENERIC_WRITE;

    DWORD disp = OPEN_EXISTING;
    if ((oflag & _O_CREAT) != 0) {
        if ((oflag & _O_EXCL) != 0) disp = CREATE_NEW;
        else if ((oflag & _O_TRUNC) != 0) disp = CREATE_ALWAYS;
        else disp = OPEN_ALWAYS;
    } else if ((oflag & _O_TRUNC) != 0) {
        disp = TRUNCATE_EXISTING;
    }

    HANDLE h = CreateFileW(wpath.c_str(), access, FILE_SHARE_READ, nullptr, disp, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (err) *err = static_cast<int>(GetLastError());
        return -1;
    }
    if ((oflag & _O_APPEND) != 0) {
        LARGE_INTEGER zero{};
        SetFilePointerEx(h, zero, nullptr, FILE_END);
    }
    return reinterpret_cast<INT_PTR>(h);
}

inline UINT DIAMONDAPI fciRead(INT_PTR hf, void *memory, UINT cb, int *err, void * /*pv*/) {
    DWORD got = 0;
    if (!ReadFile(reinterpret_cast<HANDLE>(hf), memory, cb, &got, nullptr)) {
        if (err) *err = static_cast<int>(GetLastError());
        return static_cast<UINT>(-1);
    }
    return got;
}

inline UINT DIAMONDAPI fciWrite(INT_PTR hf, void *memory, UINT cb, int *err, void * /*pv*/) {
    DWORD put = 0;
    if (!WriteFile(reinterpret_cast<HANDLE>(hf), memory, cb, &put, nullptr) || put != cb) {
        if (err) *err = static_cast<int>(GetLastError());
        return static_cast<UINT>(-1);
    }
    return put;
}

inline int DIAMONDAPI fciClose(INT_PTR hf, int *err, void * /*pv*/) {
    if (!CloseHandle(reinterpret_cast<HANDLE>(hf))) {
        if (err) *err = static_cast<int>(GetLastError());
        return -1;
    }
    return 0;
}

inline long DIAMONDAPI fciSeek(INT_PTR hf, long dist, int seektype, int *err, void * /*pv*/) {
    DWORD method = FILE_BEGIN;
    if (seektype == SEEK_CUR) method = FILE_CURRENT;
    else if (seektype == SEEK_END) method = FILE_END;
    LARGE_INTEGER in{};
    in.QuadPart = dist;
    LARGE_INTEGER out{};
    if (!SetFilePointerEx(reinterpret_cast<HANDLE>(hf), in, &out, method)) {
        if (err) *err = static_cast<int>(GetLastError());
        return -1;
    }
    return static_cast<long>(out.QuadPart);
}

inline int DIAMONDAPI fciDelete(LPSTR pszFile, int *err, void * /*pv*/) {
    const std::wstring wpath = ashdesk::bundle::utf8ToWide(pszFile ? pszFile : "");
    if (!DeleteFileW(wpath.c_str())) {
        if (err) *err = static_cast<int>(GetLastError());
        return -1;
    }
    return 0;
}

inline BOOL DIAMONDAPI fciTempFile(char *pszTempName, int cbTempName, void *pv) {
    auto *ctx = static_cast<FciContext *>(pv);
    wchar_t tmpFile[MAX_PATH]{};
    if (!GetTempFileNameW(ctx->tempDir.c_str(), L"ash", 0, tmpFile)) return FALSE;
    DeleteFileW(tmpFile);
    const std::string utf8 = ashdesk::bundle::wideToUtf8(tmpFile);
    if (utf8.empty() || static_cast<int>(utf8.size() + 1) > cbTempName) return FALSE;
    std::memcpy(pszTempName, utf8.c_str(), utf8.size() + 1);
    return TRUE;
}

inline BOOL DIAMONDAPI fciGetNextCab(PCCAB /*pccab*/, ULONG /*cbPrevCab*/, void * /*pv*/) {
    return FALSE;
}

inline int DIAMONDAPI fciFilePlaced(PCCAB /*pccab*/, LPSTR /*pszFile*/, long /*cbFile*/, BOOL /*fContinuation*/, void * /*pv*/) {
    return 0;
}

inline INT_PTR DIAMONDAPI fciGetOpenInfo(LPSTR pszName, USHORT *pdate, USHORT *ptime, USHORT *pattribs, int *err, void *pv) {
    const std::wstring wpath = ashdesk::bundle::utf8ToWide(pszName ? pszName : "");
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(wpath.c_str(), GetFileExInfoStandard, &fad)) {
        FILETIME localFt{};
        FileTimeToLocalFileTime(&fad.ftLastWriteTime, &localFt);
        FileTimeToDosDateTime(&localFt, pdate, ptime);
        *pattribs = static_cast<USHORT>(fad.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN |
                                                                FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE));
    } else {
        *pdate = 0;
        *ptime = 0;
        *pattribs = _A_ARCH;
    }
    return fciOpen(pszName, _O_RDONLY | _O_BINARY, 0, err, pv);
}

inline long DIAMONDAPI fciStatus(UINT /*typeStatus*/, ULONG /*cb1*/, ULONG /*cb2*/, void * /*pv*/) {
    return 0;
}

} // namespace detail

inline bool writeMszipCab(const std::wstring &outCabPath, const std::vector<CabEntry> &entries, std::wstring &outError) {
    std::error_code ec;
    const std::filesystem::path outFs = std::filesystem::absolute(std::filesystem::path(outCabPath), ec);
    if (!outFs.parent_path().empty()) {
        std::filesystem::create_directories(outFs.parent_path(), ec);
    }

    wchar_t tempBuf[MAX_PATH]{};
    DWORD tempLen = GetTempPathW(MAX_PATH, tempBuf);
    if (tempLen == 0 || tempLen >= MAX_PATH) {
        outError = L"GetTempPathW failed";
        return false;
    }
    detail::FciContext ctx{std::wstring(tempBuf)};

    CCAB cab{};
    cab.cb = 0x7FFFFFFF;
    cab.cbFolderThresh = 0x7FFFFFFF;
    cab.iCab = 1;
    cab.iDisk = 1;
    cab.setID = 12345;

    const std::string dirUtf8 = ashdesk::bundle::wideToUtf8(outFs.parent_path().wstring() + L"\\");
    const std::string nameUtf8 = ashdesk::bundle::wideToUtf8(outFs.filename().wstring());
    if (dirUtf8.size() >= CB_MAX_CAB_PATH || nameUtf8.size() >= CB_MAX_CABINET_NAME) {
        outError = L"Output CAB path too long";
        return false;
    }
    std::snprintf(cab.szCabPath, sizeof(cab.szCabPath), "%s", dirUtf8.c_str());
    std::snprintf(cab.szCab, sizeof(cab.szCab), "%s", nameUtf8.c_str());
    std::snprintf(cab.szDisk, sizeof(cab.szDisk), "AshDesk");

    ERF erf{};
    HFCI hfci = FCICreate(&erf, detail::fciFilePlaced, detail::fciAlloc, detail::fciFree,
                          detail::fciOpen, detail::fciRead, detail::fciWrite, detail::fciClose,
                          detail::fciSeek, detail::fciDelete, detail::fciTempFile, &cab, &ctx);
    if (!hfci) {
        outError = L"FCICreate failed (erfOper=" + std::to_wstring(erf.erfOper) + L")";
        return false;
    }

    bool ok = true;
    for (const CabEntry &e : entries) {
        std::string srcUtf8 = ashdesk::bundle::wideToUtf8(e.diskPath);
        std::string dstUtf8 = e.cabNameUtf8;
        if (srcUtf8.empty() || dstUtf8.empty()) {
            outError = L"Empty CAB entry path";
            ok = false;
            break;
        }
        if (!FCIAddFile(hfci, srcUtf8.data(), dstUtf8.data(), FALSE,
                        detail::fciGetNextCab, detail::fciStatus, detail::fciGetOpenInfo, tcompTYPE_MSZIP)) {
            outError = L"FCIAddFile failed for " + e.diskPath + L" (erfOper=" + std::to_wstring(erf.erfOper) + L")";
            ok = false;
            break;
        }
    }

    if (ok && !FCIFlushCabinet(hfci, FALSE, detail::fciGetNextCab, detail::fciStatus)) {
        outError = L"FCIFlushCabinet failed (erfOper=" + std::to_wstring(erf.erfOper) + L")";
        ok = false;
    }
    if (!FCIDestroy(hfci) && ok) {
        outError = L"FCIDestroy failed";
        ok = false;
    }
    return ok;
}

} // namespace ashdesk::cab
