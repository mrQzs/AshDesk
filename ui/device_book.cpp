#include "device_book.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>
#include <QTimer>
#include <QUuid>
#include <algorithm>

namespace ashdesk {
namespace {

constexpr int kGradientSlots = 6;

QString collapseForSearch(const QString &text) {
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        if (!c.isSpace() && c != u'-') {
            out += c.toLower();
        }
    }
    return out;
}

QString normalizeSanitizedGroup(const QString &group) {
    const QString trimmed = group.trimmed().left(kMaxGroupNameLength);
    if (trimmed.isEmpty() || trimmed == QLatin1String("未分组") ||
        trimmed.compare(QCoreApplication::translate("ashdesk", "未分组"), Qt::CaseInsensitive) == 0 ||
        trimmed.compare(QLatin1String("Ungrouped"), Qt::CaseInsensitive) == 0) {
        return {};
    }
    return trimmed;
}

QList<DeviceRecord> readRecordArray(QSettings &settings, const QString &arrayName) {
    QList<DeviceRecord> out;
    const int count = settings.beginReadArray(arrayName);
    out.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        DeviceRecord rec;
        rec.key = settings.value(QStringLiteral("key")).toString().trimmed();
        if (rec.key.isEmpty()) continue;
        rec.connectTarget = settings.value(QStringLiteral("connectTarget")).toString().trimmed();
        rec.customName = settings.value(QStringLiteral("customName")).toString().trimmed();
        rec.remoteName = settings.value(QStringLiteral("remoteName")).toString().trimmed();
        rec.group = normalizeSanitizedGroup(settings.value(QStringLiteral("group")).toString());
        rec.favorite = settings.value(QStringLiteral("favorite")).toBool();
        rec.addedManually = settings.value(QStringLiteral("addedManually")).toBool();
        rec.lastConnectedAt = settings.value(QStringLiteral("lastConnectedAt")).toLongLong();
        rec.lastSeenOnlineAt = settings.value(QStringLiteral("lastSeenOnlineAt")).toLongLong();
        rec.pairedId = settings.value(QStringLiteral("pairedId")).toString().trimmed().toLower();
        rec.macAddress = settings.value(QStringLiteral("macAddress")).toString().trimmed();
        rec.broadcastAddr = settings.value(QStringLiteral("broadcastAddr")).toString().trimmed();
        rec.peerWakeAllowed = settings.value(QStringLiteral("peerWakeAllowed")).toBool();
        rec.updatedAt = settings.value(QStringLiteral("updatedAt")).toLongLong();
        rec.syncVersion = settings.value(QStringLiteral("syncVersion")).toULongLong();
        rec.syncKeyEpoch = settings.value(QStringLiteral("syncKeyEpoch")).toUInt();
        rec.dirtyMask = static_cast<uint8_t>(settings.value(QStringLiteral("dirtyMask")).toUInt());
        rec.pendingMutationId = settings.value(QStringLiteral("pendingMutationId")).toString().trimmed();
        rec.readOnlyHigherSchema = settings.value(QStringLiteral("readOnlyHigherSchema")).toBool();
        rec.rawRemoteJson = settings.value(QStringLiteral("rawRemoteJson")).toByteArray();
        rec.syncBase.customName = settings.value(QStringLiteral("baseCustomName")).toString();
        rec.syncBase.group = normalizeSanitizedGroup(settings.value(QStringLiteral("baseGroup")).toString());
        rec.syncBase.favorite = settings.value(QStringLiteral("baseFavorite")).toBool();
        rec.syncBase.macAddress = settings.value(QStringLiteral("baseMacAddress")).toString();
        rec.syncBase.broadcastAddr = settings.value(QStringLiteral("baseBroadcastAddr")).toString();
        rec.syncBase.peerWakeAllowed = settings.value(QStringLiteral("basePeerWakeAllowed")).toBool();
        out.append(rec);
    }
    settings.endArray();
    return out;
}

void writeRecordArray(QSettings &settings, const QString &arrayName, const QList<DeviceRecord> &records) {
    settings.remove(arrayName);
    QList<const DeviceRecord *> toWrite;
    toWrite.reserve(records.size());
    for (const DeviceRecord &rec : records) {
        if (rec.isInboundOnly() && !rec.favorite && !rec.addedManually && rec.customName.isEmpty() &&
            rec.group.isEmpty() && rec.lastConnectedAt == 0) {
            continue;
        }
        toWrite.append(&rec);
    }
    settings.beginWriteArray(arrayName, static_cast<int>(toWrite.size()));
    for (qsizetype i = 0; i < toWrite.size(); ++i) {
        const DeviceRecord &rec = *toWrite[i];
        settings.setArrayIndex(static_cast<int>(i));
        settings.setValue(QStringLiteral("key"), rec.key);
        settings.setValue(QStringLiteral("connectTarget"), rec.connectTarget);
        settings.setValue(QStringLiteral("customName"), rec.customName);
        settings.setValue(QStringLiteral("remoteName"), rec.remoteName);
        settings.setValue(QStringLiteral("group"), rec.group);
        settings.setValue(QStringLiteral("favorite"), rec.favorite);
        settings.setValue(QStringLiteral("addedManually"), rec.addedManually);
        settings.setValue(QStringLiteral("lastConnectedAt"), rec.lastConnectedAt);
        settings.setValue(QStringLiteral("lastSeenOnlineAt"), rec.lastSeenOnlineAt);
        settings.setValue(QStringLiteral("pairedId"), rec.pairedId);
        settings.setValue(QStringLiteral("macAddress"), rec.macAddress);
        settings.setValue(QStringLiteral("broadcastAddr"), rec.broadcastAddr);
        settings.setValue(QStringLiteral("peerWakeAllowed"), rec.peerWakeAllowed);
        if (rec.updatedAt > 0) settings.setValue(QStringLiteral("updatedAt"), rec.updatedAt);
        if (rec.syncVersion > 0) settings.setValue(QStringLiteral("syncVersion"), static_cast<qulonglong>(rec.syncVersion));
        if (rec.syncKeyEpoch > 0) settings.setValue(QStringLiteral("syncKeyEpoch"), rec.syncKeyEpoch);
        if (rec.dirtyMask != 0) settings.setValue(QStringLiteral("dirtyMask"), static_cast<uint>(rec.dirtyMask));
        if (!rec.pendingMutationId.isEmpty()) settings.setValue(QStringLiteral("pendingMutationId"), rec.pendingMutationId);
        if (rec.readOnlyHigherSchema) settings.setValue(QStringLiteral("readOnlyHigherSchema"), true);
        if (!rec.rawRemoteJson.isEmpty()) settings.setValue(QStringLiteral("rawRemoteJson"), rec.rawRemoteJson);
        if (rec.syncVersion > 0 || rec.dirtyMask != 0) {
            settings.setValue(QStringLiteral("baseCustomName"), rec.syncBase.customName);
            settings.setValue(QStringLiteral("baseGroup"), rec.syncBase.group);
            settings.setValue(QStringLiteral("baseFavorite"), rec.syncBase.favorite);
            settings.setValue(QStringLiteral("baseMacAddress"), rec.syncBase.macAddress);
            settings.setValue(QStringLiteral("baseBroadcastAddr"), rec.syncBase.broadcastAddr);
            settings.setValue(QStringLiteral("basePeerWakeAllowed"), rec.syncBase.peerWakeAllowed);
        }
    }
    settings.endArray();
}

QList<DeviceBook::PendingTombstone> readTombstones(QSettings &settings, const QString &keyName) {
    QList<DeviceBook::PendingTombstone> out;
    const int count = settings.beginReadArray(keyName);
    out.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        DeviceBook::PendingTombstone t;
        t.key = settings.value(QStringLiteral("key")).toString().trimmed();
        t.syncVersion = settings.value(QStringLiteral("syncVersion")).toULongLong();
        t.syncKeyEpoch = settings.value(QStringLiteral("syncKeyEpoch")).toUInt();
        t.updatedAt = settings.value(QStringLiteral("updatedAt")).toLongLong();
        t.pendingMutationId = settings.value(QStringLiteral("pendingMutationId")).toString().trimmed();
        if (!t.key.isEmpty()) out.append(t);
    }
    settings.endArray();
    return out;
}

void writeTombstones(QSettings &settings, const QString &keyName, const QList<DeviceBook::PendingTombstone> &list) {
    settings.remove(keyName);
    if (list.isEmpty()) return;
    settings.beginWriteArray(keyName, static_cast<int>(list.size()));
    for (qsizetype i = 0; i < list.size(); ++i) {
        settings.setArrayIndex(static_cast<int>(i));
        const auto &t = list[i];
        settings.setValue(QStringLiteral("key"), t.key);
        settings.setValue(QStringLiteral("syncVersion"), static_cast<qulonglong>(t.syncVersion));
        settings.setValue(QStringLiteral("syncKeyEpoch"), t.syncKeyEpoch);
        settings.setValue(QStringLiteral("updatedAt"), t.updatedAt);
        settings.setValue(QStringLiteral("pendingMutationId"), t.pendingMutationId);
    }
    settings.endArray();
}

QStringList readGroupArray(QSettings &settings, const QString &keyName) {
    QStringList out;
    const int count = settings.beginReadArray(keyName);
    if (count > 0) {
        for (int i = 0; i < count; ++i) {
            settings.setArrayIndex(i);
            const QString g = normalizeSanitizedGroup(settings.value(QStringLiteral("name")).toString());
            if (!g.isEmpty() && !out.contains(g)) out.append(g);
        }
        settings.endArray();
        return out;
    }
    settings.endArray();
    for (const QString &raw : settings.value(keyName).toStringList()) {
        const QString g = normalizeSanitizedGroup(raw);
        if (!g.isEmpty() && !out.contains(g)) out.append(g);
    }
    return out;
}

void writeGroupArray(QSettings &settings, const QString &keyName, const QStringList &groups) {
    settings.remove(keyName);
    settings.beginWriteArray(keyName, static_cast<int>(groups.size()));
    for (qsizetype i = 0; i < groups.size(); ++i) {
        settings.setArrayIndex(static_cast<int>(i));
        settings.setValue(QStringLiteral("name"), groups[i]);
    }
    settings.endArray();
}

} // namespace

QString capAtGrapheme(const QString &text, qsizetype maxUnits) {
    if (text.size() <= maxUnits) return text;
    QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, text);
    graphemes.setPosition(maxUnits);
    const qsizetype cut = graphemes.isAtBoundary() ? maxUnits : graphemes.toPreviousBoundary();
    return text.left(std::max<qsizetype>(cut, 0));
}

QString DeviceRecord::displayId() const {
    if (isInboundOnly()) {
        return QCoreApplication::translate("ashdesk", "已配对设备");
    }
    if (connectTarget.contains(u'@')) {
        return formatConnectTargetDisplay(connectTarget);
    }
    QString digits;
    if (parseNumber(key, digits) > 0) {
        return groupDigits(digits);
    }
    return connectTarget.isEmpty() ? key : connectTarget;
}

QString DeviceRecord::displayName() const {
    if (!customName.isEmpty()) return customName;
    if (!remoteName.isEmpty()) return remoteName;
    if (paired && !paired->engineName.isEmpty()) return paired->engineName;
    return displayId();
}

QString DeviceRecord::labelDetail() const {
    const QString machine =
        !remoteName.isEmpty() ? remoteName : (paired && !paired->engineName.isEmpty() ? paired->engineName : QString());
    const QString detail = customName.isEmpty() ? machine : ((isInboundOnly() && !machine.isEmpty()) ? machine : displayId());
    return detail == labelOrId() ? QString() : detail;
}

int DeviceRecord::gradientSlot() const {
    const QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256);
    if (hash.isEmpty()) return 0;
    const unsigned char byte = static_cast<unsigned char>(hash.at(0));
    return static_cast<int>(byte % kGradientSlots);
}

NormalizedDeviceKey normalizeDeviceKey(const QString &raw, int defaultPort) {
    QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return {};

    // Support "<9digits>@<signalServer>[?key=...&relay=...]" and "<9digits>@public"
    const qsizetype atPos = trimmed.indexOf(u'@');
    if (atPos > 0) {
        NumberTarget xTarget;
        QString xErr;
        if (parseCrossServerTarget(trimmed, xTarget, xErr)) {
            const bool isCrossExtra = xTarget.publicServer || !xTarget.serverKey.isEmpty() ||
                                      !xTarget.relay.isEmpty() || !isBuiltInServer(xTarget.server);
            const QString target = isCrossExtra ? canonicalCrossServerTarget(xTarget) : xTarget.number;
            return {true, true, xTarget.number, target};
        }
        return {};
    }

    QString digits;
    const int numStatus = parseNumber(trimmed, digits);
    if (numStatus > 0) {
        return {true, true, digits, digits};
    }
    if (numStatus < 0) {
        // Reject decimal digit strings that fail 9-digit rules before QUrl / resolver decimal-IPv4 conversion
        return {};
    }

    Endpoint endpoint;
    QString error;
    if (parseEndpoint(trimmed, defaultPort, endpoint, error)) {
        const QString canonical = endpoint.address();
        return {true, false, canonical.toLower(), canonical};
    }
    return {};
}

AddTargetValidation validateAddDeviceTarget(const QString &raw, int defaultPort, const DeviceBook &book) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) {
        return {};
    }

    const QString formatError = QCoreApplication::translate(
        "ashdesk", "设备代码是 9 位数字；地址写成 主机 或 主机:端口；IPv6 要带端口时加方括号，如 [2001:db8::1]:44100");
    const QString duplicateError = QCoreApplication::translate("ashdesk", "这台设备已经在列表里");

    // 1. 先认 9 位设备代码，阻断纯数字流入 parseEndpoint / QUrl 后被系统解析器按十进制 IPv4 误连
    QString digits;
    const int num = parseNumber(s, digits);
    if (num > 0) {
        if (book.hasExplicitEntry(digits)) {
            return {false, true, digits, digits, groupDigits(digits), duplicateError};
        }
        return {true, true, digits, digits, groupDigits(digits), {}};
    }
    if (num < 0) {
        return {false, false, {}, {}, {}, formatError};
    }

    // 1.5. 跨服目标：设备代码@服务器[?key=...&relay=...] 或 设备代码@public
    if (s.contains(u'@')) {
        NumberTarget xTarget;
        QString xErr;
        if (!parseCrossServerTarget(s, xTarget, xErr)) {
            return {false, false, {}, {}, {}, xErr};
        }
        const QString canonical = canonicalCrossServerTarget(xTarget);
        const QString disp = formatConnectTargetDisplay(canonical);
        if (book.hasExplicitEntry(xTarget.number)) {
            return {false, true, xTarget.number, canonical, disp, duplicateError};
        }
        return {true, true, xTarget.number, canonical, disp, {}};
    }

    // 2. 带方括号的输入仅允许合法无 %zone 作用域的 IPv6 字面量
    if (s.startsWith(u'[')) {
        const qsizetype close = s.indexOf(u']');
        if (close <= 1) {
            return {false, false, {}, {}, {}, formatError};
        }
        const QString inside = s.mid(1, close - 1);
        if (inside.contains(u'%')) {
            return {false, false, {}, {}, {}, formatError};
        }
        QHostAddress ip;
        if (!ip.setAddress(inside) || ip.protocol() != QAbstractSocket::IPv6Protocol) {
            return {false, false, {}, {}, {}, formatError};
        }
        const QString tail = s.mid(close + 1);
        if (!tail.isEmpty() && !tail.startsWith(u':')) {
            return {false, false, {}, {}, {}, formatError};
        }
    } else if (s.contains(u'%')) {
        return {false, false, {}, {}, {}, formatError};
    }

    // 3. 交给 parseEndpoint 校验直连地址与 1..65535 端口范围
    Endpoint ep;
    QString epErr;
    if (!parseEndpoint(s, defaultPort, ep, epErr)) {
        const QString portError = QCoreApplication::translate("ashdesk", "端口要在 1～65535 之间");
        return {false, false, {}, {}, {}, epErr == portError ? portError : formatError};
    }

    const QString canonical = ep.address();
    const QString key = canonical.toLower();
    if (book.hasExplicitEntry(key)) {
        return {false, false, key, canonical, {}, duplicateError};
    }
    const QString defName = ep.port == defaultPort ? ep.host : canonical;
    return {true, false, key, canonical, defName, {}};
}

bool matchesDeviceSearch(const DeviceRecord &record, const QString &query) {
    const QString needle = collapseForSearch(query);
    if (needle.isEmpty()) return true;
    const QStringList haystacks{
        record.displayName(),
        record.customName,
        record.remoteName,
        record.paired ? record.paired->engineName : QString(),
        record.key,
        record.connectTarget,
        record.displayId(),
    };
    for (const QString &h : haystacks) {
        if (!h.isEmpty() && collapseForSearch(h).contains(needle)) {
            return true;
        }
    }
    return false;
}

bool GroupFilterState::matches(const DeviceRecord &record) const {
    switch (kind) {
    case Kind::All:
        return true;
    case Kind::Ungrouped:
        return record.group.isEmpty();
    case Kind::Named:
        return record.group == groupName;
    }
    return true;
}

QString GroupFilterState::buttonText() const {
    switch (kind) {
    case Kind::All:
        return QCoreApplication::translate("ashdesk", "全部分组");
    case Kind::Ungrouped:
        return QCoreApplication::translate("ashdesk", "未分组");
    case Kind::Named:
        return groupName;
    }
    return QCoreApplication::translate("ashdesk", "全部分组");
}

void GroupFilterState::onGroupRenamed(const QString &oldName, const QString &newName) {
    if (kind == Kind::Named && groupName == oldName) {
        groupName = newName;
    }
}

void GroupFilterState::onGroupDeleted(const QString &deletedName) {
    if (kind == Kind::Named && groupName == deletedName) {
        kind = Kind::All;
        groupName.clear();
    }
}

DeviceBook::DeviceBook(QObject *parent) : QObject(parent) {}

const DeviceRecord *DeviceBook::findByKey(const QString &key) const {
    for (const DeviceRecord &r : records_) {
        if (r.key == key) return &r;
    }
    return nullptr;
}

DeviceRecord *DeviceBook::findMutableByKey(const QString &key) {
    for (DeviceRecord &r : records_) {
        if (r.key == key) return &r;
    }
    return nullptr;
}

const DeviceRecord *DeviceBook::findByPairedId(const QString &pairedId) const {
    const QString norm = normalizePairedHex(pairedId);
    if (norm.isEmpty()) return nullptr;
    for (const DeviceRecord &r : records_) {
        if (r.pairedId == norm || (r.paired && r.paired->id == norm)) return &r;
    }
    return nullptr;
}

bool DeviceBook::containsKey(const QString &key) const {
    return findByKey(key) != nullptr;
}

bool DeviceBook::hasExplicitEntry(const QString &key) const {
    const DeviceRecord *rec = findByKey(key);
    return rec != nullptr && rec->hasExplicitEntry();
}

int DeviceBook::groupMemberCount(const QString &groupName) const {
    int count = 0;
    for (const DeviceRecord &r : records_) {
        if (r.group == groupName) ++count;
    }
    return count;
}

QList<DeviceRecord> DeviceBook::query(BookTab tab, const GroupFilterState &groupFilter, const QString &searchQuery) const {
    QList<DeviceRecord> result;
    result.reserve(records_.size());
    for (const DeviceRecord &r : records_) {
        bool inTab = false;
        switch (tab) {
        case BookTab::HomeRecent:
            inTab = r.lastConnectedAt > 0;
            break;
        case BookTab::HomeFavorites:
        case BookTab::DevicesFavorites:
            inTab = r.favorite;
            break;
        case BookTab::DevicesAll:
            inTab = true;
            break;
        case BookTab::DevicesPaired:
            inTab = r.isPaired();
            break;
        }
        if (!inTab) continue;
        if (tab == BookTab::DevicesAll || tab == BookTab::DevicesFavorites || tab == BookTab::DevicesPaired) {
            if (!groupFilter.matches(r)) continue;
        }
        if (!matchesDeviceSearch(r, searchQuery)) continue;
        result.append(r);
    }

    if (tab == BookTab::HomeRecent) {
        std::stable_sort(result.begin(), result.end(), [](const DeviceRecord &a, const DeviceRecord &b) {
            return a.lastConnectedAt > b.lastConnectedAt;
        });
    }
    return result;
}

QString DeviceBook::rememberConnect(const QString &rawTarget, int defaultPort, qint64 nowUnix) {
    const NormalizedDeviceKey norm = normalizeDeviceKey(rawTarget, defaultPort);
    if (!norm.valid) return {};
    const qint64 ts = nowUnix > 0 ? nowUnix : QDateTime::currentSecsSinceEpoch();

    DeviceRecord entry;
    if (DeviceRecord *existing = findMutableByKey(norm.key)) {
        entry = *existing;
        for (qsizetype i = 0; i < records_.size(); ++i) {
            if (records_[i].key == norm.key) {
                records_.removeAt(i);
                break;
            }
        }
    } else {
        entry.key = norm.key;
        entry.connectTarget = norm.connectTarget;
    }
    entry.connectTarget = norm.connectTarget;
    entry.lastConnectedAt = ts;
    records_.prepend(entry);
    trimTransientRecent();
    emit changed();
    return norm.key;
}

QString DeviceBook::upsertManual(const QString &rawTarget, int defaultPort, const QString &customName, const QString &group) {
    const NormalizedDeviceKey norm = normalizeDeviceKey(rawTarget, defaultPort);
    if (!norm.valid) return {};

    const QString cleanName = customName.trimmed().left(64);
    const QString cleanGroup = normalizeSanitizedGroup(group);
    if (!cleanGroup.isEmpty() && ensureGroupRegistered(cleanGroup)) {
        setGroupsDirtyWithNewMutation();
    }

    if (DeviceRecord *existing = findMutableByKey(norm.key)) {
        // Upgrade any existing transient record in place while preserving lastSeenOnlineAt / remoteName / paired
        existing->connectTarget = norm.connectTarget;
        existing->addedManually = true;
        if (!cleanName.isEmpty() && cleanName != existing->displayId() && cleanName != norm.connectTarget) {
            existing->customName = cleanName;
        } else if (cleanName.isEmpty()) {
            existing->customName.clear();
        }
        existing->group = cleanGroup;
        existing->markDirty(DeviceRecord::kDirtyName | DeviceRecord::kDirtyGroup | DeviceRecord::kDirtyPresence);
    } else {
        DeviceRecord rec;
        rec.key = norm.key;
        rec.connectTarget = norm.connectTarget;
        rec.addedManually = true;
        if (!cleanName.isEmpty() && cleanName != rec.displayId() && cleanName != norm.connectTarget) {
            rec.customName = cleanName;
        }
        rec.group = cleanGroup;
        rec.markDirty(DeviceRecord::kDirtyName | DeviceRecord::kDirtyGroup | DeviceRecord::kDirtyPresence);
        records_.append(rec);
    }
    emit changed();
    emit syncMutationOccurred();
    return norm.key;
}

QString DeviceBook::addFromLan(const QString &code, const QString &ipPort, const QString &machineName, int defaultPort) {
    QString cleanCode;
    const QString target = (parseNumber(code, cleanCode) > 0) ? cleanCode : ipPort.trimmed();
    const NormalizedDeviceKey norm = normalizeDeviceKey(target, defaultPort);
    if (!norm.valid) return {};

    const QString cleanMachine = machineName.trimmed().left(64);
    if (DeviceRecord *existing = findMutableByKey(norm.key)) {
        existing->connectTarget = norm.connectTarget;
        existing->addedManually = true;
        if (!cleanMachine.isEmpty()) {
            existing->remoteName = cleanMachine;
        }
        existing->markDirty(DeviceRecord::kDirtyPresence);
    } else {
        DeviceRecord rec;
        rec.key = norm.key;
        rec.connectTarget = norm.connectTarget;
        rec.addedManually = true;
        // Leave customName empty so displayName() falls back to remoteName and rename reset clears cleanly.
        rec.remoteName = cleanMachine;
        rec.markDirty(DeviceRecord::kDirtyPresence);
        records_.append(rec);
    }
    emit changed();
    emit syncMutationOccurred();
    return norm.key;
}

bool DeviceBook::setFavorite(const QString &key, bool favorite) {
    DeviceRecord *rec = findMutableByKey(key);
    if (!rec) return false;
    if (rec->favorite == favorite) return true;
    rec->favorite = favorite;
    rec->markDirty(DeviceRecord::kDirtyFavorite);
    emit changed();
    emit syncMutationOccurred();
    return true;
}

bool DeviceBook::renameAndGroup(const QString &key, const QString &customName, const QString &group) {
    DeviceRecord *rec = findMutableByKey(key);
    if (!rec) return false;
    // 截完再去尾部空白（截在空格后面时）
    const QString cleanName = capAtGrapheme(customName.trimmed(), kMaxDeviceAliasLen).trimmed();
    const QString cleanGroup = normalizeSanitizedGroup(group);
    if (!cleanGroup.isEmpty() && ensureGroupRegistered(cleanGroup)) {
        setGroupsDirtyWithNewMutation();
    }
    const QString fallbackId = rec->displayId();
    const QString nextName =
        (!cleanName.isEmpty() && cleanName != fallbackId && cleanName != rec->connectTarget) ? cleanName : QString();
    uint8_t bits = 0;
    if (rec->customName != nextName) bits |= DeviceRecord::kDirtyName;
    if (rec->group != cleanGroup) bits |= DeviceRecord::kDirtyGroup;
    rec->customName = nextName;
    rec->group = cleanGroup;
    if (bits != 0) rec->markDirty(bits);
    emit changed();
    if (bits != 0) emit syncMutationOccurred();
    return true;
}

bool DeviceBook::clearLastConnected(const QString &key) {
    DeviceRecord *rec = findMutableByKey(key);
    if (!rec || rec->lastConnectedAt == 0) return false;
    rec->lastConnectedAt = 0;
    emit changed();
    return true;
}

bool DeviceBook::updateOnlineState(const QString &key, bool online, const QString &remoteName, qint64 nowUnix) {
    DeviceRecord *rec = findMutableByKey(key);
    if (!rec) return false;
    bool updated = false;
    const QString cleanRemote = remoteName.trimmed();
    if (!cleanRemote.isEmpty() && rec->remoteName != cleanRemote) {
        rec->remoteName = cleanRemote;
        updated = true;
    }
    if (online && nowUnix > 0 && rec->lastSeenOnlineAt != nowUnix) {
        rec->lastSeenOnlineAt = nowUnix;
        updated = true;
    }
    if (updated) {
        emit changed();
    }
    return updated;
}

bool DeviceBook::updateWakeInfo(const QString &key, bool wakeAllowed, const QString &macAddress,
                                const QString &subnetCidr) {
    DeviceRecord *rec = findMutableByKey(key);
    if (!rec) return false;
    bool updated = false;
    if (rec->peerWakeAllowed != wakeAllowed) {
        rec->peerWakeAllowed = wakeAllowed;
        updated = true;
    }
    const QString cleanMac = macAddress.trimmed().toUpper();
    if (wakeAllowed && isValidMacAddress(cleanMac) && rec->macAddress != cleanMac) {
        rec->macAddress = cleanMac;
        updated = true;
    }
    const QString cleanSub = subnetCidr.trimmed();
    if (wakeAllowed && !cleanSub.isEmpty() && rec->broadcastAddr != cleanSub) {
        rec->broadcastAddr = cleanSub;
        updated = true;
    }
    if (updated) {
        rec->markDirty(DeviceRecord::kDirtyWake);
        emit changed();
        emit syncMutationOccurred();
    }
    return updated;
}

bool DeviceBook::bindPairedId(const QString &key, const QString &pairedId) {
    DeviceRecord *rec = findMutableByKey(key);
    const QString norm = normalizePairedHex(pairedId);
    if (!rec || norm.isEmpty()) return false;
    rec->pairedId = norm;
    if (rec->paired) rec->paired->id = norm;
    emit changed();
    return true;
}

bool DeviceBook::clearPairedBinding(const QString &key) {
    for (qsizetype i = 0; i < records_.size(); ++i) {
        if (records_[i].key != key) continue;
        DeviceRecord &rec = records_[i];
        rec.paired.reset();
        rec.pairedId.clear();
        if (rec.isInboundOnly() && !rec.favorite && !rec.addedManually && rec.customName.isEmpty() &&
            rec.group.isEmpty() && rec.lastConnectedAt == 0) {
            records_.removeAt(i);
        }
        emit changed();
        return true;
    }
    return false;
}

bool DeviceBook::removeRecord(const QString &key) {
    for (qsizetype i = 0; i < records_.size(); ++i) {
        if (records_[i].key == key) {
            const DeviceRecord removed = records_[i];
            const bool emitSync = !removed.isInboundOnly();
            if (emitSync && removed.syncVersion > 0) {
                PendingTombstone tomb;
                tomb.key = removed.key;
                tomb.syncVersion = removed.syncVersion;
                tomb.syncKeyEpoch = removed.syncKeyEpoch;
                tomb.updatedAt = QDateTime::currentMSecsSinceEpoch();
                tomb.pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                addOrUpdatePendingTombstone(tomb);
            }
            records_.removeAt(i);
            emit changed();
            if (emitSync) emit syncMutationOccurred();
            return true;
        }
    }
    return false;
}

void DeviceBook::applyEnginePaired(const QList<PairedState> &engineList) {
    for (qsizetype i = records_.size() - 1; i >= 0; --i) {
        records_[i].paired.reset();
        const DeviceRecord &r = records_[i];
        if (r.isInboundOnly() && !r.favorite && !r.addedManually && r.customName.isEmpty() &&
            r.group.isEmpty() && r.lastConnectedAt == 0) {
            records_.removeAt(i);
        }
    }

    QSet<QString> claimedRecordKeys;
    for (const PairedState &rawState : engineList) {
        PairedState state = rawState;
        state.id = normalizePairedHex(state.id);
        state.engineName = state.engineName.trimmed();
        if (state.id.isEmpty()) continue;

        DeviceRecord *target = nullptr;

        // 1. Exact pairedId match or dev:<id> inbound slot match
        const QString devKey = QStringLiteral("dev:") + state.id;
        for (DeviceRecord &r : records_) {
            if (claimedRecordKeys.contains(r.key)) continue;
            if (r.pairedId == state.id || r.key == devKey) {
                target = &r;
                break;
            }
        }

        // 2. Display-layer heuristic match (9-digit engineName or strictly unique remoteName match)
        if (!target && !state.engineName.isEmpty()) {
            QString digits;
            if (parseNumber(state.engineName, digits) > 0) {
                for (DeviceRecord &r : records_) {
                    if (!claimedRecordKeys.contains(r.key) && r.key == digits) {
                        target = &r;
                        break;
                    }
                }
            }
            if (!target) {
                DeviceRecord *uniqueMatch = nullptr;
                int matchCount = 0;
                for (DeviceRecord &r : records_) {
                    if (claimedRecordKeys.contains(r.key)) continue;
                    if (r.pairedId.isEmpty() && !r.remoteName.isEmpty() &&
                        r.remoteName.compare(state.engineName, Qt::CaseInsensitive) == 0) {
                        uniqueMatch = &r;
                        ++matchCount;
                    }
                }
                if (matchCount == 1) {
                    target = uniqueMatch;
                }
            }
        }

        if (target) {
            target->pairedId = state.id;
            target->paired = state;
            claimedRecordKeys.insert(target->key);
        } else {
            DeviceRecord inbound;
            inbound.key = devKey;
            inbound.pairedId = state.id;
            inbound.paired = state;
            records_.append(inbound);
            claimedRecordKeys.insert(inbound.key);
        }
    }
    emit changed();
}

bool DeviceBook::isReservedUngroupedName(const QString &trimmed) {
    return trimmed == QLatin1String("未分组") ||
           trimmed.compare(QCoreApplication::translate("ashdesk", "未分组"), Qt::CaseInsensitive) == 0 ||
           trimmed.compare(QLatin1String("Ungrouped"), Qt::CaseInsensitive) == 0;
}

GroupValidation DeviceBook::validateGroupName(const QString &draft, const QString &editingOrig) const {
    const QString trimmed = draft.trimmed();
    if (trimmed.isEmpty()) {
        return {false, true, {}, {}};
    }
    if (trimmed.size() > kMaxGroupNameLength) {
        return {false, false, trimmed,
                QCoreApplication::translate("ashdesk", "分组名称最多 %1 个字").arg(int(kMaxGroupNameLength))};
    }
    if (isReservedUngroupedName(trimmed)) {
        return {false, false, trimmed, QCoreApplication::translate("ashdesk", "「未分组」不能用作分组名")};
    }
    const QString origTrimmed = editingOrig.trimmed();
    if (trimmed != origTrimmed && groups_.contains(trimmed)) {
        return {false, false, trimmed, QCoreApplication::translate("ashdesk", "已经有叫「%1」的分组了").arg(trimmed)};
    }
    return {true, false, trimmed, {}};
}

bool DeviceBook::addGroup(const QString &name, QString *errorOut) {
    if (groups_.size() >= kMaxDeviceGroups) {
        if (errorOut) *errorOut = QCoreApplication::translate("ashdesk", "分组数量已达上限");
        return false;
    }
    const GroupValidation val = validateGroupName(name);
    if (!val.valid) {
        if (errorOut) *errorOut = val.error;
        return false;
    }
    groups_.append(val.normalized);
    setGroupsDirtyWithNewMutation();
    emit groupsChanged();
    emit changed();
    emit syncMutationOccurred();
    return true;
}

bool DeviceBook::renameGroup(const QString &oldName, const QString &newName, QString *errorOut) {
    const qsizetype idx = groups_.indexOf(oldName);
    if (idx < 0) return false;
    const GroupValidation val = validateGroupName(newName, oldName);
    if (!val.valid) {
        if (errorOut) *errorOut = val.error;
        return false;
    }
    if (val.normalized == oldName) {
        return true;
    }
    groups_[idx] = val.normalized;
    for (DeviceRecord &r : records_) {
        if (r.group == oldName) {
            r.group = val.normalized;
            r.markDirty(DeviceRecord::kDirtyGroup);
        }
    }
    setGroupsDirtyWithNewMutation();
    emit groupRenamed(oldName, val.normalized);
    emit groupsChanged();
    emit changed();
    emit syncMutationOccurred();
    return true;
}

bool DeviceBook::deleteGroup(const QString &name) {
    const qsizetype idx = groups_.indexOf(name);
    if (idx < 0) return false;
    groups_.removeAt(idx);
    for (DeviceRecord &r : records_) {
        if (r.group == name) {
            r.group.clear();
            r.markDirty(DeviceRecord::kDirtyGroup);
        }
    }
    setGroupsDirtyWithNewMutation();
    emit groupDeleted(name);
    emit groupsChanged();
    emit changed();
    emit syncMutationOccurred();
    return true;
}

void DeviceBook::migrateFromLegacy(QSettings &settings, int defaultPort, qint64 nowUnix) {
    const qint64 baseTs = std::max<qint64>(1000, nowUnix > 0 ? nowUnix : QDateTime::currentSecsSinceEpoch());

    // 1. v2 "recent" array (or fallback v1 "connections/recent" string list)
    struct LegacyRecent {
        QString address;
        QString alias;
        QString group;
        qint64 lastSeen = 0;
    };
    QList<LegacyRecent> recentRows;
    const int recentCount = settings.beginReadArray(QStringLiteral("recent"));
    for (int i = 0; i < recentCount; ++i) {
        settings.setArrayIndex(i);
        LegacyRecent item;
        item.address = settings.value(QStringLiteral("address")).toString().trimmed();
        item.alias = settings.value(QStringLiteral("alias")).toString().trimmed();
        item.group = normalizeSanitizedGroup(settings.value(QStringLiteral("group")).toString());
        item.lastSeen = std::max(settings.value(QStringLiteral("lastSeenOnlineAt")).toLongLong(),
                                 settings.value(QStringLiteral("lastSeen")).toLongLong());
        if (!item.address.isEmpty()) recentRows.append(item);
    }
    settings.endArray();
    if (recentRows.isEmpty()) {
        for (const QString &addr : settings.value(QStringLiteral("connections/recent")).toStringList()) {
            const QString clean = addr.trimmed();
            if (!clean.isEmpty()) recentRows.append({clean, {}, {}, 0});
        }
    }

    for (qsizetype i = 0; i < recentRows.size(); ++i) {
        const LegacyRecent &item = recentRows[i];
        const NormalizedDeviceKey norm = normalizeDeviceKey(item.address, defaultPort);
        if (!norm.valid) continue;
        const qint64 syntheticConnectedAt = std::max<qint64>(1, baseTs - static_cast<qint64>(i));
        if (!item.group.isEmpty()) ensureGroupRegistered(item.group);

        if (DeviceRecord *existing = findMutableByKey(norm.key)) {
            if (existing->customName.isEmpty() && !item.alias.isEmpty()) existing->customName = item.alias.left(64);
            if (existing->group.isEmpty() && !item.group.isEmpty()) existing->group = item.group;
            existing->lastConnectedAt = std::max(existing->lastConnectedAt, syntheticConnectedAt);
            if (item.lastSeen > existing->lastSeenOnlineAt) existing->lastSeenOnlineAt = item.lastSeen;
        } else {
            DeviceRecord rec;
            rec.key = norm.key;
            rec.connectTarget = norm.connectTarget;
            rec.customName = item.alias.left(64);
            rec.group = item.group;
            rec.lastConnectedAt = syntheticConnectedAt;
            rec.lastSeenOnlineAt = item.lastSeen;
            records_.append(rec);
        }
    }

    // 2. v2 "devices" favorite table
    const int favCount = settings.beginReadArray(QStringLiteral("devices"));
    for (int i = 0; i < favCount; ++i) {
        settings.setArrayIndex(i);
        const QString name = settings.value(QStringLiteral("name")).toString().trimmed();
        const QString address = settings.value(QStringLiteral("address")).toString().trimmed();
        const QString group = normalizeSanitizedGroup(settings.value(QStringLiteral("group")).toString());
        if (address.isEmpty()) continue;
        const NormalizedDeviceKey norm = normalizeDeviceKey(address, defaultPort);
        if (!norm.valid) continue;
        if (!group.isEmpty()) ensureGroupRegistered(group);

        if (DeviceRecord *existing = findMutableByKey(norm.key)) {
            existing->favorite = true;
            existing->addedManually = true;
            if (existing->customName.isEmpty() && !name.isEmpty() && name != existing->displayId() &&
                name != norm.connectTarget) {
                existing->customName = name.left(64);
            }
            if (existing->group.isEmpty() && !group.isEmpty()) {
                existing->group = group;
            }
        } else {
            DeviceRecord rec;
            rec.key = norm.key;
            rec.connectTarget = norm.connectTarget;
            rec.favorite = true;
            rec.addedManually = true;
            if (!name.isEmpty() && name != rec.displayId() && name != norm.connectTarget) {
                rec.customName = name.left(64);
            }
            rec.group = group;
            records_.append(rec);
        }
    }
    settings.endArray();
    emit groupsChanged();
    emit changed();
}

bool DeviceBook::load(QSettings &settings) {
    QList<DeviceRecord> loaded = readRecordArray(settings, QStringLiteral("deviceBook"));
    QStringList loadedGroups = readGroupArray(settings, QStringLiteral("deviceGroups"));
    bool recoveredFromBackup = false;

    const QList<DeviceRecord> backup = readRecordArray(settings, QStringLiteral("deviceBookBackup"));
    // save() 写完主数组才删备份，所以备份还在说明上一次保存没做完。新增记录的那次保存在两次写入之间被打断时，
    // 主数组还是旧的、比备份短，但不是空的
    if (backup.size() > loaded.size()) {
        loaded = backup;
        const QStringList backupGroups = readGroupArray(settings, QStringLiteral("deviceGroupsBackup"));
        if (!backupGroups.isEmpty()) loadedGroups = backupGroups;
        recoveredFromBackup = true;
    }

    records_.clear();
    groups_.clear();

    QSet<QString> seenKeys;
    for (DeviceRecord &rec : loaded) {
        if (seenKeys.contains(rec.key)) continue;
        seenKeys.insert(rec.key);
        records_.append(rec);
    }

    for (const QString &g : loadedGroups) {
        ensureGroupRegistered(g);
    }
    for (const DeviceRecord &r : std::as_const(records_)) {
        if (!r.group.isEmpty()) ensureGroupRegistered(r.group);
    }

    const QString metaPrefix = recoveredFromBackup ? QStringLiteral("deviceSyncMetaBackup/")
                                                   : QStringLiteral("deviceSyncMeta/");
    syncedAccountId_ = settings.value(metaPrefix + QStringLiteral("accountId")).toString();
    localDeviceSyncSeq_ = settings.value(metaPrefix + QStringLiteral("seq")).toULongLong();
    localAccountCfgEpoch_ = settings.value(metaPrefix + QStringLiteral("cfgEpoch")).toUInt();
    groupsSyncVersion_ = settings.value(metaPrefix + QStringLiteral("groupsVersion")).toULongLong();
    groupsKeyEpoch_ = settings.value(metaPrefix + QStringLiteral("groupsEpoch")).toUInt();
    groupsDirty_ = settings.value(metaPrefix + QStringLiteral("groupsDirty")).toBool();
    groupsMutationId_ = settings.value(metaPrefix + QStringLiteral("groupsMutationId")).toString();
    groupsUpdatedAt_ = settings.value(metaPrefix + QStringLiteral("groupsUpdatedAt")).toLongLong();
    baseGroups_ = settings.value(metaPrefix + QStringLiteral("baseGroups")).toStringList();
    pendingTombstones_ =
        readTombstones(settings, recoveredFromBackup ? QStringLiteral("pendingTombstonesBackup")
                                                       : QStringLiteral("pendingTombstones"));

    emit groupsChanged();
    emit changed();
    return recoveredFromBackup || !records_.isEmpty() || !groups_.isEmpty();
}

bool DeviceBook::save(QSettings &settings, QString *errorOut) const {
    const auto fail = [&](const QString &detail) {
        if (errorOut) *errorOut = detail;
        return false;
    };

    const auto writeSyncMeta = [&](const QString &prefix) {
        settings.setValue(prefix + QStringLiteral("accountId"), syncedAccountId_);
        settings.setValue(prefix + QStringLiteral("seq"), static_cast<qulonglong>(localDeviceSyncSeq_));
        settings.setValue(prefix + QStringLiteral("cfgEpoch"), localAccountCfgEpoch_);
        settings.setValue(prefix + QStringLiteral("groupsVersion"), static_cast<qulonglong>(groupsSyncVersion_));
        settings.setValue(prefix + QStringLiteral("groupsEpoch"), groupsKeyEpoch_);
        settings.setValue(prefix + QStringLiteral("groupsDirty"), groupsDirty_);
        settings.setValue(prefix + QStringLiteral("groupsMutationId"), groupsMutationId_);
        settings.setValue(prefix + QStringLiteral("groupsUpdatedAt"), groupsUpdatedAt_);
        settings.setValue(prefix + QStringLiteral("baseGroups"), baseGroups_);
    };

    // Write backup arrays first so an interrupted primary write can be recovered on next startup
    writeRecordArray(settings, QStringLiteral("deviceBookBackup"), records_);
    writeGroupArray(settings, QStringLiteral("deviceGroupsBackup"), groups_);
    writeSyncMeta(QStringLiteral("deviceSyncMetaBackup/"));
    writeTombstones(settings, QStringLiteral("pendingTombstonesBackup"), pendingTombstones_);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        return fail(QCoreApplication::translate("ashdesk", "保存失败，请检查配置目录权限"));
    }

    writeRecordArray(settings, QStringLiteral("deviceBook"), records_);
    writeGroupArray(settings, QStringLiteral("deviceGroups"), groups_);
    writeSyncMeta(QStringLiteral("deviceSyncMeta/"));
    writeTombstones(settings, QStringLiteral("pendingTombstones"), pendingTombstones_);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        return fail(QCoreApplication::translate("ashdesk", "保存失败，请检查配置目录权限"));
    }

    settings.remove(QStringLiteral("deviceBookBackup"));
    settings.remove(QStringLiteral("deviceGroupsBackup"));
    settings.remove(QStringLiteral("deviceSyncMetaBackup"));
    settings.remove(QStringLiteral("pendingTombstonesBackup"));
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        return fail(QCoreApplication::translate("ashdesk", "保存失败，请检查配置目录权限"));
    }
    return true;
}

void DeviceBook::clear() {
    records_.clear();
    groups_.clear();
    syncedAccountId_.clear();
    localDeviceSyncSeq_ = 0;
    localAccountCfgEpoch_ = 0;
    groupsSyncVersion_ = 0;
    groupsKeyEpoch_ = 0;
    groupsDirty_ = false;
    groupsMutationId_.clear();
    groupsUpdatedAt_ = 0;
    baseGroups_.clear();
    pendingTombstones_.clear();
    emit groupsChanged();
    emit changed();
}

QString DeviceBook::normalizePairedHex(const QString &pairedId) {
    return pairedId.trimmed().toLower();
}

void DeviceBook::trimTransientRecent() {
    // Sort or walk records_; preserve non-transient records and keep at most kMaxRecentTransient newest pure transient rows
    QList<qsizetype> transientIndices;
    for (qsizetype i = 0; i < records_.size(); ++i) {
        const DeviceRecord &r = records_[i];
        const bool isTransient = !r.favorite && !r.addedManually && r.customName.isEmpty() && r.group.isEmpty() &&
                                 !r.paired.has_value() && r.pairedId.isEmpty() && r.lastConnectedAt > 0;
        if (isTransient) transientIndices.append(i);
    }
    if (transientIndices.size() <= kMaxRecentTransient) return;

    std::stable_sort(transientIndices.begin(), transientIndices.end(), [&](qsizetype a, qsizetype b) {
        return records_[a].lastConnectedAt > records_[b].lastConnectedAt;
    });
    QList<qsizetype> toRemove;
    for (qsizetype i = kMaxRecentTransient; i < transientIndices.size(); ++i) {
        toRemove.append(transientIndices[i]);
    }
    std::sort(toRemove.begin(), toRemove.end(), std::greater<qsizetype>());
    for (const qsizetype idx : toRemove) {
        records_.removeAt(idx);
    }
}

bool DeviceBook::ensureGroupRegistered(const QString &groupName) {
    const QString clean = normalizeSanitizedGroup(groupName);
    if (clean.isEmpty() || groups_.contains(clean) || groups_.size() >= kMaxDeviceGroups) return false;
    groups_.append(clean);
    return true;
}

void DeviceRecord::markDirty(uint8_t bits, qint64 nowMs) {
    if (isInboundOnly()) return;
    dirtyMask |= bits;
    updatedAt = nowMs > 0 ? nowMs : QDateTime::currentMSecsSinceEpoch();
    if (pendingMutationId.isEmpty()) {
        pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
}

void DeviceRecord::clearSyncDirty() {
    dirtyMask = 0;
    pendingMutationId.clear();
    syncBase = currentSyncFields();
}

void DeviceBook::setSyncCursor(quint64 seq, quint32 epoch) {
    localDeviceSyncSeq_ = seq;
    localAccountCfgEpoch_ = epoch;
}

bool DeviceBook::bindSyncedAccount(const QString &accountId) {
    if (syncedAccountId_ == accountId) return false;
    syncedAccountId_ = accountId;
    resetSyncVersionOnly();
    return true;
}

void DeviceBook::resetSyncVersionOnly() {
    localDeviceSyncSeq_ = 0;
    localAccountCfgEpoch_ = 0;
    groupsSyncVersion_ = 0;
    groupsKeyEpoch_ = 0;
    groupsDirty_ = !groups_.isEmpty();
    groupsMutationId_ = groupsDirty_ ? QUuid::createUuid().toString(QUuid::WithoutBraces) : QString();
    groupsUpdatedAt_ = groupsDirty_ ? QDateTime::currentMSecsSinceEpoch() : 0;
    baseGroups_.clear();
    pendingTombstones_.clear();
    for (DeviceRecord &rec : records_) {
        rec.syncVersion = 0;
        rec.syncKeyEpoch = 0;
        rec.dirtyMask = 0;
        rec.pendingMutationId.clear();
        rec.readOnlyHigherSchema = false;
        rec.rawRemoteJson.clear();
        rec.syncBase = {};
    }
}

void DeviceBook::markGroupsSynced(const QStringList &syncedGroups, quint64 version, quint32 epoch) {
    baseGroups_ = syncedGroups;
    groupsSyncVersion_ = version;
    groupsKeyEpoch_ = epoch;
    groupsDirty_ = false;
    groupsMutationId_.clear();
}

void DeviceBook::applySyncedGroups(const QStringList &remoteGroups, quint64 version, quint32 epoch) {
    QStringList sanitized;
    for (const QString &g : remoteGroups) {
        const QString clean = normalizeSanitizedGroup(g);
        if (!clean.isEmpty() && !sanitized.contains(clean) && sanitized.size() < kMaxDeviceGroups) {
            sanitized.append(clean);
        }
    }
    groups_ = sanitized;
    baseGroups_ = sanitized;
    groupsSyncVersion_ = version;
    groupsKeyEpoch_ = epoch;
    groupsDirty_ = false;
    groupsMutationId_.clear();
    emit groupsChanged();
    emit changed();
}

void DeviceBook::setGroupsDirtyWithNewMutation(qint64 nowMs) {
    groupsDirty_ = true;
    groupsUpdatedAt_ = nowMs > 0 ? nowMs : QDateTime::currentMSecsSinceEpoch();
    groupsMutationId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
}

void DeviceBook::upsertSyncedRecord(const DeviceRecord &record) {
    for (DeviceRecord &rec : records_) {
        if (rec.key == record.key) {
            const std::optional<PairedState> runtimePaired = rec.paired;
            const QString runtimePairedId = rec.pairedId;
            rec = record;
            if (!rec.paired.has_value() && runtimePaired.has_value()) rec.paired = runtimePaired;
            if (rec.pairedId.isEmpty() && !runtimePairedId.isEmpty()) rec.pairedId = runtimePairedId;
            if (!rec.group.isEmpty()) ensureGroupRegistered(rec.group);
            emit changed();
            return;
        }
    }
    records_.append(record);
    if (!record.group.isEmpty()) ensureGroupRegistered(record.group);
    emit changed();
}

bool DeviceBook::removeSyncedRecord(const QString &key) {
    for (qsizetype i = 0; i < records_.size(); ++i) {
        if (records_[i].key != key) continue;
        if (records_[i].paired.has_value()) {
            // S3: retain engine paired entry as transient dev:<32hex> in memory without pushing to cloud
            PairedState st = *records_[i].paired;
            records_.removeAt(i);
            const QString devKey = QStringLiteral("dev:") + st.id;
            if (!findByKey(devKey)) {
                DeviceRecord inbound;
                inbound.key = devKey;
                inbound.pairedId = st.id;
                inbound.paired = std::move(st);
                records_.append(inbound);
            }
        } else {
            records_.removeAt(i);
        }
        emit changed();
        return true;
    }
    return false;
}

void DeviceBook::removePendingTombstone(const QString &key) {
    for (qsizetype i = pendingTombstones_.size() - 1; i >= 0; --i) {
        if (pendingTombstones_[i].key == key) pendingTombstones_.removeAt(i);
    }
}

void DeviceBook::addOrUpdatePendingTombstone(const PendingTombstone &tombstone) {
    for (PendingTombstone &existing : pendingTombstones_) {
        if (existing.key == tombstone.key) {
            existing = tombstone;
            return;
        }
    }
    pendingTombstones_.append(tombstone);
}

// ---------------- PairedRevokeGuard ----------------

PairedRevokeGuard::PairedRevokeGuard(DeviceBook *book, Transport transport, QObject *parent)
    : QObject(parent), book_(book), transport_(std::move(transport)) {}

bool PairedRevokeGuard::isRevoking(const QString &pairedId) const {
    const QString norm = pairedId.trimmed().toLower();
    for (const PendingRequest &req : pending_) {
        if (req.pairedId == norm) return true;
    }
    return false;
}

void PairedRevokeGuard::revokePairedAsync(const QString &recordKey, const QString &pairedId, bool removeRecordOnSuccess,
                                          Callback done, int timeoutMs) {
    const QString normId = pairedId.trimmed().toLower();
    if (normId.isEmpty()) {
        if (done) done(false, QStringLiteral("invalid"), QCoreApplication::translate("ashdesk", "设备配对标识无效"));
        return;
    }
    if (isRevoking(normId)) {
        if (done) done(false, QStringLiteral("busy"), QCoreApplication::translate("ashdesk", "正在处理中，请稍候"));
        return;
    }

    // Service agent == "0" means service is restarting/stopped: svc pipe drops commands without @ui revoked
    const bool attached = transport_.isServiceAttached && transport_.isServiceAttached();
    const QString agent = transport_.serviceAgent ? transport_.serviceAgent() : QString();
    if (attached && agent == QLatin1String("0")) {
        if (done) {
            done(false, QStringLiteral("starting"), QCoreApplication::translate("ashdesk", "主机正在启动，稍后再试"));
        }
        return;
    }

    const quint64 token = nextToken_++;
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    const int effectiveTimeoutMs = std::max(1, timeoutMs);
    timer->setInterval(effectiveTimeoutMs);

    PendingRequest req{token, recordKey, normId, removeRecordOnSuccess, std::move(done), timer};
    pending_.append(req);
    emit pendingChanged(recordKey, true);

    connect(timer, &QTimer::timeout, this, [this, token] {
        finishRequest(token, false, QStringLiteral("timeout"),
                      QCoreApplication::translate("ashdesk", "撤销配对超时，请稍后再试"));
    });
    timer->start();

    const bool hostBusy = transport_.isHostBusy && transport_.isHostBusy();
    if (hostBusy) {
        if (!transport_.sendHostCommand || !transport_.sendHostCommand(QStringLiteral("revoke ") + normId)) {
            finishRequest(token, false, QStringLiteral("send-failed"),
                          QCoreApplication::translate("ashdesk", "撤销配对失败"));
        }
        return;
    }

    if (!transport_.runHostTool) {
        finishRequest(token, false, QStringLiteral("unavailable"),
                      QCoreApplication::translate("ashdesk", "无法启动主机工具"));
        return;
    }
    transport_.runHostTool({QStringLiteral("--revoke"), normId, QStringLiteral("--ui-control")},
                           [this, token](int exitCode, const QString &error) {
                               const QString normErr = error.trimmed().toLower();
                               if (normErr == QLatin1String("store")) {
                                   finishRequest(
                                       token, false, QStringLiteral("store"),
                                       QCoreApplication::translate("ashdesk",
                                                                   "已撤销配对，但设备表没能保存，主机重启后这台设备会回来"));
                               } else if (normErr == QLatin1String("none") || (normErr.isEmpty() && exitCode == 0)) {
                                   finishRequest(token, true, normErr == QLatin1String("none") ? QStringLiteral("none") : QString(), {});
                               } else {
                                   finishRequest(token, false, normErr.isEmpty() ? QStringLiteral("failed") : normErr,
                                                 QCoreApplication::translate("ashdesk", "撤销配对失败"));
                               }
                           });
}

void PairedRevokeGuard::onHostRevokedReply(const QString &pairedId, bool ok, const QString &error) {
    const QString normId = pairedId.trimmed().toLower();
    quint64 matchedToken = 0;
    for (const PendingRequest &req : std::as_const(pending_)) {
        if (normId.isEmpty() || req.pairedId == normId || req.pairedId.startsWith(normId)) {
            matchedToken = req.token;
            break;
        }
    }
    if (matchedToken == 0) return;

    const QString normErr = error.trimmed().toLower();
    if (normErr == QLatin1String("store")) {
        finishRequest(matchedToken, false, QStringLiteral("store"),
                      QCoreApplication::translate("ashdesk", "已撤销配对，但设备表没能保存，主机重启后这台设备会回来"));
        return;
    }
    if (ok || normErr == QLatin1String("none")) {
        finishRequest(matchedToken, true, normErr == QLatin1String("none") ? QStringLiteral("none") : QString(), {});
        return;
    }
    finishRequest(matchedToken, false, normErr.isEmpty() ? QStringLiteral("failed") : normErr,
                  QCoreApplication::translate("ashdesk", "撤销配对失败"));
}

void PairedRevokeGuard::cancelAll() {
    while (!pending_.isEmpty()) {
        finishRequest(pending_.front().token, false, QStringLiteral("canceled"), {});
    }
}

void PairedRevokeGuard::finishRequest(quint64 token, bool ok, const QString &code, const QString &message) {
    qsizetype idx = -1;
    for (qsizetype i = 0; i < pending_.size(); ++i) {
        if (pending_[i].token == token) {
            idx = i;
            break;
        }
    }
    if (idx < 0) return;

    PendingRequest req = pending_.takeAt(idx);
    if (req.timer) {
        req.timer->stop();
        req.timer->deleteLater();
    }

    if (ok && book_) {
        if (req.removeOnSuccess) {
            book_->removeRecord(req.recordKey);
        } else {
            book_->clearPairedBinding(req.recordKey);
        }
    }
    emit pendingChanged(req.recordKey, false);
    if (req.callback) {
        req.callback(ok, code, message);
    }
}

} // namespace ashdesk
