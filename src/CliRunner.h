#pragma once

#include <QByteArray>
#include <QMutex>
#include <QProcessEnvironment>
#include <QStringList>

struct CliCommandRequest
{
    QString program;
    QStringList arguments;
    QList<qsizetype> secretArgumentIndexes;
    QByteArray stdIn;
    QProcessEnvironment extraEnvironment;
    int timeoutMs = 15000;
    QString workingDirectory;
    bool suppressStdoutInErrors = false;
};

struct CliCommandResult
{
    bool started = false;
    bool timedOut = false;
    bool crashed = false;
    int exitCode = -1;
    // Raw output for protocol parsing. Use errorMessage for user-facing diagnostics.
    QByteArray stdOut;
    QByteArray stdErr;
    QString errorString;
    QString displayCommand;
    QString errorMessage;

    bool ok() const;
};

class CliRunner
{
public:
    CliCommandResult run(const CliCommandRequest& request) const;
#ifdef Q_OS_WIN
    CliCommandResult startDetachedConsole(const CliCommandRequest& request) const;
#endif

    // Hold across multiple commands when a client changes session state.
    QMutexLocker<QRecursiveMutex> lock() const;

    // Kills the running command and refuses new ones for the rest of the process.
    // Called once when the app quits so shutdown does not wait for a CLI timeout.
    static void abortAll();
    static bool aborted();

private:
    mutable QRecursiveMutex m_mutex;
};
