#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

#include <cstdio>

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

namespace
{
constexpr auto Session = "fixture-session";
constexpr auto Password = "fixture-master";
constexpr auto Login = R"({"id":"item-1","type":1,"name":"Fixture Login","login":{"username":"fixture-user","password":"fixture-password"}})";

void write(FILE* stream, const QByteArray& bytes)
{
    std::fwrite(bytes.constData(), 1, bytes.size(), stream);
}

int fail(const QByteArray& message)
{
    write(stderr, message);
    return 7;
}

bool save(const QString& path, const QByteArray& value)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(value) == value.size()
        && file.flush();
}
}

int main(int argc, char* argv[])
{
    const QCoreApplication app(argc, argv);
    const QStringList args = app.arguments().mid(1);
    const QString command = args.value(0);

    if (command == "probe-env") {
        QJsonObject values;
        for (const QString& key : args.mid(1)) {
            const QByteArray name = key.toLatin1();
            if (qEnvironmentVariableIsSet(name.constData()))
                values.insert(key, qEnvironmentVariable(name.constData()));
        }
        write(stdout, QJsonDocument(values).toJson(QJsonDocument::Compact));
        return 0;
    }
    if (command == "probe-stdin") {
#ifdef Q_OS_WIN
        _setmode(_fileno(stdin), _O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly))
            return fail("Could not open stdin");
        write(stdout, input.readAll());
        return 0;
    }
    if (command == "probe-timeout") {
        QThread::sleep(5);
        return 0;
    }
    if (command == "probe-exit")
        return 7;
    if (command == "probe-stderr")
        return fail("\x1b]0;discarded title\x07\x1b[31mDenied\x1b[0m\r\nDenied\n\x07"
            + args.value(1).toUtf8());
    if (command == "probe-stdout") {
        write(stdout, "\x1b[32mFallback error\x1b[0m\r\n");
        return 7;
    }

    if (args == QStringList{"--version"}) {
        write(stdout, "1.0.0\n");
        return 0;
    }
    const QString statePath = qEnvironmentVariable("PEEKPASS_FAKE_BW_STATE");
    if (statePath.isEmpty())
        return fail("Missing fake vault state path");
    QFile stateFile(statePath);
    const bool authenticated = stateFile.open(QIODevice::ReadOnly);
    const auto server = QString::fromUtf8(authenticated ? stateFile.readAll() : QByteArray());
    stateFile.close();

    const bool unlocked = authenticated && qgetenv("BW_SESSION") == Session;
    if (args == QStringList{"status"}) {
        const QJsonObject status = {
            {"status", unlocked ? "unlocked" : authenticated ? "locked" : "unauthenticated"},
            {"userEmail", authenticated ? "tester@example.com" : ""},
            {"serverUrl", server},
        };
        write(stdout, QJsonDocument(status).toJson(QJsonDocument::Compact));
        return 0;
    }
    if (args.size() == 3 && args.mid(0, 2) == QStringList{"config", "server"}) {
        return save(statePath + ".server", args.at(2).toUtf8()) ? 0 : fail("Cannot configure server");
    }
    if (command == "login" || command == "unlock") {
        QStringList expected = {command};
        if (command == "login")
            expected << "tester@example.com";
        expected << "--passwordenv" << "BW_PASSWORD" << "--raw" << "--nointeraction";
        if (command == "login" && args.contains("--code"))
            expected << "--method" << "0" << "--code" << "654321";
        if (args != expected)
            return fail("Unexpected authentication arguments");
        if (qgetenv("BW_PASSWORD") != Password)
            return fail("\x1b[31mInvalid master password\x1b[0m");

        if (command == "login") {
            if (qgetenv("PEEKPASS_FAKE_BW_MODE") == "fail-login")
                return fail("\x1b[31mRejected code " + args.constLast().toUtf8()
                    + " for " + qgetenv("BW_PASSWORD") + "\x1b[0m\n");
            QFile configuredServer(statePath + ".server");
            if (!configuredServer.open(QIODevice::ReadOnly) || !save(statePath, configuredServer.readAll()))
                return fail("Could not read configured server or save login");
        } else if (!authenticated) {
            return fail("Not logged in");
        }
        write(stdout, QByteArray(Session) + '\n');
        return 0;
    }

    if (args == QStringList{"logout", "--nointeraction"})
        return QFile::remove(statePath) ? 0 : fail("Could not log out");

    if (!unlocked)
        return fail("Vault is locked");

    if (args == QStringList{"sync"}) {
        if (qgetenv("PEEKPASS_FAKE_BW_MODE") == "fail-sync")
            return fail("\x1b[2K? Master password: [input is hidden]\r\n\x1b[31mSync failed\x1b[0m\rSync failed\r");
        return 0;
    }
    if (args == QStringList{"lock"})
        return 0;
    if (args == QStringList{"list", "items"}) {
        write(stdout, QByteArray("[") + Login + R"(,{"id":"trashed","type":1,"deletedDate":"2026-01-01"}])");
        return 0;
    }
    if (args == QStringList{"get", "item", "item-1"}) {
        write(stdout, Login);
        return 0;
    }
    if (args == QStringList{"get", "password", "item-1"}) {
        write(stdout, "fixture-password\n");
        return 0;
    }
    if (args == QStringList{"get", "totp", "item-1"}) {
        write(stdout, "123456\n");
        return 0;
    }
    return fail("Unexpected fake bw command");
}
