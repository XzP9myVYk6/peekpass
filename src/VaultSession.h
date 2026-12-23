#pragma once

#include "PasswordManager.h"

#include <QThreadPool>
#include <QTimer>

class VaultSession : public QObject
{
    Q_OBJECT

public:
    enum class Presentation { Interactive, Startup, Silent };
    enum class Verification { Verified, RequiresAuth, Failed };
    using LifecycleCompletion = std::function<void(bool, const QString&)>;
    using VerificationCallback = std::function<void(Verification, const QString&)>;

    struct Timing {
        // Background status check interval while the quick window is visible.
        int statusMs = 15000;
        int recoveryMs = 30000;
        int hiddenRetentionMs = 300000;
        // Hidden time before cached secret fields are wiped; -1 uses the settings value.
        int secretRetentionMs = -1;
    };

    explicit VaultSession(PasswordManager::ProviderFactory factory = {});
    VaultSession(PasswordManager::ProviderFactory factory, Timing timing);
    ~VaultSession() override;

    void prepareOnShow();
    void preload();
    void refresh(Presentation presentation = Presentation::Interactive);
    void retryCli();
    void sync(bool quiet = false);
    void login(VaultCredentials credentials);
    void unlock(QString password);
    void startExternalLogin();
    void lock(LifecycleCompletion done);
    void logout(const QString& providerId, LifecycleCompletion done);
    void resetAll();
    // Wipes secret fields from the cached items (see VaultItem::scrubSecrets) and keeps later
    // background reloads scrubbed until the quick window is shown again.
    void scrubSecrets();
    bool reloadSettings();
    void resume();
    void setVisible(bool visible);
    void verifyBeforeAction(bool strict, VerificationCallback callback);

    const QVector<VaultItem>& items() const { return m_items; }
    const VaultItem* item(const QString& id) const;
    bool ready() const { return m_ready; }
    bool working() const { return m_working; }
    bool authenticating() const { return m_authenticating; }
    bool syncing() const { return m_syncing; }
    bool resetting() const { return m_resetting; }
    QString providerId() const { return m_manager->providerId(); }
    QString displayName() const { return m_manager->displayName(); }
    QString userEmail() const { return m_identity.userEmail; }
    VaultAuthDescriptor authDescriptor(VaultAuthStage stage) const { return m_manager->authDescriptor(stage); }

signals:
    void cacheInvalidated();
    void itemsUpdated();
    void busyChanged(bool busy, const QString& message);
    void errorOccurred(const QString& message, bool quiet);
    void authRequired(VaultAuthStage stage, Presentation presentation, const QString& message);
    void authenticationFinished(bool success);
    void externalLoginStarted();
    void syncFinished();
    void resetFinished();

private:
    friend class ItemAction;
    struct LifecycleResult {
        bool success = false;
        QString error;
    };

    struct Result {
        VaultStatusInfo status;
        QVector<VaultItem> items;
        QString error;
        bool available = true;
    };

    void load(Presentation presentation, bool sync, bool notifySync = false);
    void runPendingSync();
    void endSession(bool lock, const QString& providerId, LifecycleCompletion done);
    void authenticate(VaultActivity activity, std::function<QString(PasswordManager&)> operation);
    void invalidate(Verification reason = Verification::Failed);
    void publishStatus(const Result& result, Presentation presentation);
    void restartAutoSync();
    void updateRetentionTimer();
    void runAction(std::function<void(PasswordManager&)> work, std::function<void(bool)> done);
    template<typename Work, typename Done>
    void run(Work work, Done done);

    PasswordManager::ProviderFactory m_factory;
    std::shared_ptr<PasswordManager> m_manager;
    QThreadPool m_pool;
    QTimer m_autoSync;
    QTimer m_statusTimer;
    QTimer m_recovery;
    QTimer m_retention;
    QTimer m_secretRetention;
    Timing m_timing;
    QVector<VaultItem> m_items;
    VaultStatusInfo m_identity;
    quint64 m_generation = 0;
    bool m_ready = false;
    bool m_working = false;
    bool m_authenticating = false;
    bool m_syncing = false;
    bool m_resetting = false;
    bool m_endingSession = false;
    bool m_visible = false;
    bool m_clearHiddenVaultCache = false;
    bool m_lockedIntentionally = false;
    bool m_syncAfterAuth = false;
    bool m_secretsScrubbed = false;
    // A sync requested while another load was running; it runs once that load settles.
    bool m_pendingSync = false;
    bool m_pendingSyncNotify = false;
    Presentation m_pendingSyncPresentation = Presentation::Silent;
    Presentation m_presentation = Presentation::Silent;
    bool m_verifying = false;
    QVector<VerificationCallback> m_pendingActions;
};
