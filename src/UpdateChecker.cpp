#include "UpdateChecker.h"

#include "AppSettings.h"
#include "I18n.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
QString uiText(const char* english, const char* korean)
{
    return I18n::translate("UpdateChecker", english, korean);
}

bool isLightTheme()
{
    return AppSettings::theme() == QStringLiteral("light");
}

QString formatMegabytes(qint64 bytes)
{
    const double mb = static_cast<double>(qMax<qint64>(0, bytes)) / (1024.0 * 1024.0);
    return QString::number(mb, 'f', 1) + QStringLiteral(" MB");
}

QString updateDialogStyleSheet()
{
    QString fontFamily = AppSettings::quickFontFamily();
    fontFamily.replace('\\', "\\\\");
    fontFamily.replace('"', "\\\"");

    if (isLightTheme()) {
        return QStringLiteral(R"(
            QDialog {
                background: #f6f8fa;
                border: 1px solid #d0d7de;
                color: #24292f;
                font-family: "%1";
            }
            QLabel, QPushButton, QPlainTextEdit, QProgressBar {
                font-family: "%1";
            }
            #updateWindowTitle {
                color: #57606a;
                font-size: 13px;
                font-weight: 800;
            }
            #updateCard {
                background: #ffffff;
                border: 1px solid #d0d7de;
                border-radius: 8px;
            }
            #updateHeadline {
                color: #111827;
                font-size: 16px;
                font-weight: 800;
            }
            #updateBadge {
                background: #eef6ff;
                color: #0969da;
                border: 1px solid #b6d7ff;
                border-radius: 5px;
                padding: 3px 9px;
                font-size: 12px;
                font-weight: 800;
            }
            #updateSectionTitle {
                color: #111827;
                font-size: 13px;
                font-weight: 800;
            }
            #updatePortableNote {
                color: #57606a;
                font-size: 11px;
                font-weight: 600;
            }
            #updateStatusLabel {
                color: #57606a;
                font-size: 12px;
                font-weight: 700;
            }
            QPlainTextEdit {
                background: #f6f8fa;
                color: #24292f;
                border: 1px solid #d8dee4;
                border-radius: 6px;
                padding: 8px;
                font-size: 12px;
            }
            QProgressBar {
                background: #eaeef2;
                border: 1px solid #d0d7de;
                border-radius: 5px;
                min-height: 10px;
                max-height: 10px;
                text-align: center;
            }
            QProgressBar::chunk {
                background: #1f72c7;
                border-radius: 4px;
            }
            QPushButton {
                background: #f6f8fa;
                color: #24292f;
                border: 1px solid #d0d7de;
                border-radius: 6px;
                padding: 6px 12px;
                font-size: 12px;
                font-weight: 700;
            }
            QPushButton:hover {
                background: #eef2f6;
                border-color: #1f72c7;
            }
            QPushButton:disabled {
                color: #8c959f;
                background: #eaeef2;
            }
            QPushButton#primaryUpdateButton {
                background: #1f72c7;
                color: #ffffff;
                border: 1px solid #1f72c7;
                padding: 6px 14px;
            }
            QPushButton#primaryUpdateButton:hover {
                background: #195fa8;
                border-color: #195fa8;
            }
            QPushButton#primaryUpdateButton:disabled {
                background: #8cb5df;
                border-color: #8cb5df;
                color: #ffffff;
            }
            QPushButton#updateTitleCloseButton {
                background: transparent;
                color: #57606a;
                border: 0;
                border-radius: 5px;
                padding: 2px 8px;
                font-size: 15px;
                font-weight: 800;
            }
            QPushButton#updateTitleCloseButton:hover {
                background: #eaeef2;
                color: #111827;
            }
        )").arg(fontFamily);
    }

    return QStringLiteral(R"(
        QDialog {
            background: #16181c;
            border: 1px solid #2b3038;
            color: #eef2f6;
            font-family: "%1";
        }
        QLabel, QPushButton, QPlainTextEdit, QProgressBar {
            font-family: "%1";
        }
        #updateWindowTitle {
            color: #9aa4b2;
            font-size: 13px;
            font-weight: 800;
        }
        #updateCard {
            background: #1d2026;
            border: 1px solid #2b3038;
            border-radius: 8px;
        }
        #updateHeadline {
            color: #ffffff;
            font-size: 16px;
            font-weight: 800;
        }
        #updateBadge {
            background: #172a40;
            color: #7cc0ff;
            border: 1px solid #284c73;
            border-radius: 5px;
            padding: 3px 9px;
            font-size: 12px;
            font-weight: 800;
        }
        #updateSectionTitle {
            color: #f3f6fa;
            font-size: 13px;
            font-weight: 800;
        }
        #updatePortableNote {
            color: #9aa4b2;
            font-size: 11px;
            font-weight: 600;
        }
        #updateStatusLabel {
            color: #b7c0cc;
            font-size: 12px;
            font-weight: 700;
        }
        QPlainTextEdit {
            background: #14171b;
            color: #e6edf3;
            border: 1px solid #2b3038;
            border-radius: 6px;
            padding: 8px;
            font-size: 12px;
        }
        QProgressBar {
            background: #252a33;
            border: 1px solid #343b46;
            border-radius: 5px;
            min-height: 10px;
            max-height: 10px;
            text-align: center;
        }
        QProgressBar::chunk {
            background: #2f81f7;
            border-radius: 4px;
        }
        QPushButton {
            background: #262b33;
            color: #eef2f6;
            border: 1px solid #353c47;
            border-radius: 6px;
            padding: 6px 12px;
            font-size: 12px;
            font-weight: 700;
        }
        QPushButton:hover {
            background: #303742;
            border-color: #3d8bfd;
        }
        QPushButton:disabled {
            color: #6e7681;
            background: #1d2026;
        }
        QPushButton#primaryUpdateButton {
            background: #1f72c7;
            color: #ffffff;
            border: 1px solid #2f81f7;
            padding: 6px 14px;
        }
        QPushButton#primaryUpdateButton:hover {
            background: #2a82dc;
            border-color: #58a6ff;
        }
        QPushButton#primaryUpdateButton:disabled {
            background: #1b3d63;
            border-color: #244d7a;
            color: #9aa4b2;
        }
        QPushButton#updateTitleCloseButton {
            background: transparent;
            color: #9aa4b2;
            border: 0;
            border-radius: 5px;
            padding: 2px 8px;
            font-size: 15px;
            font-weight: 800;
        }
        QPushButton#updateTitleCloseButton:hover {
            background: #262b33;
            color: #ffffff;
        }
    )").arg(fontFamily);
}
}


UpdateDialog::UpdateDialog(const UpdateReleaseInfo& info, QWidget* parent)
    : UpdateDialog(info, UpdateChecker::instance().updater(), parent)
{
}

UpdateDialog::UpdateDialog(const UpdateReleaseInfo& info, ReleaseUpdater* updater, QWidget* parent)
    : QDialog(parent)
    , m_info(info)
    , m_updater(updater)
{
    buildUi();

    if (m_updater) {
        connect(m_updater, &ReleaseUpdater::stateChanged, this, [this](ReleaseUpdater::State state) {
            if (m_ownsInstall)
                renderState(state);
        });
        connect(m_updater, &ReleaseUpdater::downloadProgress, this, [this](qint64 received, qint64 total) {
            if (m_ownsInstall)
                renderProgress(received, total);
        });
        connect(m_updater, &ReleaseUpdater::installFailed, this,
            [this](ReleaseUpdater::InstallError error, const QString& message) {
                if (m_ownsInstall)
                    renderFailure(error, message);
            });
    }
}

void UpdateDialog::buildUi()
{
    setWindowTitle(uiText("Software Update", "소프트웨어 업데이트"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setWindowModality(Qt::ApplicationModal);
    resize(510, 410);
    setMinimumSize(460, 360);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(16, 12, 16, 14);
    rootLayout->setSpacing(10);

    auto* titleBar = new QHBoxLayout;
    titleBar->setContentsMargins(2, 0, 0, 2);
    auto* windowTitleLabel = new QLabel(windowTitle(), this);
    windowTitleLabel->setObjectName(QStringLiteral("updateWindowTitle"));
    windowTitleLabel->setAttribute(Qt::WA_TransparentForMouseEvents);

    auto* titleCloseButton = new QPushButton(QStringLiteral("\u00D7"), this);
    titleCloseButton->setObjectName(QStringLiteral("updateTitleCloseButton"));
    titleCloseButton->setCursor(Qt::PointingHandCursor);
    connect(titleCloseButton, &QPushButton::clicked, this, &QDialog::reject);

    titleBar->addWidget(windowTitleLabel);
    titleBar->addStretch(1);
    titleBar->addWidget(titleCloseButton);
    rootLayout->addLayout(titleBar);

    auto* headerCard = new QFrame(this);
    headerCard->setObjectName(QStringLiteral("updateCard"));
    auto* headerLayout = new QHBoxLayout(headerCard);
    headerLayout->setContentsMargins(14, 12, 14, 12);
    headerLayout->setSpacing(10);

    auto* headlineLabel = new QLabel(
        uiText("A new version of peekpass is available", "새로운 peekpass 버전이 출시되었습니다"),
        headerCard);
    headlineLabel->setObjectName(QStringLiteral("updateHeadline"));
    headlineLabel->setWordWrap(true);

    auto* badgeLabel = new QLabel(
        QStringLiteral("v%1 \u2192 v%2").arg(m_info.currentVersion, m_info.latestVersion),
        headerCard);
    badgeLabel->setObjectName(QStringLiteral("updateBadge"));
    badgeLabel->setAlignment(Qt::AlignCenter);

    headerLayout->addWidget(headlineLabel, 1);
    headerLayout->addWidget(badgeLabel, 0, Qt::AlignRight | Qt::AlignVCenter);
    rootLayout->addWidget(headerCard);

    auto* notesCard = new QFrame(this);
    notesCard->setObjectName(QStringLiteral("updateCard"));
    auto* notesLayout = new QVBoxLayout(notesCard);
    notesLayout->setContentsMargins(14, 12, 14, 12);
    notesLayout->setSpacing(8);

    auto* notesTitle = new QLabel(uiText("Release notes", "변경 사항"), notesCard);
    notesTitle->setObjectName(QStringLiteral("updateSectionTitle"));

    auto* notesEdit = new QPlainTextEdit(notesCard);
    notesEdit->setReadOnly(true);
    const QString notesText = m_info.releaseNotes.trimmed().isEmpty()
        ? uiText("Includes bug fixes and stability improvements.",
                 "버그 수정 및 안정성 개선 사항이 포함되어 있습니다.")
        : m_info.releaseNotes.trimmed();
    notesEdit->setPlainText(notesText);

    notesLayout->addWidget(notesTitle);
    notesLayout->addWidget(notesEdit, 1);
    rootLayout->addWidget(notesCard, 1);

    if (!UpdateChecker::isInstalledBuild()) {
        auto* portableNote = new QLabel(
            uiText("Portable mode detected: 'Update now' installs to the standard user folder (%LOCALAPPDATA%\\Programs\\peekpass). Use 'Release page' for the portable ZIP.",
                   "포터블 모드로 실행 중입니다. '지금 업데이트'를 누르면 표준 사용자 폴더(%LOCALAPPDATA%\\Programs\\peekpass)에 설치됩니다. 포터블 ZIP은 '릴리스 페이지'를 이용하세요."),
            this);
        portableNote->setObjectName(QStringLiteral("updatePortableNote"));
        portableNote->setWordWrap(true);
        rootLayout->addWidget(portableNote);
    }

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(false);
    m_progressBar->setVisible(false);
    rootLayout->addWidget(m_progressBar);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("updateStatusLabel"));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setVisible(false);
    rootLayout->addWidget(m_statusLabel);

    auto* buttonLayout = new QHBoxLayout;
    buttonLayout->setContentsMargins(0, 2, 0, 0);
    buttonLayout->setSpacing(6);

    m_releasePageButton = new QPushButton(uiText("Release page", "릴리스 페이지"), this);
    m_releasePageButton->setCursor(Qt::PointingHandCursor);
    connect(m_releasePageButton, &QPushButton::clicked, this, &UpdateDialog::openReleasePage);

    m_skipButton = new QPushButton(uiText("Skip version", "이 버전 건너뛰기"), this);
    m_skipButton->setCursor(Qt::PointingHandCursor);
    connect(m_skipButton, &QPushButton::clicked, this, [this] {
        if (m_updater)
            m_updater->skipVersion(m_info.latestVersion);
        reject();
    });

    m_laterButton = new QPushButton(uiText("Later", "나중에"), this);
    m_laterButton->setCursor(Qt::PointingHandCursor);
    connect(m_laterButton, &QPushButton::clicked, this, &QDialog::reject);

    m_updateButton = new QPushButton(uiText("Update now", "지금 업데이트"), this);
    m_updateButton->setObjectName(QStringLiteral("primaryUpdateButton"));
    m_updateButton->setCursor(Qt::PointingHandCursor);
    m_updateButton->setDefault(true);
    connect(m_updateButton, &QPushButton::clicked, this, &UpdateDialog::startUpdate);

    buttonLayout->addWidget(m_releasePageButton);
    buttonLayout->addWidget(m_skipButton);
    buttonLayout->addStretch(1);
    buttonLayout->addWidget(m_laterButton);
    buttonLayout->addWidget(m_updateButton);
    rootLayout->addLayout(buttonLayout);

    applyDialogStyle();
    updateWindowMask();
}

UpdateDialog::~UpdateDialog()
{
    if (m_ownsInstall && m_updater && m_updater->isInstalling())
        m_updater->cancelInstall();
}

void UpdateDialog::reject()
{
    if (m_ownsInstall && m_updater && m_updater->isInstalling())
        m_updater->cancelInstall();
    QDialog::reject();
}

void UpdateDialog::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }

    QDialog::mousePressEvent(event);
}

void UpdateDialog::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging && event->buttons().testFlag(Qt::LeftButton)) {
        move(event->globalPosition().toPoint() - m_dragOffset);
        event->accept();
        return;
    }

    QDialog::mouseMoveEvent(event);
}

void UpdateDialog::mouseReleaseEvent(QMouseEvent* event)
{
    m_dragging = false;
    QDialog::mouseReleaseEvent(event);
}

void UpdateDialog::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    updateWindowMask();
}

void UpdateDialog::applyDialogStyle()
{
    setWindowOpacity(AppSettings::windowOpacity());
    setStyleSheet(updateDialogStyleSheet());
}

void UpdateDialog::updateWindowMask()
{
    if (!AppSettings::roundedCorners()) {
        clearMask();
        return;
    }

    QPainterPath path;
    path.addRoundedRect(rect(), 12, 12);
    setMask(QRegion(path.toFillPolygon().toPolygon()));
}

void UpdateDialog::openReleasePage()
{
    const QUrl url = ReleaseUpdater::safeReleasePageUrl(m_info.releaseUrl);
    if (url.isValid())
        QDesktopServices::openUrl(url);
}

void UpdateDialog::startUpdate()
{
#ifndef Q_OS_WIN
    // Self-install is Windows-only; elsewhere hand off to the release page.
    openReleasePage();
    accept();
#else
    if (!m_updater) {
        openReleasePage();
        accept();
        return;
    }
    if (m_updater->isInstalling())
        return;

    m_ownsInstall = true;
    m_updater->startInstall(m_info);
#endif
}

void UpdateDialog::setIdleButtons()
{
    m_updateButton->setEnabled(true);
    m_skipButton->setEnabled(true);
    m_laterButton->setText(uiText("Later", "나중에"));
}

void UpdateDialog::renderState(ReleaseUpdater::State state)
{
    switch (state) {
    case ReleaseUpdater::State::Downloading:
        m_updateButton->setEnabled(false);
        m_skipButton->setEnabled(false);
        m_laterButton->setText(uiText("Cancel", "취소"));
        m_progressBar->setVisible(true);
        m_progressBar->setRange(0, 100);
        m_progressBar->setValue(0);
        m_statusLabel->setVisible(true);
        m_statusLabel->setText(
            uiText("Downloading update installer...",
                   "업데이트 설치 파일을 다운로드하는 중입니다..."));
        break;
    case ReleaseUpdater::State::VerifyingChecksum:
    case ReleaseUpdater::State::Staging:
        m_statusLabel->setVisible(true);
        m_statusLabel->setText(
            uiText("Verifying installer checksum (SHA-256)...",
                   "설치 파일 무결성(SHA-256)을 검증하는 중입니다..."));
        break;
    case ReleaseUpdater::State::Launching:
        m_progressBar->setRange(0, 100);
        m_progressBar->setValue(100);
        m_statusLabel->setText(
            uiText("Launching installer and restarting peekpass...",
                   "설치 프로그램을 실행하고 peekpass를 다시 시작합니다..."));
        break;
    case ReleaseUpdater::State::Launched:
        m_ownsInstall = false;
        accept();
        break;
    case ReleaseUpdater::State::Canceled:
        m_ownsInstall = false;
        setIdleButtons();
        m_progressBar->setVisible(false);
        m_statusLabel->setVisible(false);
        break;
    case ReleaseUpdater::State::Idle:
    case ReleaseUpdater::State::Failed:
        break;
    }
}

void UpdateDialog::renderProgress(qint64 received, qint64 total)
{
    if (total > 0) {
        const int percent = qBound(0, static_cast<int>((received * 100) / total), 100);
        m_progressBar->setRange(0, 100);
        m_progressBar->setValue(percent);
        m_statusLabel->setText(
            uiText("Downloading update... %1% (%2 / %3)",
                   "업데이트 다운로드 중... %1% (%2 / %3)")
                .arg(percent)
                .arg(formatMegabytes(received), formatMegabytes(total)));
    } else {
        m_progressBar->setRange(0, 0);
        m_statusLabel->setText(
            uiText("Downloading update... %1",
                   "업데이트 다운로드 중... %1")
                .arg(formatMegabytes(received)));
    }
}

void UpdateDialog::renderFailure(ReleaseUpdater::InstallError error, const QString& message)
{
    m_ownsInstall = false;
    if (error == ReleaseUpdater::InstallError::UntrustedSource) {
        openReleasePage();
        accept();
        return;
    }

    setIdleButtons();
    m_progressBar->setVisible(error == ReleaseUpdater::InstallError::LaunchFailed);
    m_statusLabel->setVisible(true);
    m_statusLabel->setText(message);
}

// ---------------------------------------------------------------------------
// UpdateChecker
// ---------------------------------------------------------------------------

UpdateChecker& UpdateChecker::instance()
{
    static QPointer<UpdateChecker> s_instance;
    if (!s_instance)
        s_instance = new UpdateChecker(qApp);
    return *s_instance;
}

UpdateChecker::UpdateChecker(QObject* parent)
    : UpdateChecker(nullptr, parent)
{
}

UpdateChecker::UpdateChecker(ReleaseUpdater* updater, QObject* parent)
    : QObject(parent)
    , m_updater(updater ? updater : ReleaseUpdater::createDefault(this))
{
    connect(m_updater, &ReleaseUpdater::checkFinished, this, &UpdateChecker::handleCheckFinished);
    connect(m_updater, &ReleaseUpdater::restartRequested, this, &UpdateChecker::handleRestartRequested);
}

ReleaseUpdater* UpdateChecker::updater() const
{
    return m_updater;
}

void UpdateChecker::setRestartHandler(std::function<void()> handler)
{
    m_restartHandler = std::move(handler);
}

void UpdateChecker::handleRestartRequested()
{
    const bool hasReceiver = isSignalConnected(QMetaMethod::fromSignal(&UpdateChecker::restartRequested));
    if (hasReceiver)
        emit restartRequested();
    if (m_restartHandler) {
        m_restartHandler();
        return;
    }
    if (hasReceiver)
        return;

    // Default until DesktopLifecycle takes over ordered shutdown.
    QTimer::singleShot(100, qApp, [] {
        QApplication::closeAllWindows();
        QCoreApplication::quit();
    });
}

bool UpdateChecker::isInstalledBuild()
{
#ifdef Q_OS_WIN
    const QDir appDir(QCoreApplication::applicationDirPath());
    return QFileInfo::exists(appDir.filePath(QStringLiteral("unins000.exe")));
#else
    return false;
#endif
}

void UpdateChecker::cleanupOldInstallers()
{
    ReleaseUpdater::cleanupOldInstallers();
}

QString UpdateChecker::parseSha256SumForFile(const QByteArray& checksumsText, const QString& fileName)
{
    return ReleaseUpdater::parseSha256SumForFile(checksumsText, fileName);
}

UpdateReleaseInfo UpdateChecker::parseLatestReleaseJson(
    const QByteArray& jsonPayload,
    const QString& currentVersion,
    QString* errorMessage)
{
    return ReleaseUpdater::parseLatestReleaseJson(jsonPayload, currentVersion, errorMessage);
}

void UpdateChecker::checkForUpdates(bool interactive, QWidget* parentWidget, QSystemTrayIcon* trayIcon)
{
    if (!m_updater)
        return;

    if (m_updater->isChecking()) {
        if (interactive) {
            if (parentWidget)
                m_activeParent = parentWidget;
            if (trayIcon)
                m_activeTray = trayIcon;
            if (m_activeDialog) {
                m_activeDialog->show();
                m_activeDialog->raise();
                m_activeDialog->activateWindow();
            }
            m_updater->checkForUpdates(true);
        }
        return;
    }

    m_activeParent = parentWidget;
    m_activeTray = trayIcon;
    m_updater->checkForUpdates(interactive);
}

void UpdateChecker::checkOnStartupIfDue(QWidget* parentWidget, QSystemTrayIcon* trayIcon)
{
    if (!m_updater || m_updater->isChecking())
        return;

    m_activeParent = parentWidget;
    m_activeTray = trayIcon;
    if (!m_updater->checkIfDue()) {
        m_activeParent.clear();
        m_activeTray.clear();
    }
}

void UpdateChecker::handleCheckFinished(
    ReleaseUpdater::CheckOutcome outcome,
    const UpdateReleaseInfo& info,
    bool interactive,
    const QString& errorMessage)
{
    const QPointer<QWidget> safeParent = m_activeParent;
    const QPointer<QSystemTrayIcon> safeTray = m_activeTray;
    m_activeParent.clear();
    m_activeTray.clear();

    QWidget* dialogParent = (safeParent && safeParent->isVisible()) ? safeParent.data() : nullptr;

    switch (outcome) {
    case ReleaseUpdater::CheckOutcome::NetworkError:
    case ReleaseUpdater::CheckOutcome::InvalidRelease:
        if (interactive)
            QMessageBox::warning(dialogParent, uiText("Check for updates", "업데이트 확인"), errorMessage);
        return;
    case ReleaseUpdater::CheckOutcome::UpToDate:
        if (interactive) {
            QMessageBox::information(
                dialogParent,
                uiText("Check for updates", "업데이트 확인"),
                uiText("You are using the latest version (v%1).",
                       "현재 최신 버전(v%1)을 사용 중입니다.")
                    .arg(info.currentVersion));
        }
        return;
    case ReleaseUpdater::CheckOutcome::SkippedVersion:
        return;
    case ReleaseUpdater::CheckOutcome::UpdateAvailable:
        break;
    }

    m_lastAvailableInfo = info;
    if (!interactive && safeTray && safeTray->isVisible()) {
        safeTray->showMessage(
            QStringLiteral("peekpass"),
            uiText("A new update (v%1) is available.",
                   "새 업데이트(v%1)가 출시되었습니다.")
                .arg(info.latestVersion),
            QSystemTrayIcon::Information,
            5000);
    }

    showUpdateDialog(info, dialogParent);
}

void UpdateChecker::showUpdateDialog(const UpdateReleaseInfo& info, QWidget* parentWidget)
{
    if (m_activeDialog) {
        m_activeDialog->show();
        m_activeDialog->raise();
        m_activeDialog->activateWindow();
        return;
    }

    auto* dialog = new UpdateDialog(info, m_updater, nullptr);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    if (parentWidget && parentWidget->isVisible()) {
        const QRect parentGeo = parentWidget->frameGeometry();
        dialog->move(
            parentGeo.center().x() - dialog->width() / 2,
            parentGeo.center().y() - dialog->height() / 2);
    } else if (QScreen* screen = QGuiApplication::primaryScreen()) {
        const QRect avail = screen->availableGeometry();
        dialog->move(
            avail.center().x() - dialog->width() / 2,
            avail.center().y() - dialog->height() / 2);
    }
    m_activeDialog = dialog;
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}
