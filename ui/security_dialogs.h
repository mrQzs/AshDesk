#pragma once

#include <QString>
#include <QVector>
#include <QWidget>

namespace ashdesk {

// 「高级设置 → 安全 → 二次验证密钥」的离线二维码控件（176×176 px，纯白 10 px 静区，按实际矩阵边长动态算像素倍率）
class QrCodeWidget final : public QWidget {
    Q_OBJECT
public:
    explicit QrCodeWidget(QWidget *parent = nullptr);

    // 编码 UTF-8 文本（容错等级 Medium）。空串或超长返回 false 并清空画布
    bool setText(const QString &text);
    int moduleCount() const { return size_; }
    bool moduleAt(int x, int y) const;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    int size_ = 0;
    QVector<bool> modules_;
};

// 固定密码双输入框的实时校验：按顺序检查非可打印 ASCII、首尾空格、长度 8～64、纯数字/空格/连字符、两次不一致。
// 无错返回空串；若 errorOnSecond 非空，仅在“两次输入不一致”时置 true，便于标红对应输入框
QString fixedPasswordError(const QString &first, const QString &second, bool *errorOnSecond = nullptr);

// 从 otpauth:// URI 提取无空格 Base32 密钥，以及 4 字符分组展示串
QString totpSecretFromUri(const QString &uri);
QString groupTotpSecret(const QString &secret);

// 将临时文件原子替换为目标文件（Windows MoveFileExW REPLACE_EXISTING|WRITE_THROUGH，POSIX rename）。
// 失败时保留 srcPath 原样不删，返回 false 并在 errorDetail 中填入系统错误说明
bool replaceFileAtomically(const QString &srcPath, const QString &dstPath, QString *errorDetail = nullptr);

} // namespace ashdesk
