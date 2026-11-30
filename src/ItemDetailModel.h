#pragma once

#include "VaultTypes.h"

#include <QString>
#include <QUrl>
#include <QVector>

// Pure (QtCore-only) Detail Presentation for a Vault Item.
//
// Owns every presentation rule of the detail view: which sections and rows exist and in what
// order, Proton Pass duplicate-field suppression, sensitive masking (incl. card last-4), and which
// action each row offers. ItemDetailDialog only turns a DetailPresentation into widgets and keeps
// widget interaction plus live TOTP refresh.
namespace ItemDetailModel
{
enum class RowKind
{
    Field,    // Plain or sensitive value
    Website,  // Clickable URI with optional "Open" + "Copy"
    LiveTotp  // TOTP secret/URI rendered as a live code with "Copy code"
};

enum class CopyAction
{
    None,
    CopyValue,   // Copy rawValue
    CopyTotpCode // Generate the current TOTP code from rawValue and copy it
};

struct DetailRow
{
    RowKind kind = RowKind::Field;
    QString label;
    // Unmasked visible text (long tokens compacted). For LiveTotp rows this is empty.
    QString displayValue;
    // Value revealed by "Show" and used by the copy action (secret / URI / TOTP secret).
    QString rawValue;
    // Text shown while hidden; only set when sensitive.
    QString maskedValue;
    bool sensitive = false;
    // Number of trailing characters kept visible while masked (card / document numbers use 4).
    int visibleSuffixLength = 0;
    CopyAction copyAction = CopyAction::None;
    // Whether the copied value must go through the sensitive clipboard path.
    bool copySensitive = false;
    // Website rows: http(s) URL to open, invalid when the URI is not a web address.
    QUrl openUrl;
    // LiveTotp rows: fall back to the provider CLI when the local secret cannot generate a code.
    bool totpUseItemFallback = false;

    bool isLiveTotp() const { return kind == RowKind::LiveTotp; }
    bool isClickableUri() const { return kind == RowKind::Website; }
    void scrub();
};

enum class SectionKind
{
    Fields,
    Notes
};

struct DetailSection
{
    SectionKind kind = SectionKind::Fields;
    QString title;
    QVector<DetailRow> rows;
    // Notes sections
    QString notesText;
    bool notesSensitive = false;
    bool secureNote = false;

    void scrub();
};

struct DetailPresentation
{
    QString title;
    QString providerName;
    QString badge;
    QVector<DetailSection> sections;

    const DetailSection* section(const QString& title) const;
    void scrub();
};

DetailPresentation build(const VaultItem& item, const QString& fallbackTitle = {});

// Pure helpers shared with the dialog.
QString maskedSecretValue(const QString& value, int visibleSuffixLength = 0);
QString compactLongToken(const QString& value, int maxLength = 34);
QString formatTimestamp(const QString& rawTimestamp);
QUrl webUrlForItemUri(const QString& value);
}
