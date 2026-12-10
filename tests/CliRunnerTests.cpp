#include "AppSettings.h"
#include "CliRunner.h"

#include <QElapsedTimer>

#include <chrono>
#include <thread>

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>

namespace
{
int failures = 0;

void check(bool condition, const char* message)
{
    if (!condition) {
        ++failures;
        qCritical("%s", message);
    }
}
}

int main(int argc, char* argv[])
{
    const QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("peekpass-tests");
    QCoreApplication::setApplicationName("cli-runner-tests");
    QTemporaryDir settings;
    if (app.arguments().size() != 2 || !settings.isValid())
        return 2;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    AppSettings::setLanguage("en");

    const CliRunner runner;
    CliCommandRequest request;
    request.program = app.arguments().at(1);
    const QStringList secrets = {
        "BW_SESSION", "BW_PASSWORD", "BW_CLIENTID", "BW_CLIENTSECRET",
        "PROTON_PASS_PASSWORD", "PROTON_PASS_EXTRA_PASSWORD", "PROTON_PASS_KEY_PROVIDER",
        "PROTON_PASS_TOTP_SECRET", "PROTON_PASS_PERSONAL_ACCESS_TOKEN",
    };
    for (const QString& key : secrets)
        qputenv(key.toLatin1().constData(), "inherited-secret");
    qputenv("NO_COLOR", "0");
    request.arguments = QStringList{"probe-env"} + secrets + QStringList{"NO_COLOR", "PEEKPASS_CLI_TEST"};
    request.extraEnvironment.insert("PEEKPASS_CLI_TEST", "injected");
    request.extraEnvironment.insert("BW_PASSWORD", "per-call-secret");
    const auto environment = runner.run(request);
    check(environment.ok(), "Environment probe failed");
    const auto values = QJsonDocument::fromJson(environment.stdOut).object();
    const QJsonObject expected = {{"NO_COLOR", "1"}, {"PEEKPASS_CLI_TEST", "injected"},
        {"BW_PASSWORD", "per-call-secret"}};
    check(values == expected, "Child inherited secret environment or lost per-call values");
    request.extraEnvironment.clear();

    request.arguments = {"probe-stdin"};
    request.stdIn = QByteArray(128 * 1024, 'x') + "\nsecond line\n";
    const auto input = runner.run(request);
    check(input.ok() && input.stdOut == request.stdIn && input.stdErr.isEmpty(), "Stdin pipe changed payload");
    request.stdIn.fill('\0');
    request.stdIn.clear();

    request.arguments = {"probe-exit"};
    const auto nonzero = runner.run(request);
    check(nonzero.started && !nonzero.ok() && nonzero.exitCode == 7
            && nonzero.errorMessage.contains("exit code 7"), "Nonzero exit lacked a formatted fallback");

    request.arguments = {"probe-stderr", "fixture-code"};
    request.secretArgumentIndexes = {1};
    const auto stderrResult = runner.run(request);
    check(stderrResult.displayCommand.endsWith("probe-stderr <redacted>"), "Display command exposed argument");
    check(stderrResult.errorMessage == "Denied\n<redacted>", "Stderr retained terminal noise or a secret");

    request.arguments = {"probe-stdout"};
    request.secretArgumentIndexes.clear();
    const auto stdoutResult = runner.run(request);
    check(stdoutResult.errorMessage == "Fallback error", "Stdout fallback retained terminal noise");

    request.suppressStdoutInErrors = true;
    const auto suppressedStdoutResult = runner.run(request);
    check(!suppressedStdoutResult.ok()
            && !suppressedStdoutResult.errorMessage.contains("Fallback error")
            && suppressedStdoutResult.errorMessage.contains("exit code"),
        "Suppressed stdout error leaked stdout payload");
    request.suppressStdoutInErrors = false;

    request.arguments = {"probe-timeout"};
    request.timeoutMs = 50;
    const auto timedOut = runner.run(request);
    check(timedOut.started && timedOut.timedOut && !timedOut.ok()
            && timedOut.errorMessage.contains("Timed out"), "Timeout was not reported");

    request.program = QDir(settings.path()).filePath("missing-cli");
    request.arguments = {"fixture-code"};
    request.secretArgumentIndexes = {0};
    const auto missing = runner.run(request);
    check(!missing.started && missing.errorMessage.contains("Could not start")
            && !missing.errorMessage.contains("fixture-code"), "Start failure exposed a secret or was misreported");

    // Shutdown aborts a slow command instead of waiting for its timeout. Runs last: the
    // abort lasts for the rest of the process.
    request.program = app.arguments().at(1);
    request.arguments = {"probe-timeout"};
    request.secretArgumentIndexes.clear();
    request.timeoutMs = 10000;
    QElapsedTimer abortTimer;
    abortTimer.start();
    std::thread aborter([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        CliRunner::abortAll();
    });
    const auto aborted = runner.run(request);
    aborter.join();
    check(aborted.started && !aborted.ok() && abortTimer.elapsed() < 3000, "Abort did not stop a running command");
    check(CliRunner::aborted(), "Abort flag was not set");
    const auto afterAbort = runner.run(request);
    check(!afterAbort.started && !afterAbort.ok(), "Command started after abort");
    return failures != 0;
}
