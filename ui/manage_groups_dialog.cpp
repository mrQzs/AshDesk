#include "manage_groups_dialog.h"

#include "controls.h"
#include "liquid_glass.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QSvgRenderer>
#include <QVBoxLayout>
#include <memory>

namespace ashdesk {
namespace {

constexpr int kGroupMenuWidthPx = 180;
constexpr int kGroupListMaxHeightPx = 300;
constexpr int kDialogWidthPx = 420;

void repolish(QWidget *w) {
    if (!w) return;
    w->style()->unpolish(w);
    w->style()->polish(w);
}

void setStyleFlag(QWidget *w, const char *name, bool on) {
    if (!w || w->property(name).toBool() == on) return;
    w->setProperty(name, on);
    repolish(w);
}

void clearLayout(QLayout *layout) {
    if (!layout) return;
    while (QLayoutItem *child = layout->takeAt(0)) {
        if (QWidget *w = child->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        if (QLayout *sub = child->layout()) {
            clearLayout(sub);
        }
        delete child;
    }
}

class SingleSvgEngine final : public QIconEngine {
public:
    explicit SingleSvgEngine(const QByteArray &svg) : renderer_(std::make_shared<QSvgRenderer>(svg)) {}

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (mode == QIcon::Disabled) painter->setOpacity(painter->opacity() * .45);
        renderer_->render(painter, QRectF(rect));
        painter->restore();
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        QPixmap pm(size * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(0, 0), size), mode, state);
        return pm;
    }

    QIconEngine *clone() const override { return new SingleSvgEngine(*this); }
    QString key() const override { return QStringLiteral("ashdesk-grp-svg"); }

private:
    std::shared_ptr<QSvgRenderer> renderer_;
};

QIcon makePencilIcon(const QColor &color) {
    const QByteArray svg =
        QStringLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><g fill=\"none\" stroke=\"%1\" "
            "stroke-width=\"1.75\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
            "<path d=\"M12 20h9\"/><path d=\"M16.5 3.5a2.12 2.12 0 1 1 3 3L7 19l-4 1 1-4Z\"/></g></svg>")
            .arg(color.name())
            .toUtf8();
    return QIcon(new SingleSvgEngine(svg));
}

} // namespace

// ---------------- ConfirmDangerSheet ----------------

ConfirmDangerSheet::ConfirmDangerSheet(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("confirmDangerSheet"));
    setMaximumWidth(kDialogWidthPx);

    auto *vl = new QVBoxLayout(this);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(12);

    titleLabel_ = new QLabel;
    titleLabel_->setObjectName(QStringLiteral("confirmDangerTitle"));
    titleLabel_->setProperty("role", QStringLiteral("sheetTitle"));
    titleLabel_->setTextFormat(Qt::PlainText);
    titleLabel_->setWordWrap(true);
    vl->addWidget(titleLabel_);

    bodyLabel_ = new QLabel;
    bodyLabel_->setObjectName(QStringLiteral("confirmDangerBody"));
    bodyLabel_->setProperty("role", QStringLiteral("sheetBody"));
    bodyLabel_->setTextFormat(Qt::PlainText);
    bodyLabel_->setWordWrap(true);
    vl->addWidget(bodyLabel_);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch(1);

    cancelBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "取消"));
    cancelBtn_->setObjectName(QStringLiteral("confirmDangerCancelBtn"));
    cancelBtn_->setCursor(Qt::PointingHandCursor);
    connect(cancelBtn_, &QPushButton::clicked, this, &ConfirmDangerSheet::canceled);

    confirmBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "删除"));
    confirmBtn_->setObjectName(QStringLiteral("confirmDangerConfirmBtn"));
    confirmBtn_->setProperty("role", QStringLiteral("danger"));
    confirmBtn_->setCursor(Qt::PointingHandCursor);
    connect(confirmBtn_, &QPushButton::clicked, this, &ConfirmDangerSheet::confirmed);

    actions->addWidget(cancelBtn_);
    actions->addWidget(confirmBtn_);
    vl->addLayout(actions);
}

void ConfirmDangerSheet::setPrompt(const QString &title, const QString &body, const QString &dangerButtonText) {
    titleLabel_->setText(title);
    bodyLabel_->setText(body);
    confirmBtn_->setText(dangerButtonText);
}

// ---------------- GroupFilterMenu ----------------

GroupFilterMenu::GroupFilterMenu(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("groupFilterMenu"));
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(kGroupMenuWidthPx);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    panel_ = new GlassPanel(GlassRole::Popup, 14, this);
    itemsLayout_ = new QVBoxLayout(panel_);
    itemsLayout_->setContentsMargins(6, 6, 6, 6);
    itemsLayout_->setSpacing(2);
    outer->addWidget(panel_);
}

void GroupFilterMenu::setColors(const QColor &accentTextColor, const QColor &textColor) {
    accentColor_ = accentTextColor;
    textColor_ = textColor;
}

void GroupFilterMenu::rebuild(const QStringList &groups, const GroupFilterState &current) {
    clearLayout(itemsLayout_);

    auto addRadioItem = [&](const QString &objName, const QString &text, bool checked,
                            const GroupFilterState &targetState) {
        auto *btn = new QPushButton(text);
        btn->setObjectName(objName);
        btn->setProperty("role", QStringLiteral("menuitemradio"));
        btn->setProperty("checked", checked);
        btn->setCheckable(true);
        btn->setChecked(checked);
        btn->setCursor(Qt::PointingHandCursor);
        if (checked) {
            btn->setIcon(lineIcon(QStringLiteral("check"), accentColor_));
            btn->setIconSize(QSize(14, 14));
        }
        connect(btn, &QPushButton::clicked, this, [this, targetState] {
            hide();
            emit filterSelected(targetState);
        });
        itemsLayout_->addWidget(btn);
    };

    addRadioItem(QStringLiteral("groupFilterOpt-all"), QCoreApplication::translate("ashdesk", "全部分组"),
                 current.isAll(), GroupFilterState{GroupFilterState::Kind::All, {}});

    for (qsizetype i = 0; i < groups.size(); ++i) {
        const QString &g = groups[i];
        const bool isMatch = (current.kind == GroupFilterState::Kind::Named && current.groupName == g);
        addRadioItem(QStringLiteral("groupFilterOpt-%1").arg(i), g, isMatch,
                     GroupFilterState{GroupFilterState::Kind::Named, g});
    }

    addRadioItem(QStringLiteral("groupFilterOpt-ungrouped"), QCoreApplication::translate("ashdesk", "未分组"),
                 current.isUngrouped(), GroupFilterState{GroupFilterState::Kind::Ungrouped, {}});

    auto *sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    itemsLayout_->addWidget(sep);

    auto *manageBtn = new QPushButton(QCoreApplication::translate("ashdesk", "管理分组…"));
    manageBtn->setObjectName(QStringLiteral("groupFilterManageBtn"));
    manageBtn->setCursor(Qt::PointingHandCursor);
    manageBtn->setIcon(lineIcon(QStringLiteral("settings"), textColor_));
    manageBtn->setIconSize(QSize(14, 14));
    connect(manageBtn, &QPushButton::clicked, this, [this] {
        hide();
        emit manageGroupsRequested();
    });
    itemsLayout_->addWidget(manageBtn);

    adjustSize();
}

void GroupFilterMenu::keyPressEvent(QKeyEvent *event) {
    if (event->matches(QKeySequence::Cancel)) {
        hide();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

// ---------------- ManageGroupsDialog ----------------

ManageGroupsDialog::ManageGroupsDialog(DeviceBook *book, QWidget *parent) : QWidget(parent), book_(book) {
    setObjectName(QStringLiteral("manageGroupsDialog"));
    setMaximumWidth(kDialogWidthPx);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    stack_ = new QStackedWidget;
    stack_->setObjectName(QStringLiteral("manageGroupsStack"));
    root->addWidget(stack_);

    // Page 0: Browse & Inline Edit
    browsePage_ = new QWidget;
    auto *bl = new QVBoxLayout(browsePage_);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(12);

    auto *title = new QLabel(QCoreApplication::translate("ashdesk", "管理分组"));
    title->setObjectName(QStringLiteral("manageGroupsTitle"));
    title->setProperty("role", QStringLiteral("sheetTitle"));
    title->setTextFormat(Qt::PlainText);
    bl->addWidget(title);

    scrollArea_ = new QScrollArea;
    scrollArea_->setObjectName(QStringLiteral("manageGroupsScroll"));
    scrollArea_->setWidgetResizable(true);
    scrollArea_->setFrameShape(QFrame::NoFrame);
    scrollArea_->setMaximumHeight(kGroupListMaxHeightPx);

    listHost_ = new QWidget;
    listHost_->setObjectName(QStringLiteral("manageGroupsList"));
    listLayout_ = new QVBoxLayout(listHost_);
    listLayout_->setContentsMargins(0, 0, 0, 0);
    listLayout_->setSpacing(4);
    scrollArea_->setWidget(listHost_);
    bl->addWidget(scrollArea_);

    emptyLabel_ = new QLabel(QCoreApplication::translate("ashdesk", "还没有分组"));
    emptyLabel_->setObjectName(QStringLiteral("manageGroupsEmpty"));
    emptyLabel_->setProperty("role", QStringLiteral("subtitle"));
    emptyLabel_->setTextFormat(Qt::PlainText);
    emptyLabel_->setAlignment(Qt::AlignCenter);
    emptyLabel_->setContentsMargins(0, 28, 0, 28);
    emptyLabel_->hide();
    bl->addWidget(emptyLabel_);

    auto *footer = new QHBoxLayout;
    footer->setSpacing(8);

    newGroupBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "新建分组"));
    newGroupBtn_->setObjectName(QStringLiteral("newGroupBtn"));
    newGroupBtn_->setIcon(lineIcon(QStringLiteral("plus"), textColor_));
    newGroupBtn_->setIconSize(QSize(15, 15));
    newGroupBtn_->setCursor(Qt::PointingHandCursor);
    connect(newGroupBtn_, &QPushButton::clicked, this, &ManageGroupsDialog::startCreate);

    doneBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "完成"));
    doneBtn_->setObjectName(QStringLiteral("doneGroupsBtn"));
    doneBtn_->setProperty("role", QStringLiteral("primary"));
    doneBtn_->setCursor(Qt::PointingHandCursor);
    connect(doneBtn_, &QPushButton::clicked, this, [this] {
        cancelEdit();
        emit doneRequested();
    });

    footer->addWidget(newGroupBtn_);
    footer->addStretch(1);
    footer->addWidget(doneBtn_);
    bl->addLayout(footer);

    // Page 1: Delete confirmation
    deleteConfirmSheet_ = new ConfirmDangerSheet;
    deleteConfirmSheet_->setObjectName(QStringLiteral("groupDeleteConfirmSheet"));
    connect(deleteConfirmSheet_, &ConfirmDangerSheet::canceled, this, [this] {
        pendingDeleteGroup_.clear();
        stack_->setCurrentWidget(browsePage_);
        rebuildRows();
    });
    connect(deleteConfirmSheet_, &ConfirmDangerSheet::confirmed, this, [this] {
        const QString target = pendingDeleteGroup_;
        pendingDeleteGroup_.clear();
        if (book_ && !target.isEmpty()) {
            book_->deleteGroup(target);
        }
        stack_->setCurrentWidget(browsePage_);
        rebuildRows();
    });

    stack_->addWidget(browsePage_);
    stack_->addWidget(deleteConfirmSheet_);
    stack_->setCurrentWidget(browsePage_);

    if (book_) {
        connect(book_, &DeviceBook::groupsChanged, this, [this] {
            if (!editingOrig_.has_value() && stack_->currentWidget() == browsePage_) {
                rebuildRows();
            }
        });
    }
    refresh();
}

void ManageGroupsDialog::refresh() {
    editingOrig_.reset();
    pendingDeleteGroup_.clear();
    stack_->setCurrentWidget(browsePage_);
    rebuildRows();
}

void ManageGroupsDialog::setColors(const QColor &textColor, const QColor &mutedColor) {
    textColor_ = textColor;
    mutedColor_ = mutedColor;
    if (newGroupBtn_) newGroupBtn_->setIcon(lineIcon(QStringLiteral("plus"), textColor_));
    rebuildRows();
}

QWidget *ManageGroupsDialog::defaultFocusWidget() const {
    if (activeInput_) return activeInput_;
    if (stack_->currentWidget() == deleteConfirmSheet_) return deleteConfirmSheet_->cancelButton();
    return doneBtn_;
}

bool ManageGroupsDialog::isConfirmingDelete() const {
    return stack_->currentWidget() == deleteConfirmSheet_;
}

bool ManageGroupsDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == activeInput_ && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->matches(QKeySequence::Cancel)) {
            cancelEdit();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ManageGroupsDialog::keyPressEvent(QKeyEvent *event) {
    if (event->matches(QKeySequence::Cancel)) {
        if (isConfirmingDelete()) {
            emit deleteConfirmSheet_->canceled();
        } else if (isEditing()) {
            cancelEdit();
        } else {
            emit doneRequested();
        }
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void ManageGroupsDialog::rebuildRows() {
    activeInput_ = nullptr;
    activeErrorLabel_ = nullptr;
    activeSaveBtn_ = nullptr;
    clearLayout(listLayout_);

    const QStringList groups = book_ ? book_->groups() : QStringList{};
    const bool creating = editingOrig_.has_value() && editingOrig_->isEmpty();
    const bool emptyState = groups.isEmpty() && !creating;

    emptyLabel_->setVisible(emptyState);
    scrollArea_->setVisible(!emptyState);

    auto appendEditorRow = [&](const QString &initialText) {
        auto *wrap = new QWidget;
        wrap->setObjectName(QStringLiteral("groupEditRow"));
        auto *wrapLayout = new QVBoxLayout(wrap);
        wrapLayout->setContentsMargins(0, 2, 0, 2);
        wrapLayout->setSpacing(4);

        auto *row = new QHBoxLayout;
        row->setSpacing(6);

        activeInput_ = new QLineEdit(initialText);
        activeInput_->setObjectName(QStringLiteral("groupEditInput"));
        activeInput_->setMaxLength(static_cast<int>(kMaxGroupNameLength));
        activeInput_->setPlaceholderText(QCoreApplication::translate("ashdesk", "分组名称"));
        activeInput_->installEventFilter(this);

        auto *cancelBtn = new QPushButton(QCoreApplication::translate("ashdesk", "取消"));
        cancelBtn->setObjectName(QStringLiteral("groupEditCancelBtn"));
        cancelBtn->setCursor(Qt::PointingHandCursor);
        connect(cancelBtn, &QPushButton::clicked, this, &ManageGroupsDialog::cancelEdit);

        activeSaveBtn_ = new QPushButton(QCoreApplication::translate("ashdesk", "保存"));
        activeSaveBtn_->setObjectName(QStringLiteral("groupEditSaveBtn"));
        activeSaveBtn_->setProperty("role", QStringLiteral("primary"));
        activeSaveBtn_->setCursor(Qt::PointingHandCursor);
        connect(activeSaveBtn_, &QPushButton::clicked, this, &ManageGroupsDialog::commitEdit);

        row->addWidget(activeInput_, 1);
        row->addWidget(cancelBtn);
        row->addWidget(activeSaveBtn_);
        wrapLayout->addLayout(row);

        activeErrorLabel_ = new QLabel;
        activeErrorLabel_->setObjectName(QStringLiteral("groupEditError"));
        activeErrorLabel_->setProperty("role", QStringLiteral("fieldError"));
        activeErrorLabel_->setTextFormat(Qt::PlainText);
        activeErrorLabel_->setWordWrap(true);
        activeErrorLabel_->hide();
        wrapLayout->addWidget(activeErrorLabel_);

        connect(activeInput_, &QLineEdit::textChanged, this, &ManageGroupsDialog::updateEditValidation);
        connect(activeInput_, &QLineEdit::returnPressed, this, [this] {
            if (activeSaveBtn_ && activeSaveBtn_->isEnabled()) {
                commitEdit();
            }
        });

        listLayout_->addWidget(wrap);
        updateEditValidation();
        activeInput_->setFocus();
        activeInput_->selectAll();
    };

    const bool hasActiveEdit = editingOrig_.has_value();
    for (qsizetype i = 0; i < groups.size(); ++i) {
        const QString &name = groups[i];
        if (hasActiveEdit && !editingOrig_->isEmpty() && *editingOrig_ == name) {
            appendEditorRow(name);
            continue;
        }

        auto *row = new QFrame;
        row->setObjectName(QStringLiteral("groupRow-%1").arg(i));
        auto *hl = new QHBoxLayout(row);
        hl->setContentsMargins(10, 4, 4, 4);
        hl->setSpacing(8);

        auto *nameLbl = new QLabel(name);
        nameLbl->setObjectName(QStringLiteral("groupName-%1").arg(i));
        nameLbl->setTextFormat(Qt::PlainText);
        nameLbl->setMinimumWidth(0);
        nameLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        hl->addWidget(nameLbl, 1);

        const int count = book_ ? book_->groupMemberCount(name) : 0;
        auto *countLbl = new QLabel(QCoreApplication::translate("ashdesk", "%n 台", nullptr, count));
        countLbl->setObjectName(QStringLiteral("groupCount-%1").arg(i));
        countLbl->setProperty("role", QStringLiteral("subtitle"));
        countLbl->setTextFormat(Qt::PlainText);
        hl->addWidget(countLbl);

        auto *renameBtn = new QPushButton;
        renameBtn->setObjectName(QStringLiteral("groupRenameBtn-%1").arg(i));
        renameBtn->setIcon(makePencilIcon(mutedColor_));
        renameBtn->setIconSize(QSize(15, 15));
        renameBtn->setFixedSize(30, 30);
        renameBtn->setCursor(Qt::PointingHandCursor);
        renameBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "改名 %1").arg(name));
        renameBtn->setToolTip(renameBtn->accessibleName());
        renameBtn->setEnabled(!hasActiveEdit);
        connect(renameBtn, &QPushButton::clicked, this, [this, name] { startRename(name); });

        auto *delBtn = new QPushButton;
        delBtn->setObjectName(QStringLiteral("groupDeleteBtn-%1").arg(i));
        delBtn->setProperty("role", QStringLiteral("rowDelete"));
        delBtn->setIcon(lineIcon(QStringLiteral("trash"), mutedColor_));
        delBtn->setIconSize(QSize(15, 15));
        delBtn->setFixedSize(30, 30);
        delBtn->setCursor(Qt::PointingHandCursor);
        delBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "删除分组 %1").arg(name));
        delBtn->setToolTip(delBtn->accessibleName());
        delBtn->setEnabled(!hasActiveEdit);
        connect(delBtn, &QPushButton::clicked, this, [this, name] { openDeleteConfirm(name); });

        hl->addWidget(renameBtn);
        hl->addWidget(delBtn);
        listLayout_->addWidget(row);
    }

    if (creating) {
        appendEditorRow({});
    }
    listLayout_->addStretch(1);

    newGroupBtn_->setEnabled(!hasActiveEdit && groups.size() < kMaxDeviceGroups);
}

void ManageGroupsDialog::startCreate() {
    editingOrig_ = QString();
    rebuildRows();
}

void ManageGroupsDialog::startRename(const QString &groupName) {
    editingOrig_ = groupName;
    rebuildRows();
}

void ManageGroupsDialog::cancelEdit() {
    if (!editingOrig_.has_value()) return;
    editingOrig_.reset();
    rebuildRows();
}

void ManageGroupsDialog::updateEditValidation() {
    if (!activeInput_ || !activeErrorLabel_ || !activeSaveBtn_ || !book_) return;
    const QString orig = editingOrig_.value_or(QString{});
    const GroupValidation val = book_->validateGroupName(activeInput_->text(), orig);

    if (val.empty) {
        setStyleFlag(activeInput_, "invalid", false);
        activeErrorLabel_->clear();
        activeErrorLabel_->hide();
        activeSaveBtn_->setEnabled(false);
        return;
    }
    if (!val.valid) {
        setStyleFlag(activeInput_, "invalid", true);
        activeErrorLabel_->setText(val.error);
        activeErrorLabel_->show();
        activeSaveBtn_->setEnabled(false);
        return;
    }
    setStyleFlag(activeInput_, "invalid", false);
    activeErrorLabel_->clear();
    activeErrorLabel_->hide();
    activeSaveBtn_->setEnabled(true);
}

void ManageGroupsDialog::commitEdit() {
    if (!activeInput_ || !book_ || !editingOrig_.has_value()) return;
    const QString draft = activeInput_->text();
    const QString orig = *editingOrig_;
    QString err;
    const bool ok = orig.isEmpty() ? book_->addGroup(draft, &err) : book_->renameGroup(orig, draft, &err);
    if (!ok) {
        updateEditValidation();
        return;
    }
    editingOrig_.reset();
    rebuildRows();
}

void ManageGroupsDialog::openDeleteConfirm(const QString &groupName) {
    pendingDeleteGroup_ = groupName;
    const int count = book_ ? book_->groupMemberCount(groupName) : 0;
    const QString title = QCoreApplication::translate("ashdesk", "删除分组「%1」？").arg(groupName);
    const QString body = count > 0
                             ? QCoreApplication::translate("ashdesk", "里面的 %n 台设备会回到「未分组」。", nullptr, count)
                             : QCoreApplication::translate("ashdesk", "这个分组里没有设备。");
    deleteConfirmSheet_->setPrompt(title, body, QCoreApplication::translate("ashdesk", "删除"));
    stack_->setCurrentWidget(deleteConfirmSheet_);
}

} // namespace ashdesk
