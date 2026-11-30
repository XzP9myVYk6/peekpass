#include "AppSettings.h"
#include "DesktopLifecycle.h"
#include "I18n.h"
#include "QuickWindow.h"
#include "SingleInstance.h"
#include "UpdateChecker.h"
#include "WinHotkey.h"

#include <QApplication>
#include <QAction>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QString>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QTranslator>

namespace
{
QString uiText(const char* sourceText, const char* koreanFallback)
{
    return I18n::translate("Main", sourceText, koreanFallback);
}

QIcon makeAppIcon()
{
    QIcon icon;
    for (int size : {16, 24, 32, 48, 64}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);

        const qreal s = size / 32.0;
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#1f72c7"));
        painter.drawRoundedRect(QRectF(2 * s, 2 * s, 28 * s, 28 * s), 7 * s, 7 * s);

        QPen pen(QColor("#ffffff"), qMax(1.6, 2.4 * s), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QRectF(7.5 * s, 11 * s, 9 * s, 9 * s));
        painter.drawLine(QPointF(16.5 * s, 15.5 * s), QPointF(24.5 * s, 15.5 * s));
        painter.drawLine(QPointF(21 * s, 15.5 * s), QPointF(21 * s, 19.5 * s));
        painter.drawLine(QPointF(24 * s, 15.5 * s), QPointF(24 * s, 18.5 * s));

        icon.addPixmap(pixmap);
    }
    return icon;
}
}

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("peekpass");
    QApplication::setOrganizationName("peekpass");
    QApplication::setApplicationVersion(QStringLiteral(PEEKPASS_VERSION));
    const QIcon appIcon = makeAppIcon();
    app.setWindowIcon(appIcon);
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption quitOption(
        QStringLiteral("quit"),
        QStringLiteral("Quit a running peekpass instance."));
    parser.addOption(quitOption);
    parser.process(app);
    if (parser.isSet(quitOption)) {
        SingleInstance instance;
        instance.requestQuit();
        return 0;
    }
    QApplication::setQuitOnLastWindowClosed(false);
    SingleInstance instance;
    const auto instanceResult = instance.start();
    if (instanceResult == SingleInstance::Result::ActivatedExisting)
        return 0;
    if (instanceResult == SingleInstance::Result::Error) {
        QMessageBox::warning(nullptr, QStringLiteral("peekpass"), instance.errorString());
        return 1;
    }
    AppSettings::migratePreviousSettings();
    UpdateChecker::cleanupOldInstallers();

    QTranslator appTranslator;
    QTranslator qtTranslator;
    const auto reloadTranslator = [&] {
        I18n::installTranslator(app, appTranslator, AppSettings::language());
        I18n::installQtTranslator(app, qtTranslator, AppSettings::language());
    };
    reloadTranslator();

    QString startupError;
    if (!AppSettings::applyStartupPreference(&startupError)) {
        QMessageBox::warning(
            nullptr,
            uiText("Windows startup", "Windows 자동 시작"),
            QString("%1\n\n%2")
                .arg(uiText("Could not validate the startup registration. Configure startup again in Settings.",
                            "자동 시작 등록을 확인하지 못했습니다. 설정에서 자동 시작을 다시 지정하세요."),
                    startupError));
    }

    QuickWindow window;
    const auto dialogParent = [&window]() -> QWidget* {
        if (QWidget* modal = QApplication::activeModalWidget())
            return modal;
        return window.isVisible() ? &window : nullptr;
    };

    QMenu trayMenu;
    QAction* openAction = trayMenu.addAction(QString());
    QAction* syncAction = trayMenu.addAction(QString());
    QAction* lockAction = trayMenu.addAction(QString());
    trayMenu.addSeparator();
    QAction* settingsAction = trayMenu.addAction(QString());
    QAction* checkUpdateAction = trayMenu.addAction(QString());
    trayMenu.addSeparator();
    QAction* quitAction = trayMenu.addAction(QString());

    QSystemTrayIcon trayIcon;
    trayIcon.setIcon(appIcon);
    trayIcon.setContextMenu(&trayMenu);

    const auto updateTrayTexts = [&] {
        openAction->setText(uiText("Open", "열기"));
        syncAction->setText(uiText("Sync now", "지금 동기화"));
        lockAction->setText(window.supportsVaultLock() ? uiText("Lock", "잠금") : uiText("Log out", "로그아웃"));
        settingsAction->setText(uiText("Settings", "설정"));
        checkUpdateAction->setText(uiText("Check for updates...", "업데이트 확인..."));
        quitAction->setText(uiText("Quit", "종료"));
        trayIcon.setToolTip(
            QStringLiteral("peekpass v%1 (%2)")
                .arg(QCoreApplication::applicationVersion(), window.passwordManagerName()));
    };
    updateTrayTexts();

#ifdef Q_OS_WIN
    WinHotkey hotkey;
    HotkeyController* hotkeyController = &hotkey;
#else
    HotkeyController* hotkeyController = nullptr;
#endif

    DesktopLifecycle::Hooks hooks;
    hooks.showQuick = [&window] { window.showQuick(); };
    hooks.showSettings = [&window] { window.showSettings(); };
    hooks.prepareForShutdown = [&window] { window.prepareForShutdown(); };
    DesktopLifecycle lifecycle(&window, hotkeyController, std::move(hooks));
    lifecycle.attachSingleInstance(instance);
    lifecycle.attachTray(&trayIcon, openAction, settingsAction, quitAction);
    lifecycle.attachSessionManager(app);
    lifecycle.attachUpdater(UpdateChecker::instance());
#ifdef Q_OS_WIN
    hotkey.setActivationHandler(lifecycle.hotkeyActivationHandler());
    app.installNativeEventFilter(&hotkey);
#endif

    window.setSettingsDialogStateCallback([&lifecycle](bool open) { lifecycle.setSettingsDialogOpen(open); });
    window.setSettingsChangedCallback([&lifecycle] { lifecycle.settingsChanged(); });
    window.setShutdownRequestCallback([&lifecycle] {
        lifecycle.requestShutdown(DesktopLifecycle::ShutdownTrigger::ResetComplete);
    });
    QObject::connect(&lifecycle, &DesktopLifecycle::settingsApplied, &window, [&] {
        reloadTranslator();
        updateTrayTexts();
    });
    QObject::connect(&lifecycle, &DesktopLifecycle::hotkeyRegistrationFailed, &window,
        [&dialogParent](const QKeySequence&, const QString& detail, bool) {
            QMessageBox::warning(
                dialogParent(),
                uiText("Hotkey", "단축키"),
                QString("%1\n\n%2\n\n%3")
                    .arg(uiText("Failed to register the configured hotkey.",
                                "설정된 단축키를 등록하지 못했습니다."),
                        detail,
                        uiText("Another app, such as 1Password, may already be using this shortcut.",
                               "1Password 같은 다른 앱이 이미 이 단축키를 사용 중일 수 있습니다.")));
        });

    window.setNotificationCallback([&trayIcon](const QString& message) {
        if (!trayIcon.isVisible() || message.trimmed().isEmpty())
            return;
        trayIcon.showMessage(QStringLiteral("peekpass"), message, QSystemTrayIcon::Information, 2000);
    });

    QObject::connect(syncAction, &QAction::triggered, &window, [&window] {
        window.syncVaultNow();
    });

    QObject::connect(lockAction, &QAction::triggered, &window, [&window, &trayIcon, &dialogParent] {
        const bool locks = window.supportsVaultLock();
        const QString provider = window.passwordManagerName();
        QString errorMessage;
        if (!window.lockVault(&errorMessage)) {
            QMessageBox::warning(
                dialogParent(),
                provider,
                errorMessage.isEmpty()
                    ? (locks ? uiText("Could not lock the %1 vault.", "%1 vault를 잠그지 못했습니다.")
                             : uiText("Could not sign out of the %1 session.", "%1 세션에서 로그아웃하지 못했습니다."))
                          .arg(provider)
                    : errorMessage);
            return;
        }

        trayIcon.showMessage(
            QStringLiteral("peekpass"),
            (locks ? uiText("%1 vault locked.", "%1 vault를 잠갔습니다.")
                   : uiText("%1 session signed out.", "%1 세션에서 로그아웃했습니다."))
                .arg(provider));
    });

    QObject::connect(checkUpdateAction, &QAction::triggered, &window, [&window, &trayIcon] {
        UpdateChecker::instance().checkForUpdates(true, &window, &trayIcon);
    });

    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        trayIcon.show();
    } else {
        QMessageBox::warning(
            nullptr,
            uiText("System Tray", "시스템 트레이"),
            uiText("System tray is not available. peekpass will keep running without a tray icon.",
                   "시스템 트레이를 사용할 수 없습니다. peekpass는 트레이 아이콘 없이 계속 실행됩니다."));
    }

    lifecycle.start();
#ifndef Q_OS_WIN
    window.showQuick();
#endif

    if (trayIcon.isVisible()) {
        QTimer::singleShot(700, &trayIcon, [&trayIcon] {
            if (!trayIcon.isVisible())
                return;

            trayIcon.showMessage(
                "peekpass",
                uiText("peekpass is running.\nPress %1 to open quick access.",
                       "peekpass가 실행 중입니다.\n%1 키로 빠른 액세스를 열 수 있습니다.")
                    .arg(AppSettings::showHotkeyText()),
                QSystemTrayIcon::Information,
                3500);
        });
    }

    QTimer::singleShot(0, &window, [&window] {
        window.preloadVault();
    });

    QTimer::singleShot(4000, &window, [&window, &trayIcon] {
        UpdateChecker::instance().checkOnStartupIfDue(&window, &trayIcon);
    });

    return app.exec();
}
