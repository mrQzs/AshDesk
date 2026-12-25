#include "ashdesk_bundle_format.h"
#include "ashdesk_cab_writer.h"

#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace ashdesk::bundle;
using namespace ashdesk::cab;

bool collectStageEntries(const std::filesystem::path &stageDir, std::vector<CabEntry> &entries, std::wstring &err) {
    std::error_code ec;
    if (!std::filesystem::exists(stageDir, ec) || !std::filesystem::is_directory(stageDir, ec)) {
        err = L"Stage directory does not exist: " + stageDir.wstring();
        return false;
    }
    for (std::filesystem::recursive_directory_iterator it(stageDir, ec), end; it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::filesystem::path rel = std::filesystem::relative(it->path(), stageDir, ec);
        if (ec) {
            err = L"Failed to compute relative path for: " + it->path().wstring();
            return false;
        }
        std::wstring normRel;
        if (!validateRelativePath(rel.wstring(), &normRel)) {
            err = L"Unsafe relative path in stage directory: " + rel.wstring();
            return false;
        }
        entries.push_back(CabEntry{it->path().wstring(), wideToUtf8(normRel)});
    }
    if (ec) {
        err = L"Failed to enumerate stage directory: " + stageDir.wstring();
        return false;
    }
    if (entries.empty()) {
        err = L"Stage directory contains no files: " + stageDir.wstring();
        return false;
    }
    std::sort(entries.begin(), entries.end(), [](const CabEntry &a, const CabEntry &b) {
        return a.cabNameUtf8 < b.cabNameUtf8;
    });
    return true;
}

bool appendFileAndComputeHash(HANDLE dst, HANDLE src, uint64_t &outSize, uint8_t outHash[32]) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    DWORD objLen = 0;
    DWORD cbData = 0;
    bool ok = false;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbData, 0) == 0) {
        std::vector<uint8_t> hashObj(objLen);
        BCRYPT_HASH_HANDLE hash = nullptr;
        if (BCryptCreateHash(alg, &hash, hashObj.data(), objLen, nullptr, 0, 0) == 0) {
            std::vector<uint8_t> buf(65536);
            outSize = 0;
            ok = true;
            for (;;) {
                DWORD got = 0;
                if (!ReadFile(src, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) {
                    ok = false;
                    break;
                }
                if (got == 0) break;
                if (BCryptHashData(hash, buf.data(), got, 0) != 0) {
                    ok = false;
                    break;
                }
                DWORD put = 0;
                if (!WriteFile(dst, buf.data(), got, &put, nullptr) || put != got) {
                    ok = false;
                    break;
                }
                outSize += got;
            }
            if (ok && BCryptFinishHash(hash, outHash, 32, 0) != 0) ok = false;
            BCryptDestroyHash(hash);
        }
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok && outSize > 0;
}

} // namespace

int wmain(int argc, wchar_t **argv) {
    std::wstring stubPath;
    std::wstring stageDir;
    std::wstring outPath;

    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--stub" && i + 1 < argc) stubPath = argv[++i];
        else if (arg == L"--stage" && i + 1 < argc) stageDir = argv[++i];
        else if (arg == L"--out" && i + 1 < argc) outPath = argv[++i];
        else {
            std::fwprintf(stderr, L"Usage: ashdesk_pack --stub <stub.exe> --stage <dir> --out <setup.exe>\n");
            return 2;
        }
    }

    if (stubPath.empty() || stageDir.empty() || outPath.empty()) {
        std::fwprintf(stderr, L"Usage: ashdesk_pack --stub <stub.exe> --stage <dir> --out <setup.exe>\n");
        return 2;
    }

    std::vector<CabEntry> entries;
    std::wstring err;
    if (!collectStageEntries(std::filesystem::path(stageDir), entries, err)) {
        std::fwprintf(stderr, L"%ls\n", err.c_str());
        return 1;
    }

    wchar_t tmpDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tmpDir) == 0) {
        std::fwprintf(stderr, L"GetTempPathW failed\n");
        return 1;
    }
    wchar_t tmpCab[MAX_PATH]{};
    if (!GetTempFileNameW(tmpDir, L"apc", 0, tmpCab)) {
        std::fwprintf(stderr, L"GetTempFileNameW failed\n");
        return 1;
    }
    struct CabGuard {
        std::wstring path;
        ~CabGuard() {
            if (!path.empty()) DeleteFileW(path.c_str());
        }
    } cabGuard{tmpCab};

    if (!writeMszipCab(tmpCab, entries, err)) {
        std::fwprintf(stderr, L"CAB creation failed: %ls\n", err.c_str());
        return 1;
    }

    std::error_code ec;
    const std::filesystem::path outFs = std::filesystem::absolute(std::filesystem::path(outPath), ec);
    if (!outFs.parent_path().empty()) {
        std::filesystem::create_directories(outFs.parent_path(), ec);
    }
    const std::wstring outTmp = outFs.wstring() + L".tmp";
    if (!CopyFileW(stubPath.c_str(), outTmp.c_str(), FALSE)) {
        std::fwprintf(stderr, L"Failed to copy stub %ls\n", stubPath.c_str());
        return 1;
    }

    HANDLE hOut = CreateFileW(outTmp.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hOut == INVALID_HANDLE_VALUE) {
        DeleteFileW(outTmp.c_str());
        std::fwprintf(stderr, L"Failed to open output %ls\n", outTmp.c_str());
        return 1;
    }
    LARGE_INTEGER stubEnd{};
    if (!GetFileSizeEx(hOut, &stubEnd) || !SetFilePointerEx(hOut, stubEnd, nullptr, FILE_BEGIN)) {
        CloseHandle(hOut);
        DeleteFileW(outTmp.c_str());
        return 1;
    }

    HANDLE hCab = CreateFileW(tmpCab, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hCab == INVALID_HANDLE_VALUE) {
        CloseHandle(hOut);
        DeleteFileW(outTmp.c_str());
        return 1;
    }

    Trailer trailer{};
    std::memcpy(trailer.magic, kTrailerMagic, sizeof(kTrailerMagic));
    trailer.payloadOffset = static_cast<uint64_t>(stubEnd.QuadPart);
    trailer.version = kTrailerVersion;
    trailer.flags = 0;

    const bool okAppend = appendFileAndComputeHash(hOut, hCab, trailer.payloadSize, trailer.sha256);
    CloseHandle(hCab);

    DWORD trailerPut = 0;
    const bool okTrailer = okAppend && WriteFile(hOut, &trailer, sizeof(trailer), &trailerPut, nullptr) &&
                           trailerPut == sizeof(trailer);
    CloseHandle(hOut);

    if (!okTrailer || !MoveFileExW(outTmp.c_str(), outFs.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(outTmp.c_str());
        std::fwprintf(stderr, L"Failed to finalize bundle %ls\n", outFs.c_str());
        return 1;
    }

    std::wprintf(L"Packed %zu files into %ls (CAB %llu bytes)\n",
                 entries.size(), outFs.c_str(), static_cast<unsigned long long>(trailer.payloadSize));
    return 0;
}
