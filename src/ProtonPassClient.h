#pragma once

#include "CliRunner.h"
#include "VaultTypes.h"

#include <QByteArray>
#include <QJsonObject>
#include <QMutex>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QVector>

class ProtonPassClient
{
public:
    enum class Status
    {
        Unknown,
        Unauthenticated,
        Locked,
        Unlocked
    };

    struct StatusInfo
    {
        Status status = Status::Unknown;
        QString userEmail;
    };

    using ItemDetails = VaultItemDetails;

    ProtonPassClient();

    bool hasSession() const;
    QString program() const;
    void reloadSettings();
    void clearSession();

    bool isAvailable(QString* errorMessage = nullptr) const;
    StatusInfo statusInfo(QString* errorMessage = nullptr);
    bool startLogin(QString* errorMessage = nullptr) const;
    bool lock(QString* errorMessage = nullptr);
    bool logout(QString* errorMessage = nullptr);
    bool sync(QString* errorMessage = nullptr) const;

    QVector<VaultItem> listItems(QString* errorMessage = nullptr) const;
    QString getPassword(const QString& itemId, QString* errorMessage = nullptr) const;
    QString getUsername(const QString& itemId, QString* errorMessage = nullptr) const;
    QString getTotp(const QString& itemId, QString* errorMessage = nullptr) const;
    ItemDetails getItemDetails(const QString& itemId, QString* errorMessage = nullptr) const;

    static QString makeItemKey(const QString& shareId, const QString& itemId);
    static bool splitItemKey(const QString& key, QString* shareId, QString* itemId);

private:
    static QString findProgram();
    static VaultItem vaultItemFromObject(const QJsonObject& object, const QString& fallbackShareId);
    static ItemDetails detailsFromObject(const QJsonObject& object, const QString& fallbackShareId);
    CliCommandResult run(const QStringList& arguments,
        int timeoutMs = 30000,
        const QList<qsizetype>& secretArgumentIndexes = {}) const;

    CliRunner m_runner;
    mutable QMutex m_stateMutex;
    QString m_program;
    bool m_sessionActive = false;
    bool m_sessionLocked = false;
};
