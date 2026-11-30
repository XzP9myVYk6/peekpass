#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QMutex>
#include <QProcessEnvironment>
#include "CliRunner.h"
#include "VaultTypes.h"

class BwClient
{
public:
    enum class VaultStatus
    {
        Unknown,
        Unauthenticated,
        Locked,
        Unlocked
    };

    struct StatusInfo
    {
        VaultStatus status = VaultStatus::Unknown;
        QString userEmail;
        QString serverUrl;
    };

    BwClient();

    bool hasSession() const;
    QString program() const;
    void reloadSettings();
    void clearSession();
    static void clearStoredSessionData();

    bool isAvailable(QString* errorMessage = nullptr) const;
    StatusInfo statusInfo(QString* errorMessage = nullptr);
    VaultStatus status(QString* errorMessage = nullptr);
    bool configureServer(const QString& serverUrl, QString* errorMessage = nullptr);
    bool loginWithCredentials(const QString& serverUrl,
        const QString& email,
        const QString& password,
        const QString& method,
        const QString& code,
        QString* errorMessage = nullptr);
    bool unlockWithPassword(const QString& password, QString* errorMessage = nullptr);
    bool lock(QString* errorMessage = nullptr);
    bool logout(QString* errorMessage = nullptr);
    bool sync(QString* errorMessage = nullptr) const;

    QVector<VaultItem> listItems(QString* errorMessage = nullptr) const;
    QString getPassword(const QString& itemId, QString* errorMessage = nullptr) const;
    QString getUsername(const QString& itemId, QString* errorMessage = nullptr) const;
    QString getTotp(const QString& itemId, QString* errorMessage = nullptr) const;
    VaultItem getItem(const QString& itemId, QString* errorMessage = nullptr) const;

    // Pure parser for one `bw` item JSON object; always sets providerId to "bitwarden".
    static VaultItem parseItem(const QJsonObject& object);

private:
    static QString findBwProgram();
    CliCommandResult run(const QStringList& arguments,
        int timeoutMs = 15000,
        QProcessEnvironment extraEnvironment = {},
        const QList<qsizetype>& secretArgumentIndexes = {}) const;

    CliRunner m_runner;
    mutable QMutex m_stateMutex;
    QString m_program;
    QString m_session;
};
