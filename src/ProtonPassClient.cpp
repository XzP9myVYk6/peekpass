#include "ProtonPassClient.h"

#include "AppSettings.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QtGlobal>

#include <utility>

namespace
{
constexpr QChar ItemKeySeparator(0x1f);

QString trimmedUtf8(const QByteArray& value)
{
    return QString::fromUtf8(value).trimmed();
}

void setError(QString* target, const QString& message)
{
    if (target)
        *target = message;
}

QString valueAsText(const QJsonValue& value)
{
    if (value.isString())
        return value.toString();
    if (value.isDouble())
        return QString::number(value.toDouble(), 'f', 0);
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    return {};
}

QString objectField(const QJsonObject& object, const QString& name);

QString displayValue(const QJsonValue& value)
{
    const QString scalar = valueAsText(value);
    if (!scalar.isNull())
        return scalar;
    if (value.isArray()) {
        QStringList values;
        bool scalarArray = true;
        for (const QJsonValue& entry : value.toArray()) {
            const QString entryText = valueAsText(entry);
            if (entryText.isNull()) {
                scalarArray = false;
                break;
            }
            if (!entryText.isEmpty())
                values.push_back(entryText);
        }
        if (scalarArray)
            return values.join(QLatin1Char('\n'));
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Indented)).trimmed();
    }
    if (value.isObject())
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Indented)).trimmed();
    return {};
}

QString fieldLabel(QString name)
{
    name.replace(QLatin1Char('_'), QLatin1Char(' '));
    if (!name.isEmpty())
        name[0] = name[0].toUpper();
    return name;
}

bool isTotpField(const QString& name)
{
    return name.contains(QStringLiteral("totp"), Qt::CaseInsensitive);
}

bool isWebsiteField(const QString& name)
{
    const QString key = name.trimmed().toLower();
    return key == QStringLiteral("url")
        || key == QStringLiteral("website")
        || key.endsWith(QStringLiteral("_url"))
        || key.endsWith(QStringLiteral("_website"));
}

bool isSensitiveField(const QString& name)
{
    const QString key = name.toLower();
    return key.contains(QStringLiteral("password"))
        || key.contains(QStringLiteral("secret"))
        || key.contains(QStringLiteral("private_key"))
        || key.contains(QStringLiteral("access_token"))
        || key.contains(QStringLiteral("refresh_token"))
        || key == QStringLiteral("number")
        || key == QStringLiteral("pin")
        || key.contains(QStringLiteral("verification_number"))
        || key.contains(QStringLiteral("security_code"))
        || key.contains(QStringLiteral("social_security"))
        || key.contains(QStringLiteral("passport_number"))
        || key.contains(QStringLiteral("license_number"))
        || key.contains(QStringLiteral("credential_id"))
        || key == QStringLiteral("content")
        || key == QStringLiteral("passkeys")
        || isTotpField(key);
}

void appendDetailField(VaultDetailSection* section,
    const QString& name,
    const QJsonValue& value,
    bool forceSensitive = false,
    bool forceTotp = false)
{
    if (!section || value.isNull() || value.isUndefined())
        return;

    const QString text = displayValue(value);
    if (text.isEmpty())
        return;

    VaultDetailField field;
    field.name = fieldLabel(name);
    field.value = text;
    field.totpSecret = forceTotp || isTotpField(name);
    field.sensitive = forceSensitive || field.totpSecret || isSensitiveField(name);
    field.website = !field.sensitive && isWebsiteField(name);
    section->fields.push_back(std::move(field));
}

void appendObjectFields(const QJsonObject& object,
    VaultDetailSection* section,
    const QStringList& skippedKeys = {})
{
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        if (skippedKeys.contains(it.key()))
            continue;
        appendDetailField(section, it.key(), it.value());
    }
}

void appendStructuredFields(const QJsonArray& fields, VaultDetailSection* section)
{
    for (const QJsonValue& fieldValue : fields) {
        const QJsonObject field = fieldValue.toObject();
        const QJsonObject content = field.value(QStringLiteral("content")).toObject();
        if (content.isEmpty())
            continue;

        const QString kind = content.constBegin().key();
        const QString name = objectField(field, QStringLiteral("name")).isEmpty()
            ? fieldLabel(kind)
            : objectField(field, QStringLiteral("name"));
        appendDetailField(section,
            name,
            content.constBegin().value(),
            kind.compare(QStringLiteral("Hidden"), Qt::CaseInsensitive) == 0,
            kind.compare(QStringLiteral("Totp"), Qt::CaseInsensitive) == 0);
    }
}

void appendCustomSections(const QJsonArray& sections, QVector<VaultDetailSection>* target)
{
    if (!target)
        return;

    for (const QJsonValue& sectionValue : sections) {
        const QJsonObject source = sectionValue.toObject();
        VaultDetailSection section;
        section.title = objectField(source, QStringLiteral("section_name"));
        if (section.title.isEmpty())
            section.title = QCoreApplication::translate("ProtonPassClient", "Section");
        appendStructuredFields(source.value(QStringLiteral("section_fields")).toArray(), &section);
        if (!section.fields.isEmpty())
            target->push_back(std::move(section));
    }
}

void appendProviderSections(const QJsonObject& item,
    const QJsonObject& itemData,
    const QJsonObject& payload,
    const QString& typeName,
    QVector<VaultDetailSection>* target)
{
    if (!target)
        return;

    VaultDetailSection mainSection;
    mainSection.title = typeName;
    appendObjectFields(payload,
        &mainSection,
        {QStringLiteral("urls"),
            QStringLiteral("sections"),
            QStringLiteral("extra_sections"),
            QStringLiteral("extra_personal_details"),
            QStringLiteral("extra_address_details"),
            QStringLiteral("extra_contact_details"),
            QStringLiteral("extra_work_details")});
    if (!mainSection.fields.isEmpty())
        target->push_back(std::move(mainSection));

    appendCustomSections(payload.value(QStringLiteral("sections")).toArray(), target);
    appendCustomSections(payload.value(QStringLiteral("extra_sections")).toArray(), target);

    const struct {
        const char* key;
        QString title;
    } structuredGroups[] = {
        {"extra_personal_details", QCoreApplication::translate("ProtonPassClient", "Extra personal details")},
        {"extra_address_details", QCoreApplication::translate("ProtonPassClient", "Extra address details")},
        {"extra_contact_details", QCoreApplication::translate("ProtonPassClient", "Extra contact details")},
        {"extra_work_details", QCoreApplication::translate("ProtonPassClient", "Extra work details")}
    };
    for (const auto& group : structuredGroups) {
        VaultDetailSection section;
        section.title = group.title;
        appendStructuredFields(payload.value(QLatin1String(group.key)).toArray(), &section);
        if (!section.fields.isEmpty())
            target->push_back(std::move(section));
    }

    VaultDetailSection extraSection;
    extraSection.title = QCoreApplication::translate("ProtonPassClient", "Extra fields");
    appendStructuredFields(itemData.value(QStringLiteral("extra_fields")).toArray(), &extraSection);
    if (!extraSection.fields.isEmpty())
        target->push_back(std::move(extraSection));

    VaultDetailSection itemDataSection;
    itemDataSection.title = QCoreApplication::translate("ProtonPassClient", "Item data");
    itemDataSection.searchable = false;
    itemDataSection.providerMetadata = true;
    appendObjectFields(itemData,
        &itemDataSection,
        {QStringLiteral("title"),
            QStringLiteral("note"),
            QStringLiteral("content"),
            QStringLiteral("extra_fields")});
    if (!itemDataSection.fields.isEmpty())
        target->push_back(std::move(itemDataSection));

    VaultDetailSection metadataSection;
    metadataSection.title = QCoreApplication::translate("ProtonPassClient", "Proton Pass metadata");
    metadataSection.searchable = false;
    metadataSection.providerMetadata = true;
    appendObjectFields(item, &metadataSection, {QStringLiteral("content")});
    if (!metadataSection.fields.isEmpty())
        target->push_back(std::move(metadataSection));
}

QString objectField(const QJsonObject& object, const QString& name)
{
    return valueAsText(object.value(name));
}

QJsonObject variantPayload(const QJsonObject& object, QString* name = nullptr)
{
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        if (it.value().isObject()) {
            if (name)
                *name = it.key();
            return it.value().toObject();
        }
    }

    return {};
}

QString itemTypeName(const QString& variant)
{
    if (variant.compare(QStringLiteral("Login"), Qt::CaseInsensitive) == 0)
        return QCoreApplication::translate("ProtonPassClient", "Login");
    if (variant.compare(QStringLiteral("Note"), Qt::CaseInsensitive) == 0)
        return QCoreApplication::translate("ProtonPassClient", "Secure note");
    if (variant.compare(QStringLiteral("CreditCard"), Qt::CaseInsensitive) == 0)
        return QCoreApplication::translate("ProtonPassClient", "Card");
    if (variant.compare(QStringLiteral("Identity"), Qt::CaseInsensitive) == 0)
        return QCoreApplication::translate("ProtonPassClient", "Identity");
    if (variant.compare(QStringLiteral("SshKey"), Qt::CaseInsensitive) == 0)
        return QCoreApplication::translate("ProtonPassClient", "SSH key");
    if (variant.compare(QStringLiteral("Wifi"), Qt::CaseInsensitive) == 0)
        return QCoreApplication::translate("ProtonPassClient", "Wi-Fi");
    if (variant.compare(QStringLiteral("Alias"), Qt::CaseInsensitive) == 0)
        return QCoreApplication::translate("ProtonPassClient", "Alias");
    if (variant.compare(QStringLiteral("Custom"), Qt::CaseInsensitive) == 0)
        return QCoreApplication::translate("ProtonPassClient", "Custom");
    return variant;
}

void appendCustomFields(const QJsonArray& fields, QVector<VaultCustomField>* target)
{
    for (const QJsonValue& fieldValue : fields) {
        const QJsonObject field = fieldValue.toObject();
        const QJsonObject content = field.value(QStringLiteral("content")).toObject();
        if (field.isEmpty() || content.isEmpty())
            continue;

        const QString fieldKind = content.constBegin().key();
        if (fieldKind.compare(QStringLiteral("Totp"), Qt::CaseInsensitive) == 0)
            continue;

        VaultCustomField customField;
        customField.name = objectField(field, QStringLiteral("name"));
        const QJsonObject payload = variantPayload(content);
        customField.typeCode = fieldKind.compare(QStringLiteral("Hidden"), Qt::CaseInsensitive) == 0 ? 1 : 0;
        customField.value = payload.isEmpty() ? valueAsText(content.begin().value()) : valueAsText(payload.begin().value());
        if (!customField.name.isEmpty())
            target->push_back(customField);
    }
}

int preferredTotpCandidate(const QStringList& names)
{
    static const QStringList preferredNames = {
        QStringLiteral("TOTP"),
        QStringLiteral("totp_uri"),
        QStringLiteral("OTP"),
        QStringLiteral("Authenticator")
    };
    for (const QString& preferredName : preferredNames) {
        for (int index = 0; index < names.size(); ++index) {
            if (names.at(index).trimmed().compare(preferredName, Qt::CaseInsensitive) == 0)
                return index;
        }
    }
    return -1;
}

// Picks the cached TOTP with the same rule `item totp` uses, so cached and CLI codes agree:
// preferred name first, otherwise the first non-empty TOTP URI/secret (login URI before extra fields).
QString preferredItemTotp(const QString& loginTotpUri, const QJsonArray& extraFields)
{
    QStringList names;
    QStringList values;
    if (!loginTotpUri.trimmed().isEmpty()) {
        names.push_back(QStringLiteral("totp_uri"));
        values.push_back(loginTotpUri);
    }
    for (const QJsonValue& fieldValue : extraFields) {
        const QJsonObject field = fieldValue.toObject();
        const QJsonObject content = field.value(QStringLiteral("content")).toObject();
        QString value;
        for (auto it = content.constBegin(); it != content.constEnd(); ++it) {
            if (it.key().compare(QStringLiteral("Totp"), Qt::CaseInsensitive) == 0) {
                value = valueAsText(it.value());
                break;
            }
        }
        if (value.trimmed().isEmpty())
            continue;
        names.push_back(objectField(field, QStringLiteral("name")));
        values.push_back(value);
    }

    if (values.isEmpty())
        return {};
    const int preferred = preferredTotpCandidate(names);
    return values.at(preferred >= 0 ? preferred : 0);
}

VaultItem itemFromPayload(const QJsonObject& source, const QString& fallbackShareId)
{
    const QJsonObject item = source.contains(QStringLiteral("item"))
        ? source.value(QStringLiteral("item")).toObject()
        : source;
    const QJsonObject itemData = item.value(QStringLiteral("content")).toObject();
    const QJsonObject itemContent = itemData.value(QStringLiteral("content")).toObject();
    QString variant;
    const QJsonObject payload = variantPayload(itemContent, &variant);

    VaultItem result;
    result.providerId = QStringLiteral("protonpass");
    const QString shareId = objectField(item, QStringLiteral("share_id")).isEmpty()
        ? fallbackShareId
        : objectField(item, QStringLiteral("share_id"));
    const QString rawItemId = objectField(item, QStringLiteral("id"));
    result.id = rawItemId.isEmpty() ? QString() : ProtonPassClient::makeItemKey(shareId, rawItemId);
    result.name = objectField(itemData, QStringLiteral("title"));
    result.type = itemTypeName(variant);
    result.kind = itemKindFromProtonVariant(variant);
    result.folderId = objectField(item, QStringLiteral("folder_id"));
    result.creationDate = objectField(item, QStringLiteral("create_time"));
    result.revisionDate = objectField(item, QStringLiteral("modify_time"));
    const QString state = objectField(item, QStringLiteral("state")).trimmed();
    if (!state.isEmpty() && state.compare(QStringLiteral("Active"), Qt::CaseInsensitive) != 0)
        result.deletedDate = state;
    result.notes = objectField(itemData, QStringLiteral("note"));
    for (const QString& key : {QStringLiteral("collection_ids"), QStringLiteral("collectionIds")}) {
        for (const QJsonValue& collection : item.value(key).toArray()) {
            const QString collectionId = valueAsText(collection);
            if (!collectionId.isEmpty() && !result.collectionIds.contains(collectionId))
                result.collectionIds.push_back(collectionId);
        }
    }

    if (variant.compare(QStringLiteral("Login"), Qt::CaseInsensitive) == 0) {
        result.username = objectField(payload, QStringLiteral("username"));
        if (result.username.isEmpty())
            result.username = objectField(payload, QStringLiteral("email"));
        result.password = objectField(payload, QStringLiteral("password"));
        result.totp = objectField(payload, QStringLiteral("totp_uri"));
        for (const QJsonValue& url : payload.value(QStringLiteral("urls")).toArray()) {
            const QString urlText = valueAsText(url);
            if (!urlText.isEmpty())
                result.uris.push_back(urlText);
        }
    } else if (variant.compare(QStringLiteral("CreditCard"), Qt::CaseInsensitive) == 0) {
        result.card.cardholderName = objectField(payload, QStringLiteral("cardholder_name"));
        result.card.brand = objectField(payload, QStringLiteral("card_type"));
        result.card.number = objectField(payload, QStringLiteral("number"));
        result.card.securityCode = objectField(payload, QStringLiteral("verification_number"));
        const QStringList expiration = objectField(payload, QStringLiteral("expiration_date")).split(
            objectField(payload, QStringLiteral("expiration_date")).contains(QLatin1Char('/'))
                ? QLatin1Char('/')
                : QLatin1Char('-'));
        if (expiration.size() == 2) {
            if (expiration.first().size() == 4) {
                result.card.expirationYear = expiration.first();
                result.card.expirationMonth = expiration.last();
            } else {
                result.card.expirationMonth = expiration.first();
                result.card.expirationYear = expiration.last();
            }
        }
    } else if (variant.compare(QStringLiteral("Identity"), Qt::CaseInsensitive) == 0) {
        result.identity.firstName = objectField(payload, QStringLiteral("first_name"));
        result.identity.middleName = objectField(payload, QStringLiteral("middle_name"));
        result.identity.lastName = objectField(payload, QStringLiteral("last_name"));
        result.identity.company = objectField(payload, QStringLiteral("company"));
        result.identity.email = objectField(payload, QStringLiteral("email"));
        result.identity.phone = objectField(payload, QStringLiteral("phone_number"));
        result.identity.address1 = objectField(payload, QStringLiteral("street_address"));
        result.identity.city = objectField(payload, QStringLiteral("city"));
        result.identity.state = objectField(payload, QStringLiteral("state_or_province"));
        result.identity.postalCode = objectField(payload, QStringLiteral("zip_or_postal_code"));
        result.identity.country = objectField(payload, QStringLiteral("country_or_region"));
        result.identity.passportNumber = objectField(payload, QStringLiteral("passport_number"));
        result.identity.licenseNumber = objectField(payload, QStringLiteral("license_number"));
        result.identity.socialSecurityNumber = objectField(payload, QStringLiteral("social_security_number"));
        for (const QString& key : {QStringLiteral("website"), QStringLiteral("personal_website")}) {
            const QString website = objectField(payload, key);
            if (!website.isEmpty())
                result.uris.push_back(website);
        }
    } else if (variant.compare(QStringLiteral("SshKey"), Qt::CaseInsensitive) == 0) {
        result.sshKey.privateKey = objectField(payload, QStringLiteral("private_key"));
        result.sshKey.publicKey = objectField(payload, QStringLiteral("public_key"));
    } else if (variant.compare(QStringLiteral("Wifi"), Qt::CaseInsensitive) == 0) {
        result.username = objectField(payload, QStringLiteral("ssid"));
        result.password = objectField(payload, QStringLiteral("password"));
    }

    const QJsonArray extraFields = itemData.value(QStringLiteral("extra_fields")).toArray();
    result.totp = preferredItemTotp(result.totp, extraFields);
    appendCustomFields(extraFields, &result.customFields);
    appendProviderSections(item, itemData, payload, result.type, &result.providerSections);
    return result;
}
}

ProtonPassClient::ProtonPassClient()
{
    reloadSettings();
}

QString ProtonPassClient::providerId() const
{
    return QStringLiteral("protonpass");
}

bool ProtonPassClient::hasSession() const
{
    QMutexLocker<QMutex> locker(&m_stateMutex);
    return m_sessionActive && !m_sessionLocked;
}

QString ProtonPassClient::program() const
{
    QMutexLocker<QMutex> locker(&m_stateMutex);
    return m_program;
}

void ProtonPassClient::reloadSettings()
{
    QMutexLocker<QMutex> locker(&m_stateMutex);
    m_program = findProgram();
}

void ProtonPassClient::clearSession()
{
    QMutexLocker<QMutex> locker(&m_stateMutex);
    m_sessionActive = false;
    m_sessionLocked = false;
}

void ProtonPassClient::clearStoredSession()
{
}

bool ProtonPassClient::isAvailable(QString* errorMessage) const
{
    const CliCommandResult result = run({QStringLiteral("--version")}, 5000);
    if (result.ok()) {
        setError(errorMessage, {});
        return true;
    }

    setError(errorMessage,
        QCoreApplication::translate("ProtonPassClient", "Proton Pass CLI was not found or could not run.\n\npeekpass checked the app folder, the standard Proton Pass install location, and PATH. Set the pass-cli.exe location in Settings if needed."));
    return false;
}

VaultStatusInfo ProtonPassClient::statusInfo(QString* errorMessage)
{
    const auto commandLocker = m_runner.lock();
    VaultStatusInfo info;
    const CliCommandResult result = run({QStringLiteral("info"), QStringLiteral("--output"), QStringLiteral("json")}, 15000);
    if (!result.ok()) {
        const QString diagnostic = (trimmedUtf8(result.stdOut) + QLatin1Char('\n')
                                       + trimmedUtf8(result.stdErr) + QLatin1Char('\n') + result.errorString)
                                       .toLower();
        if (diagnostic.contains(QStringLiteral("session is locked"))
            || diagnostic.contains(QStringLiteral("session locked"))
            || diagnostic.contains(QStringLiteral("session needs to be unlocked"))) {
            clearSession();
            info.status = VaultStatus::Locked;
            setError(errorMessage, {});
            return info;
        }
        if (diagnostic.contains(QStringLiteral("not logged"))
            || diagnostic.contains(QStringLiteral("not authenticated"))
            || diagnostic.contains(QStringLiteral("no active session"))
            || diagnostic.contains(QStringLiteral("not logged in"))
            || diagnostic.contains(QStringLiteral("requires an authenticated client"))
            || diagnostic.contains(QStringLiteral("session expired"))
            || diagnostic.contains(QStringLiteral("session invalidated"))) {
            info.status = VaultStatus::Unauthenticated;
            clearSession();
            setError(errorMessage, {});
            return info;
        }

        setError(errorMessage, result.errorMessage);
        return info;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(result.stdOut, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setError(errorMessage,
            QCoreApplication::translate("ProtonPassClient", "Could not parse Proton Pass CLI status: %1")
                .arg(parseError.errorString()));
        return info;
    }

    info.status = VaultStatus::Unlocked;
    info.userEmail = objectField(document.object(), QStringLiteral("email"));
    {
        QMutexLocker<QMutex> locker(&m_stateMutex);
        m_sessionActive = true;
        m_sessionLocked = false;
    }
    setError(errorMessage, {});
    return info;
}

bool ProtonPassClient::startExternalLogin(QString* errorMessage) const
{
    const QString executable = QStandardPaths::findExecutable(program());
    if (executable.isEmpty()) {
        setError(errorMessage, QCoreApplication::translate("ProtonPassClient", "Proton Pass CLI was not found. Set its location in Settings."));
        return false;
    }
#ifdef Q_OS_WIN
    CliCommandRequest request;
    request.program = executable;
    request.arguments = {QStringLiteral("login")};
    const auto result = m_runner.startDetachedConsole(request);
    setError(errorMessage, result.errorMessage);
    return result.ok();
#else
    setError(errorMessage, QCoreApplication::translate("ProtonPassClient", "Run pass-cli login in a terminal, then check the connection here."));
    return false;
#endif
}

bool ProtonPassClient::loginWithCredentials(const VaultCredentials&, QString* errorMessage)
{
    return statusInfo(errorMessage).status == VaultStatus::Unlocked;
}

bool ProtonPassClient::unlockWithPassword(const QString&, QString* errorMessage)
{
    setError(errorMessage,
        QCoreApplication::translate("PasswordManager", "Proton Pass session unlocking is not available in peekpass yet. Log in again instead."));
    return false;
}

bool ProtonPassClient::lock(QString* errorMessage)
{
    // Proton Pass CLI session locks use a separate user-configured lock code.
    // Logging out is the safe, predictable tray action until that flow has its own UI.
    return logout(errorMessage);
}

bool ProtonPassClient::logout(QString* errorMessage)
{
    const auto commandLocker = m_runner.lock();
    const CliCommandResult result = run({QStringLiteral("logout")});
    clearSession();
    if (!result.ok()) {
        setError(errorMessage, result.errorMessage);
        return false;
    }

    setError(errorMessage, {});
    return true;
}

bool ProtonPassClient::sync(QString* errorMessage) const
{
    // Proton Pass has no separate sync command; item list requests current vault contents.
    setError(errorMessage, {});
    return true;
}

QVector<VaultItem> ProtonPassClient::listItems(QString* errorMessage) const
{
    QVector<VaultItem> items;
    const CliCommandResult vaultResult = run({QStringLiteral("vault"), QStringLiteral("list"), QStringLiteral("--output"), QStringLiteral("json")});
    if (!vaultResult.ok()) {
        setError(errorMessage, vaultResult.errorMessage);
        return items;
    }

    QJsonParseError parseError;
    const QJsonDocument vaultDocument = QJsonDocument::fromJson(vaultResult.stdOut, &parseError);
    if (parseError.error != QJsonParseError::NoError || !vaultDocument.isObject()) {
        setError(errorMessage,
            QCoreApplication::translate("ProtonPassClient", "Could not parse Proton Pass vault list: %1")
                .arg(parseError.errorString()));
        return items;
    }

    for (const QJsonValue& vaultValue : vaultDocument.object().value(QStringLiteral("vaults")).toArray()) {
        const QString shareId = objectField(vaultValue.toObject(), QStringLiteral("share_id"));
        if (shareId.isEmpty())
            continue;

        const CliCommandResult itemResult = run({QStringLiteral("item"),
            QStringLiteral("list"),
            QStringLiteral("--share-id"),
            shareId,
            QStringLiteral("--show-secrets"),
            QStringLiteral("--output"),
            QStringLiteral("json")},
            30000, {3});
        if (!itemResult.ok()) {
            setError(errorMessage, itemResult.errorMessage);
            return {};
        }

        const QJsonDocument itemDocument = QJsonDocument::fromJson(itemResult.stdOut, &parseError);
        if (parseError.error != QJsonParseError::NoError || !itemDocument.isObject()) {
            setError(errorMessage,
                QCoreApplication::translate("ProtonPassClient", "Could not parse Proton Pass item list: %1")
                    .arg(parseError.errorString()));
            return {};
        }

        for (const QJsonValue& itemValue : itemDocument.object().value(QStringLiteral("items")).toArray()) {
            VaultItem item = parseItem(itemValue.toObject(), shareId);
            if (!item.id.isEmpty() && item.deletedDate.isEmpty())
                items.push_back(std::move(item));
        }
    }

    setError(errorMessage, {});
    return items;
}

QString ProtonPassClient::getPassword(const QString& itemId, QString* errorMessage) const
{
    return getItem(itemId, errorMessage).password;
}

QString ProtonPassClient::getUsername(const QString& itemId, QString* errorMessage) const
{
    return getItem(itemId, errorMessage).username;
}

QString ProtonPassClient::getTotp(const QString& itemId, QString* errorMessage) const
{
    QString shareId;
    QString rawItemId;
    if (!splitItemKey(itemId, &shareId, &rawItemId)) {
        setError(errorMessage, QCoreApplication::translate("ProtonPassClient", "Invalid Proton Pass item identifier."));
        return {};
    }

    const CliCommandResult result = run({QStringLiteral("item"),
        QStringLiteral("totp"),
        QStringLiteral("--share-id"),
        shareId,
        QStringLiteral("--item-id"),
        rawItemId,
        QStringLiteral("--output"),
        QStringLiteral("json")}, 30000, {3, 5});
    if (!result.ok()) {
        setError(errorMessage, result.errorMessage);
        return {};
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(result.stdOut, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject() || document.object().isEmpty()) {
        setError(errorMessage,
            QCoreApplication::translate("ProtonPassClient", "Could not parse the Proton Pass OTP code."));
        return {};
    }

    const QJsonObject codes = document.object();
    QStringList candidateNames;
    QStringList candidateValues;
    for (auto it = codes.constBegin(); it != codes.constEnd(); ++it) {
        const QString code = valueAsText(it.value()).trimmed();
        if (!code.isEmpty()) {
            candidateNames.push_back(it.key());
            candidateValues.push_back(code);
        }
    }

    if (candidateValues.isEmpty()) {
        setError(errorMessage,
            QCoreApplication::translate("ProtonPassClient", "Could not parse the Proton Pass OTP code."));
        return {};
    }

    const int preferred = preferredTotpCandidate(candidateNames);
    setError(errorMessage, {});
    return candidateValues.at(preferred >= 0 ? preferred : 0);

}

VaultItem ProtonPassClient::getItem(const QString& itemId, QString* errorMessage) const
{
    VaultItem details;
    QString shareId;
    QString rawItemId;
    if (!splitItemKey(itemId, &shareId, &rawItemId)) {
        setError(errorMessage, QCoreApplication::translate("ProtonPassClient", "Invalid Proton Pass item identifier."));
        return details;
    }

    const CliCommandResult result = run({QStringLiteral("item"),
        QStringLiteral("view"),
        QStringLiteral("--share-id"),
        shareId,
        QStringLiteral("--item-id"),
        rawItemId,
        QStringLiteral("--output"),
        QStringLiteral("json")}, 30000, {3, 5});
    if (!result.ok()) {
        setError(errorMessage, result.errorMessage);
        return details;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(result.stdOut, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setError(errorMessage,
            QCoreApplication::translate("ProtonPassClient", "Could not parse Proton Pass item: %1")
                .arg(parseError.errorString()));
        return details;
    }

    details = parseItem(document.object(), shareId);
    setError(errorMessage, {});
    return details;
}

QString ProtonPassClient::findProgram()
{
    const QString configuredProgram = AppSettings::protonPassProgramOverride();
    if (!configuredProgram.isEmpty())
        return configuredProgram;

#ifdef Q_OS_WIN
    const QString localProgram = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("pass-cli.exe"));
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    const QString installedProgram = localAppData.isEmpty()
        ? QString()
        : QDir(localAppData).filePath(QStringLiteral("Programs/ProtonPass/pass-cli.exe"));
#else
    const QString localProgram = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("pass-cli"));
#endif
    if (QFileInfo::exists(localProgram) && QFileInfo(localProgram).isFile())
        return localProgram;

#ifdef Q_OS_WIN
    if (QFileInfo::exists(installedProgram) && QFileInfo(installedProgram).isFile())
        return installedProgram;
#endif

    return QStringLiteral("pass-cli");
}

QString ProtonPassClient::makeItemKey(const QString& shareId, const QString& itemId)
{
    return shareId + ItemKeySeparator + itemId;
}

bool ProtonPassClient::splitItemKey(const QString& key, QString* shareId, QString* itemId)
{
    const int separator = key.indexOf(ItemKeySeparator);
    if (separator <= 0 || separator + 1 >= key.size())
        return false;

    if (shareId)
        *shareId = key.left(separator);
    if (itemId)
        *itemId = key.mid(separator + 1);
    return true;
}

VaultItem ProtonPassClient::parseItem(const QJsonObject& object, const QString& fallbackShareId)
{
    return itemFromPayload(object, fallbackShareId);
}

int ProtonPassClient::preferredTotpIndex(const QStringList& candidateNames)
{
    return preferredTotpCandidate(candidateNames);
}

CliCommandResult ProtonPassClient::run(const QStringList& arguments,
    int timeoutMs,
    const QList<qsizetype>& secretArgumentIndexes) const
{
    const bool outputsSecrets = !arguments.isEmpty()
        && arguments.constFirst() == QStringLiteral("item");
    return m_runner.run({program(), arguments, secretArgumentIndexes, {}, {}, timeoutMs, {}, outputsSecrets});
}
