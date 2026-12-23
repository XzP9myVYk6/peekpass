#pragma once

#include "VaultProvider.h"

#include <functional>
#include <memory>

// Registry metadata for one Vault Provider, localized at call time.
struct VaultProviderInfo
{
    QString id;
    QString displayName;
    QString cliInstallUrl;
    // Whether peekpass's "store session in Windows Credential Manager" preference applies.
    bool usesPeekPassSessionStorage = true;
    // Tooltip explaining why session storage does not apply (empty when it does).
    QString sessionStorageNote;
    QString logoutActionLabel;
    QString logoutActionToolTip;
    QString logoutConfirmTitle;
    QString logoutConfirmMessage;
    QString logoutFailureTitle;
};

// The user-facing authentication shape required by a Vault Provider.
enum class VaultAuthFlow
{
    CredentialLogin,
    ExternalLogin,
    PasswordUnlock
};

// What the current connection state asks the user to do.
enum class VaultAuthStage
{
    Login,
    Unlock,
    CliSetup
};

// Data describing how the auth panel must render for one provider and stage.
struct VaultAuthDescriptor
{
    VaultAuthFlow flow = VaultAuthFlow::CredentialLogin;
    QString title;
    QString note;
    QString submitLabel;
    QString passwordLabel;
    QString externalLoginLabel;
    QString externalLoginStartedMessage;
    bool showsProviderSelector = false;
    bool showsAccount = false;
    bool showsServerSelector = false;
    bool showsEmail = false;
    bool showsPassword = false;
    bool showsTwoFactorMethod = false;
    bool showsTwoFactorCode = false;
    bool showsExternalLoginButton = false;

    // Submitting only re-checks the provider status (no credentials are sent).
    bool submitVerifiesOnly() const { return flow == VaultAuthFlow::ExternalLogin; }
};

// Busy/status descriptions the UI shows while driving the active provider.
enum class VaultActivity
{
    Preparing,
    LoadingItems,
    Syncing,
    LoggingIn,
    Unlocking,
    StatusUnavailable,
    SessionRequired
};

// Owns the active Vault Provider plus the provider registry, identity metadata,
// Auth Flow descriptors, and cross-provider lifecycle (logout/reset/session storage).
// The active provider is fixed for the lifetime of a PasswordManager; switching
// providers means constructing a new one (in-flight workers keep the old one alive).
class PasswordManager
{
public:
    using ProviderFactory = std::function<std::unique_ptr<VaultProvider>(const QString& providerId)>;

    // Active provider chosen from AppSettings.
    PasswordManager();
    explicit PasswordManager(const QString& providerId);
    // Dependency injection: `factory` creates the other registered providers for lifecycle
    // operations (defaults to the real adapters).
    explicit PasswordManager(std::unique_ptr<VaultProvider> provider, ProviderFactory factory = {});
    ~PasswordManager();

    PasswordManager(const PasswordManager&) = delete;
    PasswordManager& operator=(const PasswordManager&) = delete;

    // Registry.
    static QVector<VaultProviderInfo> providers();
    static VaultProviderInfo providerInfo(const QString& providerId);
    static QString configuredProviderId();
    static std::unique_ptr<VaultProvider> createProvider(const QString& providerId);

    // Identity & presentation of the active provider.
    QString providerId() const;
    QString displayName() const;
    VaultProviderInfo info() const;
    bool isConfiguredProvider() const;
    VaultAuthDescriptor authDescriptor(VaultAuthStage stage) const;
    QString activityText(VaultActivity activity) const;

    // Active provider operations.
    bool hasSession() const;
    QString program() const;
    void reloadSettings();
    void clearSession();

    bool isAvailable(QString* errorMessage = nullptr) const;
    VaultStatusInfo statusInfo(QString* errorMessage = nullptr) const;
    bool startExternalLogin(QString* errorMessage = nullptr) const;
    bool loginWithCredentials(const VaultCredentials& credentials, QString* errorMessage = nullptr);
    bool unlockWithPassword(const QString& password, QString* errorMessage = nullptr);
    bool lock(QString* errorMessage = nullptr);
    bool logout(QString* errorMessage = nullptr);
    bool sync(QString* errorMessage = nullptr) const;

    QVector<VaultItem> listItems(QString* errorMessage = nullptr) const;
    QString getPassword(const QString& itemId, QString* errorMessage = nullptr) const;
    QString getUsername(const QString& itemId, QString* errorMessage = nullptr) const;
    QString getTotp(const QString& itemId, QString* errorMessage = nullptr) const;
    VaultItem getItem(const QString& itemId, QString* errorMessage = nullptr) const;

    // Cross-provider lifecycle.
    // Logs out `providerId`: the active provider directly, any other registered one via the factory.
    bool logoutProvider(const QString& providerId, QString* errorMessage = nullptr);
    // Logs out every registered provider and wipes every stored session. Blocking.
    void resetAllProviders();
    // Wipes stored sessions of every registered provider when session storage is disabled.
    void applySessionStoragePreference();

private:
    std::unique_ptr<VaultProvider> createOther(const QString& providerId) const;

    std::unique_ptr<VaultProvider> m_provider;
    ProviderFactory m_factory;
};
