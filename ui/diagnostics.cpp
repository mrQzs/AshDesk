#include "diagnostics.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <algorithm>
#include <iterator>
#include <optional>

namespace ashdesk {
namespace {

// 路径规则和 hasUnredactedSecrets 共用。盘符前面不能连着字母数字；分隔符是 \、/ 和 JSON 里转义成的 \\（// 不算，那是 URL）；
// 路径段里是 Windows 文件名允许的字符，再除去空白和引号
const QString kDrive = QStringLiteral(R"re((?<![A-Za-z0-9_])[A-Za-z]:)re");
const QString kSeparator = QStringLiteral(R"re((?:\\\\|\\|/(?!/)))re");
const QString kSegment = QStringLiteral(R"re([^\\/:*?"<>|\r\n\s'"])re");
// 段里可以有空格（D:\My Files\、客户 A\）。写成一个字符类的重复；写成“词、空格、词”的分组循环的话每个词占一帧回溯栈，
// 一行里有两万个词时回溯栈用完，整条规则静默地不匹配，路径就原样漏出去了。
// 冒号不在字符类里，所以 "D:\a.txt to E:\b.txt" 里的 "to E" 接不到第二个盘符上
const QString kSpaced = QStringLiteral(R"re([^\\/:*?"<>|\t\n\v\f\r'"])re");
const QString kSpacedSegment = kSegment + kSpaced + QLatin1Char('*');
// 口令的单引号写法：'' 是引号本身（PowerShell 的转义；shell 里是两段字符串接在一起），整段仍是同一个口令。
// 占有量词：长口令里的每个转义不留回溯帧，不会把回溯栈用完而静默地不匹配
const QString kSingleQuoted = QStringLiteral(R"re('[^'\r\n]*+(?:''[^'\r\n]*+)*+)re");
// 系统目录不算：C:\Windows\System32\…、C:\Program Files\… 里没有个人的东西，留着好查问题
const QString kNotSystem = QStringLiteral(R"re((?!(?:Windows|Program Files(?: \(x86\))?|ProgramData)(?:\\\\|[\\/]|[\s'"]|$)))re");
// 前面连着主机名、端口或 IPv6 的 ] 时是 URL 里的路径（https://example.com/Users/…），不算
const QString kUnixHome = QStringLiteral(R"re((?<![A-Za-z0-9_.\-\]])/(?:Users|home)/)re");
// \\服务器\共享。\\.\pipe\… 这样的设备路径不算；JSON 路径的开头换成 <user-home> 以后，后面的 \\ 前面连着 >，也不算
const QString kUnc = QStringLiteral(R"re((?<![A-Za-z0-9_:>/\\])\\\\(?:\\\\)?(?![.?]\\))re") + kSegment +
                     QStringLiteral(R"re(+\\(?:\\)?)re") + kSegment + QLatin1Char('+');

// 跑着的这个账户的主目录，三种写法（JSON 里的 \\、\、/）。后面紧跟着文件名里能有的字符时不算：主目录是 C:\Users\Al 时，
// C:\Users\Alice 交给后面的通用规则，不能只换掉前半截
QRegularExpression ownHome() {
    const QString home = QDir::cleanPath(QDir::homePath());
    if (home.size() <= 3) return {}; // 主目录是 / 或 C:/ 时不换
    QStringList forms;
    for (const QLatin1StringView separator : {QLatin1StringView(R"(\\)"), QLatin1StringView(R"(\)"), QLatin1StringView("/")})
        forms << QRegularExpression::escape(QString(home).replace(QLatin1Char('/'), separator));
    const QString pattern = QStringLiteral("(?:") + forms.join(QLatin1Char('|')) + QStringLiteral(R"re()(?![^\\/\s"':*?<>|]))re");
#ifdef Q_OS_WIN
    return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption);
#else
    return QRegularExpression(pattern);
#endif
}

bool isDmpFile(const QFileInfo &info) {
    return info.suffix().compare(QLatin1String("dmp"), Qt::CaseInsensitive) == 0;
}

bool isCrashDumpName(const QString &fileName) {
    static const QRegularExpression rx(QStringLiteral("^.*-crash-.*\\.dmp$"),
                                       QRegularExpression::CaseInsensitiveOption);
    return rx.match(fileName).hasMatch();
}

QFileInfoList listCrashDumps(const QDir &folder, QDir::SortFlags sort = QDir::NoSort) {
    if (!folder.exists()) return {};
    const QFileInfoList allFiles = folder.entryInfoList(QDir::Files | QDir::NoSymLinks, sort);
    QFileInfoList dumps;
    for (const QFileInfo &info : allFiles) {
        if (isCrashDumpName(info.fileName())) dumps.append(info);
    }
    return dumps;
}

// dump 是二进制，原样带上；文本日志只取末尾。打不开时返回 std::nullopt
std::optional<QByteArray> readEntry(const QFileInfo &info) {
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    if (isDmpFile(info) || file.size() <= kDiagnosticLogTail) return file.readAll();
    file.seek(file.size() - kDiagnosticLogTail);
    const QByteArray tail = file.readAll();
    // 从下一整行开始，不切开 UTF-8 字符。整段只有一行时（坏文件、二进制起了 .log 的名字）不能整份丢掉，从第一个完整的字符开始
    qsizetype start = tail.indexOf('\n') + 1;
    if (start == 0 || start == tail.size()) {
        start = 0;
        while (start < tail.size() && (uchar(tail.at(start)) & 0xC0) == 0x80) ++start;
    }
    return tail.mid(start);
}

bool writeEntry(const QDir &stage, const QString &name, const QByteArray &data) {
    QFile file(stage.filePath(name));
    return stage.mkpath(QFileInfo(name).path()) && file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

// candidates 只按字形挑出可能是地址的片段（时间、MAC 这类也会被挑中），真是地址的才换成占位
QString redactAddresses(const QString &text, const QRegularExpression &candidates) {
    QString result;
    qsizetype copied = 0;
    for (auto match = candidates.globalMatch(text); match.hasNext();) {
        const QRegularExpressionMatch candidate = match.next();
        const QHostAddress address(candidate.captured());
        if (address.isNull() || address == QHostAddress(QHostAddress::AnyIPv4) || address == QHostAddress(QHostAddress::AnyIPv6))
            continue;
        // QHostAddress::isPrivateUse 要 Qt 6.6，这里按 RFC 1918 的三个网段自己判；IPv6 的私网是 ULA 和旧的 site-local
        bool mapsToIpv4 = false;
        const quint32 ipv4 = address.toIPv4Address(&mapsToIpv4);
        const bool privateUse = mapsToIpv4 ? (ipv4 >> 24) == 10 || (ipv4 >> 20) == 0xAC1 || (ipv4 >> 16) == 0xC0A8
                                           : address.isUniqueLocalUnicast() || address.isSiteLocal();
        const QLatin1StringView family(address.protocol() == QAbstractSocket::IPv4Protocol ? "ipv4" : "ipv6");
        const QLatin1StringView scope(address.isLoopback()    ? "loopback"
                                      : address.isLinkLocal() ? "link-local"
                                      : privateUse            ? "private"
                                                              : "public");
        result += QStringView(text).mid(copied, candidate.capturedStart() - copied);
        result += QStringLiteral("<%1-%2>").arg(family, scope);
        copied = candidate.capturedEnd();
    }
    result += QStringView(text).mid(copied);
    return result;
}

} // namespace

QString redactSecrets(QString text) {
    constexpr auto caseless = QRegularExpression::CaseInsensitiveOption;
    // URL 里的账号密码取到 authority 里最后一个 @：密码里有 @ : 也不漏；没有 scheme:// 的“设备代码@地址”不动
    static const QRegularExpression otpauth(QStringLiteral(R"re(otpauth://[^\s"'<>]*)re"), caseless);
    static const QRegularExpression userinfo(QStringLiteral(R"re(((?:https?|socks(?:5h?|4a?)?|wss?)://)[^/\s?#"')>]+@)re"), caseless);
    static const QRegularExpression query(
        QStringLiteral(R"re(([?&](?:token|access_token|refresh_token|auth|secret|password|passwd|pwd|api_key|apikey|key|rikey)=)[^&#\s"']+)re"),
        caseless);
    static const QRegularExpression header(
        QStringLiteral(R"re(((?:Proxy-)?Authorization\s*:\s*(?:Basic|Bearer|Negotiate|NTLM)\s+)\S+)re"), caseless);
    // Digest 的参数带引号（username="…", response="…"），整行都换
    static const QRegularExpression digest(QStringLiteral(R"re(((?:Proxy-)?Authorization\s*:\s*Digest\s+)[^\r\n]+)re"), caseless);
    // --password - 是从标准输入读，--pair --port 的 --port 是下一个选项，都不动。口令可以带引号和空格；引号没闭合（行被截断）时取到行尾
    static const QRegularExpression option(
        QStringLiteral(R"re((--(?:psk|pair|password|passwd|proxy-user|proxy-pass|proxy-password|proxy-auth|server-key)(?:\s+|=))(?!-(?:\s|$)|--)(?:"[^"\r\n]*"?|)re") +
        kSingleQuoted + QStringLiteral(R"re('?|\S+))re"));
    static const QRegularExpression keyFile(QStringLiteral(
        R"re((--(?:psk-file|key-file|identity-export|identity-import|identity-dir)(?:\s+|=))(?!-(?:\s|$)|--)(?:"[^"]+"|'[^']+'|\S+))re"));
    // 只换 6～8 位的码：--totp pair / session 是模式名
    static const QRegularExpression totp(QStringLiteral(R"re((--totp(?:\s+|=))\d{6,8}\b)re"));
    static const QRegularExpression fixed(QStringLiteral(R"re((password\s+fixed\s+)\S[^\r\n]*)re"));
    static const QRegularExpression json(
        QStringLiteral(
            R"re(("(?:proxy_?(?:user(?:name)?|pass(?:word)?|auth)|password|passwd|secret|server_?key|access_?token|refresh_?token)"\s*:\s*")[^"]*")re"),
        caseless);
    static const QRegularExpression setting(
        QStringLiteral(R"re((\b(?:proxy[_-]?(?:user(?:name)?|pass(?:word)?|auth)|server[_-]?key)\s*=\s*)(?!<已隐藏>)(?:"[^"\r\n]*"?|)re") +
            kSingleQuoted + QStringLiteral(R"re('?|[^\s,;]+))re"),
        caseless);
    // 固定密码可以带空格，没引号时只能取到行尾；临时密码是成组的数字（135 792）
    static const QRegularExpression code(
        QStringLiteral(R"re(((?:配对码|临时密码|固定密码|连接密码)[：:]\s*)(?!<已隐藏>)(?:\d{3,5}(?:\s+\d{3,5})+|"[^"\r\n]*"|)re") +
        kSingleQuoted + QStringLiteral(R"re('|\S[^\r\n]*))re"));
    static const QRegularExpression hex(QStringLiteral("[0-9A-Fa-f]{32,}"));
    // 用户主目录换成 <user-home>，后面的相对路径留着好查；名字里可以有空格（C:\Users\John Doe\…）
    static const QRegularExpression home = ownHome();
    static const QRegularExpression windowsHome(kDrive + kSeparator + QStringLiteral("(?:Users|Documents and Settings)") + kSeparator +
                                                    QStringLiteral(R"re((?:[^\\/:*?"<>|\r\n]+?(?=[\\/])|)re") + kSegment +
                                                    QStringLiteral("+)"),
                                                caseless);
    static const QRegularExpression unixHome(kUnixHome + QStringLiteral(R"re((?:[^/\r\n"']+?(?=/)|[^/\r\n\s"']+))re"));
    static const QRegularExpression rootHome(QStringLiteral(R"re((?<![A-Za-z0-9_.\-\]])/root(?=/|[\s"']|$))re"));
    static const QRegularExpression unc(kUnc);
    // 别的盘符路径：末段有扩展名（点不在头尾）的留文件名，如 <path>\adrd_host.exe；D:\dir.v2\logs、D:\x\.gitignore 整段换掉。
    // 末尾的前瞻把路径钉到尽头，免得停在 dir.v2 这样带点的目录上
    static const QRegularExpression file(kDrive + QStringLiteral("(?=") + kSeparator + kNotSystem + QStringLiteral(")(?:") + kSeparator +
                                             kSpacedSegment + QStringLiteral(")*(") + kSeparator +
                                             QStringLiteral(R"re()([^.\\/:*?"<>|\r\n\s'"])re") + kSpaced +
                                             QStringLiteral(R"re(*\.[^.\\/:*?"<>|\r\n\s'"]+)(?=$|[:*?"<>|\r\n\s'"]))re"),
                                         caseless);
    // 最后一段不吃空格：没有扩展名的目录名后面的空格分不出是名字的一部分还是下一个词，宁可剩一个词也不吞掉整句话
    static const QRegularExpression folder(kDrive + kSeparator + kNotSystem + QStringLiteral("(?=") + kSegment + QStringLiteral(")(?:") +
                                               kSpacedSegment + kSeparator + QStringLiteral(")*") + kSegment + QLatin1Char('*'),
                                           caseless);
    // IPv6 末尾可以嵌一段 IPv4（::ffff:192.0.2.1），所以先换 IPv6
    static const QRegularExpression ipv6(QStringLiteral(
        R"((?<![0-9A-Za-z:.])(?:[0-9A-Fa-f]{0,4}:){2,7}(?:\d{1,3}(?:\.\d{1,3}){3}|[0-9A-Fa-f]{0,4})(?![0-9A-Za-z:.]))"));
    static const QRegularExpression ipv4(QStringLiteral(R"((?<![0-9A-Za-z.])\d{1,3}(?:\.\d{1,3}){3}(?![0-9A-Za-z]|\.\d))"));
    // 先换凭据和密钥，再换路径和地址：后面的规则会把 URL、命令行拆碎
    const QString hidden = QStringLiteral("<已隐藏>");
    const QString kept = QStringLiteral("\\1") + hidden;
    text.replace(otpauth, QStringLiteral("otpauth://") + hidden);
    text.replace(userinfo, kept + QLatin1Char('@'));
    text.replace(query, kept);
    text.replace(header, kept);
    text.replace(digest, kept);
    text.replace(option, kept);
    text.replace(keyFile, QStringLiteral("\\1<path>"));
    text.replace(totp, kept);
    text.replace(fixed, kept);
    text.replace(json, kept + QLatin1Char('"'));
    text.replace(setting, kept);
    text.replace(code, kept);
    text.replace(hex, hidden);
    const QString userHome = QStringLiteral("<user-home>");
    if (!home.pattern().isEmpty()) text.replace(home, userHome);
    text.replace(windowsHome, userHome);
    text.replace(unixHome, userHome);
    text.replace(rootHome, userHome);
    text.replace(unc, QStringLiteral("<unc-share>"));
    text.replace(file, QStringLiteral("<path>\\1\\2"));
    text.replace(folder, QStringLiteral("<path>"));
    return redactAddresses(redactAddresses(text, ipv6), ipv4);
}

bool hasUnredactedSecrets(QStringView text) {
    constexpr auto caseless = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression leftovers[]{
        QRegularExpression(QStringLiteral(R"re((?:https?|socks(?:5h?|4a?)?|wss?)://(?!<已隐藏>@)[^/\s?#"')>]+@)re"), caseless),
        QRegularExpression(QStringLiteral("otpauth://(?!<已隐藏>)"), caseless),
        QRegularExpression(QStringLiteral(R"re((?:Proxy-)?Authorization\s*:\s*(?:Basic|Bearer|Digest|Negotiate|NTLM)\s+(?!<已隐藏>)\S+)re"),
                           caseless),
        QRegularExpression(QStringLiteral("[0-9A-Fa-f]{32,}")),
        QRegularExpression(kDrive + kSeparator + kNotSystem + kSegment + QLatin1Char('+'), caseless),
        QRegularExpression(kUnixHome + QStringLiteral(R"re([^/\r\n\s"']+)re")),
        QRegularExpression(kUnc),
    };
    return std::any_of(std::begin(leftovers), std::end(leftovers),
                       [text](const QRegularExpression &leftover) { return text.contains(leftover); });
}

void appendUiLog(QStringList &lines, QStringView output) {
    if (lines.isEmpty()) lines.append(QString());
    const QList<QStringView> parts = output.split(u'\n');
    lines.last() += parts.first();
    for (qsizetype i = 1; i < parts.size(); ++i) {
        if (lines.last().endsWith(u'\r')) lines.last().chop(1);
        lines.append(parts[i].toString());
    }
    if (lines.size() > kUiLogLines) lines.remove(0, lines.size() - kUiLogLines);
}

QString coreLogFile(const QString &directory, const QString &name) {
    const QDir folder(directory);
    folder.mkpath(QStringLiteral("."));
    const QString current = folder.filePath(name + QStringLiteral(".log"));
    if (QFileInfo(current).size() <= kCoreLogLimit) return current;
    const auto archived = [&](int index) { return folder.filePath(QStringLiteral("%1.%2.log").arg(name).arg(index)); };
    QFile::remove(archived(kCoreLogKeep));
    for (int index = kCoreLogKeep; index > 1; --index) QFile::rename(archived(index - 1), archived(index));
    QFile::rename(current, archived(1));
    return current;
}

QString zipTool() {
#ifdef Q_OS_WIN
    return QDir(qEnvironmentVariable("SystemRoot")).filePath(QStringLiteral("System32/tar.exe"));
#elif defined(Q_OS_MACOS)
    return QStringLiteral("/usr/bin/tar");
#else
    return QStringLiteral("bsdtar");   // Linux 发行版的 tar 多是 GNU tar；bsdtar 在 libarchive-tools 里
#endif
}

bool hasCrashDumps(const QStringList &folders) {
    for (const QString &path : folders) {
        if (path.trimmed().isEmpty()) continue;
        if (!listCrashDumps(QDir(path)).isEmpty()) {
            return true;
        }
    }
    return false;
}

QString packDiagnostics(const QString &target, const DiagnosticEntries &folders, const DiagnosticEntries &texts) {
    return packDiagnosticsEx(target, folders, texts, false).error;
}

DiagnosticPackResult packDiagnosticsEx(const QString &target, const DiagnosticEntries &folders,
                                       const DiagnosticEntries &texts, bool includeCrashDumps) {
    DiagnosticPackResult result;
    const QTemporaryDir stage;
    if (!stage.isValid()) {
        result.error = QCoreApplication::translate("ashdesk", "无法创建临时目录：%1").arg(stage.errorString());
        return result;
    }
    const QDir root(stage.path());
    QStringList entries;
    bool written = true;
    const auto add = [&](const QString &name, const QByteArray &data) {
        written = written && writeEntry(root, name, data);
        entries << name;
    };
    // 脱敏完再查一遍，查出漏网的就整个不打，已经暂存的随 stage 删掉
    const auto redacted = [](const QString &text) -> std::optional<QByteArray> {
        const QString clean = redactSecrets(text);
        if (hasUnredactedSecrets(clean)) return std::nullopt;
        return clean.toUtf8();
    };
    const QString leaked = QCoreApplication::translate("ashdesk", "脱敏校验未通过，已取消打包");
    for (const auto &[name, text] : texts) {
        const std::optional<QByteArray> data = redacted(text);
        if (!data) {
            result.error = leaked;
            return result;
        }
        add(name, *data);
    }
    const QStringList patterns{QStringLiteral("*.log"), QStringLiteral("caps.json")};
    for (const auto &[prefix, path] : folders) {
        const QDir folder(path);
        const QFileInfoList crashDumps = listCrashDumps(folder, QDir::Time);
        if (!includeCrashDumps) {
            result.skippedCrashDumps += int(crashDumps.size());
        } else {
            for (const QFileInfo &file : crashDumps.mid(0, kDiagnosticFiles)) {
                std::optional<QByteArray> data = readEntry(file);
                if (!data) {
                    result.error =
                        QCoreApplication::translate("ashdesk", "无法读取 %1").arg(QDir::toNativeSeparators(file.filePath()));
                    return result;
                }
                ++result.includedCrashDumps;
                add(prefix + QLatin1Char('/') + file.fileName(), *data);
            }
        }
        for (const QString &pattern : patterns) {
            // 不跟符号链接：日志目录里放一个链接就能把目录外的文件带进包里
            const QFileInfoList newest = folder.entryInfoList({pattern}, QDir::Files | QDir::NoSymLinks, QDir::Time);
            for (const QFileInfo &file : newest.mid(0, kDiagnosticFiles)) {
                std::optional<QByteArray> data = readEntry(file);
                if (!data) {
                    result.error =
                        QCoreApplication::translate("ashdesk", "无法读取 %1").arg(QDir::toNativeSeparators(file.filePath()));
                    return result;
                }
                data = redacted(QString::fromUtf8(*data));
                if (!data) {
                    result.error = leaked;
                    return result;
                }
                add(prefix + QLatin1Char('/') + file.fileName(), *data);
            }
        }
    }
    if (!written) {
        result.error =
            QCoreApplication::translate("ashdesk", "无法写入临时目录 %1").arg(QDir::toNativeSeparators(root.path()));
        return result;
    }
    // 不指定 hdrcharset 时中文文件名会被转成 CP437 问号
    QProcess tar;
    tar.setProcessChannelMode(QProcess::MergedChannels);
    tar.setWorkingDirectory(root.path());
    tar.start(zipTool(),
              QStringList{QStringLiteral("--options"), QStringLiteral("hdrcharset=UTF-8"), QStringLiteral("-a"),
                          QStringLiteral("-cf"), QStringLiteral("pack.zip")} +
                  entries);
    if (!tar.waitForFinished(60000) || tar.exitStatus() != QProcess::NormalExit || tar.exitCode() != 0) {
        const QString reason = tar.error() == QProcess::UnknownError ? QString::fromLocal8Bit(tar.readAll()).trimmed()
                                                                      : tar.errorString();
        // 超时的 tar 还开着暂存的文件：先杀掉等它退出，stage 才删得掉（不杀的话 QProcess 析构时先打一条告警再杀，最多等 30 s）
        if (tar.state() != QProcess::NotRunning) {
            tar.kill();
            tar.waitForFinished(3000);
        }
        result.error = QCoreApplication::translate("ashdesk", "打包失败：%1").arg(reason);
        return result;
    }
    QFile::remove(target);
    if (!QFile::copy(root.filePath(QStringLiteral("pack.zip")), target)) {
        QFile::remove(target); // 复制到一半失败时不留半个包
        result.error = QCoreApplication::translate("ashdesk", "无法写入 %1").arg(QDir::toNativeSeparators(target));
        return result;
    }
    return result;
}

} // namespace ashdesk
