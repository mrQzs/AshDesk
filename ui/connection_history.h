#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

namespace ashdesk {

struct CoreMessage;

constexpr int kMaxHistoryEntries = 5000;
constexpr qint64 kHistoryRetentionDays = 90;
constexpr int kHistoryPageSize = 50;

enum class HistoryDirection { In, Out };

enum class HistoryResult { Accepted, Normal, Rejected, WrongAuth, NetDrop, Blocked };

struct ConnectionRecord {
    HistoryDirection direction = HistoryDirection::In;
    quint64 seq = 0;
    qint64 startUtc = 0;
    // -1 = active session, -2 = failed/rejected/blocked before stream, >= 0 = seconds
    qint64 durationSec = -2;
    QString deviceName;
    QString deviceId;
    QString auth;
    QString mfa;
    HistoryResult result = HistoryResult::Normal;
    QString why;

    bool operator==(const ConnectionRecord &other) const {
        return direction == other.direction && seq == other.seq && startUtc == other.startUtc &&
               durationSec == other.durationSec && deviceName == other.deviceName && deviceId == other.deviceId &&
               auth == other.auth && mfa == other.mfa && result == other.result && why == other.why;
    }
};

QString sanitizeHistoryField(const QString &value);
QString unescapeUiHistoryValue(QStringView value);

HistoryResult historyResultFromToken(const QString &token);
QString historyResultToToken(HistoryResult result);

bool parseHistoryRecord(const CoreMessage &message, ConnectionRecord &out);

QList<ConnectionRecord> loadHistoryTsv(const QString &filePath, HistoryDirection direction,
                                       qint64 nowUtc = QDateTime::currentSecsSinceEpoch(),
                                       bool settleActiveOnCrash = false);
bool saveHistoryTsv(const QString &filePath, const QList<ConnectionRecord> &records,
                    qint64 nowUtc = QDateTime::currentSecsSinceEpoch(), QString *errorOut = nullptr);

void upsertHistoryRecord(QList<ConnectionRecord> &records, const ConnectionRecord &record);
QList<ConnectionRecord> mergeHistoryRecords(const QList<ConnectionRecord> &incoming,
                                            const QList<ConnectionRecord> &outgoing);

QString formatHistoryTime(qint64 startUtc, const QDateTime &nowLocal = QDateTime::currentDateTime());
QString formatHistoryTimeTooltip(qint64 startUtc, const QString &auth, const QString &mfa);
QString formatHistoryDuration(qint64 durationSec);
QString formatHistoryDirection(HistoryDirection direction);
QString formatHistoryResultText(HistoryDirection direction, HistoryResult result);
QString formatHistoryWhyText(const QString &why);

bool exportHistoryCsv(const QString &filePath, const QList<ConnectionRecord> &records, QString *errorOut = nullptr);

} // namespace ashdesk
