#include "ashdesk_bundle_format.h"

#include <msi.h>
#include <msiquery.h>
#include <sddl.h>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace ashdesk::bundle;

std::wstring getMsiProperty(MSIHANDLE hInstall, const wchar_t *name) {
    DWORD cch = 0;
    UINT rc = MsiGetPropertyW(hInstall, name, L"", &cch);
    if (rc == ERROR_SUCCESS) return {};
    if (rc != ERROR_MORE_DATA) return {};
    std::wstring val(static_cast<size_t>(cch) + 1, L'\0');
    DWORD bufLen = cch + 1;
    rc = MsiGetPropertyW(hInstall, name, val.data(), &bufLen);
    if (rc != ERROR_SUCCESS) return {};
    val.resize(bufLen);
    return val;
}

void logMsiMessage(MSIHANDLE hInstall, INSTALLMESSAGE kind, const std::wstring &msg) {
    MSIHANDLE hRec = MsiCreateRecord(1);
    if (hRec == 0) return;
    MsiRecordSetStringW(hRec, 0, L"AshDesk: [1]");
    MsiRecordSetStringW(hRec, 1, msg.c_str());
    MsiProcessMessage(hInstall, kind, hRec);
    MsiCloseHandle(hRec);
}

bool isTruthyProp(const std::wstring &v) {
    std::wstring t = trimWide(v);
    for (wchar_t &c : t) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return t == L"1" || t == L"true" || t == L"yes";
}

std::map<std::wstring, std::wstring> parseCustomActionData(const std::wstring &data) {
    std::map<std::wstring, std::wstring> out;
    size_t i = 0;
    while (i <= data.size()) {
        size_t eol = data.find(L'\n', i);
        std::wstring line = (eol == std::wstring::npos) ? data.substr(i) : data.substr(i, eol - i);
        while (!line.empty() && line.back() == L'\r') line.pop_back();
        if (!line.empty()) {
            size_t eq = line.find(L'=');
            if (eq != std::wstring::npos && eq > 0) {
                out[line.substr(0, eq)] = line.substr(eq + 1);
            }
        }
        if (eol == std::wstring::npos) break;
        i = eol + 1;
    }
    return out;
}

struct TempCfgGuard {
    std::wstring path;
    ~TempCfgGuard() {
        if (!path.empty()) DeleteFileW(path.c_str());
    }
};

bool prepareConfigArg(const std::wstring &spec, TempCfgGuard &guard, std::wstring &outArg) {
    const std::wstring trimmed = trimWide(spec);
    const DWORD attrs = GetFileAttributesW(trimmed.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        outArg = trimmed;
        return true;
    }
    const std::string utf8 = wideToUtf8(trimmed);
    if (utf8.empty()) return false;

    wchar_t tmpDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tmpDir) == 0) return false;

    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)", SDDL_REVISION_1, &sd,
                                                              nullptr)) {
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
            (std::filesystem::path(tmpDir) / (L"amc_" + toHexLower(rnd, sizeof(rnd)) + L".tmp")).wstring();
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

bool runHiddenPowerShell(MSIHANDLE hInstall, const std::wstring &arguments, DWORD &exitCodeOut) {
    wchar_t sysDir[MAX_PATH]{};
    if (GetSystemDirectoryW(sysDir, MAX_PATH) == 0) {
        logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, L"GetSystemDirectoryW failed.");
        return false;
    }
    const std::wstring psExe = std::wstring(sysDir) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
    std::wstring cmdLine = quoteWindowsArg(psExe) + L" " + arguments;

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE pipeRead = nullptr;
    HANDLE pipeWrite = nullptr;
    if (!CreatePipe(&pipeRead, &pipeWrite, &sa, 0)) {
        pipeRead = nullptr;
        pipeWrite = nullptr;
    } else {
        SetHandleInformation(pipeRead, HANDLE_FLAG_INHERIT, 0);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (pipeWrite) {
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdOutput = pipeWrite;
        si.hStdError = pipeWrite;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    }

    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(psExe.c_str(), cmdLine.data(), nullptr, nullptr, pipeWrite ? TRUE : FALSE,
                                   CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (pipeWrite) CloseHandle(pipeWrite);

    if (!ok) {
        if (pipeRead) CloseHandle(pipeRead);
        logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, L"Failed to launch PowerShell: " + psExe);
        return false;
    }

    std::string output;
    if (pipeRead) {
        char buf[4096];
        DWORD got = 0;
        while (ReadFile(pipeRead, buf, sizeof(buf), &got, nullptr) && got > 0) {
            if (output.size() < 16384) output.append(buf, got);
        }
        CloseHandle(pipeRead);
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    exitCodeOut = 1;
    GetExitCodeProcess(pi.hProcess, &exitCodeOut);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (exitCodeOut != 0 && !output.empty()) {
        logMsiMessage(hInstall, INSTALLMESSAGE_ERROR,
                      L"PowerShell exited with code " + std::to_wstring(exitCodeOut) + L": " + utf8ToWide(output));
    }
    return true;
}

} // namespace

extern "C" UINT __stdcall AshValidateConfig(MSIHANDLE hInstall) {
    const std::wstring cfg = trimWide(getMsiProperty(hInstall, L"CONFIG"));
    const std::wstring ashCfg = trimWide(getMsiProperty(hInstall, L"ASHDESK_CONFIG"));
    const std::wstring drivers = trimWide(getMsiProperty(hInstall, L"DRIVERS"));

    if (!cfg.empty() && !ashCfg.empty() && cfg != ashCfg) {
        logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, L"Conflicting CONFIG and ASHDESK_CONFIG properties.");
        return ERROR_INSTALL_FAILURE;
    }

    const std::wstring &effectiveCfg = !cfg.empty() ? cfg : ashCfg;
    if (!effectiveCfg.empty()) {
        std::wstring err;
        if (!validateConfigSpec(effectiveCfg, &err)) {
            logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, err);
            return ERROR_INSTALL_FAILURE;
        }
    }

    if (!drivers.empty()) {
        std::wstring err;
        if (!validateDriversSpec(drivers, &err)) {
            logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, err);
            return ERROR_INSTALL_FAILURE;
        }
    }

    return ERROR_SUCCESS;
}

extern "C" UINT __stdcall AshPostInstall(MSIHANDLE hInstall) {
    const std::wstring rawData = getMsiProperty(hInstall, L"CustomActionData");
    const auto kv = parseCustomActionData(rawData);

    auto get = [&](const wchar_t *key) -> std::wstring {
        auto it = kv.find(key);
        return it == kv.end() ? std::wstring() : it->second;
    };

    std::wstring installFolder = trimWide(get(L"INSTALLFOLDER"));
    while (!installFolder.empty() && (installFolder.back() == L'\\' || installFolder.back() == L'/')) {
        installFolder.pop_back();
    }
    if (installFolder.empty()) {
        logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, L"Missing INSTALLFOLDER in AshPostInstall.");
        return ERROR_INSTALL_FAILURE;
    }

    const std::wstring installScript = (std::filesystem::path(installFolder) / L"install.ps1").wstring();
    if (GetFileAttributesW(installScript.c_str()) == INVALID_FILE_ATTRIBUTES) {
        logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, L"Missing install.ps1 in " + installFolder);
        return ERROR_INSTALL_FAILURE;
    }

    const std::wstring cfg = trimWide(get(L"CONFIG"));
    const std::wstring ashCfg = trimWide(get(L"ASHDESK_CONFIG"));
    const std::wstring &effectiveCfg = !cfg.empty() ? cfg : ashCfg;

    std::wstring psArgs = L"-NoProfile -ExecutionPolicy Bypass -File " + quoteWindowsArg(installScript) +
                          L" -InPlace -SkipUninstallReg";

    TempCfgGuard cfgGuard;
    if (!effectiveCfg.empty()) {
        std::wstring err;
        if (!validateConfigSpec(effectiveCfg, &err)) {
            logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, err);
            return ERROR_INSTALL_FAILURE;
        }
        std::wstring cfgArg;
        if (!prepareConfigArg(effectiveCfg, cfgGuard, cfgArg)) {
            logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, L"Failed to create temporary configuration file.");
            return ERROR_INSTALL_FAILURE;
        }
        psArgs += L" -Config " + quoteWindowsArg(cfgArg);
    }

    if (isTruthyProp(get(L"INSTALLSERVICE"))) psArgs += L" -Service";
    if (isTruthyProp(get(L"ALLOWSAS"))) psArgs += L" -AllowSas";

    const std::wstring drivers = trimWide(get(L"DRIVERS"));
    if (!drivers.empty()) {
        std::wstring err;
        if (!validateDriversSpec(drivers, &err)) {
            logMsiMessage(hInstall, INSTALLMESSAGE_ERROR, err);
            return ERROR_INSTALL_FAILURE;
        }
        psArgs += L" -Drivers " + quoteWindowsArg(drivers);
    }

    if (isTruthyProp(get(L"SKIPOPENH264"))) psArgs += L" -SkipOpenH264";

    const std::wstring hostArgs = trimWide(get(L"SERVICEHOSTARGS"));
    if (!hostArgs.empty()) psArgs += L" -ServiceHostArgs " + quoteWindowsArg(hostArgs);

    const std::wstring vd = trimWide(get(L"SERVICEVIRTUALDISPLAY"));
    if (!vd.empty()) psArgs += L" -ServiceVirtualDisplay " + quoteWindowsArg(vd);

    const std::wstring manifest = trimWide(get(L"UPDATEMANIFEST"));
    if (!manifest.empty()) psArgs += L" -UpdateManifest " + quoteWindowsArg(manifest);

    DWORD exitCode = 1;
    if (!runHiddenPowerShell(hInstall, psArgs, exitCode) || exitCode != 0) {
        return ERROR_INSTALL_FAILURE;
    }
    return ERROR_SUCCESS;
}

extern "C" UINT __stdcall AshPreUninstall(MSIHANDLE hInstall) {
    const std::wstring rawData = getMsiProperty(hInstall, L"CustomActionData");
    const auto kv = parseCustomActionData(rawData);

    auto get = [&](const wchar_t *key) -> std::wstring {
        auto it = kv.find(key);
        return it == kv.end() ? std::wstring() : it->second;
    };

    std::wstring installFolder = trimWide(get(L"INSTALLFOLDER"));
    while (!installFolder.empty() && (installFolder.back() == L'\\' || installFolder.back() == L'/')) {
        installFolder.pop_back();
    }
    if (installFolder.empty()) return ERROR_SUCCESS;

    const std::wstring uninstallScript = (std::filesystem::path(installFolder) / L"uninstall.ps1").wstring();
    if (GetFileAttributesW(uninstallScript.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return ERROR_SUCCESS;
    }

    const std::wstring upgrading = trimWide(get(L"UPGRADING"));
    std::wstring psArgs = L"-NoProfile -ExecutionPolicy Bypass -File " + quoteWindowsArg(uninstallScript) +
                          (upgrading.empty() ? L" -KeepFiles" : L" -StopOnly");

    DWORD exitCode = 1;
    if (!runHiddenPowerShell(hInstall, psArgs, exitCode) || exitCode != 0) {
        return ERROR_INSTALL_FAILURE;
    }
    return ERROR_SUCCESS;
}
