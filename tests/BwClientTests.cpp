#include "AppSettings.h"
#include "BwClient.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#endif

namespace
{
int failures = 0;

void check(bool condition, const char* message, const QString& error = {})
{
    if (!condition) {
        ++failures;
        qCritical().noquote() << message << error;
    }
}

#ifdef Q_OS_WIN
// Session transitions delete these Windows Credential Manager entries.
bool hasRealStoredCredentials()
{
    for (const auto* target : {L"peekpass.BitwardenSession", L"PeekPass.BitwardenSession",
             L"PeekWarden.BitwardenSession"}) {
        PCREDENTIALW credential = nullptr;
        if (CredReadW(target, CRED_TYPE_GENERIC, 0, &credential)) {
            CredFree(credential);
            return true;
        }
        const DWORD error = GetLastError();
        if (error != ERROR_NOT_FOUND && error != ERROR_NO_SUCH_LOGON_SESSION)
            return true;
    }
    return false;
}
#endif
}

int main(int argc, char* argv[])
{
    const QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("peekpass-tests");
    QCoreApplication::setApplicationName("bw-client-tests");
    QTemporaryDir directory;
    if (app.arguments().size() != 2 || !directory.isValid())
        return 2;
#ifdef Q_OS_WIN
    if (hasRealStoredCredentials()) {
        qCritical("Run BwClient tests in a Windows account without stored PeekPass credentials.");
        return 2;
    }
#endif

    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    AppSettings::setCredentialSessionStorageEnabled(false);
    const QString fakeProgram = app.arguments().at(1);
    AppSettings::setBwProgramOverride(fakeProgram);
    qputenv("PEEKPASS_FAKE_BW_STATE", QDir(directory.path()).filePath("vault").toUtf8());
    qputenv("BW_SESSION", "fixture-session");
    qputenv("BW_PASSWORD", "inherited-wrong-password");
    qunsetenv("PEEKPASS_FAKE_BW_MODE");

    BwClient client;
    QString error;
    const QString server = "https://vault.example.com";
    const QString email = "tester@example.com";
    const QString password = "fixture-master";
    const QString id = "item-1";
    VaultCredentials credentials;
    credentials.serverUrl = server;
    credentials.email = email;
    credentials.password = password;
    credentials.twoFactorMethod = "0";
    credentials.twoFactorCode = "654321";
    check(client.program() == fakeProgram, "Program override was ignored");
    check(client.isAvailable(&error) && error.isEmpty(), "Fake bw version check failed", error);
    check(client.status(&error) == VaultStatus::Unauthenticated && error.isEmpty(),
        "Initial status was not unauthenticated", error);

    qputenv("PEEKPASS_FAKE_BW_MODE", "fail-login");
    check(!client.loginWithCredentials(credentials, &error)
            && error == "Rejected code <redacted> for <redacted>" && !client.hasSession(),
        "Login error exposed a secret or retained ANSI controls", error);
    qunsetenv("PEEKPASS_FAKE_BW_MODE");

    check(client.loginWithCredentials(credentials, &error)
            && client.hasSession() && error.isEmpty(), "Login failed", error);
    const auto status = client.statusInfo(&error);
    check(status.status == VaultStatus::Unlocked && status.userEmail == email
            && status.serverUrl == server && error.isEmpty(), "Unlocked status or account metadata was wrong", error);

    const auto items = client.listItems(&error);
    check(items.size() == 1 && items.constFirst().id == id && error.isEmpty(),
        "List did not return just the active item", error);
    const auto details = client.getItem(id, &error);
    check(details.id == id && details.providerId == "bitwarden" && details.kind == ItemKind::Login
            && details.name == "Fixture Login" && details.username == "fixture-user"
            && details.password == "fixture-password" && error.isEmpty(), "Item details were wrong", error);
    check(client.getTotp(id, &error) == "123456" && error.isEmpty(), "TOTP was wrong", error);
    check(client.sync(&error) && error.isEmpty(), "Sync failed", error);
    qputenv("PEEKPASS_FAKE_BW_MODE", "fail-sync");
    check(!client.sync(&error) && error == "Sync failed", "Sync error retained terminal noise", error);
    qunsetenv("PEEKPASS_FAKE_BW_MODE");

    check(client.lock(&error) && !client.hasSession() && error.isEmpty(), "Lock failed", error);
    check(client.status(&error) == VaultStatus::Locked && error.isEmpty(),
        "Locked status used an inherited session or failed", error);
    check(client.unlockWithPassword(password, &error) && client.hasSession() && error.isEmpty(),
        "Unlock failed", error);
    check(client.status(&error) == VaultStatus::Unlocked && error.isEmpty(),
        "Unlock did not restore session", error);
    check(client.logout(&error) && !client.hasSession() && error.isEmpty(), "Logout failed", error);
    check(client.status(&error) == VaultStatus::Unauthenticated && error.isEmpty(),
        "Logout did not clear authentication", error);
    return failures != 0;
}
