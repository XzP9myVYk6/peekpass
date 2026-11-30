#include "ItemDetailModel.h"

#include "I18n.h"

#include <QChar>
#include <QDateTime>
#include <QRegularExpression>
#include <QStringList>
#include <QtGlobal>

namespace ItemDetailModel
{
namespace
{
QString uiText(const char* ko, const char* en)
{
    // Same translation context the detail dialog always used.
    return I18n::translate("QuickWindow", en, ko);
}

QUrl normalizedItemUrl(const QString& value)
{
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty())
        return {};

    static const QRegularExpression schemeRegex(QStringLiteral("^[a-zA-Z][a-zA-Z0-9+.-]*:"));
    if (schemeRegex.match(trimmed).hasMatch())
        return QUrl(trimmed);

    return QUrl(QStringLiteral("https://") + trimmed);
}

bool matchesTitle(const QString& title, const char* ko, const char* en)
{
    return title == uiText(ko, en) || title == QLatin1String(en) || title == QString::fromUtf8(ko);
}

bool isMetadataProtonSection(const QString& title)
{
    return matchesTitle(title, "항목 데이터", "Item data")
        || matchesTitle(title, "Proton Pass 메타데이터", "Proton Pass metadata");
}

bool isPrimaryProtonSection(const QString& title, const VaultItem& item)
{
    switch (item.kind) {
    case ItemKind::Login:
        return title == item.type || matchesTitle(title, "로그인", "Login");
    case ItemKind::SecureNote:
        return title == item.type || matchesTitle(title, "보안 메모", "Secure note");
    case ItemKind::Card:
        return title == item.type || matchesTitle(title, "카드", "Card");
    case ItemKind::Identity:
        return title == item.type || matchesTitle(title, "신원", "Identity");
    case ItemKind::SshKey:
        return title == item.type || matchesTitle(title, "SSH 키", "SSH key");
    default:
        return false;
    }
}

// Proton fields already shown by the primary type card (or the Websites card).
bool isAlreadyRenderedPrimaryProtonField(const VaultDetailField& field, const VaultItem& item)
{
    const QString key = field.name.trimmed().toLower();
    switch (item.kind) {
    case ItemKind::Login:
        if (key == QStringLiteral("username") || key == QStringLiteral("password"))
            return true;
        if (key == QStringLiteral("totp uri"))
            return field.value == item.totp;
        if (key == QStringLiteral("email") && field.value == item.username)
            return true;
        return false;
    case ItemKind::Card:
        return key == QStringLiteral("cardholder name")
            || key == QStringLiteral("card type")
            || key == QStringLiteral("number")
            || key == QStringLiteral("verification number")
            || key == QStringLiteral("expiration date");
    case ItemKind::Identity:
        return key == QStringLiteral("first name")
            || key == QStringLiteral("middle name")
            || key == QStringLiteral("last name")
            || key == QStringLiteral("company")
            || key == QStringLiteral("email")
            || key == QStringLiteral("phone number")
            || key == QStringLiteral("street address")
            || key == QStringLiteral("city")
            || key == QStringLiteral("state or province")
            || key == QStringLiteral("zip or postal code")
            || key == QStringLiteral("country or region")
            || key == QStringLiteral("passport number")
            || key == QStringLiteral("license number")
            || key == QStringLiteral("social security number")
            || key == QStringLiteral("website")
            || key == QStringLiteral("personal website");
    case ItemKind::SshKey:
        return key == QStringLiteral("private key") || key == QStringLiteral("public key");
    default:
        return false;
    }
}

class SectionBuilder
{
public:
    explicit SectionBuilder(const QString& title)
    {
        m_section.title = title;
    }

    // Mirrors the dialog's historical addDetailRow(label, value, copyText, sensitive, suffix).
    void field(const QString& label,
        const QString& value,
        const QString& copyText = {},
        bool sensitive = false,
        int visibleSuffixLength = 0)
    {
        if (value.isEmpty() && copyText.isEmpty())
            return;

        DetailRow row;
        row.kind = RowKind::Field;
        row.label = label;
        row.rawValue = copyText.isEmpty() ? value : copyText;
        row.displayValue = compactLongToken(value, 36);
        row.sensitive = sensitive;
        row.visibleSuffixLength = sensitive ? visibleSuffixLength : 0;
        if (sensitive)
            row.maskedValue = maskedSecretValue(row.rawValue, visibleSuffixLength);
        if (!copyText.isEmpty()) {
            row.copyAction = CopyAction::CopyValue;
            row.copySensitive = sensitive;
        }
        m_section.rows.push_back(std::move(row));
    }

    void copyableField(const QString& label, const QString& value, bool sensitive = false, int suffix = 0)
    {
        field(label, value, value, sensitive, suffix);
    }

    void website(const QString& label, const QString& uri)
    {
        const QString trimmed = uri.trimmed();
        if (trimmed.isEmpty())
            return;

        DetailRow row;
        row.kind = RowKind::Website;
        row.label = label;
        row.displayValue = trimmed;
        row.rawValue = trimmed;
        row.openUrl = webUrlForItemUri(trimmed);
        row.copyAction = CopyAction::CopyValue;
        row.copySensitive = false;
        m_section.rows.push_back(std::move(row));
    }

    void liveTotp(const QString& label, const QString& secretOrUri, bool useItemFallback)
    {
        if (secretOrUri.trimmed().isEmpty())
            return;

        DetailRow row;
        row.kind = RowKind::LiveTotp;
        row.label = label;
        row.rawValue = secretOrUri;
        row.sensitive = true;
        row.copyAction = CopyAction::CopyTotpCode;
        row.copySensitive = true;
        row.totpUseItemFallback = useItemFallback;
        m_section.rows.push_back(std::move(row));
    }

    bool isEmpty() const { return m_section.rows.isEmpty(); }

    void emptyStatus(const QString& message)
    {
        if (isEmpty())
            field(uiText("상태", "Status"), message);
    }

    DetailSection take() { return std::move(m_section); }

private:
    DetailSection m_section;
};

void appendPrimarySection(const VaultItem& item, QVector<DetailSection>* sections, bool* primaryTotpRendered)
{
    switch (item.kind) {
    case ItemKind::Card: {
        SectionBuilder card(uiText("카드 정보", "Card details"));
        card.copyableField(uiText("카드 소유자", "Cardholder"), item.card.cardholderName);
        card.copyableField(uiText("브랜드", "Brand"), item.card.brand);
        card.copyableField(uiText("카드 번호", "Card number"), item.card.number, true, 4);
        QStringList expirationParts;
        if (!item.card.expirationMonth.isEmpty())
            expirationParts.push_back(item.card.expirationMonth);
        if (!item.card.expirationYear.isEmpty())
            expirationParts.push_back(item.card.expirationYear);
        card.copyableField(uiText("만료일", "Expiration"), expirationParts.join(QLatin1Char('/')));
        card.copyableField(uiText("보안 코드", "Security code"), item.card.securityCode, true);
        card.emptyStatus(uiText("카드 필드 없음", "No card fields"));
        sections->push_back(card.take());
        break;
    }
    case ItemKind::Identity: {
        const VaultIdentityData& identity = item.identity;
        SectionBuilder form(uiText("신원 정보", "Identity details"));
        form.copyableField(uiText("호칭", "Title"), identity.title);
        form.copyableField(uiText("이름", "First name"), identity.firstName);
        form.copyableField(uiText("중간 이름", "Middle name"), identity.middleName);
        form.copyableField(uiText("성", "Last name"), identity.lastName);
        form.copyableField(uiText("회사", "Company"), identity.company);
        form.copyableField(uiText("사용자 이름", "Username"), identity.username);
        form.copyableField(uiText("이메일", "Email"), identity.email);
        form.copyableField(uiText("전화번호", "Phone"), identity.phone);
        form.copyableField(uiText("주소 1", "Address 1"), identity.address1);
        form.copyableField(uiText("주소 2", "Address 2"), identity.address2);
        form.copyableField(uiText("주소 3", "Address 3"), identity.address3);
        form.copyableField(uiText("도시", "City"), identity.city);
        form.copyableField(uiText("주/도", "State / Province"), identity.state);
        form.copyableField(uiText("우편번호", "Postal code"), identity.postalCode);
        form.copyableField(uiText("국가", "Country"), identity.country);
        form.copyableField(uiText("주민/사회보장 번호", "Social security number"), identity.socialSecurityNumber, true, 4);
        form.copyableField(uiText("여권 번호", "Passport number"), identity.passportNumber, true, 4);
        form.copyableField(uiText("면허 번호", "License number"), identity.licenseNumber, true, 4);
        form.emptyStatus(uiText("신원 필드 없음", "No identity fields"));
        sections->push_back(form.take());
        break;
    }
    case ItemKind::SshKey: {
        SectionBuilder ssh(uiText("SSH 키", "SSH key"));
        ssh.copyableField(uiText("공개 키", "Public key"), item.sshKey.publicKey);
        ssh.copyableField(uiText("지문", "Fingerprint"), item.sshKey.fingerprint);
        ssh.copyableField(uiText("개인 키", "Private key"), item.sshKey.privateKey, true);
        ssh.emptyStatus(uiText("SSH 키 필드 없음", "No SSH key fields"));
        sections->push_back(ssh.take());
        break;
    }
    case ItemKind::Login: {
        SectionBuilder login(uiText("로그인 정보", "Login credentials"));
        login.copyableField(uiText("사용자 이름", "Username"), item.username);
        login.copyableField(uiText("비밀번호", "Password"), item.password, true);
        if (!item.totp.isEmpty()) {
            login.liveTotp(uiText("TOTP", "TOTP"), item.totp, true);
            *primaryTotpRendered = true;
        }
        login.emptyStatus(uiText("로그인 필드 없음", "No login fields"));
        sections->push_back(login.take());
        break;
    }
    default:
        break;
    }
}

void appendWebsitesSection(const VaultItem& item, QVector<DetailSection>* sections)
{
    if (item.uris.isEmpty())
        return;

    SectionBuilder websites(uiText("웹 사이트", "Websites"));
    for (int index = 0; index < item.uris.size(); ++index) {
        const QString label = item.uris.size() == 1
            ? QStringLiteral("URL")
            : QStringLiteral("URL %1").arg(index + 1);
        websites.website(label, item.uris.at(index));
    }
    if (!websites.isEmpty())
        sections->push_back(websites.take());
}

void appendCustomFieldsSection(const VaultItem& item, QVector<DetailSection>* sections)
{
    if (item.customFields.isEmpty())
        return;

    SectionBuilder custom(uiText("사용자 지정 필드", "Custom fields"));
    for (const VaultCustomField& field : item.customFields) {
        const bool sensitive = field.typeCode == 1;
        QString displayValue = field.value;
        if (field.typeCode == 2) {
            const bool enabled = field.value.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0;
            displayValue = enabled ? uiText("예", "Yes") : uiText("아니요", "No");
        }
        custom.field(field.name.isEmpty() ? uiText("사용자 지정", "Custom") : field.name,
            displayValue,
            field.value,
            sensitive);
    }
    if (!custom.isEmpty())
        sections->push_back(custom.take());
}

void appendProtonSections(const VaultItem& item, bool primaryTotpRendered, QVector<DetailSection>* sections)
{
    for (const VaultDetailSection& source : item.providerSections) {
        if (isMetadataProtonSection(source.title))
            continue;

        const bool primarySection = isPrimaryProtonSection(source.title, item);
        SectionBuilder section(primarySection ? uiText("추가 정보", "Additional details") : source.title);
        for (const VaultDetailField& field : source.fields) {
            if (primarySection && isAlreadyRenderedPrimaryProtonField(field, item))
                continue;
            if (field.totpSecret) {
                if (primaryTotpRendered && field.value == item.totp)
                    continue;
                section.liveTotp(field.name, field.value, false);
                continue;
            }
            if (field.website) {
                if (item.uris.contains(field.value.trimmed()))
                    continue;
                section.website(field.name, field.value);
                continue;
            }
            const int visibleTail = field.name.contains(QStringLiteral("number"), Qt::CaseInsensitive) ? 4 : 0;
            section.field(field.name, field.value, field.value, field.sensitive, visibleTail);
        }
        if (!section.isEmpty())
            sections->push_back(section.take());
    }
}

void appendNotesSection(const VaultItem& item, QVector<DetailSection>* sections)
{
    if (item.notes.isEmpty())
        return;

    DetailSection notes;
    notes.kind = SectionKind::Notes;
    notes.secureNote = item.kind == ItemKind::SecureNote;
    notes.title = notes.secureNote ? uiText("보안 메모", "Secure note") : uiText("메모", "Notes");
    notes.notesText = item.notes;
    notes.notesSensitive = notes.secureNote;
    sections->push_back(std::move(notes));
}

void appendMetadataSection(const VaultItem& item, QVector<DetailSection>* sections)
{
    SectionBuilder meta(uiText("메타데이터", "Metadata"));
    meta.field(uiText("유형", "Type"), item.type);
    meta.field(uiText("생성일", "Created"), formatTimestamp(item.creationDate));
    meta.field(uiText("수정일", "Updated"), formatTimestamp(item.revisionDate));
    if (!item.id.isEmpty()) {
        QString displayId = item.id;
        const int separator = displayId.indexOf(QChar(0x1f));
        if (separator > 0)
            displayId = displayId.mid(separator + 1);
        meta.copyableField(QStringLiteral("ID"), displayId);
    }
    meta.copyableField(uiText("폴더 ID", "Folder ID"), item.folderId);
    meta.copyableField(uiText("조직 ID", "Organization ID"), item.organizationId);
    meta.copyableField(uiText("컬렉션", "Collections"), item.collectionIds.join(QStringLiteral(", ")));
    sections->push_back(meta.take());
}
}

void DetailRow::scrub()
{
    scrubSecretString(displayValue);
    scrubSecretString(rawValue);
    scrubSecretString(maskedValue);
}

void DetailSection::scrub()
{
    for (DetailRow& row : rows)
        row.scrub();
    rows.clear();
    scrubSecretString(notesText);
}

const DetailSection* DetailPresentation::section(const QString& sectionTitle) const
{
    for (const DetailSection& candidate : sections) {
        if (candidate.title == sectionTitle)
            return &candidate;
    }
    return nullptr;
}

void DetailPresentation::scrub()
{
    for (DetailSection& candidate : sections)
        candidate.scrub();
    sections.clear();
}

DetailPresentation build(const VaultItem& item, const QString& fallbackTitle)
{
    DetailPresentation presentation;
    const bool protonPass = item.providerId == QStringLiteral("protonpass");
    presentation.title = item.name.isEmpty() ? fallbackTitle : item.name;
    presentation.providerName = protonPass ? QStringLiteral("Proton Pass") : QStringLiteral("Bitwarden");
    presentation.badge = item.type.isEmpty()
        ? presentation.providerName
        : QStringLiteral("%1 · %2").arg(presentation.providerName, item.type);

    bool primaryTotpRendered = false;
    appendPrimarySection(item, &presentation.sections, &primaryTotpRendered);
    appendWebsitesSection(item, &presentation.sections);
    // Proton custom fields are already part of its provider sections ("Extra fields").
    if (protonPass)
        appendProtonSections(item, primaryTotpRendered, &presentation.sections);
    else
        appendCustomFieldsSection(item, &presentation.sections);
    appendNotesSection(item, &presentation.sections);
    appendMetadataSection(item, &presentation.sections);
    return presentation;
}

QString maskedSecretValue(const QString& value, int visibleSuffixLength)
{
    if (value.isEmpty())
        return {};

    if (value.size() <= visibleSuffixLength)
        visibleSuffixLength = 0;

    const int hiddenLength = value.size() - visibleSuffixLength;
    const int maskLength = qBound(4, hiddenLength, 16);
    QString masked(maskLength, QChar(0x2022));
    if (visibleSuffixLength > 0)
        masked += QStringLiteral(" ") + value.right(visibleSuffixLength);
    return masked;
}

QString compactLongToken(const QString& value, int maxLength)
{
    const QString trimmed = value.trimmed();
    if (trimmed.size() <= maxLength || trimmed.contains(QLatin1Char(' ')) || trimmed.contains(QLatin1Char('\n')))
        return value;

    const int head = (maxLength - 1) / 2 + 2;
    const int tail = (maxLength - 1) - head;
    return trimmed.left(head) + QStringLiteral("…") + trimmed.right(tail);
}

QString formatTimestamp(const QString& rawTimestamp)
{
    const QString trimmed = rawTimestamp.trimmed();
    if (trimmed.isEmpty())
        return {};

    QDateTime dt = QDateTime::fromString(trimmed, Qt::ISODateWithMs);
    if (!dt.isValid())
        dt = QDateTime::fromString(trimmed, Qt::ISODate);
    if (!dt.isValid())
        return trimmed;

    return dt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QUrl webUrlForItemUri(const QString& value)
{
    const QUrl url = normalizedItemUrl(value);
    const QString scheme = url.scheme().toLower();
    if ((scheme != QStringLiteral("http") && scheme != QStringLiteral("https")) || url.host().isEmpty())
        return {};

    return url;
}
}
