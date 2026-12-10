#include "ItemAction.h"

#include "AppSettings.h"
#include "TotpGenerator.h"

#include <QCoreApplication>
#include <QPointer>

namespace {
struct PrimaryCopyValue
{
    QString text;
    bool sensitive = false;
};

PrimaryCopyValue primaryCopyValue(const VaultItem& item)
{
    if (!item.username.isEmpty())
        return {item.username, false};

    if (item.kind == ItemKind::SecureNote && !item.notes.isEmpty())
        return {item.notes, true};
    if (item.kind == ItemKind::Card && !item.card.number.isEmpty())
        return {item.card.number, true};
    if (item.kind == ItemKind::Identity) {
        if (!item.identity.username.isEmpty())
            return {item.identity.username, false};
        if (!item.identity.email.isEmpty())
            return {item.identity.email, false};
    }
    if (item.kind == ItemKind::SshKey && !item.sshKey.publicKey.isEmpty())
        return {item.sshKey.publicKey, false};

    return {};
}

}

void ItemAction::wipeClipboard()
{
    m_clipboard.wipe();
}

bool ItemAction::hasPrimaryValue(const VaultItem& item)
{
    // A scrubbed card no longer holds its number; copying fetches it again.
    return !primaryCopyValue(item).text.isEmpty()
        || (item.secretsScrubbed && item.kind == ItemKind::Card);
}

ItemAction::ItemAction(VaultSession& session, int expiryMs)
    : m_session(session)
    , m_clipboard(expiryMs)
{
    connect(&session, &VaultSession::cacheInvalidated, &m_clipboard, &SecureClipboard::wipe);
}

void ItemAction::execute(Request request, Completion completion)
{
    m_session.verifyBeforeAction(AppSettings::verifySessionBeforeCopyEnabled(),
        [self = QPointer<ItemAction>(this), request = std::move(request),
            completion = std::move(completion)](VaultSession::Verification status, const QString& error) mutable {
            if (!self) {
                scrubSecretString(request.value);
                return;
            }
            if (status != VaultSession::Verification::Verified) {
                scrubSecretString(request.value);
                Result result;
                result.outcome = status == VaultSession::Verification::RequiresAuth
                    ? Outcome::RequiresAuth : Outcome::Failed;
                result.error = error;
                completion(result);
                return;
            }
            self->resolve(std::move(request), std::move(completion));
        });
}

void ItemAction::resolve(Request request, Completion completion)
{
    const auto* cached = m_session.item(request.itemId);
    const auto field = request.field;
    struct Resolution {
        QString text;
        Result result;

        ~Resolution()
        {
            scrubSecretString(text);
            result.item.scrub();
        }
    };
    auto resolved = std::make_shared<Resolution>();
    resolved->result.sensitive = field == Field::Password || field == Field::Totp
        || (field == Field::RawText && request.sensitive);

    auto settle = [this, resolved, field, completion = std::move(completion)](bool current) {
        auto& result = resolved->result;
        if (current && result.error.isEmpty()) {
            const bool succeeded = field == Field::DetailItem
                ? !result.item.id.isEmpty()
                : m_clipboard.write(resolved->text, result.sensitive);
            if (succeeded)
                result.outcome = Outcome::Succeeded;
            else
                result.error = QCoreApplication::translate("QuickWindow", "No value available.");
        }
        if (!current) {
            result.item.scrub();
            result.item = {};
            result.error.clear();
        }
        scrubSecretString(resolved->text);
        completion(result);
    };

    // Scrubbed cache entries no longer hold secrets: ask the provider instead.
    if (cached && cached->secretsScrubbed
        && (field == Field::Password || field == Field::DetailItem
            || (field == Field::Username && primaryCopyValue(*cached).text.isEmpty()))) {
        cached = nullptr;
    }

    switch (field) {
    case Field::RawText:
        resolved->text = std::move(request.value);
        break;
    case Field::Password:
        if (cached)
            resolved->text = cached->password;
        break;
    case Field::Username:
        if (cached) {
            auto primary = primaryCopyValue(*cached);
            resolved->text = std::move(primary.text);
            resolved->result.sensitive = primary.sensitive;
        } else {
            resolved->result.sensitive = false;
        }
        break;
    case Field::Totp:
        if (request.value.isEmpty() && cached && request.allowTotpFallback)
            request.value = cached->totp;
        resolved->text = TotpGenerator::generateTotpCode(request.value, &resolved->result.error);
        scrubSecretString(request.value);
        if (resolved->text.isEmpty() && request.allowTotpFallback) {
            resolved->result.error.clear();
            cached = nullptr;
        }
        break;
    case Field::DetailItem:
        if (cached)
            resolved->result.item = *cached;
        break;
    }

    if (cached || field == Field::RawText
        || (field == Field::Totp && (!resolved->text.isEmpty() || !request.allowTotpFallback))) {
        settle(true);
        return;
    }

    m_session.runAction([resolved, field, id = std::move(request.itemId)](PasswordManager& manager) {
        auto* error = &resolved->result.error;
        switch (field) {
        case Field::Password: resolved->text = manager.getPassword(id, error); break;
        case Field::Username: {
            VaultItem item = manager.getItem(id, error);
            auto primary = primaryCopyValue(item);
            resolved->text = std::move(primary.text);
            resolved->result.sensitive = primary.sensitive;
            item.scrub();
            break;
        }
        case Field::Totp: resolved->text = manager.getTotp(id, error); break;
        case Field::DetailItem: resolved->result.item = manager.getItem(id, error); break;
        case Field::RawText: break;
        }
    }, [self = QPointer<ItemAction>(this), settle = std::move(settle)](bool current) {
        if (self)
            settle(current);
    });
}
