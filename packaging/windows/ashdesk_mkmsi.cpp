#include "ashdesk_bundle_format.h"
#include "ashdesk_cab_writer.h"

#include <objbase.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace ashdesk::bundle;
using namespace ashdesk::cab;

std::wstring deterministicGuid(const std::string &seed) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    uint8_t hash[32]{};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        DWORD objLen = 0, cbData = 0;
        if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbData, 0) == 0) {
            std::vector<uint8_t> obj(objLen);
            BCRYPT_HASH_HANDLE h = nullptr;
            if (BCryptCreateHash(alg, &h, obj.data(), objLen, nullptr, 0, 0) == 0) {
                BCryptHashData(h, reinterpret_cast<PUCHAR>(const_cast<char *>(seed.data())),
                               static_cast<ULONG>(seed.size()), 0);
                BCryptFinishHash(h, hash, sizeof(hash), 0);
                BCryptDestroyHash(h);
            }
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    hash[6] = static_cast<uint8_t>((hash[6] & 0x0F) | 0x50);
    hash[8] = static_cast<uint8_t>((hash[8] & 0x3F) | 0x80);
    wchar_t buf[40]{};
    std::swprintf(buf, 40, L"{%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
                  hash[0], hash[1], hash[2], hash[3], hash[4], hash[5], hash[6], hash[7],
                  hash[8], hash[9], hash[10], hash[11], hash[12], hash[13], hash[14], hash[15]);
    return buf;
}

std::wstring randomGuid() {
    uint8_t rnd[16]{};
    BCryptGenRandom(nullptr, rnd, sizeof(rnd), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    rnd[6] = static_cast<uint8_t>((rnd[6] & 0x0F) | 0x40);
    rnd[8] = static_cast<uint8_t>((rnd[8] & 0x3F) | 0x80);
    wchar_t buf[40]{};
    std::swprintf(buf, 40, L"{%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
                  rnd[0], rnd[1], rnd[2], rnd[3], rnd[4], rnd[5], rnd[6], rnd[7],
                  rnd[8], rnd[9], rnd[10], rnd[11], rnd[12], rnd[13], rnd[14], rnd[15]);
    return buf;
}

bool execSql(MSIHANDLE hDb, const wchar_t *sql, MSIHANDLE hRec = 0) {
    PMSIHANDLE hView;
    UINT rc = MsiDatabaseOpenViewW(hDb, sql, &hView);
    if (rc != ERROR_SUCCESS) {
        std::fwprintf(stderr, L"MsiDatabaseOpenViewW failed (%u): %ls\n", rc, sql);
        return false;
    }
    rc = MsiViewExecute(hView, hRec);
    if (rc != ERROR_SUCCESS) {
        std::fwprintf(stderr, L"MsiViewExecute failed (%u): %ls\n", rc, sql);
        return false;
    }
    return true;
}

bool insertStreamRow(MSIHANDLE hDb, const wchar_t *sql, const std::wstring &name, const std::wstring &filePath) {
    PMSIHANDLE hRec = MsiCreateRecord(2);
    if (!hRec) return false;
    if (MsiRecordSetStringW(hRec, 1, name.c_str()) != ERROR_SUCCESS) return false;
    if (MsiRecordSetStreamW(hRec, 2, filePath.c_str()) != ERROR_SUCCESS) {
        std::fwprintf(stderr, L"MsiRecordSetStreamW failed for %ls\n", filePath.c_str());
        return false;
    }
    return execSql(hDb, sql, hRec);
}

bool isValidShortSegment(const std::wstring &s) {
    if (s.empty() || s.size() > 8) return false;
    for (wchar_t c : s) {
        const bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') ||
                        c == L'_' || c == L'-';
        if (!ok) return false;
    }
    return true;
}

std::wstring makeMsiShortLongDir(size_t index, const std::wstring &name) {
    if (isValidShortSegment(name)) return name;
    wchar_t shortBuf[16]{};
    std::swprintf(shortBuf, 16, L"D%05zu", index);
    return std::wstring(shortBuf) + L"|" + name;
}

std::wstring makeMsiShortLongFile(int seq, const std::wstring &filename) {
    const size_t dot = filename.rfind(L'.');
    const std::wstring base = (dot == std::wstring::npos) ? filename : filename.substr(0, dot);
    const std::wstring ext = (dot == std::wstring::npos) ? L"" : filename.substr(dot + 1);
    if (isValidShortSegment(base) && (ext.empty() || (ext.size() <= 3 && isValidShortSegment(ext)))) {
        return filename;
    }
    std::wstring shortExt;
    for (wchar_t c : ext) {
        if ((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9')) {
            shortExt.push_back(c);
            if (shortExt.size() == 3) break;
        }
    }
    wchar_t shortBuf[24]{};
    if (shortExt.empty()) std::swprintf(shortBuf, 24, L"F%05d", seq);
    else std::swprintf(shortBuf, 24, L"F%05d.%ls", seq, shortExt.c_str());
    return std::wstring(shortBuf) + L"|" + filename;
}

struct StagedFile {
    std::wstring diskPath;
    std::wstring relPath;
    std::wstring dirKey;
    std::wstring fileKey;
    std::wstring compKey;
    std::wstring compGuid;
    std::wstring fileNameCol;
    DWORD fileSize = 0;
    int sequence = 0;
};

struct StagedDir {
    std::wstring dirKey;
    std::wstring parentKey;
    std::wstring defaultDir;
};

bool collectStageTree(const std::filesystem::path &stageDir, std::vector<StagedDir> &dirs,
                      std::vector<StagedFile> &files, std::wstring &ashdeskExeComp, std::wstring &ashdeskExeFile) {
    std::error_code ec;
    if (!std::filesystem::exists(stageDir, ec) || !std::filesystem::is_directory(stageDir, ec)) {
        std::fwprintf(stderr, L"Stage directory does not exist: %ls\n", stageDir.c_str());
        return false;
    }

    std::map<std::wstring, std::wstring> relDirToKey;
    relDirToKey[L""] = L"INSTALLFOLDER";

    std::vector<std::filesystem::path> relFiles;
    for (std::filesystem::recursive_directory_iterator it(stageDir, ec), end; it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::filesystem::path rel = std::filesystem::relative(it->path(), stageDir, ec);
        if (ec) return false;
        std::wstring normRel;
        if (!validateRelativePath(rel.wstring(), &normRel)) {
            std::fwprintf(stderr, L"Unsafe path in stage: %ls\n", rel.c_str());
            return false;
        }
        relFiles.emplace_back(normRel);
    }
    if (ec || relFiles.empty()) {
        std::fwprintf(stderr, L"No files found in stage directory: %ls\n", stageDir.c_str());
        return false;
    }
    std::sort(relFiles.begin(), relFiles.end(), [](const auto &a, const auto &b) {
        return a.wstring() < b.wstring();
    });

    auto ensureDirChain = [&](const std::filesystem::path &relDir) -> std::wstring {
        std::wstring cur;
        std::wstring parentKey = L"INSTALLFOLDER";
        for (const auto &part : relDir) {
            const std::wstring seg = part.wstring();
            if (seg.empty() || seg == L".") continue;
            cur = cur.empty() ? seg : (cur + L"\\" + seg);
            auto it = relDirToKey.find(cur);
            if (it == relDirToKey.end()) {
                const size_t idx = dirs.size() + 1;
                wchar_t keyBuf[32]{};
                std::swprintf(keyBuf, 32, L"DIR_%04zu", idx);
                std::wstring key = keyBuf;
                dirs.push_back(StagedDir{key, parentKey, makeMsiShortLongDir(idx, seg)});
                relDirToKey[cur] = key;
                parentKey = key;
            } else {
                parentKey = it->second;
            }
        }
        return parentKey;
    };

    int seq = 0;
    for (const auto &rel : relFiles) {
        ++seq;
        const std::filesystem::path full = stageDir / rel;
        const std::uintmax_t fsize = std::filesystem::file_size(full, ec);
        if (ec || fsize > 0x7FFFFFFFULL) {
            std::fwprintf(stderr, L"File size invalid or >2GB: %ls\n", full.c_str());
            return false;
        }
        const std::wstring dirKey = ensureDirChain(rel.parent_path());
        wchar_t fKey[32]{};
        wchar_t cKey[32]{};
        std::swprintf(fKey, 32, L"FIL_%05d", seq);
        std::swprintf(cKey, 32, L"CMP_%05d", seq);
        const std::wstring relStr = rel.wstring();
        const std::wstring compGuid = deterministicGuid("AshDesk.Component:" + wideToUtf8(relStr));
        const std::wstring fnameCol = makeMsiShortLongFile(seq, rel.filename().wstring());

        std::wstring lowRel = relStr;
        for (wchar_t &c : lowRel) {
            if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        }
        if (lowRel == L"bin\\ashdesk.exe") {
            ashdeskExeComp = cKey;
            ashdeskExeFile = fKey;
        }

        files.push_back(StagedFile{full.wstring(), relStr, dirKey, fKey, cKey, compGuid, fnameCol,
                                   static_cast<DWORD>(fsize), seq});
    }
    return true;
}

bool insertProperty(MSIHANDLE hDb, const wchar_t *name, const std::wstring &value) {
    PMSIHANDLE hRec = MsiCreateRecord(2);
    MsiRecordSetStringW(hRec, 1, name);
    MsiRecordSetStringW(hRec, 2, value.c_str());
    return execSql(hDb, L"INSERT INTO Property (Property, Value) VALUES (?, ?)", hRec);
}

bool insertDirectory(MSIHANDLE hDb, const std::wstring &dir, const std::wstring &parent, const std::wstring &defDir) {
    PMSIHANDLE hRec = MsiCreateRecord(3);
    MsiRecordSetStringW(hRec, 1, dir.c_str());
    if (!parent.empty()) MsiRecordSetStringW(hRec, 2, parent.c_str());
    MsiRecordSetStringW(hRec, 3, defDir.c_str());
    return execSql(hDb, L"INSERT INTO Directory (Directory, Directory_Parent, DefaultDir) VALUES (?, ?, ?)", hRec);
}

bool insertSequenceRow(MSIHANDLE hDb, const wchar_t *table, const wchar_t *action, const wchar_t *cond, int seq) {
    PMSIHANDLE hRec = MsiCreateRecord(3);
    MsiRecordSetStringW(hRec, 1, action);
    if (cond && *cond) MsiRecordSetStringW(hRec, 2, cond);
    MsiRecordSetInteger(hRec, 3, seq);
    std::wstring sql = std::wstring(L"INSERT INTO ") + table + L" (Action, Condition, Sequence) VALUES (?, ?, ?)";
    return execSql(hDb, sql.c_str(), hRec);
}

bool insertCustomAction(MSIHANDLE hDb, const wchar_t *action, int type, const wchar_t *source, const wchar_t *target) {
    PMSIHANDLE hRec = MsiCreateRecord(4);
    MsiRecordSetStringW(hRec, 1, action);
    MsiRecordSetInteger(hRec, 2, type);
    MsiRecordSetStringW(hRec, 3, source);
    MsiRecordSetStringW(hRec, 4, target);
    return execSql(hDb, L"INSERT INTO CustomAction (Action, Type, Source, Target) VALUES (?, ?, ?, ?)", hRec);
}

} // namespace

int wmain(int argc, wchar_t **argv) {
    std::wstring stageDir;
    std::wstring caDllPath;
    std::wstring version = L"0.1.0";
    std::wstring outPath;

    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--stage" && i + 1 < argc) stageDir = argv[++i];
        else if (arg == L"--ca-dll" && i + 1 < argc) caDllPath = argv[++i];
        else if (arg == L"--version" && i + 1 < argc) version = argv[++i];
        else if (arg == L"--out" && i + 1 < argc) outPath = argv[++i];
        else {
            std::fwprintf(stderr,
                          L"Usage: ashdesk_mkmsi --stage <dir> --ca-dll <ashdesk_msica.dll> --version <X.Y.Z> --out <out.msi>\n");
            return 2;
        }
    }

    if (stageDir.empty() || caDllPath.empty() || outPath.empty()) {
        std::fwprintf(stderr,
                      L"Usage: ashdesk_mkmsi --stage <dir> --ca-dll <ashdesk_msica.dll> --version <X.Y.Z> --out <out.msi>\n");
        return 2;
    }

    if (GetFileAttributesW(caDllPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::fwprintf(stderr, L"CustomAction DLL does not exist: %ls\n", caDllPath.c_str());
        return 1;
    }

    std::vector<StagedDir> dirs;
    std::vector<StagedFile> files;
    std::wstring ashdeskExeComp;
    std::wstring ashdeskExeFile;
    if (!collectStageTree(std::filesystem::path(stageDir), dirs, files, ashdeskExeComp, ashdeskExeFile)) {
        return 1;
    }

    // Build Data1.cab using exact MSI File keys in ascending Sequence order
    wchar_t tmpDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tmpDir) == 0) return 1;
    wchar_t tmpCab[MAX_PATH]{};
    if (!GetTempFileNameW(tmpDir, L"amc", 0, tmpCab)) return 1;
    struct FileGuard {
        std::wstring path;
        ~FileGuard() {
            if (!path.empty()) DeleteFileW(path.c_str());
        }
    } cabGuard{tmpCab};

    std::vector<CabEntry> cabEntries;
    cabEntries.reserve(files.size());
    for (const StagedFile &f : files) {
        cabEntries.push_back(CabEntry{f.diskPath, wideToUtf8(f.fileKey)});
    }
    std::wstring cabErr;
    if (!writeMszipCab(tmpCab, cabEntries, cabErr)) {
        std::fwprintf(stderr, L"Failed to create Data1.cab: %ls\n", cabErr.c_str());
        return 1;
    }

    std::error_code ec;
    const std::filesystem::path outFs = std::filesystem::absolute(std::filesystem::path(outPath), ec);
    if (!outFs.parent_path().empty()) {
        std::filesystem::create_directories(outFs.parent_path(), ec);
    }
    const std::wstring outTmp = outFs.wstring() + L".tmp";
    DeleteFileW(outTmp.c_str());

    PMSIHANDLE hDb;
    const UINT openRc = MsiOpenDatabaseW(outTmp.c_str(), MSIDBOPEN_CREATE, &hDb);
    if (openRc != ERROR_SUCCESS) {
        std::fwprintf(stderr, L"MsiOpenDatabaseW failed (%u) for %ls\n", openRc, outTmp.c_str());
        return 1;
    }

    bool ok = true;
    // Create standard MSI tables
    ok = ok && execSql(hDb, L"CREATE TABLE Property (Property CHAR(72) NOT NULL, Value CHAR(0) NOT NULL PRIMARY KEY Property)");
    ok = ok && execSql(hDb, L"CREATE TABLE Directory (Directory CHAR(72) NOT NULL, Directory_Parent CHAR(72), DefaultDir CHAR(255) NOT NULL PRIMARY KEY Directory)");
    ok = ok && execSql(hDb, L"CREATE TABLE Feature (Feature CHAR(38) NOT NULL, Feature_Parent CHAR(38), Title CHAR(64), Description CHAR(255), Display SHORT, Level SHORT NOT NULL, Directory_ CHAR(72), Attributes SHORT NOT NULL PRIMARY KEY Feature)");
    ok = ok && execSql(hDb, L"CREATE TABLE Component (Component CHAR(72) NOT NULL, ComponentId CHAR(38), Directory_ CHAR(72) NOT NULL, Attributes SHORT NOT NULL, Condition CHAR(255), KeyPath CHAR(72) PRIMARY KEY Component)");
    ok = ok && execSql(hDb, L"CREATE TABLE FeatureComponents (Feature_ CHAR(38) NOT NULL, Component_ CHAR(72) NOT NULL PRIMARY KEY Feature_, Component_)");
    ok = ok && execSql(hDb, L"CREATE TABLE File (File CHAR(72) NOT NULL, Component_ CHAR(72) NOT NULL, FileName CHAR(255) NOT NULL, FileSize LONG NOT NULL, Version CHAR(72), Language CHAR(20), Attributes SHORT, Sequence SHORT NOT NULL PRIMARY KEY File)");
    ok = ok && execSql(hDb, L"CREATE TABLE Media (DiskId SHORT NOT NULL, LastSequence SHORT NOT NULL, DiskPrompt CHAR(64), Cabinet CHAR(255), VolumeLabel CHAR(32), Source CHAR(72) PRIMARY KEY DiskId)");
    ok = ok && execSql(hDb, L"CREATE TABLE Upgrade (UpgradeCode CHAR(38) NOT NULL, VersionMin CHAR(20), VersionMax CHAR(20), Language CHAR(20), Attributes LONG NOT NULL, Remove CHAR(255), ActionProperty CHAR(72) NOT NULL PRIMARY KEY UpgradeCode, VersionMin, VersionMax, Language, Attributes)");
    ok = ok && execSql(hDb, L"CREATE TABLE LaunchCondition (Condition CHAR(255) NOT NULL, Description CHAR(255) NOT NULL PRIMARY KEY Condition)");
    ok = ok && execSql(hDb, L"CREATE TABLE Binary (Name CHAR(72) NOT NULL, Data OBJECT NOT NULL PRIMARY KEY Name)");
    ok = ok && execSql(hDb, L"CREATE TABLE CustomAction (Action CHAR(72) NOT NULL, Type SHORT NOT NULL, Source CHAR(72), Target CHAR(0) PRIMARY KEY Action)");
    ok = ok && execSql(hDb, L"CREATE TABLE InstallExecuteSequence (Action CHAR(72) NOT NULL, Condition CHAR(255), Sequence SHORT PRIMARY KEY Action)");
    ok = ok && execSql(hDb, L"CREATE TABLE InstallUISequence (Action CHAR(72) NOT NULL, Condition CHAR(255), Sequence SHORT PRIMARY KEY Action)");
    ok = ok && execSql(hDb, L"CREATE TABLE AdminExecuteSequence (Action CHAR(72) NOT NULL, Condition CHAR(255), Sequence SHORT PRIMARY KEY Action)");
    ok = ok && execSql(hDb, L"CREATE TABLE AdminUISequence (Action CHAR(72) NOT NULL, Condition CHAR(255), Sequence SHORT PRIMARY KEY Action)");
    if (!ashdeskExeComp.empty()) {
        ok = ok && execSql(hDb, L"CREATE TABLE Shortcut (Shortcut CHAR(72) NOT NULL, Directory_ CHAR(72) NOT NULL, Name CHAR(128) NOT NULL, Component_ CHAR(72) NOT NULL, Target CHAR(72) NOT NULL, Arguments CHAR(255), Description CHAR(255), Hotkey SHORT, Icon_ CHAR(72), IconIndex SHORT, ShowCmd SHORT, WkDir CHAR(72) PRIMARY KEY Shortcut)");
    }

    // Properties
    const std::wstring productCode = deterministicGuid("AshDesk.ProductCode:" + wideToUtf8(version));
    const std::wstring upgradeCode = L"{7A3E4C91-5F2B-4E18-9D0A-8B6C1E4F2001}";
    ok = ok && insertProperty(hDb, L"ProductCode", productCode);
    ok = ok && insertProperty(hDb, L"UpgradeCode", upgradeCode);
    ok = ok && insertProperty(hDb, L"ProductName", L"AshDesk");
    ok = ok && insertProperty(hDb, L"Manufacturer", L"AshDesk");
    ok = ok && insertProperty(hDb, L"ProductVersion", version);
    ok = ok && insertProperty(hDb, L"ProductLanguage", L"1033");
    ok = ok && insertProperty(hDb, L"ALLUSERS", L"1");
    ok = ok && insertProperty(hDb, L"ARPNOMODIFY", L"1");
    ok = ok && insertProperty(hDb, L"ARPNOREPAIR", L"1");
    ok = ok && insertProperty(hDb, L"MSIFASTINSTALL", L"7");
    ok = ok && insertProperty(
                   hDb, L"SecureCustomProperties",
                   L"INSTALLFOLDER;CONFIG;ASHDESK_CONFIG;INSTALLSERVICE;DRIVERS;ALLOWSAS;SKIPOPENH264;SERVICEHOSTARGS;"
                   L"SERVICEVIRTUALDISPLAY;UPDATEMANIFEST;PREVIOUSVERSIONSINSTALLED;NEWERVERSIONDETECTED");

    // Directories: "AshDesk:." installs to ProgramFiles64\AshDesk on /i and extracts directly to TARGETDIR on /a
    ok = ok && insertDirectory(hDb, L"TARGETDIR", L"", L"SourceDir");
    ok = ok && insertDirectory(hDb, L"ProgramFiles64Folder", L"TARGETDIR", L".");
    ok = ok && insertDirectory(hDb, L"INSTALLFOLDER", L"ProgramFiles64Folder", L"AshDesk:.");
    ok = ok && insertDirectory(hDb, L"ProgramMenuFolder", L"TARGETDIR", L".");
    for (const StagedDir &d : dirs) {
        ok = ok && insertDirectory(hDb, d.dirKey, d.parentKey, d.defaultDir);
    }

    // Feature
    {
        PMSIHANDLE hRec = MsiCreateRecord(8);
        MsiRecordSetStringW(hRec, 1, L"MainFeature");
        MsiRecordSetStringW(hRec, 3, L"AshDesk");
        MsiRecordSetStringW(hRec, 4, L"AshDesk Remote Desktop");
        MsiRecordSetInteger(hRec, 5, 1);
        MsiRecordSetInteger(hRec, 6, 1);
        MsiRecordSetStringW(hRec, 7, L"INSTALLFOLDER");
        MsiRecordSetInteger(hRec, 8, 0);
        ok = ok && execSql(hDb, L"INSERT INTO Feature (Feature, Feature_Parent, Title, Description, Display, Level, Directory_, Attributes) VALUES (?, ?, ?, ?, ?, ?, ?, ?)", hRec);
    }

    // Components, FeatureComponents, Files
    for (const StagedFile &f : files) {
        {
            PMSIHANDLE hRec = MsiCreateRecord(6);
            MsiRecordSetStringW(hRec, 1, f.compKey.c_str());
            MsiRecordSetStringW(hRec, 2, f.compGuid.c_str());
            MsiRecordSetStringW(hRec, 3, f.dirKey.c_str());
            MsiRecordSetInteger(hRec, 4, msidbComponentAttributes64bit);
            MsiRecordSetStringW(hRec, 6, f.fileKey.c_str());
            ok = ok && execSql(hDb, L"INSERT INTO Component (Component, ComponentId, Directory_, Attributes, Condition, KeyPath) VALUES (?, ?, ?, ?, ?, ?)", hRec);
        }
        {
            PMSIHANDLE hRec = MsiCreateRecord(2);
            MsiRecordSetStringW(hRec, 1, L"MainFeature");
            MsiRecordSetStringW(hRec, 2, f.compKey.c_str());
            ok = ok && execSql(hDb, L"INSERT INTO FeatureComponents (Feature_, Component_) VALUES (?, ?)", hRec);
        }
        {
            PMSIHANDLE hRec = MsiCreateRecord(8);
            MsiRecordSetStringW(hRec, 1, f.fileKey.c_str());
            MsiRecordSetStringW(hRec, 2, f.compKey.c_str());
            MsiRecordSetStringW(hRec, 3, f.fileNameCol.c_str());
            MsiRecordSetInteger(hRec, 4, static_cast<int>(f.fileSize));
            MsiRecordSetInteger(hRec, 7, 0);
            MsiRecordSetInteger(hRec, 8, f.sequence);
            ok = ok && execSql(hDb, L"INSERT INTO File (File, Component_, FileName, FileSize, Version, Language, Attributes, Sequence) VALUES (?, ?, ?, ?, ?, ?, ?, ?)", hRec);
        }
    }

    // Start Menu Shortcut if bin\ashdesk.exe is staged
    if (!ashdeskExeComp.empty()) {
        PMSIHANDLE hRec = MsiCreateRecord(12);
        MsiRecordSetStringW(hRec, 1, L"AshDeskStartShortcut");
        MsiRecordSetStringW(hRec, 2, L"ProgramMenuFolder");
        MsiRecordSetStringW(hRec, 3, L"AshDesk");
        MsiRecordSetStringW(hRec, 4, ashdeskExeComp.c_str());
        const std::wstring target = L"[#" + ashdeskExeFile + L"]";
        MsiRecordSetStringW(hRec, 5, target.c_str());
        MsiRecordSetStringW(hRec, 7, L"AshDesk Remote Desktop");
        MsiRecordSetStringW(hRec, 12, L"INSTALLFOLDER");
        ok = ok && execSql(hDb, L"INSERT INTO Shortcut (Shortcut, Directory_, Name, Component_, Target, Arguments, Description, Hotkey, Icon_, IconIndex, ShowCmd, WkDir) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", hRec);
    }

    // Media
    {
        PMSIHANDLE hRec = MsiCreateRecord(6);
        MsiRecordSetInteger(hRec, 1, 1);
        MsiRecordSetInteger(hRec, 2, static_cast<int>(files.size()));
        MsiRecordSetStringW(hRec, 4, L"#Data1.cab");
        ok = ok && execSql(hDb, L"INSERT INTO Media (DiskId, LastSequence, DiskPrompt, Cabinet, VolumeLabel, Source) VALUES (?, ?, ?, ?, ?, ?)", hRec);
    }

    // Upgrade + LaunchCondition
    {
        PMSIHANDLE hRec = MsiCreateRecord(7);
        MsiRecordSetStringW(hRec, 1, upgradeCode.c_str());
        MsiRecordSetStringW(hRec, 2, L"0.0.0");
        MsiRecordSetStringW(hRec, 3, version.c_str());
        MsiRecordSetInteger(hRec, 5, msidbUpgradeAttributesVersionMinInclusive);
        MsiRecordSetStringW(hRec, 7, L"PREVIOUSVERSIONSINSTALLED");
        ok = ok && execSql(hDb, L"INSERT INTO Upgrade (UpgradeCode, VersionMin, VersionMax, Language, Attributes, Remove, ActionProperty) VALUES (?, ?, ?, ?, ?, ?, ?)", hRec);
    }
    {
        PMSIHANDLE hRec = MsiCreateRecord(7);
        MsiRecordSetStringW(hRec, 1, upgradeCode.c_str());
        MsiRecordSetStringW(hRec, 2, version.c_str());
        MsiRecordSetInteger(hRec, 5, msidbUpgradeAttributesOnlyDetect);
        MsiRecordSetStringW(hRec, 7, L"NEWERVERSIONDETECTED");
        ok = ok && execSql(hDb, L"INSERT INTO Upgrade (UpgradeCode, VersionMin, VersionMax, Language, Attributes, Remove, ActionProperty) VALUES (?, ?, ?, ?, ?, ?, ?)", hRec);
    }
    {
        PMSIHANDLE hRec = MsiCreateRecord(2);
        MsiRecordSetStringW(hRec, 1, L"NOT NEWERVERSIONDETECTED");
        MsiRecordSetStringW(hRec, 2, L"A newer version of AshDesk is already installed.");
        ok = ok && execSql(hDb, L"INSERT INTO LaunchCondition (Condition, Description) VALUES (?, ?)", hRec);
    }

    // Embedded Binary (ashdesk_msica.dll) & _Streams (Data1.cab)
    ok = ok && insertStreamRow(hDb, L"INSERT INTO Binary (Name, Data) VALUES (?, ?)", L"AshMsiCa", caDllPath);
    ok = ok && insertStreamRow(hDb, L"INSERT INTO _Streams (Name, Data) VALUES (?, ?)", L"Data1.cab", tmpCab);

    // CustomActions
    ok = ok && insertCustomAction(hDb, L"AshValidateConfig", msidbCustomActionTypeDll, L"AshMsiCa", L"AshValidateConfig");
    ok = ok && insertCustomAction(
                   hDb, L"AshSetPostInstallData", msidbCustomActionTypeTextData | msidbCustomActionTypeProperty,
                   L"AshPostInstall",
                   L"INSTALLFOLDER=[INSTALLFOLDER]\nCONFIG=[CONFIG]\nASHDESK_CONFIG=[ASHDESK_CONFIG]\n"
                   L"INSTALLSERVICE=[INSTALLSERVICE]\nALLOWSAS=[ALLOWSAS]\nDRIVERS=[DRIVERS]\n"
                   L"SKIPOPENH264=[SKIPOPENH264]\nSERVICEHOSTARGS=[SERVICEHOSTARGS]\n"
                   L"SERVICEVIRTUALDISPLAY=[SERVICEVIRTUALDISPLAY]\nUPDATEMANIFEST=[UPDATEMANIFEST]");
    ok = ok && insertCustomAction(hDb, L"AshPostInstall",
                                  msidbCustomActionTypeDll | msidbCustomActionTypeInScript | msidbCustomActionTypeNoImpersonate,
                                  L"AshMsiCa", L"AshPostInstall");
    ok = ok && insertCustomAction(hDb, L"AshSetPreUninstallData",
                                  msidbCustomActionTypeTextData | msidbCustomActionTypeProperty, L"AshPreUninstall",
                                  L"INSTALLFOLDER=[INSTALLFOLDER]\nUPGRADING=[UPGRADINGPRODUCTCODE]");
    ok = ok && insertCustomAction(hDb, L"AshSetArpLocation",
                                  msidbCustomActionTypeTextData | msidbCustomActionTypeProperty, L"ARPINSTALLLOCATION",
                                  L"[INSTALLFOLDER]");
    ok = ok && insertCustomAction(hDb, L"AshPreUninstall",
                                  msidbCustomActionTypeDll | msidbCustomActionTypeInScript | msidbCustomActionTypeNoImpersonate,
                                  L"AshMsiCa", L"AshPreUninstall");

    // InstallExecuteSequence
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"FindRelatedProducts", nullptr, 100);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"LaunchConditions", nullptr, 400);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"AppSearch", nullptr, 500);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"ValidateProductID", nullptr, 700);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"CostInitialize", nullptr, 800);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"FileCost", nullptr, 900);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"CostFinalize", nullptr, 1000);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"MigrateFeatureStates", nullptr, 1200);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"AshValidateConfig",
                                 L"CONFIG OR ASHDESK_CONFIG OR DRIVERS", 1400);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"InstallValidate", nullptr, 1450);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"InstallInitialize", nullptr, 1500);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"RemoveExistingProducts", nullptr, 1550);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"ProcessComponents", nullptr, 1600);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"UnpublishFeatures", nullptr, 1800);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"AshSetPreUninstallData",
                                 L"REMOVE=\"ALL\" OR UPGRADINGPRODUCTCODE", 3100);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"AshPreUninstall",
                                 L"REMOVE=\"ALL\" OR UPGRADINGPRODUCTCODE", 3150);
    if (!ashdeskExeComp.empty()) {
        ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"RemoveShortcuts", nullptr, 3200);
    }
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"RemoveFiles", nullptr, 3500);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"InstallFiles", nullptr, 4000);
    if (!ashdeskExeComp.empty()) {
        ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"CreateShortcuts", nullptr, 4500);
    }
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"AshSetPostInstallData", L"NOT Installed", 5800);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"AshPostInstall", L"NOT Installed", 5850);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"AshSetArpLocation", nullptr, 5950);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"RegisterUser", nullptr, 6000);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"RegisterProduct", nullptr, 6100);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"PublishFeatures", nullptr, 6300);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"PublishProduct", nullptr, 6400);
    ok = ok && insertSequenceRow(hDb, L"InstallExecuteSequence", L"InstallFinalize", nullptr, 6600);

    // InstallUISequence
    ok = ok && insertSequenceRow(hDb, L"InstallUISequence", L"CostInitialize", nullptr, 800);
    ok = ok && insertSequenceRow(hDb, L"InstallUISequence", L"FileCost", nullptr, 900);
    ok = ok && insertSequenceRow(hDb, L"InstallUISequence", L"CostFinalize", nullptr, 1000);
    ok = ok && insertSequenceRow(hDb, L"InstallUISequence", L"ExecuteAction", nullptr, 1300);

    // AdminExecuteSequence & AdminUISequence
    for (const wchar_t *seqTbl : {L"AdminExecuteSequence", L"AdminUISequence"}) {
        ok = ok && insertSequenceRow(hDb, seqTbl, L"CostInitialize", nullptr, 800);
        ok = ok && insertSequenceRow(hDb, seqTbl, L"FileCost", nullptr, 900);
        ok = ok && insertSequenceRow(hDb, seqTbl, L"CostFinalize", nullptr, 1000);
        ok = ok && insertSequenceRow(hDb, seqTbl, L"InstallValidate", nullptr, 1400);
        ok = ok && insertSequenceRow(hDb, seqTbl, L"InstallInitialize", nullptr, 1500);
        ok = ok && insertSequenceRow(hDb, seqTbl, L"InstallAdminPackage", nullptr, 3900);
        ok = ok && insertSequenceRow(hDb, seqTbl, L"InstallFiles", nullptr, 4000);
        ok = ok && insertSequenceRow(hDb, seqTbl, L"InstallFinalize", nullptr, 6600);
    }

    // _SummaryInformation
    if (ok) {
        PMSIHANDLE hSum;
        if (MsiGetSummaryInformationW(hDb, nullptr, 16, &hSum) != ERROR_SUCCESS) {
            ok = false;
        } else {
            const std::wstring pkgGuid = randomGuid();
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_TITLE, VT_LPSTR, 0, nullptr, L"AshDesk") == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_SUBJECT, VT_LPSTR, 0, nullptr, L"AshDesk Remote Desktop") == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_AUTHOR, VT_LPSTR, 0, nullptr, L"AshDesk") == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_KEYWORDS, VT_LPSTR, 0, nullptr, L"Installer") == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_COMMENTS, VT_LPSTR, 0, nullptr, L"AshDesk Installer Database") == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_TEMPLATE, VT_LPSTR, 0, nullptr, L"x64;1033") == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_REVNUMBER, VT_LPSTR, 0, nullptr, pkgGuid.c_str()) == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_PAGECOUNT, VT_I4, 500, nullptr, nullptr) == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_WORDCOUNT, VT_I4, 2, nullptr, nullptr) == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_APPNAME, VT_LPSTR, 0, nullptr, L"AshDeskMsi") == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoSetPropertyW(hSum, PID_SECURITY, VT_I4, 2, nullptr, nullptr) == ERROR_SUCCESS);
            ok = ok && (MsiSummaryInfoPersist(hSum) == ERROR_SUCCESS);
        }
    }

    ok = ok && (MsiDatabaseCommit(hDb) == ERROR_SUCCESS);
    hDb = 0;

    if (!ok || !MoveFileExW(outTmp.c_str(), outFs.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(outTmp.c_str());
        std::fwprintf(stderr, L"Failed to create MSI %ls\n", outFs.c_str());
        return 1;
    }

    std::wprintf(L"Created MSI %ls (%zu files, version %ls)\n", outFs.c_str(), files.size(), version.c_str());
    return 0;
}
