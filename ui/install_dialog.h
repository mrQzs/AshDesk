#pragma once

#include "desktop_options.h"
#include "driver_install.h"

#include <QColor>
#include <QString>
#include <QWidget>
#include <functional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace ashdesk {

class IconView;

// 图形化安装面板：可嵌在 MainWindow 液态玻璃浮层中，也可作为 --install-ui 独立窗口内容。
class InstallDialog final : public QWidget {
    Q_OBJECT
public:
    explicit InstallDialog(const QString &sourceDir = {}, QWidget *parent = nullptr);

    void setSourceDirectory(const QString &sourceDir);
    void setInitialConfigSpec(const QString &configSpec);
    void setDestinationDirectory(const QString &destinationDir);
    void setServiceHostArguments(const QStringList &hostArguments);
    void setColors(const QColor &dangerColor, const QColor &goodColor, const QColor &mutedColor,
                   const QColor &accentColor);
    void setDirectoryPicker(std::function<QString(const QString &current)> picker);
    void setElevatedRunner(
        std::function<bool(const ElevatedCommand &, const std::function<void(int)> &)> runner);
    void resetForOpen();
    QWidget *defaultFocusWidget() const;
    bool isInstalling() const { return installing_; }
    bool isCompleted() const { return completed_; }

    static QString defaultDestinationDirectory();
    static QString invalidLaunchConfigMessage();
    static int runStandalone(const QString &initialConfigSpec, bool invalidExplicitConfig);

signals:
    void canceled();
    void installCompleted(const QString &installedDir);
    void launchRequested(const QString &installedExePath);

private:
    void refreshDriverAvailability();
    void validateInputs();
    void setControlsBusy(bool busy);
    void showStatus(const QString &text, const QString &iconName, const QColor &color, const QString &tone);
    void clearStatus();
    void handleBrowse();
    void handleInstall();
    void handleInstallFinished(int exitCode);

    QString sourceDir_;
    QStringList serviceHostArgs_;
    bool installing_ = false;
    bool completed_ = false;
    bool configValid_ = true;
    bool showingConfigError_ = false;
    QString resolvedConfigArg_;

    QColor dangerColor_{180, 35, 42};
    QColor goodColor_{19, 122, 72};
    QColor mutedColor_{88, 98, 114};
    QColor accentColor_{10, 116, 218};

    std::function<QString(const QString &current)> dirPicker_;
    std::function<bool(const ElevatedCommand &, const std::function<void(int)> &)> elevatedRunner_;

    QLabel *titleLabel_ = nullptr;
    QLineEdit *destEdit_ = nullptr;
    QPushButton *browseBtn_ = nullptr;
    QCheckBox *serviceCheck_ = nullptr;
    QCheckBox *vdisplayCheck_ = nullptr;
    QCheckBox *vaudioCheck_ = nullptr;
    QCheckBox *openH264Check_ = nullptr;
    QLineEdit *configEdit_ = nullptr;

    QWidget *statusRow_ = nullptr;
    IconView *statusIcon_ = nullptr;
    QLabel *statusLabel_ = nullptr;

    QPushButton *cancelBtn_ = nullptr;
    QPushButton *installBtn_ = nullptr;
    QPushButton *launchBtn_ = nullptr;
};

} // namespace ashdesk
