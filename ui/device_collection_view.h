#pragma once

#include "device_book.h"

#include <QColor>
#include <QList>
#include <QString>
#include <QWidget>

class QGridLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace ashdesk {

inline constexpr int kDeviceNarrowBreakpointPx = 760;

// Reusable list / card grid component for both Home quick access (Recent / Favorites)
// and the Devices page (All / Favorites / Paired / LAN), implementing D-4 and < 760 px narrow collapse.
class DeviceCollectionView final : public QWidget {
    Q_OBJECT
public:
    enum class Mode { HomeQuickAccess, FullDevices };
    enum class ViewMode { List, Cards };
    enum class OnlineState { Unknown, Online, Busy, Offline, Probing };
    enum class WakeUiState { None, Sending, Waiting, Failed };

    struct DeviceItem {
        DeviceRecord record;
        OnlineState onlineState = OnlineState::Unknown;
        QString statusText;
        QString statusTooltip;
        QString subtitleOverride; // Optional explicit subtitle (e.g., LAN IP / IP:port)
        QString trustText;
        QString trustLevel; // "", "warn", "err"
        bool showTrustLine = false;
        bool connecting = false;
        bool waking = false;
        bool wakeAvailable = false; // D6-01 hook
        WakeUiState wakeUiState = WakeUiState::None;
        int wakeElapsedSec = 0;
        bool actionBusy = false;    // disables row buttons while async revoke in flight
        bool lanEntry = false;      // UI-D5 LAN discovery item
        bool lanAlreadyAdded = false;
        bool closedByPeer = false;  // UI-H1 / UI-D5 accept=off host
    };

    explicit DeviceCollectionView(Mode mode, QWidget *parent = nullptr);

    Mode mode() const { return mode_; }
    void setMode(Mode mode);

    ViewMode viewMode() const { return viewMode_; }
    void setViewMode(ViewMode viewMode);

    void setItems(const QList<DeviceItem> &items, const QString &emptyMessage = {});
    void setEmptyMessage(const QString &emptyMessage);
    void setLoading(bool loading);
    bool isLoading() const { return loading_; }
    void setReduceMotion(bool reduceMotion);
    int itemCount() const { return int(items_.size()); }

    void setNarrowMode(bool narrow);
    bool isNarrowMode() const { return narrow_; }
    void clearExplicitNarrowOverride();

    void setColors(const QColor &textColor, const QColor &mutedColor, const QColor &starActiveColor);

    QScrollArea *scrollArea() const { return scrollArea_; }
    QWidget *rowWidget(const QString &key) const;
    QPushButton *starButton(const QString &key) const;
    QPushButton *connectButton(const QString &key) const;
    QPushButton *permButton(const QString &key) const;
    QPushButton *moreButton(const QString &key) const;
    QPushButton *lanAddButton(const QString &key) const;

signals:
    void connectRequested(const QString &key);
    void favoriteToggled(const QString &key, bool favorite);
    void permissionsRequested(const QString &key);
    void moreRequested(const QString &key, const QPoint &globalPos, QWidget *anchorButton);
    // 行或卡片上点右键（键盘的菜单键：行中间）。canConnect 同双击：有目标、对方没关远程控制、行没在忙
    void contextMenuRequested(const QString &key, const QPoint &globalPos, bool canConnect);
    void lanAddRequested(const QString &key);
    void wakeRequested(const QString &key);
    void wakeDetailsRequested(const QString &key);

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void rebuild();
    void updateAutoNarrow();
    QWidget *buildListRow(const DeviceItem &item, const QString &suffix);
    QWidget *buildCardTile(const DeviceItem &item, const QString &suffix);
    QString formatStatusText(const DeviceItem &item) const;
    QString formatStatusTooltip(const DeviceItem &item) const;
    QString formatSubtitle(const DeviceItem &item) const;
    // 首页：有自定义标签用标签，没有用设备代码；设备页照旧（标签、机器名、设备代码依次）
    QString titleFor(const DeviceRecord &record) const;

    Mode mode_ = Mode::FullDevices;
    ViewMode viewMode_ = ViewMode::List;
    bool narrow_ = false;
    bool explicitNarrow_ = false;
    bool loading_ = false;
    bool reduceMotion_ = false;
    QList<DeviceItem> items_;
    QString emptyMessage_;

    QColor textColor_{17, 24, 39};
    QColor mutedColor_{107, 114, 128};
    QColor starActiveColor_{245, 165, 36};

    QScrollArea *scrollArea_ = nullptr;
    QWidget *contentHost_ = nullptr;
    QVBoxLayout *hostLayout_ = nullptr;
    QLabel *emptyLabel_ = nullptr;
    QWidget *skeletonContainer_ = nullptr;
    QWidget *listContainer_ = nullptr;
    QWidget *cardsContainer_ = nullptr;
};

} // namespace ashdesk
