#include "device_dialogs.h"

#include "controls.h"
#include "liquid_glass.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

namespace ashdesk {
namespace {

constexpr int kSheetMaxWidthPx = 420;
constexpr int kRowMenuWidthPx = 196;
constexpr int kFlipMarginPx = 8;
constexpr int kMaxDeviceAliasLen = 64;

void repolish(QWidget *widget) {
    if (!widget) return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

void clearMenuLayout(QLayout *layout) {
    if (!layout) return;
    while (QLayoutItem *child = layout->takeAt(0)) {
        if (QWidget *w = child->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete child;
    }
}

} // namespace

// ---------------- AddDeviceSheet ----------------

AddDeviceSheet::AddDeviceSheet(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("addDeviceSheet"));
    setMaximumWidth(kSheetMaxWidthPx);

    auto *vl = new QVBoxLayout(this);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(12);

    auto *title = new QLabel(QCoreApplication::translate("ashdesk", "添加设备"));
    title->setObjectName(QStringLiteral("addDeviceTitle"));
    title->setProperty("role", QStringLiteral("sheetTitle"));
    title->setTextFormat(Qt::PlainText);
    vl->addWidget(title);

    auto *targetLbl = new QLabel(QCoreApplication::translate("ashdesk", "设备代码或地址"));
    targetLbl->setTextFormat(Qt::PlainText);
    vl->addWidget(targetLbl);

    targetEdit_ = new QLineEdit;
    targetEdit_->setObjectName(QStringLiteral("addTargetEdit"));
    targetEdit_->setPlaceholderText(QCoreApplication::translate("ashdesk", "如 482 113 905 或 192.168.1.23"));
    targetEdit_->setInputMethodHints(Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText);
    targetEdit_->setClearButtonEnabled(true);
    vl->addWidget(targetEdit_);

    errorBanner_ = new QFrame;
    errorBanner_->setObjectName(QStringLiteral("addErrorBanner"));
    errorBanner_->hide();
    auto *errLayout = new QHBoxLayout(errorBanner_);
    errLayout->setContentsMargins(10, 8, 10, 8);
    errLayout->setSpacing(8);
    errorIcon_ = new IconView(16);
    errorLabel_ = new QLabel;
    errorLabel_->setObjectName(QStringLiteral("addErrorLabel"));
    errorLabel_->setTextFormat(Qt::PlainText);
    errorLabel_->setWordWrap(true);
    errLayout->addWidget(errorIcon_, 0, Qt::AlignTop);
    errLayout->addWidget(errorLabel_, 1);
    vl->addWidget(errorBanner_);

    auto *nameLbl = new QLabel(QCoreApplication::translate("ashdesk", "名称"));
    nameLbl->setTextFormat(Qt::PlainText);
    vl->addWidget(nameLbl);

    nameEdit_ = new QLineEdit;
    nameEdit_->setObjectName(QStringLiteral("addNameEdit"));
    nameEdit_->setMaxLength(kMaxDeviceAliasLen);
    nameEdit_->setPlaceholderText(QCoreApplication::translate("ashdesk", "可选，默认用设备代码"));
    vl->addWidget(nameEdit_);

    auto *groupLbl = new QLabel(QCoreApplication::translate("ashdesk", "分组"));
    groupLbl->setTextFormat(Qt::PlainText);
    vl->addWidget(groupLbl);

    groupCombo_ = new QComboBox;
    groupCombo_->setObjectName(QStringLiteral("addGroupCombo"));
    groupCombo_->setMinimumHeight(40);
    vl->addWidget(groupCombo_);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch(1);

    cancelBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "取消"));
    cancelBtn_->setObjectName(QStringLiteral("cancelAddBtn"));
    cancelBtn_->setCursor(Qt::PointingHandCursor);
    connect(cancelBtn_, &QPushButton::clicked, this, &AddDeviceSheet::canceled);

    confirmBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "添加"));
    confirmBtn_->setObjectName(QStringLiteral("confirmAddBtn"));
    confirmBtn_->setProperty("role", QStringLiteral("primary"));
    confirmBtn_->setCursor(Qt::PointingHandCursor);
    confirmBtn_->setEnabled(false);
    connect(confirmBtn_, &QPushButton::clicked, this, &AddDeviceSheet::submit);

    actions->addWidget(cancelBtn_);
    actions->addWidget(confirmBtn_);
    vl->addLayout(actions);

    connect(targetEdit_, &QLineEdit::textChanged, this, &AddDeviceSheet::revalidate);
    connect(targetEdit_, &QLineEdit::returnPressed, this, &AddDeviceSheet::submit);
    connect(nameEdit_, &QLineEdit::returnPressed, this, &AddDeviceSheet::submit);
}

void AddDeviceSheet::setColors(const QColor &dangerColor, const QColor &warnColor) {
    dangerColor_ = dangerColor;
    warnColor_ = warnColor.isValid() ? warnColor : dangerColor;
    if (errorIcon_) {
        const bool isWarn = errorBanner_ && errorBanner_->property("tone").toString() == QLatin1String("warn");
        errorIcon_->setIcon(lineIcon(isWarn ? QStringLiteral("warning") : QStringLiteral("alert"),
                                     isWarn ? warnColor_ : dangerColor_));
    }
}

void AddDeviceSheet::resetForOpen(const DeviceBook *book, int defaultPort, const DesktopOptions *options) {
    book_ = book;
    options_ = options;
    defaultPort_ = defaultPort;
    lastValidation_ = {};
    targetEdit_->clear();
    nameEdit_->clear();
    groupCombo_->clear();
    groupCombo_->addItem(QCoreApplication::translate("ashdesk", "未分组"), QString());
    if (book_) {
        for (const QString &g : book_->groups()) {
            groupCombo_->addItem(g, g);
        }
    }
    groupCombo_->setCurrentIndex(0);
    errorBanner_->setProperty("tone", QStringLiteral("err"));
    errorBanner_->hide();
    errorLabel_->setProperty("tone", QStringLiteral("err"));
    errorLabel_->clear();
    targetEdit_->setProperty("invalid", false);
    repolish(errorBanner_);
    repolish(errorLabel_);
    repolish(targetEdit_);
    confirmBtn_->setEnabled(false);
}

QWidget *AddDeviceSheet::defaultFocusWidget() const { return targetEdit_; }

void AddDeviceSheet::revalidate() {
    if (!book_) {
        lastValidation_ = {};
        confirmBtn_->setEnabled(false);
        return;
    }
    lastValidation_ = validateAddDeviceTarget(targetEdit_->text(), defaultPort_, *book_);
    const bool hasErr = !lastValidation_.error.isEmpty();
    bool hasWarn = false;
    QString bannerMsg = lastValidation_.error;
    if (!hasErr && lastValidation_.valid && options_ && targetEdit_->text().contains(u'@')) {
        NumberTarget xTarget;
        QString err;
        if (parseCrossServerTarget(targetEdit_->text(), xTarget, err) && crossServerNeedsKeyWarning(xTarget, *options_)) {
            hasWarn = true;
            bannerMsg = QCoreApplication::translate("ashdesk", "未填写服务器密钥，不校验服务器身份");
        }
    }
    errorLabel_->setText(bannerMsg);
    const QString tone = hasWarn ? QStringLiteral("warn") : QStringLiteral("err");
    if (errorBanner_->property("tone").toString() != tone) {
        errorBanner_->setProperty("tone", tone);
        errorLabel_->setProperty("tone", tone);
        repolish(errorBanner_);
        repolish(errorLabel_);
    }
    if (errorIcon_) {
        errorIcon_->setIcon(lineIcon(hasWarn ? QStringLiteral("warning") : QStringLiteral("alert"),
                                     hasWarn ? warnColor_ : dangerColor_));
    }
    errorBanner_->setVisible(hasErr || hasWarn);
    if (targetEdit_->property("invalid").toBool() != hasErr) {
        targetEdit_->setProperty("invalid", hasErr);
        repolish(targetEdit_);
    }
    confirmBtn_->setEnabled(lastValidation_.valid);
}

void AddDeviceSheet::submit() {
    revalidate();
    if (!lastValidation_.valid) return;
    const QString rawName = nameEdit_->text().trimmed();
    const QString customName = rawName.isEmpty() ? lastValidation_.defaultName : rawName;
    const QString group = groupCombo_->currentData().toString();
    emit addConfirmed(lastValidation_, customName, group);
}

// ---------------- RenameDeviceSheet ----------------

RenameDeviceSheet::RenameDeviceSheet(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("renameDeviceSheet"));
    setMaximumWidth(kSheetMaxWidthPx);

    auto *vl = new QVBoxLayout(this);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(12);

    auto *title = new QLabel(QCoreApplication::translate("ashdesk", "重命名与分组"));
    title->setObjectName(QStringLiteral("renameDeviceTitle"));
    title->setProperty("role", QStringLiteral("sheetTitle"));
    title->setTextFormat(Qt::PlainText);
    vl->addWidget(title);

    idLabel_ = new QLabel;
    idLabel_->setObjectName(QStringLiteral("renIdLabel"));
    idLabel_->setProperty("role", QStringLiteral("subtitle"));
    idLabel_->setTextFormat(Qt::PlainText);
    vl->addWidget(idLabel_);

    auto *nameLbl = new QLabel(QCoreApplication::translate("ashdesk", "名称"));
    nameLbl->setTextFormat(Qt::PlainText);
    vl->addWidget(nameLbl);

    nameEdit_ = new QLineEdit;
    nameEdit_->setObjectName(QStringLiteral("renNameEdit"));
    nameEdit_->setMaxLength(kMaxDeviceAliasLen);
    vl->addWidget(nameEdit_);

    auto *groupLbl = new QLabel(QCoreApplication::translate("ashdesk", "分组"));
    groupLbl->setTextFormat(Qt::PlainText);
    vl->addWidget(groupLbl);

    groupCombo_ = new QComboBox;
    groupCombo_->setObjectName(QStringLiteral("renGroupCombo"));
    groupCombo_->setMinimumHeight(40);
    vl->addWidget(groupCombo_);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch(1);

    cancelBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "取消"));
    cancelBtn_->setObjectName(QStringLiteral("cancelRenBtn"));
    cancelBtn_->setCursor(Qt::PointingHandCursor);
    connect(cancelBtn_, &QPushButton::clicked, this, &RenameDeviceSheet::canceled);

    saveBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "保存"));
    saveBtn_->setObjectName(QStringLiteral("saveRenBtn"));
    saveBtn_->setProperty("role", QStringLiteral("primary"));
    saveBtn_->setCursor(Qt::PointingHandCursor);
    connect(saveBtn_, &QPushButton::clicked, this, &RenameDeviceSheet::submit);

    actions->addWidget(cancelBtn_);
    actions->addWidget(saveBtn_);
    vl->addLayout(actions);

    connect(nameEdit_, &QLineEdit::textChanged, this, &RenameDeviceSheet::updateSaveEnabled);
    connect(nameEdit_, &QLineEdit::returnPressed, this, &RenameDeviceSheet::submit);
}

void RenameDeviceSheet::resetForOpen(const DeviceRecord &record, const QStringList &groups) {
    targetKey_ = record.key;
    idLabel_->setText(record.displayId());
    nameEdit_->setText(record.displayName());
    nameEdit_->selectAll();

    groupCombo_->clear();
    groupCombo_->addItem(QCoreApplication::translate("ashdesk", "未分组"), QString());
    for (const QString &g : groups) {
        groupCombo_->addItem(g, g);
    }
    if (!record.group.isEmpty() && !groups.contains(record.group)) {
        groupCombo_->addItem(record.group, record.group);
    }
    const int idx = record.group.isEmpty() ? 0 : groupCombo_->findData(record.group);
    groupCombo_->setCurrentIndex(idx >= 0 ? idx : 0);
    updateSaveEnabled();
}

QWidget *RenameDeviceSheet::defaultFocusWidget() const { return nameEdit_; }

void RenameDeviceSheet::updateSaveEnabled() {
    saveBtn_->setEnabled(!nameEdit_->text().trimmed().isEmpty());
}

void RenameDeviceSheet::submit() {
    const QString trimmed = nameEdit_->text().trimmed();
    if (trimmed.isEmpty() || targetKey_.isEmpty()) return;
    emit renameSaved(targetKey_, trimmed, groupCombo_->currentData().toString());
}

// ---------------- DeviceRowMenu ----------------

DeviceRowMenu::DeviceRowMenu(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("deviceRowMenu"));
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(kRowMenuWidthPx);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    panel_ = new GlassPanel(GlassRole::Popup, 14, this);
    itemsLayout_ = new QVBoxLayout(panel_);
    itemsLayout_->setContentsMargins(6, 6, 6, 6);
    itemsLayout_->setSpacing(2);
    outer->addWidget(panel_);
}

void DeviceRowMenu::openForRecord(const DeviceRecord &record, bool showPermissions, QWidget *anchorButton,
                                  QWidget *viewportWidget, bool hasSavedPassword) {
    if (!anchorButton) return;
    if (watchedViewport_) watchedViewport_->removeEventFilter(this);
    if (watchedWindow_) watchedWindow_->removeEventFilter(this);
    watchedViewport_ = viewportWidget;
    watchedWindow_ = anchorButton->window();
    if (watchedViewport_) watchedViewport_->installEventFilter(this);
    if (watchedWindow_) watchedWindow_->installEventFilter(this);

    clearMenuLayout(itemsLayout_);

    const auto addItem = [&](const QString &objName, const QString &text, bool danger,
                             const std::function<void()> &onTrigger) {
        auto *btn = new QPushButton(text);
        btn->setObjectName(objName);
        btn->setProperty("role", QStringLiteral("menuitem"));
        if (danger) {
            btn->setProperty("danger", true);
        }
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, onTrigger] {
            hide();
            onTrigger();
        });
        itemsLayout_->addWidget(btn);
        return btn;
    };

    const QString key = record.key;
    addItem(QStringLiteral("rowMenuOpenWindowBtn"), QCoreApplication::translate("ashdesk", "在新窗口中连接"), false,
            [this, key] { emit openInNewWindowRequested(key); });

    auto *openSep = new QFrame;
    openSep->setFrameShape(QFrame::HLine);
    itemsLayout_->addWidget(openSep);

    addItem(QStringLiteral("rowMenuRenameBtn"), QCoreApplication::translate("ashdesk", "重命名与分组"), false,
            [this, key] { emit renameRequested(key); });

    if (record.paired && showPermissions) {
        addItem(QStringLiteral("rowMenuPermBtn"), QCoreApplication::translate("ashdesk", "权限…"), false,
                [this, key] { emit permissionsRequested(key); });
    }
    if (record.paired && !record.paired->temp) {
        addItem(QStringLiteral("rowMenuTrustBtn"), QCoreApplication::translate("ashdesk", "信任期限…"), false,
                [this, key] { emit trustPeriodRequested(key); });
    }
    if (hasSavedPassword) {
        addItem(QStringLiteral("rowMenuClearSavedPasswordBtn"),
                QCoreApplication::translate("ashdesk", "清除已保存的密码"), false,
                [this, key] { emit clearSavedPasswordRequested(key); });
    }

    auto *sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    itemsLayout_->addWidget(sep);

    if (record.paired) {
        addItem(QStringLiteral("rowMenuUnpairBtn"), QCoreApplication::translate("ashdesk", "撤销配对"), true,
                [this, key] { emit unpairRequested(key); });
    }
    addItem(QStringLiteral("rowMenuRemoveBtn"), QCoreApplication::translate("ashdesk", "从列表移除"), true,
            [this, key] { emit removeRequested(key); });

    itemsLayout_->activate();
    adjustSize();

    const QPoint anchorTopLeft = anchorButton->mapToGlobal(QPoint(0, 0));
    const QPoint anchorBottomRight = anchorButton->mapToGlobal(QPoint(anchorButton->width(), anchorButton->height()));
    const int menuH = sizeHint().height();

    int viewportBottom = anchorBottomRight.y() + menuH + kFlipMarginPx + 1;
    int minTop = 0;
    if (viewportWidget) {
        minTop = viewportWidget->mapToGlobal(QPoint(0, 0)).y();
        viewportBottom = viewportWidget->mapToGlobal(QPoint(0, viewportWidget->height())).y();
    } else if (QWidget *win = anchorButton->window()) {
        minTop = win->mapToGlobal(QPoint(0, 0)).y();
        viewportBottom = win->mapToGlobal(QPoint(0, win->height())).y();
    }

    const int spaceBelow = viewportBottom - anchorBottomRight.y();
    flippedUp_ = spaceBelow < (menuH + kFlipMarginPx);
    setProperty("flippedUp", flippedUp_);
    repolish(panel_);

    int y = flippedUp_ ? (anchorTopLeft.y() - menuH - 4) : (anchorBottomRight.y() + 4);
    if (flippedUp_ && y < minTop) {
        y = std::max(0, anchorTopLeft.y() - menuH - 4);
    }
    int x = anchorBottomRight.x() - width();
    if (const QScreen *screen = QGuiApplication::screenAt(anchorBottomRight)) {
        const QRect avail = screen->availableGeometry();
        x = std::clamp(x, avail.left() + 4, std::max(avail.left() + 4, avail.right() - width() - 4));
    }

    move(x, y);
    show();
    raise();
}

bool DeviceRowMenu::eventFilter(QObject *watched, QEvent *event) {
    if (isVisible()) {
        const QEvent::Type t = event->type();
        if (t == QEvent::Resize || t == QEvent::Move || t == QEvent::Wheel) {
            hide();
        }
    }
    return QWidget::eventFilter(watched, event);
}

void DeviceRowMenu::keyPressEvent(QKeyEvent *event) {
    if (event->matches(QKeySequence::Cancel)) {
        hide();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace ashdesk
