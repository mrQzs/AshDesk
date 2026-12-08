#include "single_instance.h"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <memory>

namespace ashdesk {
namespace {

QString resolveConfigDir(const QString &explicitDir) {
    QString dir = explicitDir.trimmed();
    if (dir.isEmpty()) {
        dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    }
    if (dir.isEmpty()) {
        dir = QDir::tempPath();
    }
    QDir().mkpath(dir);
    const QString canonical = QDir(dir).canonicalPath();
    return canonical.isEmpty() ? QDir(dir).absolutePath() : canonical;
}

QString computeServerName(const QString &canonicalDir) {
    const QByteArray digest = QCryptographicHash::hash(canonicalDir.toUtf8(), QCryptographicHash::Sha256).toHex().left(12);
    return QStringLiteral("AshDesk-UI-") + QString::fromLatin1(digest);
}

} // namespace

SingleInstance::SingleInstance(const QString &configDirectory, QObject *parent)
    : QObject(parent),
      serverName_(computeServerName(resolveConfigDir(configDirectory))),
      lockPath_(QDir(resolveConfigDir(configDirectory)).filePath(QStringLiteral("ashdesk-ui.lock"))),
      lockFile_(lockPath_) {
    // Only reap stale locks whose owning PID is no longer alive.
    lockFile_.setStaleLockTime(0);
}

SingleInstance::~SingleInstance() {
    if (server_.isListening()) {
        server_.close();
    }
    if (lockFile_.isLocked()) {
        lockFile_.unlock();
    }
}

bool SingleInstance::tryBecomePrimary() {
    if (primary_) return true;

    if (lockFile_.tryLock(0)) {
        if (startServer()) {
            primary_ = true;
            return true;
        }
        // If listen failed due to a racing peer already bound to serverName_, hand off cleanly.
        if (sendActivateToRunning(150)) {
            lockFile_.unlock();
            return false;
        }
        qWarning("SingleInstance: failed to listen on %s; continuing with lock held",
                 qPrintable(serverName_));
        primary_ = true;
        return true;
    }

    // Lock held by an existing or concurrently launching instance: signal activation.
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (sendActivateToRunning(150)) {
            return false;
        }
        QThread::msleep(50);
    }

    // Final retry if the previous holder exited between attempts.
    if (lockFile_.tryLock(0)) {
        if (startServer()) {
            primary_ = true;
            return true;
        }
        if (sendActivateToRunning(150)) {
            lockFile_.unlock();
            return false;
        }
        primary_ = true;
        return true;
    }
    return false;
}

bool SingleInstance::startServer() {
    QLocalServer::removeServer(serverName_);
    server_.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server_.listen(serverName_)) {
        return false;
    }
    connect(&server_, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *client = server_.nextPendingConnection()) {
            auto buffer = std::make_shared<QByteArray>();
            auto triggered = std::make_shared<bool>(false);
            const auto handleBytes = [this, client, buffer, triggered] {
                *buffer += client->readAll();
                if (!*triggered && buffer->contains("activate")) {
                    *triggered = true;
                    emit activated();
                    client->disconnectFromServer();
                }
            };
            connect(client, &QLocalSocket::readyRead, this, handleBytes);
            connect(client, &QLocalSocket::disconnected, client, [client, handleBytes] {
                handleBytes();
                client->deleteLater();
            });
            handleBytes();
        }
    });
    return true;
}

bool SingleInstance::sendActivateToRunning(int timeoutMs) const {
    QLocalSocket socket;
    socket.connectToServer(serverName_, QIODevice::ReadWrite);
    if (!socket.waitForConnected(timeoutMs)) {
        return false;
    }
    if (socket.write("activate\n") < 0) {
        socket.abort();
        return false;
    }
    socket.flush();
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&socket, &QLocalSocket::disconnected, &loop, &QEventLoop::quit);
    QObject::connect(&socket, &QLocalSocket::errorOccurred, &loop, &QEventLoop::quit);
    deadline.start(std::max(timeoutMs, 300));
    if (socket.state() == QLocalSocket::ConnectedState) {
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    }
    const bool sent = socket.bytesToWrite() == 0;
    if (socket.state() != QLocalSocket::UnconnectedState) {
        socket.disconnectFromServer();
    }
    return sent;
}

} // namespace ashdesk
