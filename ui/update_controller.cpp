#include "update_controller.h"

#include "driver_install.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

namespace ashdesk {
namespace {

constexpr quint64 kPackageMaxBytes = 1ull << 30;

bool isValidSemver(const QString &text) {
    static const QRegularExpression re(QStringLiteral("^(0|[1-9][0-9]{0,4})\\.(0|[1-9][0-9]{0,4})\\.(0|[1-9][0-9]{0,4})$"));
    const QRegularExpressionMatch m = re.match(text);
    if (!m.hasMatch()) return false;
    for (int i = 1; i <= 3; ++i) {
        if (m.captured(i).toUInt() > 65535u) return false;
    }
    return true;
}

bool isValidUrlValue(const QString &urlText) {
    const QUrl url(urlText);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()) return false;
    if (url.scheme() == QLatin1String("https")) return true;
    return url.scheme() == QLatin1String("http") &&
           (url.host() == QLatin1String("127.0.0.1") || url.host() == QLatin1String("localhost"));
}

#ifdef Q_OS_WIN
bool isWritableDirectory(const QString &dirPath) {
    if (dirPath.isEmpty()) return false;
    const QFileInfo info(dirPath);
    if (!info.exists() || !info.isDir()) return false;
    const QString probePath = QDir(dirPath).filePath(QStringLiteral(".ashdesk-write-probe.tmp"));
    QFile probe(probePath);
    if (!probe.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    probe.close();
    probe.remove();
    return true;
}
#endif

} // namespace

bool parseKeyValueManifest(const QByteArray &raw, ManifestMetadata *out, QString *error) {
    auto fail = [error](const QString &why) {
        if (error) *error = why;
        return false;
    };
    if (raw.isEmpty() || raw.size() > kManifestMaxBytes) {
        return fail(QStringLiteral("manifest size out of range"));
    }
    if (raw.contains('\r') || raw.contains('\0')) {
        return fail(QStringLiteral("manifest contains forbidden control bytes"));
    }
    if (!raw.endsWith('\n')) {
        return fail(QStringLiteral("manifest must end with LF"));
    }
    for (const char ch : raw) {
        const auto uc = static_cast<unsigned char>(ch);
        if (uc >= 0x80u || (uc < 0x20u && uc != '\n')) {
            return fail(QStringLiteral("manifest must be pure ASCII"));
        }
    }
    const QString text = QString::fromLatin1(raw);
    ManifestMetadata parsed;
    QSet<QString> seenKeys;
    const QStringList lines = text.split(u'\n');
    // Final empty element comes from trailing '\n'; check all preceding lines strictly.
    for (qsizetype i = 0; i < lines.size() - 1; ++i) {
        const QString &line = lines.at(i);
        if (line.isEmpty() || line.startsWith(u'#') || line.contains(u' ') || line.contains(u'\t')) {
            return fail(QStringLiteral("manifest line format invalid"));
        }
        const qsizetype eq = line.indexOf(u'=');
        if (eq <= 0 || eq + 1 >= line.size()) {
            return fail(QStringLiteral("manifest missing key or value"));
        }
        const QString key = line.left(eq);
        const QString value = line.mid(eq + 1);
        if (seenKeys.contains(key)) {
            return fail(QStringLiteral("duplicate manifest key: ") + key);
        }
        seenKeys.insert(key);
        if (key == QLatin1String("version")) {
            if (!isValidSemver(value)) return fail(QStringLiteral("invalid version"));
            parsed.version = value;
        } else if (key == QLatin1String("min_version")) {
            if (!isValidSemver(value)) return fail(QStringLiteral("invalid min_version"));
            parsed.minVersion = value;
            parsed.hasMin = true;
        } else if (key == QLatin1String("url")) {
            if (value.toUtf8().size() >= 1024 || !isValidUrlValue(value)) {
                return fail(QStringLiteral("invalid url"));
            }
            parsed.url = value;
        } else if (key == QLatin1String("size")) {
            bool ok = false;
            const quint64 n = value.toULongLong(&ok);
            if (!ok || n == 0 || n > kPackageMaxBytes) return fail(QStringLiteral("invalid size"));
            parsed.size = n;
        } else if (key == QLatin1String("sha256")) {
            static const QRegularExpression hexRe(QStringLiteral("^[0-9a-f]{64}$"));
            if (!hexRe.match(value).hasMatch()) return fail(QStringLiteral("invalid sha256"));
            parsed.sha256 = value;
        } else {
            return fail(QStringLiteral("unknown manifest key: ") + key);
        }
    }
    if (!seenKeys.contains(QStringLiteral("version")) || !seenKeys.contains(QStringLiteral("url")) ||
        !seenKeys.contains(QStringLiteral("size")) || !seenKeys.contains(QStringLiteral("sha256"))) {
        return fail(QStringLiteral("missing required manifest keys"));
    }
    if (out) *out = parsed;
    return true;
}

QString defaultUpdateManifestUrl() {
    const QString overrideUrl = qEnvironmentVariable("ASHDESK_UPDATE_MANIFEST").trimmed();
    return overrideUrl.isEmpty() ? QStringLiteral("https://github.com/mrQzs/AshDesk/releases/latest/download/manifest.json")
                                 : overrideUrl;
}

QString releaseNotesTagUrl(const QString &version) {
    if (!isValidSemver(version)) return {};
    return QStringLiteral("https://github.com/mrQzs/AshDesk/releases/tag/v") + version;
}

bool installDirNeedsElevation(const QString &installDir, const QString &serviceName) {
#ifdef Q_OS_WIN
    if (!serviceName.isEmpty() && serviceInstalled(serviceName)) {
        return true;
    }
    if (installDir.isEmpty()) {
        return false;
    }
    const QString parentDir = QFileInfo(installDir).dir().absolutePath();
    return !isWritableDirectory(installDir) || !isWritableDirectory(parentDir);
#else
    Q_UNUSED(installDir);
    Q_UNUSED(serviceName);
    return false;
#endif
}

UpdateController::UpdateController(QObject *parent) : QObject(parent) {
    initialTimer_.setSingleShot(true);
    initialTimer_.setInterval(kInitialCheckDelayMs);
    periodicTimer_.setInterval(kPeriodicCheckMs);
    retryTimer_.setSingleShot(true);
    retryTimer_.setInterval(kRetryBackoffMs);

    connect(&initialTimer_, &QTimer::timeout, this, [this] { runCheck(false); });
    connect(&periodicTimer_, &QTimer::timeout, this, [this] { runCheck(false); });
    connect(&retryTimer_, &QTimer::timeout, this, [this] {
        if (state_ == State::DownloadError) {
            startStage();
        } else {
            runCheck(false);
        }
    });
}

UpdateController::~UpdateController() { abortActiveProcess(); }

void UpdateController::configure(const QString &updaterProgram, const QString &stageDir, const QString &installDir,
                                 const QString &serviceName) {
    updaterProgram_ = updaterProgram;
    stageDir_ = stageDir;
    installDir_ = installDir;
    serviceName_ = serviceName;
}

void UpdateController::setInitialPreferences(bool autoCheck, bool autoAfterSession) {
    autoCheck_ = autoCheck;
    autoAfterSession_ = autoAfterSession;
    if (autoCheck_ && hasUpdater()) {
        startTimers();
    } else {
        stopTimers();
    }
}

void UpdateController::setAutoCheck(bool on) {
    if (autoCheck_ == on) return;
    autoCheck_ = on;
    if (autoCheck_ && hasUpdater()) {
        startTimers();
        if (state_ == State::Idle) {
            runCheck(false);
        }
    } else {
        stopTimers();
    }
}

void UpdateController::setAutoAfterSession(bool on) { autoAfterSession_ = on; }

bool UpdateController::hasUpdater() const {
    return !updaterProgram_.isEmpty() && QFileInfo(updaterProgram_).isExecutable();
}

void UpdateController::startTimers() {
    if (!autoCheck_ || !hasUpdater()) return;
    if (!initialTimer_.isActive()) initialTimer_.start();
    if (!periodicTimer_.isActive()) periodicTimer_.start();
}

void UpdateController::stopTimers() {
    initialTimer_.stop();
    periodicTimer_.stop();
    retryTimer_.stop();
}

void UpdateController::checkManually() {
    if (!hasUpdater()) return;
    if (state_ == State::Checking || state_ == State::Downloading || state_ == State::Applying) return;
    runCheck(true);
}

void UpdateController::retryDownload() {
    if (!hasUpdater()) return;
    if (state_ == State::Checking || state_ == State::Downloading || state_ == State::Applying) return;
    startStage();
}

void UpdateController::setWaitingForSessionEnd(bool wait) {
    if (wait && state_ == State::ReadyToInstall) {
        setState(State::WaitingForSessionEnd);
    } else if (!wait && state_ == State::WaitingForSessionEnd) {
        setState(State::ReadyToInstall);
    }
}

void UpdateController::markApplying(bool applying) {
    if (applying && (state_ == State::ReadyToInstall || state_ == State::WaitingForSessionEnd)) {
        setState(State::Applying);
    } else if (!applying && state_ == State::Applying) {
        setState(State::ReadyToInstall);
    }
}

void UpdateController::resetAfterVerifyDismiss() {
    cleanStageDirectory();
    progressPercent_ = 0;
    if (state_ == State::VerifyFailed) {
        setState(State::Idle);
    }
}

void UpdateController::abortActiveProcess() {
    if (!process_) return;
    process_->disconnect(this);
    if (process_->state() != QProcess::NotRunning) {
        process_->kill();
        process_->waitForFinished(1000);
    }
    process_->deleteLater();
    process_.clear();
}

void UpdateController::cleanStageDirectory() {
    if (stageDir_.isEmpty()) return;
    QDir dir(stageDir_);
    if (!dir.exists()) return;
    dir.removeRecursively();
}

void UpdateController::runCheck(bool manual) {
    if (!hasUpdater()) return;
    if (state_ == State::Checking || state_ == State::Downloading || state_ == State::Applying) return;
    abortActiveProcess();
    retryTimer_.stop();
    manualCheck_ = manual;
    sawCheckResult_ = false;
    unsupportedMinVersion_.clear();
    errorDetail_.clear();
    stdoutBuffer_.clear();
    setState(State::Checking);
    setCheckNote(tr("正在联网检查"), QString());

    auto *proc = new QProcess(this);
    process_ = proc;
    proc->setWorkingDirectory(QFileInfo(updaterProgram_).absolutePath());
    QStringList args{QStringLiteral("check"), QStringLiteral("--manifest"), defaultUpdateManifestUrl()};
    if (!installDir_.isEmpty()) {
        args << QStringLiteral("--install-dir") << QDir::toNativeSeparators(installDir_);
    }
    connect(proc, &QProcess::readyReadStandardOutput, this, [this] { handleProcessOutput(true); });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart) return;
        if (process_ == proc) process_.clear();
        proc->deleteLater();
        setCheckNote(manualCheck_ ? tr("连不上更新服务器") : QString(), manualCheck_ ? QStringLiteral("err") : QString());
        if (autoCheck_) retryTimer_.start();
        setState(State::Idle);
    });
    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus status) {
        handleProcessOutput(true);
        if (!stdoutBuffer_.trimmed().isEmpty()) {
            handleCheckLine(stdoutBuffer_.trimmed());
            stdoutBuffer_.clear();
        }
        if (process_ == proc) process_.clear();
        proc->deleteLater();

        if (status != QProcess::NormalExit || exitCode == 1 || exitCode == 2) {
            setCheckNote(manualCheck_ ? tr("连不上更新服务器") : QString(), manualCheck_ ? QStringLiteral("err") : QString());
            if (autoCheck_) retryTimer_.start();
            setState(State::Idle);
            return;
        }
        if (exitCode == 3) {
            cleanStageDirectory();
            progressPercent_ = 0;
            setCheckNote(QString(), QString());
            setState(State::VerifyFailed);
            emit verifyFailed(tr("下载的更新清单签名不对，可能被改过。"));
            return;
        }
        if (state_ == State::Checking) {
            // If `available` transitioned us via startStage(), state_ is already Downloading.
            setState(State::Idle);
        }
    });
    proc->start(updaterProgram_, args);
}

void UpdateController::startStage() {
    if (!hasUpdater()) return;
    abortActiveProcess();
    retryTimer_.stop();
    stagedAck_ = false;
    if (state_ != State::DownloadError) {
        progressPercent_ = 0;
    }
    errorDetail_.clear();
    stdoutBuffer_.clear();
    if (!stageDir_.isEmpty()) QDir().mkpath(stageDir_);
    setState(State::Downloading);

    auto *proc = new QProcess(this);
    process_ = proc;
    proc->setWorkingDirectory(QFileInfo(updaterProgram_).absolutePath());
    QStringList args{QStringLiteral("stage"), QStringLiteral("--manifest"), defaultUpdateManifestUrl(),
                     QStringLiteral("--out-dir"), QDir::toNativeSeparators(stageDir_)};
    if (!installDir_.isEmpty()) {
        args << QStringLiteral("--install-dir") << QDir::toNativeSeparators(installDir_);
    }
    connect(proc, &QProcess::readyReadStandardOutput, this, [this] { handleProcessOutput(false); });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart) return;
        if (process_ == proc) process_.clear();
        proc->deleteLater();
        errorDetail_ = tr("连不上更新服务器");
        if (autoCheck_) retryTimer_.start();
        setState(State::DownloadError);
    });
    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus status) {
        handleProcessOutput(false);
        if (!stdoutBuffer_.trimmed().isEmpty()) {
            handleStageLine(stdoutBuffer_.trimmed());
            stdoutBuffer_.clear();
        }
        if (process_ == proc) process_.clear();
        proc->deleteLater();

        if (status == QProcess::NormalExit && exitCode == 3) {
            cleanStageDirectory();
            progressPercent_ = 0;
            setState(State::VerifyFailed);
            emit verifyFailed(tr("下载的安装包签名不对，可能被改过，已经删掉。"));
            return;
        }
        if (status != QProcess::NormalExit || exitCode != 0 || !stagedAck_) {
            if (errorDetail_.isEmpty()) errorDetail_ = tr("连不上更新服务器");
            if (autoCheck_) retryTimer_.start();
            setState(State::DownloadError);
            return;
        }
        progressPercent_ = 100;
        setState(State::ReadyToInstall);
        emit stagedReady();
    });
    proc->start(updaterProgram_, args);
}

void UpdateController::handleProcessOutput(bool checking) {
    if (!process_) return;
    stdoutBuffer_ += QString::fromUtf8(process_->readAllStandardOutput());
    while (true) {
        const qsizetype nl = stdoutBuffer_.indexOf(u'\n');
        if (nl < 0) break;
        const QString line = stdoutBuffer_.left(nl).trimmed();
        stdoutBuffer_.remove(0, nl + 1);
        if (line.isEmpty()) continue;
        if (checking) handleCheckLine(line);
        else handleStageLine(line);
    }
}

void UpdateController::handleCheckLine(const QString &line) {
    const QStringList parts = line.split(u' ', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return;
    const QString &kind = parts.constFirst();
    if (kind == QLatin1String("latest")) {
        sawCheckResult_ = true;
        latestVersion_ = parts.size() >= 2 ? parts.at(1) : QString();
        setCheckNote(tr("已经是最新版本"), QStringLiteral("ok"));
    } else if (kind == QLatin1String("unsupported")) {
        sawCheckResult_ = true;
        latestVersion_ = parts.size() >= 2 ? parts.at(1) : QString();
        unsupportedMinVersion_ = parts.size() >= 4 ? parts.at(3) : QString();
        setCheckNote(tr("有新版本 %1，当前版本较旧，请前往发布页手动下载安装包").arg(latestVersion_), QStringLiteral("warn"));
    } else if (kind == QLatin1String("available")) {
        sawCheckResult_ = true;
        latestVersion_ = parts.size() >= 2 ? parts.at(1) : QString();
        setCheckNote(tr("有新版本：%1").arg(latestVersion_), QStringLiteral("info"));
        startStage();
    }
}

void UpdateController::handleStageLine(const QString &line) {
    const QStringList parts = line.split(u' ', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return;
    const QString &kind = parts.constFirst();
    if (kind == QLatin1String("progress") && parts.size() >= 2) {
        bool ok = false;
        const int pct = std::clamp(parts.at(1).toInt(&ok), 0, 100);
        if (ok && (pct != progressPercent_ || state_ == State::Downloading)) {
            progressPercent_ = pct;
            emit stateChanged();
        }
    } else if (kind == QLatin1String("staged")) {
        stagedAck_ = true;
        if (parts.size() >= 2) latestVersion_ = parts.at(1);
    } else if (kind == QLatin1String("error") && parts.size() >= 2) {
        errorDetail_ = parts.mid(1).join(u' ');
    }
}

void UpdateController::setState(State next) {
    if (state_ == next && state_ != State::Downloading) return;
    state_ = next;
    emit stateChanged();
}

void UpdateController::setCheckNote(const QString &note, const QString &tone) {
    checkNote_ = note;
    checkNoteTone_ = tone;
    emit checkNoteChanged();
}

} // namespace ashdesk
