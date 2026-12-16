#pragma once

#include "device_book.h"

#include <QColor>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QWidget>

class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

namespace ashdesk {

class GlassPanel;
class IconView;

// DS-24 「添加设备」液态玻璃模态表单（宽 420 px）：
// 实时区分 9 位设备代码、裸 IPv6 / [IPv6]:port、1..65535 端口越界与列表查重拦截。
class AddDeviceSheet final : public QWidget {
    Q_OBJECT
public:
    explicit AddDeviceSheet(QWidget *parent = nullptr);

    void resetForOpen(const DeviceBook *book, int defaultPort, const DesktopOptions *options = nullptr);
    void setColors(const QColor &dangerColor, const QColor &warnColor = {});
    QWidget *defaultFocusWidget() const;

signals:
    void canceled();
    void addConfirmed(const ashdesk::AddTargetValidation &validated, const QString &customName, const QString &group);

private:
    void revalidate();
    void submit();

    const DeviceBook *book_ = nullptr;
    const DesktopOptions *options_ = nullptr;
    int defaultPort_ = 44100;
    QColor dangerColor_;
    QColor warnColor_;
    AddTargetValidation lastValidation_;

    QLineEdit *targetEdit_ = nullptr;
    QFrame *errorBanner_ = nullptr;
    IconView *errorIcon_ = nullptr;
    QLabel *errorLabel_ = nullptr;
    QLineEdit *nameEdit_ = nullptr;
    QComboBox *groupCombo_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QPushButton *confirmBtn_ = nullptr;
};

// DS-24 / D-4 「重命名与分组」液态玻璃模态表单（宽 420 px）：
// 支持修改别名（最大 64 字符，去首尾空白为空时禁用保存）及分配单一分组。
// Label：最近连接右键的「自定义标签」，只改名字（可留空＝清掉标签），不显示分组，分组原样带回。
class RenameDeviceSheet final : public QWidget {
    Q_OBJECT
public:
    enum class Purpose { RenameAndGroup, Label };

    explicit RenameDeviceSheet(QWidget *parent = nullptr);

    void resetForOpen(const DeviceRecord &record, const QStringList &groups,
                      Purpose purpose = Purpose::RenameAndGroup);
    QWidget *defaultFocusWidget() const;

signals:
    void canceled();
    void renameSaved(const QString &key, const QString &customName, const QString &group);
    // 自定义标签：只有标签，分组由接收方按存的那一刻的记录定（表单开着时同步可能改了分组）
    void labelSaved(const QString &key, const QString &label);

private:
    void updateSaveEnabled();
    void submit();

    QString targetKey_;
    Purpose purpose_ = Purpose::RenameAndGroup;
    QLabel *titleLabel_ = nullptr;
    QLabel *idLabel_ = nullptr;
    QLabel *nameLabel_ = nullptr;
    QLineEdit *nameEdit_ = nullptr;
    QLabel *groupLabel_ = nullptr;
    QComboBox *groupCombo_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QPushButton *saveBtn_ = nullptr;
};

struct DeviceRowMenuOptions {
    bool connect = false;          // 顶上「连接」（右键打开时；⋯ 旁边就是连接按钮，不重复）
    bool showPermissions = false;  // 设备页窄屏：权限按钮收进菜单
    bool hasSavedPassword = false;
    bool canRelay = false;         // 「通过中转连接」：只对设备代码，线路没被代理 / WebSocket / 禁 UDP 锁成中转
    bool quick = false;            // 首页、地址栏历史：自定义标签、收藏；没有设备页的配对和移除
    bool inRecent = false;         // 「从最近连接中删除」
};

// 行尾「⋯」和右键的液态玻璃弹出菜单（宽 168 px），按滚动视口底部剩余空间自动向上翻转防裁剪。
class DeviceRowMenu final : public QWidget {
    Q_OBJECT
public:
    explicit DeviceRowMenu(QWidget *parent = nullptr);

    // ⋯：贴着按钮下沿右对齐
    void openForRecord(const DeviceRecord &record, const DeviceRowMenuOptions &options, QWidget *anchorButton,
                       QWidget *viewportWidget = nullptr);
    // 右键：左上角在鼠标处
    void openAt(const DeviceRecord &record, const DeviceRowMenuOptions &options, const QPoint &globalPos,
                QWidget *viewportWidget);
    bool isFlippedUp() const { return flippedUp_; }

signals:
    void connectRequested(const QString &key);
    void connectViaRelayRequested(const QString &key);
    void copyIdRequested(const QString &key);
    void labelRequested(const QString &key);
    void favoriteRequested(const QString &key, bool favorite);
    void removeFromRecentRequested(const QString &key);
    void openInNewWindowRequested(const QString &key);
    void renameRequested(const QString &key);
    void permissionsRequested(const QString &key);
    void trustPeriodRequested(const QString &key);
    void clearSavedPasswordRequested(const QString &key);
    void unpairRequested(const QString &key);
    void removeRequested(const QString &key);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void populate(const DeviceRecord &record, const DeviceRowMenuOptions &options, QWidget *windowWidget,
                  QWidget *viewportWidget);
    // 视口（没有就窗口）里锚点下面放得下就开在下面，否则翻到锚点上面；x 夹在屏幕可用区里
    void place(int x, int anchorBottom, int anchorTop, int gap, const QPoint &screenProbe, QWidget *viewportWidget);

    GlassPanel *panel_ = nullptr;
    QVBoxLayout *itemsLayout_ = nullptr;
    bool flippedUp_ = false;
    QPointer<QWidget> watchedViewport_;
    QPointer<QWidget> watchedWindow_;
};

} // namespace ashdesk
