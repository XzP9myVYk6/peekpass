#include "AppSettings.h"
#include "DesktopLifecycle.h"
#include "ReleaseUpdater.h"
#include "SingleInstance.h"
#include "UpdateChecker.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QThread>
#include <QWidget>
#include <QtConcurrent>

#include <memory>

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

class FakeHotkey : public HotkeyController
{
public:
    bool registerHotkey(const QKeySequence& sequence) override
    {
        log.append(QStringLiteral("register:") + sequence.toString());
        if (rejected.contains(sequence)) {
            error = QStringLiteral("taken: ") + sequence.toString();
            return false;
        }
        registered = sequence;
        return true;
    }
    void unregisterHotkey() override
    {
        log.append(QStringLiteral("unregister"));
        if (steps)
            steps->append(QStringLiteral("unregister"));
        registered = QKeySequence();
    }
    QString lastError() const override { return error; }

    QList<QKeySequence> rejected;
    QKeySequence registered;
    QStringList log;
    QStringList* steps = nullptr;
    QString error;
};

struct Harness
{
    QWidget window;
    FakeHotkey hotkey;
    QStringList steps;
    int showQuick = 0;
    int showSettings = 0;
    std::unique_ptr<DesktopLifecycle> lifecycle;

    Harness()
    {
        DesktopLifecycle::Hooks hooks;
        hooks.showQuick = [this] { ++showQuick; };
        hooks.showSettings = [this] { ++showSettings; };
        hooks.prepareForShutdown = [this] { steps.append(QStringLiteral("prepare")); };
        hooks.closeWindows = [this] { steps.append(QStringLiteral("close")); };
        hooks.quit = [this] { steps.append(QStringLiteral("quit")); };
        hotkey.steps = &steps;
        lifecycle = std::make_unique<DesktopLifecycle>(&window, &hotkey, std::move(hooks));
        // Only the shutdown sequence is recorded from here on.
        QObject::connect(lifecycle.get(), &DesktopLifecycle::shutdownStarting, lifecycle.get(), [this] {
            steps.clear();
        });
    }
};

const QStringList ExpectedShutdown{
    QStringLiteral("prepare"), QStringLiteral("unregister"), QStringLiteral("close"), QStringLiteral("quit")};

void testActivationRouting()
{
    using Source = DesktopLifecycle::ActivationSource;
    using Activation = DesktopLifecycle::Activation;
    Harness h;

    QTemporaryDir runtime;
    SingleInstance primary(runtime.path());
    check(primary.start() == SingleInstance::Result::Primary, "Primary instance did not start.");
    h.lifecycle->attachSingleInstance(primary);

    QSystemTrayIcon tray;
    QAction open, settings, quit;
    h.lifecycle->attachTray(&tray, &open, &settings, &quit);
    const auto hotkeyActivate = h.lifecycle->hotkeyActivationHandler();

    // Normal routing: every source shows quick access while the window is hidden.
    auto secondFuture = QtConcurrent::run([dir = runtime.path()] {
        SingleInstance second(dir);
        return second.start();
    });
    spinUntil([&] { return secondFuture.isFinished(); }, "Second instance timed out.");
    check(secondFuture.result() == SingleInstance::Result::ActivatedExisting, "Second instance did not activate the first.");
    spinUntil([&] { return h.showQuick == 1; }, "IPC activation did not show quick access.");
    emit tray.activated(QSystemTrayIcon::Trigger);
    check(h.showQuick == 2, "Tray click did not show quick access.");
    emit tray.activated(QSystemTrayIcon::Context);
    check(h.showQuick == 2, "Tray context click must not activate.");
    open.trigger();
    check(h.showQuick == 3, "Tray Open did not show quick access.");
    hotkeyActivate();
    check(h.showQuick == 4, "Hotkey did not show quick access.");
    settings.trigger();
    check(h.showSettings == 1, "Tray Settings did not open settings.");

    // IPC never toggles a visible window off; it raises it.
    h.window.show();
    check(h.lifecycle->activate(Source::Ipc) == Activation::RaisedWindow, "IPC did not raise visible window.");
    check(h.lifecycle->activate(Source::Hotkey) == Activation::ShowedQuick, "Hotkey must toggle visible window.");
    h.window.hide();

    // Modal open: all three sources raise the modal and leave the window alone.
    QDialog modal;
    modal.setModal(true);
    modal.show();
    check(QApplication::activeModalWidget() == &modal, "Test modal is not active.");
    const int before = h.showQuick;
    for (Source source : {Source::Ipc, Source::Tray, Source::Hotkey})
        check(h.lifecycle->activate(source) == Activation::RaisedModal, "Modal was not raised.");
    auto thirdFuture = QtConcurrent::run([dir = runtime.path()] {
        SingleInstance third(dir);
        return third.start();
    });
    spinUntil([&] { return thirdFuture.isFinished(); }, "Third instance timed out.");
    check(thirdFuture.result() == SingleInstance::Result::ActivatedExisting, "Third instance did not activate the first.");
    emit tray.activated(QSystemTrayIcon::DoubleClick);
    hotkeyActivate();
    settings.trigger();
    for (int i = 0; i < 50; ++i) {
        QCoreApplication::processEvents();
        QThread::msleep(2);
    }
    check(h.showQuick == before && h.showSettings == 1, "Activation bypassed the open modal.");
    modal.hide();
}

void testHotkeySettings()
{
    const QKeySequence initial(QStringLiteral("Ctrl+Alt+P"));
    const QKeySequence updated(QStringLiteral("Ctrl+Alt+K"));
    const QKeySequence taken(QStringLiteral("Ctrl+Alt+T"));
    AppSettings::setShowHotkey(initial);

    Harness h;
    int applied = 0;
    QList<std::tuple<QKeySequence, QString, bool>> failures;
    QObject::connect(h.lifecycle.get(), &DesktopLifecycle::settingsApplied, [&] { ++applied; });
    QObject::connect(h.lifecycle.get(), &DesktopLifecycle::hotkeyRegistrationFailed,
        [&](const QKeySequence& requested, const QString& detail, bool rolledBack) {
            failures.append({requested, detail, rolledBack});
        });

    check(h.lifecycle->start() && h.hotkey.registered == initial, "Startup did not register the hotkey.");

    // Opening Settings suspends; cancel restores the same hotkey.
    h.lifecycle->setSettingsDialogOpen(true);
    check(h.lifecycle->hotkeySuspended() && h.hotkey.registered.isEmpty(), "Settings did not suspend the hotkey.");
    h.lifecycle->setSettingsDialogOpen(false);
    check(!h.lifecycle->hotkeySuspended() && h.hotkey.registered == initial, "Cancel did not restore the hotkey.");

    // Save: settingsChanged before close (old ordering) stays suspended until close.
    h.lifecycle->setSettingsDialogOpen(true);
    AppSettings::setShowHotkey(updated);
    h.lifecycle->settingsChanged();
    check(applied == 1 && h.hotkey.registered.isEmpty(), "Hotkey re-registered while Settings was open.");
    h.lifecycle->setSettingsDialogOpen(false);
    check(h.hotkey.registered == updated && h.lifecycle->activeHotkey() == updated, "Save did not register new hotkey.");

    // Save: close before settingsChanged (new ordering) gives the same result, no churn.
    h.lifecycle->setSettingsDialogOpen(true);
    AppSettings::setShowHotkey(initial);
    h.lifecycle->setSettingsDialogOpen(false);
    h.hotkey.log.clear();
    h.lifecycle->settingsChanged();
    check(h.hotkey.registered == initial && h.hotkey.log.isEmpty() && applied == 2,
        "Close-then-changed ordering re-registered or lost the hotkey.");

    // settingsChanged outside Settings (provider switch) re-applies a changed hotkey.
    AppSettings::setShowHotkey(updated);
    h.lifecycle->settingsChanged();
    check(h.hotkey.registered == updated, "Out-of-dialog settings change did not re-register.");

    // Failure: the previous hotkey is rolled back in settings and registration.
    h.hotkey.rejected = {taken};
    h.lifecycle->setSettingsDialogOpen(true);
    AppSettings::setShowHotkey(taken);
    h.lifecycle->setSettingsDialogOpen(false);
    check(failures.size() == 1, "Registration failure was not reported.");
    check(std::get<0>(failures[0]) == taken && std::get<1>(failures[0]).contains(QStringLiteral("taken"))
            && std::get<2>(failures[0]),
        "Failure report lacks request, detail, or rollback flag.");
    check(h.hotkey.registered == updated && AppSettings::showHotkey() == updated && h.lifecycle->hotkeyRegistered(),
        "Failed registration did not roll back to the previous hotkey.");

    // Failure with nothing to roll back to (startup) still reports.
    AppSettings::setShowHotkey(taken);
    Harness fresh;
    bool reported = false;
    bool rolledBack = true;
    QObject::connect(fresh.lifecycle.get(), &DesktopLifecycle::hotkeyRegistrationFailed,
        [&](const QKeySequence&, const QString&, bool back) {
            reported = true;
            rolledBack = back;
        });
    fresh.hotkey.rejected = {taken};
    check(!fresh.lifecycle->start() && reported && !rolledBack && !fresh.lifecycle->hotkeyRegistered(),
        "Startup failure was not reported without rollback.");
    AppSettings::setShowHotkey(initial);
}

void expectShutdownOnce(Harness& h, const std::function<void()>& trigger, const std::function<void()>& again,
    const char* error)
{
    AppSettings::setShowHotkey(QKeySequence(QStringLiteral("Ctrl+Alt+P")));
    h.lifecycle->start();
    trigger();
    spinUntil([&] { return h.steps.contains(QStringLiteral("quit")); }, error);
    again();
    for (int i = 0; i < 20; ++i)
        QCoreApplication::processEvents();
    check(h.steps == ExpectedShutdown, error);
    check(h.lifecycle->shutdownStarted() && h.hotkey.registered.isEmpty(), error);
    check(h.lifecycle->activate(DesktopLifecycle::ActivationSource::Hotkey)
            == DesktopLifecycle::Activation::Ignored,
        "Activation was honored after shutdown started.");
}

void testShutdownTriggers()
{
    {
        Harness h;
        QSystemTrayIcon tray;
        QAction quit;
        h.lifecycle->attachTray(&tray, nullptr, nullptr, &quit);
        expectShutdownOnce(h, [&] { quit.trigger(); }, [&] { quit.trigger(); }, "Tray quit shutdown was not ordered once.");
    }
    {
        Harness h;
        QTemporaryDir runtime;
        SingleInstance primary(runtime.path());
        check(primary.start() == SingleInstance::Result::Primary, "IPC primary did not start.");
        h.lifecycle->attachSingleInstance(primary);
        const auto sendQuit = [dir = runtime.path()](bool requireSent) {
            auto quitFuture = QtConcurrent::run([dir] {
                SingleInstance installer(dir);
                return installer.requestQuit(0);
            });
            spinUntil([&] { return quitFuture.isFinished(); }, "IPC quit request timed out.");
            if (requireSent)
                check(quitFuture.result(), "IPC quit was not sent.");
        };
        expectShutdownOnce(h, [&] { sendQuit(true); }, [&] { sendQuit(false); },
            "IPC quit shutdown was not ordered once.");
    }
    {
        // commitDataRequest carries a QSessionManager that cannot be built in tests; the
        // attached handler forwards to this same entry point.
        Harness h;
        h.lifecycle->attachSessionManager(*qApp);
        expectShutdownOnce(h, [&] { h.lifecycle->requestShutdown(DesktopLifecycle::ShutdownTrigger::SessionEnd); },
            [&] { h.lifecycle->requestShutdown(DesktopLifecycle::ShutdownTrigger::SessionEnd); },
            "Session end shutdown was not ordered once.");
    }
    {
        Harness h;
        UpdateChecker checker;
        h.lifecycle->attachUpdater(checker);
        expectShutdownOnce(h, [&] { emit checker.updater()->restartRequested(); },
            [&] { emit checker.updater()->restartRequested(); }, "Updater restart shutdown was not ordered once.");
    }
    {
        // Mixed triggers still run the sequence exactly once.
        Harness h;
        int started = 0;
        QObject::connect(h.lifecycle.get(), &DesktopLifecycle::shutdownStarting, [&] { ++started; });
        h.lifecycle->requestShutdown(DesktopLifecycle::ShutdownTrigger::UpdaterRestart);
        h.lifecycle->requestShutdown(DesktopLifecycle::ShutdownTrigger::TrayQuit);
        h.lifecycle->requestShutdown(DesktopLifecycle::ShutdownTrigger::IpcQuit);
        spinUntil([&] { return h.steps.contains(QStringLiteral("quit")); }, "Mixed shutdown did not finish.");
        check(started == 1 && h.steps.count(QStringLiteral("quit")) == 1, "Mixed triggers ran shutdown twice.");
    }
}
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("peekpass-tests"));
    app.setApplicationName(QStringLiteral("desktop-lifecycle"));
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());

    testActivationRouting();
    testHotkeySettings();
    testShutdownTriggers();
    return 0;
}
