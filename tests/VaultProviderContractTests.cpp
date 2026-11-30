// Shared behavioural contract for every VaultProvider adapter, plus PasswordManager tests
// driven through FakeVaultProvider.
//
// Usage: peekpass_vault_provider_contract_tests <fake-bw-cli> <fake-pass-cli>

#include "AppSettings.h"
#include "BwClient.h"
#include "FakeVaultProvider.h"
#include "PasswordManager.h"
#include "ProtonPassClient.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>

#include <functional>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#endif

namespace
{
int failures = 0;

void check(bool condition, const QString& message, const QString& detail = {})
{
    if (condition)
        return;
    ++failures;
    qCritical().noquote() << message << detail;
}

#ifdef Q_OS_WIN
// Bitwarden logout/clearStoredSession delete these Windows Credential Manager entries.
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

// Expected fixture values for one adapter, plus hooks for the adapter-specific setup the
// contract cannot express (how a session is obtained, how the backend forgets it).
struct ContractFixture
{
    QString name;
    QString providerId;
    QString userEmail;
    QString itemId;
    QString trashedItemId;
    QString itemName;
    QString username;
    QString password;
    QString totp;
    std::function<void(VaultProvider&)> authenticate;
    std::function<void()> simulateSignedOut;
};

void runContract(VaultProvider& provider, const ContractFixture& fx)
{
    const QString prefix = QStringLiteral("[%1] ").arg(fx.name);
    QString error;

    check(provider.providerId() == fx.providerId, prefix + "providerId mismatch", provider.providerId());

    check(provider.isAvailable(&error) && error.isEmpty(), prefix + "isAvailable failed", error);

    fx.authenticate(provider);
    const VaultStatusInfo status = provider.statusInfo(&error);
    check(status.status == VaultStatus::Unlocked && error.isEmpty(), prefix + "statusInfo was not Unlocked", error);
    check(status.userEmail == fx.userEmail, prefix + "statusInfo userEmail mismatch", status.userEmail);
    check(provider.hasSession(), prefix + "hasSession false while unlocked");

    const QVector<VaultItem> items = provider.listItems(&error);
    check(error.isEmpty(), prefix + "listItems reported an error", error);
    bool foundItem = false;
    for (const VaultItem& item : items) {
        check(item.providerId == fx.providerId, prefix + "listItems item without explicit providerId", item.providerId);
        check(item.deletedDate.isEmpty() && item.id != fx.trashedItemId, prefix + "listItems returned a trashed item", item.id);
        foundItem = foundItem || item.id == fx.itemId;
    }
    check(foundItem, prefix + "listItems did not contain the active fixture item");

    const VaultItem item = provider.getItem(fx.itemId, &error);
    check(error.isEmpty(), prefix + "getItem reported an error", error);
    check(item.id == fx.itemId && item.providerId == fx.providerId && item.kind == ItemKind::Login,
        prefix + "getItem identity mismatch", item.id);
    check(item.name == fx.itemName && item.username == fx.username && item.password == fx.password,
        prefix + "getItem login fields mismatch", item.name);

    check(provider.getUsername(fx.itemId, &error) == fx.username && error.isEmpty(),
        prefix + "getUsername mismatch", error);
    check(provider.getPassword(fx.itemId, &error) == fx.password && error.isEmpty(),
        prefix + "getPassword mismatch", error);
    check(provider.getTotp(fx.itemId, &error) == fx.totp && error.isEmpty(), prefix + "getTotp mismatch", error);

    check(provider.sync(&error) && error.isEmpty(), prefix + "sync failed", error);

    check(provider.logout(&error) && error.isEmpty(), prefix + "logout failed", error);
    check(!provider.hasSession(), prefix + "hasSession true after logout");
    fx.simulateSignedOut();
    const VaultStatusInfo signedOut = provider.statusInfo(&error);
    check(signedOut.status == VaultStatus::Unauthenticated && error.isEmpty(),
        prefix + "statusInfo was not Unauthenticated after logout", error);
}

void seedFakeState(const std::shared_ptr<FakeVaultState>& state)
{
    VaultItem login;
    login.id = QStringLiteral("fake-1");
    login.name = QStringLiteral("Fake Login");
    login.kind = ItemKind::Login;
    login.username = QStringLiteral("fake-user");
    login.password = QStringLiteral("fake-password");
    VaultItem trashed = login;
    trashed.id = QStringLiteral("fake-trashed");
    trashed.deletedDate = QStringLiteral("2026-01-01");
    state->items = {login, trashed};
    state->totpCodes.insert(login.id, QStringLiteral("246810"));
}

void runAdapterContracts(const QString& fakeBw, const QString& fakePass, const QString& stateDirectory)
{
    // Bitwarden through FakeBwCli.
    {
        AppSettings::setBwProgramOverride(fakeBw);
        qputenv("PEEKPASS_FAKE_BW_STATE", QDir(stateDirectory).filePath("bw-vault").toUtf8());
        qunsetenv("PEEKPASS_FAKE_BW_MODE");
        qunsetenv("BW_SESSION");

        BwClient client;
        ContractFixture fx;
        fx.name = QStringLiteral("BwClient");
        fx.providerId = QStringLiteral("bitwarden");
        fx.userEmail = QStringLiteral("tester@example.com");
        fx.itemId = QStringLiteral("item-1");
        fx.trashedItemId = QStringLiteral("trashed");
        fx.itemName = QStringLiteral("Fixture Login");
        fx.username = QStringLiteral("fixture-user");
        fx.password = QStringLiteral("fixture-password");
        fx.totp = QStringLiteral("123456");
        fx.authenticate = [](VaultProvider& provider) {
            VaultCredentials credentials;
            credentials.serverUrl = QStringLiteral("https://vault.example.com");
            credentials.email = QStringLiteral("tester@example.com");
            credentials.password = QStringLiteral("fixture-master");
            QString error;
            check(provider.loginWithCredentials(credentials, &error), "[BwClient] fixture login failed", error);
        };
        fx.simulateSignedOut = [] {};
        runContract(client, fx);
    }

    // Proton Pass through FakePassCli.
    {
        AppSettings::setProtonPassProgramOverride(fakePass);
        qunsetenv("PEEKPASS_FAKE_PASS_MODE");

        ProtonPassClient client;
        ContractFixture fx;
        fx.name = QStringLiteral("ProtonPassClient");
        fx.providerId = QStringLiteral("protonpass");
        fx.userEmail = QStringLiteral("tester@proton.me");
        fx.itemId = ProtonPassClient::makeItemKey(QStringLiteral("share-1"), QStringLiteral("item-1"));
        fx.trashedItemId = ProtonPassClient::makeItemKey(QStringLiteral("share-1"), QStringLiteral("trashed-item-2"));
        fx.itemName = QStringLiteral("Example Login");
        fx.username = QStringLiteral("fixture-user");
        fx.password = QStringLiteral("fixture-password");
        fx.totp = QStringLiteral("654321");
        // Browser sign-in happens outside peekpass; the credential call only verifies the CLI session.
        fx.authenticate = [](VaultProvider& provider) {
            QString error;
            check(provider.loginWithCredentials({}, &error), "[ProtonPassClient] session verification failed", error);
        };
        // FakePassCli is stateless; its unauthenticated mode stands in for a revoked session.
        fx.simulateSignedOut = [] { qputenv("PEEKPASS_FAKE_PASS_MODE", "unauthenticated"); };
        runContract(client, fx);
        qunsetenv("PEEKPASS_FAKE_PASS_MODE");
    }

    // The in-memory fake must honour the same contract it stands in for.
    {
        auto state = std::make_shared<FakeVaultState>();
        seedFakeState(state);
        FakeVaultProvider fake(QStringLiteral("fake"), state);
        ContractFixture fx;
        fx.name = QStringLiteral("FakeVaultProvider");
        fx.providerId = QStringLiteral("fake");
        fx.userEmail = QStringLiteral("fake@example.com");
        fx.itemId = QStringLiteral("fake-1");
        fx.trashedItemId = QStringLiteral("fake-trashed");
        fx.itemName = QStringLiteral("Fake Login");
        fx.username = QStringLiteral("fake-user");
        fx.password = QStringLiteral("fake-password");
        fx.totp = QStringLiteral("246810");
        fx.authenticate = [](VaultProvider& provider) {
            VaultCredentials credentials;
            credentials.email = QStringLiteral("fake@example.com");
            credentials.password = QStringLiteral("fake-master");
            QString error;
            check(provider.loginWithCredentials(credentials, &error), "[FakeVaultProvider] login failed", error);
        };
        fx.simulateSignedOut = [] {};
        runContract(fake, fx);
    }
}

// Factory that hands out fakes sharing per-id state, and records what was requested.
struct FakeRegistry
{
    QHash<QString, std::shared_ptr<FakeVaultState>> states;
    QStringList requested;

    std::shared_ptr<FakeVaultState> stateFor(const QString& id)
    {
        auto& state = states[id];
        if (!state)
            state = std::make_shared<FakeVaultState>();
        return state;
    }

    PasswordManager::ProviderFactory factory()
    {
        return [this](const QString& id) -> std::unique_ptr<VaultProvider> {
            requested.push_back(id);
            return std::make_unique<FakeVaultProvider>(id, stateFor(id));
        };
    }

    std::unique_ptr<PasswordManager> manager(const QString& activeId)
    {
        return std::make_unique<PasswordManager>(
            std::make_unique<FakeVaultProvider>(activeId, stateFor(activeId)), factory());
    }
};

void testRegistry()
{
    const QVector<VaultProviderInfo> providers = PasswordManager::providers();
    check(providers.size() == 2 && providers.at(0).id == "bitwarden" && providers.at(1).id == "protonpass",
        "Provider registry order/ids changed");
    check(PasswordManager::providerInfo("bitwarden").displayName == "Bitwarden"
            && PasswordManager::providerInfo("protonpass").displayName == "Proton Pass",
        "Provider display names wrong");
    check(PasswordManager::providerInfo("bitwarden").usesPeekPassSessionStorage
            && !PasswordManager::providerInfo("protonpass").usesPeekPassSessionStorage,
        "Session storage capability wrong");
    for (const VaultProviderInfo& info : providers) {
        check(!info.logoutActionLabel.isEmpty() && !info.logoutConfirmTitle.isEmpty()
                && !info.logoutConfirmMessage.isEmpty() && !info.logoutFailureTitle.isEmpty(),
            "Provider logout metadata missing", info.id);
    }

    check(PasswordManager::createProvider("bitwarden")->providerId() == "bitwarden"
            && PasswordManager::createProvider("protonpass")->providerId() == "protonpass"
            && !PasswordManager::createProvider("nope"),
        "Provider factory built the wrong adapter");

    AppSettings::setPasswordManagerType("protonpass");
    check(PasswordManager::configuredProviderId() == "protonpass", "Configured provider id ignored settings");
    check(PasswordManager().providerId() == "protonpass", "Default constructor ignored settings");
    AppSettings::setPasswordManagerType("bitwarden");
    check(PasswordManager::configuredProviderId() == "bitwarden", "Configured provider id did not switch back");
}

void testInjectedProvider()
{
    FakeRegistry registry;
    auto manager = registry.manager("bitwarden");
    const auto state = registry.stateFor("bitwarden");
    seedFakeState(state);

    check(manager->providerId() == "bitwarden" && manager->displayName() == "Bitwarden",
        "Injected provider identity not used");
    check(manager->statusInfo().status == VaultStatus::Unauthenticated && !manager->hasSession(),
        "Injected provider status not forwarded");

    VaultCredentials credentials;
    credentials.serverUrl = "https://vault.example.com";
    credentials.email = "fake@example.com";
    credentials.password = "fake-master";
    credentials.twoFactorMethod = "0";
    credentials.twoFactorCode = "111222";
    QString error;
    check(manager->loginWithCredentials(credentials, &error) && error.isEmpty(), "Login not forwarded", error);
    check(state->lastCredentials.serverUrl == credentials.serverUrl
            && state->lastCredentials.twoFactorMethod == "0" && state->lastCredentials.twoFactorCode == "111222",
        "Credentials were not passed through intact");
    check(manager->hasSession() && manager->statusInfo().userEmail == "fake@example.com",
        "Session not active after login");

    const QVector<VaultItem> items = manager->listItems(&error);
    check(items.size() == 1 && items.constFirst().providerId == "bitwarden", "listItems not forwarded", error);
    check(manager->getTotp("fake-1", &error) == "246810", "getTotp not forwarded", error);

    check(manager->lock(&error) && manager->statusInfo().status == VaultStatus::Locked, "lock not forwarded");
    check(!manager->unlockWithPassword("wrong", &error) && !error.isEmpty(), "Bad unlock accepted");
    check(manager->unlockWithPassword("fake-master", &error) && manager->hasSession(), "unlock not forwarded", error);

    manager->reloadSettings();
    manager->reloadSettings();
    check(state->reloadCount == 2, "reloadSettings not forwarded to the provider");

    AppSettings::setPasswordManagerType("bitwarden");
    check(manager->isConfiguredProvider(), "Matching configured provider not detected");
    AppSettings::setPasswordManagerType("protonpass");
    check(!manager->isConfiguredProvider(), "Provider switch in settings not detected");
    AppSettings::setPasswordManagerType("bitwarden");
    check(manager->providerId() == "bitwarden", "Settings change swapped the provider under a live manager");
}

void testAuthDescriptors()
{
    FakeRegistry registry;

    const auto bitwarden = registry.manager("bitwarden");
    const VaultAuthDescriptor bwLogin = bitwarden->authDescriptor(VaultAuthStage::Login);
    check(bwLogin.flow == VaultAuthFlow::CredentialLogin && !bwLogin.submitVerifiesOnly(),
        "Bitwarden login flow wrong");
    check(bwLogin.showsProviderSelector && bwLogin.showsServerSelector && bwLogin.showsEmail
            && bwLogin.showsPassword && bwLogin.showsTwoFactorMethod && bwLogin.showsTwoFactorCode
            && !bwLogin.showsAccount && !bwLogin.showsExternalLoginButton,
        "Bitwarden login fields wrong");
    check(!bwLogin.title.isEmpty() && !bwLogin.submitLabel.isEmpty() && !bwLogin.passwordLabel.isEmpty(),
        "Bitwarden login labels missing");

    const VaultAuthDescriptor bwUnlock = bitwarden->authDescriptor(VaultAuthStage::Unlock);
    check(bwUnlock.flow == VaultAuthFlow::PasswordUnlock && bwUnlock.showsPassword && bwUnlock.showsAccount
            && !bwUnlock.showsEmail && !bwUnlock.showsServerSelector && !bwUnlock.showsTwoFactorCode
            && !bwUnlock.showsProviderSelector && !bwUnlock.showsExternalLoginButton,
        "Bitwarden unlock descriptor wrong");

    const auto proton = registry.manager("protonpass");
    const VaultAuthDescriptor ppLogin = proton->authDescriptor(VaultAuthStage::Login);
    check(ppLogin.flow == VaultAuthFlow::ExternalLogin && ppLogin.submitVerifiesOnly(), "Proton login flow wrong");
    check(ppLogin.showsProviderSelector && ppLogin.showsExternalLoginButton && !ppLogin.showsPassword
            && !ppLogin.showsEmail && !ppLogin.showsServerSelector && !ppLogin.showsTwoFactorMethod
            && !ppLogin.showsTwoFactorCode && !ppLogin.showsAccount,
        "Proton login fields wrong");
    check(!ppLogin.externalLoginLabel.isEmpty() && !ppLogin.externalLoginStartedMessage.isEmpty(),
        "Proton external login labels missing");

    const VaultAuthDescriptor ppUnlock = proton->authDescriptor(VaultAuthStage::Unlock);
    check(ppUnlock.flow == VaultAuthFlow::ExternalLogin && ppUnlock.showsAccount && !ppUnlock.showsPassword
            && !ppUnlock.showsProviderSelector && ppUnlock.showsExternalLoginButton
            && ppUnlock.title != ppLogin.title,
        "Proton unlock descriptor wrong");

    for (const VaultActivity activity : {VaultActivity::Preparing, VaultActivity::LoadingItems, VaultActivity::Syncing,
             VaultActivity::LoggingIn, VaultActivity::Unlocking, VaultActivity::StatusUnavailable,
             VaultActivity::SessionRequired}) {
        check(bitwarden->activityText(activity).contains("Bitwarden"), "Bitwarden activity text missing name");
        check(proton->activityText(activity).contains("Proton Pass"), "Proton activity text missing name");
    }
}

void testLifecycle()
{
    {
        FakeRegistry registry;
        auto manager = registry.manager("bitwarden");
        QString error;
        check(manager->logoutProvider("bitwarden", &error) && registry.stateFor("bitwarden")->logoutCount == 1
                && registry.requested.isEmpty(),
            "Active provider logout should not build another adapter");
        check(manager->logoutProvider("protonpass", &error) && registry.stateFor("protonpass")->logoutCount == 1
                && registry.requested == QStringList{"protonpass"},
            "Inactive provider logout did not go through the factory");
    }

    {
        // The default factory knows only registered ids.
        PasswordManager manager(std::make_unique<FakeVaultProvider>(QStringLiteral("bitwarden")));
        QString error;
        check(!manager.logoutProvider("nope", &error), "Logout of an unregistered provider reported success");
    }

    {
        FakeRegistry registry;
        auto manager = registry.manager("protonpass");
        registry.stateFor("protonpass")->status = VaultStatus::Unlocked;
        registry.stateFor("bitwarden")->status = VaultStatus::Unlocked;
        manager->resetAllProviders();
        for (const QString id : {QStringLiteral("bitwarden"), QStringLiteral("protonpass")}) {
            const auto state = registry.stateFor(id);
            check(state->logoutCount == 1 && state->clearStoredSessionCount == 1
                    && state->status == VaultStatus::Unauthenticated,
                "resetAllProviders did not log out and wipe every provider", id);
        }
        check(registry.requested == QStringList{"bitwarden"}, "resetAllProviders rebuilt the active provider");
    }

    {
        FakeRegistry registry;
        auto manager = registry.manager("protonpass");
        AppSettings::setCredentialSessionStorageEnabled(true);
        manager->applySessionStoragePreference();
        check(registry.stateFor("protonpass")->clearStoredSessionCount == 0
                && registry.stateFor("bitwarden")->clearStoredSessionCount == 0 && registry.requested.isEmpty(),
            "Enabled session storage still wiped sessions");

        AppSettings::setCredentialSessionStorageEnabled(false);
        manager->applySessionStoragePreference();
        check(registry.stateFor("protonpass")->clearStoredSessionCount == 1
                && registry.stateFor("bitwarden")->clearStoredSessionCount == 1,
            "Disabled session storage did not wipe every stored session");
        check(registry.stateFor("bitwarden")->logoutCount == 0 && registry.stateFor("protonpass")->logoutCount == 0,
            "Session storage preference must not log anyone out");
    }

    {
        // Providers that keep no peekpass-side session are not rebuilt just to wipe nothing.
        FakeRegistry registry;
        auto manager = registry.manager("bitwarden");
        AppSettings::setCredentialSessionStorageEnabled(false);
        manager->applySessionStoragePreference();
        check(registry.stateFor("bitwarden")->clearStoredSessionCount == 1 && registry.requested.isEmpty(),
            "Session storage wipe built an adapter that stores nothing");
    }
}
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("peekpass-tests"));
    QCoreApplication::setApplicationName(QStringLiteral("vault-provider-contract-tests"));
    if (app.arguments().size() != 3) {
        qCritical("Expected the fake bw and fake pass-cli paths as arguments.");
        return 2;
    }
#ifdef Q_OS_WIN
    if (hasRealStoredCredentials()) {
        qCritical("Run provider contract tests in a Windows account without stored PeekPass credentials.");
        return 2;
    }
#endif

    QTemporaryDir directory;
    if (!directory.isValid())
        return 2;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    AppSettings::setCredentialSessionStorageEnabled(false);

    runAdapterContracts(QFileInfo(app.arguments().at(1)).absoluteFilePath(),
        QFileInfo(app.arguments().at(2)).absoluteFilePath(), directory.path());
    testRegistry();
    testInjectedProvider();
    testAuthDescriptors();
    testLifecycle();

    QSettings().clear();
    if (failures == 0)
        qInfo("All VaultProvider contract tests passed.");
    return failures == 0 ? 0 : 1;
}
