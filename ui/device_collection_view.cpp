#include "device_collection_view.h"

#include "controls.h"

#include <QByteArray>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStyle>
#include <QSvgRenderer>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>

namespace ashdesk {
namespace {

constexpr int kListThumbW = 64;
constexpr int kListThumbH = 40;
constexpr int kCardSpacing = 12;
constexpr int kCardWideColumns = 4;
constexpr int kCardNarrowColumns = 2;

QString sanitizeKeyForObjectName(const QString &key) {
    QString out;
    out.reserve(key.size());
    for (const QChar c : key) {
        if ((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z')) {
            out += c;
        } else {
            out += u'_';
        }
    }
    return out;
}

class DualSvgIconEngine final : public QIconEngine {
public:
    DualSvgIconEngine(const QByteArray &offSvg, const QByteArray &onSvg)
        : off_(std::make_shared<QSvgRenderer>(offSvg)),
          on_(onSvg.isEmpty() ? off_ : std::make_shared<QSvgRenderer>(onSvg)) {}

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (mode == QIcon::Disabled) {
            painter->setOpacity(painter->opacity() * .45);
        }
        QSvgRenderer *r = (state == QIcon::On ? on_ : off_).get();
        r->render(painter, QRectF(rect));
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

    QIconEngine *clone() const override { return new DualSvgIconEngine(*this); }
    QString key() const override { return QStringLiteral("ashdesk-coll-svg"); }

private:
    std::shared_ptr<QSvgRenderer> off_;
    std::shared_ptr<QSvgRenderer> on_;
};

QIcon makeStarIcon(const QColor &muted, const QColor &active) {
    const QString path = QStringLiteral(
        "<path d=\"m12 3.5 2.65 5.37 5.93.86-4.29 4.18 1.01 5.91L12 17.03l-5.3 2.79 1.01-5.91-4.29-4.18 5.93-.86Z\"/>");
    const QByteArray offSvg =
        QStringLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><g fill=\"none\" stroke=\"%1\" "
            "stroke-width=\"1.75\" stroke-linecap=\"round\" stroke-linejoin=\"round\">%2</g></svg>")
            .arg(muted.name(), path)
            .toUtf8();
    const QByteArray onSvg =
        QStringLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><g fill=\"%1\" stroke=\"%1\" "
            "stroke-width=\"1.5\" stroke-linecap=\"round\" stroke-linejoin=\"round\">%2</g></svg>")
            .arg(active.name(), path)
            .toUtf8();
    return QIcon(new DualSvgIconEngine(offSvg, onSvg));
}

QIcon makeMoreIcon(const QColor &color) {
    const QByteArray svg =
        QStringLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><g fill=\"%1\">"
            "<circle cx=\"5\" cy=\"12\" r=\"1.75\"/><circle cx=\"12\" cy=\"12\" r=\"1.75\"/>"
            "<circle cx=\"19\" cy=\"12\" r=\"1.75\"/></g></svg>")
            .arg(color.name())
            .toUtf8();
    return QIcon(new DualSvgIconEngine(svg, {}));
}

QIcon makeSpinnerIcon(const QColor &color) {
    const QByteArray svg =
        QStringLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
            "<circle cx=\"12\" cy=\"12\" r=\"8\" fill=\"none\" stroke=\"%1\" stroke-width=\"2.2\" stroke-opacity=\"0.25\"/>"
            "<path d=\"M12 4a8 8 0 0 1 8 8\" fill=\"none\" stroke=\"%1\" stroke-width=\"2.2\" stroke-linecap=\"round\"/></svg>")
            .arg(color.name())
            .toUtf8();
    return QIcon(new DualSvgIconEngine(svg, {}));
}

// Deterministic .t1..t6 desktop gradient placeholder (glass.css:210-215) with offline grayscale tint;
// reads zero disk image files per D1-01 / H5-01 S1.
class DeviceThumbnail final : public QWidget {
public:
    DeviceThumbnail(int slot, bool offline, bool compact, bool lanPlaceholder = false,
                    const QColor &lanIconColor = QColor(107, 114, 128), QWidget *parent = nullptr)
        : QWidget(parent),
          slot_(std::clamp(slot, 0, 5)),
          offline_(offline),
          compact_(compact),
          lanPlaceholder_(lanPlaceholder),
          lanIconColor_(lanIconColor) {
        if (compact_) {
            setFixedSize(kListThumbW, kListThumbH);
        } else {
            setMinimumHeight(88);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        }
    }

    bool hasHeightForWidth() const override { return !compact_; }
    int heightForWidth(int width) const override {
        return compact_ ? kListThumbH : std::max(72, width / 2);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const qreal radius = compact_ ? 7.0 : 9.0;
        QPainterPath clip;
        clip.addRoundedRect(r, radius, radius);
        p.setClipPath(clip);

        if (lanPlaceholder_) {
            p.fillRect(r, offline_ ? QColor(140, 146, 156, 36) : QColor(120, 130, 145, 28));
            p.setPen(QPen(QColor(128, 136, 150, 64), 1.0));
            p.drawRoundedRect(r, radius, radius);
            const int iconSide = compact_ ? 20 : 32;
            const QRect iconRect(int((width() - iconSide) / 2), int((height() - iconSide) / 2), iconSide, iconSide);
            lineIcon(QStringLiteral("monitor"), lanIconColor_).paint(&p, iconRect);
            return;
        }

        QColor c0, c1, c2;
        switch (slot_) {
        case 0:
            c0 = QColor("#0B3D91");
            c1 = QColor("#2F8FFF");
            break;
        case 1:
            c0 = QColor("#2A0845");
            c1 = QColor("#C31432");
            break;
        case 2:
            c0 = QColor("#F5B1A0");
            c1 = QColor("#C08AD8");
            c2 = QColor("#5A6FD6");
            break;
        case 3:
            c0 = QColor("#0F5B4A");
            c1 = QColor("#1FB2A0");
            break;
        case 4:
            c0 = QColor("#0E3B43");
            c1 = QColor("#1D6F7A");
            break;
        default:
            c0 = QColor("#8EC5FC");
            c1 = QColor("#E0C3FC");
            c2 = QColor("#6BAF73");
            break;
        }
        if (offline_) {
            auto gray = [](const QColor &c) {
                const int l = qGray(c.rgb());
                const int d = std::max(0, int(l * 0.92));
                return QColor(d, d, d);
            };
            c0 = gray(c0);
            c1 = gray(c1);
            if (c2.isValid()) c2 = gray(c2);
        }

        QLinearGradient grad(r.topLeft(), slot_ == 5 ? r.bottomLeft() : r.bottomRight());
        grad.setColorAt(0.0, c0);
        if (c2.isValid()) {
            grad.setColorAt(0.55, c1);
            grad.setColorAt(1.0, c2);
        } else {
            grad.setColorAt(1.0, c1);
        }
        p.fillRect(r, grad);

        // Minimalist miniature UI panels matching .t1..t6 SVG/CSS aesthetic
        const qreal w = r.width();
        const qreal h = r.height();
        if (slot_ == 0 || slot_ == 2) {
            p.fillRect(QRectF(w * 0.10, h * 0.24, w * 0.40, h * 0.52), QColor(255, 255, 255, 215));
            p.fillRect(QRectF(w * 0.62, h * 0.36, w * 0.28, h * 0.44),
                       slot_ == 0 ? QColor(30, 30, 30, 225) : QColor(255, 255, 255, 175));
        } else {
            p.fillRect(QRectF(w * 0.16, h * 0.18, w * 0.68, h * 0.62),
                       slot_ == 4 ? QColor(255, 255, 255, 230) : QColor(18, 18, 18, 210));
        }
        p.fillRect(QRectF(0, h * 0.88, w, h * 0.12), QColor(0, 0, 0, 64));
    }

private:
    int slot_ = 0;
    bool offline_ = false;
    bool compact_ = true;
    bool lanPlaceholder_ = false;
    QColor lanIconColor_;
};

class StatusDot final : public QWidget {
public:
    explicit StatusDot(DeviceCollectionView::OnlineState state, DeviceCollectionView::WakeUiState wakeState,
                       bool reduceMotion, QWidget *parent = nullptr)
        : QWidget(parent), state_(state), wakeState_(wakeState) {
        setFixedSize(10, 10);
        const bool shouldPulse =
            wakeState_ == DeviceCollectionView::WakeUiState::Sending ||
            wakeState_ == DeviceCollectionView::WakeUiState::Waiting ||
            (wakeState_ == DeviceCollectionView::WakeUiState::None &&
             state_ == DeviceCollectionView::OnlineState::Probing);
        if (shouldPulse && !reduceMotion) {
            auto *pulse = new QTimer(this);
            pulse->setInterval(550);
            connect(pulse, &QTimer::timeout, this, [this] {
                dimmed_ = !dimmed_;
                update();
            });
            pulse->start();
        }
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (wakeState_ == DeviceCollectionView::WakeUiState::Sending ||
            wakeState_ == DeviceCollectionView::WakeUiState::Waiting) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0x9C, 0xA3, 0xAF, dimmed_ ? 95 : 190));
            p.drawEllipse(QRectF(1.0, 1.0, 8.0, 8.0));
            return;
        }
        if (wakeState_ == DeviceCollectionView::WakeUiState::Failed) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xD9, 0x30, 0x36));
            p.drawEllipse(QRectF(1.0, 1.0, 8.0, 8.0));
            return;
        }
        if (state_ == DeviceCollectionView::OnlineState::Offline) {
            p.setPen(QPen(QColor(0x9C, 0xA3, 0xAF), 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QRectF(1.75, 1.75, 6.5, 6.5));
            return;
        }
        QColor fill(0x9C, 0xA3, 0xAF);
        switch (state_) {
        case DeviceCollectionView::OnlineState::Online:
            fill = QColor(0x1F, 0xB2, 0x6B);
            break;
        case DeviceCollectionView::OnlineState::Busy:
            fill = QColor(0xF5, 0xA5, 0x24);
            break;
        case DeviceCollectionView::OnlineState::Offline:
            break;
        case DeviceCollectionView::OnlineState::Probing:
            fill = QColor(0x9C, 0xA3, 0xAF, dimmed_ ? 95 : 190);
            break;
        case DeviceCollectionView::OnlineState::Unknown:
            fill = QColor(0x9C, 0xA3, 0xAF);
            break;
        }
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawEllipse(QRectF(1.0, 1.0, 8.0, 8.0));
    }

private:
    DeviceCollectionView::OnlineState state_;
    DeviceCollectionView::WakeUiState wakeState_;
    bool dimmed_ = false;
};

void setStyleFlag(QWidget *widget, const char *name, const QVariant &value) {
    if (!widget || widget->property(name) == value) return;
    widget->setProperty(name, value);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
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

} // namespace

DeviceCollectionView::DeviceCollectionView(Mode mode, QWidget *parent) : QWidget(parent), mode_(mode) {
    setObjectName(mode_ == Mode::HomeQuickAccess ? QStringLiteral("homeDevices") : QStringLiteral("allDevices"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    scrollArea_ = new QScrollArea(this);
    scrollArea_->setObjectName(QStringLiteral("deviceCollectionScroll"));
    scrollArea_->setWidgetResizable(true);
    scrollArea_->setFrameShape(QFrame::NoFrame);
    scrollArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    contentHost_ = new QWidget;
    contentHost_->setObjectName(QStringLiteral("deviceCollectionContent"));
    contentHost_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    hostLayout_ = new QVBoxLayout(contentHost_);
    hostLayout_->setContentsMargins(4, 4, 4, 4);
    hostLayout_->setSpacing(8);

    emptyLabel_ = new QLabel;
    emptyLabel_->setObjectName(QStringLiteral("collectionEmpty"));
    emptyLabel_->setTextFormat(Qt::PlainText);
    emptyLabel_->setAlignment(Qt::AlignCenter);
    emptyLabel_->setWordWrap(true);
    emptyLabel_->setProperty("role", QStringLiteral("subtitle"));
    emptyLabel_->setContentsMargins(16, 48, 16, 48);
    emptyLabel_->hide();
    hostLayout_->addWidget(emptyLabel_);

    skeletonContainer_ = new QWidget;
    skeletonContainer_->setObjectName(QStringLiteral("loadingSkeleton"));
    skeletonContainer_->setAccessibleName(QCoreApplication::translate("ashdesk", "正在加载"));
    skeletonContainer_->setProperty("aria-busy", true);
    skeletonContainer_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    {
        auto *skelLayout = new QVBoxLayout(skeletonContainer_);
        skelLayout->setContentsMargins(0, 0, 0, 0);
        skelLayout->setSpacing(6);
        for (int i = 0; i < 4; ++i) {
            auto *row = new QFrame;
            row->setObjectName(QStringLiteral("skeletonRow%1").arg(i));
            row->setProperty("role", QStringLiteral("dlRow"));
            row->setFixedHeight(56);
            auto *rl = new QHBoxLayout(row);
            rl->setContentsMargins(10, 8, 10, 8);
            rl->setSpacing(14);
            auto *thumb = new QFrame;
            thumb->setFixedSize(kListThumbW, kListThumbH);
            thumb->setStyleSheet(QStringLiteral("background: rgba(156, 163, 175, 42); border-radius: 6px;"));
            rl->addWidget(thumb);
            auto *col = new QVBoxLayout;
            col->setSpacing(6);
            auto *line1 = new QFrame;
            line1->setFixedSize(140, 12);
            line1->setStyleSheet(QStringLiteral("background: rgba(156, 163, 175, 52); border-radius: 4px;"));
            auto *line2 = new QFrame;
            line2->setFixedSize(96, 10);
            line2->setStyleSheet(QStringLiteral("background: rgba(156, 163, 175, 36); border-radius: 4px;"));
            col->addWidget(line1);
            col->addWidget(line2);
            rl->addLayout(col, 1);
            skelLayout->addWidget(row);
        }
    }
    skeletonContainer_->hide();
    hostLayout_->addWidget(skeletonContainer_);

    listContainer_ = new QWidget;
    listContainer_->setObjectName(QStringLiteral("deviceListContainer"));
    listContainer_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *listLayout = new QVBoxLayout(listContainer_);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->setSpacing(0);
    hostLayout_->addWidget(listContainer_);

    cardsContainer_ = new QWidget;
    cardsContainer_->setObjectName(QStringLiteral("deviceCardsContainer"));
    cardsContainer_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *cardsGrid = new QGridLayout(cardsContainer_);
    cardsGrid->setContentsMargins(0, 0, 0, 0);
    cardsGrid->setSpacing(kCardSpacing);
    hostLayout_->addWidget(cardsContainer_);
    hostLayout_->addStretch(1);

    scrollArea_->setWidget(contentHost_);
    outer->addWidget(scrollArea_, 1);
}

void DeviceCollectionView::setMode(Mode mode) {
    if (mode_ == mode) return;
    mode_ = mode;
    rebuild();
}

void DeviceCollectionView::setViewMode(ViewMode viewMode) {
    if (viewMode_ == viewMode) return;
    viewMode_ = viewMode;
    rebuild();
}

void DeviceCollectionView::setItems(const QList<DeviceItem> &items, const QString &emptyMessage) {
    items_ = items;
    if (!emptyMessage.isEmpty() || items.isEmpty()) {
        emptyMessage_ = emptyMessage;
    }
    rebuild();
}

void DeviceCollectionView::setEmptyMessage(const QString &emptyMessage) {
    emptyMessage_ = emptyMessage;
    emptyLabel_->setText(emptyMessage_);
}

void DeviceCollectionView::setLoading(bool loading) {
    if (loading_ == loading) return;
    loading_ = loading;
    rebuild();
}

void DeviceCollectionView::setReduceMotion(bool reduceMotion) {
    if (reduceMotion_ == reduceMotion) return;
    reduceMotion_ = reduceMotion;
    rebuild();
}

void DeviceCollectionView::setNarrowMode(bool narrow) {
    explicitNarrow_ = true;
    if (narrow_ == narrow) return;
    narrow_ = narrow;
    rebuild();
}

void DeviceCollectionView::clearExplicitNarrowOverride() {
    explicitNarrow_ = false;
    updateAutoNarrow();
}

void DeviceCollectionView::setColors(const QColor &textColor, const QColor &mutedColor, const QColor &starActiveColor) {
    textColor_ = textColor;
    mutedColor_ = mutedColor;
    starActiveColor_ = starActiveColor;
    rebuild();
}

QWidget *DeviceCollectionView::rowWidget(const QString &key) const {
    const QString suffix = sanitizeKeyForObjectName(key);
    const QString name = (viewMode_ == ViewMode::Cards ? QStringLiteral("deviceCard-") : QStringLiteral("deviceRow-")) + suffix;
    return findChild<QWidget *>(name);
}

QPushButton *DeviceCollectionView::starButton(const QString &key) const {
    return findChild<QPushButton *>(QStringLiteral("deviceStar-") + sanitizeKeyForObjectName(key));
}

QPushButton *DeviceCollectionView::connectButton(const QString &key) const {
    return findChild<QPushButton *>(QStringLiteral("deviceConnect-") + sanitizeKeyForObjectName(key));
}

QPushButton *DeviceCollectionView::permButton(const QString &key) const {
    return findChild<QPushButton *>(QStringLiteral("devicePerms-") + sanitizeKeyForObjectName(key));
}

QPushButton *DeviceCollectionView::moreButton(const QString &key) const {
    return findChild<QPushButton *>(QStringLiteral("deviceMore-") + sanitizeKeyForObjectName(key));
}

QPushButton *DeviceCollectionView::lanAddButton(const QString &key) const {
    return findChild<QPushButton *>(QStringLiteral("deviceLanAdd-") + sanitizeKeyForObjectName(key));
}

void DeviceCollectionView::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    updateAutoNarrow();
}

bool DeviceCollectionView::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::MouseButtonDblClick) {
        if (auto *mouse = static_cast<QMouseEvent *>(event); mouse->button() == Qt::LeftButton) {
            if (auto *w = qobject_cast<QWidget *>(watched)) {
                const QString targetKey = w->property("deviceKey").toString();
                const bool canConnect = w->property("canConnect").toBool();
                const bool busy = w->property("actionBusy").toBool();
                if (!targetKey.isEmpty() && canConnect && !busy) {
                    emit connectRequested(targetKey);
                    return true;
                }
            }
        }
    }
    // 行上的字、按钮自己不处理右键，事件冒到行或卡片上。局域网发现的条目没有菜单；行在忙（撤销配对还没回来）时也没有，同 ⋯
    if (event->type() == QEvent::ContextMenu) {
        auto *w = qobject_cast<QWidget *>(watched);
        const QString targetKey = w ? w->property("deviceKey").toString() : QString();
        if (!targetKey.isEmpty() && !w->property("lanEntry").toBool() && !w->property("actionBusy").toBool()) {
            const auto *menuEvent = static_cast<QContextMenuEvent *>(event);
            const QPoint at = menuEvent->reason() == QContextMenuEvent::Keyboard ? w->mapToGlobal(w->rect().center())
                                                                                : menuEvent->globalPos();
            emit contextMenuRequested(targetKey, at, w->property("canConnect").toBool());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void DeviceCollectionView::updateAutoNarrow() {
    if (explicitNarrow_) return;
    const int refWidth = window() && window()->width() > 0 ? window()->width() : width();
    const bool wantNarrow = refWidth > 0 && refWidth < kDeviceNarrowBreakpointPx;
    if (narrow_ != wantNarrow) {
        narrow_ = wantNarrow;
        rebuild();
    }
}

void DeviceCollectionView::rebuild() {
    clearLayout(listContainer_->layout());
    clearLayout(cardsContainer_->layout());

    if (items_.isEmpty()) {
        listContainer_->hide();
        cardsContainer_->hide();
        emptyLabel_->setText(emptyMessage_);
        if (loading_) {
            emptyLabel_->hide();
            skeletonContainer_->show();
        } else {
            skeletonContainer_->hide();
            emptyLabel_->show();
        }
        return;
    }

    skeletonContainer_->hide();
    emptyLabel_->hide();
    if (viewMode_ == ViewMode::List) {
        cardsContainer_->hide();
        listContainer_->show();
        auto *vbox = qobject_cast<QVBoxLayout *>(listContainer_->layout());
        for (const DeviceItem &item : std::as_const(items_)) {
            vbox->addWidget(buildListRow(item, sanitizeKeyForObjectName(item.record.key)));
        }
    } else {
        listContainer_->hide();
        cardsContainer_->show();
        auto *grid = qobject_cast<QGridLayout *>(cardsContainer_->layout());
        const int cols = narrow_ ? kCardNarrowColumns : kCardWideColumns;
        for (int c = 0; c < kCardWideColumns; ++c) {
            grid->setColumnStretch(c, c < cols ? 1 : 0);
        }
        for (qsizetype i = 0; i < items_.size(); ++i) {
            const int row = static_cast<int>(i / cols);
            const int col = static_cast<int>(i % cols);
            grid->addWidget(buildCardTile(items_[i], sanitizeKeyForObjectName(items_[i].record.key)), row, col);
        }
    }
}

QWidget *DeviceCollectionView::buildListRow(const DeviceItem &item, const QString &suffix) {
    const DeviceRecord &rec = item.record;
    const QString title = titleFor(rec);
    auto *row = new QFrame;
    row->setObjectName(QStringLiteral("deviceRow-") + suffix);
    row->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    row->setProperty("deviceKey", rec.key);
    row->setProperty("canConnect", !rec.connectTarget.isEmpty() && !item.closedByPeer);
    row->setProperty("actionBusy", item.actionBusy);
    row->setProperty("lanEntry", item.lanEntry);
    row->setProperty("role", mode_ == Mode::FullDevices ? QStringLiteral("dvRow") : QStringLiteral("dlRow"));
    row->installEventFilter(this);

    auto *hl = new QHBoxLayout(row);
    hl->setContentsMargins(10, 8, 10, 8);
    hl->setSpacing(narrow_ ? 8 : 14);

    if (!narrow_) {
        const bool isOfflineThumb = item.onlineState == OnlineState::Offline || item.closedByPeer;
        auto *thumb = new DeviceThumbnail(rec.gradientSlot(), isOfflineThumb, true, item.lanEntry,
                                          item.closedByPeer ? mutedColor_ : textColor_);
        thumb->setObjectName(QStringLiteral("deviceThumb-") + suffix);
        thumb->setProperty("offlineThumb", isOfflineThumb);
        hl->addWidget(thumb, 0, Qt::AlignVCenter);
    }

    auto *nameCol = new QVBoxLayout;
    nameCol->setSpacing(2);
    auto *nameLabel = new QLabel(title);
    nameLabel->setObjectName(QStringLiteral("deviceName-") + suffix);
    nameLabel->setTextFormat(Qt::PlainText);
    nameLabel->setMinimumWidth(0);
    nameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    QFont boldFont = nameLabel->font();
    boldFont.setBold(true);
    nameLabel->setFont(boldFont);
    nameCol->addWidget(nameLabel);

    // 首页没标签、也不知道机器名时第二行没东西可写（不把设备代码再写一遍）：藏起来但照占一行高，行和行一样高
    const QString subtitle = formatSubtitle(item);
    auto *subLabel = new QLabel(subtitle.isEmpty() ? title : subtitle);
    subLabel->setObjectName(QStringLiteral("deviceSubtitle-") + suffix);
    subLabel->setTextFormat(Qt::PlainText);
    subLabel->setProperty("role", QStringLiteral("subtitle"));
    subLabel->setMinimumWidth(0);
    QSizePolicy subPolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    subPolicy.setRetainSizeWhenHidden(true);
    subLabel->setSizePolicy(subPolicy);
    if (subtitle.isEmpty()) subLabel->hide();
    nameCol->addWidget(subLabel);

    if (mode_ == Mode::FullDevices && item.showTrustLine && !item.trustText.isEmpty()) {
        auto *trustLabel = new QLabel(item.trustText);
        trustLabel->setObjectName(QStringLiteral("deviceTrust-") + suffix);
        trustLabel->setTextFormat(Qt::PlainText);
        trustLabel->setProperty("role", QStringLiteral("trustState"));
        setStyleFlag(trustLabel, "level", item.trustLevel);
        trustLabel->setMinimumWidth(0);
        trustLabel->setWordWrap(true);
        nameCol->addWidget(trustLabel);
    }
    hl->addLayout(nameCol, 1);

    auto *statusBox = new QWidget;
    statusBox->setObjectName(QStringLiteral("deviceStatusBox-") + suffix);
    statusBox->setMinimumWidth(narrow_ ? 72 : 120);
    const QString statusTip = formatStatusTooltip(item);
    statusBox->setToolTip(statusTip);
    auto *statusLayout = new QHBoxLayout(statusBox);
    statusLayout->setContentsMargins(0, 0, 0, 0);
    statusLayout->setSpacing(6);
    statusLayout->addWidget(new StatusDot(item.onlineState, item.wakeUiState, reduceMotion_), 0, Qt::AlignVCenter);
    auto *statusCol = new QVBoxLayout;
    statusCol->setContentsMargins(0, 0, 0, 0);
    statusCol->setSpacing(1);
    auto *statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(0, 0, 0, 0);
    statusRow->setSpacing(6);
    auto *statusLabel = new QLabel(formatStatusText(item));
    statusLabel->setObjectName(QStringLiteral("deviceStatus-") + suffix);
    statusLabel->setTextFormat(Qt::PlainText);
    statusLabel->setToolTip(statusTip);
    statusLabel->setMinimumWidth(0);
    statusRow->addWidget(statusLabel, 0, Qt::AlignVCenter);
    if (item.wakeUiState == WakeUiState::Failed) {
        auto *whyBtn = new QPushButton(QCoreApplication::translate("ashdesk", "看原因"));
        whyBtn->setObjectName(QStringLiteral("deviceWakeWhy-") + suffix);
        whyBtn->setProperty("role", QStringLiteral("link"));
        whyBtn->setCursor(Qt::PointingHandCursor);
        whyBtn->setFlat(true);
        connect(whyBtn, &QPushButton::clicked, this, [this, key = rec.key] { emit wakeDetailsRequested(key); });
        statusRow->addWidget(whyBtn, 0, Qt::AlignVCenter);
    }
    statusRow->addStretch(1);
    statusCol->addLayout(statusRow);
    if (item.wakeUiState == WakeUiState::Waiting) {
        const QString waited = QStringLiteral("%1:%2")
                                   .arg(std::max(0, item.wakeElapsedSec) / 60)
                                   .arg(std::max(0, item.wakeElapsedSec) % 60, 2, 10, u'0');
        auto *elapsedLabel = new QLabel(QCoreApplication::translate("ashdesk", "已等 %1").arg(waited));
        elapsedLabel->setObjectName(QStringLiteral("deviceWakeElapsed-") + suffix);
        elapsedLabel->setTextFormat(Qt::PlainText);
        elapsedLabel->setProperty("role", QStringLiteral("subtitle"));
        statusCol->addWidget(elapsedLabel);
    }
    statusLayout->addLayout(statusCol, 1);
    hl->addWidget(statusBox, 0, Qt::AlignVCenter);

    if (mode_ == Mode::FullDevices && !narrow_) {
        if (rec.paired) {
            const QString permTip = formatPermissionTooltip(rec.paired->permsMask);
            auto *permBtn = new QPushButton(formatPermissionButtonSummary(rec.paired->permsMask));
            permBtn->setObjectName(QStringLiteral("devicePerms-") + suffix);
            permBtn->setProperty("role", QStringLiteral("permSummary"));
            permBtn->setCursor(Qt::PointingHandCursor);
            permBtn->setToolTip(permTip);
            permBtn->setAccessibleName(
                QCoreApplication::translate("ashdesk", "%1 的权限：%2").arg(title, permTip));
            permBtn->setEnabled(!item.actionBusy);
            connect(permBtn, &QPushButton::clicked, this, [this, key = rec.key] { emit permissionsRequested(key); });
            hl->addWidget(permBtn, 0, Qt::AlignVCenter);
        } else {
            auto *unpaired = new QLabel(QCoreApplication::translate("ashdesk", "未配对"));
            unpaired->setObjectName(QStringLiteral("deviceUnpaired-") + suffix);
            unpaired->setTextFormat(Qt::PlainText);
            unpaired->setProperty("role", QStringLiteral("subtitle"));
            hl->addWidget(unpaired, 0, Qt::AlignVCenter);
        }
    }

    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(4);

    if (item.lanEntry) {
        if (item.lanAlreadyAdded) {
            // Reserve 32x32 slot 0 width so the Connect column aligns with rows that show "+".
            auto *slot0 = new QWidget;
            slot0->setFixedSize(32, 32);
            actions->addWidget(slot0, 0, Qt::AlignVCenter);
        } else {
            auto *addBtn = new QPushButton;
            addBtn->setObjectName(QStringLiteral("deviceLanAdd-") + suffix);
            addBtn->setProperty("role", QStringLiteral("addLan"));
            addBtn->setCursor(Qt::PointingHandCursor);
            addBtn->setIcon(lineIcon(QStringLiteral("plus"), textColor_));
            addBtn->setIconSize(QSize(16, 16));
            addBtn->setFixedSize(32, 32);
            addBtn->setToolTip(QCoreApplication::translate("ashdesk", "加入列表"));
            addBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "把 %1 加入列表").arg(title));
            connect(addBtn, &QPushButton::clicked, this, [this, key = rec.key] { emit lanAddRequested(key); });
            actions->addWidget(addBtn, 0, Qt::AlignVCenter);
        }
    } else {
        auto *starBtn = new QPushButton;
        starBtn->setObjectName(QStringLiteral("deviceStar-") + suffix);
        starBtn->setProperty("role", QStringLiteral("star"));
        starBtn->setCheckable(true);
        starBtn->setChecked(rec.favorite);
        starBtn->setCursor(Qt::PointingHandCursor);
        starBtn->setIcon(makeStarIcon(mutedColor_, starActiveColor_));
        starBtn->setIconSize(QSize(16, 16));
        starBtn->setFixedSize(32, 28);
        starBtn->setEnabled(!item.actionBusy);
        starBtn->setAccessibleName(
            rec.favorite ? QCoreApplication::translate("ashdesk", "取消收藏 %1").arg(title)
                         : QCoreApplication::translate("ashdesk", "收藏 %1").arg(title));
        starBtn->setToolTip(starBtn->accessibleName());
        connect(starBtn, &QPushButton::clicked, this, [this, key = rec.key](bool checked) {
            emit favoriteToggled(key, checked);
        });
        actions->addWidget(starBtn, 0, Qt::AlignVCenter);
    }

    if (!rec.connectTarget.isEmpty() && !(item.lanEntry && item.closedByPeer) &&
        !(item.wakeUiState == WakeUiState::Failed && !item.wakeAvailable)) {
        auto *connBtn = new QPushButton;
        connBtn->setObjectName(QStringLiteral("deviceConnect-") + suffix);
        connBtn->setCursor(Qt::PointingHandCursor);
        connBtn->setMinimumWidth(narrow_ ? 64 : 76);
        connBtn->setFixedHeight(32);
        if (item.wakeUiState == WakeUiState::Sending || item.wakeUiState == WakeUiState::Waiting) {
            connBtn->setText(QCoreApplication::translate("ashdesk", "唤醒中"));
            connBtn->setIcon(makeSpinnerIcon(textColor_));
            connBtn->setIconSize(QSize(14, 14));
            connBtn->setEnabled(false);
            connBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "正在唤醒 %1").arg(title));
        } else if (item.wakeUiState == WakeUiState::Failed) {
            connBtn->setText(QCoreApplication::translate("ashdesk", "重试"));
            connBtn->setEnabled(!item.actionBusy);
            connBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "重新唤醒 %1").arg(title));
            connect(connBtn, &QPushButton::clicked, this, [this, key = rec.key] { emit wakeRequested(key); });
        } else if (item.wakeAvailable && item.onlineState == OnlineState::Offline) {
            connBtn->setText(QCoreApplication::translate("ashdesk", "唤醒"));
            connBtn->setIcon(lineIcon(QStringLiteral("zap"), textColor_));
            connBtn->setIconSize(QSize(14, 14));
            connBtn->setEnabled(!item.waking && !item.actionBusy);
            connBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "唤醒 %1").arg(title));
            connect(connBtn, &QPushButton::clicked, this, [this, key = rec.key] { emit wakeRequested(key); });
        } else {
            connBtn->setText(item.connecting ? QCoreApplication::translate("ashdesk", "连接中")
                                             : QCoreApplication::translate("ashdesk", "连接"));
            connBtn->setProperty("connecting", item.connecting);
            connBtn->setProperty("aria-busy", item.connecting);
            if (item.connecting) {
                connBtn->setIcon(makeSpinnerIcon(textColor_));
                connBtn->setIconSize(QSize(14, 14));
            }
            connBtn->setEnabled(!item.connecting && !item.actionBusy && !item.closedByPeer);
            connBtn->setAccessibleName(
                (item.connecting ? QCoreApplication::translate("ashdesk", "正在连接 %1")
                                 : QCoreApplication::translate("ashdesk", "连接 %1"))
                    .arg(title));
            connect(connBtn, &QPushButton::clicked, this, [this, key = rec.key] { emit connectRequested(key); });
        }
        actions->addWidget(connBtn, 0, Qt::AlignVCenter);
    } else if ((item.lanEntry && item.closedByPeer) ||
               (item.wakeUiState == WakeUiState::Failed && !item.wakeAvailable)) {
        auto *slot1 = new QWidget;
        slot1->setFixedSize(narrow_ ? 64 : 76, 32);
        actions->addWidget(slot1, 0, Qt::AlignVCenter);
    }

    if (mode_ == Mode::FullDevices) {
        if (!item.lanEntry) {
            auto *moreBtn = new QPushButton;
            moreBtn->setObjectName(QStringLiteral("deviceMore-") + suffix);
            moreBtn->setProperty("role", QStringLiteral("rowMore"));
            moreBtn->setCursor(Qt::PointingHandCursor);
            moreBtn->setIcon(makeMoreIcon(mutedColor_));
            moreBtn->setIconSize(QSize(16, 16));
            moreBtn->setFixedSize(32, 28);
            moreBtn->setEnabled(!item.actionBusy);
            moreBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "%1 的更多操作").arg(title));
            moreBtn->setToolTip(moreBtn->accessibleName());
            connect(moreBtn, &QPushButton::clicked, this, [this, moreBtn, key = rec.key] {
                emit moreRequested(key, moreBtn->mapToGlobal(QPoint(moreBtn->width(), moreBtn->height())), moreBtn);
            });
            actions->addWidget(moreBtn, 0, Qt::AlignVCenter);
        } else {
            auto *slot2 = new QWidget;
            slot2->setFixedSize(32, 32);
            actions->addWidget(slot2, 0, Qt::AlignVCenter);
        }
    }

    hl->addLayout(actions);
    return row;
}

QWidget *DeviceCollectionView::buildCardTile(const DeviceItem &item, const QString &suffix) {
    const DeviceRecord &rec = item.record;
    const QString title = titleFor(rec);
    auto *tile = new QFrame;
    tile->setObjectName(QStringLiteral("deviceCard-") + suffix);
    tile->setProperty("role", QStringLiteral("content"));
    tile->setProperty("deviceKey", rec.key);
    tile->setProperty("canConnect", !rec.connectTarget.isEmpty() && !item.closedByPeer);
    tile->setProperty("actionBusy", item.actionBusy);
    tile->setProperty("lanEntry", item.lanEntry);
    tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tile->installEventFilter(this);

    auto *vl = new QVBoxLayout(tile);
    vl->setContentsMargins(8, 8, 8, 8);
    vl->setSpacing(8);

    const bool isOfflineThumb = item.onlineState == OnlineState::Offline || item.closedByPeer;
    auto *thumb = new DeviceThumbnail(rec.gradientSlot(), isOfflineThumb, false, item.lanEntry,
                                      item.closedByPeer ? mutedColor_ : textColor_);
    thumb->setObjectName(QStringLiteral("deviceCardThumb-") + suffix);
    thumb->setProperty("offlineThumb", isOfflineThumb);
    vl->addWidget(thumb);

    auto *meta = new QHBoxLayout;
    meta->setContentsMargins(4, 0, 4, 2);
    meta->setSpacing(6);
    auto *dot = new StatusDot(item.onlineState, item.wakeUiState, reduceMotion_);
    const QString statusTip = formatStatusTooltip(item);
    dot->setToolTip(statusTip);
    meta->addWidget(dot, 0, Qt::AlignVCenter);

    auto *nameLabel = new QLabel(title);
    nameLabel->setObjectName(QStringLiteral("deviceName-") + suffix);
    nameLabel->setTextFormat(Qt::PlainText);
    nameLabel->setMinimumWidth(0);
    nameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    QFont boldFont = nameLabel->font();
    boldFont.setBold(true);
    nameLabel->setFont(boldFont);
    meta->addWidget(nameLabel, 1);

    if (!item.lanEntry) {
        auto *starBtn = new QPushButton;
        starBtn->setObjectName(QStringLiteral("deviceStar-") + suffix);
        starBtn->setProperty("role", QStringLiteral("star"));
        starBtn->setCheckable(true);
        starBtn->setChecked(rec.favorite);
        starBtn->setCursor(Qt::PointingHandCursor);
        starBtn->setIcon(makeStarIcon(mutedColor_, starActiveColor_));
        starBtn->setIconSize(QSize(15, 15));
        starBtn->setFixedSize(26, 24);
        starBtn->setEnabled(!item.actionBusy);
        starBtn->setAccessibleName(
            rec.favorite ? QCoreApplication::translate("ashdesk", "取消收藏 %1").arg(title)
                         : QCoreApplication::translate("ashdesk", "收藏 %1").arg(title));
        connect(starBtn, &QPushButton::clicked, this, [this, key = rec.key](bool checked) {
            emit favoriteToggled(key, checked);
        });
        meta->addWidget(starBtn);
    }
    vl->addLayout(meta);

    const bool showConnect = !rec.connectTarget.isEmpty() && !(item.lanEntry && item.closedByPeer) &&
                             !(item.wakeUiState == WakeUiState::Failed && !item.wakeAvailable);
    const bool showMore = (mode_ == Mode::FullDevices && !item.lanEntry);
    if (showConnect || showMore) {
        auto *actRow = new QHBoxLayout;
        actRow->setContentsMargins(4, 0, 4, 0);
        actRow->setSpacing(6);
        if (showConnect) {
            auto *connBtn = new QPushButton;
            connBtn->setObjectName(QStringLiteral("deviceConnect-") + suffix);
            connBtn->setCursor(Qt::PointingHandCursor);
            if (item.wakeUiState == WakeUiState::Sending || item.wakeUiState == WakeUiState::Waiting) {
                connBtn->setText(QCoreApplication::translate("ashdesk", "唤醒中"));
                connBtn->setProperty("aria-busy", true);
                connBtn->setIcon(makeSpinnerIcon(textColor_));
                connBtn->setIconSize(QSize(14, 14));
                connBtn->setEnabled(false);
                connBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "正在唤醒 %1").arg(title));
            } else if (item.wakeUiState == WakeUiState::Failed) {
                connBtn->setText(QCoreApplication::translate("ashdesk", "重试"));
                connBtn->setEnabled(!item.actionBusy);
                connBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "重新唤醒 %1").arg(title));
                connect(connBtn, &QPushButton::clicked, this, [this, key = rec.key] { emit wakeRequested(key); });
            } else if (item.wakeAvailable && item.onlineState == OnlineState::Offline) {
                connBtn->setText(QCoreApplication::translate("ashdesk", "唤醒"));
                connBtn->setIcon(lineIcon(QStringLiteral("zap"), textColor_));
                connBtn->setIconSize(QSize(14, 14));
                connBtn->setEnabled(!item.waking && !item.actionBusy);
                connBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "唤醒 %1").arg(title));
                connect(connBtn, &QPushButton::clicked, this, [this, key = rec.key] { emit wakeRequested(key); });
            } else {
                connBtn->setText(item.connecting ? QCoreApplication::translate("ashdesk", "连接中")
                                                 : QCoreApplication::translate("ashdesk", "连接"));
                connBtn->setProperty("connecting", item.connecting);
                connBtn->setProperty("aria-busy", item.connecting);
                if (item.connecting) {
                    connBtn->setIcon(makeSpinnerIcon(textColor_));
                    connBtn->setIconSize(QSize(14, 14));
                    connBtn->setAccessibleName(
                        QCoreApplication::translate("ashdesk", "正在连接 %1").arg(title));
                } else {
                    connBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "连接 %1").arg(title));
                }
                connBtn->setEnabled(!item.connecting && !item.actionBusy && !item.closedByPeer);
                connect(connBtn, &QPushButton::clicked, this, [this, key = rec.key] { emit connectRequested(key); });
            }
            actRow->addWidget(connBtn, 1);
        } else {
            actRow->addStretch(1);
        }

        if (showMore) {
            auto *moreBtn = new QPushButton;
            moreBtn->setObjectName(QStringLiteral("deviceMore-") + suffix);
            moreBtn->setProperty("role", QStringLiteral("rowMore"));
            moreBtn->setCursor(Qt::PointingHandCursor);
            moreBtn->setIcon(makeMoreIcon(mutedColor_));
            moreBtn->setIconSize(QSize(15, 15));
            moreBtn->setFixedSize(28, 28);
            moreBtn->setEnabled(!item.actionBusy);
            moreBtn->setAccessibleName(QCoreApplication::translate("ashdesk", "%1 的更多操作").arg(title));
            moreBtn->setToolTip(moreBtn->accessibleName());
            connect(moreBtn, &QPushButton::clicked, this, [this, moreBtn, key = rec.key] {
                emit moreRequested(key, moreBtn->mapToGlobal(QPoint(moreBtn->width(), moreBtn->height())), moreBtn);
            });
            actRow->addWidget(moreBtn);
        }
        vl->addLayout(actRow);
    }

    return tile;
}

QString DeviceCollectionView::formatStatusText(const DeviceItem &item) const {
    if (item.wakeUiState == WakeUiState::Sending) {
        return QCoreApplication::translate("ashdesk", "正在发送唤醒");
    }
    if (item.wakeUiState == WakeUiState::Waiting) {
        return QCoreApplication::translate("ashdesk", "等待上线");
    }
    if (item.wakeUiState == WakeUiState::Failed) {
        return QCoreApplication::translate("ashdesk", "没能唤醒");
    }
    if (!item.statusText.isEmpty()) return item.statusText;
    if (item.closedByPeer) return QCoreApplication::translate("ashdesk", "已关闭远程控制");
    switch (item.onlineState) {
    case OnlineState::Online:
        return QCoreApplication::translate("ashdesk", "在线");
    case OnlineState::Busy:
        return QCoreApplication::translate("ashdesk", "正在被控");
    case OnlineState::Offline:
        return QCoreApplication::translate("ashdesk", "离线");
    case OnlineState::Probing:
        return QCoreApplication::translate("ashdesk", "查询中");
    case OnlineState::Unknown:
        return QCoreApplication::translate("ashdesk", "状态未知");
    }
    return {};
}

QString DeviceCollectionView::formatStatusTooltip(const DeviceItem &item) const {
    if (!item.statusTooltip.isEmpty()) return item.statusTooltip;
    if (item.closedByPeer) return {};
    switch (item.onlineState) {
    case OnlineState::Probing:
        return QCoreApplication::translate("ashdesk", "正在查询在线状态");
    case OnlineState::Busy:
        return QCoreApplication::translate("ashdesk", "有人正在控制这台设备");
    case OnlineState::Unknown:
        return QCoreApplication::translate("ashdesk", "没连上信令服务器，暂时不知道对方在不在线");
    case OnlineState::Online:
    case OnlineState::Offline:
        return {};
    }
    return {};
}

QString DeviceCollectionView::titleFor(const DeviceRecord &record) const {
    return mode_ == Mode::HomeQuickAccess ? record.labelOrId() : record.displayName();
}

QString DeviceCollectionView::formatSubtitle(const DeviceItem &item) const {
    if (!item.subtitleOverride.isEmpty()) return item.subtitleOverride;
    const DeviceRecord &rec = item.record;
    if (mode_ == Mode::HomeQuickAccess) return rec.labelDetail();
    QString base = rec.displayId();
    // Review M1: surface differing self-reported engineName so heuristic bindings stay transparent
    if (rec.paired && !rec.paired->engineName.isEmpty() &&
        rec.paired->engineName.compare(rec.displayName(), Qt::CaseInsensitive) != 0 &&
        rec.paired->engineName != base) {
        base += QStringLiteral(" · ") + rec.paired->engineName;
    }
    return base;
}

} // namespace ashdesk
