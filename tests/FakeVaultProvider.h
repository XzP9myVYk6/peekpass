#pragma once

#include "VaultProvider.h"

#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QStringList>

#include <memory>

// Observable, mutable state behind a FakeVaultProvider. Shared so tests can inspect it
// after the provider has been moved into a PasswordManager (or VaultSession).
struct FakeVaultState
{
    mutable QMutex mutex;

    // Behaviour.
    bool available = true;
    QString unavailableError = QStringLiteral("fake provider unavailable");
    VaultStatus status = VaultStatus::Unauthenticated;
    QString userEmail = QStringLiteral("fake@example.com");
    QString serverUrl;
    QString expectedEmail = QStringLiteral("fake@example.com");
    QString expectedPassword = QStringLiteral("fake-master");
    bool externalLoginSupported = false;
    QString syncError;
    QString listError;
    // Every item, including trashed ones (non-empty deletedDate).
    QVector<VaultItem> items;
    QHash<QString, QString> totpCodes;

    // Recorded interactions.
    int statusCount = 0;
    int listCount = 0;
    int totpCount = 0;
    int reloadCount = 0;
    int clearSessionCount = 0;
    int clearStoredSessionCount = 0;
    int externalLoginCount = 0;
    int loginCount = 0;
    int unlockCount = 0;
    int lockCount = 0;
    int logoutCount = 0;
    int syncCount = 0;
    VaultCredentials lastCredentials;
};

// In-memory VaultProvider honoring the shared provider contract (see VaultProviderContractTests).
class FakeVaultProvider final : public VaultProvider
{
public:
    explicit FakeVaultProvider(QString providerId = QStringLiteral("fake"),
        std::shared_ptr<FakeVaultState> state = std::make_shared<FakeVaultState>())
        : m_providerId(std::move(providerId))
        , m_state(std::move(state))
    {
    }

    std::shared_ptr<FakeVaultState> state() const { return m_state; }

    QString providerId() const override { return m_providerId; }

    bool hasSession() const override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        return m_state->status == VaultStatus::Unlocked;
    }

    QString program() const override { return QStringLiteral("fake-vault"); }

    void reloadSettings() override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->reloadCount;
    }

    void clearSession() override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->clearSessionCount;
        if (m_state->status == VaultStatus::Unlocked)
            m_state->status = VaultStatus::Locked;
    }

    void clearStoredSession() override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->clearStoredSessionCount;
    }

    bool isAvailable(QString* errorMessage = nullptr) const override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        setError(errorMessage, m_state->available ? QString() : m_state->unavailableError);
        return m_state->available;
    }

    VaultStatusInfo statusInfo(QString* errorMessage = nullptr) override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        setError(errorMessage, {});
        ++m_state->statusCount;
        VaultStatusInfo info;
        info.status = m_state->status;
        if (m_state->status != VaultStatus::Unauthenticated) {
            info.userEmail = m_state->userEmail;
            info.serverUrl = m_state->serverUrl;
        }
        return info;
    }

    bool startExternalLogin(QString* errorMessage = nullptr) const override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->externalLoginCount;
        if (!m_state->externalLoginSupported) {
            setError(errorMessage, QStringLiteral("external login is not supported"));
            return false;
        }
        m_state->status = VaultStatus::Unlocked;
        setError(errorMessage, {});
        return true;
    }

    bool loginWithCredentials(const VaultCredentials& credentials, QString* errorMessage = nullptr) override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->loginCount;
        m_state->lastCredentials = credentials;
        if (credentials.email.trimmed() != m_state->expectedEmail || credentials.password != m_state->expectedPassword) {
            setError(errorMessage, QStringLiteral("invalid credentials"));
            return false;
        }
        m_state->status = VaultStatus::Unlocked;
        m_state->userEmail = credentials.email.trimmed();
        m_state->serverUrl = credentials.serverUrl;
        setError(errorMessage, {});
        return true;
    }

    bool unlockWithPassword(const QString& password, QString* errorMessage = nullptr) override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->unlockCount;
        if (m_state->status == VaultStatus::Unauthenticated) {
            setError(errorMessage, QStringLiteral("not logged in"));
            return false;
        }
        if (password != m_state->expectedPassword) {
            setError(errorMessage, QStringLiteral("invalid master password"));
            return false;
        }
        m_state->status = VaultStatus::Unlocked;
        setError(errorMessage, {});
        return true;
    }

    bool lock(QString* errorMessage = nullptr) override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->lockCount;
        if (m_state->status == VaultStatus::Unlocked)
            m_state->status = VaultStatus::Locked;
        setError(errorMessage, {});
        return true;
    }

    bool logout(QString* errorMessage = nullptr) override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->logoutCount;
        m_state->status = VaultStatus::Unauthenticated;
        setError(errorMessage, {});
        return true;
    }

    bool sync(QString* errorMessage = nullptr) const override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->syncCount;
        if (!requireUnlocked(errorMessage))
            return false;
        setError(errorMessage, m_state->syncError);
        return m_state->syncError.isEmpty();
    }

    QVector<VaultItem> listItems(QString* errorMessage = nullptr) const override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        ++m_state->listCount;
        QVector<VaultItem> result;
        if (!requireUnlocked(errorMessage))
            return result;
        if (!m_state->listError.isEmpty()) {
            setError(errorMessage, m_state->listError);
            return result;
        }
        for (const VaultItem& item : m_state->items) {
            if (!item.deletedDate.isEmpty())
                continue;
            VaultItem copy = item;
            copy.providerId = m_providerId;
            result.push_back(copy);
        }
        setError(errorMessage, {});
        return result;
    }

    QString getPassword(const QString& itemId, QString* errorMessage = nullptr) const override
    {
        return getItem(itemId, errorMessage).password;
    }

    QString getUsername(const QString& itemId, QString* errorMessage = nullptr) const override
    {
        return getItem(itemId, errorMessage).username;
    }

    QString getTotp(const QString& itemId, QString* errorMessage = nullptr) const override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        if (!requireUnlocked(errorMessage))
            return {};
        ++m_state->totpCount;
        const auto code = m_state->totpCodes.constFind(itemId);
        if (code == m_state->totpCodes.constEnd()) {
            setError(errorMessage, QStringLiteral("item has no TOTP"));
            return {};
        }
        setError(errorMessage, {});
        return code.value();
    }

    VaultItem getItem(const QString& itemId, QString* errorMessage = nullptr) const override
    {
        QMutexLocker<QMutex> locker(&m_state->mutex);
        if (!requireUnlocked(errorMessage))
            return {};
        for (const VaultItem& item : m_state->items) {
            if (item.id == itemId && item.deletedDate.isEmpty()) {
                VaultItem copy = item;
                copy.providerId = m_providerId;
                setError(errorMessage, {});
                return copy;
            }
        }
        setError(errorMessage, QStringLiteral("item not found: %1").arg(itemId));
        return {};
    }

private:
    static void setError(QString* errorMessage, const QString& message)
    {
        if (errorMessage)
            *errorMessage = message;
    }

    // Caller holds m_state->mutex.
    bool requireUnlocked(QString* errorMessage) const
    {
        if (m_state->status == VaultStatus::Unlocked)
            return true;
        setError(errorMessage, QStringLiteral("vault is locked"));
        return false;
    }

    QString m_providerId;
    std::shared_ptr<FakeVaultState> m_state;
};
