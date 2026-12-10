#include "AppSettings.h"
#include "FakeVaultProvider.h"
#include "ItemAction.h"

#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QMimeData>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>

namespace {
void check(bool ok, const char* error)
{
    if (!ok)
        qFatal("%s", error);
}

void spinUntil(const std::function<bool()>& condition, const char* error)
{
    QElapsedTimer elapsed;
    elapsed.start();
    do {
        QCoreApplication::processEvents();
        if (condition())
            return;
        QThread::msleep(2);
    } while (elapsed.elapsed() < 3000);
    qFatal("%s", error);
}
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("peekpass-tests"));
    app.setApplicationName(QStringLiteral("item-action"));
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    AppSettings::setPasswordManagerType(QStringLiteral("protonpass"));
    AppSettings::setAutoSyncIntervalMinutes(0);

    const auto state = std::make_shared<FakeVaultState>();
    state->status = VaultStatus::Unlocked;
    VaultItem item;
    item.id = QStringLiteral("login");
    item.password = QStringLiteral("fake-password");
    item.username = QStringLiteral("fake-user");
    item.totp = QStringLiteral("JBSWY3DPEHPK3PXP");
    state->items.append(item);
    item.id = QStringLiteral("fallback");
    item.totp.clear();
    state->items.append(item);
    state->totpCodes.insert(item.id, QStringLiteral("111222"));

    VaultSession session([state](const QString& id) { return std::make_unique<FakeVaultProvider>(id, state); });
    session.prepareOnShow();
    spinUntil([&] { return session.ready(); }, "Snapshot did not load.");
    ItemAction actions(session, 200);
    auto* clipboard = QApplication::clipboard();
    using Field = ItemAction::Field;
    using Outcome = ItemAction::Outcome;
    int settled = 0;
    Outcome last = Outcome::Failed;
    auto complete = [&](const ItemAction::Result& result) {
        ++settled;
        last = result.outcome;
    };
    const QString id = QStringLiteral("login");
    const ItemAction::Request password{id, Field::Password, {}, true, true};

    AppSettings::setVerifySessionBeforeCopyEnabled(false);
    actions.execute(password, complete);
    check(settled == 1 && last == Outcome::Succeeded && clipboard->text() == QStringLiteral("fake-password"),
        "Cached copy did not settle immediately.");
    const auto* mime = clipboard->mimeData();
    for (const QString& name : {QStringLiteral("ExcludeClipboardContentFromMonitorProcessing"),
             QStringLiteral("CanIncludeInClipboardHistory"), QStringLiteral("CanUploadToCloudClipboard")}) {
        check(mime->hasFormat(QStringLiteral("application/x-qt-windows-mime;value=\"%1\"").arg(name)),
            "Clipboard is missing a Windows privacy marker.");
    }
    check(mime->hasFormat(QStringLiteral("x-kde-passwordManagerHint")), "Clipboard is missing the KDE privacy marker.");
    spinUntil([&] { return clipboard->text().isEmpty(); }, "Sensitive write did not expire.");

    AppSettings::setVerifySessionBeforeCopyEnabled(true);
    clipboard->setText(QStringLiteral("sentinel"));
    actions.execute(password, complete);
    check(settled == 1 && clipboard->text() == QStringLiteral("sentinel"), "Strict copy settled before live verification.");
    spinUntil([&] { return settled == 2; }, "Strict copy did not settle.");
    check(last == Outcome::Succeeded && clipboard->text() == QStringLiteral("fake-password"), "Strict copy failed.");
    clipboard->setText(QStringLiteral("fake-password")); // Same text, different owner.
    QElapsedTimer expiry;
    expiry.start();
    spinUntil([&] { return expiry.elapsed() >= 250; }, "Expiry did not elapse.");
    check(clipboard->text() == QStringLiteral("fake-password"), "Expiration clobbered user clipboard content.");

    actions.execute({id, Field::Totp, {}, true, true}, complete);
    spinUntil([&] { return settled == 3; }, "Local TOTP did not settle.");
    check(last == Outcome::Succeeded && clipboard->text().size() == 6, "Local TOTP did not reach the clipboard.");
    {
        QMutexLocker lock(&state->mutex);
        check(state->totpCount == 0, "Local TOTP used the provider fallback.");
    }
    actions.execute({QStringLiteral("fallback"), Field::Totp, {}, true, true}, complete);
    spinUntil([&] { return settled == 4; }, "Fallback TOTP did not settle.");
    check(last == Outcome::Succeeded && clipboard->text() == QStringLiteral("111222"), "Provider TOTP was not used.");

    actions.execute({QStringLiteral("absent"), Field::Password, {}, true, true}, complete);
    spinUntil([&] { return settled == 5; }, "Missing field did not settle.");
    check(last == Outcome::Failed && clipboard->text() == QStringLiteral("111222"), "Missing field claimed success or wrote to clipboard.");

    // After secrets are scrubbed from the cache, copying fetches them from the provider again.
    AppSettings::setVerifySessionBeforeCopyEnabled(false);
    session.scrubSecrets();
    check(session.item(id) && session.item(id)->password.isEmpty(), "Scrub left the cached password.");
    actions.execute(password, complete);
    spinUntil([&] { return settled == 6; }, "Scrubbed password copy did not settle.");
    check(last == Outcome::Succeeded && clipboard->text() == QStringLiteral("fake-password"),
        "Scrubbed password was not fetched from the provider.");
    {
        QMutexLocker lock(&state->mutex);
        state->totpCodes.insert(id, QStringLiteral("333444"));
    }
    actions.execute({id, Field::Totp, {}, true, true}, complete);
    spinUntil([&] { return settled == 7; }, "Scrubbed TOTP copy did not settle.");
    check(last == Outcome::Succeeded && clipboard->text() == QStringLiteral("333444"),
        "Scrubbed TOTP was not fetched from the provider.");
    check(session.item(id)->password.isEmpty(), "Fetching a secret restored it into the cache.");
    AppSettings::setVerifySessionBeforeCopyEnabled(true);

    {
        QMutexLocker lock(&state->mutex);
        state->status = VaultStatus::Locked;
    }
    actions.execute(password, complete);
    check(settled == 7, "Locked action settled synchronously in strict mode.");
    spinUntil([&] { return settled == 8; }, "Locked action did not settle.");
    check(last == Outcome::RequiresAuth && !session.ready() && clipboard->text().isEmpty(),
        "External lock allowed copy or retained the owned clipboard.");
    return 0;
}
