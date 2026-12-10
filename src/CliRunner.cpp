#include "CliRunner.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QProcess>
#include <QRegularExpression>

#include <algorithm>
#include <atomic>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace
{
std::atomic_bool AbortRequested { false };
constexpr int AbortPollMs = 100;

const QStringList ProviderSecretKeys = {
    QStringLiteral("BW_SESSION"),
    QStringLiteral("BW_PASSWORD"),
    QStringLiteral("BW_CLIENTID"),
    QStringLiteral("BW_CLIENTSECRET"),
    QStringLiteral("PROTON_PASS_PASSWORD"),
    QStringLiteral("PROTON_PASS_EXTRA_PASSWORD"),
    QStringLiteral("PROTON_PASS_KEY_PROVIDER"),
    QStringLiteral("PROTON_PASS_TOTP_SECRET"),
    QStringLiteral("PROTON_PASS_PERSONAL_ACCESS_TOKEN"),
};

bool isProviderSecret(const QString& key)
{
    return ProviderSecretKeys.contains(key, Qt::CaseInsensitive)
        || (key.startsWith(QStringLiteral("PROTON_PASS_"), Qt::CaseInsensitive)
            && (key.contains(QStringLiteral("PASSWORD"), Qt::CaseInsensitive)
                || key.contains(QStringLiteral("TOTP"), Qt::CaseInsensitive)
                || key.contains(QStringLiteral("PERSONAL_ACCESS_TOKEN"), Qt::CaseInsensitive)));
}

QProcessEnvironment commandEnvironment(const QProcessEnvironment& extraEnvironment)
{
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const QString& key : environment.keys()) {
        if (isProviderSecret(key))
            environment.remove(key);
    }
    environment.insert(QStringLiteral("NO_COLOR"), QStringLiteral("1"));
    environment.insert(extraEnvironment);
    return environment;
}

QString stripTerminalControls(QString text)
{
    // CSI sequences, OSC/DCS strings and other escape sequences.
    static const QRegularExpression escapes(QStringLiteral(
        R"((?:\x1b\[|[\x{fffd}\x{25a1}]\[|\x9b)[0-?]*[ -/]*[@-~]|)"
        R"((?:\x1b\]|\x9d)(?:(?!\x1b\\)[^\x07\x9c])*+(?:\x07|\x1b\\|\x9c|$)|)"
        R"((?:\x1b[P^_X]|[\x90\x98\x9e\x9f])(?:(?!\x1b\\)[^\x9c])*+(?:\x1b\\|\x9c|$)|)"
        R"(\x1b[ -/]*[@-Z\\-_]|[\x00-\x08\x0b\x0c\x0e-\x1f\x7f-\x9f])"));
    text.remove(escapes);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return text;
}

QString readableCliText(QString text)
{
    static const QRegularExpression passwordPrompt(
        QStringLiteral("\\?\\s*Master password:\\s*\\[(?:input is hidden|hidden)\\]\\s*"),
        QRegularExpression::CaseInsensitiveOption);
    text.remove(passwordPrompt);

    QStringList cleanedLines;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        if (!cleanedLines.isEmpty() && cleanedLines.constLast() == trimmed)
            continue;
        cleanedLines.push_back(trimmed);
    }

    return cleanedLines.join(QLatin1Char('\n')).trimmed();
}

QString redact(QString text, const QStringList& secrets)
{
    for (const QString& secret : secrets)
        text.replace(secret, QStringLiteral("<redacted>"));
    return text;
}

QString diagnosticText(const QString& text, const QStringList& secrets)
{
    return redact(stripTerminalControls(redact(text, secrets)), secrets);
}

QString describeError(const CliCommandResult& result, const QStringList& secrets, bool suppressStdoutInErrors)
{
    const QString& command = result.displayCommand;
    if (!result.started)
        return QCoreApplication::translate("BwClient", "Could not start %1: %2")
            .arg(command, result.errorString);
    if (result.timedOut)
        return QCoreApplication::translate("BwClient", "Timed out while running %1").arg(command);
    if (result.crashed)
        return QCoreApplication::translate("BwClient", "%1 crashed.").arg(command);

    const QString stderrText = readableCliText(diagnosticText(QString::fromUtf8(result.stdErr), secrets));
    if (!stderrText.isEmpty())
        return stderrText;
    if (!suppressStdoutInErrors) {
        const QString stdoutText = readableCliText(diagnosticText(QString::fromUtf8(result.stdOut), secrets));
        if (!stdoutText.isEmpty())
            return stdoutText;
    }

    return QCoreApplication::translate("BwClient", "%1 failed with exit code %2.")
        .arg(command)
        .arg(result.exitCode);
}

void finishResult(const CliCommandRequest& request, const QProcess& process, CliCommandResult& result)
{
    QStringList secrets;
    QStringList displayArguments = request.arguments;
    for (const qsizetype index : request.secretArgumentIndexes) {
        if (index >= 0 && index < displayArguments.size()) {
            secrets.append(request.arguments.at(index));
            displayArguments[index] = QStringLiteral("<redacted>");
        }
    }
    for (const QString& key : request.extraEnvironment.keys()) {
        if (isProviderSecret(key))
            secrets.append(request.extraEnvironment.value(key));
    }
    if (!result.ok() && !request.stdIn.isEmpty())
        secrets.append(QString::fromUtf8(request.stdIn));
    secrets.removeAll(QString());
    std::sort(secrets.begin(), secrets.end(), [](const QString& a, const QString& b) {
        return a.size() > b.size();
    });

    const QString display = displayArguments.isEmpty()
        ? request.program
        : request.program + QLatin1Char(' ') + displayArguments.join(QLatin1Char(' '));
    result.displayCommand = diagnosticText(display, secrets);
    if (!result.ok()) {
        result.errorString = diagnosticText(process.errorString(), secrets);
        result.errorMessage = describeError(result, secrets, request.suppressStdoutInErrors);
    }

    // Qt owns its internal process buffers. Clear the decoded stdin copy we own.
    // Other entries share the caller's storage.
    for (QString& secret : secrets) {
        if (secret.isDetached())
            secret.fill(QChar());
    }
}

void configureProcess(QProcess& process, const CliCommandRequest& request)
{
    process.setProgram(request.program);
    process.setArguments(request.arguments);
    process.setWorkingDirectory(request.workingDirectory);
    process.setProcessEnvironment(commandEnvironment(request.extraEnvironment));
}

void killIfRunning(QProcess& process)
{
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
    }
}
}

bool CliCommandResult::ok() const
{
    return started && !timedOut && !crashed && exitCode == 0;
}

QMutexLocker<QRecursiveMutex> CliRunner::lock() const
{
    return QMutexLocker<QRecursiveMutex>(&m_mutex);
}

void CliRunner::abortAll()
{
    AbortRequested = true;
}

bool CliRunner::aborted()
{
    return AbortRequested;
}

CliCommandResult CliRunner::run(const CliCommandRequest& request) const
{
    const auto locker = lock();
    QProcess process;
    configureProcess(process, request);

    CliCommandResult result;
    if (AbortRequested) {
        finishResult(request, process, result);
        return result;
    }

    process.start();
    result.started = process.waitForStarted(3000);
    if (result.started) {
        if (!request.stdIn.isEmpty())
            process.write(request.stdIn);
        process.closeWriteChannel();

        // Wait in short slices so abortAll() can stop a slow command during shutdown.
        const QDeadlineTimer deadline(request.timeoutMs);
        bool finished = false;
        while (!finished) {
            const qint64 remaining = deadline.isForever() ? AbortPollMs : deadline.remainingTime();
            finished = process.waitForFinished(int(qBound(qint64(1), remaining, qint64(AbortPollMs))));
            if (finished || process.state() == QProcess::NotRunning)
                break;
            if (AbortRequested || deadline.hasExpired()) {
                // An aborted command reports as timed out so callers treat it as a failure.
                result.timedOut = true;
                killIfRunning(process);
                break;
            }
        }
        result.crashed = process.exitStatus() == QProcess::CrashExit;
        result.exitCode = process.exitCode();
        result.stdOut = process.readAllStandardOutput();
        result.stdErr = process.readAllStandardError();
    }

    finishResult(request, process, result);
    killIfRunning(process);
    return result;
}

#ifdef Q_OS_WIN
CliCommandResult CliRunner::startDetachedConsole(const CliCommandRequest& request) const
{
    const auto locker = lock();
    QProcess process;
    configureProcess(process, request);
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* arguments) {
        arguments->flags &= ~DWORD(DETACHED_PROCESS | CREATE_NO_WINDOW);
        arguments->flags |= CREATE_NEW_CONSOLE;
        arguments->startupInfo->dwFlags &= ~DWORD(STARTF_USESTDHANDLES);
    });

    CliCommandResult result;
    result.started = process.startDetached();
    if (result.started)
        result.exitCode = 0;
    finishResult(request, process, result);
    return result;
}
#endif
