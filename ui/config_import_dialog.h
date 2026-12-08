#pragma once

#include "desktop_options.h"

#include <QColor>
#include <QString>
#include <QWidget>
#include <functional>

class QFrame;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace ashdesk {

class IconView;

// DS-27 「导入配置」三步液态玻璃浮层内容（宽 460 px）：
// Step 0：粘贴配置字符串或选配置文件（≤ 64 KiB）
// Step 1：逐项预览旧值（删除线）与新值（无差异时直显「当前已经是这套设置，无需改动」+「完成」）
// Step 2：导入完成提示与重连反馈
class ImportConfigDialog final : public QWidget {
    Q_OBJECT
public:
    explicit ImportConfigDialog(QWidget *parent = nullptr);

    void setFilePicker(std::function<QString()> picker);
    void setColors(const QColor &dangerColor, const QColor &goodColor, const QColor &mutedColor);
    void openPaste(const DesktopOptions &current);
    void openConfirm(const DesktopOptions &current, const ServerConfigPatch &patch, bool fromServicePreset = false,
                     const QString &presetDigest = {});
    void showDone(int appliedCount);
    void notifyDismissed();
    QWidget *defaultFocusWidget() const;
    int currentStep() const;

signals:
    void canceled(const QString &presetDigest);
    void importAccepted(const ashdesk::ServerConfigPatch &patch, bool fromServicePreset, const QString &presetDigest);
    void closed();

private:
    void handleNext();
    void handleChooseFile();
    void populateDiffPage();
    void clearPasteError();
    void showPasteError();

    DesktopOptions currentOptions_;
    ServerConfigPatch pendingPatch_;
    bool fromServicePreset_ = false;
    QString presetDigest_;
    int pendingChangeCount_ = 0;
    std::function<QString()> filePicker_;

    QColor dangerColor_;
    QColor goodColor_;
    QColor mutedColor_;

    QLabel *titleLabel_ = nullptr;
    QStackedWidget *stack_ = nullptr;

    // Step 0: Paste
    QPlainTextEdit *pasteEdit_ = nullptr;
    QWidget *errorRow_ = nullptr;
    IconView *errorIcon_ = nullptr;
    QLabel *errorLabel_ = nullptr;
    QPushButton *chooseFileBtn_ = nullptr;
    QPushButton *pasteCancelBtn_ = nullptr;
    QPushButton *nextBtn_ = nullptr;

    // Step 1: Confirm
    QLabel *confirmHeading_ = nullptr;
    QFrame *diffList_ = nullptr;
    QVBoxLayout *diffLayout_ = nullptr;
    QPushButton *backBtn_ = nullptr;
    QPushButton *confirmCancelBtn_ = nullptr;
    QPushButton *importBtn_ = nullptr;

    // Step 2: Done
    IconView *doneIcon_ = nullptr;
    QLabel *doneLabel_ = nullptr;
    QPushButton *doneBtn_ = nullptr;
};

// D-6 未填服务器密钥的跨服连接确认浮层（宽 420 px）
class CrossServerConfirmDialog final : public QWidget {
    Q_OBJECT
public:
    explicit CrossServerConfirmDialog(QWidget *parent = nullptr);

    void setTarget(const QString &displayTarget);
    void setColors(const QColor &warnColor);
    QWidget *defaultFocusWidget() const;

signals:
    void canceled();
    void confirmed();

private:
    QLabel *targetLabel_ = nullptr;
    IconView *warnIcon_ = nullptr;
    QLabel *bodyLabel_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QPushButton *continueBtn_ = nullptr;
};

} // namespace ashdesk
