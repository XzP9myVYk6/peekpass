#pragma once

#include "VaultTypes.h"

#include <QString>
#include <QVector>

// Canonical authentication state of a Vault Provider, shared by every adapter and the UI.
enum class VaultStatus
{
    Unknown,
    Unauthenticated,
    Locked,
    Unlocked
};

struct VaultStatusInfo
{
    VaultStatus status = VaultStatus::Unknown;
    QString userEmail;
    // Empty when the provider has no user-selectable server.
    QString serverUrl;
};

// Input for a credential-login Auth Flow. Providers ignore fields their flow does not show.
struct VaultCredentials
{
    QString serverUrl;
    QString email;
    QString password;
    QString twoFactorMethod;
    QString twoFactorCode;
};

// Synchronous seam over one password-manager backend. Calls may block on a CLI process,
// so callers run them off the UI thread. Every adapter must be safe to call from one
// worker thread at a time while the UI thread reads hasSession()/program().
class VaultProvider
{
public:
    virtual ~VaultProvider() = default;

    // Stable registry identity ("bitwarden", "protonpass"); matches VaultItem::providerId.
    virtual QString providerId() const = 0;

    virtual bool hasSession() const = 0;
    virtual QString program() const = 0;
    virtual void reloadSettings() = 0;
    // Forgets the in-process session (and any persisted copy of it).
    virtual void clearSession() = 0;
    // Wipes session data persisted outside the process (e.g. Windows Credential Manager)
    // without touching the CLI's own login state. No-op for providers that persist nothing.
    virtual void clearStoredSession() = 0;

    virtual bool isAvailable(QString* errorMessage = nullptr) const = 0;
    virtual VaultStatusInfo statusInfo(QString* errorMessage = nullptr) = 0;
    // Starts a browser/external sign-in. Returns false with an explanation when unsupported.
    virtual bool startExternalLogin(QString* errorMessage = nullptr) const = 0;
    virtual bool loginWithCredentials(const VaultCredentials& credentials, QString* errorMessage = nullptr) = 0;
    virtual bool unlockWithPassword(const QString& password, QString* errorMessage = nullptr) = 0;
    virtual bool lock(QString* errorMessage = nullptr) = 0;
    virtual bool logout(QString* errorMessage = nullptr) = 0;
    virtual bool sync(QString* errorMessage = nullptr) const = 0;

    // Active (non-trashed) items only, each with providerId set explicitly.
    virtual QVector<VaultItem> listItems(QString* errorMessage = nullptr) const = 0;
    virtual QString getPassword(const QString& itemId, QString* errorMessage = nullptr) const = 0;
    virtual QString getUsername(const QString& itemId, QString* errorMessage = nullptr) const = 0;
    virtual QString getTotp(const QString& itemId, QString* errorMessage = nullptr) const = 0;
    virtual VaultItem getItem(const QString& itemId, QString* errorMessage = nullptr) const = 0;
};
