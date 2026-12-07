#pragma once

#include "device_book.h"

#include <QList>
#include <QString>
#include <QWidget>
#include <optional>

class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;

namespace ashdesk {

class GlassPanel;

// Reusable dangerous action confirmation card (.sheet.glass) shared by:
// - D1-01 Delete group confirmation
// - UI-D2/D4 Revoke pairing & Remove from list confirmations
class ConfirmDangerSheet final : public QWidget {
    Q_OBJECT
public:
    explicit ConfirmDangerSheet(QWidget *parent = nullptr);

    void setPrompt(const QString &title, const QString &body, const QString &dangerButtonText);
    QLabel *titleLabel() const { return titleLabel_; }
    QLabel *bodyLabel() const { return bodyLabel_; }
    QPushButton *cancelButton() const { return cancelBtn_; }
    QPushButton *confirmButton() const { return confirmBtn_; }

signals:
    void canceled();
    void confirmed();

private:
    QLabel *titleLabel_ = nullptr;
    QLabel *bodyLabel_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QPushButton *confirmBtn_ = nullptr;
};

// DS-23 group filter dropdown menu (.gsel-menu, 180 px):
// Single-choice radio options: All groups, user groups in order, Ungrouped, divider, Manage groups...
class GroupFilterMenu final : public QWidget {
    Q_OBJECT
public:
    explicit GroupFilterMenu(QWidget *parent = nullptr);

    void setColors(const QColor &accentTextColor, const QColor &textColor);
    void rebuild(const QStringList &groups, const GroupFilterState &current);

signals:
    void filterSelected(const ashdesk::GroupFilterState &state);
    void manageGroupsRequested();

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    GlassPanel *panel_ = nullptr;
    QVBoxLayout *itemsLayout_ = nullptr;
    QColor accentColor_{10, 116, 218};
    QColor textColor_{17, 24, 39};
};

// DS-23 Manage Groups liquid-glass modal dialog content (420 px):
// - Mutually exclusive single-row inline create / rename (20-char cap, reserved "未分组"/"Ungrouped" block, duplicate check)
// - Delete group second confirmation dynamically summarizing affected device count and moving members to ungrouped ("")
class ManageGroupsDialog final : public QWidget {
    Q_OBJECT
public:
    explicit ManageGroupsDialog(DeviceBook *book, QWidget *parent = nullptr);

    void refresh();
    void setColors(const QColor &textColor, const QColor &mutedColor);
    QWidget *defaultFocusWidget() const;
    bool isEditing() const { return editingOrig_.has_value(); }
    bool isConfirmingDelete() const;
    ConfirmDangerSheet *deleteConfirmSheet() const { return deleteConfirmSheet_; }

signals:
    void doneRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void rebuildRows();
    void startCreate();
    void startRename(const QString &groupName);
    void cancelEdit();
    void updateEditValidation();
    void commitEdit();
    void openDeleteConfirm(const QString &groupName);

    DeviceBook *book_ = nullptr;
    QColor textColor_{17, 24, 39};
    QColor mutedColor_{107, 114, 128};

    // std::nullopt = browse; "" = create row at end; non-empty = rename row matching group name
    std::optional<QString> editingOrig_;
    QString pendingDeleteGroup_;

    QStackedWidget *stack_ = nullptr;
    QWidget *browsePage_ = nullptr;
    QScrollArea *scrollArea_ = nullptr;
    QWidget *listHost_ = nullptr;
    QVBoxLayout *listLayout_ = nullptr;
    QLabel *emptyLabel_ = nullptr;
    QPushButton *newGroupBtn_ = nullptr;
    QPushButton *doneBtn_ = nullptr;

    QLineEdit *activeInput_ = nullptr;
    QLabel *activeErrorLabel_ = nullptr;
    QPushButton *activeSaveBtn_ = nullptr;

    ConfirmDangerSheet *deleteConfirmSheet_ = nullptr;
};

} // namespace ashdesk
