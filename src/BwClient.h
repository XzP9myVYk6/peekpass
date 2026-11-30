#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QMutex>
#include <QProcessEnvironment>
#include "CliRunner.h"
#include "VaultProvider.h"

class BwClient final : public VaultProvider
{
public:
    BwClient();
    ~BwClient() override;

    QString providerId() const override;
    bool hasSession() const override;
    QString program() const override;
    void reloadSettings() override;
    void clearSession() override;
    void clearStoredSession() override;

    bool isAvailable(QString* errorMessage = nullptr) const override;
    VaultStatusInfo statusInfo(QString* errorMessage = nullptr) override;
    VaultStatus status(QString* errorMessage = nullptr);
    bool configureServer(const QString& serverUrl, QString* errorMessage = nullptr);
    bool startExternalLogin(QString* errorMessage = nullptr) const override;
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
