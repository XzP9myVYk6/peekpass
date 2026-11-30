#include "DesktopLifecycle.h"

#include "AppSettings.h"
#include "SingleInstance.h"
#include "UpdateChecker.h"

#include <QAction>
#include <QApplication>
#include <QSessionManager>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QWidget>

DesktopLifecycle::DesktopLifecycle(QWidget* window, HotkeyController* hotkey, Hooks hooks, QObject* parent)
    : QObject(parent)
    , m_window(window)
    , m_hotkey(hotkey)
    , m_hooks(std::move(hooks))
{
    if (!m_hooks.closeWindows)
        m_hooks.closeWindows = [] { QApplication::closeAllWindows(); };
    if (!m_hooks.quit)
        m_hooks.quit = [] { QCoreApplication::quit(); };
    if (!m_hooks.activeModal)
        m_hooks.activeModal = [] { return QApplication::activeModalWidget(); };
}

DesktopLifecycle::~DesktopLifecycle() = default;

void DesktopLifecycle::attachSingleInstance(SingleInstance& instance)
{
    QPointer<DesktopLifecycle> self(this);
    instance.setActivationHandler([self] {
        if (self)
            self->activate(ActivationSource::Ipc);
    });
    instance.setQuitHandler([self] {
        if (self)
            self->requestShutdown(ShutdownTrigger::IpcQuit);
    });
}

void DesktopLifecycle::attachTray(QSystemTrayIcon* tray, QAction* openAction, QAction* settingsAction, QAction* quitAction)
{
    m_tray = tray;
    if (tray) {
        connect(tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                activate(ActivationSource::Tray);
        });
    }
    if (openAction)
        connect(openAction, &QAction::triggered, this, [this] { activate(ActivationSource::Tray); });
    if (settingsAction)
        connect(settingsAction, &QAction::triggered, this, &DesktopLifecycle::openSettings);
    if (quitAction)
        connect(quitAction, &QAction::triggered, this, [this] { requestShutdown(ShutdownTrigger::TrayQuit); });
}

void DesktopLifecycle::attachSessionManager(QGuiApplication& app)
{
    connect(&app, &QGuiApplication::commitDataRequest, this, [this](QSessionManager&) {
        requestShutdown(ShutdownTrigger::SessionEnd);
    });
}

void DesktopLifecycle::attachUpdater(UpdateChecker& updater)
{
    updater.setRestartHandler([guard = QPointer<DesktopLifecycle>(this)] {
        if (guard)
            guard->requestShutdown(ShutdownTrigger::UpdaterRestart);
    });
}

std::function<void()> DesktopLifecycle::hotkeyActivationHandler()
{
    return [guard = QPointer<DesktopLifecycle>(this)] {
        if (guard)
            guard->activate(ActivationSource::Hotkey);
    };
}

bool DesktopLifecycle::start()
{
    return applyConfiguredHotkey();
}

DesktopLifecycle::Activation DesktopLifecycle::activate(ActivationSource source)
{
    if (m_shutdownStarted)
        return Activation::Ignored;

    // One policy for every entry point: an open modal dialog always wins focus.
    if (QWidget* modal = m_hooks.activeModal()) {
        modal->show();
        modal->raise();
        modal->activateWindow();
        return Activation::RaisedModal;
    }

    // A relaunch must never hide the window; the hotkey and tray toggle it.
    if (source == ActivationSource::Ipc && m_window && m_window->isVisible()) {
        m_window->raise();
        m_window->activateWindow();
        return Activation::RaisedWindow;
    }

    if (!m_hooks.showQuick)
        return Activation::Ignored;
    m_hooks.showQuick();
    return Activation::ShowedQuick;
}

void DesktopLifecycle::openSettings()
{
    if (m_shutdownStarted)
        return;
    if (QWidget* modal = m_hooks.activeModal()) {
        modal->raise();
        modal->activateWindow();
        return;
    }
    if (m_hooks.showSettings)
        m_hooks.showSettings();
}

void DesktopLifecycle::setSettingsDialogOpen(bool open)
{
    if (open) {
        if (m_suspended)
            return;
        m_suspended = true;
        if (m_hotkey && m_registered)
            m_hotkey->unregisterHotkey();
        m_registered = false;
        return;
    }

    if (!m_suspended)
        return;
    m_suspended = false;
    if (!m_shutdownStarted)
        applyConfiguredHotkey();
}

void DesktopLifecycle::settingsChanged()
{
    if (m_shutdownStarted)
        return;
    // While Settings is open the hotkey stays suspended; closing it applies the new one.
    if (!m_suspended)
        applyConfiguredHotkey();
    emit settingsApplied();
}

bool DesktopLifecycle::applyConfiguredHotkey()
{
    if (!m_hotkey)
        return true;

    const QKeySequence requested = AppSettings::showHotkey();
    if (m_registered && requested == m_activeHotkey)
        return true;

    if (m_registered)
        m_hotkey->unregisterHotkey();
    m_registered = false;

    if (m_hotkey->registerHotkey(requested)) {
        m_registered = true;
        m_activeHotkey = requested;
        return true;
    }

    const QString detail = m_hotkey->lastError();
    bool rolledBack = false;
    if (!m_activeHotkey.isEmpty() && m_activeHotkey != requested) {
        AppSettings::setShowHotkey(m_activeHotkey);
        if (m_hotkey->registerHotkey(m_activeHotkey)) {
            m_registered = true;
            rolledBack = true;
        }
    }
    emit hotkeyRegistrationFailed(requested, detail, rolledBack);
    return false;
}

void DesktopLifecycle::requestShutdown(ShutdownTrigger trigger)
{
    if (m_shutdownStarted)
        return;
    m_shutdownStarted = true;
    emit shutdownStarting(trigger);

    if (m_hooks.prepareForShutdown)
        m_hooks.prepareForShutdown();
    if (m_hotkey) {
        m_hotkey->unregisterHotkey();
        m_registered = false;
    }
    if (m_tray)
        m_tray->hide();

    // Closing windows and quitting is deferred one turn of the event loop so every trigger
    // (including commitDataRequest and the IPC socket handler) returns before teardown.
    QTimer::singleShot(0, this, &DesktopLifecycle::finishShutdown);
}

void DesktopLifecycle::finishShutdown()
{
    m_hooks.closeWindows();
    m_hooks.quit();
}
