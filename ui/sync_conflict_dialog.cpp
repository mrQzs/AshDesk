#include "sync_conflict_dialog.h"

#include "controls.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace ashdesk {

SyncConflictDialog::SyncConflictDialog(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("syncConflictDialog"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    auto *headRow = new QHBoxLayout;
    headRow->setContentsMargins(0, 0, 0, 0);
    headRow->setSpacing(12);
    badge_ = new QWidget;
    badge_->setObjectName(QStringLiteral("dialogIcon"));
    badge_->setProperty("tone", "warn");
    badge_->setFixedSize(40, 40);
    auto *badgeLay = new QVBoxLayout(badge_);
    badgeLay->setContentsMargins(0, 0, 0, 0);
    iconView_ = new IconView(20);
    badgeLay->addWidget(iconView_, 0, Qt::AlignCenter);
    headRow->addWidget(badge_, 0, Qt::AlignTop);

    auto *titleCol = new QVBoxLayout;
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(2);
    titleLabel_ = new QLabel(tr("两台电脑上的设备列表不一样"));
    titleLabel_->setObjectName(QStringLiteral("sheetTitle"));
    titleLabel_->setWordWrap(true);
    titleCol->addWidget(titleLabel_);
    subtitleLabel_ = new QLabel(tr("没有自动覆盖，等你选"));
    subtitleLabel_->setObjectName(QStringLiteral("sheetBody"));
    subtitleLabel_->setWordWrap(true);
    titleCol->addWidget(subtitleLabel_);
    headRow->addLayout(titleCol, 1);
    layout->addLayout(headRow);

    // Dual-column comparison header (.cmp)
    auto *cmpFrame = new QFrame;
    cmpFrame->setObjectName(QStringLiteral("syncConflictCmp"));
    auto *cmpRow = new QHBoxLayout(cmpFrame);
    cmpRow->setContentsMargins(10, 8, 10, 8);
    cmpRow->setSpacing(12);

    auto *localCol = new QVBoxLayout;
    localCol->setContentsMargins(0, 0, 0, 0);
    localCol->setSpacing(2);
    localColTitle_ = new QLabel(tr("这台电脑"));
    localColTitle_->setProperty("role", "kvLabel");
    localColTitle_->setWordWrap(true);
    localColTime_ = new QLabel;
    localColTime_->setProperty("role", "muted");
    localColTime_->setWordWrap(true);
    localCol->addWidget(localColTitle_);
    localCol->addWidget(localColTime_);
    cmpRow->addLayout(localCol, 1);

    auto *remoteCol = new QVBoxLayout;
    remoteCol->setContentsMargins(0, 0, 0, 0);
    remoteCol->setSpacing(2);
    remoteColTitle_ = new QLabel;
    remoteColTitle_->setProperty("role", "kvLabel");
    remoteColTitle_->setWordWrap(true);
    remoteColTime_ = new QLabel;
    remoteColTime_->setProperty("role", "muted");
    remoteColTime_->setWordWrap(true);
    remoteCol->addWidget(remoteColTitle_);
    remoteCol->addWidget(remoteColTime_);
    cmpRow->addLayout(remoteCol, 1);
    layout->addWidget(cmpFrame);

    // Diff rows list (.chg-list)
    auto *listFrame = new QFrame;
    listFrame->setObjectName(QStringLiteral("importDiffList"));
    auto *listWrap = new QVBoxLayout(listFrame);
    listWrap->setContentsMargins(0, 0, 0, 0);
    scroll_ = new QScrollArea;
    scroll_->setObjectName(QStringLiteral("syncConflictScroll"));
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setMaximumHeight(240);
    auto *listHost = new QWidget;
    rowsLayout_ = new QVBoxLayout(listHost);
    rowsLayout_->setContentsMargins(12, 6, 12, 6);
    rowsLayout_->setSpacing(0);
    scroll_->setWidget(listHost);
    listWrap->addWidget(scroll_);
    layout->addWidget(listFrame);

    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 4, 0, 0);
    actions->setSpacing(8);
    laterBtn_ = new QPushButton(tr("稍后再说"));
    laterBtn_->setObjectName(QStringLiteral("syncConflictLater"));
    actions->addWidget(laterBtn_);
    actions->addStretch(1);
    useRemoteBtn_ = new QPushButton;
    useRemoteBtn_->setObjectName(QStringLiteral("syncConflictUseRemote"));
    actions->addWidget(useRemoteBtn_);
    useLocalBtn_ = new QPushButton(tr("用这台的"));
    useLocalBtn_->setObjectName(QStringLiteral("syncConflictUseLocal"));
    useLocalBtn_->setProperty("role", "primary");
    actions->addWidget(useLocalBtn_);
    layout->addLayout(actions);

    connect(laterBtn_, &QPushButton::clicked, this, &SyncConflictDialog::deferred);
    connect(useRemoteBtn_, &QPushButton::clicked, this, [this] { emit useRemoteChosen(entryIds_); });
    connect(useLocalBtn_, &QPushButton::clicked, this, [this] { emit useLocalChosen(entryIds_); });
}

void SyncConflictDialog::setIcon(const QIcon &warnIcon) { iconView_->setIcon(warnIcon); }

void SyncConflictDialog::setDeviceConflicts(const QList<DeviceSyncConflict> &conflicts) {
    QList<SyncConflictEntry> entries;
    entries.reserve(conflicts.size());
    for (const DeviceSyncConflict &c : conflicts) {
        const QString peerName =
            c.remoteDeviceName.trimmed().isEmpty() ? tr("另一台设备") : c.remoteDeviceName.trimmed();
        SyncConflictEntry entry;
        entry.id = c.key;
        entry.itemTitle = c.displayTarget;
        entry.diffSummary = describeDeviceConflict(c, peerName);
        entry.remoteDeviceName = peerName;
        entry.localTimeMs = c.localUpdatedAtMs;
        entry.remoteTimeMs = c.remoteUpdatedAtMs;
        entries.append(std::move(entry));
    }
    setGenericConflicts(tr("两台电脑上的设备列表不一样"), tr("没有自动覆盖，等你选"), entries);
}

void SyncConflictDialog::setGenericConflicts(const QString &title, const QString &subtitle,
                                             const QList<SyncConflictEntry> &entries) {
    titleLabel_->setText(title);
    subtitleLabel_->setText(subtitle);
    entryIds_.clear();

    while (QLayoutItem *item = rowsLayout_->takeAt(0)) {
        if (QWidget *w = item->widget()) w->deleteLater();
        delete item;
    }

    QString peerName = tr("另一台设备");
    qint64 maxLocalMs = 0;
    qint64 maxRemoteMs = 0;
    for (const SyncConflictEntry &e : entries) {
        entryIds_.append(e.id);
        if (!e.remoteDeviceName.trimmed().isEmpty()) peerName = e.remoteDeviceName.trimmed();
        maxLocalMs = std::max(maxLocalMs, e.localTimeMs);
        maxRemoteMs = std::max(maxRemoteMs, e.remoteTimeMs);
    }

    localColTime_->setText(formatConflictTimestamp(maxLocalMs));
    remoteColTitle_->setText(peerName);
    const QString remoteTime = formatConflictTimestamp(maxRemoteMs);
    remoteColTime_->setText(remoteTime.isEmpty() ? tr("已同步到云端")
                                                 : tr("%1 · 已同步到云端").arg(remoteTime));
    useRemoteBtn_->setText(tr("用 %1 的").arg(peerName));

    for (int i = 0; i < entries.size(); ++i) {
        const SyncConflictEntry &e = entries[i];
        auto *row = new QFrame;
        row->setProperty("role", "importDiffRow");
        row->setProperty("last", i + 1 == entries.size());
        auto *rowLay = new QVBoxLayout(row);
        rowLay->setContentsMargins(0, 8, 0, 8);
        rowLay->setSpacing(2);

        auto *titleLbl = new QLabel(e.itemTitle);
        titleLbl->setProperty("role", "diffTo");
        titleLbl->setWordWrap(true);
        rowLay->addWidget(titleLbl);

        auto *diffLbl = new QLabel(e.diffSummary);
        diffLbl->setProperty("role", "diffFrom");
        diffLbl->setWordWrap(true);
        rowLay->addWidget(diffLbl);
        rowsLayout_->addWidget(row);
    }
}

QString SyncConflictDialog::formatConflictTimestamp(qint64 ms) {
    if (ms <= 0) return {};
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(ms).toLocalTime();
    return dt.toString(QStringLiteral("HH:mm"));
}

QString SyncConflictDialog::describeDeviceConflict(const DeviceSyncConflict &c, const QString &peerName) {
    if (c.remoteDeleted) {
        const QString localDesc =
            c.localRecord.customName.isEmpty()
                ? tr("本地有未同步修改")
                : tr("已改名为「%1」").arg(c.localRecord.customName);
        return tr("这台电脑：%1 · %2：已从列表移除").arg(localDesc, peerName);
    }
    if (c.localDeleted) {
        const QString remoteDesc = c.remotePayload.customName.isEmpty()
                                       ? tr("保留此设备")
                                       : tr("改名为「%1」").arg(c.remotePayload.customName);
        return tr("这台电脑：已从列表移除 · %1：%2").arg(peerName, remoteDesc);
    }

    QStringList parts;
    const auto fieldText = [&](const QString &field) {
        if (field == QLatin1String("name")) {
            const QString loc = c.localRecord.customName.isEmpty() ? c.localRecord.displayId()
                                                                   : c.localRecord.customName;
            const QString rem =
                c.remotePayload.customName.isEmpty() ? c.remotePayload.key : c.remotePayload.customName;
            return tr("名称：%1 · %2：%3").arg(loc, peerName, rem);
        }
        if (field == QLatin1String("group")) {
            const QString loc = c.localRecord.group.isEmpty() ? tr("未分组") : c.localRecord.group;
            const QString rem = c.remotePayload.group.isEmpty() ? tr("未分组") : c.remotePayload.group;
            return tr("分组：%1 · %2：%3").arg(loc, peerName, rem);
        }
        if (field == QLatin1String("favorite")) {
            const QString loc = c.localRecord.favorite ? tr("已收藏") : tr("未收藏");
            const QString rem = c.remotePayload.favorite ? tr("已收藏") : tr("未收藏");
            return tr("收藏：%1 · %2：%3").arg(loc, peerName, rem);
        }
        return tr("网络唤醒设置不同");
    };
    for (const QString &f : c.changedFields) parts.append(fieldText(f));
    if (parts.isEmpty()) parts.append(tr("设备属性存在冲突"));
    return parts.join(QStringLiteral("；"));
}

} // namespace ashdesk
