#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace ashdesk {

// 每个目录每类只收最新的几个；文本日志只留末尾，够看最近几次会话
constexpr qsizetype kDiagnosticFiles = 5;
constexpr qint64 kDiagnosticLogTail = qint64{2} * 1024 * 1024;

// 界面让核心用 --log 落盘的日志：核心是追加写，超过这个大小就在下次拉起核心之前轮换，旧文件最多留 kCoreLogKeep 个
constexpr qint64 kCoreLogLimit = qint64{4} * 1024 * 1024;
constexpr int kCoreLogKeep = 3;

// 诊断包里的 ui/client.txt、ui/host.txt：界面在内存里给每个核心留最近这么多行输出
constexpr qsizetype kUiLogLines = 1000;

using DiagnosticEntries = QList<QPair<QString, QString>>;

// 诊断包里的文本先过这一道：
// - 换成 <已隐藏>：URL 里的账号密码和 token、key 这类查询参数，otpauth://，Authorization / Proxy-Authorization 头，命令行的
//   --psk、--pair、--password、--proxy-*、--server-key 和 --totp 的码，password fixed 命令，JSON 和 key=value 里的代理账号、
//   服务器密钥，配对码、临时密码、固定密码的提示，32 位以上的十六进制串（密钥）
// - 路径：用户主目录换成 <user-home>（后面的相对路径留着），UNC 共享换成 <unc-share>，--psk-file 这类密钥文件的路径和别的
//   盘符路径换成 <path>（末段带扩展名的留文件名）；Windows、Program Files、ProgramData 下的和命名管道不动
// - IP 地址换成只留类别的占位，如 <ipv4-private>、<ipv6-loopback>（类别：loopback、private、link-local、public；0.0.0.0 和 ::
//   原样保留）
QString redactSecrets(QString text);
// 脱敏以后还认得出来的秘密：URL 里的账号、otpauth://、认证头、32 位以上的十六进制串、非系统目录的盘符路径、/Users /home 下的
// 主目录、UNC 共享。打包前每份文本都查一遍
bool hasUnredactedSecrets(QStringView text);
// 核心的一段输出接到 lines 后面，lines.join('\n') 就是诊断包里的那份文本。最后一条是还没换行的那一行（核心退出前的
// 最后一行可能没有换行），行尾的 \r 去掉；超过 kUiLogLines 条时扔掉最早的
void appendUiLog(QStringList &lines, QStringView output);
// 返回 directory/<name>.log 给核心的 --log 用：目录不存在就建；文件超过 kCoreLogLimit 时先轮换成
// <name>.1.log（原来的 .1 变 .2，依此类推，超出 kCoreLogKeep 的删掉）
QString coreLogFile(const QString &directory, const QString &name);
// 写 zip 用的 bsdtar：Windows 10 1803 起自带的那个（PATH 里 Git 带的 GNU tar 写不了 zip，所以写全路径），macOS 自带的 tar 本身就是 bsdtar
QString zipTool();
bool hasCrashDumps(const QStringList &folders);
struct DiagnosticPackResult {
    QString error;
    int includedCrashDumps = 0;
    int skippedCrashDumps = 0;
};
// folders 是“条目前缀 → 目录”，从中收最新的 *.log 和 caps.json（符号链接不跟）；texts 是“条目名 → 文本”。
// 崩溃转储（*-crash-*.dmp）默认不收，需经用户二次确认后调用 packDiagnosticsEx(..., true) 显式包含。
// 设备表、密钥等 *.dpapi 一律不收。文本都脱敏；有文件读不出来、脱敏后复查还有秘密时整个不打。
// 成功返回空串，否则返回给用户看的原因。
QString packDiagnostics(const QString &target, const DiagnosticEntries &folders, const DiagnosticEntries &texts);
DiagnosticPackResult packDiagnosticsEx(const QString &target, const DiagnosticEntries &folders,
                                       const DiagnosticEntries &texts, bool includeCrashDumps);

} // namespace ashdesk
