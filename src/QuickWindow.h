#pragma once

#include "ItemAction.h"

#include <functional>
#include <memory>

#include <QElapsedTimer>
#include <QHash>
#include <QIcon>
#include <QPoint>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QWidget>

class QAction;
class QLabel;
class QComboBox;
class QGridLayout;
class QHBoxLayout;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QMouseEvent;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressBar;
class QPushButton;
class QResizeEvent;

class QuickWindow : public QWidget
{
public:
    explicit QuickWindow(QWidget* parent = nullptr, PasswordManager::ProviderFactory factory = {});
    ~QuickWindow() override;

    void preloadVault();
    void showQuick();
    void showSettings();
    void syncVaultNow();
    QString passwordManagerName() const;
    // Capability of the active provider: true when "lock" keeps the session (unlockable
    // in peekpass), false when locking signs out of the provider.
    bool supportsVaultLock() const;
    // Locks (or, for providers without an in-app unlock, signs out) without blocking the UI.
    void lockVault(std::function<void(bool success, const QString& error)> done);
    void applySettings();
    void setSettingsChangedCallback(std::function<void()> callback);
    void setSettingsDialogStateCallback(std::function<void(bool)> callback);
    void setNotificationCallback(std::function<void(const QString&)> callback);
    // Called instead of quitting directly once a reset finishes.
    void setShutdownRequestCallback(std::function<void()> callback);
    // First step of the ordered desktop shutdown.
    void prepareForShutdown();

private:
    void clearVaultView();
    enum class AuthMode
    {
        None,
        Login,
        Unlock,
        CliSetup
    };

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    void openSettings(const QString& cliProviderId = {});
    void resetApplicationData();
    void applyStyle();
    void updateWindowMask();
    void updateFooter();
    void updateAuthTexts();
    void updateWindowSize();
    void reload();
    void startSearch(const QString& keyword);
    QVector<const VaultItem*> filterCachedItems(const QString& keyword) const;
    void forgetSecrets();
    void restorePreservedSearch();
    void clearPreservedSearchState();
    bool shouldRestorePreservedSearch() const;
    void preserveSearchState();
    void recordRecentItem(const QString& itemId);
    int recentItemRank(const QString& itemId) const;
    void selectItemById(const QString& itemId);
    void moveSelection(int delta);
    void showStartupAuthPanel(AuthMode mode, const QString& message);
    void showAuthPanel(AuthMode mode, const QString& message = {});
    void focusAuthPrimaryInput();
    VaultAuthDescriptor currentAuthDescriptor() const;
    void hideAuthPanel();
    void submitAuth();
    QString selectedAuthServerUrl() const;
    void setBusy(bool busy, const QString& message = {});
    void setAuthInputsEnabled(bool enabled);
    void syncVault();
    void reloadPasswordManager();
    void requestFaviconForRow(QListWidgetItem* row, const VaultItem& item);
    void fetchFavicon(const QString& host, const QUrl& url);
    void handleFaviconFinished(QNetworkReply* reply);
    void applyFaviconToVisibleRows(const QString& host, const QIcon& icon);
    void scheduleFocusLossCheck();
    void hideIfFocusLost();
    void openDetailDialog(const VaultItem& details, const QString& title, const QIcon& icon);
    void copyItem(QListWidgetItem* row, ItemAction::Field field, const QString& message);
    void copyPassword(QListWidgetItem* item);
    void copyUsername(QListWidgetItem* item);
    void copyTotp(QListWidgetItem* item);
    void openItemWebsite(QListWidgetItem* item);
    void showItemDetails(QListWidgetItem* item);
    void closeDetailWindows();
    void beginWindowDrag(QMouseEvent* event);
    bool updateWindowDrag(QMouseEvent* event);
    void finishWindowDrag();
    void setStatus(const QString& message);
    QListWidgetItem* currentItem() const;
    void moveToConfiguredPosition();

    QLineEdit* m_search = nullptr;
    QAction* m_searchIconAction = nullptr;
    QPushButton* m_authBrowserLogin = nullptr;
    QPushButton* m_cliInstall = nullptr;
    QPushButton* m_cliPath = nullptr;
    QProgressBar* m_busyBar = nullptr;
    QListWidget* m_list = nullptr;
    QLabel* m_status = nullptr;
    QWidget* m_authPanel = nullptr;
    QLabel* m_authTitle = nullptr;
    QLabel* m_authNote = nullptr;
    QLabel* m_authPasswordManagerLabel = nullptr;
    QLabel* m_authAccountLabel = nullptr;
    QLabel* m_authServerLabel = nullptr;
    QLabel* m_authEmailLabel = nullptr;
    QLabel* m_authPasswordLabel = nullptr;
    QLabel* m_authMethodLabel = nullptr;
    QLabel* m_authCodeLabel = nullptr;
    QLabel* m_authAccount = nullptr;
    QComboBox* m_authPasswordManager = nullptr;
    QComboBox* m_authServer = nullptr;
    QLineEdit* m_authCustomServer = nullptr;
    QLineEdit* m_authEmail = nullptr;
    QLineEdit* m_authPassword = nullptr;
    QComboBox* m_authMethod = nullptr;
    QLineEdit* m_authCode = nullptr;
    QLabel* m_authBusyLabel = nullptr;
    QPushButton* m_authSubmit = nullptr;
    QPushButton* m_authCancel = nullptr;
    QWidget* m_footer = nullptr;
    QGridLayout* m_footerLayout = nullptr;
    QNetworkAccessManager* m_faviconManager = nullptr;
    QHash<QString, QIcon> m_faviconCache;
    QSet<QString> m_pendingFavicons;
    QTimer m_debounce;
    // Lower-cased search text per cached item, parallel to m_session.items(); rebuilt lazily.
    mutable QStringList m_searchTexts;
    QString m_footerKey;
    VaultSession m_session;
    ItemAction m_actions;
    AuthMode m_authMode = AuthMode::None;
    QString m_authMessage;
    QStringList m_recentItemIds;
    bool m_settingsOpen = false;
    QElapsedTimer m_preservedSearchTimer;
    QString m_preservedSearchText;
    QString m_preservedItemId;
    bool m_dragging = false;
    bool m_dragMoved = false;
    QPoint m_dragOffset;
    QPoint m_dragStartPosition;
    std::function<void()> m_settingsChanged;
    std::function<void(bool)> m_settingsDialogStateCallback;
    std::function<void(const QString&)> m_notificationCallback;
    std::function<void()> m_shutdownRequest;
};
