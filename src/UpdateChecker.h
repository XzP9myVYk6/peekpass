#pragma once

#include "ReleaseUpdater.h"

#include <QByteArray>
#include <QDialog>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QString>

class QLabel;
class QMouseEvent;
class QProgressBar;
class QPushButton;
class QResizeEvent;
class QSystemTrayIcon;

// Pure presentation for an available update. All download/verify/launch work is
// delegated to ReleaseUpdater; the dialog only renders its state and progress.
class UpdateDialog : public QDialog
{
    Q_OBJECT

public:
    // Uses the application-wide updater owned by UpdateChecker::instance().
    explicit UpdateDialog(const UpdateReleaseInfo& info, QWidget* parent = nullptr);
    UpdateDialog(const UpdateReleaseInfo& info, ReleaseUpdater* updater, QWidget* parent = nullptr);
    ~UpdateDialog() override;

    void reject() override;

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildUi();
    void applyDialogStyle();
    void updateWindowMask();
    void openReleasePage();
    void startUpdate();
    void renderState(ReleaseUpdater::State state);
    void renderProgress(qint64 received, qint64 total);
    void renderFailure(ReleaseUpdater::InstallError error, const QString& message);
    void setIdleButtons();

    UpdateReleaseInfo m_info;
    QPointer<ReleaseUpdater> m_updater;
    bool m_ownsInstall = false;
    QLabel* m_statusLabel = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_updateButton = nullptr;
    QPushButton* m_releasePageButton = nullptr;
    QPushButton* m_skipButton = nullptr;
    QPushButton* m_laterButton = nullptr;
    bool m_dragging = false;
    QPoint m_dragOffset;
};

class UpdateChecker : public QObject
{
    Q_OBJECT

public:
    static UpdateChecker& instance();

    explicit UpdateChecker(QObject* parent = nullptr);
    UpdateChecker(ReleaseUpdater* updater, QObject* parent = nullptr);

    ReleaseUpdater* updater() const;

    void checkForUpdates(bool interactive, QWidget* parentWidget = nullptr, QSystemTrayIcon* trayIcon = nullptr);
    void checkOnStartupIfDue(QWidget* parentWidget = nullptr, QSystemTrayIcon* trayIcon = nullptr);
    void showUpdateDialog(const UpdateReleaseInfo& info, QWidget* parentWidget = nullptr);

    // Lifecycle hook: when set, called instead of the default quit when the installer
    // has been launched. A connected restartRequested() receiver has the same effect.
    void setRestartHandler(std::function<void()> handler);

    static bool isInstalledBuild();
    static void cleanupOldInstallers();
    static QString parseSha256SumForFile(const QByteArray& checksumsText, const QString& fileName);

    static UpdateReleaseInfo parseLatestReleaseJson(
        const QByteArray& jsonPayload,
        const QString& currentVersion,
        QString* errorMessage = nullptr);

signals:
    // Emitted after the verified installer was launched. If nothing handles it
    // (no receiver and no restart handler), UpdateChecker closes all windows and quits.
    void restartRequested();

private:
    void handleCheckFinished(
        ReleaseUpdater::CheckOutcome outcome,
        const UpdateReleaseInfo& info,
        bool interactive,
        const QString& errorMessage);
    void handleRestartRequested();

    QPointer<ReleaseUpdater> m_updater;
    QPointer<UpdateDialog> m_activeDialog;
    QPointer<QWidget> m_activeParent;
    QPointer<QSystemTrayIcon> m_activeTray;
    std::function<void()> m_restartHandler;
    UpdateReleaseInfo m_lastAvailableInfo;
};
