#include "SingleInstance.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QThread>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace
{
// Windows only lets the foreground process hand focus to another process. The relaunched
// instance usually owns the foreground (the user just started it), so pass that right to
// the running instance before asking it to show its window.
void allowServerToTakeFocus(QLocalSocket& socket)
{
#ifdef Q_OS_WIN
    ULONG serverProcessId = 0;
    const auto pipe = reinterpret_cast<HANDLE>(socket.socketDescriptor());
    if (pipe && pipe != INVALID_HANDLE_VALUE && GetNamedPipeServerProcessId(pipe, &serverProcessId) && serverProcessId)
        AllowSetForegroundWindow(serverProcessId);
    else
        AllowSetForegroundWindow(ASFW_ANY);
#else
    Q_UNUSED(socket);
#endif
}
}

SingleInstance::SingleInstance(const QString& directory)
    : m_directory(directory.isEmpty()
          ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
          : directory)
{
}

QString SingleInstance::serverName() const
{
    return QStringLiteral("peekpass-") + QString::fromLatin1(
        QCryptographicHash::hash(QDir(m_directory).absolutePath().toUtf8(), QCryptographicHash::Sha256).toHex());
}

SingleInstance::Result SingleInstance::start()
{
    if (!QDir().mkpath(m_directory)) {
        m_error = QCoreApplication::translate("SingleInstance", "Could not create the application runtime directory.");
        return Result::Error;
    }
    const QString name = serverName();
    m_lock = std::make_unique<QLockFile>(QDir(m_directory).filePath(QStringLiteral("instance.lock")));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock()) {
        // The first process may still be setting up its listener.
        QString socketError;
        for (int attempt = 0; attempt < 20; ++attempt) {
            QLocalSocket socket;
            socket.connectToServer(name);
            if (socket.waitForConnected(100)) {
                allowServerToTakeFocus(socket);
                socket.write("show");
                if (socket.bytesToWrite() == 0 || socket.waitForBytesWritten(1000))
                    return Result::ActivatedExisting;
            }
            socketError = socket.errorString();
            QThread::msleep(50);
        }
        m_error = QCoreApplication::translate("SingleInstance", "peekpass is already running but could not be activated: %1")
                      .arg(socketError);
        return Result::Error;
    }

    QLocalServer::removeServer(name);
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server.listen(name)) {
        m_error = m_server.errorString();
        return Result::Error;
    }
    QObject::connect(&m_server, &QLocalServer::newConnection, &m_server, [this] {
        while (QLocalSocket* socket = m_server.nextPendingConnection()) {
            auto receive = [this, socket] {
                if (socket->bytesAvailable() < 4)
                    return;
                const QByteArray command = socket->read(4);
                if (command == QByteArrayLiteral("show")) {
                    if (m_activate)
                        m_activate();
                    else
                        m_pendingActivation = true;
                } else if (command == QByteArrayLiteral("quit")) {
                    if (m_quit)
                        m_quit();
                    else
                        m_pendingQuit = true;
                }
                socket->disconnectFromServer();
            };
            QObject::connect(socket, &QLocalSocket::readyRead, socket, receive);
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            receive();
        }
    });
    return Result::Primary;
}

bool SingleInstance::requestQuit(int waitExitMs)
{
    const QString name = serverName();
    bool sent = false;
    for (int attempt = 0; attempt < 5; ++attempt) {
        QLocalSocket socket;
        socket.connectToServer(name);
        if (socket.waitForConnected(150)) {
            socket.write("quit");
            if (socket.bytesToWrite() == 0 || socket.waitForBytesWritten(1000)) {
                sent = true;
                socket.waitForDisconnected(1000);
                break;
            }
        }
        QThread::msleep(50);
    }
    if (!sent)
        return false;

    if (waitExitMs > 0) {
        QLockFile lock(QDir(m_directory).filePath(QStringLiteral("instance.lock")));
        lock.setStaleLockTime(0);
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < waitExitMs) {
            if (lock.tryLock(50)) {
                lock.unlock();
                break;
            }
            QThread::msleep(50);
        }
    }
    return true;
}

void SingleInstance::setActivationHandler(std::function<void()> handler)
{
    m_activate = std::move(handler);
    if (m_pendingActivation && m_activate) {
        m_pendingActivation = false;
        m_activate();
    }
}

void SingleInstance::setQuitHandler(std::function<void()> handler)
{
    m_quit = std::move(handler);
    if (m_pendingQuit && m_quit) {
        m_pendingQuit = false;
        m_quit();
    }
}

QString SingleInstance::errorString() const
{
    return m_error;
}
