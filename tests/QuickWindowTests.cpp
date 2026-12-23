#include "AppSettings.h"
#include "FakeVaultProvider.h"
#include "ItemDetailDialog.h"
#include "QuickWindow.h"
#include "SettingsDialog.h"
#include "SingleInstance.h"
#include "TotpGenerator.h"
#include "UpdateChecker.h"
#include "WinHotkey.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFile>
#include <QFontDatabase>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QProgressBar>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <cstdio>

namespace {
int failures = 0;
void check(bool condition, const char* message)
{
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "%s\n", message);
    }
}

bool until(const std::function<bool()>& condition)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 10000) {
        QCoreApplication::processEvents();
        if (condition())
            return true;
        QThread::msleep(10);
    }
    return false;
}

void snapshot(QWidget& widget, const QString& name)
{
    widget.show();
    QCoreApplication::processEvents();
    const QString directory = QCoreApplication::applicationDirPath() + QStringLiteral("/ui-previews");
    QDir().mkpath(directory);
    check(widget.grab().save(directory + QLatin1Char('/') + name + QStringLiteral(".png")),
        "Could not save UI preview.");
}
}

namespace {
void runCliSetupTest(const QString& providerId, const QString& cliPath)
{
    const bool proton = providerId == QStringLiteral("protonpass");
    QTemporaryDir fixture;
    check(fixture.isValid(), "Could not create an isolated CLI setup fixture.");
    const QString missingCli = fixture.filePath(QStringLiteral("missing/cli.exe"));
    AppSettings::setPasswordManagerType(providerId);
    if (proton) {
        AppSettings::setProtonPassProgramOverride(missingCli);
        qputenv("PEEKPASS_FAKE_PASS_MODE", "unauthenticated");
    } else {
        AppSettings::setBwProgramOverride(missingCli);
        qputenv("PEEKPASS_FAKE_BW_STATE", QFile::encodeName(fixture.filePath(QStringLiteral("bw-state"))));
    }

    QuickWindow window;
    auto* install = window.findChild<QPushButton*>(QStringLiteral("cliInstallButton"));
    auto* path = window.findChild<QPushButton*>(QStringLiteral("cliPathButton"));
    auto* submit = window.findChild<QPushButton*>(QStringLiteral("authSubmitButton"));
    auto* password = window.findChild<QLineEdit*>(QStringLiteral("authPasswordEdit"));
    auto* browser = window.findChild<QPushButton*>(QStringLiteral("browserLoginButton"));
    auto* provider = window.findChild<QComboBox*>(QStringLiteral("authPasswordManagerCombo"));
    window.preloadVault();
    check(until([&] { return install->isVisible() && path->isVisible(); }), "Missing CLI did not show setup at startup.");
    check(provider->isVisible() && provider->currentData().toString() == providerId,
        "CLI setup did not show the selected provider.");
    check(!password->isVisible() && !browser->isVisible() && submit->text() == QStringLiteral("Check again"),
        "CLI setup exposed login controls.");
    submit->click();
    check(until([&] { return submit->isEnabled() && install->isVisible(); }),
        "A failed recheck did not return to CLI setup.");

    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        auto* tabs = dialog ? dialog->findChild<QTabWidget*>(QStringLiteral("settingsTabs")) : nullptr;
        const QString expectedTab = proton ? QStringLiteral("Proton Pass CLI") : QStringLiteral("Bitwarden CLI");
        check(tabs && tabs->tabText(tabs->currentIndex()) == expectedTab, "Set CLI path opened the wrong settings tab.");
        auto* editor = tabs ? tabs->currentWidget()->findChild<QLineEdit*>() : nullptr;
        auto* buttons = dialog ? dialog->findChild<QDialogButtonBox*>() : nullptr;
        check(editor && buttons, "CLI path settings controls were missing.");
        if (editor && buttons) {
            editor->setText(cliPath);
            buttons->button(QDialogButtonBox::Ok)->click();
        } else if (dialog) {
            dialog->reject();
        }
    });
    path->click();
    submit->click();
    check(until([&] { return !install->isVisible() && !path->isVisible()
        && (proton ? browser->isVisible() : password->isVisible()); }),
        "Recheck with a valid CLI path did not show the appropriate login controls.");

    qunsetenv("PEEKPASS_FAKE_PASS_MODE");
    qunsetenv("PEEKPASS_FAKE_BW_STATE");
}

void activateShortcut(QLineEdit* search, int key, Qt::KeyboardModifiers modifiers)
{
    QKeyEvent event(QEvent::KeyPress, key, modifiers);
    QApplication::sendEvent(search, &event);
}

void runWindowTests()
{
    const auto bitwarden = std::make_shared<FakeVaultState>();
    QuickWindow window(nullptr, [bitwarden](const QString& provider) -> std::unique_ptr<VaultProvider> {
        if (provider == QStringLiteral("bitwarden"))
            return std::make_unique<FakeVaultProvider>(provider, bitwarden);
        return PasswordManager::createProvider(provider);
    });
    auto* search = window.findChild<QLineEdit*>(QStringLiteral("searchEdit"));
    auto* list = window.findChild<QListWidget*>(QStringLiteral("resultList"));
    auto* busy = window.findChild<QProgressBar*>(QStringLiteral("busyBar"));
    auto* auth = window.findChild<QWidget*>(QStringLiteral("authPanel"));
    auto* password = window.findChild<QLineEdit*>(QStringLiteral("authPasswordEdit"));
    auto* email = window.findChild<QLineEdit*>(QStringLiteral("authEmailEdit"));
    auto* browser = window.findChild<QPushButton*>(QStringLiteral("browserLoginButton"));
    auto* submit = window.findChild<QPushButton*>(QStringLiteral("authSubmitButton"));
    auto* footer = window.findChild<QWidget*>(QStringLiteral("footerBar"));
    const auto copyPassword = [&] { activateShortcut(search, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier); };
    const auto seed = [&] {
        qunsetenv("PEEKPASS_FAKE_PASS_MODE");
        if (!window.isVisible())
            window.showQuick();
        search->setText(QStringLiteral("Example"));
        check(until([&] { return list->count() == 1; }), "Fixture search result was missing.");
    };
    const auto openAuth = [&](const QByteArray& mode) {
        qputenv("PEEKPASS_FAKE_PASS_MODE", mode);
        if (window.isVisible())
            window.hide();
        window.showQuick();
        check(until([&] { return auth->isVisible(); }), "Authentication panel was missing.");
    };
    const auto visibleDetail = []() -> ItemDetailDialog* {
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (widget->property("peekpassDetailWindow").toBool() && widget->isVisible())
                return static_cast<ItemDetailDialog*>(widget);
        }
        return nullptr;
    };
    const auto snapshotDetails = [&](const QString& name) {
        activateShortcut(search, Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
        auto* detail = visibleDetail();
        check(detail != nullptr, "Details shortcut did not open the dialog.");
        if (detail) {
            snapshot(*detail, name);
            detail->close();
        }
    };

    AppSettings::setShortcutPreset(QStringLiteral("1password"));
    AppSettings::setReopenRetentionSeconds(30);
    AppSettings::setVerifySessionBeforeCopyEnabled(false);
    seed();

    QTemporaryDir traceDirectory;
    const QString tracePath = traceDirectory.filePath(QStringLiteral("commands.txt"));
    qputenv("PEEKPASS_FAKE_PASS_TRACE", tracePath.toUtf8());
    qputenv("PEEKPASS_FAKE_PASS_MODE", "slow-info");
    copyPassword();
    check(QApplication::clipboard()->text() == QStringLiteral("fixture-password"),
        "Instant copy waited for the provider.");
    check(!window.isVisible(), "Successful copy did not hide the window.");
    window.showQuick();
    check(search->isEnabled() && list->isEnabled() && list->isVisible() && list->count() == 1 && !busy->isVisible(),
        "Cached reopen waited for background validation or failed to restore search.");
    window.hide();
    window.showQuick();
    check(search->text().isEmpty() && list->count() == 0, "Preserved search was restored more than once.");
    check(until([&] { return QFileInfo::exists(tracePath); }), "Instant copy did not start background status validation.");

    AppSettings::setVerifySessionBeforeCopyEnabled(true);
    search->setText(QStringLiteral("fixture"));
    QApplication::clipboard()->setText(QStringLiteral("sentinel"));
    copyPassword();
    search->setText(QStringLiteral("does-not-match"));
    check(list->count() == 0 && window.isVisible() && QApplication::clipboard()->text() == QStringLiteral("sentinel"),
        "Strict copy changed the clipboard or hid the window before verification.");
    check(until([] { return QApplication::clipboard()->text() == QStringLiteral("fixture-password"); }),
        "Strict copy lost the selected item after its row was filtered out.");
    {
        QFile trace(tracePath);
        check(trace.open(QIODevice::ReadOnly) && trace.readAll().split('\n').count(QByteArray("info --output json")) == 2,
            "Cached reopening made redundant provider calls.");
    }
    qunsetenv("PEEKPASS_FAKE_PASS_TRACE");

    seed();
    window.hide();
    qputenv("PEEKPASS_FAKE_PASS_MODE", "slow-list");
    bool synced = false;
    window.setNotificationCallback([&](const QString&) { synced = true; });
    window.syncVaultNow();
    window.showQuick();
    search->setText(QStringLiteral("Example"));
    check(list->count() == 1 && search->isEnabled() && !busy->isVisible(),
        "Reopening promoted a quiet refresh into a foreground load.");
    window.hide();
    check(until([&] { return synced; }), "Background sync did not complete.");
    window.setNotificationCallback({});

    seed();
    qputenv("PEEKPASS_FAKE_PASS_MODE", "locked");
    QApplication::clipboard()->setText(QStringLiteral("sentinel"));
    copyPassword();
    check(until([&] { return auth->isVisible(); }), "External lock did not show unlock.");
    check(QApplication::clipboard()->text() == QStringLiteral("sentinel") && list->count() == 0,
        "Strict external lock exposed the password or left stale rows.");

    window.hide();
    seed();
    AppSettings::setVerifySessionBeforeCopyEnabled(false);
    qputenv("PEEKPASS_FAKE_PASS_MODE", "locked");
    copyPassword();
    check(QApplication::clipboard()->text() == QStringLiteral("fixture-password"),
        "Instant copy failed before background lock detection.");
    check(until([] { return QApplication::clipboard()->text().isEmpty(); }),
        "Background external lock did not clear PeekPass clipboard content.");

    seed();
    snapshot(window, QStringLiteral("search-dark"));
    snapshotDetails(QStringLiteral("detail-dark"));
    activateShortcut(search, Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
    if (auto* detail = visibleDetail()) {
        QPushButton* copy = nullptr;
        for (auto* button : detail->findChildren<QPushButton*>()) {
            if (button->text() == QStringLiteral("Copy")) {
                copy = button;
                break;
            }
        }
        check(copy != nullptr, "Detail field copy button was missing.");
        if (copy) {
            AppSettings::setVerifySessionBeforeCopyEnabled(true);
            QApplication::clipboard()->setText(QStringLiteral("detail-sentinel"));
            qputenv("PEEKPASS_FAKE_PASS_MODE", "slow-info");
            copy->click();
            check(copy->text() == QStringLiteral("Copy")
                    && QApplication::clipboard()->text() == QStringLiteral("detail-sentinel"),
                "Details claimed that copying succeeded before verification.");
            check(until([&] { return copy->text() == QStringLiteral("Copied"); }),
                "Details did not confirm the settled copy.");
            check(QApplication::clipboard()->text() != QStringLiteral("detail-sentinel"),
                "Details reported success without writing to the clipboard.");
            qunsetenv("PEEKPASS_FAKE_PASS_MODE");
            AppSettings::setVerifySessionBeforeCopyEnabled(false);
        }
        detail->close();
    } else {
        check(false, "Could not reopen the detail dialog to test settled feedback.");
    }

    search->clear();
    snapshot(window, QStringLiteral("empty-search-dark"));
    search->setText(QStringLiteral("Example"));
    QSet<int> hintRows;
    for (QLabel* hint : footer->findChildren<QLabel*>(QStringLiteral("footerShortcut"))) {
        if (hint->isVisible()) {
            hintRows.insert(hint->y());
            check(footer->rect().contains(hint->geometry()), "A shortcut hint is clipped.");
        }
    }
    check(hintRows.size() == 2, "Shortcut hints must use exactly two rows.");

    qputenv("PEEKPASS_FAKE_PASS_MODE", "unauthenticated");
    window.syncVaultNow();
    check(until([&] { return auth->isVisible(); }), "External logout did not show connection screen.");
    snapshot(window, QStringLiteral("proton-connect-dark"));
    check(!password->isVisible() && !email->isVisible(), "Proton connection requested account credentials.");
    check(browser->isVisible(), "Browser sign-in button was missing.");
    check(window.rect().contains(submit->mapTo(&window, submit->rect().bottomRight())), "Connection button is clipped.");

    {
        SettingsDialog darkSettings;
        snapshot(darkSettings, QStringLiteral("settings-dark"));
        darkSettings.hide();
    }

    AppSettings::setPasswordManagerType(QStringLiteral("bitwarden"));
    window.applySettings();
    check(until([&] { return password->isVisible(); }), "Bitwarden auth panel did not load.");
    snapshot(window, QStringLiteral("bitwarden-login-dark"));
    AppSettings::setTheme(QStringLiteral("light"));
    AppSettings::setLanguage(QStringLiteral("ko"));
    window.applySettings();
    snapshot(window, QStringLiteral("bitwarden-login-light-ko"));
    check(password->isVisible(), "Bitwarden master-password field was missing.");

    AppSettings::setPasswordManagerType(QStringLiteral("protonpass"));
    window.applySettings();
    openAuth("unauthenticated");
    check(until([&] { return auth->isVisible() && browser->isVisible(); }), "Proton auth panel did not load.");
    snapshot(window, QStringLiteral("proton-connect-light-ko"));
    {
        SettingsDialog settings;
        snapshot(settings, QStringLiteral("settings-light-ko"));
        settings.hide();
    }
    window.hide();
    seed();
    snapshotDetails(QStringLiteral("detail-light-ko"));
    window.hide();

    const QByteArray releasePayload = R"({
        "tag_name": "v0.3.7",
        "html_url": "https://github.com/XzP9myVYk6/peekpass/releases/tag/v0.3.7",
        "body": "- Added SHA-256 verification and icon resource\n- Added automatic background preload recovery",
        "assets": [
            {
                "name": "peekpass-v0.3.7-win64.zip",
                "browser_download_url": "https://github.com/XzP9myVYk6/peekpass/releases/download/v0.3.7/peekpass-v0.3.7-win64.zip",
                "size": 123456
            },
            {
                "name": "peekpass-0.3.7-win64-setup.exe",
                "browser_download_url": "https://github.com/XzP9myVYk6/peekpass/releases/download/v0.3.7/peekpass-0.3.7-win64-setup.exe",
                "size": 654321
            },
            {
                "name": "SHA256SUMS.txt",
                "browser_download_url": "https://github.com/XzP9myVYk6/peekpass/releases/download/v0.3.7/SHA256SUMS.txt",
                "size": 256
            }
        ]
    })";

    QString parseError;
    const UpdateReleaseInfo newerInfo = UpdateChecker::parseLatestReleaseJson(
        releasePayload,
        QStringLiteral("0.3.6"),
        &parseError);
    check(parseError.isEmpty(), "Valid GitHub release JSON returned a parse error.");
    check(newerInfo.updateAvailable, "Newer release was not detected as an available update.");
    check(newerInfo.latestVersion == QStringLiteral("0.3.7"), "Latest version string was not normalized.");
    check(newerInfo.installerName == QStringLiteral("peekpass-0.3.7-win64-setup.exe"),
        "Installer asset name was not selected.");
    check(newerInfo.installerSize == 654321, "Installer asset size did not match.");
    check(newerInfo.checksumsUrl.endsWith(QStringLiteral("/SHA256SUMS.txt")),
        "Checksums asset URL was not extracted.");

    const QByteArray sampleChecksums =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  peekpass-0.3.7-win64-setup.exe\n"
        "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210  peekpass-v0.3.7-win64.zip\n";
    check(UpdateChecker::parseSha256SumForFile(sampleChecksums, QStringLiteral("peekpass-0.3.7-win64-setup.exe"))
            == QStringLiteral("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"),
        "SHA-256 checksum parser did not match the installer entry.");

    const UpdateReleaseInfo sameInfo = UpdateChecker::parseLatestReleaseJson(
        releasePayload,
        QStringLiteral("0.3.7"),
        &parseError);
    check(!sameInfo.updateAvailable, "Current version was falsely marked as needing an update.");

    // Regression: untrusted html_url rejected & SHA256SUMS.txt preferred over secondary .sha256 assets
    const QByteArray trickyReleasePayload = R"({
        "tag_name": "v0.3.8",
        "html_url": "file:///C:/Windows/System32/calc.exe",
        "body": "Test",
        "assets": [
            {
                "name": "peekpass-0.3.8-win64-setup.exe",
                "browser_download_url": "https://github.com/XzP9myVYk6/peekpass/releases/download/v0.3.8/peekpass-0.3.8-win64-setup.exe",
                "size": 654321
            },
            {
                "name": "SHA256SUMS.txt",
                "browser_download_url": "https://github.com/XzP9myVYk6/peekpass/releases/download/v0.3.8/SHA256SUMS.txt",
                "size": 256
            },
            {
                "name": "peekpass-v0.3.8-win64.zip.sha256",
                "browser_download_url": "https://github.com/XzP9myVYk6/peekpass/releases/download/v0.3.8/peekpass-v0.3.8-win64.zip.sha256",
                "size": 128
            }
        ]
    })";
    const UpdateReleaseInfo trickyInfo = UpdateChecker::parseLatestReleaseJson(
        trickyReleasePayload,
        QStringLiteral("0.3.7"),
        &parseError);
    check(trickyInfo.releaseUrl == QStringLiteral("https://github.com/XzP9myVYk6/peekpass/releases/latest"),
        "Untrusted html_url was not rejected.");
    check(trickyInfo.checksumsUrl.endsWith(QStringLiteral("/SHA256SUMS.txt")),
        "Secondary .sha256 asset overwrote SHA256SUMS.txt.");

    // Regression: WinHotkey shifted-key support & modifier-less rejection
    check(WinHotkey::isSupportedHotkey(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Space)),
        "Standard Ctrl+Shift+Space hotkey was rejected.");
    check(WinHotkey::isSupportedHotkey(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Question)),
        "Shifted Ctrl+Shift+? hotkey was rejected.");
    check(WinHotkey::isSupportedHotkey(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Bar)),
        "Shifted Ctrl+Shift+| hotkey was rejected.");
    check(!WinHotkey::isSupportedHotkey(QKeySequence(Qt::Key_Space)),
        "Modifier-less Space hotkey was accepted.");

    // Regression: TotpGenerator rejects hotp, handles invalid params, and supports 10-digit codes without overflow
    QString totpErr;
    check(TotpGenerator::generateTotpCode(
            QStringLiteral("otpauth://hotp/Test?secret=JBSWY3DPEHPK3PXP&counter=1"),
            &totpErr).isEmpty(),
        "TotpGenerator erroneously accepted an HOTP URI.");
    const TotpCodeInfo defaultFallbackTotp = TotpGenerator::generateTotpInfo(
        QStringLiteral("otpauth://totp/Test?secret=JBSWY3DPEHPK3PXP&digits=&period=abc"),
        &totpErr);
    check(defaultFallbackTotp.code.size() == 6 && defaultFallbackTotp.period == 30,
        "Invalid digits/period query params did not fall back to defaults 6/30.");
    const TotpCodeInfo tenDigitTotp = TotpGenerator::generateTotpInfo(
        QStringLiteral("otpauth://totp/Test?secret=JBSWY3DPEHPK3PXP&digits=10"),
        &totpErr);
    check(tenDigitTotp.code.size() == 10,
        "10-digit TOTP code was not generated cleanly.");

    UpdateDialog updateDialog(newerInfo);
    snapshot(updateDialog, QStringLiteral("update-dialog-light-ko"));
    updateDialog.hide();
}
}

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
        if (type == QtCriticalMsg || type == QtFatalMsg)
            std::fprintf(stderr, "%s\n", qPrintable(message));
    });
#ifdef Q_OS_WIN
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/segoeui.ttf"));
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/malgun.ttf"));
    app.setFont(QFont(QStringLiteral("Segoe UI"), 10));
#endif
    app.setQuitOnLastWindowClosed(false);
    app.setOrganizationName(QStringLiteral("peekpass-tests"));
    app.setApplicationName(QStringLiteral("quick-window-tests"));
    if (app.arguments().size() != 3)
        return 2;
    QTemporaryDir settingsDirectory;
    check(settingsDirectory.isValid(), "Could not create isolated settings.");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());
    AppSettings::setCredentialSessionStorageEnabled(false);
    AppSettings::setPasswordManagerType(QStringLiteral("protonpass"));
    AppSettings::setProtonPassProgramOverride(QFileInfo(app.arguments().at(1)).absoluteFilePath());
    AppSettings::setFetchFaviconsFromWeb(false);
    AppSettings::setAutoSyncIntervalMinutes(0);
    AppSettings::setCloseOnFocusLoss(false);
    AppSettings::setLanguage(QStringLiteral("en"));
    AppSettings::setTheme(QStringLiteral("dark"));
    runCliSetupTest(QStringLiteral("protonpass"), QFileInfo(app.arguments().at(1)).absoluteFilePath());
    runCliSetupTest(QStringLiteral("bitwarden"), QFileInfo(app.arguments().at(2)).absoluteFilePath());
    AppSettings::setPasswordManagerType(QStringLiteral("protonpass"));
    runWindowTests();

    QTemporaryDir runtimeDirectory;
    {
        SingleInstance first(runtimeDirectory.path());
        check(first.start() == SingleInstance::Result::Primary, "Primary instance failed to start.");
        if (!first.errorString().isEmpty())
            std::fprintf(stderr, "%s\n", qPrintable(first.errorString()));
        int activations = 0;
        int quitRequests = 0;
        first.setActivationHandler([&] { ++activations; });
        first.setQuitHandler([&] { ++quitRequests; });
        auto secondary = QtConcurrent::run([directory = runtimeDirectory.path()] {
            SingleInstance second(directory);
            const auto result = second.start();
            if (result == SingleInstance::Result::Error)
                std::fprintf(stderr, "%s\n", qPrintable(second.errorString()));
            return result;
        });
        check(until([&] { return secondary.isFinished(); }), "Secondary instance timed out.");
        check(secondary.result() == SingleInstance::Result::ActivatedExisting,
            "Duplicate instance did not forward activation.");
        check(until([&] { return activations == 1; }), "Primary did not receive the activation message.");

        auto quitter = QtConcurrent::run([directory = runtimeDirectory.path()] {
            SingleInstance helper(directory);
            return helper.requestQuit(0);
        });
        check(until([&] { return quitter.isFinished(); }), "Quit request timed out.");
        check(quitter.result(), "Quit helper failed to signal primary instance.");
        check(until([&] { return quitRequests == 1; }), "Primary did not receive the quit request.");
    }
    SingleInstance replacement(runtimeDirectory.path());
    check(replacement.start() == SingleInstance::Result::Primary, "Instance lock was not released on exit.");
    if (!failures)
        qInfo("Vault invalidation, clipboard, UI, and single-instance tests passed.");
    return failures ? 1 : 0;
}
