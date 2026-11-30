#pragma once

#include "CliRunner.h"
#include "VaultProvider.h"

#include <QByteArray>
#include <QJsonObject>
#include <QMutex>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QVector>

class ProtonPassClient final : public VaultProvider
{
public:
    ProtonPassClient();

    QString providerId() const override;
    bool hasSession() const override;
    QString program() const override;
    void reloadSettings() override;
    void clearSession() override;
    // pass-cli owns its session storage; peekpass persists nothing for Proton Pass.
    void clearStoredSession() override;

    bool isAvailable(QString* errorMessage = nullptr) const override;
    VaultStatusInfo statusInfo(QString* errorMessage = nullptr) override;
    bool startExternalLogin(QString* errorMessage = nullptr) const override;
    // Proton Pass signs in through the browser; this only verifies the resulting CLI session.
    bool loginWithCredentials(const VaultCredentials& credentials, QString* errorMessage = nullptr) override;
    bool unlockWithPassword(const QString& password, QString* errorMessage = nullptr) override;
    bool lock(QString* errorMessage = nullptr) override;
    bool logout(QString* errorMessage = nullptr) override;
    bool sync(QString* errorMessage = nullptr) const override;

    QVector<VaultItem> listItems(QString* errorMessage = nullptr) const override;
    QString getPassword(const QString& itemId, QString* errorMessage = nullptr) const override;
    QString getUsername(const QString& itemId, QString* errorMessage = nullptr) const override;
    QString getTotp(const QString& itemId, QString* errorMessage = nullptr) const override;
    VaultItem getItem(const QString& itemId, QString* errorMessage = nullptr) const override;

    static QString makeItemKey(const QString& shareId, const QString& itemId);
    static bool splitItemKey(const QString& key, QString* shareId, QString* itemId);

    // Pure parser for one `pass-cli` item JSON object (list entry or `item view` document).
    // Always sets providerId to "protonpass".
    static VaultItem parseItem(const QJsonObject& object, const QString& fallbackShareId);

    // Shared OTP selection rule used by both cached parsing and `item totp`:
    // a candidate named "TOTP" (case-insensitive) wins, then "totp_uri", "OTP", "Authenticator".
    // Returns -1 when no candidate name is preferred.
    static int preferredTotpIndex(const QStringList& candidateNames);

private:
    static QString findProgram();
    CliCommandResult run(const QStringList& arguments,
        int timeoutMs = 30000,
        const QList<qsizetype>& secretArgumentIndexes = {}) const;

    CliRunner m_runner;
    mutable QMutex m_stateMutex;
    QString m_program;
    bool m_sessionActive = false;
    bool m_sessionLocked = false;
};
