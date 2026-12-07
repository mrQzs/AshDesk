#pragma once

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

class QProcess;

namespace ashdesk {

// 与 updater/upd_core.h 的 UPD_MANIFEST_MAX = 4096u 对齐：纯 ASCII key=value 清单上限 4 KB
inline constexpr qint64 kManifestMaxBytes = 4096;
inline constexpr int kInitialCheckDelayMs = 30 * 1000;
inline constexpr int kPeriodicCheckMs = 24 * 3600 * 1000;
inline constexpr int kRetryBackoffMs = 30 * 60 * 1000;

struct ManifestMetadata {
    QString version;
    QString minVersion;
    bool hasMin = false;
    QString url;
    quint64 size = 0;
    QString sha256;
};

// 解析严格 key=value 纯文本清单（拒绝 JSON、空行、CRLF、重复键、未知键或超出 4 KB）
bool parseKeyValueManifest(const QByteArray &raw, ManifestMetadata *out, QString *error = nullptr);
QString defaultUpdateManifestUrl();
QString releaseNotesTagUrl(const QString &version);
bool installDirNeedsElevation(const QString &installDir, const QString &serviceName);

class UpdateController final : public QObject {
    Q_OBJECT
public:
    enum class State {
        Idle,
        Checking,
        Downloading,
        ReadyToInstall,
        WaitingForSessionEnd,
        DownloadError,
        VerifyFailed,
        Applying
    };

    explicit UpdateController(QObject *parent = nullptr);
    ~UpdateController() override;

    void configure(const QString &updaterProgram, const QString &stageDir, const QString &installDir,
                   const QString &serviceName);
    void setInitialPreferences(bool autoCheck, bool autoAfterSession);
    void setAutoCheck(bool on);
    void setAutoAfterSession(bool on);

    void checkManually();
    void retryDownload();
    void setWaitingForSessionEnd(bool wait);
    void markApplying(bool applying);
    void resetAfterVerifyDismiss();

    bool hasUpdater() const;
    QString updaterProgram() const { return updaterProgram_; }
    QString stageDir() const { return stageDir_; }
    QString installDir() const { return installDir_; }
    QString serviceName() const { return serviceName_; }
    State state() const { return state_; }
    int progressPercent() const { return progressPercent_; }
    QString latestVersion() const { return latestVersion_; }
    QString unsupportedMinVersion() const { return unsupportedMinVersion_; }
    QString checkNote() const { return checkNote_; }
    QString checkNoteTone() const { return checkNoteTone_; }
    QString errorDetail() const { return errorDetail_; }
    bool autoCheckEnabled() const { return autoCheck_; }
    bool autoAfterSessionEnabled() const { return autoAfterSession_; }

#ifdef ASHDESK_BUILD_TESTS
    int initialDelayIntervalMs() const { return initialTimer_.interval(); }
    int periodicIntervalMs() const { return periodicTimer_.interval(); }
    int retryIntervalMs() const { return retryTimer_.interval(); }
    bool initialTimerActive() const { return initialTimer_.isActive(); }
    void triggerCheckForTesting(bool manual = false) { runCheck(manual); }
#endif

signals:
    void stateChanged();
    void checkNoteChanged();
    void verifyFailed(const QString &detail);
    void stagedReady();

private:
    void startTimers();
    void stopTimers();
    void runCheck(bool manual);
    void startStage();
    void abortActiveProcess();
    void cleanStageDirectory();
    void handleProcessOutput(bool checking);
    void handleCheckLine(const QString &line);
    void handleStageLine(const QString &line);
    void setState(State next);
    void setCheckNote(const QString &note, const QString &tone);

    State state_ = State::Idle;
    int progressPercent_ = 0;
    QString updaterProgram_;
    QString stageDir_;
    QString installDir_;
    QString serviceName_;
    bool autoCheck_ = false;
    bool autoAfterSession_ = true;
    bool manualCheck_ = false;
    bool stagedAck_ = false;
    bool sawCheckResult_ = false;
    QString latestVersion_;
    QString unsupportedMinVersion_;
    QString checkNote_;
    QString checkNoteTone_;
    QString errorDetail_;
    QString stdoutBuffer_;
    QTimer initialTimer_;
    QTimer periodicTimer_;
    QTimer retryTimer_;
    QPointer<QProcess> process_;
};

} // namespace ashdesk
