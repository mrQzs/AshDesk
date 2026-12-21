#pragma once

#include "desktop_options.h"
#include <QCheckBox>
#include <QFrame>
#include <QIcon>
#include <QLayout>
#include <QPushButton>
#include <QTimer>
#include <array>
#include <cstdint>

class QButtonGroup;
class QFrame;
class QGridLayout;
class QLabel;
class QLineEdit;
class QVariantAnimation;

namespace ashdesk {

// 从左到右排，一行放不下就折到下一行；高度随宽度变（窄窗口里设备权限的勾选项靠它折行，不撑出水平滚动）
class FlowLayout final : public QLayout {
public:
    explicit FlowLayout(int spacing);
    ~FlowLayout() override;
    void setSingleColumn(bool single);
    bool singleColumn() const { return singleColumn_; }
    void addItem(QLayoutItem *item) override;
    int count() const override;
    QLayoutItem *itemAt(int index) const override;
    QLayoutItem *takeAt(int index) override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSize() const override;
    void setGeometry(const QRect &rect) override;

private:
    // 按 rect 的宽度排一遍，返回用掉的高度；apply 为 false 时只算不摆
    int arrange(const QRect &rect, bool apply) const;

    bool singleColumn_ = false;
    QList<QLayoutItem *> items_;
};

// Settings-row switch: text on the left, track on the right edge. Stays a QCheckBox so
// accessibility, keyboard toggling and `toggled` keep their standard behaviour.
class ToggleSwitch final : public QCheckBox {
    Q_OBJECT
public:
    explicit ToggleSwitch(const QString &text, QWidget *parent = nullptr);
    QSize sizeHint() const override;
    // 停掉滑动，滑块直接到位：打开“减少动态效果”的那一下，它自己和别的开关可能正滑到一半
    void snap();
    // 给测试看的
    bool animating() const;
    // 滑块画在哪（0 关、1 开）：正朝现在的状态滑时是动画走到的位置，否则就是现在的状态。挡着信号 setChecked /
    // setCheckState 时 toggled 不发、动画不跟，也按现在的状态画
    qreal knobPosition() const;

protected:
    bool hitButton(const QPoint &position) const override;
    void paintEvent(QPaintEvent *event) override;

private:
    QRectF track() const;
    // 状态是 checked 时滑块画在哪：正朝它滑就是动画走到的地方，否则就在它那头
    qreal drawnAt(bool checked) const;

    QVariantAnimation *motion_;
    qreal position_ = 0;   // 动画走到哪，只在滑的时候用
};

// 减少动态效果（设置 → 外观）：开着时开关不滑、直接到位，Qt 自带的菜单、下拉框、提示的弹出和淡入也关掉
// （现在的界面上多半看不出差别）；关掉时 Qt 的这几项回到第一次调用时的样子
void setReduceMotion(bool reduce);
bool reduceMotion();

// 侧栏主导航和设置页子导航的按钮（设计稿 glass.css 的 .rail-btn、.subnav > button）。自己画：QSS 摆不出图标在上、文字在下，
// 也定不了图标和文字的间距。还是 QPushButton：读屏名就是按钮上的字，键盘焦点环看 focusVisible 属性（同别的按钮）
class NavButton final : public QPushButton {
    Q_OBJECT
public:
    // Rail：66×58，图标在上、文字在下；Section：高 38、宽随布局，图标在左
    enum class Shape { Rail, Section };
    // 悬停只换颜色、不铺底（设计稿如此）；selectedRim 透明时不描边
    struct Colors {
        QColor text, hoverText, selectedText, selectedFill, selectedRim, ring;
    };
    NavButton(const QString &text, const QString &symbol, Shape shape, QWidget *parent = nullptr);
    void setColors(const Colors &colors);
    void setCompact(bool compact);
    bool isCompact() const { return compact_; }
    void setAvatarInitial(const QString &initial);
    QString avatarInitial() const { return avatarInitial_; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QFont labelFont() const;

    QString symbol_;
    QString avatarInitial_;
    Shape shape_;
    bool compact_ = false;
    Colors colors_;
    QIcon icon_, hoverIcon_;
};

// 侧栏最下面的连接状态（设计稿 RailStatus.dc.html，glass.css 的 .rail-st、.presence）：上面一个圆点，下面两到四个字；
// 鼠标停 0.5 s 在右边出一整句说明，移开就收，不能点。读屏名就是那句说明
class RailStatus final : public QWidget {
    Q_OBJECT
public:
    // ReadyLan：主机在跑、没开“允许用设备代码连接”，只能按地址连。圆点和字同 Ready，说明不同（设计稿没画这一种）
    enum class State { Ready, ReadyLan, Offline, Reconnecting, Off, Stopped, ServiceOn };
    explicit RailStatus(QWidget *parent = nullptr);
    void setState(State state);
    // “已关闭”的空心圈和下面的字用次要文字的颜色，跟着主题换
    void setMutedColor(const QColor &muted);
    // 重连中的圆点往外一圈圈地扩：看得见、又没开“减少动态效果”时才动。拨了“减少动态效果”、窗口最小化或还原以后调一下
    void syncAnimation();
    QSize sizeHint() const override;
    // 给测试看的：圆点下面的字（整句说明是读屏名）、脉冲在不在动
    const QString &text() const { return text_; }
    bool animating() const;

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    // 字、读屏名、高度、圆点都照 state_ 重来
    void refresh();
    QFont textFont() const;

    State state_ = State::Stopped;
    QString text_;
    QColor muted_;
    QVariantAnimation *pulse_;
    QTimer tip_;
};

// 连接中浮层里每一步前面的圈（设计稿 glass.css 的 .step-v .si、.spin）：还没到是一圈细线，正在做是转着的一段弧，
// 做完是蓝底白勾。看得见、又没开“减少动态效果”时才转，不转时弧停在正上方
class StepSpinner final : public QWidget {
    Q_OBJECT
public:
    enum class State { Pending, Active, Done };
    explicit StepSpinner(QWidget *parent = nullptr);
    void setState(State state);
    State state() const { return state_; }
    // 细线的颜色，跟着主题换
    void setLineColor(const QColor &line);
    // 给测试看的：弧在不在转
    bool animating() const;

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void syncAnimation();

    State state_ = State::Pending;
    QColor line_;
    QVariantAnimation *spin_;
};

// 诊断项（高级设置 → 诊断）左侧的四态图标：未检查/等待/— 为灰短横，检查中为旋转弧，通过为绿勾，失败为红叉
class DiagStatusIcon final : public QWidget {
    Q_OBJECT
public:
    enum class State { Off, Pending, Ok, Bad, Neutral };
    explicit DiagStatusIcon(QWidget *parent = nullptr);
    void setState(State state);
    State state() const { return state_; }
    void setColors(const QColor &muted, const QColor &accent, const QColor &ok, const QColor &bad);
    void syncAnimation();
    bool animating() const;

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    State state_ = State::Off;
    QColor muted_;
    QColor accent_;
    QColor ok_;
    QColor bad_;
    QVariantAnimation *spin_;
};

// 6 格动态码（设计稿 glass.css 的 .otp6）：一格一位，打一位跳到下一格；退格清这一格，这一格空着就退回上一格清掉它；
// 左右键换格，Home、End 跳到第一格、最后一格。进到一格、点一下都全选这一格，打字、粘贴都是换掉它。粘贴或输入法一次给了好几位：够 6 位的从第一格
// 填起，不够的从这一格往后填。全角数字当半角，别的字符不收。setFocus 落在第一格
class OtpSixInput final : public QWidget {
    Q_OBJECT
public:
    explicit OtpSixInput(const QString &accessiblePrefix = {}, QWidget *parent = nullptr);
    // 6 格都填了才有，没填满是空的
    QString code() const;
    void clear();
    // 填错了：6 格描红边，改了哪一格就消掉
    void setInvalid(bool invalid);
    void setAccessiblePrefix(const QString &prefix);

signals:
    // 打字、退格、粘贴改了哪一格（clear 不算）
    void edited();
    // 在哪一格里按了回车
    void returnPressed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // 从第 from 格起往后填 digits（半角数字），焦点落到填完的下一格，填到头就停在最后一格
    void fill(qsizetype from, const QString &digits);
    void step(qsizetype to);
    void changed();

    QString accessiblePrefix_;
    QList<QLineEdit *> boxes_;
};

using CodeInput = OtpSixInput;

// 36×36 px 圆形倒计时环与 mm:ss 文本，供配对弹窗展示配对码页使用
class CountdownRingWidget final : public QWidget {
    Q_OBJECT
public:
    explicit CountdownRingWidget(QWidget *parent = nullptr);
    void setCountdown(int remainingSec, int totalSec = 600);
    void setColors(const QColor &trackColor, const QColor &arcColor, const QColor &textColor);
    int remainingSeconds() const { return remaining_; }
    int totalSeconds() const { return total_; }
    QString timeText() const;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    int remaining_ = 0;
    int total_ = 600;
    QColor trackColor_{0, 0, 0, 32};
    QColor arcColor_{10, 116, 218};
    QColor textColor_{17, 24, 39};
};

// Paints an icon at the current device pixel ratio, so it stays crisp across screens.
class IconView final : public QWidget {
    Q_OBJECT
public:
    explicit IconView(int extent, QWidget *parent = nullptr);
    void setIcon(const QIcon &icon);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QIcon icon_;
    int extent_;
};

// Stroke icons from design/prototype/index.html. `checked` colours QIcon::On; `disabled` replaces the default fade.
QIcon lineIcon(const QString &name, const QColor &color, const QColor &checked = {}, const QColor &disabled = {});
QIcon brandIcon(bool dark);

// 三档权限预设（完全访问 / 仅看画面 / 自定义）+ 多列 8 项权限复选框网格，
// 供设备权限弹窗（2 列）与高级设置默认设备权限（4 列）复用。
class PermissionPresetPicker final : public QWidget {
    Q_OBJECT
public:
    explicit PermissionPresetPicker(int columns, uint8_t fallbackCustomMask = 0x0Du, QWidget *parent = nullptr);
    uint8_t permissions() const { return mask_; }
    uint8_t lastCustomMask() const { return lastCustomMask_; }
    // 每次打开弹窗或初始化状态时调用：按当前 mask 重置 lastCustomMask_（非全开/全关取 mask，否则取 fallbackCustomMask_），
    // 不跨弹窗残留记忆；不发出 permissionsChanged。
    void setPermissions(uint8_t mask);
    void setColumns(int columns);

signals:
    void permissionsChanged(uint8_t mask);

private:
    void syncUi();
    void applyMask(uint8_t mask, bool updateCustomMemory);

    int columns_ = 1;
    uint8_t fallbackCustomMask_;
    uint8_t lastCustomMask_;
    uint8_t mask_ = 0;
    QGridLayout *grid_ = nullptr;
    QPushButton *presetFull_ = nullptr;
    QPushButton *presetView_ = nullptr;
    QPushButton *presetCustom_ = nullptr;
    std::array<QCheckBox *, 8> checks_{};
};

// 快捷键录制胶囊按钮：支持常规键盘组合、数字前缀（preset/mon）、滚轮、按下滚轮与单右侧修饰键（toggle），
// 并在 macOS 下反转 Control/Meta 修饰掩码及优先用 nativeVirtualKey / nativeModifiers 解析物理按键。
class ShortcutCaptureButton final : public QPushButton {
    Q_OBJECT
public:
    explicit ShortcutCaptureButton(ShortcutKind kind, ShortcutPlatform platform = currentShortcutPlatform(),
                                   QWidget *parent = nullptr);
    void setBinding(const QString &spec, const QString &displayText);
    bool isCapturing() const { return capturing_; }
    QString spec() const { return spec_; }
    void cancelCapture();

signals:
    void captureStarted();
    void recorded(const QString &spec);
    void rejected(const QString &reason);
    void canceled();

protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    void startCapture();
    void finishCapture();
    void updateVisualState();

    ShortcutKind kind_;
    ShortcutPlatform platform_;
    QString spec_;
    QString displayText_;
    bool capturing_ = false;
    QString pendingRightMod_;
    bool otherKeyPressed_ = false;
};

// 扁平分段单选组（对应设计稿 .seg.flat / .seg）：由宿主提供选项与对象名，返回外框、互斥按钮组及各按钮指针
struct SegmentedOption {
    int id = 0;
    QString text;
    QString objectName;
    QString accessibleName;
};

struct SegmentedControl {
    QFrame *frame = nullptr;
    QButtonGroup *group = nullptr;
    QList<QPushButton *> buttons;
};

SegmentedControl makeSegmentedControl(const QString &objectName, const QString &accessibleName,
                                      const QList<SegmentedOption> &options, int checkedId, bool flat = true);

// 双行设置行（对应设计稿 .srow-l）：左侧主标题 + 副标题，右侧控件垂直居中，自动补齐可读名称与说明
struct TwoLineSettingRow {
    QWidget *row = nullptr;
    QLabel *title = nullptr;
    QLabel *subtitle = nullptr;
};

TwoLineSettingRow makeTwoLineSettingRow(const QString &titleText, const QString &subtitleText, QWidget *control,
                                        const QString &subtitleObjectName = {});

// 本设备卡片底栏 8×8 状态圆点（绿 / 红 / 次要色空心环，设计稿 .host-st .dot）
class HostStatusDot final : public QWidget {
    Q_OBJECT
public:
    enum class State { Ok, Warn, Err, Off };
    explicit HostStatusDot(QWidget *parent = nullptr);
    void setState(State state);
    State state() const { return state_; }
    void setMutedColor(const QColor &muted);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    State state_ = State::Off;
    QColor muted_{107, 114, 128};
};

// 复制后紧贴按钮右侧的轻量行内对勾气泡（默认 2000 ms 自动消失，触发读屏播报）
class CopyTipBadge final : public QFrame {
    Q_OBJECT
public:
    explicit CopyTipBadge(const QString &objectName, QWidget *parent = nullptr);
    void showMessage(const QString &text, int durationMs = 2000);
    void hideTip();
    void setCheckColor(const QColor &color);
    QString text() const;

private:
    IconView *icon_ = nullptr;
    QLabel *label_ = nullptr;
    QTimer timer_;
};

} // namespace ashdesk
