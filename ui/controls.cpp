#include "controls.h"

#include "desktop_options.h"
#include <QAccessible>
#include <QApplication>
#include <QButtonGroup>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>
#include <QStyle>
#include <QSvgRenderer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <memory>
#include <utility>

namespace ashdesk {
namespace {

constexpr qreal kTrackWidth = 40;
constexpr qreal kTrackHeight = 24;
constexpr qreal kKnob = 18;
constexpr qreal kGap = 12;
constexpr qreal kRingInset = 3;

// Qt 打开一项 Fade 时会连带打开对应的 Animate，所以还原时 Fade 排在 Animate 前面
constexpr Qt::UIEffect kEffects[] = {Qt::UI_FadeMenu, Qt::UI_AnimateMenu, Qt::UI_AnimateCombo, Qt::UI_FadeTooltip,
                                     Qt::UI_AnimateTooltip};
bool reducingMotion = false;

struct Symbol {
    const char *name;
    const char *body;
};

constexpr Symbol kSymbols[] = {
    {"link", R"(<path d="M10 14a4 4 0 0 0 5.66 0l3-3a4 4 0 0 0-5.66-5.66l-1 1"/><path d="M14 10a4 4 0 0 0-5.66 0l-3 3a4 4 0 0 0 5.66 5.66l1-1"/>)"},
    {"monitor", R"(<rect x="3" y="4" width="18" height="12" rx="2"/><path d="M8 20h8M12 16v4"/>)"},
    {"server", R"(<rect x="4" y="4" width="16" height="6" rx="1.5"/><rect x="4" y="14" width="16" height="6" rx="1.5"/><path d="M8 7h.01M8 17h.01"/>)"},
    {"devices", R"(<rect x="2.5" y="4" width="13" height="10" rx="1.5"/><path d="M6 18.5h6M9 14v4.5"/><rect x="17.5" y="8" width="4" height="11" rx="1"/>)"},
    {"settings", R"(<path d="M4 6h9M18 6h2M4 12h3M11 12h9M4 18h11M19 18h1"/><circle cx="15.5" cy="6" r="2.2"/><circle cx="9" cy="12" r="2.2"/><circle cx="17" cy="18" r="2.2"/>)"},
    {"search", R"(<circle cx="11" cy="11" r="6.5"/><path d="m16 16 4.5 4.5"/>)"},
    {"power", R"(<path d="M12 3v8"/><path d="M6.3 6.8a8 8 0 1 0 11.4 0"/>)"},
    {"plus", R"(<path d="M12 5v14M5 12h14"/>)"},
    {"trash", R"(<path d="M4 7h16M10 7V4.5h4V7M6.5 7l1 13h9l1-13"/>)"},
    {"arrow-right", R"(<path d="M5 12h14M13 6l6 6-6 6"/>)"},
    {"folder", R"(<path d="M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2Z"/>)"},
    {"archive", R"(<rect x="3" y="4" width="18" height="4.5" rx="1"/><path d="M5 8.5V18a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2V8.5M10 12.5h4"/>)"},
    {"pulse", R"(<path d="M3 12h4l3-7 4 14 3-7h4"/>)"},
    {"copy", R"(<rect x="9" y="9" width="11" height="11" rx="2"/><path d="M5 15V6a2 2 0 0 1 2-2h9"/>)"},
    {"eye", R"(<path d="M2.5 12S6 5.5 12 5.5 21.5 12 21.5 12 18 18.5 12 18.5 2.5 12 2.5 12Z"/><circle cx="12" cy="12" r="2.8"/>)"},
    {"eye-off", R"(<path d="M9.88 9.88a3 3 0 1 0 4.24 4.24"/><path d="M10.73 5.08A10.43 10.43 0 0 1 12 5c6 0 9.5 7 9.5 7a16.8 16.8 0 0 1-3.16 4.19"/><path d="M6.61 6.61A16.5 16.5 0 0 0 2.5 12s3.5 7 9.5 7a10.2 10.2 0 0 0 5.39-1.61"/><path d="M2 2l20 20"/>)"},
    {"refresh", R"(<path d="M20 11a8 8 0 0 0-14.6-3.5M4 4v4h4"/><path d="M4 13a8 8 0 0 0 14.6 3.5M20 20v-4h-4"/>)"},
    // 以下照 design/liquid-glass 的主导航（Main.dc.html）和设置子导航（Settings.dc.html、AdvancedSettings.dc.html）
    {"home", R"(<path d="M3.5 10.5 12 3.5l8.5 7V19a1.5 1.5 0 0 1-1.5 1.5h-4v-6h-6v6H5A1.5 1.5 0 0 1 3.5 19Z"/>)"},
    {"advanced", R"(<path d="M12.22 2h-.44a2 2 0 0 0-2 2v.18a2 2 0 0 1-1 1.73l-.43.25a2 2 0 0 1-2 0l-.15-.08a2 2 0 0 0-2.73.73l-.22.38a2 2 0 0 0 .73 2.73l.15.1a2 2 0 0 1 1 1.72v.51a2 2 0 0 1-1 1.74l-.15.09a2 2 0 0 0-.73 2.73l.22.38a2 2 0 0 0 2.73.73l.15-.08a2 2 0 0 1 2 0l.43.25a2 2 0 0 1 1 1.73V20a2 2 0 0 0 2 2h.44a2 2 0 0 0 2-2v-.18a2 2 0 0 1 1-1.73l.43-.25a2 2 0 0 1 2 0l.15.08a2 2 0 0 0 2.73-.73l.22-.39a2 2 0 0 0-.73-2.73l-.15-.08a2 2 0 0 1-1-1.74v-.5a2 2 0 0 1 1-1.74l.15-.09a2 2 0 0 0 .73-2.73l-.22-.38a2 2 0 0 0-2.73-.73l-.15.08a2 2 0 0 1-2 0l-.43-.25a2 2 0 0 1-1-1.73V4a2 2 0 0 0-2-2z"/><circle cx="12" cy="12" r="3"/>)"},
    {"account", R"(<circle cx="12" cy="8" r="4"/><path d="M4.5 20.5a7.5 7.5 0 0 1 15 0"/>)"},
    {"gauge", R"(<path d="M4 17a8 8 0 1 1 16 0"/><path d="m12 17 4-5"/>)"},
    {"volume", R"(<path d="M4 9.5h3.5L12 5.5v13l-4.5-4H4Z"/><path d="M15.5 9a4 4 0 0 1 0 6M18 6.5a7.5 7.5 0 0 1 0 11"/>)"},
    {"palette", R"(<path d="M12 3a9 9 0 1 0 0 18c1.1 0 1.8-.8 1.8-1.8 0-1.3-1.3-1.7-1.3-2.9 0-1 .8-1.6 1.8-1.6h2.2A4.5 4.5 0 0 0 21 10.3C21 6.2 17 3 12 3Z"/><path d="M7.5 11h.01M10 7.5h.01M14.5 7.5h.01"/>)"},
    {"keyboard", R"(<rect x="2.5" y="6" width="19" height="12" rx="2"/><path d="M6 10h.01M9 10h.01M12 10h.01M15 10h.01M18 10h.01M7 14h10"/>)"},
    {"info", R"(<circle cx="12" cy="12" r="8.5"/><path d="M12 11v5M12 8h.01"/>)"},
    {"wifi", R"(<path d="M2.5 9a14 14 0 0 1 19 0M5.5 12.5a9.5 9.5 0 0 1 13 0M8.6 16a5 5 0 0 1 6.8 0M12 19.5h.01"/>)"},
    {"transport", R"(<path d="M4 8h13l-3-3M20 16H7l3 3"/>)"},
    {"forward", R"(<path d="M4 12h12M12 7l5 5-5 5"/><path d="M20 5v14"/>)"},
    {"shield", R"(<path d="m12 3 7.5 3v5.5c0 4.5-3.2 8-7.5 9.5-4.3-1.5-7.5-5-7.5-9.5V6Z"/>)"},
    {"lock", R"(<rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/>)"},
    {"history", R"(<path d="M8 6h12M8 12h12M8 18h12"/><circle cx="4" cy="6" r=".6"/><circle cx="4" cy="12" r=".6"/><circle cx="4" cy="18" r=".6"/>)"},
    {"diagnose", R"(<path d="M3 12h4l2-5 4 10 2-5h6"/>)"},
    // 远程控制卡片：地址栏里“最近连过的设备”、输入不对时的提示（MainConnectInput.dc.html）
    {"clock", R"(<circle cx="12" cy="12" r="8.5"/><path d="M12 7.5V12l3 2"/>)"},
    {"alert", R"(<circle cx="12" cy="12" r="8.5"/><path d="M12 8v5M12 16h.01"/>)"},
    // 输入密码浮层的原因、连接失败浮层头上的图标（MainPassword.dc.html、MainConnectFailed.dc.html）
    {"warning", R"(<path d="M12 4 2.8 20h18.4Z"/><path d="M12 10v4.5M12 17.5h.01"/>)"},
    {"file", R"(<path d="M6 3h8l4 4v14H6Z"/><path d="M14 3v4h4"/>)"},
    {"minus", R"(<path d="M5 12h14"/>)"},
    {"reset", R"(<path d="M4 12a8 8 0 1 0 2.34-5.66L4 8.5"/><path d="M4 3.5v5h5"/>)"},
    {"check", R"(<path d="M5 12.5 9.5 17 19 7.5"/>)"},
    {"close", R"(<path d="M6 6l12 12M18 6 6 18"/>)"},
    {"zap", R"(<path d="M13 2 4 14h7l-1 8 9-12h-7z"/>)"},
};

// NavButton 的两种样子（glass.css 的 .rail-btn、.subnav > button）。字号设计稿是 11.5 px，取整到 12
constexpr QSize kRailButton{66, 58};
constexpr int kRailIcon = 22;
constexpr int kRailIconTop = 9;
constexpr int kRailTextTop = 34;
constexpr int kRailTextHeight = 16;
constexpr int kRailTextPixels = 12;
constexpr qreal kRailRadius = 14;
constexpr int kSectionHeight = 38;
constexpr int kSectionCompactHeight = 28;
constexpr int kSectionPadding = 12;
constexpr int kSectionCompactPadding = 7;
constexpr int kSectionIcon = 20;
constexpr int kSectionCompactIcon = 16;
constexpr int kSectionGap = 10;
constexpr int kSectionCompactGap = 5;
constexpr int kSectionTextPixels = 14;
constexpr qreal kSectionRadius = 12;

// RailStatus（glass.css 的 .rail-st、.presence、@keyframes pingw）。占满侧栏的宽，字那一栏是 .st-t 的 max-width 72，
// 按它折行；一个词比 72 还宽时像网页那样伸到两边，不裁掉：11 px 的“Reconnecting”在中文 Windows 默认的微软雅黑 UI 里
// 有 72.1 px，在 Linux 常用的 DejaVu Sans 里有 75 px。字号设计稿是 11.5 px（Qt 取整成 12），取 11，尽量不出那一栏
constexpr int kStatusWidth = 80;
constexpr int kStatusTextWidth = 72;
constexpr int kStatusTextPixels = 11;
constexpr int kStatusTextFlags = Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap | Qt::TextDontClip;
constexpr int kDot = 10;
constexpr int kDotTop = 7;                            // 脉冲扩到圆点外 7 px：上面留出来，不然被控件的边裁掉
constexpr int kStatusTextTop = kDotTop + kDot + 6;    // 圆点和字隔 6（.rail-st 的 gap）
constexpr int kStatusBottom = 4;                      // .rail-st 的 margin-bottom
constexpr qreal kHalo = 3;
constexpr qreal kHaloOpacity = .22;
constexpr qreal kOffRing = 2;                         // “已关闭”是空心的，圆点里面描 2 px
constexpr qreal kPulseReach = 7;                      // pingw：前 70% 从 0 扩到 7 px、不透明度 .55 降到 0，后 30% 不画
constexpr qreal kPulseOpacity = .55;
constexpr qreal kPulseGrowing = .7;
constexpr int kPulseMs = 1600;
constexpr int kTipDelayMs = 500;                      // canvas.json：悬停 0.5 秒后显示整句说明
constexpr int kTipGap = 6;
constexpr QColor kOk(0x1F, 0xB2, 0x6B);
constexpr QColor kWarn(0xD9, 0x8A, 0x00);
constexpr QColor kDanger(0xD9, 0x30, 0x36);

// StepSpinner（glass.css 的 .step-v .si、.spin、@keyframes spin）：圈 22×22，转着的那圈 20×20 摆在正中，线都是 2 px；
// 勾照设计稿 24×24 的路径缩到 13×13，线宽 2.6
constexpr int kStepMark = 22;
constexpr qreal kStepLine = 2;
constexpr qreal kSpinInset = 1;
constexpr int kSpinMs = 800;
constexpr qreal kCheckSide = 13;
constexpr qreal kCheckBox = 24;
constexpr qreal kCheckStroke = 2.6;
constexpr QColor kAccent(0x0A, 0x74, 0xDA);

// CodeInput（glass.css 的 .otp6）：每格 44×50，隔 8。6 位：核心只签发、只认 6 位动态码
constexpr int kCodeDigits = 6;
constexpr QSize kCodeBox{44, 50};
constexpr int kCodeGap = 8;

class SvgIconEngine final : public QIconEngine {
public:
    SvgIconEngine(const QByteArray &off, const QByteArray &on, const QByteArray &disabled)
        : off_(std::make_shared<QSvgRenderer>(off)), on_(on.isEmpty() ? off_ : std::make_shared<QSvgRenderer>(on)),
          disabled_(disabled.isEmpty() ? nullptr : std::make_shared<QSvgRenderer>(disabled)) {}

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QSvgRenderer *renderer = (state == QIcon::On ? on_ : off_).get();
        if (mode == QIcon::Disabled && disabled_) renderer = disabled_.get();
        else if (mode == QIcon::Disabled) painter->setOpacity(painter->opacity() * .45);
        renderer->render(painter, QRectF(rect));
        painter->restore();
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        return scaledPixmap(size, mode, state, 1);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        QPixmap image(size * scale);
        image.setDevicePixelRatio(scale);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        paint(&painter, QRect(QPoint(0, 0), size), mode, state);
        return image;
    }

    QIconEngine *clone() const override { return new SvgIconEngine(*this); }
    QString key() const override { return QStringLiteral("ashdesk-svg"); }

private:
    std::shared_ptr<QSvgRenderer> off_;
    std::shared_ptr<QSvgRenderer> on_;
    std::shared_ptr<QSvgRenderer> disabled_;
};

QByteArray strokeSvg(const char *body, const QColor &color) {
    return QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><g fill=\"none\" "
                          "stroke=\"%1\" stroke-opacity=\"%2\" stroke-width=\"1.75\" stroke-linecap=\"round\" "
                          "stroke-linejoin=\"round\">%3</g></svg>")
        .arg(color.name(), QString::number(color.alphaF()), QLatin1String(body))
        .toUtf8();
}

} // namespace

FlowLayout::FlowLayout(int spacing) {
    setContentsMargins(0, 0, 0, 0);
    setSpacing(spacing);
}

FlowLayout::~FlowLayout() { qDeleteAll(items_); }

void FlowLayout::setSingleColumn(bool single) {
    if (singleColumn_ == single) return;
    singleColumn_ = single;
    invalidate();
}

void FlowLayout::addItem(QLayoutItem *item) { items_.append(item); }
int FlowLayout::count() const { return int(items_.size()); }
QLayoutItem *FlowLayout::itemAt(int index) const { return items_.value(index); }
QLayoutItem *FlowLayout::takeAt(int index) { return index >= 0 && index < items_.size() ? items_.takeAt(index) : nullptr; }
bool FlowLayout::hasHeightForWidth() const { return true; }
int FlowLayout::heightForWidth(int width) const { return arrange(QRect(0, 0, width, 0), false); }
QSize FlowLayout::sizeHint() const { return minimumSize(); }

QSize FlowLayout::minimumSize() const {
    QSize size;
    for (const QLayoutItem *item : items_) size = size.expandedTo(item->minimumSize());
    const QMargins m = contentsMargins();
    return size + QSize(m.left() + m.right(), m.top() + m.bottom());
}

void FlowLayout::setGeometry(const QRect &rect) {
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

int FlowLayout::arrange(const QRect &rect, bool apply) const {
    const QMargins m = contentsMargins();
    const QRect area = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
    int x = area.x();
    int y = area.y();
    int rowHeight = 0;
    for (QLayoutItem *item : items_) {
        if (item->isEmpty()) continue;
        const QSize size = item->sizeHint();
        if (singleColumn_) {
            const QSize rowSize(std::max(0, area.width()), size.height());
            if (apply) item->setGeometry(QRect(QPoint(area.x(), y), rowSize));
            y += size.height() + spacing();
            continue;
        }
        if (x > area.x() && x + size.width() > area.x() + area.width()) {
            x = area.x();
            y += rowHeight + spacing();
            rowHeight = 0;
        }
        if (apply) item->setGeometry(QRect(QPoint(x, y), size));
        x += size.width() + spacing();
        rowHeight = std::max(rowHeight, size.height());
    }
    if (singleColumn_) {
        return y > area.y() ? (y - spacing() - rect.y() + m.bottom()) : (m.top() + m.bottom());
    }
    return y + rowHeight - rect.y() + m.bottom();
}

void setReduceMotion(bool reduce) {
    static const auto initial = [] {
        std::array<bool, std::size(kEffects)> enabled{};
        for (size_t i = 0; i < enabled.size(); ++i) enabled[i] = QApplication::isEffectEnabled(kEffects[i]);
        return enabled;
    }();
    if (reduce == reducingMotion) return;
    reducingMotion = reduce;
    for (size_t i = 0; i < initial.size(); ++i) QApplication::setEffectEnabled(kEffects[i], !reduce && initial[i]);
}

bool reduceMotion() { return reducingMotion; }

ToggleSwitch::ToggleSwitch(const QString &text, QWidget *parent)
    : QCheckBox(text, parent), motion_(new QVariantAnimation(this)) {
    motion_->setDuration(140);
    motion_->setEasingCurve(QEasingCurve::OutCubic);
    connect(motion_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        position_ = value.toReal();
        update();
    });
    connect(this, &QCheckBox::toggled, this, [this](bool on) {
        const qreal from = drawnAt(!on);   // 改之前画着的地方
        motion_->stop();
        if (!isVisible() || reduceMotion()) {
            update();
            return;
        }
        motion_->setStartValue(from);
        motion_->setEndValue(on ? 1.0 : 0.0);
        motion_->start();
    });
}

void ToggleSwitch::snap() {
    motion_->stop();
    update();
}

bool ToggleSwitch::animating() const { return motion_->state() == QAbstractAnimation::Running; }

qreal ToggleSwitch::knobPosition() const { return drawnAt(isChecked()); }

qreal ToggleSwitch::drawnAt(bool checked) const {
    const qreal target = checked ? 1.0 : 0.0;
    return animating() && motion_->endValue().toReal() == target ? position_ : target;
}

QSize ToggleSwitch::sizeHint() const {
    const QFontMetrics metrics = fontMetrics();
    const int label = text().isEmpty() ? 0 : metrics.horizontalAdvance(text()) + int(kGap);
    return {label + int(kTrackWidth + 2 * kRingInset), std::max(32, metrics.height() + 8)};
}

bool ToggleSwitch::hitButton(const QPoint &position) const { return rect().contains(position); }

QRectF ToggleSwitch::track() const {
    return {width() - kRingInset - kTrackWidth, (height() - kTrackHeight) / 2, kTrackWidth, kTrackHeight};
}

void ToggleSwitch::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) painter.setOpacity(.5);
    const QRectF bar = track();
    const QPalette colors = palette();
    const QRectF label(0, 0, bar.left() - kGap, height());
    painter.setPen(colors.color(QPalette::WindowText));
    painter.drawText(label, Qt::AlignLeft | Qt::AlignVCenter,
                     fontMetrics().elidedText(text(), Qt::ElideRight, int(label.width())));

    QColor off = colors.color(QPalette::WindowText);
    off.setAlphaF(.26f);
    const QColor on = colors.color(QPalette::Highlight);
    const qreal knobAt = knobPosition();
    const float amount = float(knobAt);
    const auto mix = [amount](float from, float to) { return from + (to - from) * amount; };
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor::fromRgbF(mix(off.redF(), on.redF()), mix(off.greenF(), on.greenF()),
                                      mix(off.blueF(), on.blueF()), mix(off.alphaF(), on.alphaF())));
    painter.drawRoundedRect(bar, kTrackHeight / 2, kTrackHeight / 2);
    const QPointF knob(bar.left() + kTrackHeight / 2 + knobAt * (kTrackWidth - kTrackHeight), bar.center().y());
    painter.setBrush(QColor(0, 0, 0, 56));
    painter.drawEllipse(knob + QPointF(0, 1), kKnob / 2 + .5, kKnob / 2 + .5);
    painter.setBrush(Qt::white);
    painter.drawEllipse(knob, kKnob / 2, kKnob / 2);

    if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
        painter.setOpacity(1);
        painter.setPen(QPen(on, 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(bar.adjusted(-2, -2, 2, 2), kTrackHeight / 2 + 2, kTrackHeight / 2 + 2);
    }
}

NavButton::NavButton(const QString &text, const QString &symbol, Shape shape, QWidget *parent)
    : QPushButton(text, parent), symbol_(symbol), shape_(shape) {
    setCheckable(true);
    setFocusPolicy(Qt::TabFocus);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover);
    if (shape == Shape::Rail) {
        setFixedSize(kRailButton);
    } else {
        setFixedHeight(kSectionHeight);
    }
}

void NavButton::setColors(const Colors &colors) {
    colors_ = colors;
    icon_ = lineIcon(symbol_, colors.text, colors.selectedText);
    hoverIcon_ = lineIcon(symbol_, colors.hoverText);
    update();
}

void NavButton::setCompact(bool compact) {
    if (compact_ == compact) return;
    compact_ = compact;
    if (shape_ == Shape::Section) {
        setFixedHeight(compact_ ? kSectionCompactHeight : kSectionHeight);
        updateGeometry();
        update();
    }
}

void NavButton::setAvatarInitial(const QString &initial) {
    const QString clean = initial.trimmed().left(1).toUpper();
    if (avatarInitial_ == clean) return;
    avatarInitial_ = clean;
    update();
}

// 样式表给所有控件定了字号，setFont 会被它盖掉：画字时自己定
QFont NavButton::labelFont() const {
    QFont label = font();
    label.setPixelSize(shape_ == Shape::Rail ? kRailTextPixels : kSectionTextPixels);
    label.setWeight(QFont::Medium);
    return label;
}

QSize NavButton::sizeHint() const {
    if (shape_ == Shape::Rail) {
        return kRailButton;
    }
    const int pad = compact_ ? kSectionCompactPadding : kSectionPadding;
    const int iconExt = compact_ ? kSectionCompactIcon : kSectionIcon;
    const int gap = compact_ ? kSectionCompactGap : kSectionGap;
    const int height = compact_ ? kSectionCompactHeight : kSectionHeight;
    const int label = QFontMetrics(labelFont()).horizontalAdvance(text());
    return {pad + iconExt + gap + label + pad, height};
}

QSize NavButton::minimumSizeHint() const { return sizeHint(); }

void NavButton::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const bool rail = shape_ == Shape::Rail;
    const qreal radius = rail ? kRailRadius : kSectionRadius;
    const bool selected = isChecked();
    const bool hovered = !selected && underMouse();
    if (selected) {
        painter.setPen(colors_.selectedRim.alpha() > 0 ? QPen(colors_.selectedRim, 1) : QPen(Qt::NoPen));
        painter.setBrush(colors_.selectedFill);
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
    }
    const int pad = compact_ ? kSectionCompactPadding : kSectionPadding;
    const int iconExt = compact_ ? kSectionCompactIcon : kSectionIcon;
    const int gap = compact_ ? kSectionCompactGap : kSectionGap;
    const QRect glyph = rail ? QRect((width() - kRailIcon) / 2, kRailIconTop, kRailIcon, kRailIcon)
                             : QRect(pad, (height() - iconExt) / 2, iconExt, iconExt);
    if (rail && !avatarInitial_.isEmpty()) {
        constexpr int kAvatarSize = 24;
        const QRect avatarRect((width() - kAvatarSize) / 2, kRailIconTop + (kRailIcon - kAvatarSize) / 2,
                               kAvatarSize, kAvatarSize);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(QStringLiteral("#0A74DA")));
        painter.drawEllipse(avatarRect);
        QFont avFont = font();
        avFont.setPixelSize(12);
        avFont.setWeight(QFont::DemiBold);
        painter.setFont(avFont);
        painter.setPen(Qt::white);
        painter.drawText(avatarRect, Qt::AlignCenter, avatarInitial_);
    } else {
        (hovered ? hoverIcon_ : icon_)
            .paint(&painter, glyph, Qt::AlignCenter, QIcon::Normal, selected ? QIcon::On : QIcon::Off);
    }
    const int textLeft = glyph.right() + 1 + gap;
    const QRect area = rail ? QRect(2, kRailTextTop, width() - 4, kRailTextHeight)
                            : QRect(textLeft, 0, width() - textLeft - pad, height());
    painter.setFont(labelFont());
    painter.setPen(selected ? colors_.selectedText : hovered ? colors_.hoverText : colors_.text);
    painter.drawText(area, int((rail ? Qt::AlignHCenter : Qt::AlignLeft) | Qt::AlignVCenter),
                     painter.fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
    if (property("focusVisible").toBool()) {
        painter.setPen(QPen(colors_.ring, 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), radius - 1, radius - 1);
    }
}

RailStatus::RailStatus(QWidget *parent) : QWidget(parent), pulse_(new QVariantAnimation(this)) {
    setObjectName("railStatus");
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    pulse_->setStartValue(0.0);
    pulse_->setEndValue(1.0);
    pulse_->setDuration(kPulseMs);
    pulse_->setLoopCount(-1);
    const QRect pulseArea = QRectF((kStatusWidth - kDot) / 2.0, kDotTop, kDot, kDot)
                                .adjusted(-kPulseReach, -kPulseReach, kPulseReach, kPulseReach)
                                .toAlignedRect();
    connect(pulse_, &QVariantAnimation::valueChanged, this, [this, pulseArea] { update(pulseArea); });
    tip_.setSingleShot(true);
    tip_.setInterval(kTipDelayMs);
    connect(&tip_, &QTimer::timeout, this,
            [this] { QToolTip::showText(mapToGlobal(QPoint(width() + kTipGap, kDotTop)), accessibleName(), this, rect()); });
    refresh();
}

void RailStatus::setState(State state) {
    if (state == state_) return;
    state_ = state;
    refresh();
}

void RailStatus::refresh() {
    // 照设计稿文案表（CopyTable.dc.html 的 DS-01）；ReadyLan 那句设计稿没有
    const auto [brief, sentence] = [this]() -> std::pair<QString, QString> {
        if (state_ == State::Ready) return {tr("就绪"), tr("已连上信令服务器，别人可以用设备代码连你")};
        if (state_ == State::ReadyLan) return {tr("就绪"), tr("主机运行中，只能按地址连接")};
        if (state_ == State::Offline) return {tr("未连上"), tr("没连上信令服务器，别人暂时用不了本机的设备代码")};
        if (state_ == State::Reconnecting) return {tr("重连中"), tr("正在重新连接信令服务器…")};
        if (state_ == State::Off) return {tr("已关闭"), tr("已关闭远程控制，别人连不进来")};
        if (state_ == State::Stopped) return {tr("已停止"), tr("主机没在运行，别人连不进来")};
        return {tr("服务运行"), tr("主机由系统服务运行，锁屏和重启后也能连")};
    }();
    text_ = brief;
    setAccessibleName(sentence);
    updateGeometry();
    update();
    syncAnimation();
}

void RailStatus::setMutedColor(const QColor &muted) {
    muted_ = muted;
    update();
}

void RailStatus::syncAnimation() {
    // 最小化时收到的隐藏是窗口系统发的，isVisible() 还是 true
    const bool run = state_ == State::Reconnecting && isVisible() && !window()->isMinimized() && !reduceMotion();
    if (run == animating()) return;
    if (run) {
        pulse_->start();
    } else {
        pulse_->stop();
        update();
    }
}

bool RailStatus::animating() const { return pulse_->state() == QAbstractAnimation::Running; }

// 样式表给所有控件定了字号，setFont 会被它盖掉：画字时自己定
QFont RailStatus::textFont() const {
    QFont label = font();
    label.setPixelSize(kStatusTextPixels);
    return label;
}

QSize RailStatus::sizeHint() const {
    const QRect lines =
        QFontMetrics(textFont()).boundingRect(QRect(0, 0, kStatusTextWidth, QWIDGETSIZE_MAX), kStatusTextFlags, text_);
    return {kStatusWidth, kStatusTextTop + lines.height() + kStatusBottom};
}

void RailStatus::enterEvent(QEnterEvent *event) {
    tip_.start();
    QWidget::enterEvent(event);
}

void RailStatus::leaveEvent(QEvent *event) {
    tip_.stop();
    QToolTip::hideText();
    QWidget::leaveEvent(event);
}

void RailStatus::showEvent(QShowEvent *event) {
    syncAnimation();
    QWidget::showEvent(event);
}

void RailStatus::hideEvent(QHideEvent *event) {
    tip_.stop();
    QToolTip::hideText();
    syncAnimation();
    QWidget::hideEvent(event);
}

void RailStatus::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF dot((width() - kDot) / 2.0, kDotTop, kDot, kDot);
    if (state_ == State::Off) {
        painter.setPen(QPen(muted_, kOffRing));
        painter.drawEllipse(dot.adjusted(kOffRing / 2, kOffRing / 2, -kOffRing / 2, -kOffRing / 2));
    } else {
        const QColor color = state_ == State::Reconnecting                           ? kWarn
                             : state_ == State::Offline || state_ == State::Stopped ? kDanger
                                                                                    : kOk;
        // 圆点外一圈：平时是淡淡的光晕，重连中换成往外扩、越扩越淡的一圈
        qreal reach = kHalo;
        qreal opacity = kHaloOpacity;
        if (state_ == State::Reconnecting) {
            const qreal growth = pulse_->currentValue().toReal() / kPulseGrowing;
            reach = animating() && growth < 1 ? kPulseReach * growth : 0;
            opacity = kPulseOpacity * (1 - growth);
        }
        painter.setPen(Qt::NoPen);
        if (reach > 0) {
            QColor ring = color;
            ring.setAlphaF(float(opacity));
            painter.setBrush(ring);
            painter.drawEllipse(dot.adjusted(-reach, -reach, reach, reach));
        }
        painter.setBrush(color);
        painter.drawEllipse(dot);
    }
    painter.setPen(muted_);
    painter.setFont(textFont());
    painter.drawText(QRect((width() - kStatusTextWidth) / 2, kStatusTextTop, kStatusTextWidth,
                           height() - kStatusTextTop - kStatusBottom),
                     kStatusTextFlags, text_);
}

StepSpinner::StepSpinner(QWidget *parent) : QWidget(parent), spin_(new QVariantAnimation(this)) {
    setFixedSize(kStepMark, kStepMark);
    spin_->setStartValue(0.0);
    spin_->setEndValue(360.0);
    spin_->setDuration(kSpinMs);
    spin_->setLoopCount(-1);
    connect(spin_, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

void StepSpinner::setState(State state) {
    if (state == state_) return;
    state_ = state;
    update();
    syncAnimation();
}

void StepSpinner::setLineColor(const QColor &line) {
    line_ = line;
    update();
}

void StepSpinner::syncAnimation() {
    const bool run = state_ == State::Active && isVisible() && !reduceMotion();
    if (run == animating()) return;
    if (run) {
        spin_->start();
    } else {
        spin_->stop();
        update();
    }
}

bool StepSpinner::animating() const { return spin_->state() == QAbstractAnimation::Running; }

void StepSpinner::showEvent(QShowEvent *event) {
    syncAnimation();
    QWidget::showEvent(event);
}

void StepSpinner::hideEvent(QHideEvent *event) {
    syncAnimation();
    QWidget::hideEvent(event);
}

void StepSpinner::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF box(0, 0, kStepMark, kStepMark);
    if (state_ == State::Done) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(kAccent);
        painter.drawEllipse(box);
        painter.translate((kStepMark - kCheckSide) / 2, (kStepMark - kCheckSide) / 2);
        painter.scale(kCheckSide / kCheckBox, kCheckSide / kCheckBox);
        painter.setPen(QPen(Qt::white, kCheckStroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        const QPointF check[] = {{5, 12.5}, {9.5, 17}, {19, 7.5}};
        painter.drawPolyline(check, 3);
        return;
    }
    const qreal inset = (state_ == State::Active ? kSpinInset : 0) + kStepLine / 2;
    const QRectF ring = box.adjusted(inset, inset, -inset, -inset);
    painter.setPen(QPen(line_, kStepLine));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(ring);
    if (state_ == State::Active) {
        // 弧是圈上面的四分之一（border-top），顺时针转
        const qreal turned = animating() ? spin_->currentValue().toReal() : 0;
        painter.setPen(QPen(kAccent, kStepLine, Qt::SolidLine, Qt::FlatCap));
        painter.drawArc(ring, qRound((45 - turned) * 16), 90 * 16);
    }
}

namespace {
constexpr int kDiagMark = 18;
constexpr qreal kDiagLine = 1.8;
constexpr qreal kDiagInset = 1.5;
} // namespace

DiagStatusIcon::DiagStatusIcon(QWidget *parent)
    : QWidget(parent), muted_(130, 140, 152), accent_(kAccent), ok_(kOk), bad_(kDanger), spin_(new QVariantAnimation(this)) {
    setFixedSize(kDiagMark, kDiagMark);
    spin_->setStartValue(0.0);
    spin_->setEndValue(360.0);
    spin_->setDuration(kSpinMs);
    spin_->setLoopCount(-1);
    connect(spin_, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

void DiagStatusIcon::setState(State state) {
    if (state == state_) return;
    state_ = state;
    update();
    syncAnimation();
}

void DiagStatusIcon::setColors(const QColor &muted, const QColor &accent, const QColor &ok, const QColor &bad) {
    muted_ = muted;
    accent_ = accent;
    ok_ = ok;
    bad_ = bad;
    update();
}

void DiagStatusIcon::syncAnimation() {
    const bool run = state_ == State::Pending && isVisible() && !reduceMotion();
    if (run == animating()) return;
    if (run) {
        spin_->start();
    } else {
        spin_->stop();
        update();
    }
}

bool DiagStatusIcon::animating() const { return spin_->state() == QAbstractAnimation::Running; }

void DiagStatusIcon::showEvent(QShowEvent *event) {
    syncAnimation();
    QWidget::showEvent(event);
}

void DiagStatusIcon::hideEvent(QHideEvent *event) {
    syncAnimation();
    QWidget::hideEvent(event);
}

void DiagStatusIcon::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF box(0, 0, kDiagMark, kDiagMark);
    if (state_ == State::Pending) {
        QColor track = muted_;
        track.setAlphaF(0.28f);
        const QRectF ring = box.adjusted(kDiagInset, kDiagInset, -kDiagInset, -kDiagInset);
        painter.setPen(QPen(track, kDiagLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(ring);
        const qreal turned = animating() ? spin_->currentValue().toReal() : 0;
        painter.setPen(QPen(accent_, kDiagLine, Qt::SolidLine, Qt::FlatCap));
        painter.drawArc(ring, qRound((45 - turned) * 16), 90 * 16);
        return;
    }
    if (state_ == State::Ok) {
        QColor fill = ok_;
        fill.setAlphaF(0.14f);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawEllipse(box.adjusted(0.5, 0.5, -0.5, -0.5));
        painter.setPen(QPen(ok_, kDiagLine, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        const QPointF check[] = {{5.0, 9.4}, {7.8, 12.2}, {13.2, 6.2}};
        painter.drawPolyline(check, 3);
        return;
    }
    if (state_ == State::Bad) {
        QColor fill = bad_;
        fill.setAlphaF(0.14f);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawEllipse(box.adjusted(0.5, 0.5, -0.5, -0.5));
        painter.setPen(QPen(bad_, kDiagLine, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(QPointF(6.0, 6.0), QPointF(12.0, 12.0));
        painter.drawLine(QPointF(12.0, 6.0), QPointF(6.0, 12.0));
        return;
    }
    // State::Off / State::Neutral：灰短横
    painter.setPen(QPen(muted_, kDiagLine, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(5.0, kDiagMark / 2.0), QPointF(kDiagMark - 5.0, kDiagMark / 2.0));
}

OtpSixInput::OtpSixInput(const QString &accessiblePrefix, QWidget *parent)
    : QWidget(parent), accessiblePrefix_(accessiblePrefix) {
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(kCodeGap);
    for (int i = 0; i < kCodeDigits; ++i) {
        auto *box = new QLineEdit;
        box->setObjectName(QStringLiteral("otpDigit%1").arg(i));
        box->setProperty("role", "digit");
        box->setAccessibleName(accessiblePrefix_.isEmpty() ? tr("第 %1 位").arg(i + 1)
                                                           : tr("%1第 %2 位").arg(accessiblePrefix_).arg(i + 1));
        box->setAlignment(Qt::AlignCenter);
        box->setFixedSize(kCodeBox);
        box->setInputMethodHints(Qt::ImhDigitsOnly);
        box->installEventFilter(this);
        // 粘贴、拖进来、输入法上屏不经过按键：照这一格现在的字重填，够 6 位的从第一格填起
        connect(box, &QLineEdit::textEdited, this, [this, i](const QString &text) {
            const QString digits = asciiDigits(text);
            if (digits.size() >= boxes_.size()) {
                fill(0, digits.left(boxes_.size()));
            } else if (!digits.isEmpty()) {
                fill(i, digits);
            } else {
                boxes_[i]->clear();
                changed();
            }
        });
        connect(box, &QLineEdit::returnPressed, this, &OtpSixInput::returnPressed);
        row->addWidget(box);
        boxes_.append(box);
    }
    row->addStretch();
    setFocusProxy(boxes_.constFirst());
}

void OtpSixInput::setAccessiblePrefix(const QString &prefix) {
    accessiblePrefix_ = prefix;
    for (int i = 0; i < boxes_.size(); ++i) {
        boxes_[i]->setAccessibleName(accessiblePrefix_.isEmpty() ? tr("第 %1 位").arg(i + 1)
                                                                 : tr("%1第 %2 位").arg(accessiblePrefix_).arg(i + 1));
    }
}

QString OtpSixInput::code() const {
    QString code;
    for (const QLineEdit *box : boxes_) code += box->text();
    return code.size() == boxes_.size() ? code : QString();
}

void OtpSixInput::clear() {
    // setText 连撤销记录一起清掉，clear 会留着
    for (QLineEdit *box : std::as_const(boxes_)) box->setText({});
    setInvalid(false);
}

void OtpSixInput::setInvalid(bool invalid) {
    for (QLineEdit *box : std::as_const(boxes_)) {
        if (box->property("invalid").toBool() == invalid) continue;
        box->setProperty("invalid", invalid);
        box->style()->unpolish(box);
        box->style()->polish(box);
    }
}

void OtpSixInput::fill(qsizetype from, const QString &digits) {
    const qsizetype count = std::min(digits.size(), boxes_.size() - from);
    for (qsizetype i = 0; i < count; ++i) boxes_[from + i]->setText(digits.at(i));
    step(std::min(from + count, boxes_.size() - 1));
    changed();
}

void OtpSixInput::step(qsizetype to) {
    boxes_[to]->setFocus(Qt::OtherFocusReason);
    boxes_[to]->selectAll();
}

void OtpSixInput::changed() {
    setInvalid(false);
    emit edited();
}

bool OtpSixInput::eventFilter(QObject *watched, QEvent *event) {
    auto *box = qobject_cast<QLineEdit *>(watched);
    const qsizetype at = boxes_.indexOf(box);
    if (at < 0) return QWidget::eventFilter(watched, event);
    if (event->type() == QEvent::FocusIn || event->type() == QEvent::MouseButtonRelease) {
        // 鼠标点进来时，光标落在点的地方、选中被清掉：等这一下处理完再全选
        QTimer::singleShot(0, box, &QLineEdit::selectAll);
        return false;
    }
    if (event->type() != QEvent::KeyPress) return false;
    const auto *key = static_cast<QKeyEvent *>(event);
    if (key->key() == Qt::Key_Backspace) {
        if (box->text().isEmpty() && at > 0) {
            boxes_[at - 1]->clear();
            step(at - 1);
        } else {
            box->clear();
        }
        changed();
        return true;
    }
    if (key->key() == Qt::Key_Left || key->key() == Qt::Key_Right) {
        step(std::clamp<qsizetype>(key->key() == Qt::Key_Left ? at - 1 : at + 1, 0, boxes_.size() - 1));
        return true;
    }
    // 留在这一格里只挪光标的话，再粘贴会连着格里原来那一位一起填
    if (key->key() == Qt::Key_Home || key->key() == Qt::Key_End) {
        step(key->key() == Qt::Key_Home ? 0 : boxes_.size() - 1);
        return true;
    }
    // 粘贴、全选这些快捷键照常
    if (key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
    const QString digits = asciiDigits(key->text());
    if (!digits.isEmpty()) {
        fill(at, digits);
        return true;
    }
    // 别的看得见的字符不收；Tab、回车、Esc 照常往下传
    return !key->text().isEmpty() && key->text().front().isPrint();
}

CountdownRingWidget::CountdownRingWidget(QWidget *parent) : QWidget(parent) {
    setFixedSize(36, 36);
    setCountdown(0, 600);
}

void CountdownRingWidget::setCountdown(int remainingSec, int totalSec) {
    remaining_ = std::max(0, remainingSec);
    total_ = std::max(1, totalSec);
    const int mins = remaining_ / 60;
    const int secs = remaining_ % 60;
    setAccessibleName(tr("剩余时间 %1").arg(timeText()));
    setAccessibleDescription(tr("%1 分 %2 秒后换新码").arg(mins).arg(secs));
    update();
}

void CountdownRingWidget::setColors(const QColor &trackColor, const QColor &arcColor, const QColor &textColor) {
    trackColor_ = trackColor;
    arcColor_ = arcColor;
    textColor_ = textColor;
    update();
}

QString CountdownRingWidget::timeText() const {
    const int mins = remaining_ / 60;
    const int secs = remaining_ % 60;
    return QStringLiteral("%1:%2").arg(mins).arg(secs, 2, 10, QLatin1Char('0'));
}

void CountdownRingWidget::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRectF ringRect(2.5, 2.5, width() - 5.0, height() - 5.0);
    QPen trackPen(trackColor_, 2.5, Qt::SolidLine, Qt::RoundCap);
    painter.setPen(trackPen);
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(ringRect);

    const double ratio = std::clamp(static_cast<double>(remaining_) / static_cast<double>(total_), 0.0, 1.0);
    if (ratio > 0.0) {
        QPen arcPen(arcColor_, 2.5, Qt::SolidLine, Qt::RoundCap);
        painter.setPen(arcPen);
        const int span = -static_cast<int>(std::lround(ratio * 360.0 * 16.0));
        painter.drawArc(ringRect, 90 * 16, span);
    }

    QFont font = painter.font();
    font.setPixelSize(10);
    font.setWeight(QFont::DemiBold);
    painter.setFont(font);
    painter.setPen(textColor_);
    painter.drawText(rect(), Qt::AlignCenter, timeText());
}

IconView::IconView(int extent, QWidget *parent) : QWidget(parent), extent_(extent) {
    setFixedSize(extent, extent);
}

void IconView::setIcon(const QIcon &icon) {
    icon_ = icon;
    update();
}

void IconView::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    icon_.paint(&painter, QRect((width() - extent_) / 2, (height() - extent_) / 2, extent_, extent_));
}

QIcon lineIcon(const QString &name, const QColor &color, const QColor &checked, const QColor &disabled) {
    const auto symbol = std::find_if(std::begin(kSymbols), std::end(kSymbols),
                                     [&](const Symbol &candidate) { return name == QLatin1String(candidate.name); });
    if (symbol == std::end(kSymbols)) return {};
    const auto variant = [symbol](const QColor &tint) {
        return tint.isValid() ? strokeSvg(symbol->body, tint) : QByteArray();
    };
    return QIcon(new SvgIconEngine(strokeSvg(symbol->body, color), variant(checked), variant(disabled)));
}

QIcon brandIcon(bool dark) {
    const QString svg = QStringLiteral(
        R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><defs><linearGradient id="silver" x1="0" y1="1" x2=".55" y2="0"><stop offset="0" stop-color="%1"/><stop offset=".6" stop-color="%2"/><stop offset="1" stop-color="%3"/></linearGradient></defs><path d="M2.5 29 13 3h6.2L8.8 29Z" fill="url(#silver)"/><path d="M19.2 3 29.5 29h-6.3L16.1 10.7Z" fill="%4"/><path d="M7.6 19.4H25.4l-1.7 4.2H5.9Z" fill="#0A9BFF"/></svg>)svg");
    const QString filled = dark ? svg.arg("#8A949F", "#CDD4DC", "#FFFFFF", "#55626F")
                                : svg.arg("#6E7884", "#B5BEC8", "#EEF1F4", "#2B3440");
    return QIcon(new SvgIconEngine(filled.toUtf8(), {}, {}));
}

PermissionPresetPicker::PermissionPresetPicker(int columns, uint8_t fallbackCustomMask, QWidget *parent)
    : QWidget(parent),
      columns_(std::max(1, columns)),
      fallbackCustomMask_((fallbackCustomMask != kPermViewOnly && fallbackCustomMask != kPermAll) ? fallbackCustomMask
                                                                                                : kPermDefaultNewDevice),
      lastCustomMask_(fallbackCustomMask_) {
    const int cols = columns_;
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    auto *segFrame = new QFrame;
    segFrame->setObjectName(QStringLiteral("permPresets"));
    segFrame->setProperty("role", QStringLiteral("segmented"));
    segFrame->setAccessibleName(QCoreApplication::translate("ashdesk", "预设"));
    auto *segLayout = new QHBoxLayout(segFrame);
    segLayout->setContentsMargins(3, 3, 3, 3);
    segLayout->setSpacing(2);
    auto *group = new QButtonGroup(segFrame);

    auto addPreset = [&](const QString &text, const char *name) {
        auto *btn = new QPushButton(text);
        btn->setObjectName(QLatin1String(name));
        btn->setCheckable(true);
        btn->setFocusPolicy(Qt::TabFocus);
        btn->setCursor(Qt::PointingHandCursor);
        group->addButton(btn);
        segLayout->addWidget(btn, 1);
        return btn;
    };
    presetFull_ = addPreset(QCoreApplication::translate("ashdesk", "完全访问"), "presetFull");
    presetView_ = addPreset(QCoreApplication::translate("ashdesk", "仅看画面"), "presetView");
    presetCustom_ = addPreset(QCoreApplication::translate("ashdesk", "自定义"), "presetCustom");
    root->addWidget(segFrame);

    connect(presetFull_, &QPushButton::clicked, this, [this] { applyMask(kPermAll, false); });
    connect(presetView_, &QPushButton::clicked, this, [this] { applyMask(kPermViewOnly, false); });
    connect(presetCustom_, &QPushButton::clicked, this, [this] { applyMask(lastCustomMask_, false); });

    grid_ = new QGridLayout;
    grid_->setContentsMargins(0, 0, 0, 0);
    grid_->setHorizontalSpacing(12);
    grid_->setVerticalSpacing(8);
    const auto &items = permissionItems();
    for (int i = 0; i < kPermissionCount; ++i) {
        const PermissionItem &item = items[size_t(i)];
        auto *box = new QCheckBox(QCoreApplication::translate("ashdesk", item.label));
        box->setObjectName(QStringLiteral("permCheck-") + QLatin1String(item.key));
        box->setProperty("permission", QLatin1String(item.key));
        box->setMinimumHeight(32);
        grid_->addWidget(box, i / cols, i % cols);
        checks_[size_t(i)] = box;
        connect(box, &QCheckBox::toggled, this, [this] {
            uint8_t next = kPermViewOnly;
            const auto &list = permissionItems();
            for (size_t j = 0; j < checks_.size(); ++j) {
                if (checks_[j]->isChecked()) next = static_cast<uint8_t>(next | list[j].bit);
            }
            applyMask(next, true);
        });
    }
    root->addLayout(grid_);
    setPermissions(kPermViewOnly);
}

void PermissionPresetPicker::setColumns(int columns) {
    const int cols = std::max(1, columns);
    if (columns_ == cols || !grid_) return;
    columns_ = cols;
    for (int i = 0; i < kPermissionCount; ++i) {
        if (checks_[size_t(i)]) {
            grid_->removeWidget(checks_[size_t(i)]);
            grid_->addWidget(checks_[size_t(i)], i / cols, i % cols);
        }
    }
    grid_->invalidate();
    updateGeometry();
}

void PermissionPresetPicker::setPermissions(uint8_t mask) {
    mask_ = mask;
    lastCustomMask_ = (mask != kPermViewOnly && mask != kPermAll) ? mask : fallbackCustomMask_;
    syncUi();
}

void PermissionPresetPicker::applyMask(uint8_t mask, bool updateCustomMemory) {
    const uint8_t previous = mask_;
    mask_ = mask;
    if (updateCustomMemory && mask != kPermViewOnly && mask != kPermAll) {
        lastCustomMask_ = mask;
    }
    syncUi();
    if (mask_ != previous) {
        emit permissionsChanged(mask_);
    }
}

void PermissionPresetPicker::syncUi() {
    const QSignalBlocker blockFull(presetFull_);
    const QSignalBlocker blockView(presetView_);
    const QSignalBlocker blockCustom(presetCustom_);
    const PermPreset preset = permPresetOf(mask_);
    presetFull_->setChecked(preset == PermPreset::Full);
    presetView_->setChecked(preset == PermPreset::ViewOnly);
    presetCustom_->setChecked(preset == PermPreset::Custom);
    const auto &items = permissionItems();
    for (size_t i = 0; i < checks_.size(); ++i) {
        const QSignalBlocker blockCheck(checks_[i]);
        checks_[i]->setChecked((mask_ & items[i].bit) != 0);
    }
}

namespace {

QString normalizeCaptureModifiers(Qt::KeyboardModifiers mods, ShortcutPlatform platform) {
    QString out;
    if (platform == ShortcutPlatform::Mac) {
        if (mods.testFlag(Qt::MetaModifier)) out += u'C';
        if (mods.testFlag(Qt::AltModifier)) out += u'A';
        if (mods.testFlag(Qt::ShiftModifier)) out += u'S';
        if (mods.testFlag(Qt::ControlModifier)) out += u'M';
    } else {
        if (mods.testFlag(Qt::ControlModifier)) out += u'C';
        if (mods.testFlag(Qt::AltModifier)) out += u'A';
        if (mods.testFlag(Qt::ShiftModifier)) out += u'S';
        if (mods.testFlag(Qt::MetaModifier)) out += u'M';
    }
    return out;
}

bool captureHasRequiredModifier(const QString &mods, ShortcutPlatform platform) {
    return platform == ShortcutPlatform::Mac
               ? (mods.contains(u'C') || mods.contains(u'A') || mods.contains(u'M'))
               : (mods.contains(u'C') || mods.contains(u'A'));
}

bool isModifierQtKey(int key) {
    return key == Qt::Key_Control || key == Qt::Key_Alt || key == Qt::Key_AltGr ||
           key == Qt::Key_Shift || key == Qt::Key_Meta || key == Qt::Key_Super_L || key == Qt::Key_Super_R;
}

QString detectSingleRightModifier(const QKeyEvent *event, ShortcutPlatform platform) {
    const quint32 vk = event->nativeVirtualKey();
    if (platform == ShortcutPlatform::Mac) {
        if (vk == 0x3Eu) return QStringLiteral("RCTRL");
        if (vk == 0x3Du) return QStringLiteral("RALT");
        if (vk == 0x3Cu) return QStringLiteral("RSHIFT");
        if (vk == 0x36u) return QStringLiteral("RMETA");
        if (vk == 0u) {
            const quint32 nm = event->nativeModifiers();
            if (nm & 0x00002000u) return QStringLiteral("RCTRL");
            if (nm & 0x00000040u) return QStringLiteral("RALT");
            if (nm & 0x00000004u) return QStringLiteral("RSHIFT");
            if (nm & 0x00000010u) return QStringLiteral("RMETA");
        }
        return {};
    }
    if (vk == 0xA3u) return QStringLiteral("RCTRL");
    if (vk == 0xA5u || event->nativeScanCode() == 0x021Du) return QStringLiteral("RALT");
    if (vk == 0xA1u) return QStringLiteral("RSHIFT");
    if (vk == 0x5Cu) return QStringLiteral("RMETA");
    return {};
}

QString macKeyFromNativeVk(quint32 vk) {
    switch (vk) {
    case 0x00: return QStringLiteral("A");
    case 0x0B: return QStringLiteral("B");
    case 0x08: return QStringLiteral("C");
    case 0x02: return QStringLiteral("D");
    case 0x0E: return QStringLiteral("E");
    case 0x03: return QStringLiteral("F");
    case 0x05: return QStringLiteral("G");
    case 0x04: return QStringLiteral("H");
    case 0x22: return QStringLiteral("I");
    case 0x26: return QStringLiteral("J");
    case 0x28: return QStringLiteral("K");
    case 0x25: return QStringLiteral("L");
    case 0x2E: return QStringLiteral("M");
    case 0x2D: return QStringLiteral("N");
    case 0x1F: return QStringLiteral("O");
    case 0x23: return QStringLiteral("P");
    case 0x0C: return QStringLiteral("Q");
    case 0x0F: return QStringLiteral("R");
    case 0x01: return QStringLiteral("S");
    case 0x11: return QStringLiteral("T");
    case 0x20: return QStringLiteral("U");
    case 0x09: return QStringLiteral("V");
    case 0x0D: return QStringLiteral("W");
    case 0x07: return QStringLiteral("X");
    case 0x10: return QStringLiteral("Y");
    case 0x06: return QStringLiteral("Z");
    case 0x1D: return QStringLiteral("0");
    case 0x12: return QStringLiteral("1");
    case 0x13: return QStringLiteral("2");
    case 0x14: return QStringLiteral("3");
    case 0x15: return QStringLiteral("4");
    case 0x17: return QStringLiteral("5");
    case 0x16: return QStringLiteral("6");
    case 0x1A: return QStringLiteral("7");
    case 0x1C: return QStringLiteral("8");
    case 0x19: return QStringLiteral("9");
    case 0x1B: return QStringLiteral("MINUS");
    case 0x18: return QStringLiteral("EQUAL");
    case 0x21: return QStringLiteral("LBRACKET");
    case 0x1E: return QStringLiteral("RBRACKET");
    case 0x2A: return QStringLiteral("BACKSLASH");
    case 0x29: return QStringLiteral("SEMICOLON");
    case 0x27: return QStringLiteral("QUOTE");
    case 0x2B: return QStringLiteral("COMMA");
    case 0x2F: return QStringLiteral("PERIOD");
    case 0x2C: return QStringLiteral("SLASH");
    case 0x32: return QStringLiteral("GRAVE");
    default: return {};
    }
}

QString normalizeCaptureKey(const QKeyEvent *event, ShortcutPlatform platform) {
    const int k = event->key();
    if (k >= Qt::Key_A && k <= Qt::Key_Z) return QString(QChar(u'A' + (k - Qt::Key_A)));
    if (k >= Qt::Key_0 && k <= Qt::Key_9) return QString(QChar(u'0' + (k - Qt::Key_0)));
    if (k >= Qt::Key_F1 && k <= Qt::Key_F24) return QStringLiteral("F%1").arg(k - Qt::Key_F1 + 1);
    switch (k) {
    case Qt::Key_Escape: return QStringLiteral("ESC");
    case Qt::Key_Return:
    case Qt::Key_Enter: return QStringLiteral("ENTER");
    case Qt::Key_Space: return QStringLiteral("SPACE");
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return QStringLiteral("TAB");
    case Qt::Key_Backspace: return QStringLiteral("BACKSPACE");
    case Qt::Key_Insert: return QStringLiteral("INS");
    case Qt::Key_Delete: return QStringLiteral("DEL");
    case Qt::Key_Home: return QStringLiteral("HOME");
    case Qt::Key_End: return QStringLiteral("END");
    case Qt::Key_PageUp: return QStringLiteral("PGUP");
    case Qt::Key_PageDown: return QStringLiteral("PGDN");
    case Qt::Key_Up: return QStringLiteral("UP");
    case Qt::Key_Down: return QStringLiteral("DOWN");
    case Qt::Key_Left: return QStringLiteral("LEFT");
    case Qt::Key_Right: return QStringLiteral("RIGHT");
    case Qt::Key_Minus:
    case Qt::Key_Underscore: return QStringLiteral("MINUS");
    case Qt::Key_Equal:
    case Qt::Key_Plus: return QStringLiteral("EQUAL");
    case Qt::Key_BracketLeft:
    case Qt::Key_BraceLeft: return QStringLiteral("LBRACKET");
    case Qt::Key_BracketRight:
    case Qt::Key_BraceRight: return QStringLiteral("RBRACKET");
    case Qt::Key_Backslash:
    case Qt::Key_Bar: return QStringLiteral("BACKSLASH");
    case Qt::Key_Semicolon:
    case Qt::Key_Colon: return QStringLiteral("SEMICOLON");
    case Qt::Key_Apostrophe:
    case Qt::Key_QuoteDbl: return QStringLiteral("QUOTE");
    case Qt::Key_Comma:
    case Qt::Key_Less: return QStringLiteral("COMMA");
    case Qt::Key_Period:
    case Qt::Key_Greater: return QStringLiteral("PERIOD");
    case Qt::Key_Slash:
    case Qt::Key_Question: return QStringLiteral("SLASH");
    case Qt::Key_QuoteLeft:
    case Qt::Key_AsciiTilde: return QStringLiteral("GRAVE");
    case Qt::Key_Exclam: return QStringLiteral("1");
    case Qt::Key_At: return QStringLiteral("2");
    case Qt::Key_NumberSign: return QStringLiteral("3");
    case Qt::Key_Dollar: return QStringLiteral("4");
    case Qt::Key_Percent: return QStringLiteral("5");
    case Qt::Key_AsciiCircum: return QStringLiteral("6");
    case Qt::Key_Ampersand: return QStringLiteral("7");
    case Qt::Key_Asterisk: return QStringLiteral("8");
    case Qt::Key_ParenLeft: return QStringLiteral("9");
    case Qt::Key_ParenRight: return QStringLiteral("0");
    default: break;
    }
    if (platform == ShortcutPlatform::Mac && event->nativeVirtualKey() != 0) {
        return macKeyFromNativeVk(event->nativeVirtualKey());
    }
    return {};
}

} // namespace

ShortcutCaptureButton::ShortcutCaptureButton(ShortcutKind kind, ShortcutPlatform platform, QWidget *parent)
    : QPushButton(parent), kind_(kind), platform_(platform) {
    setProperty("role", QStringLiteral("keyBtn"));
    setFocusPolicy(Qt::TabFocus);
    setCursor(Qt::PointingHandCursor);
    setMinimumWidth(150);
    setMinimumHeight(30);
    connect(this, &QPushButton::clicked, this, [this] {
        if (capturing_) {
            cancelCapture();
        } else {
            startCapture();
        }
    });
}

void ShortcutCaptureButton::setBinding(const QString &spec, const QString &displayText) {
    spec_ = spec;
    displayText_ = displayText;
    if (!capturing_) {
        updateVisualState();
    }
}

void ShortcutCaptureButton::cancelCapture() {
    if (!capturing_) return;
    finishCapture();
    emit canceled();
}

void ShortcutCaptureButton::startCapture() {
    capturing_ = true;
    pendingRightMod_.clear();
    otherKeyPressed_ = false;
    updateVisualState();
    setFocus(Qt::OtherFocusReason);
    emit captureStarted();
}

void ShortcutCaptureButton::finishCapture() {
    capturing_ = false;
    pendingRightMod_.clear();
    otherKeyPressed_ = false;
    updateVisualState();
}

void ShortcutCaptureButton::updateVisualState() {
    if (capturing_) {
        const QString prompt =
            kind_ == ShortcutKind::Digits        ? QCoreApplication::translate("ashdesk", "按下新的修饰键，数字不变")
            : kind_ == ShortcutKind::Wheel       ? QCoreApplication::translate("ashdesk", "按住修饰键，滚动滚轮")
            : kind_ == ShortcutKind::MiddleClick ? QCoreApplication::translate("ashdesk", "按住修饰键，按下滚轮")
                                                 : QCoreApplication::translate("ashdesk", "按下新的快捷键");
        setText(prompt);
    } else {
        setText(displayText_);
    }
    setProperty("capturing", capturing_);
    setProperty("empty", !capturing_ && (spec_.isEmpty() || spec_ == QLatin1String("-")));
    style()->unpolish(this);
    style()->polish(this);
    update();
}

bool ShortcutCaptureButton::event(QEvent *event) {
    if (capturing_ && event->type() == QEvent::ShortcutOverride) {
        event->accept();
        return true;
    }
    return QPushButton::event(event);
}

void ShortcutCaptureButton::keyPressEvent(QKeyEvent *event) {
    if (!capturing_) {
        QPushButton::keyPressEvent(event);
        return;
    }
    if (event->isAutoRepeat()) return;
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
        cancelCapture();
        return;
    }
    if (isModifierQtKey(event->key())) {
        if (kind_ == ShortcutKind::SingleRightMod && !otherKeyPressed_) {
            const QString rightMod = detectSingleRightModifier(event, platform_);
            Qt::KeyboardModifiers otherMods = event->modifiers();
            if (event->key() == Qt::Key_Control) otherMods &= ~Qt::ControlModifier;
            if (event->key() == Qt::Key_Alt || event->key() == Qt::Key_AltGr) {
                otherMods &= ~Qt::AltModifier;
                if (platform_ == ShortcutPlatform::Windows &&
                    (event->nativeVirtualKey() == 0xA5u || event->nativeScanCode() == 0x021Du)) {
                    otherMods &= ~Qt::ControlModifier; // 欧式 AltGr 合成的伪左 Ctrl
                }
            }
            if (event->key() == Qt::Key_Shift) otherMods &= ~Qt::ShiftModifier;
            if (event->key() == Qt::Key_Meta || event->key() == Qt::Key_Super_L || event->key() == Qt::Key_Super_R) {
                otherMods &= ~Qt::MetaModifier;
            }
            if (!rightMod.isEmpty() && otherMods == Qt::NoModifier) {
                pendingRightMod_ = rightMod;
            } else {
                pendingRightMod_.clear();
            }
        }
        return;
    }
    otherKeyPressed_ = true;
    pendingRightMod_.clear();

    if (kind_ == ShortcutKind::Wheel || kind_ == ShortcutKind::MiddleClick) {
        return;
    }
    const QString mods = normalizeCaptureModifiers(event->modifiers(), platform_);
    if (kind_ == ShortcutKind::Digits) {
        if (normalizeCaptureKey(event, platform_).isEmpty()) return;
        finishCapture();
        if (!captureHasRequiredModifier(mods, platform_)) {
            emit rejected(missingShortcutModifierError(platform_, false));
            return;
        }
        emit recorded(mods + QStringLiteral("+DIGITS"));
        return;
    }
    const QString key = normalizeCaptureKey(event, platform_);
    if (key.isEmpty()) return;
    finishCapture();
    if (!captureHasRequiredModifier(mods, platform_)) {
        emit rejected(missingShortcutModifierError(platform_, kind_ == ShortcutKind::SingleRightMod));
        return;
    }
    emit recorded(mods + u'+' + key);
}

void ShortcutCaptureButton::keyReleaseEvent(QKeyEvent *event) {
    if (!capturing_ || kind_ != ShortcutKind::SingleRightMod || event->isAutoRepeat()) {
        QPushButton::keyReleaseEvent(event);
        return;
    }
    if (!isModifierQtKey(event->key())) return;
    if (!pendingRightMod_.isEmpty() && !otherKeyPressed_) {
        const QString rightMod = detectSingleRightModifier(event, platform_);
        if (rightMod.isEmpty() || rightMod == pendingRightMod_) {
            const QString recordedMod = pendingRightMod_;
            finishCapture();
            emit recorded(recordedMod);
            return;
        }
    }
    if (!otherKeyPressed_ && pendingRightMod_.isEmpty() && event->modifiers() == Qt::NoModifier) {
        finishCapture();
        emit rejected(missingShortcutModifierError(platform_, true));
    }
}

void ShortcutCaptureButton::wheelEvent(QWheelEvent *event) {
    if (!capturing_) {
        QPushButton::wheelEvent(event);
        return;
    }
    if (kind_ != ShortcutKind::Wheel) {
        event->ignore();
        return;
    }
    const QString mods = normalizeCaptureModifiers(event->modifiers(), platform_);
    finishCapture();
    if (!captureHasRequiredModifier(mods, platform_)) {
        emit rejected(missingShortcutModifierError(platform_, false));
        return;
    }
    emit recorded(mods + QStringLiteral("+WHEEL"));
}

void ShortcutCaptureButton::mousePressEvent(QMouseEvent *event) {
    if (capturing_ && event->button() == Qt::MiddleButton && kind_ == ShortcutKind::MiddleClick) {
        const QString mods = normalizeCaptureModifiers(event->modifiers(), platform_);
        finishCapture();
        if (!captureHasRequiredModifier(mods, platform_)) {
            emit rejected(missingShortcutModifierError(platform_, false));
            return;
        }
        emit recorded(mods + QStringLiteral("+MBTN"));
        return;
    }
    QPushButton::mousePressEvent(event);
}

void ShortcutCaptureButton::focusOutEvent(QFocusEvent *event) {
    QPushButton::focusOutEvent(event);
    if (capturing_) {
        cancelCapture();
    }
}

SegmentedControl makeSegmentedControl(const QString &objectName, const QString &accessibleName,
                                      const QList<SegmentedOption> &options, int checkedId, bool flat) {
    SegmentedControl result;
    result.frame = new QFrame;
    result.frame->setObjectName(objectName);
    result.frame->setProperty("role", flat ? QStringLiteral("segmentedFlat") : QStringLiteral("segmented"));
    if (!accessibleName.isEmpty()) result.frame->setAccessibleName(accessibleName);

    auto *layout = new QHBoxLayout(result.frame);
    layout->setContentsMargins(3, 3, 3, 3);
    layout->setSpacing(2);

    result.group = new QButtonGroup(result.frame);
    result.group->setExclusive(true);

    for (const SegmentedOption &opt : options) {
        auto *btn = new QPushButton(opt.text);
        btn->setObjectName(opt.objectName);
        btn->setCheckable(true);
        btn->setFocusPolicy(Qt::TabFocus);
        btn->setCursor(Qt::PointingHandCursor);
        if (!opt.accessibleName.isEmpty()) btn->setAccessibleName(opt.accessibleName);
        result.group->addButton(btn, opt.id);
        layout->addWidget(btn);
        result.buttons.append(btn);
    }
    if (QAbstractButton *selected = result.group->button(checkedId)) {
        selected->setChecked(true);
    }
    return result;
}

TwoLineSettingRow makeTwoLineSettingRow(const QString &titleText, const QString &subtitleText, QWidget *control,
                                        const QString &subtitleObjectName) {
    TwoLineSettingRow result;
    result.row = new QWidget;
    auto *line = new QHBoxLayout(result.row);
    line->setContentsMargins(0, 2, 0, 2);
    line->setSpacing(16);

    auto *left = new QVBoxLayout;
    left->setContentsMargins(0, 4, 0, 4);
    left->setSpacing(2);

    result.title = new QLabel(titleText);
    result.title->setTextFormat(Qt::PlainText);
    result.title->setWordWrap(true);
    result.title->setBuddy(control);
    if (control->accessibleName().isEmpty()) control->setAccessibleName(titleText);
    left->addWidget(result.title);

    result.subtitle = new QLabel(subtitleText);
    result.subtitle->setTextFormat(Qt::PlainText);
    result.subtitle->setWordWrap(true);
    result.subtitle->setProperty("role", QStringLiteral("subtitle"));
    if (!subtitleObjectName.isEmpty()) result.subtitle->setObjectName(subtitleObjectName);
    if (control->accessibleDescription().isEmpty() && !subtitleText.isEmpty()) {
        control->setAccessibleDescription(subtitleText);
    }
    left->addWidget(result.subtitle);

    line->addLayout(left, 1);
    line->addWidget(control, 0, Qt::AlignVCenter);
    return result;
}

HostStatusDot::HostStatusDot(QWidget *parent) : QWidget(parent) {
    setFixedSize(8, 8);
}

void HostStatusDot::setState(State state) {
    if (state_ == state) return;
    state_ = state;
    update();
}

void HostStatusDot::setMutedColor(const QColor &muted) {
    if (muted_ == muted) return;
    muted_ = muted;
    update();
}

void HostStatusDot::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (state_ == State::Off) {
        p.setPen(QPen(muted_, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(0.75, 0.75, 6.5, 6.5));
        return;
    }
    p.setPen(Qt::NoPen);
    const QColor fill = state_ == State::Ok   ? QColor(0x1F, 0xB2, 0x6B)
                        : state_ == State::Warn ? QColor(0xF5, 0xA5, 0x24)
                                                : QColor(0xD9, 0x30, 0x36);
    p.setBrush(fill);
    p.drawEllipse(QRectF(0.0, 0.0, 8.0, 8.0));
}

CopyTipBadge::CopyTipBadge(const QString &objectName, QWidget *parent) : QFrame(parent) {
    setObjectName(objectName);
    setProperty("role", QStringLiteral("copyTip"));
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);

    auto *hl = new QHBoxLayout(this);
    hl->setContentsMargins(8, 3, 8, 3);
    hl->setSpacing(5);

    icon_ = new IconView(14, this);
    icon_->setIcon(lineIcon(QStringLiteral("check"), QColor(0x13, 0x7A, 0x48)));
    label_ = new QLabel(this);
    label_->setObjectName(objectName + QStringLiteral("Text"));
    label_->setTextFormat(Qt::PlainText);
    label_->setProperty("role", QStringLiteral("copyTipText"));
    hl->addWidget(icon_, 0, Qt::AlignVCenter);
    hl->addWidget(label_, 0, Qt::AlignVCenter);

    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &CopyTipBadge::hide);
    hide();
}

void CopyTipBadge::showMessage(const QString &text, int durationMs) {
    label_->setText(text);
    setAccessibleName(text);
    show();
    raise();
    timer_.start(std::max(1, durationMs));
    QAccessibleEvent alertEvent(this, QAccessible::Alert);
    QAccessible::updateAccessibility(&alertEvent);
}

void CopyTipBadge::hideTip() {
    timer_.stop();
    hide();
}

void CopyTipBadge::setCheckColor(const QColor &color) {
    if (icon_) icon_->setIcon(lineIcon(QStringLiteral("check"), color));
}

QString CopyTipBadge::text() const {
    return label_ ? label_->text() : QString();
}

} // namespace ashdesk
