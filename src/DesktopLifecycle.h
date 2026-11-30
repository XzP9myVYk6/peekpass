#pragma once

#include <QKeySequence>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QAction;
class QGuiApplication;
class QSystemTrayIcon;
class QWidget;
class SingleInstance;
class UpdateChecker;

// Seam over the global hotkey registration. WinHotkey is the production adapter;
// tests use a fake controller.
class HotkeyController
{
public:
    virtual ~HotkeyController() = default;
    virtual bool registerHotkey(const QKeySequence& sequence) = 0;
    virtual void unregisterHotkey() = 0;
    virtual QString lastError() const = 0;
};

// Owns peekpass's desktop lifecycle: routing activation requests (IPC, tray, hotkey)
// with one modal policy, suspending/restoring the global hotkey around Settings, and a
// single ordered, idempotent shutdown sequence shared by every quit trigger.
class DesktopLifecycle : public QObject
{
    Q_OBJECT

public:
    enum class ActivationSource { Ipc, Tray, Hotkey };
    enum class Activation { RaisedModal, RaisedWindow, ShowedQuick, Ignored };
    enum class ShutdownTrigger { TrayQuit, IpcQuit, SessionEnd, UpdaterRestart, ResetComplete };

    struct Hooks
    {
        // Toggles/opens the quick access window.
        std::function<void()> showQuick;
        // Opens the Settings dialog.
        std::function<void()> showSettings;
        // First shutdown step: lets the window release secrets and transient windows.
        std::function<void()> prepareForShutdown;
        // Final shutdown steps; default to QApplication::closeAllWindows / QCoreApplication::quit.
        std::function<void()> closeWindows;
        std::function<void()> quit;
        // Defaults to QApplication::activeModalWidget.
        std::function<QWidget*()> activeModal;
    };

    // `window` is the quick access window (may be null); `hotkey` may be null where global
    // hotkeys are unavailable. Neither is owned.
    DesktopLifecycle(QWidget* window, HotkeyController* hotkey, Hooks hooks, QObject* parent = nullptr);
    ~DesktopLifecycle() override;

    // Adapters: each wires one external entry point into this module.
    void attachSingleInstance(SingleInstance& instance);
    void attachTray(QSystemTrayIcon* tray, QAction* openAction, QAction* settingsAction, QAction* quitAction);
    void attachSessionManager(QGuiApplication& app);
    void attachUpdater(UpdateChecker& updater);
    // Callback to hand to the hotkey adapter (e.g. WinHotkey::setActivationHandler).
    std::function<void()> hotkeyActivationHandler();

    // Registers the configured hotkey. Failures emit hotkeyRegistrationFailed().
    bool start();

    Activation activate(ActivationSource source);
    void openSettings();

    // Settings dialog state: opening suspends the hotkey, closing (accept, cancel, reset
    // or logout) re-applies the configured hotkey. settingsChanged() may arrive before or
    // after the dialog closes; the outcome is the same.
    void setSettingsDialogOpen(bool open);
    void settingsChanged();

    void requestShutdown(ShutdownTrigger trigger);

    bool hotkeySuspended() const { return m_suspended; }
    bool hotkeyRegistered() const { return m_registered; }
    QKeySequence activeHotkey() const { return m_activeHotkey; }
    bool shutdownStarted() const { return m_shutdownStarted; }

signals:
    // `requested` failed to register. When `rolledBack` is true the previous hotkey was
    // restored (and written back to settings).
    void hotkeyRegistrationFailed(const QKeySequence& requested, const QString& detail, bool rolledBack);
    // Emitted after the settings-dependent hotkey work, for UI text refreshes.
    void settingsApplied();
    void shutdownStarting(DesktopLifecycle::ShutdownTrigger trigger);

private:
    bool applyConfiguredHotkey();
    void finishShutdown();

    QPointer<QWidget> m_window;
    HotkeyController* m_hotkey = nullptr;
    Hooks m_hooks;
    QPointer<QSystemTrayIcon> m_tray;
    QKeySequence m_activeHotkey;
    bool m_registered = false;
    bool m_suspended = false;
    bool m_shutdownStarted = false;
};
