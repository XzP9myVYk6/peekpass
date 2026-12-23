#include "PasswordManager.h"

#include "AppSettings.h"
#include "BwClient.h"
#include "ProtonPassClient.h"

#include <QCoreApplication>

namespace
{
const QString BitwardenId = QStringLiteral("bitwarden");
const QString ProtonPassId = QStringLiteral("protonpass");

// Strings moved out of QuickWindow/SettingsDialog keep their original translation contexts
// so the existing catalog entries still apply.
VaultProviderInfo bitwardenInfo()
{
    VaultProviderInfo info;
    info.id = BitwardenId;
    info.displayName = QStringLiteral("Bitwarden");
    info.cliInstallUrl = QStringLiteral("https://bitwarden.com/help/cli/#download-and-install");
    info.usesPeekPassSessionStorage = true;
    info.logoutActionLabel = QCoreApplication::translate("SettingsDialog", "Log out of Bitwarden...");
    info.logoutActionToolTip = QCoreApplication::translate("SettingsDialog", "Run bw logout and remove the stored peekpass session.");
    info.logoutConfirmTitle = QCoreApplication::translate("SettingsDialog", "Log out of Bitwarden");
    info.logoutConfirmMessage = QCoreApplication::translate("SettingsDialog", "This will run bw logout, clear cached vault data, and remove the stored peekpass session. Continue?");
    info.logoutFailureTitle = QCoreApplication::translate("QuickWindow", "Bitwarden Logout");
    return info;
}

VaultProviderInfo protonPassInfo()
{
    VaultProviderInfo info;
    info.id = ProtonPassId;
    info.displayName = QStringLiteral("Proton Pass");
    info.cliInstallUrl = QStringLiteral("https://protonpass.github.io/pass-cli/get-started/installation/");
    info.usesPeekPassSessionStorage = false;
    info.sessionStorageNote = QCoreApplication::translate("SettingsDialog", "Proton Pass CLI manages its own session.");
    info.logoutActionLabel = QCoreApplication::translate("SettingsDialog", "Log out of Proton Pass...");
    info.logoutActionToolTip = QCoreApplication::translate("SettingsDialog", "Run pass-cli logout and clear cached vault data.");
    info.logoutConfirmTitle = QStringLiteral("Proton Pass");
    info.logoutConfirmMessage = QCoreApplication::translate("SettingsDialog", "This will run pass-cli logout and clear cached vault data. Continue?");
    info.logoutFailureTitle = QStringLiteral("Proton Pass");
    return info;
}

VaultAuthDescriptor bitwardenAuth(VaultAuthStage stage)
{
    VaultAuthDescriptor descriptor;
    descriptor.passwordLabel = QCoreApplication::translate("QuickWindow", "Master password");
    descriptor.showsPassword = true;
    if (stage == VaultAuthStage::Unlock) {
        descriptor.flow = VaultAuthFlow::PasswordUnlock;
        descriptor.title = QCoreApplication::translate("QuickWindow", "Unlock Bitwarden");
        descriptor.note = QCoreApplication::translate("QuickWindow", "Enter your master password to start searching in this window.");
        descriptor.submitLabel = QCoreApplication::translate("QuickWindow", "Unlock");
        descriptor.showsAccount = true;
        return descriptor;
    }

    descriptor.flow = VaultAuthFlow::CredentialLogin;
    descriptor.title = QCoreApplication::translate("QuickWindow", "Bitwarden Login");
    descriptor.note = QCoreApplication::translate("QuickWindow", "First use requires logging in to your Bitwarden CLI account.");
    descriptor.submitLabel = QCoreApplication::translate("QuickWindow", "Log in");
    descriptor.showsProviderSelector = true;
    descriptor.showsServerSelector = true;
    descriptor.showsEmail = true;
    descriptor.showsTwoFactorMethod = true;
    descriptor.showsTwoFactorCode = true;
    return descriptor;
}

VaultAuthDescriptor protonPassAuth(VaultAuthStage stage)
{
    VaultAuthDescriptor descriptor;
    descriptor.flow = VaultAuthFlow::ExternalLogin;
    descriptor.passwordLabel = QCoreApplication::translate("QuickWindow", "Password");
    descriptor.submitLabel = QCoreApplication::translate("QuickWindow", "Check connection");
    descriptor.externalLoginLabel = QCoreApplication::translate("QuickWindow", "Browser sign-in");
    descriptor.externalLoginStartedMessage = QCoreApplication::translate("QuickWindow", "Complete browser sign-in using the link in the CLI window, then check the connection.");
    descriptor.showsExternalLoginButton = true;
    if (stage == VaultAuthStage::Unlock) {
        descriptor.title = QCoreApplication::translate("QuickWindow", "Unlock Proton Pass");
        descriptor.note = QCoreApplication::translate("QuickWindow", "The Proton Pass CLI session is locked. Unlock it in the CLI or sign in again, then check the connection.");
        descriptor.showsAccount = true;
        return descriptor;
    }

    descriptor.title = QCoreApplication::translate("QuickWindow", "Proton Pass Login");
    descriptor.note = QCoreApplication::translate("QuickWindow", "Browser sign-in opens a CLI window. Follow its link, finish signing in, then check the connection. Already signed in? Just check the connection. Unlock locked sessions in the CLI.");
    descriptor.showsProviderSelector = true;
    return descriptor;
}
}

PasswordManager::PasswordManager()
    : PasswordManager(configuredProviderId())
{
}

PasswordManager::PasswordManager(const QString& providerId)
    : PasswordManager(createProvider(providerId))
{
}

PasswordManager::PasswordManager(std::unique_ptr<VaultProvider> provider, ProviderFactory factory)
    : m_provider(std::move(provider))
    , m_factory(factory ? std::move(factory) : ProviderFactory(&PasswordManager::createProvider))
{
    if (!m_provider)
        m_provider = createProvider(BitwardenId);
}

PasswordManager::~PasswordManager() = default;

QVector<VaultProviderInfo> PasswordManager::providers()
{
    return {bitwardenInfo(), protonPassInfo()};
}

VaultProviderInfo PasswordManager::providerInfo(const QString& providerId)
{
    for (const VaultProviderInfo& info : providers()) {
        if (info.id == providerId)
            return info;
    }

    VaultProviderInfo unknown;
    unknown.id = providerId;
    unknown.displayName = providerId;
    return unknown;
}

QString PasswordManager::configuredProviderId()
{
    return AppSettings::passwordManagerType() == ProtonPassId ? ProtonPassId : BitwardenId;
}

std::unique_ptr<VaultProvider> PasswordManager::createProvider(const QString& providerId)
{
    if (providerId == ProtonPassId)
        return std::make_unique<ProtonPassClient>();
    if (providerId == BitwardenId)
        return std::make_unique<BwClient>();
    return nullptr;
}

QString PasswordManager::providerId() const
{
    return m_provider->providerId();
}

QString PasswordManager::displayName() const
{
    return info().displayName;
}

VaultProviderInfo PasswordManager::info() const
{
    return providerInfo(providerId());
}

bool PasswordManager::isConfiguredProvider() const
{
    return providerId() == configuredProviderId();
}

VaultAuthDescriptor PasswordManager::authDescriptor(VaultAuthStage stage) const
{
    if (stage == VaultAuthStage::CliSetup) {
        VaultAuthDescriptor descriptor;
        descriptor.title = QCoreApplication::translate("QuickWindow", "Set up %1 CLI").arg(displayName());
        descriptor.note = QCoreApplication::translate("QuickWindow", "PeekPass could not find or run the CLI. Install it or set its path, then check again.");
        descriptor.submitLabel = QCoreApplication::translate("QuickWindow", "Check again");
        descriptor.showsProviderSelector = true;
        return descriptor;
    }

    const QString id = providerId();
    if (id == ProtonPassId)
        return protonPassAuth(stage);
    if (id == BitwardenId)
        return bitwardenAuth(stage);

    // Unregistered providers (tests, future adapters) get the credential shape with neutral titles.
    VaultAuthDescriptor descriptor = bitwardenAuth(stage);
    descriptor.title = displayName();
    descriptor.note.clear();
    return descriptor;
}

QString PasswordManager::activityText(VaultActivity activity) const
{
    const QString id = providerId();
    const bool proton = id == ProtonPassId;
    const bool bitwarden = id == BitwardenId;
    switch (activity) {
    case VaultActivity::Preparing:
        if (proton)
            return QCoreApplication::translate("QuickWindow", "Preparing Proton Pass...");
        if (bitwarden)
            return QCoreApplication::translate("QuickWindow", "Preparing Bitwarden...");
        return QCoreApplication::translate("QuickWindow", "Preparing %1...").arg(displayName());
    case VaultActivity::LoadingItems:
        if (proton)
            return QCoreApplication::translate("QuickWindow", "Loading Proton Pass items...");
        if (bitwarden)
            return QCoreApplication::translate("QuickWindow", "Loading Bitwarden items...");
        return QCoreApplication::translate("QuickWindow", "Loading %1 items...").arg(displayName());
    case VaultActivity::Syncing:
        if (proton)
            return QCoreApplication::translate("QuickWindow", "Syncing Proton Pass...");
        if (bitwarden)
            return QCoreApplication::translate("QuickWindow", "Syncing Bitwarden...");
        return QCoreApplication::translate("QuickWindow", "Syncing %1...").arg(displayName());
    case VaultActivity::LoggingIn:
        return QCoreApplication::translate("QuickWindow", "Logging in to %1...").arg(displayName());
    case VaultActivity::Unlocking:
        return QCoreApplication::translate("QuickWindow", "Unlocking %1...").arg(displayName());
    case VaultActivity::StatusUnavailable:
        if (proton)
            return QCoreApplication::translate("QuickWindow", "Could not check Proton Pass status.");
        if (bitwarden)
            return QCoreApplication::translate("QuickWindow", "Could not check Bitwarden status.");
        return QCoreApplication::translate("QuickWindow", "Could not check %1 status.").arg(displayName());
    case VaultActivity::SessionRequired:
        if (proton)
            return QCoreApplication::translate("QuickWindow", "Sign in to Proton Pass first.");
        if (bitwarden)
            return QCoreApplication::translate("QuickWindow", "Unlock Bitwarden first.");
        return QCoreApplication::translate("QuickWindow", "Authenticate %1 first.").arg(displayName());
    }
    return {};
}

bool PasswordManager::hasSession() const
{
    return m_provider->hasSession();
}

QString PasswordManager::program() const
{
    return m_provider->program();
}

void PasswordManager::reloadSettings()
{
    m_provider->reloadSettings();
}

void PasswordManager::clearSession()
{
    m_provider->clearSession();
}

bool PasswordManager::isAvailable(QString* errorMessage) const
{
    return m_provider->isAvailable(errorMessage);
}

VaultStatusInfo PasswordManager::statusInfo(QString* errorMessage) const
{
    return m_provider->statusInfo(errorMessage);
}

bool PasswordManager::startExternalLogin(QString* errorMessage) const
{
    return m_provider->startExternalLogin(errorMessage);
}

bool PasswordManager::loginWithCredentials(const VaultCredentials& credentials, QString* errorMessage)
{
    return m_provider->loginWithCredentials(credentials, errorMessage);
}

bool PasswordManager::unlockWithPassword(const QString& password, QString* errorMessage)
{
    return m_provider->unlockWithPassword(password, errorMessage);
}

bool PasswordManager::lock(QString* errorMessage)
{
    return m_provider->lock(errorMessage);
}

bool PasswordManager::logout(QString* errorMessage)
{
    return m_provider->logout(errorMessage);
}

bool PasswordManager::sync(QString* errorMessage) const
{
    return m_provider->sync(errorMessage);
}

QVector<VaultItem> PasswordManager::listItems(QString* errorMessage) const
{
    return m_provider->listItems(errorMessage);
}

QString PasswordManager::getPassword(const QString& itemId, QString* errorMessage) const
{
    return m_provider->getPassword(itemId, errorMessage);
}

QString PasswordManager::getUsername(const QString& itemId, QString* errorMessage) const
{
    return m_provider->getUsername(itemId, errorMessage);
}

QString PasswordManager::getTotp(const QString& itemId, QString* errorMessage) const
{
    return m_provider->getTotp(itemId, errorMessage);
}

VaultItem PasswordManager::getItem(const QString& itemId, QString* errorMessage) const
{
    return m_provider->getItem(itemId, errorMessage);
}

bool PasswordManager::logoutProvider(const QString& providerId, QString* errorMessage)
{
    if (providerId == this->providerId())
        return m_provider->logout(errorMessage);

    const std::unique_ptr<VaultProvider> other = createOther(providerId);
    if (!other) {
        if (errorMessage)
            errorMessage->clear();
        return false;
    }
    return other->logout(errorMessage);
}

void PasswordManager::resetAllProviders()
{
    QString ignoredError;
    m_provider->logout(&ignoredError);
    m_provider->clearStoredSession();

    for (const VaultProviderInfo& info : providers()) {
        if (info.id == providerId())
            continue;
        if (const std::unique_ptr<VaultProvider> other = createOther(info.id)) {
            other->logout(&ignoredError);
            other->clearStoredSession();
        }
    }
}

void PasswordManager::applySessionStoragePreference()
{
    if (AppSettings::credentialSessionStorageEnabled())
        return;

    m_provider->clearStoredSession();
    for (const VaultProviderInfo& info : providers()) {
        if (info.id == providerId() || !info.usesPeekPassSessionStorage)
            continue;
        if (const std::unique_ptr<VaultProvider> other = createOther(info.id))
            other->clearStoredSession();
    }
}

std::unique_ptr<VaultProvider> PasswordManager::createOther(const QString& providerId) const
{
    return m_factory ? m_factory(providerId) : nullptr;
}
