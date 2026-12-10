#include "ReleaseUpdater.h"

#include "AppSettings.h"
#include "UpdateSignature.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QVersionNumber>

namespace
{
const char* DefaultLatestReleaseApiUrl = "https://api.github.com/repos/XzP9myVYk6/peekpass/releases/latest";
const char* DefaultReleasesPageUrl = "https://github.com/XzP9myVYk6/peekpass/releases/latest";
constexpr qint64 MaxMetadataBytes = 4 * 1024 * 1024;
constexpr qint64 MaxChecksumsBytes = 1024 * 1024;
constexpr qint64 MaxSignatureBytes = 4 * 1024;

QString computeFileSha256Hex(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex()).toLower();
}

bool isAcceptableHttpStatus(int status)
{
    return status == 200 || status == 0;
}

// --- Production transfer over QNetworkReply --------------------------------

class NetworkReleaseTransfer : public ReleaseTransfer
{
public:
    NetworkReleaseTransfer(QNetworkReply* reply, QObject* parent)
        : ReleaseTransfer(parent)
        , m_reply(reply)
    {
        connect(reply, &QNetworkReply::redirected, this, &ReleaseTransfer::redirected);
        connect(reply, &QIODevice::readyRead, this, [this] {
            if (m_reply)
                emit dataReceived(m_reply->readAll());
        });
        connect(reply, &QNetworkReply::downloadProgress, this, &ReleaseTransfer::progress);
        connect(reply, &QNetworkReply::finished, this, [this] {
            QNetworkReply* finishedReply = m_reply.data();
            if (!finishedReply)
                return;
            const QByteArray tail = finishedReply->readAll();
            if (!tail.isEmpty())
                emit dataReceived(tail);

            ReleaseTransferResult result;
            result.networkOk = finishedReply->error() == QNetworkReply::NoError;
            result.canceled = finishedReply->error() == QNetworkReply::OperationCanceledError;
            result.httpStatus = finishedReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            result.finalUrl = finishedReply->url();
            result.errorString = finishedReply->errorString();
            m_reply.clear();
            finishedReply->deleteLater();
            emit finished(result);
        });
    }

    ~NetworkReleaseTransfer() override
    {
        if (QNetworkReply* reply = m_reply.data()) {
            m_reply.clear();
            reply->disconnect(this);
            reply->abort();
            reply->deleteLater();
        }
    }

    void abort() override
    {
        if (QNetworkReply* reply = m_reply.data()) {
            m_reply.clear();
            reply->disconnect(this);
            reply->abort();
            reply->deleteLater();
        }
    }

private:
    QPointer<QNetworkReply> m_reply;
};
} // namespace

// ---------------------------------------------------------------------------
// Production adapters
// ---------------------------------------------------------------------------

QtNetworkReleaseTransport::QtNetworkReleaseTransport()
    : m_network(std::make_unique<QNetworkAccessManager>())
{
}

QtNetworkReleaseTransport::~QtNetworkReleaseTransport() = default;

ReleaseTransfer* QtNetworkReleaseTransport::get(const QUrl& url, Purpose purpose, QObject* parent)
{
    QNetworkRequest request(url);
    request.setHeader(
        QNetworkRequest::UserAgentHeader,
        QStringLiteral("peekpass/%1").arg(QCoreApplication::applicationVersion()));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    if (purpose == Purpose::ReleaseMetadata)
        request.setRawHeader("Accept", "application/vnd.github+json");
    request.setTransferTimeout(purpose == Purpose::Installer ? 60000 : 15000);

    return new NetworkReleaseTransfer(m_network->get(request), parent);
}

bool DetachedProcessInstallerLauncher::launch(const QString& program, const QStringList& arguments)
{
    return QProcess::startDetached(program, arguments);
}

// ---------------------------------------------------------------------------
// ReleaseUpdater: construction & configuration
// ---------------------------------------------------------------------------

ReleaseUpdater::ReleaseUpdater(
    std::shared_ptr<ReleaseTransport> transport,
    std::shared_ptr<InstallerLauncher> launcher,
    QObject* parent)
    : QObject(parent)
    , m_transport(std::move(transport))
    , m_launcher(std::move(launcher))
    , m_signatureVerifier(&UpdateSignature::verifyReleaseSignature)
{
}

ReleaseUpdater::~ReleaseUpdater()
{
    if (isInstalling())
        cancelInstall();
    releaseTransfer(m_checkTransfer);
}

ReleaseUpdater* ReleaseUpdater::createDefault(QObject* parent)
{
    return new ReleaseUpdater(
        std::make_shared<QtNetworkReleaseTransport>(),
        std::make_shared<DetachedProcessInstallerLauncher>(),
        parent);
}

void ReleaseUpdater::setTempDirectory(const QString& directory)
{
    m_tempDirectory = directory;
}

QString ReleaseUpdater::tempDirectory() const
{
    if (!m_tempDirectory.isEmpty())
        return m_tempDirectory;
    return QStandardPaths::writableLocation(QStandardPaths::TempLocation);
}

void ReleaseUpdater::setReleaseApiUrl(const QUrl& url)
{
    m_releaseApiUrl = url;
}

QUrl ReleaseUpdater::releaseApiUrl() const
{
    return m_releaseApiUrl.isValid() ? m_releaseApiUrl : defaultReleaseApiUrl();
}

void ReleaseUpdater::setCurrentVersion(const QString& version)
{
    m_currentVersion = version;
}

QString ReleaseUpdater::currentVersion() const
{
    return m_currentVersion.isEmpty() ? QCoreApplication::applicationVersion() : m_currentVersion;
}

void ReleaseUpdater::setClock(std::function<qint64()> nowEpochSeconds)
{
    m_clock = std::move(nowEpochSeconds);
}

void ReleaseUpdater::setSignatureVerifier(SignatureVerifier verifier)
{
    m_signatureVerifier = verifier ? std::move(verifier) : SignatureVerifier(&UpdateSignature::verifyReleaseSignature);
}

qint64 ReleaseUpdater::now() const
{
    return m_clock ? m_clock() : QDateTime::currentSecsSinceEpoch();
}

// ---------------------------------------------------------------------------
// Pure policy
// ---------------------------------------------------------------------------

QString ReleaseUpdater::normalizeVersion(QString value)
{
    value = value.trimmed();
    while (value.startsWith(QLatin1Char('v')) || value.startsWith(QLatin1Char('V')))
        value.remove(0, 1);
    return value.trimmed();
}

int ReleaseUpdater::compareVersions(const QString& a, const QString& b)
{
    const QVersionNumber left = QVersionNumber::fromString(normalizeVersion(a));
    const QVersionNumber right = QVersionNumber::fromString(normalizeVersion(b));
    if (left.isNull() || right.isNull())
        return 0;
    return QVersionNumber::compare(left, right);
}

bool ReleaseUpdater::isTrustedDownloadUrl(const QUrl& url)
{
    if (!url.isValid())
        return false;

    const QString scheme = url.scheme().toLower();
    const QString host = url.host().toLower();
    if (scheme == QStringLiteral("https")) {
        return host == QStringLiteral("github.com")
            || host.endsWith(QStringLiteral(".github.com"))
            || host == QStringLiteral("objects.githubusercontent.com")
            || host.endsWith(QStringLiteral(".githubusercontent.com"));
    }

    if (!qEnvironmentVariableIsEmpty("PEEKPASS_UPDATE_API_URL")
        && (host == QStringLiteral("127.0.0.1") || host == QStringLiteral("localhost"))) {
        return scheme == QStringLiteral("http") || scheme == QStringLiteral("https");
    }

    return false;
}

bool ReleaseUpdater::isTrustedReleasePageUrl(const QUrl& url)
{
    if (!url.isValid())
        return false;

    if (url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0)
        return false;

    const QString host = url.host().toLower();
    return host == QStringLiteral("github.com")
        && url.path().startsWith(QStringLiteral("/XzP9myVYk6/peekpass"), Qt::CaseInsensitive);
}

bool ReleaseUpdater::isTrustedMetadataUrl(const QUrl& url, const QUrl& configuredApiUrl)
{
    if (!url.isValid())
        return false;

    const QString scheme = url.scheme().toLower();
    const QString host = url.host().toLower();
    if (scheme == QStringLiteral("https")
        && host == QStringLiteral("api.github.com")
        && url.path().startsWith(QStringLiteral("/repos/XzP9myVYk6/peekpass/"), Qt::CaseInsensitive)) {
        return true;
    }

    if (configuredApiUrl.isValid() && !configuredApiUrl.isEmpty()
        && scheme == configuredApiUrl.scheme().toLower()
        && host == configuredApiUrl.host().toLower()
        && url.port(-1) == configuredApiUrl.port(-1)) {
        return true;
    }

    if (!qEnvironmentVariableIsEmpty("PEEKPASS_UPDATE_API_URL")
        && (host == QStringLiteral("127.0.0.1") || host == QStringLiteral("localhost"))) {
        return scheme == QStringLiteral("http") || scheme == QStringLiteral("https");
    }

    return false;
}

QUrl ReleaseUpdater::safeReleasePageUrl(const QString& candidate)
{
    const QUrl url(candidate);
    return isTrustedReleasePageUrl(url) ? url : QUrl(QString::fromLatin1(DefaultReleasesPageUrl));
}

QUrl ReleaseUpdater::defaultReleaseApiUrl()
{
    const QString envApiUrl = qEnvironmentVariable("PEEKPASS_UPDATE_API_URL").trimmed();
    return QUrl(envApiUrl.isEmpty() ? QString::fromLatin1(DefaultLatestReleaseApiUrl) : envApiUrl);
}

bool ReleaseUpdater::isAutoCheckDue(bool autoCheckEnabled, qint64 lastCheckEpochSeconds, qint64 nowEpochSeconds)
{
    if (!autoCheckEnabled)
        return false;
    if (lastCheckEpochSeconds <= 0)
        return true;
    return (nowEpochSeconds - lastCheckEpochSeconds) >= AutoCheckIntervalSeconds;
}

QString ReleaseUpdater::installerFileName(const UpdateReleaseInfo& info)
{
    QString fileName = QFileInfo(info.installerName).fileName();
    if (fileName.isEmpty() || !fileName.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
        fileName = QStringLiteral("peekpass-%1-win64-setup.exe").arg(info.latestVersion);
    return fileName;
}

QString ReleaseUpdater::parseSha256SumForFile(const QByteArray& checksumsText, const QString& fileName)
{
    const QString targetName = QFileInfo(fileName.trimmed()).fileName();
    if (targetName.isEmpty())
        return {};

    static const QRegularExpression lineRegex(
        QStringLiteral("^\\s*([0-9a-fA-F]{64})\\s+\\*?(.+?)\\s*$"));
    const QStringList lines = QString::fromUtf8(checksumsText).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& rawLine : lines) {
        const QRegularExpressionMatch match = lineRegex.match(rawLine.trimmed());
        if (!match.hasMatch())
            continue;

        const QString digest = match.captured(1).toLower();
        const QString entryName = QFileInfo(match.captured(2).trimmed()).fileName();
        if (entryName.compare(targetName, Qt::CaseInsensitive) == 0)
            return digest;
    }
    return {};
}

UpdateReleaseInfo ReleaseUpdater::parseLatestReleaseJson(
    const QByteArray& jsonPayload,
    const QString& currentVersion,
    QString* errorMessage)
{
    UpdateReleaseInfo info;
    info.currentVersion = normalizeVersion(currentVersion);
    info.releaseUrl = QString::fromLatin1(DefaultReleasesPageUrl);

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonPayload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) {
            *errorMessage = QCoreApplication::translate("UpdateChecker", "Could not parse release information from GitHub.");
        }
        return info;
    }

    const QJsonObject root = doc.object();
    info.tagName = root.value(QStringLiteral("tag_name")).toString().trimmed();
    info.latestVersion = normalizeVersion(info.tagName);

    const QString htmlUrl = root.value(QStringLiteral("html_url")).toString().trimmed();
    if (!htmlUrl.isEmpty() && isTrustedReleasePageUrl(QUrl(htmlUrl)))
        info.releaseUrl = htmlUrl;

    info.releaseNotes = root.value(QStringLiteral("body")).toString().trimmed();

    bool foundCanonicalChecksums = false;
    QString checksumsName;
    QHash<QString, QString> signatureUrls;
    const QJsonArray assets = root.value(QStringLiteral("assets")).toArray();
    for (const QJsonValue& assetVal : assets) {
        const QJsonObject asset = assetVal.toObject();
        const QString name = asset.value(QStringLiteral("name")).toString().trimmed();
        const QString downloadUrl = asset.value(QStringLiteral("browser_download_url")).toString().trimmed();
        const qint64 size = asset.value(QStringLiteral("size")).toInteger(0);

        if (name.isEmpty() || downloadUrl.isEmpty())
            continue;

        if (name.endsWith(QStringLiteral("-setup.exe"), Qt::CaseInsensitive)
            && isTrustedDownloadUrl(QUrl(downloadUrl))) {
            if (info.installerUrl.isEmpty() || name.contains(QStringLiteral("win64"), Qt::CaseInsensitive)) {
                info.installerName = name;
                info.installerUrl = downloadUrl;
                info.installerSize = size;
            }
        } else if (name.compare(QStringLiteral("SHA256SUMS.txt"), Qt::CaseInsensitive) == 0
                   && isTrustedDownloadUrl(QUrl(downloadUrl))) {
            info.checksumsUrl = downloadUrl;
            checksumsName = name;
            foundCanonicalChecksums = true;
        } else if (!foundCanonicalChecksums
                   && name.endsWith(QStringLiteral(".sha256"), Qt::CaseInsensitive)
                   && isTrustedDownloadUrl(QUrl(downloadUrl))) {
            if (info.checksumsUrl.isEmpty() || name.contains(QStringLiteral("setup"), Qt::CaseInsensitive)) {
                info.checksumsUrl = downloadUrl;
                checksumsName = name;
            }
        } else if (name.endsWith(QStringLiteral(".sig"), Qt::CaseInsensitive)
                   && isTrustedDownloadUrl(QUrl(downloadUrl))) {
            signatureUrls.insert(name.toLower(), downloadUrl);
        } else if (name.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)
                   && isTrustedDownloadUrl(QUrl(downloadUrl))) {
            info.portableZipUrl = downloadUrl;
        }
    }

    if (!checksumsName.isEmpty())
        info.checksumsSignatureUrl = signatureUrls.value(checksumsName.toLower() + QStringLiteral(".sig"));

    const QVersionNumber currentVer = QVersionNumber::fromString(info.currentVersion);
    const QVersionNumber latestVer = QVersionNumber::fromString(info.latestVersion);
    if (currentVer.isNull() || latestVer.isNull()) {
        if (errorMessage) {
            *errorMessage = QCoreApplication::translate("UpdateChecker", "Received an invalid version number from the release server.");
        }
        return info;
    }

    info.updateAvailable = QVersionNumber::compare(latestVer, currentVer) > 0;
    return info;
}

void ReleaseUpdater::cleanupOldInstallers(const QString& directory)
{
    const QString tempDirPath = directory.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::TempLocation)
        : directory;
    if (tempDirPath.isEmpty())
        return;

    const QDir tempDir(tempDirPath);
    const QFileInfoList candidates = tempDir.entryInfoList(
        {QStringLiteral("peekpass-*-setup.exe"), QStringLiteral("peekpass-*-setup.exe.part")},
        QDir::Files);
    const QDateTime nowUtc = QDateTime::currentDateTimeUtc();
    for (const QFileInfo& entry : candidates) {
        const qint64 ageSeconds = entry.lastModified().toUTC().secsTo(nowUtc);
        if (ageSeconds >= OldTempInstallerAgeSeconds)
            QFile::remove(entry.absoluteFilePath());
    }
}

// ---------------------------------------------------------------------------
// Check workflow
// ---------------------------------------------------------------------------

bool ReleaseUpdater::isChecking() const
{
    return !m_checkTransfer.isNull();
}

void ReleaseUpdater::checkForUpdates(bool interactive)
{
    if (m_checkTransfer) {
        m_checkInteractive = m_checkInteractive || interactive;
        return;
    }

    const QUrl apiUrl = releaseApiUrl();
    if (!isTrustedMetadataUrl(apiUrl, m_releaseApiUrl)) {
        emit checkFinished(
            CheckOutcome::NetworkError,
            {},
            interactive,
            QCoreApplication::translate("UpdateChecker", "Could not check for updates.\n\n%1")
                .arg(QCoreApplication::translate("UpdateChecker", "Download redirected to an untrusted host.")));
        return;
    }

    m_checkInteractive = interactive;
    m_checkPayload.clear();
    ReleaseTransfer* transfer = m_transport->get(apiUrl, ReleaseTransport::Purpose::ReleaseMetadata, this);
    m_checkTransfer = transfer;

    connect(transfer, &ReleaseTransfer::redirected, this, [this](const QUrl& url) {
        if (!isTrustedMetadataUrl(url, m_releaseApiUrl)) {
            releaseTransfer(m_checkTransfer);
            m_checkPayload.clear();
            const bool interactiveCheck = std::exchange(m_checkInteractive, false);
            emit checkFinished(
                CheckOutcome::NetworkError,
                {},
                interactiveCheck,
                QCoreApplication::translate("UpdateChecker", "Could not check for updates.\n\n%1")
                    .arg(QCoreApplication::translate("UpdateChecker", "Download redirected to an untrusted host.")));
        }
    });
    connect(transfer, &ReleaseTransfer::dataReceived, this, [this](const QByteArray& chunk) {
        if (m_checkPayload.size() + chunk.size() <= MaxMetadataBytes)
            m_checkPayload.append(chunk);
    });
    connect(transfer, &ReleaseTransfer::finished, this, [this](const ReleaseTransferResult& result) {
        releaseTransfer(m_checkTransfer);
        const QByteArray payload = std::exchange(m_checkPayload, {});
        finishCheck(payload, result);
    });
}

void ReleaseUpdater::finishCheck(const QByteArray& payload, const ReleaseTransferResult& result)
{
    const bool interactive = std::exchange(m_checkInteractive, false);

    if (result.finalUrl.isValid() && !isTrustedMetadataUrl(result.finalUrl, m_releaseApiUrl)) {
        emit checkFinished(
            CheckOutcome::NetworkError,
            {},
            interactive,
            QCoreApplication::translate("UpdateChecker", "Could not check for updates.\n\n%1")
                .arg(QCoreApplication::translate("UpdateChecker", "Download redirected to an untrusted host.")));
        return;
    }

    if (!result.networkOk || !isAcceptableHttpStatus(result.httpStatus)) {
        const QString detail = result.errorString.isEmpty()
            ? QCoreApplication::translate("UpdateChecker", "HTTP %1").arg(result.httpStatus)
            : result.errorString;
        emit checkFinished(
            CheckOutcome::NetworkError,
            {},
            interactive,
            QCoreApplication::translate("UpdateChecker", "Could not check for updates.\n\n%1").arg(detail));
        return;
    }

    QString parseError;
    const UpdateReleaseInfo info = parseLatestReleaseJson(payload, currentVersion(), &parseError);
    if (!parseError.isEmpty()) {
        emit checkFinished(CheckOutcome::InvalidRelease, info, interactive, parseError);
        return;
    }

    AppSettings::setLastUpdateCheckEpochSeconds(now());

    if (!info.updateAvailable) {
        emit checkFinished(CheckOutcome::UpToDate, info, interactive, {});
        return;
    }

    if (!interactive && info.latestVersion == AppSettings::skippedUpdateVersion()) {
        emit checkFinished(CheckOutcome::SkippedVersion, info, interactive, {});
        return;
    }

    emit checkFinished(CheckOutcome::UpdateAvailable, info, interactive, {});
}

bool ReleaseUpdater::checkIfDue()
{
    if (!isAutoCheckDue(AppSettings::autoCheckUpdatesEnabled(), AppSettings::lastUpdateCheckEpochSeconds(), now()))
        return false;
    checkForUpdates(false);
    return true;
}

void ReleaseUpdater::skipVersion(const QString& version)
{
    AppSettings::setSkippedUpdateVersion(normalizeVersion(version));
}

// ---------------------------------------------------------------------------
// Install workflow
// ---------------------------------------------------------------------------

bool ReleaseUpdater::isInstalling() const
{
    switch (m_state) {
    case State::Downloading:
    case State::VerifyingChecksum:
    case State::Staging:
    case State::Launching:
        return true;
    default:
        return false;
    }
}

ReleaseUpdater::State ReleaseUpdater::state() const
{
    return m_state;
}

ReleaseUpdater::InstallError ReleaseUpdater::lastError() const
{
    return m_lastError;
}

QString ReleaseUpdater::partFilePath() const
{
    return m_partFilePath;
}

QString ReleaseUpdater::stagedInstallerPath() const
{
    return m_state == State::Launching || m_state == State::Launched
            || m_lastError == InstallError::LaunchFailed
        ? m_finalInstallerPath
        : QString();
}

void ReleaseUpdater::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged(state);
}

void ReleaseUpdater::fail(InstallError error, const QString& message)
{
    releaseTransfer(m_installerTransfer);
    releaseTransfer(m_checksumTransfer);
    releaseTransfer(m_signatureTransfer);
    m_checksumPayload.clear();
    m_checksums.clear();
    m_signaturePayload.clear();
    discardPartFile();
    m_lastError = error;
    setState(State::Failed);
    emit installFailed(error, message);
}

void ReleaseUpdater::releaseTransfer(QPointer<ReleaseTransfer>& transfer)
{
    if (ReleaseTransfer* active = transfer.data()) {
        transfer.clear();
        active->disconnect(this);
        active->abort();
        active->deleteLater();
    }
}

void ReleaseUpdater::discardPartFile()
{
    if (m_partFile) {
        if (m_partFile->isOpen())
            m_partFile->close();
        m_partFile.reset();
    }
    if (!m_partFilePath.isEmpty()) {
        QFile::remove(m_partFilePath);
        m_partFilePath.clear();
    }
}

void ReleaseUpdater::startInstall(const UpdateReleaseInfo& info)
{
    if (isInstalling())
        return;

    m_installInfo = info;
    m_lastError = InstallError::None;
    m_finalInstallerPath.clear();

    const QUrl installerUrl(info.installerUrl);
    const QUrl checksumUrl(info.checksumsUrl);
    const QUrl signatureUrl(info.checksumsSignatureUrl);
    // An unsigned release falls back to the release page instead of installing.
    if (!isTrustedDownloadUrl(installerUrl) || !isTrustedDownloadUrl(checksumUrl)
        || !isTrustedDownloadUrl(signatureUrl)) {
        fail(InstallError::UntrustedSource,
            QCoreApplication::translate("UpdateChecker", "Download redirected to an untrusted host."));
        return;
    }

    const QString tempDir = tempDirectory();
    QDir().mkpath(tempDir);
    cleanupOldInstallers(tempDir);

    m_finalInstallerPath = QDir(tempDir).filePath(installerFileName(info));
    m_partFilePath = m_finalInstallerPath + QStringLiteral(".part");

    QFile::remove(m_partFilePath);
    m_partFile = std::make_unique<QFile>(m_partFilePath);
    if (!m_partFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        m_partFile.reset();
        m_partFilePath.clear();
        fail(InstallError::TempFileCreateFailed,
            QCoreApplication::translate("UpdateChecker", "Could not create temporary installer file."));
        return;
    }

    const quint64 generation = ++m_installGeneration;
    setState(State::Downloading);
    if (m_installGeneration != generation || m_state != State::Downloading)
        return;
    emit downloadProgress(0, qMax<qint64>(0, info.installerSize));
    if (m_installGeneration != generation || m_state != State::Downloading)
        return;

    ReleaseTransfer* transfer = m_transport->get(installerUrl, ReleaseTransport::Purpose::Installer, this);
    m_installerTransfer = transfer;

    connect(transfer, &ReleaseTransfer::redirected, this, [this](const QUrl& url) {
        if (!isTrustedDownloadUrl(url)) {
            fail(InstallError::UntrustedRedirect,
                QCoreApplication::translate("UpdateChecker", "Download redirected to an untrusted host."));
        }
    });
    connect(transfer, &ReleaseTransfer::dataReceived, this, [this](const QByteArray& chunk) {
        if (!m_partFile || !m_partFile->isOpen())
            return;
        if (m_partFile->write(chunk) != chunk.size()) {
            fail(InstallError::DownloadFailed,
                QCoreApplication::translate("UpdateChecker", "Download failed: %1").arg(m_partFile->errorString()));
        }
    });
    connect(transfer, &ReleaseTransfer::progress, this, [this](qint64 received, qint64 total) {
        emit downloadProgress(received, total > 0 ? total : qMax<qint64>(0, m_installInfo.installerSize));
    });
    connect(transfer, &ReleaseTransfer::finished, this, &ReleaseUpdater::onInstallerFinished);
}

void ReleaseUpdater::onInstallerFinished(const ReleaseTransferResult& result)
{
    releaseTransfer(m_installerTransfer);
    if (m_partFile && m_partFile->isOpen()) {
        m_partFile->flush();
        m_partFile->close();
    }

    if (result.canceled) {
        cancelInstall();
        return;
    }

    if (!isTrustedDownloadUrl(result.finalUrl)) {
        fail(InstallError::UntrustedRedirect,
            QCoreApplication::translate("UpdateChecker", "Download redirected to an untrusted host."));
        return;
    }

    if (!result.networkOk || !isAcceptableHttpStatus(result.httpStatus)) {
        const QString detail = result.errorString.isEmpty()
            ? QCoreApplication::translate("UpdateChecker", "HTTP %1").arg(result.httpStatus)
            : result.errorString;
        fail(InstallError::DownloadFailed,
            QCoreApplication::translate("UpdateChecker", "Download failed: %1").arg(detail));
        return;
    }

    const quint64 generation = m_installGeneration;
    setState(State::VerifyingChecksum);
    if (m_installGeneration != generation || m_state != State::VerifyingChecksum)
        return;
    m_checksumPayload.clear();
    ReleaseTransfer* transfer = m_transport->get(
        QUrl(m_installInfo.checksumsUrl), ReleaseTransport::Purpose::Checksums, this);
    m_checksumTransfer = transfer;

    const auto checksumsUnavailable = [this](InstallError error) {
        fail(error,
            QCoreApplication::translate("UpdateChecker", "Could not download release checksums for verification."));
    };
    connect(transfer, &ReleaseTransfer::redirected, this, [checksumsUnavailable](const QUrl& url) {
        if (!isTrustedDownloadUrl(url))
            checksumsUnavailable(InstallError::UntrustedRedirect);
    });
    connect(transfer, &ReleaseTransfer::dataReceived, this, [this, checksumsUnavailable](const QByteArray& chunk) {
        if (m_checksumPayload.size() + chunk.size() > MaxChecksumsBytes) {
            checksumsUnavailable(InstallError::ChecksumDownloadFailed);
            return;
        }
        m_checksumPayload.append(chunk);
    });
    connect(transfer, &ReleaseTransfer::finished, this, [this](const ReleaseTransferResult& checksumResult) {
        releaseTransfer(m_checksumTransfer);
        const QByteArray payload = std::exchange(m_checksumPayload, {});
        onChecksumsFinished(payload, checksumResult);
    });
}

void ReleaseUpdater::onChecksumsFinished(const QByteArray& payload, const ReleaseTransferResult& result)
{
    if (result.canceled) {
        cancelInstall();
        return;
    }

    const bool trusted = isTrustedDownloadUrl(result.finalUrl);
    if (!trusted || !result.networkOk || !isAcceptableHttpStatus(result.httpStatus)) {
        fail(trusted ? InstallError::ChecksumDownloadFailed : InstallError::UntrustedRedirect,
            QCoreApplication::translate("UpdateChecker", "Could not download release checksums for verification."));
        return;
    }

    m_checksums = payload;
    m_signaturePayload.clear();
    ReleaseTransfer* transfer = m_transport->get(
        QUrl(m_installInfo.checksumsSignatureUrl), ReleaseTransport::Purpose::Signature, this);
    m_signatureTransfer = transfer;

    const auto signatureUnavailable = [this](InstallError error) {
        fail(error,
            QCoreApplication::translate("UpdateChecker", "Could not download the release signature for verification."));
    };
    connect(transfer, &ReleaseTransfer::redirected, this, [signatureUnavailable](const QUrl& url) {
        if (!isTrustedDownloadUrl(url))
            signatureUnavailable(InstallError::UntrustedRedirect);
    });
    connect(transfer, &ReleaseTransfer::dataReceived, this, [this, signatureUnavailable](const QByteArray& chunk) {
        if (m_signaturePayload.size() + chunk.size() > MaxSignatureBytes) {
            signatureUnavailable(InstallError::SignatureInvalid);
            return;
        }
        m_signaturePayload.append(chunk);
    });
    connect(transfer, &ReleaseTransfer::finished, this, [this](const ReleaseTransferResult& signatureResult) {
        releaseTransfer(m_signatureTransfer);
        const QByteArray signature = std::exchange(m_signaturePayload, {});
        onSignatureFinished(signature, signatureResult);
    });
}

void ReleaseUpdater::onSignatureFinished(const QByteArray& signature, const ReleaseTransferResult& result)
{
    if (result.canceled) {
        cancelInstall();
        return;
    }

    const bool trusted = isTrustedDownloadUrl(result.finalUrl);
    if (!trusted || !result.networkOk || !isAcceptableHttpStatus(result.httpStatus)) {
        fail(trusted ? InstallError::ChecksumDownloadFailed : InstallError::UntrustedRedirect,
            QCoreApplication::translate("UpdateChecker", "Could not download the release signature for verification."));
        return;
    }

    const QByteArray checksums = std::exchange(m_checksums, {});
    if (!m_signatureVerifier || !m_signatureVerifier(checksums, signature)) {
        fail(InstallError::SignatureInvalid,
            QCoreApplication::translate("UpdateChecker", "The update is not signed by the peekpass release key."));
        return;
    }

    const QString expectedHash = parseSha256SumForFile(checksums, QFileInfo(m_finalInstallerPath).fileName());
    if (expectedHash.isEmpty()) {
        fail(InstallError::ChecksumEntryMissing,
            QCoreApplication::translate("UpdateChecker", "Installer entry was not found in SHA256SUMS.txt."));
        return;
    }

    verifyStageAndLaunch(expectedHash);
}

void ReleaseUpdater::verifyStageAndLaunch(const QString& expectedSha256)
{
    QFile verifyFile(m_partFilePath);
    const qint64 fileSize = verifyFile.size();
    QByteArray header;
    if (verifyFile.open(QIODevice::ReadOnly)) {
        header = verifyFile.read(2);
        verifyFile.close();
    }

    if (header != QByteArrayLiteral("MZ")
        || fileSize < MinimumInstallerBytes
        || (m_installInfo.installerSize > 0 && fileSize != m_installInfo.installerSize)) {
        fail(InstallError::InvalidInstaller,
            QCoreApplication::translate("UpdateChecker", "Downloaded installer file could not be verified."));
        return;
    }

    const QString actualSha256 = computeFileSha256Hex(m_partFilePath);
    if (actualSha256.isEmpty() || actualSha256.compare(expectedSha256, Qt::CaseInsensitive) != 0) {
        fail(InstallError::HashMismatch,
            QCoreApplication::translate("UpdateChecker", "SHA-256 verification failed. The downloaded file may be corrupted."));
        return;
    }

    const quint64 generation = m_installGeneration;
    setState(State::Staging);
    if (m_installGeneration != generation || m_state != State::Staging)
        return;
    m_partFile.reset();
    QFile::remove(m_finalInstallerPath);
    if (!QFile::rename(m_partFilePath, m_finalInstallerPath)) {
        fail(InstallError::StagingFailed,
            QCoreApplication::translate("UpdateChecker", "Could not prepare the installer executable."));
        return;
    }
    m_partFilePath.clear();

    AppSettings::setSkippedUpdateVersion({});
    setState(State::Launching);
    if (m_installGeneration != generation || m_state != State::Launching)
        return;

    const bool started = m_launcher && m_launcher->launch(
        m_finalInstallerPath,
        {QStringLiteral("/SILENT"), QStringLiteral("/CLOSEAPPLICATIONS")});
    if (!started) {
        fail(InstallError::LaunchFailed,
            QCoreApplication::translate("UpdateChecker", "Could not start the installer automatically."));
        return;
    }

    setState(State::Launched);
    emit restartRequested();
}

void ReleaseUpdater::cancelInstall()
{
    if (!isInstalling())
        return;

    ++m_installGeneration;
    releaseTransfer(m_installerTransfer);
    releaseTransfer(m_checksumTransfer);
    releaseTransfer(m_signatureTransfer);
    m_checksumPayload.clear();
    m_checksums.clear();
    m_signaturePayload.clear();
    discardPartFile();
    m_lastError = InstallError::None;
    setState(State::Canceled);
}
