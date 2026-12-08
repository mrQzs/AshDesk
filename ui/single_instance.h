#pragma once

#include <QLocalServer>
#include <QLockFile>
#include <QObject>
#include <QString>

namespace ashdesk {

// Per-user single-instance guard combining an atomic QLockFile in AppConfigLocation
// with a UserAccessOption QLocalServer activation channel.
class SingleInstance final : public QObject {
    Q_OBJECT
public:
    explicit SingleInstance(const QString &configDirectory = {}, QObject *parent = nullptr);
    ~SingleInstance() override;

    bool tryBecomePrimary();
    bool isPrimary() const { return primary_; }
    const QString &serverName() const { return serverName_; }
    const QString &lockFilePath() const { return lockPath_; }

signals:
    void activated();

private:
    bool startServer();
    bool sendActivateToRunning(int timeoutMs = 150) const;

    QString serverName_;
    QString lockPath_;
    QLockFile lockFile_;
    QLocalServer server_;
    bool primary_ = false;
};

} // namespace ashdesk
