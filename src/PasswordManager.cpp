#include "PasswordManager.h"

#include "AppSettings.h"
#include "BwClient.h"
#include "I18n.h"
#include "ProtonPassClient.h"

namespace
{
const QString BitwardenId = QStringLiteral("bitwarden");
const QString ProtonPassId = QStringLiteral("protonpass");

// Strings moved out of QuickWindow/SettingsDialog keep their original translation contexts
// so the existing catalog entries still apply.
QString quickText(const char* korean, const char* english)
{
    return I18n::translate("QuickWindow", english, korean);
}

QString settingsText(const char* english, const char* korean)
{
    return I18n::translate("SettingsDialog", english, korean);
}

VaultProviderInfo bitwardenInfo()
{
    VaultProviderInfo info;
    info.id = BitwardenId;
    info.displayName = QStringLiteral("Bitwarden");
    info.usesPeekPassSessionStorage = true;
    info.logoutActionLabel = settingsText("Log out of Bitwarden...", "Bitwarden 로그아웃...");
    info.logoutActionToolTip = settingsText("Run bw logout and remove the stored peekpass session.",
        "bw logout을 실행하고 저장된 peekpass 세션을 제거합니다.");
    info.logoutConfirmTitle = settingsText("Log out of Bitwarden", "Bitwarden 로그아웃");
    info.logoutConfirmMessage = settingsText(
        "This will run bw logout, clear cached vault data, and remove the stored peekpass session. Continue?",
        "bw logout을 실행하고, 캐시된 보관함 데이터를 비우고, 저장된 peekpass 세션을 제거합니다. 계속할까요?");
    info.logoutFailureTitle = quickText("Bitwarden 로그아웃", "Bitwarden Logout");
    return info;
}

VaultProviderInfo protonPassInfo()
{
    VaultProviderInfo info;
    info.id = ProtonPassId;
    info.displayName = QStringLiteral("Proton Pass");
    info.usesPeekPassSessionStorage = false;
    info.sessionStorageNote = settingsText("Proton Pass CLI manages its own session.", "Proton Pass CLI가 자체 세션을 관리합니다.");
    info.logoutActionLabel = settingsText("Log out of Proton Pass...", "Proton Pass 로그아웃...");
    info.logoutActionToolTip = settingsText("Run pass-cli logout and clear cached vault data.",
        "pass-cli logout을 실행하고 캐시된 보관함 데이터를 비웁니다.");
    info.logoutConfirmTitle = QStringLiteral("Proton Pass");
    info.logoutConfirmMessage = settingsText("This will run pass-cli logout and clear cached vault data. Continue?",
        "pass-cli logout을 실행하고 캐시된 보관함 데이터를 비웁니다. 계속할까요?");
    info.logoutFailureTitle = QStringLiteral("Proton Pass");
    return info;
}

VaultAuthDescriptor bitwardenAuth(VaultAuthStage stage)
{
    VaultAuthDescriptor descriptor;
    descriptor.passwordLabel = quickText("마스터 비밀번호", "Master password");
    descriptor.showsPassword = true;
    if (stage == VaultAuthStage::Unlock) {
        descriptor.flow = VaultAuthFlow::PasswordUnlock;
        descriptor.title = quickText("Bitwarden 잠금 해제", "Unlock Bitwarden");
        descriptor.note = quickText("마스터 비밀번호를 입력하면 이 창에서 바로 검색을 시작할 수 있습니다.",
            "Enter your master password to start searching in this window.");
        descriptor.submitLabel = quickText("잠금 해제", "Unlock");
        descriptor.showsAccount = true;
        return descriptor;
    }

    descriptor.flow = VaultAuthFlow::CredentialLogin;
    descriptor.title = quickText("Bitwarden 로그인", "Bitwarden Login");
    descriptor.note = quickText("처음 사용하는 경우 Bitwarden CLI 계정 로그인이 먼저 필요합니다.",
        "First use requires logging in to your Bitwarden CLI account.");
    descriptor.submitLabel = quickText("로그인", "Log in");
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
    descriptor.passwordLabel = quickText("비밀번호", "Password");
    descriptor.submitLabel = quickText("연결 확인", "Check connection");
    descriptor.externalLoginLabel = quickText("브라우저 로그인", "Browser sign-in");
    descriptor.externalLoginStartedMessage = quickText(
        "열린 CLI 창의 링크로 브라우저 로그인을 마친 뒤 연결 확인을 누르세요.",
        "Complete browser sign-in using the link in the CLI window, then check the connection.");
    descriptor.showsExternalLoginButton = true;
    if (stage == VaultAuthStage::Unlock) {
        descriptor.title = quickText("Proton Pass 잠금 해제", "Unlock Proton Pass");
        descriptor.note = quickText(
            "Proton Pass CLI 세션이 잠겨 있습니다. CLI에서 잠금을 해제하거나 브라우저 로그인을 다시 수행한 뒤 연결 확인을 누르세요.",
            "The Proton Pass CLI session is locked. Unlock it in the CLI or sign in again, then check the connection.");
        descriptor.showsAccount = true;
        return descriptor;
    }

    descriptor.title = quickText("Proton Pass 로그인", "Proton Pass Login");
    descriptor.note = quickText(
        "브라우저 로그인을 누르면 CLI 창이 열립니다. 표시된 링크로 로그인을 마친 뒤 연결 확인을 누르세요. 이미 로그인되어 있다면 연결 확인만 누르면 됩니다. 잠긴 세션은 CLI에서 잠금 해제하세요.",
        "Browser sign-in opens a CLI window. Follow its link, finish signing in, then check the connection. Already signed in? Just check the connection. Unlock locked sessions in the CLI.");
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
            return quickText("Proton Pass 준비 중...", "Preparing Proton Pass...");
        if (bitwarden)
            return quickText("Bitwarden 준비 중...", "Preparing Bitwarden...");
        return quickText("%1 준비 중...", "Preparing %1...").arg(displayName());
    case VaultActivity::LoadingItems:
        if (proton)
            return quickText("Proton Pass 항목 불러오는 중...", "Loading Proton Pass items...");
        if (bitwarden)
            return quickText("Bitwarden 항목 불러오는 중...", "Loading Bitwarden items...");
        return quickText("%1 항목 불러오는 중...", "Loading %1 items...").arg(displayName());
    case VaultActivity::Syncing:
        if (proton)
            return quickText("Proton Pass 동기화 중...", "Syncing Proton Pass...");
        if (bitwarden)
            return quickText("Bitwarden 동기화 중...", "Syncing Bitwarden...");
        return quickText("%1 동기화 중...", "Syncing %1...").arg(displayName());
    case VaultActivity::LoggingIn:
        return quickText("%1 로그인 중...", "Logging in to %1...").arg(displayName());
    case VaultActivity::Unlocking:
        return quickText("%1 잠금 해제 중...", "Unlocking %1...").arg(displayName());
    case VaultActivity::StatusUnavailable:
        if (proton)
            return quickText("Proton Pass 상태를 확인하지 못했습니다.", "Could not check Proton Pass status.");
        if (bitwarden)
            return quickText("Bitwarden 상태를 확인하지 못했습니다.", "Could not check Bitwarden status.");
        return quickText("%1 상태를 확인하지 못했습니다.", "Could not check %1 status.").arg(displayName());
    case VaultActivity::SessionRequired:
        if (proton)
            return quickText("Proton Pass 로그인이 먼저 필요합니다.", "Sign in to Proton Pass first.");
        if (bitwarden)
            return quickText("Bitwarden 잠금 해제가 먼저 필요합니다.", "Unlock Bitwarden first.");
        return quickText("%1 인증이 먼저 필요합니다.", "Authenticate %1 first.").arg(displayName());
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
