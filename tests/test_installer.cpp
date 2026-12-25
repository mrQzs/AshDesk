#include "../packaging/windows/ashdesk_bundle_format.h"
#include "../packaging/windows/ashdesk_cab_writer.h"

#include <msi.h>
#include <msiquery.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace ashdesk::bundle;
using namespace ashdesk::cab;

int g_failures = 0;

#define CHECK(cond)                                                                                      \
    do {                                                                                                 \
        if (!(cond)) {                                                                                   \
            std::fprintf(stderr, "CHECK FAILED at line %d: %s\n", __LINE__, #cond);                      \
            ++g_failures;                                                                                \
        }                                                                                                \
    } while (0)

struct TempDir {
    std::filesystem::path path;
    explicit TempDir(const wchar_t *prefix) {
        wchar_t tmp[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmp);
        wchar_t sub[MAX_PATH]{};
        GetTempFileNameW(tmp, prefix, 0, sub);
        DeleteFileW(sub);
        path = sub;
        std::error_code ec;
        std::filesystem::create_directories(path, ec);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

struct ProcResult {
    int exitCode = -1;
    std::string output;
};

ProcResult runProcess(const std::wstring &exe, const std::wstring &args,
                      const std::vector<std::pair<std::wstring, std::wstring>> &envOverrides = {}) {
    ProcResult res;
    std::vector<std::pair<std::wstring, std::optional<std::wstring>>> savedEnv;
    for (const auto &[k, v] : envOverrides) {
        DWORD need = GetEnvironmentVariableW(k.c_str(), nullptr, 0);
        if (need > 0) {
            std::wstring old(need, L'\0');
            GetEnvironmentVariableW(k.c_str(), old.data(), need);
            old.resize(need - 1);
            savedEnv.emplace_back(k, old);
        } else {
            savedEnv.emplace_back(k, std::nullopt);
        }
        SetEnvironmentVariableW(k.c_str(), v.empty() ? nullptr : v.c_str());
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE pipeR = nullptr, pipeW = nullptr;
    CreatePipe(&pipeR, &pipeW, &sa, 0);
    SetHandleInformation(pipeR, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = pipeW;
    si.hStdError = pipeW;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    std::wstring cmdLine = quoteWindowsArg(exe);
    if (!args.empty()) cmdLine += L" " + args;

    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), cmdLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pipeW);
        pipeW = nullptr;
        char buf[4096];
        DWORD got = 0;
        while (ReadFile(pipeR, buf, sizeof(buf), &got, nullptr) && got > 0) {
            res.output.append(buf, got);
        }
        WaitForSingleObject(pi.hProcess, 60000);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        res.exitCode = static_cast<int>(code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        if (pipeW) CloseHandle(pipeW);
    }
    if (pipeR) CloseHandle(pipeR);

    for (const auto &[k, prev] : savedEnv) {
        SetEnvironmentVariableW(k.c_str(), prev.has_value() ? prev->c_str() : nullptr);
    }
    return res;
}

std::string readTextFile(const std::filesystem::path &p) {
    std::ifstream ifs(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
}

void writeTextFile(const std::filesystem::path &p, const std::string &content) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream ofs(p, std::ios::binary);
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
}

bool msiHasRow(MSIHANDLE hDb, const wchar_t *sql) {
    PMSIHANDLE hView;
    if (MsiDatabaseOpenViewW(hDb, sql, &hView) != ERROR_SUCCESS) return false;
    if (MsiViewExecute(hView, 0) != ERROR_SUCCESS) return false;
    PMSIHANDLE hRec;
    return MsiViewFetch(hView, &hRec) == ERROR_SUCCESS;
}

std::wstring msiQueryString(MSIHANDLE hDb, const wchar_t *sql) {
    PMSIHANDLE hView;
    if (MsiDatabaseOpenViewW(hDb, sql, &hView) != ERROR_SUCCESS) return {};
    if (MsiViewExecute(hView, 0) != ERROR_SUCCESS) return {};
    PMSIHANDLE hRec;
    if (MsiViewFetch(hView, &hRec) != ERROR_SUCCESS) return {};
    DWORD cch = 0;
    if (MsiRecordGetStringW(hRec, 1, L"", &cch) != ERROR_MORE_DATA) return {};
    std::wstring out(static_cast<size_t>(cch) + 1, L'\0');
    DWORD buf = cch + 1;
    if (MsiRecordGetStringW(hRec, 1, out.data(), &buf) != ERROR_SUCCESS) return {};
    out.resize(buf);
    return out;
}

int msiQueryInt(MSIHANDLE hDb, const wchar_t *sql) {
    PMSIHANDLE hView;
    if (MsiDatabaseOpenViewW(hDb, sql, &hView) != ERROR_SUCCESS) return -1;
    if (MsiViewExecute(hView, 0) != ERROR_SUCCESS) return -1;
    PMSIHANDLE hRec;
    if (MsiViewFetch(hView, &hRec) != ERROR_SUCCESS) return -1;
    return MsiRecordGetInteger(hRec, 1);
}

std::wstring getMsiPkgProp(MSIHANDLE hPkg, const wchar_t *name) {
    DWORD cch = 0;
    UINT rc = MsiGetPropertyW(hPkg, name, L"", &cch);
    if (rc != ERROR_MORE_DATA) return {};
    std::wstring out(static_cast<size_t>(cch) + 1, L'\0');
    DWORD buf = cch + 1;
    if (MsiGetPropertyW(hPkg, name, out.data(), &buf) != ERROR_SUCCESS) return {};
    out.resize(buf);
    return out;
}

} // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc < 8) {
        std::fwprintf(stderr,
                      L"Usage: test_installer <stub> <pack> <msica> <mkmsi> <payload> <pkgWinDir> <licenseFile>\n");
        return 2;
    }
    const std::wstring stubExe = argv[1];
    const std::wstring packExe = argv[2];
    const std::wstring caDll = argv[3];
    const std::wstring mkmsiExe = argv[4];
    const std::wstring payloadExe = argv[5];
    const std::filesystem::path pkgWinDir = argv[6];
    const std::filesystem::path licenseFile = argv[7];

    TempDir root(L"ait");
    const std::filesystem::path stageDir = root.path / L"stage";
    std::error_code ec;
    std::filesystem::create_directories(stageDir / L"bin", ec);
    std::filesystem::create_directories(stageDir / L"licenses" / L"ashdesk", ec);

    std::filesystem::copy_file(payloadExe, stageDir / L"bin" / L"test_installer_payload.exe", ec);
    CHECK(!ec);
    for (const wchar_t *ps : {L"install.ps1", L"uninstall.ps1", L"openh264.ps1"}) {
        std::filesystem::copy_file(pkgWinDir / ps, stageDir / ps, ec);
        CHECK(!ec);
    }
    std::filesystem::copy_file(licenseFile, stageDir / L"licenses" / L"ashdesk" / L"LICENSE", ec);
    CHECK(!ec);

    // 1. Pack single-file 2-in-1 bundle + verify + extract
    const std::filesystem::path bundleExe = root.path / L"AshDesk-0.1.0-win64-setup.exe";
    {
        const ProcResult packRes = runProcess(
            packExe, L"--stub " + quoteWindowsArg(stubExe) + L" --stage " + quoteWindowsArg(stageDir.wstring()) +
                         L" --out " + quoteWindowsArg(bundleExe.wstring()));
        CHECK(packRes.exitCode == 0);
        CHECK(std::filesystem::exists(bundleExe));

        const ProcResult helpRes = runProcess(bundleExe.wstring(), L"--help");
        CHECK(helpRes.exitCode == 0);

        const ProcResult verifyRes = runProcess(bundleExe.wstring(), L"--verify");
        CHECK(verifyRes.exitCode == 0);

        const std::filesystem::path extractDir = root.path / L"extracted";
        const ProcResult extRes = runProcess(bundleExe.wstring(), L"--extract " + quoteWindowsArg(extractDir.wstring()));
        CHECK(extRes.exitCode == 0);
        CHECK(std::filesystem::exists(extractDir / L"bin" / L"test_installer_payload.exe"));
        CHECK(std::filesystem::exists(extractDir / L"install.ps1"));
        CHECK(std::filesystem::exists(extractDir / L"uninstall.ps1"));
        CHECK(std::filesystem::exists(extractDir / L"licenses" / L"ashdesk" / L"LICENSE"));
    }

    // 2. Portable mode, --install mode, -Config forwarding, .ready cache hit
    {
        const std::filesystem::path portableDir = root.path / L"portable_cache";
        const std::filesystem::path logFile = root.path / L"payload.log";
        const ProcResult p1 = runProcess(
            bundleExe.wstring(), L"",
            {{L"ASHDESK_PORTABLE_DIR", portableDir.wstring()}, {L"ASHDESK_TEST_LOG", logFile.wstring()}});
        CHECK(p1.exitCode == 0);
        CHECK(std::filesystem::exists(portableDir / L".ready"));
        const std::string log1 = readTextFile(logFile);
        CHECK(log1.find("env ASHDESK_BUNDLE_EXE=" + wideToUtf8(bundleExe.wstring())) != std::string::npos);
        CHECK(log1.find("--install-ui") == std::string::npos);

        // Explicit -Config forwarded in portable mode (reusing .ready cache)
        const std::string validAshcfg = "ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0";
        const ProcResult p2 = runProcess(
            bundleExe.wstring(), L"-Config " + utf8ToWide(validAshcfg),
            {{L"ASHDESK_PORTABLE_DIR", portableDir.wstring()}, {L"ASHDESK_TEST_LOG", logFile.wstring()}});
        CHECK(p2.exitCode == 0);
        const std::string log2 = readTextFile(logFile);
        CHECK(log2.find("arg[1]=--config") != std::string::npos);
        CHECK(log2.find("arg[2]=" + validAshcfg) != std::string::npos);
        CHECK(log2.find("env ASHDESK_BUNDLE_CONFIG=" + validAshcfg) != std::string::npos);

        // --install launches --install-ui + forwards --config
        const ProcResult p3 = runProcess(
            bundleExe.wstring(), L"--install -Config host=rv.example:44200",
            {{L"ASHDESK_PORTABLE_DIR", portableDir.wstring()}, {L"ASHDESK_TEST_LOG", logFile.wstring()}});
        CHECK(p3.exitCode == 0);
        const std::string log3 = readTextFile(logFile);
        CHECK(log3.find("arg[1]=--install-ui") != std::string::npos);
        CHECK(log3.find("arg[2]=--config") != std::string::npos);
        CHECK(log3.find("arg[3]=host=rv.example:44200") != std::string::npos);
    }

    // 3. Negative: Corrupt / truncated trailer or modified payload byte -> exit 3, zero extraction
    {
        const std::filesystem::path truncated = root.path / L"truncated.exe";
        std::filesystem::copy_file(bundleExe, truncated, ec);
        CHECK(!ec);
        {
            HANDLE h = CreateFileW(truncated.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            CHECK(h != INVALID_HANDLE_VALUE);
            LARGE_INTEGER sz{};
            GetFileSizeEx(h, &sz);
            sz.QuadPart -= 10;
            SetFilePointerEx(h, sz, nullptr, FILE_BEGIN);
            SetEndOfFile(h);
            CloseHandle(h);
        }
        CHECK(runProcess(truncated.wstring(), L"--verify").exitCode == 3);
        const std::filesystem::path truncCache = root.path / L"trunc_cache";
        CHECK(runProcess(truncated.wstring(), L"", {{L"ASHDESK_PORTABLE_DIR", truncCache.wstring()}}).exitCode == 3);
        CHECK(!std::filesystem::exists(truncCache / L"install.ps1"));

        const std::filesystem::path tampered = root.path / L"tampered.exe";
        std::filesystem::copy_file(bundleExe, tampered, ec);
        CHECK(!ec);
        {
            HANDLE h = CreateFileW(tampered.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
            CHECK(h != INVALID_HANDLE_VALUE);
            Trailer tr{};
            uint64_t fsize = 0;
            CHECK(readTrailerFromFile(h, tr, fsize));
            LARGE_INTEGER pos{};
            pos.QuadPart = static_cast<LONGLONG>(tr.payloadOffset + tr.payloadSize / 2);
            SetFilePointerEx(h, pos, nullptr, FILE_BEGIN);
            uint8_t b = 0;
            DWORD n = 0;
            ReadFile(h, &b, 1, &n, nullptr);
            b ^= 0x55;
            SetFilePointerEx(h, pos, nullptr, FILE_BEGIN);
            WriteFile(h, &b, 1, &n, nullptr);
            CloseHandle(h);
        }
        CHECK(runProcess(tampered.wstring(), L"--verify").exitCode == 3);
        const std::filesystem::path tampCache = root.path / L"tamp_cache";
        CHECK(runProcess(tampered.wstring(), L"", {{L"ASHDESK_PORTABLE_DIR", tampCache.wstring()}}).exitCode == 3);
        CHECK(!std::filesystem::exists(tampCache / L"install.ps1"));
    }

    // 4. Negative: Malicious CAB path traversal (..\evil.dll and C:\evil.dll) -> rejected cleanly
    {
        const std::filesystem::path srcDummy = root.path / L"dummy.txt";
        writeTextFile(srcDummy, "evil");
        for (const char *badEntry : {"..\\evil.dll", "C:\\evil.dll", "/abs/evil.dll", "sub/../../evil.dll"}) {
            const std::filesystem::path badCab = root.path / L"bad.cab";
            DeleteFileW(badCab.c_str());
            std::wstring cabErr;
            CHECK(writeMszipCab(badCab.wstring(), {{srcDummy.wstring(), badEntry}}, cabErr));

            const std::filesystem::path badBundle = root.path / L"bad_bundle.exe";
            std::filesystem::copy_file(stubExe, badBundle, std::filesystem::copy_options::overwrite_existing, ec);
            CHECK(!ec);
            HANDLE hOut = CreateFileW(badBundle.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            LARGE_INTEGER stubEnd{};
            GetFileSizeEx(hOut, &stubEnd);
            SetFilePointerEx(hOut, stubEnd, nullptr, FILE_BEGIN);
            const std::string cabBytes = readTextFile(badCab);
            DWORD put = 0;
            WriteFile(hOut, cabBytes.data(), static_cast<DWORD>(cabBytes.size()), &put, nullptr);
            Trailer tr{};
            std::memcpy(tr.magic, kTrailerMagic, sizeof(kTrailerMagic));
            tr.payloadOffset = static_cast<uint64_t>(stubEnd.QuadPart);
            tr.payloadSize = cabBytes.size();
            tr.version = kTrailerVersion;
            CloseHandle(hOut);

            HANDLE hHash = CreateFileW(badBundle.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                       FILE_ATTRIBUTE_NORMAL, nullptr);
            CHECK(computeFileSliceSha256(hHash, tr.payloadOffset, tr.payloadSize, tr.sha256));
            LARGE_INTEGER endPos{};
            GetFileSizeEx(hHash, &endPos);
            SetFilePointerEx(hHash, endPos, nullptr, FILE_BEGIN);
            WriteFile(hHash, &tr, sizeof(tr), &put, nullptr);
            CloseHandle(hHash);

            const std::filesystem::path extParent = root.path / L"trav_parent";
            const std::filesystem::path extDir = extParent / L"sub";
            std::filesystem::create_directories(extDir, ec);
            const ProcResult travRes = runProcess(badBundle.wstring(), L"--extract " + quoteWindowsArg(extDir.wstring()));
            CHECK(travRes.exitCode == 3);
            CHECK(!std::filesystem::exists(extParent / L"evil.dll"));
            CHECK(!std::filesystem::exists(extDir / L"evil.dll"));
        }
    }

    // 5. Negative: Invalid -Config, -Drivers, -Destination, unknown flags -> exit 2
    {
        const std::filesystem::path bigCfg = root.path / L"big.ashcfg";
        writeTextFile(bigCfg, std::string(70000, 'a'));
        const std::filesystem::path missingCfg = root.path / L"does_not_exist.ashcfg";

        const std::vector<std::wstring> badCmds = {
            L"--unknown-flag",
            L"-Config \"\"",
            L"-Config ashcfg1_!!!bad",
            L"-Config ashcfg1_ab+-cd",
            L"-Config \"{not_json}\"",
            L"-Config \"host=bad host\"",
            L"-Config \"host=1.2.3.4,key=invalid\"",
            L"-Config " + quoteWindowsArg(missingCfg.wstring()),
            L"-Config " + quoteWindowsArg(bigCfg.wstring()),
            L"--silent -Drivers foo",
            L"--silent -Drivers \"\"",
            L"--silent -Destination relative\\path",
            L"--silent -Destination C:\\",
            L"--silent -UpdateManifest ftp://bad.example/manifest.json",
            L"--silent -ServiceVirtualDisplay \"bad space\"",
        };
        for (const auto &cmd : badCmds) {
            const ProcResult r = runProcess(bundleExe.wstring(), cmd);
            CHECK(r.exitCode == 2);
        }
    }

    // 6. MSI generation + MsiOpenDatabaseW verification + msiexec /a extraction + ashdesk_msica.dll validation
    {
        const std::filesystem::path msiPath = root.path / L"AshDesk-0.1.0-win64.msi";
        const ProcResult mkRes = runProcess(
            mkmsiExe, L"--stage " + quoteWindowsArg(stageDir.wstring()) + L" --ca-dll " + quoteWindowsArg(caDll) +
                          L" --version 0.1.0 --out " + quoteWindowsArg(msiPath.wstring()));
        CHECK(mkRes.exitCode == 0);
        CHECK(std::filesystem::exists(msiPath));

        PMSIHANDLE hDb;
        CHECK(MsiOpenDatabaseW(msiPath.c_str(), MSIDBOPEN_READONLY, &hDb) == ERROR_SUCCESS);
        CHECK(msiQueryString(hDb, L"SELECT Value FROM Property WHERE Property='ProductVersion'") == L"0.1.0");
        CHECK(msiQueryString(hDb, L"SELECT Value FROM Property WHERE Property='UpgradeCode'") ==
              L"{7A3E4C91-5F2B-4E18-9D0A-8B6C1E4F2001}");
        CHECK(msiHasRow(hDb, L"SELECT UpgradeCode FROM Upgrade WHERE ActionProperty='PREVIOUSVERSIONSINSTALLED'"));
        CHECK(msiHasRow(hDb, L"SELECT UpgradeCode FROM Upgrade WHERE ActionProperty='NEWERVERSIONDETECTED'"));
        CHECK(msiHasRow(hDb, L"SELECT Condition FROM LaunchCondition WHERE Condition='NOT NEWERVERSIONDETECTED'"));
        CHECK(msiHasRow(hDb, L"SELECT Name FROM Binary WHERE Name='AshMsiCa'"));
        CHECK(msiHasRow(hDb, L"SELECT Name FROM _Streams WHERE Name='Data1.cab'"));
        for (const wchar_t *ca :
             {L"AshValidateConfig", L"AshSetPostInstallData", L"AshPostInstall", L"AshSetPreUninstallData", L"AshPreUninstall"}) {
            const std::wstring sql = std::wstring(L"SELECT Action FROM CustomAction WHERE Action='") + ca + L"'";
            CHECK(msiHasRow(hDb, sql.c_str()));
            const std::wstring seqSql =
                std::wstring(L"SELECT Action FROM InstallExecuteSequence WHERE Action='") + ca + L"'";
            CHECK(msiHasRow(hDb, seqSql.c_str()));
        }
        CHECK(msiHasRow(hDb, L"SELECT Action FROM AdminExecuteSequence WHERE Action='InstallAdminPackage'"));
        CHECK(msiHasRow(hDb, L"SELECT Action FROM AdminUISequence WHERE Action='InstallAdminPackage'"));
        // Regression: SetProperty actions must use Type 51 (msidbCustomActionTypeTextData | msidbCustomActionTypeProperty)
        CHECK(msiQueryInt(hDb, L"SELECT Type FROM CustomAction WHERE Action='AshValidateConfig'") == 1);
        CHECK(msiQueryInt(hDb, L"SELECT Type FROM CustomAction WHERE Action='AshSetPostInstallData'") == 51);
        CHECK(msiQueryInt(hDb, L"SELECT Type FROM CustomAction WHERE Action='AshPostInstall'") == 3073);
        CHECK(msiQueryInt(hDb, L"SELECT Type FROM CustomAction WHERE Action='AshSetPreUninstallData'") == 51);
        CHECK(msiQueryInt(hDb, L"SELECT Type FROM CustomAction WHERE Action='AshPreUninstall'") == 3073);
        CHECK(msiQueryInt(hDb, L"SELECT Type FROM CustomAction WHERE Action='AshSetArpLocation'") == 51);
        const int migrateSeq =
            msiQueryInt(hDb, L"SELECT Sequence FROM InstallExecuteSequence WHERE Action='MigrateFeatureStates'");
        const int costFinSeq =
            msiQueryInt(hDb, L"SELECT Sequence FROM InstallExecuteSequence WHERE Action='CostFinalize'");
        const int instValSeq =
            msiQueryInt(hDb, L"SELECT Sequence FROM InstallExecuteSequence WHERE Action='InstallValidate'");
        CHECK(migrateSeq > costFinSeq && migrateSeq < instValSeq);
        CHECK(msiQueryString(hDb, L"SELECT Value FROM Property WHERE Property='SecureCustomProperties'")
                  .find(L"INSTALLFOLDER") != std::wstring::npos);
        hDb = 0;

        // msiexec /a extracts payload cleanly without admin privileges
        const std::filesystem::path adminScratch = root.path / L"admin_extract";
        const ProcResult adminRes = runProcess(
            L"C:\\Windows\\System32\\msiexec.exe",
            L"/a " + quoteWindowsArg(msiPath.wstring()) + L" /qn TARGETDIR=" + quoteWindowsArg(adminScratch.wstring()));
        CHECK(adminRes.exitCode == 0);
        CHECK(std::filesystem::exists(adminScratch / L"bin" / L"test_installer_payload.exe"));
        CHECK(std::filesystem::exists(adminScratch / L"install.ps1"));
        CHECK(std::filesystem::exists(adminScratch / L"uninstall.ps1"));
        CHECK(std::filesystem::exists(adminScratch / L"licenses" / L"ashdesk" / L"LICENSE"));

        // Direct ashdesk_msica.dll AshValidateConfig validation against a live MSI package session
        HMODULE hCa = LoadLibraryW(caDll.c_str());
        CHECK(hCa != nullptr);
        using CaFn = UINT(__stdcall *)(MSIHANDLE);
        auto pValidate = reinterpret_cast<CaFn>(GetProcAddress(hCa, "AshValidateConfig"));
        auto pPost = reinterpret_cast<CaFn>(GetProcAddress(hCa, "AshPostInstall"));
        auto pPre = reinterpret_cast<CaFn>(GetProcAddress(hCa, "AshPreUninstall"));
        CHECK(pValidate != nullptr);
        CHECK(pPost != nullptr);
        CHECK(pPre != nullptr);

        if (pValidate) {
            // Suppress MSI UI prompts during MsiOpenPackageW
            MsiSetInternalUI(INSTALLUILEVEL_NONE, nullptr);
            PMSIHANDLE hPkg;
            CHECK(MsiOpenPackageW(msiPath.c_str(), &hPkg) == ERROR_SUCCESS);
            if (hPkg) {
                // Valid ashcfg1_
                MsiSetPropertyW(hPkg, L"CONFIG", L"ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0");
                MsiSetPropertyW(hPkg, L"DRIVERS", L"vdisplay");
                CHECK(pValidate(hPkg) == ERROR_SUCCESS);

                // Valid JSON containing semicolon-like chars/fields
                MsiSetPropertyW(hPkg, L"CONFIG", L"{\"rv\":\"rv.example:44200\",\"relay\":\"rel.example:44200\"}");
                CHECK(pValidate(hPkg) == ERROR_SUCCESS);

                // Valid key=value containing semicolon
                MsiSetPropertyW(hPkg, L"CONFIG", L"host=rv.example:44200;relay=rel.example:44200");
                CHECK(pValidate(hPkg) == ERROR_SUCCESS);

                // Invalid CONFIG -> ERROR_INSTALL_FAILURE (1603)
                MsiSetPropertyW(hPkg, L"CONFIG", L"ashcfg1_broken");
                CHECK(pValidate(hPkg) == ERROR_INSTALL_FAILURE);

                // Conflicting CONFIG and ASHDESK_CONFIG -> ERROR_INSTALL_FAILURE
                MsiSetPropertyW(hPkg, L"CONFIG", L"host=a.example:44200");
                MsiSetPropertyW(hPkg, L"ASHDESK_CONFIG", L"host=b.example:44200");
                CHECK(pValidate(hPkg) == ERROR_INSTALL_FAILURE);

                // Invalid DRIVERS -> ERROR_INSTALL_FAILURE
                MsiSetPropertyW(hPkg, L"CONFIG", L"");
                MsiSetPropertyW(hPkg, L"ASHDESK_CONFIG", L"");
                MsiSetPropertyW(hPkg, L"DRIVERS", L"foo");
                CHECK(pValidate(hPkg) == ERROR_INSTALL_FAILURE);

                // Regression: SetProperty CustomActions must succeed via MsiDoActionW and populate target properties
                MsiSetPropertyW(hPkg, L"INSTALLFOLDER", L"C:\\Temp\\AshDeskTest");
                MsiSetPropertyW(hPkg, L"CONFIG", L"ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0");
                MsiSetPropertyW(hPkg, L"DRIVERS", L"");
                CHECK(MsiDoActionW(hPkg, L"AshSetPostInstallData") == ERROR_SUCCESS);
                CHECK(getMsiPkgProp(hPkg, L"AshPostInstall").find(L"INSTALLFOLDER=C:\\Temp\\AshDeskTest") !=
                      std::wstring::npos);
                CHECK(MsiDoActionW(hPkg, L"AshSetPreUninstallData") == ERROR_SUCCESS);
                CHECK(getMsiPkgProp(hPkg, L"AshPreUninstall").find(L"INSTALLFOLDER=C:\\Temp\\AshDeskTest") !=
                      std::wstring::npos);
                CHECK(MsiDoActionW(hPkg, L"AshSetArpLocation") == ERROR_SUCCESS);
                CHECK(getMsiPkgProp(hPkg, L"ARPINSTALLLOCATION") == L"C:\\Temp\\AshDeskTest");

                // Regression: UTF-8 BOM in CONFIG file accepted by AshValidateConfig
                const std::filesystem::path bomCfg = root.path / L"bom_msi.ashcfg";
                writeTextFile(bomCfg, "\xEF\xBB\xBF" "ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0");
                MsiSetPropertyW(hPkg, L"CONFIG", bomCfg.c_str());
                CHECK(pValidate(hPkg) == ERROR_SUCCESS);

                // Negative: Missing -Config file, > 64 KiB file, and 0-byte file -> ERROR_INSTALL_FAILURE
                const std::filesystem::path missingMsiCfg = root.path / L"missing_msi.ashcfg";
                MsiSetPropertyW(hPkg, L"CONFIG", missingMsiCfg.c_str());
                CHECK(pValidate(hPkg) == ERROR_INSTALL_FAILURE);

                const std::filesystem::path bigMsiCfg = root.path / L"big_msi.ashcfg";
                writeTextFile(bigMsiCfg, std::string(70000, 'a'));
                MsiSetPropertyW(hPkg, L"CONFIG", bigMsiCfg.c_str());
                CHECK(pValidate(hPkg) == ERROR_INSTALL_FAILURE);

                const std::filesystem::path emptyMsiCfg = root.path / L"empty_msi.ashcfg";
                writeTextFile(emptyMsiCfg, "");
                MsiSetPropertyW(hPkg, L"CONFIG", emptyMsiCfg.c_str());
                CHECK(pValidate(hPkg) == ERROR_INSTALL_FAILURE);

                const std::filesystem::path bomOnlyMsiCfg = root.path / L"bom_only_msi.ashcfg";
                writeTextFile(bomOnlyMsiCfg, "\xEF\xBB\xBF");
                MsiSetPropertyW(hPkg, L"CONFIG", bomOnlyMsiCfg.c_str());
                CHECK(pValidate(hPkg) == ERROR_INSTALL_FAILURE);

                const std::filesystem::path bomWsMsiCfg = root.path / L"bom_ws_msi.ashcfg";
                writeTextFile(bomWsMsiCfg, "\xEF\xBB\xBF  \t\r\n ");
                MsiSetPropertyW(hPkg, L"CONFIG", bomWsMsiCfg.c_str());
                CHECK(pValidate(hPkg) == ERROR_INSTALL_FAILURE);

                const std::filesystem::path wsOnlyMsiCfg = root.path / L"ws_only_msi.ashcfg";
                writeTextFile(wsOnlyMsiCfg, "  \t\r\n ");
                MsiSetPropertyW(hPkg, L"CONFIG", wsOnlyMsiCfg.c_str());
                CHECK(pValidate(hPkg) == ERROR_INSTALL_FAILURE);
                MsiSetPropertyW(hPkg, L"CONFIG", L"");

                // AshPostInstall / AshPreUninstall boundary & negative tests with mock scripts
                if (pPost && pPre) {
                    const std::filesystem::path mockInst = root.path / L"mock msi & (1)";
                    const std::filesystem::path postLog = root.path / L"ca_post.log";
                    const std::filesystem::path preLog = root.path / L"ca_pre.log";
                    std::filesystem::create_directories(mockInst, ec);
                    writeTextFile(mockInst / L"install.ps1",
                                  "param([switch]$InPlace,[switch]$SkipUninstallReg,[string]$Config='',"
                                  "[switch]$Service,[switch]$AllowSas,[string[]]$Drivers=@(),[switch]$SkipOpenH264,"
                                  "[string]$ServiceHostArgs='')\r\n"
                                  "\"InPlace=$InPlace SkipReg=$SkipUninstallReg Svc=$Service HostArgs=[$ServiceHostArgs]\""
                                  " | Set-Content -LiteralPath '" +
                                      wideToUtf8(postLog.wstring()) + "' -Encoding UTF8\r\n");
                    writeTextFile(mockInst / L"uninstall.ps1",
                                  "param([switch]$KeepFiles,[switch]$StopOnly)\r\n"
                                  "\"KeepFiles=$KeepFiles StopOnly=$StopOnly\" | Add-Content -LiteralPath '" +
                                      wideToUtf8(preLog.wstring()) + "' -Encoding UTF8\r\n");

                    MsiSetPropertyW(hPkg, L"CustomActionData",
                                    (L"INSTALLFOLDER=" + mockInst.wstring() +
                                     L"\nCONFIG={\"rv\":\"rv.example:44200\"}\nINSTALLSERVICE=1\n"
                                     L"SERVICEHOSTARGS=--psk-file \"C:\\Program Data\\psk.txt\" --inject")
                                        .c_str());
                    CHECK(pPost(hPkg) == ERROR_SUCCESS);
                    const std::string postTxt = readTextFile(postLog);
                    CHECK(postTxt.find("InPlace=True SkipReg=True Svc=True") != std::string::npos);
                    CHECK(postTxt.find("--psk-file \"C:\\Program Data\\psk.txt\" --inject") != std::string::npos);

                    MsiSetPropertyW(hPkg, L"CustomActionData",
                                    (L"INSTALLFOLDER=" + mockInst.wstring() + L"\nUPGRADING=").c_str());
                    CHECK(pPre(hPkg) == ERROR_SUCCESS);
                    MsiSetPropertyW(hPkg, L"CustomActionData",
                                    (L"INSTALLFOLDER=" + mockInst.wstring() +
                                     L"\nUPGRADING={12345678-1234-1234-1234-123456789012}")
                                        .c_str());
                    CHECK(pPre(hPkg) == ERROR_SUCCESS);
                    const std::string preTxt = readTextFile(preLog);
                    CHECK(preTxt.find("KeepFiles=True StopOnly=False") != std::string::npos);
                    CHECK(preTxt.find("KeepFiles=False StopOnly=True") != std::string::npos);

                    MsiSetPropertyW(hPkg, L"CustomActionData",
                                    (L"INSTALLFOLDER=" + mockInst.wstring() + L"\nCONFIG=ashcfg1_bad").c_str());
                    CHECK(pPost(hPkg) == ERROR_INSTALL_FAILURE);
                    MsiSetPropertyW(hPkg, L"CustomActionData", L"");
                    CHECK(pPost(hPkg) == ERROR_INSTALL_FAILURE);
                }
            }
        }
        if (hCa) FreeLibrary(hCa);
    }

    // 7. Verify install.ps1 (-SkipUninstallReg) and uninstall.ps1 (-KeepFiles, -StopOnly) parameters & AST parse
    {
        const std::wstring psCmd =
            L"-NoProfile -Command \"$ErrorActionPreference='Stop'; "
            L"$e1=$null; $a1=[System.Management.Automation.Language.Parser]::ParseFile('" +
            (pkgWinDir / L"install.ps1").wstring() + L"',[ref]$null,[ref]$e1); if($e1){throw $e1[0].Message}; "
            L"$e2=$null; $a2=[System.Management.Automation.Language.Parser]::ParseFile('" +
            (pkgWinDir / L"uninstall.ps1").wstring() + L"',[ref]$null,[ref]$e2); if($e2){throw $e2[0].Message}; "
            L"$p1=$a1.ParamBlock.Parameters | ForEach-Object {$_.Name.VariablePath.UserPath}; "
            L"if($p1 -notcontains 'SkipUninstallReg'){throw 'Missing SkipUninstallReg'}; "
            L"$p2=$a2.ParamBlock.Parameters | ForEach-Object {$_.Name.VariablePath.UserPath}; "
            L"if(($p2 -notcontains 'KeepFiles') -or ($p2 -notcontains 'StopOnly')){throw 'Missing KeepFiles/StopOnly'}; "
            L"Write-Output 'PS_OK'\"";
        const ProcResult psRes = runProcess(L"C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe", psCmd);
        CHECK(psRes.exitCode == 0);
        CHECK(psRes.output.find("PS_OK") != std::string::npos);
    }

    // 8. Regression probes: spaces/special chars, stale .ready recovery, UTF-8 BOM -Config, --silent -DryRun
    {
        const std::filesystem::path specialBundle =
            root.path / L"AshDesk setup & (test)--ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0--.exe";
        std::filesystem::copy_file(bundleExe, specialBundle, ec);
        CHECK(!ec);

        const std::filesystem::path specialPort = root.path / L"portable & (x86)";
        const std::filesystem::path specialLog = root.path / L"special & (1).log";
        const ProcResult sp1 = runProcess(
            specialBundle.wstring(), L"",
            {{L"ASHDESK_PORTABLE_DIR", specialPort.wstring()}, {L"ASHDESK_TEST_LOG", specialLog.wstring()}});
        CHECK(sp1.exitCode == 0);
        CHECK(std::filesystem::exists(specialPort / L".ready"));

        // Stale .ready marker mismatch + missing payload triggers clean re-extraction
        std::filesystem::remove(specialPort / L"bin" / L"test_installer_payload.exe", ec);
        writeTextFile(specialPort / L".ready", "0000000000000000000000000000000000000000000000000000000000000000\n");
        const ProcResult sp2 = runProcess(
            specialBundle.wstring(), L"",
            {{L"ASHDESK_PORTABLE_DIR", specialPort.wstring()}, {L"ASHDESK_TEST_LOG", specialLog.wstring()}});
        CHECK(sp2.exitCode == 0);
        CHECK(std::filesystem::exists(specialPort / L"bin" / L"test_installer_payload.exe"));
        CHECK(readTextFile(specialPort / L".ready").rfind("00000000", 0) != 0);

        // UTF-8 BOM in -Config file accepted by bundle CLI; BOM-only / whitespace-only rejected
        const std::filesystem::path bomFile = root.path / L"bom & (1).ashcfg";
        writeTextFile(bomFile, "\xEF\xBB\xBF" "ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0");
        const ProcResult bomRes = runProcess(
            specialBundle.wstring(), L"-Config " + quoteWindowsArg(bomFile.wstring()),
            {{L"ASHDESK_PORTABLE_DIR", specialPort.wstring()}, {L"ASHDESK_TEST_LOG", specialLog.wstring()}});
        CHECK(bomRes.exitCode == 0);

        const std::filesystem::path bomSilentResFile = bomFile;
        CHECK(runProcess(specialBundle.wstring(),
                         L"--silent -DryRun -SkipOpenH264 -Config " + quoteWindowsArg(bomSilentResFile.wstring()),
                         {{L"ASHDESK_PORTABLE_DIR", specialPort.wstring()}})
                  .exitCode == 0);

        // Regression: leading/trailing whitespace around a valid -Config file path must be trimmed consistently
        // in both validateConfigSpec and materialiseConfigArgForPowerShell
        CHECK(runProcess(specialBundle.wstring(),
                         L"--silent -DryRun -SkipOpenH264 -Config " +
                             quoteWindowsArg(L" " + bomSilentResFile.wstring() + L" "),
                         {{L"ASHDESK_PORTABLE_DIR", specialPort.wstring()}})
                  .exitCode == 0);

        for (const auto &[fname, bytes] : std::vector<std::pair<const wchar_t *, std::string>>{
                 {L"bom_only.ashcfg", "\xEF\xBB\xBF"},
                 {L"bom_ws.ashcfg", "\xEF\xBB\xBF  \t\r\n "},
                 {L"ws_only.ashcfg", "  \t\r\n "},
             }) {
            const std::filesystem::path badFile = root.path / fname;
            writeTextFile(badFile, bytes);
            CHECK(runProcess(specialBundle.wstring(),
                             L"--silent -DryRun -SkipOpenH264 -Config " + quoteWindowsArg(badFile.wstring()),
                             {{L"ASHDESK_PORTABLE_DIR", specialPort.wstring()}})
                      .exitCode == 2);
        }

        // --silent -DryRun must succeed non-elevated and leave destination untouched
        const std::filesystem::path dryDest = root.path / L"dry dest & (1)";
        const ProcResult dryRes = runProcess(
            specialBundle.wstring(),
            L"--silent -DryRun -Destination " + quoteWindowsArg(dryDest.wstring()) +
                L" -Config ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0 -Service "
                L"-ServiceHostArgs \"--psk-file \\\"C:\\Program Data\\psk.txt\\\" --inject\"",
            {{L"ASHDESK_PORTABLE_DIR", specialPort.wstring()}});
        CHECK(dryRes.exitCode == 0);
        CHECK(!std::filesystem::exists(dryDest));

        // Direct PowerShell runtime dry-run/WhatIf verification of install.ps1 and uninstall.ps1
        const std::filesystem::path psExe = L"C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
        const std::filesystem::path psDryDest = root.path / L"ps dry dest";
        const ProcResult psInstDry = runProcess(
            psExe.wstring(),
            L"-NoProfile -ExecutionPolicy Bypass -File " + quoteWindowsArg((stageDir / L"install.ps1").wstring()) +
                L" -Destination " + quoteWindowsArg(psDryDest.wstring()) +
                L" -SkipUninstallReg -SkipOpenH264 -Config ashcfg1_eyJydiI6ImV4YW1wbGUuY29tOjQ0MjAwIn0 -DryRun");
        CHECK(psInstDry.exitCode == 0);
        CHECK(!std::filesystem::exists(psDryDest));

        const ProcResult psUninstKeep = runProcess(
            psExe.wstring(),
            L"-NoProfile -ExecutionPolicy Bypass -File " + quoteWindowsArg((stageDir / L"uninstall.ps1").wstring()) +
                L" -InstallDir " + quoteWindowsArg(stageDir.wstring()) + L" -KeepFiles -DryRun");
        CHECK(psUninstKeep.exitCode == 0);
        CHECK(std::filesystem::exists(stageDir / L"install.ps1"));

        const ProcResult psUninstStop = runProcess(
            psExe.wstring(),
            L"-NoProfile -ExecutionPolicy Bypass -File " + quoteWindowsArg((stageDir / L"uninstall.ps1").wstring()) +
                L" -InstallDir " + quoteWindowsArg(stageDir.wstring()) + L" -StopOnly -WhatIf");
        CHECK(psUninstStop.exitCode == 0);
        CHECK(std::filesystem::exists(stageDir / L"install.ps1"));

        // Non-elevated runs without -DryRun must fail closed (skipped if test runner itself is elevated)
        bool isElevated = false;
        HANDLE tok = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
            TOKEN_ELEVATION elev{};
            DWORD retLen = 0;
            if (GetTokenInformation(tok, TokenElevation, &elev, sizeof(elev), &retLen)) {
                isElevated = elev.TokenIsElevated != 0;
            }
            CloseHandle(tok);
        }
        if (!isElevated) {
            const ProcResult psInstNoDry = runProcess(
                psExe.wstring(),
                L"-NoProfile -ExecutionPolicy Bypass -File " + quoteWindowsArg((stageDir / L"install.ps1").wstring()) +
                    L" -Destination " + quoteWindowsArg(psDryDest.wstring()) + L" -SkipUninstallReg -SkipOpenH264");
            CHECK(psInstNoDry.exitCode != 0);

            const ProcResult psUninstNoDry = runProcess(
                psExe.wstring(),
                L"-NoProfile -ExecutionPolicy Bypass -File " +
                    quoteWindowsArg((stageDir / L"uninstall.ps1").wstring()) + L" -InstallDir " +
                    quoteWindowsArg(stageDir.wstring()) + L" -KeepFiles");
            CHECK(psUninstNoDry.exitCode != 0);
            CHECK(std::filesystem::exists(stageDir / L"install.ps1"));
        }
    }

    if (g_failures > 0) {
        std::fprintf(stderr, "test_installer FAILED with %d error(s)\n", g_failures);
        return 1;
    }
    std::printf("test_installer PASSED\n");
    return 0;
}
