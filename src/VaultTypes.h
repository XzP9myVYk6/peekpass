#pragma once

#include <QChar>
#include <QString>
#include <QStringList>
#include <QVector>

#include <initializer_list>

// Semantic category of a Vault Item, independent of any provider wire code.
enum class ItemKind
{
    Unknown,
    Login,
    SecureNote,
    Card,
    Identity,
    SshKey,
    Alias,
    Wifi,
    Custom
};

// Bitwarden CLI item "type": 1 login, 2 secure note, 3 card, 4 identity, 5 SSH key.
inline ItemKind itemKindFromBitwardenType(int type)
{
    switch (type) {
    case 1:
        return ItemKind::Login;
    case 2:
        return ItemKind::SecureNote;
    case 3:
        return ItemKind::Card;
    case 4:
        return ItemKind::Identity;
    case 5:
        return ItemKind::SshKey;
    default:
        return ItemKind::Unknown;
    }
}

// Proton Pass content variant ("Login", "Note", "CreditCard", "SshKey", ...).
// Accepts both CamelCase variants and snake_case spellings ("credit_card", "ssh_key").
inline ItemKind itemKindFromProtonVariant(const QString& variant)
{
    QString key = variant.trimmed().toLower();
    key.remove(QLatin1Char('_'));
    key.remove(QLatin1Char('-'));
    if (key == QLatin1String("login"))
        return ItemKind::Login;
    if (key == QLatin1String("note") || key == QLatin1String("securenote"))
        return ItemKind::SecureNote;
    if (key == QLatin1String("creditcard") || key == QLatin1String("card"))
        return ItemKind::Card;
    if (key == QLatin1String("identity"))
        return ItemKind::Identity;
    if (key == QLatin1String("sshkey"))
        return ItemKind::SshKey;
    if (key == QLatin1String("alias"))
        return ItemKind::Alias;
    if (key == QLatin1String("wifi"))
        return ItemKind::Wifi;
    if (key == QLatin1String("custom"))
        return ItemKind::Custom;
    return ItemKind::Unknown;
}

inline void scrubSecretString(QString& value)
{
    if (!value.isEmpty()) {
        value.fill(QChar('\0'));
        value.clear();
    }
}

struct VaultCardData
{
    QString cardholderName;
    QString brand;
    QString number;
    QString expirationMonth;
    QString expirationYear;
    QString securityCode;

    void scrub()
    {
        scrubSecretString(cardholderName);
        scrubSecretString(brand);
        scrubSecretString(number);
        scrubSecretString(expirationMonth);
        scrubSecretString(expirationYear);
        scrubSecretString(securityCode);
    }
};

struct VaultIdentityData
{
    QString title;
    QString firstName;
    QString middleName;
    QString lastName;
    QString company;
    QString email;
    QString phone;
    QString username;
    QString address1;
    QString address2;
    QString address3;
    QString city;
    QString state;
    QString postalCode;
    QString country;
    QString socialSecurityNumber;
    QString passportNumber;
    QString licenseNumber;

    void scrub()
    {
        for (QString* value : {&title, &firstName, &middleName, &lastName, &company, &email, &phone, &username,
                 &address1, &address2, &address3, &city, &state, &postalCode, &country,
                 &socialSecurityNumber, &passportNumber, &licenseNumber})
            scrubSecretString(*value);
    }
};

struct VaultSshKeyData
{
    QString privateKey;
    QString publicKey;
    QString fingerprint;

    void scrub()
    {
        scrubSecretString(privateKey);
        scrubSecretString(publicKey);
        scrubSecretString(fingerprint);
    }
};

struct VaultCustomField
{
    QString name;
    QString value;
    // Bitwarden field type: 0 text, 1 hidden, 2 boolean, 3 linked. Proton hidden fields map to 1.
    int typeCode = 0;

    void scrub()
    {
        scrubSecretString(name);
        scrubSecretString(value);
    }
};

struct VaultDetailField
{
    QString name;
    QString value;
    bool sensitive = false;
    bool totpSecret = false;
    bool website = false;

    void scrub()
    {
        scrubSecretString(name);
        scrubSecretString(value);
    }
};

struct VaultDetailSection
{
    QString title;
    QVector<VaultDetailField> fields;
    bool searchable = true;
    bool providerMetadata = false;

    void scrub()
    {
        for (VaultDetailField& field : fields)
            field.scrub();
        fields.clear();
    }
};

// Canonical Vault Item shared by every provider, the cache, search, and the detail view.
struct VaultItem
{
    // Set explicitly by the provider parser ("bitwarden" / "protonpass"); never defaulted.
    QString providerId;
    QString id;
    QString name;
    ItemKind kind = ItemKind::Unknown;
    // Localized display label for the kind, as reported by the provider.
    QString type;
    QString username;
    QString password;
    QString totp;
    VaultCardData card;
    VaultIdentityData identity;
    VaultSshKeyData sshKey;
    QVector<VaultCustomField> customFields;
    QString notes;
    QString folderId;
    QString organizationId;
    QStringList collectionIds;
    QString revisionDate;
    QString creationDate;
    QString deletedDate;
    QStringList uris;
    QVector<VaultDetailSection> providerSections;
    // Set by scrubSecrets(): the secret fields below were wiped from this cached copy and must be
    // fetched from the provider again. The flags remember which secrets existed for the UI.
    bool secretsScrubbed = false;
    bool scrubbedPassword = false;
    bool scrubbedTotp = false;

    bool hasPassword() const { return !password.isEmpty() || scrubbedPassword; }
    bool hasTotp() const { return !totp.isEmpty() || scrubbedTotp; }

    // Wipes only secret values (passwords, TOTP seeds, card numbers/codes, document numbers,
    // private keys, hidden fields) and keeps everything search and the result list need.
    void scrubSecrets()
    {
        if (secretsScrubbed)
            return;
        scrubbedPassword = !password.isEmpty();
        scrubbedTotp = !totp.isEmpty();
        scrubSecretString(password);
        scrubSecretString(totp);
        scrubSecretString(card.number);
        scrubSecretString(card.securityCode);
        scrubSecretString(identity.socialSecurityNumber);
        scrubSecretString(identity.passportNumber);
        scrubSecretString(identity.licenseNumber);
        scrubSecretString(sshKey.privateKey);
        for (VaultCustomField& field : customFields) {
            if (field.typeCode == 1)
                scrubSecretString(field.value);
        }
        for (VaultDetailSection& section : providerSections) {
            for (VaultDetailField& field : section.fields) {
                if (field.sensitive || field.totpSecret)
                    scrubSecretString(field.value);
            }
        }
        secretsScrubbed = true;
    }

    void scrub()
    {
        scrubSecretString(username);
        scrubSecretString(password);
        scrubSecretString(totp);
        scrubSecretString(notes);
        card.scrub();
        identity.scrub();
        sshKey.scrub();
        for (VaultCustomField& field : customFields)
            field.scrub();
        customFields.clear();
        for (VaultDetailSection& section : providerSections)
            section.scrub();
        providerSections.clear();
    }
};
