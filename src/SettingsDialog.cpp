#include "SettingsDialog.h"

#include "AppSettings.h"
#include "I18n.h"
#include "PasswordManager.h"
#include "UpdateChecker.h"
#include "WinHotkey.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSizePolicy>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTranslator>
#include <QVBoxLayout>
#include <QtGlobal>

namespace
{
QString recommendedFontFamily(const QString& languageCode)
{
    const QString normalized = languageCode.trimmed().toLower();
    const QStringList candidates = normalized.startsWith(QStringLiteral("ko"))
        ? QStringList { QStringLiteral("맑은 고딕"), QStringLiteral("Malgun Gothic"), QStringLiteral("Noto Sans CJK KR"), QStringLiteral("Noto Sans KR") }
        : QStringList { QStringLiteral("Segoe UI"), QStringLiteral("Arial") };
    const QStringList families = QFontDatabase::families();

    for (const QString& candidate : candidates) {
        for (const QString& family : families) {
            if (family.compare(candidate, Qt::CaseInsensitive) == 0)
                return family;
        }
    }

    return QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
}

int recommendedFontSize(const QString& languageCode)
{
    return languageCode.trimmed().toLower().startsWith(QStringLiteral("ko")) ? 13 : 12;
}
}

SettingsDialog::SettingsDialog(QWidget* parent, const QString& cliProviderId)
    : QDialog(parent)
{
    setWindowTitle(QCoreApplication::translate("SettingsDialog", "peekpass Settings"));
    setModal(true);
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    resize(760, 640);
    setMinimumSize(700, 520);

    m_languageCombo = new QComboBox(this);
    const QString currentLanguage = AppSettings::language();
    const QStringList languageCodes = I18n::availableLanguageCodes();
    for (const QString& code : languageCodes)
        m_languageCombo->addItem(I18n::languageName(code), code);
    const int languageIndex = m_languageCombo->findData(currentLanguage);
    m_languageCombo->setCurrentIndex(languageIndex >= 0 ? languageIndex : m_languageCombo->findData(QStringLiteral("en")));
    m_languageCombo->setMinimumWidth(240);
    m_languageCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_themeCombo = new QComboBox(this);
    m_themeCombo->addItem(QCoreApplication::translate("SettingsDialog", "Dark"), "dark");
    m_themeCombo->addItem(QCoreApplication::translate("SettingsDialog", "Light"), "light");
    const int themeIndex = m_themeCombo->findData(AppSettings::theme());
    m_themeCombo->setCurrentIndex(themeIndex >= 0 ? themeIndex : 0);
    m_themeCombo->setMinimumWidth(240);
    m_themeCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_passwordManagerCombo = new QComboBox(this);
    for (const VaultProviderInfo& provider : PasswordManager::providers())
        m_passwordManagerCombo->addItem(provider.displayName, provider.id);
    const int passwordManagerIndex = m_passwordManagerCombo->findData(PasswordManager::configuredProviderId());
    m_passwordManagerCombo->setCurrentIndex(passwordManagerIndex >= 0 ? passwordManagerIndex : 0);
    m_passwordManagerCombo->setMinimumWidth(240);
    m_passwordManagerCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_hotkeyEdit = new QKeySequenceEdit(AppSettings::showHotkey(), this);
    m_hotkeyEdit->setMaximumSequenceLength(1);
    m_hotkeyEdit->setMinimumWidth(240);
    m_hotkeyEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_shortcutPresetCombo = new QComboBox(this);
    m_shortcutPresetCombo->addItem(QCoreApplication::translate("SettingsDialog", "1Password style"), "1password");
    m_shortcutPresetCombo->addItem(QCoreApplication::translate("SettingsDialog", "Bitwarden style"), "bitwarden");
    const int shortcutPresetIndex = m_shortcutPresetCombo->findData(AppSettings::shortcutPreset());
    m_shortcutPresetCombo->setCurrentIndex(shortcutPresetIndex >= 0 ? shortcutPresetIndex : 0);
    m_shortcutPresetCombo->setMinimumWidth(240);
    m_shortcutPresetCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    const auto configureSpinBox = [](QSpinBox* spinBox, int width) {
        spinBox->setFixedWidth(width);
    };

    m_widthSpin = new QSpinBox(this);
    m_widthSpin->setRange(360, 1200);
    m_widthSpin->setSuffix(" px");
    m_widthSpin->setValue(AppSettings::windowWidth());
    configureSpinBox(m_widthSpin, 126);

    m_heightSpin = new QSpinBox(this);
    m_heightSpin->setRange(180, 900);
    m_heightSpin->setSuffix(" px");
    m_heightSpin->setValue(AppSettings::windowHeight());
    configureSpinBox(m_heightSpin, 126);

    m_resultLimitSpin = new QSpinBox(this);
    m_resultLimitSpin->setRange(1, 20);
    m_resultLimitSpin->setSuffix(QCoreApplication::translate("SettingsDialog", " rows"));
    m_resultLimitSpin->setValue(AppSettings::searchResultLimit());
    configureSpinBox(m_resultLimitSpin, 116);

    m_showShortcutHintsCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Shortcut hints"), this);
    m_showShortcutHintsCheck->setChecked(AppSettings::showShortcutHints());

    m_showResultIconsCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Show icons"), this);
    m_showResultIconsCheck->setChecked(AppSettings::showResultIcons());

    m_fetchFaviconsFromWebCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Web favicons"), this);
    m_fetchFaviconsFromWebCheck->setChecked(AppSettings::fetchFaviconsFromWeb());

    m_showResultUsernameCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Username"), this);
    m_showResultUsernameCheck->setChecked(AppSettings::showResultUsername());

    m_showResultUriCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Website"), this);
    m_showResultUriCheck->setChecked(AppSettings::showResultUri());

    m_showResultTypeCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Item type"), this);
    m_showResultTypeCheck->setChecked(AppSettings::showResultType());

    auto* resultFieldsLayout = new QHBoxLayout;
    resultFieldsLayout->setContentsMargins(0, 0, 0, 0);
    resultFieldsLayout->setSpacing(12);
    resultFieldsLayout->addWidget(m_showResultUsernameCheck);
    resultFieldsLayout->addWidget(m_showResultUriCheck);
    resultFieldsLayout->addWidget(m_showResultTypeCheck);
    resultFieldsLayout->addStretch(1);

    m_fontCombo = new QFontComboBox(this);
    m_fontCombo->setCurrentFont(QFont(AppSettings::quickFontFamily()));
    m_fontCombo->setMinimumWidth(220);
    m_fontCombo->setFixedWidth(240);

    m_fontSizeSpin = new QSpinBox(this);
    m_fontSizeSpin->setRange(9, 22);
    m_fontSizeSpin->setSuffix(" px");
    m_fontSizeSpin->setValue(AppSettings::quickFontSize());
    configureSpinBox(m_fontSizeSpin, 96);

    m_fontBoldCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Bold"), this);
    m_fontBoldCheck->setChecked(AppSettings::quickFontBold());

    auto* fontLayout = new QHBoxLayout;
    fontLayout->setContentsMargins(0, 0, 0, 0);
    fontLayout->setSpacing(8);
    fontLayout->addWidget(m_fontCombo);
    fontLayout->addWidget(m_fontSizeSpin);
    fontLayout->addWidget(m_fontBoldCheck);
    fontLayout->addStretch(1);

    m_customPositionCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Custom"), this);
    m_customPositionCheck->setChecked(AppSettings::customWindowPositionEnabled());

    m_positionXSpin = new QSpinBox(this);
    m_positionXSpin->setRange(-20000, 20000);
    m_positionXSpin->setPrefix("X ");
    m_positionXSpin->setSuffix(" px");
    m_positionXSpin->setValue(AppSettings::windowPositionX());
    configureSpinBox(m_positionXSpin, 112);

    m_positionYSpin = new QSpinBox(this);
    m_positionYSpin->setRange(-20000, 20000);
    m_positionYSpin->setPrefix("Y ");
    m_positionYSpin->setSuffix(" px");
    m_positionYSpin->setValue(AppSettings::windowPositionY());
    configureSpinBox(m_positionYSpin, 112);

    auto* positionLayout = new QHBoxLayout;
    positionLayout->setContentsMargins(0, 0, 0, 0);
    positionLayout->setSpacing(8);
    positionLayout->addWidget(m_customPositionCheck);
    positionLayout->addWidget(m_positionXSpin);
    positionLayout->addWidget(m_positionYSpin);
    positionLayout->addStretch(1);

    m_opacitySlider = new QSlider(Qt::Horizontal, this);
    m_opacitySlider->setRange(70, 100);
    m_opacitySlider->setValue(qRound(AppSettings::windowOpacity() * 100.0));
    m_opacitySlider->setFixedWidth(260);

    m_opacityValue = new QLabel(this);
    m_opacityValue->setFixedWidth(42);
    updateOpacityLabel();

    auto* opacityLayout = new QHBoxLayout;
    opacityLayout->setContentsMargins(0, 0, 0, 0);
    opacityLayout->setSpacing(8);
    opacityLayout->addWidget(m_opacitySlider);
    opacityLayout->addWidget(m_opacityValue);
    opacityLayout->addStretch(1);

    m_cornerCombo = new QComboBox(this);
    m_cornerCombo->addItem(QCoreApplication::translate("SettingsDialog", "Square"), false);
    m_cornerCombo->addItem(QCoreApplication::translate("SettingsDialog", "Rounded"), true);
    m_cornerCombo->setCurrentIndex(AppSettings::roundedCorners() ? 1 : 0);
    m_cornerCombo->setFixedWidth(120);

    auto* shortcutsTitle = new QLabel(QCoreApplication::translate("SettingsDialog", "Shortcuts"), this);
    shortcutsTitle->setObjectName("settingsSectionTitle");

    m_shortcutsLabel = new QLabel(this);
    m_shortcutsLabel->setObjectName("settingsShortcutText");
    m_shortcutsLabel->setWordWrap(true);
    m_shortcutsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_reopenRetentionSpin = new QSpinBox(this);
    m_reopenRetentionSpin->setRange(0, 120);
    m_reopenRetentionSpin->setSuffix(QCoreApplication::translate("SettingsDialog", " sec"));
    m_reopenRetentionSpin->setSpecialValueText(QCoreApplication::translate("SettingsDialog", "Disabled"));
    m_reopenRetentionSpin->setValue(AppSettings::reopenRetentionSeconds());
    configureSpinBox(m_reopenRetentionSpin, 124);

    m_autoSyncIntervalSpin = new QSpinBox(this);
    m_autoSyncIntervalSpin->setRange(0, 1440);
    m_autoSyncIntervalSpin->setSuffix(QCoreApplication::translate("SettingsDialog", " min"));
    m_autoSyncIntervalSpin->setSpecialValueText(QCoreApplication::translate("SettingsDialog", "Disabled"));
    m_autoSyncIntervalSpin->setValue(AppSettings::autoSyncIntervalMinutes());
    configureSpinBox(m_autoSyncIntervalSpin, 124);

    m_closeOnFocusLossCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Close on focus loss"), this);
    m_closeOnFocusLossCheck->setChecked(AppSettings::closeOnFocusLoss());

    m_notifyOnCopyCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Show notification after copying"), this);
    m_notifyOnCopyCheck->setChecked(AppSettings::notifyOnCopyEnabled());

    m_credentialSessionStorageCheck = new QCheckBox(
        QCoreApplication::translate("SettingsDialog", "Remember Bitwarden unlock across restarts"),
        this);
    m_credentialSessionStorageCheck->setChecked(AppSettings::credentialSessionStorageEnabled());
    m_credentialSessionStorageCheck->setToolTip(
        QCoreApplication::translate("SettingsDialog", "Saves the Bitwarden CLI session key in Windows Credential Manager so the vault stays unlocked after peekpass or Windows restarts. Any program running as your Windows user can read it."));

    m_verifySessionBeforeCopyCheck = new QCheckBox(
        QCoreApplication::translate("SettingsDialog", "Verify CLI session before every copy (strict)"),
        this);
    m_verifySessionBeforeCopyCheck->setChecked(AppSettings::verifySessionBeforeCopyEnabled());
    m_verifySessionBeforeCopyCheck->setToolTip(
        QCoreApplication::translate("SettingsDialog", "When off (default), items copy immediately from cache and the CLI session is verified in the background. When on, each copy waits for a live CLI check first."));

    m_clearHiddenVaultCacheCheck = new QCheckBox(
        QCoreApplication::translate("SettingsDialog", "Clear vault cache after 5 minutes hidden"), this);
    m_clearHiddenVaultCacheCheck->setChecked(AppSettings::clearHiddenVaultCacheEnabled());
    m_clearHiddenVaultCacheCheck->setToolTip(
        QCoreApplication::translate("SettingsDialog", "Clears vault items from memory after the quick access window has been hidden for 5 minutes. Reopening after that reloads the items from the CLI."));

    m_secretRetentionSpin = new QSpinBox(this);
    m_secretRetentionSpin->setRange(0, 1440);
    m_secretRetentionSpin->setSuffix(QCoreApplication::translate("SettingsDialog", " min"));
    m_secretRetentionSpin->setSpecialValueText(QCoreApplication::translate("SettingsDialog", "Never"));
    m_secretRetentionSpin->setValue(AppSettings::secretRetentionMinutes());
    m_secretRetentionSpin->setToolTip(
        QCoreApplication::translate("SettingsDialog", "Drops passwords, TOTP seeds and other secret fields from memory after the window has been hidden this long, and whenever Windows locks or sleeps. Item names stay, so search still opens instantly; copying then fetches the secret from the CLI."));
    configureSpinBox(m_secretRetentionSpin, 124);

    m_startOnLoginCheck = new QCheckBox(QCoreApplication::translate("SettingsDialog", "Start with Windows"), this);
    m_startOnLoginCheck->setChecked(AppSettings::startOnLoginEnabled());
    m_startOnLoginCheck->setToolTip(
        QCoreApplication::translate("SettingsDialog", "Registers the deployed peekpass executable for the current Windows user. Bare development builds without Qt runtime files cannot be registered."));

    m_autoCheckUpdatesCheck = new QCheckBox(
        QCoreApplication::translate("SettingsDialog", "Check for updates automatically on startup"),
        this);
    m_autoCheckUpdatesCheck->setChecked(AppSettings::autoCheckUpdatesEnabled());

    m_checkUpdatesButton = new QPushButton(
        QCoreApplication::translate("SettingsDialog", "Check for updates..."),
        this);

    m_logoutButton = new QPushButton(QCoreApplication::translate("SettingsDialog", "Log out of Bitwarden..."), this);
    m_logoutButton->setObjectName("dangerButton");
    m_logoutButton->setToolTip(
        QCoreApplication::translate("SettingsDialog", "Run bw logout and remove the stored peekpass session."));

    m_resetButton = new QPushButton(QCoreApplication::translate("SettingsDialog", "Reset peekpass..."), this);
    m_resetButton->setObjectName("dangerButton");
    m_resetButton->setToolTip(
        QCoreApplication::translate("SettingsDialog", "Log out installed password-manager CLIs and clear all local peekpass data."));

    m_bwPathEdit = new QLineEdit(AppSettings::bwProgramOverride(), this);
    m_bwPathEdit->setMinimumWidth(120);
    m_bwPathEdit->setPlaceholderText(
        QCoreApplication::translate("SettingsDialog", "Auto: app folder bw.exe, then PATH bw"));

    auto* browseButton = new QPushButton(QCoreApplication::translate("SettingsDialog", "Browse..."), this);
    auto* autoButton = new QPushButton(QCoreApplication::translate("SettingsDialog", "Auto"), this);

    auto* bwLayout = new QHBoxLayout;
    bwLayout->setContentsMargins(0, 0, 0, 0);
    bwLayout->addWidget(m_bwPathEdit, 1);
    bwLayout->addWidget(browseButton);
    bwLayout->addWidget(autoButton);

    m_protonPassPathEdit = new QLineEdit(AppSettings::protonPassProgramOverride(), this);
    m_protonPassPathEdit->setMinimumWidth(120);
    m_protonPassPathEdit->setPlaceholderText(
        QCoreApplication::translate("SettingsDialog", "Auto: app folder, standard Proton Pass install, then PATH pass-cli"));

    auto* protonBrowseButton = new QPushButton(QCoreApplication::translate("SettingsDialog", "Browse..."), this);
    auto* protonAutoButton = new QPushButton(QCoreApplication::translate("SettingsDialog", "Auto"), this);

    auto* protonPassLayout = new QHBoxLayout;
    protonPassLayout->setContentsMargins(0, 0, 0, 0);
    protonPassLayout->addWidget(m_protonPassPathEdit, 1);
    protonPassLayout->addWidget(protonBrowseButton);
    protonPassLayout->addWidget(protonAutoButton);

    auto* sizeLayout = new QHBoxLayout;
    sizeLayout->setContentsMargins(0, 0, 0, 0);
    sizeLayout->setSpacing(8);
    sizeLayout->addWidget(m_widthSpin);
    sizeLayout->addWidget(m_heightSpin);
    sizeLayout->addStretch(1);

    auto* searchDisplayLayout = new QGridLayout;
    searchDisplayLayout->setContentsMargins(0, 0, 0, 0);
    searchDisplayLayout->setHorizontalSpacing(10);
    searchDisplayLayout->setVerticalSpacing(4);
    searchDisplayLayout->addWidget(m_resultLimitSpin, 0, 0);
    searchDisplayLayout->addWidget(m_showShortcutHintsCheck, 0, 1);
    searchDisplayLayout->addWidget(m_showResultIconsCheck, 1, 0);
    searchDisplayLayout->addWidget(m_fetchFaviconsFromWebCheck, 1, 1);
    searchDisplayLayout->setColumnStretch(1, 1);

    auto* note = new QLabel(
        QCoreApplication::translate("SettingsDialog", "Leave bw.exe empty to use bw.exe beside peekpass first, then bw from PATH. Session storage does not store the master password."),
        this);
    note->setWordWrap(true);
    note->setObjectName("settingsNote");

    const QString bwInstallUrl = PasswordManager::providerInfo(QStringLiteral("bitwarden")).cliInstallUrl;
    auto* cliDocs = new QLabel(
        QString("%1 <a href=\"%2\">%2</a>")
            .arg(QCoreApplication::translate("SettingsDialog", "Bitwarden CLI download and setup:"), bwInstallUrl),
        this);
    cliDocs->setObjectName("settingsLink");
    cliDocs->setTextFormat(Qt::RichText);
    cliDocs->setTextInteractionFlags(Qt::TextBrowserInteraction);
    cliDocs->setOpenExternalLinks(true);
    cliDocs->setWordWrap(true);

    auto* protonNote = new QLabel(
        QCoreApplication::translate("SettingsDialog", "Leave pass-cli.exe empty to use the copy beside peekpass first, then the standard Proton Pass install, then pass-cli from PATH. Proton Pass CLI keeps its own local session."),
        this);
    protonNote->setWordWrap(true);
    protonNote->setObjectName("settingsNote");

    const QString protonInstallUrl = PasswordManager::providerInfo(QStringLiteral("protonpass")).cliInstallUrl;
    auto* protonCliDocs = new QLabel(
        QString("%1 <a href=\"%2\">%2</a>")
            .arg(QCoreApplication::translate("SettingsDialog", "Proton Pass CLI installation:"), protonInstallUrl),
        this);
    protonCliDocs->setObjectName("settingsLink");
    protonCliDocs->setTextFormat(Qt::RichText);
    protonCliDocs->setTextInteractionFlags(Qt::TextBrowserInteraction);
    protonCliDocs->setOpenExternalLinks(true);
    protonCliDocs->setWordWrap(true);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    if (QPushButton* okButton = buttons->button(QDialogButtonBox::Ok))
        okButton->setText(QCoreApplication::translate("SettingsDialog", "OK"));
    if (QPushButton* cancelButton = buttons->button(QDialogButtonBox::Cancel))
        cancelButton->setText(QCoreApplication::translate("SettingsDialog", "Cancel"));

    auto* tabs = new QTabWidget(this);
    tabs->setObjectName("settingsTabs");

    const auto makeTab = [this, tabs](const QString& title) {
        auto* scrollArea = new QScrollArea(this);
        scrollArea->setObjectName("settingsScrollArea");
        scrollArea->setWidgetResizable(true);

        auto* page = new QWidget(scrollArea);
        auto* pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(12, 10, 12, 10);
        pageLayout->setSpacing(10);

        scrollArea->setWidget(page);
        tabs->addTab(scrollArea, title);
        return pageLayout;
    };

    const auto makeGroup = [this](const QString& title, QVBoxLayout* parentLayout) {
        auto* group = new QGroupBox(title, this);
        group->setObjectName("settingsGroup");

        auto* groupForm = new QFormLayout(group);
        groupForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        groupForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
        groupForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        groupForm->setFormAlignment(Qt::AlignTop);
        groupForm->setHorizontalSpacing(16);
        groupForm->setVerticalSpacing(8);

        parentLayout->addWidget(group);
        return groupForm;
    };

    auto* generalTab = makeTab(QCoreApplication::translate("SettingsDialog", "General"));
    auto* generalForm = makeGroup(QCoreApplication::translate("SettingsDialog", "General"), generalTab);
    generalForm->addRow(QCoreApplication::translate("SettingsDialog", "Language"), m_languageCombo);
    generalForm->addRow(QCoreApplication::translate("SettingsDialog", "Theme"), m_themeCombo);
    generalForm->addRow(QCoreApplication::translate("SettingsDialog", "Quick access hotkey"), m_hotkeyEdit);
    generalForm->addRow(QCoreApplication::translate("SettingsDialog", "Shortcut set"), m_shortcutPresetCombo);

    generalForm->addRow(QCoreApplication::translate("SettingsDialog", "Password manager"), m_passwordManagerCombo);

    auto* shortcutPanel = new QGroupBox(this);
    shortcutPanel->setObjectName("settingsGroup");
    auto* shortcutColumn = new QVBoxLayout(shortcutPanel);
    shortcutColumn->setContentsMargins(12, 8, 12, 10);
    shortcutColumn->setSpacing(6);
    shortcutColumn->addWidget(shortcutsTitle);
    shortcutColumn->addWidget(m_shortcutsLabel);
    shortcutColumn->addStretch(1);
    generalTab->addWidget(shortcutPanel);
    generalTab->addStretch(1);

    auto* quickWindowTab = makeTab(QCoreApplication::translate("SettingsDialog", "Quick Window"));
    auto* displayForm = makeGroup(QCoreApplication::translate("SettingsDialog", "Search and Display"), quickWindowTab);
    displayForm->addRow(QCoreApplication::translate("SettingsDialog", "Window size"), sizeLayout);
    displayForm->addRow(QCoreApplication::translate("SettingsDialog", "Search/display"), searchDisplayLayout);
    displayForm->addRow(QCoreApplication::translate("SettingsDialog", "Result row fields"), resultFieldsLayout);

    auto* appearanceForm = makeGroup(QCoreApplication::translate("SettingsDialog", "Appearance"), quickWindowTab);
    appearanceForm->addRow(QCoreApplication::translate("SettingsDialog", "Quick window font"), fontLayout);
    appearanceForm->addRow(QCoreApplication::translate("SettingsDialog", "Window position"), positionLayout);
    appearanceForm->addRow(QCoreApplication::translate("SettingsDialog", "Opacity"), opacityLayout);
    appearanceForm->addRow(QCoreApplication::translate("SettingsDialog", "Corners"), m_cornerCombo);
    quickWindowTab->addStretch(1);

    auto* behaviorTab = makeTab(QCoreApplication::translate("SettingsDialog", "Behavior"));
    auto* behaviorForm = makeGroup(QCoreApplication::translate("SettingsDialog", "Behavior"), behaviorTab);
    behaviorForm->addRow(QCoreApplication::translate("SettingsDialog", "Keep search"), m_reopenRetentionSpin);
    behaviorForm->addRow(QCoreApplication::translate("SettingsDialog", "Auto sync"), m_autoSyncIntervalSpin);
    behaviorForm->addRow(m_closeOnFocusLossCheck);
    behaviorForm->addRow(m_notifyOnCopyCheck);

    auto* securityForm = makeGroup(QCoreApplication::translate("SettingsDialog", "Security and Startup"), behaviorTab);
    securityForm->addRow(m_credentialSessionStorageCheck);
    securityForm->addRow(m_verifySessionBeforeCopyCheck);
    securityForm->addRow(m_clearHiddenVaultCacheCheck);
    securityForm->addRow(QCoreApplication::translate("SettingsDialog", "Forget secrets when hidden"), m_secretRetentionSpin);
    securityForm->addRow(m_startOnLoginCheck);
    securityForm->addRow(m_autoCheckUpdatesCheck);

    auto* updateRowLayout = new QHBoxLayout;
    updateRowLayout->setContentsMargins(0, 0, 0, 0);
    updateRowLayout->setSpacing(8);
    auto* versionLabel = new QLabel(
        QCoreApplication::translate("SettingsDialog", "Current version: v%1").arg(QCoreApplication::applicationVersion()),
        this);
    versionLabel->setObjectName("settingsNote");
    updateRowLayout->addWidget(versionLabel);
    updateRowLayout->addStretch(1);
    updateRowLayout->addWidget(m_checkUpdatesButton);
    securityForm->addRow(updateRowLayout);

    securityForm->addRow(m_logoutButton);
    securityForm->addRow(m_resetButton);
    behaviorTab->addStretch(1);

    auto* bitwardenTab = makeTab(QCoreApplication::translate("SettingsDialog", "Bitwarden CLI"));
    if (cliProviderId == QStringLiteral("bitwarden"))
        tabs->setCurrentIndex(tabs->count() - 1);
    auto* bitwardenForm = makeGroup(QCoreApplication::translate("SettingsDialog", "Bitwarden CLI"), bitwardenTab);
    bitwardenForm->addRow(QCoreApplication::translate("SettingsDialog", "bw.exe location"), bwLayout);
    bitwardenTab->addWidget(note);
    bitwardenTab->addWidget(cliDocs);
    bitwardenTab->addStretch(1);

    auto* protonPassTab = makeTab(QCoreApplication::translate("SettingsDialog", "Proton Pass CLI"));
    if (cliProviderId == QStringLiteral("protonpass"))
        tabs->setCurrentIndex(tabs->count() - 1);
    auto* protonPassForm = makeGroup(QCoreApplication::translate("SettingsDialog", "Proton Pass CLI"), protonPassTab);
    protonPassForm->addRow(QCoreApplication::translate("SettingsDialog", "pass-cli location"), protonPassLayout);
    protonPassTab->addWidget(protonNote);
    protonPassTab->addWidget(protonCliDocs);
    protonPassTab->addStretch(1);

    auto* titleBar = new QHBoxLayout;
    titleBar->setContentsMargins(0, 0, 0, 0);
    auto* titleLabel = new QLabel(windowTitle(), this);
    titleLabel->setObjectName("settingsDialogTitle");
    titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* closeIconButton = new QPushButton(QStringLiteral("\u00D7"), this);
    closeIconButton->setObjectName("settingsCloseIconButton");
    closeIconButton->setCursor(Qt::PointingHandCursor);
    closeIconButton->setToolTip(QCoreApplication::translate("SettingsDialog", "Cancel"));
    connect(closeIconButton, &QPushButton::clicked, this, &QDialog::reject);
    titleBar->addWidget(titleLabel);
    titleBar->addStretch(1);
    titleBar->addWidget(closeIconButton);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);
    layout->addLayout(titleBar);
    layout->addWidget(tabs, 1);
    layout->addWidget(buttons);

    applyDialogStyle();
    updateWindowMask();

    connect(m_opacitySlider, &QSlider::valueChanged, this, [this] {
        updateOpacityLabel();
    });

    connect(m_languageCombo, &QComboBox::currentIndexChanged, this, [this] {
        applyRecommendedFontForLanguage(m_languageCombo->currentData().toString());
        updateShortcutGuide();
    });

    connect(m_themeCombo, &QComboBox::currentIndexChanged, this, [this] {
        applyDialogStyle();
    });

    connect(m_passwordManagerCombo, &QComboBox::currentIndexChanged, this, [this] {
        updatePasswordManagerControls();
    });

    connect(m_customPositionCheck, &QCheckBox::toggled, this, [this](bool enabled) {
        m_positionXSpin->setEnabled(enabled);
        m_positionYSpin->setEnabled(enabled);
    });
    m_positionXSpin->setEnabled(m_customPositionCheck->isChecked());
    m_positionYSpin->setEnabled(m_customPositionCheck->isChecked());

    connect(m_showResultIconsCheck, &QCheckBox::toggled, this, [this](bool enabled) {
        m_fetchFaviconsFromWebCheck->setEnabled(enabled);
    });
    m_fetchFaviconsFromWebCheck->setEnabled(m_showResultIconsCheck->isChecked());

    connect(m_hotkeyEdit, &QKeySequenceEdit::keySequenceChanged, this, [this] {
        updateShortcutGuide();
    });

    connect(m_shortcutPresetCombo, &QComboBox::currentIndexChanged, this, [this] {
        updateShortcutGuide();
    });

    connect(browseButton, &QPushButton::clicked, this, [this] {
        chooseBwProgram();
    });

    connect(autoButton, &QPushButton::clicked, this, [this] {
        m_bwPathEdit->clear();
    });

    connect(protonBrowseButton, &QPushButton::clicked, this, [this] {
        chooseProtonPassProgram();
    });

    connect(protonAutoButton, &QPushButton::clicked, this, [this] {
        m_protonPassPathEdit->clear();
    });

    connect(m_checkUpdatesButton, &QPushButton::clicked, this, [this] {
        UpdateChecker::instance().checkForUpdates(true, this);
    });
    connect(m_logoutButton, &QPushButton::clicked, this, [this] {
        requestLogout();
    });
    connect(m_resetButton, &QPushButton::clicked, this, [this] {
        requestReset();
    });

    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        saveAndAccept();
    });

    connect(buttons, &QDialogButtonBox::rejected, this, [this] {
        reject();
    });

    updatePasswordManagerControls();
    updateShortcutGuide();
}

bool SettingsDialog::logoutRequested() const
{
    return m_logoutRequested;
}

QString SettingsDialog::logoutPasswordManagerType() const
{
    return m_logoutPasswordManagerType;
}

bool SettingsDialog::resetRequested() const
{
    return m_resetRequested;
}

void SettingsDialog::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }

    QDialog::mousePressEvent(event);
}

void SettingsDialog::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging && event->buttons().testFlag(Qt::LeftButton)) {
        move(event->globalPosition().toPoint() - m_dragOffset);
        event->accept();
        return;
    }

    QDialog::mouseMoveEvent(event);
}

void SettingsDialog::mouseReleaseEvent(QMouseEvent* event)
{
    m_dragging = false;
    QDialog::mouseReleaseEvent(event);
}

void SettingsDialog::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    updateWindowMask();
}

void SettingsDialog::updateWindowMask()
{
    if (!AppSettings::roundedCorners()) {
        clearMask();
        return;
    }

    QPainterPath path;
    path.addRoundedRect(rect(), 12, 12);
    setMask(QRegion(path.toFillPolygon().toPolygon()));
}

void SettingsDialog::chooseBwProgram()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        QCoreApplication::translate("SettingsDialog", "Select Bitwarden CLI"),
        m_bwPathEdit->text(),
        QCoreApplication::translate("SettingsDialog", "Bitwarden CLI (bw.exe bw);;All files (*)"));

    if (!path.isEmpty())
        m_bwPathEdit->setText(path);
}

void SettingsDialog::chooseProtonPassProgram()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        QCoreApplication::translate("SettingsDialog", "Select Proton Pass CLI"),
        m_protonPassPathEdit->text(),
        QCoreApplication::translate("SettingsDialog", "Proton Pass CLI (pass-cli.exe pass-cli);;All files (*)"));

    if (!path.isEmpty())
        m_protonPassPathEdit->setText(path);
}

void SettingsDialog::requestLogout()
{
    const QString providerId = m_passwordManagerCombo->currentData().toString();
    const VaultProviderInfo provider = PasswordManager::providerInfo(providerId);
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this,
        provider.logoutConfirmTitle,
        provider.logoutConfirmMessage,
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);

    if (answer != QMessageBox::Yes)
        return;

    m_logoutRequested = true;
    m_logoutPasswordManagerType = providerId;
    accept();
}

void SettingsDialog::requestReset()
{
    const QMessageBox::StandardButton answer = QMessageBox::warning(
        this,
        QCoreApplication::translate("SettingsDialog", "Reset peekpass"),
        QCoreApplication::translate("SettingsDialog", "This logs out installed Bitwarden and Proton Pass CLIs, clears local peekpass settings, cached data, Windows secure sessions, and Windows startup registration. The app will close and show its first-run state when opened again. Continue?"),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (answer != QMessageBox::Yes)
        return;

    m_resetRequested = true;
    accept();
}

void SettingsDialog::saveAndAccept()
{
    if (m_hotkeyEdit->keySequence().isEmpty()) {
        QMessageBox::warning(
            this,
            QCoreApplication::translate("SettingsDialog", "Hotkey"),
            QCoreApplication::translate("SettingsDialog", "Choose a quick access hotkey first."));
        return;
    }

    QString hotkeyError;
    if (!WinHotkey::isSupportedHotkey(m_hotkeyEdit->keySequence(), &hotkeyError)) {
        QMessageBox::warning(
            this,
            QCoreApplication::translate("SettingsDialog", "Hotkey"),
            hotkeyError);
        return;
    }

    const bool startOnLogin = m_startOnLoginCheck->isChecked();
    if (startOnLogin != AppSettings::startOnLoginEnabled()) {
        QString startupError;
        if (!AppSettings::setStartOnLoginEnabled(startOnLogin, &startupError)) {
            QMessageBox::warning(
                this,
                QCoreApplication::translate("SettingsDialog", "Windows startup"),
                QString("%1\n\n%2")
                    .arg(QCoreApplication::translate("SettingsDialog", "Could not update Windows startup registration."),
                        startupError));
            m_startOnLoginCheck->setChecked(AppSettings::startOnLoginEnabled());
            return;
        }
    }

    AppSettings::setLanguage(m_languageCombo->currentData().toString());
    AppSettings::setTheme(m_themeCombo->currentData().toString());
    AppSettings::setPasswordManagerType(m_passwordManagerCombo->currentData().toString());
    AppSettings::setShowHotkey(m_hotkeyEdit->keySequence());
    AppSettings::setShortcutPreset(m_shortcutPresetCombo->currentData().toString());
    AppSettings::setWindowWidth(m_widthSpin->value());
    AppSettings::setWindowHeight(m_heightSpin->value());
    AppSettings::setSearchResultLimit(m_resultLimitSpin->value());
    AppSettings::setShowShortcutHints(m_showShortcutHintsCheck->isChecked());
    AppSettings::setShowResultIcons(m_showResultIconsCheck->isChecked());
    AppSettings::setFetchFaviconsFromWeb(m_fetchFaviconsFromWebCheck->isChecked());
    AppSettings::setShowResultUsername(m_showResultUsernameCheck->isChecked());
    AppSettings::setShowResultUri(m_showResultUriCheck->isChecked());
    AppSettings::setShowResultType(m_showResultTypeCheck->isChecked());
    AppSettings::setQuickFontFamily(m_fontCombo->currentFont().family());
    AppSettings::setQuickFontSize(m_fontSizeSpin->value());
    AppSettings::setQuickFontBold(m_fontBoldCheck->isChecked());
    AppSettings::setCustomWindowPositionEnabled(m_customPositionCheck->isChecked());
    AppSettings::setWindowPositionX(m_positionXSpin->value());
    AppSettings::setWindowPositionY(m_positionYSpin->value());
    AppSettings::setWindowOpacity(m_opacitySlider->value() / 100.0);
    AppSettings::setRoundedCorners(m_cornerCombo->currentData().toBool());
    AppSettings::setReopenRetentionSeconds(m_reopenRetentionSpin->value());
    AppSettings::setAutoSyncIntervalMinutes(m_autoSyncIntervalSpin->value());
    AppSettings::setCloseOnFocusLoss(m_closeOnFocusLossCheck->isChecked());
    AppSettings::setNotifyOnCopyEnabled(m_notifyOnCopyCheck->isChecked());
    AppSettings::setCredentialSessionStorageEnabled(m_credentialSessionStorageCheck->isChecked());
    AppSettings::setVerifySessionBeforeCopyEnabled(m_verifySessionBeforeCopyCheck->isChecked());
    AppSettings::setClearHiddenVaultCacheEnabled(m_clearHiddenVaultCacheCheck->isChecked());
    AppSettings::setSecretRetentionMinutes(m_secretRetentionSpin->value());
    AppSettings::setAutoCheckUpdatesEnabled(m_autoCheckUpdatesCheck->isChecked());
    AppSettings::setBwProgramOverride(m_bwPathEdit->text());
    AppSettings::setProtonPassProgramOverride(m_protonPassPathEdit->text());
    accept();
}

void SettingsDialog::updatePasswordManagerControls()
{
    const VaultProviderInfo provider = PasswordManager::providerInfo(m_passwordManagerCombo
            ? m_passwordManagerCombo->currentData().toString()
            : PasswordManager::configuredProviderId());

    if (m_credentialSessionStorageCheck) {
        m_credentialSessionStorageCheck->setEnabled(provider.usesPeekPassSessionStorage);
        m_credentialSessionStorageCheck->setToolTip(provider.sessionStorageNote);
    }

    if (m_logoutButton) {
        m_logoutButton->setText(provider.logoutActionLabel);
        m_logoutButton->setToolTip(provider.logoutActionToolTip);
    }
}

void SettingsDialog::applyDialogStyle()
{
    const QString selectedTheme = m_themeCombo ? m_themeCombo->currentData().toString() : AppSettings::theme();
    const bool lightTheme = selectedTheme == QStringLiteral("light");

    if (lightTheme) {
        setStyleSheet(R"(
            QDialog {
                background: #f6f8fa;
                border: 1px solid #d0d7de;
            }
            QLabel {
                color: #24292f;
            }
            #settingsDialogTitle {
                color: #111827;
                font-size: 14px;
                font-weight: 800;
                padding: 1px 2px 5px 2px;
            }
            #settingsCloseIconButton {
                background: transparent;
                color: #57606a;
                border: 0;
                border-radius: 5px;
                padding: 2px 8px;
                min-height: 24px;
                font-size: 16px;
                font-weight: 800;
            }
            #settingsCloseIconButton:hover {
                background: #eaeef2;
                color: #111827;
            }
            #settingsNote, #settingsLink {
                color: #57606a;
                font-size: 12px;
            }
            #settingsLink a {
                color: #0969da;
                text-decoration: none;
            }
            #settingsTabs::pane {
                border: 1px solid #d0d7de;
                border-radius: 8px;
                background: #ffffff;
            }
            #settingsTabs QTabBar::tab {
                background: #eef1f4;
                color: #57606a;
                border: 1px solid #d0d7de;
                border-bottom: 0;
                border-top-left-radius: 6px;
                border-top-right-radius: 6px;
                padding: 7px 14px;
                margin-right: 3px;
            }
            #settingsTabs QTabBar::tab:selected {
                background: #ffffff;
                color: #111827;
                border-color: #afb8c1;
            }
            #settingsTabs QTabBar::tab:hover {
                background: #eaeef2;
            }
            #settingsScrollArea {
                background: transparent;
                border: 0;
            }
            #settingsScrollArea > QWidget > QWidget {
                background: transparent;
            }
            #settingsGroup {
                background: #ffffff;
                border: 1px solid #d0d7de;
                border-radius: 8px;
                margin-top: 12px;
                padding: 10px 12px 12px 12px;
            }
            #settingsGroup::title {
                subcontrol-origin: margin;
                left: 10px;
                padding: 0 6px;
                color: #111827;
                font-size: 13px;
                font-weight: 800;
            }
            #settingsSectionTitle {
                color: #111827;
                font-size: 13px;
                font-weight: 800;
            }
            #settingsShortcutText {
                color: #57606a;
                font-size: 11px;
                line-height: 140%;
            }
            QLineEdit, QKeySequenceEdit, QComboBox, QSpinBox {
                background: #ffffff;
                color: #24292f;
                border: 1px solid #d0d7de;
                border-radius: 6px;
                padding: 5px 8px;
                selection-background-color: #0969da;
                selection-color: #ffffff;
            }
            QComboBox {
                padding-right: 26px;
            }
            QComboBox::drop-down {
                subcontrol-origin: padding;
                subcontrol-position: top right;
                width: 22px;
                border-left: 1px solid #e5e7eb;
                border-top-right-radius: 6px;
                border-bottom-right-radius: 6px;
                background: transparent;
            }
            QComboBox::down-arrow {
                image: url(:/icons/chevron-down-light.png);
                width: 12px;
                height: 8px;
            }
            QComboBox QAbstractItemView {
                background: #ffffff;
                color: #24292f;
                border: 1px solid #d0d7de;
                selection-background-color: #0969da;
                selection-color: #ffffff;
                outline: 0;
            }
            QSpinBox {
                padding-right: 20px;
            }
            QSpinBox::up-button, QSpinBox::down-button {
                subcontrol-origin: border;
                width: 18px;
                border-left: 1px solid #e5e7eb;
                background: transparent;
            }
            QSpinBox::up-button {
                subcontrol-position: top right;
                border-top-right-radius: 6px;
            }
            QSpinBox::down-button {
                subcontrol-position: bottom right;
                border-top: 1px solid #e5e7eb;
                border-bottom-right-radius: 6px;
            }
            QSpinBox::up-arrow {
                image: url(:/icons/chevron-up-light.png);
                width: 10px;
                height: 6px;
            }
            QSpinBox::down-arrow {
                image: url(:/icons/chevron-down-light.png);
                width: 10px;
                height: 6px;
            }
            QScrollBar:vertical {
                background: transparent;
                width: 8px;
                margin: 2px;
            }
            QScrollBar::handle:vertical {
                background: #c5cbd3;
                min-height: 24px;
                border-radius: 2px;
            }
            QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
                height: 0;
            }
            QCheckBox {
                color: #24292f;
            }
            QPushButton {
                background: #f3f4f6;
                color: #24292f;
                border: 1px solid #d0d7de;
                border-radius: 6px;
                padding: 5px 12px;
            }
            QPushButton:hover {
                background: #eaeef2;
            }
            QPushButton:pressed {
                background: #d8dee4;
            }
            #dangerButton {
                background: #fff1f1;
                color: #b42318;
                border-color: #f0b8b8;
            }
            #dangerButton:hover {
                background: #ffe4e4;
            }
        )");
        return;
    }

    setStyleSheet(R"(
        QDialog {
            background: #202124;
            border: 1px solid #0b0c0f;
        }
        QLabel {
            color: #e8eaed;
        }
        #settingsDialogTitle {
            color: #f8f9fa;
            font-size: 14px;
            font-weight: 800;
            padding: 1px 2px 5px 2px;
        }
        #settingsCloseIconButton {
            background: transparent;
            color: #9aa4b2;
            border: 0;
            border-radius: 5px;
            padding: 2px 8px;
            min-height: 24px;
            font-size: 16px;
            font-weight: 800;
        }
        #settingsCloseIconButton:hover {
            background: #2f333a;
            color: #ffffff;
        }
        #settingsNote, #settingsLink {
            color: #b7bdc6;
            font-size: 12px;
        }
        #settingsLink a {
            color: #6bb6ff;
            text-decoration: none;
        }
        #settingsTabs::pane {
            border: 1px solid #3a3f46;
            border-radius: 8px;
            background: #181a1f;
        }
        #settingsTabs QTabBar::tab {
            background: #15171a;
            color: #c5cbd3;
            border: 1px solid #3a3f46;
            border-bottom: 0;
            border-top-left-radius: 6px;
            border-top-right-radius: 6px;
            padding: 7px 14px;
            margin-right: 3px;
        }
        #settingsTabs QTabBar::tab:selected {
            background: #202124;
            color: #f8f9fa;
            border-color: #58606b;
        }
        #settingsTabs QTabBar::tab:hover {
            background: #252a30;
        }
        #settingsScrollArea {
            background: transparent;
            border: 0;
        }
        #settingsScrollArea > QWidget > QWidget {
            background: transparent;
        }
        #settingsGroup {
            background: #15171a;
            border: 1px solid #3a3f46;
            border-radius: 8px;
            margin-top: 12px;
            padding: 10px 12px 12px 12px;
        }
        #settingsGroup::title {
            subcontrol-origin: margin;
            left: 10px;
            padding: 0 6px;
            color: #f8f9fa;
            font-size: 13px;
            font-weight: 800;
        }
        #settingsSectionTitle {
            color: #f8f9fa;
            font-size: 13px;
            font-weight: 800;
        }
        #settingsShortcutText {
            color: #c5cbd3;
            font-size: 11px;
            line-height: 140%;
        }
        QLineEdit, QKeySequenceEdit, QComboBox, QSpinBox {
            background: #111317;
            color: #f1f3f4;
            border: 1px solid #3a3f46;
            border-radius: 6px;
            padding: 5px 8px;
            selection-background-color: #1f8cff;
            selection-color: #ffffff;
        }
        QComboBox {
            padding-right: 26px;
        }
        QComboBox::drop-down {
            subcontrol-origin: padding;
            subcontrol-position: top right;
            width: 22px;
            border-left: 1px solid #2a2f36;
            border-top-right-radius: 6px;
            border-bottom-right-radius: 6px;
            background: transparent;
        }
        QComboBox::down-arrow {
            image: url(:/icons/chevron-down-dark.png);
            width: 12px;
            height: 8px;
        }
        QComboBox QAbstractItemView {
            background: #15171a;
            color: #f1f3f4;
            border: 1px solid #3a3f46;
            selection-background-color: #1f8cff;
            selection-color: #ffffff;
            outline: 0;
        }
        QSpinBox {
            padding-right: 20px;
        }
        QSpinBox::up-button, QSpinBox::down-button {
            subcontrol-origin: border;
            width: 18px;
            border-left: 1px solid #2a2f36;
            background: transparent;
        }
        QSpinBox::up-button {
            subcontrol-position: top right;
            border-top-right-radius: 6px;
        }
        QSpinBox::down-button {
            subcontrol-position: bottom right;
            border-top: 1px solid #2a2f36;
            border-bottom-right-radius: 6px;
        }
        QSpinBox::up-arrow {
            image: url(:/icons/chevron-up-dark.png);
            width: 10px;
            height: 6px;
        }
        QSpinBox::down-arrow {
            image: url(:/icons/chevron-down-dark.png);
            width: 10px;
            height: 6px;
        }
        QScrollBar:vertical {
            background: transparent;
            width: 8px;
            margin: 2px;
        }
        QScrollBar::handle:vertical {
            background: #3a3f46;
            min-height: 24px;
            border-radius: 2px;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0;
        }
        QCheckBox {
            color: #e8eaed;
        }
        QPushButton {
            background: #2f343a;
            color: #f1f3f4;
            border: 1px solid #4b5563;
            border-radius: 6px;
            padding: 5px 12px;
        }
        QPushButton:hover {
            background: #3a4048;
        }
        QPushButton:pressed {
            background: #252a30;
        }
        #dangerButton {
            background: #7f1d1d;
            border-color: #b45353;
        }
        #dangerButton:hover {
            background: #991b1b;
        }
    )");
}

void SettingsDialog::updateOpacityLabel()
{
    m_opacityValue->setText(QString("%1%").arg(m_opacitySlider->value()));
}

void SettingsDialog::applyRecommendedFontForLanguage(const QString& languageCode)
{
    if (!m_fontCombo || !m_fontSizeSpin || !m_fontBoldCheck)
        return;

    m_fontCombo->setCurrentFont(QFont(recommendedFontFamily(languageCode)));
    m_fontSizeSpin->setValue(recommendedFontSize(languageCode));
    m_fontBoldCheck->setChecked(true);
}

void SettingsDialog::updateShortcutGuide()
{
    if (!m_shortcutsLabel)
        return;

    // The language selection is a preview until Settings is applied.
    QTranslator preview;
    I18n::loadTranslator(preview, m_languageCombo->currentData().toString());
    const auto text = [&preview](const char* source) {
        const QString translated = preview.translate("SettingsDialog", source);
        return translated.isNull() ? QString::fromUtf8(source) : translated;
    };

    const QString hotkey = m_hotkeyEdit->keySequence().isEmpty()
        ? text(QT_TRANSLATE_NOOP("SettingsDialog", "Not set"))
        : m_hotkeyEdit->keySequence().toString(QKeySequence::NativeText);
    const bool bitwardenStyle = m_shortcutPresetCombo
        && m_shortcutPresetCombo->currentData().toString() == QStringLiteral("bitwarden");
    const char* guide = bitwardenStyle
        ? QT_TRANSLATE_NOOP("SettingsDialog",
              "Shortcut set: Bitwarden\n"
              "Quick access: %1\n"
              "Enter: Copy password\n"
              "Ctrl+Enter: Copy username\n"
              "Alt+T: Copy TOTP\n"
              "Ctrl+Shift+O: Details\n"
              "Ctrl+R: Sync\n"
              "Ctrl+,: Settings\n"
              "Esc: Close")
        : QT_TRANSLATE_NOOP("SettingsDialog",
              "Shortcut set: 1Password\n"
              "Quick access: %1\n"
              "Ctrl+C: Copy username\n"
              "Ctrl+Shift+C: Copy password\n"
              "Ctrl+Alt+C: Copy TOTP\n"
              "Ctrl+Shift+O: Details\n"
              "Ctrl+R: Sync\n"
              "Ctrl+,: Settings\n"
              "Esc: Close");

    m_shortcutsLabel->setText(text(guide).arg(hotkey));
}
