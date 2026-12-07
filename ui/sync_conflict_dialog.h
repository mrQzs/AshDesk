#pragma once

#include "device_sync.h"

#include <QColor>
#include <QIcon>
#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>

class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace ashdesk {

class IconView;

struct SyncConflictEntry {
    QString id;
    QString itemTitle;
    QString diffSummary;
    QString remoteDeviceName;
    qint64 localTimeMs = 0;
    qint64 remoteTimeMs = 0;
};

class SyncConflictDialog final : public QWidget {
    Q_OBJECT
public:
    explicit SyncConflictDialog(QWidget *parent = nullptr);

    void setDeviceConflicts(const QList<DeviceSyncConflict> &conflicts);
    void setGenericConflicts(const QString &title, const QString &subtitle,
                             const QList<SyncConflictEntry> &entries);
    void setIcon(const QIcon &warnIcon);

    QPushButton *laterButton() const { return laterBtn_; }
    QPushButton *useRemoteButton() const { return useRemoteBtn_; }
    QPushButton *useLocalButton() const { return useLocalBtn_; }
    const QStringList &entryIds() const { return entryIds_; }

signals:
    void deferred();
    void useRemoteChosen(const QStringList &ids);
    void useLocalChosen(const QStringList &ids);

private:
    static QString formatConflictTimestamp(qint64 ms);
    static QString describeDeviceConflict(const DeviceSyncConflict &conflict, const QString &peerName);

    QWidget *badge_ = nullptr;
    IconView *iconView_ = nullptr;
    QLabel *titleLabel_ = nullptr;
    QLabel *subtitleLabel_ = nullptr;
    QLabel *localColTitle_ = nullptr;
    QLabel *localColTime_ = nullptr;
    QLabel *remoteColTitle_ = nullptr;
    QLabel *remoteColTime_ = nullptr;
    QScrollArea *scroll_ = nullptr;
    QVBoxLayout *rowsLayout_ = nullptr;
    QPushButton *laterBtn_ = nullptr;
    QPushButton *useRemoteBtn_ = nullptr;
    QPushButton *useLocalBtn_ = nullptr;
    QStringList entryIds_;
};

} // namespace ashdesk
