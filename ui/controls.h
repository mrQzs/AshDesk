#pragma once

#include <QCheckBox>
#include <QIcon>
#include <QLayout>
#include <QPushButton>
#include <QTimer>

class QVariantAnimation;

namespace ashdesk {

// 从左到右排，一行放不下就折到下一行；高度随宽度变（窄窗口里设备权限的勾选项靠它折行，不撑出水平滚动）
class FlowLayout final : public QLayout {
public:
    explicit FlowLayout(int spacing);
    ~FlowLayout() override;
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
    qreal knobPosition() const { return position_; }

protected:
    bool hitButton(const QPoint &position) const override;
    void paintEvent(QPaintEvent *event) override;

private:
    QRectF track() const;

    QVariantAnimation *motion_;
    qreal position_ = 0;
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
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QFont labelFont() const;

    QString symbol_;
    Shape shape_;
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

} // namespace ashdesk
