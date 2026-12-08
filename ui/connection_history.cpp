#include "connection_history.h"

#include "core_process.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSaveFile>
#include <QTimeZone>
#include <algorithm>

namespace ashdesk {
namespace {

constexpr qint64 kSecondsPerDay = 86400;
constexpr QLatin1StringView kTsvHeader("# AshDesk connections v1");
constexpr qsizetype kMaxFieldChars = 64;

QString normalizedTokenOrDash(const QString &value) {
    const QString clean = sanitizeHistoryField(value);
    return clean.isEmpty() ? QStringLiteral("-") : clean;
}

QString emptyIfDash(const QString &value) {
    const QString clean = value.trimmed();
    return clean == QLatin1String("-") ? QString() : clean;
}

QString csvCell(const QString &raw) {
    QString clean = raw;
    clean.replace(QLatin1Char('\0'), QString());
    const QString trimmed = clean.trimmed();
    bool guardFormula = false;
    if (!clean.isEmpty()) {
        const QChar first = clean.at(0);
        if (first == u'\t' || first == u'\r') guardFormula = true;
    }
    if (!guardFormula && !trimmed.isEmpty()) {
        const QChar firstNonWs = trimmed.at(0);
        if (firstNonWs == u'=' || firstNonWs == u'+' || firstNonWs == u'-' || firstNonWs == u'@' ||
            firstNonWs == u'\t' || firstNonWs == u'\r') {
            guardFormula = true;
        }
    }
    if (guardFormula) {
        clean.prepend(u'\'');
    }
    if (clean.contains(u',') || clean.contains(u'"') || clean.contains(u'\n') || clean.contains(u'\r')) {
        clean.replace(u'"', QStringLiteral("\"\""));
        return u'"' + clean + u'"';
    }
    return clean;
}

QList<ConnectionRecord> trimHistoryEntries(QList<ConnectionRecord> records, qint64 nowUtc) {
    const qint64 cutoff = nowUtc - kHistoryRetentionDays * kSecondsPerDay;
    records.erase(std::remove_if(records.begin(), records.end(),
                                 [cutoff](const ConnectionRecord &r) { return r.startUtc <= 0 || r.startUtc < cutoff; }),
                  records.end());
    std::stable_sort(records.begin(), records.end(), [](const ConnectionRecord &a, const ConnectionRecord &b) {
        if (a.startUtc != b.startUtc) return a.startUtc > b.startUtc;
        return a.seq > b.seq;
    });
    if (records.size() > kMaxHistoryEntries) {
        records.resize(kMaxHistoryEntries);
    }
    return records;
}

} // namespace

QString sanitizeHistoryField(const QString &value) {
    QString out;
    out.reserve(std::min(value.size(), kMaxFieldChars));
    for (const QChar ch : value) {
        const ushort code = ch.unicode();
        if (code < 0x20 || code == 0x7F) continue;
        out += ch;
        if (out.size() >= kMaxFieldChars) break;
    }
    return out.trimmed();
}

QString unescapeUiHistoryValue(QStringView value) {
    QString out;
    out.reserve(value.size());
    for (qsizetype i = 0; i < value.size(); ++i) {
        if (value[i] != u'\\' || i + 1 == value.size()) {
            out += value[i];
            continue;
        }
        const QChar esc = value[++i];
        if (esc == u's') out += u' ';
        else if (esc == u'n') out += u'\n';
        else out += esc;
    }
    return out;
}

HistoryResult historyResultFromToken(const QString &token) {
    if (token == QLatin1String("accepted")) return HistoryResult::Accepted;
    if (token == QLatin1String("normal")) return HistoryResult::Normal;
    if (token == QLatin1String("rejected")) return HistoryResult::Rejected;
    if (token == QLatin1String("wrong_auth")) return HistoryResult::WrongAuth;
    if (token == QLatin1String("blocked")) return HistoryResult::Blocked;
    return HistoryResult::NetDrop;
}

QString historyResultToToken(HistoryResult result) {
    switch (result) {
    case HistoryResult::Accepted:
        return QStringLiteral("accepted");
    case HistoryResult::Normal:
        return QStringLiteral("normal");
    case HistoryResult::Rejected:
        return QStringLiteral("rejected");
    case HistoryResult::WrongAuth:
        return QStringLiteral("wrong_auth");
    case HistoryResult::Blocked:
        return QStringLiteral("blocked");
    case HistoryResult::NetDrop:
        return QStringLiteral("net_drop");
    }
    return QStringLiteral("net_drop");
}

bool parseHistoryRecord(const CoreMessage &message, ConnectionRecord &out) {
    bool okSeq = false;
    bool okTs = false;
    bool okDur = false;
    const quint64 seq = message.value(QStringLiteral("seq")).toULongLong(&okSeq);
    const qint64 ts = message.value(QStringLiteral("ts")).toLongLong(&okTs);
    const qint64 dur = message.value(QStringLiteral("dur")).toLongLong(&okDur);
    if (!okTs) return false;
    out.direction = HistoryDirection::In;
    out.seq = okSeq ? seq : 0;
    out.startUtc = ts;
    out.durationSec = okDur ? dur : -2;
    out.deviceName = sanitizeHistoryField(message.value(QStringLiteral("name")));
    out.deviceId = sanitizeHistoryField(emptyIfDash(message.value(QStringLiteral("id"))));
    out.auth = emptyIfDash(message.value(QStringLiteral("auth")));
    out.mfa = emptyIfDash(message.value(QStringLiteral("mfa")));
    out.result = historyResultFromToken(message.value(QStringLiteral("result")));
    out.why = emptyIfDash(message.value(QStringLiteral("why")));
    return true;
}

QList<ConnectionRecord> loadHistoryTsv(const QString &filePath, HistoryDirection direction, qint64 nowUtc,
                                       bool settleActiveOnCrash) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    const QByteArray rawHeader = file.readLine();
    if (!QString::fromUtf8(rawHeader).trimmed().startsWith(kTsvHeader)) return {};

    QList<ConnectionRecord> records;
    bool modifiedActive = false;
    while (!file.atEnd()) {
        const QString lineText = QString::fromUtf8(file.readLine());
        if (lineText.trimmed().isEmpty()) continue;
        const QStringList cols = lineText.split(u'\t');
        if (cols.size() < 9) continue;

        bool okSeq = false;
        bool okTs = false;
        bool okDur = false;
        const quint64 seq = cols[0].trimmed().toULongLong(&okSeq);
        const qint64 ts = cols[1].trimmed().toLongLong(&okTs);
        const qint64 dur = cols[2].trimmed().toLongLong(&okDur);
        if (!okSeq || !okTs || !okDur) continue;

        ConnectionRecord rec;
        rec.direction = direction;
        rec.seq = seq;
        rec.startUtc = ts;
        rec.durationSec = dur;
        rec.deviceName = sanitizeHistoryField(cols[3]);
        rec.deviceId = sanitizeHistoryField(emptyIfDash(cols[4]));
        rec.auth = emptyIfDash(cols[5]);
        rec.mfa = emptyIfDash(cols[6]);
        rec.result = historyResultFromToken(cols[7].trimmed());
        rec.why = emptyIfDash(cols[8].trimmed());
        if (settleActiveOnCrash && rec.durationSec == -1) {
            rec.durationSec = -2;
            rec.result = HistoryResult::NetDrop;
            modifiedActive = true;
        }
        records.append(rec);
    }
    file.close();
    records = trimHistoryEntries(std::move(records), nowUtc);
    if (modifiedActive) {
        saveHistoryTsv(filePath, records, nowUtc);
    }
    return records;
}

bool saveHistoryTsv(const QString &filePath, const QList<ConnectionRecord> &records, qint64 nowUtc, QString *errorOut) {
    QDir().mkpath(QFileInfo(filePath).dir().path());
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    const QList<ConnectionRecord> clean = trimHistoryEntries(records, nowUtc);
    QByteArray out;
    out.append("# AshDesk connections v1\n");
    for (const ConnectionRecord &r : clean) {
        const QString line = QStringLiteral("%1\t%2\t%3\t%4\t%5\t%6\t%7\t%8\t%9\n")
                                 .arg(r.seq)
                                 .arg(r.startUtc)
                                 .arg(r.durationSec)
                                 .arg(sanitizeHistoryField(r.deviceName))
                                 .arg(normalizedTokenOrDash(r.deviceId))
                                 .arg(normalizedTokenOrDash(r.auth))
                                 .arg(normalizedTokenOrDash(r.mfa))
                                 .arg(historyResultToToken(r.result))
                                 .arg(normalizedTokenOrDash(r.why));
        out.append(line.toUtf8());
    }
    if (file.write(out) != out.size()) {
        if (errorOut) *errorOut = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    return true;
}

void upsertHistoryRecord(QList<ConnectionRecord> &records, const ConnectionRecord &record) {
    for (ConnectionRecord &existing : records) {
        if (existing.direction == record.direction && existing.seq == record.seq && record.seq > 0) {
            existing = record;
            return;
        }
    }
    records.prepend(record);
}

QList<ConnectionRecord> mergeHistoryRecords(const QList<ConnectionRecord> &incoming,
                                            const QList<ConnectionRecord> &outgoing) {
    QList<ConnectionRecord> merged;
    merged.reserve(incoming.size() + outgoing.size());
    merged.append(incoming);
    merged.append(outgoing);
    std::stable_sort(merged.begin(), merged.end(), [](const ConnectionRecord &a, const ConnectionRecord &b) {
        if (a.startUtc != b.startUtc) return a.startUtc > b.startUtc;
        if (a.direction != b.direction) return int(a.direction) < int(b.direction);
        return a.seq > b.seq;
    });
    return merged;
}

QString formatHistoryTime(qint64 startUtc, const QDateTime &nowLocal) {
    const QDateTime dt = QDateTime::fromSecsSinceEpoch(startUtc, QTimeZone::LocalTime);
    const QDate date = dt.date();
    const QDate today = nowLocal.date();
    const QString hm = dt.toString(QStringLiteral("HH:mm"));
    if (date == today) return QCoreApplication::translate("ashdesk", "今天 %1").arg(hm);
    if (date == today.addDays(-1)) return QCoreApplication::translate("ashdesk", "昨天 %1").arg(hm);
    if (date.year() == today.year()) {
        if (QCoreApplication::translate("ashdesk", "历史日期格式") == QLatin1String("MMM d")) {
            return QLocale(QLocale::English).toString(date, QStringLiteral("MMM d"));
        }
        return QStringLiteral("%1 月 %2 日").arg(date.month()).arg(date.day());
    }
    return dt.toString(QStringLiteral("yyyy-MM-dd"));
}

QString formatHistoryTimeTooltip(qint64 startUtc, const QString &auth, const QString &mfa) {
    const QString fullTime =
        QDateTime::fromSecsSinceEpoch(startUtc, QTimeZone::LocalTime).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    QStringList parts{fullTime};
    if (!auth.isEmpty()) parts << auth;
    if (!mfa.isEmpty() && mfa != QLatin1String("none")) parts << mfa;
    return parts.join(QStringLiteral(" · "));
}

QString formatHistoryDuration(qint64 durationSec) {
    if (durationSec == -1) return QCoreApplication::translate("ashdesk", "进行中");
    if (durationSec < 0) return QStringLiteral("—");
    if (durationSec < 60) return QCoreApplication::translate("ashdesk", "%1 秒").arg(durationSec);
    if (durationSec < 3600) return QCoreApplication::translate("ashdesk", "%1 分").arg(durationSec / 60);
    const qint64 hours = durationSec / 3600;
    const qint64 mins = (durationSec % 3600) / 60;
    if (mins == 0) return QCoreApplication::translate("ashdesk", "%1 小时").arg(hours);
    return QCoreApplication::translate("ashdesk", "%1 小时 %2 分").arg(hours).arg(mins);
}

QString formatHistoryDirection(HistoryDirection direction) {
    return direction == HistoryDirection::In ? QCoreApplication::translate("ashdesk", "来访", "history")
                                             : QCoreApplication::translate("ashdesk", "发起", "history");
}

QString formatHistoryResultText(HistoryDirection direction, HistoryResult result) {
    switch (result) {
    case HistoryResult::Accepted:
        return direction == HistoryDirection::In ? QCoreApplication::translate("ashdesk", "已接受")
                                                 : QCoreApplication::translate("ashdesk", "已连接", "history");
    case HistoryResult::Normal:
        return QCoreApplication::translate("ashdesk", "正常结束");
    case HistoryResult::Rejected:
        return QCoreApplication::translate("ashdesk", "已拒绝");
    case HistoryResult::WrongAuth:
        return QCoreApplication::translate("ashdesk", "密码错误");
    case HistoryResult::NetDrop:
        return QCoreApplication::translate("ashdesk", "网络中断");
    case HistoryResult::Blocked:
        return QCoreApplication::translate("ashdesk", "已阻止");
    }
    return QCoreApplication::translate("ashdesk", "网络中断");
}

QString formatHistoryWhyText(const QString &why) {
    if (why == QLatin1String("rate_limit")) return QCoreApplication::translate("ashdesk", "输错密码太多次");
    if (why == QLatin1String("whitelist")) return QCoreApplication::translate("ashdesk", "不在允许的来源里");
    if (why == QLatin1String("busy")) return QCoreApplication::translate("ashdesk", "对方正在和别人连接");
    return {};
}

bool exportHistoryCsv(const QString &filePath, const QList<ConnectionRecord> &records, QString *errorOut) {
    QDir().mkpath(QFileInfo(filePath).dir().path());
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }

    QByteArray content;
    content.append("\xEF\xBB\xBF");
    const QStringList headers{
        QCoreApplication::translate("ashdesk", "本地时间"),
        QCoreApplication::translate("ashdesk", "UTC 时间"),
        QCoreApplication::translate("ashdesk", "方向", "history"),
        QCoreApplication::translate("ashdesk", "设备名称"),
        QCoreApplication::translate("ashdesk", "设备代码或地址"),
        QCoreApplication::translate("ashdesk", "主认证方式"),
        QCoreApplication::translate("ashdesk", "二次验证方式"),
        QCoreApplication::translate("ashdesk", "时长（秒）"),
        QCoreApplication::translate("ashdesk", "结果", "history"),
        QCoreApplication::translate("ashdesk", "说明"),
    };
    QStringList escapedHeaders;
    for (const QString &h : headers) escapedHeaders << csvCell(h);
    content.append(escapedHeaders.join(u',').toUtf8() + "\r\n");

    const QString unknownName = QCoreApplication::translate("ashdesk", "未知设备");
    for (const ConnectionRecord &r : records) {
        const QString localStr =
            QDateTime::fromSecsSinceEpoch(r.startUtc, QTimeZone::LocalTime).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        const QString utcStr =
            QDateTime::fromSecsSinceEpoch(r.startUtc, QTimeZone::utc()).toString(Qt::ISODate);
        const QString dirStr = formatHistoryDirection(r.direction);
        const bool unauthenticated = (r.result == HistoryResult::WrongAuth || r.result == HistoryResult::Blocked);
        const QString devName = (unauthenticated || r.deviceName.isEmpty()) ? unknownName : r.deviceName;
        const QString durStr = r.durationSec >= 0 ? QString::number(r.durationSec) : QString();
        const QString resStr = formatHistoryResultText(r.direction, r.result);
        const QString whyStr = formatHistoryWhyText(r.why);

        const QStringList row{
            csvCell(localStr),
            csvCell(utcStr),
            csvCell(dirStr),
            csvCell(devName),
            csvCell(r.deviceId),
            csvCell(r.auth),
            csvCell(r.mfa),
            csvCell(durStr),
            csvCell(resStr),
            csvCell(whyStr),
        };
        content.append(row.join(u',').toUtf8() + "\r\n");
    }

    if (file.write(content) != content.size()) {
        if (errorOut) *errorOut = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    return true;
}

} // namespace ashdesk
