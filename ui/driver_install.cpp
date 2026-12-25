#include "driver_install.h"

#include <QDir>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <QWinEventNotifier>
#include <string>
#include <vector>
#include <windows.h>

#include <msi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winsvc.h>
#endif

namespace ashdesk {

QString installDirectory(const QString &applicationDirectory) {
    QDir directory(applicationDirectory);
    return directory.cdUp() && directory.exists(QStringLiteral("install.ps1")) ? directory.path() : QString();
}

namespace {

// 这几条命令只在 Windows 上跑：路径一律写成反斜杠，和构建界面的平台无关
QString windowsPath(QString path) {
    path.replace(u'/', u'\\');
    return path;
}

} // namespace

ElevatedCommand driverInstallCommand(const QString &directory, const QString &driver) {
    QString parameters = QStringLiteral("-NoProfile -ExecutionPolicy Bypass -File \"%1\\install.ps1\" -InPlace -Drivers %2 -SkipOpenH264")
                             .arg(windowsPath(directory), driver);
    const QString certificate = driverCertificate(directory, driver);
    if (!certificate.isEmpty()) {
        parameters += QStringLiteral(" -TestCertificate ") + quotedArgument(windowsPath(certificate));
    }
    return {QStringLiteral("powershell.exe"), parameters};
}

QString driverCertificate(const QString &directory, const QString &driver) {
    const QDir folder(QDir(directory).filePath(QStringLiteral("drivers/") + driver));
    const QStringList found = folder.entryList({QStringLiteral("*.cer")}, QDir::Files);
    return found.size() == 1 ? folder.filePath(found.front()) : QString();
}

ElevatedCommand serviceInstallCommand(const QString &directory, const QStringList &hostArguments) {
    QStringList line;
    for (const QString &argument : hostArguments) {
        line << quotedArgument(argument);
    }
    // 主机参数拼成一行，整行再作为 -ServiceHostArgs 的一个值：引号要套两层
    return {QStringLiteral("powershell.exe"),
            QStringLiteral("-NoProfile -ExecutionPolicy Bypass -File \"%1\\install.ps1\" -InPlace -Service -AllowSas -SkipOpenH264 "
                           "-ServiceHostArgs %2")
                .arg(windowsPath(directory), quotedArgument(line.join(u' ')))};
}

ElevatedCommand fullInstallCommand(const QString &sourceDir, const InstallRequest &request) {
    QString parameters = QStringLiteral("-NoProfile -ExecutionPolicy Bypass -File %1")
                             .arg(quotedArgument(windowsPath(sourceDir) + QStringLiteral("\\install.ps1")));
    const QString dest = request.destination.trimmed();
    if (!dest.isEmpty()) {
        parameters += QStringLiteral(" -Destination ") + quotedArgument(windowsPath(dest));
    }
    QStringList drivers;
    if (request.installVDisplay) drivers << QStringLiteral("vdisplay");
    if (request.installVAudio) drivers << QStringLiteral("vaudio");
    if (!drivers.isEmpty()) {
        parameters += QStringLiteral(" -Drivers ") + drivers.join(u',');
        for (const QString &drv : std::as_const(drivers)) {
            const QString cert = driverCertificate(sourceDir, drv);
            if (!cert.isEmpty()) {
                parameters += QStringLiteral(" -TestCertificate ") + quotedArgument(windowsPath(cert));
                break;
            }
        }
    }
    if (request.installService) {
        parameters += QStringLiteral(" -Service");
        if (request.allowSas) {
            parameters += QStringLiteral(" -AllowSas");
        }
        if (!request.serviceHostArgs.isEmpty()) {
            QStringList line;
            for (const QString &arg : request.serviceHostArgs) {
                line << quotedArgument(arg);
            }
            parameters += QStringLiteral(" -ServiceHostArgs ") + quotedArgument(line.join(u' '));
        }
    }
    if (!request.installOpenH264) {
        parameters += QStringLiteral(" -SkipOpenH264");
    }
    const QString cfg = request.configSpec.trimmed();
    if (!cfg.isEmpty()) {
        parameters += QStringLiteral(" -Config ") + quotedArgument(cfg);
    }
    return {QStringLiteral("powershell.exe"), parameters};
}

bool isInstalledAtDirectory(const QString &directory) {
    if (directory.trimmed().isEmpty()) {
        return false;
    }
#ifdef Q_OS_WIN
    const QString cleanDir = QDir::cleanPath(QDir::fromNativeSeparators(directory.trimmed()));
    auto matchesCleanDir = [&cleanDir](const QString &candidate) {
        const QString trimmed = candidate.trimmed();
        if (trimmed.isEmpty()) return false;
        return QDir::cleanPath(QDir::fromNativeSeparators(trimmed)).compare(cleanDir, Qt::CaseInsensitive) == 0;
    };

    DWORD regBytes = 0;
    const wchar_t *arpKey = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\AshDesk";
    if (RegGetValueW(HKEY_LOCAL_MACHINE, arpKey, L"InstallLocation", RRF_RT_REG_SZ, nullptr, nullptr, &regBytes) ==
            ERROR_SUCCESS &&
        regBytes >= sizeof(wchar_t)) {
        std::vector<wchar_t> buf(regBytes / sizeof(wchar_t) + 1, L'\0');
        if (RegGetValueW(HKEY_LOCAL_MACHINE, arpKey, L"InstallLocation", RRF_RT_REG_SZ, nullptr, buf.data(), &regBytes) ==
            ERROR_SUCCESS) {
            if (matchesCleanDir(QString::fromWCharArray(buf.data()))) return true;
        }
    }

    // Also check MSI-owned installations (UpgradeCode {7A3E4C91-5F2B-4E18-9D0A-8B6C1E4F2001})
    wchar_t productCode[39]{};
    for (DWORD idx = 0;
         MsiEnumRelatedProductsW(L"{7A3E4C91-5F2B-4E18-9D0A-8B6C1E4F2001}", 0, idx, productCode) == ERROR_SUCCESS;
         ++idx) {
        DWORD len = 0;
        if (MsiGetProductInfoW(productCode, INSTALLPROPERTY_INSTALLLOCATION, nullptr, &len) == ERROR_MORE_DATA ||
            len > 0) {
            std::wstring loc(static_cast<size_t>(len) + 1, L'\0');
            DWORD bufLen = len + 1;
            if (MsiGetProductInfoW(productCode, INSTALLPROPERTY_INSTALLLOCATION, loc.data(), &bufLen) == ERROR_SUCCESS) {
                loc.resize(bufLen);
                if (matchesCleanDir(QString::fromStdWString(loc))) return true;
            }
        }
    }
#else
    Q_UNUSED(directory);
#endif
    return false;
}

bool isPortableBundleMode(const QString &installDirectoryPath) {
    if (!qEnvironmentVariableIsEmpty("ASHDESK_BUNDLE_EXE")) {
        return true;
    }
    const QString cleanInstall = QDir::cleanPath(QDir::fromNativeSeparators(installDirectoryPath.trimmed()));
    if (cleanInstall.isEmpty()) {
        return false;
    }
    const QString portableOverride = qEnvironmentVariable("ASHDESK_PORTABLE_DIR").trimmed();
    if (!portableOverride.isEmpty()) {
        const QString cleanOverride = QDir::cleanPath(QDir::fromNativeSeparators(portableOverride));
        if (cleanInstall.compare(cleanOverride, Qt::CaseInsensitive) == 0 ||
            cleanInstall.startsWith(cleanOverride + u'/', Qt::CaseInsensitive)) {
            return true;
        }
    }
#ifdef Q_OS_WIN
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA").trimmed();
    if (!localAppData.isEmpty()) {
        const QString portableRoot =
            QDir::cleanPath(QDir::fromNativeSeparators(localAppData) + QStringLiteral("/AshDesk/Portable"));
        if (cleanInstall.startsWith(portableRoot + u'/', Qt::CaseInsensitive) ||
            cleanInstall.compare(portableRoot, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
#endif
    return false;
}

ElevatedCommand serviceUninstallCommand(const QString &directory, const QString &name) {
    QString params = QStringLiteral("uninstall");
    if (!name.isEmpty() && name != QStringLiteral("AshDeskSvc")) {
        params += QStringLiteral(" --name ") + quotedArgument(name);
    }
    return {windowsPath(directory) + QStringLiteral("\\bin\\adrd_svc.exe"), params};
}

bool serviceInstalled(const QString &name) {
#ifdef Q_OS_WIN
    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (manager == nullptr) {
        return false;
    }
    SC_HANDLE service = OpenServiceW(manager, name.toStdWString().c_str(), SERVICE_QUERY_STATUS);
    if (service != nullptr) {
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
    return service != nullptr;
#else
    Q_UNUSED(name);
    return false;
#endif
}

QString serviceCommandLine(const QString &name) {
#ifdef Q_OS_WIN
    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (manager == nullptr) {
        return {};
    }
    SC_HANDLE service = OpenServiceW(manager, name.toStdWString().c_str(), SERVICE_QUERY_CONFIG);
    QString line;
    DWORD need = 0;
    if (service != nullptr && QueryServiceConfigW(service, nullptr, 0, &need) == FALSE && GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        // 按结构体的个数分配，对齐由 vector 保证；字符串紧跟在结构体后面
        std::vector<QUERY_SERVICE_CONFIGW> buffer(need / sizeof(QUERY_SERVICE_CONFIGW) + 1);
        QUERY_SERVICE_CONFIGW *const config = buffer.data();
        const auto size = static_cast<DWORD>(buffer.size() * sizeof(QUERY_SERVICE_CONFIGW));
        if (QueryServiceConfigW(service, config, size, &need) != FALSE && config->lpBinaryPathName != nullptr) {
            line = QString::fromWCharArray(config->lpBinaryPathName);
        }
    }
    if (service != nullptr) {
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
    return line;
#else
    Q_UNUSED(name);
    return {};
#endif
}

ServiceInspection inspectService(const QString &name) {
#ifdef Q_OS_WIN
    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (manager == nullptr) {
        return {};
    }
    ServiceInspection inspection;
    SC_HANDLE service = OpenServiceW(manager, name.toStdWString().c_str(), SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS);
    if (service != nullptr) {
        inspection.installed = true;
        DWORD need = 0;
        if (QueryServiceConfigW(service, nullptr, 0, &need) == FALSE && GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
            std::vector<QUERY_SERVICE_CONFIGW> buffer(need / sizeof(QUERY_SERVICE_CONFIGW) + 1);
            QUERY_SERVICE_CONFIGW *const config = buffer.data();
            const auto size = static_cast<DWORD>(buffer.size() * sizeof(QUERY_SERVICE_CONFIGW));
            if (QueryServiceConfigW(service, config, size, &need) != FALSE && config->lpBinaryPathName != nullptr) {
                inspection.commandLine = QString::fromWCharArray(config->lpBinaryPathName);
            }
        }
        SERVICE_STATUS_PROCESS status{};
        DWORD bytes = 0;
        if (QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&status), sizeof status, &bytes) != FALSE) {
            inspection.running = (status.dwCurrentState == SERVICE_RUNNING);
        }
        CloseServiceHandle(service);
        const std::wstring subKey = QStringLiteral("SYSTEM\\CurrentControlSet\\Services\\%1\\Parameters").arg(name).toStdWString();
        DWORD regBytes = 0;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, subKey.c_str(), L"HostArgs", RRF_RT_REG_SZ, nullptr, nullptr, &regBytes) == ERROR_SUCCESS &&
            regBytes >= sizeof( wchar_t )) {
            std::vector<wchar_t> regBuf(regBytes / sizeof( wchar_t ) + 1, L'\0');
            if (RegGetValueW(HKEY_LOCAL_MACHINE, subKey.c_str(), L"HostArgs", RRF_RT_REG_SZ, nullptr, regBuf.data(), &regBytes) ==
                ERROR_SUCCESS) {
                inspection.hostArgs = QString::fromWCharArray(regBuf.data());
            }
        }
    }
    CloseServiceHandle(manager);
    return inspection;
#else
    Q_UNUSED(name);
    return {};
#endif
}

QString serviceProgram(const QString &commandLine) {
    const QString line = commandLine.trimmed();
    return line.startsWith(u'"') ? line.mid(1).section(u'"', 0, 0) : line.section(u' ', 0, 0);
}

bool serviceRunsHere(const QString &commandLine) {
    const QString program = serviceProgram(commandLine);
    if (program.isEmpty()) {
        return false;
    }
    const QString here = QDir::cleanPath(QCoreApplication::applicationDirPath());
    const QString there = QFileInfo(QDir::fromNativeSeparators(program)).path();
    return QDir::cleanPath(there).compare(here, Qt::CaseInsensitive) == 0;
}

QString quotedArgument(const QString &argument) {
    if (!argument.isEmpty() && !argument.contains(u' ') && !argument.contains(u'\t') && !argument.contains(u'"')) {
        return argument;
    }
    // 反斜杠只在引号前（含收尾那个）才是转义：那里成对写，后面跟着的引号再多一个
    QString quoted(u'"');
    qsizetype slashes = 0;
    for (const QChar c : argument) {
        if (c == u'\\') {
            ++slashes;
            continue;
        }
        quoted += QString(c == u'"' ? slashes * 2 + 1 : slashes, u'\\');
        quoted += c;
        slashes = 0;
    }
    return quoted + QString(slashes * 2, u'\\') + u'"';
}

bool runElevated(const ElevatedCommand &command, QObject *context, const std::function<void(int)> &done) {
#ifdef Q_OS_WIN
    // 提权去跑的程序不按搜索顺序找：当前目录或 PATH 里放一个同名程序就成了提权的口子。不带路径的名字一律指系统自带的 Windows PowerShell
    std::wstring program = command.program.toStdWString();
    wchar_t system[MAX_PATH];
    if (program.find(L'\\') == std::wstring::npos && GetSystemDirectoryW(system, MAX_PATH) != 0) {
        program = std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\" + program;
    }
    const std::wstring parameters = command.parameters.toStdWString();
    SHELLEXECUTEINFOW launch{};
    launch.cbSize = sizeof launch;
    launch.fMask = SEE_MASK_NOCLOSEPROCESS;
    launch.lpVerb = L"runas";
    launch.lpFile = program.c_str();
    launch.lpParameters = parameters.c_str();
    launch.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&launch) || !launch.hProcess) return false;
    auto *exited = new QWinEventNotifier(launch.hProcess, context);
    QObject::connect(exited, &QWinEventNotifier::activated, context, [exited, done](Qt::HANDLE process) {
        // 进程句柄在进程退出后一直有信号：不先停掉通知器，它发完信号会对着已经关掉的句柄再等一次
        exited->setEnabled(false);
        exited->deleteLater();
        // 查不到退出码时按失败算
        DWORD code = DWORD(-1);
        GetExitCodeProcess(process, &code);
        CloseHandle(process);
        done(int(code));
    });
    return true;
#else
    Q_UNUSED(command);
    Q_UNUSED(context);
    Q_UNUSED(done);
    return false;
#endif
}

bool relaunchElevated(const QString &executablePath, const QStringList &arguments) {
#ifdef Q_OS_WIN
    const QFileInfo fi(executablePath.trimmed());
    if (!fi.isAbsolute() || !fi.exists()) {
        return false;
    }
    const std::wstring program = QDir::toNativeSeparators(fi.absoluteFilePath()).toStdWString();
    QStringList quotedArgs;
    quotedArgs.reserve(arguments.size());
    for (const QString &arg : arguments) {
        quotedArgs << quotedArgument(arg);
    }
    const std::wstring params = quotedArgs.join(u' ').toStdWString();
    SHELLEXECUTEINFOW launch{};
    launch.cbSize = sizeof launch;
    launch.lpVerb = L"runas";
    launch.lpFile = program.c_str();
    launch.lpParameters = params.empty() ? nullptr : params.c_str();
    launch.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&launch) != FALSE;
#else
    Q_UNUSED(executablePath);
    Q_UNUSED(arguments);
    return false;
#endif
}

} // namespace ashdesk
