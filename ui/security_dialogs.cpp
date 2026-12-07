#include "security_dialogs.h"

#include "qrcodegen.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QPainter>
#include <QPainterPath>
#include <QUrl>
#include <QUrlQuery>
#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <cstring>
#endif

namespace ashdesk {
namespace {

constexpr int kQrWidgetSize = 176;
constexpr int kQrQuietPadding = 10;
constexpr qreal kQrCornerRadius = 12.0;

constexpr qsizetype kFixedPasswordMin = 8;
constexpr qsizetype kFixedPasswordMax = 64;
constexpr char16_t kPrintableFirst = 0x20;
constexpr char16_t kPrintableLast = 0x7E;

} // namespace

QrCodeWidget::QrCodeWidget(QWidget *parent) : QWidget(parent) {
    setFixedSize(kQrWidgetSize, kQrWidgetSize);
    setAccessibleName(tr("二次验证密钥的二维码"));
}

bool QrCodeWidget::setText(const QString &text) {
    size_ = 0;
    modules_.clear();
    if (text.isEmpty()) {
        update();
        return false;
    }
    const QByteArray utf8 = text.toUtf8();
    try {
        const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(utf8.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
        const int n = qr.getSize();
        size_ = n;
        modules_.resize(qsizetype(n) * qsizetype(n));
        for (int y = 0; y < n; ++y) {
            for (int x = 0; x < n; ++x) {
                modules_[qsizetype(y) * qsizetype(n) + qsizetype(x)] = qr.getModule(x, y);
            }
        }
        update();
        return true;
    } catch (const qrcodegen::data_too_long &) {
        update();
        return false;
    }
}

bool QrCodeWidget::moduleAt(int x, int y) const {
    if (x < 0 || y < 0 || x >= size_ || y >= size_) return false;
    return modules_[qsizetype(y) * qsizetype(size_) + qsizetype(x)];
}

void QrCodeWidget::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF bounds(0.5, 0.5, width() - 1.0, height() - 1.0);
    QPainterPath frame;
    frame.addRoundedRect(bounds, kQrCornerRadius, kQrCornerRadius);
    painter.fillPath(frame, Qt::white);
    painter.setPen(QPen(QColor(0, 0, 0, 26), 1.0));
    painter.drawPath(frame);

    if (size_ <= 0) return;

    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(Qt::NoPen);
    const QColor ink(0x11, 0x11, 0x11);
    const int inner = std::min(width(), height()) - 2 * kQrQuietPadding;
    if (inner <= 0) return;

    if (size_ <= inner) {
        const int scale = std::max(1, inner / size_);
        const int side = size_ * scale;
        const int ox = (width() - side) / 2;
        const int oy = (height() - side) / 2;
        for (int y = 0; y < size_; ++y) {
            for (int x = 0; x < size_; ++x) {
                if (moduleAt(x, y)) {
                    painter.fillRect(ox + x * scale, oy + y * scale, scale, scale, ink);
                }
            }
        }
    } else {
        const qreal cell = qreal(inner) / qreal(size_);
        const qreal ox = (width() - inner) / 2.0;
        const qreal oy = (height() - inner) / 2.0;
        for (int y = 0; y < size_; ++y) {
            for (int x = 0; x < size_; ++x) {
                if (moduleAt(x, y)) {
                    painter.fillRect(QRectF(ox + x * cell, oy + y * cell, cell, cell), ink);
                }
            }
        }
    }
}

QString fixedPasswordError(const QString &first, const QString &second, bool *errorOnSecond) {
    if (errorOnSecond) *errorOnSecond = false;
    if (first.isEmpty()) {
        if (second.isEmpty()) return {};
        if (errorOnSecond) *errorOnSecond = true;
        return QCoreApplication::translate("ashdesk", "两次输入不一致");
    }
    bool mixed = false;
    for (const QChar c : first) {
        if (c < QChar(kPrintableFirst) || c > QChar(kPrintableLast)) {
            return QCoreApplication::translate("ashdesk", "只能用可打印的英文字符");
        }
        mixed = mixed || ((c < u'0' || c > u'9') && c != u' ' && c != u'-');
    }
    if (first.front() == u' ' || first.back() == u' ') {
        return QCoreApplication::translate("ashdesk", "首尾不能是空格");
    }
    if (first.size() < kFixedPasswordMin || first.size() > kFixedPasswordMax) {
        return QCoreApplication::translate("ashdesk", "长度要在 8～64 个字符之间");
    }
    if (!mixed) {
        return QCoreApplication::translate("ashdesk", "不能只有数字、空格和连字符");
    }
    if (!second.isEmpty() && first != second) {
        if (errorOnSecond) *errorOnSecond = true;
        return QCoreApplication::translate("ashdesk", "两次输入不一致");
    }
    return {};
}

QString totpSecretFromUri(const QString &uri) {
    return QUrlQuery(QUrl(uri)).queryItemValue(QStringLiteral("secret")).trimmed();
}

QString groupTotpSecret(const QString &secret) {
    QString grouped = secret;
    for (qsizetype i = 4; i < grouped.size(); i += 5) {
        grouped.insert(i, u' ');
    }
    return grouped;
}

bool replaceFileAtomically(const QString &srcPath, const QString &dstPath, QString *errorDetail) {
#ifdef Q_OS_WIN
    const std::wstring src = QDir::toNativeSeparators(srcPath).toStdWString();
    const std::wstring dst = QDir::toNativeSeparators(dstPath).toStdWString();
    if (MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
        return true;
    }
    const DWORD err = GetLastError();
    if (errorDetail) *errorDetail = QStringLiteral("MoveFileExW failed (err=%1)").arg(err);
    return false;
#else
    const QByteArray src = QFile::encodeName(srcPath);
    const QByteArray dst = QFile::encodeName(dstPath);
    if (std::rename(src.constData(), dst.constData()) == 0) {
        return true;
    }
    const int err = errno;
    if (errorDetail) *errorDetail = QStringLiteral("rename failed (errno=%1: %2)").arg(err).arg(QString::fromLocal8Bit(std::strerror(err)));
    return false;
#endif
}

} // namespace ashdesk
