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
class RenameDeviceSheet final : public QWidget {
    Q_OBJECT
public:
    explicit RenameDeviceSheet(QWidget *parent = nullptr);

    void resetForOpen(const DeviceRecord &record, const QStringList &groups);
    QWidget *defaultFocusWidget() const;

signals:
    void canceled();
    void renameSaved(const QString &key, const QString &customName, const QString &group);

private:
    void updateSaveEnabled();
    void submit();

    QString targetKey_;
    QLabel *idLabel_ = nullptr;
    QLineEdit *nameEdit_ = nullptr;
    QComboBox *groupCombo_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QPushButton *saveBtn_ = nullptr;
};

// 行尾「⋯」液态玻璃弹出菜单（宽 168 px），按滚动视口底部剩余空间自动向上翻转防裁剪。
class DeviceRowMenu final : public QWidget {
    Q_OBJECT
public:
    explicit DeviceRowMenu(QWidget *parent = nullptr);

    void openForRecord(const DeviceRecord &record, bool showPermissions, QWidget *anchorButton,
                       QWidget *viewportWidget = nullptr, bool hasSavedPassword = false);
    bool isFlippedUp() const { return flippedUp_; }

signals:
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
    GlassPanel *panel_ = nullptr;
    QVBoxLayout *itemsLayout_ = nullptr;
    bool flippedUp_ = false;
    QPointer<QWidget> watchedViewport_;
    QPointer<QWidget> watchedWindow_;
};

} // namespace ashdesk
