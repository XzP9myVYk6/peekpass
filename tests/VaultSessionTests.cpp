#include "AppSettings.h"
#include "FakeVaultProvider.h"
#include "VaultSession.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>

#include <cstdlib>

namespace {
void check(bool ok, const char* error)
{
    if (!ok)
        qFatal("%s", error);
}

bool until(const std::function<bool()>& condition, int timeoutMs = 3000)
{
    QElapsedTimer elapsed;
    elapsed.start();
    do {
        QCoreApplication::processEvents();
        if (condition())
            return true;
        QThread::msleep(2);
    } while (elapsed.elapsed() < timeoutMs);
    return false;
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("peekpass-tests"));
    app.setApplicationName(QStringLiteral("vault-session"));
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    AppSettings::setPasswordManagerType(QStringLiteral("protonpass"));
    AppSettings::setAutoSyncIntervalMinutes(0);

    const auto proton = std::make_shared<FakeVaultState>();
    const auto bitwarden = std::make_shared<FakeVaultState>();
    VaultItem item;
    item.id = QStringLiteral("proton-item");
    proton->items.append(item);
    proton->status = VaultStatus::Unlocked;
    proton->listError = QStringLiteral("temporary list failure");
    item.id = QStringLiteral("bw-item");
    item.password = QStringLiteral("bw-password");
    item.totp = QStringLiteral("JBSWY3DPEHPK3PXP");
    bitwarden->items.append(item);
    bitwarden->status = VaultStatus::Unlocked;

    VaultSession session([&](const QString& id) {
        return std::make_unique<FakeVaultProvider>(id, id == QStringLiteral("protonpass") ? proton : bitwarden);
    }, {10000, 100, 400});
    int invalidations = 0;
    int foreground = 0;
    int syncs = 0;
    bool reset = false;
    QVector<VaultAuthStage> auth;
    QObject::connect(&session, &VaultSession::cacheInvalidated, [&] { ++invalidations; });
    QObject::connect(&session, &VaultSession::busyChanged, [&](bool busy) { foreground += busy; });
    QObject::connect(&session, &VaultSession::authRequired, [&](VaultAuthStage stage) { auth.append(stage); });
    QObject::connect(&session, &VaultSession::syncFinished, [&] { ++syncs; });
    QObject::connect(&session, &VaultSession::resetFinished, [&] { reset = true; });

    session.preload();
    check(until([&] { return invalidations == 1; }), "Failed preload retained vault data.");
    {
        QMutexLocker lock(&proton->mutex);
        proton->listError.clear();
    }
    check(until([&] { return session.ready(); }), "Automatic preload recovery did not reload the cache.");
    check(foreground == 0, "Preload recovery showed a busy state.");
    session.setVisible(true);
    {
        QMutexLocker lock(&proton->mutex);
        const int statusCalls = proton->statusCount;
        const int listCalls = proton->listCount;
        for (int reopen = 0; reopen < 3; ++reopen) {
            session.setVisible(false);
            session.setVisible(true);
            session.prepareOnShow();
        }
        check(!session.working() && session.ready(), "Cached reopening did foreground work.");
        check(proton->statusCount == statusCalls && proton->listCount == listCalls, "Reopen reloaded the provider.");
    }

    session.setVisible(false);
    session.sync(true);
    session.setVisible(true);
    session.prepareOnShow();
    check(session.ready() && foreground == 0, "Reopen promoted a silent sync.");
    check(until([&] { return syncs == 1; }), "Silent sync failed.");

    // A background sync or list failure on a ready cache (offline, server error) keeps
    // serving the cached items and reports the error instead of wiping them.
    const int invalidationsBeforeRefreshFail = invalidations;
    int errors = 0;
    QObject::connect(&session, &VaultSession::errorOccurred, [&] { ++errors; });
    {
        QMutexLocker lock(&proton->mutex);
        proton->listError = QStringLiteral("transient refresh list failure");
    }
    session.setVisible(false);
    session.sync(true);
    check(until([&] { return errors == 1 && !session.working(); }), "Background sync failure was not reported.");
    check(invalidations == invalidationsBeforeRefreshFail && session.ready() && !session.items().isEmpty(),
        "Background list failure dropped the cached items.");
    {
        QMutexLocker lock(&proton->mutex);
        proton->listError.clear();
        proton->syncError = QStringLiteral("transient sync failure");
    }
    session.sync(true);
    check(until([&] { return errors == 2 && !session.working(); }), "Background bw sync failure was not reported.");
    check(invalidations == invalidationsBeforeRefreshFail && session.ready(), "Sync failure dropped the cache.");

    // An unreadable status (CLI timeout) is not a lock: keep the cache.
    {
        QMutexLocker lock(&proton->mutex);
        proton->syncError.clear();
        proton->status = VaultStatus::Unknown;
    }
    session.refresh(VaultSession::Presentation::Silent);
    check(until([&] { return !session.working(); }), "Unknown status refresh did not settle.");
    check(invalidations == invalidationsBeforeRefreshFail && session.ready() && !session.items().isEmpty(),
        "Unknown status dropped the cached items.");
    {
        QMutexLocker lock(&proton->mutex);
        proton->status = VaultStatus::Unlocked;
    }
    session.setVisible(true);
    {
        QMutexLocker lock(&proton->mutex);
        proton->status = VaultStatus::Locked;
    }
    session.sync(true);
    check(until([&] { return !auth.isEmpty(); }), "External lock did not request unlock.");
    check(auth.last() == VaultAuthStage::Unlock && !session.ready() && session.items().isEmpty(),
        "External lock retained the snapshot.");
    session.unlock(QStringLiteral("fake-master"));
    check(until([&] { return session.ready() && syncs == 2; }), "Unlock did not resume pending sync.");

    {
        QMutexLocker lock(&proton->mutex);
        proton->status = VaultStatus::Unauthenticated;
    }
    session.refresh(VaultSession::Presentation::Silent);
    check(until([&] { return auth.size() == 2; }), "External logout did not request login.");
    check(auth.last() == VaultAuthStage::Login && !session.ready(), "External logout retained the snapshot.");
    session.login({{}, QStringLiteral("fake@example.com"), QStringLiteral("fake-master"), {}, {}});
    check(until([&] { return session.ready(); }), "Login did not load the snapshot.");

    {
        QMutexLocker lock(&proton->mutex);
        session.sync(true);
        AppSettings::setPasswordManagerType(QStringLiteral("bitwarden"));
        check(session.reloadSettings(), "Provider switch was ignored.");
        check(!session.ready() && session.items().isEmpty(), "Provider switch retained the previous snapshot.");
        session.prepareOnShow();
    }
    check(until([&] { return session.ready(); }), "New provider snapshot did not load.");
    check(session.items().size() == 1 && session.items().first().id == QStringLiteral("bw-item") && syncs == 2,
        "A stale result escaped the previous provider generation.");

    session.setVisible(false);
    check(!until([&] { return !session.ready(); }, 600), "Default settings expired a hidden snapshot.");
    session.setVisible(true);
    session.prepareOnShow();
    check(session.ready() && !session.working(), "Default settings reloaded the snapshot on reopen.");

    AppSettings::setClearHiddenVaultCacheEnabled(true);
    session.reloadSettings();
    session.setVisible(false);
    AppSettings::setClearHiddenVaultCacheEnabled(false);
    session.reloadSettings();
    check(!until([&] { return !session.ready(); }, 600), "Disabling cache expiry did not cancel the timer.");

    AppSettings::setClearHiddenVaultCacheEnabled(true);
    session.reloadSettings();
    check(until([&] { return !session.ready(); }), "Hidden snapshot did not expire.");
    session.setVisible(true);
    session.prepareOnShow();
    check(until([&] { return session.ready(); }), "Expired snapshot did not reload.");

    // A sync requested while another load runs is queued, not dropped.
    {
        int syncCallsBefore = 0;
        {
            QMutexLocker lock(&bitwarden->mutex);
            syncCallsBefore = bitwarden->syncCount;
        }
        const int syncsBefore = syncs;
        {
            QMutexLocker lock(&bitwarden->mutex);
            session.refresh(VaultSession::Presentation::Silent);
            check(session.working(), "Refresh did not start a load.");
            session.sync(true);
        }
        check(until([&] { return syncs == syncsBefore + 1 && !session.working(); }),
            "Sync requested during a load was dropped.");
        QMutexLocker lock(&bitwarden->mutex);
        check(bitwarden->syncCount == syncCallsBefore + 1, "Queued sync did not reach the provider once.");
    }

    // Forgetting secrets keeps the item list but drops passwords and TOTP seeds.
    {
        AppSettings::setClearHiddenVaultCacheEnabled(false);
        session.reloadSettings();
        check(session.items().size() == 1 && session.items().first().password == QStringLiteral("bw-password"),
            "Fixture item lost its password before scrubbing.");
        session.scrubSecrets();
        const VaultItem& scrubbed = session.items().first();
        check(session.ready() && scrubbed.name == item.name && scrubbed.id == QStringLiteral("bw-item"),
            "Scrubbing secrets dropped the item.");
        check(scrubbed.password.isEmpty() && scrubbed.totp.isEmpty() && scrubbed.secretsScrubbed,
            "Scrubbing left secrets in memory.");
        check(scrubbed.hasPassword() && scrubbed.hasTotp(), "Scrubbed item forgot which secrets it had.");

        // Items loaded while hidden after a scrub stay scrubbed; showing the window lifts that.
        session.setVisible(false);
        session.scrubSecrets();
        session.sync(true);
        check(until([&] { return !session.working(); }), "Hidden sync after scrubbing did not settle.");
        check(session.items().first().password.isEmpty(), "Hidden reload restored secrets after scrubbing.");
        session.setVisible(true);
        session.sync(true);
        check(until([&] { return !session.working(); }), "Visible sync did not settle.");
        check(session.items().first().password == QStringLiteral("bw-password") && !session.items().first().secretsScrubbed,
            "Visible reload did not restore secrets.");
    }

    const int beforeLock = invalidations;
    bool locked = false;
    session.lock([&](bool success, const QString&) { locked = success; });
    check(invalidations == beforeLock + 1 && !locked, "Lock did not invalidate immediately and settle asynchronously.");
    check(until([&] { return locked; }), "Lock did not settle.");
    bool loggedOut = false;
    session.logout({}, [&](bool success, const QString&) { loggedOut = success; });
    check(invalidations == beforeLock + 2 && !loggedOut, "Logout did not invalidate immediately and settle asynchronously.");
    check(until([&] { return loggedOut; }), "Logout did not settle.");
    {
        QMutexLocker lock(&bitwarden->mutex);
        bitwarden->externalLoginSupported = true;
    }
    bool browserStarted = false;
    QObject::connect(&session, &VaultSession::externalLoginStarted, [&] { browserStarted = true; });
    session.startExternalLogin();
    check(until([&] { return browserStarted; }), "External login did not start after intentional logout.");
    session.refresh();
    check(until([&] { return session.ready(); }), "External login verification did not reload the snapshot.");
    session.resetAll();
    check(until([&] { return reset; }), "Reset never settled.");
    {
        QMutexLocker lock(&bitwarden->mutex);
        check(bitwarden->lockCount == 1 && bitwarden->logoutCount >= 2, "Lifecycle did not reach the active provider.");
    }

    // The hidden-secret timer scrubs on its own and never runs while visible.
    {
        const auto state = std::make_shared<FakeVaultState>();
        VaultItem secretItem;
        secretItem.id = QStringLiteral("timer-item");
        secretItem.password = QStringLiteral("timer-password");
        state->items.append(secretItem);
        state->status = VaultStatus::Unlocked;
        VaultSession::Timing timing;
        timing.secretRetentionMs = 200;
        VaultSession timed([&](const QString& id) { return std::make_unique<FakeVaultProvider>(id, state); }, timing);
        timed.preload();
        check(until([&] { return timed.ready(); }), "Timed session did not load.");
        timed.setVisible(true);
        check(!until([&] { return timed.items().first().secretsScrubbed; }, 400), "Secrets were scrubbed while visible.");
        timed.setVisible(false);
        check(until([&] { return timed.items().first().secretsScrubbed; }), "Hidden secrets were not scrubbed.");
        check(timed.ready() && timed.items().first().password.isEmpty(), "Secret timer dropped the cache.");
    }
    return EXIT_SUCCESS;
}
