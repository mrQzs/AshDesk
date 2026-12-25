#include "main_window.h"

#include "ashdesk_version.h"
#include "audio_devices.h"
#include "build_id.h"
#include "controls.h"
#include "diagnostics.h"
#include "driver_install.h"
#include "firewall.h"
#include "liquid_glass.h"
#include "pairing_dialog.h"
#include "security_dialogs.h"

#include <QApplication>
#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFontDatabase>
#include <QGraphicsDropShadowEffect>
#include <QHideEvent>
#include <QHostInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QNetworkInterface>
#include <QPainter>
#include <QProcess>
#include <QUuid>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleHints>
#include <QSysInfo>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QWidgetAction>
#include <QWindowStateChangeEvent>
#include <QVBoxLayout>
#include <QVersionNumber>
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
#include <QAccessibilityHints>
#endif
#include <algorithm>
#include <array>
#include <iterator>
#include <memory>
#include <utility>
#include <variant>

namespace ashdesk {
namespace {

QLabel *label(const QString &text, const QString &name = {}) {
    auto *widget = new QLabel(text);
    widget->setTextFormat(Qt::PlainText);
    widget->setObjectName(name);
    widget->setWordWrap(true);
    return widget;
}

bool isAsciiDigits(const QString &text) {
    return !text.isEmpty() && std::all_of(text.cbegin(), text.cend(), [](QChar c) { return c >= u'0' && c <= u'9'; });
}

QPushButton *button(const QString &text, const QString &name, const char *role = "") {
    auto *widget = new QPushButton(text);
    widget->setObjectName(name);
    widget->setProperty("role", role);
    // Keyboard-only focus keeps the focus ring for keyboard users, like CSS :focus-visible.
    widget->setFocusPolicy(Qt::TabFocus);
    return widget;
}

// QSS :focus also matches startup and page-switch focus; Qt only flags the window once the keyboard moved focus.
void markFocusVisible(QWidget *widget, bool visible) {
    auto *target = qobject_cast<QPushButton *>(widget);
    if (!target || target->property("focusVisible").toBool() == visible) return;
    target->setProperty("focusVisible", visible);
    target->style()->unpolish(target);
    target->style()->polish(target);
    // 自己画焦点环的（NavButton）重新抛光不一定重画
    target->update();
}

// QSS 里按动态属性选的样子，改了属性要重新抛光才换
void setStyleFlag(QWidget *widget, const char *name, bool on) {
    widget->setProperty(name, on);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

void setStyleProperty(QWidget *widget, const char *name, const QString &value) {
    if (widget->property(name).toString() == value) return;
    widget->setProperty(name, value);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

// 装在 qApp 上，把每次鼠标按下按在了哪个控件上告诉 pressed；不拦事件
class PressWatcher final : public QObject {
public:
    PressWatcher(std::function<void(QWidget *)> pressed, QObject *parent) : QObject(parent), pressed_(std::move(pressed)) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) pressed_(static_cast<QWidget *>(watched));
        return false;
    }

private:
    std::function<void(QWidget *)> pressed_;
};

// Glass panels reserve their shadow in the contents margins, so the layout inside starts at the glass edge.
template<typename Layout>
Layout *panel(QBoxLayout *parent, int radius, const QMargins &padding, int stretch = 0) {
    auto *glass = new GlassPanel(GlassRole::Action, radius);
    parent->addWidget(glass, stretch);
    auto *layout = new Layout(glass);
    layout->setContentsMargins(padding);
    return layout;
}

QVBoxLayout *pageLayout(QWidget *page, const QString &title) {
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(2, 22, 8, 4);
    layout->setSpacing(0);
    if (!title.isEmpty()) layout->addWidget(label(title, "pageTitle"));
    return layout;
}

// Item views and scroll areas fill their viewport by default, which would hide the glass behind them.
void seeThrough(QAbstractScrollArea *area) {
    area->setFrameShape(QFrame::NoFrame);
    area->viewport()->setAutoFillBackground(false);
}

// 设置里的一行：左边名字，右边控件；控件自己没有读屏名时用这一行的名字
void settingsRow(QVBoxLayout *section, const QString &text, QWidget *control) {
    auto *line = new QHBoxLayout;
    line->setSpacing(16);
    auto *name = label(text);
    name->setBuddy(control);
    if (control->accessibleName().isEmpty()) control->setAccessibleName(text);
    line->addWidget(name, 1);
    line->addWidget(control);
    section->addLayout(line);
}

// 设置里带副文案的一行：左边标题与小号说明，右边控件组
void settingsSubRow(QVBoxLayout *section, const QString &text, QLabel *subtitle, QWidget *control) {
    auto *line = new QHBoxLayout;
    line->setSpacing(16);
    auto *left = new QVBoxLayout;
    left->setContentsMargins(0, 4, 0, 4);
    left->setSpacing(2);
    auto *name = label(text);
    name->setBuddy(control);
    if (control->accessibleName().isEmpty()) control->setAccessibleName(text);
    left->addWidget(name);
    if (subtitle) left->addWidget(subtitle);
    line->addLayout(left, 1);
    line->addWidget(control, 0, Qt::AlignVCenter);
    section->addLayout(line);
}

// 安全等子栏的分组容器：组标题 + 内部行，与权限栏风格一致
QVBoxLayout *settingsGroup(QVBoxLayout *section, const QString &name, const QString &title, QWidget **containerOut = nullptr) {
    auto *box = new QWidget;
    box->setObjectName(name);
    auto *rows = new QVBoxLayout(box);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(6);
    rows->addWidget(label(title, "groupTitle"));
    section->addWidget(box);
    if (containerOut) *containerOut = box;
    return rows;
}

QSpinBox *spinBox(const QString &name, int min, int max, int value, const QString &suffix) {
    auto *control = new QSpinBox;
    control->setObjectName(name);
    control->setRange(min, max);
    control->setValue(value);
    control->setSuffix(suffix);
    control->setMinimumWidth(140);
    control->setMaximumWidth(280);
    control->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return control;
}

QComboBox *choiceBox(const QString &name, const QStringList &items, int index) {
    auto *control = new QComboBox;
    control->setObjectName(name);
    control->addItems(items);
    control->setCurrentIndex(index);
    control->setMinimumWidth(140);
    control->setMaximumWidth(280);
    control->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    control->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    return control;
}

QLineEdit *textField(const QString &name, const QString &text, const QString &placeholder) {
    auto *control = new QLineEdit(text);
    control->setObjectName(name);
    control->setPlaceholderText(placeholder);
    control->setMinimumWidth(140);
    control->setMaximumWidth(280);
    control->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return control;
}

ToggleSwitch *toggleSwitch(const QString &name, const QString &text, bool checked) {
    auto *control = new ToggleSwitch(text);
    control->setObjectName(name);
    control->setChecked(checked);
    return control;
}

// accept：肯定按钮上的字，空 = “确定”
bool confirm(QWidget *parent, const QString &title, const QString &question, const QString &accept = {}) {
    QMessageBox dialog(QMessageBox::Question, title, question, QMessageBox::Yes | QMessageBox::Cancel, parent);
    dialog.setTextFormat(Qt::PlainText);
    dialog.button(QMessageBox::Yes)->setText(accept.isEmpty() ? QCoreApplication::translate("ashdesk", "确定") : accept);
    dialog.button(QMessageBox::Cancel)->setText(QCoreApplication::translate("ashdesk", "取消"));
    dialog.setDefaultButton(QMessageBox::Cancel);
    return dialog.exec() == QMessageBox::Yes;
}

QString css(const QColor &color) {
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
}

QColor rgba(int red, int green, int blue, qreal alpha) {
    QColor color(red, green, blue);
    color.setAlphaF(float(alpha));
    return color;
}

struct Permission {
    const char *key;
    const char *label;
};

// 名字和顺序同 proto/common/adp_dev.c 的 perm_names
constexpr Permission kPermissions[] = {
    {"control", QT_TRANSLATE_NOOP("ashdesk", "控制")},     {"files", QT_TRANSLATE_NOOP("ashdesk", "传文件")},
    {"clipboard", QT_TRANSLATE_NOOP("ashdesk", "剪贴板")}, {"audio", QT_TRANSLATE_NOOP("ashdesk", "声音")},
    {"mic", QT_TRANSLATE_NOOP("ashdesk", "麦克风")},       {"curtain", QT_TRANSLATE_NOOP("ashdesk", "隐私幕布")},
    {"forward", QT_TRANSLATE_NOOP("ashdesk", "端口转发")}, {"restart", QT_TRANSLATE_NOOP("ashdesk", "重启")}};

struct DiagItem {
    const char *key;
    const char *label;
};

// 网络诊断逐项显示的结果：前五项是 adrd_host --netdiag 报的 item，firewall 由界面自己查
constexpr DiagItem kDiagItems[] = {
    {"nat", QT_TRANSLATE_NOOP("ashdesk", "NAT 类型")},      {"udp", QT_TRANSLATE_NOOP("ashdesk", "UDP 出站")},
    {"tcp", QT_TRANSLATE_NOOP("ashdesk", "TCP 出站")},      {"relay_rtt", QT_TRANSLATE_NOOP("ashdesk", "中转往返时延")},
    {"portmap", QT_TRANSLATE_NOOP("ashdesk", "端口映射")}, {"firewall", QT_TRANSLATE_NOOP("ashdesk", "防火墙规则")}};
constexpr std::array<QLatin1StringView, 5> kCoreDiagKeys{
    QLatin1StringView("nat"), QLatin1StringView("udp"), QLatin1StringView("tcp"), QLatin1StringView("relay_rtt"),
    QLatin1StringView("portmap")};

// 核心报的 "control,files" 拆成名字；"view"（仅看画面）是空表
QStringList permissions(const QString &list) {
    return list == QLatin1String("view") ? QStringList() : list.split(',', Qt::SkipEmptyParts);
}

QString permissionSummary(const QStringList &keys) {
    QStringList labels;
    for (const Permission &permission : kPermissions)
        if (keys.contains(QLatin1String(permission.key)))
            labels << QCoreApplication::translate("ashdesk", permission.label);
    return labels.isEmpty() ? QCoreApplication::translate("ashdesk", "仅看画面")
                            : labels.join(QCoreApplication::translate("ashdesk", "、"));
}

// 核心还没报阶段，或报了界面不认识的阶段时返回空串。文案同设计稿文案表 DS-03
QString clientPhaseText(const QString &phase, const QString &path, bool ws) {
    if (phase == QLatin1String("lookup")) return QCoreApplication::translate("ashdesk", "正在查找对方");
    if (phase == QLatin1String("handshake")) return QCoreApplication::translate("ashdesk", "正在握手");
    if (phase == QLatin1String("accept")) return QCoreApplication::translate("ashdesk", "等待对方接受");
    if (phase == QLatin1String("negotiate")) return QCoreApplication::translate("ashdesk", "正在协商");
    if (phase == QLatin1String("configure")) return QCoreApplication::translate("ashdesk", "等待第一帧画面");
    if (phase != QLatin1String("stream")) return {};
    return ws                             ? QCoreApplication::translate("ashdesk", "已连接 · WebSocket 中转")
         : path == QLatin1String("relay") ? QCoreApplication::translate("ashdesk", "已连接 · 中转")
         : path == QLatin1String("tcp")   ? QCoreApplication::translate("ashdesk", "已连接 · TCP 中转")
                                          : QCoreApplication::translate("ashdesk", "已连接 · 直连");
}

// 连接中浮层上的各步，从上往下；accept 只在核心报了它以后才出现（对方设成要人点同意）
constexpr QLatin1String kConnectPhases[] = {QLatin1String("lookup"),    QLatin1String("handshake"), QLatin1String("accept"),
                                            QLatin1String("negotiate"), QLatin1String("configure"), QLatin1String("stream")};

// 「输入密码」浮层上那一行原因（文案表 DS-04）；头一回要密码（Needed）不写
constexpr std::pair<PasswordReason, const char *> kPasswordNotes[] = {
    {PasswordReason::Wrong, QT_TRANSLATE_NOOP("ashdesk", "密码不对")},
    {PasswordReason::Replaced, QT_TRANSLATE_NOOP("ashdesk", "错太多次，对方已换了临时密码")},
    {PasswordReason::Spent, QT_TRANSLATE_NOOP("ashdesk", "这个临时密码只能用一次，已经失效")},
    {PasswordReason::Untrusted, QT_TRANSLATE_NOOP("ashdesk", "对方不再信任这台设备，请输入密码")},
    {PasswordReason::Format, QT_TRANSLATE_NOOP("ashdesk", "密码格式不对")},
    {PasswordReason::KindOff, QT_TRANSLATE_NOOP("ashdesk", "对方没开这种密码，换另一种试试")},
    {PasswordReason::CodeNeeded, QT_TRANSLATE_NOOP("ashdesk", "对方开了二次验证，请输入动态码")},
    {PasswordReason::CodeWrong, QT_TRANSLATE_NOOP("ashdesk", "动态码不对")}};

// 「连接失败」浮层（设计稿 MainConnectFailed.dc.html、文案表 DS-04）：warn 是琥珀色，不然是红色；retry 给「重试」，
// diagnose 给「去诊断」，都不给的只有「关闭」。要等一会儿的那句按要等几秒现写
struct Failure {
    FailureReason reason;
    const char *title;
    const char *body;
    bool warn, retry, diagnose;
};
constexpr Failure kFailures[] = {
    {FailureReason::OnlyTrusted, QT_TRANSLATE_NOOP("ashdesk", "对方只接受已信任的设备"),
     QT_TRANSLATE_NOOP("ashdesk", "对方没开临时密码和固定密码，只有已信任的设备能连。"), true, false, false},
    {FailureReason::NotAllowed, QT_TRANSLATE_NOOP("ashdesk", "对方不接受这台设备"),
     QT_TRANSLATE_NOOP("ashdesk", "对方只允许指定的设备或网络连进来。可以把本机的设备代码发给对方，请对方加上。"), true, false, false},
    {FailureReason::PeerOff, QT_TRANSLATE_NOOP("ashdesk", "对方关闭了远程控制"),
     QT_TRANSLATE_NOOP("ashdesk", "对方的 AshDesk 开着，但现在不接受来访。"), true, false, false},
    {FailureReason::RateLimited, QT_TRANSLATE_NOOP("ashdesk", "要等一会儿再试"), nullptr, true, false, false},
    {FailureReason::Rejected, QT_TRANSLATE_NOOP("ashdesk", "对方拒绝了"), QT_TRANSLATE_NOOP("ashdesk", "对方点了拒绝，或者没有及时确认。"),
     true, false, false},
    {FailureReason::Offline, QT_TRANSLATE_NOOP("ashdesk", "找不到对方"), QT_TRANSLATE_NOOP("ashdesk", "对方不在线，或者设备代码不对。"),
     true, false, false},
    {FailureReason::AddressSilent, QT_TRANSLATE_NOOP("ashdesk", "这个地址没有回应"),
     QT_TRANSLATE_NOOP("ashdesk", "检查地址和端口，或者确认对方开着 AshDesk。"), true, false, false},
    {FailureReason::SignalSilent, QT_TRANSLATE_NOOP("ashdesk", "信令服务器没回应"), QT_TRANSLATE_NOOP("ashdesk", "可能是网络问题，稍后重试。"),
     false, true, false},
    {FailureReason::PeerSilent, QT_TRANSLATE_NOOP("ashdesk", "对方没回应"), QT_TRANSLATE_NOOP("ashdesk", "可能是网络问题，稍后重试。"),
     false, true, false},
    {FailureReason::Handshake, QT_TRANSLATE_NOOP("ashdesk", "加密握手没有完成"), QT_TRANSLATE_NOOP("ashdesk", "握手失败或验证出错。"),
     false, true, false},
    {FailureReason::KeyWrong, QT_TRANSLATE_NOOP("ashdesk", "服务器密钥不对"),
     QT_TRANSLATE_NOOP("ashdesk", "已停止连接。核对高级设置里的服务器密钥，或者问服务器管理员要正确的密钥。"),
     false, false, false},
    {FailureReason::ProxyDown, QT_TRANSLATE_NOOP("ashdesk", "连不上代理"), nullptr, false, false, false},
    {FailureReason::ProxyAuth, QT_TRANSLATE_NOOP("ashdesk", "代理认证失败"),
     QT_TRANSLATE_NOOP("ashdesk", "代理不接受这组用户名和密码。"), false, false, false},
    {FailureReason::TlsUntrusted, QT_TRANSLATE_NOOP("ashdesk", "服务器的证书无法验证"),
     QT_TRANSLATE_NOOP("ashdesk", "服务器提供的 TLS 证书无效或不受系统信任，已停止连接。核对服务器地址，或在高级设置里检查传输设置。"),
     false, false, false},
    {FailureReason::Display, QT_TRANSLATE_NOOP("ashdesk", "本机没法显示画面"),
     QT_TRANSLATE_NOOP("ashdesk", "解码或显示出错，诊断里能看到原因。"), false, false, true}};

// 用过的密码、动态码：字先写成 0 再清掉。同一份数据还有别处在用时 fill 只写得到自己这份
void wipe(QString &secret) {
    secret.fill(QChar(0));
    secret.clear();
}

// 主导航的五页，侧栏上从上到下
enum Page { kHomePage, kDevicesPage, kBasicSettingsPage, kAdvancedSettingsPage, kAccountPage };

constexpr int kLocalNumberSpacing = 6;        // “本设备”卡片里号码、密码、按钮之间的间距
constexpr int kPassphraseMin = 8;              // 身份导出的口令至少几个字节，同 proto/common/adp_identity.h 的 ADP_ID_PASS_MIN
constexpr int kButtonIcon = 18;               // 图标按钮里图标的边长
constexpr int kForwardPortWidth = 96;         // 端口转发本机端口与 SOCKS5 输入框宽度（glass.css .field.port）
constexpr int kRailWidth = 80;
constexpr int kSubnavWidth = 172;             // 设置页左边的子导航
constexpr int kAccountNarrowWidth = 820;      // 窗口窄于它时账号已登录页改为单栏上下排（DS-UI53-02）
constexpr int kHomeNarrowWidth = 960;         // 窗口窄于它时主页的两张卡片上下排（设计稿的注释）
constexpr int kSettingsNarrowWidth = 760;     // 窗口窄于它时设置页子导航折叠、设备列表隐藏缩略图与权限列
constexpr int kHistoryLimit = 5;              // 地址栏的历史列最近几台（设计稿注释 n-input）；“最近”列表照旧
constexpr int kHistoryGap = 6;                // 历史浮层和地址栏之间（glass.css 的 .hist）
constexpr int kHistoryEdge = 8;               // 历史浮层离窗口边上至少留这么多
constexpr int kOptionRowHeight = 40;          // 远程控制卡片里「线路」「仅查看」这两行的最小高度（.opt-row）
constexpr int kDialogWidth = 440;             // 浮层的宽，不算玻璃的阴影边距（glass.css 的 .dlg）
constexpr int kStepHeight = 38;               // 连接中浮层每一步的最小高度（.step-v）
constexpr int kLongestWaitInSeconds = 120;    // 试得太频繁时要等的超过 2 分钟就按分钟说（MainConnectFailed.dc.html）
constexpr int kRateLimited = 23;              // 客户端核心报的原因：试得太频繁，要等一会儿（带 wait=秒）
constexpr int kSessionEnded = 14;             // 连上过、会话结束了（对方断开、另一台设备接管、坏数据太多）：不是“连接失败”
constexpr int kPasswordSpent = 25;            // 一次性的临时密码连上以后断了线、已经失效：连上过也还要再问密码

class AudioOutputCombo final : public QComboBox {
public:
    explicit AudioOutputCombo(std::function<void()> onPopup, QWidget *parent = nullptr)
        : QComboBox(parent), onPopup_(std::move(onPopup)) {}

    void showPopup() override {
        if (onPopup_) onPopup_();
        QComboBox::showPopup();
    }

private:
    std::function<void()> onPopup_;
};

// 遮罩正中的一张浮层（glass.css 的 .dlg）：440 宽，四边留白同设计稿，各块之间隔 16。
// 内部包一层透明纵向 QScrollArea，窄/矮窗口下限宽限高并支持内部滚动
class SheetScrollArea final : public QScrollArea {
public:
    using QScrollArea::QScrollArea;
    QSize sizeHint() const override {
        const QWidget *body = widget();
        if (!body) return QScrollArea::sizeHint();
        const int fw = frameWidth() * 2;
        const int propW = property("bodyWidth").toInt();
        const int w = viewport() && viewport()->width() > 0 ? viewport()->width()
                      : (propW > 0                          ? propW
                                                            : body->sizeHint().width());
        const int h = body->hasHeightForWidth() ? body->heightForWidth(w) : body->sizeHint().height();
        return QSize(body->sizeHint().width() + fw, h + fw);
    }
    bool hasHeightForWidth() const override {
        const QWidget *body = widget();
        return body && body->hasHeightForWidth();
    }
    int heightForWidth(int width) const override {
        const QWidget *body = widget();
        if (!body) return QScrollArea::heightForWidth(width);
        const int fw = frameWidth() * 2;
        const int w = qMax(1, width - fw);
        return (body->hasHeightForWidth() ? body->heightForWidth(w) : body->sizeHint().height()) + fw;
    }
};

QVBoxLayout *sheetLayout(QWidget *sheet) {
    if (auto *scroll = sheet->findChild<QScrollArea *>("sheetScroll", Qt::FindDirectChildrenOnly)) {
        if (QWidget *body = scroll->widget()) {
            return qobject_cast<QVBoxLayout *>(body->layout());
        }
    }
    return qobject_cast<QVBoxLayout *>(sheet->layout());
}

GlassPanel *addSheet(QWidget *overlay, const QString &name, int preferredWidth = kDialogWidth) {
    auto *sheet = new GlassPanel(GlassRole::Popup, 22);
    sheet->setObjectName(name);
    const QMargins shadow = sheet->contentsMargins();
    const int sheetPrefW = preferredWidth + shadow.left() + shadow.right();
    sheet->setProperty("preferredWidth", sheetPrefW);
    sheet->setFixedWidth(sheetPrefW);
    sheet->hide();
    static_cast<QVBoxLayout *>(overlay->layout())->addWidget(sheet, 0, Qt::AlignCenter);

    auto *outer = new QVBoxLayout(sheet);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto *scroll = new SheetScrollArea(sheet);
    scroll->setObjectName("sheetScroll");
    scroll->setWidgetResizable(true);
    scroll->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setProperty("bodyWidth", preferredWidth);
    scroll->setFocusPolicy(Qt::NoFocus);
    seeThrough(scroll);

    auto *body = new QWidget;
    body->setObjectName("sheetBody");
    body->setAutoFillBackground(false);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(22, 20, 22, 20);
    layout->setSpacing(16);
    scroll->setWidget(body);
    outer->addWidget(scroll);
    return sheet;
}

// 浮层头上（.dlg-head）：40×40 的圆角图标块，右边是标题，下面一行小字
struct SheetHead {
    QWidget *badge;
    IconView *icon;
    QLabel *title;
    QLabel *detail;
};
SheetHead addSheetHead(QWidget *sheet) {
    const SheetHead head{new QWidget, new IconView(20), label({}, "dialogTitle"), label({}, "dialogDetail")};
    head.badge->setObjectName("dialogIcon");
    head.badge->setFixedSize(40, 40);
    auto *badgeLayout = new QVBoxLayout(head.badge);
    badgeLayout->setContentsMargins(0, 0, 0, 0);
    badgeLayout->addWidget(head.icon, 0, Qt::AlignCenter);
    auto *row = new QHBoxLayout;
    row->setSpacing(12);
    row->addWidget(head.badge);
    auto *names = new QVBoxLayout;
    names->setSpacing(0);
    names->addWidget(head.title);
    names->addWidget(head.detail);
    row->addLayout(names, 1);
    sheetLayout(sheet)->addLayout(row);
    return head;
}

// 托盘图标：应用图标，被控时右下角叠一个琥珀色圆点（设计稿的 ctl 色），白边让它在深浅任务栏上都分得清
QIcon trayIcon(bool controlled) {
    QIcon icon;
    for (const int size : {16, 20, 24, 32}) {
        QPixmap image(QStringLiteral(":/ashdesk/app/ashdesk-%1.png").arg(size));
        if (controlled) {
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            const qreal dot = size * .44;
            painter.setPen(QPen(Qt::white, size / 16.0));
            painter.setBrush(QColor("#F5A524"));
            painter.drawEllipse(QRectF(size - dot - .5, size - dot - .5, dot, dot));
        }
        icon.addPixmap(image);
    }
    return icon;
}

constexpr char kStyleSheet[] = R"qss(
QMainWindow, QDialog, QMessageBox { background: @window; }
QWidget { color: @text; font-size: 14px; }
QScrollArea#pageScroll, QScrollArea#pageScroll > QWidget, QScrollArea#pageScroll > QWidget > QWidget { background: transparent; border: 0; }
QScrollArea#sheetScroll, QScrollArea#sheetScroll > QWidget, QScrollArea#sheetScroll > QWidget > QWidget { background: transparent; border: 0; }
QLabel { background: transparent; }
QLabel#muted, QLabel#hostDetail, QLabel#fixedState, QLabel#emptyState, QLabel[role=subtitle] { color: @muted; }
QLabel[role=subtitle] { font-size: 12px; }
QLabel#pageTitle { font-size: 22px; font-weight: 600; padding: 0 0 8px 10px; }
QLabel#sectionTitle { font-size: 15px; font-weight: 600; padding: 0 0 2px 10px; }
QLabel#cardTitle { font-size: 15px; font-weight: 600; }
QLabel#groupTitle { font-size: 12px; font-weight: 600; color: @muted; padding-top: 8px; }
QLabel#emptyState { padding: 48px 0; }
QLabel#hostName { font-size: 18px; font-weight: 600; }
QLabel#tag, QLabel#hostModeChip { font-size: 12px; color: @muted; background: @hover; border-radius: 6px; padding: 2px 8px; }
QLabel#hostStatus, QLabel#pairedName, QLabel#netdiagVerdict { font-weight: 600; }
QLabel#fieldCaption { color: @muted; font-size: 12px; }
QLabel#localCode { font-size: 30px; font-weight: 600; }
QLabel#localCode[offline=true] { color: @muted; }
QLabel#localPassword { font-size: 22px; font-weight: 600; min-width: 112px; }
QFrame[role=copyTip] { background: @content; border: 1px solid @strong; border-radius: 8px; }
QLabel[role=copyTipText] { font-size: 12px; font-weight: 600; color: @text; }
QPushButton#noPasswordBtn { min-height: 26px; max-height: 26px; border-radius: 8px; padding: 0 10px; font-size: 12px; }
QLabel[role=trustState] { font-size: 12px; color: @muted; }
QLabel[role=trustState][level=warn] { color: @warnText; font-weight: 500; }
QLabel[role=trustState][level=err] { color: @dangerText; font-weight: 500; }
QFrame[role=content] { background: @content; border: 1px solid @line; border-radius: 16px; }
QPushButton { background: @button; border: 1px solid @strong; border-radius: 10px; padding: 0 14px; min-height: 32px; font-weight: 600; }
QPushButton:hover { background: @buttonHover; }
QPushButton:disabled { color: @muted; }
QPushButton[role=primary] { background: @accent; color: #FFFFFF; border-color: @accent; }
QPushButton[role=primary]:hover { background: @accentHover; }
QPushButton[role=danger] { background: @danger; color: #FFFFFF; border-color: @danger; }
QPushButton[role=primary]:disabled, QPushButton[role=danger]:disabled { background: @button; color: @muted; border-color: @strong; }
QPushButton#connect { min-height: 46px; max-height: 46px; border-radius: 12px; padding: 0 28px; font-size: 15px; }
QPushButton[role=link] { background: transparent; border: 0; padding: 0 4px; min-height: 26px; color: @accentText; font-size: 13px; }
QPushButton#copyNumber, QPushButton#copyBoth, QPushButton#showPassword, QPushButton#newPassword, QPushButton#showPasswordCode { background: transparent; border: 0; border-radius: 9px; padding: 0; min-width: 32px; max-width: 32px; min-height: 32px; max-height: 32px; }
QPushButton#copyNumber:hover, QPushButton#copyBoth:hover, QPushButton#showPassword:hover, QPushButton#newPassword:hover,
QPushButton#showPasswordCode:hover { background: @hover; }
QPushButton#showPassword:checked, QPushButton#showPasswordCode:checked { background: @selected; }
QPushButton[focusVisible=true], QPushButton#copyNumber[focusVisible=true], QPushButton#copyBoth[focusVisible=true],
QPushButton#showPassword[focusVisible=true], QPushButton#newPassword[focusVisible=true],
QPushButton#showPasswordCode[focusVisible=true] { border: 2px solid @ring; }
QPushButton#connect[focusVisible=true] { min-height: 44px; max-height: 44px; padding: 0 27px; }
QLineEdit, QComboBox, QSpinBox { background: @field; border: 1px solid @strong; border-radius: 8px; padding: 0 9px; min-height: 30px; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border: 2px solid @ring; padding: 0 8px; }
QLineEdit[invalid=true] { border: 2px solid @danger; padding: 0 8px; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled { color: @muted; }
QPlainTextEdit { background: @field; border: 1px solid @strong; border-radius: 8px; padding: 8px 9px; font-family: "Cascadia Mono", "SF Mono", Consolas, monospace; font-size: 13px; }
QPlainTextEdit:focus { border: 2px solid @ring; padding: 7px 8px; }
QPlainTextEdit[invalid=true] { border: 2px solid @danger; padding: 7px 8px; }
QSpinBox::up-button, QSpinBox::down-button { subcontrol-origin: border; width: 26px; border: 0; background: transparent; }
QSpinBox::up-button { subcontrol-position: top right; border-top-right-radius: 8px; }
QSpinBox::down-button { subcontrol-position: bottom right; border-bottom-right-radius: 8px; }
QSpinBox::up-button:hover, QSpinBox::down-button:hover { background: @hover; }
QComboBox::drop-down { subcontrol-origin: border; subcontrol-position: center right; width: 28px; border: 0; }
QSpinBox::up-arrow { image: url(:/ashdesk/chevron-up.svg); width: 10px; height: 10px; }
QSpinBox::down-arrow, QComboBox::down-arrow { image: url(:/ashdesk/chevron-down.svg); width: 10px; height: 10px; }
QLineEdit#address { background: @content; border-radius: 12px; padding: 0 40px 0 14px; font-size: 17px; min-height: 46px; max-height: 46px; }
QLineEdit#address:focus { padding: 0 39px 0 13px; }
QLineEdit#address[invalid=true] { border: 2px solid @danger; padding: 0 39px 0 13px; min-height: 44px; max-height: 44px; }
QPushButton#addressHistory { background: transparent; border: 0; border-radius: 8px; padding: 0; min-width: 32px; max-width: 32px; min-height: 32px; max-height: 32px; }
QPushButton#addressHistory:hover, QPushButton#addressHistory:checked { background: @hover; }
QPushButton#addressHistory[focusVisible=true] { border: 2px solid @ring; min-width: 28px; max-width: 28px; min-height: 28px; max-height: 28px; }
QLabel#addressError { color: @dangerText; font-size: 12px; font-weight: 500; }
QLabel#addressError[warn=true] { color: @warnText; }
QLabel#optionLabel { color: @muted; font-size: 13px; }
QFrame#route, QFrame#authentication, QFrame[role=segmented], QFrame[role=segmentedFlat] { background: @hover; border-radius: 12px; }
QFrame[role=segmentedFlat] { border-radius: 10px; }
QFrame#route QPushButton, QFrame#authentication QPushButton, QFrame[role=segmented] QPushButton, QFrame[role=segmentedFlat] QPushButton { background: transparent; border: 0; border-radius: 9px; padding: 0 12px; min-height: 30px; max-height: 30px; color: @muted; }
QFrame[role=segmentedFlat] QPushButton { border-radius: 7px; padding: 0 11px; min-height: 28px; max-height: 28px; }
QFrame#route QPushButton:hover, QFrame#authentication QPushButton:hover, QFrame[role=segmented] QPushButton:hover, QFrame[role=segmentedFlat] QPushButton:hover { color: @text; }
QFrame#route QPushButton:checked, QFrame#authentication QPushButton:checked, QFrame[role=segmented] QPushButton:checked, QFrame[role=segmentedFlat] QPushButton:checked { background: @segment; color: @text; }
QFrame#route QPushButton:disabled, QFrame#authentication QPushButton:disabled, QFrame[role=segmented] QPushButton:disabled, QFrame[role=segmentedFlat] QPushButton:disabled { color: @faint; }
QFrame#route QPushButton[focusVisible=true], QFrame#authentication QPushButton[focusVisible=true], QFrame[role=segmented] QPushButton[focusVisible=true], QFrame[role=segmentedFlat] QPushButton[focusVisible=true] { border: 2px solid @ring; padding: 0 10px; min-height: 26px; max-height: 26px; }
QFrame[role=segmentedFlat] QPushButton[focusVisible=true] { padding: 0 9px; min-height: 24px; max-height: 24px; }
QFrame[role=segmentedFlat][dense=true] QPushButton { padding: 0 6px; }
QFrame[role=segmentedFlat][dense=true] QPushButton[focusVisible=true] { padding: 0 4px; }
QSlider#bitrate::groove:horizontal { height: 4px; border-radius: 2px; background: @strong; }
QSlider#bitrate::sub-page:horizontal { height: 4px; border-radius: 2px; background: @accent; }
QSlider#bitrate::handle:horizontal { width: 16px; height: 16px; margin: -6px 0; border-radius: 8px; background: @segment; border: 2px solid @accent; }
QLabel#bitrateValue { font-weight: 600; }
QWidget#defaultPermsPicker QCheckBox { font-size: 13px; }
QPushButton[role=permSummary] { border-radius: 8px; padding: 0 10px; min-height: 28px; font-size: 13px; font-weight: 500; }
QPushButton[role=rowMore] { background: transparent; border: 0; border-radius: 8px; padding: 0; min-width: 32px; max-width: 32px; min-height: 28px; max-height: 28px; }
QPushButton[role=rowMore]:hover { background: @hover; }
QPushButton[role=rowMore][focusVisible=true] { border: 2px solid @ring; min-width: 28px; max-width: 28px; min-height: 24px; max-height: 24px; }
QMenu#trayMenu { background: @solidPop; border: 1px solid @strong; border-radius: 16px; padding: 6px; min-width: 276px; max-width: 288px; }
QMenu#trayMenu::item { border-radius: 9px; padding: 7px 12px; min-height: 22px; }
QMenu#trayMenu::item:selected { background: @hover; }
QMenu#trayMenu::item:disabled { color: @muted; }
QMenu#trayMenu::separator { height: 1px; background: @line; margin: 4px 8px; }
QLabel#trayHeaderTitle { font-weight: 600; font-size: 13px; }
QLabel#trayHostStateLabel, QLabel#traySessionLabel { color: @muted; font-size: 12px; }
QLabel#trayHostStateLabel[offline=true] { color: @faint; }
QFrame#historyPopup { background: @solidPop; border: 1px solid @strong; border-radius: 14px; }
QLabel#historyCaption { color: @muted; font-size: 12px; padding: 4px 10px 2px 10px; }
QPushButton#historyItem { background: transparent; border: 0; border-radius: 9px; padding: 0; min-height: 44px; max-height: 44px; }
QPushButton#historyItem:hover { background: @hover; }
QLabel#historyName { font-weight: 600; }
QLabel#historyDetail { color: @muted; font-size: 12px; }
QScrollArea#historyScroll, QScrollArea#historyScroll > QWidget, QScrollArea#historyScroll > QWidget > QWidget { background: transparent; border: 0; }
QFrame#historyHeader, QFrame#historyRow { border: 0; border-bottom: 1px solid @line; }
QLabel#historyHeadCell { color: @muted; font-size: 12px; font-weight: 600; }
QLabel#historyResult[tone=warn] { color: @warnText; font-weight: 600; }
QLabel#historyChip { background: @warnSoft; color: @warnText; border-radius: 7px; padding: 2px 8px; font-size: 12px; font-weight: 600; }
QWidget#modalOverlay { background: @scrim; }
QWidget#dialogIcon { background: @accentSoft; border-radius: 12px; }
QLabel#dialogTitle { font-size: 16px; font-weight: 600; }
QLabel#dialogDetail, QLabel#stepNote { color: @muted; font-size: 12px; }
QLabel#stepText { color: @muted; }
QLabel#stepText[step=done] { color: @text; }
QLabel#stepText[step=active] { color: @text; font-weight: 600; }
QWidget#dialogIcon[tone=warn] { background: @warnSoft; }
QWidget#dialogIcon[tone=error] { background: @dangerSoft; }
QLineEdit#serverKey { font-family: "Cascadia Mono", "SF Mono", Consolas, monospace; }
QFrame#passwordReason, QFrame#importWarning, QFrame#wolPowerNote, QFrame#serverKeyMissingNote, QFrame#insecureTlsNote { background: @warnNote; border-radius: 10px; }
QLabel#passwordReasonText, QLabel#importWarningText, QLabel#wolPowerNoteText, QLabel#serverKeyMissingNoteText, QLabel#insecureTlsNoteText { color: @warnText; font-size: 13px; font-weight: 500; }
QFrame#tcpOnlyNote { background: @accentSoft; border: 1px solid @infoLine; border-radius: 10px; }
QLabel#tcpOnlyNoteText { color: @accentText; font-size: 13px; font-weight: 500; }
QFrame#serverKeyErrorNote, QFrame#proxyDownNote, QFrame#proxyAuthNote { background: @dangerSoft; border: 1px solid @dangerLine; border-radius: 10px; }
QLabel#serverKeyErrorNoteText, QLabel#proxyDownNoteText, QLabel#proxyAuthNoteText { color: @dangerText; font-size: 13px; font-weight: 500; }
QFrame#whitelistEmptyBanner { background: @warnNote; border: 1px solid @warnLine; border-radius: 10px; }
QLabel#whitelistEmptyNote { color: @warnText; font-size: 13px; font-weight: 500; }
QLabel#sheetTitle { font-size: 16px; font-weight: 600; }
QLabel#sheetBody { color: @muted; font-size: 13px; }
QFrame#showPairBanner[tone=warn], QFrame#enterPairBanner[tone=warn] { background: @warnNote; border: 1px solid @warnLine; border-radius: 10px; }
QFrame#showPairBanner[tone=err], QFrame#enterPairBanner[tone=err] { background: @dangerSoft; border: 1px solid @dangerLine; border-radius: 10px; }
QLabel#showPairBannerText[tone=warn], QLabel#enterPairBannerText[tone=warn] { color: @warnText; font-size: 13px; font-weight: 500; }
QLabel#showPairBannerText[tone=err], QLabel#enterPairBannerText[tone=err] { color: @dangerText; font-size: 13px; font-weight: 500; }
QLabel#showPairCode { font-size: 32px; font-weight: 700; letter-spacing: 3px; }
QPushButton#closePairing { background: transparent; border: 0; border-radius: 8px; padding: 0; min-width: 28px; max-width: 28px; min-height: 28px; max-height: 28px; }
QPushButton#closePairing:hover { background: @hover; }
QPushButton[role=lanChip] { background: @hover; border: 1px solid @strong; border-radius: 14px; padding: 2px 10px; min-height: 26px; font-size: 12px; font-weight: 500; }
QPushButton[role=lanChip]:hover { background: @accentSoft; border-color: @infoLine; color: @accentText; }
QFrame#pairSuccessPermRow { background: @hover; border: 1px solid @line; border-radius: 10px; }
QPushButton#updatePill { background: @accentSoft; color: @accentText; border: 1px solid @infoLine; border-radius: 15px; padding: 0 14px; min-height: 30px; max-height: 30px; font-size: 12px; font-weight: 600; }
QPushButton#updatePill[tone=wait] { background: @warnNote; color: @warnText; border-color: @warnLine; }
QPushButton#updatePill[tone=err] { background: @dangerSoft; color: @dangerText; border-color: @dangerLine; }
QProgressBar#updatePillProgress { background: transparent; border: 0; border-radius: 2px; max-height: 3px; min-height: 3px; }
QProgressBar#updatePillProgress::chunk { background: @accent; border-radius: 2px; }
QLabel#updateToastText, QLabel#lanToastText { font-size: 13px; font-weight: 600; }
QPushButton#updateToastClose { background: transparent; border: 0; border-radius: 8px; padding: 0; min-width: 26px; max-width: 26px; min-height: 26px; max-height: 26px; }
QPushButton#updateToastClose:hover { background: @hover; }
QLabel#aboutCheckNote[tone=err] { color: @dangerText; }
QLabel#aboutCheckNote[tone=warn] { color: @warnText; }
QLabel#aboutCheckNote[tone=ok] { color: @goodText; }
QLabel#aboutCheckNote[tone=info] { color: @accentText; }
QLabel#totpSecret { font-size: 14px; font-weight: 600; }
QLabel[role=fieldError] { color: @dangerText; font-size: 12px; font-weight: 500; }
QLabel[role=subGroup] { color: @muted; font-size: 12px; font-weight: 500; padding-top: 8px; }
QLabel[role=keyBusy] { color: @warnText; font-size: 12px; font-weight: 500; }
QPushButton[role=keyBtn] { min-width: 150px; min-height: 30px; max-height: 30px; border-radius: 8px; padding: 0 12px; font-weight: 500; }
QPushButton[role=keyBtn][empty=true] { color: @muted; font-weight: 400; }
QPushButton[role=keyBtn][capturing=true] { background: @accentSoft; color: @accentText; border: 2px solid @ring; }
QPushButton[role=keyIcon] { background: transparent; border: 0; border-radius: 8px; padding: 0; min-width: 30px; max-width: 30px; min-height: 30px; max-height: 30px; }
QPushButton[role=keyIcon]:hover { background: @hover; }
QPushButton[role=keyIcon][locked=true]:hover { background: transparent; }
QPushButton[role=keyIcon][focusVisible=true] { border: 2px solid @ring; min-width: 26px; max-width: 26px; min-height: 26px; max-height: 26px; }
QPushButton[role=rowDelete] { background: transparent; border: 0; border-radius: 8px; padding: 0; min-width: 32px; max-width: 32px; min-height: 32px; max-height: 32px; }
QPushButton[role=rowDelete]:hover { background: @hover; }
QPushButton[role=rowDelete][focusVisible=true] { border: 2px solid @ring; min-width: 28px; max-width: 28px; min-height: 28px; max-height: 28px; }
)qss"
R"qss(QFrame#importFileBadge { background: @hover; border-radius: 10px; }
QFrame#portMapNote, QFrame#portMapAsk { background: @accentSoft; border: 1px solid @infoLine; border-radius: 10px; }
QFrame#portMapNote[tone=ok] { background: @goodSoft; border-color: @goodLine; }
QFrame#portMapNote[tone=warn] { background: @warnNote; border-color: @warnLine; }
QLabel#portMapNoteText, QLabel#portMapAskText { color: @accentText; font-size: 13px; font-weight: 500; }
QLabel#portMapNoteText[tone=ok] { color: @goodText; }
QLabel#portMapNoteText[tone=warn] { color: @warnText; }
QLabel#importFileLabel { font-weight: 600; font-size: 13px; }
QFrame#netdiagResults { background: @hover; border: 1px solid @line; border-radius: 12px; }
QFrame#diagRow { border: 0; border-bottom: 1px solid @line; }
QFrame#diagRow[last=true] { border-bottom: 0; }
QLabel[role=diagValue] { color: @muted; font-size: 13px; }
QFrame#netdiagVerdictBanner { border-radius: 10px; border: 1px solid @line; }
QFrame#netdiagVerdictBanner[level=good] { background: @goodSoft; border-color: @goodLine; }
QFrame#netdiagVerdictBanner[level=warn] { background: @warnNote; border-color: @warnLine; }
QFrame#netdiagVerdictBanner[level=info] { background: @accentSoft; border-color: @infoLine; }
QFrame#netdiagVerdictBanner[level=err] { background: @dangerSoft; border-color: @dangerLine; }
QLabel#netdiagVerdict[level=good] { color: @goodText; }
QLabel#netdiagVerdict[level=warn] { color: @warnText; }
QLabel#netdiagVerdict[level=info] { color: @accentText; }
QLabel#netdiagVerdict[level=err] { color: @dangerText; }
QLabel#serviceChip { background: @hover; color: @muted; border-radius: 9px; padding: 2px 9px; font-size: 12px; font-weight: 500; }
QLabel#serviceChip[tone=ok] { background: @goodSoft; color: @goodText; }
QLabel#serviceChip[tone=warn] { background: @warnSoft; color: @warnText; }
QFrame#serviceNote { border-radius: 10px; border: 1px solid @line; background: @warnNote; }
QFrame#serviceNote[tone=info], QFrame#serviceInstallInfo, QFrame#qualityServiceNote { background: @accentSoft; border-radius: 10px; border: 1px solid @infoLine; }
QFrame#serviceNote[tone=err] { background: @dangerSoft; border-color: @dangerLine; }
QLabel#serviceNoteText { font-size: 13px; font-weight: 500; color: @warnText; }
QLabel#serviceNoteText[tone=info], QLabel#serviceInstallInfoText, QLabel#qualityServiceNoteText { font-size: 13px; font-weight: 500; color: @accentText; }
QLabel#serviceNoteText[tone=err] { color: @dangerText; }
QLabel#screenSourceChip { background: @hover; color: @muted; border-radius: 9px; padding: 2px 9px; font-size: 12px; font-weight: 500; }
QLabel#screenSourceChip[tone=neutral] { background: @hover; color: @muted; }
QLabel#screenSourceChip[tone=ok] { background: @goodSoft; color: @goodText; }
QLabel#screenSourceChip[tone=warn] { background: @warnSoft; color: @warnText; }
QLabel#screenSourceChip[tone=err] { background: @dangerSoft; color: @dangerText; }
QFrame#screenSourceBanner { border-radius: 10px; border: 1px solid @line; background: @warnNote; }
QFrame#screenSourceBanner[tone=info] { background: @accentSoft; border-color: @infoLine; }
QFrame#screenSourceBanner[tone=warn] { background: @warnNote; border-color: @warnLine; }
QFrame#screenSourceBanner[tone=err] { background: @dangerSoft; border-color: @dangerLine; }
QLabel#screenSourceBannerText { font-size: 13px; font-weight: 500; color: @warnText; }
QLabel#screenSourceBannerText[tone=info] { color: @accentText; }
QLabel#screenSourceBannerText[tone=warn] { color: @warnText; }
QLabel#screenSourceBannerText[tone=err] { color: @dangerText; }
QLabel#fieldLabel { color: @muted; font-size: 13px; }
QLabel#codeLabel, QLabel#codeHint { color: @muted; font-size: 12px; }
QLineEdit#passwordEdit { background: @content; border-radius: 10px; padding: 0 44px 0 12px; min-height: 40px; max-height: 40px; }
QLineEdit#passwordEdit:focus, QLineEdit#passwordEdit[invalid=true] { padding: 0 43px 0 11px; }
QLineEdit#passwordEdit[invalid=true] { border: 2px solid @danger; }
QPushButton#togglePasswordEcho { background: transparent; border: 0; border-radius: 9px; padding: 0; min-width: 32px; max-width: 32px; min-height: 32px; max-height: 32px; }
QPushButton#togglePasswordEcho:hover { background: @hover; }
QPushButton#togglePasswordEcho[focusVisible=true] { border: 2px solid @ring; min-width: 28px; max-width: 28px; min-height: 28px; max-height: 28px; }
QLineEdit[role=digit] { background: @content; border-radius: 10px; padding: 0; font-size: 22px; font-weight: 600; }
QLineEdit[role=digit]:focus { padding: 0; }
QLineEdit[role=digit][invalid=true] { border-color: @danger; }
QComboBox QAbstractItemView { background: @field; border: 1px solid @strong; selection-background-color: @selected; selection-color: @text; }
QScrollArea#deviceCollectionScroll, QScrollArea#deviceCollectionScroll > QWidget, QScrollArea#deviceCollectionScroll > QWidget > QWidget,
QScrollArea#manageGroupsScroll, QScrollArea#manageGroupsScroll > QWidget, QScrollArea#manageGroupsScroll > QWidget > QWidget { background: transparent; border: 0; }
QFrame[role=dlRow], QFrame[role=dvRow] { border-radius: 10px; }
QFrame[role=dlRow]:hover, QFrame[role=dvRow]:hover { background: @hover; }
QPushButton[role=star] { background: transparent; border: 0; border-radius: 8px; padding: 0; min-height: 28px; }
QPushButton[role=addLan] { background: transparent; border: 0; border-radius: 8px; padding: 0; min-width: 32px; max-width: 32px; min-height: 32px; max-height: 32px; }
QPushButton[role=star]:hover, QPushButton[role=addLan]:hover { background: @hover; }
QPushButton[role=groupSelect] { min-height: 32px; padding: 0 12px; border-radius: 10px; }
QPushButton[role=menuitemradio] { background: transparent; border: 0; border-radius: 8px; padding: 6px 10px; text-align: left; font-weight: 500; }
QPushButton[role=menuitemradio]:hover { background: @hover; }
QPushButton[role=menuitem] { background: transparent; border: 0; border-radius: 8px; padding: 6px 10px; text-align: left; font-weight: 500; }
QPushButton[role=menuitem]:hover { background: @hover; }
QPushButton[role=menuitem][danger=true] { color: @dangerText; }
QFrame#addErrorBanner { background: @dangerSoft; border: 1px solid @dangerLine; border-radius: 10px; }
QFrame#addErrorBanner[tone=warn] { background: @warnNote; border-color: @warnLine; }
QLabel#addErrorLabel { color: @dangerText; font-size: 13px; font-weight: 500; }
QLabel#addErrorLabel[tone=warn] { color: @warnText; }
QLabel[role=kvLabel] { font-size: 13px; font-weight: 500; }
QFrame#importDiffList { background: @hover; border: 1px solid @line; border-radius: 12px; }
QFrame[role=importDiffRow] { border: 0; border-bottom: 1px solid @line; }
QFrame[role=importDiffRow][last=true] { border-bottom: 0; }
QLabel[role=diffFrom] { color: @muted; font-size: 12px; }
QLabel[role=diffTo] { color: @text; font-size: 13px; font-weight: 600; }
QLabel[role=goodNote] { color: @goodText; font-size: 13px; font-weight: 600; }
QFrame#crossServerConfirmBanner { background: @warnNote; border: 1px solid @warnLine; border-radius: 10px; }
QLabel#crossServerConfirmWarningText { color: @warnText; font-size: 13px; font-weight: 500; }
QLineEdit#homeSearch, QLineEdit#devSearch { min-height: 32px; max-height: 32px; border-radius: 10px; min-width: 120px; }
QFrame#accountAuthErrorBanner[tone=err], QFrame#accountForgotErrorBanner[tone=err] { background: @dangerSoft; border: 1px solid @dangerLine; border-radius: 10px; }
QLabel#accountAuthErrorLabel[tone=err], QLabel#accountForgotErrorLabel[tone=err] { color: @dangerText; font-size: 13px; font-weight: 500; }
QFrame#accountResetWarnBanner { background: @warnNote; border: 1px solid @warnLine; border-radius: 10px; }
QLabel#accountResetWarnBannerText { color: @warnText; font-size: 13px; font-weight: 500; }
QFrame#accountSyncConflictBanner[tone=warn] { background: @warnNote; border: 1px solid @warnLine; border-radius: 10px; }
QLabel#accountSyncConflictLabel[tone=warn] { color: @warnText; font-size: 13px; font-weight: 500; }
QFrame#syncConflictCmp { background: @hover; border-radius: 10px; }
QFrame#accountE2eeNote { background: @accentSoft; border: 1px solid @infoLine; border-radius: 10px; }
QLabel#accountE2eeNoteText { color: @accentText; font-size: 13px; font-weight: 500; }
QLabel#accountAvatarBadge { background: @accent; color: #FFFFFF; border-radius: 22px; font-size: 18px; font-weight: 600; }
QLabel#accountCurrentDeviceChip { background: @accentSoft; color: @accentText; border-radius: 7px; padding: 2px 7px; font-size: 12px; font-weight: 600; }
QFrame#accountDeviceRow { border: 0; border-bottom: 1px solid @line; }
QFrame#accountDeviceRow[last=true] { border-bottom: 0; }
QFrame#accountForgotStepBar0, QFrame#accountForgotStepBar1, QFrame#accountForgotStepBar2 { background: @strong; border-radius: 2px; }
QFrame#accountForgotStepBar0[active=true], QFrame#accountForgotStepBar1[active=true], QFrame#accountForgotStepBar2[active=true] { background: @accent; }
QToolTip { background: @field; color: @text; border: 1px solid @strong; padding: 4px 6px; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
QScrollBar::handle { background: @strong; border-radius: 3px; min-height: 24px; min-width: 24px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
)qss";

// 核心程序在哪：Windows 和界面同一个目录；macOS 上客户端是套在 AshDesk.app/Contents/Helpers 里的小 .app（docs/macOS客户端设计.md D1）
QString defaultCoreDirectory() {
#ifdef Q_OS_MACOS
    return QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../Helpers/adrd_client.app/Contents/MacOS"));
#else
    return QCoreApplication::applicationDirPath();
#endif
}

// 要和核心的 adp_store_path 是同一个目录（密钥、设备表、二次验证、日志都在这里）：
// Windows 是 %LOCALAPPDATA%\AshDesk，macOS 是 ~/Library/Application Support/AshDesk，Linux 是 $XDG_DATA_HOME/AshDesk
QString defaultDataDirectory() {
#ifdef Q_OS_WIN
    return QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath("AshDesk");
#else
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("AshDesk");
#endif
}

} // namespace

MainWindow::MainWindow(QSettings &settings, const QString &coreDirectory, const QString &dataDirectory, QWidget *parent)
    : QMainWindow(parent), settings_(settings), options_(DesktopOptions::load(settings)),
      coreDirectory_(coreDirectory.isEmpty() ? defaultCoreDirectory() : coreDirectory),
      dataDirectory_(dataDirectory.isEmpty() ? defaultDataDirectory() : dataDirectory),
      committedAccountServer_(options_.accountServer),
      accountSessionStore_(std::make_unique<AccountSessionStore>(
          dataDirectory_,
#ifdef ASHDESK_BUILD_TESTS
          testKeystoreFactory_ ? testKeystoreFactory_() : createPlatformSessionKeystore()
#else
          createPlatformSessionKeystore()
#endif
              )),
      credentialVault_(std::make_unique<CredentialVault>(
          dataDirectory_,
#ifdef ASHDESK_BUILD_TESTS
          testVaultKeystoreFactory_ ? testVaultKeystoreFactory_() : createPlatformVaultKeystore()
#else
          createPlatformVaultKeystore()
#endif
          ,
          this)),
      accountClient_(this),
      sessionViewOnly_(options_.viewOnly),
      deviceSync_(deviceBook_, accountClient_, this),
      secretsSync_(*credentialVault_, accountClient_, this),
      settingsSync_(accountClient_, this),
      client_(this), host_(this),
      lastSyncedBitrate_(options_.bitrate) {
    accountClient_.applyNetworkOptions(options_);
    accountClient_.setProxyPasswordProvider([this]() -> QByteArray {
        if (!credentialVault_) return {};
        const SecretEntry *entry = credentialVault_->findEntry(CredentialVault::itemKeyForProxy());
        return entry ? entry->secretValue : QByteArray();
    });
    if (credentialVault_) credentialVault_->load();
    setWindowTitle(tr("AshDesk · 极帧"));
    setObjectName("desktopWindow");
    client_.setObjectName("clientCore");
    host_.setObjectName("hostCore");
    resize(1120, 740);
    setMinimumSize(640, 480);
    surface_ = new GlassSurface;
    auto *body = new QHBoxLayout(surface_);
    body->setContentsMargins(0, 4, 0, 0);
    body->setSpacing(0);
    auto *rail = new GlassPanel(GlassRole::Navigation, 22);
    rail->setObjectName("navigation");
    rail->setAccessibleName(tr("主导航"));
    rail->setFixedWidth(kRailWidth + rail->contentsMargins().left() + rail->contentsMargins().right());
    auto *navLayout = new QVBoxLayout(rail);
    navLayout->setContentsMargins(0, 12, 0, 12);
    navLayout->setSpacing(4);
    logo_ = new IconView(30);
    logo_->setFixedSize(44, 44);
    logo_->setAccessibleName(tr("AshDesk 极帧"));
    navLayout->addWidget(logo_, 0, Qt::AlignHCenter);
    navLayout->addSpacing(8);
    auto *group = new QButtonGroup(this);
    const QList<QPair<QString, QString>> items{{tr("主页"), "home"},
                                               {tr("设备列表"), "devices"},
                                               {tr("基础设置", "nav"), "settings"},
                                               {tr("高级设置", "nav"), "advanced"},
                                               {tr("账号"), "account"}};
    for (int i = 0; i < items.size(); ++i) {
        auto *item = new NavButton(items[i].first, items[i].second, NavButton::Shape::Rail);
        item->setObjectName(QString("nav%1").arg(i));
        group->addButton(item, i);
        // 账号放在最下面，同连接状态挨着
        if (i == kAccountPage) navLayout->addStretch();
        navLayout->addWidget(item, 0, Qt::AlignHCenter);
        navigation_.append(item);
    }
    railStatus_ = new RailStatus;
    navLayout->addWidget(railStatus_);
    body->addWidget(rail);

    auto *column = new QVBoxLayout;
    column->setSpacing(0);
    pages_ = new QStackedWidget;
    pages_->setObjectName("pages");
    const QList<QWidget *> content{buildHome(), buildDevices(), buildBasicSettings(), buildAdvancedSettings(), buildAccount()};
    for (QWidget *page : content) {
        auto *scroll = new QScrollArea;
        scroll->setObjectName("pageScroll");
        scroll->setWidgetResizable(true);
        scroll->setWidget(page);
        seeThrough(scroll);
        page->setAutoFillBackground(false);
        pages_->addWidget(scroll);
    }
    // 历史浮层不跟着主页滚：一滚就收起
    connect(qobject_cast<QScrollArea *>(pages_->widget(kHomePage))->verticalScrollBar(), &QScrollBar::valueChanged, this,
            &MainWindow::closeHistoryPopup);
    column->addWidget(pages_, 1);
    status_ = new GlassPanel(GlassRole::Action, 14);
    status_->setObjectName("status");
    auto *statusLayout = new QVBoxLayout(status_);
    statusLayout->setContentsMargins(14, 6, 14, 6);
    statusLayout->setSpacing(2);
    // 不另设读屏名：设了读屏读到的就只有那个名字，状态栏上这句话本身读不出来。
    // 上一行是这次连接走到哪了、为什么没连上（客户端核心报的），下一行是界面的各种提示，两行各管各的
    clientStatus_ = label({}, "clientStatus");
    message_ = label({}, "message");
    statusLayout->addWidget(clientStatus_);
    statusLayout->addWidget(message_);
    clientStatus_->hide();
    message_->hide();
    status_->hide();
    auto *statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(2, 0, 8, 0);
    statusRow->addWidget(status_);
    column->addLayout(statusRow);
    body->addLayout(column, 1);
    setCentralWidget(surface_);
    buildConnecting();
    buildPasswordSheet();
    buildFailureSheet();
    buildSecuritySheets();
    buildAccountSheets();
    totpCopyTimer_.setSingleShot(true);
    totpCopyTimer_.setInterval(2000);
    connect(&totpCopyTimer_, &QTimer::timeout, this, [this] { copyTotp_->setText(tr("复制密钥")); });

    connect(group, &QButtonGroup::idClicked, this, &MainWindow::showPage);
    connect(&client_, &CoreProcess::changed, this, &MainWindow::updateProcesses);
    connect(&host_, &CoreProcess::changed, this, &MainWindow::updateProcesses);
    connect(&client_, &CoreProcess::output, this, [this](const QString &text) { appendUiLog(clientLogLines_, text); });
    connect(&host_, &CoreProcess::output, this, [this](const QString &text) { appendUiLog(hostLogLines_, text); });
    connect(&client_, &CoreProcess::message, this, &MainWindow::clientMessage);
    connect(&host_, &CoreProcess::message, this, &MainWindow::hostMessage);
    connect(&client_, &CoreProcess::finished, this, &MainWindow::clientFinished);
    connect(&host_, &CoreProcess::finished, this, &MainWindow::hostFinished);
    acceptProbeTimer_.setSingleShot(true);
    acceptProbeTimer_.setInterval(500);
    connect(&acceptProbeTimer_, &QTimer::timeout, this, [this] {
        if (!hostAcceptSupported_ && host_.busy() && !(host_.attached() && serviceAgent_ == QLatin1String("0"))) {
            hostAcceptCapabilityTimedOut_ = true;
            hostAccepting_ = true;
            offlinePendingAccept_.reset();
            updateAllowRemoteControl();
            showStatus();
        }
    });
    acceptAckTimer_.setSingleShot(true);
    acceptAckTimer_.setInterval(1500);
    connect(&acceptAckTimer_, &QTimer::timeout, this, [this] {
        if (acceptAckInFlight_) {
            acceptAckInFlight_ = false;
            hostAcceptSupported_ = false;
            hostAcceptCapabilityTimedOut_ = true;
            hostAccepting_ = true;
            offlinePendingAccept_.reset();
            updateAllowRemoteControl();
            showStatus();
        }
    });
    constexpr int kTrustRefreshMs = 3600 * 1000;
    pairedTrustTimer_.setInterval(kTrustRefreshMs);
    connect(&pairedTrustTimer_, &QTimer::timeout, this, &MainWindow::refreshPairedTrustStates);
    pairedTrustTimer_.start();
    // 没装服务时每次只是一次打开失败
    constexpr int kServiceRetryMs = 2000;
    // 设置里没写服务名时看环境变量 ASHDESK_SERVICE_NAME：界面测试靠它把所有窗口指到一个不存在的服务上。
    // 装着真服务的机器上，测试里的窗口不能接到它——接上了，测试点的吊销、设固定密码就发给真的主机了
    serviceName_ = settings_.value("serviceName", qEnvironmentVariable("ASHDESK_SERVICE_NAME", QStringLiteral("AshDeskSvc"))).toString();
    const auto attachService = [this] {
        if (!host_.busy() && !closing_ && !exiting_ && !serviceUninstalling_) attachHost();
    };
    serviceTimer_.setInterval(kServiceRetryMs);
    connect(&serviceTimer_, &QTimer::timeout, this, attachService);
    serviceTimer_.start();
    QTimer::singleShot(0, this, attachService);
    connect(&client_, &CoreProcess::launched, this, [this] {
        // 密码、动态码不进命令行（--password - / --totp -）：核心起来以后从 stdin 按「动态码、密码」的顺序各读一行，每行最多等 10 s
        if (!pendingTotp_.isEmpty()) {
            client_.send(std::exchange(pendingTotp_, {}));
        }
        if (!pendingPassword_.isEmpty()) {
            client_.send(std::exchange(pendingPassword_, {}));
        }
        if (!numberTrial_) {
            rememberPending();
        }
        // 会话窗口到第一帧才出来，那时它要自己到前台
        client_.allowForeground();
    });
    connect(&host_, &CoreProcess::launched, this, [this] {
        // Linux 上 QProcess::start() 刚返回时可能还在 Starting 状态，totp-reset 需等进程真正启动后再写入 stdin
        if (std::exchange(pendingHostTotpReset_, false)) {
            host_.send(QStringLiteral("totp-reset"));
        }
    });
    connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { applyTheme(); });
    connect(qApp, &QApplication::focusChanged, this, [](QWidget *previous, QWidget *current) {
        markFocusVisible(previous, false);
        if (current) markFocusVisible(current, current->window()->testAttribute(Qt::WA_KeyboardFocusChange));
    });
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    connect(qApp->styleHints()->accessibility(), &QAccessibilityHints::contrastPreferenceChanged, this,
            [this] { applyTheme(); });
#endif
    deviceBook_.load(settings_);
    revokeGuard_ = new PairedRevokeGuard(
        &deviceBook_,
        PairedRevokeGuard::Transport{
            [this] { return host_.attached(); },
            [this] { return serviceAgent_; },
            [this] { return host_.busy(); },
            [this](const QString &cmd) {
                if (!host_.busy()) return false;
                host_.send(cmd);
                return true;
            },
            [this](const QStringList &args, std::function<void(int exitCode, const QString &error)> done) {
                const auto errorOut = std::make_shared<QString>();
                const QPointer<MainWindow> self(this);
                runHostTool(args,
                            [errorOut](const CoreMessage &reply) {
                                if (reply.topic == QLatin1String("revoked")) {
                                    *errorOut = reply.value(QStringLiteral("error"));
                                }
                            },
                            [self, errorOut, done = std::move(done)](int code) {
                                if (!self) return;
                                done(code, *errorOut);
                            });
            },
        },
        this);
    connect(revokeGuard_, &PairedRevokeGuard::pendingChanged, this, [this](const QString &recordKey, bool busy) {
        if (busy) revokingKeys_.insert(recordKey);
        else revokingKeys_.remove(recordKey);
        refreshDeviceViews();
    });
    connect(&deviceBook_, &DeviceBook::groupRenamed, this, [this](const QString &oldName, const QString &newName) {
        groupFilter_.onGroupRenamed(oldName, newName);
        deviceBook_.save(settings_);
    });
    connect(&deviceBook_, &DeviceBook::groupDeleted, this, [this](const QString &deletedName) {
        groupFilter_.onGroupDeleted(deletedName);
        deviceBook_.save(settings_);
    });
    connect(&deviceBook_, &DeviceBook::groupsChanged, this, [this] {
        updateGroupFilterButton();
        refreshDeviceViews();
    });
    bindSettings();
    buildTray();
    setDeviceViewMode(options_.deviceView);
    updateGroupFilterButton();
    outgoingHistory_ = loadHistoryTsv(outgoingHistoryPath(), HistoryDirection::Out, QDateTime::currentSecsSinceEpoch(), true);
    for (const ConnectionRecord &rec : std::as_const(outgoingHistory_)) {
        nextOutgoingSeq_ = std::max(nextOutgoingSeq_, rec.seq + 1);
    }
    incomingHistory_ = loadHistoryTsv(incomingHistoryPath(), HistoryDirection::In);
    rebuildHistoryView(true);

    updatePill_ = new QPushButton(surface_);
    updatePill_->setObjectName("updatePill");
    updatePill_->setCursor(Qt::PointingHandCursor);
    updatePill_->hide();
    updatePillBar_ = new QProgressBar(updatePill_);
    updatePillBar_->setObjectName("updatePillProgress");
    updatePillBar_->setRange(0, 100);
    updatePillBar_->setTextVisible(false);
    updatePillBar_->setAttribute(Qt::WA_TransparentForMouseEvents);
    updatePillBar_->hide();
    connect(updatePill_, &QPushButton::clicked, this, &MainWindow::onUpdateActionTriggered);

    updateToast_ = new GlassPanel(GlassRole::Popup, 16, surface_);
    updateToast_->setObjectName("updateToast");
    updateToast_->installEventFilter(this);
    updateToast_->hide();
    {
        auto *toastLayout = new QHBoxLayout(updateToast_);
        toastLayout->setContentsMargins(14, 10, 10, 10);
        toastLayout->setSpacing(10);
        updateToastIcon_ = new IconView(18);
        updateToastText_ = label({}, "updateToastText");
        updateToastNotes_ = button(tr("看看改了什么"), "updateToastNotes");
        updateToastClose_ = button({}, "updateToastClose");
        updateToastClose_->setAccessibleName(tr("关闭"));
        updateToastClose_->setToolTip(tr("关闭"));
        toastLayout->addWidget(updateToastIcon_, 0, Qt::AlignVCenter);
        toastLayout->addWidget(updateToastText_, 1);
        toastLayout->addWidget(updateToastNotes_);
        toastLayout->addWidget(updateToastClose_);
        connect(updateToastNotes_, &QPushButton::clicked, this, [this] {
            const QString url = releaseNotesTagUrl(QStringLiteral(ASHDESK_VERSION_STRING));
            if (!url.isEmpty()) openExternalUrl(QUrl(url));
        });
        connect(updateToastClose_, &QPushButton::clicked, this, &MainWindow::hidePostUpdateToast);
    }
    updateToastTimer_.setSingleShot(true);
    updateToastTimer_.setInterval(8000);
    connect(&updateToastTimer_, &QTimer::timeout, this, &MainWindow::hidePostUpdateToast);

    lanToast_ = new GlassPanel(GlassRole::Popup, 16, surface_);
    lanToast_->setObjectName("lanToast");
    lanToast_->installEventFilter(this);
    lanToast_->hide();
    {
        auto *lanToastLayout = new QHBoxLayout(lanToast_);
        lanToastLayout->setContentsMargins(14, 10, 10, 10);
        lanToastLayout->setSpacing(10);
        lanToastIcon_ = new IconView(18);
        lanToastText_ = label({}, "lanToastText");
        lanToastDismiss_ = button(tr("知道了"), "lanToastDismiss");
        lanToastLayout->addWidget(lanToastIcon_, 0, Qt::AlignVCenter);
        lanToastLayout->addWidget(lanToastText_, 1);
        lanToastLayout->addWidget(lanToastDismiss_);
        connect(lanToastDismiss_, &QPushButton::clicked, this, &MainWindow::hideLanToast);
    }
    lanToastTimer_.setSingleShot(true);
    lanToastTimer_.setInterval(4000);
    connect(&lanToastTimer_, &QTimer::timeout, this, &MainWindow::hideLanToast);

    lanDiscovery_.configure(coreProgram(false), options_.port);
    lanDiscovery_.setLocalIdentity(hostNumber_, options_.port);
    connect(&lanDiscovery_, &LanDiscoveryController::devicesChanged, this, [this] {
        if (devTab_ == 3) refreshDeviceViews();
    });
    connect(&lanDiscovery_, &LanDiscoveryController::scanningChanged, this, [this] {
        if (devTab_ == 3) refreshDeviceViews();
    });

    restoreGuardPollTimer_.setSingleShot(true);
    restoreGuardPollTimer_.setInterval(ProbeController::kRestoreGuardMs);
    connect(&restoreGuardPollTimer_, &QTimer::timeout, this, &MainWindow::updatePresencePolling);

    probeController_.setCustomRendezvousServer(!isBuiltInServer(options_.rendezvous));
    const QPointer<MainWindow> probeSelf(this);
    probeController_.setProbeRunner(
        [probeSelf](const QStringList &batch,
                    std::function<void(const ProbeController::ProbeReply &)> onReply,
                    std::function<void()> onDone) {
            if (!probeSelf) {
                if (onDone) onDone();
                return;
            }
            QStringList args{QStringLiteral("--probe"), batch.join(',')};
            if (const QString relay = probeSelf->options_.relayServer.trimmed(); !relay.isEmpty()) {
                args << QStringLiteral("--relay") << relay;
            }
            if (const QString skey = effectiveServerKey(probeSelf->options_); !skey.isEmpty()) {
                args << QStringLiteral("--server-key") << skey;
            }
            appendProxyArguments(args, probeSelf->options_,
                                 QDir::toNativeSeparators(QDir(probeSelf->dataDirectory_).filePath(QStringLiteral("proxy.dpapi"))));
            appendTransportArguments(args, probeSelf->options_);
            args << QStringLiteral("--ui-control");
            probeSelf->runCoreTool(
                probeSelf->coreProgram(false), args,
                [probeSelf, onReply](const CoreMessage &probe) {
                    if (probe.topic == "server-key" && probeSelf) {
                        probeSelf->serverKeyWrong_ = (probe.value("ok") == "0");
                        probeSelf->updateServerKeyState();
                    } else if (probe.topic == "probe" && onReply) {
                        onReply({probe.value("addr"), probe.value("online") == "1", probe.value("known") != "0",
                                 probe.value("busy") == "1", probe.value("name")});
                    }
                },
                [probeSelf, onDone](int) {
                    if (!probeSelf) return;
                    QMetaObject::invokeMethod(
                        probeSelf,
                        [onDone] {
                            if (onDone) onDone();
                        },
                        Qt::QueuedConnection);
                });
        });
    connect(&probeController_, &ProbeController::targetsUpdated, this, &MainWindow::onProbeTargetsUpdated);
    connect(&probeController_, &ProbeController::viewportSettled, this, [this] { syncProbeTargets(false); });
    const QPointer<MainWindow> wakeSelf(this);
    wakeController_.setWakeRunner(
        [wakeSelf](const QString &recordKey, std::function<void(const WakeController::WakeAck &)> onAck) {
            if (!wakeSelf) return;
            const DeviceRecord *rec = wakeSelf->deviceBook_.findByKey(recordKey);
            if (!rec || !rec->canWake()) {
                if (onAck) onAck({false, false, 0, QStringLiteral("unknown")});
                return;
            }
            QString digits;
            const QString rdv = parseNumber(rec->connectTarget, digits) > 0
                                    ? signalServer(wakeSelf->options_)
                                    : QString();
            const auto result = std::make_shared<WakeController::WakeAck>();
            wakeSelf->runCoreTool(
                wakeSelf->coreProgram(false),
                wakeArguments(rec->connectTarget, rec->macAddress, rec->broadcastAddr, rdv, wakeSelf->dataDirectory_),
                [result](const CoreMessage &msg) {
                    if (msg.topic == "wol") {
                        result->ok = msg.value("ok") == "1";
                        result->local = msg.value("local") == "1";
                        result->relay = msg.value("relay").toInt();
                        result->status = msg.value("status");
                    }
                },
                [wakeSelf, result, onAck](int) {
                    if (!wakeSelf || !onAck) return;
                    onAck(*result);
                });
        });
    wakeController_.setProbeHandler([this](const QString &probeTarget) {
        probeController_.probeNow({probeTarget}, ProbeController::ProbeReason::WakePolling);
    });
    connect(&wakeController_, &WakeController::peerWakeDisabled, this, [this](const QString &key) {
        if (deviceBook_.updateWakeInfo(key, false, {}, {})) {
            deviceBook_.save(settings_);
        }
        refreshDeviceViews();
    });
    connect(&wakeController_, &WakeController::stateChanged, this, [this](const QString &) { refreshDeviceViews(); });
    connect(&wakeController_, &WakeController::wakeSucceeded, this, [this](const QString &) { refreshDeviceViews(); });
    if (homeDevicesView_ && homeDevicesView_->scrollArea()) {
        connect(homeDevicesView_->scrollArea()->verticalScrollBar(), &QScrollBar::valueChanged, &probeController_,
                &ProbeController::notifyViewportChanged);
    }
    if (devicesView_ && devicesView_->scrollArea()) {
        connect(devicesView_->scrollArea()->verticalScrollBar(), &QScrollBar::valueChanged, &probeController_,
                &ProbeController::notifyViewportChanged);
    }

    updateController_.configure(updaterProgram(), QDir(dataDirectory_).filePath(QStringLiteral("updates")),
                                effectiveInstallDirectory(), serviceName_);
    connect(&updateController_, &UpdateController::stateChanged, this, &MainWindow::syncUpdateUi);
    connect(&updateController_, &UpdateController::checkNoteChanged, this, &MainWindow::syncUpdateUi);
    connect(&updateController_, &UpdateController::verifyFailed, this, &MainWindow::showUpdateVerifyAlert);
    connect(&updateController_, &UpdateController::stagedReady, this, &MainWindow::onUpdateStagedReady);
    updateController_.setInitialPreferences(options_.autoCheckUpdate, options_.autoUpdateAfterSession);
#ifdef Q_OS_MACOS
    qApp->installEventFilter(this);
#endif

    applyTheme();
    syncUpdateUi();
    checkPostUpdateStatus();
    refreshDeviceViews();
    syncProbeTargets(false);
    updateProcesses();
    restoreAccountSession();
    showPage(kHomePage);
    updatePresencePolling();
    restoreGeometry(settings_.value("window/geometry").toByteArray());
    if (!QFileInfo(coreProgram(false)).isExecutable())
        message(tr("此安装没有远程核心；界面、设备收藏与设置可用。"));
}

MainWindow::~MainWindow() {
#ifdef Q_OS_MACOS
    if (qApp) qApp->removeEventFilter(this);
#endif
    if (totpProcess_) {
        totpProcess_->disconnect(this);
        if (totpProcess_->state() != QProcess::NotRunning) {
            totpProcess_->kill();
            totpProcess_->waitForFinished(1000);
        }
    }
    if (!totpPendingPath_.isEmpty()) QFile::remove(totpPendingPath_);
    wipe(totpRawSecret_);
    for (ClientSlot *slot : std::as_const(extraClients_)) {
        if (slot && slot->process) slot->process->disconnect(this);
    }
    qDeleteAll(extraClients_);
    extraClients_.clear();
}

QPushButton *MainWindow::iconButton(const QString &text, const QString &name, const char *role, const QString &symbol) {
    auto *widget = button(text, name, role);
    widget->setIconSize(QSize(kButtonIcon, kButtonIcon));
    icons_.append({widget, symbol});
    return widget;
}

QWidget *MainWindow::buildHome() {
    auto *page = new QWidget;
    auto *layout = pageLayout(page, {});
    homeTop_ = new QBoxLayout(QBoxLayout::LeftToRight);
    // 卡片四周留着玻璃的阴影边距，两张之间不再另加间距
    homeTop_->setSpacing(0);
    layout->addLayout(homeTop_);

    auto *mine = new GlassPanel(GlassRole::Action, 20);
    mine->setObjectName("thisDevice");
    mine->setAccessibleName(tr("本设备"));
    homeTop_->addWidget(mine, 1);
    auto *card = new QVBoxLayout(mine);
    card->setContentsMargins(18, 16, 18, 18);
    card->setSpacing(12);
    auto *cardHead = new QHBoxLayout;
    cardHead->setContentsMargins(0, 0, 0, 0);
    cardHead->setSpacing(8);
    cardHead->addWidget(label(tr("本设备"), "cardTitle"), 1);
    auto *allowLabel = label(tr("允许远程控制"), "muted");
    allowLabel->setObjectName("allowRemoteLabel");
    allowRemote_ = toggleSwitch("allowRemote", {}, true);
    allowRemote_->setAccessibleName(tr("允许远程控制本机"));
    allowRemote_->setToolTip(tr("允许远程控制本机"));
    cardHead->addWidget(allowLabel, 0, Qt::AlignVCenter);
    cardHead->addWidget(allowRemote_, 0, Qt::AlignVCenter);
    card->addLayout(cardHead);
    connect(allowRemote_, &QCheckBox::clicked, this, &MainWindow::setRemoteControlAllowed);

    localName_ = label(QHostInfo::localHostName(), "hostName");
    localName_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    card->addWidget(localName_);
    // 对方按地址连时用得上的（CD10）：IPv4 和 IPv6 都列。不列链路本地（要带接口号）和 IPv6 的临时地址（过几个小时就换）
    QStringList addresses;
    for (const QNetworkInterface &face : QNetworkInterface::allInterfaces()) {
        if (!(face.flags() & QNetworkInterface::IsUp)) continue;
        for (const QNetworkAddressEntry &entry : face.addressEntries()) {
            const QHostAddress ip = entry.ip();
            if (!ip.isLoopback() && !ip.isLinkLocal() && !entry.isTemporary()) addresses << ip.toString();
        }
    }
    localAddress_ = label(addresses.isEmpty() ? tr("没有可用的网络地址") : addresses.join(" · "), "muted");
    localAddress_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    localAddress_->setAccessibleName(tr("本机网络地址"));
    card->addWidget(localAddress_);

    const QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    // 主机在跑并且登记了号码时，机器名和地址换成本机设备代码和临时密码（showLocal）
    localNumber_ = new QWidget;
    localNumber_->setObjectName("localNumber");
    auto *numberStack = new QVBoxLayout(localNumber_);
    numberStack->setContentsMargins(0, 0, 0, 0);
    numberStack->setSpacing(10);

    auto *codeCaption = label(tr("设备代码"), "fieldCaption");
    numberStack->addWidget(codeCaption);
    auto *codeRow = new QHBoxLayout;
    codeRow->setContentsMargins(0, 0, 0, 0);
    codeRow->setSpacing(kLocalNumberSpacing);
    localCode_ = label({}, "localCode");
    QFont codeFont = monoFont;
    codeFont.setPixelSize(30);
    codeFont.setWeight(QFont::DemiBold);
    localCode_->setFont(codeFont);
    localCode_->setWordWrap(false);
    localCode_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    localCode_->setAccessibleDescription(tr("本机设备代码"));
    copyNumber_ = iconButton({}, "copyNumber", "", "copy");
    copyNumber_->setFixedSize(32, 32);
    copyNumber_->setAccessibleName(tr("复制设备代码"));
    copyNumber_->setToolTip(tr("复制设备代码"));
    copyCodeTip_ = new CopyTipBadge(QStringLiteral("copyCodeTip"));
    codeRow->addWidget(localCode_, 0, Qt::AlignVCenter);
    codeRow->addWidget(copyNumber_, 0, Qt::AlignVCenter);
    codeRow->addWidget(copyCodeTip_, 0, Qt::AlignVCenter);
    codeRow->addStretch(1);
    numberStack->addLayout(codeRow);

    passwordRow_ = new QWidget;
    passwordRow_->setObjectName("localPasswordRow");
    auto *pwStack = new QVBoxLayout(passwordRow_);
    pwStack->setContentsMargins(0, 0, 0, 0);
    pwStack->setSpacing(4);
    pwStack->addWidget(label(tr("临时密码"), "fieldCaption"));
    auto *pwLine = new QHBoxLayout;
    pwLine->setContentsMargins(0, 0, 0, 0);
    pwLine->setSpacing(kLocalNumberSpacing);
    localPassword_ = label({}, "localPassword");
    QFont pwFont = monoFont;
    pwFont.setPixelSize(22);
    pwFont.setWeight(QFont::DemiBold);
    localPassword_->setFont(pwFont);
    localPassword_->setWordWrap(false);
    localPassword_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    localPassword_->setAccessibleDescription(tr("临时密码"));
    localPassword_->setToolTip(tr("临时密码"));
    showPassword_ = button({}, "showPassword");
    showPassword_->setIconSize(QSize(kButtonIcon, kButtonIcon));
    showPassword_->setFixedSize(32, 32);
    showPassword_->setCheckable(true);
    showPassword_->setChecked(true);
    showPassword_->setAccessibleName(tr("隐藏密码"));
    showPassword_->setToolTip(tr("隐藏密码"));
    copyBoth_ = iconButton({}, "copyBoth", "", "copy");
    copyBoth_->setFixedSize(32, 32);
    copyBoth_->setAccessibleName(tr("复制设备代码和密码"));
    copyBoth_->setToolTip(tr("复制设备代码和密码"));
    newPassword_ = iconButton({}, "newPassword", "", "refresh");
    newPassword_->setFixedSize(32, 32);
    newPassword_->setAccessibleName(tr("更换密码"));
    newPassword_->setToolTip(tr("更换密码"));
    copyBothTip_ = new CopyTipBadge(QStringLiteral("copyBothTip"));
    pwLine->addWidget(localPassword_, 0, Qt::AlignVCenter);
    pwLine->addWidget(showPassword_, 0, Qt::AlignVCenter);
    pwLine->addWidget(copyBoth_, 0, Qt::AlignVCenter);
    pwLine->addWidget(newPassword_, 0, Qt::AlignVCenter);
    pwLine->addWidget(copyBothTip_, 0, Qt::AlignVCenter);
    pwLine->addStretch(1);
    pwStack->addLayout(pwLine);
    numberStack->addWidget(passwordRow_);

    noPasswordRow_ = new QWidget;
    noPasswordRow_->setObjectName("localNoPasswordRow");
    auto *noPwStack = new QVBoxLayout(noPasswordRow_);
    noPwStack->setContentsMargins(0, 0, 0, 0);
    noPwStack->setSpacing(4);
    noPwStack->addWidget(label(tr("密码"), "fieldCaption"));
    auto *noPwLine = new QHBoxLayout;
    noPwLine->setContentsMargins(0, 0, 0, 0);
    noPwLine->setSpacing(8);
    noPasswordText_ = label({}, "noPasswordText");
    noPasswordText_->setProperty("role", "subtitle");
    noPasswordBtn_ = button({}, "noPasswordBtn");
    noPwLine->addWidget(noPasswordText_, 0, Qt::AlignVCenter);
    noPwLine->addWidget(noPasswordBtn_, 0, Qt::AlignVCenter);
    noPwLine->addStretch(1);
    noPwStack->addLayout(noPwLine);
    noPasswordRow_->hide();
    numberStack->addWidget(noPasswordRow_);

    card->addWidget(localNumber_);
    localNumber_->hide();
    connect(copyNumber_, &QPushButton::clicked, this, &MainWindow::copyDeviceCode);
    connect(copyBoth_, &QPushButton::clicked, this, &MainWindow::copyCodeAndPassword);
    connect(showPassword_, &QPushButton::toggled, this, [this] { showLocal(); });
    connect(newPassword_, &QPushButton::clicked, this, [this] { host_.send(QStringLiteral("password new")); });
    connect(noPasswordBtn_, &QPushButton::clicked, this, [this] { openAdvancedSection(AdvancedSection::Security); });

    card->addStretch();
    hostDetail_ = label({}, "hostDetail");
    card->addWidget(hostDetail_);
    hostSessionDuration_ = label({}, "hostDuration");
    hostSessionDuration_->setProperty("role", "subtitle");
    hostSessionDuration_->hide();
    card->addWidget(hostSessionDuration_);
    // 正连着时显示被控会话操作：密码连接可信任设备、随时调整本次会话 8 项权限（与 D-2 引擎顶条并存）
    auto *hostActions = new FlowLayout(8);
    trustDevice_ = button(tr("信任这台设备"), "trustDevice");
    sessionPermsBtn_ = button(tr("这次会话的权限…"), "sessionPermsBtn");
    pauseHostInputBtn_ = button(tr("暂停对方键鼠"), "pauseHostInput");
    hostActions->addWidget(trustDevice_);
    hostActions->addWidget(sessionPermsBtn_);
    hostActions->addWidget(pauseHostInputBtn_);
    card->addLayout(hostActions);
    trustDevice_->hide();
    sessionPermsBtn_->hide();
    pauseHostInputBtn_->hide();

    // 经中转来的会话没打通直连、本机在 NAT 后面、端口映射关着（@ui punch，#13e）：问一次要不要开
    portMapAsk_ = new QFrame;
    portMapAsk_->setObjectName("portMapAsk");
    {
        auto *askLayout = new QVBoxLayout(portMapAsk_);
        askLayout->setContentsMargins(12, 10, 12, 10);
        askLayout->setSpacing(8);
        auto *askTop = new QHBoxLayout;
        askTop->setSpacing(8);
        portMapAskIcon_ = new IconView(16);
        auto *askText = label(tr("有人经服务器中转连进来，没能直连。打开「端口映射」后，外面的设备也许能直接连进来，画面更流畅"),
                              "portMapAskText");
        askText->setWordWrap(true);
        askTop->addWidget(portMapAskIcon_, 0, Qt::AlignTop);
        askTop->addWidget(askText, 1);
        askLayout->addLayout(askTop);
        auto *askButtons = new QHBoxLayout;
        askButtons->setSpacing(8);
        askButtons->addStretch(1);
        auto *askNo = button(tr("不用了"), "portMapAskNo");
        auto *askYes = button(tr("打开端口映射"), "portMapAskYes", "primary");
        askButtons->addWidget(askNo);
        askButtons->addWidget(askYes);
        askLayout->addLayout(askButtons);
        connect(askNo, &QPushButton::clicked, this, [this] {
            portMapAsk_->hide();
            options_.portMapAsked = true;
            options_.save(settings_);              // 只记下问过了：不弹“设置已保存”
        });
        connect(askYes, &QPushButton::clicked, this, [this] {
            portMapAsk_->hide();
            options_.portMapAsked = true;
            portMapSwitch_->setChecked(true);      // 发 toggled：和拨开关一样
            message(tr("已打开端口映射；在「高级设置 → 传输」里可以关掉"));
        });
    }
    portMapAsk_->hide();
    card->addWidget(portMapAsk_);

    auto *state = new QHBoxLayout;
    state->setContentsMargins(0, 0, 0, 0);
    state->setSpacing(8);
    hostStatusDot_ = new HostStatusDot;
    hostStatus_ = label({}, "hostStatus");
    hostModeChip_ = label({}, "hostModeChip");
    hostModeChip_->hide();
    startHost_ = button(tr("重新启动"), "startHost");
    startHost_->setProperty("role", "");
    installToMachineBtn_ = button(tr("安装到本机…"), "installToMachine");
    installToMachineBtn_->setToolTip(tr("安装 AshDesk 服务与驱动到本机"));
    installToMachineBtn_->hide();
    hostCardLink_ = button(tr("被控设置"), "hostSettings", "link");
    hostCardLink_->setCursor(Qt::PointingHandCursor);
    state->addWidget(hostStatusDot_, 0, Qt::AlignVCenter);
    state->addWidget(hostStatus_, 0, Qt::AlignVCenter);
    state->addWidget(hostModeChip_, 0, Qt::AlignVCenter);
    state->addWidget(startHost_, 0, Qt::AlignVCenter);
    state->addStretch(1);
    state->addWidget(installToMachineBtn_, 0, Qt::AlignVCenter);
    state->addWidget(hostCardLink_, 0, Qt::AlignVCenter);
    card->addLayout(state);
    // 被控中下面一行一项，和状态字左对齐。对方的设备名最长 47 字节，不带空格时折不了行：横向不占宽，超出的截掉，不撑宽窗口
    hostPeerLines_ = label({}, "hostPeerLines");
    hostPeerLines_->setProperty("role", "subtitle");
    hostPeerLines_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    hostPeerLines_->setContentsMargins(hostStatusDot_->minimumWidth() + state->spacing(), 0, 0, 0);
    hostPeerLines_->hide();
    card->addWidget(hostPeerLines_);

    connect(startHost_, &QPushButton::clicked, this, [this] { startHost(Pairing::None); });
    connect(installToMachineBtn_, &QPushButton::clicked, this, &MainWindow::openInstallDialog);
    connect(trustDevice_, &QPushButton::clicked, this, &MainWindow::trustPeer);
    connect(sessionPermsBtn_, &QPushButton::clicked, this, &MainWindow::openSessionPermissionsDialog);
    connect(pauseHostInputBtn_, &QPushButton::clicked, this, [this] { host_.send(QStringLiteral("pause toggle")); });
    connect(hostCardLink_, &QPushButton::clicked, this, [this] {
        openAdvancedSection(hostCardLinkTarget_ == HostCardLinkTarget::Security ? AdvancedSection::Security
                                                                               : AdvancedSection::Permissions);
    });

    auto *remote = new GlassPanel(GlassRole::Action, 20);
    remote->setObjectName("remoteControl");
    remote->setAccessibleName(tr("远程控制"));
    homeTop_->addWidget(remote, 1);
    auto *remoteCard = new QVBoxLayout(remote);
    remoteCard->setContentsMargins(18, 16, 18, 18);
    remoteCard->setSpacing(12);
    remoteCard->addWidget(label(tr("远程控制"), "cardTitle"));
    // 地址栏和「连接」一行，报错在下面一行（.peer、.field-err）
    auto *peer = new QVBoxLayout;
    peer->setSpacing(6);
    auto *peerRow = new QHBoxLayout;
    peerRow->setSpacing(8);
    address_ = new QLineEdit;
    address_->setObjectName("address");
    address_->setAccessibleName(tr("对方设备代码或 IP 地址"));
    address_->setPlaceholderText(address_->accessibleName());
    address_->installEventFilter(this);
    // 时钟按钮在地址栏里面靠右（.peer-hist），地址栏右边留着它的位置。点它时焦点落在地址栏上
    historyButton_ = button({}, "addressHistory");
    historyButton_->setCheckable(true);
    historyButton_->setCursor(Qt::ArrowCursor);
    historyButton_->setIconSize(QSize(16, 16));
    historyButton_->setAccessibleName(tr("最近连过的设备"));
    historyButton_->setToolTip(historyButton_->accessibleName());
    auto *inside = new QHBoxLayout(address_);
    inside->setContentsMargins(0, 0, 6, 0);
    inside->addStretch();
    inside->addWidget(historyButton_);
    connect_ = button(tr("连接"), "connect", "primary");
    peerRow->addWidget(address_, 1);
    peerRow->addWidget(connect_);
    peer->addLayout(peerRow);
    addressErrorRow_ = new QWidget;
    auto *problem = new QHBoxLayout(addressErrorRow_);
    problem->setContentsMargins(0, 0, 0, 0);
    problem->setSpacing(6);
    addressErrorIcon_ = new IconView(14);
    addressError_ = label({}, "addressError");
    problem->addWidget(addressErrorIcon_);
    problem->addWidget(addressError_, 1);
    addressErrorRow_->hide();
    peer->addWidget(addressErrorRow_);
    remoteCard->addLayout(peer);
    const auto option = [remoteCard](const QString &text, QWidget *control) {
        auto *row = new QHBoxLayout;
        row->setSpacing(12);
        auto *name = label(text, "optionLabel");
        name->setMinimumHeight(kOptionRowHeight);
        row->addWidget(name, 1);
        row->addWidget(control);
        remoteCard->addLayout(row);
    };
    // 线路要等核心能指定直连、中转才接上：先只有「自动」，另两档点不了
    auto *route = new QFrame;
    route->setObjectName("route");
    route->setAccessibleName(tr("线路"));
    auto *routes = new QHBoxLayout(route);
    routes->setContentsMargins(3, 3, 3, 3);
    routes->setSpacing(2);
    routeGroup_ = new QButtonGroup(route);
    const QList<QPair<QString, QString>> routeChoices{
        {tr("自动"), "routeAuto"}, {tr("仅直连"), "routeDirect"}, {tr("仅中转"), "routeRelay"}};
    for (int i = 0; i < routeChoices.size(); ++i) {
        QPushButton *choice = button(routeChoices[i].first, routeChoices[i].second);
        choice->setCheckable(true);
        choice->setChecked(i == 0);
        choice->setEnabled(true);
        routeGroup_->addButton(choice, i);
        routes->addWidget(choice);
        if (i == 0) routeAuto_ = choice;
        else if (i == 1) routeDirect_ = choice;
        else routeRelay_ = choice;
    }
    connect(routeGroup_, &QButtonGroup::idClicked, this, [this](int id) {
        if (routeLocked_) return;
        sessionRoute_ = static_cast<RouteMode>(std::clamp(id, 0, 2));
        if (addressErrorShown_) checkAddressInput();
    });
    option(tr("线路"), route);
    updateRouteLockState();
    // 只管这一次连接，不存进设置；回到主页时照「默认仅查看」摆（showPage）
    connectViewOnly_ = toggleSwitch("connectViewOnly", {}, options_.viewOnly);
    connectViewOnly_->setAccessibleName(tr("仅查看"));
    option(tr("仅查看"), connectViewOnly_);
    remoteCard->addStretch();
    historyPopup_ = new QFrame(surface_);
    historyPopup_->setObjectName("historyPopup");
    historyPopup_->setAccessibleName(historyButton_->accessibleName());
    historyPopup_->hide();
    auto *history = new QVBoxLayout(historyPopup_);
    history->setContentsMargins(6, 6, 6, 6);
    history->setSpacing(2);
    history->addWidget(label(tr("最近连过"), "historyCaption"));
    auto *shadow = new QGraphicsDropShadowEffect(historyPopup_);
    shadow->setBlurRadius(36);
    shadow->setOffset(0, 12);
    shadow->setColor(rgba(0, 0, 0, .18));
    historyPopup_->setGraphicsEffect(shadow);
    pressWatcher_ = new PressWatcher(
        [this](QWidget *target) {
            if (target->window() != this || target == address_ || address_->isAncestorOf(target) || target == historyPopup_ ||
                historyPopup_->isAncestorOf(target)) {
                return;
            }
            closeHistoryPopup();
            if (address_->hasFocus()) address_->clearFocus();
        },
        this);
    connect(connect_, &QPushButton::clicked, this, &MainWindow::submitAddress);
    connect(address_, &QLineEdit::returnPressed, this, &MainWindow::submitAddress);
    connect(address_, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (!text.trimmed().isEmpty()) closeHistoryPopup();
        if (addressErrorShown_ || addressWarnShown_ || text.contains(u'@')) checkAddressInput();
        else updateConnectState();
    });
    connect(historyButton_, &QPushButton::clicked, this, [this] {
        if (historyPopup_->isHidden()) openHistoryPopup();
        else closeHistoryPopup();
    });

    layout->addSpacing(12);
    auto *quickBar = new QWidget;
    quickBar->setObjectName("homeQuickBar");
    auto *quickFlow = new FlowLayout(8);
    quickBar->setLayout(quickFlow);
    const SegmentedControl homeTabsSeg = makeSegmentedControl(
        QStringLiteral("homeTabs"), tr("首页设备分类"),
        {{0, tr("最近连接"), QStringLiteral("homeTabRecent"), {}},
         {1, tr("收藏"), QStringLiteral("homeTabFav"), {}}},
        homeTab_, true);
    homeTabGroup_ = homeTabsSeg.group;
    quickFlow->addWidget(homeTabsSeg.frame);

    homeSearch_ = new QLineEdit;
    homeSearch_->setObjectName("homeSearch");
    homeSearch_->setPlaceholderText(tr("搜索设备名或设备码…"));
    homeSearch_->setAccessibleName(tr("搜索首页设备"));
    homeSearch_->setClearButtonEnabled(true);
    homeSearch_->setMinimumWidth(140);
    quickFlow->addWidget(homeSearch_);

    const SegmentedControl homeViewSeg = makeSegmentedControl(
        QStringLiteral("homeViewSeg"), tr("视图模式"),
        {{0, tr("列表"), QStringLiteral("homeViewList"), tr("列表视图")},
         {1, tr("卡片"), QStringLiteral("homeViewGrid"), tr("卡片视图")}},
        options_.deviceView, true);
    homeViewGroup_ = homeViewSeg.group;
    quickFlow->addWidget(homeViewSeg.frame);

    allDevicesLink_ = button(tr("查看全部 →"), "allDevicesLink", "link");
    quickFlow->addWidget(allDevicesLink_);
    layout->addWidget(quickBar);

    auto *homeBox = panel<QVBoxLayout>(layout, 18, {8, 6, 8, 6}, 1);
    homeDevicesView_ = new DeviceCollectionView(DeviceCollectionView::Mode::HomeQuickAccess);
    homeDevicesView_->setMinimumHeight(120);
    homeBox->addWidget(homeDevicesView_, 1);

    connect(homeTabGroup_, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
        if (!checked || homeTab_ == id) return;
        homeTab_ = id;
        refreshDeviceViews();
        syncProbeTargets(false);
    });
    connect(homeSearch_, &QLineEdit::textChanged, this, [this] {
        refreshDeviceViews();
        syncProbeTargets(false);
    });
    connect(homeViewGroup_, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
        if (checked) setDeviceViewMode(id);
    });
    connect(allDevicesLink_, &QPushButton::clicked, this, [this] { showPage(kDevicesPage); });
    connect(homeDevicesView_, &DeviceCollectionView::connectRequested, this,
            [this](const QString &key) { connectToRecordKey(key, true); });
    connect(homeDevicesView_, &DeviceCollectionView::wakeRequested, this, &MainWindow::startWakeForKey);
    connect(homeDevicesView_, &DeviceCollectionView::wakeDetailsRequested, this, &MainWindow::openWakeFailedDialog);
    connect(homeDevicesView_, &DeviceCollectionView::favoriteToggled, this, [this](const QString &key, bool favorite) {
        deviceBook_.setFavorite(key, favorite);
        deviceBook_.save(settings_);
        refreshDeviceViews();
    });
    connect(homeDevicesView_, &DeviceCollectionView::moreRequested, this, &MainWindow::openRowMoreMenu);
    connect(homeDevicesView_, &DeviceCollectionView::contextMenuRequested, this,
            [this](const QString &key, const QPoint &at, bool canConnect) {
        openRowContextMenu(homeDevicesView_, key, at, canConnect);
    });
    return page;
}

QWidget *MainWindow::buildDevices() {
    auto *page = new QWidget;
    auto *layout = pageLayout(page, {});
    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 10, 0);
    header->setSpacing(8);
    header->addWidget(label(tr("设备列表"), "pageTitle"), 1);
    addDeviceBtn_ = iconButton(tr("添加设备"), "addDevice", "", "plus");
    openPairing_ = iconButton(tr("配对"), "openPairing", "primary", "link");
    header->addWidget(addDeviceBtn_, 0, Qt::AlignTop);
    header->addWidget(openPairing_, 0, Qt::AlignTop);
    layout->addLayout(header);
    connect(openPairing_, &QPushButton::clicked, this, &MainWindow::openPairingDialog);
    connect(addDeviceBtn_, &QPushButton::clicked, this, &MainWindow::addDevice);

    auto *toolbar = new QWidget;
    toolbar->setObjectName("devicesToolbar");
    auto *toolFlow = new FlowLayout(8);
    toolbar->setLayout(toolFlow);
    const SegmentedControl devTabsSeg = makeSegmentedControl(
        QStringLiteral("devTabs"), tr("设备分类"),
        {{0, tr("全部"), QStringLiteral("devTabAll"), {}},
         {1, tr("收藏"), QStringLiteral("devTabFav"), {}},
         {2, tr("已配对"), QStringLiteral("devTabPaired"), {}},
         {3, tr("局域网"), QStringLiteral("devTabLan"), {}}},
        devTab_, true);
    devTabGroup_ = devTabsSeg.group;
    toolFlow->addWidget(devTabsSeg.frame);

    groupFilterBtn_ = button(tr("全部分组"), "groupFilterBtn");
    groupFilterBtn_->setProperty("role", "groupSelect");
    toolFlow->addWidget(groupFilterBtn_);

    groupFilterMenu_ = new GroupFilterMenu(this);
    groupFilterMenu_->hide();

    devSearch_ = new QLineEdit;
    devSearch_->setObjectName("devSearch");
    devSearch_->setPlaceholderText(tr("搜索设备名、设备码、分组或地址…"));
    devSearch_->setAccessibleName(tr("搜索设备列表"));
    devSearch_->setClearButtonEnabled(true);
    devSearch_->setMinimumWidth(150);
    toolFlow->addWidget(devSearch_);

    const SegmentedControl devViewSeg = makeSegmentedControl(
        QStringLiteral("devViewSeg"), tr("视图模式"),
        {{0, tr("列表"), QStringLiteral("devViewList"), tr("列表视图")},
         {1, tr("卡片"), QStringLiteral("devViewGrid"), tr("卡片视图")}},
        options_.deviceView, true);
    devViewGroup_ = devViewSeg.group;
    toolFlow->addWidget(devViewSeg.frame);
    layout->addWidget(toolbar);

    auto *listPanel = panel<QVBoxLayout>(layout, 18, {8, 6, 8, 6}, 1);
    devicesView_ = new DeviceCollectionView(DeviceCollectionView::Mode::FullDevices);
    listPanel->addWidget(devicesView_, 1);

    deviceRowMenu_ = new DeviceRowMenu(this);
    deviceRowMenu_->hide();
    connect(devicesView_->scrollArea()->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (deviceRowMenu_) deviceRowMenu_->hide();
    });
    connect(deviceRowMenu_, &DeviceRowMenu::openInNewWindowRequested, this, [this](const QString &key) {
        const bool inHome = pages_ && pages_->currentIndex() == kHomePage;
        connectToRecordKey(key, inHome, true);
    });
    connect(deviceRowMenu_, &DeviceRowMenu::connectRequested, this, [this](const QString &key) {
        connectToRecordKey(key, pages_ && pages_->currentIndex() == kHomePage);
    });
    connect(deviceRowMenu_, &DeviceRowMenu::connectViaRelayRequested, this, [this](const QString &key) {
        connectToRecordKey(key, pages_ && pages_->currentIndex() == kHomePage, false, RouteMode::RelayOnly);
    });
    connect(deviceRowMenu_, &DeviceRowMenu::copyIdRequested, this, &MainWindow::copyDeviceId);
    connect(deviceRowMenu_, &DeviceRowMenu::labelRequested, this, &MainWindow::promptCustomLabel);
    connect(deviceRowMenu_, &DeviceRowMenu::favoriteRequested, this, [this](const QString &key, bool favorite) {
        deviceBook_.setFavorite(key, favorite);
        deviceBook_.save(settings_);
        refreshDeviceViews();
    });
    connect(deviceRowMenu_, &DeviceRowMenu::removeFromRecentRequested, this, &MainWindow::forgetRecentDevice);
    connect(deviceRowMenu_, &DeviceRowMenu::renameRequested, this, &MainWindow::promptRenameAndGroup);
    connect(deviceRowMenu_, &DeviceRowMenu::permissionsRequested, this, [this](const QString &key) {
        const DeviceRecord *rec = deviceBook_.findByKey(key);
        if (!rec || !rec->paired) return;
        returnToPairingAfterPerm_ = false;
        openDevicePermissionsDialog(rec->paired->id, rec->displayName(), formatPermSpec(rec->paired->permsMask));
    });
    connect(deviceRowMenu_, &DeviceRowMenu::trustPeriodRequested, this, [this](const QString &key) {
        const DeviceRecord *rec = deviceBook_.findByKey(key);
        if (!rec || !rec->paired || rec->paired->temp) return;
        openTrustPeriodDialog(rec->paired->id, rec->displayName(), rec->paired->expiresUnix, rec->paired->skipTotp);
    });
    connect(deviceRowMenu_, &DeviceRowMenu::clearSavedPasswordRequested, this, [this](const QString &key) {
        if (credentialVault_ && credentialVault_->removeFixedPassword(key)) {
            message(tr("已清除保存的密码"));
        }
    });
    connect(deviceRowMenu_, &DeviceRowMenu::unpairRequested, this, &MainWindow::promptUnpairDevice);
    connect(deviceRowMenu_, &DeviceRowMenu::removeRequested, this, &MainWindow::promptRemoveDevice);

    connect(devTabGroup_, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
        if (!checked || devTab_ == id) return;
        devTab_ = id;
        groupFilterBtn_->setVisible(devTab_ != 3);
        groupFilterBtn_->setEnabled(devTab_ != 3);
        if (devTab_ == 2 && (QFileInfo(coreProgram(true)).isExecutable() || host_.attached())) {
            refreshPaired();
        }
        if (devTab_ == 3 && devicesView_) {
            devicesView_->setLoading(false);
        }
        updateLanDiscoveryState();
        refreshDeviceViews();
        syncProbeTargets(false);
        updatePresencePolling();
    });
    connect(groupFilterBtn_, &QPushButton::clicked, this, [this] {
        groupFilterMenu_->rebuild(deviceBook_.groups(), groupFilter_);
        groupFilterMenu_->move(groupFilterBtn_->mapToGlobal(QPoint(0, groupFilterBtn_->height() + 4)));
        groupFilterMenu_->show();
        groupFilterMenu_->raise();
    });
    connect(groupFilterMenu_, &GroupFilterMenu::filterSelected, this, [this](const GroupFilterState &state) {
        groupFilter_ = state;
        updateGroupFilterButton();
        refreshDeviceViews();
        syncProbeTargets(false);
    });
    connect(groupFilterMenu_, &GroupFilterMenu::manageGroupsRequested, this, &MainWindow::openManageGroupsDialog);
    connect(devSearch_, &QLineEdit::textChanged, this, [this] {
        refreshDeviceViews();
        syncProbeTargets(false);
    });
    connect(devViewGroup_, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
        if (checked) setDeviceViewMode(id);
    });
    connect(devicesView_, &DeviceCollectionView::connectRequested, this, [this](const QString &key) {
        if (devTab_ == 3) {
            if (const LanDevice *lan = findLanDeviceByKey(key)) {
                if (lan->closed) return;
                if (hasConnectingClient()) return;
                const QString epAddr = lan->endpointAddress();
                if (focusExistingClient(epAddr.toLower())) return;
                if (const QString blocked = directIpBlockedMessage(lan->ip); !blocked.isEmpty()) {
                    message(blocked);
                    return;
                }
                if (lan->busy) {
                    const Endpoint ep{lan->ip, lan->port};
                    confirmConnectIfBusy(lan->displayName(), {}, [this, ep, epAddr]() {
                        if (hasConnectingClient()) return;
                        address_->setText(epAddr);
                        sessionViewOnly_ = options_.viewOnly;
                        connectDirect(ep, {});
                    }, true);
                    return;
                }
                address_->setText(epAddr);
                sessionViewOnly_ = options_.viewOnly;
                connectDirect({lan->ip, lan->port}, {});
                return;
            }
        }
        connectToRecordKey(key, false);
    });
    connect(devicesView_, &DeviceCollectionView::wakeRequested, this, &MainWindow::startWakeForKey);
    connect(devicesView_, &DeviceCollectionView::wakeDetailsRequested, this, &MainWindow::openWakeFailedDialog);
    connect(devicesView_, &DeviceCollectionView::lanAddRequested, this, [this](const QString &key) {
        const LanDevice *lan = findLanDeviceByKey(key);
        if (!lan) return;
        const QString addedKey =
            deviceBook_.addFromLan(lan->code, lan->endpointAddress(), lan->displayName(), options_.port);
        if (addedKey.isEmpty()) return;
        deviceBook_.save(settings_);
        refreshDeviceViews();
        syncProbeTargets(false);
        if (const DeviceRecord *added = deviceBook_.findByKey(addedKey); added && !added->connectTarget.isEmpty()) {
            probeController_.probeNow({probeAddress(added->connectTarget)}, ProbeController::ProbeReason::UserAddedDevice);
        }
        showLanToast(tr("「%1」已加入列表").arg(lan->displayName()));
    });
    connect(devicesView_, &DeviceCollectionView::favoriteToggled, this, [this](const QString &key, bool favorite) {
        deviceBook_.setFavorite(key, favorite);
        deviceBook_.save(settings_);
        refreshDeviceViews();
    });
    connect(devicesView_, &DeviceCollectionView::permissionsRequested, this, [this](const QString &key) {
        const DeviceRecord *rec = deviceBook_.findByKey(key);
        if (!rec || !rec->paired) return;
        returnToPairingAfterPerm_ = false;
        openDevicePermissionsDialog(rec->paired->id, rec->displayName(), formatPermSpec(rec->paired->permsMask));
    });
    connect(devicesView_, &DeviceCollectionView::moreRequested, this, &MainWindow::openRowMoreMenu);
    connect(devicesView_, &DeviceCollectionView::contextMenuRequested, this,
            [this](const QString &key, const QPoint &at, bool canConnect) {
        openRowContextMenu(devicesView_, key, at, canConnect);
    });
    return page;
}

QList<QVBoxLayout *> MainWindow::buildSettingsPage(QWidget *page, const QString &title, const QString &navigationName,
                                                   const QString &prefix, const QList<QPair<QString, QString>> &sections) {
    auto *layout = pageLayout(page, title);
    auto *wrap = new QBoxLayout(QBoxLayout::LeftToRight);
    // 子导航右边留着玻璃的阴影边距（10），和这 8 合起来是设计稿的 18
    wrap->setSpacing(8);
    layout->addLayout(wrap);
    layout->addStretch();
    auto *subnav = new GlassPanel(GlassRole::Action, 18);
    subnav->setObjectName(prefix + "Subnav");
    subnav->setAccessibleName(navigationName);
    {
        QSizePolicy sp = subnav->sizePolicy();
        sp.setHeightForWidth(true);
        subnav->setSizePolicy(sp);
    }
    subnav->setFixedWidth(kSubnavWidth + subnav->contentsMargins().left() + subnav->contentsMargins().right());
    auto *subnavOuter = new QVBoxLayout(subnav);
    subnavOuter->setContentsMargins(4, 4, 4, 4);
    subnavOuter->setSpacing(0);
    auto *subnavBody = new QWidget;
    subnavBody->setObjectName(prefix + "SubnavBody");
    {
        QSizePolicy bsp = subnavBody->sizePolicy();
        bsp.setHeightForWidth(true);
        subnavBody->setSizePolicy(bsp);
    }
    auto *flow = new FlowLayout(4);
    flow->setSingleColumn(true);
    subnavBody->setLayout(flow);
    subnavOuter->addWidget(subnavBody);
    wrap->addWidget(subnav, 0, Qt::AlignTop);
    auto *column = new QVBoxLayout;
    column->setSpacing(8);
    wrap->addLayout(column, 1);
    auto *content = new QFrame;
    content->setObjectName(prefix + "Content");
    content->setProperty("role", "content");
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(20, 12, 20, 14);
    auto *stack = new QStackedWidget;
    stack->setObjectName(prefix + "Stack");
    contentLayout->addWidget(stack);
    column->addWidget(content);
    column->addWidget(label(tr("设置自动保存；除外观外，下次启动核心时生效。"), "muted"));
    column->addStretch();
    auto *group = new QButtonGroup(this);
    QList<QVBoxLayout *> rows;
    QList<NavButton *> navButtons;
    for (int i = 0; i < sections.size(); ++i) {
        auto *item = new NavButton(sections[i].first, sections[i].second, NavButton::Shape::Section);
        item->setObjectName(QStringLiteral("%1Nav%2").arg(prefix).arg(i));
        group->addButton(item, i);
        flow->addWidget(item);
        navButtons.append(item);
        auto *section = new QWidget;
        section->setAccessibleName(sections[i].first);
        auto *sectionLayout = new QVBoxLayout(section);
        sectionLayout->setContentsMargins(0, 0, 0, 0);
        sectionLayout->setSpacing(6);
        stack->addWidget(section);
        rows << sectionLayout;
    }
    settingsWraps_.append({wrap, subnav, subnavBody, flow, navButtons});
    // 内容面板的高度跟着打开的这一栏走：没打开的栏不算进 QStackedWidget 的高度
    const auto fitSection = [stack](int current) {
        for (int i = 0; i < stack->count(); ++i) {
            const QSizePolicy::Policy policy = (i == current) ? QSizePolicy::Preferred : QSizePolicy::Ignored;
            stack->widget(i)->setSizePolicy(policy, policy);
        }
        stack->updateGeometry();
    };
    fitSection(0);
    group->button(0)->setChecked(true);
    connect(group, &QButtonGroup::idClicked, stack, &QStackedWidget::setCurrentIndex);
    connect(stack, &QStackedWidget::currentChanged, stack, fitSection);
    return rows;
}

QWidget *MainWindow::buildBasicSettings() {
    auto *page = new QWidget;
    const QList<QVBoxLayout *> sections = buildSettingsPage(
        page, tr("基础设置"), tr("基础设置分类"), "basic",
        {{tr("画质"), "gauge"}, {tr("音频"), "volume"}, {tr("外观"), "palette"}, {tr("快捷键"), "keyboard"}, {tr("关于"), "info"}});
    QVBoxLayout *quality = sections[int(BasicSection::Quality)];
    quality->setSpacing(12);
    QVBoxLayout *hostGroup = settingsGroup(quality, "qualityHostGroup", tr("被控时（别人连我）"), &qualityHostGroup_);
    qualityHostGroup_->setVisible(QFileInfo(coreProgram(true)).isExecutable());

    const bool presetFps = (options_.fps == 60 || options_.fps == 120 || options_.fps == 144);
    const int initialFpsId = presetFps ? options_.fps : 0;
    const SegmentedControl fpsSeg = makeSegmentedControl(
        QStringLiteral("fps"), tr("帧率上限"),
        {{60, QStringLiteral("60"), QStringLiteral("fps60"), {}},
         {120, QStringLiteral("120"), QStringLiteral("fps120"), {}},
         {144, QStringLiteral("144"), QStringLiteral("fps144"), {}},
         {0, tr("自定义"), QStringLiteral("fpsCustom"), {}}},
        initialFpsId, true);
    fpsGroup_ = fpsSeg.group;

    fpsCustomInput_ = new QLineEdit(QString::number(options_.fps));
    fpsCustomInput_->setObjectName("fpsCustomInput");
    fpsCustomInput_->setFixedWidth(72);
    fpsCustomInput_->setAlignment(Qt::AlignCenter);
    fpsCustomInput_->setAccessibleName(tr("自定义帧率，30 到 144"));
    fpsCustomInput_->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("^[0-9]{0,3}$")), fpsCustomInput_));
    fpsCustomInput_->setVisible(!presetFps);

    auto *fpsControl = new QWidget;
    auto *fpsControlLayout = new QHBoxLayout(fpsControl);
    fpsControlLayout->setContentsMargins(0, 0, 0, 0);
    fpsControlLayout->setSpacing(8);
    fpsControlLayout->addWidget(fpsSeg.frame);
    fpsControlLayout->addWidget(fpsCustomInput_);
    settingsRow(hostGroup, tr("帧率上限"), fpsControl);

    fpsError_ = label(tr("帧率要在 30～144 之间"), "fpsError");
    fpsError_->setProperty("role", "fieldError");
    fpsError_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    fpsError_->hide();
    hostGroup->addWidget(fpsError_);

    bitrateSlider_ = new QSlider(Qt::Horizontal);
    bitrateSlider_->setObjectName("bitrate");
    bitrateSlider_->setRange(5, 100);
    bitrateSlider_->setSingleStep(1);
    bitrateSlider_->setPageStep(5);
    bitrateSlider_->setValue(options_.bitrate);
    bitrateSlider_->setMinimumWidth(140);
    bitrateSlider_->setMaximumWidth(240);
    bitrateSlider_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    bitrateSlider_->setAccessibleName(tr("码率上限"));
    bitrateValue_ = label(tr("%1 Mb/s").arg(options_.bitrate), "bitrateValue");
    bitrateValue_->setMinimumWidth(64);
    bitrateValue_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto *bitrateControl = new QWidget;
    auto *bitrateControlLayout = new QHBoxLayout(bitrateControl);
    bitrateControlLayout->setContentsMargins(0, 0, 0, 0);
    bitrateControlLayout->setSpacing(12);
    bitrateControlLayout->addWidget(bitrateSlider_, 1);
    bitrateControlLayout->addWidget(bitrateValue_);
    settingsRow(hostGroup, tr("码率上限"), bitrateControl);

    textTiles_ = toggleSwitch("textTiles", {}, options_.textTiles);
    hostGroup->addWidget(
        makeTwoLineSettingRow(tr("文字无损清晰"), tr("文字单独走无损编码，代码、表格、网页上的字不发虚"), textTiles_).row);

    auto *sourceSub = label(tr("默认用虚拟屏；这台电脑接着显示器时改用真实屏幕"));
    sourceSub->setProperty("role", "subtitle");
    sourceChip_ = label(tr("现在：真实屏幕"), "screenSourceChip");
    settingsSubRow(hostGroup, tr("画面来源"), sourceSub, sourceChip_);

    virtualDisplayNote_ = label({}, "muted");
    virtualDisplayNote_->setObjectName("virtualDisplayNote");
    refreshVirtualDisplayNote();
    hostGroup->addWidget(virtualDisplayNote_);

    sourceBanner_ = new QFrame;
    sourceBanner_->setObjectName("screenSourceBanner");
    {
        auto *sbLayout = new QVBoxLayout(sourceBanner_);
        sbLayout->setContentsMargins(12, 10, 12, 10);
        sbLayout->setSpacing(8);
        auto *topRow = new QHBoxLayout;
        topRow->setSpacing(8);
        sourceBannerIcon_ = new IconView(16);
        sourceBannerText_ = label({}, "screenSourceBannerText");
        sourceBannerText_->setWordWrap(true);
        topRow->addWidget(sourceBannerIcon_, 0, Qt::AlignTop);
        topRow->addWidget(sourceBannerText_, 1);
        sbLayout->addLayout(topRow);
        auto *btnRow = new QHBoxLayout;
        btnRow->setSpacing(8);
        btnRow->addStretch(1);
        sourceInstallBtn_ = button(tr("安装"), "screenSourceInstall");
        sourceRetryBtn_ = button(tr("重试"), "screenSourceRetry");
        sourceWhyBtn_ = button(tr("看原因"), "screenSourceWhy");
        sourceRestartAdminBtn_ = button(tr("以管理员身份重启"), "screenSourceRestartAdmin");
        btnRow->addWidget(sourceInstallBtn_);
        btnRow->addWidget(sourceRetryBtn_);
        btnRow->addWidget(sourceWhyBtn_);
        btnRow->addWidget(sourceRestartAdminBtn_);
        sbLayout->addLayout(btnRow);
    }
    sourceBanner_->hide();
    hostGroup->addWidget(sourceBanner_);
    allowForceVirtual_ = toggleSwitch("allowForceVirtual", {}, options_.allowForceVirtual);
    hostGroup->addWidget(
        makeTwoLineSettingRow(tr("允许对方强制用虚拟屏"),
                              tr("开着时，对方能在会话里改用虚拟屏，即使这台电脑接着显示器"), allowForceVirtual_)
            .row);
    connect(sourceInstallBtn_, &QPushButton::clicked, this, [this] { installDriver(QStringLiteral("vdisplay")); });
    connect(sourceRetryBtn_, &QPushButton::clicked, this, [this] { installDriver(QStringLiteral("vdisplay")); });
    connect(sourceWhyBtn_, &QPushButton::clicked, this, [this] {
        showDriverFailureWhy(lastDriverFailCode_, lastDriverFailTime_);
    });
    connect(sourceRestartAdminBtn_, &QPushButton::clicked, this, &MainWindow::restartAsAdministrator);
    updateScreenSourceUi();

    qualityServiceNote_ = new QFrame;
    qualityServiceNote_->setObjectName("qualityServiceNote");
    auto *qsnLayout = new QHBoxLayout(qualityServiceNote_);
    qsnLayout->setContentsMargins(12, 8, 12, 8);
    qsnLayout->setSpacing(8);
    qualityServiceIcon_ = new IconView(16);
    auto *qsnText = label(tr("主机由系统服务运行，被控时的设置重装系统服务后才生效"), "qualityServiceNoteText");
    qsnLayout->addWidget(qualityServiceIcon_, 0, Qt::AlignTop);
    qsnLayout->addWidget(qsnText, 1);
    hostGroup->addWidget(qualityServiceNote_);

    qualityPlainNote_ = label(tr("被控时的设置在下次启动主机时生效；有人连着时修改会先询问"), "qualityPlainNote");
    qualityPlainNote_->setProperty("role", "subtitle");
    hostGroup->addWidget(qualityPlainNote_);
    updateQualityServiceNote();

    QVBoxLayout *clientGroup = settingsGroup(quality, "qualityClientGroup", tr("控制别人时"), &qualityClientGroup_);
    const SegmentedControl presetSeg = makeSegmentedControl(
        QStringLiteral("qualityPreset"), tr("画质预设"),
        {{4, tr("极清"), QStringLiteral("presetMax"), {}},   // 从高到低排；号见 DesktopOptions::qualityPreset
         {5, tr("超清"), QStringLiteral("presetUltra"), {}},
         {0, tr("高清"), QStringLiteral("presetClear"), {}},
         {1, tr("清晰"), QStringLiteral("presetBalanced"), {}},
         {2, tr("流畅"), QStringLiteral("presetSmooth"), {}},
         {3, tr("极帧"), QStringLiteral("presetJizhen"), {}}},
        options_.qualityPreset, true);
    qualityPresetGroup_ = presetSeg.group;
    presetSeg.frame->setProperty("dense", true);   // 六档：按钮左右留白收窄，英文在设置子导航还在左边的窄窗口（760 起）里才放得下
    // 同 settingsRow，只是六档在英文、窄窗口里和名字放不进一行：窄了名字在上、按钮在下（setNarrowMode）
    qualityPresetRow_ = new QBoxLayout(QBoxLayout::LeftToRight);
    qualityPresetRow_->setSpacing(16);
    auto *presetName = label(tr("画质预设"), "qualityPresetName");
    presetName->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    presetName->setBuddy(presetSeg.frame);
    qualityPresetRow_->addWidget(presetName, 1, Qt::AlignVCenter);
    qualityPresetRow_->addWidget(presetSeg.frame, 0, Qt::AlignLeft);
    clientGroup->addLayout(qualityPresetRow_);

    qualityPresetNote_ = label(qualityPresetDescription(options_.qualityPreset), "qualityPresetNote");
    qualityPresetNote_->setProperty("role", "subtitle");
    clientGroup->addWidget(qualityPresetNote_);

    metered_ = toggleSwitch("metered", {}, options_.metered);
    clientGroup->addWidget(makeTwoLineSettingRow(tr("省流"), tr("用手机热点时降低码率"), metered_).row);

    shotDirLabel_ = label({}, "screenshotDirLabel");
    shotDirLabel_->setProperty("role", "subtitle");
    changeShotDirBtn_ = button(tr("更改"), "changeScreenshotDir");
    changeShotDirBtn_->setAccessibleName(tr("更改截图保存位置"));
    settingsSubRow(clientGroup, tr("截图保存到"), shotDirLabel_, changeShotDirBtn_);
    connect(changeShotDirBtn_, &QPushButton::clicked, this, [this] { chooseSaveDir(false); });

    recordDirLabel_ = label({}, "recordDirLabel");
    recordDirLabel_->setProperty("role", "subtitle");
    changeRecordDirBtn_ = button(tr("更改"), "changeRecordDir");
    changeRecordDirBtn_->setAccessibleName(tr("更改录像保存位置"));
    settingsSubRow(clientGroup, tr("录像保存到"), recordDirLabel_, changeRecordDirBtn_);
    connect(changeRecordDirBtn_, &QPushButton::clicked, this, [this] { chooseSaveDir(true); });
    updateSaveDirLabels();

    QVBoxLayout *audio = sections[int(BasicSection::Audio)];
    audio->setSpacing(12);
    QVBoxLayout *audioHostGroup = settingsGroup(audio, "audioHostGroup", tr("被控时（别人连我）"), &audioHostGroup_);
    audioHostGroup_->setVisible(QFileInfo(coreProgram(true)).isExecutable());
    audio_ = toggleSwitch("audio", tr("传输系统声音"), options_.audio);
    audioHostGroup->addWidget(audio_);

    QVBoxLayout *audioClientGroup = settingsGroup(audio, "audioClientGroup", tr("控制别人时"), &audioClientGroup_);
    microphone_ = toggleSwitch("microphone", {}, options_.microphone);
    audioClientGroup->addWidget(
        makeTwoLineSettingRow(tr("发送本机麦克风"), tr("对方需要安装虚拟声卡驱动才能放出来"), microphone_).row);

    audioOutput_ = new AudioOutputCombo([this] { refreshAudioOutputs(); });
    audioOutput_->setObjectName("audioOutput");
    audioOutput_->setMinimumWidth(140);
    audioOutput_->setMaximumWidth(280);
    audioOutput_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    settingsRow(audioClientGroup, tr("播放设备"), audioOutput_);
    refreshAudioOutputs();
    if (auto *basicStack = page->findChild<QStackedWidget *>(QStringLiteral("basicStack"))) {
        connect(basicStack, &QStackedWidget::currentChanged, this, [this](int idx) {
            if (idx == int(BasicSection::Audio)) refreshAudioOutputs();
        });
    }

    QVBoxLayout *appearance = sections[int(BasicSection::Appearance)];
    theme_ = choiceBox("theme", {tr("跟随系统"), tr("浅色"), tr("深色")}, options_.theme);
    material_ = choiceBox("material", {tr("实色"), tr("磨砂"), tr("液态玻璃"), tr("色散")}, options_.material);
    settingsRow(appearance, tr("主题"), theme_);
    settingsRow(appearance, tr("材质"), material_);
    // 语言名用各自的文字写，不随界面语言翻译
    language_ = choiceBox("language", {tr("跟随系统"), QStringLiteral("中文"), QStringLiteral("English")}, options_.language);
    settingsRow(appearance, tr("语言"), language_);
    reduceTransparency_ = toggleSwitch("reduceTransparency", tr("降低透明度"), options_.reduceTransparency);
    auto *contrastNote = label(tr("系统开了高对比度时会自动改用实色"), "muted");
    reduceTransparency_->setAccessibleDescription(contrastNote->text());
    reduceMotion_ = toggleSwitch("reduceMotion", tr("减少动态效果"), options_.reduceMotion);
    appearance->addWidget(reduceTransparency_);
    appearance->addWidget(contrastNote);
    appearance->addWidget(reduceMotion_);

    buildShortcutsSection(sections[int(BasicSection::Shortcuts)]);
    buildAboutSection(sections[int(BasicSection::About)]);
    for (QVBoxLayout *section : sections) {
        section->addStretch();
    }
    return page;
}

QWidget *MainWindow::buildAdvancedSettings() {
    auto *page = new QWidget;
    const QList<QVBoxLayout *> sections = buildSettingsPage(
        page, tr("高级设置"), tr("高级设置分类"), "adv",
        {{tr("网络"), "wifi"}, {tr("传输"), "transport"}, {tr("端口转发"), "forward"}, {tr("安全"), "shield"},
         {tr("权限"), "lock"}, {tr("连接记录"), "history"}, {tr("诊断"), "diagnose"}});
    QVBoxLayout *serversGroup = settingsGroup(sections[int(AdvancedSection::Network)], "netServersGroup", tr("服务器"));
    auto *importSub = label(tr("粘贴配置字符串或选配置文件，导入前会列出改动"));
    importSub->setProperty("role", "subtitle");
    importConfig_ = button(tr("导入配置…"), "importConfig");
    connect(importConfig_, &QPushButton::clicked, this, &MainWindow::openImportConfigDialog);
    settingsSubRow(serversGroup, tr("导入配置"), importSub, importConfig_);

    rendezvous_ = textField("rendezvous", options_.rendezvous, tr("内置服务器"));
    settingsRow(serversGroup, tr("信令服务器"), rendezvous_);
    relayServer_ = textField("relayServer", options_.relayServer, tr("自动（跟随信令服务器）"));
    settingsRow(serversGroup, tr("中继服务器"), relayServer_);

    serverKey_ = textField("serverKey", {}, tr("自建服务器的密钥"));
    {
        QFont monoFont(QStringLiteral("Consolas"));
        monoFont.setStyleHint(QFont::Monospace);
        serverKey_->setFont(monoFont);
    }
    auto *serverKeySub = label(
        tr("信令和中继共用。会话本身端到端加密，密钥防服务器被冒充，也防陌生人用你的服务器"));
    serverKeySub->setProperty("role", "subtitle");
    settingsSubRow(serversGroup, tr("服务器密钥"), serverKeySub, serverKey_);

    serverKeyMissingNote_ = new QFrame;
    serverKeyMissingNote_->setObjectName("serverKeyMissingNote");
    {
        auto *noteLayout = new QHBoxLayout(serverKeyMissingNote_);
        noteLayout->setContentsMargins(12, 8, 12, 8);
        noteLayout->setSpacing(8);
        serverKeyMissingIcon_ = new IconView(16);
        auto *noteText = label(tr("未填写服务器密钥，不校验服务器身份"), "serverKeyMissingNoteText");
        noteText->setWordWrap(true);
        noteLayout->addWidget(serverKeyMissingIcon_, 0, Qt::AlignTop);
        noteLayout->addWidget(noteText, 1);
    }
    serverKeyMissingNote_->hide();
    serversGroup->addWidget(serverKeyMissingNote_);

    serverKeyErrorNote_ = new QFrame;
    serverKeyErrorNote_->setObjectName("serverKeyErrorNote");
    {
        auto *noteLayout = new QHBoxLayout(serverKeyErrorNote_);
        noteLayout->setContentsMargins(12, 8, 12, 8);
        noteLayout->setSpacing(8);
        serverKeyErrorIcon_ = new IconView(16);
        auto *noteText = label(tr("服务器密钥不对，已停止连接"), "serverKeyErrorNoteText");
        noteText->setWordWrap(true);
        noteLayout->addWidget(serverKeyErrorIcon_, 0, Qt::AlignTop);
        noteLayout->addWidget(noteText, 1);
    }
    serverKeyErrorNote_->hide();
    serversGroup->addWidget(serverKeyErrorNote_);

    accountServer_ = textField("accountServer", options_.accountServer, tr("默认"));
    settingsRow(serversGroup, tr("账号服务器"), accountServer_);
    updateServerKeyState();

    QVBoxLayout *lanGroup = settingsGroup(sections[int(AdvancedSection::Network)], "netLanGroup", tr("局域网"));
    auto *wolSub = label(
        tr("同一局域网里有一台开着的设备时，可以把这台电脑叫醒；本机开着时也会替同一局域网里的其他设备发送唤醒信号"));
    wolSub->setProperty("role", "subtitle");
    allowWakeOnLan_ = toggleSwitch("allowWakeOnLan", {}, options_.wakeOnLan);
    allowWakeOnLan_->setAccessibleName(tr("允许网络唤醒本机"));
    allowWakeOnLan_->setAccessibleDescription(wolSub->text());
    settingsSubRow(lanGroup, tr("允许网络唤醒本机"), wolSub, allowWakeOnLan_);

    wolPowerNote_ = new QFrame;
    wolPowerNote_->setObjectName("wolPowerNote");
    {
        auto *noteLayout = new QHBoxLayout(wolPowerNote_);
        noteLayout->setContentsMargins(12, 8, 12, 8);
        noteLayout->setSpacing(8);
        wolPowerNoteIcon_ = new IconView(16);
        auto *noteText = label(tr("当前网卡尚未在系统电源管理中开启魔术包唤醒"), "wolPowerNoteText");
        noteText->setWordWrap(true);
        noteLayout->addWidget(wolPowerNoteIcon_, 0, Qt::AlignTop);
        noteLayout->addWidget(noteText, 1);
    }
    wolPowerNote_->hide();
    lanGroup->addWidget(wolPowerNote_);

    QVBoxLayout *proxyGroup = settingsGroup(sections[int(AdvancedSection::Network)], "netProxyGroup", tr("AshDesk 联网代理"));
    {
        const SegmentedControl typeSeg = makeSegmentedControl(
            QStringLiteral("proxyType"), tr("代理类型"),
            {{0, tr("不使用"), QStringLiteral("proxyOff"), {}},
             {1, QStringLiteral("SOCKS5"), QStringLiteral("proxySocks5"), {}},
             {2, QStringLiteral("HTTP"), QStringLiteral("proxyHttp"), {}},
             {3, QStringLiteral("HTTPS"), QStringLiteral("proxyHttps"), {}}},
            options_.proxyType, true);
        proxyTypeGroup_ = typeSeg.group;
        auto *typeSub = label(tr("AshDesk 连服务器和对方时走的代理，和端口转发里的 SOCKS5 端口无关"));
        typeSub->setProperty("role", "subtitle");
        typeSeg.frame->setAccessibleName(tr("代理类型"));
        proxyTypeRow_ = new QBoxLayout(QBoxLayout::LeftToRight);
        proxyTypeRow_->setSpacing(16);
        auto *typeLeft = new QVBoxLayout;
        typeLeft->setContentsMargins(0, 4, 0, 4);
        typeLeft->setSpacing(2);
        auto *typeName = label(tr("代理类型"));
        typeName->setBuddy(typeSeg.frame);
        typeLeft->addWidget(typeName);
        typeLeft->addWidget(typeSub);
        proxyTypeRow_->addLayout(typeLeft, 1);
        proxyTypeRow_->addWidget(typeSeg.frame, 0, Qt::AlignVCenter);
        proxyGroup->addLayout(proxyTypeRow_);

        proxyAddressEdit_ = textField("proxyAddress", options_.proxyAddress, tr("主机:端口，如 127.0.0.1:1080"));
        proxyAddressEdit_->setAccessibleName(tr("代理地址"));
        settingsRow(proxyGroup, tr("代理地址"), proxyAddressEdit_);

        proxyDownNote_ = new QFrame;
        proxyDownNote_->setObjectName("proxyDownNote");
        {
            auto *noteLayout = new QHBoxLayout(proxyDownNote_);
            noteLayout->setContentsMargins(12, 8, 12, 8);
            noteLayout->setSpacing(8);
            proxyDownIcon_ = new IconView(16);
            proxyDownNoteText_ = label({}, "proxyDownNoteText");
            proxyDownNoteText_->setWordWrap(true);
            noteLayout->addWidget(proxyDownIcon_, 0, Qt::AlignTop);
            noteLayout->addWidget(proxyDownNoteText_, 1);
        }
        proxyDownNote_->hide();
        proxyGroup->addWidget(proxyDownNote_);

        auto *authRow = new QWidget;
        auto *authLayout = new QHBoxLayout(authRow);
        authLayout->setContentsMargins(0, 0, 0, 0);
        authLayout->setSpacing(8);
        proxyUserEdit_ = textField("proxyUsername", options_.proxyUsername, tr("用户名（可选）"));
        proxyUserEdit_->setAccessibleName(tr("代理用户名"));
        proxyUserEdit_->setMinimumWidth(96);
        proxyUserEdit_->setMaxLength(255);
        proxyPassEdit_ = textField("proxyPassword", {}, tr("密码"));
        proxyPassEdit_->setAccessibleName(tr("代理密码"));
        proxyPassEdit_->setMinimumWidth(96);
        proxyPassEdit_->setEchoMode(QLineEdit::Password);
        proxyPassEdit_->setMaxLength(255);
        proxyPassClear_ = button(tr("清除密码"), "proxyPasswordClear");
        proxyPassClear_->setVisible(false);
        authLayout->addWidget(proxyUserEdit_, 1);
        authLayout->addWidget(proxyPassEdit_, 1);
        authLayout->addWidget(proxyPassClear_);
        settingsRow(proxyGroup, tr("认证"), authRow);

        proxyAuthNote_ = new QFrame;
        proxyAuthNote_->setObjectName("proxyAuthNote");
        {
            auto *noteLayout = new QHBoxLayout(proxyAuthNote_);
            noteLayout->setContentsMargins(12, 8, 12, 8);
            noteLayout->setSpacing(8);
            proxyAuthIcon_ = new IconView(16);
            proxyAuthNoteText_ = label(tr("代理认证失败，检查用户名和密码"), "proxyAuthNoteText");
            proxyAuthNoteText_->setWordWrap(true);
            noteLayout->addWidget(proxyAuthIcon_, 0, Qt::AlignTop);
            noteLayout->addWidget(proxyAuthNoteText_, 1);
        }
        proxyAuthNote_->hide();
        proxyGroup->addWidget(proxyAuthNote_);

        updateProxyUiState();
    }
    connect(allowWakeOnLan_, &QCheckBox::toggled, this, &MainWindow::toggleAllowWakeOnLan);

    QVBoxLayout *transportPage = sections[int(AdvancedSection::Transport)];
    QVBoxLayout *connGroup = settingsGroup(transportPage, "transConnectionGroup", tr("连接方式"));
    wsSwitch_ = toggleSwitch("useWebSocket", {}, options_.useWebSocket);
    wsSwitch_->setAccessibleName(tr("使用 WebSocket"));
    settingsRow(connGroup, tr("使用 WebSocket"), wsSwitch_);

    disableUdpSwitch_ = toggleSwitch("disableUdp", {}, options_.disableUdp);
    disableUdpSwitch_->setAccessibleName(tr("禁用 UDP"));
    settingsRow(connGroup, tr("禁用 UDP"), disableUdpSwitch_);

    tcpOnlyNote_ = new QFrame;
    tcpOnlyNote_->setObjectName("tcpOnlyNote");
    {
        auto *noteLayout = new QHBoxLayout(tcpOnlyNote_);
        noteLayout->setContentsMargins(12, 8, 12, 8);
        noteLayout->setSpacing(8);
        tcpOnlyNoteIcon_ = new IconView(16);
        tcpOnlyNoteText_ = label({}, "tcpOnlyNoteText");
        tcpOnlyNoteText_->setWordWrap(true);
        noteLayout->addWidget(tcpOnlyNoteIcon_, 0, Qt::AlignTop);
        noteLayout->addWidget(tcpOnlyNoteText_, 1);
    }
    tcpOnlyNote_->hide();
    connGroup->addWidget(tcpOnlyNote_);

    // 端口映射（#13e）：改的是用户路由器上的映射表，不能自己开，所以是开关；默认关，说明写在副标题里
    auto *portMapSub = label(tr("让路由器（UPnP / NAT-PMP / PCP）给这台电脑开一个外网端口，外面的设备更容易直接连进来；会改路由器上的设置，所以默认关"));
    portMapSub->setProperty("role", "subtitle");
    portMapSwitch_ = toggleSwitch("portMap", {}, options_.portMap);
    portMapSwitch_->setAccessibleName(tr("端口映射"));
    portMapSwitch_->setAccessibleDescription(portMapSub->text());
    settingsSubRow(connGroup, tr("端口映射"), portMapSub, portMapSwitch_);
    portMapNote_ = new QFrame;
    portMapNote_->setObjectName("portMapNote");
    {
        auto *noteLayout = new QHBoxLayout(portMapNote_);
        noteLayout->setContentsMargins(12, 8, 12, 8);
        noteLayout->setSpacing(8);
        portMapNoteIcon_ = new IconView(16);
        portMapNoteText_ = label({}, "portMapNoteText");
        portMapNoteText_->setWordWrap(true);
        noteLayout->addWidget(portMapNoteIcon_, 0, Qt::AlignTop);
        noteLayout->addWidget(portMapNoteText_, 1);
    }
    portMapNote_->hide();
    connGroup->addWidget(portMapNote_);
    connect(portMapSwitch_, &QCheckBox::toggled, this, &MainWindow::togglePortMap);

    insecureTlsSwitch_ = toggleSwitch("allowInsecureTls", {}, options_.allowInsecureTls);
    insecureTlsSwitch_->setAccessibleName(tr("允许回退到不安全的 TLS 连接"));
    settingsRow(connGroup, tr("允许回退到不安全的 TLS 连接"), insecureTlsSwitch_);

    insecureTlsNote_ = new QFrame;
    insecureTlsNote_->setObjectName("insecureTlsNote");
    {
        auto *noteLayout = new QHBoxLayout(insecureTlsNote_);
        noteLayout->setContentsMargins(12, 8, 12, 8);
        noteLayout->setSpacing(8);
        insecureTlsNoteIcon_ = new IconView(16);
        insecureTlsNoteText_ = label(tr("证书校验失败时仍会连接，连接可能被窃听或篡改"), "insecureTlsNoteText");
        insecureTlsNoteText_->setWordWrap(true);
        noteLayout->addWidget(insecureTlsNoteIcon_, 0, Qt::AlignTop);
        noteLayout->addWidget(insecureTlsNoteText_, 1);
    }
    insecureTlsNote_->hide();
    connGroup->addWidget(insecureTlsNote_);

    port_ = spinBox("port", 1, 65535, options_.port, {});
    settingsRow(connGroup, tr("默认 UDP 端口"), port_);

    QVBoxLayout *transLanGroup = settingsGroup(transportPage, "transLanGroup", tr("局域网"));
    lanDiscSwitch_ = toggleSwitch("lanDiscovery", {}, options_.lanDiscovery);
    lanDiscSwitch_->setAccessibleName(tr("局域网发现"));
    settingsRow(transLanGroup, tr("局域网发现"), lanDiscSwitch_);
    updateTransportNotes();
    updateRouteLockState();

    QVBoxLayout *forwarding = sections[int(AdvancedSection::PortForwarding)];
    buildPortForwardingSection(forwarding);

    // 高级设置 → 安全：按第 48 版设计稿 DS-06 分五组（有人来连时 / 系统服务 / 密码 / 共享密钥 / 身份）
    QVBoxLayout *security = sections[int(AdvancedSection::Security)];

    QVBoxLayout *incoming = settingsGroup(security, "secIncomingGroup", tr("有人来连时"));
    confirm_ = choiceBox("confirm", {tr("密码对了就直接连"), tr("电脑前有人时询问"), tr("每次都询问")}, options_.confirm);
    settingsRow(incoming, tr("确认方式"), confirm_);
    reconfirm_ = choiceBox("reconfirm", {tr("不确认"), tr("30 分钟"), tr("1 小时")}, options_.reconfirm);
    auto *reconfirmSub = label(tr("只问用临时密码连进来的会话"));
    reconfirmSub->setProperty("role", "subtitle");
    settingsSubRow(incoming, tr("多久再确认一次"), reconfirmSub, reconfirm_);
    auto *totpRow = new QWidget;
    auto *totpLayout = new QHBoxLayout(totpRow);
    totpLayout->setContentsMargins(0, 0, 0, 0);
    totpLayout->setSpacing(8);
    totp_ = choiceBox("totp", {tr("关"), tr("配对时"), tr("配对和每次会话")}, options_.totp);
    totp_->setMinimumWidth(130);
    totp_->setAccessibleName(tr("主机要求二次验证的时机"));
    totpSetup_ = button(tr("生成密钥…"), "totpSetup");
    totpLayout->addWidget(totp_);
    totpLayout->addWidget(totpSetup_);
    auto *totpSub = label(tr("用验证器 App 的 6 位动态码"));
    totpSub->setProperty("role", "subtitle");
    settingsSubRow(incoming, tr("二次验证"), totpSub, totpRow);
    connect(totpSetup_, &QPushButton::clicked, this, &MainWindow::setupTotp);
    updateTotpButton();

    auto *whitelistSub = label(tr("多一道限制：来访者仍然要密码或已配对"));
    whitelistSub->setProperty("role", "subtitle");
    whitelistToggle_ = toggleSwitch("whitelistToggle", {}, options_.whitelistOn);
    whitelistToggle_->setAccessibleName(tr("只允许这些来源连接"));
    whitelistToggle_->setAccessibleDescription(whitelistSub->text());
    settingsSubRow(incoming, tr("只允许这些来源连接"), whitelistSub, whitelistToggle_);

    whitelistSection_ = new QWidget;
    whitelistSection_->setObjectName("whitelistSection");
    auto *wlLayout = new QVBoxLayout(whitelistSection_);
    wlLayout->setContentsMargins(0, 4, 0, 0);
    wlLayout->setSpacing(8);

    whitelistEmptyBanner_ = new QFrame;
    whitelistEmptyBanner_->setObjectName("whitelistEmptyBanner");
    auto *emptyLayout = new QHBoxLayout(whitelistEmptyBanner_);
    emptyLayout->setContentsMargins(12, 8, 12, 8);
    emptyLayout->setSpacing(8);
    whitelistEmptyIcon_ = new IconView(16);
    whitelistEmptyNote_ = label(tr("列表是空的，现在谁都连不进来"), "whitelistEmptyNote");
    emptyLayout->addWidget(whitelistEmptyIcon_, 0, Qt::AlignTop);
    emptyLayout->addWidget(whitelistEmptyNote_, 1);
    wlLayout->addWidget(whitelistEmptyBanner_);

    whitelistRulesLayout_ = new QVBoxLayout;
    whitelistRulesLayout_->setContentsMargins(0, 0, 0, 0);
    whitelistRulesLayout_->setSpacing(8);
    wlLayout->addLayout(whitelistRulesLayout_);

    addWhitelistRule_ = iconButton(tr("添加来源"), "addWhitelistRule", "", "plus");
    wlLayout->addWidget(addWhitelistRule_, 0, Qt::AlignLeft);
    incoming->addWidget(whitelistSection_);

    connect(addWhitelistRule_, &QPushButton::clicked, this, [this] {
        if (whitelistRows_.size() < kMaxWhitelistRules) {
            addWhitelistRow({}, true);
        }
    });
    connect(whitelistToggle_, &QCheckBox::toggled, this, [this](bool on) {
        options_.whitelistOn = on;
        options_.save(settings_);
    updateLanDiscoveryState();
        whitelistSection_->setVisible(on);
        updateWhitelistState();
        if (host_.busy()) {
            syncWhitelistToHost();
        }
        message(settings_.status() != QSettings::NoError ? tr("设置保存失败，请检查配置目录权限") : tr("设置已保存"));
    });
    for (const QString &raw : std::as_const(options_.whitelist)) {
        const QString rule = normalizeWhitelistRule(raw);
        if (!rule.isEmpty() && whitelistRows_.size() < kMaxWhitelistRules && whitelistSourceError(rule).isEmpty()) {
            addWhitelistRow(rule, false);
        }
    }
    whitelistSection_->setVisible(options_.whitelistOn);
    updateWhitelistState();

    serviceLayout_ = settingsGroup(security, "secServiceGroup", tr("系统服务"), &serviceSection_);
    {
        auto *row = new QHBoxLayout;
        row->setSpacing(16);
        auto *left = new QVBoxLayout;
        left->setContentsMargins(0, 4, 0, 4);
        left->setSpacing(2);
        auto *head = new QHBoxLayout;
        head->setContentsMargins(0, 0, 0, 0);
        head->setSpacing(8);
        auto *serviceTitle = label(tr("系统服务"));
        serviceTitle->setWordWrap(false);
        serviceChip_ = label(tr("未安装"), "serviceChip");
        serviceChip_->setWordWrap(false);
        head->addWidget(serviceTitle);
        head->addWidget(serviceChip_);
        head->addStretch();
        auto *serviceSub = label(tr("装成系统服务以后，锁屏、重启后也能连"));
        serviceSub->setProperty("role", "subtitle");
        left->addLayout(head);
        left->addWidget(serviceSub);
        row->addLayout(left, 1);

        auto *actionsWrap = new QWidget;
        auto *actions = new QHBoxLayout(actionsWrap);
        actions->setContentsMargins(0, 0, 0, 0);
        actions->setSpacing(8);
        servicePrimaryBtn_ = iconButton(tr("安装…"), "service", "", "shield");
        servicePrimaryBtn_->setToolTip(tr("需要管理员授权"));
        serviceUninstallBtn_ = iconButton(tr("卸载…"), "serviceUninstall", "", "shield");
        serviceUninstallBtn_->setToolTip(tr("需要管理员授权"));
        actions->addWidget(servicePrimaryBtn_);
        actions->addWidget(serviceUninstallBtn_);
        row->addWidget(actionsWrap, 0, Qt::AlignVCenter);
        serviceLayout_->addLayout(row);

        serviceNote_ = new QFrame;
        serviceNote_->setObjectName("serviceNote");
        auto *noteLayout = new QHBoxLayout(serviceNote_);
        noteLayout->setContentsMargins(12, 8, 12, 8);
        noteLayout->setSpacing(8);
        serviceNoteIcon_ = new IconView(16);
        serviceNoteText_ = label({}, "serviceNoteText");
        serviceNoteText_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        noteLayout->addWidget(serviceNoteIcon_, 0, Qt::AlignTop);
        noteLayout->addWidget(serviceNoteText_, 1);
        serviceNote_->hide();
        serviceLayout_->addWidget(serviceNote_);

        connect(servicePrimaryBtn_, &QPushButton::clicked, this, [this] {
            serviceError_.clear();
            const ServiceInspection info = inspectCurrentService();
            if (!info.installed || isServiceFromHere(info.commandLine)) {
                installService();
            } else {
                switchService(info.commandLine);
            }
        });
        connect(serviceUninstallBtn_, &QPushButton::clicked, this, [this] {
            serviceError_.clear();
            uninstallService();
        });
    }

    passwordGroupLayout_ = settingsGroup(security, "secPasswordsGroup", tr("密码"));
    // 固定密码：页内只展示状态与弹窗入口，双输入校验与清除二次确认均走液态玻璃弹窗
    fixedState_ = label({}, "fixedState");
    fixedState_->setProperty("role", "subtitle");
    fixedState_->setWordWrap(false);
    auto *fixedRow = new QWidget;
    auto *fixedLayout = new QHBoxLayout(fixedRow);
    fixedLayout->setContentsMargins(0, 0, 0, 0);
    fixedLayout->setSpacing(8);
    setFixed_ = button(tr("设置…"), "setFixed");
    setFixed_->setAccessibleName(tr("设置固定密码"));
    clearFixed_ = button(tr("清除…"), "clearFixed");
    clearFixed_->setAccessibleName(tr("清除固定密码"));
    fixedLayout->addWidget(setFixed_);
    fixedLayout->addWidget(clearFixed_);
    settingsSubRow(passwordGroupLayout_, tr("固定密码"), fixedState_, fixedRow);
    connect(setFixed_, &QPushButton::clicked, this, &MainWindow::openFixedPasswordSheet);
    connect(clearFixed_, &QPushButton::clicked, this, &MainWindow::openClearFixedSheet);
    // 临时密码（号码连接设计 §4.3）：存在主机上，界面只把改动发给在跑的主机，开关与长度照主机报回来的摆（showTemp）
    tempPassword_ = toggleSwitch("tempPassword", tr("临时密码"), false);
    tempLength_ = new QComboBox;
    tempLength_->setObjectName("tempLength");
    tempLength_->setMinimumWidth(130);
    tempLength_->setAccessibleName(tr("临时密码长度"));
    tempLength_->addItem(tr("6 位"), 6);
    tempLength_->addItem(tr("8 位"), 8);
    tempLength_->addItem(tr("10 位"), 10);
    tempLength_->setCurrentIndex(1);
    tempKeep_ = toggleSwitch("tempKeep", tr("临时密码用过以后不换"), false);
    passwordGroupLayout_->addWidget(tempPassword_);
    settingsRow(passwordGroupLayout_, tr("临时密码长度"), tempLength_);
    passwordGroupLayout_->addWidget(tempKeep_);
    connect(tempPassword_, &QCheckBox::clicked, this, [this](bool on) {
        tempAsked_ = true;
        host_.send(on ? QStringLiteral("password temp on") : QStringLiteral("password temp off"));
    });
    connect(tempLength_, &QComboBox::activated, this, [this](int index) {
        const int len = tempLength_->itemData(index).toInt();
        if (len == hostTempLen_) return;
        tempAsked_ = true;
        host_.send(QStringLiteral("password temp %1").arg(len));
    });
    connect(tempKeep_, &QCheckBox::clicked, this, [this](bool keep) {
        tempAsked_ = true;
        host_.send(keep ? QStringLiteral("password temp keep") : QStringLiteral("password temp rotate"));
    });

    QVBoxLayout *sharedKey = settingsGroup(security, "secSharedKeyGroup", tr("共享密钥"));
    auto *credFrame = new QFrame;
    credFrame->setObjectName("authentication");
    auto *credLayout = new QHBoxLayout(credFrame);
    credLayout->setContentsMargins(3, 3, 3, 3);
    credLayout->setSpacing(2);
    credGroup_ = new QButtonGroup(this);
    credStored_ = button(tr("系统已存密钥"), "credStored");
    credFile_ = button(tr("密钥文件"), "credFile");
    credStored_->setCheckable(true);
    credFile_->setCheckable(true);
    credGroup_->addButton(credStored_, 0);
    credGroup_->addButton(credFile_, 1);
    (options_.authentication == 1 ? credFile_ : credStored_)->setChecked(true);
    credLayout->addWidget(credStored_);
    credLayout->addWidget(credFile_);
    settingsRow(sharedKey, tr("来源"), credFrame);
    auto *keyRow = new QWidget;
    auto *keyLayout = new QHBoxLayout(keyRow);
    keyLayout->setContentsMargins(0, 0, 0, 0);
    keyLayout->setSpacing(8);
    keyFile_ = new QLineEdit(options_.keyFile);
    keyFile_->setObjectName("keyFile");
    keyFile_->setPlaceholderText(tr("十六进制密钥文件路径"));
    keyFile_->setAccessibleName(tr("十六进制密钥文件路径"));
    keyFile_->setMinimumWidth(120);
    browseKey_ = iconButton(tr("选择…"), "browseKey", "", "folder");
    keyLayout->addWidget(keyFile_, 1);
    keyLayout->addWidget(browseKey_);
    settingsRow(sharedKey, tr("密钥文件"), keyRow);
    connect(browseKey_, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(this, tr("选择密钥文件"));
        if (file.isEmpty()) return;
        keyFile_->setText(file);
        syncHostSettings();                      // 选文件不经过输入框的编辑完成
    });
    sharedKey->addWidget(label(tr("系统密钥沿用核心的 --psk-import 导入结果；UI 不保存密钥正文。"), "muted"));

    QVBoxLayout *identity = settingsGroup(security, "secIdentityGroup", tr("身份"));
    auto *idRow = new QWidget;
    auto *idLayout = new QHBoxLayout(idRow);
    idLayout->setContentsMargins(0, 0, 0, 0);
    idLayout->setSpacing(8);
    auto *exportIdentity = button(tr("导出…"), "identityExport");
    exportIdentity->setAccessibleName(tr("导出身份"));
    auto *importIdentity = button(tr("导入…"), "identityImport");
    importIdentity->setAccessibleName(tr("导入身份"));
    idLayout->addWidget(exportIdentity);
    idLayout->addWidget(importIdentity);
    auto *idSub = label(tr("设备代码、设备表和密钥，用口令加密"));
    idSub->setProperty("role", "subtitle");
    settingsSubRow(identity, tr("换电脑或重装系统时带走"), idSub, idRow);
    connect(exportIdentity, &QPushButton::clicked, this, &MainWindow::openExportIdentity);
    connect(importIdentity, &QPushButton::clicked, this, &MainWindow::startImportIdentity);

    // 权限分两组，照设计稿：被控时（别人连我）、控制别人时
    QVBoxLayout *permissions = sections[int(AdvancedSection::Permissions)];
    const auto group = [permissions](const QString &name, const QString &title) {
        auto *box = new QWidget;
        box->setObjectName(name);
        auto *rows = new QVBoxLayout(box);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(6);
        rows->addWidget(label(title, "groupTitle"));
        permissions->addWidget(box);
        return rows;
    };
    QVBoxLayout *controlled = group("permHostGroup", tr("被控时（别人连我）"));
    hostControl_ = toggleSwitch("hostControl", tr("允许键盘与鼠标控制"), options_.hostControl);
    controlled->addWidget(hostControl_);
    auto *defaultPermTitle = label(tr("新设备的默认权限"));
    auto *defaultPermSub = label(tr("每台设备还能在设备列表里单独改"));
    defaultPermSub->setProperty("role", "subtitle");
    defaultPermsPicker_ = new PermissionPresetPicker(4, kPermDefaultNewDevice);
    defaultPermsPicker_->setObjectName("defaultPermsPicker");
    defaultPermTitle->setBuddy(defaultPermsPicker_);
    defaultPermsPicker_->setAccessibleName(defaultPermTitle->text());
    defaultPermsPicker_->setAccessibleDescription(defaultPermSub->text());
    defaultPermsPicker_->setPermissions(options_.defaultDevicePerms);
    controlled->addWidget(defaultPermTitle);
    controlled->addWidget(defaultPermSub);
    controlled->addWidget(defaultPermsPicker_);
    numberHost_ = toggleSwitch("numberHost", tr("允许用设备代码连接"), options_.numberHost);
    clipboard_ = toggleSwitch("clipboard", tr("同步剪贴板"), options_.clipboard);
    files_ = toggleSwitch("files", tr("允许文件复制粘贴"), options_.files);
    allowCurtain_ = toggleSwitch("allowCurtain", tr("允许对方开隐私幕布"), options_.allowCurtain);
    lockAfterSession_ = toggleSwitch("lockAfterSession", tr("会话结束后锁定这台电脑"), options_.lockAfterSession);
    for (QCheckBox *option : {numberHost_, clipboard_, files_, allowCurtain_, lockAfterSession_}) {
        controlled->addWidget(option);
    }
    viewOnly_ = toggleSwitch("viewOnly", tr("默认仅查看"), options_.viewOnly);
    group("permClientGroup", tr("控制别人时"))->addWidget(viewOnly_);

    QVBoxLayout *historySection = sections[int(AdvancedSection::ConnectionHistory)];
    historySection->setSpacing(10);
    historyTop_ = new QBoxLayout(QBoxLayout::LeftToRight);
    historyTop_->setSpacing(8);
    const SegmentedControl filterSeg = makeSegmentedControl(
        QStringLiteral("historyFilter"), tr("记录类型"),
        {{0, tr("全部", "history"), QStringLiteral("historyTabAll"), {}},
         {1, tr("来访", "history"), QStringLiteral("historyTabIn"), {}},
         {2, tr("发起", "history"), QStringLiteral("historyTabOut"), {}}},
        0, true);
    historyFilterGroup_ = filterSeg.group;
    historyTop_->addWidget(filterSeg.frame, 0, Qt::AlignLeft);
    historyTop_->addItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Ignored));
    auto *historyActions = new QWidget;
    auto *historyActionsLayout = new QHBoxLayout(historyActions);
    historyActionsLayout->setContentsMargins(0, 0, 0, 0);
    historyActionsLayout->setSpacing(8);
    exportHistoryCsv_ = button(tr("导出 CSV…"), "exportHistoryCsv");
    clearHistory_ = button(tr("清空…"), "clearHistory");
    exportHistoryCsv_->setEnabled(false);
    clearHistory_->setEnabled(false);
    historyActionsLayout->addWidget(exportHistoryCsv_);
    historyActionsLayout->addWidget(clearHistory_);
    historyTop_->addWidget(historyActions, 0, Qt::AlignLeft);
    historySection->addLayout(historyTop_);

    auto *historyHeader = new QFrame;
    historyHeader->setObjectName("historyHeader");
    auto *headLayout = new QHBoxLayout(historyHeader);
    headLayout->setContentsMargins(4, 6, 4, 6);
    headLayout->setSpacing(8);
    const auto addHeadCol = [&](const QString &titleText, int fixedW, int stretch) {
        auto *lbl = label(titleText, "historyHeadCell");
        if (fixedW > 0) lbl->setFixedWidth(fixedW);
        else {
            lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            lbl->setMinimumWidth(0);
        }
        headLayout->addWidget(lbl, stretch);
    };
    addHeadCol(tr("时间", "history"), 104, 0);
    addHeadCol(tr("方向", "history"), 46, 0);
    addHeadCol(tr("设备", "history"), 0, 1);
    addHeadCol(tr("时长", "history"), 64, 0);
    addHeadCol(tr("结果", "history"), 108, 0);
    historySection->addWidget(historyHeader);

    historyScroll_ = new QScrollArea;
    historyScroll_->setObjectName("historyScroll");
    historyScroll_->setWidgetResizable(true);
    historyScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    historyScroll_->setMinimumHeight(260);
    historyScroll_->setMaximumHeight(360);
    seeThrough(historyScroll_);

    historyListWidget_ = new QWidget;
    historyListWidget_->setObjectName("historyList");
    historyListWidget_->setAutoFillBackground(false);
    historyRowsLayout_ = new QVBoxLayout(historyListWidget_);
    historyRowsLayout_->setContentsMargins(0, 0, 0, 0);
    historyRowsLayout_->setSpacing(0);
    historyEmpty_ = label(tr("还没有连接记录"), "emptyState");
    historyEmpty_->setAlignment(Qt::AlignCenter);
    historyRowsLayout_->addWidget(historyEmpty_);
    loadMoreHistory_ = button(tr("加载更早的记录"), "loadMoreHistory");
    loadMoreHistory_->hide();
    historyRowsLayout_->addWidget(loadMoreHistory_, 0, Qt::AlignCenter);
    historyRowsLayout_->addStretch();
    historyScroll_->setWidget(historyListWidget_);
    historySection->addWidget(historyScroll_);

    connect(historyFilterGroup_, &QButtonGroup::idClicked, this, [this](int id) {
        historyFilter_ = id;
        rebuildHistoryView(true);
    });
    connect(exportHistoryCsv_, &QPushButton::clicked, this, &MainWindow::exportHistoryToCsv);
    connect(clearHistory_, &QPushButton::clicked, this, &MainWindow::openClearHistoryDialog);
    connect(loadMoreHistory_, &QPushButton::clicked, this, [this] {
        visibleHistoryCount_ += kHistoryPageSize;
        renderHistoryRows(false);
    });
    connect(historyScroll_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int val) {
        if (historyRefreshing_) return;
        QScrollBar *bar = historyScroll_->verticalScrollBar();
        if (bar->maximum() > 0 && bar->maximum() - val <= 24 && visibleHistoryCount_ < filteredHistory_.size()) {
            visibleHistoryCount_ += kHistoryPageSize;
            renderHistoryRows(false);
        }
    });
    if (auto *advStack = page->findChild<QStackedWidget *>(QStringLiteral("advStack"))) {
        connect(advStack, &QStackedWidget::currentChanged, this, [this](int idx) {
            if (idx == int(AdvancedSection::ConnectionHistory)) requestIncomingHistory(0);
        });
    }

    QVBoxLayout *support = sections[int(AdvancedSection::Diagnostics)];
    netdiagNote_ = label(tr("检查 NAT、出站连接和端口映射"), "netdiagNote");
    netdiagNote_->setProperty("role", "subtitle");
    netdiag_ = iconButton(tr("开始诊断"), "startNetdiag", "", "pulse");
    settingsSubRow(support, tr("网络诊断"), netdiagNote_, netdiag_);

    netdiagVerdictBanner_ = new QFrame;
    netdiagVerdictBanner_->setObjectName("netdiagVerdictBanner");
    auto *verdictLayout = new QHBoxLayout(netdiagVerdictBanner_);
    verdictLayout->setContentsMargins(12, 10, 12, 10);
    netdiagVerdict_ = label({}, "netdiagVerdict");
    netdiagVerdict_->setWordWrap(true);
    verdictLayout->addWidget(netdiagVerdict_);
    netdiagVerdictBanner_->hide();
    support->addWidget(netdiagVerdictBanner_);

    netdiagResults_ = new QFrame;
    netdiagResults_->setObjectName("netdiagResults");
    auto *results = new QVBoxLayout(netdiagResults_);
    results->setContentsMargins(14, 2, 14, 2);
    results->setSpacing(0);
    for (size_t i = 0; i < std::size(kDiagItems); ++i) {
        const DiagItem &item = kDiagItems[i];
        auto *row = new QFrame;
        row->setObjectName("diagRow");
        if (i + 1 == std::size(kDiagItems)) row->setProperty("last", true);
        auto *hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 10, 0, 10);
        hl->setSpacing(10);
        auto *icon = new DiagStatusIcon;
        icon->setObjectName(QStringLiteral("diag-icon-") + QLatin1String(item.key));
        icon->setState(DiagStatusIcon::State::Off);
        auto *name = label(QCoreApplication::translate("ashdesk", item.label));
        auto *value = label(tr("未检查"), QStringLiteral("diag-") + QLatin1String(item.key));
        value->setProperty("role", "diagValue");
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        hl->addWidget(icon);
        hl->addWidget(name, 1);
        hl->addWidget(value);
        netdiagIcons_.insert(QLatin1String(item.key), icon);
        netdiagValues_.insert(QLatin1String(item.key), value);
        results->addWidget(row);
    }
    support->addWidget(netdiagResults_);

    auto *packNote = label(tr("日志里的密钥和 IP 地址已去掉；默认不包含崩溃转储，主机名和设备名仍在，不要公开发布"), "muted");
    packNote->setProperty("role", "subtitle");
    auto *pack = iconButton(tr("打包…"), "packDiagnostics", "", "archive");
    pack->setAccessibleDescription(packNote->text());
    settingsSubRow(support, tr("打包诊断"), packNote, pack);

    auto *corePath = new QLineEdit(QDir::toNativeSeparators(coreDirectory_));
    corePath->setReadOnly(true);
    corePath->setMinimumWidth(140);
    corePath->setMaximumWidth(280);
    corePath->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    corePath->setCursorPosition(0);
    settingsRow(support, tr("核心目录"), corePath);
    connect(netdiag_, &QPushButton::clicked, this, &MainWindow::runNetdiag);
    connect(pack, &QPushButton::clicked, this, &MainWindow::exportDiagnostics);
    if (auto *advStack = page->findChild<QStackedWidget *>("advStack")) {
        advStack_ = advStack;
        connect(advStack, &QStackedWidget::currentChanged, this, [this](int index) {
            if (index == int(AdvancedSection::Security)) {
                showService();
                queryHostWhitelist();
            }
        });
    }
    for (QVBoxLayout *section : sections) {
        section->addStretch();
    }
    showService();
    return page;
}

QWidget *MainWindow::buildAccount() {
    auto *page = new QWidget;
    auto *layout = pageLayout(page, {});
    accountPage_ = new AccountPage(accountClient_, *accountSessionStore_, page);
    accountPage_->setOptions(options_);
    accountPage_->setCurrentDeviceCode(hostNumber_);
    accountPage_->setNarrowMode(width() < kAccountNarrowWidth);
    layout->addWidget(accountPage_, 1);

    struct WindowSyncCoordinator final : public ISyncCoordinator {
        MainWindow &win;
        explicit WindowSyncCoordinator(MainWindow &w) : win(w) {}
        void onSyncNowRequested() override {
            win.deviceConflictsDeferred_ = false;
            win.settingsConflictsDeferred_ = false;
            if (win.settingsSync_.hasPendingKeyRotation()) {
                win.startKeyRotationTransaction(win.pendingRemovedDeviceName_, 0);
                return;
            }
            if (win.options_.syncDevices) win.deviceSync_.syncNow();
            if (win.options_.syncBasic || win.options_.syncAdvanced) win.settingsSync_.syncNow();
            if (win.options_.syncSecrets) win.secretsSync_.syncNow();
        }
        void onSyncToggleChanged(const QString &category, bool enabled) override {
            const auto sess = win.accountPage_ ? win.accountPage_->currentSession()
                                               : std::optional<AccountSessionData>{};
            if (category == QLatin1String("auto")) {
                win.secretsSync_.setAutoSyncEnabled(enabled);
                win.settingsSync_.setAutoSyncEnabled(enabled);
                return;
            }
            if (category == QLatin1String("devices")) {
                win.deviceSync_.setSessionContext(sess ? &*sess : nullptr, enabled);
                if (enabled && sess) win.deviceSync_.syncNow();
            } else if (category == QLatin1String("basic") || category == QLatin1String("advanced")) {
                const bool syncBasic = (category == QLatin1String("basic")) ? enabled : win.options_.syncBasic;
                const bool syncAdv = (category == QLatin1String("advanced")) ? enabled : win.options_.syncAdvanced;
                win.settingsSync_.setSessionContext(sess ? &*sess : nullptr, syncBasic, syncAdv,
                                                    win.options_.accountAutoSync);
                if (enabled && sess) win.settingsSync_.syncNow();
            } else if (category == QLatin1String("secrets")) {
                if (enabled) {
                    if (!sess) return;
                    if (win.secretsSync_.isUnlocked()) {
                        win.onAccountSyncOptionChanged(QStringLiteral("secrets"), true);
                        win.secretsSync_.setSessionContext(&*sess, true, win.options_.accountAutoSync);
                        win.secretsSync_.syncNow();
                    } else {
                        if (win.accountPage_) win.accountPage_->setSyncSecretsChecked(false);
                        win.pendingEnableSecretsAfterUnlock_ = true;
                        win.secretsSync_.beginInteractiveEnable();
                    }
                } else {
                    win.pendingEnableSecretsAfterUnlock_ = false;
                    win.secretsSync_.setSessionContext(sess ? &*sess : nullptr, false, win.options_.accountAutoSync);
                }
            }
        }
        void onRemoteDeviceRemoved(const QString &) override {
            const QString removedName = win.accountPage_ ? win.accountPage_->lastRemovedDeviceName() : QString();
            win.pendingRemovedDeviceName_ = removedName;
            win.startKeyRotationTransaction(removedName, 0);
        }
        void onLogoutCleanup(bool clearSyncedSecrets) override {
            win.pendingEnableSecretsAfterUnlock_ = false;
            win.keyRotationInFlight_ = false;
            win.pendingRemovedDeviceName_.clear();
            win.deviceSync_.clearSessionContext();
            win.settingsSync_.clearSessionContext();
            win.secretsSync_.clearSessionContext(clearSyncedSecrets);
        }
    };
    syncCoordinator_ = std::make_unique<WindowSyncCoordinator>(*this);
    accountPage_->setSyncCoordinator(syncCoordinator_.get());

    deviceSync_.setSettings(&settings_);
    deviceSync_.setLocalDeviceMeta(accountSessionStore_->deviceId(), QHostInfo::localHostName());
    connect(&deviceSync_, &DeviceSyncEngine::syncStarted, this, [this] {
        if (accountPage_) accountPage_->setSyncBusy(true);
    });
    connect(&deviceSync_, &DeviceSyncEngine::syncFinished, this, [this](bool clean) {
        if (accountPage_) {
            accountPage_->setSyncBusy(false);
            if (clean) {
                accountPage_->setLastSyncText(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")));
            }
        }
        refreshDeviceViews();
        updateGroupFilterButton();
    });
    connect(&deviceSync_, &DeviceSyncEngine::syncError, this, [this](const QString &text) {
        if (accountPage_) {
            accountPage_->setSyncBusy(false);
            accountPage_->showSyncError(text);
        }
        message(text);
    });
    connect(&deviceSync_, &DeviceSyncEngine::syncStatusNotice, this, &MainWindow::message);
    connect(&deviceSync_, &DeviceSyncEngine::autoMergedNotice, this, &MainWindow::message);
    connect(&deviceSync_, &DeviceSyncEngine::conflictsChanged, this, [this] {
        const int devCount = static_cast<int>(deviceSync_.conflicts().size());
        const int setCount = settingsSync_.hasPendingConflict() ? 1 : 0;
        if (accountPage_) accountPage_->setPendingSyncConflicts(devCount + setCount);
        if (devCount > 0 && !deviceConflictsDeferred_ && !closing_) {
            openActiveSyncConflictDialog();
        }
    });
    connect(&deviceSync_, &DeviceSyncEngine::epochMismatchWithEnvelopeDetected, this,
            [this](uint32_t newEpoch, const QByteArray &envelope) {
                if (!accountPage_ || !accountPage_->currentSession().has_value()) return;
                const AccountSessionData sess = *accountPage_->currentSession();
                if (sess.cfgWrapKey.size() != kAccountKeyBytes || envelope.isEmpty()) return;
                const std::optional<QByteArray> unwrapped =
                    aeadOpen(sess.cfgWrapKey, envelope, buildCfgKeyAad(sess.accountId, newEpoch));
                if (unwrapped.has_value() && unwrapped->size() == kAccountKeyBytes) {
                    applyCfgKeyUpgrade(*unwrapped, envelope, newEpoch);
                    if (options_.syncDevices) deviceSync_.syncNow();
                    if (options_.syncBasic || options_.syncAdvanced) settingsSync_.syncNow();
                }
            });

    settingsSync_.setSettings(&settings_);
    settingsSync_.setOptionsAccessors([this] { return options_; },
                                      [this](const DesktopOptions &next) { applySyncedDesktopOptions(next); });
    settingsSync_.setProxyPasswordAvailabilityCheck([this] {
        if (options_.proxyPasswordSaved) return true;
        if (credentialVault_) {
            if (const SecretEntry *e = credentialVault_->findEntry(CredentialVault::itemKeyForProxy())) {
                return !e->secretValue.isEmpty();
            }
        }
        return false;
    });
    connect(&settingsSync_, &SettingsSyncEngine::syncStarted, this, [this] {
        if (accountPage_) accountPage_->setSyncBusy(true);
    });
    connect(&settingsSync_, &SettingsSyncEngine::syncFinished, this, [this](bool clean) {
        if (accountPage_) {
            accountPage_->setSyncBusy(false);
            if (clean) {
                accountPage_->setLastSyncText(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")));
            }
        }
    });
    connect(&settingsSync_, &SettingsSyncEngine::syncError, this, [this](const QString &text) {
        if (accountPage_) {
            accountPage_->setSyncBusy(false);
            accountPage_->showSyncError(text);
        }
        message(text);
    });
    connect(&settingsSync_, &SettingsSyncEngine::syncWarningNotice, this, [this](const QString &text) {
        if (accountPage_) accountPage_->showSyncWarning(text);
        message(text);
    });
    connect(&settingsSync_, &SettingsSyncEngine::syncStatusNotice, this, &MainWindow::message);
    connect(&settingsSync_, &SettingsSyncEngine::conflictsChanged, this, [this] {
        const int devCount = static_cast<int>(deviceSync_.conflicts().size());
        const int setCount = settingsSync_.hasPendingConflict() ? 1 : 0;
        if (accountPage_) accountPage_->setPendingSyncConflicts(devCount + setCount);
        if (setCount > 0 && !settingsConflictsDeferred_ && !closing_) {
            openActiveSyncConflictDialog();
        }
    });
    connect(&settingsSync_, &SettingsSyncEngine::sessionCfgKeyUpdated, this,
            [this](const QByteArray &newKCfg, const QByteArray &newEnvelope, uint32_t newEpoch) {
                applyCfgKeyUpgrade(newKCfg, newEnvelope, newEpoch);
                if (options_.syncDevices) deviceSync_.syncNow();
            });

    secretsSync_.setLocalPskFetcher(
        [this](std::function<void(bool hasDiskPsk, std::optional<QByteArray> pskRaw)> done) {
            if (!QFileInfo::exists(QDir(dataDirectory_).filePath(QStringLiteral("psk.dpapi")))) {
                if (done) done(false, std::nullopt);
                return;
            }
            if (credentialVault_) {
                if (const SecretEntry *entry = credentialVault_->findEntry(CredentialVault::itemKeyForPsk())) {
                    if (!entry->secretValue.isEmpty() && !entry->fromCloudSync) {
                        if (done) done(true, entry->secretValue);
                        return;
                    }
                }
            }
            const QString clientProg = coreProgram(false);
            if (!QFileInfo(clientProg).isExecutable()) {
                if (done) done(true, std::nullopt);
                return;
            }
            auto *tool = new CoreProcess(this);
            auto keyHex = std::make_shared<QString>();
            connect(tool, &CoreProcess::message, this, [keyHex](const CoreMessage &msg) {
                if (msg.topic == "psk" && !msg.value("key").trimmed().isEmpty()) {
                    *keyHex = msg.value("key").trimmed();
                }
            });
            connect(tool, &CoreProcess::finished, this,
                    [tool, keyHex, done = std::move(done)](int code) {
                        tool->deleteLater();
                        if (code == 0 && !keyHex->isEmpty()) {
                            const QByteArray raw = QByteArray::fromHex(keyHex->toLatin1());
                            if (!raw.isEmpty()) {
                                if (done) done(true, raw);
                                return;
                            }
                        }
                        if (done) done(true, std::nullopt);
                    });
            if (!tool->start(clientProg, {QStringLiteral("--psk-show"), QDir::toNativeSeparators(dataDirectory_),
                                          QStringLiteral("--ui-control")})) {
                tool->deleteLater();
                if (done) done(true, std::nullopt);
            }
        });
    connect(&secretsSync_, &SecretsSyncEngine::syncStarted, this, [this] {
        if (accountPage_) accountPage_->setSyncBusy(true);
    });
    connect(&secretsSync_, &SecretsSyncEngine::syncFinished, this, [this](bool clean) {
        if (accountPage_) {
            accountPage_->setSyncBusy(false);
            if (clean) {
                accountPage_->setLastSyncText(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")));
            }
        }
        if (clean) settingsSync_.retryPendingProxyPreflight();
    });
    connect(&secretsSync_, &SecretsSyncEngine::syncError, this, [this](const QString &text) {
        if (accountPage_) {
            accountPage_->setSyncBusy(false);
            accountPage_->showSyncError(text);
        }
        message(text);
    });
    connect(&secretsSync_, &SecretsSyncEngine::syncStatusNotice, this, &MainWindow::message);
    connect(&secretsSync_, &SecretsSyncEngine::interactiveEnableReady, this, [this] {
        pendingEnableSecretsAfterUnlock_ = false;
        onAccountSyncOptionChanged(QStringLiteral("secrets"), true);
        if (accountPage_) {
            accountPage_->setSyncSecretsChecked(true);
            if (const auto sess = accountPage_->currentSession()) {
                secretsSync_.setSessionContext(&*sess, true, options_.accountAutoSync);
                secretsSync_.syncNow();
            }
        }
    });
    connect(&secretsSync_, &SecretsSyncEngine::setupPassphraseRequired, this, &MainWindow::openSecretsSetupDialog);
    connect(&secretsSync_, &SecretsSyncEngine::unlockPassphraseRequired, this,
            [this](const SecretsEnvelopeResponse &env, bool epochChanged) {
                openSecretsUnlockDialog(env, epochChanged);
            });
    connect(&secretsSync_, &SecretsSyncEngine::cloudSecretsClearedRemote, this, [this] {
        pendingEnableSecretsAfterUnlock_ = false;
        onAccountSyncOptionChanged(QStringLiteral("secrets"), false);
        if (accountPage_) accountPage_->setSyncSecretsChecked(false);
    });
    connect(&secretsSync_, &SecretsSyncEngine::cloudProxyPasswordReceived, this,
            [this](const QByteArray &secretUtf8) { applyCloudProxySecretToCore(secretUtf8, false); });
    connect(&secretsSync_, &SecretsSyncEngine::cloudProxyPasswordDeleted, this,
            [this] { applyCloudProxySecretToCore({}, true); });
    connect(&secretsSync_, &SecretsSyncEngine::cloudPskReceived, this, &MainWindow::applyCloudPskToCore);
    connect(&secretsSync_, &SecretsSyncEngine::pskConflictDetected, this, &MainWindow::openSecretsPskConflictDialog);

    connect(accountPage_, &AccountPage::sessionEstablished, this, &MainWindow::onAccountSessionEstablished);
    connect(accountPage_, &AccountPage::sessionCleared, this, &MainWindow::onAccountSessionCleared);
    connect(accountPage_, &AccountPage::openAccountServerSettingsRequested, this, &MainWindow::openAccountServerSettings);
    connect(accountPage_, &AccountPage::openExternalLinkRequested, this, &MainWindow::openExternalUrl);
    connect(accountPage_, &AccountPage::changePasswordRequested, this, &MainWindow::openAccountChangePassword);
    connect(accountPage_, &AccountPage::logoutRequested, this, &MainWindow::openAccountLogout);
    connect(accountPage_, &AccountPage::syncOptionChanged, this, &MainWindow::onAccountSyncOptionChanged);
    connect(accountPage_, &AccountPage::resolveSyncConflictsRequested, this, [this] {
        deviceConflictsDeferred_ = false;
        settingsConflictsDeferred_ = false;
        openActiveSyncConflictDialog();
    });
    connect(accountPage_, &AccountPage::changeSecretsPassphraseRequested, this,
            &MainWindow::openSecretsRecoveryResetDialog);
    connect(accountPage_, &AccountPage::statusMessageRequested, this, &MainWindow::message);

    connect(&accountClient_, &AccountClient::tokensUpdated, this, [this](const QString &, const QString &refreshToken) {
        if (accountSessionStore_) accountSessionStore_->updateRefreshToken(refreshToken);
    });
    connect(&accountClient_, &AccountClient::sessionInvalidated, this, [this](const QString &reasonCode) {
        onAccountSessionCleared();
        if (reasonCode == QLatin1String("password_changed")) {
            message(tr("密码已更改，请重新登录"));
        } else if (reasonCode == QLatin1String("device_revoked")) {
            message(tr("这台设备的登录已被移除，请重新登录"));
        } else {
            message(tr("登录已过期，请重新登录"));
        }
    });
    return page;
}

void MainWindow::copyDeviceCode() {
    if (hostNumber_.isEmpty()) return;
    QGuiApplication::clipboard()->setText(groupDigits(hostNumber_));
    if (copyBothTip_) copyBothTip_->hideTip();
    if (copyCodeTip_) copyCodeTip_->showMessage(tr("设备代码已复制"), 2000);
}

void MainWindow::copyCodeAndPassword() {
    if (hostNumber_.isEmpty()) return;
    if (hostPassword_.isEmpty()) {
        copyDeviceCode();
        return;
    }
    const QString shareText = tr("设备代码 %1，密码 %2").arg(groupDigits(hostNumber_), groupDigits(hostPassword_));
    QGuiApplication::clipboard()->setText(shareText);
    if (copyCodeTip_) copyCodeTip_->hideTip();
    if (copyBothTip_) copyBothTip_->showMessage(tr("设备代码和密码已复制"), 2000);
}

void MainWindow::buildTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
    tray_ = new QSystemTrayIcon(trayIcon(false), this);
    tray_->setObjectName("tray");
    auto *menu = new QMenu(this);
    menu->setObjectName("trayMenu");
    menu->setAccessibleName(tr("AshDesk 托盘菜单"));

#ifdef Q_OS_MACOS
    trayHeader_ = menu->addAction(QStringLiteral("AshDesk"));
    trayHeader_->setObjectName("trayHeader");
    trayHeader_->setEnabled(false);
#else
    {
        auto *headerWidget = new QWidget;
        headerWidget->setObjectName("trayHeaderWidget");
        auto *hl = new QHBoxLayout(headerWidget);
        hl->setContentsMargins(10, 8, 10, 8);
        hl->setSpacing(10);
        trayHeaderBrand_ = new IconView(28, headerWidget);
        auto *textCol = new QVBoxLayout;
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);
        auto *brandTitle = label(QStringLiteral("AshDesk"), "trayHeaderTitle");
        auto *stateRow = new QHBoxLayout;
        stateRow->setContentsMargins(0, 0, 0, 0);
        stateRow->setSpacing(6);
        trayHeaderDot_ = new HostStatusDot(headerWidget);
        trayHostStateLabel_ = label({}, "trayHostStateLabel");
        stateRow->addWidget(trayHeaderDot_, 0, Qt::AlignVCenter);
        stateRow->addWidget(trayHostStateLabel_, 1, Qt::AlignVCenter);
        textCol->addWidget(brandTitle);
        textCol->addLayout(stateRow);
        hl->addWidget(trayHeaderBrand_, 0, Qt::AlignVCenter);
        hl->addLayout(textCol, 1);

        auto *wa = new QWidgetAction(menu);
        wa->setObjectName("trayHeader");
        wa->setDefaultWidget(headerWidget);
        wa->setEnabled(false);
        menu->addAction(wa);
        trayHeader_ = wa;
    }
#endif
    menu->addSeparator();

    QAction *show = menu->addAction(tr("显示主窗口"));
    show->setObjectName("trayShow");
    trayCopy_ = menu->addAction(tr("复制设备代码"));
    trayCopy_->setObjectName("trayCopy");
    connect(trayCopy_, &QAction::triggered, this, [this] {
        if (!hostPassword_.isEmpty()) copyCodeAndPassword();
        else copyDeviceCode();
    });

    traySessionSep_ = menu->addSeparator();
    traySessionSep_->setObjectName("traySessionSep");
#ifdef Q_OS_MACOS
    traySessionHeader_ = menu->addAction(QString());
    traySessionHeader_->setObjectName("traySessionHeader");
    traySessionHeader_->setEnabled(false);
#else
    {
        auto *secWidget = new QWidget;
        secWidget->setObjectName("traySessionWidget");
        auto *sl = new QHBoxLayout(secWidget);
        sl->setContentsMargins(12, 6, 12, 4);
        sl->setSpacing(6);
        traySessionDot_ = new HostStatusDot(secWidget);
        traySessionDot_->setState(HostStatusDot::State::Warn);
        traySessionLabel_ = label({}, "traySessionLabel");
        sl->addWidget(traySessionDot_, 0, Qt::AlignVCenter);
        sl->addWidget(traySessionLabel_, 1, Qt::AlignVCenter);

        auto *wa = new QWidgetAction(menu);
        wa->setObjectName("traySessionHeader");
        wa->setDefaultWidget(secWidget);
        wa->setEnabled(false);
        menu->addAction(wa);
        traySessionHeader_ = wa;
    }
#endif
    trayViewSession_ = menu->addAction(tr("查看会话"));
    trayViewSession_->setObjectName("trayViewSession");
    connect(trayViewSession_, &QAction::triggered, this, [this] {
        restoreFromTray();
        showPage(kHomePage);
    });
    trayTrust_ = menu->addAction(tr("信任这台设备…"));
    trayTrust_->setObjectName("trayTrust");
    trayPermissions_ = menu->addMenu(tr("收回权限…"));
    trayPermissions_->setObjectName("trayPermissions");
    trayPermissions_->setAccessibleName(tr("收回权限…"));
    trayDisconnect_ = menu->addAction(tr("断开当前会话"));
    trayDisconnect_->setObjectName("trayDisconnect");

    menu->addSeparator();
    trayAllowRemote_ = menu->addAction(tr("允许远程控制"));
    trayAllowRemote_->setObjectName("trayAllowRemote");
    trayAllowRemote_->setCheckable(true);
    trayAllowRemote_->setChecked(hostAccepting_);
    connect(trayAllowRemote_, &QAction::triggered, this, &MainWindow::setRemoteControlAllowed);

    menu->addSeparator();
    trayUpdate_ = menu->addAction(tr("有新版本，重启并更新"));
    trayUpdate_->setObjectName("trayUpdate");
    trayUpdate_->setVisible(false);
    connect(trayUpdate_, &QAction::triggered, this, [this] {
        restoreFromTray();
        onUpdateActionTriggered();
    });
    QAction *quit = menu->addAction(tr("退出"));
    quit->setObjectName("trayQuit");

    tray_->setContextMenu(menu);
    connect(show, &QAction::triggered, this, &MainWindow::restoreFromTray);
    connect(trayDisconnect_, &QAction::triggered, this, [this] { host_.send(QStringLiteral("disconnect")); });
    connect(trayTrust_, &QAction::triggered, this, [this] {
        // 确认框要有个看得见的父窗口
        restoreFromTray();
        trustPeer();
    });
    connect(quit, &QAction::triggered, this, [this] {
        if (activeClientCount() > 0 || (host_.busy() && !host_.attached())) {
            restoreFromTray();
        }
        exiting_ = true;
        close();
        exiting_ = false;
    });
    trayDurationTimer_.setInterval(1000);
    connect(&trayDurationTimer_, &QTimer::timeout, this, &MainWindow::updateTraySessionDuration);
    connect(menu, &QMenu::aboutToShow, this, [this] {
        updateTraySessionDuration();
        if (hostPhase_ == QLatin1String("stream") && !trayDurationTimer_.isActive()) {
            trayDurationTimer_.start();
        }
    });
    connect(menu, &QMenu::aboutToHide, this, [this] { trayDurationTimer_.stop(); });
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            if (!lastTrayClick_.isValid() || lastTrayClick_.elapsed() >= 300) {
                lastTrayClick_.restart();
                restoreFromTray();
            }
        } else if (reason == QSystemTrayIcon::DoubleClick) {
            lastTrayClick_.restart();
            restoreFromTray();
        }
    });
}

void MainWindow::restoreFromTray() {
    inTray_ = false;
    QGuiApplication::setQuitOnLastWindowClosed(true);
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
    updateLanDiscoveryState();
    updatePresencePolling();
}

void MainWindow::bindSettings() {
    for (auto *control : {theme_, material_, language_, totp_, confirm_, reconfirm_})
        connect(control, &QComboBox::currentIndexChanged, this, [this] { saveOptions(); });
    connect(audioOutput_, &QComboBox::currentIndexChanged, this, [this] { saveOptions(); });
    connect(credGroup_, &QButtonGroup::idClicked, this, [this] {
        saveOptions();
        syncHostSettings();
    });
    for (auto *control : {port_})
        connect(control, &QSpinBox::valueChanged, this, [this] { saveOptions(); });
    for (auto *control : {reduceTransparency_, reduceMotion_, audio_, microphone_, clipboard_, files_, allowCurtain_,
                          allowForceVirtual_, viewOnly_, metered_, textTiles_, hostControl_, numberHost_,
                          wsSwitch_, disableUdpSwitch_, insecureTlsSwitch_, lanDiscSwitch_}) {
        if (control) connect(control, &QCheckBox::toggled, this, [this] { saveOptions(); });
    }
    for (auto *control : {wsSwitch_, disableUdpSwitch_, insecureTlsSwitch_, lanDiscSwitch_}) {
        if (control) connect(control, &QCheckBox::toggled, this, &MainWindow::syncHostSettings);
    }
    for (auto *control : {keyFile_})
        connect(control, &QLineEdit::textChanged, this, [this] { saveOptions(); });
    for (auto *control : {rendezvous_, relayServer_, serverKey_}) {
        connect(control, &QLineEdit::textChanged, this, [this] {
            serverKeyWrong_ = false;
            saveOptions();
            updateServerKeyState();
        });
    }
    if (accountServer_) {
        connect(accountServer_, &QLineEdit::textChanged, this, [this] {
            if (!accountPage_ || !accountPage_->isSignedIn()) {
                committedAccountServer_ = accountServer_->text().trimmed();
                saveOptions();
            }
        });
        connect(accountServer_, &QLineEdit::editingFinished, this, [this] {
            if (!accountPage_ || !accountPage_->isSignedIn()) return;
            const QString candidate = accountServer_->text().trimmed();
            if (candidate == committedAccountServer_) return;
            pendingAccountServer_ = candidate;
            showSheet(accountServerChangeSheet_);
            if (accountServerChangeCancel_) accountServerChangeCancel_->setFocus(Qt::OtherFocusReason);
        });
    }
    if (proxyTypeGroup_) {
        connect(proxyTypeGroup_, &QButtonGroup::idClicked, this, [this](int id) {
            const int prevType = options_.proxyType;
            options_.proxyType = std::clamp(id, 0, 3);
            proxyDownAddr_.clear();
            proxyAuthFailed_ = false;
            saveOptions();
            updateProxyUiState();
            updateRouteLockState();
            if (prevType == 0 && options_.proxyType != 0) {
                refreshProxySecretStatus();
            }
            syncHostSettings();
        });
    }
    if (proxyAddressEdit_) {
        connect(proxyAddressEdit_, &QLineEdit::textChanged, this, [this](const QString &raw) {
            proxyDownAddr_.clear();
            QString clean = raw;
            if (const std::optional<int> inferred = stripProxySchemePrefix(clean)) {
                options_.proxyType = *inferred;
                if (proxyTypeGroup_) {
                    if (QAbstractButton *btn = proxyTypeGroup_->button(*inferred)) btn->setChecked(true);
                }
                const QSignalBlocker blocker(proxyAddressEdit_);
                proxyAddressEdit_->setText(clean);
            }
            saveOptions();
            updateProxyUiState();
            updateRouteLockState();
        });
        connect(proxyAddressEdit_, &QLineEdit::editingFinished, this, [this] {
            if (options_.proxyType == 0 || validProxyAddress(proxyAddressEdit_->text())) {
                syncHostSettings();
            }
        });
    }
    if (proxyUserEdit_) {
        connect(proxyUserEdit_, &QLineEdit::textChanged, this, [this] {
            proxyAuthFailed_ = false;
            saveOptions();
            updateProxyUiState();
        });
        connect(proxyUserEdit_, &QLineEdit::editingFinished, this, [this] { syncHostSettings(); });
    }
    if (proxyPassEdit_) {
        connect(proxyPassEdit_, &QLineEdit::textChanged, this, [this] {
            if (!proxyPassEdit_->text().isEmpty()) {
                proxyAuthFailed_ = false;
                updateProxyUiState();
            }
        });
        connect(proxyPassEdit_, &QLineEdit::editingFinished, this, [this] {
            const QString secret = proxyPassEdit_->text();
            if (secret.isEmpty()) return;
            proxyPassEdit_->clear();
            commitProxyPassword(secret);
        });
    }
    if (proxyPassClear_) {
        connect(proxyPassClear_, &QPushButton::clicked, this, [this] {
            proxyAuthFailed_ = false;
            if (proxyPassEdit_) proxyPassEdit_->clear();
            commitProxyPassword(QStringLiteral(""));
        });
    }

    connect(fpsGroup_, &QButtonGroup::idClicked, this, [this](int id) {
        if (id == 0) {
            if (fpsCustomInput_->isHidden()) {
                const QSignalBlocker blocker(fpsCustomInput_);
                fpsCustomInput_->setText(QString::number(options_.fps));
                setStyleFlag(fpsCustomInput_, "invalid", false);
                fpsCustomInput_->setAccessibleDescription({});
                fpsError_->hide();
                fpsCustomInput_->show();
            }
            fpsCustomInput_->setFocus(Qt::OtherFocusReason);
            fpsCustomInput_->selectAll();
            return;
        }
        fpsCustomInput_->hide();
        fpsError_->hide();
        setStyleFlag(fpsCustomInput_, "invalid", false);
        fpsCustomInput_->setAccessibleDescription({});
        saveOptions();
        syncHostSettings();
    });
    connect(fpsCustomInput_, &QLineEdit::textChanged, this, [this](const QString &text) {
        bool ok = false;
        const int val = text.trimmed().toInt(&ok);
        const bool valid = ok && val >= 30 && val <= 144;
        setStyleFlag(fpsCustomInput_, "invalid", !valid);
        fpsCustomInput_->setAccessibleDescription(valid ? QString() : fpsError_->text());
        fpsError_->setVisible(!valid);
        if (valid) saveOptions();
    });
    connect(fpsCustomInput_, &QLineEdit::editingFinished, this, [this] {
        if (fpsCustomInput_->isHidden()) return;
        bool ok = false;
        const int val = fpsCustomInput_->text().trimmed().toInt(&ok);
        if (ok && val >= 30 && val <= 144) {
            saveOptions();
            syncHostSettings();
        }
    });

    connect(bitrateSlider_, &QSlider::valueChanged, this, [this](int val) {
        bitrateValue_->setText(tr("%1 Mb/s").arg(val));
        saveOptions();
    });
    connect(bitrateSlider_, &QSlider::sliderReleased, this, &MainWindow::commitBitrateIfChanged);
    bitrateSlider_->installEventFilter(this);

    connect(qualityPresetGroup_, &QButtonGroup::idClicked, this, [this](int id) {
        qualityPresetNote_->setText(qualityPresetDescription(id));
        saveOptions();
    });

    // 被控端设置（hostArguments 用到的那些）：选项和开关一改就让主机生效；输入框和数字框等编辑完（回车或移开焦点），
    // 不在打字途中一下一下地重启。主机加了参数，对应的控件也要加进来
    connect(totp_, &QComboBox::currentIndexChanged, this, &MainWindow::syncHostSettings);
    connect(confirm_, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (host_.attached() && host_.busy()) {
            const QString mode = index == 2 ? QStringLiteral("always")
                               : index == 1 ? QStringLiteral("attended")
                                            : QStringLiteral("never");
            appliedHostArgs_ = hostArguments(options_, Pairing::None, hostStore());
            host_.send(QStringLiteral("confirm ") + mode);
            return;
        }
        syncHostSettings();
    });
    connect(reconfirm_, &QComboBox::currentIndexChanged, this, [this](int index) {
        const QString mins = index == 0 ? QStringLiteral("0")
                           : index == 2 ? QStringLiteral("60")
                                        : QStringLiteral("30");
        if (host_.attached() && host_.busy()) {
            appliedHostArgs_ = hostArguments(options_, Pairing::None, hostStore());
            host_.send(QStringLiteral("reconfirm ") + mins);
            return;
        }
        if (host_.busy() && hostPhase_ == QLatin1String("stream")) {
            appliedHostArgs_ = hostArguments(options_, hostPairing_, hostStore());
            host_.send(QStringLiteral("reconfirm ") + mins);
            return;
        }
        syncHostSettings();
    });
    for (auto *control : {audio_, clipboard_, files_, allowCurtain_, textTiles_, hostControl_, numberHost_})
        connect(control, &QCheckBox::toggled, this, &MainWindow::syncHostSettings);
    connect(defaultPermsPicker_, &PermissionPresetPicker::permissionsChanged, this, [this](uint8_t) {
        saveOptions();
        syncHostSettings();
    });
    for (auto *control : {port_})
        connect(control, &QSpinBox::editingFinished, this, &MainWindow::syncHostSettings);
    for (auto *control : {keyFile_, rendezvous_, relayServer_, serverKey_})
        connect(control, &QLineEdit::editingFinished, this, &MainWindow::syncHostSettings);
    // 会话结束后锁定这台电脑：不经过 syncHostSettings()，免重启实时下发（V6-03 M1）
    connect(lockAfterSession_, &QCheckBox::toggled, this, &MainWindow::toggleLockAfterSession);
    if (allowForceVirtual_) {
        connect(allowForceVirtual_, &QCheckBox::toggled, this, [this](bool on) {
            if (!host_.busy()) return;
            appliedHostArgs_ = hostArguments(options_, host_.attached() ? Pairing::None : hostPairing_, hostStore());
            host_.send(on ? QStringLiteral("force-vd allow") : QStringLiteral("force-vd deny"));
        });
    }
    connect(autoCheckUpdateToggle_, &QCheckBox::toggled, this, [this](bool on) {
        saveOptions();
        updateController_.setAutoCheck(on);
    });
    connect(autoAfterSessionToggle_, &QCheckBox::toggled, this, [this](bool on) {
        saveOptions();
        updateController_.setAutoAfterSession(on);
    });
    const bool isFile = options_.authentication == 1;
    keyFile_->setEnabled(isFile);
    browseKey_->setEnabled(isFile);
}

void MainWindow::buildPortForwardingSection(QVBoxLayout *forwarding) {
    QVBoxLayout *clientGroup = settingsGroup(forwarding, "fwdClientGroup", tr("控制别人时：把对方的端口接到本机"));
    clientGroup->setSpacing(8);
    clientRulesLayout_ = new QVBoxLayout;
    clientRulesLayout_->setContentsMargins(0, 0, 0, 0);
    clientRulesLayout_->setSpacing(8);
    clientGroup->addLayout(clientRulesLayout_);

    addForwardRule_ = iconButton(tr("添加规则"), "addForwardRule", "", "plus");
    clientGroup->addWidget(addForwardRule_, 0, Qt::AlignLeft);
    connect(addForwardRule_, &QPushButton::clicked, this, [this] {
        if (clientForwardRows_.size() < kMaxForwardRules) {
            addClientForwardRow({}, true);
        }
    });

    socks5Edit_ = new QLineEdit(options_.socks5 > 0 ? QString::number(options_.socks5) : QString());
    socks5Edit_->setObjectName("socks5Edit");
    socks5Edit_->setPlaceholderText(tr("关"));
    socks5Edit_->setFixedWidth(kForwardPortWidth);
    socks5Edit_->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("^[0-9]*$")), socks5Edit_));
    auto *socks5Sub = label(tr("给本机别的程序用，访问对方允许转发的目标；不是 AshDesk 自己的联网代理"));
    socks5Sub->setProperty("role", "subtitle");
    settingsSubRow(clientGroup, tr("经对方转发的 SOCKS5 端口"), socks5Sub, socks5Edit_);
    socks5Error_ = label({}, "socks5Error");
    socks5Error_->setProperty("role", "fieldError");
    socks5Error_->hide();
    clientGroup->addWidget(socks5Error_);

    connect(socks5Edit_, &QLineEdit::editingFinished, this, [this] {
        socks5Touched_ = true;
        revalidateClientForwarding(true);
    });
    connect(socks5Edit_, &QLineEdit::textChanged, this, [this] {
        if (socks5HasError_) {
            revalidateClientForwarding(true);
        }
    });

    const QList<ForwardRule> savedRules = splitForwardRules(options_.forward);
    for (qsizetype i = 0; i < savedRules.size() && i < kMaxForwardRules; ++i) {
        addClientForwardRow(savedRules[i], false);
    }
    updateClientForwardButtons();

    QVBoxLayout *allowGroup = settingsGroup(forwarding, "fwdAllowGroup", tr("被控时：允许对方转发到"));
    allowGroup->setSpacing(8);
    allowEmptyLabel_ = label(tr("没有允许的目标，对方不能转发"), "allowEmptyLabel");
    allowEmptyLabel_->setProperty("role", "subtitle");
    allowGroup->addWidget(allowEmptyLabel_);

    allowRulesLayout_ = new QVBoxLayout;
    allowRulesLayout_->setContentsMargins(0, 0, 0, 0);
    allowRulesLayout_->setSpacing(8);
    allowGroup->addLayout(allowRulesLayout_);

    addAllowTarget_ = iconButton(tr("添加目标"), "addAllowTarget", "", "plus");
    allowGroup->addWidget(addAllowTarget_, 0, Qt::AlignLeft);
    connect(addAllowTarget_, &QPushButton::clicked, this, [this] {
        if (allowForwardRows_.size() < kMaxForwardRules) {
            addAllowForwardRow({}, true);
        }
    });

    if (!options_.forwardAllow.isEmpty()) {
        const QStringList items = options_.forwardAllow.split(u',');
        for (const QString &raw : items) {
            const QString target = raw.trimmed();
            if (!target.isEmpty() && allowForwardRows_.size() < kMaxForwardRules) {
                addAllowForwardRow(target, false);
            }
        }
    }
    updateAllowForwardState();
}

void MainWindow::addClientForwardRow(const ForwardRule &rule, bool focusLocal) {
    ClientForwardRow row;
    row.container = new QWidget;
    auto *outer = new QVBoxLayout(row.container);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(4);

    auto *line = new QHBoxLayout;
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(6);

    row.local = new QLineEdit(rule.localPort);
    row.local->setFixedWidth(kForwardPortWidth);
    row.local->setPlaceholderText(tr("本机端口"));
    row.local->setAccessibleName(tr("本机端口"));
    row.local->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("^[0-9]*$")), row.local));

    row.arrow = new IconView(16);
    const QColor muted = forwardMutedColor_.isValid() ? forwardMutedColor_ : palette().color(QPalette::PlaceholderText);
    row.arrow->setIcon(lineIcon("arrow-right", muted));

    row.target = new QLineEdit(rule.remoteTarget);
    row.target->setMinimumWidth(0);
    row.target->setPlaceholderText(tr("对方的主机:端口"));
    row.target->setAccessibleName(tr("对方的主机:端口"));

    row.remove = button({}, {}, "rowDelete");
    row.remove->setIconSize(QSize(kButtonIcon, kButtonIcon));
    const QColor text = forwardTextColor_.isValid() ? forwardTextColor_ : palette().color(QPalette::WindowText);
    row.remove->setIcon(lineIcon("trash", text, {}, muted));

    line->addWidget(row.local);
    line->addWidget(row.arrow);
    line->addWidget(row.target, 1);
    line->addWidget(row.remove);
    outer->addLayout(line);

    row.error = label({}, {});
    row.error->setProperty("role", "fieldError");
    row.error->hide();
    outer->addWidget(row.error);

    QWidget *container = row.container;
    QLineEdit *localEdit = row.local;
    QLineEdit *targetEdit = row.target;
    QPushButton *removeButton = row.remove;

    const auto syncAccessible = [localEdit, targetEdit, removeButton] {
        const QString lp = localEdit->text().trimmed();
        const QString rt = targetEdit->text().trimmed();
        removeButton->setAccessibleName(
            tr("删除规则 %1 到 %2").arg(lp.isEmpty() ? tr("空") : lp, rt.isEmpty() ? tr("空") : rt));
    };
    syncAccessible();

    connect(localEdit, &QLineEdit::editingFinished, this, [this, container, targetEdit] {
        for (ClientForwardRow &item : clientForwardRows_) {
            if (item.container == container) {
                item.localTouched = true;
                if (!targetEdit->hasFocus()) {
                    item.targetTouched = true;
                }
                break;
            }
        }
        revalidateClientForwarding(true);
    });
    connect(targetEdit, &QLineEdit::editingFinished, this, [this, container] {
        for (ClientForwardRow &item : clientForwardRows_) {
            if (item.container == container) {
                item.localTouched = true;
                item.targetTouched = true;
                break;
            }
        }
        revalidateClientForwarding(true);
    });
    connect(localEdit, &QLineEdit::textChanged, this, [this, container, syncAccessible] {
        syncAccessible();
        for (const ClientForwardRow &item : std::as_const(clientForwardRows_)) {
            if (item.container == container && item.hasError) {
                revalidateClientForwarding(true);
                break;
            }
        }
    });
    connect(targetEdit, &QLineEdit::textChanged, this, [this, container, syncAccessible] {
        syncAccessible();
        for (const ClientForwardRow &item : std::as_const(clientForwardRows_)) {
            if (item.container == container && item.hasError) {
                revalidateClientForwarding(true);
                break;
            }
        }
    });
    connect(removeButton, &QPushButton::clicked, this, [this, container] { removeClientForwardRow(container); });

    clientForwardRows_.append(row);
    clientRulesLayout_->addWidget(container);
    reindexClientForwardRows();
    updateClientForwardButtons();
    if (focusLocal) {
        localEdit->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::removeClientForwardRow(QWidget *container) {
    for (qsizetype i = 0; i < clientForwardRows_.size(); ++i) {
        if (clientForwardRows_[i].container == container) {
            ClientForwardRow &row = clientForwardRows_[i];
            clientRulesLayout_->removeWidget(container);
            container->hide();
            container->setObjectName({});
            row.local->setObjectName({});
            row.target->setObjectName({});
            row.remove->setObjectName({});
            row.error->setObjectName({});
            container->setParent(nullptr);
            container->deleteLater();
            clientForwardRows_.removeAt(i);
            break;
        }
    }
    reindexClientForwardRows();
    updateClientForwardButtons();
    revalidateClientForwarding(true);
}

void MainWindow::reindexClientForwardRows() {
    for (qsizetype i = 0; i < clientForwardRows_.size(); ++i) {
        ClientForwardRow &row = clientForwardRows_[i];
        row.container->setObjectName(QStringLiteral("fwdRule-%1").arg(i));
        row.local->setObjectName(QStringLiteral("fwdLocal-%1").arg(i));
        row.target->setObjectName(QStringLiteral("fwdTarget-%1").arg(i));
        row.remove->setObjectName(QStringLiteral("fwdDelete-%1").arg(i));
        row.error->setObjectName(QStringLiteral("fwdError-%1").arg(i));
    }
}

void MainWindow::updateClientForwardButtons() {
    const bool atLimit = clientForwardRows_.size() >= kMaxForwardRules;
    addForwardRule_->setEnabled(!atLimit);
    addForwardRule_->setToolTip(atLimit ? tr("最多添加 16 条规则") : QString());
}

void MainWindow::revalidateClientForwarding(bool saveChanges) {
    const QString s5Text = socks5Edit_->text().trimmed();
    bool s5Ok = false;
    const uint s5Raw = isAsciiDigits(s5Text) ? s5Text.toUInt(&s5Ok) : 0;
    const bool s5ValidNumber = s5Ok && s5Raw >= 1 && s5Raw <= 65535;
    const quint16 s5Port = s5ValidNumber ? static_cast<quint16>(s5Raw) : 0;
    const bool socks5OwnsPort = s5ValidNumber && options_.socks5 == int(s5Port);

    QSet<quint16> usedByRules;
    QList<ForwardRule> validRules;

    for (ClientForwardRow &row : clientForwardRows_) {
        const QString local = row.local->text().trimmed();
        const QString target = row.target->text().trimmed();
        bool localOk = false;
        const uint localRaw = isAsciiDigits(local) ? local.toUInt(&localOk) : 0;
        const bool localInRange = localOk && localRaw >= 1 && localRaw <= 65535;
        const quint16 localPort = localInRange ? static_cast<quint16>(localRaw) : 0;

        QSet<quint16> usedForRow = usedByRules;
        if (socks5OwnsPort) {
            usedForRow.insert(s5Port);
        }

        QString err;
        bool onTarget = false;
        if (row.localTouched) {
            if (row.targetTouched || !target.isEmpty()) {
                err = validateClientRule({local, target}, usedForRow, &onTarget, activeClientForwardPorts_);
            } else {
                // 用户刚离开本机端口并把焦点移到尚空着的目标框：先只查本机端口，不提前把目标框标红
                err = validateClientRule({local, QStringLiteral("127.0.0.1:1")}, usedForRow, &onTarget,
                                         activeClientForwardPorts_);
                onTarget = false;
            }
        }

        setStyleFlag(row.local, "invalid", !err.isEmpty() && !onTarget);
        setStyleFlag(row.target, "invalid", !err.isEmpty() && onTarget);
        row.error->setText(err);
        row.error->setVisible(!err.isEmpty());
        row.hasError = !err.isEmpty();

        if (localInRange && !usedForRow.contains(localPort)) {
            usedByRules.insert(localPort);
        }
        if (err.isEmpty() && !local.isEmpty() && !target.isEmpty()) {
            bool syntaxOk = row.localTouched && (row.targetTouched || !target.isEmpty());
            if (!syntaxOk) {
                QSet<quint16> exempt = activeClientForwardPorts_;
                if (localInRange) {
                    exempt.insert(localPort);
                }
                syntaxOk = validateClientRule({local, target}, usedForRow, &onTarget, exempt).isEmpty();
            }
            if (syntaxOk) {
                validRules.append({local, target});
            }
        }
    }

    QString s5Err;
    if (socks5Touched_) {
        if (!s5Text.isEmpty()) {
            if (!s5ValidNumber) {
                s5Err = QCoreApplication::translate("ashdesk", "端口要在 1～65535 之间");
            } else if (usedByRules.contains(s5Port)) {
                s5Err = QCoreApplication::translate("ashdesk", "本机端口重复");
            } else if (!activeClientForwardPorts_.contains(s5Port) && !isLocalTcpPortAvailable(s5Port)) {
                s5Err = QCoreApplication::translate("ashdesk", "本机端口已被占用");
            }
        }
        setStyleFlag(socks5Edit_, "invalid", !s5Err.isEmpty());
        socks5Error_->setText(s5Err);
        socks5Error_->setVisible(!s5Err.isEmpty());
        socks5HasError_ = !s5Err.isEmpty();
    }

    if (!saveChanges) {
        return;
    }

    bool changed = false;
    const QString nextForward = joinForwardRules(validRules);
    if (options_.forward != nextForward) {
        options_.forward = nextForward;
        changed = true;
    }
    if (socks5Touched_ && s5Err.isEmpty()) {
        const int nextSocks5 = s5Text.isEmpty() ? 0 : int(s5Port);
        if (options_.socks5 != nextSocks5) {
            options_.socks5 = nextSocks5;
            changed = true;
        }
    }
    if (changed) {
        saveOptions();
    }
}

void MainWindow::addAllowForwardRow(const QString &target, bool focusInput) {
    AllowForwardRow row;
    row.container = new QWidget;
    auto *outer = new QVBoxLayout(row.container);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(4);

    auto *line = new QHBoxLayout;
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(6);

    row.target = new QLineEdit(target);
    row.target->setMinimumWidth(0);
    row.target->setPlaceholderText(tr("主机:端口"));
    row.target->setAccessibleName(tr("主机:端口"));

    row.remove = button({}, {}, "rowDelete");
    row.remove->setIconSize(QSize(kButtonIcon, kButtonIcon));
    const QColor muted = forwardMutedColor_.isValid() ? forwardMutedColor_ : palette().color(QPalette::PlaceholderText);
    const QColor text = forwardTextColor_.isValid() ? forwardTextColor_ : palette().color(QPalette::WindowText);
    row.remove->setIcon(lineIcon("trash", text, {}, muted));

    line->addWidget(row.target, 1);
    line->addWidget(row.remove);
    outer->addLayout(line);

    row.error = label({}, {});
    row.error->setProperty("role", "fieldError");
    row.error->hide();
    outer->addWidget(row.error);

    QWidget *container = row.container;
    QLineEdit *targetEdit = row.target;
    QPushButton *removeButton = row.remove;

    const auto syncAccessible = [targetEdit, removeButton] {
        const QString val = targetEdit->text().trimmed();
        removeButton->setAccessibleName(tr("删除目标 %1").arg(val.isEmpty() ? tr("空") : val));
    };
    syncAccessible();

    connect(targetEdit, &QLineEdit::editingFinished, this, [this, container] {
        for (AllowForwardRow &item : allowForwardRows_) {
            if (item.container == container) {
                item.touched = true;
                break;
            }
        }
        revalidateAllowForwarding(true);
    });
    connect(targetEdit, &QLineEdit::textChanged, this, [this, container, syncAccessible] {
        syncAccessible();
        for (const AllowForwardRow &item : std::as_const(allowForwardRows_)) {
            if (item.container == container && item.hasError) {
                revalidateAllowForwarding(true);
                break;
            }
        }
    });
    connect(removeButton, &QPushButton::clicked, this, [this, container] { removeAllowForwardRow(container); });

    allowForwardRows_.append(row);
    allowRulesLayout_->addWidget(container);
    reindexAllowForwardRows();
    updateAllowForwardState();
    if (focusInput) {
        targetEdit->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::removeAllowForwardRow(QWidget *container) {
    for (qsizetype i = 0; i < allowForwardRows_.size(); ++i) {
        if (allowForwardRows_[i].container == container) {
            AllowForwardRow &row = allowForwardRows_[i];
            allowRulesLayout_->removeWidget(container);
            container->hide();
            container->setObjectName({});
            row.target->setObjectName({});
            row.remove->setObjectName({});
            row.error->setObjectName({});
            container->setParent(nullptr);
            container->deleteLater();
            allowForwardRows_.removeAt(i);
            break;
        }
    }
    reindexAllowForwardRows();
    updateAllowForwardState();
    revalidateAllowForwarding(true);
}

void MainWindow::reindexAllowForwardRows() {
    for (qsizetype i = 0; i < allowForwardRows_.size(); ++i) {
        AllowForwardRow &row = allowForwardRows_[i];
        row.container->setObjectName(QStringLiteral("allowRule-%1").arg(i));
        row.target->setObjectName(QStringLiteral("allowTarget-%1").arg(i));
        row.remove->setObjectName(QStringLiteral("allowDelete-%1").arg(i));
        row.error->setObjectName(QStringLiteral("allowError-%1").arg(i));
    }
}

void MainWindow::updateAllowForwardState() {
    allowEmptyLabel_->setVisible(allowForwardRows_.isEmpty());
    const bool atLimit = allowForwardRows_.size() >= kMaxForwardRules;
    addAllowTarget_->setEnabled(!atLimit);
    addAllowTarget_->setToolTip(atLimit ? tr("最多添加 16 条规则") : QString());
}

void MainWindow::revalidateAllowForwarding(bool syncHost) {
    QStringList validTargets;
    for (AllowForwardRow &row : allowForwardRows_) {
        const QString text = row.target->text().trimmed();
        QString err;
        if (row.touched) {
            err = validateForwardAllowTarget(text);
        } else if (!text.isEmpty()) {
            err = validateForwardAllowTarget(text);
        }
        setStyleFlag(row.target, "invalid", !err.isEmpty());
        row.error->setText(err);
        row.error->setVisible(!err.isEmpty());
        row.hasError = !err.isEmpty();
        if (err.isEmpty() && !text.isEmpty()) {
            validTargets.append(text);
        }
    }
    // 出错的行只标红、不放行；其余合法行照常保存并同步到主机
    const QString nextAllow = validTargets.join(u',');
    if (options_.forwardAllow != nextAllow) {
        options_.forwardAllow = nextAllow;
        saveOptions();
        if (syncHost) {
            syncHostSettings();
        }
    }
}

void MainWindow::addWhitelistRow(const QString &rule, bool focusInput) {
    WhitelistRow row;
    row.container = new QWidget;
    auto *outer = new QVBoxLayout(row.container);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(4);

    auto *line = new QHBoxLayout;
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(6);

    row.source = new QLineEdit(rule);
    row.source->setMinimumWidth(0);
    row.source->setPlaceholderText(tr("IP、网段或设备代码，如 192.168.1.0/24、482 113 *"));
    row.source->setAccessibleName(tr("允许的来源"));

    row.remove = button({}, {}, "rowDelete");
    row.remove->setIconSize(QSize(kButtonIcon, kButtonIcon));
    const QColor muted = forwardMutedColor_.isValid() ? forwardMutedColor_ : palette().color(QPalette::PlaceholderText);
    const QColor text = forwardTextColor_.isValid() ? forwardTextColor_ : palette().color(QPalette::WindowText);
    row.remove->setIcon(lineIcon("trash", text, {}, muted));

    line->addWidget(row.source, 1);
    line->addWidget(row.remove);
    outer->addLayout(line);

    row.error = label({}, {});
    row.error->setProperty("role", "fieldError");
    row.error->hide();
    outer->addWidget(row.error);

    QWidget *container = row.container;
    QLineEdit *sourceEdit = row.source;
    QPushButton *removeButton = row.remove;

    const auto syncAccessible = [sourceEdit, removeButton] {
        const QString val = sourceEdit->text().trimmed();
        removeButton->setAccessibleName(tr("删除来源 %1").arg(val.isEmpty() ? tr("空") : val));
    };
    syncAccessible();

    connect(sourceEdit, &QLineEdit::editingFinished, this, [this, container] {
        for (WhitelistRow &item : whitelistRows_) {
            if (item.container == container) {
                item.touched = true;
                break;
            }
        }
        revalidateWhitelist(true);
    });
    connect(sourceEdit, &QLineEdit::textChanged, this, [this, container, syncAccessible] {
        syncAccessible();
        for (const WhitelistRow &item : std::as_const(whitelistRows_)) {
            if (item.container == container && item.hasError) {
                revalidateWhitelist(true);
                break;
            }
        }
    });
    connect(removeButton, &QPushButton::clicked, this, [this, container] { removeWhitelistRow(container); });

    whitelistRows_.append(row);
    whitelistRulesLayout_->addWidget(container);
    reindexWhitelistRows();
    updateWhitelistState();
    if (focusInput) {
        sourceEdit->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::removeWhitelistRow(QWidget *container) {
    for (qsizetype i = 0; i < whitelistRows_.size(); ++i) {
        if (whitelistRows_[i].container == container) {
            WhitelistRow &row = whitelistRows_[i];
            whitelistRulesLayout_->removeWidget(container);
            container->hide();
            container->setObjectName({});
            row.source->setObjectName({});
            row.remove->setObjectName({});
            row.error->setObjectName({});
            container->setParent(nullptr);
            container->deleteLater();
            whitelistRows_.removeAt(i);
            break;
        }
    }
    reindexWhitelistRows();
    updateWhitelistState();
    revalidateWhitelist(true);
}

void MainWindow::reindexWhitelistRows() {
    for (qsizetype i = 0; i < whitelistRows_.size(); ++i) {
        WhitelistRow &row = whitelistRows_[i];
        row.container->setObjectName(QStringLiteral("whitelistRule-%1").arg(i));
        row.source->setObjectName(QStringLiteral("whitelistSource-%1").arg(i));
        row.remove->setObjectName(QStringLiteral("whitelistDelete-%1").arg(i));
        row.error->setObjectName(QStringLiteral("whitelistError-%1").arg(i));
    }
}

void MainWindow::updateWhitelistState() {
    bool hasValidRule = false;
    for (const WhitelistRow &row : std::as_const(whitelistRows_)) {
        const QString rule = normalizeWhitelistRule(row.source->text());
        if (!rule.isEmpty() && whitelistSourceError(rule).isEmpty()) {
            hasValidRule = true;
            break;
        }
    }
    whitelistEmptyBanner_->setVisible(!hasValidRule);
    whitelistEmptyNote_->setVisible(!hasValidRule);
    const bool atLimit = whitelistRows_.size() >= kMaxWhitelistRules;
    addWhitelistRule_->setEnabled(!atLimit);
    addWhitelistRule_->setToolTip(atLimit ? tr("最多添加 64 条来源规则") : QString());
}

void MainWindow::revalidateWhitelist(bool syncHost) {
    QStringList validRules;
    for (WhitelistRow &row : whitelistRows_) {
        const QString rule = normalizeWhitelistRule(row.source->text());
        QString err;
        if (row.touched || !rule.isEmpty()) {
            err = whitelistSourceError(rule);
        }
        setStyleFlag(row.source, "invalid", !err.isEmpty());
        row.error->setText(err);
        row.error->setVisible(!err.isEmpty());
        row.hasError = !err.isEmpty();
        if (err.isEmpty() && !rule.isEmpty()) {
            validRules.append(rule);
        }
    }
    updateWhitelistState();
    // 出错的行只标红、不放行；其余合法行照常保存并同步到主机
    if (options_.whitelist != validRules) {
        options_.whitelist = validRules;
        options_.save(settings_);
    updateLanDiscoveryState();
        if (syncHost && host_.busy()) {
            syncWhitelistToHost();
        }
        message(settings_.status() != QSettings::NoError ? tr("设置保存失败，请检查配置目录权限") : tr("设置已保存"));
    }
}

void MainWindow::syncWhitelistToHost() {
    if (!host_.busy()) {
        return;
    }
    whitelistAddsPending_ = 0;
    whitelistAddFailed_ = false;
    host_.send(QStringLiteral("whitelist clear"));
    for (const QString &raw : std::as_const(options_.whitelist)) {
        const QString rule = normalizeWhitelistRule(raw);
        if (!rule.isEmpty() && whitelistSourceError(rule).isEmpty()) {
            host_.send(QStringLiteral("whitelist add %1").arg(rule));
            ++whitelistAddsPending_;
        }
    }
    whitelistApplyCommand_ = options_.whitelistOn ? QStringLiteral("whitelist apply on") : QStringLiteral("whitelist apply off");
    if (whitelistAddsPending_ == 0) {
        finishWhitelistSync();
    }
}

// 每条 add 都得到答复后才 apply：主机只认暂存区里收下的规则，漏了一条就别 apply，让主机留着原来的列表
void MainWindow::finishWhitelistSync() {
    const QString apply = std::exchange(whitelistApplyCommand_, {});
    if (apply.isEmpty()) {
        return;
    }
    if (!whitelistAddFailed_) {
        host_.send(apply);
        return;
    }
    message(tr("访问白名单没能保存"));
    // 回显主机真正生效的列表，界面不再停在没生效的那份上
    whitelistQueryPending_ = true;
    whitelistQueried_.clear();
    host_.send(QStringLiteral("whitelist query"));
}

void MainWindow::queryHostWhitelist() {
    if (!host_.attached()) {
        return;
    }
    whitelistQueryPending_ = true;
    whitelistQueried_.clear();
    host_.send(QStringLiteral("whitelist query"));
}

bool MainWindow::isSecuritySectionVisible() const {
    return pages_ && pages_->currentIndex() == kAdvancedSettingsPage && advStack_ &&
           advStack_->currentIndex() == int(AdvancedSection::Security);
}

bool MainWindow::isHistorySectionVisible() const {
    return pages_ && pages_->currentIndex() == kAdvancedSettingsPage && advStack_ &&
           advStack_->currentIndex() == int(AdvancedSection::ConnectionHistory);
}

void MainWindow::applyQueriedWhitelist(bool on, const QStringList &rules) {
    QStringList validRules;
    for (const QString &raw : rules) {
        const QString rule = normalizeWhitelistRule(raw);
        if (!rule.isEmpty() && validRules.size() < kMaxWhitelistRules && whitelistSourceError(rule).isEmpty()) {
            validRules.append(rule);
        }
    }
    options_.whitelistOn = on;
    options_.whitelist = validRules;
    options_.save(settings_);
    updateLanDiscoveryState();
    {
        const QSignalBlocker blocker(whitelistToggle_);
        whitelistToggle_->setChecked(on);
    }
    whitelistSection_->setVisible(on);
    while (!whitelistRows_.isEmpty()) {
        WhitelistRow row = whitelistRows_.takeLast();
        whitelistRulesLayout_->removeWidget(row.container);
        row.container->hide();
        row.container->setObjectName({});
        row.source->setObjectName({});
        row.remove->setObjectName({});
        row.error->setObjectName({});
        row.container->setParent(nullptr);
        row.container->deleteLater();
    }
    for (const QString &rule : std::as_const(validRules)) {
        addWhitelistRow(rule, false);
    }
    updateWhitelistState();
    revalidateWhitelist(false);
}

void MainWindow::saveOptions() {
    const bool languageChanged = options_.language != language_->currentIndex();
    options_.theme = theme_->currentIndex();
    options_.material = material_->currentIndex();
    options_.reduceTransparency = reduceTransparency_->isChecked();
    options_.reduceMotion = reduceMotion_->isChecked();
    options_.language = language_->currentIndex();
    options_.authentication = credFile_->isChecked() ? 1 : 0;
    options_.keyFile = keyFile_->text().trimmed();
    options_.port = port_->value();
    if (const int fpsId = fpsGroup_->checkedId(); fpsId > 0) {
        options_.fps = fpsId;
    } else {
        bool ok = false;
        const int customFps = fpsCustomInput_->text().trimmed().toInt(&ok);
        if (ok && customFps >= 30 && customFps <= 144) options_.fps = customFps;
    }
    options_.bitrate = bitrateSlider_->value();
    if (const int presetId = qualityPresetGroup_->checkedId(); presetId >= 0 && presetId <= kQualityPresetLast) {
        options_.qualityPreset = presetId;
    }
    options_.audio = audio_->isChecked();
    options_.microphone = microphone_->isChecked();
    if (audioOutput_) {
        const int idx = audioOutput_->currentIndex();
        options_.audioDevice = idx >= 0 ? audioOutput_->itemData(idx).toString().trimmed() : QString();
        const QString rawName = idx >= 0 ? audioOutput_->itemData(idx, Qt::UserRole + 1).toString().trimmed() : QString();
        options_.audioDeviceName = options_.audioDevice.isEmpty()
                                       ? QString()
                                       : (!rawName.isEmpty() ? rawName : audioOutput_->itemText(idx).trimmed());
    }
    options_.clipboard = clipboard_->isChecked();
    options_.files = files_->isChecked();
    options_.defaultDevicePerms = defaultPermsPicker_->permissions();
    options_.allowCurtain = allowCurtain_->isChecked();
    if (allowForceVirtual_) options_.allowForceVirtual = allowForceVirtual_->isChecked();
    options_.viewOnly = viewOnly_->isChecked();
    if (!client_.busy()) sessionViewOnly_ = options_.viewOnly;
    options_.metered = metered_->isChecked();
    options_.textTiles = textTiles_->isChecked();
    options_.hostControl = hostControl_->isChecked();
    options_.lockAfterSession = lockAfterSession_->isChecked();
    options_.numberHost = numberHost_->isChecked();
    options_.totp = totp_->currentIndex();
    options_.confirm = confirm_->currentIndex();
    if (reconfirm_) options_.reconfirm = std::clamp(reconfirm_->currentIndex(), 0, 2);
    options_.rendezvous = rendezvous_->text().trimmed();
    if (relayServer_) options_.relayServer = relayServer_->text().trimmed();
    if (serverKey_ && serverKey_->isEnabled() && !isBuiltInServer(options_.rendezvous)) {
        options_.serverKey = serverKey_->text().trimmed();
    }
    if (accountServer_) {
        options_.accountServer =
            (accountPage_ && accountPage_->isSignedIn()) ? committedAccountServer_ : accountServer_->text().trimmed();
    }
    if (proxyTypeGroup_ && proxyTypeGroup_->checkedId() >= 0) {
        options_.proxyType = std::clamp(proxyTypeGroup_->checkedId(), 0, 3);
    }
    if (proxyAddressEdit_) options_.proxyAddress = proxyAddressEdit_->text().trimmed();
    if (proxyUserEdit_) options_.proxyUsername = proxyUserEdit_->text().trimmed();
    if (wsSwitch_) options_.useWebSocket = wsSwitch_->isChecked();
    if (disableUdpSwitch_) options_.disableUdp = disableUdpSwitch_->isChecked();
    if (insecureTlsSwitch_) options_.allowInsecureTls = insecureTlsSwitch_->isChecked();
    if (lanDiscSwitch_) options_.lanDiscovery = lanDiscSwitch_->isChecked();
    probeController_.setCustomRendezvousServer(!isBuiltInServer(options_.rendezvous));
    options_.whitelistOn = whitelistToggle_->isChecked();
    if (allowWakeOnLan_) options_.wakeOnLan = allowWakeOnLan_->isChecked();
    if (autoCheckUpdateToggle_) options_.autoCheckUpdate = autoCheckUpdateToggle_->isChecked();
    if (autoAfterSessionToggle_) options_.autoUpdateAfterSession = autoAfterSessionToggle_->isChecked();
    options_.save(settings_);
    accountClient_.applyNetworkOptions(options_);
    if (accountPage_) accountPage_->setOptions(options_);
    updateTransportNotes();
    updateRouteLockState();
    updateLanDiscoveryState();
    refreshDeviceViews();
    if (netdiagCompleted_ && !netdiagRunning_ && currentNetdiagInputs() != lastNetdiagInputs_) {
        netdiagNote_->setText(tr("网络或传输设置已更改，请重新诊断"));
    }
    if (!serviceError_.isEmpty()) {
        serviceError_.clear();
        showService();
    }
    const bool isFile = options_.authentication == 1;
    keyFile_->setEnabled(isFile);
    browseKey_->setEnabled(isFile);
    applyTheme();
    if (settings_.status() != QSettings::NoError) message(tr("设置保存失败，请检查配置目录权限"));
    else if (languageChanged) message(tr("重新打开 AshDesk 后切换语言"));
    else message(tr("设置已保存"));
    settingsSync_.notifyLocalOptionsChanged();
}

void MainWindow::updateSaveDirLabels() {
    if (shotDirLabel_) {
        const QString text = displaySaveDir(options_.screenshotDir, false);
        shotDirLabel_->setText(text);
        shotDirLabel_->setToolTip(text);
    }
    if (recordDirLabel_) {
        const QString text = displaySaveDir(options_.recordDir, true);
        recordDirLabel_->setText(text);
        recordDirLabel_->setToolTip(text);
    }
}

void MainWindow::chooseSaveDir(bool isVideo) {
    QString initialDir = isVideo ? options_.recordDir.trimmed() : options_.screenshotDir.trimmed();
    if (initialDir.isEmpty()) {
        initialDir = QStandardPaths::writableLocation(
            isVideo ? QStandardPaths::MoviesLocation : QStandardPaths::PicturesLocation);
    }
    const QString picked = saveDirPicker_
                               ? saveDirPicker_(isVideo)
                               : QFileDialog::getExistingDirectory(
                                     this, isVideo ? tr("更改录像保存位置") : tr("更改截图保存位置"), initialDir);
    const QString clean = picked.trimmed();
    if (clean.isEmpty()) return;
    if (isVideo) options_.recordDir = clean;
    else options_.screenshotDir = clean;
    updateSaveDirLabels();
    saveOptions();
    if (settings_.status() == QSettings::NoError) {
        message(tr("新开的会话生效"));
    }
}

void MainWindow::commitBitrateIfChanged() {
    if (!bitrateSlider_) return;
    const int current = bitrateSlider_->value();
    if (current == lastSyncedBitrate_) return;
    lastSyncedBitrate_ = current;
    syncHostSettings();
}

void MainWindow::updateQualityServiceNote() {
    if (!qualityServiceNote_ || !qualityPlainNote_) return;
    const ServiceInspection info = inspectCurrentService();
    const bool byService = host_.attached() || (info.installed && info.running && isServiceFromHere(info.commandLine));
    qualityServiceNote_->setVisible(byService);
    qualityPlainNote_->setVisible(!byService);
}

QString MainWindow::qualityPresetDescription(int preset) const {
    if (preset == 0) return tr("画质优先，网速不够时帧率先降");
    if (preset == 2) return tr("帧率优先，网速不够时画质先降");
    if (preset == 3) return tr("黑白画面，最省流量，文字照样清楚");
    if (preset == 4) return tr("不限码率，画面最好，适合局域网");
    if (preset == 5) return tr("码率上限更高，适合网速快的时候");
    return tr("画质和帧率兼顾");
}

void MainWindow::refreshAudioOutputs() {
    if (!audioOutput_) return;
    const QSignalBlocker blocker(audioOutput_);
    audioOutput_->clear();
    audioOutput_->addItem(tr("跟随系统", "audioOutput"), QString{});

    const QList<AudioOutputDevice> devices = enumerateAudioOutputs();
    QHash<QString, int> nameCounts;
    for (const AudioOutputDevice &dev : devices) {
        nameCounts[dev.name] = nameCounts.value(dev.name, 0) + 1;
    }
    QHash<QString, int> seenCounts;
    int matchedIndex = 0;
    const QString savedId = options_.audioDevice.trimmed();
    for (const AudioOutputDevice &dev : devices) {
        const int order = seenCounts.value(dev.name, 0) + 1;
        seenCounts[dev.name] = order;
        const QString labelText =
            nameCounts.value(dev.name, 0) > 1 ? QStringLiteral("%1 (#%2)").arg(dev.name).arg(order) : dev.name;
        audioOutput_->addItem(labelText, dev.id);
        audioOutput_->setItemData(audioOutput_->count() - 1, dev.name, Qt::UserRole + 1);
        if (!savedId.isEmpty() && dev.id == savedId) {
            matchedIndex = audioOutput_->count() - 1;
        }
    }
    if (!savedId.isEmpty() && matchedIndex == 0) {
        const QString missingName =
            options_.audioDeviceName.trimmed().isEmpty() ? savedId : options_.audioDeviceName.trimmed();
        audioOutput_->addItem(tr("%1（未连接）").arg(missingName), savedId);
        audioOutput_->setItemData(audioOutput_->count() - 1, missingName, Qt::UserRole + 1);
        matchedIndex = audioOutput_->count() - 1;
    }
    audioOutput_->setCurrentIndex(matchedIndex);
}

void MainWindow::syncHostSettings() {
    if (!host_.busy() || hostRestart_ || closing_) return;
    const QStringList next = hostArguments(options_, host_.attached() ? Pairing::None : hostPairing_, hostStore());
    if (next == appliedHostArgs_) return;
    if (host_.attached()) {
        appliedHostArgs_ = next;
        message(tr("设置已保存；系统服务的主机按安装时的设置运行，被控端设置要重装系统服务后才对它生效"));
        return;
    }
    // 新设置起不来主机（缺密钥文件、二次验证密钥）：现在这个不停，等补上了再说（这两个函数自己报原因）
    if (!authenticationReady() || !totpReady()) return;
    if (hostPhase_ == "stream" && !confirm(this, tr("设置"), tr("被控端设置要重启主机才生效，重启会结束当前会话，现在重启？"))) {
        message(tr("设置已保存；新的被控端设置将在当前会话结束并重启主机后生效"));
        return;
    }
    hostRestart_ = hostPairing_;
    host_.stop();
}

void MainWindow::applyTheme() {
    // 动效不算在 appearance_ 里：只拨了“减少动态效果”时下面会早退。点它的那一下它自己已经开始滑了，跟别的一起停住
    setReduceMotion(options_.reduceMotion);
    if (options_.reduceMotion) {
        for (auto *toggle : findChildren<ToggleSwitch *>()) toggle->snap();
    }
    if (homeDevicesView_) homeDevicesView_->setReduceMotion(options_.reduceMotion);
    if (devicesView_) devicesView_->setReduceMotion(options_.reduceMotion);
    railStatus_->syncAnimation();
    QStyleHints *hints = QGuiApplication::styleHints();
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    {
        // Also themes the native title bar; the blocker avoids re-entering through colorSchemeChanged.
        const QSignalBlocker blocker(hints);
        if (options_.theme == 0) hints->unsetColorScheme();
        else hints->setColorScheme(options_.theme == 2 ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
    }
#endif
    const bool dark = options_.theme == 0 ? hints->colorScheme() == Qt::ColorScheme::Dark : options_.theme == 2;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    const bool highContrast = hints->accessibility()->contrastPreference() == Qt::ContrastPreference::HighContrast;
#else
    const bool highContrast = false;
#endif
    const Material material = (highContrast || options_.reduceTransparency) ? Material::Solid : Material(options_.material);
    const int appearance = int(dark) + 2 * int(material) + 8 * int(highContrast);
    if (appearance == appearance_) return;
    appearance_ = appearance;
    surface_->setAppearance(dark, material, highContrast);
    const bool glass = material != Material::Solid;

    const QColor text(dark ? "#E9EDF2" : "#161B22");
    const QColor muted = highContrast ? QColor(dark ? "#CBD3DC" : "#3B4452")
        : glass                       ? QColor(dark ? "#B4BDC9" : "#434C5A")
                                      : QColor(dark ? "#A3ADBA" : "#586272");
    const QColor accent("#0A74DA");
    const QColor accentText(dark ? "#6BBCFF" : "#0063C7");
    const QColor window(dark ? "#0E1217" : "#E8ECF1");
    const QColor field(dark ? "#171C23" : "#FFFFFF");
    const QColor line = highContrast ? (dark ? rgba(255, 255, 255, .45) : rgba(0, 0, 0, .42))
                                     : (dark ? rgba(233, 237, 242, .09) : rgba(22, 27, 34, .10));
    const QColor strong = highContrast ? (dark ? rgba(255, 255, 255, .60) : rgba(0, 0, 0, .55))
                                       : (dark ? rgba(233, 237, 242, .16) : rgba(22, 27, 34, .16));
    const QColor hover = dark ? rgba(255, 255, 255, .07) : rgba(22, 27, 34, .06);
    const QColor buttonFill = glass ? (dark ? rgba(255, 255, 255, .08) : rgba(255, 255, 255, .62))
                                    : QColor(dark ? "#20262F" : "#FFFFFF");
    const QColor buttonHover = glass ? (dark ? rgba(255, 255, 255, .14) : rgba(255, 255, 255, .86))
                                     : QColor(dark ? "#272E38" : "#F3F5F8");
    const QColor selected = glass ? (dark ? rgba(255, 255, 255, .12) : rgba(255, 255, 255, .78))
                                  : (dark ? rgba(107, 188, 255, .16) : rgba(10, 116, 218, .13));
    const QColor content = glass ? (dark ? rgba(23, 28, 35, .88) : rgba(255, 255, 255, .86)) : field;
    const QColor ring(dark ? "#6BBCFF" : "#0A74DA");
    const QColor dangerText(dark ? "#FF8A8A" : "#B4232A");
    const QColor warnText(dark ? "#FFC255" : "#8A5600");
    const QColor goodText(dark ? "#4ADE80" : "#137A48");
    const QColor diagOk(dark ? "#36D38A" : "#158A52");
    // 分段按钮选中的那一档：玻璃材质同选中底色，实色材质是实色卡面（glass.css 的 .seg）；点不了的按设计稿淡到 .6
    const QColor segment = glass ? selected : QColor(dark ? "#1E242D" : "#FFFFFF");
    QColor faint = muted;
    faint.setAlphaF(.6f);

    QPalette palette;
    palette.setColor(QPalette::Window, window);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, field);
    palette.setColor(QPalette::AlternateBase, window);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::Button, field);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::PlaceholderText, muted);
    palette.setColor(QPalette::ToolTipBase, field);
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::Link, accentText);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, muted);
    qApp->setPalette(palette);

    // Longer keys first so "@accentHover" is not consumed by "@accent".
    const QList<QPair<QString, QColor>> tokens{
        {"@accentHover", QColor("#0B67C2")}, {"@accentText", accentText}, {"@buttonHover", buttonHover},
        {"@accentSoft", dark ? rgba(107, 188, 255, .16) : rgba(10, 116, 218, .13)},
        {"@infoLine", dark ? rgba(107, 188, 255, .34) : rgba(10, 116, 218, .25)},
        {"@selected", selected}, {"@content", content}, {"@window", window},
        {"@button", buttonFill}, {"@accent", accent},
        {"@dangerText", dangerText}, {"@dangerSoft", rgba(217, 48, 54, .14)},
        {"@dangerLine", rgba(217, 48, 54, dark ? .38 : .28)}, {"@danger", QColor("#D93036")},
        {"@warnText", warnText}, {"@warnSoft", rgba(217, 138, 0, .16)},
        {"@warnNote", rgba(217, 138, 0, .12)}, {"@warnLine", rgba(217, 138, 0, dark ? .36 : .28)},
        {"@goodText", goodText}, {"@goodSoft", rgba(31, 178, 107, dark ? .16 : .12)},
        {"@goodLine", rgba(31, 178, 107, dark ? .36 : .28)},
        {"@strong", strong}, {"@muted", muted}, {"@hover", hover}, {"@field", field}, {"@text", text}, {"@line", line},
        {"@ring", ring}, {"@solidPop", QColor(dark ? "#1B2129" : "#FFFFFF")}, {"@segment", segment}, {"@faint", faint},
        {"@scrim", dark ? rgba(0, 0, 0, .45) : rgba(14, 18, 23, .26)}};
    QString sheet = QString::fromUtf8(kStyleSheet);
    for (const auto &[key, color] : tokens) sheet.replace(key, css(color));
    setStyleSheet(sheet);

    forwardTextColor_ = text;
    forwardMutedColor_ = muted;
    homeTextColor_ = text;
    homeMutedColor_ = muted;
    for (const auto &[target, symbol] : icons_) {
        if (!target) continue;
        const QString role = target->property("role").toString();
        if (role == "primary" || role == "danger") target->setIcon(lineIcon(symbol, Qt::white, {}, muted));
        else target->setIcon(lineIcon(symbol, text, {}, muted));
    }
    if (showPassword_) {
        showPassword_->setIcon(lineIcon(showPassword_->isChecked() ? QStringLiteral("eye-off") : QStringLiteral("eye"),
                                        homeTextColor_, {}, homeMutedColor_));
    }
    if (copyCodeTip_) copyCodeTip_->setCheckColor(goodText);
    if (copyBothTip_) copyBothTip_->setCheckColor(goodText);
    if (hostStatusDot_) hostStatusDot_->setMutedColor(muted);
    for (const ClientForwardRow &row : std::as_const(clientForwardRows_)) {
        if (row.arrow) row.arrow->setIcon(lineIcon("arrow-right", muted));
        if (row.remove) row.remove->setIcon(lineIcon("trash", text, {}, muted));
    }
    for (const AllowForwardRow &row : std::as_const(allowForwardRows_)) {
        if (row.remove) row.remove->setIcon(lineIcon("trash", text, {}, muted));
    }
    for (const WhitelistRow &row : std::as_const(whitelistRows_)) {
        if (row.remove) row.remove->setIcon(lineIcon("trash", text, {}, muted));
    }
    for (const ShortcutUiRow &row : std::as_const(shortcutRows_)) {
        if (row.keep && row.clear) row.clear->setIcon(lineIcon("close", faint));
    }
    // 侧栏和子导航：平常次要文字色，悬停正文色，选中强调色、铺选中底色；玻璃材质下选中的再描一圈细边
    const NavButton::Colors navigation{muted, text, accentText, selected,
                                       glass ? (dark ? rgba(255, 255, 255, .10) : rgba(15, 25, 40, .06)) : QColor(Qt::transparent),
                                       ring};
    for (NavButton *item : findChildren<NavButton *>()) {
        item->setColors(navigation);
    }
    railStatus_->setMutedColor(muted);
    logo_->setIcon(brandIcon(dark));
    if (trayHeaderBrand_) trayHeaderBrand_->setIcon(brandIcon(dark));
    if (trayHeaderDot_) trayHeaderDot_->setMutedColor(muted);
    historyButton_->setIcon(lineIcon("clock", muted, text));
    addressErrorIcon_->setIcon(addressWarnShown_ ? warnIcon_ : lineIcon("alert", dangerText));
    fixedPassErrorIcon_->setIcon(lineIcon("alert", dangerText));
    exportErrorIcon_->setIcon(lineIcon("alert", dangerText));
    importErrorIcon_->setIcon(lineIcon("alert", dangerText));
    importFileIcon_->setIcon(lineIcon("file", muted));
    connectingIcon_->setIcon(lineIcon("monitor", accentText));
    passwordIcon_->setIcon(lineIcon("lock", accentText));
    revealPassword_->setIcon(lineIcon("eye", muted, text));
    warnIcon_ = lineIcon("warning", warnText);
    errorIcon_ = lineIcon("warning", dangerText);
    infoIcon_ = lineIcon("info", accentText);
    alertIcon_ = lineIcon("alert", dangerText);
    passwordNoteIcon_->setIcon(warnIcon_);
    importWarnIcon_->setIcon(warnIcon_);
    whitelistEmptyIcon_->setIcon(warnIcon_);
    if (wolPowerNoteIcon_) wolPowerNoteIcon_->setIcon(warnIcon_);
    if (serverKeyMissingIcon_) serverKeyMissingIcon_->setIcon(warnIcon_);
    if (serverKeyErrorIcon_) serverKeyErrorIcon_->setIcon(alertIcon_);
    if (proxyDownIcon_) proxyDownIcon_->setIcon(alertIcon_);
    if (proxyAuthIcon_) proxyAuthIcon_->setIcon(alertIcon_);
    if (tcpOnlyNoteIcon_) tcpOnlyNoteIcon_->setIcon(infoIcon_);
    if (portMapAskIcon_) portMapAskIcon_->setIcon(infoIcon_);
    portMapOkIcon_ = lineIcon("check", goodText);
    updatePortMapUi();
    if (insecureTlsNoteIcon_) insecureTlsNoteIcon_->setIcon(warnIcon_);
    updateScreenSourceUi();
    if (wakeFailedDialog_) wakeFailedDialog_->setColors(warnText, text, muted);
    if (pairingDialog_) {
        pairingDialog_->applyTheme(line, accent, text, text, muted, warnText, dangerText, goodText);
    }
    if (installDialog_) {
        installDialog_->setColors(dangerText, goodText, muted, accentText);
    }
    if (updateToastIcon_) updateToastIcon_->setIcon(lineIcon("check", goodText));
    if (updateToastClose_) updateToastClose_->setIcon(lineIcon("close", muted, text));
    if (lanToastIcon_) lanToastIcon_->setIcon(lineIcon("check", goodText));
    if (updateConflictIcon_) updateConflictIcon_->setIcon(warnIcon_);
    if (updateVerifyIcon_) updateVerifyIcon_->setIcon(errorIcon_);
    serviceInstallInfoIcon_->setIcon(infoIcon_);
    if (qualityServiceIcon_) qualityServiceIcon_->setIcon(infoIcon_);
    serviceNoteIcon_->setIcon(serviceNote_->property("tone").toString() == QLatin1String("err") ? alertIcon_ : infoIcon_);
    failureIcon_->setIcon(failureBadge_->property("tone").toString() == QLatin1String("warn") ? warnIcon_ : errorIcon_);
    for (StepSpinner *mark : findChildren<StepSpinner *>()) {
        mark->setLineColor(strong);
    }
    for (DiagStatusIcon *mark : findChildren<DiagStatusIcon *>()) {
        mark->setColors(muted, accent, diagOk, dangerText);
        mark->syncAnimation();
    }
    const QColor starGold(QStringLiteral("#F5A524"));
    if (homeDevicesView_) homeDevicesView_->setColors(text, muted, starGold);
    if (devicesView_) devicesView_->setColors(text, muted, starGold);
    if (groupFilterMenu_) groupFilterMenu_->setColors(accentText, text);
    if (manageGroupsDialog_) manageGroupsDialog_->setColors(text, muted);
    if (addDeviceDialog_) addDeviceDialog_->setColors(dangerText, warnText);
    if (importConfigDialog_) importConfigDialog_->setColors(dangerText, goodText, muted);
    if (crossServerConfirmDialog_) crossServerConfirmDialog_->setColors(warnText);
    if (accountPage_) accountPage_->applyTheme(text, muted, accentText, dangerText, warnText, goodText, line);
    if (accountChangePasswordDialog_) accountChangePasswordDialog_->applyTheme(dangerText, muted);
    if (secretsSetupDialog_) secretsSetupDialog_->applyTheme(text, muted, dangerText, goodText);
    if (secretsUnlockDialog_) secretsUnlockDialog_->applyTheme(dangerText, muted);
    if (secretsRecoveryDialog_) secretsRecoveryDialog_->applyTheme(dangerText, muted, goodText);
    if (secretsClearDialog_) secretsClearDialog_->applyTheme(dangerText, muted);
    if (syncConflictDialog_) syncConflictDialog_->setIcon(warnIcon_);
    setProperty("darkTheme", dark);
}

void MainWindow::showPage(int index) {
    closeHistoryPopup();
    if (deviceRowMenu_) deviceRowMenu_->hide();
    // 每次回到主页，「仅查看」照设置里的「默认仅查看」摆（正在连的那次不动）。先拨再切页：开关看不见时不滑
    if (index == kHomePage && pages_->currentIndex() != kHomePage && activeClientCount() == 0) {
        connectViewOnly_->setChecked(options_.viewOnly);
    }
    pages_->setCurrentIndex(index);
    if (auto *scroll = qobject_cast<QScrollArea *>(pages_->currentWidget())) {
        QCoreApplication::sendPostedEvents(scroll, QEvent::LayoutRequest);
        if (QWidget *content = scroll->widget()) {
            if (QLayout *l = content->layout()) l->activate();
            const int vpW = scroll->viewport()->width();
            if (vpW > 0 && content->width() > vpW && content->minimumSizeHint().width() <= vpW) {
                content->resize(vpW, content->height());
                if (QLayout *l = content->layout()) l->activate();
            }
        }
    }
    navigation_[index]->setChecked(true);
    if (index == kHomePage) {
        refreshDeviceViews();
        syncProbeTargets(false);
    }
    if (index == kDevicesPage) {
        refreshDeviceViews();
        if (QFileInfo(coreProgram(true)).isExecutable() || host_.attached()) {
            refreshPairedTrustStates();
            refreshPaired();
        }
        syncProbeTargets(false);
    }
    if (index == kBasicSettingsPage) {
        if (auto *stack = findChild<QStackedWidget *>(QStringLiteral("basicStack"));
            stack && stack->currentIndex() == int(BasicSection::Audio)) {
            refreshAudioOutputs();
        }
    }
    if (index == kAdvancedSettingsPage) {
        if (advStack_ && advStack_->currentIndex() == int(AdvancedSection::Network)) {
            refreshProxySecretStatus();
        }
        if (isSecuritySectionVisible()) {
            queryHostWhitelist();
        }
        if (advStack_ && advStack_->currentIndex() == int(AdvancedSection::ConnectionHistory)) {
            requestIncomingHistory(0);
        }
    }
    updateLanDiscoveryState();
    updatePresencePolling();
}

void MainWindow::openBasicSection(BasicSection section) {
    showPage(kBasicSettingsPage);
    findChild<NavButton *>(QStringLiteral("basicNav%1").arg(int(section)))->click();
}

void MainWindow::openAdvancedSection(AdvancedSection section) {
    showPage(kAdvancedSettingsPage);
    findChild<NavButton *>(QStringLiteral("advNav%1").arg(int(section)))->click();
}

void MainWindow::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
    applyResponsiveLayout();
    updateLanDiscoveryState();
    updatePresencePolling();
}

void MainWindow::hideEvent(QHideEvent *event) {
    QMainWindow::hideEvent(event);
    updateLanDiscoveryState();
    updatePresencePolling();
}

void MainWindow::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    closeHistoryPopup();
    applyResponsiveLayout();
}

void MainWindow::applyResponsiveLayout() {
    modalOverlay_->setGeometry(surface_->rect());
    setNarrowMode(width() < kHomeNarrowWidth);
    compactSettings_ = width() < kSettingsNarrowWidth;
    if (historyTop_) {
        historyTop_->setDirection(compactSettings_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    }
    if (proxyTypeRow_) {
        proxyTypeRow_->setDirection(compactSettings_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        if (QWidget *typeWidget = proxyTypeRow_->itemAt(1) ? proxyTypeRow_->itemAt(1)->widget() : nullptr) {
            proxyTypeRow_->setAlignment(typeWidget, compactSettings_ ? Qt::AlignLeft : Qt::AlignVCenter);
        }
    }
    if (defaultPermsPicker_) {
        defaultPermsPicker_->setColumns(compactSettings_ ? 2 : 4);
    }
    for (const SettingsSubnavEntry &entry : std::as_const(settingsWraps_)) {
        entry.wrap->setDirection(compactSettings_ ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        entry.wrap->setAlignment(entry.subnav, compactSettings_ ? Qt::Alignment() : Qt::AlignTop);
        entry.flow->setSingleColumn(!compactSettings_);
        for (NavButton *btn : entry.buttons) {
            btn->setCompact(compactSettings_);
        }
        if (compactSettings_) {
            entry.subnav->setMinimumWidth(0);
            entry.subnav->setMaximumWidth(QWIDGETSIZE_MAX);
            QSizePolicy sp = entry.subnav->sizePolicy();
            sp.setHorizontalPolicy(QSizePolicy::Expanding);
            sp.setHeightForWidth(true);
            entry.subnav->setSizePolicy(sp);
        } else {
            QSizePolicy sp = entry.subnav->sizePolicy();
            sp.setHorizontalPolicy(QSizePolicy::Fixed);
            sp.setHeightForWidth(true);
            entry.subnav->setSizePolicy(sp);
            entry.subnav->setFixedWidth(kSubnavWidth + entry.subnav->contentsMargins().left() +
                                        entry.subnav->contentsMargins().right());
        }
        entry.body->updateGeometry();
        entry.subnav->updateGeometry();
    }
    clampModalSheets();
    repositionFloatingUpdateWidgets();
}

void MainWindow::setNarrowMode(bool narrow) {
    narrowWindow_ = narrow;
    homeTop_->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    if (qualityPresetRow_) {
        qualityPresetRow_->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        qualityPresetRow_->setSpacing(narrow ? 6 : 16);
        qualityPresetRow_->setStretch(0, narrow ? 0 : 1);   // 竖排时名字不伸长：不然整页多出来的高度都给了它
    }
    const bool deviceNarrow = width() < kDeviceNarrowBreakpointPx;
    if (homeDevicesView_) homeDevicesView_->setNarrowMode(deviceNarrow);
    if (devicesView_) devicesView_->setNarrowMode(deviceNarrow);
    if (accountPage_) accountPage_->setNarrowMode(width() < kAccountNarrowWidth);
}

void MainWindow::clampModalSheets() {
    if (!modalOverlay_) return;
    const QSize viewportSize = modalOverlay_->size().isEmpty() ? size() : modalOverlay_->size();
    const int availW = qMax(280, viewportSize.width() - 32);
    const int availH = qMax(200, viewportSize.height() - 40);
    for (GlassPanel *sheet : std::as_const(allSheets_)) {
        const QMargins shadow = sheet->contentsMargins();
        const int defaultSheetW = kDialogWidth + shadow.left() + shadow.right();
        const int pref = sheet->property("preferredWidth").toInt();
        const int targetW = qBound(280, pref > 0 ? pref : defaultSheetW, availW);
        const int bodyW = qMax(1, targetW - shadow.left() - shadow.right());
        if (auto *scroll = sheet->findChild<QScrollArea *>("sheetScroll", Qt::FindDirectChildrenOnly)) {
            scroll->setProperty("bodyWidth", bodyW);
            scroll->updateGeometry();
        }
        sheet->setFixedWidth(targetW);
        sheet->setMaximumHeight(availH);
    }
}

bool MainWindow::event(QEvent *event) {
    if (event->type() == QEvent::WindowActivate) {
        windowFocused_ = true;
        updatePresencePolling();
    } else if (event->type() == QEvent::WindowDeactivate) {
        if (!QApplication::activePopupWidget() || QApplication::activePopupWidget()->window() != this) {
            windowFocused_ = false;
            restoreGuardTimer_.invalidate();
            restoreGuardPollTimer_.stop();
        }
        updatePresencePolling();
    }
    return QMainWindow::event(event);
}

void MainWindow::changeEvent(QEvent *event) {
    QMainWindow::changeEvent(event);
    // 最小化、还原只告诉窗口自己。侧栏状态收到的显示事件可能赶在还原之前，那时窗口还算最小化，它的脉冲就不会再动了
    if (event->type() == QEvent::WindowStateChange) {
        const auto *stateEvent = static_cast<QWindowStateChangeEvent *>(event);
        if ((stateEvent->oldState() & Qt::WindowMinimized) && !isMinimized()) {
            restoreGuardTimer_.restart();
            restoreGuardPollTimer_.start();
        }
        railStatus_->syncAnimation();
        updateLanDiscoveryState();
        updatePresencePolling();
    }
}

void MainWindow::keyPressEvent(QKeyEvent *event) {
    if (event->matches(QKeySequence::Cancel) && modalOverlay_->isVisible()) {
        if (!connectingDialog_->isHidden()) {
            cancelConnecting();
        } else if (!passwordSheet_->isHidden() || !failureSheet_->isHidden()) {
            dismissSheet();
        } else if (!totpKeySheet_->isHidden()) {
            cancelTotpKey();
        } else if (!fixedPasswordSheet_->isHidden()) {
            closeFixedPasswordSheet();
        } else if (!exportIdentitySheet_->isHidden()) {
            closeExportIdentity();
        } else if (!importIdentitySheet_->isHidden()) {
            closeImportIdentity();
        } else if (pairingSheet_ && !pairingSheet_->isHidden()) {
            closePairingSheet();
        } else if (manageGroupsSheet_ && !manageGroupsSheet_->isHidden()) {
            deviceBook_.save(settings_);
            closeOverlay();
        } else if (dangerConfirmSheet_ && !dangerConfirmSheet_->isHidden()) {
            pendingDangerAction_ = nullptr;
            closeOverlay();
        } else if (wakeFailedSheet_ && !wakeFailedSheet_->isHidden()) {
            closeOverlay();
        } else if (importConfigSheet_ && !importConfigSheet_->isHidden()) {
            if (importConfigDialog_) importConfigDialog_->notifyDismissed();
            else closeOverlay();
        } else if (crossServerConfirmSheet_ && !crossServerConfirmSheet_->isHidden()) {
            pendingCrossConfirmTarget_ = {};
            pendingCrossConfirmTotp_.clear();
            pendingCrossConfirmOpenWindow_ = false;
            closeOverlay();
        } else if (busyConfirmSheet_ && !busyConfirmSheet_->isHidden()) {
            pendingBusyAction_ = nullptr;
            closeOverlay();
        } else if (addDeviceSheet_ && !addDeviceSheet_->isHidden()) {
            closeOverlay();
        } else if (renameDeviceSheet_ && !renameDeviceSheet_->isHidden()) {
            closeOverlay();
        } else if (updateConflictSheet_ && !updateConflictSheet_->isHidden()) {
            closeOverlay();
            if (updateController_.state() == UpdateController::State::WaitingForSessionEnd) {
                updateController_.setWaitingForSessionEnd(false);
            }
        } else if (updateVerifySheet_ && !updateVerifySheet_->isHidden()) {
            closeOverlay();
            updateController_.resetAfterVerifyDismiss();
        } else if (accountServerChangeSheet_ && !accountServerChangeSheet_->isHidden()) {
            if (accountServer_) {
                const QSignalBlocker blocker(accountServer_);
                accountServer_->setText(committedAccountServer_);
            }
            closeOverlay();
        } else if (syncConflictSheet_ && !syncConflictSheet_->isHidden()) {
            if (activeConflictSource_ == ConflictDialogSource::Settings) {
                settingsConflictsDeferred_ = true;
                settingsSync_.deferConflict();
            } else {
                deviceConflictsDeferred_ = true;
                deviceSync_.deferConflicts();
            }
            activeConflictSource_ = ConflictDialogSource::None;
            closeOverlay();
        } else if (installSheet_ && !installSheet_->isHidden()) {
            if (!installDialog_ || !installDialog_->isInstalling()) {
                closeOverlay();
            }
        } else if (secretsPskConflictSheet_ && !secretsPskConflictSheet_->isHidden()) {
            closeOverlay();
        } else if (secretsUnlockSheet_ && !secretsUnlockSheet_->isHidden()) {
            pendingEnableSecretsAfterUnlock_ = false;
            closeOverlay();
        } else {
            pendingEnableSecretsAfterUnlock_ = false;
            closeOverlay();
        }
        return;
    }
    QMainWindow::keyPressEvent(event);
}

bool MainWindow::focusNextPrevChild(bool next) {
    if (!modalOverlay_->isVisible()) return QMainWindow::focusNextPrevChild(next);
    // 只在露着的那张浮层里转：照 Tab 顺序挑出它里面看得见、点得了、Tab 能到的控件
    QList<QWidget *> stops;
    for (GlassPanel *sheet : std::as_const(allSheets_)) {
        if (sheet->isHidden()) continue;
        for (QWidget *each = sheet->nextInFocusChain(); each != sheet; each = each->nextInFocusChain()) {
            if (sheet->isAncestorOf(each) && each->isVisible() && each->isEnabled() && (each->focusPolicy() & Qt::TabFocus)) {
                stops.append(each);
            }
        }
    }
    if (stops.isEmpty()) return true;
    // 连接中那张只有「取消」，焦点多半本来就在它上面、不会动：按了 Tab 也照样亮出焦点环
    const qsizetype at = stops.indexOf(focusWidget());
    QWidget *target = at < 0 ? (next ? stops.constFirst() : stops.constLast())
                             : stops[(at + (next ? 1 : stops.size() - 1)) % stops.size()];
    target->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    setAttribute(Qt::WA_KeyboardFocusChange);
    markFocusVisible(target, true);
    return true;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
#ifdef Q_OS_MACOS
    if (watched == qApp) {
        if (event->type() == QEvent::ApplicationActivate ||
            (event->type() == QEvent::ApplicationStateChange &&
             QGuiApplication::applicationState() == Qt::ApplicationActive)) {
            if (inTray_ && isHidden() && !closing_) {
                restoreFromTray();
            }
        }
        return QMainWindow::eventFilter(watched, event);
    }
#endif
    if (watched && watched == updateToast_) {
        if ((event->type() == QEvent::Enter || event->type() == QEvent::FocusIn) && updateToastTimer_.isActive()) {
            const int rem = updateToastTimer_.remainingTime();
            if (rem > 0) updateToastRemainingMs_ = rem;
            updateToastTimer_.stop();
        } else if ((event->type() == QEvent::Leave || event->type() == QEvent::FocusOut) && !updateToast_->isHidden() &&
                   !updateToastTimer_.isActive()) {
            updateToastTimer_.start(qMax(1000, updateToastRemainingMs_));
        }
        return QMainWindow::eventFilter(watched, event);
    }
    if (watched && watched == lanToast_) {
        if ((event->type() == QEvent::Enter || event->type() == QEvent::FocusIn) && lanToastTimer_.isActive()) {
            const int rem = lanToastTimer_.remainingTime();
            if (rem > 0) lanToastRemainingMs_ = rem;
            lanToastTimer_.stop();
        } else if ((event->type() == QEvent::Leave || event->type() == QEvent::FocusOut) && !lanToast_->isHidden() &&
                   !lanToastTimer_.isActive()) {
            lanToastTimer_.start(qMax(1000, lanToastRemainingMs_));
        }
        return QMainWindow::eventFilter(watched, event);
    }
    if (watched == bitrateSlider_) {
        switch (event->type()) {
        case QEvent::MouseButtonRelease:
        case QEvent::FocusOut:
            commitBitrateIfChanged();
            break;
        case QEvent::KeyPress: {
            const auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                commitBitrateIfChanged();
                return true;
            }
            break;
        }
        default:
            break;
        }
        return QMainWindow::eventFilter(watched, event);
    }
    if (watched != address_) return QMainWindow::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::FocusIn:
        watchPresses();
        break;
    case QEvent::FocusOut:
        // 弹出右键菜单不算离开
        if (static_cast<QFocusEvent *>(event)->reason() != Qt::PopupFocusReason) {
            closeHistoryPopup();
            checkAddressInput();
        }
        watchPresses();
        break;
    case QEvent::MouseButtonPress:
        if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton && address_->text().trimmed().isEmpty()) {
            openHistoryPopup();
        }
        break;
    case QEvent::KeyPress: {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Down && key->modifiers().testFlag(Qt::AltModifier)) {
            openHistoryPopup();
            return true;
        }
        if (key->key() == Qt::Key_Escape && !historyPopup_->isHidden()) {
            closeHistoryPopup();
            return true;
        }
        break;
    }
    default:
        break;
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::updateConnectState() {
    connect_->setEnabled(QFileInfo(coreProgram(false)).isExecutable() && !hasConnectingClient() &&
                         !address_->text().trimmed().isEmpty() && !addressErrorShown_);
}

bool MainWindow::checkAddressInput() {
    const QString raw = address_->text();
    const QString problem = validateConnectInput(raw, options_.port);
    const bool shown = !problem.isEmpty();
    bool warnShown = false;
    QString noteText = problem;
    if (!shown && raw.contains(u'@')) {
        NumberTarget target;
        QString err;
        if (parseCrossServerTarget(raw, target, err) && crossServerNeedsKeyWarning(target, options_)) {
            warnShown = true;
            noteText = tr("未填写服务器密钥，不校验服务器身份");
        }
    }
    if (shown != addressErrorShown_) {
        addressErrorShown_ = shown;
        setStyleFlag(address_, "invalid", shown);
    }
    if (warnShown != addressWarnShown_) {
        addressWarnShown_ = warnShown;
        setStyleFlag(addressError_, "warn", warnShown);
        addressErrorIcon_->setIcon(warnShown ? warnIcon_ : alertIcon_);
    }
    addressErrorRow_->setVisible(shown || warnShown);
    addressError_->setText(noteText);
    address_->setAccessibleDescription(noteText);
    updateConnectState();
    return problem.isEmpty();
}

void MainWindow::submitAddress() {
    if (!connect_->isEnabled()) return;
    if (!checkAddressInput()) {
        address_->setFocus();
        return;
    }
    const QString text = address_->text();
    const bool forcedRelay = isProxyActive(options_) || options_.useWebSocket || options_.disableUdp;
    activeRoute_ = forcedRelay ? RouteMode::Auto : sessionRoute_;
    if (!forcedRelay && activeRoute_ == RouteMode::RelayOnly) {
        NumberTarget tmp;
        QString dummy;
        if (!parseNumberTarget(text, tmp) && parseNumber(text, dummy) == 0 && !text.contains(u'@')) {
            addressErrorShown_ = true;
            addressWarnShown_ = false;
            setStyleFlag(address_, "invalid", true);
            setStyleFlag(addressError_, "warn", false);
            addressErrorIcon_->setIcon(alertIcon_);
            addressErrorRow_->show();
            addressError_->setText(tr("「仅中转」模式不支持按 IP 地址直连，请改用 9 位设备代码或切回「自动」"));
            address_->setAccessibleDescription(addressError_->text());
            updateConnectState();
            address_->setFocus();
            return;
        }
    }
    sessionViewOnly_ = connectViewOnly_->isChecked();
    closeHistoryPopup();
    connectToAddress(text);
}

void MainWindow::openHistoryPopup() {
    const QList<DeviceRecord> entries = deviceBook_.query(BookTab::HomeRecent).mid(0, kHistoryLimit);
    if (entries.isEmpty() || !historyPopup_->isHidden()) return;
    qDeleteAll(historyPopup_->findChildren<QPushButton *>("historyItem", Qt::FindDirectChildrenOnly));
    const QColor muted = palette().color(QPalette::PlaceholderText);
    QList<QPair<QLabel *, QString>> names;
    for (const DeviceRecord &entry : entries) {
        if (entry.connectTarget.isEmpty()) continue;
        // 行都不接受焦点：点下去时地址栏不失焦，不会先校验一次再被填进来的地址消掉
        auto *row = new QPushButton;
        row->setObjectName("historyItem");
        row->setFocusPolicy(Qt::NoFocus);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(10, 0, 10, 0);
        line->setSpacing(10);
        auto *icon = new IconView(16);
        icon->setIcon(lineIcon("clock", muted));
        line->addWidget(icon);
        auto *name = label({}, "historyName");
        name->setWordWrap(false);
        line->addWidget(name, 1);
        // 同首页的最近连接：有标签写标签，没有写设备代码或地址；后面是标签下的设备代码，或者对方的机器名
        const QString targetText = entry.displayId();
        const QString title = entry.labelOrId();
        const QString detailText = entry.labelDetail();
        QString spoken = title;
        if (!detailText.isEmpty()) {
            auto *detail = label(detailText, "historyDetail");
            detail->setWordWrap(false);
            line->addWidget(detail);
            spoken += QStringLiteral(" · ") + detailText;
        }
        row->setAccessibleName(spoken);
        for (QWidget *part : row->findChildren<QWidget *>()) part->setAttribute(Qt::WA_TransparentForMouseEvents);
        historyPopup_->layout()->addWidget(row);
        names.append({name, title});
        const QString fill = entry.connectTarget.contains(u'@') ? entry.connectTarget : targetText;
        connect(row, &QPushButton::clicked, this, [this, fill] {
            address_->setText(fill);
            closeHistoryPopup();
            address_->setFocus();
        });
        row->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(row, &QWidget::customContextMenuRequested, this, [this, row, fill, key = entry.key](const QPoint &pos) {
            const DeviceRecord *rec = deviceBook_.findByKey(key);
            if (!rec) return;
            QMenu menu(this);
            menu.setObjectName(QStringLiteral("historyMenu"));
            const auto add = [&menu](const QString &text, const char *name) {
                QAction *action = menu.addAction(text);
                action->setObjectName(QLatin1String(name));
                return action;
            };
            QAction *openWindow = add(tr("在新窗口中连接"), "historyConnectNewWindow");
            QAction *viaRelay = rowMenuOptions(*rec).canRelay ? add(tr("通过中转连接"), "historyConnectViaRelay") : nullptr;
            menu.addSeparator();
            QAction *copy = add(isDeviceCodeTarget(rec->connectTarget) ? tr("复制设备代码") : tr("复制地址"), "historyCopyId");
            QAction *labelIt = add(tr("自定义标签…"), "historyLabel");
            menu.addSeparator();
            QAction *forget = add(tr("从最近连接中删除"), "historyForget");
            QAction *chosen = menu.exec(row->mapToGlobal(pos));
            if (!chosen) return;
            closeHistoryPopup();
            if (chosen == openWindow) {
                address_->setText(fill);
                sessionViewOnly_ = connectViewOnly_ ? connectViewOnly_->isChecked() : options_.viewOnly;
                // 线路照首页的（同 submitAddress）：上一次「通过中转连接」只管那一次，不留到这里
                const bool forcedRelay = isProxyActive(options_) || options_.useWebSocket || options_.disableUdp;
                activeRoute_ = forcedRelay ? RouteMode::Auto : sessionRoute_;
                connectToAddress(fill, {}, false, true);
            } else if (chosen == viaRelay) {
                connectToRecordKey(key, true, false, RouteMode::RelayOnly);
            } else if (chosen == copy) {
                copyDeviceId(key);
            } else if (chosen == labelIt) {
                promptCustomLabel(key);
            } else if (chosen == forget) {
                forgetRecentDevice(key);
            }
        });
    }
    if (names.isEmpty()) return;
    historyPopup_->show();
    historyPopup_->raise();
    // 地址栏下面放得下就放下面，放不下而上面放得下就放上面；都放不下放在空处大的一边，从最后一行起少列几行（至少一行）
    const QRect field(address_->mapTo(surface_, QPoint(0, 0)), address_->size());
    const int below = surface_->height() - kHistoryEdge - (field.bottom() + 1 + kHistoryGap);
    const int above = field.top() - kHistoryGap - kHistoryEdge;
    const bool down = historyPopup_->sizeHint().height() <= below || below >= above;
    const int room = std::max(down ? below : above, 0);
    const QList<QPushButton *> rows = historyPopup_->findChildren<QPushButton *>("historyItem", Qt::FindDirectChildrenOnly);
    for (qsizetype shown = rows.size(); shown > 1 && historyPopup_->sizeHint().height() > room;) {
        rows[--shown]->hide();
    }
    const int popupHeight = std::min(historyPopup_->sizeHint().height(), room);
    historyPopup_->setGeometry(field.left(), down ? field.bottom() + 1 + kHistoryGap : field.top() - kHistoryGap - popupHeight,
                               field.width(), popupHeight);
    historyPopup_->layout()->activate();
    for (const auto &[name, title] : std::as_const(names)) {
        name->setText(name->fontMetrics().elidedText(title, Qt::ElideRight, name->width()));
    }
    historyButton_->setChecked(true);
    watchPresses();
}

void MainWindow::closeHistoryPopup() {
    if (historyPopup_->isHidden()) return;
    historyPopup_->hide();
    historyButton_->setChecked(false);
    watchPresses();
}

void MainWindow::watchPresses() {
    if (address_->hasFocus() || !historyPopup_->isHidden()) qApp->installEventFilter(pressWatcher_);
    else qApp->removeEventFilter(pressWatcher_);
}

DesktopOptions MainWindow::effectiveClientOptions() const {
    DesktopOptions options = options_;
    options.viewOnly = sessionViewOnly_;
    return options;
}

static QString readValidNumberFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    QString clean;
    return parseNumber(QString::fromUtf8(file.readLine()).trimmed(), clean) > 0 ? clean : QString();
}

QString MainWindow::directIpBlockedMessage(const QString &host) const {
    if (isLoopbackHost(host)) return {};
    if (isProxyActive(options_)) {
        return tr("已开启联网代理，暂不支持按 IP 地址直连非本机设备，请改用 9 位设备代码连接");
    }
    if (options_.useWebSocket) {
        return tr("已开启 WebSocket，暂不支持按 IP 地址直连非本机设备，请改用 9 位设备代码连接");
    }
    if (options_.disableUdp) {
        return tr("已禁用 UDP，暂不支持按 IP 地址直连非本机设备，请改用 9 位设备代码连接");
    }
    return {};
}

QString MainWindow::effectiveLocalNumber() const {
    QString clean;
    if (!hostNumber_.isEmpty() && parseNumber(hostNumber_, clean) > 0) {
        return clean;
    }
    if (inspectCurrentService().installed) {
        const QString serviceDir = serviceDataDirectory();
        if (!serviceDir.isEmpty()) {
            const QString num = readValidNumberFile(QDir(serviceDir).filePath(QStringLiteral("number.txt")));
            if (!num.isEmpty()) return num;
        }
    }
    if (!dataDirectory_.isEmpty()) {
        return readValidNumberFile(QDir(dataDirectory_).filePath(QStringLiteral("number.txt")));
    }
    return {};
}

QStringList MainWindow::withLocalHostOptions(QStringList arguments, bool numberConnection) const {
    const bool serviceStarting = host_.attached() && serviceAgent_ == QLatin1String("0");
    if (!host_.busy() || serviceStarting || !hostAccepting_) {
        return arguments;
    }
    QString localHost;
    if (numberConnection) {
        QString cleanNumber;
        if (!hostNumber_.isEmpty() && parseNumber(hostNumber_, cleanNumber) > 0 && hostOnline_ != false) {
            localHost = cleanNumber + u'@' + signalServer(options_);
        }
    } else {
        localHost = QStringLiteral(":%1").arg(options_.port);
    }
    if (!localHost.isEmpty()) {
        appendLocalHostOptions(arguments, localHost, QHostInfo::localHostName());
    }
    return arguments;
}

bool MainWindow::confirmConnectIfBusy(const QString &displayTarget, const QString &probeKey,
                                      std::function<void()> onConfirmed, bool forceBusy) {
    if (closing_) return false;
    const bool targetBusy =
        forceBusy ||
        (!probeKey.isEmpty() && probeController_.entryFor(probeKey).state == ProbeController::PresenceState::Busy);
    if (!targetBusy || !busyConfirmSheet_ || !busyConfirmBody_ || !busyConfirmCancel_) {
        return true;
    }
    const QString shownTarget = displayTarget.trimmed().isEmpty() ? probeKey : displayTarget.trimmed();
    busyConfirmBody_->setText(tr("%1 正在被控制，连上后会断开那边的会话").arg(shownTarget));
    busyConfirmSheet_->setAccessibleName(busyConfirmBody_->text());
    pendingBusyAction_ = std::move(onConfirmed);
    showSheet(busyConfirmSheet_);
    busyConfirmCancel_->setFocus(Qt::OtherFocusReason);
    return false;
}

void MainWindow::connectToAddress(const QString &address, const QString &totp, bool skipBusyConfirm,
                                  bool openInNewWindow) {
    NumberTarget target;
    if (parseNumberTarget(address, target)) {
        if (!openInNewWindow && focusExistingClient(target.number)) return;
        // 对方复制过来的“号码 + 密码”：直接连，地址栏里只留号码，密码不留在屏幕上
        const QString probeKey = target.number + u'@' + signalServer(options_);
        const DeviceRecord *rec = deviceBook_.findByKey(target.number);
        const QString display = rec ? rec->displayName() : groupDigits(target.number);
        if (!skipBusyConfirm &&
            !confirmConnectIfBusy(display, probeKey,
                                  [this, address, totp, openInNewWindow]() {
                                      connectToAddress(address, totp, true, openInNewWindow);
                                  })) {
            return;
        }
        address_->setText(groupDigits(target.number));
        connectToNumber(target, totp, openInNewWindow);
        return;
    }
    const int numbered = parseNumber(address, target.number);
    if (numbered > 0) {
        if (!openInNewWindow && focusExistingClient(target.number)) return;
        const QString probeKey = target.number + u'@' + signalServer(options_);
        const DeviceRecord *rec = deviceBook_.findByKey(target.number);
        const QString display = rec ? rec->displayName() : groupDigits(target.number);
        if (!skipBusyConfirm &&
            !confirmConnectIfBusy(display, probeKey,
                                  [this, address, totp, openInNewWindow]() {
                                      connectToAddress(address, totp, true, openInNewWindow);
                                  })) {
            return;
        }
        connectToNumber(target, totp, openInNewWindow);
        return;
    }
    if (address.contains(u'@')) {
        QString crossErr;
        if (!parseCrossServerTarget(address, target, crossErr)) {
            message(crossErr);
            return;
        }
        const QString canonical = canonicalCrossServerTarget(target);
        if (!openInNewWindow && focusExistingClient(canonical.toLower())) return;
        const DeviceRecord *rec = deviceBook_.findByKey(canonicalTargetKey(canonical));
        const QString display = rec ? rec->displayName() : canonical;
        if (!skipBusyConfirm &&
            !confirmConnectIfBusy(display, canonical,
                                  [this, address, totp, openInNewWindow]() {
                                      connectToAddress(address, totp, true, openInNewWindow);
                                  })) {
            return;
        }
        connectToCrossServer(target, totp, false, openInNewWindow);
        return;
    }
    // 主页地址栏里的先校验过了，走到这里还认不出的是“最近”、设备列表里手改过配置的地址。
    // 纯数字不往下当地址认：QUrl 会把它当成一个整数写的 IPv4 地址
    Endpoint endpoint;
    QString error;
    if (numbered < 0 || !parseEndpoint(address, options_.port, endpoint, error)) {
        message(validateConnectInput(address, options_.port));
        return;
    }
    if (!authenticationReady() || hasConnectingClient()) return;
    const QString epAddr = endpoint.address();
    if (!openInNewWindow && focusExistingClient(epAddr.toLower())) return;
    if (const QString blocked = directIpBlockedMessage(endpoint.host); !blocked.isEmpty()) {
        message(blocked);
        return;
    }
    const DeviceRecord *rec = deviceBook_.findByKey(canonicalTargetKey(epAddr));
    const QString display = rec ? rec->displayName() : epAddr;
    if (!skipBusyConfirm &&
        !confirmConnectIfBusy(display, epAddr,
                              [this, address, totp, openInNewWindow]() {
                                  connectToAddress(address, totp, true, openInNewWindow);
                              })) {
        return;
    }
    // 没存过共享密钥、也没选密钥文件：按号码认，号码从对方的发现应答拿，要密码就问（docs/CrossDesk借鉴设计.md CD10）
    if (options_.authentication != 1 && !QFileInfo::exists(QDir(dataDirectory_).filePath("psk.dpapi"))) {
        connectDirect(endpoint, {}, totp, openInNewWindow);
        return;
    }
    ClientLaunchMeta meta;
    meta.targetKey = epAddr.toLower();
    meta.peerKey = normalizePeerKey(epAddr);
    meta.address = epAddr;
    meta.totp = totp;
    meta.openInNewWindow = openInNewWindow;
    launchClientWithMeta(
        withLocalHostOptions(clientArguments(endpoint, effectiveClientOptions(), totp, effectiveLocalNumber()), false),
        meta);
}

void MainWindow::connectToCrossServer(const NumberTarget &target, const QString &totp, bool allowUnkeyed,
                                      bool openInNewWindow) {
    const QString canonical = canonicalCrossServerTarget(target);
    if (!openInNewWindow && focusExistingClient(canonical.toLower())) return;
    if (!allowUnkeyed && crossServerNeedsKeyWarning(target, options_)) {
        if (closing_ || !crossServerConfirmSheet_ || !crossServerConfirmDialog_) return;
        pendingCrossConfirmTarget_ = target;
        pendingCrossConfirmTotp_ = totp;
        pendingCrossConfirmOpenWindow_ = openInNewWindow;
        crossServerConfirmDialog_->setTarget(target.number + u'@' + target.server);
        crossServerConfirmSheet_->setAccessibleName(tr("不校验服务器身份继续连接？"));
        showSheet(crossServerConfirmSheet_);
        if (QWidget *focusTarget = crossServerConfirmDialog_->defaultFocusWidget()) {
            focusTarget->setFocus(Qt::OtherFocusReason);
        }
        return;
    }
    if (hasConnectingClient()) return;
    ClientLaunchMeta meta;
    meta.targetKey = canonical.toLower();
    meta.peerKey = normalizePeerKey(target.number);
    meta.address = canonical;
    meta.number = target.number;
    meta.crossTarget = target;
    meta.password = target.password;
    meta.totp = totp;
    meta.numberTrial = target.password.isEmpty();
    meta.openInNewWindow = openInNewWindow;
    launchClientWithMeta(withLocalHostOptions(
        numberArguments(target, effectiveClientOptions(), totp, effectiveLocalNumber(), activeRoute_), true), meta);
}

void MainWindow::connectToNumber(const NumberTarget &target, const QString &totp, bool openInNewWindow) {
    if (!openInNewWindow && focusExistingClient(target.number)) return;
    if (hasConnectingClient()) return;
    ClientLaunchMeta meta;
    meta.targetKey = target.number;
    meta.peerKey = normalizePeerKey(target.number);
    meta.address = groupDigits(target.number);
    meta.number = target.number;
    meta.password = target.password;
    meta.totp = totp;
    meta.numberTrial = target.password.isEmpty();
    meta.openInNewWindow = openInNewWindow;
    launchClientWithMeta(withLocalHostOptions(
        numberArguments(target, effectiveClientOptions(), totp, effectiveLocalNumber(), activeRoute_), true), meta);
}

void MainWindow::connectDirect(const Endpoint &endpoint, const QString &password, const QString &totp,
                               bool openInNewWindow) {
    const QString epAddr = endpoint.address();
    if (!openInNewWindow && focusExistingClient(epAddr.toLower())) return;
    if (const QString blocked = directIpBlockedMessage(endpoint.host); !blocked.isEmpty()) {
        message(blocked);
        return;
    }
    if (hasConnectingClient()) return;
    ClientLaunchMeta meta;
    meta.targetKey = epAddr.toLower();
    meta.peerKey = normalizePeerKey(epAddr);
    meta.address = epAddr;
    meta.directEndpoint = endpoint;
    meta.password = password;
    meta.totp = totp;
    meta.numberTrial = password.isEmpty();
    meta.openInNewWindow = openInNewWindow;
    launchClientWithMeta(withLocalHostOptions(
        directArguments(endpoint, !password.isEmpty(), effectiveClientOptions(), totp, effectiveLocalNumber()), false),
        meta);
}

void MainWindow::connectAgain(const QString &password, const QString &totp) {
    inPasswordRetryFlow_ = true;
    if (slotRetry_.has_value()) {
        // 密码框问的是另一路连接（第一路的会话还开着）：照它原来的连法再起一路
        ClientLaunchMeta target = *std::exchange(slotRetry_, std::nullopt);
        wipe(target.password);
        if (!target.crossTarget.server.isEmpty()) {
            NumberTarget retryTarget = target.crossTarget;
            retryTarget.password = password;
            connectToCrossServer(retryTarget, totp, true, target.openInNewWindow);
        } else if (!target.number.isEmpty()) {
            connectToNumber({target.number, password}, totp, target.openInNewWindow);
        } else if (!target.directEndpoint.host.isEmpty()) {
            connectDirect(target.directEndpoint, password, totp, target.openInNewWindow);
        } else {
            connectToAddress(target.address, totp, true, target.openInNewWindow);
        }
    } else if (!pendingCrossTarget_.server.isEmpty()) {
        NumberTarget retryTarget = pendingCrossTarget_;
        retryTarget.password = password;
        connectToCrossServer(retryTarget, totp, true);
    } else if (!pendingNumber_.isEmpty()) {
        connectToNumber({pendingNumber_, password}, totp);
    } else if (!pendingDirect_.host.isEmpty()) {
        connectDirect(pendingDirect_, password, totp);
    } else {
        connectToAddress(pendingAddress_, totp, true);
    }
    inPasswordRetryFlow_ = false;
}

bool MainWindow::retryWithSavedPassword(PasswordReason asked, const QString &targetKey) {
    if ((asked == PasswordReason::Needed || asked == PasswordReason::Untrusted) && !autoTriedSavedPassword_ &&
        credentialVault_) {
        if (const std::optional<QByteArray> saved = credentialVault_->fixedPassword(targetKey);
            saved.has_value() && !saved->isEmpty()) {
            autoTriedSavedPassword_ = true;
            const QString savedPass = QString::fromUtf8(*saved);
            connectAgain(savedPass, {});
            return true;
        }
    } else if (autoTriedSavedPassword_) {
        savedPasswordRejected_ = true;
        pendingRememberFixedPassword_ = false;
    }
    return false;
}

void MainWindow::askPasswordForSlot(PasswordReason asked, ClientLaunchMeta target) {
    if (asked == PasswordReason::Untrusted && target.number.isEmpty() && target.directEndpoint.host.isEmpty()) {
        // 按地址用共享密钥连、对方不再信任这台设备：和第一路一样，带上密码时按号码认（--by-number）
        QString error;
        parseEndpoint(target.address, options_.port, target.directEndpoint, error);
    }
    const QString targetKey = !target.address.isEmpty() ? canonicalTargetKey(target.address) : target.number;
    clearSlotRetry();
    slotRetry_ = std::move(target);
    if (retryWithSavedPassword(asked, targetKey)) return;
    // 密码不对这一类，刚才的密码作废；要动态码时密码已经对了，留着
    if (asked != PasswordReason::CodeNeeded && asked != PasswordReason::CodeWrong) wipe(slotRetry_->password);
    askPassword(asked);
}

void MainWindow::clearSlotRetry() {
    if (!slotRetry_.has_value()) return;
    wipe(slotRetry_->password);
    wipe(slotRetry_->totp);
    slotRetry_.reset();
}

bool MainWindow::canReplaceEndedClient() const {
    return clientErrorCode_ == kSessionEnded && !pendingClientLaunch_.has_value();
}

bool MainWindow::hasConnectingClient() const {
    if (client_.busy() && !streamed_ && !canReplaceEndedClient()) return true;
    for (const ClientSlot *slot : extraClients_) {
        if (slot && slot->process && slot->process->busy() && !slot->streamed) return true;
    }
    return false;
}

int MainWindow::activeClientCount() const {
    int count = client_.busy() ? 1 : 0;
    for (const ClientSlot *slot : extraClients_) {
        if (slot && slot->process && slot->process->busy()) ++count;
    }
    return count;
}

QString MainWindow::canonicalSessionTargetKey(const QString &raw) const {
    const QString normalized = raw.trimmed().toLower();
    if (normalized.startsWith(QStringLiteral("desktop:"))) {
        return canonicalSessionTargetKey(normalized.mid(8));
    }
    NumberTarget nt;
    if (parseNumberTarget(raw, nt) || parseNumber(raw, nt.number) > 0) {
        return nt.number;
    }
    QString err;
    if (raw.contains(u'@') && parseCrossServerTarget(raw, nt, err)) {
        return canonicalCrossServerTarget(nt).toLower();
    }
    Endpoint ep;
    if (parseEndpoint(raw, options_.port, ep, err)) {
        return ep.address().toLower();
    }
    return canonicalTargetKey(raw).toLower();
}

bool MainWindow::focusExistingClient(const QString &targetKey, bool *relayed) {
    if (targetKey.isEmpty()) return false;
    const auto viaRelay = [](const QString &path, bool ws) {
        return ws || path == QLatin1String("relay") || path == QLatin1String("tcp");
    };
    if (client_.busy() && streamed_ &&
        (primaryClientTargetKey_ == targetKey || primaryClientTargetAliases_.contains(targetKey))) {
        client_.send(QStringLiteral("focus"));
        client_.allowForeground();
        if (relayed) *relayed = viaRelay(clientPath_, clientWs_);
        return true;
    }
    for (ClientSlot *slot : extraClients_) {
        if (slot && slot->process && slot->process->busy() && slot->streamed &&
            (slot->targetKey == targetKey || slot->targetAliases.contains(targetKey))) {
            slot->process->send(QStringLiteral("focus"));
            slot->process->allowForeground();
            if (relayed) *relayed = viaRelay(slot->path, slot->ws);
            return true;
        }
    }
    return false;
}

void MainWindow::registerSessionTarget(CoreProcess *source, const QString &resolvedTargetKey) {
    const QString resolvedKey = canonicalSessionTargetKey(resolvedTargetKey);
    if (!source || resolvedKey.isEmpty()) return;

    QString sourceKey;
    if (source == &client_) {
        sourceKey = primaryClientTargetKey_;
    } else {
        for (const ClientSlot *slot : extraClients_) {
            if (slot && slot->process == source) {
                sourceKey = slot->targetKey;
                break;
            }
        }
    }

    const auto matches = [&resolvedKey](const QString &targetKey, const QStringList &aliases) {
        return targetKey == resolvedKey || aliases.contains(resolvedKey);
    };
    if (client_.busy() && streamed_ && source != &client_ &&
        matches(primaryClientTargetKey_, primaryClientTargetAliases_)) {
        if (!sourceKey.isEmpty() && !primaryClientTargetAliases_.contains(sourceKey)) {
            primaryClientTargetAliases_.append(sourceKey);
        }
        return;
    }
    for (ClientSlot *slot : extraClients_) {
        if (!slot || !slot->process || !slot->process->busy() || !slot->streamed || slot->process == source) continue;
        if (matches(slot->targetKey, slot->targetAliases)) {
            if (!sourceKey.isEmpty() && !slot->targetAliases.contains(sourceKey)) {
                slot->targetAliases.append(sourceKey);
            }
            return;
        }
    }

    if (source == &client_) {
        if (!primaryClientTargetAliases_.contains(resolvedKey)) primaryClientTargetAliases_.append(resolvedKey);
    } else {
        for (ClientSlot *slot : extraClients_) {
            if (slot && slot->process == source) {
                if (!slot->targetAliases.contains(resolvedKey)) slot->targetAliases.append(resolvedKey);
                return;
            }
        }
    }
}

void MainWindow::launchClientWithMeta(QStringList arguments, const ClientLaunchMeta &meta) {
    if (meta.openInNewWindow) {
        appendOpenInWindowOption(arguments, true);
    }
    // 新起的一次连接（不是问到密码、动态码以后再连的那次）：上一轮试没试过存的密码、勾没勾「记住」都不算了。
    // 第一路、另一路都这样：同一时间只会有一路在连、一个密码框
    if (!inPasswordRetryFlow_) {
        clearSlotRetry();
        if (meta.password.isEmpty() && meta.totp.isEmpty()) {
            autoTriedSavedPassword_ = false;
            savedPasswordRejected_ = false;
            pendingRememberFixedPassword_ = false;
            pendingRememberTargetKey_.clear();
        }
    }
    if (!client_.busy() || canReplaceEndedClient()) {
        pendingCrossTarget_ = meta.crossTarget;
        pendingAddress_ = meta.address;
        pendingNumber_ = meta.number;
        pendingDirect_ = meta.directEndpoint;
        activePeerKey_ = meta.peerKey;
        pendingPassword_ = meta.password;
        pendingTotp_ = meta.totp;
        lastPassword_ = meta.password;
        lastCode_ = meta.totp;
        numberTrial_ = meta.numberTrial;
        primaryClientTargetKey_ = meta.targetKey;
        primaryClientTargetAliases_.clear();
        launchClient(arguments);
        return;
    }

    auto *slot = new ClientSlot;
    slot->process = new CoreProcess(this);
    slot->process->setObjectName(QStringLiteral("extraClientCore_%1").arg(++nextExtraClientId_));
    slot->targetKey = meta.targetKey;
    slot->targetAliases.clear();
    slot->peerKey = meta.peerKey;
    slot->address = meta.address;
    slot->number = meta.number;
    slot->password = meta.password;
    slot->lastCode = meta.totp;
    slot->numberTrial = meta.numberTrial;
    slot->outgoingStartUtc = QDateTime::currentSecsSinceEpoch();
    slot->directEndpoint = meta.directEndpoint;
    slot->crossTarget = meta.crossTarget;
    wipe(slot->crossTarget.password);
    slot->openInNewWindow = meta.openInNewWindow;
    if (inPasswordRetryFlow_ && std::exchange(pendingRememberFixedPassword_, false)) {
        slot->rememberKey = std::exchange(pendingRememberTargetKey_, {});
    }
    extraClients_.append(slot);

    connect(slot->process, &CoreProcess::changed, this, &MainWindow::updateProcesses);
    connect(slot->process, &CoreProcess::output, this, [slot](const QString &text) {
        appendUiLog(slot->logLines, text);
    });
    connect(slot->process, &CoreProcess::message, this, [this, slot](const CoreMessage &msg) {
        extraClientMessage(slot, msg);
    });
    connect(slot->process, &CoreProcess::finished, this, [this, slot](int code) {
        extraClientFinished(slot, code);
    });
    connect(slot->process, &CoreProcess::launched, this, [this, slot] {
        if (!slot->lastCode.isEmpty()) {
            slot->process->send(slot->lastCode);
        }
        // 密码留到连上（stream）或退出：对方接着要动态码时还要带上它，连上时「记住」也要用它
        if (!slot->password.isEmpty()) {
            slot->process->send(slot->password);
        }
        if (!slot->numberTrial && !slot->address.isEmpty()) {
            deviceBook_.rememberConnect(slot->address, options_.port);
            deviceBook_.save(settings_);
            refreshDeviceViews();
        }
        slot->process->allowForeground();
    });

    connectingSlot_ = slot;
    const QPointer<CoreProcess> proc = slot->process;
    if (!slot->process->start(coreProgram(false), arguments + QStringList{"--log", coreLog("client")})) {
        if (extraClients_.contains(slot)) {
            const QString err = proc ? proc->status() : QString();
            if (connectingSlot_ == slot) connectingSlot_ = nullptr;
            extraClients_.removeOne(slot);
            if (proc) {
                proc->disconnect(this);
                proc->deleteLater();
            }
            delete slot;
            updateConnectState();
            message(err);
        }
        return;
    }
    updateConnectState();
    message({});
    if (proc && proc->busy() && connectingSlot_ == slot) openConnecting();
}

void MainWindow::launchClient(const QStringList &arguments) {
    connectingSlot_ = nullptr;
    if (pendingSwitchClient_ == &client_ || !pendingSwitchClient_) {
        pendingSwitchId_.clear();
        switchPrepared_ = false;
        pendingSwitchClient_.clear();
    }
    if (client_.busy() && canReplaceEndedClient()) {
        pendingClientLaunch_ = arguments;
        pendingClientPassword_ = pendingPassword_;
        pendingClientTotp_ = pendingTotp_;
        pendingClientTargetKey_ = primaryClientTargetKey_;
        wipe(pendingPassword_);
        wipe(pendingTotp_);
        client_.stop();
        updateProcesses();
        return;
    }
    // 上一次的结果先清掉：Windows 上程序没能跑起来时 QProcess 在 start 里当场就报完了，clientFinished 已经走过
    clientLogLines_.clear();
    clientError_.clear();
    clientErrorCode_ = 0;
    clientErrorWait_ = 0;
    clientExit_ = 0;
    streamed_ = false;
    outgoingAttemptActive_ = true;
    outgoingTrialAttempt_ = numberTrial_;
    outgoingRecorded_ = false;
    outgoingActiveSeq_ = 0;
    outgoingStartUtc_ = QDateTime::currentSecsSinceEpoch();
    activeClientForwardPorts_.clear();
    if (!client_.start(coreProgram(false), arguments + QStringList{"--log", coreLog("client")})) {
        outgoingAttemptActive_ = false;
        outgoingTrialAttempt_ = false;
        wipe(pendingPassword_);
        wipe(pendingTotp_);
        numberTrial_ = false;
        connectingRecordKey_.clear();
        refreshDeviceViews();
        showStatus();
        message(client_.status());
        updatePresencePolling();
        return;
    }
    connectingRecordKey_ = activePeerKey_;
    refreshDeviceViews();
    updateLanDiscoveryState();
    updatePresencePolling();
    const qsizetype forwardIndex = arguments.indexOf(QLatin1String("--forward"));
    if (forwardIndex >= 0 && forwardIndex + 1 < arguments.size()) {
        for (const ForwardRule &rule : splitForwardRules(arguments[forwardIndex + 1])) {
            bool ok = false;
            const uint port = isAsciiDigits(rule.localPort) ? rule.localPort.toUInt(&ok) : 0;
            if (ok && port >= 1 && port <= 65535) {
                activeClientForwardPorts_.insert(static_cast<quint16>(port));
            }
        }
    }
    const qsizetype socks5Index = arguments.indexOf(QLatin1String("--socks5"));
    if (socks5Index >= 0 && socks5Index + 1 < arguments.size()) {
        const QString &value = arguments[socks5Index + 1];
        bool ok = false;
        const uint port = isAsciiDigits(value) ? value.toUInt(&ok) : 0;
        if (ok && port >= 1 && port <= 65535) {
            activeClientForwardPorts_.insert(static_cast<quint16>(port));
        }
    }
    showStatus();
    message({});
    if (client_.busy()) openConnecting();
}

void MainWindow::showSheet(GlassPanel *sheet) {
    // 焦点在要藏起来的那张上时先拿掉：不然 Qt 藏它时把焦点挪去下一个控件，会落到遮罩下面
    if (QWidget *focus = focusWidget(); focus && modalOverlay_->isAncestorOf(focus)) focus->clearFocus();
    const bool wasHidden = sheet->isHidden();
    for (GlassPanel *each : std::as_const(allSheets_)) each->setVisible(each == sheet);
    modalOverlay_->setGeometry(surface_->rect());
    clampModalSheets();
    if (wasHidden) {
        if (auto *scroll = sheet->findChild<QScrollArea *>("sheetScroll", Qt::FindDirectChildrenOnly)) {
            scroll->verticalScrollBar()->setValue(0);
        }
    }
    if (!modalOverlay_->isHidden()) return;
    focusBeforeModal_ = focusWidget();
    modalOverlay_->show();
    modalOverlay_->raise();
}

bool MainWindow::isConnectionSheetVisible() const {
    return !connectingDialog_->isHidden() || !passwordSheet_->isHidden() || !failureSheet_->isHidden();
}

void MainWindow::closeOverlay() {
    if (modalOverlay_->isHidden()) return;
    // 先把焦点还回去再收起：焦点还在浮层里时收起，Qt 会把它挪到别处
    if (focusBeforeModal_ && focusBeforeModal_->isVisible()) focusBeforeModal_->setFocus(Qt::OtherFocusReason);
    modalOverlay_->hide();
    for (GlassPanel *each : std::as_const(allSheets_)) each->hide();
}

QString MainWindow::pendingName() const {
    return targetName(pendingAddress_);
}

QString MainWindow::targetName(const QString &address) const {
    const QString key = canonicalTargetKey(address);
    if (const DeviceRecord *rec = deviceBook_.findByKey(key)) {
        if (!rec->customName.isEmpty()) return rec->customName;
        if (!rec->remoteName.isEmpty()) return rec->remoteName;
        if (rec->paired && !rec->paired->engineName.isEmpty()) return rec->paired->engineName;
    }
    return {};
}

void MainWindow::buildConnecting() {
    modalOverlay_ = new QWidget(surface_);
    modalOverlay_->setObjectName("modalOverlay");
    modalOverlay_->hide();
    auto *overlayLayout = new QVBoxLayout(modalOverlay_);
    overlayLayout->setContentsMargins(16, 20, 16, 20);
    overlayLayout->setSpacing(0);
    connectingDialog_ = addSheet(modalOverlay_, "connectingDialog");
    allSheets_.append(connectingDialog_);
    auto *layout = sheetLayout(connectingDialog_);
    // 头上：浅蓝底的显示器图标，名字，有名字时下面一行是地址
    const SheetHead head = addSheetHead(connectingDialog_);
    connectingIcon_ = head.icon;
    connectingTitle_ = head.title;
    connectingTarget_ = head.detail;
    auto *steps = new QVBoxLayout;
    steps->setSpacing(2);
    for (const QLatin1String phase : kConnectPhases) {
        auto *row = new QWidget;
        row->setObjectName(QStringLiteral("%1Step").arg(phase));
        row->setMinimumHeight(kStepHeight);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(12);
        line->addWidget(new StepSpinner);
        auto *words = new QVBoxLayout;
        words->setSpacing(0);
        words->addStretch();
        // 最后一步连上以前不知道走的哪条路
        words->addWidget(label(phase == QLatin1String("stream") ? tr("已连接") : clientPhaseText(phase, {}, false), "stepText"));
        if (phase == QLatin1String("accept")) {
            words->addWidget(label(tr("对方电脑上会弹出确认"), "stepNote"));
        }
        words->addStretch();
        line->addLayout(words, 1);
        steps->addWidget(row);
        connectSteps_.append(row);
    }
    layout->addLayout(steps);
    auto *actions = new QHBoxLayout;
    actions->addStretch();
    cancelConnect_ = button(tr("取消"), "cancelConnect");
    actions->addWidget(cancelConnect_);
    layout->addLayout(actions);
    connect(cancelConnect_, &QPushButton::clicked, this, &MainWindow::cancelConnecting);
}

void MainWindow::openConnecting() {
    // 标题是“最近”里起的别名、设备列表里收藏时起的名字，下面一行写地址；都没有就只写地址
    const QString targetRaw = connectingSlot_ ? connectingSlot_->address : pendingAddress_;
    QString name;
    if (connectingSlot_) {
        if (const DeviceRecord *rec = deviceBook_.findByKey(canonicalTargetKey(targetRaw))) {
            if (!rec->customName.isEmpty()) name = rec->customName;
            else if (!rec->remoteName.isEmpty()) name = rec->remoteName;
            else if (rec->paired && !rec->paired->engineName.isEmpty()) name = rec->paired->engineName;
        }
    } else {
        name = pendingName();
    }
    const QString displayTarget = formatConnectTargetDisplay(targetRaw);
    connectingTitle_->setText(name.isEmpty() ? displayTarget : name);
    connectingTarget_->setText(displayTarget);
    connectingTarget_->setVisible(!name.isEmpty());
    connectingDialog_->setAccessibleName(connectingTitle_->text());
    for (qsizetype i = 0; i < connectSteps_.size(); ++i) {
        if (kConnectPhases[i] == QLatin1String("accept")) connectSteps_[i]->hide();
    }
    showConnectingPhase();
    showSheet(connectingDialog_);
    cancelConnect_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::showConnectingPhase() {
    const QString phase = connectingSlot_ ? connectingSlot_->phase : clientPhase_;
    const QString path = connectingSlot_ ? connectingSlot_->path : clientPath_;
    const bool ws = connectingSlot_ ? connectingSlot_->ws : clientWs_;
    const auto *reported = std::find(std::begin(kConnectPhases), std::end(kConnectPhases), phase);
    if (reported == std::end(kConnectPhases) && !phase.isEmpty()) return;
    const qsizetype at = reported == std::end(kConnectPhases) ? 0 : reported - std::begin(kConnectPhases);
    const bool connected = kConnectPhases[at] == QLatin1String("stream");
    for (qsizetype i = 0; i < connectSteps_.size(); ++i) {
        QWidget *row = connectSteps_[i];
        const bool done = i < at || (connected && i == at);
        const bool active = i == at && !connected;
        // 「等待对方接受」报过一次就一直留着
        if (active) row->show();
        row->findChild<StepSpinner *>()->setState(done ? StepSpinner::State::Done
                                                  : active ? StepSpinner::State::Active
                                                           : StepSpinner::State::Pending);
        auto *text = row->findChild<QLabel *>("stepText");
        text->setProperty("step", done ? "done" : active ? "active" : "pending");
        text->style()->unpolish(text);
        text->style()->polish(text);
        if (auto *note = row->findChild<QLabel *>("stepNote")) note->setVisible(active);
    }
    connectSteps_.constLast()->findChild<QLabel *>("stepText")->setText(connected ? clientPhaseText(phase, path, ws)
                                                                                  : tr("已连接"));
}

void MainWindow::cancelConnecting() {
    closeOverlay();
    if (connectingSlot_) {
        ClientSlot *slot = connectingSlot_;
        connectingSlot_ = nullptr;
        slot->userCancelled = true;
        slot->phase.clear();
        slot->ws = false;
        if (slot->process && slot->process->busy()) {
            slot->process->stopWithin(kCancelGrace);
        }
        updateConnectState();
        return;
    }
    forgetCredentials();
    autoTriedSavedPassword_ = false;
    savedPasswordRejected_ = false;
    pendingRememberFixedPassword_ = false;
    pendingRememberTargetKey_.clear();
    showPage(kHomePage);
    connectingRecordKey_.clear();
    refreshDeviceViews();
    if (!client_.busy()) {
        updatePresencePolling();
        return;
    }
    userCancelled_ = true;
    // 状态栏不再停在取消前的那一步：核心退出以前说“正在停止”
    clientPhase_.clear();
    clientWs_ = false;
    clientPortMapHint_ = false;
    client_.stopWithin(kCancelGrace);
}

void MainWindow::buildPasswordSheet() {
    passwordSheet_ = addSheet(modalOverlay_, "passwordDialog");
    allSheets_.append(passwordSheet_);
    auto *layout = sheetLayout(passwordSheet_);
    const SheetHead head = addSheetHead(passwordSheet_);
    passwordIcon_ = head.icon;
    passwordTitle_ = head.title;
    passwordTarget_ = head.detail;
    // 原因（.srow-note）：琥珀色底，前面一个三角感叹号
    passwordNote_ = new QFrame;
    passwordNote_->setObjectName("passwordReason");
    auto *noteLayout = new QHBoxLayout(passwordNote_);
    noteLayout->setContentsMargins(12, 8, 12, 8);
    noteLayout->setSpacing(8);
    passwordNoteIcon_ = new IconView(16);
    passwordNoteText_ = label({}, "passwordReasonText");
    noteLayout->addWidget(passwordNoteIcon_);
    noteLayout->addWidget(passwordNoteText_, 1);
    layout->addWidget(passwordNote_);
    // 密码（.f、.pw-row）：标签在上；等宽字，框里右边嵌着显示密码的眼睛
    passwordField_ = new QWidget;
    auto *field = new QVBoxLayout(passwordField_);
    field->setContentsMargins(0, 0, 0, 0);
    field->setSpacing(6);
    auto *caption = label(tr("密码"), "fieldLabel");
    passwordEdit_ = new QLineEdit;
    passwordEdit_->setObjectName("passwordEdit");
    // 读屏念的同框里的提示，比上面的“密码”两个字说得清楚
    passwordEdit_->setAccessibleName(tr("临时密码或固定密码"));
    passwordEdit_->setPlaceholderText(passwordEdit_->accessibleName());
    // 默认遮着，同主页上本机的密码；遮着时复制、拖出照 QLineEdit::Password 的默认（不让）
    passwordEdit_->setEchoMode(QLineEdit::Password);
    QFont mono = passwordEdit_->font();
    mono.setFamilies({QStringLiteral("Cascadia Mono"), QStringLiteral("SF Mono"), QStringLiteral("Consolas")});
    mono.setStyleHint(QFont::Monospace);
    mono.setLetterSpacing(QFont::PercentageSpacing, 108);
    passwordEdit_->setFont(mono);
    caption->setBuddy(passwordEdit_);
    revealPassword_ = button({}, "togglePasswordEcho");
    revealPassword_->setCheckable(true);
    revealPassword_->setCursor(Qt::ArrowCursor);
    revealPassword_->setIconSize(QSize(kButtonIcon, kButtonIcon));
    revealPassword_->setAccessibleName(tr("显示密码"));
    revealPassword_->setToolTip(revealPassword_->accessibleName());
    auto *inside = new QHBoxLayout(passwordEdit_);
    inside->setContentsMargins(0, 0, 4, 0);
    inside->addStretch();
    inside->addWidget(revealPassword_);
    field->addWidget(caption);
    field->addWidget(passwordEdit_);
    rememberPasswordCheck_ = new QCheckBox(tr("记住固定密码"));
    rememberPasswordCheck_->setObjectName(QStringLiteral("rememberPassword"));
    field->addWidget(rememberPasswordCheck_);
    layout->addWidget(passwordField_);
    // 动态码（.otp6）：标签、6 格、下面一行说明
    codeField_ = new QWidget;
    auto *codeLayout = new QVBoxLayout(codeField_);
    codeLayout->setContentsMargins(0, 0, 0, 0);
    codeLayout->setSpacing(6);
    codeInput_ = new CodeInput;
    codeInput_->setObjectName("otp6");
    codeInput_->setAccessibleName(tr("动态码"));
    codeLayout->addWidget(label(codeInput_->accessibleName(), "codeLabel"));
    codeLayout->addWidget(codeInput_);
    codeLayout->addWidget(label(tr("验证器 App 里的 6 位数字"), "codeHint"));
    layout->addWidget(codeField_);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch();
    auto *cancel = button(tr("取消"), "cancelPassword");
    submitPassword_ = button(tr("连接"), "submitPassword", "primary");
    actions->addWidget(cancel);
    actions->addWidget(submitPassword_);
    layout->addLayout(actions);

    connect(revealPassword_, &QPushButton::toggled, this, [this](bool shown) {
        passwordEdit_->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
        revealPassword_->setAccessibleName(shown ? tr("隐藏密码") : tr("显示密码"));
        revealPassword_->setToolTip(revealPassword_->accessibleName());
    });
    connect(passwordEdit_, &QLineEdit::textEdited, this, [this] {
        // 说过密码不对、格式不对的红边，一改就消
        if (passwordEdit_->property("invalid").toBool()) setStyleFlag(passwordEdit_, "invalid", false);
    });
    connect(passwordEdit_, &QLineEdit::textChanged, this, &MainWindow::updatePasswordReady);
    connect(passwordEdit_, &QLineEdit::returnPressed, this, &MainWindow::submitPassword);
    connect(codeInput_, &CodeInput::edited, this, &MainWindow::updatePasswordReady);
    connect(codeInput_, &CodeInput::returnPressed, this, &MainWindow::submitPassword);
    connect(cancel, &QPushButton::clicked, this, &MainWindow::dismissSheet);
    connect(submitPassword_, &QPushButton::clicked, this, &MainWindow::submitPassword);
}

void MainWindow::askPassword(PasswordReason reason) {
    const bool code = reason == PasswordReason::CodeNeeded || reason == PasswordReason::CodeWrong;
    // 问的是另一路连接时，目标、刚才的密码都是它的
    const QString &targetAddress = slotRetry_.has_value() ? slotRetry_->address : pendingAddress_;
    const QString &previousPassword = slotRetry_.has_value() ? slotRetry_->password : lastPassword_;
    // 要动态码时，带着密码来的密码已经对了，留在框里（遮着）；没带密码的（信任过的设备、共享密钥）只问动态码
    const bool password = !code || !previousPassword.isEmpty();
    passwordTitle_->setText(password ? tr("输入密码") : tr("二次验证"));
    const QString name = targetName(targetAddress);
    const QString displayTarget = formatConnectTargetDisplay(targetAddress);
    passwordTarget_->setText(name.isEmpty() ? displayTarget : name + QStringLiteral(" · ") + displayTarget);
    passwordSheet_->setAccessibleName(passwordTitle_->text());
    const auto *note = std::find_if(std::begin(kPasswordNotes), std::end(kPasswordNotes),
                                    [reason](const auto &entry) { return entry.first == reason; });
    bool noted = note != std::end(kPasswordNotes);
    QString noteText = noted ? QCoreApplication::translate("ashdesk", note->second) : QString();
    if (savedPasswordRejected_ &&
        (reason == PasswordReason::Wrong || reason == PasswordReason::KindOff || reason == PasswordReason::Format ||
         reason == PasswordReason::Needed)) {
        noteText = tr("保存的固定密码已不对，请重新输入");
        noted = true;
    }
    passwordNoteText_->setText(noteText);
    passwordNote_->setVisible(noted);
    passwordField_->setVisible(password);
    passwordEdit_->setText(code ? previousPassword : QString());
    rememberPasswordCheck_->setChecked(false);
    setStyleFlag(passwordEdit_, "invalid", reason == PasswordReason::Wrong || reason == PasswordReason::Format);
    revealPassword_->setChecked(false);
    codeField_->setVisible(code);
    // 动态码不对：刚填的 6 位还在格子里，描上红边
    if (reason == PasswordReason::CodeWrong) {
        codeInput_->setInvalid(true);
    } else {
        codeInput_->clear();
    }
    updatePasswordReady();
    showSheet(passwordSheet_);
    if (code) {
        codeInput_->setFocus(Qt::OtherFocusReason);
    } else {
        passwordEdit_->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::updateRememberPasswordState() {
    if (!rememberPasswordCheck_ || !passwordEdit_) return;
    const bool persistent = credentialVault_ && credentialVault_->isPersistentAvailable();
    const QString parsed = parsePassword(passwordEdit_->text());
    const bool canRemember = persistent && validFixedPassword(parsed);
    rememberPasswordCheck_->setEnabled(canRemember);
    if (!canRemember) {
        rememberPasswordCheck_->setChecked(false);
        rememberPasswordCheck_->setToolTip(persistent
                                               ? tr("临时密码用过会换，只能记住固定密码")
                                               : tr("当前系统钥匙串不可用，无法在本地保存密码"));
    } else {
        rememberPasswordCheck_->setToolTip({});
    }
}

void MainWindow::updatePasswordReady() {
    updateRememberPasswordState();
    submitPassword_->setEnabled((passwordField_->isHidden() || !parsePassword(passwordEdit_->text()).isEmpty()) &&
                                (codeField_->isHidden() || !codeInput_->code().isEmpty()));
}

void MainWindow::submitPassword() {
    if (!submitPassword_->isEnabled()) return;
    const QString password = passwordField_->isHidden() ? QString() : parsePassword(passwordEdit_->text());
    const QString code = codeField_->isHidden() ? QString() : codeInput_->code();
    const QString targetKey = slotRetry_.has_value()
                                  ? (!slotRetry_->address.isEmpty() ? canonicalTargetKey(slotRetry_->address)
                                                                    : slotRetry_->number)
                                  : (!pendingAddress_.isEmpty() ? canonicalTargetKey(pendingAddress_) : pendingNumber_);
    pendingRememberFixedPassword_ = !passwordField_->isHidden() && rememberPasswordCheck_ &&
                                    rememberPasswordCheck_->isEnabled() && rememberPasswordCheck_->isChecked() &&
                                    validFixedPassword(password);
    pendingRememberTargetKey_ = pendingRememberFixedPassword_ ? targetKey : QString();
    savedPasswordRejected_ = false;
    autoTriedSavedPassword_ = false;
    closeOverlay();
    connectAgain(password, code);
}

void MainWindow::buildFailureSheet() {
    failureSheet_ = addSheet(modalOverlay_, "connectFailedDialog");
    allSheets_.append(failureSheet_);
    auto *layout = sheetLayout(failureSheet_);
    const SheetHead head = addSheetHead(failureSheet_);
    failureBadge_ = head.badge;
    failureIcon_ = head.icon;
    failureTitle_ = head.title;
    failureTarget_ = head.detail;
    failureBody_ = label({}, "failBody");
    layout->addWidget(failureBody_);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch();
    closeFailure_ = button(tr("关闭"), "closeFail");
    retryConnect_ = button(tr("重试"), "retryConnect", "primary");
    openDiagnostics_ = button(tr("去诊断"), "openDiagnostics", "primary");
    openKeySettings_ = button(tr("去设置"), "openKeySettings", "primary");
    actions->addWidget(closeFailure_);
    actions->addWidget(retryConnect_);
    actions->addWidget(openDiagnostics_);
    actions->addWidget(openKeySettings_);
    layout->addLayout(actions);
    connect(closeFailure_, &QPushButton::clicked, this, &MainWindow::dismissSheet);
    connect(retryConnect_, &QPushButton::clicked, this, [this] {
        closeOverlay();
        connectAgain(lastPassword_, {});
    });
    connect(openDiagnostics_, &QPushButton::clicked, this, [this] {
        closeOverlay();
        forgetCredentials();
        openAdvancedSection(AdvancedSection::Diagnostics);
    });
    connect(openKeySettings_, &QPushButton::clicked, this, [this] {
        closeOverlay();
        forgetCredentials();
        if (lastFailureReason_ == FailureReason::TlsUntrusted) {
            openAdvancedSection(AdvancedSection::Transport);
            if (insecureTlsSwitch_) insecureTlsSwitch_->setFocus(Qt::OtherFocusReason);
            return;
        }
        openAdvancedSection(AdvancedSection::Network);
        if (lastFailureReason_ == FailureReason::ProxyDown && proxyAddressEdit_) {
            proxyAddressEdit_->setFocus(Qt::OtherFocusReason);
            proxyAddressEdit_->selectAll();
        } else if (lastFailureReason_ == FailureReason::ProxyAuth && proxyPassEdit_) {
            proxyPassEdit_->setFocus(Qt::OtherFocusReason);
            proxyPassEdit_->selectAll();
        } else if (serverKey_ && serverKey_->isEnabled()) {
            serverKey_->setFocus(Qt::OtherFocusReason);
            serverKey_->selectAll();
        }
    });
}

void MainWindow::buildSecuritySheets() {
    const auto makeField = [](QVBoxLayout *parent, const QString &caption, const QString &name) {
        auto *wrap = new QVBoxLayout;
        wrap->setSpacing(6);
        auto *lbl = label(caption, "fieldLabel");
        auto *edit = new QLineEdit;
        edit->setObjectName(name);
        edit->setEchoMode(QLineEdit::Password);
        edit->setAccessibleName(caption);
        lbl->setBuddy(edit);
        wrap->addWidget(lbl);
        wrap->addWidget(edit);
        parent->addLayout(wrap);
        return edit;
    };
    const auto makeErrorRow = [](QVBoxLayout *parent, const QString &labelName, IconView **iconOut, QLabel **textOut) {
        auto *row = new QWidget;
        auto *hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(6);
        auto *icon = new IconView(14);
        auto *text = label({}, labelName);
        text->setProperty("role", "fieldError");
        hl->addWidget(icon, 0, Qt::AlignTop);
        hl->addWidget(text, 1);
        row->hide();
        parent->addWidget(row);
        *iconOut = icon;
        *textOut = text;
        return row;
    };

    // 1. 更换二次验证密钥确认
    totpReplaceSheet_ = addSheet(modalOverlay_, "totpReplaceConfirm");
    allSheets_.append(totpReplaceSheet_);
    {
        auto *layout = sheetLayout(totpReplaceSheet_);
        layout->addWidget(label(tr("换成新密钥？"), "sheetTitle"));
        layout->addWidget(label(tr("验证器里的旧条目会失效。"), "sheetBody"));
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelTotpReplace_ = button(tr("取消"), "cancelTotpReplace");
        auto *confirmBtn = button(tr("换新密钥"), "confirmTotpReplace", "primary");
        actions->addWidget(cancelTotpReplace_);
        actions->addWidget(confirmBtn);
        layout->addLayout(actions);
        connect(cancelTotpReplace_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
        connect(confirmBtn, &QPushButton::clicked, this, [this] {
            closeOverlay();
            startTotpSetup();
        });
    }

    // 2. 二次验证密钥（离线二维码 + 分组密钥 + 复制 + 点完成原子落盘）
    totpKeySheet_ = addSheet(modalOverlay_, "totpDialog");
    allSheets_.append(totpKeySheet_);
    {
        auto *layout = sheetLayout(totpKeySheet_);
        layout->addWidget(label(tr("二次验证密钥"), "sheetTitle"));
        layout->addWidget(label(tr("用验证器 App 扫码，或者手动输入密钥。"), "sheetBody"));
        auto *body = new QHBoxLayout;
        body->setSpacing(16);
        totpQr_ = new QrCodeWidget;
        totpQr_->setObjectName("totpQr");
        body->addWidget(totpQr_, 0, Qt::AlignTop);
        auto *right = new QVBoxLayout;
        right->setSpacing(8);
        right->addWidget(label(tr("密钥"), "fieldLabel"));
        totpSecretLabel_ = label({}, "totpSecret");
        totpSecretLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QFont mono = totpSecretLabel_->font();
        mono.setFamilies({QStringLiteral("Cascadia Mono"), QStringLiteral("SF Mono"), QStringLiteral("Consolas")});
        mono.setStyleHint(QFont::Monospace);
        totpSecretLabel_->setFont(mono);
        right->addWidget(totpSecretLabel_);
        copyTotp_ = iconButton(tr("复制密钥"), "copyTotp", "", "copy");
        right->addWidget(copyTotp_, 0, Qt::AlignLeft);
        right->addStretch();
        body->addLayout(right, 1);
        layout->addLayout(body);
        totpError_ = label({}, "totpError");
        totpError_->setProperty("role", "fieldError");
        totpError_->hide();
        layout->addWidget(totpError_);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        auto *cancelBtn = button(tr("取消"), "cancelTotpKey");
        finishTotpKey_ = button(tr("完成"), "finishTotpKey", "primary");
        actions->addWidget(cancelBtn);
        actions->addWidget(finishTotpKey_);
        layout->addLayout(actions);
        connect(copyTotp_, &QPushButton::clicked, this, [this] {
            if (totpRawSecret_.isEmpty()) return;
            QGuiApplication::clipboard()->setText(totpRawSecret_);
            copyTotp_->setText(tr("已复制"));
            totpCopyTimer_.start();
        });
        connect(cancelBtn, &QPushButton::clicked, this, &MainWindow::cancelTotpKey);
        connect(finishTotpKey_, &QPushButton::clicked, this, &MainWindow::finishTotpKey);
    }

    // 3. 设置 / 修改固定密码（双输入实时校验）
    fixedPasswordSheet_ = addSheet(modalOverlay_, "fixedPasswordDialog");
    allSheets_.append(fixedPasswordSheet_);
    {
        auto *layout = sheetLayout(fixedPasswordSheet_);
        fixedSheetTitle_ = label(tr("设置固定密码"), "sheetTitle");
        layout->addWidget(fixedSheetTitle_);
        fixedPass1_ = makeField(layout, tr("新的固定密码"), "fixedPass1");
        fixedPass2_ = makeField(layout, tr("再输一次"), "fixedPass2");
        fixedPassErrorRow_ = makeErrorRow(layout, "fixedPassError", &fixedPassErrorIcon_, &fixedPassError_);
        layout->addWidget(label(tr("8～64 个可打印的英文字符，不能只有数字、空格和连字符"), "codeHint"));
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        auto *cancelBtn = button(tr("取消"), "cancelFixed");
        saveFixed_ = button(tr("保存"), "saveFixed", "primary");
        saveFixed_->setEnabled(false);
        actions->addWidget(cancelBtn);
        actions->addWidget(saveFixed_);
        layout->addLayout(actions);
        connect(fixedPass1_, &QLineEdit::textChanged, this, &MainWindow::updateFixedPasswordSheet);
        connect(fixedPass2_, &QLineEdit::textChanged, this, &MainWindow::updateFixedPasswordSheet);
        connect(fixedPass1_, &QLineEdit::returnPressed, this, &MainWindow::submitFixedPassword);
        connect(fixedPass2_, &QLineEdit::returnPressed, this, &MainWindow::submitFixedPassword);
        connect(cancelBtn, &QPushButton::clicked, this, &MainWindow::closeFixedPasswordSheet);
        connect(saveFixed_, &QPushButton::clicked, this, &MainWindow::submitFixedPassword);
    }

    // 4. 清除固定密码确认（按临时密码开关切换正文）
    clearFixedSheet_ = addSheet(modalOverlay_, "clearFixedConfirm");
    allSheets_.append(clearFixedSheet_);
    {
        auto *layout = sheetLayout(clearFixedSheet_);
        layout->addWidget(label(tr("清除固定密码？"), "sheetTitle"));
        clearFixedBody_ = label({}, "sheetBody");
        layout->addWidget(clearFixedBody_);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelClearFixed_ = button(tr("取消"), "cancelClearFixed");
        auto *confirmBtn = button(tr("清除"), "confirmClearFixed", "danger");
        actions->addWidget(cancelClearFixed_);
        actions->addWidget(confirmBtn);
        layout->addLayout(actions);
        connect(cancelClearFixed_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
        connect(confirmBtn, &QPushButton::clicked, this, [this] {
            closeOverlay();
            fixedAsked_ = true;
            host_.send(QStringLiteral("password fixed-clear"));
        });
    }

    // 5. 导出身份（双输口令校验）
    exportIdentitySheet_ = addSheet(modalOverlay_, "exportIdentityDialog");
    allSheets_.append(exportIdentitySheet_);
    {
        auto *layout = sheetLayout(exportIdentitySheet_);
        layout->addWidget(label(tr("导出身份"), "sheetTitle"));
        layout->addWidget(label(tr("设备代码、设备表和密钥会用口令加密，存成一个文件。"), "sheetBody"));
        exportPass1_ = makeField(layout, tr("口令"), "passphrase");
        exportPass2_ = makeField(layout, tr("再输一次"), "passphraseAgain");
        exportErrorRow_ = makeErrorRow(layout, "passphraseError", &exportErrorIcon_, &exportError_);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        auto *cancelBtn = button(tr("取消"), "cancelExportIdentity");
        confirmExport_ = button(tr("导出…"), "confirmExport", "primary");
        confirmExport_->setEnabled(false);
        actions->addWidget(cancelBtn);
        actions->addWidget(confirmExport_);
        layout->addLayout(actions);
        connect(exportPass1_, &QLineEdit::textChanged, this, &MainWindow::updateExportIdentityReady);
        connect(exportPass2_, &QLineEdit::textChanged, this, &MainWindow::updateExportIdentityReady);
        connect(exportPass1_, &QLineEdit::returnPressed, this, &MainWindow::submitExportIdentity);
        connect(exportPass2_, &QLineEdit::returnPressed, this, &MainWindow::submitExportIdentity);
        connect(cancelBtn, &QPushButton::clicked, this, &MainWindow::closeExportIdentity);
        connect(confirmExport_, &QPushButton::clicked, this, &MainWindow::submitExportIdentity);
    }

    // 6. 导入身份（文件名徽章 + 口令 + 警告条 + 原位错密重试）
    importIdentitySheet_ = addSheet(modalOverlay_, "importIdentityDialog");
    allSheets_.append(importIdentitySheet_);
    {
        auto *layout = sheetLayout(importIdentitySheet_);
        layout->addWidget(label(tr("导入身份"), "sheetTitle"));
        auto *badge = new QFrame;
        badge->setObjectName("importFileBadge");
        auto *bl = new QHBoxLayout(badge);
        bl->setContentsMargins(10, 6, 10, 6);
        bl->setSpacing(8);
        importFileIcon_ = new IconView(16);
        importFileLabel_ = label({}, "importFileLabel");
        bl->addWidget(importFileIcon_);
        bl->addWidget(importFileLabel_, 1);
        layout->addWidget(badge);
        importPass_ = makeField(layout, tr("口令"), "passphrase");
        importErrorRow_ = makeErrorRow(layout, "importError", &importErrorIcon_, &importError_);
        auto *warn = new QFrame;
        warn->setObjectName("importWarning");
        auto *wl = new QHBoxLayout(warn);
        wl->setContentsMargins(12, 8, 12, 8);
        wl->setSpacing(8);
        importWarnIcon_ = new IconView(16);
        auto *warnText = label(tr("导入以后，这台电脑用导进来的设备代码、设备和密钥，原来的改名留底。两台电脑别同时用这份身份。"),
                               "importWarningText");
        wl->addWidget(importWarnIcon_, 0, Qt::AlignTop);
        wl->addWidget(warnText, 1);
        layout->addWidget(warn);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelImport_ = button(tr("取消"), "cancelImportIdentity");
        confirmImport_ = button(tr("导入"), "confirmImport", "primary");
        confirmImport_->setEnabled(false);
        actions->addWidget(cancelImport_);
        actions->addWidget(confirmImport_);
        layout->addLayout(actions);
        connect(importPass_, &QLineEdit::textChanged, this, [this] {
            if (importPass_->property("invalid").toBool()) setStyleFlag(importPass_, "invalid", false);
            confirmImport_->setEnabled(!importRunning_ && !importPass_->text().isEmpty());
        });
        connect(importPass_, &QLineEdit::returnPressed, this, &MainWindow::submitImportIdentity);
        connect(cancelImport_, &QPushButton::clicked, this, &MainWindow::closeImportIdentity);
        connect(confirmImport_, &QPushButton::clicked, this, &MainWindow::submitImportIdentity);
    }

    // 7. 装成系统服务确认（DS-07）
    serviceInstallSheet_ = addSheet(modalOverlay_, "serviceInstallConfirm");
    allSheets_.append(serviceInstallSheet_);
    {
        auto *layout = sheetLayout(serviceInstallSheet_);
        layout->addWidget(label(tr("装成系统服务？"), "sheetTitle"));
        serviceInstallBody_ = label(tr("锁屏、登录界面、重启后没人登录时，别人都能连进来。需要管理员授权一次。"), "sheetBody");
        layout->addWidget(serviceInstallBody_);
        auto *info = new QFrame;
        info->setObjectName("serviceInstallInfo");
        auto *il = new QHBoxLayout(info);
        il->setContentsMargins(12, 8, 12, 8);
        il->setSpacing(8);
        serviceInstallInfoIcon_ = new IconView(16);
        auto *infoText = label(tr("装好以后，本机的设备代码会换成服务的设备代码。"), "serviceInstallInfoText");
        il->addWidget(serviceInstallInfoIcon_, 0, Qt::AlignTop);
        il->addWidget(infoText, 1);
        layout->addWidget(info);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelServiceInstall_ = button(tr("取消"), "cancelServiceInstall");
        auto *confirmBtn = iconButton(tr("安装"), "confirmServiceInstall", "primary", "shield");
        actions->addWidget(cancelServiceInstall_);
        actions->addWidget(confirmBtn);
        layout->addLayout(actions);
        connect(cancelServiceInstall_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
        connect(confirmBtn, &QPushButton::clicked, this, &MainWindow::performServiceInstall);
    }

    // 8. 卸载系统服务确认（DS-07）
    serviceUninstallSheet_ = addSheet(modalOverlay_, "serviceUninstallConfirm");
    allSheets_.append(serviceUninstallSheet_);
    {
        auto *layout = sheetLayout(serviceUninstallSheet_);
        layout->addWidget(label(tr("卸载系统服务？"), "sheetTitle"));
        layout->addWidget(label(tr("卸载以后，关掉 AshDesk 或锁屏时，别人就连不进来了。需要管理员授权。"), "sheetBody"));
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelServiceUninstall_ = button(tr("取消"), "cancelServiceUninstall");
        auto *confirmBtn = iconButton(tr("卸载"), "confirmServiceUninstall", "danger", "shield");
        actions->addWidget(cancelServiceUninstall_);
        actions->addWidget(confirmBtn);
        layout->addLayout(actions);
        connect(cancelServiceUninstall_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
        connect(confirmBtn, &QPushButton::clicked, this, &MainWindow::performServiceUninstall);
    }

    // 9. 换成这一份 AshDesk 确认（DS-07）
    serviceSwitchSheet_ = addSheet(modalOverlay_, "serviceSwitchConfirm");
    allSheets_.append(serviceSwitchSheet_);
    {
        auto *layout = sheetLayout(serviceSwitchSheet_);
        layout->addWidget(label(tr("换成这一份 AshDesk？"), "sheetTitle"));
        serviceSwitchBody_ = label({}, "sheetBody");
        layout->addWidget(serviceSwitchBody_);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelServiceSwitch_ = button(tr("取消"), "cancelServiceSwitch");
        auto *confirmBtn = iconButton(tr("换成这一份"), "confirmServiceSwitch", "primary", "shield");
        actions->addWidget(cancelServiceSwitch_);
        actions->addWidget(confirmBtn);
        layout->addLayout(actions);
        connect(cancelServiceSwitch_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
        connect(confirmBtn, &QPushButton::clicked, this, &MainWindow::performServiceInstall);
    }

    installSheet_ = addSheet(modalOverlay_, "installDialogSheet", 480);
    allSheets_.append(installSheet_);
    {
        auto *layout = sheetLayout(installSheet_);
        installDialog_ = new InstallDialog;
        layout->addWidget(installDialog_);
        connect(installDialog_, &InstallDialog::canceled, this, &MainWindow::closeOverlay);
        connect(installDialog_, &InstallDialog::installCompleted, this, [this](const QString &) { showService(); });
        connect(installDialog_, &InstallDialog::launchRequested, this, [this](const QString &exePath) {
            if (QFileInfo::exists(exePath)) {
                QProcess::startDetached(exePath, {});
            }
            closeOverlay();
        });
    }

    // 10. 信任期限管理弹窗（DS-14）
    trustPeriodSheet_ = addSheet(modalOverlay_, "trustPeriodDialog");
    allSheets_.append(trustPeriodSheet_);
    {
        auto *layout = sheetLayout(trustPeriodSheet_);
        trustPeriodTitle_ = label({}, "sheetTitle");
        layout->addWidget(trustPeriodTitle_);
        trustPeriodCurrent_ = label({}, "trustPeriodCurrent");
        trustPeriodCurrent_->setProperty("role", "subtitle");
        layout->addWidget(trustPeriodCurrent_);

        trustPeriodCombo_ = new QComboBox;
        trustPeriodCombo_->setObjectName("trustPeriodCombo");
        trustPeriodCombo_->addItem(tr("30 天"), 30);
        trustPeriodCombo_->addItem(tr("90 天"), 90);
        trustPeriodCombo_->addItem(tr("1 年"), 365);
        trustPeriodCombo_->addItem(tr("永不过期"), 0);
        trustPeriodPreview_ = label({}, "trustPeriodPreview");
        trustPeriodPreview_->setProperty("role", "subtitle");
        settingsSubRow(layout, tr("信任多久"), trustPeriodPreview_, trustPeriodCombo_);

        auto *skipSub = label(tr("这台设备连进来不用输动态码"));
        skipSub->setProperty("role", "subtitle");
        skipTotpSwitch_ = toggleSwitch("skipTotpSwitch", {}, false);
        skipTotpSwitch_->setAccessibleName(tr("跳过二次验证"));
        skipTotpSwitch_->setAccessibleDescription(skipSub->text());
        settingsSubRow(layout, tr("跳过二次验证"), skipSub, skipTotpSwitch_);

        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelTrustPeriod_ = button(tr("取消"), "cancelTrustPeriod");
        saveTrustPeriod_ = button(tr("保存"), "saveTrustPeriod", "primary");
        actions->addWidget(cancelTrustPeriod_);
        actions->addWidget(saveTrustPeriod_);
        layout->addLayout(actions);

        connect(trustPeriodCombo_, &QComboBox::currentIndexChanged, this, [this] {
            trustPeriodPreview_->setText(formatTrustPreview(trustPeriodCombo_->currentData().toInt()));
        });
        connect(cancelTrustPeriod_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
        connect(saveTrustPeriod_, &QPushButton::clicked, this, [this] {
            const int days = trustPeriodCombo_->currentData().toInt();
            const QString period = days <= 0 ? QStringLiteral("never") : QString::number(days);
            const QString skip = skipTotpSwitch_->isChecked() ? QStringLiteral("1") : QStringLiteral("0");
            const QString id = trustDialogDeviceId_;
            const QString name = trustDialogDeviceName_;
            closeOverlay();
            changePaired({QStringLiteral("device-trust"), id, period, skip},
                         tr("已更新 %1 的信任设置").arg(name), tr("信任设置保存失败"));
        });
    }

    // 11. 配对弹窗（DS-18，含 64 台满额告警与「展示配对码 / 输入配对码」双标签）
    pairingSheet_ = addSheet(modalOverlay_, "pairingDialog", 460);
    allSheets_.append(pairingSheet_);
    {
        auto *layout = sheetLayout(pairingSheet_);
        pairingDialog_ = new PairingDialog;
        layout->addWidget(pairingDialog_);
        connect(pairingDialog_, &PairingDialog::closeRequested, this, &MainWindow::closePairingSheet);
        connect(pairingDialog_, &PairingDialog::openShowRequested, this, [this](bool onlyOnce) {
            if (!onlyOnce && permanentPairedCount_ >= kMaxTrustedDevices) {
                pairingDialog_->onShowFullLimit(kMaxTrustedDevices);
                return;
            }
            if (host_.busy()) {
                if (host_.attached() && (serviceAgent_.isEmpty() || serviceAgent_ == QLatin1String("0"))) {
                    return;
                }
                host_.send(onlyOnce ? QStringLiteral("pair temp") : QStringLiteral("pair open"));
                return;
            }
            startHost(onlyOnce ? Pairing::Temporary : Pairing::Device);
            if (!host_.busy()) {
                pairingDialog_->onShowHostStopped();
            }
        });
        connect(pairingDialog_, &PairingDialog::cancelShowRequested, this, [this] {
            if (host_.busy() && (!host_.attached() || (!serviceAgent_.isEmpty() && serviceAgent_ != QLatin1String("0")))) {
                host_.send(QStringLiteral("pair close"));
            }
        });
        connect(pairingDialog_, &PairingDialog::navigateToPairedRequested, this, [this] {
            closePairingSheet();
            devTab_ = 2;
            if (devTabGroup_) {
                if (QAbstractButton *btn = devTabGroup_->button(2)) btn->setChecked(true);
            }
            showPage(kDevicesPage);
            refreshDeviceViews();
        });
        connect(pairingDialog_, &PairingDialog::lanScanRequested, this, &MainWindow::startLanScan);
        connect(pairingDialog_, &PairingDialog::submitEnterRequested, this, &MainWindow::startClientPair);
        connect(pairingDialog_, &PairingDialog::editPermissionsRequested, this,
                [this](const QString &id, const QString &name, const QString &permsSpec) {
                    returnToPairingAfterPerm_ = true;
                    openDevicePermissionsDialog(id, name, permsSpec);
                });
        connect(pairingDialog_, &PairingDialog::copyTextRequested, this, [this](const QString &text, const QString &feedback) {
            QApplication::clipboard()->setText(text);
            message(feedback);
        });
    }

    // 12. 已配对设备权限与预设弹窗（D3-01）
    devicePermSheet_ = addSheet(modalOverlay_, "devicePermDialog");
    allSheets_.append(devicePermSheet_);
    {
        auto *layout = sheetLayout(devicePermSheet_);
        devicePermTitle_ = label({}, "sheetTitle");
        layout->addWidget(devicePermTitle_);
        devicePermNote_ = label(tr("修改后在下次连接时生效"), "devicePermNote");
        devicePermNote_->setProperty("role", "subtitle");
        layout->addWidget(devicePermNote_);

        devicePermPicker_ = new PermissionPresetPicker(2, kPermDefaultNewDevice);
        devicePermPicker_->setObjectName("devicePermPicker");
        layout->addWidget(devicePermPicker_);

        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelPerm_ = button(tr("取消"), "cancelPerm");
        savePerm_ = button(tr("保存"), "savePerm", "primary");
        actions->addWidget(cancelPerm_);
        actions->addWidget(savePerm_);
        layout->addLayout(actions);

        connect(cancelPerm_, &QPushButton::clicked, this, [this] {
            if (std::exchange(returnToPairingAfterPerm_, false) && pairingSheet_) {
                showSheet(pairingSheet_);
            } else {
                closeOverlay();
            }
        });
        connect(savePerm_, &QPushButton::clicked, this, [this] {
            const QString id = permDialogDeviceId_;
            const QString perms = formatPermSpec(devicePermPicker_->permissions());
            if (std::exchange(returnToPairingAfterPerm_, false) && pairingSheet_ && pairingDialog_) {
                pairingDialog_->updateShowSuccessPermissions(id, perms);
                showSheet(pairingSheet_);
            } else {
                closeOverlay();
            }
            changePaired({"device-perm", id, perms}, tr("设备权限已更新，下次连接生效"), tr("设备权限修改失败"));
        });
    }

    // 13. 本次会话 8 项实时权限弹窗（O-02，挂载在主页被控卡片，与 D-2 引擎自绘顶条并存）
    sessionPermSheet_ = addSheet(modalOverlay_, "sessionPermDialog");
    allSheets_.append(sessionPermSheet_);
    {
        auto *layout = sheetLayout(sessionPermSheet_);
        sessionPermTitle_ = label({}, "sheetTitle");
        layout->addWidget(sessionPermTitle_);
        sessionPermNote_ = label(tr("改了马上生效"), "sessionPermNote");
        sessionPermNote_->setProperty("role", "subtitle");
        layout->addWidget(sessionPermNote_);

        for (const PermissionItem &item : permissionItems()) {
            const QString key = QLatin1String(item.key);
            auto *toggle = toggleSwitch(QStringLiteral("sessionPerm-") + key,
                                        QCoreApplication::translate("ashdesk", item.label), false);
            sessionPermToggles_.insert(key, toggle);
            layout->addWidget(toggle);
            connect(toggle, &QCheckBox::clicked, this, [this, key](bool allowed) {
                host_.send((allowed ? QStringLiteral("perm +") : QStringLiteral("perm -")) + key);
            });
        }

        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        closeSessionPerm_ = button(tr("关闭"), "closeSessionPerm", "primary");
        actions->addWidget(closeSessionPerm_);
        layout->addLayout(actions);
        connect(closeSessionPerm_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
    }

    // 14. 全部恢复默认快捷键确认弹窗（UI-G3）
    resetShortcutsSheet_ = addSheet(modalOverlay_, "resetShortcutsDialog");
    allSheets_.append(resetShortcutsSheet_);
    {
        auto *layout = sheetLayout(resetShortcutsSheet_);
        layout->addWidget(label(tr("全部恢复默认？"), "sheetTitle"));
        resetShortcutsBody_ = label({}, "sheetBody");
        layout->addWidget(resetShortcutsBody_);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelResetShortcuts_ = button(tr("取消"), "cancelResetShortcuts");
        confirmResetShortcuts_ = button(tr("恢复默认"), "confirmResetShortcuts", "primary");
        actions->addWidget(cancelResetShortcuts_);
        actions->addWidget(confirmResetShortcuts_);
        layout->addLayout(actions);
        resetShortcutsSheet_->setAccessibleName(tr("全部恢复默认？"));
        connect(cancelResetShortcuts_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
        connect(confirmResetShortcuts_, &QPushButton::clicked, this, [this] {
            closeOverlay();
            const ShortcutPlatform platform = currentShortcutPlatform();
            QMap<QString, QString> &overrides = options_.shortcutsRef(platform);
            bool clientChanged = false;
            bool hostChanged = false;
            for (const ShortcutRowSpec &row : shortcutCatalog()) {
                if (!overrides.contains(row.id)) continue;
                if (row.host) hostChanged = true;
                else clientChanged = true;
            }
            overrides.clear();
            for (ShortcutUiRow &uiRow : shortcutRows_) {
                uiRow.errRow->hide();
                uiRow.pendingSpec.clear();
                uiRow.pendingConflicts.clear();
            }
            applyShortcutChange(clientChanged, hostChanged);
        });
    }

    // 15. 清空连接记录确认弹窗（DS-20）
    clearHistorySheet_ = addSheet(modalOverlay_, "clearHistoryDialog");
    allSheets_.append(clearHistorySheet_);
    {
        auto *layout = sheetLayout(clearHistorySheet_);
        layout->addWidget(label(tr("清空连接记录？"), "sheetTitle"));
        layout->addWidget(label(tr("清空以后找不回来。要留底，先导出 CSV。"), "sheetBody"));
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelClearHistory_ = button(tr("取消"), "historyClearCancel");
        confirmClearHistory_ = button(tr("清空"), "historyClearConfirm", "danger");
        actions->addWidget(cancelClearHistory_);
        actions->addWidget(confirmClearHistory_);
        layout->addLayout(actions);
        clearHistorySheet_->setAccessibleName(tr("清空连接记录？"));
        connect(cancelClearHistory_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
        connect(confirmClearHistory_, &QPushButton::clicked, this, &MainWindow::confirmClearHistory);
    }

    // 16. 更新中断活跃会话确认弹窗（DS-17）
    updateConflictSheet_ = addSheet(modalOverlay_, "updateConflictDialog");
    allSheets_.append(updateConflictSheet_);
    {
        auto *layout = sheetLayout(updateConflictSheet_);
        const SheetHead head = addSheetHead(updateConflictSheet_);
        head.badge->setProperty("tone", "warn");
        updateConflictIcon_ = head.icon;
        updateConflictTitle_ = head.title;
        head.detail->hide();
        updateConflictList_ = label({}, "sheetBody");
        layout->addWidget(updateConflictList_);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        cancelUpdateConflict_ = button(tr("取消"), "cancelUpdateConflict");
        disconnectUpdateBtn_ = button(tr("断开并更新"), "disconnectUpdateBtn", "danger");
        deferUpdateBtn_ = button(tr("会话结束后更新"), "deferUpdateBtn", "primary");
        actions->addWidget(cancelUpdateConflict_);
        actions->addWidget(disconnectUpdateBtn_);
        actions->addWidget(deferUpdateBtn_);
        layout->addLayout(actions);
        connect(cancelUpdateConflict_, &QPushButton::clicked, this, [this] {
            closeOverlay();
            if (updateController_.state() == UpdateController::State::WaitingForSessionEnd) {
                updateController_.setWaitingForSessionEnd(false);
            }
        });
        connect(disconnectUpdateBtn_, &QPushButton::clicked, this, [this] { triggerApplyUpdate(true); });
        connect(deferUpdateBtn_, &QPushButton::clicked, this, [this] {
            closeOverlay();
            updateController_.setWaitingForSessionEnd(true);
        });
    }

    // 17. 更新安装包校验失败弹窗（DS-17）
    updateVerifySheet_ = addSheet(modalOverlay_, "updateVerifyDialog");
    allSheets_.append(updateVerifySheet_);
    {
        auto *layout = sheetLayout(updateVerifySheet_);
        const SheetHead head = addSheetHead(updateVerifySheet_);
        head.badge->setProperty("tone", "error");
        updateVerifyIcon_ = head.icon;
        head.title->setText(tr("没有安装新版本"));
        head.detail->hide();
        updateVerifyBody_ = label(tr("下载的安装包签名不对，可能被改过，已经删掉。"), "sheetBody");
        layout->addWidget(updateVerifyBody_);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch();
        closeVerifyFailedBtn_ = button(tr("关闭"), "closeVerifyFailedBtn");
        retryVerifyFailedBtn_ = button(tr("重新下载"), "retryVerifyFailedBtn", "primary");
        actions->addWidget(closeVerifyFailedBtn_);
        actions->addWidget(retryVerifyFailedBtn_);
        layout->addLayout(actions);
        updateVerifySheet_->setAccessibleName(head.title->text());
        updateVerifySheet_->setAccessibleDescription(updateVerifyBody_->text());
        connect(closeVerifyFailedBtn_, &QPushButton::clicked, this, [this] {
            closeOverlay();
            updateController_.resetAfterVerifyDismiss();
        });
        connect(retryVerifyFailedBtn_, &QPushButton::clicked, this, [this] {
            closeOverlay();
            updateController_.retryDownload();
        });
    }

    // 14. 管理分组浮层（D1-01 / DS-23）
    manageGroupsSheet_ = addSheet(modalOverlay_, "manageGroupsSheet", 420);
    allSheets_.append(manageGroupsSheet_);
    {
        auto *layout = sheetLayout(manageGroupsSheet_);
        manageGroupsDialog_ = new ManageGroupsDialog(&deviceBook_);
        layout->addWidget(manageGroupsDialog_);
        connect(manageGroupsDialog_, &ManageGroupsDialog::doneRequested, this, [this] {
            deviceBook_.save(settings_);
            closeOverlay();
        });
    }

    // 15. 添加设备浮层（UI-D2/D4 / DS-24）
    addDeviceSheet_ = addSheet(modalOverlay_, "addDevicePanel", 420);
    allSheets_.append(addDeviceSheet_);
    {
        auto *layout = sheetLayout(addDeviceSheet_);
        addDeviceDialog_ = new AddDeviceSheet;
        layout->addWidget(addDeviceDialog_);
        connect(addDeviceDialog_, &AddDeviceSheet::canceled, this, &MainWindow::closeOverlay);
        connect(addDeviceDialog_, &AddDeviceSheet::addConfirmed, this,
                [this](const AddTargetValidation &validated, const QString &customName, const QString &group) {
                    const QString cleanCustom =
                        (customName == validated.defaultName) ? QString() : customName.trimmed();
                    const QString key = deviceBook_.upsertManual(validated.connectTarget, options_.port, cleanCustom, group);
                    closeOverlay();
                    if (key.isEmpty()) return;
                    deviceBook_.save(settings_);
                    refreshDeviceViews();
                    syncProbeTargets(false);
                    probeController_.probeNow({probeAddress(validated.connectTarget)},
                                              ProbeController::ProbeReason::UserAddedDevice);
                    message(settings_.status() == QSettings::NoError ? tr("设备已添加到列表") : tr("设备保存失败"));
                });
    }

    // 16. 重命名与分组浮层（UI-D2/D4）
    renameDeviceSheet_ = addSheet(modalOverlay_, "renameDevicePanel", 420);
    allSheets_.append(renameDeviceSheet_);
    {
        auto *layout = sheetLayout(renameDeviceSheet_);
        renameDeviceDialog_ = new RenameDeviceSheet;
        layout->addWidget(renameDeviceDialog_);
        connect(renameDeviceDialog_, &RenameDeviceSheet::canceled, this, &MainWindow::closeOverlay);
        const auto saveNameAndGroup = [this](const QString &key, const QString &customName, const QString &group) {
            deviceBook_.renameAndGroup(key, customName, group);
            deviceBook_.save(settings_);
            closeOverlay();
            refreshDeviceViews();
            if (settings_.status() != QSettings::NoError) {
                message(tr("保存失败，请检查配置目录权限"));
            }
        };
        connect(renameDeviceDialog_, &RenameDeviceSheet::renameSaved, this, saveNameAndGroup);
        connect(renameDeviceDialog_, &RenameDeviceSheet::labelSaved, this,
                [this, saveNameAndGroup](const QString &key, const QString &label) {
                    const DeviceRecord *rec = deviceBook_.findByKey(key);
                    if (!rec) {   // 表单开着时这条被删了
                        closeOverlay();
                        return;
                    }
                    const QString group = rec->group;   // 存的这一刻的分组，不是打开表单时的
                    saveNameAndGroup(key, label, group);
                });
    }

    // 17. 危险二次确认浮层（UI-D2/D4：撤销配对 / 从列表移除）
    dangerConfirmSheet_ = addSheet(modalOverlay_, "dangerConfirmPanel", 420);
    allSheets_.append(dangerConfirmSheet_);
    {
        auto *layout = sheetLayout(dangerConfirmSheet_);
        dangerConfirmDialog_ = new ConfirmDangerSheet;
        dangerConfirmDialog_->setObjectName(QStringLiteral("deviceDangerSheet"));
        layout->addWidget(dangerConfirmDialog_);
        connect(dangerConfirmDialog_, &ConfirmDangerSheet::canceled, this, [this] {
            pendingDangerAction_ = nullptr;
            closeOverlay();
        });
        connect(dangerConfirmDialog_, &ConfirmDangerSheet::confirmed, this, [this] {
            const auto action = std::exchange(pendingDangerAction_, {});
            closeOverlay();
            if (action) action();
        });
    }

    // 18. 网络唤醒失败排查浮层（D6-01 / DS-26）
    wakeFailedSheet_ = addSheet(modalOverlay_, "wakeFailedPanel", 440);
    allSheets_.append(wakeFailedSheet_);
    {
        auto *layout = sheetLayout(wakeFailedSheet_);
        wakeFailedDialog_ = new WakeFailedDialog;
        layout->addWidget(wakeFailedDialog_);
        connect(wakeFailedDialog_, &WakeFailedDialog::closed, this, &MainWindow::closeOverlay);
        connect(wakeFailedDialog_, &WakeFailedDialog::retryRequested, this, [this](const QString &key) {
            closeOverlay();
            startWakeForKey(key);
        });
    }

    // 19. 导入配置三步浮层（A1-02 / DS-27）
    importConfigSheet_ = addSheet(modalOverlay_, "importConfigDialog", 460);
    allSheets_.append(importConfigSheet_);
    {
        auto *layout = sheetLayout(importConfigSheet_);
        importConfigDialog_ = new ImportConfigDialog;
        if (configFilePicker_) importConfigDialog_->setFilePicker(configFilePicker_);
        layout->addWidget(importConfigDialog_);
        connect(importConfigDialog_, &ImportConfigDialog::canceled, this, &MainWindow::dismissImportPresetDigest);
        connect(importConfigDialog_, &ImportConfigDialog::importAccepted, this, &MainWindow::applyImportedServerConfig);
        connect(importConfigDialog_, &ImportConfigDialog::closed, this, &MainWindow::closeOverlay);
    }

    // 20. 跨服无密钥确认浮层（A1-02 M1 / D-6）
    crossServerConfirmSheet_ = addSheet(modalOverlay_, "crossServerConfirmDialog", 420);
    allSheets_.append(crossServerConfirmSheet_);
    {
        auto *layout = sheetLayout(crossServerConfirmSheet_);
        crossServerConfirmDialog_ = new CrossServerConfirmDialog;
        layout->addWidget(crossServerConfirmDialog_);
        connect(crossServerConfirmDialog_, &CrossServerConfirmDialog::canceled, this, [this] {
            pendingCrossConfirmTarget_ = {};
            pendingCrossConfirmTotp_.clear();
            pendingCrossConfirmOpenWindow_ = false;
            closeOverlay();
        });
        connect(crossServerConfirmDialog_, &CrossServerConfirmDialog::confirmed, this, [this] {
            const NumberTarget target = pendingCrossConfirmTarget_;
            const QString totp = pendingCrossConfirmTotp_;
            const bool openWindow = pendingCrossConfirmOpenWindow_;
            pendingCrossConfirmTarget_ = {};
            pendingCrossConfirmTotp_.clear();
            pendingCrossConfirmOpenWindow_ = false;
            closeOverlay();
            if (!target.number.isEmpty() && !target.server.isEmpty()) {
                connectToCrossServer(target, totp, true, openWindow);
            }
        });
    }

    // 21. 连接正在被控设备的确认浮层（C1-01 / DS-28）
    busyConfirmSheet_ = addSheet(modalOverlay_, "busyConfirmDialog", 420);
    allSheets_.append(busyConfirmSheet_);
    {
        auto *layout = sheetLayout(busyConfirmSheet_);
        busyConfirmBody_ = label({}, "busyConfirmBody");
        busyConfirmBody_->setProperty("role", "sheetTitle");
        busyConfirmBody_->setWordWrap(true);
        layout->addWidget(busyConfirmBody_);

        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch(1);
        busyConfirmCancel_ = button(tr("取消"), "busyConfirmCancel");
        busyConfirmConnect_ = button(tr("连接"), "busyConfirmConnect");
        busyConfirmConnect_->setProperty("role", "primary");
        actions->addWidget(busyConfirmCancel_);
        actions->addWidget(busyConfirmConnect_);
        layout->addLayout(actions);

        connect(busyConfirmCancel_, &QPushButton::clicked, this, [this] {
            pendingBusyAction_ = nullptr;
            closeOverlay();
        });
        connect(busyConfirmConnect_, &QPushButton::clicked, this, [this] {
            auto action = std::exchange(pendingBusyAction_, nullptr);
            closeOverlay();
            if (action) action();
        });
    }

    // 22. 驱动安装失败「看原因」日志浮层（B2-01 / DS-30）
    driverWhySheet_ = addSheet(modalOverlay_, "driverWhyDialog", 460);
    allSheets_.append(driverWhySheet_);
    {
        auto *layout = sheetLayout(driverWhySheet_);
        auto *title = label(tr("虚拟屏驱动安装失败"), "driverWhyTitle");
        title->setProperty("role", "sheetTitle");
        title->setWordWrap(true);
        layout->addWidget(title);

        driverWhyBody_ = label({}, "driverWhyBody");
        driverWhyBody_->setProperty("role", "sheetBody");
        driverWhyBody_->setWordWrap(true);
        layout->addWidget(driverWhyBody_);

        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch(1);
        copyDriverLogPath_ = button(tr("复制日志路径"), "copyDriverLogPath");
        openDriverLog_ = button(tr("打开日志"), "openDriverLog");
        closeDriverWhy_ = button(tr("关闭"), "closeDriverWhy");
        closeDriverWhy_->setProperty("role", "primary");
        actions->addWidget(copyDriverLogPath_);
        actions->addWidget(openDriverLog_);
        actions->addWidget(closeDriverWhy_);
        layout->addLayout(actions);

        connect(copyDriverLogPath_, &QPushButton::clicked, this, [this] {
            if (QClipboard *cb = QGuiApplication::clipboard()) {
                cb->setText(driverInstallLogPath());
            }
            message(tr("已复制日志路径"));
        });
        connect(openDriverLog_, &QPushButton::clicked, this, [this] {
            const QString logPath = driverInstallLogPath();
            const QString target = QFileInfo::exists(logPath) ? logPath : QFileInfo(logPath).absolutePath();
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(target))) {
                message(tr("未能打开日志文件，请手动查看：%1").arg(logPath));
            }
        });
        connect(closeDriverWhy_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
    }
}

void MainWindow::buildShortcutsSection(QVBoxLayout *shortcuts) {
    const ShortcutPlatform platform = currentShortcutPlatform();
    QString lastGroupHead;
    QString lastSubGroup;
    for (const ShortcutRowSpec &row : shortcutCatalog()) {
        const QString defSpec = shortcutDefaultSpec(row.id, platform);
        if (defSpec.isEmpty()) continue;

        if (!row.groupHead.isEmpty() && row.groupHead != lastGroupHead) {
            lastGroupHead = row.groupHead;
            shortcuts->addWidget(label(QCoreApplication::translate("ashdesk", row.groupHead.toUtf8().constData()), "groupTitle"));
        }
        if (!row.subGroup.isEmpty() && row.subGroup != lastSubGroup && row.subGroup != lastGroupHead) {
            lastSubGroup = row.subGroup;
            auto *sub = label(QCoreApplication::translate("ashdesk", row.subGroup.toUtf8().constData()));
            sub->setProperty("role", "subGroup");
            shortcuts->addWidget(sub);
        }

        auto *rowBox = new QWidget;
        rowBox->setObjectName(QStringLiteral("keyRow-") + row.id);
        auto *rowLayout = new QVBoxLayout(rowBox);
        rowLayout->setContentsMargins(0, 2, 0, 2);
        rowLayout->setSpacing(4);

        auto *line = new QHBoxLayout;
        line->setSpacing(12);
        auto *left = new QVBoxLayout;
        left->setContentsMargins(0, 0, 0, 0);
        left->setSpacing(2);
        const QString actionLabel = QCoreApplication::translate("ashdesk", row.label.toUtf8().constData());
        auto *title = label(actionLabel);
        title->setWordWrap(true);
        left->addWidget(title);

        QLabel *busyLabel = nullptr;
        if (row.host) {
            busyLabel = label(tr("被其他程序占用，现在不起作用"), QStringLiteral("keyBusy-") + row.id);
            busyLabel->setProperty("role", "keyBusy");
            busyLabel->hide();
            left->addWidget(busyLabel);
        }
        line->addLayout(left, 1);

        auto *controls = new QHBoxLayout;
        controls->setSpacing(4);

        auto *resetBtn = iconButton({}, QStringLiteral("keyReset-") + row.id, "keyIcon", "reset");
        resetBtn->setIconSize(QSize(16, 16));
        const QString defText = formatShortcutSpec(row.id, defSpec, platform);
        resetBtn->setToolTip(tr("恢复默认（%1）").arg(defText));
        resetBtn->setAccessibleName(tr("恢复 %1 为默认（%2）").arg(actionLabel, defText));
        controls->addWidget(resetBtn);

        auto *keyBtn = new ShortcutCaptureButton(row.kind, platform);
        keyBtn->setObjectName(QStringLiteral("keyBtn-") + row.id);
        keyBtn->setAccessibleName(actionLabel);
        controls->addWidget(keyBtn);

        QPushButton *clearBtn = nullptr;
        if (row.keep) {
            clearBtn = button({}, QStringLiteral("keyClear-") + row.id, "keyIcon");
            clearBtn->setIconSize(QSize(16, 16));
            clearBtn->setProperty("locked", true);
            clearBtn->setCursor(Qt::ArrowCursor);
            clearBtn->setToolTip(tr("不能清空：要靠它拿回自己的电脑"));
            clearBtn->setAccessibleName(clearBtn->toolTip());
        } else {
            clearBtn = iconButton({}, QStringLiteral("keyClear-") + row.id, "keyIcon", "close");
            clearBtn->setIconSize(QSize(16, 16));
            clearBtn->setToolTip(tr("清空"));
            clearBtn->setAccessibleName(tr("清空 %1").arg(actionLabel));
            QSizePolicy sp = clearBtn->sizePolicy();
            sp.setRetainSizeWhenHidden(true);
            clearBtn->setSizePolicy(sp);
        }
        controls->addWidget(clearBtn);
        line->addLayout(controls, 0);
        rowLayout->addLayout(line);

        auto *errRow = new QWidget;
        errRow->setObjectName(QStringLiteral("keyErrRow-") + row.id);
        auto *errLayout = new QHBoxLayout(errRow);
        errLayout->setContentsMargins(0, 0, 0, 0);
        errLayout->setSpacing(8);
        auto *errText = label({}, QStringLiteral("keyErr-") + row.id);
        errText->setProperty("role", "fieldError");
        errText->setWordWrap(true);
        auto *takeBtn = button(tr("改用到这里"), QStringLiteral("keyTake-") + row.id, "link");
        takeBtn->hide();
        errLayout->addWidget(errText, 1);
        errLayout->addWidget(takeBtn, 0);
        errRow->hide();
        rowLayout->addWidget(errRow);

        shortcuts->addWidget(rowBox);

        ShortcutUiRow uiRow;
        uiRow.id = row.id;
        uiRow.host = row.host;
        uiRow.keep = row.keep;
        uiRow.busy = busyLabel;
        uiRow.reset = resetBtn;
        uiRow.button = keyBtn;
        uiRow.clear = clearBtn;
        uiRow.errRow = errRow;
        uiRow.errText = errText;
        uiRow.take = takeBtn;
        const qsizetype rowIndex = shortcutRows_.size();
        shortcutRows_.append(uiRow);

        connect(keyBtn, &ShortcutCaptureButton::captureStarted, this, [this, rowIndex] {
            for (qsizetype i = 0; i < shortcutRows_.size(); ++i) {
                if (i != rowIndex && shortcutRows_[i].button->isCapturing()) {
                    shortcutRows_[i].button->cancelCapture();
                }
            }
            shortcutRows_[rowIndex].errRow->hide();
        });
        connect(keyBtn, &ShortcutCaptureButton::canceled, this, [this, rowIndex] {
            shortcutRows_[rowIndex].errRow->hide();
        });
        connect(keyBtn, &ShortcutCaptureButton::rejected, this, [this, rowIndex](const QString &reason) {
            ShortcutUiRow &r = shortcutRows_[rowIndex];
            r.pendingSpec.clear();
            r.pendingConflicts.clear();
            r.errText->setText(reason);
            r.take->hide();
            r.errRow->show();
        });
        connect(keyBtn, &ShortcutCaptureButton::recorded, this, [this, rowId = row.id](const QString &spec) {
            attemptShortcutUpdate(rowId, spec);
        });
        connect(resetBtn, &QPushButton::clicked, this, [this, rowId = row.id, platform] {
            attemptShortcutUpdate(rowId, shortcutDefaultSpec(rowId, platform));
        });
        connect(clearBtn, &QPushButton::clicked, this, [this, rowId = row.id, keep = row.keep] {
            if (keep) return;
            attemptShortcutUpdate(rowId, QStringLiteral("-"));
        });
        connect(takeBtn, &QPushButton::clicked, this, [this, rowIndex, platform] {
            ShortcutUiRow &r = shortcutRows_[rowIndex];
            const QString targetSpec = r.pendingSpec;
            const QStringList conflicts = r.pendingConflicts;
            if (targetSpec.isEmpty()) return;
            bool clientChanged = !r.host;
            bool hostChanged = r.host;
            QMap<QString, QString> &overrides = options_.shortcutsRef(platform);
            for (const QString &cid : conflicts) {
                const ShortcutRowSpec *cRow = findShortcutRow(cid);
                if (!cRow || cRow->keep) continue;
                overrides.insert(cid, QStringLiteral("-"));
                if (cRow->host) hostChanged = true;
                else clientChanged = true;
            }
            if (targetSpec == shortcutDefaultSpec(r.id, platform)) {
                overrides.remove(r.id);
            } else {
                overrides.insert(r.id, targetSpec);
            }
            for (ShortcutUiRow &other : shortcutRows_) {
                other.errRow->hide();
                other.pendingSpec.clear();
                other.pendingConflicts.clear();
            }
            applyShortcutChange(clientChanged, hostChanged);
        });
    }

    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(0, 12, 0, 0);
    footer->addStretch();
    keysResetAll_ = button(tr("全部恢复默认"), "keysResetAll");
    footer->addWidget(keysResetAll_);
    shortcuts->addLayout(footer);
    connect(keysResetAll_, &QPushButton::clicked, this, [this] {
        const int changed = int(options_.shortcuts(currentShortcutPlatform()).size());
        if (changed <= 0) return;
        resetShortcutsBody_->setText(tr("改过的 %1 个快捷键都换回默认键。").arg(changed));
        resetShortcutsSheet_->setAccessibleDescription(resetShortcutsBody_->text());
        showSheet(resetShortcutsSheet_);
        confirmResetShortcuts_->setFocus(Qt::OtherFocusReason);
    });

    refreshShortcutsUi();
}

void MainWindow::refreshVirtualDisplayNote() {
    if (!virtualDisplayNote_) return;
    const QString realText = options_.shortcutText(QStringLiteral("real"));
    const QString text = realText.isEmpty() || realText == QCoreApplication::translate("ashdesk", "未设置")
                             ? tr("用虚拟屏时，这台电脑的屏幕会关掉，会话结束后恢复。")
                             : tr("用虚拟屏时，这台电脑的屏幕会关掉，会话结束后恢复。按 %1 随时恢复").arg(realText);
    virtualDisplayNote_->setText(text);
}

QString MainWindow::driverInstallLogPath() {
    const QString programData = qEnvironmentVariable("ProgramData");
    const QString base = programData.isEmpty() ? QStringLiteral("C:/ProgramData") : QDir::fromNativeSeparators(programData);
    return QDir::toNativeSeparators(base + QStringLiteral("/AshDesk/logs/driver-install.log"));
}

void MainWindow::updateScreenSourceUi() {
    if (!sourceChip_ || !sourceBanner_ || !sourceBannerText_) return;
    QString chipText = tr("现在：真实屏幕");
    const char *chipTone = "neutral";
    const char *bannerTone = "info";
    bool showBanner = false;
    QString bannerText;
    const QIcon *bannerIcon = &infoIcon_;
    bool showInstall = false;
    bool showRetry = false;
    bool showWhy = false;
    bool showAdmin = false;

    switch (screenSourceState_) {
    case ScreenSourceState::Real:
        chipText = tr("现在：真实屏幕");
        chipTone = "neutral";
        break;
    case ScreenSourceState::Virtual:
        chipText = tr("现在：虚拟屏");
        chipTone = "ok";
        break;
    case ScreenSourceState::Offline:
        chipText = tr("没有上线");
        chipTone = "err";
        bannerTone = "err";
        showBanner = true;
        bannerIcon = &alertIcon_;
        bannerText = tr("这个会话里采不到屏幕，本机没有上线。远程桌面会话里会这样；主机由系统服务运行时不受影响");
        break;
    case ScreenSourceState::NeedDriver:
        chipText = tr("没有上线");
        chipTone = "warn";
        bannerTone = "warn";
        showBanner = true;
        bannerIcon = &warnIcon_;
        bannerText = tr("虚拟屏驱动还没有安装，现在安装？");
        if (!driverCertificate(installDirectory(), QStringLiteral("vdisplay")).isEmpty()) {
            bannerText += tr("驱动是开发版自签的，安装时会把它的签名证书加进本机信任的证书。");
        }
        showInstall = true;
        break;
    case ScreenSourceState::Installing:
        chipText = tr("正在安装驱动…");
        chipTone = "neutral";
        break;
    case ScreenSourceState::InstallFailed:
        chipText = tr("没有上线");
        chipTone = "err";
        bannerTone = "err";
        showBanner = true;
        bannerIcon = &alertIcon_;
        bannerText = tr("驱动安装失败（退出码 %1）").arg(lastDriverFailCode_);
        showWhy = true;
        showRetry = true;
        break;
    case ScreenSourceState::InstallReady:
        chipText = tr("现在：真实屏幕");
        chipTone = "ok";
        bannerTone = "info";
        showBanner = true;
        bannerIcon = &infoIcon_;
        bannerText = tr("驱动已安装，下次有人连进来时用虚拟屏");
        break;
    case ScreenSourceState::NeedAdmin:
        chipText = tr("没有上线");
        chipTone = "warn";
        bannerTone = "warn";
        showBanner = true;
        bannerIcon = &warnIcon_;
        bannerText = tr("虚拟屏要以管理员身份运行 AshDesk 才能使用");
        showAdmin = true;
        break;
    case ScreenSourceState::NeedReboot:
        chipText = tr("没有上线");
        chipTone = "warn";
        bannerTone = "warn";
        showBanner = true;
        bannerIcon = &warnIcon_;
        bannerText = tr("虚拟屏驱动已安装，但设备还没启动（可能需要重启电脑）。启动后会自动用上，不用重新安装");
        break;
    case ScreenSourceState::Waiting:
        chipText = tr("正在等待驱动就绪…");
        chipTone = "neutral";
        break;
    }

    sourceChip_->setText(chipText);
    setStyleProperty(sourceChip_, "tone", QLatin1String(chipTone));

    if (sourceBannerIcon_) sourceBannerIcon_->setIcon(*bannerIcon);
    sourceBannerText_->setText(bannerText);
    setStyleProperty(sourceBanner_, "tone", QLatin1String(bannerTone));
    setStyleProperty(sourceBannerText_, "tone", QLatin1String(bannerTone));
    sourceInstallBtn_->setVisible(showInstall);
    sourceRetryBtn_->setVisible(showRetry);
    sourceWhyBtn_->setVisible(showWhy);
    sourceRestartAdminBtn_->setVisible(showAdmin);
    sourceBanner_->setVisible(showBanner);
}

void MainWindow::showDriverFailureWhy(int code, const QDateTime &when) {
    if (closing_ || !driverWhySheet_ || !driverWhyBody_ || !closeDriverWhy_) return;
    const QString stamp = (when.isValid() ? when : QDateTime::currentDateTime()).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    driverWhyBody_->setText(
        tr("退出码 %1 · %2\n日志文件：%3").arg(code).arg(stamp, driverInstallLogPath()));
    driverWhySheet_->setAccessibleName(tr("虚拟屏驱动安装失败"));
    showSheet(driverWhySheet_);
    closeDriverWhy_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::restartAsAdministrator() {
    if (relaunchElevated(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1))) {
        exiting_ = true;
        closing_ = true;
        if (host_.busy()) host_.stop();
        if (client_.busy()) client_.stop();
        QCoreApplication::quit();
        return;
    }
    message(tr("已取消管理员重启，虚拟屏暂不可用"));
}

void MainWindow::refreshShortcutsUi() {
    const ShortcutPlatform platform = currentShortcutPlatform();
    const QMap<QString, QString> &overrides = options_.shortcuts(platform);
    for (const ShortcutUiRow &r : std::as_const(shortcutRows_)) {
        const QString defSpec = shortcutDefaultSpec(r.id, platform);
        const QString curSpec = overrides.value(r.id, defSpec);
        const QString curText = formatShortcutSpec(r.id, curSpec, platform);
        r.button->setBinding(curSpec, curText);
        r.reset->setVisible(curSpec != defSpec);
        if (!r.keep) {
            r.clear->setVisible(curSpec != QLatin1String("-"));
        }
        if (r.busy) {
            r.busy->setVisible(hostBusyKeys_.contains(r.id));
        }
    }
    if (keysResetAll_) {
        keysResetAll_->setEnabled(!overrides.isEmpty());
    }
    refreshVirtualDisplayNote();
}

void MainWindow::attemptShortcutUpdate(const QString &id, const QString &spec) {
    const ShortcutPlatform platform = currentShortcutPlatform();
    QStringList conflictIds;
    bool canTake = false;
    const QString err =
        validateShortcutAssignment(id, spec, options_.shortcuts(platform), platform, &conflictIds, &canTake);
    for (ShortcutUiRow &r : shortcutRows_) {
        if (r.id != id) {
            r.errRow->hide();
            continue;
        }
        if (!err.isEmpty()) {
            r.pendingSpec = spec;
            r.pendingConflicts = conflictIds;
            r.errText->setText(err);
            r.take->setVisible(canTake);
            r.errRow->show();
            return;
        }
        r.pendingSpec.clear();
        r.pendingConflicts.clear();
        r.errRow->hide();
        QMap<QString, QString> &overrides = options_.shortcutsRef(platform);
        if (spec == shortcutDefaultSpec(id, platform)) {
            overrides.remove(id);
        } else {
            overrides.insert(id, spec);
        }
        applyShortcutChange(!r.host, r.host);
        return;
    }
}

void MainWindow::applyShortcutChange(bool clientChanged, bool hostChanged) {
    saveOptions();
    refreshShortcutsUi();
    if (clientChanged) {
        const ShortcutPlatform platform = currentShortcutPlatform();
        const QString spec = serializeHotkeysArg(options_.shortcuts(platform), platform, false);
        const QString cmd = QStringLiteral("hotkeys ") + (spec.isEmpty() ? QStringLiteral("default") : spec);
        if (client_.busy()) client_.send(cmd);
        for (const ClientSlot *slot : std::as_const(extraClients_)) {
            if (slot && slot->process && slot->process->busy()) {
                slot->process->send(cmd);
            }
        }
    }
    if (hostChanged && host_.busy()) {
        const QString full = serializeHotkeysArg(options_.shortcutsWin, ShortcutPlatform::Windows, true, true);
        host_.send(QStringLiteral("hotkeys ") + (full.isEmpty() ? QStringLiteral("default") : full));
        appliedHostArgs_ = hostArguments(options_, host_.attached() ? Pairing::None : hostPairing_, hostStore());
    }
}

void MainWindow::syncHotkeysToHost() {
    if (!host_.busy()) return;
    if (host_.attached() && (serviceAgent_.isEmpty() || serviceAgent_ == QLatin1String("0"))) return;
    const QString overridesOnly = serializeHotkeysArg(options_.shortcutsWin, ShortcutPlatform::Windows, true, false);
    if (overridesOnly.isEmpty()) return;
    const QString full = serializeHotkeysArg(options_.shortcutsWin, ShortcutPlatform::Windows, true, true);
    host_.send(QStringLiteral("hotkeys ") + full);
}

void MainWindow::openFixedPasswordSheet() {
    if (!hostFixed_.has_value()) return;
    const bool set = *hostFixed_;
    fixedSheetTitle_->setText(set ? tr("修改固定密码") : tr("设置固定密码"));
    fixedPasswordSheet_->setAccessibleName(fixedSheetTitle_->text());
    fixedPass1_->setText({});
    fixedPass2_->setText({});
    updateFixedPasswordSheet();
    showSheet(fixedPasswordSheet_);
    fixedPass1_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::closeFixedPasswordSheet() {
    fixedPass1_->setText({});
    fixedPass2_->setText({});
    fixedPassErrorRow_->hide();
    setStyleFlag(fixedPass1_, "invalid", false);
    setStyleFlag(fixedPass2_, "invalid", false);
    closeOverlay();
}

void MainWindow::updateFixedPasswordSheet() {
    const QString fp1 = fixedPass1_->text();
    const QString fp2 = fixedPass2_->text();
    bool onSecond = false;
    const QString err = fixedPasswordError(fp1, fp2, &onSecond);
    fixedPassError_->setText(err);
    fixedPassErrorRow_->setVisible(!err.isEmpty());
    setStyleFlag(fixedPass1_, "invalid", !err.isEmpty() && !onSecond);
    setStyleFlag(fixedPass2_, "invalid", !err.isEmpty() && onSecond);
    saveFixed_->setEnabled(hostFixed_.has_value() && validFixedPassword(fp1) && fp1 == fp2);
}

void MainWindow::submitFixedPassword() {
    if (!saveFixed_->isEnabled()) return;
    if (!hostFixed_.has_value()) {
        closeFixedPasswordSheet();
        message(tr("主机在运行时才能设置固定密码"));
        return;
    }
    fixedAsked_ = true;
    host_.send(QStringLiteral("password fixed ") + fixedPass1_->text());
    // 不用 clear()：它留着撤销记录，setText({}) 清空内部撤销栈
    fixedPass1_->setText({});
    fixedPass2_->setText({});
    closeOverlay();
}

void MainWindow::openClearFixedSheet() {
    if (!hostFixed_.value_or(false)) return;
    clearFixedBody_->setText(hostTempOn_.value_or(false)
                                 ? tr("清除以后，别人要用临时密码，或者从已信任的设备连进来。")
                                 : tr("清除以后，只有已信任的设备能连进来。"));
    showSheet(clearFixedSheet_);
    cancelClearFixed_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::showFailure(FailureReason reason) {
    const Failure &failure = *std::find_if(std::begin(kFailures), std::end(kFailures),
                                           [reason](const Failure &entry) { return entry.reason == reason; });
    failureBadge_->setProperty("tone", failure.warn ? "warn" : "error");
    failureBadge_->style()->unpolish(failureBadge_);
    failureBadge_->style()->polish(failureBadge_);
    failureIcon_->setIcon(failure.warn ? warnIcon_ : errorIcon_);
    failureTitle_->setText(QCoreApplication::translate("ashdesk", failure.title));
    // 这个地址没有回应：说的就是这个地址，不带名字
    const QString name = reason == FailureReason::AddressSilent ? QString() : pendingName();
    const QString displayTarget = formatConnectTargetDisplay(pendingAddress_);
    failureTarget_->setText(name.isEmpty() ? displayTarget : name + QStringLiteral(" · ") + displayTarget);
    const bool isGlobalKeyWrong = reason == FailureReason::KeyWrong && pendingCrossTarget_.server.isEmpty();
    const bool isProxyDown = reason == FailureReason::ProxyDown;
    const bool isProxyAuth = reason == FailureReason::ProxyAuth;
    const bool isTlsUntrusted = reason == FailureReason::TlsUntrusted;
    lastFailureReason_ = reason;
    if (isGlobalKeyWrong) {
        serverKeyWrong_ = true;
        updateServerKeyState();
    }
    QString bodyText = reason != FailureReason::RateLimited ? QCoreApplication::translate("ashdesk", failure.body)
                     : clientErrorWait_ > kLongestWaitInSeconds
                         ? tr("试得太频繁，约 %1 分钟后再试。").arg(qRound(clientErrorWait_ / 60.0))
                         : tr("试得太频繁，%n 秒后再试。", nullptr, clientErrorWait_);
    if (isProxyDown) {
        const QString addr = !proxyDownAddr_.isEmpty() ? proxyDownAddr_ : options_.proxyAddress.trimmed();
        bodyText = tr("代理 %1 没有回应。检查代理地址，或者先不用代理。").arg(addr);
    } else if (isTlsUntrusted && !clientError_.trimmed().isEmpty()) {
        bodyText = clientError_.trimmed();
    } else if (reason == FailureReason::PeerSilent && activeRoute_ == RouteMode::DirectOnly) {
        bodyText = tr("仅直连模式下未能打通点对点连接。可把线路改回「自动」经中转连接，或稍后重试。");
    }
    failureBody_->setText(bodyText);
    const bool openNetSettings = isGlobalKeyWrong || isProxyDown || isProxyAuth || isTlsUntrusted;
    failureSheet_->setAccessibleName(failureTitle_->text());
    failureSheet_->setAccessibleDescription(failureBody_->text());
    retryConnect_->setVisible(failure.retry);
    openDiagnostics_->setVisible(failure.diagnose);
    openKeySettings_->setVisible(openNetSettings);
    showSheet(failureSheet_);
    QPushButton *focus = failure.retry ? retryConnect_
                         : failure.diagnose ? openDiagnostics_
                         : openNetSettings  ? openKeySettings_
                                            : closeFailure_;
    focus->setFocus(Qt::OtherFocusReason);
}

void MainWindow::dismissSheet() {
    closeOverlay();
    clearSlotRetry();
    forgetCredentials();
    connectingRecordKey_.clear();
    refreshDeviceViews();
    showPage(kHomePage);
    address_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::forgetCredentials() {
    wipe(lastPassword_);
    wipe(lastCode_);
    passwordEdit_->setText({});
    codeInput_->clear();
}

void MainWindow::rememberPending() {
    const QString key = deviceBook_.rememberConnect(pendingAddress_, options_.port);
    deviceBook_.save(settings_);
    refreshDeviceViews();
    syncProbeTargets(false);
    if (!key.isEmpty()) {
        if (const DeviceRecord *rec = deviceBook_.findByKey(key); rec && !rec->connectTarget.isEmpty()) {
            probeController_.probeNow({probeAddress(rec->connectTarget)},
                                      ProbeController::ProbeReason::UserAddedDevice);
        }
    }
}

QString MainWindow::probeAddress(const QString &address) const {
    QString number;
    return parseNumber(address, number) == 1 ? number + u'@' + signalServer(options_) : address;
}

void MainWindow::showLocal() {
    const bool numbered = !hostNumber_.isEmpty();
    const bool password = !hostPassword_.isEmpty();
    localName_->setVisible(!numbered);
    localAddress_->setVisible(!numbered);
    localNumber_->setVisible(numbered);
    if (!numbered) {
        if (copyCodeTip_) copyCodeTip_->hideTip();
        if (copyBothTip_) copyBothTip_->hideTip();
        return;
    }
    localCode_->setText(groupDigits(hostNumber_));
    copyNumber_->setProperty("share", groupDigits(hostNumber_));
    const bool offline = hostOnline_ == false;
    localCode_->setToolTip(offline ? tr("没连上信令服务器，别人暂时用不了本机的设备代码") : QString());
    if (localCode_->property("offline").toBool() != offline) {
        localCode_->setProperty("offline", offline);
        localCode_->style()->unpolish(localCode_);
        localCode_->style()->polish(localCode_);
    }
    passwordRow_->setVisible(password);
    for (QWidget *part : {static_cast<QWidget *>(localPassword_), static_cast<QWidget *>(showPassword_),
                          static_cast<QWidget *>(copyBoth_), static_cast<QWidget *>(newPassword_)}) {
        part->setVisible(password);
    }
    if (password) {
        const bool shown = showPassword_->isChecked();
        localPassword_->setText(shown ? groupDigits(hostPassword_) : QStringLiteral("•••• ••••"));
        showPassword_->setIcon(
            lineIcon(shown ? QStringLiteral("eye-off") : QStringLiteral("eye"), homeTextColor_, {}, homeMutedColor_));
        const QString eyeLabel = shown ? tr("隐藏密码") : tr("显示密码");
        showPassword_->setAccessibleName(eyeLabel);
        showPassword_->setToolTip(eyeLabel);
        copyBoth_->setProperty("share", tr("设备代码 %1，密码 %2").arg(groupDigits(hostNumber_), groupDigits(hostPassword_)));
    } else {
        copyBoth_->setProperty("share", QString());
        if (copyBothTip_) copyBothTip_->hideTip();
    }
    const bool showNoPasswordGuide = !password && hostTempOn_.has_value() && !*hostTempOn_;
    noPasswordRow_->setVisible(showNoPasswordGuide);
    if (showNoPasswordGuide) {
        if (hostFixed_.value_or(false)) {
            noPasswordText_->setText(tr("已关闭临时密码 · 使用固定密码连接"));
            noPasswordBtn_->setText(tr("密码设置"));
        } else {
            noPasswordText_->setText(tr("没有密码 · 只有已信任的设备能连"));
            noPasswordBtn_->setText(tr("设置密码"));
        }
    }
}

void MainWindow::startHost(Pairing pairing) {
    if (closing_ || exiting_) return;
    if (!authenticationReady() || !totpReady()) return;
    if (pairing == Pairing::Device && permanentPairedCount_ >= kMaxTrustedDevices) {
        if (pairingDialog_) pairingDialog_->onShowFullLimit(kMaxTrustedDevices);
        return;
    }
    if (host_.busy()) {
        // 配对窗口是主机的启动参数：先停，hostFinished 里再带着它启动
        if (hostPhase_ == "stream" &&
            !confirm(this, pairing == Pairing::Temporary ? tr("临时口令") : tr("配对新设备"),
                     tr("重启主机会结束当前会话，继续？")))
            return;
        hostRestart_ = pairing;
        pendingHostTotpReset_ = false;
        host_.stop();
        return;
    }
    const QStringList arguments = hostArguments(options_, pairing, hostStore());
    // 在 start 前记下：start 里就报状态，侧栏的“就绪”是哪一种看带没带 --number
    appliedHostArgs_ = arguments;
    hostWhitelistSynced_ = false;
    resetAcceptCapability();
    // 端口映射按用户现在的选择起来（不放进 hostArguments：拨开关不该算参数变了、要重启主机）。本机主机的 portmap.opt
    // 和系统服务那份是两个账户的，各存各的会对不上
    const QStringList launch = QStringList(arguments) << "--port-map-init" << (options_.portMap ? "on" : "off") << "--log" << coreLog("host");
    portMapUnmanaged_ = false;
    if (!host_.start(coreProgram(true), launch)) {
        message(host_.status());
        return;
    }
    hostPairing_ = pairing;
    hostHistorySynced_ = false;
    offeredDrivers_.clear();
    hostLogLines_.clear();
    message({});
}

void MainWindow::goOnline() {
    if (closing_ || exiting_ || serviceUninstalling_ || !options_.numberHost || host_.busy()) {
        return;
    }
    // 先看主机是不是归系统服务管：是的话接上它，再起一个只会抢同一个端口
    attachHost();
    if (!host_.busy()) {
        startHost(Pairing::None);
    }
}

bool MainWindow::attachHost() {
    if (!host_.attach(serviceName_)) return false;
    resetAcceptCapability();
    // 服务的主机按安装时的设置运行，这里不知道是哪些；记下接上时的设置，之后改了被控端设置就提示要重装服务
    appliedHostArgs_ = hostArguments(options_, Pairing::None, hostStore());
    // 旧版装的系统服务（主机参数里没有 --port-map-saved）管不了端口映射：接上就知道，不用等拨开关
    const QString serviceArgs = inspectCurrentService().hostArgs;
    portMapUnmanaged_ = !serviceArgs.isEmpty() && !serviceArgs.contains(QLatin1String("--port-map-saved"));
    updatePortMapUi();
    if (isSecuritySectionVisible()) {
        queryHostWhitelist();
    }
    syncHotkeysToHost();
    updateQualityServiceNote();
    if (!serviceAgent_.isEmpty() && serviceAgent_ != QLatin1String("0") && isHistorySectionVisible()) {
        requestIncomingHistory(0);
    }
    return true;
}

HostStore MainWindow::hostStore() const {
    const QDir directory(dataDirectory_);
    return {QFileInfo::exists(directory.filePath("psk.dpapi")), QDir::toNativeSeparators(directory.filePath("number.txt"))};
}

bool MainWindow::totpReady() {
    if (options_.totp != 0 && !QFileInfo::exists(QDir(dataDirectory_).filePath("totp.dpapi"))) {
        message(tr("请先在高级设置 → 安全中生成二次验证密钥。"));
        return false;
    }
    return true;
}

QString MainWindow::coreLog(const QString &name) const {
    return QDir::toNativeSeparators(coreLogFile(QDir(dataDirectory_).filePath("logs"), name));
}

void MainWindow::clientMessage(const CoreMessage &message) {
    // 点了「取消」或正在停掉旧客户端换新连接：旧核心收尾期间再报什么都不算，以免吞掉新连接的 numberTrial_ 或清掉凭据
    if (userCancelled_ || pendingClientLaunch_.has_value()) return;
    if (message.topic == "session-target") {
        registerSessionTarget(&client_, message.value("key"));
        return;
    }
    if (message.topic == "phase") {
        const bool wasEnded = clientErrorCode_ == kSessionEnded;
        clientPhase_ = message.value("phase");
        clientPath_ = message.value("path");
        clientWs_ = (message.value("ws") == QLatin1String("1") || clientPath_ == QLatin1String("ws"));
        // 报过的问题过去了（握手 3 s 没完成的提醒之类），核心再退出时不按它算
        clientError_.clear();
        clientErrorCode_ = 0;
        clientErrorWait_ = 0;
        if (std::exchange(numberTrial_, false)) {
            // 没带密码的试连过了核心那一关：对方认得这台设备，这才是真的在连
            rememberPending();
        }
        if (!modalOverlay_->isHidden() && !connectingSlot_) showConnectingPhase();
        if (clientPhase_ == QLatin1String("stream")) {
            streamed_ = true;
            // 连上了：设备卡片不再显示「连接中」、按钮不再灰着（再点它就是把会话窗口提到前面）
            if (!std::exchange(connectingRecordKey_, {}).isEmpty()) refreshDeviceViews();
            if (pendingRememberFixedPassword_ && !lastPassword_.isEmpty() && !pendingRememberTargetKey_.isEmpty() &&
                credentialVault_) {
                credentialVault_->setFixedPassword(pendingRememberTargetKey_, lastPassword_.toUtf8(), false);
                pendingRememberFixedPassword_ = false;
                pendingRememberTargetKey_.clear();
            }
            updateConnectState();
            if (!activePeerKey_.isEmpty()) {
                if (deviceBook_.updateOnlineState(activePeerKey_, true, QString(),
                                                  QDateTime::currentSecsSinceEpoch())) {
                    lastSeenSaveDirty_ = true;
                    persistLastSeenIfNeeded(true);
                }
            }
            if (outgoingAttemptActive_ && !outgoingRecorded_) {
                outgoingRecorded_ = true;
                outgoingActiveSeq_ = nextOutgoingSeq_++;
                outgoingStartUtc_ = QDateTime::currentSecsSinceEpoch();
                ConnectionRecord rec;
                rec.direction = HistoryDirection::Out;
                rec.seq = outgoingActiveSeq_;
                rec.startUtc = outgoingStartUtc_;
                rec.durationSec = -1;
                rec.deviceName = currentOutgoingTargetName();
                rec.deviceId = currentOutgoingTargetId();
                rec.auth = pendingPassword_.isEmpty() && lastPassword_.isEmpty() ? QStringLiteral("trusted-device")
                                                                                  : QStringLiteral("password");
                rec.mfa = lastCode_.isEmpty() ? QStringLiteral("none") : QStringLiteral("totp");
                rec.result = HistoryResult::Accepted;
                upsertHistoryRecord(outgoingHistory_, rec);
                saveHistoryTsv(outgoingHistoryPath(), outgoingHistory_);
                rebuildHistoryView(false);
            }
            forgetCredentials();
            if (isConnectionSheetVisible()) closeOverlay();
        } else {
            // 用户一按键、点鼠标，提到前台的准许就可能作废：第一帧以前每到一步都再给一次
            client_.allowForeground();
        }
        if (wasEnded) {
            updateProcesses();
            return;
        }
    } else if (message.topic == "error") {
        const int previousError = clientErrorCode_;
        clientErrorCode_ = message.value("error").toInt();
        clientError_ = message.value("text");
        clientErrorWait_ = clientErrorCode_ == kRateLimited ? retryWaitSeconds(message.value("wait"), clientError_) : 0;
        if (clientErrorCode_ == 37) {
            proxyDownAddr_ = message.value("proxy").trimmed();
            if (proxyDownAddr_.isEmpty()) proxyDownAddr_ = options_.proxyAddress.trimmed();
            proxyAuthFailed_ = false;
            updateProxyUiState();
        } else if (clientErrorCode_ == 38) {
            proxyAuthFailed_ = true;
            proxyDownAddr_.clear();
            updateProxyUiState();
        }
        if (clientErrorCode_ == kSessionEnded || previousError == kSessionEnded) {
            updateProcesses();
            return;
        }
    } else if (message.topic == "remembered") {
        this->message(message.value("remembered") == "1" ? tr("对方已信任这台设备，下次连接不用密码")
                                                         : tr("对方已信任这台设备，但密钥没能存下来，下次连接还要密码"));
    } else if (message.topic == "stats") {
        // 每秒的统计在会话窗口里看，主窗口只跟着它报的线路
        clientPath_ = message.value("path");
        if (message.value("ws") == QLatin1String("1") || clientPath_ == QLatin1String("ws")) clientWs_ = true;
    } else if (message.topic == "path-hint") {
        // 这次走中转、没打通直连，对方说它开端口映射也许能直连（#13e）：会话窗口里提示过一次，状态栏跟着中转那一行说
        clientPortMapHint_ = message.value("portmap") == QLatin1String("1");
    } else if (message.topic == "tls-fallback") {
        if (message.value("used") == QLatin1String("1")) {
            this->message(tr("证书校验未通过，本次连接已按设置回退"));
        }
    } else if (message.topic == "fwd" && message.value("ok") == "0") {
        // 本机的转发入口没开起来（端口多半被别的程序占着）：画面照常，只是这次会话不转发
        activeClientForwardPorts_.clear();
        revalidateClientForwarding(false);
        const int port = message.value("port").toInt();
        this->message(port > 0 ? tr("本机转发端口 %1 已被占用，本次会话未开启端口转发").arg(port)
                               : tr("本机端口转发启动失败，本次会话未开启端口转发"));
    } else if (message.topic == "open") {
        handleOpenPageRequest(message.value("page"));
        return;
    } else if (message.topic == "pref") {
        handleClientPrefMessage(message, activePeerKey_);
        return;
    } else if (message.topic == "wol-info") {
        if (!activePeerKey_.isEmpty()) {
            const bool wakeAllowed = message.value("wake") == QLatin1String("1");
            const QString mac = message.value("mac");
            const QString ip = message.value("ip").trimmed();
            const QString prefix = message.value("prefix").trimmed();
            const QString sub = (!ip.isEmpty() && !prefix.isEmpty()) ? (ip + u'/' + prefix) : message.value("bcast");
            if (deviceBook_.updateWakeInfo(activePeerKey_, wakeAllowed, mac, sub)) {
                deviceBook_.save(settings_);
                refreshDeviceViews();
            }
        }
        return;
    } else if (handleClientSwitchMessage(&client_, message)) {
        return;
    }
    showStatus();
}

void MainWindow::handleOpenPageRequest(const QString &page) {
    if (page == QLatin1String("shortcuts")) {
        restoreFromTray();
        openBasicSection(BasicSection::Shortcuts);
        raise();
        activateWindow();
    } else if (page == QLatin1String("home")) {
        restoreFromTray();
        showPage(kHomePage);
        raise();
        activateWindow();
        if (address_) address_->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::handleClientPrefMessage(const CoreMessage &message, const QString &peerKey) {
    // 仅保存客户端输入偏好到配置，不调用 syncHostSettings()，避免误重启或误提示重装系统服务
    if (message.values.contains("grab_keys")) {
        const QString mode = message.value("grab_keys");
        if (mode == QLatin1String("always")) options_.grabKeys = 1;
        else if (mode == QLatin1String("off")) options_.grabKeys = 2;
        else if (mode == QLatin1String("fullscreen")) options_.grabKeys = 0;
        options_.save(settings_);
        updateLanDiscoveryState();
    }
    if (message.values.contains("swap_ctrl_cmd") && !peerKey.isEmpty()) {
        const QString val = message.value("swap_ctrl_cmd");
        if (val == QLatin1String("on") || val == QLatin1String("off")) {
            options_.setSwapCtrlCmdForPeer(peerKey, val == QLatin1String("on"));
            options_.save(settings_);
            updateLanDiscoveryState();
        }
    }
    if (message.values.contains("kbd_mode")) {
        const QString mode = message.value("kbd_mode");
        if (mode == QLatin1String("key")) {
            options_.kbdMode = 0;
            options_.localIme = false;
        } else if (mode == QLatin1String("char")) {
            options_.kbdMode = 1;
            options_.localIme = true;
        }
        options_.save(settings_);
        updateLanDiscoveryState();
    }
    if (message.values.contains("local_ime")) {
        const QString val = message.value("local_ime");
        if (val == QLatin1String("1") || val == QLatin1String("true") || val == QLatin1String("on")) {
            options_.localIme = true;
            options_.kbdMode = 1;
        } else if (val == QLatin1String("0") || val == QLatin1String("false") || val == QLatin1String("off")) {
            options_.localIme = false;
            options_.kbdMode = 0;
        }
        options_.save(settings_);
        updateLanDiscoveryState();
    }
}

bool MainWindow::handleClientSwitchMessage(CoreProcess *sourceClient, const CoreMessage &message) {
    if (message.topic == "switch-prepare") {
        static const QRegularExpression kHex32(QStringLiteral("\\A[0-9A-Fa-f]{32}\\z"));
        static const QRegularExpression kHex64(QStringLiteral("\\A[0-9A-Fa-f]{64}\\z"));
        const QString id = message.value("id");
        const QString key = message.value("key");
        if (!kHex32.match(id).hasMatch()) return true;
        const bool serviceStarting = host_.attached() && serviceAgent_ == QLatin1String("0");
        if (kHex64.match(key).hasMatch() && host_.busy() && !serviceStarting && hostAccepting_) {
            QByteArray safeName;
            constexpr int kMaxSwitchGrantNameBytes = 128;
            for (const char32_t cp : message.value("name").toUcs4()) {
                QByteArray token;
                if (cp == U'\t' || cp == U' ') {
                    token = QByteArrayLiteral("\\s");
                } else if (cp < 0x20 || cp == 0x7F) {
                    continue;
                } else if (cp == U'\\') {
                    token = QByteArrayLiteral("\\\\");
                } else if (cp < 0x7F) {
                    token = QByteArray(1, static_cast<char>(cp));
                } else {
                    const QByteArray utf8 = QString::fromUcs4(&cp, 1).toUtf8();
                    static constexpr char kHexDigits[] = "0123456789ABCDEF";
                    for (const char ch : utf8) {
                        const auto ub = static_cast<unsigned char>(ch);
                        token.append('%');
                        token.append(kHexDigits[(ub >> 4U) & 0xFU]);
                        token.append(kHexDigits[ub & 0xFU]);
                    }
                }
                if (safeName.size() + token.size() > kMaxSwitchGrantNameBytes) break;
                safeName.append(token);
            }
            if (safeName.isEmpty()) safeName = QByteArrayLiteral("Peer");
            pendingSwitchId_ = id;
            pendingSwitchClient_ = sourceClient;
            switchPrepared_ = false;
            host_.send(QStringLiteral("switch-grant %1 %2 %3").arg(id, key, QString::fromLatin1(safeName)));
        } else {
            if (pendingSwitchId_ == id && pendingSwitchClient_ == sourceClient) {
                pendingSwitchId_.clear();
                pendingSwitchClient_.clear();
                switchPrepared_ = false;
            }
            if (sourceClient && sourceClient->busy()) {
                sourceClient->send(QStringLiteral("switch-prepared %1 0").arg(id));
            }
        }
        return true;
    } else if (message.topic == "switch-commit") {
        static const QRegularExpression kHex32(QStringLiteral("\\A[0-9A-Fa-f]{32}\\z"));
        const QString id = message.value("id");
        const bool serviceStarting = host_.attached() && serviceAgent_ == QLatin1String("0");
        if (kHex32.match(id).hasMatch() && id == pendingSwitchId_ && pendingSwitchClient_ == sourceClient &&
            switchPrepared_ && host_.busy() && !serviceStarting) {
            pendingSwitchId_.clear();
            pendingSwitchClient_.clear();
            switchPrepared_ = false;
            host_.send(QStringLiteral("switch-commit ") + id);
        }
        return true;
    } else if (message.topic == "switch-cancel") {
        static const QRegularExpression kHex32(QStringLiteral("\\A[0-9A-Fa-f]{32}\\z"));
        const QString id = message.value("id");
        if (kHex32.match(id).hasMatch() && id == pendingSwitchId_ && pendingSwitchClient_ == sourceClient) {
            pendingSwitchId_.clear();
            pendingSwitchClient_.clear();
            switchPrepared_ = false;
            const bool serviceStarting = host_.attached() && serviceAgent_ == QLatin1String("0");
            if (host_.busy() && !serviceStarting) {
                host_.send(QStringLiteral("switch-revoke ") + id);
            }
        }
        return true;
    }
    return false;
}

void MainWindow::extraClientMessage(ClientSlot *slot, const CoreMessage &message) {
    if (!slot || slot->userCancelled) return;
    if (message.topic == "session-target") {
        registerSessionTarget(slot->process, message.value("key"));
        return;
    }
    if (message.topic == "phase") {
        slot->phase = message.value("phase");
        slot->path = message.value("path");
        slot->ws = (message.value("ws") == QLatin1String("1") || slot->path == QLatin1String("ws"));
        slot->error.clear();
        slot->errorCode = 0;
        if (std::exchange(slot->numberTrial, false) && !slot->address.isEmpty()) {
            deviceBook_.rememberConnect(slot->address, options_.port);
            deviceBook_.save(settings_);
            refreshDeviceViews();
        }
        if (!modalOverlay_->isHidden() && connectingSlot_ == slot) showConnectingPhase();
        if (slot->phase == QLatin1String("stream")) {
            slot->streamed = true;
            if (!slot->peerKey.isEmpty() &&
                deviceBook_.updateOnlineState(slot->peerKey, true, QString(), QDateTime::currentSecsSinceEpoch())) {
                lastSeenSaveDirty_ = true;
                persistLastSeenIfNeeded(true);
            }
            if (!slot->outgoingRecorded) {
                slot->outgoingRecorded = true;
                slot->outgoingSeq = nextOutgoingSeq_++;
                slot->outgoingStartUtc = QDateTime::currentSecsSinceEpoch();
                ConnectionRecord rec;
                rec.direction = HistoryDirection::Out;
                rec.seq = slot->outgoingSeq;
                rec.startUtc = slot->outgoingStartUtc;
                rec.durationSec = -1;
                const DeviceRecord *bookRec = deviceBook_.findByKey(canonicalTargetKey(slot->address));
                const QString alias = bookRec ? bookRec->displayName() : QString();
                const QString fallbackId = !slot->number.isEmpty() ? groupDigits(slot->number) : slot->address;
                rec.deviceName = !alias.isEmpty() ? alias : fallbackId;
                rec.deviceId = fallbackId;
                rec.auth = slot->password.isEmpty() ? QStringLiteral("trusted-device") : QStringLiteral("password");
                rec.mfa = slot->lastCode.isEmpty() ? QStringLiteral("none") : QStringLiteral("totp");
                rec.result = HistoryResult::Accepted;
                upsertHistoryRecord(outgoingHistory_, rec);
                saveHistoryTsv(outgoingHistoryPath(), outgoingHistory_);
                rebuildHistoryView(false);
            }
            if (!slot->rememberKey.isEmpty() && !slot->password.isEmpty() && credentialVault_) {
                credentialVault_->setFixedPassword(slot->rememberKey, slot->password.toUtf8(), false);
            }
            slot->rememberKey.clear();
            wipe(slot->password);
            wipe(slot->lastCode);
            if (connectingSlot_ == slot) {
                connectingSlot_ = nullptr;
                if (isConnectionSheetVisible()) closeOverlay();
            }
            updateConnectState();
        } else if (slot->process) {
            slot->process->allowForeground();
        }
    } else if (message.topic == "error") {
        slot->errorCode = message.value("error").toInt();
        slot->error = message.value("text");
        if (slot->errorCode == 37) {
            proxyDownAddr_ = message.value("proxy").trimmed();
            if (proxyDownAddr_.isEmpty()) proxyDownAddr_ = options_.proxyAddress.trimmed();
            proxyAuthFailed_ = false;
            updateProxyUiState();
        } else if (slot->errorCode == 38) {
            proxyAuthFailed_ = true;
            proxyDownAddr_.clear();
            updateProxyUiState();
        }
    } else if (message.topic == "remembered") {
        this->message(message.value("remembered") == "1" ? tr("对方已信任这台设备，下次连接不用密码")
                                                         : tr("对方已信任这台设备，但密钥没能存下来，下次连接还要密码"));
    } else if (message.topic == "stats") {
        slot->path = message.value("path");
        if (message.value("ws") == QLatin1String("1") || slot->path == QLatin1String("ws")) slot->ws = true;
    } else if (message.topic == "tls-fallback") {
        if (message.value("used") == QLatin1String("1")) {
            this->message(tr("证书校验未通过，本次连接已按设置回退"));
        }
    } else if (message.topic == "open") {
        handleOpenPageRequest(message.value("page"));
    } else if (message.topic == "pref") {
        handleClientPrefMessage(message, slot->peerKey);
    } else if (message.topic == "wol-info") {
        if (!slot->peerKey.isEmpty()) {
            const bool wakeAllowed = message.value("wake") == QLatin1String("1");
            const QString mac = message.value("mac");
            const QString ip = message.value("ip").trimmed();
            const QString prefix = message.value("prefix").trimmed();
            const QString sub = (!ip.isEmpty() && !prefix.isEmpty()) ? (ip + u'/' + prefix) : message.value("bcast");
            if (deviceBook_.updateWakeInfo(slot->peerKey, wakeAllowed, mac, sub)) {
                deviceBook_.save(settings_);
                refreshDeviceViews();
            }
        }
    } else {
        handleClientSwitchMessage(slot->process, message);
    }
}

void MainWindow::hostMessage(const CoreMessage &message) {
    if (message.topic == "phase") {
        const bool wasStream = hostPhase_ == QLatin1String("stream");
        // 上一条 phase 本界面没看到（刚接上服务，这一条是服务补发的最近一条）：peer 可能是开流时的旧地址，后来换过线路
        const bool live = !hostPhase_.isEmpty();
        hostPhase_ = message.value("phase");
        if (!wasStream && hostPhase_ == QLatin1String("stream")) {
            hostSessionClock_.restart();
        } else if (hostPhase_ != QLatin1String("stream")) {
            hostSessionClock_.invalidate();
            hostSessionType_.clear();
            hostPaused_ = false;
            hostDurationSec_ = 0;
            hostPath_.clear();
        }
        if (hostPhase_ == QLatin1String("stream")) {
            hostSessionType_ = message.value("type");
            // peer 是这一刻线路上的地址。会话中途重发的（权限多了、信任了这台设备）：线路已经知道；本界面看着开流的：
            // 等之后头一条 stats（通常同一拍到，上一场会话的 stats 不到 1 s 前时最多晚 1 s）；中途接上的：线路是空的，只写「直连」
            hostPeerDirect_ = hostPath_ == QLatin1String("direct");
            hostPeerAwaitPath_ = live && hostPath_.isEmpty();
        }
        hostPeer_ = message.value("peer");
        hostPeerName_ = message.value("name");
        hostPerms_ = permissions(message.value("perms"));
        const QString granted = message.value("granted");
        hostGranted_ = granted.isEmpty() ? hostPerms_ : permissions(granted);
        // 信任入口只给带着设备号的：确认以后要把这一台的设备号带回去（trust 设备号）。trust=1 却不带 dev 的是旧版主机，
        // 它不认带设备号的 trust，不给入口
        hostTrustDevice_ = message.value("trust") == "1" ? message.value("dev") : QString();
        listSessionPermissions();
        if (!host_.attached() && hostPhase_ == QLatin1String("listening") && !hostWhitelistSynced_ &&
            (options_.whitelistOn || !options_.whitelist.isEmpty())) {
            hostWhitelistSynced_ = true;
            syncWhitelistToHost();
        }
        if ((hostPhase_ == QLatin1String("listening") || hostPhase_ == QLatin1String("stream")) && !hostHistorySynced_ &&
            (!host_.attached() || isHistorySectionVisible())) {
            hostHistorySynced_ = true;
            requestIncomingHistory(0);
        }
        if (hostPhase_ != QLatin1String("stream") && hostPhase_ != QLatin1String("negotiate")) {
            checkDeferredUpdateOnSessionEnd();
        }
        if (!hostAcceptSupported_ && !hostAcceptCapabilityTimedOut_ && !acceptProbeTimer_.isActive() &&
            !(host_.attached() && serviceAgent_ == QLatin1String("0")) &&
            (hostPhase_ == QLatin1String("listening") || hostPhase_ == QLatin1String("negotiate") ||
             hostPhase_ == QLatin1String("stream"))) {
            acceptProbeTimer_.start();
        }
    } else if (message.topic == "accept") {
        acceptReported(message);
    } else if (message.topic == "fixed") {
        fixedReported(message);
    } else if (message.topic == "temp") {
        tempReported(message);
    } else if (message.topic == "lock_on_end") {
        lockOnEndReported(message);
    } else if (message.topic == "wol-host") {
        wolHostReported(message);
    } else if (message.topic == "portmap") {
        portMapReported(message);
    } else if (message.topic == "punch") {
        // 有人经中转连进来、没打通直连，本机在 NAT 后面、端口映射关着：没问过、没开着就在主页问一次
        if (message.value("ok") == QLatin1String("0") && message.value("portmap") == QLatin1String("off") && portMapAsk_ &&
            !options_.portMapAsked && !options_.portMap)
            portMapAsk_->show();
    } else if (message.topic == "server-key") {
        serverKeyWrong_ = (message.value("ok") == QLatin1String("0"));
        updateServerKeyState();
    } else if (message.topic == "proxy") {
        if (message.value("ok") == QLatin1String("1")) {
            proxyDownAddr_.clear();
            proxyAuthFailed_ = false;
        } else if (message.value("ok") == QLatin1String("0")) {
            const QString reason = message.value("reason");
            if (reason == QLatin1String("down")) {
                proxyDownAddr_ = message.value("addr").trimmed();
                if (proxyDownAddr_.isEmpty()) proxyDownAddr_ = options_.proxyAddress.trimmed();
                proxyAuthFailed_ = false;
            } else if (reason == QLatin1String("auth")) {
                proxyAuthFailed_ = true;
                proxyDownAddr_.clear();
            }
        }
        updateProxyUiState();
    } else if (message.topic == "whitelist-item") {
        if (whitelistQueryPending_) {
            whitelistQueried_.append(message.value("rule"));
        }
    } else if (message.topic == "whitelist" && message.action == QLatin1String("add")) {
        if (whitelistAddsPending_ > 0) {
            if (message.value("ok") == "0") {
                whitelistAddFailed_ = true;
            }
            if (--whitelistAddsPending_ == 0) {
                finishWhitelistSync();
            }
        }
    } else if (message.topic == "whitelist") {
        const bool fromQuery = std::exchange(whitelistQueryPending_, false);
        const QStringList queried = std::exchange(whitelistQueried_, {});
        if (fromQuery) {
            if (message.value("ok") != "0") {
                applyQueriedWhitelist(message.value("on") == "1", queried);
            }
        } else if (message.value("ok") == "0") {
            this->message(tr("访问白名单没能保存"));
        }
    } else if (message.topic == "history") {
        if (historyQueryPending_) {
            ConnectionRecord rec;
            if (parseHistoryRecord(message, rec)) {
                incomingHistoryBatch_.append(rec);
            }
        }
    } else if (message.topic == "history-end") {
        if (std::exchange(historyQueryPending_, false)) {
            const qsizetype batchSize = incomingHistoryBatch_.size();
            const qsizetype prevSize = incomingHistory_.size();
            if (historyQueryOffset_ == 0) {
                incomingHistory_ = std::exchange(incomingHistoryBatch_, {});
            } else {
                for (const ConnectionRecord &rec : std::as_const(incomingHistoryBatch_)) {
                    upsertHistoryRecord(incomingHistory_, rec);
                }
                incomingHistoryBatch_.clear();
            }
            const int total = message.value("total").toInt();
            const int nextOffset = historyQueryOffset_ + int(batchSize);
            if (batchSize > 0 && (historyQueryOffset_ == 0 || incomingHistory_.size() > prevSize) &&
                nextOffset < total && incomingHistory_.size() < kMaxHistoryEntries) {
                requestIncomingHistory(nextOffset);
            } else {
                rebuildHistoryView(true);
            }
        }
    } else if (message.topic == "history-ev") {
        ConnectionRecord rec;
        if (parseHistoryRecord(message, rec)) {
            upsertHistoryRecord(incomingHistory_, rec);
            rebuildHistoryView(false);
        }
    } else if (message.topic == "history-cleared") {
        if (message.value("ok") == "1") {
            incomingHistory_.clear();
            incomingHistoryBatch_.clear();
            rebuildHistoryView(true);
        } else {
            this->message(tr("连接记录没有清空"));
        }
    } else if (message.topic == "trusted") {
        showTrusted(message);
    } else if (message.topic == "perm-saved") {
        if (pages_->currentIndex() == kDevicesPage) {
            refreshPaired();
        }
    } else if (message.topic == "device") {
        pairedListing_.append(message);
    } else if (message.topic == "devices") {
        pairedLoading_ = false;
        if (devicesView_) {
            devicesView_->setLoading(false);
            devicesView_->setEnabled(true);
        }
        showPaired(std::exchange(pairedListing_, {}));
    } else if (message.topic == "revoked") {
        if (revokeGuard_) {
            revokeGuard_->onHostRevokedReply(message.value("id"), message.value("ok") == "1", message.value("error"));
        }
    } else if (message.topic == "device-perm" || message.topic == "device-trust") {
        pairedChanged(message);
    } else if (message.topic == "totp-reset") {
        if (message.value("ok") == "0") {
            this->message(tr("已换用新密钥，但旧设备的免二次验证标记没能写盘"));
        } else if (pages_->currentIndex() == kDevicesPage &&
                   (QFileInfo(coreProgram(true)).isExecutable() || host_.attached())) {
            refreshPaired();
        }
    } else if (message.topic == "stats") {
        const QStringList nextPerms = permissions(message.value("perms"));
        hostPerms_ = nextPerms;
        bool grantedChanged = false;
        for (const QString &perm : nextPerms) {
            if (!hostGranted_.contains(perm)) {
                hostGranted_.append(perm);
                grantedChanged = true;
            }
        }
        if (message.values.contains("paused")) {
            hostPaused_ = message.value("paused") == QLatin1String("1");
        }
        if (message.values.contains("dur")) {
            hostDurationSec_ = message.value("dur").toULongLong();
        }
        const QString path = message.value("path");
        if (!path.isEmpty()) {
            // 手里的 peer 是不是直连时拿到的：phase 之后头一条定；之后离开直连就作废——退回中转是嫌直连慢或换了网，
            // 再打通的可能是新地址，引擎不为它重发 phase
            const bool first = std::exchange(hostPeerAwaitPath_, false);
            hostPeerDirect_ = path == QLatin1String("direct") && (first || hostPeerDirect_);
            hostPath_ = path;
        }
        if (grantedChanged) {
            listSessionPermissions();
        }
    } else if (message.topic == "session-perm") {
        const QStringList nextPerms = permissions(message.value("perms"));
        hostPerms_ = nextPerms;
        bool grantedChanged = false;
        for (const QString &perm : nextPerms) {
            if (!hostGranted_.contains(perm)) {
                hostGranted_.append(perm);
                grantedChanged = true;
            }
        }
        if (grantedChanged) {
            listSessionPermissions();
        }
    } else if (message.topic == "hotkeys") {
        const QStringList busy = message.value("busy").split(',', Qt::SkipEmptyParts);
        hostBusyKeys_ = QSet<QString>(busy.cbegin(), busy.cend());
        refreshShortcutsUi();
    } else if (message.topic == "pair") {
        showPairing(message);
    } else if (message.topic == "incoming") {
        // C1-01 引擎原生弹窗接管来访询问期间的状态行；DS-28 未在主窗口卡片定义独立来访提示，仅识别忽略
    } else if (message.topic == "reconfirm") {
        // C2-02 引擎原生窗口接管临时密码定时再确认；界面不自创额外弹窗
    } else if (message.topic == "switch-prepared") {
        static const QRegularExpression kHex32(QStringLiteral("\\A[0-9A-Fa-f]{32}\\z"));
        const QString id = message.value("id");
        if (kHex32.match(id).hasMatch() && pendingSwitchClient_ && pendingSwitchClient_->busy() &&
            id == pendingSwitchId_) {
            const bool ok = message.value("ok") == QLatin1String("1");
            if (ok) {
                switchPrepared_ = true;
            } else {
                pendingSwitchId_.clear();
                pendingSwitchClient_.clear();
                switchPrepared_ = false;
            }
            pendingSwitchClient_->send(
                QStringLiteral("switch-prepared %1 %2").arg(id, ok ? QStringLiteral("1") : QStringLiteral("0")));
        }
    } else if (message.topic == "number") {
        hostNumber_ = message.value("id");
        if (accountPage_) accountPage_->setCurrentDeviceCode(hostNumber_);
        lanDiscovery_.setLocalIdentity(hostNumber_, options_.port);
        if (!hostAcceptSupported_ && !hostAcceptCapabilityTimedOut_ && !acceptProbeTimer_.isActive() &&
            !(host_.attached() && serviceAgent_ == QLatin1String("0"))) {
            acceptProbeTimer_.start();
        }
        const QString online = message.value("online");
        const bool offline = online == "0";
        if (offline && hostOnline_ != false) {
            this->message(tr("没连上信令服务器，别人暂时用不了本机的设备代码"));
        }
        // 没带 online= 的是刚起来、换了号码，还在登记
        hostOnline_ = online == "1" ? std::optional(true) : offline ? std::optional(false) : std::nullopt;
        showLocal();
    } else if (message.topic == "password") {
        // 临时密码关着时主机报的 code 是空的：主页收起密码，复制只给号码
        hostPassword_ = message.value("code");
        showLocal();
    } else if (message.topic == "service") {
        // 服务换了代理（退出、重拉、换会话）：上一个代理报的会话状态作废，号码、密码、两种密码的设置等新代理再报
        serviceAgent_ = message.value("agent");
        clearHostSession();
        resetAcceptCapability();
        hostNumber_.clear();
        if (accountPage_) accountPage_->setCurrentDeviceCode(hostNumber_);
        lanDiscovery_.setLocalIdentity(hostNumber_, options_.port);
        hostPassword_.clear();
        hostOnline_.reset();
        hostFixed_.reset();
        hostTempOn_.reset();
        hostTempLen_ = 8;
        showLocal();
        showFixed();
        showTemp();
        if (pairingSheet_ && !pairingSheet_->isHidden() && pairingDialog_) {
            pairingDialog_->setHostAvailability(QFileInfo(coreProgram(true)).isExecutable(), host_.attached(),
                                                !serviceAgent_.isEmpty() && serviceAgent_ != QLatin1String("0"));
        }
        // 设备页开着：新代理起来了就按它的设备表重画；安全设置开着就查询服务生效的访问白名单
        if (serviceAgent_ != "0") {
            if (!hostAcceptSupported_ && !hostAcceptCapabilityTimedOut_ && !acceptProbeTimer_.isActive()) {
                acceptProbeTimer_.start();
            }
            if (pages_->currentIndex() == kDevicesPage) {
                refreshPaired();
            }
            if (isSecuritySectionVisible()) {
                queryHostWhitelist();
            }
            if (isHistorySectionVisible()) {
                requestIncomingHistory(0);
            }
            syncHotkeysToHost();
        }
    } else if (message.topic == "source") {
        const QString kind = message.value("kind");
        const QString drv = message.value("drv");
        if (drv == QLatin1String("missing")) {
            screenSourceState_ = ScreenSourceState::NeedDriver;
        } else if (drv == QLatin1String("admin")) {
            screenSourceState_ = ScreenSourceState::NeedAdmin;
        } else if (drv == QLatin1String("reboot")) {
            screenSourceState_ = ScreenSourceState::NeedReboot;
        } else if (drv == QLatin1String("wait")) {
            screenSourceState_ = ScreenSourceState::Waiting;
        } else if (kind == QLatin1String("virtual")) {
            screenSourceState_ = ScreenSourceState::Virtual;
        } else if (kind == QLatin1String("offline")) {
            screenSourceState_ = ScreenSourceState::Offline;
        } else {
            screenSourceState_ = ScreenSourceState::Real;
        }
        updateScreenSourceUi();
    } else if (message.topic == "need" && message.value("admin") == "vdisplay") {
        // 驱动在，是主机没有管理员权限：再装一遍也没用，只说明原因
        screenSourceState_ = ScreenSourceState::NeedAdmin;
        updateScreenSourceUi();
        this->message(tr("虚拟屏要以管理员身份运行 AshDesk 才能使用"));
    } else if (message.topic == "need" && message.value("reboot") == "vdisplay") {
        // 驱动装了但设备没启动（更新驱动包后待重启、被禁用）：不是没装，别弹重装，只说明原因
        screenSourceState_ = ScreenSourceState::NeedReboot;
        updateScreenSourceUi();
        this->message(tr("虚拟屏驱动已安装，但设备还没启动（可能需要重启电脑）。启动后会自动用上，不用重新安装"));
    } else if (message.topic == "need" && message.value("screen") == "1") {
        // 主机随后就退出：不说的话主页上只是没有号码，看不出为什么
        screenSourceState_ = ScreenSourceState::Offline;
        updateScreenSourceUi();
        this->message(tr("这个会话里采不到屏幕，本机没有上线。远程桌面会话里会这样；主机由系统服务运行时不受影响"));
    } else if (message.topic == "need") {
        // 对话框自己转事件循环，不能在核心的状态信号里直接开
        const QString driver = message.value("driver");
        if (driver == QLatin1String("vdisplay")) {
            screenSourceState_ = ScreenSourceState::NeedDriver;
            updateScreenSourceUi();
        }
        QTimer::singleShot(0, this, [this, driver] { offerDriver(driver); });
    }
    showStatus();
}

// 核心报 "need driver=X"：功能真用到了驱动 X 而它没装（借鉴设计 §4.9：用到时再装），问用户要不要现在装。
// 同一次主机运行里每个驱动只问一次。这次界面运行里已经装成功过的不再问：主机还报缺它，
// 是装了也用不上（虚拟屏的控制接口只许管理员打开；包里没有这个驱动时安装脚本只警告、照样返回 0），再装一遍也没用
void MainWindow::offerDriver(const QString &driver) {
    QString question = driver == "vdisplay" ? tr("虚拟屏驱动还没有安装，现在安装？")
                       : driver == "vaudio" ? tr("虚拟声卡驱动还没有安装，放不出对方的麦克风。现在安装？")
                                            : QString();
    if (question.isEmpty() || offeredDrivers_.contains(driver)) return;
    if (!driverCertificate(installDirectory(), driver).isEmpty()) {
        question += tr("驱动是开发版自签的，安装时会把它的签名证书加进本机信任的证书。");
    }
    offeredDrivers_ << driver;
    if (installedDrivers_.contains(driver)) message(tr("驱动已经装过，主机仍然用不了它，原因写在主机日志里（高级设置 → 诊断 → 打包诊断）"));
    else if (confirm(this, tr("安装驱动"), question, tr("安装"))) installDriver(driver);
}

void MainWindow::installDriver(const QString &driver) {
    const QString directory = installDirectory();
    if (directory.isEmpty()) {
        message(tr("没有找到安装脚本。请在管理员 PowerShell 里运行安装包中的 %1").arg(QStringLiteral("install.ps1 -Drivers ") + driver));
        return;
    }
    const bool started = runElevated(driverInstallCommand(directory, driver), this,
                                     [this, driver](int code) { driverInstalled(driver, code); });
    if (started && driver == QLatin1String("vdisplay")) {
        screenSourceState_ = ScreenSourceState::Installing;
        updateScreenSourceUi();
    }
    message(started ? tr("正在安装驱动…") : tr("驱动安装没有启动"));
}

void MainWindow::driverInstalled(const QString &driver, int code) {
    if (code != 0) {
        if (driver == QLatin1String("vdisplay")) {
            lastDriverFailCode_ = code;
            lastDriverFailTime_ = QDateTime::currentDateTime();
            screenSourceState_ = ScreenSourceState::InstallFailed;
            updateScreenSourceUi();
        }
        message(tr("驱动安装失败（退出码 %1）。在管理员 PowerShell 里运行安装目录的 %2 可以看到原因")
                    .arg(code)
                    .arg(QStringLiteral("install.ps1 -Drivers ") + driver));
        return;
    }
    installedDrivers_ << driver;
    // 虚拟屏：主机就是因为缺它才退出的，照原样再启动一次；虚拟声卡要到主机下次启动才用得上
    // 服务的主机：没有亮着的屏时每次开流都会去插，下一次连进来就用上了
    if (driver == "vdisplay") {
        screenSourceState_ = ScreenSourceState::InstallReady;
        updateScreenSourceUi();
        if (!host_.busy()) {
            startHost(hostPairing_);
        } else {
            message(tr("驱动已安装，下次有人连进来时用虚拟屏"));
        }
    } else {
        message(tr("驱动已安装，下次启动主机时生效"));
    }
}

QString MainWindow::serviceDataDirectory() const {
    QString pd = qEnvironmentVariable("ASHDESK_PROGRAMDATA");
    if (pd.isEmpty()) pd = qEnvironmentVariable("ProgramData");
    return pd.isEmpty() ? QString() : QDir(pd).filePath(QStringLiteral("AshDesk"));
}

void MainWindow::stageServiceSecretsForElevation() const {
    if (dataDirectory_.isEmpty()) return;
    static constexpr std::array<const char *, 10> kUserSecretFiles = {
        "psk.dpapi", "totp.dpapi", "proxy.dpapi", "devices.dpapi", "password.dpapi",
        "wol.key", "known_peers.dpapi", "seen_tokens.dpapi", "number.txt.key", "number.txt.pw",
    };
    const QDir dir(dataDirectory_);
    const bool hasAnySecret = std::any_of(kUserSecretFiles.begin(), kUserSecretFiles.end(), [&](const char *name) {
        return QFileInfo::exists(dir.filePath(QString::fromLatin1(name)));
    });
    if (!hasAnySecret) return;

    QString hostProg = coreProgram(true);
    if (!QFileInfo(hostProg).isExecutable()) {
        const QString installDir = effectiveInstallDirectory();
        if (!installDir.isEmpty()) {
            QString binName = QStringLiteral("bin/adrd_host");
#ifdef Q_OS_WIN
            binName += QLatin1String(".exe");
#endif
            hostProg = QDir(installDir).filePath(binName);
        }
    }
    if (!QFileInfo(hostProg).isExecutable()) return;

    QProcess stageProc;
    stageProc.start(hostProg, {QStringLiteral("--stage-service-secrets"),
                               QStringLiteral("--from-dir"),
                               QDir::toNativeSeparators(dataDirectory_),
                               QStringLiteral("--stage-dir"),
                               QDir::toNativeSeparators(dir.filePath(QStringLiteral(".svc_stage")))});
    stageProc.waitForFinished(5000);
}

void MainWindow::cleanStagedServiceSecrets() const {
    if (dataDirectory_.isEmpty()) return;
    QDir stageDir(QDir(dataDirectory_).filePath(QStringLiteral(".svc_stage")));
    if (stageDir.exists()) stageDir.removeRecursively();
}

bool MainWindow::syncServiceSecretsIfInstalled() {
    if (!inspectCurrentService().installed) return false;
    const QString installDir = effectiveInstallDirectory();
    const QString svcDir = serviceDataDirectory();
    if (installDir.isEmpty() || svcDir.isEmpty() || dataDirectory_.isEmpty()) return false;
    stageServiceSecretsForElevation();
    ElevatedCommand cmd;
    cmd.program = QDir::toNativeSeparators(QDir(installDir).filePath(QStringLiteral("bin/adrd_host.exe")));
    cmd.parameters = QStringLiteral("--migrate-service-secrets --from-dir %1 --data-dir %2")
                         .arg(quotedArgument(QDir::toNativeSeparators(dataDirectory_)),
                              quotedArgument(QDir::toNativeSeparators(QDir(svcDir).filePath(QStringLiteral("secrets")))));
    const QPointer<MainWindow> self(this);
    auto onDone = [self](int code) {
        if (self) {
            self->cleanStagedServiceSecrets();
            if (code != 0) {
                self->message(tr("系统服务未同步新凭据；如需立即生效，请在系统服务页面重新安装。"));
            }
        }
    };
#ifdef ASHDESK_BUILD_TESTS
    if (serviceSecretsSyncRunner_) {
        const bool started = serviceSecretsSyncRunner_(cmd, std::move(onDone));
        if (!started) {
            cleanStagedServiceSecrets();
            message(tr("系统服务未同步新凭据；如需立即生效，请在系统服务页面重新安装。"));
        }
        return started;
    }
    if (serviceInspector_) {
        cleanStagedServiceSecrets();
        return true;
    }
#endif
    const bool started = runElevated(cmd, this, std::move(onDone));
    if (!started) {
        cleanStagedServiceSecrets();
        message(tr("系统服务未同步新凭据；如需立即生效，请在系统服务页面重新安装。"));
    }
    return started;
}

void MainWindow::offerService() {
    const QString directory = effectiveInstallDirectory();
    if (settings_.value("service/offered", false).toBool() || directory.isEmpty() || isPortableBundleMode(directory) ||
        inspectCurrentService().installed) {
        return;
    }
    if (!serviceHostArguments(options_, serviceDataDirectory(), hostStore().storedKey)) {
        qDebug("offerService: skipped prompt because serviceHostArguments is unavailable for current environment");
        return;
    }
    settings_.setValue("service/offered", true);
    openServiceInstallSheet();
}

void MainWindow::openServiceInstallSheet() {
    QString body = tr("锁屏、登录界面、重启后没人登录时，别人都能连进来。需要管理员授权一次。");
    body += QStringLiteral(" ") + tr("还会把你账户里的共享密钥、二次验证密钥等凭据复制并迁移到仅系统服务与管理员可读的本机受控目录（原账户副本保留，取消或失败会回滚）。");
    if (host_.busy() && !host_.attached() && hostPhase_ == QLatin1String("stream")) {
        body += QStringLiteral(" ") + tr("安装会先结束当前的远程协助会话。");
    }
    serviceInstallBody_->setText(body);
    serviceInstallSheet_->setAccessibleName(tr("装成系统服务？"));
    showSheet(serviceInstallSheet_);
    cancelServiceInstall_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::installService() {
    const std::optional<QStringList> arguments =
        serviceHostArguments(options_, serviceDataDirectory(), hostStore().storedKey);
    if (!arguments) {
        serviceError_ = tr("找不到系统服务的数据目录，不能安装系统服务。");
        showService();
        return;
    }
    openServiceInstallSheet();
}

void MainWindow::performServiceInstall() {
    closeOverlay();
    const std::optional<QStringList> arguments =
        serviceHostArguments(options_, serviceDataDirectory(), hostStore().storedKey);
    if (!arguments) {
        serviceError_ = tr("找不到系统服务的数据目录，不能安装系统服务。");
        showService();
        return;
    }
    // 自己起的主机占着端口和号码：先停，hostFinished 里接着装
    if (host_.busy() && !host_.attached()) {
        serviceAfterStop_ = true;
        host_.stop();
        return;
    }
    launchServiceInstall();
}

void MainWindow::launchServiceInstall() {
    const std::optional<QStringList> arguments =
        serviceHostArguments(options_, serviceDataDirectory(), hostStore().storedKey);
    if (!arguments) {
        serviceError_ = tr("找不到系统服务的数据目录，不能安装系统服务。");
        showService();
        return;
    }
    serviceError_.clear();
    // 服务的主机读的是系统账户那份 portmap.opt。它一起来界面就可能接上（serviceTimer_），第一条报告会比安装进程退出还早：
    // 现在就记下“还没对上”，报上来不一样就按用户的选择补发。装不成时本机主机带 --port-map-init 起来、报回同一个值，自己清掉
    options_.portMapPending = true;
    options_.save(settings_);
    portMapResent_ = false;
    ElevatedCommand cmd = serviceInstallCommand(effectiveInstallDirectory(), *arguments);
    if (!dataDirectory_.isEmpty()) {
        stageServiceSecretsForElevation();
        cmd.parameters += QStringLiteral(" -MigrateSecretsFrom %1")
                              .arg(quotedArgument(QDir::toNativeSeparators(dataDirectory_)));
    }
    serviceBusy_ = runServiceElevated(cmd, true);
    message(serviceBusy_ ? tr("正在安装系统服务…") : tr("系统服务没有安装"));
    if (!serviceBusy_) {
        cleanStagedServiceSecrets();
        goOnline();
    }
    showService();
}

void MainWindow::uninstallService() {
    serviceUninstallSheet_->setAccessibleName(tr("卸载系统服务？"));
    showSheet(serviceUninstallSheet_);
    cancelServiceUninstall_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::performServiceUninstall() {
    closeOverlay();
    serviceError_.clear();
    onlineAfterService_ = false;
    serviceUninstalling_ = true;
    serviceBusy_ = runServiceElevated(serviceUninstallCommand(effectiveInstallDirectory(), serviceName_), false);
    if (!serviceBusy_) serviceUninstalling_ = false;
    message(serviceBusy_ ? tr("正在卸载系统服务…") : tr("系统服务没有卸载"));
    showService();
}

void MainWindow::serviceChanged(bool installing, int code) {
    serviceBusy_ = false;
    serviceUninstalling_ = false;
    if (installing) cleanStagedServiceSecrets();
    if (code != 0) {
        serviceError_ = (installing ? tr("系统服务安装失败（退出码 %1）。在管理员 PowerShell 里运行安装目录的 %2 可以看到原因。")
                                    : tr("系统服务卸载失败（退出码 %1）。在管理员 PowerShell 里运行安装目录的 %2 可以看到原因。"))
                            .arg(code)
                            .arg(installing ? QStringLiteral("install.ps1 -InPlace -Service") : QStringLiteral("bin\\adrd_svc.exe uninstall"));
        showService();
        message(serviceError_);
        if (installing && !closing_ && !exiting_) {
            goOnline();
        }
        return;
    }
    serviceError_.clear();
    showService();
    message(installing ? tr("已装成系统服务") : tr("系统服务已卸载"));
    // 装好：服务的主机起来以后 serviceTimer_ 接上它。卸掉：只断开服务管道（或停掉空闲的本机主机），不悄悄另拉一个本机 adrd_host
    if (installing) {
        if (!closing_ && !exiting_) attachHost();
    } else {
        onlineAfterService_ = false;
        if (host_.attached() || (host_.busy() && hostPhase_ != QLatin1String("stream"))) {
            host_.stop();
        }
    }
}

// 服务装在别的目录（以前的绿色包）：装的命令同一条，install.ps1 先卸掉旧的再照这一份装
void MainWindow::switchService(const QString &commandLine) {
    const std::optional<QStringList> arguments =
        serviceHostArguments(options_, serviceDataDirectory(), hostStore().storedKey);
    if (!arguments) {
        serviceError_ = tr("找不到系统服务的数据目录，不能安装系统服务。");
        showService();
        return;
    }
    const QString there = QDir::toNativeSeparators(serviceProgram(commandLine));
    QString body = tr("系统服务现在用的是另一份 AshDesk（%1）。需要管理员授权。").arg(there);
    body += QStringLiteral(" ") + tr("还会把你账户里的共享密钥、二次验证密钥等凭据复制并迁移到仅系统服务与管理员可读的本机受控目录（原账户副本保留，取消或失败会回滚）。");
    if (host_.busy() && !host_.attached() && hostPhase_ == QLatin1String("stream")) {
        body += QStringLiteral(" ") + tr("安装会先结束当前的远程协助会话。");
    }
    serviceSwitchBody_->setText(body);
    serviceSwitchSheet_->setAccessibleName(tr("换成这一份 AshDesk？"));
    showSheet(serviceSwitchSheet_);
    cancelServiceSwitch_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::showService() {
    if (serviceSection_ == nullptr || serviceChip_ == nullptr) {
        return;
    }
    const QString directory = effectiveInstallDirectory();
    if (installToMachineBtn_) {
        installToMachineBtn_->setVisible(!directory.isEmpty() && !isInstalledAtCurrentDir(directory));
    }
    if (directory.isEmpty()) {
        serviceSection_->hide();
        return;
    }
    serviceSection_->show();
    const ServiceInspection info = inspectCurrentService();
    const bool here = info.installed && isServiceFromHere(info.commandLine);
    QString chipText;
    QString chipTone;
    bool showPrimary = true;
    bool showUninstall = false;
    QString primaryText = tr("安装…");
    QString defaultNote;

    if (!info.installed) {
        chipText = tr("未安装");
    } else if (here) {
        showUninstall = true;
        if (info.running) {
            chipText = tr("运行中");
            chipTone = QStringLiteral("ok");
            showPrimary = false;
        } else {
            chipText = tr("已停止");
            chipTone = QStringLiteral("warn");
            defaultNote = tr("系统服务已安装但未在运行。");
        }
    } else {
        chipText = tr("用的是另一份 AshDesk");
        chipTone = QStringLiteral("warn");
        primaryText = tr("换成这一份…");
        showUninstall = true;
        defaultNote = tr("系统服务现在用的是 %1").arg(QDir::toNativeSeparators(serviceProgram(info.commandLine)));
    }

    serviceChip_->setText(chipText);
    setStyleProperty(serviceChip_, "tone", chipTone);
    servicePrimaryBtn_->setText(primaryText);
    servicePrimaryBtn_->setAccessibleName(tr("系统服务：%1").arg(primaryText));
    servicePrimaryBtn_->setVisible(showPrimary);
    servicePrimaryBtn_->setEnabled(!serviceBusy_);
    serviceUninstallBtn_->setAccessibleName(tr("系统服务：%1").arg(tr("卸载…")));
    serviceUninstallBtn_->setVisible(showUninstall);
    serviceUninstallBtn_->setEnabled(!serviceBusy_);

    const bool hasError = !serviceError_.isEmpty();
    const QString noteText = hasError ? serviceError_ : defaultNote;
    if (noteText.isEmpty()) {
        serviceNote_->hide();
        serviceNoteText_->clear();
    } else {
        const QString noteTone = hasError ? QStringLiteral("err") : QStringLiteral("info");
        setStyleProperty(serviceNote_, "tone", noteTone);
        setStyleProperty(serviceNoteText_, "tone", noteTone);
        serviceNoteIcon_->setIcon(hasError ? alertIcon_ : infoIcon_);
        serviceNoteText_->setText(noteText);
        serviceNote_->show();
    }
    updateQualityServiceNote();
}

QString MainWindow::effectiveInstallDirectory() const {
#ifdef ASHDESK_BUILD_TESTS
    if (!serviceInstallDirOverride_.isEmpty()) return serviceInstallDirOverride_;
#endif
    return installDirectory();
}

bool MainWindow::isInstalledAtCurrentDir(const QString &directory) const {
#ifdef ASHDESK_BUILD_TESTS
    if (installedChecker_) return installedChecker_(directory);
#endif
    return isInstalledAtDirectory(directory);
}

void MainWindow::openInstallDialog() {
    if (closing_ || !installSheet_ || !installDialog_) return;
    const QString sourceDir = effectiveInstallDirectory();
    if (sourceDir.isEmpty()) return;
    installDialog_->setSourceDirectory(sourceDir);
    if (const std::optional<QStringList> args =
            serviceHostArguments(options_, serviceDataDirectory(), hostStore().storedKey)) {
        installDialog_->setServiceHostArguments(*args);
    }
    const QString bundleCfg = qEnvironmentVariable("ASHDESK_BUNDLE_CONFIG").trimmed();
    if (!bundleCfg.isEmpty()) {
        installDialog_->setInitialConfigSpec(bundleCfg);
    } else if (!options_.rendezvous.trimmed().isEmpty() || !options_.relayServer.trimmed().isEmpty() ||
               !effectiveServerKey(options_).isEmpty() || !options_.accountServer.trimmed().isEmpty()) {
        installDialog_->setInitialConfigSpec(encodeConfigString(options_));
    } else {
        installDialog_->setInitialConfigSpec({});
    }
    installDialog_->resetForOpen();
    installSheet_->setAccessibleName(tr("安装 AshDesk 到本机"));
    showSheet(installSheet_);
    if (QWidget *focus = installDialog_->defaultFocusWidget()) {
        focus->setFocus(Qt::OtherFocusReason);
    }
}

ServiceInspection MainWindow::inspectCurrentService() const {
#ifdef ASHDESK_BUILD_TESTS
    if (serviceInspector_) return serviceInspector_(serviceName_);
#endif
    return inspectService(serviceName_);
}

bool MainWindow::isServiceFromHere(const QString &commandLine) const {
#ifdef ASHDESK_BUILD_TESTS
    if (!serviceInstallDirOverride_.isEmpty()) {
        const QString program = serviceProgram(commandLine);
        if (program.isEmpty()) return false;
        const QString here = QDir::cleanPath(QDir(serviceInstallDirOverride_).filePath(QStringLiteral("bin")));
        const QString there = QFileInfo(QDir::fromNativeSeparators(program)).path();
        return QDir::cleanPath(there).compare(here, Qt::CaseInsensitive) == 0;
    }
#endif
    return serviceRunsHere(commandLine);
}

bool MainWindow::runServiceElevated(const ElevatedCommand &command, bool installing) {
#ifdef ASHDESK_BUILD_TESTS
    if (serviceElevatedRunner_) {
        return serviceElevatedRunner_(command, installing, [this, installing](int code) { serviceChanged(installing, code); });
    }
#endif
    return runElevated(command, this, [this, installing](int code) { serviceChanged(installing, code); });
}

// "@ui pair code=… ttl=600 temp=0|1 [rotated=expired|fails]" / "@ui pair closed reason=full|..." / "@ui pair done ..."
void MainWindow::showPairing(const CoreMessage &pairing) {
    if (!pairingDialog_) return;
    if (pairing.value("full") == "1") {
        pairingDialog_->onShowFullLimit(pairing.value("max").toInt());
        return;
    }
    if (pairing.action == "closed") {
        pairingDialog_->onPairClosed(pairing.value("reason"), pairing.value("max").toInt());
        return;
    }
    if (pairing.action == "done") {
        const QString name = pairing.value("name");
        const bool temp = pairing.value("temp") == "1";
        if (!temp) ++permanentPairedCount_;
        const QString addr = pairing.value("addr");
        if (!addr.isEmpty()) {
            deviceBook_.bindPairedId(canonicalTargetKey(addr), pairing.value("id"));
            deviceBook_.save(settings_);
        }
        pairingSucceededThisOpen_ = true;
        pairingDialog_->onPairDone(name, addr, pairing.value("id"), pairing.value("perms"), temp);
        message(tr("已配对：%1").arg(name));
        if (pages_->currentIndex() == kDevicesPage) refreshPaired();
        return;
    }
    const QString code = pairing.value("code");
    if (code.isEmpty()) return;
    pairingDialog_->onPairCode(code, pairing.value("ttl").toInt(), pairing.value("temp") == "1", pairing.value("rotated"));
}

// 托盘“收回权限”子菜单：列出这个会话开始时设备有的权限，勾选状态在 showStatus 里跟着核心报的有效权限走
void MainWindow::openSessionPermissionsDialog() {
    if (hostPhase_ != QLatin1String("stream")) return;
    refreshSessionPermDialog();
    showSheet(sessionPermSheet_);
    closeSessionPerm_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::refreshSessionPermDialog() {
    if (!sessionPermSheet_) return;
    const QString title = hostPeerName_.isEmpty() ? tr("这次会话的权限") : tr("%1 这次会话的权限").arg(hostPeerName_);
    sessionPermTitle_->setText(title);
    sessionPermSheet_->setAccessibleName(title);
    for (auto it = sessionPermToggles_.cbegin(); it != sessionPermToggles_.cend(); ++it) {
        const QString &key = it.key();
        QCheckBox *toggle = it.value();
        const QSignalBlocker block(toggle);
        toggle->setChecked(hostPerms_.contains(key));
        if (key == QLatin1String("curtain")) {
            toggle->setEnabled(options_.allowCurtain);
            toggle->setToolTip(options_.allowCurtain ? QString() : tr("已在设置中关闭「允许对方开隐私幕布」"));
        }
    }
}

void MainWindow::listSessionPermissions() {
    if (!tray_) return;
    trayPermissions_->clear();
    for (const Permission &permission : kPermissions) {
        const QString key = QLatin1String(permission.key);
        if (!hostGranted_.contains(key)) continue;
        QAction *action = trayPermissions_->addAction(QCoreApplication::translate("ashdesk", permission.label));
        action->setCheckable(true);
        action->setData(key);
        connect(action, &QAction::triggered, this, [this, key](bool allowed) {
            host_.send((allowed ? QStringLiteral("perm +") : QStringLiteral("perm -")) + key);
        });
    }
}

void MainWindow::trustPeer() {
    // 确认框转着自己的事件循环，开着的时候会话可能换了人（新的 phase 行照常进来）：先记下弹框这一刻的设备号
    const QString device = hostTrustDevice_;
    if (confirm(this, tr("信任这台设备"), tr("信任 %1？以后它按设备代码连接本机不用输密码，可以在设备列表里撤销。").arg(hostPeerName_),
                tr("信任"))) {
        host_.send(QStringLiteral("trust ") + device);
    }
}

void MainWindow::showTrusted(const CoreMessage &trusted) {
    const QString error = trusted.value("error");
    if (trusted.value("ok") != "1") {
        // changed：确认时的那台已经走了、换了一台连进来。入口照最新的 phase 行（新来的那台能不能信任）
        message(error == "none"         ? tr("现在没有用密码连进来的设备，没有可以信任的")
                : error == "changed"    ? tr("确认时的那台已经断开，换了别的设备连进来，没有信任新来的这台")
                : error == "old-client" ? tr("对方的程序太旧，记不住密钥，没法信任它")
                : error == "store"      ? tr("设备表没能保存，没有信任成功")
                                        : tr("没有信任成功"));
        return;
    }
    message(tr("已信任 %1").arg(trusted.value("name")));
    if (pages_->currentIndex() == kDevicesPage) {
        refreshPaired();
    }
}

// @ui fixed set=0|1 [error=…]：主机启动、界面设置 / 清除、本机换号以后各来一条
void MainWindow::fixedReported(const CoreMessage &fixed) {
    const bool set = fixed.value("set") == "1";
    const bool asked = std::exchange(fixedAsked_, false);
    const QString error = fixed.value("error");
    hostFixed_ = set;
    if (error == "weak") {
        message(tr("固定密码要 8–64 个英文字母、数字或符号，不能只有数字、空格和连字符"));
    } else if (error == "store") {
        message(tr("固定密码没能存取，原因写在主机日志里（高级设置 → 诊断 → 打包诊断）"));
    } else if (error == "off") {
        // 这个主机根本没有连接密码：行里的 set 说明不了什么，这一行收起来，和没报过一样
        hostFixed_.reset();
        message(tr("这个主机没开密码连接，用不了固定密码"));
    } else if (error == "renumbered") {
        message(tr("本机换了设备代码，原来的固定密码作废了，请重新设置"));
    } else if (!error.isEmpty()) {
        message(tr("固定密码没有改成（%1）").arg(error));
    } else if (asked) {
        const QString notice = passwordsOffNotice();
        message(!notice.isEmpty() ? notice : set ? tr("固定密码已设置") : tr("固定密码已清除"));
    }
    showFixed();
    showLocal();
}

// @ui temp on=0|1 keep=0|1 [len=6|8|10] [error=…]：主机启动、改了设置以后各来一条；带 error 时设置没改，行里是原来的
void MainWindow::tempReported(const CoreMessage &temp) {
    const bool asked = std::exchange(tempAsked_, false);
    const QString error = temp.value("error");
    hostTempOn_ = temp.value("on") == "1";
    hostTempKeep_ = temp.value("keep") == "1";
    const int len = temp.value("len").toInt();
    hostTempLen_ = isTempPasswordDigits(len) ? len : 8;
    if (error == "off") {
        // 同固定密码：这个主机没有连接密码，行里的两个值是默认的，不是它的设置
        hostTempOn_.reset();
        message(tr("这个主机没开密码连接，用不了临时密码"));
    } else if (error == "store") {
        message(tr("临时密码的设置没能保存，原因写在主机日志里（高级设置 → 诊断 → 打包诊断）"));
    } else if (!error.isEmpty()) {
        message(tr("临时密码的设置没有改成（%1）").arg(error));
    } else if (asked) {
        const QString notice = passwordsOffNotice();
        message(notice.isEmpty() ? tr("设置已保存") : notice);
    }
    showTemp();
    showLocal();
    updateTray();
}

void MainWindow::showTemp() {
    const bool known = hostTempOn_.has_value();
    const bool on = hostTempOn_.value_or(false);
    // 同固定密码那一行：主机在跑并且开着连接密码才会报（@ui temp），没报过就没处改
    const QString tip = known          ? QString()
                        : host_.busy() ? tr("这个主机没开密码连接，用不了临时密码")
                                       : tr("主机在运行时才能设置临时密码");
    // setChecked / setCurrentIndex 不发 clicked / activated：照主机报的摆，不会又发一遍命令
    tempPassword_->setChecked(on);
    const int lenIndex = tempLength_->findData(hostTempLen_);
    tempLength_->setCurrentIndex(lenIndex >= 0 ? lenIndex : 1);
    tempKeep_->setChecked(known && hostTempKeep_);
    tempPassword_->setEnabled(known);
    tempLength_->setEnabled(on);
    tempKeep_->setEnabled(on);
    tempPassword_->setToolTip(tip);
    tempLength_->setToolTip(tip);
    tempKeep_->setToolTip(tip);
}

void MainWindow::toggleLockAfterSession(bool on) {
    options_.lockAfterSession = on;
    saveOptions();
    if (!host_.busy()) {
        return;
    }
    const QStringList next = hostArguments(options_, host_.attached() ? Pairing::None : hostPairing_, hostStore());
    const bool changed = next != appliedHostArgs_;
    if (!host_.attached()) {
        appliedHostArgs_ = next;
    }
    host_.send(on ? QStringLiteral("lock-on-end on") : QStringLiteral("lock-on-end off"));
    if (host_.attached() && changed) {
        appliedHostArgs_ = next;
        message(tr("当前已生效；跨系统重启保留需在安全设置中重装系统服务"));
    }
}

void MainWindow::lockOnEndReported(const CoreMessage &reply) {
    const bool on = reply.value("on") == "1";
    if (lockAfterSession_->isChecked() == on) {
        return;
    }
    const QSignalBlocker blocker(lockAfterSession_);
    lockAfterSession_->setChecked(on);
}

void MainWindow::toggleAllowWakeOnLan(bool on) {
    options_.wakeOnLan = on;
    saveOptions();
    if (wolPowerNote_) {
        wolPowerNote_->setVisible(on && !hostWolPmOk_);
    }
    if (!host_.busy()) {
        return;
    }
    const QStringList next = hostArguments(options_, host_.attached() ? Pairing::None : hostPairing_, hostStore());
    if (next != appliedHostArgs_) {
        appliedHostArgs_ = next;
    }
    host_.send(on ? QStringLiteral("wol allow") : QStringLiteral("wol off"));
}

void MainWindow::wolHostReported(const CoreMessage &reply) {
    const bool on = reply.value("on") != "0";
    hostWolPmOk_ = reply.value("pm_ok") != "0";
    if (allowWakeOnLan_ && allowWakeOnLan_->isChecked() != on) {
        const QSignalBlocker blocker(allowWakeOnLan_);
        allowWakeOnLan_->setChecked(on);
        options_.wakeOnLan = on;
        options_.save(settings_);
    }
    if (wolPowerNote_) {
        wolPowerNote_->setVisible((allowWakeOnLan_ ? allowWakeOnLan_->isChecked() : options_.wakeOnLan) &&
                                  !hostWolPmOk_);
    }
}

void MainWindow::togglePortMap(bool on) {
    options_.portMap = on;
    options_.portMapAsked = true;                  // 自己拨过开关，打洞没打通时就不用再问
    options_.portMapPending = true;                // 等被控端照这个报回来；存着，界面重开、代理重启以后报上来时还会补发
    saveOptions();
    if (portMapAsk_) portMapAsk_->hide();
    hostPortMap_ = {};                             // 上一回的状态不是这一下的结果：等被控端再报
    portMapResent_ = sendPortMap();
    updatePortMapUi();
}

// 被控端收得了命令才发：没在跑、正在起或停、系统服务的代理在重启时发了会丢，等它报上来时补发
bool MainWindow::sendPortMap() {
    if (!host_.ready() || (host_.attached() && serviceAgent_ == QLatin1String("0"))) return false;
    host_.send(options_.portMap ? QStringLiteral("port-map on") : QStringLiteral("port-map off"));
    return true;
}

void MainWindow::portMapReported(const CoreMessage &reply) {
    const QString onValue = reply.value("on");
    if (onValue != QLatin1String("0") && onValue != QLatin1String("1")) return;   // 乱的报告不当真
    const bool on = onValue == QLatin1String("1");
    const QString error = reply.value("error");
    hostPortMap_ = {true, on, reply.value("state"), reply.value("ip"), reply.value("port"), reply.value("why")};
    // 旧版装的系统服务：开关留着用户选的，重新安装以后的主机报上来时补发。别的报告说明这个主机管得了
    portMapUnmanaged_ = error == QLatin1String("unmanaged");
    if (portMapUnmanaged_) {
        updatePortMapUi();
        return;
    }
    if (error == QLatin1String("store")) {
        // 同远程控制开关：打开存不下就没开；关掉照样关了。系统服务的主机重启后按它存的来，本机主机每次按界面的选择起来
        if (on || options_.portMap) message(tr("端口映射开关没能保存，原因见被控端的日志"));
        else if (host_.attached()) message(tr("已关闭端口映射，但设置没能保存，被控端重启后会恢复"));
        else message(tr("已关闭端口映射，但被控端的设置没能保存，原因见被控端的日志"));
    } else if (options_.portMapPending && on != options_.portMap) {
        // 还没对上：拨开关之前就在路上的报告，或者命令丢了（主机刚起来、代理刚重启）。没发过就补发一次，等对上
        if (!portMapResent_) portMapResent_ = sendPortMap();
        updatePortMapUi();
        return;
    }
    // 对上了、被控端回了“存不下”，或者没在等：照被控端的摆（别的界面拨的、设置文件坏了按关）
    if (portMapSwitch_ && portMapSwitch_->isChecked() != on) {
        const QSignalBlocker blocker(portMapSwitch_);
        portMapSwitch_->setChecked(on);
    }
    if (options_.portMap != on || options_.portMapPending) {
        options_.portMap = on;
        options_.portMapPending = false;
        options_.save(settings_);
    }
    if (on && portMapAsk_) portMapAsk_->hide();
    updatePortMapUi();
}

// 被控端用得上端口映射的连接方式（同引擎的 pm_usable）：开着设备代码连接，没走 WebSocket、联网代理，没禁用 UDP
static bool portMapUsable(const DesktopOptions &o) {
    const bool proxy = !proxySchemeName(o.proxyType).isEmpty() && validProxyAddress(o.proxyAddress);
    return o.numberHost && !o.useWebSocket && !o.disableUdp && !proxy;
}

// 开关下面那一条（网络诊断里那一项也用）：被控端报的状态，文字空 = 不显示
std::pair<QString, const char *> MainWindow::portMapStatus() const {
    const HostPortMap &pm = hostPortMap_;
    if (portMapUnmanaged_ && host_.busy()) {
        // 只在用户选了开时说：选的是关，这样的主机本来也不映射
        if (!options_.portMap) return {QString(), "info"};
        return {tr("系统服务是旧版装的，管不了端口映射：在「高级设置 → 安全」里把系统服务卸载后重新安装才生效"), "warn"};
    }
    // 没报过、还没对上（拨开关之前在路上的报告）、关着：不显示
    if (!pm.known || pm.on != options_.portMap || !pm.on || pm.state == QLatin1String("off")) return {QString(), "info"};
    if (pm.state == QLatin1String("trying")) return {tr("正在向路由器申请端口…"), "info"};
    if (pm.state == QLatin1String("ok")) return {tr("路由器开了外网端口 %1:%2，外面的设备更容易直接连进来").arg(pm.ip, pm.port), "ok"};
    if (pm.state == QLatin1String("nat2")) {
        return {tr("路由器开了端口，但它外面还有一层 NAT（外网地址 %1），外面的设备多半还是连不进来；可以问问宽带运营商要公网 IP").arg(pm.ip),
                "warn"};
    }
    if (pm.state == QLatin1String("fail")) {
        return {pm.why == QLatin1String("refused") ? tr("路由器拒绝了映射。连接照常走中转或打洞，每分钟再试一次")
                                                   : tr("路由器没有回应，可能没开 UPnP / NAT-PMP。连接照常走中转或打洞，每分钟再试一次"),
                "warn"};
    }
    if (pm.state == QLatin1String("na")) {
        return {tr("现在的连接方式用不上：要打开「允许用设备代码连接」，并且没用 WebSocket、联网代理或禁用 UDP"), "info"};
    }
    return {QString(), "info"};
}

void MainWindow::updatePortMapUi() {
    if (!portMapNote_ || !portMapNoteText_) return;
    const auto [text, tone] = portMapStatus();
    portMapNoteText_->setText(text);
    setStyleProperty(portMapNote_, "tone", QLatin1String(tone));
    setStyleProperty(portMapNoteText_, "tone", QLatin1String(tone));
    if (portMapNoteIcon_) {
        portMapNoteIcon_->setIcon(qstrcmp(tone, "warn") == 0 ? warnIcon_ : qstrcmp(tone, "ok") == 0 ? portMapOkIcon_ : infoIcon_);
    }
    portMapNote_->setVisible(!text.isEmpty());
}

void MainWindow::updateServerKeyState() {
    if (!rendezvous_ || !serverKey_) return;
    const bool builtin = isBuiltInServer(rendezvous_->text());
    serverKey_->setEnabled(!builtin);
    serverKey_->setPlaceholderText(builtin ? tr("内置服务器自动校验，不用填") : tr("自建服务器的密钥"));
    {
        const QSignalBlocker blocker(serverKey_);
        const QString wantText = builtin ? QString() : options_.serverKey;
        if (serverKey_->text() != wantText) {
            serverKey_->setText(wantText);
        }
    }
    if (serverKeyMissingNote_) {
        serverKeyMissingNote_->setVisible(!builtin && options_.serverKey.trimmed().isEmpty() && !serverKeyWrong_);
    }
    if (serverKeyErrorNote_) {
        serverKeyErrorNote_->setVisible(serverKeyWrong_);
    }
    setStyleFlag(serverKey_, "invalid", serverKeyWrong_);
    setStyleFlag(serverKey_, "error", serverKeyWrong_);
    serverKey_->setAccessibleDescription(serverKeyWrong_ ? tr("服务器密钥不对，已停止连接")
                                                         : tr("信令和中继共用。会话本身端到端加密，密钥防服务器被冒充，也防陌生人用你的服务器"));
}

void MainWindow::startWakeForKey(const QString &key) {
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec || !rec->canWake()) return;
    wakeController_.startWake(key, probeAddress(rec->connectTarget));
}

void MainWindow::openWakeFailedDialog(const QString &key) {
    if (closing_ || !wakeFailedSheet_ || !wakeFailedDialog_) return;
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec) return;
    const WakeController::WakeSession session = wakeController_.sessionFor(key);
    const bool allowRetry = rec->canWake() && session.lastAckStatus != QLatin1String("disabled");
    wakeFailedDialog_->setContext(key, rec->displayName(), rec->displayId(), session.lastAckStatus, allowRetry);
    wakeFailedSheet_->setAccessibleName(tr("没能唤醒「%1」").arg(rec->displayName()));
    showSheet(wakeFailedSheet_);
    if (QPushButton *focusBtn = allowRetry ? wakeFailedDialog_->retryButton() : wakeFailedDialog_->closeButton()) {
        focusBtn->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::setRemoteControlAllowed(bool allowed) {
    const bool hasHostCore = QFileInfo(coreProgram(true)).isExecutable() || host_.attached();
    if (!hasHostCore || hostAcceptCapabilityTimedOut_) {
        updateAllowRemoteControl();
        return;
    }
    const bool serviceStarting = host_.attached() && serviceAgent_ == QLatin1String("0");
    if (!host_.ready() || serviceStarting) {
        // 主机还收不了命令（没在运行、进程还在启动、正在停止）时记录待应用状态，但底栏仍优先提示主机异常停机，
        // 收到 @ui accept 再对账补发。启动中这时发命令会被丢掉，却还在等回执：主机报上来的启动状态会被当成回执，
        // 用户拨的那一下就没了；1.5 s 内没报还会被当成“主机版本太旧”
        offlinePendingAccept_ = allowed;
        updateAllowRemoteControl();
        showStatus();
        return;
    }
    // 严禁乐观假关：开关锁定在已确认态，等主机 @ui accept 回执到位再翻转
    updateAllowRemoteControl();
    lastAcceptCommandOn_ = allowed;
    acceptAckInFlight_ = true;
    acceptAckTimer_.start();
    host_.send(allowed ? QStringLiteral("accept on") : QStringLiteral("accept off"));
}

void MainWindow::acceptReported(const CoreMessage &reply) {
    acceptProbeTimer_.stop();
    acceptAckTimer_.stop();
    const bool wasAck = std::exchange(acceptAckInFlight_, false);
    hostAcceptSupported_ = true;
    hostAcceptCapabilityTimedOut_ = false;
    const bool on = reply.value(QStringLiteral("on")) == QLatin1String("1");
    const QString error = reply.value(QStringLiteral("error"));
    hostAccepting_ = on;
    if (error == QLatin1String("store")) {
        if (wasAck && lastAcceptCommandOn_) {
            message(tr("远程控制开关没能保存，原因见被控端的日志"));
        } else {
            message(tr("已关闭远程控制，但设置没能保存，主机重启后会恢复"));
        }
    } else if (error.isEmpty()) {
        // 不带 error 的回报说明主机重启后也是这个值（启动时读出、存成功、或主机事后补存成功），“没能保存”的提醒不再成立。
        // 补存写的总是关闭，所以“开没成功”那条要等真开成功了才撤
        const QString shown = message_->text();
        if (shown == tr("已关闭远程控制，但设置没能保存，主机重启后会恢复") ||
            (on && shown == tr("远程控制开关没能保存，原因见被控端的日志"))) {
            message({});
        }
    }
    if (const std::optional<bool> pending = std::exchange(offlinePendingAccept_, std::nullopt);
        pending && *pending != on && error.isEmpty()) {
        lastAcceptCommandOn_ = *pending;
        acceptAckInFlight_ = true;
        acceptAckTimer_.start();
        host_.send(*pending ? QStringLiteral("accept on") : QStringLiteral("accept off"));
    }
    updateAllowRemoteControl();
    showLocal();
    showStatus();
}

void MainWindow::resetAcceptCapability() {
    acceptProbeTimer_.stop();
    acceptAckTimer_.stop();
    hostAcceptSupported_ = false;
    hostAcceptCapabilityTimedOut_ = false;
    acceptAckInFlight_ = false;
    updateAllowRemoteControl();
}

void MainWindow::updateAllowRemoteControl() {
    if (!allowRemote_) return;
    const bool hasHostCore = QFileInfo(coreProgram(true)).isExecutable() || host_.attached();
    const bool serviceStarting = host_.attached() && serviceAgent_ == QLatin1String("0");
    if (!hasHostCore) {
        const QSignalBlocker block(allowRemote_);
        allowRemote_->setChecked(false);
        allowRemote_->setEnabled(false);
        allowRemote_->setToolTip(tr("这台电脑只作控制端，不接受来访"));
        return;
    }
    if (hostAcceptCapabilityTimedOut_) {
        const QSignalBlocker block(allowRemote_);
        allowRemote_->setChecked(true);
        allowRemote_->setEnabled(false);
        allowRemote_->setToolTip(tr("主机的版本太旧，不支持这个开关，请更新后再用"));
        return;
    }
    const bool checked =
        (!host_.ready() || serviceStarting) ? offlinePendingAccept_.value_or(hostAccepting_) : hostAccepting_;
    const QSignalBlocker block(allowRemote_);
    allowRemote_->setChecked(checked);
    allowRemote_->setEnabled(!serviceStarting && !closing_);
    allowRemote_->setToolTip(tr("允许远程控制本机"));
    if (trayAllowRemote_) {
        const QSignalBlocker trayBlock(trayAllowRemote_);
        trayAllowRemote_->setChecked(checked);
        trayAllowRemote_->setEnabled(!hostAcceptCapabilityTimedOut_ && host_.busy() && !serviceStarting && !closing_);
    }
}

QString MainWindow::passwordsOffNotice() const {
    const bool tempOff = hostTempOn_.has_value() && !*hostTempOn_;
    const bool fixedOff = hostFixed_.has_value() && !*hostFixed_;
    return tempOff && fixedOff ? tr("临时密码关着，也没设固定密码：现在只有信任过的设备能用设备代码连进来") : QString();
}

void MainWindow::showFixed() {
    const bool known = hostFixed_.has_value();
    const bool set = hostFixed_.value_or(false);
    // 主机在跑并且开着连接密码才会报固定密码设没设（@ui fixed）；没报过就没处设
    const QString tip = known          ? QString()
                        : host_.busy() ? tr("这个主机没开密码连接，用不了固定密码")
                                       : tr("主机在运行时才能设置固定密码");
    fixedState_->setText(!known ? QString() : set ? tr("已设置") : tr("未设置"));
    setFixed_->setText(set ? tr("修改…") : tr("设置…"));
    setFixed_->setAccessibleName(set ? tr("修改固定密码") : tr("设置固定密码"));
    setFixed_->setEnabled(known);
    clearFixed_->setVisible(set);
    clearFixed_->setEnabled(set);
    setFixed_->setToolTip(tip);
    clearFixed_->setToolTip(tip);
    if (!known && fixedPasswordSheet_ && !fixedPasswordSheet_->isHidden()) {
        closeFixedPasswordSheet();
        message(tip.isEmpty() ? tr("主机在运行时才能设置固定密码") : tip);
    }
}

void MainWindow::clientFinished(int code) {
    primaryClientTargetKey_.clear();
    if (pendingSwitchClient_ == &client_ || !pendingSwitchClient_) {
        pendingSwitchId_.clear();
        pendingSwitchClient_.clear();
        switchPrepared_ = false;
    }
    activeClientForwardPorts_.clear();
    revalidateClientForwarding(false);
    const bool hadOutgoingAttempt = std::exchange(outgoingAttemptActive_, false);
    const bool wasTrialAttempt = std::exchange(outgoingTrialAttempt_, false);
    const bool wasRecorded = std::exchange(outgoingRecorded_, false);
    const quint64 outSeq = std::exchange(outgoingActiveSeq_, 0);
    const qint64 outStartUtc = outgoingStartUtc_;
    const bool cancelled = userCancelled_;
    const auto settleOutgoing = [&] {
        if (!hadOutgoingAttempt) return;
        if (wasRecorded && outSeq > 0) {
            const qint64 dur = std::max<qint64>(0, QDateTime::currentSecsSinceEpoch() - outStartUtc);
            for (ConnectionRecord &rec : outgoingHistory_) {
                if (rec.seq == outSeq) {
                    rec.durationSec = dur;
                    rec.result = (code == 0 || cancelled || closing_ || clientErrorCode_ == kSessionEnded)
                                     ? HistoryResult::Normal
                                     : HistoryResult::NetDrop;
                    break;
                }
            }
            saveHistoryTsv(outgoingHistoryPath(), outgoingHistory_);
            rebuildHistoryView(false);
            return;
        }
        if (cancelled || closing_) return;
        if (wasTrialAttempt && (clientErrorCode_ == 30 || clientErrorCode_ == 29)) return;
        if (code == 3 && clientErrorCode_ == 5 && lastCode_.isEmpty()) return;

        ConnectionRecord rec;
        rec.direction = HistoryDirection::Out;
        rec.seq = nextOutgoingSeq_++;
        rec.startUtc = outStartUtc > 0 ? outStartUtc : QDateTime::currentSecsSinceEpoch();
        rec.durationSec = -2;
        rec.deviceName = currentOutgoingTargetName();
        rec.deviceId = currentOutgoingTargetId();
        rec.auth = lastPassword_.isEmpty() ? QStringLiteral("trusted-device") : QStringLiteral("password");
        rec.mfa = lastCode_.isEmpty() ? QStringLiteral("none") : QStringLiteral("totp");
        if (code == 3 && clientErrorCode_ == 3) {
            rec.result = HistoryResult::Rejected;
            rec.why = QStringLiteral("busy");
        } else if (clientErrorCode_ == 20 || clientErrorCode_ == 22 || clientErrorCode_ == 31 ||
                   (code == 3 && clientErrorCode_ == 5)) {
            rec.result = HistoryResult::WrongAuth;
        } else if (clientErrorCode_ == 23) {
            rec.result = HistoryResult::Blocked;
            rec.why = QStringLiteral("rate_limit");
        } else if (clientErrorCode_ == 34) {
            rec.result = HistoryResult::Blocked;
            rec.why = QStringLiteral("whitelist");
        } else if (code == 3 && (clientErrorCode_ == 1 || clientErrorCode_ == 2 || clientErrorCode_ == 4 ||
                                 clientErrorCode_ == 21)) {
            rec.result = HistoryResult::Rejected;
        } else {
            rec.result = HistoryResult::NetDrop;
        }
        upsertHistoryRecord(outgoingHistory_, rec);
        saveHistoryTsv(outgoingHistoryPath(), outgoingHistory_);
        rebuildHistoryView(false);
    };
    settleOutgoing();
    if (const std::optional<QStringList> nextLaunch = std::exchange(pendingClientLaunch_, std::nullopt);
        nextLaunch.has_value() && !closing_) {
        pendingPassword_ = pendingClientPassword_;
        pendingTotp_ = pendingClientTotp_;
        primaryClientTargetKey_ = std::exchange(pendingClientTargetKey_, {});
        wipe(pendingClientPassword_);
        wipe(pendingClientTotp_);
        userCancelled_ = false;
        clientPhase_.clear();
        clientWs_ = false;
        clientPortMapHint_ = false;
        launchClient(*nextLaunch);
        return;
    }
    pendingClientTargetKey_.clear();
    wipe(pendingClientPassword_);
    wipe(pendingClientTotp_);
    activePeerKey_.clear();
    connectingRecordKey_.clear();
    userCancelled_ = false;
    numberTrial_ = false;
    wipe(pendingPassword_);
    wipe(pendingTotp_);
    clientPhase_.clear();
    clientWs_ = false;
    clientPortMapHint_ = false;
    refreshDeviceViews();
    updatePresencePolling();
    // 自己点了「取消」、正在关窗口：核心怎么退出的都不算没连上。连上过的会话结束了也不算，
    // 只有一次性的临时密码连上以后断了线（25）还要再问密码
    ClientFailure failure;
    if (!cancelled && !closing_ && (!streamed_ || clientErrorCode_ == kPasswordSpent)) {
        const bool numbered = !pendingNumber_.isEmpty() || !pendingDirect_.host.isEmpty();
        failure = classifyClientFailure(code, clientErrorCode_, numbered, !lastCode_.isEmpty());
    }
    // 动态码用一次就作废，再连要新的
    wipe(lastCode_);
    if (std::holds_alternative<std::monostate>(failure)) {
        if (connectingSlot_ || slotRetry_.has_value()) {
            // 开着的连接中浮层、密码框是另一路连接的（这一路只是会话结束了）：不收它，也不清它框里填的
            wipe(lastPassword_);
            wipe(lastCode_);
        } else {
            forgetCredentials();
            if (isConnectionSheetVisible()) closeOverlay();
        }
        if (cancelled) {
            // 状态栏空着，不算连接失败
            clientError_.clear();
            clientErrorCode_ = 0;
        }
        clientExit_ = cancelled ? 0 : code;
        showStatus();
        checkDeferredUpdateOnSessionEnd();
        return;
    }
    // 浮层上说了为什么，状态栏不再说一遍
    clientError_.clear();
    clientErrorCode_ = 0;
    clientExit_ = 0;
    showStatus();
    checkDeferredUpdateOnSessionEnd();
    // 接下来的密码框、失败浮层说的是这一路：另一路刚才的密码框（如果还开着）让给它
    clearSlotRetry();
    if (const auto *asked = std::get_if<PasswordReason>(&failure)) {
        if (*asked == PasswordReason::Untrusted && pendingNumber_.isEmpty() && pendingDirect_.host.isEmpty()) {
            // 按地址用共享密钥连、对方不再信任这台设备：问到密码或用已存固定密码前按号码认（--by-number）再连
            QString error;
            parseEndpoint(pendingAddress_, options_.port, pendingDirect_, error);
        }
        const QString targetKey = !pendingAddress_.isEmpty() ? canonicalTargetKey(pendingAddress_) : pendingNumber_;
        if (retryWithSavedPassword(*asked, targetKey)) return;
        // 密码不对这一类，刚才的密码作废；要动态码时密码已经对了，留着
        if (*asked != PasswordReason::CodeNeeded && *asked != PasswordReason::CodeWrong) wipe(lastPassword_);
        askPassword(*asked);
        return;
    }
    const FailureReason reason = std::get<FailureReason>(failure);
    // 网络、握手的问题点「重试」还用刚才的密码，别的用不上了
    if (reason != FailureReason::SignalSilent && reason != FailureReason::PeerSilent && reason != FailureReason::Handshake) {
        wipe(lastPassword_);
    }
    passwordEdit_->setText({});
    codeInput_->clear();
    showFailure(reason);
}

void MainWindow::extraClientFinished(ClientSlot *slot, int code) {
    if (!slot) return;
    std::optional<PasswordReason> asked;
    ClientLaunchMeta retry;
    extraClients_.removeOne(slot);
    if (connectingSlot_ == slot) {
        connectingSlot_ = nullptr;
        if (isConnectionSheetVisible()) closeOverlay();
    }
    if (pendingSwitchClient_ == slot->process) {
        pendingSwitchId_.clear();
        pendingSwitchClient_.clear();
        switchPrepared_ = false;
    }
    if (!slot->logLines.isEmpty()) {
        clientLogLines_.append(slot->logLines);
        if (clientLogLines_.size() > kUiLogLines) {
            clientLogLines_.erase(clientLogLines_.begin(), clientLogLines_.end() - kUiLogLines);
        }
    }
    if (slot->outgoingRecorded && slot->outgoingSeq > 0) {
        const qint64 dur = std::max<qint64>(0, QDateTime::currentSecsSinceEpoch() - slot->outgoingStartUtc);
        for (ConnectionRecord &rec : outgoingHistory_) {
            if (rec.seq == slot->outgoingSeq) {
                rec.durationSec = dur;
                rec.result = (code == 0 || slot->userCancelled || closing_ || slot->errorCode == kSessionEnded)
                                 ? HistoryResult::Normal
                                 : HistoryResult::NetDrop;
                break;
            }
        }
        saveHistoryTsv(outgoingHistoryPath(), outgoingHistory_);
        rebuildHistoryView(false);
    } else if (!slot->userCancelled && !closing_ && !slot->streamed) {
        const bool numbered = !slot->number.isEmpty() || !slot->directEndpoint.host.isEmpty();
        const ClientFailure failure = classifyClientFailure(code, slot->errorCode, numbered, !slot->lastCode.isEmpty());
        if (const auto *reason = std::get_if<PasswordReason>(&failure)) {
            // 要密码、密码不对、要动态码：和第一路一样问（先试存着的固定密码），问到了照原样再起一路
            asked = *reason;
            retry.targetKey = slot->targetKey;
            retry.peerKey = slot->peerKey;
            retry.address = slot->address;
            retry.number = slot->number;
            retry.directEndpoint = slot->directEndpoint;
            retry.crossTarget = slot->crossTarget;
            retry.openInNewWindow = slot->openInNewWindow;
            if (*reason == PasswordReason::CodeNeeded || *reason == PasswordReason::CodeWrong) {
                retry.password = slot->password;
            }
        } else if (!slot->error.isEmpty()) {
            message(slot->error);
        } else if (code != 0) {
            message(tr("连接失败"));
        }
    }
    wipe(slot->password);
    wipe(slot->lastCode);
    if (slot->process) {
        slot->process->disconnect(this);
        slot->process->deleteLater();
    }
    delete slot;
    updateConnectState();
    checkDeferredUpdateOnSessionEnd();
    if (asked.has_value()) {
        askPasswordForSlot(*asked, std::move(retry));
        return;
    }
    if (closing_ && activeClientCount() == 0 && (!host_.busy() || host_.attached())) {
        QTimer::singleShot(0, this, [this] { close(); });
    }
}

void MainWindow::hostFinished() {
    pendingHostTotpReset_ = false;
    clearHostSession();
    resetAcceptCapability();
    pairedLoading_ = false;
    if (devicesView_) devicesView_->setLoading(false);
    hostBusyKeys_.clear();
    refreshShortcutsUi();
    hostNumber_.clear();
    lanDiscovery_.setLocalIdentity(hostNumber_, options_.port);
    hostPassword_.clear();
    hostOnline_.reset();
    hostFixed_.reset();
    hostTempOn_.reset();
    hostTempLen_ = 8;
    showLocal();
    showFixed();
    showTemp();
    showStatus();
    updateQualityServiceNote();
    checkDeferredUpdateOnSessionEnd();
    if (std::exchange(importAfterHostStop_, false) && !closing_) {
        const QString file = std::exchange(pendingImportFile_, {});
        QString passphrase = std::exchange(pendingImportPassphrase_, {});
        runIdentityTransfer(false, file, passphrase);
        wipe(passphrase);
        return;
    }
    if (const std::optional<Pairing> pairing = std::exchange(hostRestart_, std::nullopt); pairing && !closing_) {
        startHost(*pairing);
        return;
    }
    if (std::exchange(serviceAfterStop_, false) && !closing_) {
        launchServiceInstall();
        return;
    }
    if (std::exchange(onlineAfterService_, false) && !closing_) {
        goOnline();
    }
    // 托盘图标随主机核心消失：窗口还收着的话就没有入口了
    if (inTray_ && !closing_) restoreFromTray();
}

QString MainWindow::outgoingHistoryPath() const {
    return QDir(dataDirectory_).filePath(QStringLiteral("outgoing.tsv"));
}

QString MainWindow::incomingHistoryPath() const {
    return QDir(dataDirectory_).filePath(QStringLiteral("connections.tsv"));
}

QString MainWindow::currentOutgoingTargetName() const {
    const QString alias = pendingName();
    if (!alias.isEmpty()) return alias;
    return !pendingNumber_.isEmpty() ? groupDigits(pendingNumber_) : pendingAddress_;
}

QString MainWindow::currentOutgoingTargetId() const {
    return !pendingNumber_.isEmpty() ? groupDigits(pendingNumber_) : pendingAddress_;
}

void MainWindow::requestIncomingHistory(int offset) {
    if (host_.busy() && (!host_.attached() || (!serviceAgent_.isEmpty() && serviceAgent_ != QLatin1String("0")))) {
        if (offset == 0) incomingHistoryBatch_.clear();
        historyQueryPending_ = true;
        historyQueryOffset_ = offset;
        host_.send(QStringLiteral("history %1 200").arg(offset));
        return;
    }
    historyQueryPending_ = false;
    incomingHistory_ = loadHistoryTsv(incomingHistoryPath(), HistoryDirection::In);
    rebuildHistoryView(true);
}

void MainWindow::rebuildHistoryView(bool resetPage) {
    if (!historyRowsLayout_) return;
    const QList<ConnectionRecord> all = mergeHistoryRecords(incomingHistory_, outgoingHistory_);
    filteredHistory_.clear();
    for (const ConnectionRecord &rec : all) {
        if (historyFilter_ == 1 && rec.direction != HistoryDirection::In) continue;
        if (historyFilter_ == 2 && rec.direction != HistoryDirection::Out) continue;
        filteredHistory_.append(rec);
    }
    if (exportHistoryCsv_) exportHistoryCsv_->setEnabled(!filteredHistory_.isEmpty());
    if (clearHistory_) clearHistory_->setEnabled(!all.isEmpty());
    renderHistoryRows(resetPage);
}

void MainWindow::renderHistoryRows(bool resetPage) {
    if (!historyRowsLayout_) return;
    historyRefreshing_ = true;
    if (resetPage) {
        visibleHistoryCount_ = kHistoryPageSize;
        if (historyScroll_) historyScroll_->verticalScrollBar()->setValue(0);
    }
    qDeleteAll(historyListWidget_->findChildren<QFrame *>(QStringLiteral("historyRow"), Qt::FindDirectChildrenOnly));

    const qsizetype shown = std::min(filteredHistory_.size(), qsizetype(visibleHistoryCount_));
    const QDateTime nowLocal = QDateTime::currentDateTime();
    for (qsizetype i = 0; i < shown; ++i) {
        const ConnectionRecord &rec = filteredHistory_[i];
        auto *row = new QFrame(historyListWidget_);
        row->setObjectName("historyRow");
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(4, 9, 4, 9);
        line->setSpacing(8);

        auto *timeLbl = label(formatHistoryTime(rec.startUtc, nowLocal), "historyTime");
        timeLbl->setFixedWidth(104);
        timeLbl->setToolTip(formatHistoryTimeTooltip(rec.startUtc, rec.auth, rec.mfa));
        line->addWidget(timeLbl, 0, Qt::AlignVCenter);

        auto *dirLbl = label(formatHistoryDirection(rec.direction), "historyDir");
        dirLbl->setFixedWidth(46);
        line->addWidget(dirLbl, 0, Qt::AlignVCenter);

        const bool unauthenticated = (rec.result == HistoryResult::WrongAuth || rec.result == HistoryResult::Blocked);
        QString devPrimary = (unauthenticated || rec.deviceName.isEmpty()) ? tr("未知设备") : rec.deviceName;
        if (!rec.deviceId.isEmpty() && rec.deviceId != devPrimary) {
            devPrimary += QStringLiteral(" · ") + rec.deviceId;
        }
        auto *devLbl = new QLabel(devPrimary);
        devLbl->setTextFormat(Qt::PlainText);
        devLbl->setObjectName("historyDevice");
        devLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        devLbl->setMinimumWidth(0);
        devLbl->setToolTip(devPrimary);
        line->addWidget(devLbl, 1, Qt::AlignVCenter);

        auto *durLbl = label(formatHistoryDuration(rec.durationSec), "historyDur");
        durLbl->setFixedWidth(64);
        line->addWidget(durLbl, 0, Qt::AlignVCenter);

        auto *resCol = new QWidget;
        resCol->setFixedWidth(108);
        auto *resLayout = new QVBoxLayout(resCol);
        resLayout->setContentsMargins(0, 0, 0, 0);
        resLayout->setSpacing(2);
        const QString resText = formatHistoryResultText(rec.direction, rec.result);
        auto *resLbl = label(resText, rec.result == HistoryResult::Blocked ? "historyChip" : "historyResult");
        if (rec.result == HistoryResult::Rejected || rec.result == HistoryResult::WrongAuth ||
            rec.result == HistoryResult::NetDrop) {
            resLbl->setProperty("tone", "warn");
            resLbl->style()->unpolish(resLbl);
            resLbl->style()->polish(resLbl);
        }
        if (rec.result == HistoryResult::Blocked) {
            resLayout->addWidget(resLbl, 0, Qt::AlignLeft);
        } else {
            resLayout->addWidget(resLbl);
        }
        const QString whyText = formatHistoryWhyText(rec.why);
        if (!whyText.isEmpty()) {
            auto *whyLbl = label(whyText, "historyWhy");
            whyLbl->setProperty("role", "subtitle");
            resLayout->addWidget(whyLbl);
        }
        line->addWidget(resCol, 0, Qt::AlignVCenter);

        historyRowsLayout_->insertWidget(int(i), row);
    }

    historyEmpty_->setVisible(filteredHistory_.isEmpty());
    loadMoreHistory_->setVisible(shown < filteredHistory_.size());
    historyRefreshing_ = false;
}

void MainWindow::exportHistoryToCsv() {
    if (filteredHistory_.isEmpty()) return;
    const QString suggested = QStringLiteral("AshDesk-connections-%1.csv")
                                  .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    const QString path = historyCsvPathPicker_
                             ? historyCsvPathPicker_(suggested)
                             : QFileDialog::getSaveFileName(this, tr("导出连接记录"), suggested, tr("CSV 文件 (*.csv)"));
    if (path.isEmpty()) return;
    QString err;
    if (!exportHistoryCsv(path, filteredHistory_, &err)) {
        message(tr("导出连接记录失败：%1").arg(err));
        return;
    }
    message(tr("已导出 %1 条记录").arg(filteredHistory_.size()));
}

void MainWindow::openClearHistoryDialog() {
    if (!clearHistorySheet_ || !clearHistory_ || !clearHistory_->isEnabled()) return;
    showSheet(clearHistorySheet_);
    cancelClearHistory_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::confirmClearHistory() {
    closeOverlay();
    outgoingHistory_.clear();
    saveHistoryTsv(outgoingHistoryPath(), outgoingHistory_);
    if (host_.busy() && (!host_.attached() || (!serviceAgent_.isEmpty() && serviceAgent_ != QLatin1String("0")))) {
        host_.send(QStringLiteral("history-clear"));
    } else {
        QFile::remove(incomingHistoryPath());
        incomingHistory_.clear();
    }
    rebuildHistoryView(true);
}

void MainWindow::clearHostSession() {
    pendingSwitchId_.clear();
    pendingSwitchClient_.clear();
    switchPrepared_ = false;
    hostPhase_.clear();
    hostSessionType_.clear();
    hostPath_.clear();
    hostPaused_ = false;
    hostDurationSec_ = 0;
    hostWolPmOk_ = true;
    if (wolPowerNote_) wolPowerNote_->hide();
    hostPortMap_ = {};
    portMapResent_ = false;
    updatePortMapUi();
    hostSessionClock_.invalidate();
    hostPerms_.clear();
    hostGranted_.clear();
    hostTrustDevice_.clear();
    if (pairingSheet_ && !pairingSheet_->isHidden() && pairingDialog_) {
        pairingDialog_->onShowHostStopped();
    }
    listSessionPermissions();
    if (sessionPermSheet_ && !sessionPermSheet_->isHidden()) {
        closeOverlay();
    }
    // 界面正等着这个主机的答复（devices / revoke / device-perm、改两种密码的设置）：不会来了。设备那一栏别一直灰着，
    // 下一个主机启动时报的密码设置也不是这次改动的结果
    pairedListing_.clear();
    if (devicesView_) devicesView_->setEnabled(true);
    if (revokeGuard_) revokeGuard_->cancelAll();
    fixedAsked_ = false;
    tempAsked_ = false;
    whitelistQueryPending_ = false;
    whitelistQueried_.clear();
    hostWhitelistSynced_ = false;
    whitelistAddsPending_ = 0;
    whitelistAddFailed_ = false;
    whitelistApplyCommand_.clear();
    if (std::exchange(deferredHostSettingsSync_, false)) {
        syncHostSettings();
    }
}

void MainWindow::runHostTool(const QStringList &arguments, const std::function<void(const CoreMessage &)> &report,
                             const std::function<void(int)> &done) {
    runCoreTool(coreProgram(true), arguments, report, done);
}

void MainWindow::runCoreTool(const QString &program, const QStringList &arguments,
                             const std::function<void(const CoreMessage &)> &report, const std::function<void(int)> &done,
                             const QString &input) {
    auto *tool = new CoreProcess(this);
    const auto finish = [tool, done](int code) {
        tool->deleteLater();
        done(code);
    };
    if (report) connect(tool, &CoreProcess::message, this, report);
    if (!input.isEmpty()) {
        connect(tool, &CoreProcess::launched, tool, [tool, input] { tool->send(input); });
    }
    connect(tool, &CoreProcess::finished, this, finish);
    if (!tool->start(program, arguments)) finish(-1);
}

void MainWindow::openExportIdentity() {
    exportPass1_->setText({});
    exportPass2_->setText({});
    updateExportIdentityReady();
    showSheet(exportIdentitySheet_);
    exportPass1_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::closeExportIdentity() {
    exportPass1_->setText({});
    exportPass2_->setText({});
    exportErrorRow_->hide();
    setStyleFlag(exportPass1_, "invalid", false);
    setStyleFlag(exportPass2_, "invalid", false);
    closeOverlay();
}

void MainWindow::updateExportIdentityReady() {
    const QString p1 = exportPass1_->text();
    const QString p2 = exportPass2_->text();
    QString err;
    bool onSecond = false;
    if (!p1.isEmpty() && p1.toUtf8().size() < kPassphraseMin) {
        err = tr("口令至少 8 个字符");
    } else if (!p2.isEmpty() && p1 != p2) {
        err = tr("两次输入不一致");
        onSecond = true;
    }
    exportError_->setText(err);
    exportErrorRow_->setVisible(!err.isEmpty());
    setStyleFlag(exportPass1_, "invalid", !err.isEmpty() && !onSecond);
    setStyleFlag(exportPass2_, "invalid", !err.isEmpty() && onSecond);
    confirmExport_->setEnabled(p1.toUtf8().size() >= kPassphraseMin && p1 == p2);
}

void MainWindow::submitExportIdentity() {
    if (!confirmExport_->isEnabled()) return;
    QString passphrase = exportPass1_->text();
    closeExportIdentity();
    const QString file = identityFilePicker_
                             ? identityFilePicker_(true)
                             : QFileDialog::getSaveFileName(this, tr("导出身份"), QString(), tr("AshDesk 身份 (*.ashid)"));
    if (file.isEmpty()) {
        wipe(passphrase);
        return;
    }
    runIdentityTransfer(true, file, passphrase);
    wipe(passphrase);
}

// 导入要主机停着：服务主机请先卸载服务；用户态主机按 P-UIH1-2 (A) 自动停启闭环
void MainWindow::startImportIdentity() {
    if (host_.attached()) {
        message(tr("系统服务正在运行主机，请先卸载系统服务再导入身份"));
        return;
    }
    const bool hostWasBusy = host_.busy();
    if (hostWasBusy && (hostPhase_ == QLatin1String("stream") || hostPhase_ == QLatin1String("negotiate")) &&
        !confirm(this, tr("导入身份"), tr("导入身份会结束当前会话并重启主机，继续？"))) {
        return;
    }
    const QString file = identityFilePicker_
                             ? identityFilePicker_(false)
                             : QFileDialog::getOpenFileName(this, tr("导入身份"), QString(), tr("AshDesk 身份 (*.ashid *.adid)"));
    if (file.isEmpty()) return;
    restartHostAfterImport_ = hostWasBusy;
    openImportIdentity(file);
}

void MainWindow::openImportIdentity(const QString &file) {
    importFilePath_ = file;
    importFileLabel_->setText(QFileInfo(file).fileName());
    importPass_->setText({});
    importError_->clear();
    importErrorRow_->hide();
    setStyleFlag(importPass_, "invalid", false);
    importRunning_ = false;
    importPass_->setEnabled(true);
    cancelImport_->setEnabled(true);
    confirmImport_->setEnabled(false);
    showSheet(importIdentitySheet_);
    importPass_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::closeImportIdentity() {
    if (importRunning_) return;
    importAfterHostStop_ = false;
    pendingImportFile_.clear();
    wipe(pendingImportPassphrase_);
    const bool shouldResumeHost = std::exchange(restartHostAfterImport_, false) && !closing_;
    importPass_->setText({});
    importFilePath_.clear();
    importErrorRow_->hide();
    setStyleFlag(importPass_, "invalid", false);
    closeOverlay();
    if (shouldResumeHost && !host_.busy()) {
        goOnline();
    }
}

void MainWindow::submitImportIdentity() {
    if (!confirmImport_->isEnabled() || importRunning_ || importFilePath_.isEmpty()) return;
    QString passphrase = importPass_->text();
    importRunning_ = true;
    importPass_->setEnabled(false);
    cancelImport_->setEnabled(false);
    confirmImport_->setEnabled(false);
    importErrorRow_->hide();
    setStyleFlag(importPass_, "invalid", false);
    if (host_.busy() && !host_.attached()) {
        restartHostAfterImport_ = true;
        pendingImportFile_ = importFilePath_;
        pendingImportPassphrase_ = passphrase;
        wipe(passphrase);
        importAfterHostStop_ = true;
        host_.stop();
        return;
    }
    runIdentityTransfer(false, importFilePath_, passphrase);
    wipe(passphrase);
}

void MainWindow::runIdentityTransfer(bool out, const QString &file, const QString &passphrase) {
    auto result = std::make_shared<CoreMessage>();
    runCoreTool(
        coreProgram(false), identityArguments(out, file, dataDirectory_),
        [result](const CoreMessage &reply) {
            if (reply.topic == "identity") {
                *result = reply;
            }
        },
        [this, out, result](int) {
            const QString why = result->value("text");
            if (out) {
                if (result->value("ok") == "1") {
                    message(tr("身份已导出（%1 个文件）。拿到这个文件和口令的人就能用这台电脑的设备代码和设备，收好")
                                .arg(result->value("n")));
                } else {
                    message(tr("身份没能导出：%1").arg(why.isEmpty() ? tr("核心没起来") : why));
                }
                return;
            }
            importRunning_ = false;
            importPass_->setEnabled(true);
            cancelImport_->setEnabled(true);
            confirmImport_->setEnabled(!importPass_->text().isEmpty());
            if (result->value("ok") == "1") {
                importPass_->setText({});
                importFilePath_.clear();
                closeOverlay();
                updateTotpButton();
                if (std::exchange(restartHostAfterImport_, false) && !closing_) {
                    goOnline();
                }
                message(tr("身份已导入（%1 个文件），原来的改名留底").arg(result->value("n")));
            } else {
                // 导入失败不关卡片，口令框标红并原位报错供直接重试
                const QString text = tr("身份没能导入：%1").arg(why.isEmpty() ? tr("核心没起来") : why);
                importError_->setText(text);
                importErrorRow_->show();
                setStyleFlag(importPass_, "invalid", true);
                importPass_->selectAll();
                importPass_->setFocus(Qt::OtherFocusReason);
            }
        },
        passphrase);
}

// 给“最近”列表与设备集合页标在线状态（H5-01）：交由 ProbeController 统一四层节流、退避、视口裁剪与串行探测
DeviceCollectionView::OnlineState MainWindow::toViewOnlineState(ProbeController::PresenceState state) {
    switch (state) {
    case ProbeController::PresenceState::Probing:
        return DeviceCollectionView::OnlineState::Probing;
    case ProbeController::PresenceState::Online:
        return DeviceCollectionView::OnlineState::Online;
    case ProbeController::PresenceState::Busy:
        return DeviceCollectionView::OnlineState::Busy;
    case ProbeController::PresenceState::Offline:
        return DeviceCollectionView::OnlineState::Offline;
    case ProbeController::PresenceState::Unknown:
        return DeviceCollectionView::OnlineState::Unknown;
    }
    return DeviceCollectionView::OnlineState::Probing;
}

QStringList MainWindow::collectViewportProbeTargets() const {
    const bool onDevices = pages_ && pages_->currentIndex() == kDevicesPage;
    if (onDevices && devTab_ == 3) return {};
    const BookTab tab = onDevices ? (devTab_ == 1   ? BookTab::DevicesFavorites
                                     : devTab_ == 2 ? BookTab::DevicesPaired
                                                    : BookTab::DevicesAll)
                                  : (homeTab_ == 1 ? BookTab::HomeFavorites : BookTab::HomeRecent);
    const QString search = onDevices ? (devSearch_ ? devSearch_->text() : QString())
                                     : (homeSearch_ ? homeSearch_->text() : QString());
    const GroupFilterState filter = onDevices ? groupFilter_ : GroupFilterState{};
    const QList<DeviceRecord> records = deviceBook_.query(tab, filter, search);

    QStringList targets;
    const auto appendTarget = [&](const DeviceRecord &rec) {
        if (rec.connectTarget.isEmpty()) return;
        const QString addr = probeAddress(rec.connectTarget);
        if (!addr.isEmpty() && !targets.contains(addr)) {
            targets.append(addr);
        }
    };

    DeviceCollectionView *view = onDevices ? devicesView_ : homeDevicesView_;
    if (records.size() > ProbeController::kMaxViewportProbe && view && view->scrollArea() &&
        view->scrollArea()->viewport() && view->scrollArea()->viewport()->height() > 0) {
        QWidget *viewport = view->scrollArea()->viewport();
        const QRect expanded = viewport->rect().adjusted(0, -viewport->height(), 0, viewport->height());
        for (const DeviceRecord &rec : records) {
            if (QWidget *row = view->rowWidget(rec.key); row && row->height() > 0) {
                const QPoint topLeft = row->mapTo(viewport, QPoint(0, 0));
                const QRect mapped(topLeft, row->size());
                if (mapped.intersects(expanded)) {
                    appendTarget(rec);
                    if (targets.size() >= ProbeController::kMaxViewportProbe) break;
                }
            }
        }
    }
    if (targets.isEmpty()) {
        for (const DeviceRecord &rec : records) {
            appendTarget(rec);
            if (targets.size() >= ProbeController::kMaxViewportProbe) break;
        }
    }
    return targets;
}

void MainWindow::syncProbeTargets(bool forceProbeNew) {
    probeController_.setActiveTargets(collectViewportProbeTargets(), forceProbeNew);
}

void MainWindow::updatePresencePolling() {
    const int page = pages_ ? pages_->currentIndex() : kHomePage;
    const bool onProbePage = (page == kHomePage) || (page == kDevicesPage && devTab_ != 3);
    const bool restoreGuard = restoreGuardTimer_.isValid() &&
                              restoreGuardTimer_.elapsed() < ProbeController::kRestoreGuardMs;
    const bool activeOrRestoring = windowFocused_ || restoreGuard;
    const bool allowed = !closing_ && !inTray_ && isVisible() && !isMinimized() && activeOrRestoring &&
                         onProbePage && !client_.busy();
    probeController_.setPollingAllowed(allowed);
}

void MainWindow::onProbeTargetsUpdated(const QStringList &addrs) {
    if (addrs.isEmpty()) return;
    const QSet<QString> changed(addrs.cbegin(), addrs.cend());
    const qint64 nowUnix = QDateTime::currentSecsSinceEpoch();
    bool matched = false;
    bool firstSeenObserved = false;
    const QList<DeviceRecord> records = deviceBook_.records();
    for (const DeviceRecord &rec : records) {
        if (rec.connectTarget.isEmpty()) continue;
        const QString addr = probeAddress(rec.connectTarget);
        if (!changed.contains(addr)) continue;
        const ProbeController::TargetEntry entry = probeController_.entryFor(addr);
        const bool isOnline = entry.state == ProbeController::PresenceState::Online ||
                              entry.state == ProbeController::PresenceState::Busy;
        const bool hadLastSeen = rec.lastSeenOnlineAt > 0;
        if (deviceBook_.updateOnlineState(rec.key, isOnline, entry.remoteName, nowUnix)) {
            if (isOnline) {
                lastSeenSaveDirty_ = true;
                if (!hadLastSeen) firstSeenObserved = true;
            }
        }
        matched = true;
    }
    for (const QString &addr : addrs) {
        const ProbeController::TargetEntry entry = probeController_.entryFor(addr);
        wakeController_.onProbeStateChanged(addr, entry.state);
    }
    if (lastSeenSaveDirty_) {
        persistLastSeenIfNeeded(firstSeenObserved);
    }
    if (matched) {
        refreshDeviceViews();
    }
}

void MainWindow::persistLastSeenIfNeeded(bool forceImmediate) {
    if (!lastSeenSaveDirty_) return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (!forceImmediate && lastLastSeenSaveMs_ > 0 && (nowMs - lastLastSeenSaveMs_) < 300000) {
        return;
    }
    if (deviceBook_.save(settings_)) {
        lastSeenSaveDirty_ = false;
        lastLastSeenSaveMs_ = nowMs;
    }
}

void MainWindow::refreshPaired() {
    const quint64 generation = ++pairedGeneration_;
    if (deviceBook_.records().isEmpty() && devicesView_ && devTab_ != 3) {
        pairedLoading_ = true;
        devicesView_->setLoading(true);
    }
    if (host_.busy()) {
        // 设备表在跑着的主机手里：问它，答复（@ui device … / @ui devices）在 hostMessage 里攒齐了再画
        host_.send(QStringLiteral("devices"));
        return;
    }
    const auto devices = std::make_shared<QList<CoreMessage>>();
    const QPointer<MainWindow> self(this);
    runHostTool(
        {"--devices", "--ui-control"},
        [devices](const CoreMessage &device) {
            if (device.topic == "device") devices->append(device);
        },
        [self, generation, devices](int code) {
            if (!self || generation != self->pairedGeneration_) return;
            self->pairedLoading_ = false;
            if (self->devicesView_) {
                self->devicesView_->setLoading(false);
                self->devicesView_->setEnabled(true);
            }
            if (code == 0) self->showPaired(*devices);
            else self->message(tr("读取已配对设备失败"));
        });
}

void MainWindow::showPaired(const QList<CoreMessage> &devices) {
    pairedLoading_ = false;
    if (devicesView_) devicesView_->setLoading(false);
    latestEnginePaired_ = devices;
    QList<PairedState> states;
    states.reserve(devices.size());
    int permanentCount = 0;
    for (const CoreMessage &device : devices) {
        PairedState st;
        st.id = device.value("id");
        st.engineName = device.value("name");
        st.permsMask = parsePermMask(device.value("perms"));
        st.pairedAt = device.value("paired").toLongLong();
        st.temp = device.value("temp") == "1";
        st.expiresUnix = device.value("expires").toLongLong();
        st.skipTotp = device.value("skip_totp") == "1";
        if (!st.temp) ++permanentCount;
        states.append(st);
    }
    permanentPairedCount_ = permanentCount;
    deviceBook_.applyEnginePaired(states);
    refreshDeviceViews();
    syncProbeTargets(false);
}

void MainWindow::refreshPairedTrustStates() {
    if (pages_->currentIndex() != kDevicesPage) return;
    if (!QFileInfo(coreProgram(true)).isExecutable() && !host_.attached()) return;
    refreshDeviceViews();
}

void MainWindow::openTrustPeriodDialog(const QString &id, const QString &name, qint64 expiresUnix, bool skipTotp) {
    trustDialogDeviceId_ = id;
    trustDialogDeviceName_ = name;
    trustPeriodTitle_->setText(tr("「%1」的信任期限").arg(name));
    const TrustDisplay cur = formatTrustState(false, expiresUnix, QDateTime::currentSecsSinceEpoch());
    trustPeriodCurrent_->setText(tr("现在：%1").arg(cur.text));
    const int idx = trustPeriodCombo_->findData(expiresUnix <= 0 ? 0 : kDefaultTrustDays);
    trustPeriodCombo_->setCurrentIndex(idx >= 0 ? idx : 1);
    trustPeriodPreview_->setText(formatTrustPreview(trustPeriodCombo_->currentData().toInt()));
    skipTotpSwitch_->setChecked(skipTotp);
    trustPeriodSheet_->setAccessibleName(trustPeriodTitle_->text());
    showSheet(trustPeriodSheet_);
    trustPeriodCombo_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::openPairingDialog() {
    if (closing_ || !pairingSheet_ || !pairingDialog_) return;
    const bool clientAvailable = QFileInfo(coreProgram(false)).isExecutable();
    const bool hostAvailable = QFileInfo(coreProgram(true)).isExecutable();
    if (!clientAvailable && !hostAvailable) return;
    pairingSucceededThisOpen_ = false;
    returnToPairingAfterPerm_ = false;
    const bool agentReady = !host_.attached() || (!serviceAgent_.isEmpty() && serviceAgent_ != QLatin1String("0"));
    showSheet(pairingSheet_);
    pairingDialog_->resetForOpen(hostAvailable, clientAvailable, host_.attached(), agentReady, permanentPairedCount_,
                                 options_.port, formatPermSpec(options_.defaultDevicePerms));
    pairingDialog_->defaultFocusWidget()->setFocus(Qt::OtherFocusReason);
}

void MainWindow::closePairingSheet() {
    if (lanScanTool_) {
        lanScanTool_->disconnect(this);
        lanScanTool_->stopWithin(std::chrono::milliseconds(100));
        lanScanTool_->deleteLater();
        lanScanTool_.clear();
    }
    if (pairTool_) {
        pairTool_->disconnect(this);
        pairTool_->stopWithin(std::chrono::milliseconds(100));
        pairTool_->deleteLater();
        pairTool_.clear();
    }
    if (pairingDialog_ && pairingDialog_->hasOpenShowRequest()) {
        if (host_.busy() && (!host_.attached() || (!serviceAgent_.isEmpty() && serviceAgent_ != QLatin1String("0")))) {
            host_.send(QStringLiteral("pair close"));
        }
        pairingDialog_->clearShowRequest();
    }
    returnToPairingAfterPerm_ = false;
    closeOverlay();
    if (std::exchange(pairingSucceededThisOpen_, false) && pages_->currentIndex() == kDevicesPage &&
        (QFileInfo(coreProgram(true)).isExecutable() || host_.attached())) {
        refreshPaired();
    }
}

void MainWindow::startLanScan() {
    if (!pairingDialog_) return;
    if (lanScanTool_) {
        lanScanTool_->disconnect(this);
        lanScanTool_->stopWithin(std::chrono::milliseconds(100));
        lanScanTool_->deleteLater();
        lanScanTool_.clear();
    }
    auto *tool = new CoreProcess(this);
    lanScanTool_ = tool;
    const auto hosts = std::make_shared<QList<LanHostEntry>>();
    auto *timeout = new QTimer(tool);
    timeout->setSingleShot(true);
    timeout->setInterval(5000);
    connect(timeout, &QTimer::timeout, tool, [tool] {
        tool->stopWithin(std::chrono::milliseconds(100));
    });
    connect(tool, &CoreProcess::message, this, [hosts](const CoreMessage &msg) {
        if (msg.topic != QLatin1String("lan")) return;
        LanHostEntry entry;
        entry.ip = msg.value(QStringLiteral("ip"));
        const int port = msg.value(QStringLiteral("port")).toInt();
        entry.port = port > 0 ? port : 44100;
        entry.name = msg.value(QStringLiteral("name"));
        entry.pairing = msg.value(QStringLiteral("pairing")) == QLatin1String("1");
        entry.temp = msg.value(QStringLiteral("temp")) == QLatin1String("1");
        if (!entry.ip.isEmpty()) hosts->append(entry);
    });
    connect(tool, &CoreProcess::finished, this, [this, tool, timeout, hosts](int code) {
        timeout->stop();
        if (lanScanTool_ == tool) lanScanTool_.clear();
        tool->deleteLater();
        if (pairingDialog_) pairingDialog_->onLanScanResult(*hosts, code);
    });
    if (!tool->start(coreProgram(false), {QStringLiteral("--lan-scan"), QStringLiteral("--ui-control")})) {
        timeout->stop();
        lanScanTool_.clear();
        tool->deleteLater();
        pairingDialog_->onLanScanResult({}, -1);
        return;
    }
    timeout->start();
}

void MainWindow::startClientPair(const Endpoint &endpoint, const QString &pairCode, const QString &totpCode) {
    if (!pairingDialog_) return;
    if (pairTool_) {
        pairTool_->disconnect(this);
        pairTool_->stopWithin(std::chrono::milliseconds(100));
        pairTool_->deleteLater();
        pairTool_.clear();
    }
    auto *tool = new CoreProcess(this);
    pairTool_ = tool;
    auto *timeout = new QTimer(tool);
    timeout->setSingleShot(true);
    // 25s: covers client's two 10s pairing rounds + 300ms discovery probe
    timeout->setInterval(25000);
    connect(timeout, &QTimer::timeout, tool, [tool] {
        tool->stopWithin(std::chrono::milliseconds(100));
    });
    connect(tool, &CoreProcess::message, this, [this, endpoint](const CoreMessage &msg) {
        if (!pairingDialog_) return;
        pairingDialog_->onPairClientLine(msg);
        if (msg.topic == QLatin1String("pair-client") && msg.value(QStringLiteral("ok")) == QLatin1String("1")) {
            pairingSucceededThisOpen_ = true;
            if (msg.value(QStringLiteral("temp")) != QLatin1String("1")) {
                const QString rawAddr = msg.value(QStringLiteral("addr"));
                saveFavoriteDevice(msg.value(QStringLiteral("name")), rawAddr.isEmpty() ? endpoint.address() : rawAddr);
            }
        }
    });
    connect(tool, &CoreProcess::finished, this, [this, tool, timeout](int code) {
        timeout->stop();
        if (pairTool_ == tool) pairTool_.clear();
        tool->deleteLater();
        if (pairingDialog_) pairingDialog_->onPairClientFinished(code);
    });
    connect(tool, &CoreProcess::launched, tool, [tool, totpCode] {
        if (!totpCode.isEmpty()) tool->send(totpCode);
    });
    QStringList args{QStringLiteral("--host"), endpoint.host, QStringLiteral("--port"),
                     QString::number(endpoint.port), QStringLiteral("--pair"), pairCode};
    if (!totpCode.isEmpty()) {
        args << QStringLiteral("--totp") << QStringLiteral("-");
    }
    args << QStringLiteral("--ui-control");
    pairingDialog_->onPairClientStarted();
    if (!tool->start(coreProgram(false), args)) {
        timeout->stop();
        pairTool_.clear();
        tool->deleteLater();
        pairingDialog_->onPairClientFinished(-1);
        return;
    }
    timeout->start();
}

void MainWindow::saveFavoriteDevice(const QString &name, const QString &rawAddress) {
    const NormalizedDeviceKey norm = normalizeDeviceKey(rawAddress, options_.port);
    if (!norm.valid) return;
    if (const DeviceRecord *existing = deviceBook_.findByKey(norm.key)) {
        if (!existing->favorite) {
            deviceBook_.setFavorite(existing->key, true);
            deviceBook_.save(settings_);
            refreshDeviceViews();
        }
        return;
    }
    const QString key = deviceBook_.upsertManual(norm.connectTarget, options_.port, name.trimmed(), {});
    if (!key.isEmpty()) {
        deviceBook_.setFavorite(key, true);
        deviceBook_.save(settings_);
        refreshDeviceViews();
        syncProbeTargets(false);
        probeController_.probeNow({probeAddress(norm.connectTarget)}, ProbeController::ProbeReason::UserAddedDevice);
    }
}

void MainWindow::openDevicePermissionsDialog(const QString &id, const QString &name, const QString &permsSpec) {
    permDialogDeviceId_ = id;
    devicePermTitle_->setText(tr("「%1」的权限").arg(name));
    devicePermPicker_->setPermissions(parsePermMask(permsSpec));
    devicePermSheet_->setAccessibleName(devicePermTitle_->text());
    showSheet(devicePermSheet_);
    if (auto *preset = devicePermPicker_->findChild<QPushButton *>("presetFull")) {
        preset->setFocus(Qt::OtherFocusReason);
    } else {
        savePerm_->setFocus(Qt::OtherFocusReason);
    }
}

// 改权限 / 改信任期限：说一句结果，再按设备表的实际内容重画列表；重画完（refreshPaired）之前列表不可点。
// 主机在跑就把命令发给它（答复到了走 pairedChanged），没在跑另起一个带 --device-perm / --device-trust 的主机核心
void MainWindow::changePaired(const QStringList &command, const QString &succeeded, const QString &failed) {
    ++pairedGeneration_;
    if (devicesView_) devicesView_->setEnabled(false);
    if (host_.busy()) {
        pairedSucceeded_ = succeeded;
        pairedFailed_ = failed;
        host_.send(command.join(u' '));
        return;
    }
    QStringList arguments = command;
    arguments[0].prepend(QStringLiteral("--"));
    const QPointer<MainWindow> self(this);
    runHostTool(arguments, {}, [self, succeeded, failed](int code) {
        if (!self) return;
        self->message(code == 0 ? succeeded : failed);
        self->refreshPaired();
    });
}

void MainWindow::pairedChanged(const CoreMessage &result) {
    const QString error = result.value("error");
    // 吊销时设备表存不下来：主机已经把它从内存里的表删了、正连着也断开了，只是重启后会读回旧表
    message(result.value("ok") == "1"                         ? pairedSucceeded_
            : error == "store" && result.topic == "revoked"   ? tr("已吊销，但设备表没能保存，主机重启后这台设备会回来")
            : error == "none"                                 ? tr("设备表里已经没有这台设备")
                                                              : pairedFailed_);
    refreshPaired();
}

MainWindow::NetdiagInputs MainWindow::currentNetdiagInputs() const {
    return {options_.port, options_.numberHost ? signalServer(options_) : options_.rendezvous.trimmed(),
            options_.relayServer.trimmed(), effectiveServerKey(options_),
            options_.proxyType, options_.proxyAddress.trimmed(), options_.proxyUsername.trimmed(),
            options_.proxyPasswordSaved, options_.useWebSocket, options_.disableUdp, options_.allowInsecureTls};
}

void MainWindow::setNetdiagVerdict(const QString &level, const QString &text) {
    netdiagVerdict_->setText(text);
    netdiagVerdictBanner_->setProperty("level", level);
    netdiagVerdictBanner_->style()->unpolish(netdiagVerdictBanner_);
    netdiagVerdictBanner_->style()->polish(netdiagVerdictBanner_);
    netdiagVerdict_->setProperty("level", level);
    netdiagVerdict_->style()->unpolish(netdiagVerdict_);
    netdiagVerdict_->style()->polish(netdiagVerdict_);
    netdiagVerdictBanner_->show();
}

void MainWindow::runNetdiag() {
    netdiagCompleted_ = false;
    netdiagRunning_ = true;
    lastNetdiagInputs_ = currentNetdiagInputs();
    netdiagReported_.clear();
    netdiagReportedOk_.clear();
    netdiagSummary_.clear();
    netdiagVerdict_->clear();
    netdiagVerdictBanner_->hide();
    netdiag_->setText(tr("诊断中…"));
    netdiagNote_->setText(tr("正在检查…"));
    updateProcesses();

    for (size_t i = 0; i < kCoreDiagKeys.size(); ++i) {
        const QString key(kCoreDiagKeys[i]);
        if (DiagStatusIcon *icon = netdiagIcons_.value(key)) {
            icon->setState(i == 0 ? DiagStatusIcon::State::Pending : DiagStatusIcon::State::Neutral);
        }
        if (QLabel *target = netdiagValues_.value(key)) {
            target->setText(i == 0 ? tr("检查中") : tr("等待"));
        }
    }

    QString firewallProgram = coreProgram(true);
    if (host_.attached()) {
        const QString svcProg = serviceProgram(serviceCommandLine(serviceName_));
        if (!svcProg.isEmpty()) {
            const QString candidate = QDir(QFileInfo(svcProg).absolutePath()).filePath(QFileInfo(firewallProgram).fileName());
            if (QFileInfo::exists(candidate)) firewallProgram = candidate;
        }
    }
    const FirewallRule rule = hostFirewallRule(firewallProgram);
    const bool fwOk = rule == FirewallRule::Allowed;
    const QString fwText = fwOk                          ? tr("已放行")
                         : rule == FirewallRule::Missing ? tr("没有放行主机核心的 AshDesk 规则")
                                                         : tr("无法查询");
    showDiagItem(QStringLiteral("firewall"), fwOk, fwText);
    netdiagSummary_ << QStringLiteral("[netdiag] firewall ok=%1 value=%2").arg(fwOk ? 1 : 0).arg(fwText);

    QStringList arguments{"--netdiag", "--port", QString::number(lastNetdiagInputs_.port), "--ui-control"};
    const QString server = lastNetdiagInputs_.server;
    if (!server.isEmpty()) {
        arguments << "--rendezvous" << server;
    }
    if (!lastNetdiagInputs_.relay.isEmpty()) {
        arguments << "--relay" << lastNetdiagInputs_.relay;
    }
    if (!lastNetdiagInputs_.serverKey.isEmpty()) {
        arguments << "--server-key" << lastNetdiagInputs_.serverKey;
    }
    appendProxyArguments(arguments, options_,
                         QDir::toNativeSeparators(QDir(dataDirectory_).filePath(QStringLiteral("proxy.dpapi"))));
    appendTransportArguments(arguments, options_);
    runHostTool(
        arguments,
        [this, server](const CoreMessage &diag) {
            if (diag.topic == "server-key") {
                serverKeyWrong_ = (diag.value("ok") == QLatin1String("0"));
                updateServerKeyState();
                return;
            }
            if (diag.topic != "diag") return;
            const QString item = diag.value("item");
            if (item != "verdict") {
                bool ok = diag.value("ok") == "1";
                QString value = diag.value("value");
                if (item == QLatin1String("portmap") && !ok) {
                    // 诊断不去改路由器上的映射（会和被控端那条打架）：照开关和被控端报的状态说
                    const auto [text, tone] = portMapStatus();
                    ok = qstrcmp(tone, "ok") == 0;
                    value = !portMapUsable(options_) ? tr("现在的连接方式用不上：要打开「允许用设备代码连接」，并且没用 WebSocket、联网代理或禁用 UDP")
                            : !options_.portMap        ? tr("没开（在「高级设置 → 传输」里可以打开）")
                            : text.isEmpty()           ? tr("开着，被控端还没报状态")
                                                       : text;
                }
                showDiagItem(item, ok, value);
                if (!netdiagReported_.contains(item)) netdiagReported_.append(item);
                netdiagReportedOk_.insert(item, ok);
                netdiagSummary_ << QStringLiteral("[netdiag] %1 ok=%2 value=%3")
                                       .arg(item, ok ? QStringLiteral("1") : QStringLiteral("0"), value);
                for (const QLatin1StringView key : kCoreDiagKeys) {
                    const QString name(key);
                    if (netdiagReported_.contains(name)) continue;
                    if (DiagStatusIcon *icon = netdiagIcons_.value(name)) icon->setState(DiagStatusIcon::State::Pending);
                    if (QLabel *target = netdiagValues_.value(name)) target->setText(tr("检查中"));
                    break;
                }
                return;
            }
            const QString verdict = diag.value("value");
            QString level = diag.value("level");
            if (level != "good" && level != "warn" && level != "info" && level != "err") {
                const bool natOk = netdiagReportedOk_.value(QStringLiteral("nat"), false);
                const bool serverPassed = !server.isEmpty();
                level = verdict == "direct" ? QStringLiteral("good")
                      : verdict == "tcp"    ? QStringLiteral("warn")
                      : verdict == "relay"  ? (natOk ? QStringLiteral("warn") : QStringLiteral("info"))
                                            : (serverPassed ? QStringLiteral("err") : QStringLiteral("info"));
            }
            const QString reason = diag.value("reason");
            QString text;
            if (reason == "direct") {
                text = tr("可以直连：UDP 能出去，NAT 是锥形，经信令打洞就能连上");
            } else if (reason == "symmetric") {
                text = tr("多半只能中转：本机在对称型 NAT 后面，对端也是对称型时打不通");
            } else if (reason == "nat_unknown") {
                text = tr("UDP 能出去，但 NAT 类型没测出来：先按中转算，打得通会自动切直连");
            } else if (reason == "tcp_only") {
                text = (options_.useWebSocket || options_.disableUdp) && !diag.value("text").isEmpty()
                           ? diag.value("text")
                           : tr("只能 TCP 中转：UDP 出不去，TCP 连得上信令服务");
            } else if (reason == "unreachable") {
                text = tr("信令服务连不上：UDP、TCP 都没有回音，检查地址、端口和防火墙");
            } else if (reason == "no_server") {
                text = tr("没填信令服务器：判断不了能不能直连，只能在同一个局域网里按地址连");
            } else if (reason == "key_wrong") {
                level = QStringLiteral("err");
                text = tr("服务器密钥不对，已停止连接");
                serverKeyWrong_ = true;
                updateServerKeyState();
            } else if (!diag.value("text").isEmpty()) {
                text = diag.value("text");
            } else {
                text = verdict == "direct" ? tr("可以直连")
                     : verdict == "relay"  ? tr("需要经中转连接")
                     : verdict == "tcp"    ? tr("只能走 TCP 中转")
                                           : tr("无法判断");
            }
            setNetdiagVerdict(level, text);
            netdiagSummary_ << QStringLiteral("[netdiag] verdict value=%1 level=%2 reason=%3").arg(verdict, level, reason);
        },
        [this](int) {
            for (const QLatin1StringView key : kCoreDiagKeys) {
                const QString name(key);
                if (netdiagReported_.contains(name)) continue;
                if (DiagStatusIcon *icon = netdiagIcons_.value(name)) icon->setState(DiagStatusIcon::State::Neutral);
                if (QLabel *target = netdiagValues_.value(name)) target->setText(QStringLiteral("—"));
            }
            if (netdiagVerdict_->text().isEmpty()) {
                setNetdiagVerdict(QStringLiteral("err"), tr("诊断没有完成"));
                netdiagSummary_ << QStringLiteral("[netdiag] verdict incomplete");
            }
            appendUiLog(hostLogLines_, netdiagSummary_.join(u'\n') + u'\n');
            netdiagRunning_ = false;
            netdiagCompleted_ = true;
            netdiag_->setText(tr("重新诊断"));
            netdiagNote_->setText(currentNetdiagInputs() == lastNetdiagInputs_
                                      ? tr("刚刚检查完")
                                      : tr("网络或传输设置已更改，请重新诊断"));
            updateProcesses();
        });
}

void MainWindow::showDiagItem(const QString &item, bool ok, const QString &value) {
    if (DiagStatusIcon *icon = netdiagIcons_.value(item)) {
        icon->setState(ok ? DiagStatusIcon::State::Ok : DiagStatusIcon::State::Bad);
    }
    if (QLabel *target = netdiagValues_.value(item)) target->setText(value);
}

void MainWindow::showStatus() {
    QString phase = clientPhaseText(clientPhase_, clientPath_, clientWs_);
    if (clientPortMapHint_ && clientPhase_ == QLatin1String("stream") && clientPath_ == QLatin1String("relay") && !clientWs_) {
        phase += QStringLiteral(" · ") + tr("对方打开端口映射后也许能直连");
    }
    const bool ended = clientErrorCode_ == kSessionEnded;
    // 没在连、上回也是好好退出的，这一行就空着。没带密码的试连那一会儿也空着：对方不认得这台设备的话，
    // 核心问一下信令服务（几十毫秒，信令服务不回话时一秒多）就退出、弹密码框，还不算在连
    const bool idle = phase.isEmpty() && clientError_.isEmpty() && !client_.busy() && clientExit_ == 0;
    clientStatus_->setText(idle || numberTrial_                            ? QString()
                           : phase.isEmpty() && clientError_.isEmpty() ? client_.status()
                           : phase.isEmpty() && ended                  ? clientError_
                           : phase.isEmpty()                           ? tr("连接失败：%1").arg(clientError_)
                           : clientError_.isEmpty()                    ? phase
                                                                       : phase + QStringLiteral(" · ") + clientError_);
    clientStatus_->setVisible(!clientStatus_->text().isEmpty());
    status_->setVisible(!clientStatus_->text().isEmpty() || !message_->text().isEmpty());
    const bool service = host_.attached();
    const bool serviceStarting = service && serviceAgent_ == QLatin1String("0");
    const bool hostRunning = (host_.busy() || !hostPhase_.isEmpty()) && !serviceStarting;
    const bool hasHostCore = QFileInfo(coreProgram(true)).isExecutable() || hostRunning || service;
    const bool controlled = hostRunning && hostPhase_ == QLatin1String("stream");
    if (!hasHostCore) {
        hostStatusDot_->setState(HostStatusDot::State::Off);
        hostStatus_->setText(tr("这台电脑只作控制端，不接受来访"));
        hostModeChip_->hide();
        startHost_->hide();
        hostCardLink_->hide();
    } else if (!hostRunning) {
        hostStatusDot_->setState(HostStatusDot::State::Err);
        hostStatus_->setText(tr("主机没在运行，别人连不进来"));
        hostModeChip_->hide();
        startHost_->setVisible(!service);
        hostCardLinkTarget_ = HostCardLinkTarget::Permissions;
        hostCardLink_->setText(tr("被控设置"));
        hostCardLink_->show();
    } else if (controlled) {
        hostStatusDot_->setState(HostStatusDot::State::Ok);
        hostStatus_->setText(tr("被控中"));
        hostModeChip_->hide();
        startHost_->hide();
        hostCardLinkTarget_ = HostCardLinkTarget::Permissions;
        hostCardLink_->setText(tr("被控设置"));
        hostCardLink_->show();
    } else if (hostPhase_ == QLatin1String("negotiate")) {
        hostStatusDot_->setState(HostStatusDot::State::Ok);
        hostStatus_->setText(tr("正在连接"));
        hostModeChip_->hide();
        startHost_->hide();
        hostCardLinkTarget_ = HostCardLinkTarget::Permissions;
        hostCardLink_->setText(tr("被控设置"));
        hostCardLink_->show();
    } else if (!service && hostPhase_.isEmpty()) {
        hostStatusDot_->setState(HostStatusDot::State::Ok);
        hostStatus_->setText(host_.status().isEmpty() ? tr("正在启动主机…") : host_.status());
        hostModeChip_->hide();
        startHost_->hide();
        hostCardLinkTarget_ = HostCardLinkTarget::Permissions;
        hostCardLink_->setText(tr("被控设置"));
        hostCardLink_->show();
    } else if (!hostAccepting_) {
        hostStatusDot_->setState(HostStatusDot::State::Off);
        hostStatus_->setText(tr("已关闭远程控制，别人连不进来"));
        hostModeChip_->hide();
        startHost_->hide();
#ifdef Q_OS_WIN
        if (!service) {
            hostCardLinkTarget_ = HostCardLinkTarget::Security;
            hostCardLink_->setText(tr("装成系统服务"));
        } else {
            hostCardLinkTarget_ = HostCardLinkTarget::Permissions;
            hostCardLink_->setText(tr("被控设置"));
        }
#else
        hostCardLinkTarget_ = HostCardLinkTarget::Permissions;
        hostCardLink_->setText(tr("被控设置"));
#endif
        hostCardLink_->show();
    } else {
        hostStatusDot_->setState(HostStatusDot::State::Ok);
        hostStatus_->setText(tr("主机运行中"));
        hostModeChip_->setText(service ? tr("系统服务 · 锁屏和重启后也能连") : tr("随程序运行 · 锁屏和重启后连不上"));
        hostModeChip_->show();
        startHost_->hide();
#ifdef Q_OS_WIN
        if (!service) {
            hostCardLinkTarget_ = HostCardLinkTarget::Security;
            hostCardLink_->setText(tr("装成系统服务"));
        } else {
            hostCardLinkTarget_ = HostCardLinkTarget::Permissions;
            hostCardLink_->setText(tr("被控设置"));
        }
#else
        hostCardLinkTarget_ = HostCardLinkTarget::Permissions;
        hostCardLink_->setText(tr("被控设置"));
#endif
        hostCardLink_->show();
    }
    hostDetail_->setText(controlled ? permissionSummary(hostPerms_) : QString());
    hostDetail_->setVisible(controlled);
    // 被控中下面：用着虚拟屏、对方的设备名、对方的地址（不带端口），一行一项。中转时 peer 是中转服务器的地址（TCP 中转时是
    // 本机回环上的隧道口），不写它；手里的 peer 不是直连时拿到的（先中转后打通、中途接上服务），只写「直连」。线路要等 stats 报上来。
    // 虚拟屏只在开采集时报，传文件、转发端口的会话没有画面，紧跟在用过虚拟屏的会话后面也不写
    const bool screen = hostSessionType_ != QLatin1String("files") && hostSessionType_ != QLatin1String("forward");
    QStringList peerLines;
    if (controlled) {
        if (screen && screenSourceState_ == ScreenSourceState::Virtual) peerLines << tr("使用虚拟屏");
        if (const QString name = hostPeerName_.trimmed(); !name.isEmpty()) peerLines << name;
        if (hostPath_ == QLatin1String("relay")) {
            peerLines << tr("经中转");
        } else if (hostPath_ == QLatin1String("tcp")) {
            peerLines << tr("经 TCP 中转");
        } else if (hostPath_ == QLatin1String("direct") && !hostPeerDirect_) {
            peerLines << tr("直连");
        } else if (hostPath_ == QLatin1String("direct")) {
            QString address = hostPeer_;
            if (address.startsWith(u'[')) {
                address = address.mid(1, address.indexOf(u']') - 1);   // [IPv6]:端口
            } else if (address.count(u':') == 1) {
                address.truncate(address.indexOf(u':'));
            }
            if (!address.isEmpty()) peerLines << address;
        }
    }
    hostPeerLines_->setText(peerLines.join(QLatin1Char('\n')));
    hostPeerLines_->setVisible(!peerLines.isEmpty());
    if (hostSessionDuration_) {
        const quint64 secs =
            hostDurationSec_ > 0
                ? hostDurationSec_
                : (hostSessionClock_.isValid() ? static_cast<quint64>(qMax<qint64>(0, hostSessionClock_.elapsed() / 1000))
                                               : 0ULL);
        const quint64 hours = secs / 3600ULL;
        const quint64 mins = (secs % 3600ULL) / 60ULL;
        const quint64 remSecs = secs % 60ULL;
        const QString dur = hours > 0
                                ? QStringLiteral("%1:%2:%3")
                                      .arg(hours)
                                      .arg(mins, 2, 10, QLatin1Char('0'))
                                      .arg(remSecs, 2, 10, QLatin1Char('0'))
                                : QStringLiteral("%1:%2")
                                      .arg(mins, 2, 10, QLatin1Char('0'))
                                      .arg(remSecs, 2, 10, QLatin1Char('0'));
        hostSessionDuration_->setText(controlled ? tr("时长 %1").arg(dur) : QString());
        hostSessionDuration_->setVisible(controlled);
    }
    trustDevice_->setVisible(!hostTrustDevice_.isEmpty());
    sessionPermsBtn_->setVisible(controlled);
    if (pauseHostInputBtn_) {
        pauseHostInputBtn_->setText(hostPaused_ ? tr("恢复对方键鼠") : tr("暂停对方键鼠"));
        pauseHostInputBtn_->setVisible(controlled && screen);
    }
    if (controlled) {
        refreshSessionPermDialog();
    } else if (sessionPermSheet_ && !sessionPermSheet_->isHidden()) {
        closeOverlay();
    }
    railStatus_->setState(railState());
    updateTray();
}

void MainWindow::updateTraySessionDuration() {
    if (!tray_) return;
    const bool controlled = hostPhase_ == QLatin1String("stream") && !(host_.attached() && serviceAgent_ == QLatin1String("0"));
    if (!controlled) return;
    const quint64 secs =
        hostDurationSec_ > 0
            ? hostDurationSec_
            : (hostSessionClock_.isValid() ? static_cast<quint64>(qMax<qint64>(0, hostSessionClock_.elapsed() / 1000))
                                           : 0ULL);
    const quint64 hours = secs / 3600ULL;
    const quint64 mins = (secs % 3600ULL) / 60ULL;
    const quint64 remSecs = secs % 60ULL;
    const QString dur = hours > 0
                            ? QStringLiteral("%1:%2:%3")
                                  .arg(hours)
                                  .arg(mins, 2, 10, QLatin1Char('0'))
                                  .arg(remSecs, 2, 10, QLatin1Char('0'))
                            : QStringLiteral("%1:%2")
                                  .arg(mins, 2, 10, QLatin1Char('0'))
                                  .arg(remSecs, 2, 10, QLatin1Char('0'));
    const QString peer = hostPeerName_.trimmed().isEmpty() ? hostPeer_ : hostPeerName_.trimmed();
    const QString lineText = tr("%1 正在控制 · %2").arg(peer, dur);
    if (traySessionHeader_) traySessionHeader_->setText(lineText);
    if (traySessionLabel_) traySessionLabel_->setText(lineText);
}

void MainWindow::updateTray() {
    if (!tray_) return;
    const bool service = host_.attached();
    const bool serviceStarting = service && serviceAgent_ == QLatin1String("0");
    const bool hostRunning = host_.busy() && !serviceStarting;
    const bool controlled = hostRunning && hostPhase_ == QLatin1String("stream");

    // 头部状态
    QString headerState;
    HostStatusDot::State headerDot = HostStatusDot::State::Off;
    if (!hostRunning) {
        headerDot = HostStatusDot::State::Err;
        headerState = tr("主机没在运行，别人连不进来");
    } else if (!hostAccepting_) {
        headerDot = HostStatusDot::State::Off;
        headerState = tr("已关闭远程控制，别人连不进来");
    } else {
        headerDot = HostStatusDot::State::Ok;
        headerState = !hostNumber_.isEmpty() ? tr("主机运行中 · %1").arg(groupDigits(hostNumber_)) : tr("主机运行中");
    }
    if (trayHeader_) trayHeader_->setText(headerState);
    if (trayHeaderDot_) trayHeaderDot_->setState(headerDot);
    if (trayHostStateLabel_) {
        trayHostStateLabel_->setText(headerState);
        const bool offline = hostOnline_ == false;
        if (trayHostStateLabel_->property("offline").toBool() != offline) {
            trayHostStateLabel_->setProperty("offline", offline);
            trayHostStateLabel_->style()->unpolish(trayHostStateLabel_);
            trayHostStateLabel_->style()->polish(trayHostStateLabel_);
        }
    }

    // 自适应复制项
    if (trayCopy_) {
        const bool hasCode = !hostNumber_.isEmpty();
        trayCopy_->setEnabled(hasCode);
        trayCopy_->setText(hasCode && !hostPassword_.isEmpty() ? tr("复制设备代码和密码") : tr("复制设备代码"));
    }

    // 被控会话四项动态分组（空闲时整组收起隐藏，保持 isEnabled 与 isVisible 一致）
    if (traySessionSep_) traySessionSep_->setVisible(controlled);
    if (traySessionHeader_) traySessionHeader_->setVisible(controlled);
    if (trayViewSession_) {
        trayViewSession_->setVisible(controlled);
        trayViewSession_->setEnabled(controlled);
    }
    if (trayTrust_) trayTrust_->setVisible(controlled && !hostTrustDevice_.isEmpty());
    if (trayPermissions_) {
        trayPermissions_->menuAction()->setVisible(controlled);
        trayPermissions_->setEnabled(controlled && !hostGranted_.isEmpty());
        const QList<QAction *> revocable = trayPermissions_->actions();
        for (QAction *action : revocable) action->setChecked(hostPerms_.contains(action->data().toString()));
    }
    if (trayDisconnect_) {
        trayDisconnect_->setVisible(controlled);
        trayDisconnect_->setEnabled(controlled);
    }
    if (controlled) {
        updateTraySessionDuration();
    }

    if (trayAllowRemote_) {
        const QSignalBlocker block(trayAllowRemote_);
        trayAllowRemote_->setChecked(hostAccepting_);
        trayAllowRemote_->setEnabled(!hostAcceptCapabilityTimedOut_ && hostRunning && !closing_);
    }

    // 事件驱动差量更新悬停提示
    QString tip;
    if (controlled) {
        const QString peer = hostPeerName_.trimmed().isEmpty() ? hostPeer_ : hostPeerName_.trimmed();
        tip = tr("AshDesk · 1 个会话 · %1 正在控制").arg(peer);
    } else if (serviceStarting) {
        tip = tr("AshDesk · 主机没在运行，别人连不进来");
    } else if (!hostAccepting_) {
        tip = tr("AshDesk · 已关闭远程控制，别人连不进来");
    } else if (!hostNumber_.isEmpty()) {
        tip = tr("AshDesk · 主机运行中 · %1").arg(groupDigits(hostNumber_));
    } else {
        tip = tr("AshDesk · 主机运行中");
    }
    if (tip != lastTrayTooltip_) {
        lastTrayTooltip_ = tip;
        tray_->setToolTip(tip);
    }
    if (trayControlled_ != controlled) tray_->setIcon(trayIcon(controlled));
    trayControlled_ = controlled;
    tray_->setVisible(host_.busy());
}

// 从上往下第一条对上的算数
RailStatus::State MainWindow::railState() const {
    using State = RailStatus::State;
    // 服务报 agent=0：代理刚退出、熔断中或者没有控制台会话，主机这时没在跑
    if (!host_.busy() || (host_.attached() && serviceAgent_ == "0")) return State::Stopped;
    if (!hostAccepting_) return State::Off;
    if (hostOnline_ == false) return State::Offline;
    if (host_.attached()) {
        // 服务的主机按装服务时的参数跑，这里不知道它开没开设备代码：报了号码的等 online=1，没报号码就报了阶段的是没开。
        // 刚换了代理、号码和阶段都还没报的也算还在登记
        return hostOnline_ == true || (hostNumber_.isEmpty() && !hostPhase_.isEmpty()) ? State::ServiceOn
                                                                                       : State::Reconnecting;
    }
    if (!appliedHostArgs_.contains(QStringLiteral("--number"))) return State::ReadyLan;
    return hostOnline_ == true ? State::Ready : State::Reconnecting;
}

bool MainWindow::authenticationReady() {
    if (options_.authentication == 1 && !QFileInfo(options_.keyFile).isFile()) {
        message(tr("请先在高级设置 → 安全中选择有效的密钥文件。"));
        return false;
    }
    return true;
}

QString MainWindow::coreProgram(bool host) const {
    QString name = host ? "adrd_host" : "adrd_client";
#ifdef Q_OS_WIN
    name += ".exe";
#endif
    return QDir(coreDirectory_).filePath(name);
}

QString MainWindow::updaterProgram() const {
    QString name = QStringLiteral("ashdesk_update");
#ifdef Q_OS_WIN
    name += QLatin1String(".exe");
#endif
    return QDir(coreDirectory_).filePath(name);
}

void MainWindow::buildAboutSection(QVBoxLayout *about) {
    auto *verRow = new QHBoxLayout;
    verRow->setSpacing(16);
    auto *left = new QVBoxLayout;
    left->setContentsMargins(0, 4, 0, 4);
    left->setSpacing(2);
    aboutVersionLabel_ = label(QStringLiteral("AshDesk %1").arg(QStringLiteral(ASHDESK_VERSION_STRING)), "aboutVersionLabel");
    aboutCheckNote_ = label({}, "aboutCheckNote");
    aboutCheckNote_->setProperty("role", "subtitle");
    aboutCheckNote_->hide();
    checkUpdateBtn_ = button(tr("检查更新"), "checkUpdateBtn");
    aboutVersionLabel_->setBuddy(checkUpdateBtn_);
    left->addWidget(aboutVersionLabel_);
    left->addWidget(aboutCheckNote_);
    verRow->addLayout(left, 1);
    verRow->addWidget(checkUpdateBtn_, 0, Qt::AlignVCenter);
    about->addLayout(verRow);

    auto buildToggleRow = [](QVBoxLayout *parent, const QString &objName, const QString &title, const QString &subtitle,
                             bool checked, QWidget *&rowOut, QCheckBox *&toggleOut) {
        rowOut = new QWidget;
        auto *layout = new QHBoxLayout(rowOut);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(16);
        auto *textCol = new QVBoxLayout;
        textCol->setContentsMargins(0, 4, 0, 4);
        textCol->setSpacing(2);
        auto *titleLabel = label(title);
        auto *subLabel = label(subtitle);
        subLabel->setProperty("role", "subtitle");
        textCol->addWidget(titleLabel);
        textCol->addWidget(subLabel);
        toggleOut = toggleSwitch(objName, QString(), checked);
        toggleOut->setAccessibleName(title);
        toggleOut->setAccessibleDescription(subtitle);
        titleLabel->setBuddy(toggleOut);
        layout->addLayout(textCol, 1);
        layout->addWidget(toggleOut, 0, Qt::AlignVCenter);
        parent->addWidget(rowOut);
    };

    buildToggleRow(about, "autoCheckUpdateToggle", tr("自动检查更新"), tr("关着时，只有点「检查更新」才会联网"),
                   options_.autoCheckUpdate, autoCheckUpdateRow_, autoCheckUpdateToggle_);
    buildToggleRow(about, "autoAfterSessionToggle", tr("会话结束后自动更新"), tr("更新不会在会话中途安装"),
                   options_.autoUpdateAfterSession, autoAfterSessionRow_, autoAfterSessionToggle_);

    connect(checkUpdateBtn_, &QPushButton::clicked, this, [this] {
        if (!updateController_.hasUpdater() || !updateController_.unsupportedMinVersion().isEmpty()) {
            openExternalUrl(QUrl(QStringLiteral("https://github.com/mrQzs/AshDesk/releases/latest")));
            return;
        }
        updateController_.checkManually();
    });
}

void MainWindow::syncUpdateUi() {
    const bool hasUpdater = updateController_.hasUpdater();
    if (autoCheckUpdateRow_) autoCheckUpdateRow_->setVisible(hasUpdater);
    if (autoAfterSessionRow_) autoAfterSessionRow_->setVisible(hasUpdater);
    if (autoCheckUpdateToggle_) autoCheckUpdateToggle_->setVisible(hasUpdater);
    if (autoAfterSessionToggle_) autoAfterSessionToggle_->setVisible(hasUpdater);

    const UpdateController::State st = updateController_.state();
    if (checkUpdateBtn_) {
        const bool checking = (st == UpdateController::State::Checking);
        const bool busy = (checking || st == UpdateController::State::Downloading || st == UpdateController::State::Applying);
        checkUpdateBtn_->setEnabled(!busy);
        if (checking) {
            checkUpdateBtn_->setText(tr("正在检查…"));
        } else if (!updateController_.unsupportedMinVersion().isEmpty()) {
            checkUpdateBtn_->setText(tr("打开下载页"));
        } else {
            checkUpdateBtn_->setText(tr("检查更新"));
        }
    }
    if (aboutCheckNote_) {
        const QString note = updateController_.checkNote();
        aboutCheckNote_->setText(note);
        aboutCheckNote_->setVisible(!note.isEmpty());
        setStyleProperty(aboutCheckNote_, "tone", updateController_.checkNoteTone());
    }

    if (updatePill_) {
        QString pillText;
        QString pillTone;
        QString pillTip;
        bool pillVisible = false;
        bool pillEnabled = false;
        bool showBar = false;
        switch (st) {
        case UpdateController::State::Downloading: {
            const int pct = updateController_.progressPercent();
            pillText = tr("正在下载新版本 %1%").arg(pct);
            pillTone = QStringLiteral("downloading");
            pillVisible = true;
            showBar = true;
            if (updatePillBar_) updatePillBar_->setValue(pct);
            break;
        }
        case UpdateController::State::ReadyToInstall:
            pillText = tr("有新版本 · 重启并更新");
            pillTone = QStringLiteral("ready");
            pillTip = tr("更新会在下次没有会话时自动安装");
            pillVisible = true;
            pillEnabled = true;
            break;
        case UpdateController::State::WaitingForSessionEnd:
            pillText = tr("会话结束后更新");
            pillTone = QStringLiteral("wait");
            pillTip = tr("会话结束后将自动重启并更新");
            pillVisible = true;
            pillEnabled = true;
            break;
        case UpdateController::State::DownloadError:
            pillText = tr("新版本下载失败 · 重试");
            pillTone = QStringLiteral("err");
            pillTip = updateController_.errorDetail().isEmpty() ? tr("连不上更新服务器") : updateController_.errorDetail();
            pillVisible = true;
            pillEnabled = true;
            break;
        case UpdateController::State::Idle:
        case UpdateController::State::Checking:
        case UpdateController::State::VerifyFailed:
        case UpdateController::State::Applying:
            break;
        }
        updatePill_->setText(pillText);
        updatePill_->setAccessibleName(pillText);
        updatePill_->setToolTip(pillTip);
        updatePill_->setEnabled(pillEnabled);
        setStyleProperty(updatePill_, "tone", pillTone);
        if (updatePillBar_) updatePillBar_->setVisible(showBar);
        updatePill_->setVisible(pillVisible);
        if (pillVisible) repositionFloatingUpdateWidgets();
    }

    if (trayUpdate_) {
        switch (st) {
        case UpdateController::State::Downloading:
            trayUpdate_->setText(tr("正在下载新版本 %1%").arg(updateController_.progressPercent()));
            trayUpdate_->setEnabled(false);
            trayUpdate_->setVisible(true);
            break;
        case UpdateController::State::ReadyToInstall:
            trayUpdate_->setText(tr("有新版本，重启并更新"));
            trayUpdate_->setEnabled(true);
            trayUpdate_->setVisible(true);
            break;
        case UpdateController::State::WaitingForSessionEnd:
            trayUpdate_->setText(tr("会话结束后更新"));
            trayUpdate_->setEnabled(true);
            trayUpdate_->setVisible(true);
            break;
        case UpdateController::State::DownloadError:
            trayUpdate_->setText(tr("新版本下载失败，重试"));
            trayUpdate_->setEnabled(true);
            trayUpdate_->setVisible(true);
            break;
        case UpdateController::State::Idle:
        case UpdateController::State::Checking:
        case UpdateController::State::VerifyFailed:
        case UpdateController::State::Applying:
            trayUpdate_->setVisible(false);
            break;
        }
    }
}

QStringList MainWindow::activeUpdateSessions() const {
    QStringList list;
    if (client_.busy()) {
        QString target = pendingName();
        if (target.isEmpty()) {
            target = !pendingNumber_.isEmpty() ? groupDigits(pendingNumber_) : pendingAddress_;
        }
        if (target.isEmpty()) target = tr("远程设备");
        list << tr("%1（你在控制它）").arg(target);
    }
    for (const ClientSlot *slot : extraClients_) {
        if (!slot || !slot->process || !slot->process->busy()) continue;
        const DeviceRecord *bookRec = deviceBook_.findByKey(canonicalTargetKey(slot->address));
        QString target = bookRec ? bookRec->displayName() : QString();
        if (target.isEmpty()) {
            target = !slot->number.isEmpty() ? groupDigits(slot->number) : slot->address;
        }
        if (target.isEmpty()) target = tr("远程设备");
        list << tr("%1（你在控制它）").arg(target);
    }
    if (host_.busy() && (hostPhase_ == QLatin1String("stream") || hostPhase_ == QLatin1String("negotiate"))) {
        QString peer = !hostPeerName_.isEmpty() ? hostPeerName_ : hostPeer_;
        if (peer.isEmpty()) peer = tr("来访设备");
        list << tr("%1（在控制这台电脑）").arg(peer);
    }
    return list;
}

void MainWindow::onUpdateStagedReady() {
    const QStringList sessions = activeUpdateSessions();
    if (!sessions.isEmpty() && options_.autoUpdateAfterSession) {
        updateController_.setWaitingForSessionEnd(true);
        return;
    }
    // P-H601-1 = B: 主窗口最小化托盘且自动检查与会话结束后自动更新均开启、且无活跃会话时静默完成重启更新
    if (sessions.isEmpty() && inTray_ && options_.autoCheckUpdate && options_.autoUpdateAfterSession) {
        triggerApplyUpdate(false);
    }
}

void MainWindow::onUpdateActionTriggered() {
    const UpdateController::State st = updateController_.state();
    if (st == UpdateController::State::DownloadError) {
        updateController_.retryDownload();
        return;
    }
    if (st != UpdateController::State::ReadyToInstall && st != UpdateController::State::WaitingForSessionEnd) {
        return;
    }
    const QStringList sessions = activeUpdateSessions();
    if (sessions.isEmpty()) {
        triggerApplyUpdate(false);
    } else {
        showUpdateConflictSheet(sessions);
    }
}

void MainWindow::showUpdateConflictSheet(const QStringList &sessions) {
    if (!updateConflictSheet_) return;
    updateConflictTitle_->setText(tr("现在更新会断开 %1 个会话").arg(sessions.size()));
    QStringList bulletLines;
    for (const QString &s : sessions) {
        bulletLines << QStringLiteral("• ") + s;
    }
    updateConflictList_->setText(bulletLines.join(u'\n'));
    updateConflictSheet_->setAccessibleName(updateConflictTitle_->text());
    updateConflictSheet_->setAccessibleDescription(updateConflictList_->text());
    showSheet(updateConflictSheet_);
    deferUpdateBtn_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::showUpdateVerifyAlert(const QString &detail) {
    if (!updateVerifySheet_) return;
    updateVerifyBody_->setText(detail.isEmpty() ? tr("下载的安装包签名不对，可能被改过，已经删掉。") : detail);
    updateVerifySheet_->setAccessibleDescription(updateVerifyBody_->text());
    showSheet(updateVerifySheet_);
    closeVerifyFailedBtn_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::triggerApplyUpdate(bool disconnectSessions) {
    const QString updater = QDir::toNativeSeparators(updaterProgram());
    if (updater.isEmpty() || !QFileInfo(updater).isExecutable()) return;

    const QString installDir = effectiveInstallDirectory();
    QStringList args{QStringLiteral("apply"),
                     QStringLiteral("--staged"),
                     QDir::toNativeSeparators(updateController_.stageDir()),
                     QStringLiteral("--wait-pid"),
                     QString::number(QCoreApplication::applicationPid()),
                     QStringLiteral("--relaunch")};
    if (!installDir.isEmpty()) {
        args << QStringLiteral("--install-dir") << QDir::toNativeSeparators(installDir);
    }
    if (!serviceName_.isEmpty() && serviceInstalled(serviceName_)) {
        args << QStringLiteral("--service") << serviceName_;
    }

    const bool elevated = installDirNeedsElevation(installDir, serviceName_);
    bool started = false;
#ifdef ASHDESK_BUILD_TESTS
    if (updateApplyLauncher_) {
        started = updateApplyLauncher_(updater, args, elevated);
    } else
#endif
    {
        if (elevated) {
            QStringList quoted;
            for (const QString &arg : std::as_const(args)) quoted << quotedArgument(arg);
            started = runElevated({updater, quoted.join(u' ')}, this, [](int) {});
        } else {
            started = QProcess::startDetached(updater, args, QFileInfo(updater).absolutePath());
        }
    }
    if (!started) {
        updateController_.markApplying(false);
        return;
    }

    settings_.setValue(QStringLiteral("update/pendingFromVersion"), QStringLiteral(ASHDESK_VERSION_STRING));
    settings_.setValue(QStringLiteral("update/pendingTargetVersion"), updateController_.latestVersion());
    settings_.sync();
    updateController_.markApplying(true);
    if (updateConflictSheet_ && !updateConflictSheet_->isHidden()) closeOverlay();

    if (disconnectSessions && host_.busy() &&
        (hostPhase_ == QLatin1String("stream") || hostPhase_ == QLatin1String("negotiate"))) {
        host_.send(QStringLiteral("disconnect"));
    }
    hostRestart_.reset();
    if (client_.busy()) client_.stop();
    for (ClientSlot *slot : std::as_const(extraClients_)) {
        if (slot && slot->process && slot->process->busy()) slot->process->stop();
    }
    if (host_.busy() && !host_.attached()) host_.stop();
    exiting_ = true;
    closing_ = true;
    QTimer::singleShot(0, this, [this] { close(); });
}

void MainWindow::checkDeferredUpdateOnSessionEnd() {
    if (closing_) return;
    if (updateController_.state() == UpdateController::State::WaitingForSessionEnd && activeUpdateSessions().isEmpty()) {
        triggerApplyUpdate(false);
    }
}

void MainWindow::checkPostUpdateStatus() {
    const QString currentVer = QStringLiteral(ASHDESK_VERSION_STRING);
    const QString pendingFrom = settings_.value(QStringLiteral("update/pendingFromVersion")).toString();
    const QString pendingTarget = settings_.value(QStringLiteral("update/pendingTargetVersion")).toString();
    const QString lastSeen = settings_.value(QStringLiteral("update/lastSeenVersion")).toString();

    if (!pendingFrom.isEmpty()) {
        settings_.remove(QStringLiteral("update/pendingFromVersion"));
        settings_.remove(QStringLiteral("update/pendingTargetVersion"));
        settings_.setValue(QStringLiteral("update/lastSeenVersion"), currentVer);
        settings_.sync();
        if (currentVer != pendingFrom && (!pendingTarget.isEmpty() || !lastSeen.isEmpty())) {
            showPostUpdateToast(currentVer);
        } else {
            message(tr("新版本自检未通过，已自动恢复到当前版本"));
        }
        return;
    }

    if (!lastSeen.isEmpty() && lastSeen != currentVer) {
        const QVersionNumber prevNum = QVersionNumber::fromString(lastSeen);
        const QVersionNumber curNum = QVersionNumber::fromString(currentVer);
        settings_.setValue(QStringLiteral("update/lastSeenVersion"), currentVer);
        settings_.sync();
        if (curNum > prevNum) {
            showPostUpdateToast(currentVer);
        }
        return;
    }

    if (lastSeen.isEmpty()) {
        settings_.setValue(QStringLiteral("update/lastSeenVersion"), currentVer);
    }
}

void MainWindow::showPostUpdateToast(const QString &version) {
    if (!updateToast_) return;
    updateToastText_->setText(tr("已更新到 %1").arg(version));
    updateToast_->setAccessibleName(updateToastText_->text());
    updateToastRemainingMs_ = 8000;
    updateToast_->show();
    updateToast_->raise();
    repositionFloatingUpdateWidgets();
    updateToastTimer_.start(updateToastRemainingMs_);
}

void MainWindow::hidePostUpdateToast() {
    updateToastTimer_.stop();
    if (updateToast_) updateToast_->hide();
}

void MainWindow::showLanToast(const QString &text) {
    if (!lanToast_) return;
    lanToastText_->setText(text);
    lanToast_->setAccessibleName(text);
    lanToastRemainingMs_ = 4000;
    lanToast_->show();
    lanToast_->raise();
    repositionFloatingUpdateWidgets();
    lanToastTimer_.start(lanToastRemainingMs_);
}

void MainWindow::hideLanToast() {
    lanToastTimer_.stop();
    if (lanToast_) lanToast_->hide();
}

void MainWindow::repositionFloatingUpdateWidgets() {
    if (!surface_) return;
    const QSize sz = surface_->size().isEmpty() ? size() : surface_->size();
    if (updatePill_ && updatePill_->isVisible()) {
        updatePill_->adjustSize();
        const int pw = qMax(140, updatePill_->sizeHint().width());
        const int ph = qMax(30, updatePill_->sizeHint().height());
        updatePill_->setGeometry(qMax(12, sz.width() - pw - 16), 12, pw, ph);
        if (updatePillBar_) {
            updatePillBar_->setGeometry(10, ph - 4, qMax(10, pw - 20), 3);
        }
        updatePill_->raise();
    }
    if (updateToast_ && updateToast_->isVisible()) {
        updateToast_->adjustSize();
        const int tw = qMin(qMax(240, sz.width() - 32), qMax(260, updateToast_->sizeHint().width()));
        const int th = qMax(38, updateToast_->sizeHint().height());
        updateToast_->setGeometry((sz.width() - tw) / 2, qMax(12, sz.height() - th - 16), tw, th);
        updateToast_->raise();
    }
    if (lanToast_ && lanToast_->isVisible()) {
        lanToast_->adjustSize();
        const int tw = qMin(qMax(240, sz.width() - 32), qMax(260, lanToast_->sizeHint().width()));
        const int th = qMax(38, lanToast_->sizeHint().height());
        const int bottomOffset = (updateToast_ && updateToast_->isVisible()) ? (updateToast_->height() + 24) : 16;
        lanToast_->setGeometry((sz.width() - tw) / 2, qMax(12, sz.height() - th - bottomOffset), tw, th);
        lanToast_->raise();
    }
    if (modalOverlay_ && !modalOverlay_->isHidden()) {
        modalOverlay_->raise();
    }
}

void MainWindow::openExternalUrl(const QUrl &url) {
#ifdef ASHDESK_BUILD_TESTS
    if (externalUrlOpener_) {
        externalUrlOpener_(url);
        return;
    }
#endif
    QDesktopServices::openUrl(url);
}

void MainWindow::updateProcesses() {
    const bool clientAvailable = QFileInfo(coreProgram(false)).isExecutable();
    const bool hostAvailable = QFileInfo(coreProgram(true)).isExecutable();
    updateConnectState();
    connect_->setToolTip(clientAvailable ? QString() : tr("未安装此平台的远程客户端核心"));
    // 主机归系统服务管时，这里起不了、停不了它，也不能另起一个带配对窗口的
    const bool service = host_.attached();
    const QString serviceTip = service ? tr("主机由系统服务运行") : QString();
    startHost_->setEnabled(hostAvailable && !host_.busy());
    startHost_->setToolTip(service ? serviceTip : hostAvailable ? QString() : tr("未安装此平台的主机核心"));
    const bool canPair = (clientAvailable || hostAvailable) && !closing_;
    openPairing_->setEnabled(canPair);
    openPairing_->setToolTip(canPair ? QString() : tr("未安装此平台的核心程序"));
    netdiag_->setEnabled(hostAvailable && !netdiagRunning_);
    netdiag_->setToolTip(hostAvailable ? QString() : tr("未安装此平台的主机核心"));
    hostControl_->setEnabled(true);
    numberHost_->setEnabled(true);
    updateAllowRemoteControl();
    showStatus();
    showFixed();
    showTemp();
    showService();
    updateLanDiscoveryState();
    if (closing_ && activeClientCount() == 0 && (!host_.busy() || host_.attached()))
        QTimer::singleShot(0, this, [this] { close(); });
}

void MainWindow::addDevice() {
    if (closing_ || !addDeviceSheet_ || !addDeviceDialog_) return;
    addDeviceDialog_->resetForOpen(&deviceBook_, options_.port, &options_);
    showSheet(addDeviceSheet_);
    if (QWidget *focusTarget = addDeviceDialog_->defaultFocusWidget()) {
        focusTarget->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::openImportConfigDialog() {
    if (closing_ || !importConfigSheet_ || !importConfigDialog_) return;
    importConfigDialog_->openPaste(options_);
    importConfigSheet_->setAccessibleName(tr("导入配置"));
    showSheet(importConfigSheet_);
    if (QWidget *focusTarget = importConfigDialog_->defaultFocusWidget()) {
        focusTarget->setFocus(Qt::OtherFocusReason);
    }
}

bool MainWindow::offerConfigPatch(const ServerConfigPatch &patch, bool fromServicePreset) {
    if (closing_ || patch.empty() || !importConfigSheet_ || !importConfigDialog_) return false;
    const QString digest = configPatchDigest(patch);
    if (!digest.isEmpty() && settings_.value(QStringLiteral("network/appliedPresetHash")).toString() == digest) {
        return false;
    }
    if (computeConfigChanges(options_, patch).isEmpty()) {
        return false;
    }
    importConfigDialog_->openConfirm(options_, patch, fromServicePreset, digest);
    importConfigSheet_->setAccessibleName(tr("导入配置"));
    showSheet(importConfigSheet_);
    if (QWidget *focusTarget = importConfigDialog_->defaultFocusWidget()) {
        focusTarget->setFocus(Qt::OtherFocusReason);
    }
    return true;
}

void MainWindow::dismissImportPresetDigest(const QString &presetDigest) {
    if (!presetDigest.isEmpty()) {
        settings_.setValue(QStringLiteral("network/appliedPresetHash"), presetDigest);
        settings_.sync();
    }
    closeOverlay();
}

void MainWindow::applyImportedServerConfig(const ServerConfigPatch &patch, bool fromServicePreset,
                                           const QString &presetDigest) {
    const QList<ConfigChangeItem> changes = computeConfigChanges(options_, patch);
    if (changes.isEmpty()) {
        closeOverlay();
        return;
    }
    applyConfigPatch(options_, patch);
    serverKeyWrong_ = false;
    {
        const QSignalBlocker b1(rendezvous_);
        const QSignalBlocker b2(relayServer_);
        const QSignalBlocker b3(serverKey_);
        const QSignalBlocker b4(accountServer_);
        if (rendezvous_) rendezvous_->setText(options_.rendezvous);
        if (relayServer_) relayServer_->setText(options_.relayServer);
        if (serverKey_) serverKey_->setText(isBuiltInServer(options_.rendezvous) ? QString() : options_.serverKey);
        if (accountServer_) accountServer_->setText(options_.accountServer);
    }
    if (committedAccountServer_ != options_.accountServer && accountPage_ && accountPage_->isSignedIn()) {
        performAccountLogout(false);
    }
    committedAccountServer_ = options_.accountServer;
    accountClient_.applyNetworkOptions(options_);
    if (accountPage_) accountPage_->setOptions(options_);
    probeController_.setCustomRendezvousServer(!isBuiltInServer(options_.rendezvous));
    options_.save(settings_);
    if (!presetDigest.isEmpty()) {
        settings_.setValue(QStringLiteral("network/appliedPresetHash"), presetDigest);
        settings_.sync();
    }
    updateServerKeyState();
    updateLanDiscoveryState();
    checkAddressInput();
    if (netdiagCompleted_ && !netdiagRunning_ && currentNetdiagInputs() != lastNetdiagInputs_) {
        netdiagNote_->setText(tr("网络或传输设置已更改，请重新诊断"));
    }
    if (host_.attached() && (fromServicePreset || serviceMatchesServerOptions(serviceCommandLine(serviceName_), options_))) {
        appliedHostArgs_ = hostArguments(options_, Pairing::None, hostStore());
    }
    syncHostSettings();
    syncProbeTargets(true);
    if (importConfigDialog_) {
        importConfigDialog_->showDone(static_cast<int>(changes.size()));
    }
}

void MainWindow::updateProxyUiState() {
    if (!proxyAddressEdit_ || !proxyUserEdit_ || !proxyPassEdit_) return;
    const int ptype = std::clamp(options_.proxyType, 0, 3);
    const bool enabled = ptype != 0;

    proxyAddressEdit_->setEnabled(enabled);
    proxyUserEdit_->setEnabled(enabled);
    proxyPassEdit_->setEnabled(enabled);

    if (ptype == 1) {
        proxyAddressEdit_->setPlaceholderText(tr("主机:端口，如 127.0.0.1:1080"));
    } else if (ptype == 2) {
        proxyAddressEdit_->setPlaceholderText(tr("主机:端口，如 127.0.0.1:8080"));
    } else if (ptype == 3) {
        proxyAddressEdit_->setPlaceholderText(tr("主机:端口，如 proxy.example.com:443"));
    } else {
        proxyAddressEdit_->setPlaceholderText(tr("主机:端口，如 127.0.0.1:1080"));
    }

    proxyPassEdit_->setPlaceholderText(
        options_.proxyPasswordSaved ? tr("已保存（输入新密码可替换）") : tr("密码"));
    if (proxyPassClear_) {
        proxyPassClear_->setVisible(enabled && options_.proxyPasswordSaved);
    }

    QString addrErr;
    const QString rawAddr = proxyAddressEdit_->text().trimmed();
    const bool badSyntax = enabled && !rawAddr.isEmpty() && !validProxyAddress(rawAddr, nullptr, &addrErr);
    const bool downErr = enabled && !badSyntax && !proxyDownAddr_.isEmpty();
    const bool addrInvalid = badSyntax || downErr;
    setStyleFlag(proxyAddressEdit_, "invalid", addrInvalid);
    setStyleFlag(proxyAddressEdit_, "error", addrInvalid);
    if (proxyDownNote_ && proxyDownNoteText_) {
        if (badSyntax) {
            proxyDownNoteText_->setText(addrErr);
            proxyDownNote_->show();
        } else if (downErr) {
            proxyDownNoteText_->setText(tr("连不上代理 %1，AshDesk 现在连不上服务器").arg(proxyDownAddr_));
            proxyDownNote_->show();
        } else {
            proxyDownNote_->hide();
        }
    }

    const bool authInvalid = enabled && proxyAuthFailed_;
    setStyleFlag(proxyUserEdit_, "invalid", authInvalid);
    setStyleFlag(proxyPassEdit_, "invalid", authInvalid);
    if (proxyAuthNote_) {
        proxyAuthNote_->setVisible(authInvalid);
    }
}

void MainWindow::updateTransportNotes() {
    if (tcpOnlyNote_ && tcpOnlyNoteText_) {
        if (options_.useWebSocket) {
            tcpOnlyNoteText_->setText(tr("经 WebSocket 走中继，无法建立 P2P 直连，延迟可能升高"));
            tcpOnlyNote_->show();
        } else if (options_.disableUdp) {
            tcpOnlyNoteText_->setText(tr("无法 UDP 打洞，直连成功率下降，更多连接会走中转"));
            tcpOnlyNote_->show();
        } else {
            tcpOnlyNote_->hide();
        }
    }
    if (insecureTlsNote_) {
        insecureTlsNote_->setVisible(options_.allowInsecureTls);
    }
}

void MainWindow::updateRouteLockState() {
    if (!routeAuto_ || !routeDirect_ || !routeRelay_) return;
    const bool forcedRelay = isProxyActive(options_) || options_.useWebSocket || options_.disableUdp;
    if (forcedRelay) {
        routeLocked_ = true;
        routeRelay_->setChecked(true);
        const QString tip = options_.useWebSocket ? tr("已开启 WebSocket，连接固定走中转")
                          : options_.disableUdp   ? tr("已禁用 UDP，连接固定走中转")
                                                  : tr("已开启联网代理，连接固定走中转");
        for (QPushButton *btn : {routeAuto_, routeDirect_, routeRelay_}) {
            btn->setEnabled(false);
            btn->setToolTip(tip);
        }
    } else {
        if (std::exchange(routeLocked_, false)) {
            sessionRoute_ = RouteMode::Auto;
        }
        for (QPushButton *btn : {routeAuto_, routeDirect_, routeRelay_}) {
            btn->setEnabled(true);
            btn->setToolTip(QString());
        }
        QPushButton *selected = sessionRoute_ == RouteMode::DirectOnly ? routeDirect_
                              : sessionRoute_ == RouteMode::RelayOnly  ? routeRelay_
                                                                       : routeAuto_;
        selected->setChecked(true);
    }
}

void MainWindow::refreshProxySecretStatus() {
    if (proxySecretPending_) return;
    const QString storePath = QDir(dataDirectory_).filePath(QStringLiteral("proxy.dpapi"));
    if (options_.proxyType == 0 && !options_.proxyPasswordSaved && !QFileInfo::exists(storePath)) {
        return;
    }
    const QString clientProg = coreProgram(false);
    if (!QFileInfo(clientProg).isExecutable()) return;
    proxySecretPending_ = true;
    const QPointer<MainWindow> self(this);
    auto *tool = new CoreProcess(this);
    connect(tool, &CoreProcess::message, this, [self](const CoreMessage &msg) {
        if (!self || msg.topic != "proxy-secret") return;
        const bool saved = (msg.value("set") == QLatin1String("1"));
        if (self->options_.proxyPasswordSaved != saved) {
            self->options_.proxyPasswordSaved = saved;
            self->options_.save(self->settings_);
        }
        self->updateProxyUiState();
    });
    connect(tool, &CoreProcess::finished, this, [self, tool](int) {
        tool->deleteLater();
        if (!self) return;
        self->proxySecretPending_ = false;
    });
    if (!tool->start(clientProg, {QStringLiteral("--proxy-secret-status"), QDir::toNativeSeparators(dataDirectory_),
                                  QStringLiteral("--ui-control")})) {
        tool->deleteLater();
        proxySecretPending_ = false;
    }
}

void MainWindow::commitProxyPassword(const QString &secret) {
    const QString clientProg = coreProgram(false);
    if (!QFileInfo(clientProg).isExecutable()) {
        message(tr("找不到核心程序"));
        return;
    }
    const QPointer<MainWindow> self(this);
    const bool clearing = secret.isEmpty();
    auto *tool = new CoreProcess(this);
    auto errState = std::make_shared<QString>();
    auto setState = std::make_shared<std::optional<bool>>();
    connect(tool, &CoreProcess::message, this, [errState, setState](const CoreMessage &msg) {
        if (msg.topic != "proxy-secret") return;
        *setState = (msg.value("set") == QLatin1String("1"));
        *errState = msg.value("error");
    });
    connect(tool, &CoreProcess::launched, tool, [tool, secret] { tool->send(secret); });
    connect(tool, &CoreProcess::finished, this, [self, tool, clearing, secret, errState, setState](int code) {
        tool->deleteLater();
        if (!self) return;
        if (code == 0 && setState->has_value()) {
            self->options_.proxyPasswordSaved = **setState;
            self->options_.save(self->settings_);
            self->updateProxyUiState();
            self->syncHostSettings();
            if (self->credentialVault_) {
                if (clearing || !**setState) {
                    self->credentialVault_->removeEntry(CredentialVault::itemKeyForProxy(), true);
                    self->credentialVault_->save();
                } else {
                    SecretEntry entry;
                    if (const SecretEntry *existing = self->credentialVault_->findEntry(CredentialVault::itemKeyForProxy())) {
                        entry = *existing;
                    }
                    entry.itemKey = CredentialVault::itemKeyForProxy();
                    entry.secretValue = secret.toUtf8();
                    entry.fromCloudSync = false;
                    entry.updatedAt = QDateTime::currentMSecsSinceEpoch();
                    entry.dirty = true;
                    if (entry.pendingMutationId.isEmpty()) {
                        entry.pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                    }
                    self->credentialVault_->removePendingTombstoneKey(entry.itemKey);
                    self->credentialVault_->upsertEntry(entry, true);
                    entry.wipe();
                    self->credentialVault_->save();
                }
            }
            if (clearing) self->message(tr("已清除代理密码"));
            else {
                self->syncServiceSecretsIfInstalled();
                self->message(tr("设置已保存"));
            }
        } else {
            self->message(*errState == QLatin1String("range") ? tr("代理密码过长") : tr("代理密码保存失败"));
        }
    });
    if (!tool->start(clientProg, {QStringLiteral("--proxy-secret-set"), QDir::toNativeSeparators(dataDirectory_),
                                  QStringLiteral("--ui-control")})) {
        tool->deleteLater();
        message(tr("代理密码保存失败"));
    }
}

QString MainWindow::canonicalTargetKey(const QString &raw) const {
    const NormalizedDeviceKey norm = normalizeDeviceKey(raw, options_.port);
    return norm.valid ? norm.key : raw.trimmed();
}

void MainWindow::connectToRecordKey(const QString &key, bool fromHome, bool openInNewWindow,
                                    std::optional<RouteMode> route) {
    // 「通过中转连接」多半是嫌直连不好：没换成线路时说一声，不然只是把已有的窗口切到前面，看不出这次没走中转
    const bool viaRelay = route == RouteMode::RelayOnly;
    if (hasConnectingClient()) {
        if (viaRelay) message(tr("正在连接，等这次连接完成或取消后再走中转"));
        return;
    }
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec || rec->connectTarget.isEmpty()) return;
    bool relayed = false;
    if (!openInNewWindow && focusExistingClient(canonicalSessionTargetKey(rec->connectTarget), &relayed)) {
        // 已经走着中转的只切到前面就是要的
        if (viaRelay && !relayed) message(tr("已经连着这台设备了：要走中转，先断开再连"));
        return;
    }
    const auto proceed = [this, target = rec->connectTarget, fromHome, openInNewWindow, route]() {
        if (hasConnectingClient()) return;
        address_->setText(target);
        sessionViewOnly_ = fromHome ? connectViewOnly_->isChecked() : options_.viewOnly;
        const bool forcedRelay = isProxyActive(options_) || options_.useWebSocket || options_.disableUdp;
        activeRoute_ = forcedRelay ? RouteMode::Auto : route.value_or(fromHome ? sessionRoute_ : RouteMode::Auto);
        connectToAddress(target, {}, true, openInNewWindow);
    };
    if (!confirmConnectIfBusy(rec->displayName(), probeAddress(rec->connectTarget), proceed)) {
        return;
    }
    proceed();
}

void MainWindow::setDeviceViewMode(int viewMode) {
    const int normalized = viewMode == 1 ? 1 : 0;
    const auto mode = normalized == 1 ? DeviceCollectionView::ViewMode::Cards : DeviceCollectionView::ViewMode::List;
    if (options_.deviceView != normalized) {
        options_.deviceView = normalized;
        settings_.setValue(QStringLiteral("ui/deviceView"), normalized);
    }
    if (homeDevicesView_) homeDevicesView_->setViewMode(mode);
    if (devicesView_) devicesView_->setViewMode(mode);
    if (homeViewGroup_) {
        const QSignalBlocker block(homeViewGroup_);
        if (QAbstractButton *btn = homeViewGroup_->button(normalized)) btn->setChecked(true);
    }
    if (devViewGroup_) {
        const QSignalBlocker block(devViewGroup_);
        if (QAbstractButton *btn = devViewGroup_->button(normalized)) btn->setChecked(true);
    }
}

void MainWindow::updateGroupFilterButton() {
    if (!groupFilterBtn_) return;
    groupFilterBtn_->setText(groupFilter_.buttonText());
    groupFilterBtn_->setProperty("filtered", !groupFilter_.isAll());
    groupFilterBtn_->style()->unpolish(groupFilterBtn_);
    groupFilterBtn_->style()->polish(groupFilterBtn_);
}

QList<DeviceCollectionView::DeviceItem> MainWindow::buildCollectionItems(const QList<DeviceRecord> &records,
                                                                        bool showTrustLine) const {
    QList<DeviceCollectionView::DeviceItem> items;
    items.reserve(records.size());
    const qint64 nowUnix = QDateTime::currentSecsSinceEpoch();
    for (const DeviceRecord &rec : records) {
        DeviceCollectionView::DeviceItem item;
        item.record = rec;
        if (!rec.connectTarget.isEmpty()) {
            const ProbeController::TargetEntry entry = probeController_.entryFor(probeAddress(rec.connectTarget));
            item.onlineState = toViewOnlineState(entry.state);
            if (item.onlineState == DeviceCollectionView::OnlineState::Offline) {
                item.statusText = formatOfflineStatus(rec.lastSeenOnlineAt, nowUnix);
            }
        } else {
            item.onlineState = DeviceCollectionView::OnlineState::Unknown;
        }
        item.connecting = !connectingRecordKey_.isEmpty() && rec.key == connectingRecordKey_;
        item.wakeAvailable = rec.canWake();
        const WakeController::WakeSession ws = wakeController_.sessionFor(rec.key);
        if (ws.phase == WakeController::Phase::Sending) {
            item.wakeUiState = DeviceCollectionView::WakeUiState::Sending;
            item.waking = true;
        } else if (ws.phase == WakeController::Phase::Waiting) {
            item.wakeUiState = DeviceCollectionView::WakeUiState::Waiting;
            item.wakeElapsedSec = ws.elapsedSec;
            item.waking = true;
        } else if (ws.phase == WakeController::Phase::Failed) {
            item.wakeUiState = DeviceCollectionView::WakeUiState::Failed;
        }
        item.actionBusy = revokingKeys_.contains(rec.key);
        if (showTrustLine && rec.paired) {
            const TrustDisplay trust = formatTrustState(rec.paired->temp, rec.paired->expiresUnix, nowUnix);
            item.trustText = trust.text;
            item.trustLevel = trust.level;
            item.showTrustLine = true;
        }
        items.append(std::move(item));
    }
    return items;
}

QString MainWindow::currentHomeEmptyMessage() const {
    const QString search = homeSearch_ ? homeSearch_->text().trimmed() : QString();
    const BookTab tab = homeTab_ == 1 ? BookTab::HomeFavorites : BookTab::HomeRecent;
    if (!search.isEmpty() && !deviceBook_.query(tab).isEmpty()) {
        return tr("没有匹配的设备");
    }
    return homeTab_ == 1 ? tr("还没有收藏的设备，在设备列表点击星标即可收藏")
                         : tr("还没有最近连接的设备，在上方输入设备码即可连接");
}

QString MainWindow::currentDevicesEmptyMessage() const {
    if (devTab_ == 3) {
        if (!options_.lanDiscovery) {
            return tr("已关闭局域网发现");
        }
        const QString search = devSearch_ ? devSearch_->text().trimmed() : QString();
        if (!search.isEmpty() && !lanDiscovery_.devices().isEmpty()) {
            return tr("没有匹配的设备");
        }
        if (lanDiscovery_.devices().isEmpty() && lanDiscovery_.isScanning() && !lanDiscovery_.hasCompletedScan()) {
            return tr("正在扫描局域网设备…");
        }
        return tr("局域网里没有发现设备");
    }
    const BookTab tab = devTab_ == 1   ? BookTab::DevicesFavorites
                        : devTab_ == 2 ? BookTab::DevicesPaired
                                       : BookTab::DevicesAll;
    const QString search = devSearch_ ? devSearch_->text().trimmed() : QString();
    if (!search.isEmpty() && !deviceBook_.query(tab).isEmpty()) {
        return tr("没有匹配的设备");
    }
    if (!groupFilter_.isAll() && search.isEmpty()) {
        return tr("这个分组里没有设备");
    }
    if (devTab_ == 1) {
        return tr("还没有收藏的设备，点击星标或从「添加设备」添加");
    }
    if (devTab_ == 2) {
        return tr("尚无已配对设备，点右上角「配对」添加信任设备");
    }
    return tr("尚无设备，点「添加设备」或「配对」开始");
}

void MainWindow::updateLanDiscoveryState() {
    lanDiscovery_.configure(coreProgram(false), options_.port);
    lanDiscovery_.setLocalIdentity(hostNumber_, options_.port);
    const bool active = options_.lanDiscovery && !closing_ && isVisible() && !inTray_ && !isMinimized() &&
                        pages_ && pages_->currentIndex() == kDevicesPage && devTab_ == 3 && !client_.busy();
    lanDiscovery_.setActive(active);
}

const LanDevice *MainWindow::findLanDeviceByKey(const QString &key) const {
    for (const LanDevice &dev : lanDiscovery_.devices()) {
        if (dev.preferredBookKey() == key || dev.endpointKey() == key || dev.code == key) {
            return &dev;
        }
    }
    return nullptr;
}

QList<DeviceCollectionView::DeviceItem> MainWindow::buildLanCollectionItems(const QString &searchQuery) const {
    if (!options_.lanDiscovery) {
        return {};
    }
    auto collapseSearch = [](const QString &raw) {
        QString out;
        out.reserve(raw.size());
        for (const QChar c : raw) {
            if (c.isSpace() || c == u'-') continue;
            out += c.toLower();
        }
        return out;
    };
    const QString needle = collapseSearch(searchQuery);

    QList<DeviceCollectionView::DeviceItem> items;
    const QList<LanDevice> &discovered = lanDiscovery_.devices();
    items.reserve(discovered.size());
    for (const LanDevice &dev : discovered) {
        const DeviceRecord *existing = !dev.code.isEmpty() ? deviceBook_.findByKey(dev.code) : nullptr;
        if (!existing) {
            existing = deviceBook_.findByKey(dev.endpointKey());
        }
        if (!needle.isEmpty()) {
            const QStringList haystacks{
                dev.name,
                dev.displayName(),
                dev.ip,
                dev.endpointAddress(),
                dev.code,
                existing ? existing->customName : QString(),
                existing ? existing->remoteName : QString(),
            };
            bool matched = false;
            for (const QString &h : haystacks) {
                if (!h.isEmpty() && collapseSearch(h).contains(needle)) {
                    matched = true;
                    break;
                }
            }
            if (!matched) continue;
        }

        DeviceCollectionView::DeviceItem item;
        item.record.key = existing ? existing->key : dev.preferredBookKey();
        item.record.connectTarget = dev.endpointAddress();
        item.record.remoteName = dev.displayName();
        if (existing) {
            item.record.customName = existing->customName;
            item.record.paired = existing->paired;
            item.record.pairedId = existing->pairedId;
        }
        item.subtitleOverride = dev.displaySubtitle(options_.port);
        item.lanEntry = true;
        item.lanAlreadyAdded = existing != nullptr && existing->hasExplicitEntry();
        item.closedByPeer = dev.closed;
        if (dev.closed) {
            item.onlineState = DeviceCollectionView::OnlineState::Unknown;
            item.statusText = tr("已关闭远程控制");
        } else if (dev.busy) {
            item.onlineState = DeviceCollectionView::OnlineState::Busy;
            item.statusText = tr("正在被控 · 局域网");
        } else {
            item.onlineState = DeviceCollectionView::OnlineState::Online;
            item.statusText = tr("在线 · 局域网");
        }
        items.append(std::move(item));
    }
    return items;
}

void MainWindow::refreshDeviceViews() {
    if (historyButton_) {
        historyButton_->setEnabled(!deviceBook_.query(BookTab::HomeRecent).isEmpty());
    }
    if (homeDevicesView_) {
        const BookTab tab = homeTab_ == 1 ? BookTab::HomeFavorites : BookTab::HomeRecent;
        const QString search = homeSearch_ ? homeSearch_->text() : QString();
        const QList<DeviceRecord> records = deviceBook_.query(tab, {}, search);
        homeDevicesView_->setItems(buildCollectionItems(records, false), currentHomeEmptyMessage());
    }
    if (devicesView_) {
        if (devTab_ == 3) {
            const QString search = devSearch_ ? devSearch_->text() : QString();
            devicesView_->setItems(buildLanCollectionItems(search), currentDevicesEmptyMessage());
        } else {
            const BookTab tab = devTab_ == 1   ? BookTab::DevicesFavorites
                                : devTab_ == 2 ? BookTab::DevicesPaired
                                               : BookTab::DevicesAll;
            const QString search = devSearch_ ? devSearch_->text() : QString();
            const QList<DeviceRecord> records = deviceBook_.query(tab, groupFilter_, search);
            devicesView_->setItems(buildCollectionItems(records, devTab_ == 2), currentDevicesEmptyMessage());
        }
    }
}

void MainWindow::openManageGroupsDialog() {
    if (closing_ || !manageGroupsSheet_ || !manageGroupsDialog_) return;
    manageGroupsDialog_->refresh();
    showSheet(manageGroupsSheet_);
    if (QWidget *focusTarget = manageGroupsDialog_->defaultFocusWidget()) {
        focusTarget->setFocus(Qt::OtherFocusReason);
    }
}

DeviceRowMenuOptions MainWindow::rowMenuOptions(const DeviceRecord &record) const {
    DeviceRowMenuOptions options;
    options.hasSavedPassword = credentialVault_ && credentialVault_->hasFixedPassword(record.key);
    // 代理、WebSocket、禁 UDP 时本来就只走中转；按 IP 直连的没有中转可走（同首页「仅中转」）
    const bool forcedRelay = isProxyActive(options_) || options_.useWebSocket || options_.disableUdp;
    options.canRelay = !forcedRelay && isDeviceCodeTarget(record.connectTarget);
    return options;
}

void MainWindow::openRowMoreMenu(const QString &key, const QPoint &, QWidget *anchorButton) {
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec || !deviceRowMenu_) return;
    const bool inDevices = devicesView_ && anchorButton && devicesView_->isAncestorOf(anchorButton);
    DeviceRowMenuOptions options = rowMenuOptions(*rec);
    options.showPermissions = inDevices && devicesView_->isNarrowMode();
    QWidget *viewport = inDevices ? devicesView_->scrollArea()->viewport()
                                  : (homeDevicesView_ ? homeDevicesView_->scrollArea()->viewport() : nullptr);
    deviceRowMenu_->openForRecord(*rec, options, anchorButton, viewport);
}

void MainWindow::openRowContextMenu(DeviceCollectionView *view, const QString &key, const QPoint &globalPos,
                                    bool canConnect) {
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec || !deviceRowMenu_ || !view) return;
    DeviceRowMenuOptions options = rowMenuOptions(*rec);
    options.connect = canConnect;
    options.canRelay = options.canRelay && canConnect;
    if (view == homeDevicesView_) {
        options.quick = true;
        options.inRecent = homeTab_ == 0 && rec->lastConnectedAt > 0;
    } else {
        options.showPermissions = view->isNarrowMode();
    }
    deviceRowMenu_->openAt(*rec, options, globalPos, view->scrollArea()->viewport());
}

void MainWindow::promptRenameAndGroup(const QString &key) {
    openRenameSheet(key, RenameDeviceSheet::Purpose::RenameAndGroup);
}

void MainWindow::promptCustomLabel(const QString &key) { openRenameSheet(key, RenameDeviceSheet::Purpose::Label); }

void MainWindow::openRenameSheet(const QString &key, RenameDeviceSheet::Purpose purpose) {
    if (closing_ || !renameDeviceSheet_ || !renameDeviceDialog_) return;
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec) return;
    renameDeviceDialog_->resetForOpen(*rec, deviceBook_.groups(), purpose);
    showSheet(renameDeviceSheet_);
    if (QWidget *focusTarget = renameDeviceDialog_->defaultFocusWidget()) {
        focusTarget->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::copyDeviceId(const QString &key) {
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec || rec->connectTarget.isEmpty()) return;
    QGuiApplication::clipboard()->setText(rec->displayId());
    message(isDeviceCodeTarget(rec->connectTarget) ? tr("设备代码已复制") : tr("地址已复制"));
}

void MainWindow::forgetRecentDevice(const QString &key) {
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec || rec->lastConnectedAt == 0) return;
    const QString done = tr("已从最近连接中删除「%1」").arg(rec->labelOrId());
    DeviceRecord rest = *rec;
    rest.lastConnectedAt = 0;
    // 只因为连过才在列表里的，整条删掉（同「从列表移除」）；收藏、手动加的、有标签或分组、配对过的只清时间
    if (!rest.hasPersistentIdentity() && !rest.paired) {
        removeUnpairedDevice(key, done);
        return;
    }
    deviceBook_.clearLastConnected(key);
    deviceBook_.save(settings_);
    refreshDeviceViews();
    syncProbeTargets(false);
    message(settings_.status() == QSettings::NoError ? done : tr("设备保存失败"));
}

void MainWindow::promptUnpairDevice(const QString &key) {
    if (closing_ || !dangerConfirmSheet_ || !dangerConfirmDialog_) return;
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec || !rec->paired || !revokeGuard_) return;
    const QString pairedId = rec->paired->id;
    const QString displayName = rec->displayName();
    const bool removeOnSuccess = rec->isInboundOnly();
    dangerConfirmDialog_->setPrompt(
        tr("撤销与「%1」的配对？").arg(displayName),
        tr("撤销后，对方再连接这台电脑需要输入密码，已设置的权限会清除。若对方正连着，会立即断开。"),
        tr("撤销配对"));
    pendingDangerAction_ = [this, key, pairedId, displayName, removeOnSuccess] {
        if (!revokeGuard_) return;
        const QPointer<MainWindow> self(this);
        revokeGuard_->revokePairedAsync(
            key, pairedId, removeOnSuccess, [self, displayName](bool ok, const QString &code, const QString &msg) {
                if (!self) return;
                if (ok) {
                    self->deviceBook_.save(self->settings_);
                    self->message(code == QLatin1String("none") ? tr("设备表里已经没有这台设备")
                                                               : tr("已撤销与「%1」的配对").arg(displayName));
                    self->refreshPaired();
                } else {
                    self->message(msg.isEmpty() ? tr("撤销配对失败") : msg);
                    self->refreshDeviceViews();
                }
            });
    };
    showSheet(dangerConfirmSheet_);
    dangerConfirmDialog_->cancelButton()->setFocus(Qt::OtherFocusReason);
}

void MainWindow::promptRemoveDevice(const QString &key) {
    if (closing_ || !dangerConfirmSheet_ || !dangerConfirmDialog_) return;
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec) return;
    const QString displayName = rec->displayName();
    const std::optional<PairedState> paired = rec->paired;
    const QStringList forgetWakeArgs = wakeForgetArguments(rec->connectTarget, dataDirectory_);
    dangerConfirmDialog_->setPrompt(
        tr("从列表移除「%1」？").arg(displayName),
        paired ? tr("同时会撤销配对，对方再连接这台电脑需要输入密码。若对方正连着，会立即断开。")
               : tr("之后仍可用设备代码重新连接。"),
        tr("移除"));
    pendingDangerAction_ = [this, key, displayName, paired, forgetWakeArgs] {
        const DeviceRecord *targetRec = deviceBook_.findByKey(key);
        const QString targetAddr = (targetRec && !targetRec->connectTarget.isEmpty())
                                       ? probeAddress(targetRec->connectTarget)
                                       : QString();
        const QPointer<MainWindow> self(this);
        if (paired) {
            if (!revokeGuard_) return;
            revokeGuard_->revokePairedAsync(
                key, paired->id, true,
                [self, key, displayName, targetAddr, forgetWakeArgs](bool ok, const QString &, const QString &msg) {
                    if (!self) return;
                    if (!ok) {
                        self->message(msg.isEmpty() ? tr("撤销配对失败") : msg);
                        self->refreshDeviceViews();
                        return;
                    }
                    self->runCoreTool(self->coreProgram(false), forgetWakeArgs, {},
                                      [self, key, displayName, targetAddr](int code) {
                        if (!self) return;
                        if (!targetAddr.isEmpty()) self->probeController_.removeTarget(targetAddr);
                        self->wakeController_.clearSession(key);
                        self->deviceBook_.save(self->settings_);
                        self->refreshPaired();
                        self->syncProbeTargets(false);
                        self->message(code == 0 ? tr("已移除「%1」").arg(displayName)
                                                : tr("设备已移除，但唤醒凭据清理失败"));
                    });
                });
            return;
        }
        removeUnpairedDevice(key, tr("已移除「%1」").arg(displayName));
    };
    showSheet(dangerConfirmSheet_);
    dangerConfirmDialog_->cancelButton()->setFocus(Qt::OtherFocusReason);
}

void MainWindow::removeUnpairedDevice(const QString &key, const QString &doneMessage) {
    const DeviceRecord *rec = deviceBook_.findByKey(key);
    if (!rec) return;
    const QString targetAddr = rec->connectTarget.isEmpty() ? QString() : probeAddress(rec->connectTarget);
    const QPointer<MainWindow> self(this);
    runCoreTool(coreProgram(false), wakeForgetArguments(rec->connectTarget, dataDirectory_), {},
                [self, key, targetAddr, doneMessage](int code) {
        if (!self) return;
        if (code != 0) {
            self->message(tr("唤醒凭据清理失败，设备仍保留"));
            return;
        }
        if (!targetAddr.isEmpty()) self->probeController_.removeTarget(targetAddr);
        self->wakeController_.clearSession(key);
        self->deviceBook_.removeRecord(key);
        self->deviceBook_.save(self->settings_);
        self->refreshDeviceViews();
        self->syncProbeTargets(false);
        self->message(self->settings_.status() == QSettings::NoError ? doneMessage : tr("设备保存失败"));
    });
}

void MainWindow::exportDiagnostics() {
    if (hasCrashDumps({coreDirectory_, dataDirectory_, QDir(dataDirectory_).filePath(QStringLiteral("logs"))})) {
        const bool signedIn = accountPage_ && accountPage_->isSignedIn();
        if (diagDumpBody_) {
            diagDumpBody_->setText(
                signedIn
                    ? tr("检测到崩溃转储（*-crash-*.dmp）。默认仅导出脱敏日志；崩溃转储可能包含内存快照或账号会话信息，建议仅在排查崩溃时显式包含。")
                    : tr("检测到崩溃转储（*-crash-*.dmp）。默认仅导出脱敏日志；崩溃转储可能包含内存快照与进程状态，分享前请确认是否包含。"));
        }
        if (diagDumpLogout_) diagDumpLogout_->setVisible(signedIn);
        showSheet(diagnosticsDumpSheet_);
        if (diagDumpLogsOnly_) diagDumpLogsOnly_->setFocus(Qt::OtherFocusReason);
        return;
    }
    pickAndExportDiagnostics(false);
}

void MainWindow::pickAndExportDiagnostics(bool includeCrashDumps) {
    const QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    const QString suggested = QDir(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation))
                                  .filePath(QStringLiteral("AshDesk-diagnostics-%1.zip").arg(stamp));
    QString target;
#ifdef ASHDESK_BUILD_TESTS
    if (diagnosticsFilePicker_) {
        target = diagnosticsFilePicker_(suggested);
    } else
#endif
    {
        target = QFileDialog::getSaveFileName(this, tr("打包诊断"), suggested, tr("Zip 压缩包 (*.zip)"));
    }
    if (target.isEmpty()) return;
    exportDiagnosticsTo(target, includeCrashDumps);
}

QString MainWindow::exportDiagnosticsTo(const QString &target, bool includeCrashDumps) {
    QString version = QStringLiteral("AshDesk %1 (%2)\nQt %3\n%4 %5 %6\n")
                          .arg(QStringLiteral(ASHDESK_VERSION_STRING), QString::fromLatin1(buildId()),
                               QString::fromLatin1(qVersion()), QSysInfo::prettyProductName(),
                               QSysInfo::kernelVersion(), QSysInfo::currentCpuArchitecture());
    for (const bool host : {true, false}) {
        const QFileInfo core(coreProgram(host));
        version += QStringLiteral("%1 %2 %3\n")
                       .arg(core.fileName(), QString::number(core.size()), core.lastModified().toString(Qt::ISODate));
    }
    // 核心在自己的目录里写崩溃 dump；数据目录有审计日志和 caps.json，它的 logs 子目录是界面让核心落盘的日志
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    QStringList combinedClientLogs = clientLogLines_;
    for (const ClientSlot *slot : std::as_const(extraClients_)) {
        if (slot && !slot->logLines.isEmpty()) combinedClientLogs.append(slot->logLines);
    }
    const DiagnosticPackResult result = packDiagnosticsEx(
        target,
        {{"core", coreDirectory_}, {"data", dataDirectory_}, {"logs", QDir(dataDirectory_).filePath("logs")}},
        {{"version.txt", version}, {"ui/client.txt", combinedClientLogs.join(u'\n')}, {"ui/host.txt", hostLogLines_.join(u'\n')}},
        includeCrashDumps);
    QGuiApplication::restoreOverrideCursor();
    if (!result.error.isEmpty()) {
        message(result.error);
    } else if (result.includedCrashDumps > 0) {
        message(tr("诊断包已保存到 %1（包含 %2 份崩溃转储，主机名、设备名也在其中，分享前先看一眼）")
                    .arg(QDir::toNativeSeparators(target))
                    .arg(result.includedCrashDumps));
    } else if (result.skippedCrashDumps > 0) {
        message(tr("诊断包已保存到 %1（已默认排除 %2 份崩溃转储；主机名、设备名仍在，分享前先看一眼）")
                    .arg(QDir::toNativeSeparators(target))
                    .arg(result.skippedCrashDumps));
    } else {
        message(tr("诊断包已保存到 %1（仅包含脱敏日志；主机名、设备名仍在，分享前先看一眼）")
                    .arg(QDir::toNativeSeparators(target)));
    }
    return result.error;
}

QString MainWindow::totpStorePath() const { return QDir(dataDirectory_).filePath(QStringLiteral("totp.dpapi")); }

void MainWindow::updateTotpButton() {
    if (!totpSetup_) return;
    totpSetup_->setText(QFileInfo::exists(totpStorePath()) ? tr("换新密钥…") : tr("生成密钥…"));
}

// 种子由核心生成并用 DPAPI 写进 totp.pending.dpapi；用户扫完码点「完成」才原子替换正式 totp.dpapi，点取消则原密钥不变
void MainWindow::setupTotp() {
    const QString program = coreProgram(true);
    if (!QFileInfo(program).isExecutable()) {
        message(tr("未安装此平台的主机核心"));
        return;
    }
    if (QFileInfo::exists(totpStorePath())) {
        showSheet(totpReplaceSheet_);
        cancelTotpReplace_->setFocus(Qt::OtherFocusReason);
        return;
    }
    startTotpSetup();
}

void MainWindow::startTotpSetup() {
    if (totpProcess_) return;
    const QString program = coreProgram(true);
    if (!QFileInfo(program).isExecutable()) {
        message(tr("未安装此平台的主机核心"));
        return;
    }
    QDir().mkpath(dataDirectory_);
    const QString pending = QDir(dataDirectory_).filePath(QStringLiteral("totp.pending.dpapi"));
    QFile::remove(pending);
    auto *process = new QProcess(this);
    totpProcess_ = process;
    totpSetup_->setEnabled(false);
    connect(process, &QProcess::finished, this, [this, process, pending](int code, QProcess::ExitStatus status) {
        if (totpProcess_ == process) totpProcess_.clear();
        process->deleteLater();
        totpSetup_->setEnabled(true);
        QString uri;
        for (const QByteArray &line : process->readAllStandardOutput().split('\n'))
            if (line.startsWith("TOTP-URI ")) uri = QString::fromUtf8(line.mid(9).trimmed());
        if (status == QProcess::NormalExit && code == 0 && uri.startsWith("otpauth://") && QFileInfo::exists(pending)) {
            showTotp(uri, pending);
        } else {
            QFile::remove(pending);
            message(tr("二次验证密钥生成失败"));
        }
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, pending](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        if (totpProcess_ == process) totpProcess_.clear();
        process->deleteLater();
        totpSetup_->setEnabled(true);
        QFile::remove(pending);
        message(tr("二次验证密钥生成失败"));
    });
    process->setWorkingDirectory(coreDirectory_);
    process->start(program, {QStringLiteral("--totp-setup"), QStringLiteral("--totp-store"), QDir::toNativeSeparators(pending)});
}

void MainWindow::showTotp(const QString &uri, const QString &pendingPath) {
    totpPendingPath_ = pendingPath;
    totpRawSecret_ = totpSecretFromUri(uri);
    totpQr_->setText(uri);
    totpSecretLabel_->setText(groupTotpSecret(totpRawSecret_));
    totpCopyTimer_.stop();
    copyTotp_->setText(tr("复制密钥"));
    totpError_->clear();
    totpError_->hide();
    showSheet(totpKeySheet_);
    finishTotpKey_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::cancelTotpKey() {
    if (!totpPendingPath_.isEmpty()) {
        QFile::remove(totpPendingPath_);
        totpPendingPath_.clear();
    }
    wipe(totpRawSecret_);
    totpQr_->setText({});
    totpSecretLabel_->clear();
    totpCopyTimer_.stop();
    copyTotp_->setText(tr("复制密钥"));
    totpError_->clear();
    totpError_->hide();
    closeOverlay();
}

void MainWindow::finishTotpKey() {
    QString err;
    if (totpPendingPath_.isEmpty() || !replaceFileAtomically(totpPendingPath_, totpStorePath(), &err)) {
        appendUiLog(hostLogLines_, QStringLiteral("totp replace failed: %1").arg(err.isEmpty() ? QStringLiteral("missing pending file") : err));
        const QString tip = tr("二次验证密钥没能保存，原因见日志");
        totpError_->setText(tip);
        totpError_->show();
        message(tip);
        return;
    }
    totpPendingPath_.clear();
    wipe(totpRawSecret_);
    totpQr_->setText({});
    totpSecretLabel_->clear();
    totpCopyTimer_.stop();
    copyTotp_->setText(tr("复制密钥"));
    totpError_->clear();
    totpError_->hide();
    closeOverlay();
    updateTotpButton();
    const bool hadHost = host_.busy();
    if (hadHost) {
        if (host_.ready()) {
            pendingHostTotpReset_ = false;
            host_.send(QStringLiteral("totp-reset"));
        } else {
            pendingHostTotpReset_ = true;
        }
        syncHostSettings();
    } else {
        // 首次生码或之前因缺密钥未起主机：尝试拉起本机上线；若未开设备代码连接仍未拉起，则走离线 --totp-reset 清免码位
        // 若主机通过 QProcess::start() 启动且仍处于 Starting 状态（如 Linux），由 CoreProcess::launched 补发 totp-reset
        pendingHostTotpReset_ = true;
        goOnline();
        if (host_.busy()) {
            if (host_.ready() && std::exchange(pendingHostTotpReset_, false)) {
                host_.send(QStringLiteral("totp-reset"));
            }
        } else {
            pendingHostTotpReset_ = false;
            const auto result = std::make_shared<CoreMessage>();
            const QPointer<MainWindow> self(this);
            runHostTool({QStringLiteral("--totp-reset"), QStringLiteral("--device-store"),
                         QDir::toNativeSeparators(QDir(dataDirectory_).filePath(QStringLiteral("devices.dpapi"))),
                         QStringLiteral("--totp-store"), QDir::toNativeSeparators(totpStorePath()),
                         QStringLiteral("--ui-control")},
                        [result](const CoreMessage &reply) {
                            if (reply.topic == "totp-reset") *result = reply;
                        },
                        [self, result](int code) {
                            if (!self) return;
                            if (result->topic == "totp-reset") {
                                self->hostMessage(*result);
                            } else if (code != 0) {
                                self->message(tr("已换用新密钥，但旧设备的免二次验证标记没能写盘"));
                            }
                        });
        }
    }
    if (hadHost || host_.busy() || !options_.numberHost) {
        message(tr("二次验证密钥已更新"));
    } else if (message_->text().isEmpty()) {
        message(tr("二次验证密钥已更新"));
    }
    syncServiceSecretsIfInstalled();
}

void MainWindow::message(const QString &text) {
    message_->setText(text);
    message_->setVisible(!text.isEmpty());
    status_->setVisible(!text.isEmpty() || !clientStatus_->text().isEmpty());
}

void MainWindow::closeEvent(QCloseEvent *event) {
    const bool hostActive = host_.busy() && !host_.stopping() && !(serviceUninstalling_ && host_.attached());
    if (tray_ && tray_->isVisible() && hostActive && !exiting_ && !closing_) {
        event->ignore();
        settings_.setValue("window/geometry", saveGeometry());
        inTray_ = true;
        QGuiApplication::setQuitOnLastWindowClosed(false);
        hide();
        updatePresencePolling();
        return;
    }
    if (activeClientCount() > 0 || (host_.busy() && !host_.stopping() && !host_.attached())) {
        event->ignore();
        if (!closing_ && confirm(this, tr("退出 AshDesk"), tr("停止本窗口启动的核心进程并退出？"))) {
            closing_ = true;
            serviceTimer_.stop();
            onlineAfterService_ = false;
            serviceAfterStop_ = false;
            hostRestart_.reset();
            importAfterHostStop_ = false;
            lanDiscovery_.stopImmediately();
            pendingClientLaunch_.reset();
            pendingClientTargetKey_.clear();
            wipe(pendingClientPassword_);
            wipe(pendingClientTotp_);
            constexpr auto kStopGrace = std::chrono::seconds(5);
            client_.stopWithin(kStopGrace);
            for (ClientSlot *slot : std::as_const(extraClients_)) {
                if (slot && slot->process && slot->process->busy()) slot->process->stopWithin(kStopGrace);
            }
            host_.stopWithin(kStopGrace);
            for (CoreProcess *tool : findChildren<CoreProcess *>(Qt::FindDirectChildrenOnly)) {
                if (tool && tool != &client_ && tool != &host_ && tool->busy()) tool->stopWithin(kStopGrace);
            }
            message(tr("等待核心正常清理；不会强制终止进程。"));
        }
        return;
    }
    const bool wasHidden = isHidden();
    closing_ = true;
    onlineAfterService_ = false;
    serviceAfterStop_ = false;
    hostRestart_.reset();
    importAfterHostStop_ = false;
    inTray_ = false;
    QGuiApplication::setQuitOnLastWindowClosed(true);
    if (tray_) tray_->hide();
    // 服务拉起的主机不归界面停：断开管道就走
    if (!totpPendingPath_.isEmpty()) {
        QFile::remove(totpPendingPath_);
        totpPendingPath_.clear();
    }
    wipe(totpRawSecret_);
    fixedPass1_->setText({});
    fixedPass2_->setText({});
    exportPass1_->setText({});
    exportPass2_->setText({});
    importPass_->setText({});
    serviceTimer_.stop();
    restoreGuardPollTimer_.stop();
    wakeController_.stop();
    probeController_.stop();
    persistLastSeenIfNeeded(true);
    lanDiscovery_.stopImmediately();
    host_.stop();
    for (CoreProcess *tool : findChildren<CoreProcess *>(Qt::FindDirectChildrenOnly)) {
        if (tool && tool != &client_ && tool != &host_ && tool->busy()) {
            tool->stopWithin(std::chrono::seconds(2));
        }
    }
    if (!wasHidden) {
        settings_.setValue("window/geometry", saveGeometry());
    }
    settings_.sync();
    event->accept();
    if (wasHidden && qApp) {
        QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
    }
}

void MainWindow::buildAccountSheets() {
    accountChangePasswordSheet_ = addSheet(modalOverlay_, "accountChangePasswordSheet", 420);
    allSheets_.append(accountChangePasswordSheet_);
    {
        auto *layout = sheetLayout(accountChangePasswordSheet_);
        accountChangePasswordDialog_ = new AccountChangePasswordDialog(accountClient_, *accountSessionStore_);
        layout->addWidget(accountChangePasswordDialog_);
        connect(accountChangePasswordDialog_, &AccountChangePasswordDialog::canceled, this, &MainWindow::closeOverlay);
        connect(accountChangePasswordDialog_, &AccountChangePasswordDialog::passwordChanged, this,
                [this](const QByteArray &wrapKey, const QByteArray &envelope, uint32_t epoch) {
                    if (accountPage_ && accountPage_->currentSession().has_value()) {
                        AccountSessionData updated = *accountPage_->currentSession();
                        updated.cfgWrapKey = wrapKey;
                        updated.cfgKeyEnvelope = envelope;
                        updated.cfgKeyEpoch = epoch;
                        accountPage_->setSignedInSession(updated, false);
                        updated.wipe();
                    }
                    closeOverlay();
                });
        connect(accountChangePasswordDialog_, &AccountChangePasswordDialog::statusMessageRequested, this,
                &MainWindow::message);
    }

    accountLogoutSheet_ = addSheet(modalOverlay_, "accountLogoutSheet", 420);
    allSheets_.append(accountLogoutSheet_);
    {
        auto *layout = sheetLayout(accountLogoutSheet_);
        accountLogoutDialog_ = new AccountLogoutDialog;
        layout->addWidget(accountLogoutDialog_);
        connect(accountLogoutDialog_, &AccountLogoutDialog::canceled, this, &MainWindow::closeOverlay);
        connect(accountLogoutDialog_, &AccountLogoutDialog::confirmed, this, [this](bool clearSyncedSecrets) {
            closeOverlay();
            performAccountLogout(clearSyncedSecrets);
        });
    }

    accountServerChangeSheet_ = addSheet(modalOverlay_, "accountServerChangeSheet", 420);
    allSheets_.append(accountServerChangeSheet_);
    {
        auto *layout = sheetLayout(accountServerChangeSheet_);
        auto *title = label(tr("更换账号服务器？"), "accountServerChangeTitle");
        title->setProperty("role", "sheetTitle");
        layout->addWidget(title);

        accountServerChangeBody_ =
            label(tr("当前已登录，更换账号服务器会退出当前账号并停止同步。"), "accountServerChangeBody");
        accountServerChangeBody_->setProperty("role", "sheetBody");
        layout->addWidget(accountServerChangeBody_);

        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch(1);
        accountServerChangeCancel_ = button(tr("取消"), "accountServerChangeCancel");
        accountServerChangeConfirm_ = button(tr("退出并更换"), "accountServerChangeConfirm", "danger");
        actions->addWidget(accountServerChangeCancel_);
        actions->addWidget(accountServerChangeConfirm_);
        layout->addLayout(actions);

        connect(accountServerChangeCancel_, &QPushButton::clicked, this, [this] {
            if (accountServer_) {
                const QSignalBlocker blocker(accountServer_);
                accountServer_->setText(committedAccountServer_);
            }
            closeOverlay();
        });
        connect(accountServerChangeConfirm_, &QPushButton::clicked, this, [this] {
            const QString nextServer = pendingAccountServer_;
            closeOverlay();
            performAccountLogout(false, [this, nextServer] {
                committedAccountServer_ = nextServer;
                options_.accountServer = nextServer;
                if (accountServer_) {
                    const QSignalBlocker blocker(accountServer_);
                    accountServer_->setText(nextServer);
                }
                options_.save(settings_);
                accountClient_.applyNetworkOptions(options_);
                if (accountPage_) accountPage_->setOptions(options_);
            });
        });
    }

    diagnosticsDumpSheet_ = addSheet(modalOverlay_, "diagnosticsDumpSheet", 520);
    allSheets_.append(diagnosticsDumpSheet_);
    {
        auto *layout = sheetLayout(diagnosticsDumpSheet_);
        auto *title = label(tr("检测到崩溃转储文件"), "diagDumpTitle");
        title->setProperty("role", "sheetTitle");
        layout->addWidget(title);

        diagDumpBody_ = label(
            tr("检测到崩溃转储（*-crash-*.dmp）。默认仅导出脱敏日志；崩溃转储可能包含内存快照与进程状态，分享前请确认是否包含。"),
            "diagDumpBody");
        diagDumpBody_->setProperty("role", "sheetBody");
        layout->addWidget(diagDumpBody_);

        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addStretch(1);
        diagDumpCancel_ = button(tr("取消"), "diagDumpCancel");
        diagDumpLogout_ = button(tr("退出登录并含转储"), "diagDumpLogout");
        diagDumpContinue_ = button(tr("包含崩溃转储"), "diagDumpContinue", "danger");
        diagDumpLogsOnly_ = button(tr("仅导出日志"), "diagDumpLogsOnly", "primary");
        actions->addWidget(diagDumpCancel_);
        actions->addWidget(diagDumpLogout_);
        actions->addWidget(diagDumpContinue_);
        actions->addWidget(diagDumpLogsOnly_);
        layout->addLayout(actions);

        connect(diagDumpCancel_, &QPushButton::clicked, this, &MainWindow::closeOverlay);
        connect(diagDumpLogsOnly_, &QPushButton::clicked, this, [this] {
            closeOverlay();
            pickAndExportDiagnostics(false);
        });
        connect(diagDumpLogout_, &QPushButton::clicked, this, [this] {
            closeOverlay();
            performAccountLogout(false, [this] { pickAndExportDiagnostics(true); });
        });
        connect(diagDumpContinue_, &QPushButton::clicked, this, [this] {
            closeOverlay();
            pickAndExportDiagnostics(true);
        });
    }

    syncConflictSheet_ = addSheet(modalOverlay_, "syncConflictSheet", 520);
    allSheets_.append(syncConflictSheet_);
    {
        auto *layout = sheetLayout(syncConflictSheet_);
        syncConflictDialog_ = new SyncConflictDialog;
        layout->addWidget(syncConflictDialog_);
        connect(syncConflictDialog_, &SyncConflictDialog::deferred, this, [this] {
            if (activeConflictSource_ == ConflictDialogSource::Settings) {
                settingsConflictsDeferred_ = true;
                settingsSync_.deferConflict();
            } else {
                deviceConflictsDeferred_ = true;
                deviceSync_.deferConflicts();
            }
            activeConflictSource_ = ConflictDialogSource::None;
            closeOverlay();
        });
        connect(syncConflictDialog_, &SyncConflictDialog::useRemoteChosen, this, [this](const QStringList &keys) {
            const ConflictDialogSource src = activeConflictSource_;
            activeConflictSource_ = ConflictDialogSource::None;
            closeOverlay();
            if (src == ConflictDialogSource::Settings) {
                settingsConflictsDeferred_ = false;
                settingsSync_.resolveConflictUseRemote();
            } else {
                deviceConflictsDeferred_ = false;
                deviceSync_.resolveConflictsUseRemote(keys);
                refreshDeviceViews();
                updateGroupFilterButton();
            }
            if ((deviceSync_.conflicts().size() > 0 && !deviceConflictsDeferred_) ||
                (settingsSync_.hasPendingConflict() && !settingsConflictsDeferred_)) {
                openActiveSyncConflictDialog();
            }
        });
        connect(syncConflictDialog_, &SyncConflictDialog::useLocalChosen, this, [this](const QStringList &keys) {
            const ConflictDialogSource src = activeConflictSource_;
            activeConflictSource_ = ConflictDialogSource::None;
            closeOverlay();
            if (src == ConflictDialogSource::Settings) {
                settingsConflictsDeferred_ = false;
                settingsSync_.resolveConflictUseLocal();
            } else {
                deviceConflictsDeferred_ = false;
                deviceSync_.resolveConflictsUseLocal(keys);
                refreshDeviceViews();
                updateGroupFilterButton();
            }
            if ((deviceSync_.conflicts().size() > 0 && !deviceConflictsDeferred_) ||
                (settingsSync_.hasPendingConflict() && !settingsConflictsDeferred_)) {
                openActiveSyncConflictDialog();
            }
        });
    }

    secretsSetupSheet_ = addSheet(modalOverlay_, "secretsSetupSheet", 460);
    allSheets_.append(secretsSetupSheet_);
    {
        auto *layout = sheetLayout(secretsSetupSheet_);
        secretsSetupDialog_ = new SecretsSetupDialog(accountClient_, secretsSync_);
        layout->addWidget(secretsSetupDialog_);
        connect(secretsSetupDialog_, &SecretsSetupDialog::canceled, this, [this] {
            pendingEnableSecretsAfterUnlock_ = false;
            closeOverlay();
        });
        connect(secretsSetupDialog_, &SecretsSetupDialog::statusMessageRequested, this, &MainWindow::message);
        connect(secretsSetupDialog_, &SecretsSetupDialog::setupCompleted, this,
                [this](const QByteArray &secKey, uint32_t epoch) {
                    pendingEnableSecretsAfterUnlock_ = false;
                    closeOverlay();
                    onAccountSyncOptionChanged(QStringLiteral("secrets"), true);
                    if (accountPage_) {
                        accountPage_->setSyncSecretsChecked(true);
                        if (const auto sess = accountPage_->currentSession()) {
                            secretsSync_.setSessionContext(&*sess, true, options_.accountAutoSync);
                        }
                    }
                    secretsSync_.setUnlockedKey(secKey, epoch, true);
                    syncLocalPskFromCore([this] { secretsSync_.syncNow(); });
                });
        connect(secretsSetupDialog_, &SecretsSetupDialog::concurrentSetupDetected, this, [this](uint32_t) {
            closeOverlay();
            QPointer<MainWindow> self(this);
            accountClient_.getSecretsEnvelope([this, self](const SecretsEnvelopeResponse &env) {
                if (!self || !env.status.ok || !env.configured) return;
                openSecretsUnlockDialog(env, false, tr("另一台设备刚启用了同步，请输入同步口令解锁"));
            });
        });
    }

    secretsUnlockSheet_ = addSheet(modalOverlay_, "secretsUnlockSheet", 440);
    allSheets_.append(secretsUnlockSheet_);
    {
        auto *layout = sheetLayout(secretsUnlockSheet_);
        secretsUnlockDialog_ = new SecretsUnlockDialog;
        layout->addWidget(secretsUnlockDialog_);
        connect(secretsUnlockDialog_, &SecretsUnlockDialog::skipped, this, [this] {
            pendingEnableSecretsAfterUnlock_ = false;
            closeOverlay();
        });
        connect(secretsUnlockDialog_, &SecretsUnlockDialog::unlocked, this,
                [this](const QByteArray &secKey, uint32_t epoch) {
                    const bool enableNow = pendingEnableSecretsAfterUnlock_ || options_.syncSecrets;
                    pendingEnableSecretsAfterUnlock_ = false;
                    closeOverlay();
                    if (enableNow) {
                        onAccountSyncOptionChanged(QStringLiteral("secrets"), true);
                        if (accountPage_) {
                            accountPage_->setSyncSecretsChecked(true);
                            if (const auto sess = accountPage_->currentSession()) {
                                secretsSync_.setSessionContext(&*sess, true, options_.accountAutoSync);
                            }
                        }
                    }
                    secretsSync_.setUnlockedKey(secKey, epoch, true);
                    secretsSync_.syncNow();
                });
        connect(secretsUnlockDialog_, &SecretsUnlockDialog::useRecoveryRequested, this, [this] {
            closeOverlay();
            openSecretsRecoveryResetDialog();
        });
        connect(secretsUnlockDialog_, &SecretsUnlockDialog::clearCloudRequested, this, [this] {
            closeOverlay();
            openSecretsClearConfirmDialog();
        });
    }

    secretsRecoverySheet_ = addSheet(modalOverlay_, "secretsRecoverySheet", 460);
    allSheets_.append(secretsRecoverySheet_);
    {
        auto *layout = sheetLayout(secretsRecoverySheet_);
        secretsRecoveryDialog_ = new SecretsRecoveryResetDialog(accountClient_, secretsSync_);
        layout->addWidget(secretsRecoveryDialog_);
        connect(secretsRecoveryDialog_, &SecretsRecoveryResetDialog::canceled, this, [this] {
            pendingEnableSecretsAfterUnlock_ = false;
            closeOverlay();
        });
        connect(secretsRecoveryDialog_, &SecretsRecoveryResetDialog::statusMessageRequested, this, &MainWindow::message);
        connect(secretsRecoveryDialog_, &SecretsRecoveryResetDialog::recoveryResetCompleted, this,
                [this](const QByteArray &newSecKey, uint32_t newEpoch) {
                    const bool enableNow = pendingEnableSecretsAfterUnlock_ || options_.syncSecrets;
                    pendingEnableSecretsAfterUnlock_ = false;
                    closeOverlay();
                    if (enableNow) {
                        onAccountSyncOptionChanged(QStringLiteral("secrets"), true);
                        if (accountPage_) {
                            accountPage_->setSyncSecretsChecked(true);
                            if (const auto sess = accountPage_->currentSession()) {
                                secretsSync_.setSessionContext(&*sess, true, options_.accountAutoSync);
                            }
                        }
                    }
                    secretsSync_.setUnlockedKey(newSecKey, newEpoch, true);
                    secretsSync_.syncNow();
                    message(tr("已重设同步口令并更新恢复码"));
                });
    }

    secretsClearSheet_ = addSheet(modalOverlay_, "secretsClearSheet", 440);
    allSheets_.append(secretsClearSheet_);
    {
        auto *layout = sheetLayout(secretsClearSheet_);
        secretsClearDialog_ = new SecretsClearConfirmDialog(accountClient_);
        layout->addWidget(secretsClearDialog_);
        connect(secretsClearDialog_, &SecretsClearConfirmDialog::canceled, this, [this] {
            pendingEnableSecretsAfterUnlock_ = false;
            closeOverlay();
        });
        connect(secretsClearDialog_, &SecretsClearConfirmDialog::cloudCleared, this, [this] {
            pendingEnableSecretsAfterUnlock_ = false;
            closeOverlay();
            secretsSync_.applyCloudSecretsCleared();
            onAccountSyncOptionChanged(QStringLiteral("secrets"), false);
            if (accountPage_) accountPage_->setSyncSecretsChecked(false);
            message(tr("已清空云端的密码与密钥"));
        });
    }

    secretsPskConflictSheet_ = addSheet(modalOverlay_, "secretsPskConflictSheet", 460);
    allSheets_.append(secretsPskConflictSheet_);
    {
        auto *layout = sheetLayout(secretsPskConflictSheet_);
        secretsPskConflictDialog_ = new SecretsPskConflictDialog;
        layout->addWidget(secretsPskConflictDialog_);
        connect(secretsPskConflictDialog_, &SecretsPskConflictDialog::deferred, this, &MainWindow::closeOverlay);
        connect(secretsPskConflictDialog_, &SecretsPskConflictDialog::keepLocalChosen, this,
                [this](const QByteArray &localPskRaw, uint64_t remoteVer) {
                    closeOverlay();
                    secretsSync_.resolvePskConflictKeepLocal(localPskRaw, remoteVer);
                });
        connect(secretsPskConflictDialog_, &SecretsPskConflictDialog::useCloudChosen, this,
                [this](const QByteArray &cloudPskRaw, uint64_t remoteVer) {
                    closeOverlay();
                    secretsSync_.resolvePskConflictUseCloud(cloudPskRaw, remoteVer);
                });
    }
}

void MainWindow::restoreAccountSession() {
    if (!accountSessionStore_ || !accountPage_) return;
    const std::optional<AccountSessionData> loaded = accountSessionStore_->loadSession();
    if (!loaded.has_value()) {
        updateAccountRailBadge();
        return;
    }
    accountClient_.setTokens({}, loaded->refreshToken);
    accountPage_->setSignedInSession(*loaded, false);
    deviceSync_.setSessionContext(&*loaded, options_.syncDevices);
    settingsSync_.setSessionContext(&*loaded, options_.syncBasic, options_.syncAdvanced, options_.accountAutoSync);
    secretsSync_.setSessionContext(&*loaded, options_.syncSecrets, options_.accountAutoSync);
    updateAccountRailBadge();

    QPointer<MainWindow> self(this);
    accountClient_.refreshTokens([self](const AccountApiStatus &st) {
        if (!self || !self->accountPage_) return;
        if (st.ok && self->accountPage_->isSignedIn()) {
            self->accountPage_->refreshSignedInDevices();
            if (self->settingsSync_.hasPendingKeyRotation()) {
                self->startKeyRotationTransaction(self->pendingRemovedDeviceName_, 0);
                return;
            }
            if (self->options_.accountAutoSync && self->options_.syncDevices) {
                self->deviceSync_.syncNow();
            }
            if (self->options_.accountAutoSync && (self->options_.syncBasic || self->options_.syncAdvanced)) {
                self->settingsSync_.syncNow();
            }
            if (self->options_.accountAutoSync && self->options_.syncSecrets) {
                self->secretsSync_.syncNow();
            }
        }
    });
}

void MainWindow::updateAccountRailBadge() {
    if (navigation_.size() <= kAccountPage) return;
    NavButton *btn = navigation_[kAccountPage];
    if (accountPage_ && accountPage_->isSignedIn() && accountPage_->currentSession().has_value()) {
        const QString email = accountPage_->currentSession()->email;
        const QString initial = AccountPage::displayNameFromEmail(email).trimmed().left(1).toUpper();
        btn->setAvatarInitial(initial.isEmpty() ? QStringLiteral("A") : initial);
        btn->setAccessibleName(tr("账号：已登录 %1").arg(email));
    } else {
        btn->setAvatarInitial({});
        btn->setAccessibleName(tr("账号"));
    }
}

void MainWindow::openAccountServerSettings() {
    openAdvancedSection(AdvancedSection::Network);
    if (accountServer_) {
        accountServer_->setFocus(Qt::OtherFocusReason);
        accountServer_->selectAll();
    }
}

void MainWindow::openAccountChangePassword() {
    if (!accountPage_ || !accountPage_->currentSession().has_value() || !accountChangePasswordDialog_) return;
    accountChangePasswordDialog_->reset(*accountPage_->currentSession());
    showSheet(accountChangePasswordSheet_);
}

void MainWindow::openAccountLogout() {
    if (!accountPage_ || !accountPage_->isSignedIn() || !accountLogoutDialog_) return;
    const bool showClearSecrets = (accountPage_->syncCoordinator() != nullptr) || options_.syncSecrets;
    const bool showPskRetained = credentialVault_ && credentialVault_->pskImportedFromCloud();
    accountLogoutDialog_->reset(showClearSecrets, showPskRetained);
    showSheet(accountLogoutSheet_);
    if (accountLogoutDialog_->cancelButton()) {
        accountLogoutDialog_->cancelButton()->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::performAccountLogout(bool clearSyncedSecrets, std::function<void()> onLocalCleared) {
    if (accountPage_) {
        accountPage_->notifyLogoutCleanup(clearSyncedSecrets);
    }
    if (!accountClient_.accessToken().isEmpty() || !accountClient_.refreshToken().isEmpty()) {
        accountClient_.logout([](const AccountApiStatus &) {});
    }
    accountClient_.clearTokens();
    onAccountSessionCleared();
    message(tr("已退出登录"));
    if (onLocalCleared) onLocalCleared();
}

void MainWindow::onAccountSessionEstablished(const AccountSessionData &session, bool) {
    if (accountPage_ && !accountPage_->isSignedIn()) {
        accountPage_->setSignedInSession(session, true);
    }
    deviceConflictsDeferred_ = false;
    settingsConflictsDeferred_ = false;
    deviceSync_.setSessionContext(&session, options_.syncDevices);
    settingsSync_.setSessionContext(&session, options_.syncBasic, options_.syncAdvanced, options_.accountAutoSync);
    secretsSync_.setSessionContext(&session, options_.syncSecrets, options_.accountAutoSync);
    updateAccountRailBadge();
    if (options_.accountAutoSync && options_.syncDevices) {
        deviceSync_.syncNow();
    }
    if (options_.accountAutoSync && (options_.syncBasic || options_.syncAdvanced)) {
        settingsSync_.syncNow();
    }
    message(tr("已登录 %1").arg(session.email));
}

void MainWindow::onAccountSessionCleared() {
    pendingEnableSecretsAfterUnlock_ = false;
    keyRotationInFlight_ = false;
    pendingRemovedDeviceName_.clear();
    deviceSync_.clearSessionContext();
    settingsSync_.clearSessionContext();
    secretsSync_.clearSessionContext(false);
    deviceConflictsDeferred_ = false;
    settingsConflictsDeferred_ = false;
    if (accountSessionStore_) accountSessionStore_->clearSession();
    accountClient_.clearTokens();
    if (accountPage_) accountPage_->clearSignedInSession();
    updateAccountRailBadge();
}

void MainWindow::onAccountSyncOptionChanged(const QString &category, bool enabled) {
    if (category == QLatin1String("auto")) {
        options_.accountAutoSync = enabled;
    } else if (category == QLatin1String("devices")) {
        options_.syncDevices = enabled;
    } else if (category == QLatin1String("basic")) {
        options_.syncBasic = enabled;
    } else if (category == QLatin1String("advanced")) {
        options_.syncAdvanced = enabled;
    } else if (category == QLatin1String("secrets")) {
        options_.syncSecrets = enabled;
    }
    options_.save(settings_);
}

void MainWindow::openDeviceSyncConflictDialog() {
    openActiveSyncConflictDialog();
}

void MainWindow::openActiveSyncConflictDialog() {
    if (!syncConflictDialog_ || !syncConflictSheet_) return;
    if (!deviceSync_.conflicts().isEmpty() && !deviceConflictsDeferred_) {
        activeConflictSource_ = ConflictDialogSource::Devices;
        syncConflictDialog_->setDeviceConflicts(deviceSync_.conflicts());
        syncConflictDialog_->setIcon(warnIcon_);
        showSheet(syncConflictSheet_);
        if (syncConflictDialog_->laterButton()) {
            syncConflictDialog_->laterButton()->setFocus(Qt::OtherFocusReason);
        }
        return;
    }
    if (settingsSync_.hasPendingConflict() && !settingsConflictsDeferred_) {
        activeConflictSource_ = ConflictDialogSource::Settings;
        syncConflictDialog_->setGenericConflicts(tr("两台设备的设置不一样"), tr("没有自动覆盖，等你选"),
                                                  settingsSync_.buildConflictDialogEntries());
        syncConflictDialog_->setIcon(warnIcon_);
        showSheet(syncConflictSheet_);
        if (syncConflictDialog_->laterButton()) {
            syncConflictDialog_->laterButton()->setFocus(Qt::OtherFocusReason);
        }
    }
}

void MainWindow::applySyncedDesktopOptions(const DesktopOptions &next) {
    const QString prevHostArgs = host_.busy() ? hostArguments(options_, host_.attached() ? Pairing::None : hostPairing_, hostStore()).join('\n') : QString();
    options_ = next;
    options_.save(settings_);
    {
        const QSignalBlocker b1(theme_);
        const QSignalBlocker b2(material_);
        const QSignalBlocker b3(reduceTransparency_);
        const QSignalBlocker b4(reduceMotion_);
        const QSignalBlocker b5(language_);
        const QSignalBlocker b6(bitrateSlider_);
        const QSignalBlocker b7(audio_);
        const QSignalBlocker b8(microphone_);
        const QSignalBlocker b9(metered_);
        const QSignalBlocker b10(textTiles_);
        const QSignalBlocker b11(rendezvous_);
        const QSignalBlocker b12(relayServer_);
        const QSignalBlocker b13(serverKey_);
        const QSignalBlocker b14(proxyAddressEdit_);
        const QSignalBlocker b15(proxyUserEdit_);
        const QSignalBlocker b16(wsSwitch_);
        const QSignalBlocker b17(disableUdpSwitch_);
        const QSignalBlocker b18(lanDiscSwitch_);
        const QSignalBlocker b19(autoCheckUpdateToggle_);
        const QSignalBlocker b20(autoAfterSessionToggle_);
        if (theme_) theme_->setCurrentIndex(std::clamp(options_.theme, 0, 2));
        if (material_) material_->setCurrentIndex(std::clamp(options_.material, 0, 3));
        if (reduceTransparency_) reduceTransparency_->setChecked(options_.reduceTransparency);
        if (reduceMotion_) reduceMotion_->setChecked(options_.reduceMotion);
        if (language_) language_->setCurrentIndex(std::clamp(options_.language, 0, 2));
        if (bitrateSlider_) bitrateSlider_->setValue(std::clamp(options_.bitrate, 5, 100));
        if (fpsGroup_) {
            if (QAbstractButton *fpsBtn = fpsGroup_->button(options_.fps)) {
                fpsBtn->setChecked(true);
            } else if (QAbstractButton *cust = fpsGroup_->button(0)) {
                cust->setChecked(true);
                if (fpsCustomInput_) fpsCustomInput_->setText(QString::number(options_.fps));
            }
        }
        if (qualityPresetGroup_) {
            if (QAbstractButton *pBtn = qualityPresetGroup_->button(options_.qualityPreset)) pBtn->setChecked(true);
        }
        if (audio_) audio_->setChecked(options_.audio);
        if (microphone_) microphone_->setChecked(options_.microphone);
        if (metered_) metered_->setChecked(options_.metered);
        if (textTiles_) textTiles_->setChecked(options_.textTiles);
        if (rendezvous_) rendezvous_->setText(options_.rendezvous);
        if (relayServer_) relayServer_->setText(options_.relayServer);
        if (serverKey_) serverKey_->setText(options_.serverKey);
        if (proxyTypeGroup_) {
            if (QAbstractButton *ptBtn = proxyTypeGroup_->button(std::clamp(options_.proxyType, 0, 3))) {
                ptBtn->setChecked(true);
            }
        }
        if (proxyAddressEdit_) proxyAddressEdit_->setText(options_.proxyAddress);
        if (proxyUserEdit_) proxyUserEdit_->setText(options_.proxyUsername);
        if (wsSwitch_) wsSwitch_->setChecked(options_.useWebSocket);
        if (disableUdpSwitch_) disableUdpSwitch_->setChecked(options_.disableUdp);
        if (lanDiscSwitch_) lanDiscSwitch_->setChecked(options_.lanDiscovery);
        if (autoCheckUpdateToggle_) autoCheckUpdateToggle_->setChecked(options_.autoCheckUpdate);
        if (autoAfterSessionToggle_) autoAfterSessionToggle_->setChecked(options_.autoUpdateAfterSession);
    }
    setDeviceViewMode(options_.deviceView);
    refreshShortcutsUi();
    applyTheme();
    accountClient_.applyNetworkOptions(options_);
    if (accountPage_) accountPage_->setOptions(options_);
    probeController_.setCustomRendezvousServer(!isBuiltInServer(options_.rendezvous));
    updateServerKeyState();
    updateProxyUiState();
    updateTransportNotes();
    updateRouteLockState();
    updateLanDiscoveryState();

    if (host_.busy() && !host_.attached()) {
        const QString nextHostArgs =
            hostArguments(options_, hostPairing_, hostStore()).join('\n');
        if (nextHostArgs != prevHostArgs) {
            if (hostPhase_ == QLatin1String("stream") || !hostPeer_.isEmpty()) {
                deferredHostSettingsSync_ = true;
            } else {
                syncHostSettings();
            }
        }
    }
}

void MainWindow::applyCfgKeyUpgrade(const QByteArray &newKCfg, const QByteArray &newEnvelope, uint32_t newEpoch) {
    if (!accountPage_ || !accountPage_->currentSession().has_value() || newKCfg.size() != kAccountKeyBytes ||
        newEpoch == 0) {
        return;
    }
    AccountSessionData updated = *accountPage_->currentSession();
    updated.cachedCfgKey = newKCfg;
    updated.cfgKeyEnvelope = newEnvelope;
    updated.cfgKeyEpoch = newEpoch;
    if (accountSessionStore_) {
        accountSessionStore_->updateConfigKeyState(newKCfg, updated.cfgWrapKey, newEnvelope, newEpoch);
    }
    accountPage_->setSignedInSession(updated, false);
    deviceSync_.setSessionContext(&updated, options_.syncDevices);
    settingsSync_.setSessionContext(&updated, options_.syncBasic, options_.syncAdvanced, options_.accountAutoSync);
    updated.wipe();
}

void MainWindow::startKeyRotationTransaction(const QString &removedDeviceName, int attempt) {
    if (!accountPage_ || !accountPage_->currentSession().has_value()) return;
    const AccountSessionData sess = *accountPage_->currentSession();
    if (sess.cfgWrapKey.size() != kAccountKeyBytes || sess.cachedCfgKey.size() != kAccountKeyBytes) return;
    if (keyRotationInFlight_) return;
    keyRotationInFlight_ = true;

    QPointer<MainWindow> self(this);
    deviceSync_.syncFullForRotation(sess, [this, self, removedDeviceName, attempt](bool okDev) {
        if (!self) return;
        if (!okDev) {
            keyRotationInFlight_ = false;
            settingsSync_.setPendingKeyRotation(true);
            message(tr("已移除设备，网络恢复后完成云端加密密钥更新"));
            return;
        }
        settingsSync_.syncOnceForRotation([this, self, removedDeviceName, attempt](bool okSet) {
            if (!self) return;
            if (!okSet || !accountPage_ || !accountPage_->currentSession().has_value()) {
                keyRotationInFlight_ = false;
                settingsSync_.setPendingKeyRotation(true);
                message(tr("已移除设备，网络恢复后完成云端加密密钥更新"));
                return;
            }
            const AccountSessionData curSess = *accountPage_->currentSession();
            if (curSess.cfgWrapKey.size() != kAccountKeyBytes) {
                keyRotationInFlight_ = false;
                return;
            }
            const uint32_t baseEpoch = curSess.cfgKeyEpoch;
            const uint32_t newEpoch = baseEpoch + 1;
            QByteArray newKCfg = randomBytes(kAccountKeyBytes);
            const QByteArray newEnv =
                aeadSeal(curSess.cfgWrapKey, newKCfg, buildCfgKeyAad(curSess.accountId, newEpoch));
            const std::optional<DeviceRotationBundle> devBundle =
                deviceSync_.reencryptAllForKeyRotation(newKCfg, newEpoch);

            RotateCfgKeyRequest req;
            req.baseCfgEpoch = baseEpoch;
            req.baseDevSyncSeq = devBundle ? devBundle->baseDevSyncSeq : deviceBook_.localDeviceSyncSeq();
            req.baseBasicVersion = settingsSync_.syncedVersion(SettingsCategory::Basic);
            req.baseAdvancedVersion = settingsSync_.syncedVersion(SettingsCategory::Advanced);
            req.newCfgKeyEnvelope = newEnv;
            req.basicCiphertext = settingsSync_.encryptForRotation(SettingsCategory::Basic, newKCfg, newEpoch);
            req.advancedCiphertext = settingsSync_.encryptForRotation(SettingsCategory::Advanced, newKCfg, newEpoch);

            QList<RotatedDeviceSlot> leftoverSlots;
            if (devBundle.has_value()) {
                const qsizetype limit = std::min<qsizetype>(200, devBundle->entries.size());
                req.devices.reserve(limit);
                for (qsizetype i = 0; i < limit; ++i) {
                    const RotatedDeviceSlot &slot = devBundle->entries[i];
                    req.devices.append({slot.recordIdHex, slot.deleted, slot.ciphertext});
                }
                for (qsizetype i = limit; i < devBundle->entries.size(); ++i) {
                    leftoverSlots.append(devBundle->entries[i]);
                }
            }

            accountClient_.rotateCfgKey(
                req, [this, self, newKCfg, newEnv, newEpoch, removedDeviceName, attempt,
                      leftoverSlots](const RotateCfgKeyResult &res) mutable {
                    if (!self) {
                        secureWipe(newKCfg);
                        return;
                    }
                    keyRotationInFlight_ = false;
                    if (!res.status.ok) {
                        secureWipe(newKCfg);
                        if (res.staleCursor && attempt < 3) {
                            startKeyRotationTransaction(removedDeviceName, attempt + 1);
                            return;
                        }
                        settingsSync_.setPendingKeyRotation(true);
                        message(tr("已移除设备，网络恢复后完成云端加密密钥更新"));
                        return;
                    }
                    const uint32_t finalEpoch = res.cfgKeyEpoch > 0 ? res.cfgKeyEpoch : newEpoch;
                    settingsSync_.commitKeyRotation(newKCfg, finalEpoch);
                    applyCfgKeyUpgrade(newKCfg, newEnv, finalEpoch);
                    secureWipe(newKCfg);
                    pendingRemovedDeviceName_.clear();
                    if (leftoverSlots.isEmpty()) {
                        if (options_.syncDevices) deviceSync_.syncNow();
                    } else {
                        auto remaining = std::make_shared<qsizetype>(leftoverSlots.size());
                        for (const RotatedDeviceSlot &extra : leftoverSlots) {
                            SyncDevicePutRequest putExtra;
                            putExtra.recordIdHex = extra.recordIdHex;
                            putExtra.baseVersion = 0;
                            putExtra.clientMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                            putExtra.keyEpoch = finalEpoch;
                            putExtra.deleted = extra.deleted;
                            putExtra.ciphertext = extra.ciphertext;
                            accountClient_.putSyncDevice(putExtra, [self, remaining](const SyncDevicePutResult &) {
                                if (!self) return;
                                if (--(*remaining) == 0 && self->options_.syncDevices) {
                                    self->deviceSync_.syncNow();
                                }
                            });
                        }
                    }
                    if (accountPage_ && (options_.syncSecrets || secretsSync_.secKeyEpoch() > 0)) {
                        accountPage_->showDeviceRemovedPassphraseHint(removedDeviceName);
                    }
                });
        });
    });
}

void MainWindow::applyCloudProxySecretToCore(const QByteArray &secretUtf8, bool clearing) {
    const QString clientProg = coreProgram(false);
    if (!QFileInfo(clientProg).isExecutable()) return;
    const QPointer<MainWindow> self(this);
    auto *tool = new CoreProcess(this);
    auto setState = std::make_shared<std::optional<bool>>();
    connect(tool, &CoreProcess::message, this, [setState](const CoreMessage &msg) {
        if (msg.topic == "proxy-secret") {
            *setState = (msg.value("set") == QLatin1String("1"));
        }
    });
    const QString secretStr = clearing ? QString() : QString::fromUtf8(secretUtf8);
    connect(tool, &CoreProcess::launched, tool, [tool, secretStr] { tool->send(secretStr); });
    connect(tool, &CoreProcess::finished, this, [self, tool, setState](int code) {
        tool->deleteLater();
        if (!self || code != 0 || !setState->has_value()) return;
        if (self->options_.proxyPasswordSaved != **setState) {
            self->options_.proxyPasswordSaved = **setState;
            self->options_.save(self->settings_);
        }
        self->updateProxyUiState();
        self->syncHostSettings();
        if (**setState) self->syncServiceSecretsIfInstalled();
    });
    if (!tool->start(clientProg, {QStringLiteral("--proxy-secret-set"), QDir::toNativeSeparators(dataDirectory_),
                                  QStringLiteral("--ui-control")})) {
        tool->deleteLater();
    }
}

void MainWindow::applyCloudPskToCore(const QByteArray &pskRaw) {
    if (pskRaw.isEmpty()) return;
    const QString clientProg = coreProgram(false);
    if (!QFileInfo(clientProg).isExecutable()) return;
    const QPointer<MainWindow> self(this);
    auto *tool = new CoreProcess(this);
    const QString pskHex = QString::fromLatin1(pskRaw.toHex());
    connect(tool, &CoreProcess::launched, tool, [tool, pskHex] { tool->send(pskHex); });
    connect(tool, &CoreProcess::finished, this, [self, tool](int code) {
        tool->deleteLater();
        if (self && code == 0) self->syncServiceSecretsIfInstalled();
    });
    if (!tool->start(clientProg, {QStringLiteral("--psk-import"), QDir::toNativeSeparators(dataDirectory_),
                                  QStringLiteral("-"), QStringLiteral("--ui-control")})) {
        tool->deleteLater();
    }
}

void MainWindow::syncLocalPskFromCore(std::function<void()> onDone) {
    if (!QFileInfo::exists(QDir(dataDirectory_).filePath(QStringLiteral("psk.dpapi")))) {
        if (onDone) onDone();
        return;
    }
    const QString clientProg = coreProgram(false);
    if (!QFileInfo(clientProg).isExecutable()) {
        if (onDone) onDone();
        return;
    }
    const QPointer<MainWindow> self(this);
    auto *tool = new CoreProcess(this);
    auto keyHex = std::make_shared<QString>();
    connect(tool, &CoreProcess::message, this, [keyHex](const CoreMessage &msg) {
        if (msg.topic == "psk" && !msg.value("key").trimmed().isEmpty()) {
            *keyHex = msg.value("key").trimmed();
        }
    });
    connect(tool, &CoreProcess::finished, this, [self, tool, keyHex, onDone](int code) {
        tool->deleteLater();
        if (!self) return;
        if (code == 0 && !keyHex->isEmpty() && self->credentialVault_) {
            const QByteArray raw = QByteArray::fromHex(keyHex->toLatin1());
            if (!raw.isEmpty()) {
                SecretEntry entry;
                if (const SecretEntry *existing = self->credentialVault_->findEntry(CredentialVault::itemKeyForPsk())) {
                    entry = *existing;
                }
                entry.itemKey = CredentialVault::itemKeyForPsk();
                entry.secretValue = raw;
                entry.fromCloudSync = false;
                entry.updatedAt = QDateTime::currentMSecsSinceEpoch();
                entry.dirty = true;
                if (entry.pendingMutationId.isEmpty()) {
                    entry.pendingMutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                }
                self->credentialVault_->removePendingTombstoneKey(entry.itemKey);
                self->credentialVault_->upsertEntry(entry, false);
                entry.wipe();
                self->credentialVault_->save();
            }
        }
        if (onDone) onDone();
    });
    if (!tool->start(clientProg, {QStringLiteral("--psk-show"), QDir::toNativeSeparators(dataDirectory_),
                                  QStringLiteral("--ui-control")})) {
        tool->deleteLater();
        if (onDone) onDone();
    }
}

void MainWindow::openSecretsSetupDialog(uint32_t currentEpoch) {
    if (!accountPage_ || !accountPage_->currentSession().has_value() || !secretsSetupDialog_ || !secretsSetupSheet_) {
        return;
    }
    secretsSetupDialog_->reset(*accountPage_->currentSession(), currentEpoch);
    showSheet(secretsSetupSheet_);
    if (secretsSetupDialog_->cancelButton()) {
        secretsSetupDialog_->cancelButton()->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::openSecretsUnlockDialog(const SecretsEnvelopeResponse &envelope, bool epochChanged,
                                         const QString &overrideNotice) {
    if (!accountPage_ || !accountPage_->currentSession().has_value() || !secretsUnlockDialog_ || !secretsUnlockSheet_) {
        return;
    }
    secretsUnlockDialog_->reset(*accountPage_->currentSession(), envelope, epochChanged, overrideNotice);
    showSheet(secretsUnlockSheet_);
    if (secretsUnlockDialog_->skipButton()) {
        secretsUnlockDialog_->skipButton()->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::openSecretsRecoveryResetDialog() {
    if (!accountPage_ || !accountPage_->currentSession().has_value() || !secretsRecoveryDialog_ ||
        !secretsRecoverySheet_) {
        return;
    }
    const QPointer<MainWindow> self(this);
    accountClient_.getSecretsEnvelope([self](const SecretsEnvelopeResponse &env) {
        if (!self || !self->accountPage_ || !self->accountPage_->currentSession().has_value()) return;
        if (!env.status.ok) {
            self->message(AccountClient::localizedErrorMessage(env.status));
            return;
        }
        if (!env.configured) {
            self->openSecretsSetupDialog(env.secKeyEpoch);
            return;
        }
        self->secretsRecoveryDialog_->reset(*self->accountPage_->currentSession(), env);
        self->showSheet(self->secretsRecoverySheet_);
    });
}

void MainWindow::openSecretsClearConfirmDialog() {
    if (!accountPage_ || !accountPage_->currentSession().has_value() || !secretsClearDialog_ || !secretsClearSheet_) {
        return;
    }
    secretsClearDialog_->reset(*accountPage_->currentSession());
    showSheet(secretsClearSheet_);
    if (secretsClearDialog_->cancelButton()) {
        secretsClearDialog_->cancelButton()->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::openSecretsPskConflictDialog(const QByteArray &localPskRaw, const QByteArray &cloudPskRaw,
                                              uint64_t remoteVersion) {
    if (!secretsPskConflictDialog_ || !secretsPskConflictSheet_) return;
    secretsPskConflictDialog_->reset(localPskRaw, cloudPskRaw, remoteVersion);
    showSheet(secretsPskConflictSheet_);
    if (secretsPskConflictDialog_->laterButton()) {
        secretsPskConflictDialog_->laterButton()->setFocus(Qt::OtherFocusReason);
    }
}

} // namespace ashdesk
