// End-to-end tests for ReleaseUpdater using an in-memory ReleaseTransport and a
// fake InstallerLauncher: no widgets, no network, no processes.

#include "AppSettings.h"
#include "ReleaseUpdater.h"
#include "UpdateChecker.h"
#include "UpdateSignature.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QPointer>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <functional>
#include <memory>

namespace
{
int failures = 0;

void check(bool condition, const QString& message)
{
    if (condition)
        return;
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", qPrintable(message));
}

bool waitFor(const std::function<bool()>& predicate, int timeoutMs = 3000)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate()) {
        if (timer.elapsed() > timeoutMs)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(1);
    }
    return true;
}

// --- In-memory transport ----------------------------------------------------

struct ScriptedResponse
{
    QList<QUrl> redirects;
    QList<QByteArray> chunks;
    bool networkOk = true;
    int httpStatus = 200;
    QUrl finalUrl; // defaults to last redirect or request URL
    QString errorString;
    bool hold = false; // never finish on its own (for cancellation)
};

class FakeTransfer : public ReleaseTransfer
{
public:
    FakeTransfer(const QUrl& url, ScriptedResponse response, QObject* parent)
        : ReleaseTransfer(parent)
        , m_url(url)
        , m_response(std::move(response))
    {
        QTimer::singleShot(0, this, [this] { deliver(); });
    }

    void abort() override
    {
        aborted = true;
        if (onAbort)
            onAbort();
    }

    std::function<void()> onAbort;
    bool aborted = false;
    bool finishedEmitted = false;

private:
    void deliver()
    {
        QPointer<FakeTransfer> self(this);
        QUrl current = m_url;
        for (const QUrl& hop : m_response.redirects) {
            current = hop;
            emit redirected(hop);
            if (!self || aborted)
                return;
        }

        qint64 received = 0;
        for (const QByteArray& chunk : m_response.chunks) {
            received += chunk.size();
            emit dataReceived(chunk);
            if (!self || aborted)
                return;
            emit progress(received, -1);
            if (!self || aborted)
                return;
        }

        if (m_response.hold)
            return;

        ReleaseTransferResult result;
        result.networkOk = m_response.networkOk;
        result.httpStatus = m_response.httpStatus;
        result.finalUrl = m_response.finalUrl.isValid() ? m_response.finalUrl : current;
        result.errorString = m_response.errorString;
        finishedEmitted = true;
        emit finished(result);
    }

    QUrl m_url;
    ScriptedResponse m_response;
};

class InMemoryTransport : public ReleaseTransport
{
public:
    ReleaseTransfer* get(const QUrl& url, Purpose purpose, QObject* parent) override
    {
        requested.append(url);
        purposes.append(purpose);
        ScriptedResponse response;
        if (responses.contains(url.toString())) {
            response = responses.value(url.toString());
        } else {
            response.networkOk = false;
            response.httpStatus = 404;
            response.errorString = QStringLiteral("Not found");
        }
        auto* transfer = new FakeTransfer(url, response, parent);
        transfer->onAbort = [this, url] { aborted.append(url); };
        lastTransfer = transfer;
        return transfer;
    }

    bool wasRequested(const QString& url) const { return requested.contains(QUrl(url)); }

    QHash<QString, ScriptedResponse> responses;
    QList<QUrl> requested;
    QList<Purpose> purposes;
    QList<QUrl> aborted;
    QPointer<FakeTransfer> lastTransfer;
};

class FakeLauncher : public InstallerLauncher
{
public:
    bool launch(const QString& program, const QStringList& arguments) override
    {
        ++launchCount;
        launchedProgram = program;
        launchedArguments = arguments;
        launchedBytes.clear();
        QFile file(program);
        if (file.open(QIODevice::ReadOnly))
            launchedBytes = file.readAll();
        return succeed;
    }

    bool succeed = true;
    int launchCount = 0;
    QString launchedProgram;
    QStringList launchedArguments;
    QByteArray launchedBytes;
};

// --- Fixtures ----------------------------------------------------------------

const QString ApiUrl = QStringLiteral("https://api.github.com/repos/XzP9myVYk6/peekpass/releases/latest");
const QString InstallerName = QStringLiteral("peekpass-0.3.7-win64-setup.exe");
const QString InstallerUrl = QStringLiteral(
    "https://github.com/XzP9myVYk6/peekpass/releases/download/v0.3.7/peekpass-0.3.7-win64-setup.exe");
const QString InstallerCdnUrl = QStringLiteral(
    "https://objects.githubusercontent.com/github-production-release-asset/peekpass-0.3.7-win64-setup.exe");
const QString ChecksumsUrl = QStringLiteral(
    "https://github.com/XzP9myVYk6/peekpass/releases/download/v0.3.7/SHA256SUMS.txt");
const QString ChecksumsCdnUrl = QStringLiteral(
    "https://objects.githubusercontent.com/github-production-release-asset/SHA256SUMS.txt");
const QString SignatureUrl = QStringLiteral(
    "https://github.com/XzP9myVYk6/peekpass/releases/download/v0.3.7/SHA256SUMS.txt.sig");
const QString EvilUrl = QStringLiteral("https://evil.example.com/peekpass-0.3.7-win64-setup.exe");

QByteArray makeInstallerBytes(int size = 10000, const QByteArray& header = QByteArrayLiteral("MZ"))
{
    QByteArray bytes = header;
    bytes.reserve(size);
    for (int i = bytes.size(); i < size; ++i)
        bytes.append(static_cast<char>((i * 31 + 7) & 0xff));
    return bytes.left(size);
}

QString sha256Hex(const QByteArray& bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

QByteArray checksumsFor(const QByteArray& installer, const QString& name = InstallerName)
{
    return (sha256Hex(installer) + QStringLiteral("  ") + name + QStringLiteral("\n")
        + QStringLiteral("fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210  peekpass-v0.3.7-win64.zip\n"))
        .toUtf8();
}

// Stand-in for the ECDSA signature: tests swap in a verifier that accepts exactly this.
QByteArray fakeSignatureFor(const QByteArray& checksums)
{
    return QByteArrayLiteral("test-signature:") + sha256Hex(checksums).toLatin1();
}

QList<QByteArray> split(const QByteArray& bytes, int parts = 4)
{
    QList<QByteArray> chunks;
    const int step = qMax(1, static_cast<int>(bytes.size()) / parts);
    for (int offset = 0; offset < bytes.size(); offset += step)
        chunks.append(bytes.mid(offset, step));
    return chunks;
}

QByteArray releaseJson(qint64 installerSize, const QString& tag = QStringLiteral("v0.3.7"), bool signedRelease = true)
{
    const QString signatureAsset = signedRelease
        ? QStringLiteral(R"(, { "name": "SHA256SUMS.txt.sig", "browser_download_url": "%1", "size": 96 })").arg(SignatureUrl)
        : QString();
    return QStringLiteral(R"({
        "tag_name": "%1",
        "html_url": "https://github.com/XzP9myVYk6/peekpass/releases/tag/%1",
        "body": "Release notes",
        "assets": [
            { "name": "%2", "browser_download_url": "%3", "size": %4 },
            { "name": "SHA256SUMS.txt", "browser_download_url": "%5", "size": 256 }%6
        ]
    })")
        .arg(tag, InstallerName, InstallerUrl)
        .arg(installerSize)
        .arg(ChecksumsUrl, signatureAsset)
        .toUtf8();
}

UpdateReleaseInfo releaseInfo(qint64 installerSize, bool signedRelease = true)
{
    QString error;
    UpdateReleaseInfo info = ReleaseUpdater::parseLatestReleaseJson(
        releaseJson(installerSize, QStringLiteral("v0.3.7"), signedRelease), QStringLiteral("0.3.6"), &error);
    check(error.isEmpty(), QStringLiteral("fixture release JSON failed to parse: %1").arg(error));
    return info;
}

struct Harness
{
    Harness()
        : transport(std::make_shared<InMemoryTransport>())
        , launcher(std::make_shared<FakeLauncher>())
        , updater(transport, launcher)
    {
        updater.setTempDirectory(tempDir.path());
        updater.setReleaseApiUrl(QUrl(ApiUrl));
        updater.setCurrentVersion(QStringLiteral("0.3.6"));
        updater.setClock([this] { return clock; });
        updater.setSignatureVerifier([](const QByteArray& message, const QByteArray& signature) {
            return signature.trimmed() == fakeSignatureFor(message);
        });

        QObject::connect(&updater, &ReleaseUpdater::restartRequested, [this] { ++restartCount; });
        QObject::connect(&updater, &ReleaseUpdater::installFailed,
            [this](ReleaseUpdater::InstallError error, const QString& message) {
                failedError = error;
                failedMessage = message;
                ++failCount;
            });
        QObject::connect(&updater, &ReleaseUpdater::downloadProgress, [this](qint64 received, qint64 total) {
            lastReceived = received;
            lastTotal = total;
        });
        QObject::connect(&updater, &ReleaseUpdater::checkFinished,
            [this](ReleaseUpdater::CheckOutcome outcome, const UpdateReleaseInfo& info, bool interactive, const QString&) {
                checkOutcome = outcome;
                checkInfo = info;
                checkInteractive = interactive;
                ++checkCount;
            });
    }

    void serveInstaller(const QByteArray& bytes, ScriptedResponse response = {})
    {
        if (response.chunks.isEmpty())
            response.chunks = split(bytes);
        transport->responses.insert(InstallerUrl, response);
    }

    // Serves the checksum file and, unless replaced by serveSignature(), a valid signature.
    void serveChecksums(const QByteArray& text, ScriptedResponse response = {})
    {
        response.chunks = {text};
        transport->responses.insert(ChecksumsUrl, response);
        ScriptedResponse signature;
        signature.chunks = {fakeSignatureFor(text) + QByteArrayLiteral("\n")};
        transport->responses.insert(SignatureUrl, signature);
    }

    void serveSignature(const QByteArray& signature, ScriptedResponse response = {})
    {
        response.chunks = {signature};
        transport->responses.insert(SignatureUrl, response);
    }

    bool runInstall(const UpdateReleaseInfo& info)
    {
        updater.startInstall(info);
        return waitFor([this] { return !updater.isInstalling(); });
    }

    QString partPath() const { return QDir(tempDir.path()).filePath(InstallerName + QStringLiteral(".part")); }
    QString finalPath() const { return QDir(tempDir.path()).filePath(InstallerName); }

    QTemporaryDir tempDir;
    std::shared_ptr<InMemoryTransport> transport;
    std::shared_ptr<FakeLauncher> launcher;
    ReleaseUpdater updater;
    qint64 clock = 1'700'000'000;
    int restartCount = 0;
    int failCount = 0;
    ReleaseUpdater::InstallError failedError = ReleaseUpdater::InstallError::None;
    QString failedMessage;
    qint64 lastReceived = -1;
    qint64 lastTotal = -1;
    int checkCount = 0;
    ReleaseUpdater::CheckOutcome checkOutcome = ReleaseUpdater::CheckOutcome::NetworkError;
    UpdateReleaseInfo checkInfo;
    bool checkInteractive = false;
};

void expectFailure(Harness& h, ReleaseUpdater::InstallError expected, const QString& label)
{
    check(h.updater.state() == ReleaseUpdater::State::Failed, label + QStringLiteral(": state is not Failed."));
    check(h.failedError == expected,
        label + QStringLiteral(": unexpected error code %1.").arg(static_cast<int>(h.failedError)));
    check(h.failCount == 1, label + QStringLiteral(": installFailed emitted %1 times.").arg(h.failCount));
    check(!h.failedMessage.isEmpty(), label + QStringLiteral(": failure message is empty."));
    check(h.launcher->launchCount == 0, label + QStringLiteral(": installer was launched."));
    check(h.restartCount == 0, label + QStringLiteral(": restartRequested emitted."));
    check(!QFile::exists(h.partPath()), label + QStringLiteral(": .part file was not cleaned up."));
    check(!QFile::exists(h.finalPath()), label + QStringLiteral(": installer was staged."));
}

// --- Tests -------------------------------------------------------------------

void testPurePolicy()
{
    check(ReleaseUpdater::normalizeVersion(QStringLiteral(" vV0.3.7 ")) == QStringLiteral("0.3.7"),
        "normalizeVersion did not strip v prefixes.");
    check(ReleaseUpdater::compareVersions(QStringLiteral("v0.3.10"), QStringLiteral("0.3.9")) > 0,
        "0.3.10 should be newer than 0.3.9.");
    check(ReleaseUpdater::compareVersions(QStringLiteral("0.3.7"), QStringLiteral("v0.3.7")) == 0,
        "Equal versions should compare equal.");

    check(ReleaseUpdater::isTrustedDownloadUrl(QUrl(InstallerUrl)), "github.com release URL was not trusted.");
    check(ReleaseUpdater::isTrustedDownloadUrl(QUrl(InstallerCdnUrl)), "githubusercontent CDN URL was not trusted.");
    check(!ReleaseUpdater::isTrustedDownloadUrl(QUrl(EvilUrl)), "Untrusted host was trusted.");
    check(!ReleaseUpdater::isTrustedDownloadUrl(QUrl(QStringLiteral("http://github.com/x"))),
        "Plain HTTP github URL was trusted.");
    check(!ReleaseUpdater::isTrustedDownloadUrl(QUrl(QStringLiteral("https://github.com.evil.example/x"))),
        "Suffix-spoofed host was trusted.");

    check(ReleaseUpdater::safeReleasePageUrl(QStringLiteral("file:///C:/Windows/System32/calc.exe"))
            == QUrl(QStringLiteral("https://github.com/XzP9myVYk6/peekpass/releases/latest")),
        "Untrusted release page did not fall back to the canonical page.");

    UpdateReleaseInfo info;
    info.latestVersion = QStringLiteral("0.3.7");
    info.installerName = QStringLiteral("../../evil.bat");
    check(ReleaseUpdater::installerFileName(info) == QStringLiteral("peekpass-0.3.7-win64-setup.exe"),
        "Non-exe installer name was not replaced with the safe default.");
    info.installerName = QStringLiteral("../x/peekpass-0.3.7-win64-setup.exe");
    check(ReleaseUpdater::installerFileName(info) == QStringLiteral("peekpass-0.3.7-win64-setup.exe"),
        "Installer name path components were not stripped.");
}

void testValidUpdateFullInstall()
{
    Harness h;
    AppSettings::setSkippedUpdateVersion(QStringLiteral("0.3.5"));
    const QByteArray installer = makeInstallerBytes();
    h.transport->responses.insert(ApiUrl, ScriptedResponse{{}, {releaseJson(installer.size())}});

    // A stale temp installer from a previous run gets cleaned up on install.
    const QString stalePath = QDir(h.tempDir.path()).filePath(QStringLiteral("peekpass-0.3.1-win64-setup.exe"));
    {
        QFile stale(stalePath);
        stale.open(QIODevice::WriteOnly);
        stale.write("old");
        stale.close();
        stale.open(QIODevice::ReadWrite);
        stale.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-3600), QFileDevice::FileModificationTime);
    }

    h.updater.checkForUpdates(true);
    check(h.updater.isChecking(), "Check did not start.");
    check(waitFor([&] { return h.checkCount == 1; }), "Check did not finish.");
    check(h.checkOutcome == ReleaseUpdater::CheckOutcome::UpdateAvailable, "Valid update was not reported.");
    check(h.checkInteractive, "Interactive flag lost.");
    check(h.checkInfo.latestVersion == QStringLiteral("0.3.7"), "Latest version mismatch.");
    check(AppSettings::lastUpdateCheckEpochSeconds() == h.clock, "Successful check did not record the clock time.");

    ScriptedResponse installerResponse;
    installerResponse.redirects = {QUrl(InstallerCdnUrl)};
    h.serveInstaller(installer, installerResponse);
    ScriptedResponse checksumsResponse;
    checksumsResponse.redirects = {QUrl(ChecksumsCdnUrl)};
    h.serveChecksums(checksumsFor(installer), checksumsResponse);

    QList<ReleaseUpdater::State> states;
    QObject::connect(&h.updater, &ReleaseUpdater::stateChanged, [&](ReleaseUpdater::State s) { states.append(s); });

    check(h.runInstall(h.checkInfo), "Install did not settle.");
    check(h.updater.state() == ReleaseUpdater::State::Launched, "Install did not reach Launched.");
    check(h.failCount == 0, QStringLiteral("Install failed unexpectedly: %1").arg(h.failedMessage));
    check(states == QList<ReleaseUpdater::State>{
              ReleaseUpdater::State::Downloading,
              ReleaseUpdater::State::VerifyingChecksum,
              ReleaseUpdater::State::Staging,
              ReleaseUpdater::State::Launching,
              ReleaseUpdater::State::Launched},
        "Unexpected state sequence.");
    check(h.restartCount == 1, "restartRequested was not emitted exactly once.");
    check(h.launcher->launchCount == 1, "Installer was not launched exactly once.");
    check(h.launcher->launchedProgram == h.finalPath(), "Launcher got the wrong installer path.");
    check(h.updater.stagedInstallerPath() == h.finalPath(), "stagedInstallerPath mismatch.");
    check(h.launcher->launchedArguments == QStringList({QStringLiteral("/SILENT"), QStringLiteral("/CLOSEAPPLICATIONS")}),
        "Installer launch arguments changed.");
    check(h.launcher->launchedBytes == installer, "Staged installer bytes differ from download.");
    check(!QFile::exists(h.partPath()), ".part file survived staging.");
    check(!QFile::exists(stalePath), "Old temp installer was not cleaned up.");
    check(h.lastReceived == installer.size() && h.lastTotal == installer.size(),
        "Progress did not fall back to the asset size.");
    check(AppSettings::skippedUpdateVersion().isEmpty(), "Skipped version was not cleared after install.");
    check(h.transport->purposes == QList<ReleaseTransport::Purpose>{
              ReleaseTransport::Purpose::ReleaseMetadata,
              ReleaseTransport::Purpose::Installer,
              ReleaseTransport::Purpose::Checksums,
              ReleaseTransport::Purpose::Signature},
        "Unexpected transport request sequence.");
    check(h.checkInfo.checksumsSignatureUrl == SignatureUrl, "Signature asset was not picked up.");
}

void testUnsignedReleaseFallsBack()
{
    Harness h;
    const UpdateReleaseInfo info = releaseInfo(10000, false);
    check(info.checksumsSignatureUrl.isEmpty(), "Unsigned release reported a signature URL.");
    h.updater.startInstall(info);
    expectFailure(h, ReleaseUpdater::InstallError::UntrustedSource, QStringLiteral("unsigned release"));
    check(h.transport->requested.isEmpty(), "Unsigned release was downloaded.");
}

void testBadSignature()
{
    const QByteArray installer = makeInstallerBytes();
    {
        Harness h;
        h.serveInstaller(installer);
        h.serveChecksums(checksumsFor(installer));
        h.serveSignature(QByteArrayLiteral("test-signature:0000"));
        check(h.runInstall(releaseInfo(installer.size())), "Bad signature did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::SignatureInvalid, QStringLiteral("bad signature"));
    }
    {
        // Checksums swapped for an attacker's file that still carries the old signature.
        Harness h;
        QByteArray evil = makeInstallerBytes();
        evil[6000] = static_cast<char>(evil[6000] ^ 0x11);
        h.serveInstaller(evil);
        h.serveChecksums(checksumsFor(evil));
        h.serveSignature(fakeSignatureFor(checksumsFor(installer)));
        check(h.runInstall(releaseInfo(evil.size())), "Swapped checksums did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::SignatureInvalid, QStringLiteral("swapped checksums"));
    }
    {
        Harness h;
        h.serveInstaller(installer);
        h.serveChecksums(checksumsFor(installer));
        h.serveSignature(QByteArray(8 * 1024, 'A'));
        check(h.runInstall(releaseInfo(installer.size())), "Oversized signature did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::SignatureInvalid, QStringLiteral("oversized signature"));
    }
}

void testSignatureDownloadFailure()
{
    const QByteArray installer = makeInstallerBytes();
    {
        Harness h;
        h.serveInstaller(installer);
        h.serveChecksums(checksumsFor(installer));
        h.transport->responses.remove(SignatureUrl);
        check(h.runInstall(releaseInfo(installer.size())), "Missing signature did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::ChecksumDownloadFailed, QStringLiteral("signature 404"));
    }
    {
        Harness h;
        h.serveInstaller(installer);
        h.serveChecksums(checksumsFor(installer));
        ScriptedResponse response;
        response.redirects = {QUrl(QStringLiteral("https://evil.example.com/SHA256SUMS.txt.sig"))};
        h.serveSignature(fakeSignatureFor(checksumsFor(installer)), response);
        check(h.runInstall(releaseInfo(installer.size())), "Untrusted signature redirect did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::UntrustedRedirect, QStringLiteral("signature redirect"));
    }
}

void testUpdateSignature()
{
    using UpdateSignature::derToP1363;
    const QByteArray r32 = QByteArray::fromHex("0d322f456e40248437cab6ebe095ca848df17f979cefc290586601c23a498ebc");
    const QByteArray s32 = QByteArray::fromHex("ff55a68ac538c002aabf332f3cfd3148bd236b4846614db4d72ed619d2d021b3");
    const QByteArray der = QByteArray::fromBase64(
        "MEUCIA0yL0VuQCSEN8q26+CVyoSN8X+XnO/CkFhmAcI6SY68AiEA/1WmisU4wAKqvzMvPP0xSL0ja0hGYU201y7WGdLQIbM=");
    check(derToP1363(der) == r32 + s32, "DER signature did not convert to r || s.");

    // Short integers are left-padded.
    check(derToP1363(QByteArray::fromHex("3006020101020102"))
            == QByteArray(31, '\0') + QByteArray(1, '\1') + QByteArray(31, '\0') + QByteArray(1, '\2'),
        "Short DER integers were not padded.");
    check(derToP1363({}).isEmpty(), "Empty signature was accepted.");
    check(derToP1363(der.left(der.size() - 1)).isEmpty(), "Truncated signature was accepted.");
    check(derToP1363(der + QByteArray(1, '\0')).isEmpty(), "Trailing bytes were accepted.");
    check(derToP1363(QByteArray::fromHex("3006020181020102")).isEmpty(), "Negative integer was accepted.");
    check(derToP1363(QByteArray::fromHex("300702020001020102")).isEmpty(), "Non-minimal integer was accepted.");
    QByteArray tooLong = QByteArray::fromHex("3025022101") + QByteArray(32, '\1') + QByteArray::fromHex("020101");
    tooLong[1] = static_cast<char>(tooLong.size() - 2);
    check(derToP1363(tooLong).isEmpty(), "Oversized integer was accepted.");

    check(!UpdateSignature::verifyReleaseSignature(QByteArrayLiteral("x"), QByteArrayLiteral("not base64!")),
        "Garbage release signature was accepted.");
    check(QByteArray::fromHex(UpdateSignature::PublicKeyHex).size() == 64, "Release public key is not 64 bytes.");

    // Throwaway key and signature made with:
    //   openssl dgst -sha256 -sign test.pem msg.txt
    const QByteArray testKey = QByteArray::fromHex(
        "d047c243a3b9707673eb04abad98c0c1141cb3f35a56e2ccb878b020fddd81c2"
        "35073a89bb9fe32f557db5f567f3b0a5a4d7d9c9d492945863601205f529bb2d");
    const QByteArray message = QByteArrayLiteral("abc123  peekpass-0.3.7-win64-setup.exe\r\n");
#ifdef Q_OS_WIN
    check(UpdateSignature::verifyP256(testKey, message, der), "Valid ECDSA signature was rejected.");
    check(!UpdateSignature::verifyP256(testKey, message + QByteArrayLiteral("x"), der),
        "Signature verified for a different message.");
    QByteArray otherKey = testKey;
    otherKey[63] = static_cast<char>(otherKey[63] ^ 0x01);
    check(!UpdateSignature::verifyP256(otherKey, message, der), "Signature verified with the wrong key.");
#else
    check(!UpdateSignature::verifyP256(testKey, message, der), "Non-Windows build claimed to verify a signature.");
#endif
}

void testUntrustedSourceUrl()
{
    Harness h;
    UpdateReleaseInfo info = releaseInfo(10000);
    info.installerUrl = EvilUrl;
    h.updater.startInstall(info);
    expectFailure(h, ReleaseUpdater::InstallError::UntrustedSource, QStringLiteral("untrusted source"));
    check(h.transport->requested.isEmpty(), "Untrusted source URL was requested.");
}

void testUntrustedInstallerRedirect()
{
    const QByteArray installer = makeInstallerBytes();
    {
        Harness h;
        ScriptedResponse response;
        response.redirects = {QUrl(InstallerCdnUrl), QUrl(EvilUrl)};
        h.serveInstaller(installer, response);
        h.serveChecksums(checksumsFor(installer));
        check(h.runInstall(releaseInfo(installer.size())), "Untrusted installer redirect did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::UntrustedRedirect, QStringLiteral("installer redirect"));
        check(!h.transport->wasRequested(ChecksumsUrl), "Checksums were requested after an untrusted redirect.");
        check(h.transport->aborted.contains(QUrl(InstallerUrl)), "Untrusted transfer was not aborted.");
    }
    {
        // Final URL untrusted without a redirect notification.
        Harness h;
        ScriptedResponse response;
        response.finalUrl = QUrl(EvilUrl);
        h.serveInstaller(installer, response);
        h.serveChecksums(checksumsFor(installer));
        check(h.runInstall(releaseInfo(installer.size())), "Untrusted final URL did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::UntrustedRedirect, QStringLiteral("installer final url"));
    }
}

void testUntrustedChecksumsRedirect()
{
    const QByteArray installer = makeInstallerBytes();
    {
        Harness h;
        h.serveInstaller(installer);
        ScriptedResponse response;
        response.redirects = {QUrl(QStringLiteral("https://evil.example.com/SHA256SUMS.txt"))};
        h.serveChecksums(checksumsFor(installer), response);
        check(h.runInstall(releaseInfo(installer.size())), "Untrusted checksum redirect did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::UntrustedRedirect, QStringLiteral("checksums redirect"));
    }
    {
        Harness h;
        h.serveInstaller(installer);
        ScriptedResponse response;
        response.finalUrl = QUrl(QStringLiteral("http://github.com/SHA256SUMS.txt"));
        h.serveChecksums(checksumsFor(installer), response);
        check(h.runInstall(releaseInfo(installer.size())), "Untrusted checksum final URL did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::UntrustedRedirect, QStringLiteral("checksums final url"));
    }
}

void testChecksumsDownloadFailure()
{
    Harness h;
    const QByteArray installer = makeInstallerBytes();
    h.serveInstaller(installer);
    ScriptedResponse response;
    response.networkOk = false;
    response.httpStatus = 500;
    h.serveChecksums({}, response);
    check(h.runInstall(releaseInfo(installer.size())), "Checksum failure did not settle.");
    expectFailure(h, ReleaseUpdater::InstallError::ChecksumDownloadFailed, QStringLiteral("checksums http 500"));
}

void testMissingHashEntry()
{
    Harness h;
    const QByteArray installer = makeInstallerBytes();
    h.serveInstaller(installer);
    h.serveChecksums(checksumsFor(installer, QStringLiteral("peekpass-0.3.6-win64-setup.exe")));
    check(h.runInstall(releaseInfo(installer.size())), "Missing hash entry did not settle.");
    expectFailure(h, ReleaseUpdater::InstallError::ChecksumEntryMissing, QStringLiteral("missing hash entry"));
}

void testHashMismatch()
{
    Harness h;
    const QByteArray installer = makeInstallerBytes();
    QByteArray tampered = installer;
    tampered[5000] = static_cast<char>(tampered[5000] ^ 0x5a);
    h.serveInstaller(tampered);
    h.serveChecksums(checksumsFor(installer));
    check(h.runInstall(releaseInfo(installer.size())), "Hash mismatch did not settle.");
    expectFailure(h, ReleaseUpdater::InstallError::HashMismatch, QStringLiteral("sha-256 mismatch"));
}

void testInvalidInstallers()
{
    {
        Harness h;
        const QByteArray notPe = makeInstallerBytes(10000, QByteArrayLiteral("PK"));
        h.serveInstaller(notPe);
        h.serveChecksums(checksumsFor(notPe));
        check(h.runInstall(releaseInfo(notPe.size())), "Non-MZ installer did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::InvalidInstaller, QStringLiteral("non-MZ installer"));
    }
    {
        Harness h;
        const QByteArray tiny = makeInstallerBytes(100);
        h.serveInstaller(tiny);
        h.serveChecksums(checksumsFor(tiny));
        check(h.runInstall(releaseInfo(tiny.size())), "Tiny installer did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::InvalidInstaller, QStringLiteral("tiny installer"));
    }
    {
        // Truncated: valid hash for the truncated bytes, but asset size says more.
        Harness h;
        const QByteArray full = makeInstallerBytes(10000);
        const QByteArray truncated = full.left(8000);
        h.serveInstaller(truncated);
        h.serveChecksums(checksumsFor(truncated));
        check(h.runInstall(releaseInfo(full.size())), "Truncated installer did not settle.");
        expectFailure(h, ReleaseUpdater::InstallError::InvalidInstaller, QStringLiteral("truncated installer"));
    }
}

void testDownloadFailure()
{
    Harness h;
    ScriptedResponse response;
    response.networkOk = false;
    response.httpStatus = 503;
    response.errorString = QStringLiteral("Service Unavailable");
    h.serveInstaller(QByteArrayLiteral("partial"), response);
    check(h.runInstall(releaseInfo(10000)), "Download failure did not settle.");
    expectFailure(h, ReleaseUpdater::InstallError::DownloadFailed, QStringLiteral("download 503"));
    check(h.failedMessage.contains(QStringLiteral("Service Unavailable")), "Download error detail missing.");
}

void testCancellationCleansPartFile()
{
    Harness h;
    const QByteArray installer = makeInstallerBytes();
    ScriptedResponse response;
    response.chunks = {installer.left(3000)};
    response.hold = true;
    h.serveInstaller(installer, response);

    int canceledSignals = 0;
    QObject::connect(&h.updater, &ReleaseUpdater::stateChanged, [&](ReleaseUpdater::State s) {
        if (s == ReleaseUpdater::State::Canceled)
            ++canceledSignals;
    });

    h.updater.startInstall(releaseInfo(installer.size()));
    check(h.updater.state() == ReleaseUpdater::State::Downloading, "Install did not start downloading.");
    check(h.updater.partFilePath() == h.partPath(), "Unexpected .part path.");
    check(waitFor([&] { return h.lastReceived == 3000; }), "First chunk was not received.");
    check(QFile::exists(h.partPath()), ".part file was not created during download.");

    QPointer<FakeTransfer> transfer = h.transport->lastTransfer;
    h.updater.cancelInstall();
    check(h.updater.state() == ReleaseUpdater::State::Canceled, "State is not Canceled.");
    check(canceledSignals == 1, "Canceled state was not emitted once.");
    check(transfer && transfer->aborted, "Transfer was not aborted on cancel.");
    check(!QFile::exists(h.partPath()), ".part file survived cancellation.");
    check(!QFile::exists(h.finalPath()), "Installer was staged after cancellation.");
    check(h.failCount == 0, "Cancellation reported a failure.");
    check(h.launcher->launchCount == 0, "Installer launched after cancellation.");
    check(waitFor([&] { return transfer.isNull(); }), "Canceled transfer was not released.");

    // A fresh install after cancel works again.
    h.serveInstaller(installer);
    h.serveChecksums(checksumsFor(installer));
    check(h.runInstall(releaseInfo(installer.size())), "Install after cancel did not settle.");
    check(h.updater.state() == ReleaseUpdater::State::Launched, "Install after cancel did not launch.");
}

void testSkippedVersion()
{
    Harness h;
    h.transport->responses.insert(ApiUrl, ScriptedResponse{{}, {releaseJson(10000)}});
    h.updater.skipVersion(QStringLiteral("v0.3.7"));
    check(AppSettings::skippedUpdateVersion() == QStringLiteral("0.3.7"), "skipVersion did not normalize/store.");

    h.updater.checkForUpdates(false);
    check(waitFor([&] { return h.checkCount == 1; }), "Background check did not finish.");
    check(h.checkOutcome == ReleaseUpdater::CheckOutcome::SkippedVersion,
        "Skipped version was not suppressed on background check.");

    h.updater.checkForUpdates(true);
    check(waitFor([&] { return h.checkCount == 2; }), "Interactive check did not finish.");
    check(h.checkOutcome == ReleaseUpdater::CheckOutcome::UpdateAvailable,
        "Skipped version was hidden from an interactive check.");

    // Background check upgraded to interactive while in flight surfaces the update.
    h.updater.checkForUpdates(false);
    h.updater.checkForUpdates(true);
    check(waitFor([&] { return h.checkCount == 3; }), "Upgraded check did not finish.");
    check(h.transport->requested.size() == 3, "Upgrading an in-flight check issued a second request.");
    check(h.checkInteractive && h.checkOutcome == ReleaseUpdater::CheckOutcome::UpdateAvailable,
        "In-flight interactive upgrade was ignored.");

    // Up to date and network errors.
    h.updater.setCurrentVersion(QStringLiteral("0.3.7"));
    h.updater.checkForUpdates(true);
    check(waitFor([&] { return h.checkCount == 4; }), "Up-to-date check did not finish.");
    check(h.checkOutcome == ReleaseUpdater::CheckOutcome::UpToDate, "Same version was not reported up to date.");

    h.transport->responses.remove(ApiUrl);
    h.updater.checkForUpdates(true);
    check(waitFor([&] { return h.checkCount == 5; }), "Failed check did not finish.");
    check(h.checkOutcome == ReleaseUpdater::CheckOutcome::NetworkError, "404 was not reported as a network error.");

    h.transport->responses.insert(ApiUrl, ScriptedResponse{{}, {QByteArrayLiteral("{not json")}});
    h.updater.checkForUpdates(true);
    check(waitFor([&] { return h.checkCount == 6; }), "Invalid JSON check did not finish.");
    check(h.checkOutcome == ReleaseUpdater::CheckOutcome::InvalidRelease, "Invalid JSON was not rejected.");
}

void testAutoCheckCadence()
{
    check(!ReleaseUpdater::isAutoCheckDue(false, 0, 100), "Disabled auto-check was due.");
    check(ReleaseUpdater::isAutoCheckDue(true, 0, 100), "First auto-check was not due.");
    check(!ReleaseUpdater::isAutoCheckDue(true, 1000, 1000 + ReleaseUpdater::AutoCheckIntervalSeconds - 1),
        "Auto-check due before 12 hours.");
    check(ReleaseUpdater::isAutoCheckDue(true, 1000, 1000 + ReleaseUpdater::AutoCheckIntervalSeconds),
        "Auto-check not due after 12 hours.");

    Harness h;
    h.transport->responses.insert(ApiUrl, ScriptedResponse{{}, {releaseJson(10000)}});
    AppSettings::setAutoCheckUpdatesEnabled(true);
    AppSettings::setLastUpdateCheckEpochSeconds(0);

    check(h.updater.checkIfDue(), "Never-checked auto-check did not start.");
    check(waitFor([&] { return h.checkCount == 1; }), "Auto-check did not finish.");
    check(!h.checkInteractive, "Auto-check was flagged interactive.");
    check(AppSettings::lastUpdateCheckEpochSeconds() == h.clock, "Auto-check did not record its time.");

    h.clock += 60 * 60;
    check(!h.updater.checkIfDue(), "Auto-check ran again after 1 hour.");
    h.clock += 11 * 60 * 60 - 1;
    check(!h.updater.checkIfDue(), "Auto-check ran just before 12 hours.");
    h.clock += 1;
    check(h.updater.checkIfDue(), "Auto-check did not run after 12 hours.");
    check(waitFor([&] { return h.checkCount == 2; }), "Second auto-check did not finish.");

    h.clock += 24 * 60 * 60;
    AppSettings::setAutoCheckUpdatesEnabled(false);
    check(!h.updater.checkIfDue(), "Auto-check ran while disabled.");
    AppSettings::setAutoCheckUpdatesEnabled(true);
    check(h.transport->requested.size() == 2, "Unexpected number of auto-check requests.");
}

void testLaunchFailure()
{
    Harness h;
    h.launcher->succeed = false;
    const QByteArray installer = makeInstallerBytes();
    h.serveInstaller(installer);
    h.serveChecksums(checksumsFor(installer));
    check(h.runInstall(releaseInfo(installer.size())), "Launch failure did not settle.");
    check(h.updater.state() == ReleaseUpdater::State::Failed, "Launch failure did not end Failed.");
    check(h.failedError == ReleaseUpdater::InstallError::LaunchFailed, "Launch failure error code mismatch.");
    check(h.launcher->launchCount == 1, "Launcher was not invoked.");
    check(h.restartCount == 0, "restartRequested emitted after a failed launch.");
    check(QFile::exists(h.finalPath()), "Verified installer was removed after a failed launch.");
    check(!QFile::exists(h.partPath()), ".part file survived a failed launch.");
}

void testUpdateCheckerRestartHook()
{
    const QByteArray installer = makeInstallerBytes();
    Harness h;
    h.serveInstaller(installer);
    h.serveChecksums(checksumsFor(installer));

    UpdateChecker checker(&h.updater);
    check(checker.updater() == &h.updater, "UpdateChecker did not adopt the injected updater.");
    int hookCalls = 0;
    int signalCalls = 0;
    checker.setRestartHandler([&] { ++hookCalls; });
    QObject::connect(&checker, &UpdateChecker::restartRequested, [&] { ++signalCalls; });

    check(h.runInstall(releaseInfo(installer.size())), "Install via UpdateChecker did not settle.");
    check(hookCalls == 1, "UpdateChecker restart handler was not called.");
    check(signalCalls == 1, "UpdateChecker::restartRequested was not forwarded.");
}
} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("peekpass-tests"));
    app.setApplicationName(QStringLiteral("release-updater-tests"));
    app.setApplicationVersion(QStringLiteral("0.3.6"));

    QTemporaryDir settingsDirectory;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());

    testPurePolicy();
    testValidUpdateFullInstall();
    testUntrustedSourceUrl();
    testUnsignedReleaseFallsBack();
    testBadSignature();
    testSignatureDownloadFailure();
    testUpdateSignature();
    testUntrustedInstallerRedirect();
    testUntrustedChecksumsRedirect();
    testChecksumsDownloadFailure();
    testMissingHashEntry();
    testHashMismatch();
    testInvalidInstallers();
    testDownloadFailure();
    testCancellationCleansPartFile();
    testSkippedVersion();
    testAutoCheckCadence();
    testLaunchFailure();
    testUpdateCheckerRestartHook();

    if (failures > 0) {
        std::fprintf(stderr, "%d release updater check(s) failed.\n", failures);
        return 1;
    }
    std::printf("All release updater tests passed.\n");
    return 0;
}
