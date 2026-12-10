#pragma once

// ReleaseUpdater: deep module that owns the whole self-update workflow.
//
//   check  -> parse release JSON, compare versions, apply skipped-version and
//             12-hour auto-check cadence policy
//   install -> stream installer to "<name>.part" (trusted hosts/redirects only),
//             download SHA256SUMS.txt and its .sig, verify the ECDSA signature
//             (UpdateSignature), then MZ header + exact size + SHA-256,
//             atomically rename to the final installer path, launch it through
//             the injected InstallerLauncher and emit restartRequested().
//
// It never touches widgets and never quits the application itself: whoever
// owns the application lifecycle reacts to restartRequested().
//
// Network and process access go through two adapter seams so the whole flow is
// testable in-memory:
//   ReleaseTransport  (production: QtNetworkReleaseTransport)
//   InstallerLauncher (production: DetachedProcessInstallerLauncher)

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <utility>
#include <memory>

class QFile;
class QNetworkAccessManager;

struct UpdateReleaseInfo
{
    QString currentVersion;
    QString latestVersion;
    QString tagName;
    QString releaseUrl;
    QString installerUrl;
    QString installerName;
    qint64 installerSize = 0;
    QString checksumsUrl;
    QString checksumsSignatureUrl;
    QString portableZipUrl;
    QString releaseNotes;
    bool updateAvailable = false;
};

// ---------------------------------------------------------------------------
// Transport seam
// ---------------------------------------------------------------------------

struct ReleaseTransferResult
{
    bool networkOk = false;   // transport-level success (no socket/TLS/timeout error)
    bool canceled = false;    // aborted by the caller
    int httpStatus = 0;       // 0 when not HTTP (e.g. in-memory)
    QUrl finalUrl;            // URL after all redirects
    QString errorString;
};

// One in-flight GET. Emits zero or more redirected()/dataReceived()/progress()
// and then exactly one finished() unless abort() was called first.
class ReleaseTransfer : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;
    ~ReleaseTransfer() override = default;

    virtual void abort() = 0;

signals:
    void redirected(const QUrl& url);
    void dataReceived(const QByteArray& chunk);
    void progress(qint64 received, qint64 total);
    void finished(const ReleaseTransferResult& result);
};

class ReleaseTransport
{
public:
    enum class Purpose
    {
        ReleaseMetadata,
        Installer,
        Checksums,
        Signature,
    };

    virtual ~ReleaseTransport() = default;

    // Returns a transfer parented to `parent`, already started.
    virtual ReleaseTransfer* get(const QUrl& url, Purpose purpose, QObject* parent) = 0;
};

class InstallerLauncher
{
public:
    virtual ~InstallerLauncher() = default;
    virtual bool launch(const QString& program, const QStringList& arguments) = 0;
};

// Production adapters ------------------------------------------------------

class QtNetworkReleaseTransport : public ReleaseTransport
{
public:
    QtNetworkReleaseTransport();
    ~QtNetworkReleaseTransport() override;

    ReleaseTransfer* get(const QUrl& url, Purpose purpose, QObject* parent) override;

private:
    std::unique_ptr<QNetworkAccessManager> m_network;
};

class DetachedProcessInstallerLauncher : public InstallerLauncher
{
public:
    bool launch(const QString& program, const QStringList& arguments) override;
};

// ---------------------------------------------------------------------------
// ReleaseUpdater
// ---------------------------------------------------------------------------

class ReleaseUpdater : public QObject
{
    Q_OBJECT

public:
    enum class State
    {
        Idle,
        Downloading,
        VerifyingChecksum,
        Staging,
        Launching,
        Launched,
        Failed,
        Canceled,
    };
    Q_ENUM(State)

    enum class InstallError
    {
        None,
        UntrustedSource,      // installer/checksums URL not on a trusted host: fall back to release page
        TempFileCreateFailed,
        DownloadFailed,
        UntrustedRedirect,
        ChecksumDownloadFailed,
        ChecksumEntryMissing,
        InvalidInstaller,     // not MZ, truncated, or size mismatch
        HashMismatch,
        SignatureInvalid,     // checksum file not signed by the release key
        StagingFailed,
        LaunchFailed,
    };
    Q_ENUM(InstallError)

    enum class CheckOutcome
    {
        UpdateAvailable,
        UpToDate,
        SkippedVersion,       // background check only; interactive checks always surface the update
        NetworkError,
        InvalidRelease,
    };
    Q_ENUM(CheckOutcome)

    static constexpr qint64 AutoCheckIntervalSeconds = 12 * 60 * 60;
    static constexpr qint64 OldTempInstallerAgeSeconds = 5 * 60;
    static constexpr qint64 MinimumInstallerBytes = 4096;

    ReleaseUpdater(
        std::shared_ptr<ReleaseTransport> transport,
        std::shared_ptr<InstallerLauncher> launcher,
        QObject* parent = nullptr);
    ~ReleaseUpdater() override;

    // Production wiring (Qt Network + detached QProcess).
    static ReleaseUpdater* createDefault(QObject* parent = nullptr);

    // --- Pure policy -------------------------------------------------------
    static QString normalizeVersion(QString value);
    // <0, 0, >0 like strcmp; invalid versions compare as 0.
    static int compareVersions(const QString& a, const QString& b);
    static bool isTrustedDownloadUrl(const QUrl& url);
    static bool isTrustedReleasePageUrl(const QUrl& url);
    static bool isTrustedMetadataUrl(const QUrl& url, const QUrl& configuredApiUrl = {});
    // Returns `candidate` if trusted, otherwise the canonical releases page.
    static QUrl safeReleasePageUrl(const QString& candidate);
    static QUrl defaultReleaseApiUrl();
    static bool isAutoCheckDue(bool autoCheckEnabled, qint64 lastCheckEpochSeconds, qint64 nowEpochSeconds);
    static QString installerFileName(const UpdateReleaseInfo& info);
    static QString parseSha256SumForFile(const QByteArray& checksumsText, const QString& fileName);
    static UpdateReleaseInfo parseLatestReleaseJson(
        const QByteArray& jsonPayload,
        const QString& currentVersion,
        QString* errorMessage = nullptr);
    static void cleanupOldInstallers(const QString& directory = {});

    // --- Configuration -----------------------------------------------------
    void setTempDirectory(const QString& directory);
    QString tempDirectory() const;
    void setReleaseApiUrl(const QUrl& url);
    QUrl releaseApiUrl() const;
    void setCurrentVersion(const QString& version);
    QString currentVersion() const;
    void setClock(std::function<qint64()> nowEpochSeconds);
    // Checks a .sig asset against the checksum file. Defaults to UpdateSignature.
    using SignatureVerifier = std::function<bool(const QByteArray& message, const QByteArray& signatureFile)>;
    void setSignatureVerifier(SignatureVerifier verifier);

    // --- Check commands ----------------------------------------------------
    bool isChecking() const;
    // Starts a check; if one is already running, an interactive request upgrades it.
    void checkForUpdates(bool interactive);
    // Background check honoring the auto-check toggle and 12h cadence. Returns true if started.
    bool checkIfDue();
    void skipVersion(const QString& version);

    // --- Install commands --------------------------------------------------
    bool isInstalling() const;
    State state() const;
    InstallError lastError() const;
    QString partFilePath() const;
    QString stagedInstallerPath() const;
    void startInstall(const UpdateReleaseInfo& info);
    void cancelInstall();

signals:
    void checkFinished(
        ReleaseUpdater::CheckOutcome outcome,
        const UpdateReleaseInfo& info,
        bool interactive,
        const QString& errorMessage);
    void stateChanged(ReleaseUpdater::State state);
    // `total` falls back to the release asset size when the server does not send one; 0 if unknown.
    void downloadProgress(qint64 received, qint64 total);
    void installFailed(ReleaseUpdater::InstallError error, const QString& message);
    // The installer is running; the application should shut down in an orderly way.
    void restartRequested();

private:
    void setState(State state);
    void fail(InstallError error, const QString& message);
    void finishCheck(const QByteArray& payload, const ReleaseTransferResult& result);
    void onInstallerFinished(const ReleaseTransferResult& result);
    void onChecksumsFinished(const QByteArray& payload, const ReleaseTransferResult& result);
    void onSignatureFinished(const QByteArray& signature, const ReleaseTransferResult& result);
    void verifyStageAndLaunch(const QString& expectedSha256);
    void releaseTransfer(QPointer<ReleaseTransfer>& transfer);
    void discardPartFile();
    qint64 now() const;

    std::shared_ptr<ReleaseTransport> m_transport;
    std::shared_ptr<InstallerLauncher> m_launcher;
    std::function<qint64()> m_clock;
    SignatureVerifier m_signatureVerifier;
    QString m_tempDirectory;
    QUrl m_releaseApiUrl;
    QString m_currentVersion;

    QPointer<ReleaseTransfer> m_checkTransfer;
    QByteArray m_checkPayload;
    bool m_checkInteractive = false;

    UpdateReleaseInfo m_installInfo;
    QPointer<ReleaseTransfer> m_installerTransfer;
    QPointer<ReleaseTransfer> m_checksumTransfer;
    QByteArray m_checksumPayload;
    QByteArray m_checksums;
    QPointer<ReleaseTransfer> m_signatureTransfer;
    QByteArray m_signaturePayload;
    std::unique_ptr<QFile> m_partFile;
    QString m_partFilePath;
    QString m_finalInstallerPath;
    quint64 m_installGeneration = 0;
    State m_state = State::Idle;
    InstallError m_lastError = InstallError::None;
};
