#include "VaultSession.h"

#include "AppSettings.h"

#include <QFutureWatcher>
#include <QSemaphore>
#include <QtConcurrent/QtConcurrentRun>

#include <type_traits>

template<typename Work, typename Done>
void VaultSession::run(Work work, Done done)
{
    using Value = std::invoke_result_t<Work, PasswordManager&>;
    const auto manager = m_manager;
    const auto generation = m_generation;
    auto* watcher = new QFutureWatcher<Value>(this);
    connect(watcher, &QFutureWatcher<Value>::finished, this,
        [this, watcher, generation, done = std::move(done)]() mutable {
            auto value = watcher->future().takeResult();
            watcher->deleteLater();
            done(generation == m_generation, std::move(value));
        });
    watcher->setFuture(QtConcurrent::run(&m_pool, [manager, work = std::move(work)]() mutable {
        return work(*manager);
    }));
}

VaultSession::VaultSession(PasswordManager::ProviderFactory factory)
    : VaultSession(std::move(factory), Timing{})
{
}

VaultSession::VaultSession(PasswordManager::ProviderFactory factory, Timing timing)
    : m_factory(std::move(factory))
{
    m_pool.setMaxThreadCount(1);
    reloadSettings();
    m_recovery.setSingleShot(true);
    m_recovery.setInterval(timing.recoveryMs);
    connect(&m_recovery, &QTimer::timeout, this, [this] {
        if (!m_ready && !m_lockedIntentionally)
            load(Presentation::Silent, false);
    });
    m_retention.setSingleShot(true);
    m_retention.setInterval(timing.hiddenRetentionMs);
    connect(&m_retention, &QTimer::timeout, this, [this] { invalidate(); });
    connect(&m_autoSync, &QTimer::timeout, this, [this] { load(Presentation::Silent, true); });
    connect(&m_statusTimer, &QTimer::timeout, this, [this] {
        if (m_ready && !m_working && !m_verifying)
            refresh(Presentation::Silent);
    });
    m_statusTimer.start(timing.statusMs);
}

VaultSession::~VaultSession()
{
    for (auto& item : m_items)
        item.scrub();
}

void VaultSession::invalidate(Verification reason)
{
    ++m_generation;
    m_ready = false;
    m_autoSync.stop();
    m_retention.stop();
    for (auto& item : m_items)
        item.scrub();
    m_items.clear();
    auto callbacks = std::move(m_pendingActions);
    m_pendingActions.clear();
    m_verifying = false;
    m_working = false;
    m_authenticating = false;
    m_syncing = false;
    emit cacheInvalidated();
    emit busyChanged(false, {});
    if (!callbacks.isEmpty()) {
        QTimer::singleShot(0, this, [callbacks = std::move(callbacks), reason] {
            for (const auto& callback : callbacks)
                callback(reason, {});
        });
    }
}

bool VaultSession::reloadSettings()
{
    if (m_resetting)
        return false;
    m_clearHiddenVaultCache = AppSettings::clearHiddenVaultCacheEnabled();
    const QString id = PasswordManager::configuredProviderId();
    const bool changed = !m_manager || m_manager->providerId() != id;
    if (changed) {
        if (m_manager) {
            invalidate();
            m_identity = {};
            m_recovery.stop();
            m_lockedIntentionally = false;
            m_endingSession = false;
            m_syncAfterAuth = false;
        }
        m_manager = m_factory
            ? std::make_shared<PasswordManager>(m_factory(id), m_factory)
            : std::make_shared<PasswordManager>(id);
    }
    const auto manager = m_manager;
    m_pool.start([manager] {
        manager->reloadSettings();
        manager->applySessionStoragePreference();
    });
    updateRetentionTimer();
    restartAutoSync();
    return changed;
}

void VaultSession::setVisible(bool visible)
{
    if (m_visible == visible)
        return;
    m_visible = visible;
    updateRetentionTimer();
}

void VaultSession::updateRetentionTimer()
{
    if (!m_clearHiddenVaultCache || m_visible || !m_ready)
        m_retention.stop();
    else if (!m_retention.isActive())
        m_retention.start();
}

void VaultSession::prepareOnShow()
{
    if (m_endingSession)
        return;
    m_lockedIntentionally = false;
    m_recovery.stop();
    if (!m_ready)
        load(Presentation::Interactive, false);
}

void VaultSession::preload()
{
    if (m_ready || m_lockedIntentionally || m_resetting)
        return;
    load(Presentation::Startup, false);
}

void VaultSession::refresh(Presentation presentation)
{
    if (presentation == Presentation::Interactive && !m_endingSession)
        m_lockedIntentionally = false;
    load(presentation, false);
}

void VaultSession::resume()
{
    if (m_lockedIntentionally)
        return;
    if (m_ready)
        load(Presentation::Silent, true);
    else
        load(Presentation::Silent, false);
}

void VaultSession::sync(bool quiet)
{
    if (m_endingSession)
        return;
    m_lockedIntentionally = false;
    load(quiet ? Presentation::Silent : Presentation::Interactive, true, true);
}

void VaultSession::restartAutoSync()
{
    const int minutes = AppSettings::autoSyncIntervalMinutes();
    if (minutes > 0 && m_ready)
        m_autoSync.start(minutes * 60000);
    else
        m_autoSync.stop();
}

void VaultSession::publishStatus(const Result& result, Presentation presentation)
{
    if (result.status.status == VaultStatus::Unlocked && result.available)
        return;
    if (presentation != Presentation::Silent || m_visible) {
        if (!result.available || result.status.status == VaultStatus::Unauthenticated)
            emit authRequired(VaultAuthStage::Login, presentation, result.error);
        else if (result.status.status == VaultStatus::Locked)
            emit authRequired(VaultAuthStage::Unlock, presentation, result.error);
        else if (presentation != Presentation::Silent)
            emit errorOccurred(result.error.isEmpty()
                    ? m_manager->activityText(VaultActivity::StatusUnavailable)
                    : result.error, false);
    }
    if (!m_lockedIntentionally && (presentation == Presentation::Silent
            || result.status.status == VaultStatus::Unknown))
        m_recovery.start();
}

void VaultSession::load(Presentation presentation, bool sync, bool notifySync)
{
    if (m_resetting || m_lockedIntentionally || m_endingSession)
        return;
    if (m_working) {
        if (!m_ready && !m_authenticating && presentation == Presentation::Interactive) {
            if (m_presentation == presentation)
                return;
            m_presentation = presentation;
            emit busyChanged(true, m_manager->activityText(VaultActivity::Preparing));
        }
        return;
    }
    m_working = true;
    m_syncing = notifySync;
    m_presentation = presentation;
    if (presentation == Presentation::Interactive)
        emit busyChanged(true, m_manager->activityText(sync ? VaultActivity::Syncing : VaultActivity::Preparing));

    run([ready = m_ready, sync](PasswordManager& manager) {
        Result result;
        result.available = ready || manager.isAvailable(&result.error);
        if (!result.available)
            return result;
        result.status = manager.statusInfo(&result.error);
        if (result.status.status != VaultStatus::Unlocked) {
            if (result.status.status != VaultStatus::Unknown)
                manager.clearSession();
            return result;
        }
        if (sync && !manager.sync(&result.error)) {
            if (result.error.isEmpty())
                result.error = manager.activityText(VaultActivity::StatusUnavailable);
            return result;
        }
        if (!ready || sync)
            result.items = manager.listItems(&result.error);
        return result;
    }, [this, sync, notifySync, hadItems = m_ready](bool current, Result result) {
        if (!current) {
            for (auto& item : result.items)
                item.scrub();
            return;
        }
        const auto presentation = m_presentation;
        m_working = false;
        m_syncing = false;
        if (presentation == Presentation::Interactive)
            emit busyChanged(false, {});
        if (result.status.status != VaultStatus::Unlocked || !result.available) {
            invalidate(result.status.status == VaultStatus::Unknown && result.available
                ? Verification::Failed : Verification::RequiresAuth);
            m_identity = result.status;
            m_syncAfterAuth = m_syncAfterAuth || notifySync;
            publishStatus(result, presentation);
            return;
        }
        if (!result.error.isEmpty()) {
            for (auto& item : result.items)
                item.scrub();
            invalidate();
            if (presentation != Presentation::Interactive)
                m_recovery.start();
            if (presentation == Presentation::Interactive || notifySync)
                emit errorOccurred(result.error, presentation != Presentation::Interactive);
            return;
        }
        const bool accountChanged = (m_ready && (m_identity.userEmail != result.status.userEmail
            || m_identity.serverUrl != result.status.serverUrl));
        if (accountChanged) {
            for (auto& item : result.items)
                item.scrub();
            invalidate();
            m_identity = result.status;
            load(presentation, sync, notifySync);
            return;
        }
        m_identity = result.status;
        m_recovery.stop();
        if (!hadItems || sync) {
            for (auto& item : m_items)
                item.scrub();
            m_items = std::move(result.items);
            m_ready = true;
            updateRetentionTimer();
            restartAutoSync();
            emit itemsUpdated();
        }
        if (notifySync) {
            m_syncAfterAuth = false;
            emit syncFinished();
        } else if (m_syncAfterAuth) {
            m_syncAfterAuth = false;
            load(presentation, true, true);
        }
    });
}

void VaultSession::verifyBeforeAction(bool strict, VerificationCallback callback)
{
    if (!strict && m_ready && !m_resetting) {
        if (!m_working && !m_verifying)
            refresh(Presentation::Silent);
        callback(Verification::Verified, {});
        return;
    }
    if (m_resetting || m_authenticating || m_lockedIntentionally) {
        QTimer::singleShot(0, this, [callback = std::move(callback)] {
            callback(Verification::RequiresAuth, {});
        });
        return;
    }
    m_pendingActions.push_back(std::move(callback));
    if (m_verifying)
        return;
    m_verifying = true;
    run([](PasswordManager& manager) {
        Result result;
        result.status = manager.statusInfo(&result.error);
        if (result.status.status == VaultStatus::Locked || result.status.status == VaultStatus::Unauthenticated)
            manager.clearSession();
        return result;
    }, [this](bool current, const Result& result) {
        if (!current)
            return;
        m_verifying = false;
        auto callbacks = std::move(m_pendingActions);
        m_pendingActions.clear();
        auto outcome = Verification::Verified;
        if (result.status.status != VaultStatus::Unlocked) {
            outcome = result.status.status == VaultStatus::Unknown ? Verification::Failed : Verification::RequiresAuth;
            invalidate();
            m_identity = result.status;
            publishStatus(result, Presentation::Interactive);
        } else if (!result.error.isEmpty()) {
            outcome = Verification::Failed;
            invalidate();
        } else if (m_ready && (m_identity.userEmail != result.status.userEmail
                       || m_identity.serverUrl != result.status.serverUrl)) {
            outcome = Verification::Failed;
            invalidate();
            refresh(Presentation::Interactive);
        }
        const auto generation = m_generation;
        for (const auto& callback : callbacks)
            callback(generation == m_generation ? outcome : Verification::Failed, result.error);
    });
}

void VaultSession::runAction(std::function<void(PasswordManager&)> work, std::function<void(bool)> done)
{
    run([work = std::move(work)](PasswordManager& manager) {
        work(manager);
        return true;
    }, [done = std::move(done)](bool current, bool) { done(current); });
}

void VaultSession::authenticate(VaultActivity activity, std::function<QString(PasswordManager&)> operation)
{
    if (m_authenticating || m_resetting || m_endingSession)
        return;
    if (m_working || m_verifying)
        invalidate();
    m_working = true;
    m_authenticating = true;
    emit busyChanged(true, m_manager->activityText(activity));
    run(std::move(operation), [this](bool current, const QString& error) {
        if (!current)
            return;
        m_working = false;
        m_authenticating = false;
        emit busyChanged(false, {});
        emit authenticationFinished(error.isEmpty());
        if (!error.isEmpty()) {
            emit errorOccurred(error, false);
            return;
        }
        m_lockedIntentionally = false;
        const bool sync = m_syncAfterAuth;
        m_syncAfterAuth = false;
        invalidate();
        load(Presentation::Interactive, sync, sync);
    });
}

void VaultSession::login(VaultCredentials credentials)
{
    authenticate(VaultActivity::LoggingIn, [credentials = std::move(credentials)](PasswordManager& manager) mutable {
        QString error;
        const bool ok = manager.loginWithCredentials(credentials, &error);
        scrubSecretString(credentials.password);
        scrubSecretString(credentials.twoFactorCode);
        return ok ? QString() : (error.isEmpty() ? manager.activityText(VaultActivity::StatusUnavailable) : error);
    });
}

void VaultSession::unlock(QString password)
{
    authenticate(VaultActivity::Unlocking, [password = std::move(password)](PasswordManager& manager) mutable {
        QString error;
        const bool ok = manager.unlockWithPassword(password, &error);
        scrubSecretString(password);
        return ok ? QString() : (error.isEmpty() ? manager.activityText(VaultActivity::StatusUnavailable) : error);
    });
}

void VaultSession::startExternalLogin()
{
    if (m_resetting || m_endingSession)
        return;
    run([](PasswordManager& manager) {
        QString error;
        if (!manager.startExternalLogin(&error) && error.isEmpty())
            error = manager.activityText(VaultActivity::StatusUnavailable);
        return error;
    }, [this](bool current, const QString& error) {
        if (!current)
            return;
        if (error.isEmpty())
            emit externalLoginStarted();
        else
            emit errorOccurred(error, false);
    });
}

void VaultSession::endSession(bool lock, const QString& providerId, LifecycleCompletion done, bool wait)
{
    if (m_resetting || m_endingSession) {
        if (wait)
            done(false, {});
        else
            QTimer::singleShot(0, this, [done = std::move(done)] { done(false, {}); });
        return;
    }
    const bool active = providerId.isEmpty() || providerId == m_manager->providerId();
    if (active) {
        m_endingSession = true;
        m_lockedIntentionally = true;
        m_syncAfterAuth = false;
        m_recovery.stop();
        invalidate(Verification::RequiresAuth);
        m_identity = {};
    }

    auto work = [lock, active, providerId](PasswordManager& manager) {
        LifecycleResult result;
        if (lock)
            result.success = manager.lock(&result.error);
        else if (active)
            result.success = manager.logout(&result.error);
        else
            result.success = manager.logoutProvider(providerId, &result.error);
        return result;
    };
    auto finish = [this, lock, active, done = std::move(done)](bool current, const LifecycleResult& result) {
        if (active && current)
            m_endingSession = false;
        if (current && active && !lock && result.success)
            emit authRequired(VaultAuthStage::Login, Presentation::Startup, {});
        done(current && result.success, result.error);
    };
    if (!wait) {
        run(std::move(work), std::move(finish));
        return;
    }

    // Existing tray callers require a synchronous result. Wait without allowing
    // QFuture to execute queued provider work on the calling thread.
    struct WaitResult {
        QSemaphore finished;
        LifecycleResult result;
    };
    const auto operation = std::make_shared<WaitResult>();
    const auto manager = m_manager;
    m_pool.start([operation, manager, work = std::move(work)] {
        operation->result = work(*manager);
        operation->finished.release();
    });
    operation->finished.acquire();
    finish(true, operation->result);
}

void VaultSession::lock(LifecycleCompletion done)
{
    endSession(true, {}, std::move(done));
}

void VaultSession::logout(const QString& providerId, LifecycleCompletion done)
{
    endSession(false, providerId, std::move(done));
}

bool VaultSession::lockAndWait(QString* error)
{
    bool ok = false;
    endSession(true, {}, [error, &ok](bool success, const QString& message) {
        ok = success;
        if (error)
            *error = message;
    }, true);
    return ok;
}

bool VaultSession::logoutAndWait(const QString& providerId, QString* error)
{
    bool ok = false;
    endSession(false, providerId, [error, &ok](bool success, const QString& message) {
        ok = success;
        if (error)
            *error = message;
    }, true);
    return ok;
}

void VaultSession::resetAll()
{
    if (m_resetting)
        return;
    m_resetting = true;
    m_recovery.stop();
    invalidate();
    run([](PasswordManager& manager) {
        manager.resetAllProviders();
        return true;
    }, [this](bool, bool) {
        AppSettings::resetUserData();
        emit resetFinished();
    });
}

const VaultItem* VaultSession::item(const QString& id) const
{
    for (const auto& item : m_items) {
        if (item.id == id)
            return &item;
    }
    return nullptr;
}
