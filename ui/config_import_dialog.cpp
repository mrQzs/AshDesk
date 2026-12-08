#include "config_import_dialog.h"
#include "controls.h"

#include <QCoreApplication>
#include <QFileDialog>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

namespace ashdesk {

namespace {

void repolishWidget(QWidget *widget) {
    if (!widget) return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

} // namespace

// ---------------- ImportConfigDialog ----------------

ImportConfigDialog::ImportConfigDialog(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("importConfigDialogContent"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    titleLabel_ = new QLabel(QCoreApplication::translate("ashdesk", "导入配置"));
    titleLabel_->setObjectName(QStringLiteral("importConfigTitle"));
    titleLabel_->setProperty("role", QStringLiteral("sheetTitle"));
    titleLabel_->setTextFormat(Qt::PlainText);
    root->addWidget(titleLabel_);

    stack_ = new QStackedWidget;
    stack_->setObjectName(QStringLiteral("importConfigStack"));
    root->addWidget(stack_);

    // Page 0: Paste / Choose File
    auto *pastePage = new QWidget;
    pastePage->setObjectName(QStringLiteral("importStepPaste"));
    auto *pasteLayout = new QVBoxLayout(pastePage);
    pasteLayout->setContentsMargins(0, 0, 0, 0);
    pasteLayout->setSpacing(10);

    auto *pastePrompt = new QLabel(QCoreApplication::translate("ashdesk", "配置字符串"));
    pastePrompt->setProperty("role", QStringLiteral("kvLabel"));
    pastePrompt->setTextFormat(Qt::PlainText);
    pasteLayout->addWidget(pastePrompt);

    pasteEdit_ = new QPlainTextEdit;
    pasteEdit_->setObjectName(QStringLiteral("importConfigPaste"));
    pasteEdit_->setPlaceholderText(QCoreApplication::translate("ashdesk", "粘贴别人发来的配置"));
    pasteEdit_->setAccessibleName(QCoreApplication::translate("ashdesk", "配置字符串"));
    pasteEdit_->setFixedHeight(96);
    {
        QFont monoFont(QStringLiteral("Consolas"));
        monoFont.setStyleHint(QFont::Monospace);
        pasteEdit_->setFont(monoFont);
    }
    pasteLayout->addWidget(pasteEdit_);

    errorRow_ = new QWidget;
    errorRow_->setObjectName(QStringLiteral("importConfigErrorRow"));
    auto *errLayout = new QHBoxLayout(errorRow_);
    errLayout->setContentsMargins(0, 0, 0, 0);
    errLayout->setSpacing(6);
    errorIcon_ = new IconView(14);
    errorLabel_ = new QLabel(QCoreApplication::translate("ashdesk", "看不懂这段配置。确认复制完整，或者改用配置文件"));
    errorLabel_->setObjectName(QStringLiteral("importConfigError"));
    errorLabel_->setProperty("role", QStringLiteral("fieldError"));
    errorLabel_->setWordWrap(true);
    errorLabel_->setTextFormat(Qt::PlainText);
    errLayout->addWidget(errorIcon_, 0, Qt::AlignTop);
    errLayout->addWidget(errorLabel_, 1);
    errorRow_->hide();
    pasteLayout->addWidget(errorRow_);

    auto *pasteActions = new QHBoxLayout;
    pasteActions->setSpacing(8);
    chooseFileBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "选择文件…"));
    chooseFileBtn_->setObjectName(QStringLiteral("importChooseFile"));
    chooseFileBtn_->setCursor(Qt::PointingHandCursor);
    pasteCancelBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "取消"));
    pasteCancelBtn_->setObjectName(QStringLiteral("importPasteCancel"));
    pasteCancelBtn_->setCursor(Qt::PointingHandCursor);
    nextBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "下一步"));
    nextBtn_->setObjectName(QStringLiteral("importNext"));
    nextBtn_->setProperty("role", QStringLiteral("primary"));
    nextBtn_->setCursor(Qt::PointingHandCursor);
    nextBtn_->setEnabled(false);
    pasteActions->addWidget(chooseFileBtn_);
    pasteActions->addStretch(1);
    pasteActions->addWidget(pasteCancelBtn_);
    pasteActions->addWidget(nextBtn_);
    pasteLayout->addLayout(pasteActions);
    stack_->addWidget(pastePage);

    // Page 1: Diff Confirm
    auto *confirmPage = new QWidget;
    confirmPage->setObjectName(QStringLiteral("importStepConfirm"));
    auto *confirmLayout = new QVBoxLayout(confirmPage);
    confirmLayout->setContentsMargins(0, 0, 0, 0);
    confirmLayout->setSpacing(10);

    confirmHeading_ = new QLabel;
    confirmHeading_->setObjectName(QStringLiteral("importConfirmHeading"));
    confirmHeading_->setProperty("role", QStringLiteral("kvLabel"));
    confirmHeading_->setWordWrap(true);
    confirmHeading_->setTextFormat(Qt::PlainText);
    confirmLayout->addWidget(confirmHeading_);

    diffList_ = new QFrame;
    diffList_->setObjectName(QStringLiteral("importDiffList"));
    diffLayout_ = new QVBoxLayout(diffList_);
    diffLayout_->setContentsMargins(12, 8, 12, 8);
    diffLayout_->setSpacing(8);
    confirmLayout->addWidget(diffList_);

    auto *confirmActions = new QHBoxLayout;
    confirmActions->setSpacing(8);
    backBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "返回"));
    backBtn_->setObjectName(QStringLiteral("importBack"));
    backBtn_->setCursor(Qt::PointingHandCursor);
    confirmCancelBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "取消"));
    confirmCancelBtn_->setObjectName(QStringLiteral("importConfirmCancel"));
    confirmCancelBtn_->setCursor(Qt::PointingHandCursor);
    importBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "导入"));
    importBtn_->setObjectName(QStringLiteral("importConfirm"));
    importBtn_->setProperty("role", QStringLiteral("primary"));
    importBtn_->setCursor(Qt::PointingHandCursor);
    confirmActions->addWidget(backBtn_);
    confirmActions->addStretch(1);
    confirmActions->addWidget(confirmCancelBtn_);
    confirmActions->addWidget(importBtn_);
    confirmLayout->addLayout(confirmActions);
    stack_->addWidget(confirmPage);

    // Page 2: Done
    auto *donePage = new QWidget;
    donePage->setObjectName(QStringLiteral("importStepDone"));
    auto *doneLayout = new QVBoxLayout(donePage);
    doneLayout->setContentsMargins(0, 0, 0, 0);
    doneLayout->setSpacing(14);

    auto *doneRow = new QHBoxLayout;
    doneRow->setSpacing(8);
    doneIcon_ = new IconView(16);
    doneLabel_ = new QLabel;
    doneLabel_->setObjectName(QStringLiteral("importDoneStatus"));
    doneLabel_->setProperty("role", QStringLiteral("goodNote"));
    doneLabel_->setWordWrap(true);
    doneLabel_->setTextFormat(Qt::PlainText);
    doneRow->addWidget(doneIcon_, 0, Qt::AlignTop);
    doneRow->addWidget(doneLabel_, 1);
    doneLayout->addLayout(doneRow);

    auto *doneActions = new QHBoxLayout;
    doneActions->addStretch(1);
    doneBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "完成"));
    doneBtn_->setObjectName(QStringLiteral("importDone"));
    doneBtn_->setProperty("role", QStringLiteral("primary"));
    doneBtn_->setCursor(Qt::PointingHandCursor);
    doneActions->addWidget(doneBtn_);
    doneLayout->addLayout(doneActions);
    stack_->addWidget(donePage);

    connect(pasteEdit_, &QPlainTextEdit::textChanged, this, [this] {
        clearPasteError();
        nextBtn_->setEnabled(!pasteEdit_->toPlainText().trimmed().isEmpty());
    });
    connect(chooseFileBtn_, &QPushButton::clicked, this, &ImportConfigDialog::handleChooseFile);
    connect(pasteCancelBtn_, &QPushButton::clicked, this, [this] { notifyDismissed(); });
    connect(nextBtn_, &QPushButton::clicked, this, &ImportConfigDialog::handleNext);
    connect(backBtn_, &QPushButton::clicked, this, [this] {
        if (pasteEdit_->toPlainText().trimmed().isEmpty() && !pendingPatch_.empty()) {
            pasteEdit_->setPlainText(encodeConfigPatch(pendingPatch_));
        }
        clearPasteError();
        stack_->setCurrentIndex(0);
        pasteEdit_->setFocus(Qt::OtherFocusReason);
    });
    connect(confirmCancelBtn_, &QPushButton::clicked, this, [this] { notifyDismissed(); });
    connect(importBtn_, &QPushButton::clicked, this, [this] {
        if (pendingChangeCount_ == 0) {
            emit closed();
            return;
        }
        emit importAccepted(pendingPatch_, fromServicePreset_, presetDigest_);
    });
    connect(doneBtn_, &QPushButton::clicked, this, &ImportConfigDialog::closed);
}

void ImportConfigDialog::setFilePicker(std::function<QString()> picker) {
    filePicker_ = std::move(picker);
}

void ImportConfigDialog::setColors(const QColor &dangerColor, const QColor &goodColor, const QColor &mutedColor) {
    dangerColor_ = dangerColor;
    goodColor_ = goodColor;
    mutedColor_ = mutedColor;
    if (errorIcon_) errorIcon_->setIcon(lineIcon(QStringLiteral("alert"), dangerColor_));
    if (doneIcon_) doneIcon_->setIcon(lineIcon(QStringLiteral("check"), goodColor_));
}

void ImportConfigDialog::openPaste(const DesktopOptions &current) {
    currentOptions_ = current;
    pendingPatch_ = {};
    fromServicePreset_ = false;
    presetDigest_.clear();
    pendingChangeCount_ = 0;
    pasteEdit_->clear();
    clearPasteError();
    nextBtn_->setEnabled(false);
    stack_->setCurrentIndex(0);
}

void ImportConfigDialog::openConfirm(const DesktopOptions &current, const ServerConfigPatch &patch,
                                     bool fromServicePreset, const QString &presetDigest) {
    currentOptions_ = current;
    pendingPatch_ = patch;
    fromServicePreset_ = fromServicePreset;
    presetDigest_ = presetDigest;
    populateDiffPage();
    stack_->setCurrentIndex(1);
}

void ImportConfigDialog::showDone(int appliedCount) {
    doneLabel_->setText(QCoreApplication::translate("ashdesk", "已导入 %1 项设置，正在重新连接服务器").arg(appliedCount));
    stack_->setCurrentIndex(2);
    doneBtn_->setFocus(Qt::OtherFocusReason);
}

void ImportConfigDialog::notifyDismissed() {
    if (stack_->currentIndex() == 2) {
        emit closed();
    } else {
        emit canceled(presetDigest_);
    }
}

QWidget *ImportConfigDialog::defaultFocusWidget() const {
    if (stack_->currentIndex() == 0) return pasteEdit_;
    if (stack_->currentIndex() == 1) return importBtn_;
    return doneBtn_;
}

int ImportConfigDialog::currentStep() const {
    return stack_->currentIndex();
}

void ImportConfigDialog::handleNext() {
    const QString text = pasteEdit_->toPlainText().trimmed();
    if (text.isEmpty()) {
        nextBtn_->setEnabled(false);
        return;
    }
    ServerConfigPatch parsed;
    if (!parseConfigString(text, parsed)) {
        showPasteError();
        return;
    }
    clearPasteError();
    pendingPatch_ = std::move(parsed);
    fromServicePreset_ = false;
    presetDigest_.clear();
    populateDiffPage();
    stack_->setCurrentIndex(1);
    importBtn_->setFocus(Qt::OtherFocusReason);
}

void ImportConfigDialog::handleChooseFile() {
    const QString path = filePicker_
                             ? filePicker_()
                             : QFileDialog::getOpenFileName(
                                   this, QCoreApplication::translate("ashdesk", "选择配置文件"), QString(),
                                   QCoreApplication::translate("ashdesk", "AshDesk 配置 (*.ashcfg *.json *.ini *.txt);;所有文件 (*)"));
    if (path.isEmpty()) return;

    ServerConfigPatch parsed;
    if (!parseConfigFile(path, parsed)) {
        showPasteError();
        return;
    }
    clearPasteError();
    pendingPatch_ = std::move(parsed);
    fromServicePreset_ = false;
    presetDigest_.clear();
    populateDiffPage();
    stack_->setCurrentIndex(1);
    importBtn_->setFocus(Qt::OtherFocusReason);
}

void ImportConfigDialog::populateDiffPage() {
    while (QLayoutItem *child = diffLayout_->takeAt(0)) {
        delete child->widget();
        delete child;
    }

    const QList<ConfigChangeItem> changes = computeConfigChanges(currentOptions_, pendingPatch_);
    pendingChangeCount_ = static_cast<int>(changes.size());
    if (changes.isEmpty()) {
        confirmHeading_->setText(QCoreApplication::translate("ashdesk", "当前已经是这套设置，无需改动"));
        diffList_->hide();
        confirmCancelBtn_->hide();
        importBtn_->setText(QCoreApplication::translate("ashdesk", "完成"));
        return;
    }

    confirmHeading_->setText(QCoreApplication::translate("ashdesk", "会改这些设置，其他不变："));
    diffList_->show();
    confirmCancelBtn_->show();
    importBtn_->setText(QCoreApplication::translate("ashdesk", "导入"));

    for (qsizetype i = 0; i < changes.size(); ++i) {
        const ConfigChangeItem &item = changes.at(i);
        auto *row = new QFrame;
        row->setObjectName(QStringLiteral("importDiffRow-%1").arg(i));
        row->setProperty("role", QStringLiteral("importDiffRow"));
        row->setProperty("last", i + 1 == changes.size());
        auto *hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 4, 0, 4);
        hl->setSpacing(10);

        auto *keyLbl = new QLabel(item.label);
        keyLbl->setProperty("role", QStringLiteral("kvLabel"));
        keyLbl->setTextFormat(Qt::PlainText);

        auto *fromLbl = new QLabel(item.oldDisplay);
        fromLbl->setObjectName(QStringLiteral("importDiffFrom-%1").arg(i));
        fromLbl->setProperty("role", QStringLiteral("diffFrom"));
        fromLbl->setTextFormat(Qt::PlainText);
        QFont strike = fromLbl->font();
        strike.setStrikeOut(true);
        fromLbl->setFont(strike);

        auto *toLbl = new QLabel(item.newDisplay);
        toLbl->setObjectName(QStringLiteral("importDiffTo-%1").arg(i));
        toLbl->setProperty("role", QStringLiteral("diffTo"));
        toLbl->setTextFormat(Qt::PlainText);

        hl->addWidget(keyLbl);
        hl->addStretch(1);
        hl->addWidget(fromLbl);
        hl->addWidget(toLbl);
        diffLayout_->addWidget(row);
    }
}

void ImportConfigDialog::clearPasteError() {
    errorRow_->hide();
    pasteEdit_->setProperty("invalid", false);
    pasteEdit_->setAccessibleDescription(QString());
    repolishWidget(pasteEdit_);
}

void ImportConfigDialog::showPasteError() {
    errorRow_->show();
    pasteEdit_->setProperty("invalid", true);
    pasteEdit_->setAccessibleDescription(errorLabel_->text());
    nextBtn_->setEnabled(false);
    repolishWidget(pasteEdit_);
}

// ---------------- CrossServerConfirmDialog ----------------

CrossServerConfirmDialog::CrossServerConfirmDialog(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("crossServerConfirmDialogContent"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    auto *title = new QLabel(QCoreApplication::translate("ashdesk", "不校验服务器身份继续连接？"));
    title->setObjectName(QStringLiteral("crossServerConfirmTitle"));
    title->setProperty("role", QStringLiteral("sheetTitle"));
    title->setWordWrap(true);
    title->setTextFormat(Qt::PlainText);
    root->addWidget(title);

    targetLabel_ = new QLabel;
    targetLabel_->setObjectName(QStringLiteral("crossServerConfirmTarget"));
    targetLabel_->setProperty("role", QStringLiteral("sheetBody"));
    targetLabel_->setWordWrap(true);
    targetLabel_->setTextFormat(Qt::PlainText);
    root->addWidget(targetLabel_);

    auto *banner = new QFrame;
    banner->setObjectName(QStringLiteral("crossServerConfirmBanner"));
    auto *bl = new QHBoxLayout(banner);
    bl->setContentsMargins(12, 8, 12, 8);
    bl->setSpacing(8);
    warnIcon_ = new IconView(16);
    bodyLabel_ = new QLabel(QCoreApplication::translate("ashdesk", "未填写服务器密钥，不校验服务器身份"));
    bodyLabel_->setObjectName(QStringLiteral("crossServerConfirmWarningText"));
    bodyLabel_->setWordWrap(true);
    bodyLabel_->setTextFormat(Qt::PlainText);
    bl->addWidget(warnIcon_, 0, Qt::AlignTop);
    bl->addWidget(bodyLabel_, 1);
    root->addWidget(banner);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch(1);
    cancelBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "取消"));
    cancelBtn_->setObjectName(QStringLiteral("crossServerConfirmCancel"));
    cancelBtn_->setCursor(Qt::PointingHandCursor);
    continueBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "继续连接"));
    continueBtn_->setObjectName(QStringLiteral("crossServerConfirmContinue"));
    continueBtn_->setProperty("role", QStringLiteral("primary"));
    continueBtn_->setCursor(Qt::PointingHandCursor);
    actions->addWidget(cancelBtn_);
    actions->addWidget(continueBtn_);
    root->addLayout(actions);

    connect(cancelBtn_, &QPushButton::clicked, this, &CrossServerConfirmDialog::canceled);
    connect(continueBtn_, &QPushButton::clicked, this, &CrossServerConfirmDialog::confirmed);
}

void CrossServerConfirmDialog::setTarget(const QString &displayTarget) {
    targetLabel_->setText(displayTarget);
    targetLabel_->setVisible(!displayTarget.isEmpty());
}

void CrossServerConfirmDialog::setColors(const QColor &warnColor) {
    if (warnIcon_) warnIcon_->setIcon(lineIcon(QStringLiteral("warning"), warnColor));
}

QWidget *CrossServerConfirmDialog::defaultFocusWidget() const {
    return continueBtn_;
}

} // namespace ashdesk
