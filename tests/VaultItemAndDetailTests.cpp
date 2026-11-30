#include "AppSettings.h"
#include "BwClient.h"
#include "ItemDetailModel.h"
#include "ProtonPassClient.h"
#include "VaultTypes.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>

#include <cstdio>

namespace
{
int failures = 0;

void check(bool condition, const QString& message)
{
    if (condition)
        return;
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", qPrintable(message));
}

QJsonObject json(const char* text)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(QByteArray(text), &error);
    if (error.error != QJsonParseError::NoError)
        std::fprintf(stderr, "fixture JSON error: %s\n", qPrintable(error.errorString()));
    return document.object();
}

using namespace ItemDetailModel;

const DetailRow* findRow(const DetailPresentation& presentation, const QString& label)
{
    for (const DetailSection& section : presentation.sections) {
        for (const DetailRow& row : section.rows) {
            if (row.label == label)
                return &row;
        }
    }
    return nullptr;
}

int countRows(const DetailPresentation& presentation, const QString& label)
{
    int count = 0;
    for (const DetailSection& section : presentation.sections) {
        for (const DetailRow& row : section.rows)
            count += row.label.compare(label, Qt::CaseInsensitive) == 0 ? 1 : 0;
    }
    return count;
}

int countRowsWithValue(const DetailPresentation& presentation, const QString& rawValue)
{
    int count = 0;
    for (const DetailSection& section : presentation.sections) {
        for (const DetailRow& row : section.rows)
            count += row.rawValue == rawValue ? 1 : 0;
    }
    return count;
}

const QString Bullet4 = QString(4, QChar(0x2022));

void testItemKindMapping()
{
    check(itemKindFromBitwardenType(1) == ItemKind::Login, "bw 1 -> Login");
    check(itemKindFromBitwardenType(2) == ItemKind::SecureNote, "bw 2 -> SecureNote");
    check(itemKindFromBitwardenType(3) == ItemKind::Card, "bw 3 -> Card");
    check(itemKindFromBitwardenType(4) == ItemKind::Identity, "bw 4 -> Identity");
    check(itemKindFromBitwardenType(5) == ItemKind::SshKey, "bw 5 -> SshKey");
    check(itemKindFromBitwardenType(0) == ItemKind::Unknown, "bw 0 -> Unknown");
    check(itemKindFromBitwardenType(42) == ItemKind::Unknown, "bw 42 -> Unknown");

    const struct
    {
        const char* name;
        ItemKind kind;
    } protonCases[] = {
        {"login", ItemKind::Login},
        {"Login", ItemKind::Login},
        {"note", ItemKind::SecureNote},
        {"Note", ItemKind::SecureNote},
        {"credit_card", ItemKind::Card},
        {"CreditCard", ItemKind::Card},
        {"identity", ItemKind::Identity},
        {"ssh_key", ItemKind::SshKey},
        {"SshKey", ItemKind::SshKey},
        {"alias", ItemKind::Alias},
        {"wifi", ItemKind::Wifi},
        {"Wifi", ItemKind::Wifi},
        {"custom", ItemKind::Custom},
        {"something_else", ItemKind::Unknown},
        {"", ItemKind::Unknown},
    };
    for (const auto& testCase : protonCases) {
        check(itemKindFromProtonVariant(QString::fromLatin1(testCase.name)) == testCase.kind,
            QStringLiteral("proton variant mapping: %1").arg(QString::fromLatin1(testCase.name)));
    }
}

void testCanonicalItemAndScrub()
{
    VaultItem empty;
    check(empty.providerId.isEmpty(), "VaultItem must not default providerId to bitwarden");
    check(empty.kind == ItemKind::Unknown, "VaultItem default kind must be Unknown");

    VaultItem item;
    item.providerId = QStringLiteral("bitwarden");
    item.name = QStringLiteral("Bank");
    item.username = QStringLiteral("user");
    item.password = QStringLiteral("pw");
    item.totp = QStringLiteral("JBSWY3DPEHPK3PXP");
    item.notes = QStringLiteral("secret note");
    item.card.number = QStringLiteral("4111111111111111");
    item.card.securityCode = QStringLiteral("123");
    item.card.cardholderName = QStringLiteral("A B");
    item.identity.socialSecurityNumber = QStringLiteral("123-45-6789");
    item.identity.firstName = QStringLiteral("Ada");
    item.identity.city = QStringLiteral("Seoul");
    item.sshKey.privateKey = QStringLiteral("-----BEGIN OPENSSH PRIVATE KEY-----");
    item.sshKey.publicKey = QStringLiteral("ssh-ed25519 AAAA");
    VaultCustomField hidden;
    hidden.name = QStringLiteral("PIN");
    hidden.value = QStringLiteral("0000");
    hidden.typeCode = 1;
    item.customFields.push_back(hidden);
    VaultDetailSection section;
    section.title = QStringLiteral("Extra");
    VaultDetailField field;
    field.name = QStringLiteral("Recovery");
    field.value = QStringLiteral("recovery-code");
    field.sensitive = true;
    section.fields.push_back(field);
    item.providerSections.push_back(section);

    item.scrub();
    check(item.username.isEmpty() && item.password.isEmpty() && item.totp.isEmpty() && item.notes.isEmpty(),
        "scrub must clear login secrets and notes");
    check(item.card.number.isEmpty() && item.card.securityCode.isEmpty() && item.card.cardholderName.isEmpty(),
        "scrub must clear card fields");
    check(item.identity.socialSecurityNumber.isEmpty() && item.identity.firstName.isEmpty() && item.identity.city.isEmpty(),
        "scrub must clear identity fields");
    check(item.sshKey.privateKey.isEmpty() && item.sshKey.publicKey.isEmpty(), "scrub must clear SSH key");
    check(item.customFields.isEmpty(), "scrub must clear custom fields");
    check(item.providerSections.isEmpty(), "scrub must clear provider sections");
}

void testBitwardenParsing()
{
    const VaultItem item = BwClient::parseItem(json(R"json({
        "id": "bw-1", "name": "Mail", "type": 1,
        "login": {"username": "u", "password": "p", "totp": "otpauth://totp/x?secret=JBSWY3DPEHPK3PXP",
                  "uris": [{"uri": "https://mail.example.com"}]},
        "collectionIds": ["c1", "c2"], "organizationId": "org"
    })json"));
    check(item.providerId == QStringLiteral("bitwarden"), "Bitwarden parse must set providerId");
    check(item.kind == ItemKind::Login, "Bitwarden parse must map kind");
    check(item.collectionIds == QStringList({QStringLiteral("c1"), QStringLiteral("c2")}),
        "Bitwarden parse must keep collectionIds");

    const VaultItem unknown = BwClient::parseItem(json(R"json({"id":"bw-2","name":"X","type":9})json"));
    check(unknown.kind == ItemKind::Unknown, "unknown Bitwarden type must map to Unknown");
    check(unknown.providerId == QStringLiteral("bitwarden"), "providerId set even for unknown kinds");
}

void testProtonParsingAndTotpPreference()
{
    const VaultItem item = ProtonPassClient::parseItem(json(R"json({
        "id": "item-1", "share_id": "share-1", "state": "Active",
        "collection_ids": ["col-a", "col-b"],
        "content": {
            "title": "Example", "note": "",
            "content": {"Login": {"username": "user", "password": "pw", "urls": ["https://example.com"],
                                  "totp_uri": "otpauth://totp/Login?secret=AAAAAAAA"}},
            "extra_fields": [
                {"name": "Backup", "content": {"Totp": "otpauth://totp/Backup?secret=BBBBBBBB"}},
                {"name": "totp", "content": {"Totp": "otpauth://totp/Named?secret=CCCCCCCC"}}
            ]
        }
    })json"), QStringLiteral("fallback"));
    check(item.providerId == QStringLiteral("protonpass"), "Proton parse must set providerId");
    check(item.kind == ItemKind::Login, "Proton Login variant must map to Login");
    check(item.collectionIds == QStringList({QStringLiteral("col-a"), QStringLiteral("col-b")}),
        "Proton parse must preserve collectionIds");
    check(item.totp == QStringLiteral("otpauth://totp/Named?secret=CCCCCCCC"),
        QStringLiteral("Proton parse must prefer the field named TOTP, got %1").arg(item.totp));

    // Same names the CLI `item totp` output would carry for that item.
    const QStringList cliNames = {QStringLiteral("Backup"), QStringLiteral("totp"), QStringLiteral("totp_uri")};
    check(ProtonPassClient::preferredTotpIndex(cliNames) == 1, "CLI path must pick the TOTP-named code too");
    check(ProtonPassClient::preferredTotpIndex({QStringLiteral("Backup"), QStringLiteral("Other")}) == -1,
        "no preferred name -> -1");

    const VaultItem loginOnly = ProtonPassClient::parseItem(json(R"json({
        "id": "item-2", "share_id": "share-1",
        "content": {"title": "L", "content": {"Login": {"username": "u", "totp_uri": "otpauth://totp/L?secret=AAAA"}},
                    "extra_fields": [{"name": "Secondary OTP", "content": {"Totp": "otpauth://totp/S?secret=DDDD"}}]}
    })json"), QStringLiteral("share-1"));
    check(loginOnly.totp == QStringLiteral("otpauth://totp/L?secret=AAAA"),
        "without a TOTP-named field the login totp_uri wins");

    const VaultItem extrasOnly = ProtonPassClient::parseItem(json(R"json({
        "id": "item-3", "share_id": "share-1",
        "content": {"title": "N", "content": {"Login": {"username": "u", "totp_uri": ""}},
                    "extra_fields": [
                        {"name": "Empty", "content": {"Totp": ""}},
                        {"name": "First", "content": {"Totp": "otpauth://totp/F?secret=EEEE"}},
                        {"name": "Second", "content": {"Totp": "otpauth://totp/G?secret=FFFF"}}]}
    })json"), QStringLiteral("share-1"));
    check(extrasOnly.totp == QStringLiteral("otpauth://totp/F?secret=EEEE"),
        "otherwise the first valid TOTP field is used");

    const VaultItem wifi = ProtonPassClient::parseItem(json(R"json({
        "id": "w", "share_id": "s", "content": {"title": "Home", "content": {"Wifi": {"ssid": "home-net", "password": "wifi-pw"}}}
    })json"), QStringLiteral("s"));
    check(wifi.kind == ItemKind::Wifi && wifi.username == QStringLiteral("home-net"), "Proton Wifi parsing");
}

void testLoginPresentation()
{
    VaultItem item;
    item.providerId = QStringLiteral("bitwarden");
    item.kind = ItemKind::Login;
    item.type = QStringLiteral("Login");
    item.name = QStringLiteral("Mail");
    item.username = QStringLiteral("alice");
    item.password = QStringLiteral("hunter22");
    item.totp = QStringLiteral("JBSWY3DPEHPK3PXP");
    item.uris = {QStringLiteral("https://mail.example.com"), QStringLiteral("androidapp://com.example")};
    item.collectionIds = {QStringLiteral("c1"), QStringLiteral("c2")};
    item.id = QStringLiteral("bw-1");

    const DetailPresentation p = build(item, QStringLiteral("fallback"));
    check(p.title == QStringLiteral("Mail"), "title uses item name");
    check(p.badge == QStringLiteral("Bitwarden · Login"), QStringLiteral("badge: %1").arg(p.badge));
    check(!p.sections.isEmpty() && p.sections.first().title == QStringLiteral("Login credentials"),
        "Login primary section first");

    const DetailRow* username = findRow(p, QStringLiteral("Username"));
    check(username && !username->sensitive && username->copyAction == CopyAction::CopyValue
            && username->displayValue == QStringLiteral("alice"),
        "username row is plain + copyable");
    const DetailRow* password = findRow(p, QStringLiteral("Password"));
    check(password && password->sensitive && password->copySensitive && password->maskedValue == QString(8, QChar(0x2022))
            && password->rawValue == QStringLiteral("hunter22"),
        "password row masked + sensitive copy");
    const DetailRow* totp = findRow(p, QStringLiteral("TOTP"));
    check(totp && totp->isLiveTotp() && totp->copyAction == CopyAction::CopyTotpCode && totp->totpUseItemFallback,
        "primary TOTP is a live row with CLI fallback");

    const DetailRow* url1 = findRow(p, QStringLiteral("URL 1"));
    check(url1 && url1->isClickableUri() && url1->openUrl.isValid(), "http URL is clickable/openable");
    const DetailRow* url2 = findRow(p, QStringLiteral("URL 2"));
    check(url2 && url2->isClickableUri() && !url2->openUrl.isValid(), "non-web URI has no open URL");

    const DetailRow* collections = findRow(p, QStringLiteral("Collections"));
    check(collections && collections->rawValue == QStringLiteral("c1, c2"), "collection IDs joined with ', '");

    const DetailPresentation fallback = build(VaultItem(), QStringLiteral("fallback"));
    check(fallback.title == QStringLiteral("fallback") && fallback.badge == QStringLiteral("Bitwarden"),
        "empty item uses fallback title");
}

void testSecureNotePresentation()
{
    VaultItem item;
    item.providerId = QStringLiteral("bitwarden");
    item.kind = ItemKind::SecureNote;
    item.notes = QStringLiteral("launch codes");
    const DetailPresentation p = build(item);
    const DetailSection* notes = p.section(QStringLiteral("Secure note"));
    check(notes && notes->kind == SectionKind::Notes && notes->notesSensitive && notes->secureNote
            && notes->notesText == QStringLiteral("launch codes"),
        "secure note section is sensitive");

    item.kind = ItemKind::Login;
    const DetailPresentation loginNotes = build(item);
    const DetailSection* plainNotes = loginNotes.section(QStringLiteral("Notes"));
    check(plainNotes && !plainNotes->notesSensitive, "regular notes are not sensitive copies");
}

void testCardPresentation()
{
    VaultItem item;
    item.providerId = QStringLiteral("bitwarden");
    item.kind = ItemKind::Card;
    item.card.cardholderName = QStringLiteral("Ada Lovelace");
    item.card.number = QStringLiteral("4111111111111234");
    item.card.securityCode = QStringLiteral("987");
    item.card.expirationMonth = QStringLiteral("04");
    item.card.expirationYear = QStringLiteral("2030");
    const DetailPresentation p = build(item);
    check(p.sections.first().title == QStringLiteral("Card details"), "card primary section");

    const DetailRow* number = findRow(p, QStringLiteral("Card number"));
    check(number && number->sensitive && number->visibleSuffixLength == 4
            && number->maskedValue == QString(12, QChar(0x2022)) + QStringLiteral(" 1234"),
        QStringLiteral("card number masked with last 4: %1").arg(number ? number->maskedValue : QString()));
    const DetailRow* code = findRow(p, QStringLiteral("Security code"));
    check(code && code->sensitive && code->maskedValue == Bullet4 && code->visibleSuffixLength == 0,
        "security code fully masked");
    const DetailRow* expiration = findRow(p, QStringLiteral("Expiration"));
    check(expiration && expiration->displayValue == QStringLiteral("04/2030") && !expiration->sensitive,
        "expiration joined");

    VaultItem emptyCard;
    emptyCard.kind = ItemKind::Card;
    const DetailPresentation empty = build(emptyCard);
    const DetailRow* status = findRow(empty, QStringLiteral("Status"));
    check(status && status->displayValue == QStringLiteral("No card fields") && status->copyAction == CopyAction::None,
        "empty card shows status row");
}

void testIdentityPresentation()
{
    VaultItem item;
    item.providerId = QStringLiteral("bitwarden");
    item.kind = ItemKind::Identity;
    item.identity.firstName = QStringLiteral("Ada");
    item.identity.email = QStringLiteral("ada@example.com");
    item.identity.passportNumber = QStringLiteral("M12345678");
    const DetailPresentation p = build(item);
    check(p.sections.first().title == QStringLiteral("Identity details"), "identity section");
    const DetailRow* first = findRow(p, QStringLiteral("First name"));
    check(first && !first->sensitive, "first name plain");
    const DetailRow* passport = findRow(p, QStringLiteral("Passport number"));
    check(passport && passport->sensitive && passport->maskedValue.endsWith(QStringLiteral(" 5678")),
        "passport masked with last 4");
}

void testSshKeyPresentation()
{
    VaultItem item;
    item.providerId = QStringLiteral("bitwarden");
    item.kind = ItemKind::SshKey;
    item.sshKey.publicKey = QStringLiteral("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIExampleExampleExampleExample");
    item.sshKey.privateKey = QStringLiteral("-----BEGIN OPENSSH PRIVATE KEY-----\nabc\n-----END OPENSSH PRIVATE KEY-----");
    item.sshKey.fingerprint = QStringLiteral("SHA256:abcdefghijklmnopqrstuvwxyz0123456789ABCDEFG");
    const DetailPresentation p = build(item);
    check(p.sections.first().title == QStringLiteral("SSH key"), "ssh section");
    const DetailRow* priv = findRow(p, QStringLiteral("Private key"));
    check(priv && priv->sensitive && priv->copySensitive, "private key sensitive");
    const DetailRow* pub = findRow(p, QStringLiteral("Public key"));
    check(pub && !pub->sensitive, "public key plain");
    const DetailRow* fingerprint = findRow(p, QStringLiteral("Fingerprint"));
    check(fingerprint && fingerprint->displayValue.contains(QChar(0x2026))
            && fingerprint->rawValue == item.sshKey.fingerprint,
        "long token compacted for display, raw kept for copy");
}

VaultItem protonItem(const char* text)
{
    return ProtonPassClient::parseItem(json(text), QStringLiteral("share-1"));
}

void testProtonDuplicateSuppression()
{
    const VaultItem item = protonItem(R"json({
        "id": "item-1", "share_id": "share-1",
        "content": {
            "title": "Example", "note": "",
            "content": {"Login": {"email": "mail@example.com", "username": "fixture-user", "password": "fixture-password",
                                  "urls": ["https://example.com"], "totp_uri": "otpauth://totp/Example?secret=JBSWY3DPEHPK3PXP",
                                  "passkeys": []}},
            "extra_fields": [
                {"name": "API token", "content": {"Hidden": "fixture-token"}},
                {"name": "Secondary OTP", "content": {"Totp": "otpauth://totp/Secondary?secret=AAAA"}},
                {"name": "Homepage", "content": {"Text": "plain"}}
            ]
        }
    })json");
    const DetailPresentation p = build(item);
    check(p.badge.startsWith(QStringLiteral("Proton Pass")), "proton badge");
    check(countRows(p, QStringLiteral("Username")) == 1, "username rendered once");
    check(countRows(p, QStringLiteral("Password")) == 1, "password rendered once");
    check(countRowsWithValue(p, QStringLiteral("otpauth://totp/Example?secret=JBSWY3DPEHPK3PXP")) == 1,
        "primary TOTP rendered once");
    check(countRowsWithValue(p, QStringLiteral("https://example.com")) == 1, "URL rendered once");
    check(p.section(QStringLiteral("Item data")) == nullptr && p.section(QStringLiteral("Proton Pass metadata")) == nullptr,
        "metadata sections hidden");
    check(p.section(QStringLiteral("Custom fields")) == nullptr, "Proton custom fields come from provider sections");

    const DetailRow* secondary = findRow(p, QStringLiteral("Secondary OTP"));
    check(secondary && secondary->isLiveTotp() && !secondary->totpUseItemFallback, "secondary OTP is its own live row");
    const DetailRow* token = findRow(p, QStringLiteral("API token"));
    check(token && token->sensitive && token->copySensitive, "hidden custom field is sensitive");
    const DetailRow* email = findRow(p, QStringLiteral("Email"));
    check(email && email->displayValue == QStringLiteral("mail@example.com"),
        "email different from username stays visible in additional details");
    const DetailRow* passkeys = findRow(p, QStringLiteral("Passkeys"));
    check(passkeys == nullptr, "empty passkeys row skipped");

    // TOTP-named extra field wins: login totp_uri must stay visible exactly once (not suppressed).
    const VaultItem named = protonItem(R"json({
        "id": "item-2", "share_id": "share-1",
        "content": {"title": "N", "content": {"Login": {"username": "u", "totp_uri": "otpauth://totp/Login?secret=AAAA"}},
                    "extra_fields": [{"name": "TOTP", "content": {"Totp": "otpauth://totp/Named?secret=BBBB"}}]}
    })json");
    const DetailPresentation namedP = build(named);
    check(countRowsWithValue(namedP, QStringLiteral("otpauth://totp/Named?secret=BBBB")) == 1, "named TOTP once");
    check(countRowsWithValue(namedP, QStringLiteral("otpauth://totp/Login?secret=AAAA")) == 1,
        "login totp_uri still rendered when not the primary TOTP");
}

void testAliasWifiCardProton()
{
    const VaultItem wifi = protonItem(R"json({
        "id": "w", "share_id": "share-1", "content": {"title": "Home", "content": {"Wifi": {"ssid": "home-net", "password": "wifi-pw"}}}
    })json");
    const DetailPresentation wifiP = build(wifi);
    const DetailRow* ssid = findRow(wifiP, QStringLiteral("Ssid"));
    check(ssid && !ssid->sensitive && ssid->displayValue == QStringLiteral("home-net"), "wifi SSID row");
    const DetailRow* wifiPassword = findRow(wifiP, QStringLiteral("Password"));
    check(wifiPassword && wifiPassword->sensitive, "wifi password masked");
    check(countRows(wifiP, QStringLiteral("Password")) == 1, "wifi password once");
    check(wifiP.section(QStringLiteral("Wi-Fi")) != nullptr, "wifi section keeps provider title");

    const VaultItem alias = protonItem(R"json({
        "id": "a", "share_id": "share-1", "content": {"title": "Alias", "note": "fwd", "content": {"Alias": {"alias_email": "x@alias.me"}}}
    })json");
    check(alias.kind == ItemKind::Alias, "alias kind");
    const DetailPresentation aliasP = build(alias);
    const DetailRow* aliasEmail = findRow(aliasP, QStringLiteral("Alias email"));
    check(aliasEmail && aliasEmail->displayValue == QStringLiteral("x@alias.me"), "alias email row");
    const DetailSection* aliasNotes = aliasP.section(QStringLiteral("Notes"));
    check(aliasNotes && !aliasNotes->notesSensitive, "alias notes not secure-note sensitive");

    const VaultItem card = protonItem(R"json({
        "id": "c", "share_id": "share-1", "content": {"title": "Visa", "content": {"CreditCard": {
            "cardholder_name": "Ada", "card_type": "Visa", "number": "4111111111114321",
            "verification_number": "321", "expiration_date": "2030-04", "pin": "9999"}}}
    })json");
    check(card.kind == ItemKind::Card, "proton card kind");
    const DetailPresentation cardP = build(card);
    check(countRowsWithValue(cardP, QStringLiteral("4111111111114321")) == 1, "card number not duplicated");
    const DetailRow* number = findRow(cardP, QStringLiteral("Card number"));
    check(number && number->maskedValue.endsWith(QStringLiteral(" 4321")), "proton card last-4");
    const DetailRow* pin = findRow(cardP, QStringLiteral("Pin"));
    check(pin && pin->sensitive, "proton card pin stays as sensitive additional row");
    const DetailRow* expiration = findRow(cardP, QStringLiteral("Expiration"));
    check(expiration && expiration->displayValue == QStringLiteral("04/2030"), "proton card expiration normalized");
}

void testBitwardenCustomFields()
{
    VaultItem item;
    item.providerId = QStringLiteral("bitwarden");
    item.kind = ItemKind::Login;
    VaultCustomField text;
    text.name = QStringLiteral("Note");
    text.value = QStringLiteral("hello");
    VaultCustomField hidden;
    hidden.name = QStringLiteral("PIN");
    hidden.value = QStringLiteral("1234");
    hidden.typeCode = 1;
    VaultCustomField boolean;
    boolean.name = QStringLiteral("Enabled");
    boolean.value = QStringLiteral("true");
    boolean.typeCode = 2;
    VaultCustomField unnamed;
    unnamed.value = QStringLiteral("v");
    item.customFields = {text, hidden, boolean, unnamed};

    const DetailPresentation p = build(item);
    const DetailSection* custom = p.section(QStringLiteral("Custom fields"));
    check(custom && custom->rows.size() == 4, "custom fields section has every field");
    const DetailRow* pin = findRow(p, QStringLiteral("PIN"));
    check(pin && pin->sensitive && pin->copySensitive && pin->maskedValue == Bullet4, "hidden custom field masked");
    const DetailRow* enabled = findRow(p, QStringLiteral("Enabled"));
    check(enabled && enabled->displayValue == QStringLiteral("Yes") && enabled->rawValue == QStringLiteral("true"),
        "boolean custom field shows Yes, copies raw");
    check(findRow(p, QStringLiteral("Custom")) != nullptr, "unnamed custom field gets default label");
}

void testPresentationScrub()
{
    VaultItem item;
    item.kind = ItemKind::Login;
    item.password = QStringLiteral("pw");
    item.notes = QStringLiteral("n");
    DetailPresentation p = build(item);
    p.scrub();
    check(p.sections.isEmpty(), "presentation scrub clears sections");
}
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("peekpass-tests"));
    QCoreApplication::setApplicationName(QStringLiteral("vault-item-detail-tests"));

    QTemporaryDir settingsDirectory;
    check(settingsDirectory.isValid(), QStringLiteral("Could not create isolated settings directory."));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());
    AppSettings::setLanguage(QStringLiteral("en"));

    testItemKindMapping();
    testCanonicalItemAndScrub();
    testBitwardenParsing();
    testProtonParsingAndTotpPreference();
    testLoginPresentation();
    testSecureNotePresentation();
    testCardPresentation();
    testIdentityPresentation();
    testSshKeyPresentation();
    testProtonDuplicateSuppression();
    testAliasWifiCardProton();
    testBitwardenCustomFields();
    testPresentationScrub();

    QSettings().clear();
    if (failures == 0)
        std::printf("All vault item / detail model tests passed.\n");
    return failures == 0 ? 0 : 1;
}
