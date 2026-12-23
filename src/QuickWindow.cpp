#include "QuickWindow.h"

#include "AppSettings.h"
#include "CliRunner.h"
#include "ItemDetailDialog.h"
#include "SettingsDialog.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCursor>
#include <QDesktopServices>
#include <QDialog>
#include <QEvent>
#include <QGuiApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScreen>
#include <QShortcut>
#include <QSizePolicy>
#include <QSignalBlocker>
#include <QStringList>
#include <QUrl>
#include <QVBoxLayout>
#include <QtGlobal>

#include <algorithm>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wtsapi32.h>
#endif

namespace
{
constexpr int ItemIdRole = Qt::UserRole;
constexpr int FaviconHostRole = Qt::UserRole + 2;
constexpr int MaxRecentItems = 30;

bool isLightTheme()
{
    return AppSettings::theme() == QStringLiteral("light");
}

QIcon makeSearchIcon()
{
    QPixmap pixmap(20, 20);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);

    const QColor strokeColor = isLightTheme() ? QColor("#57606a") : QColor("#aeb4bf");
    QPen pen(strokeColor, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QRectF(3.5, 3.5, 9.5, 9.5));
    painter.drawLine(QPointF(11.8, 11.8), QPointF(16.2, 16.2));

    return QIcon(pixmap);
}

QString quickWindowStyle(int radius)
{
    QString style = QStringLiteral(R"(
        #quickWindow {
            background: #202124;
            border: 1px solid #0b0c0f;
            border-radius: %1px;
            color: #e8eaed;
        }
        #searchEdit {
            background: #111317;
            color: #f1f3f4;
            border: 2px solid #1f8cff;
            border-radius: 9px;
            font-size: 15px;
            font-weight: 600;
            padding: 9px 10px;
            min-height: 26px;
            selection-background-color: #1f8cff;
            selection-color: #ffffff;
            placeholder-text-color: #aeb4bf;
        }
        #resultList {
            background: #15171a;
            color: #f1f3f4;
            border: 1px solid #3a3f46;
            border-radius: 8px;
            font-size: 14px;
            outline: 0;
            padding: 2px;
            selection-background-color: #1f8cff;
            selection-color: #ffffff;
        }
        #resultList::item {
            color: #f1f3f4;
            min-height: 34px;
            padding: 5px 9px;
            border-radius: 5px;
        }
        #resultList::item:selected {
            background: #1f8cff;
            color: #ffffff;
            border-radius: 5px;
        }
        #busyBar {
            background: rgba(255, 255, 255, 35);
            border: 0;
            border-radius: 1px;
        }
        #busyBar::chunk {
            background: #49a0ff;
            border-radius: 1px;
        }
        #authPanel {
            background: transparent;
        }
        #authTitle {
            color: #f1f3f4;
            font-size: 13px;
            font-weight: 700;
        }
        #authNote {
            color: #c5cbd3;
            font-size: 12px;
        }
        #authFieldLabel {
            color: #e8eaed;
            font-size: 12px;
            font-weight: 600;
        }
        #authAccountText {
            color: #f1f3f4;
            font-size: 13px;
            font-weight: 700;
            padding: 4px 0;
        }
        #authHintBar {
            background: transparent;
        }
        #authBusyLabel {
            color: #f0c7d2;
            font-size: 12px;
        }
        #authPanel QLineEdit, #authPanel QComboBox {
            background: #111317;
            color: #f1f3f4;
            border: 1px solid #3a3f46;
            border-radius: 6px;
            padding: 6px 8px;
            selection-background-color: #1f8cff;
            selection-color: #ffffff;
            min-height: 24px;
        }
        #authPanel QComboBox {
            padding-right: 26px;
        }
        #authPanel QComboBox::drop-down {
            subcontrol-origin: padding;
            subcontrol-position: top right;
            width: 22px;
            border-left: 1px solid #3a3f46;
            border-top-right-radius: 6px;
            border-bottom-right-radius: 6px;
            background: transparent;
        }
        #authPanel QComboBox::down-arrow {
            image: url(:/icons/chevron-down-dark.png);
            width: 12px;
            height: 8px;
        }
        #authPanel QComboBox QAbstractItemView {
            background: #15171a;
            color: #f1f3f4;
            border: 1px solid #3a3f46;
            selection-background-color: #1f8cff;
            selection-color: #ffffff;
            outline: 0;
        }
        #authPanel QLineEdit:focus, #authPanel QComboBox:focus {
            border: 1px solid #1f8cff;
        }
        #authPanel QPushButton {
            background: #2f343a;
            color: #f1f3f4;
            border: 1px solid #4b5563;
            border-radius: 6px;
            padding: 6px 12px;
        }
        #authPanel QPushButton:hover {
            background: #3a4048;
        }
        #authPanel QPushButton#authSubmitButton {
            background: #1f72c7;
            color: #ffffff;
            border-color: #49a0ff;
            font-weight: 700;
        }
        #authPanel QPushButton#authSubmitButton:hover {
            background: #2484e7;
        }
        #statusLabel {
            color: #f0c7d2;
            font-size: 12px;
            min-height: 16px;
        }
        #footerBar {
            background: transparent;
            min-height: 28px;
        }
        #footerText {
            color: #e8eaed;
            font-size: 12px;
            font-weight: 600;
            padding-left: 2px;
            padding-right: 12px;
        }
        #footerShortcut {
            color: #e8eaed;
            font-size: 12px;
            padding: 0;
            margin: 0;
        }
        #keycapLabel {
            background: #2f343a;
            border: 1px solid #4b5563;
            border-radius: 5px;
            color: #e8eaed;
            font-size: 11px;
            font-weight: 700;
            min-height: 19px;
            padding: 1px 7px;
        }
    )")
                        .arg(radius);

    if (!isLightTheme())
        return style;

    style.replace(QStringLiteral(":/icons/chevron-down-dark.png"), QStringLiteral(":/icons/chevron-down-light.png"));
    style.replace(QStringLiteral("rgba(255, 255, 255, 35)"), QStringLiteral("rgba(0, 0, 0, 35)"));
    style.replace(QStringLiteral("#202124"), QStringLiteral("#f8f9fa"));
    style.replace(QStringLiteral("#0b0c0f"), QStringLiteral("#d0d7de"));
    style.replace(QStringLiteral("#111317"), QStringLiteral("#ffffff"));
    style.replace(QStringLiteral("#15171a"), QStringLiteral("#ffffff"));
    style.replace(QStringLiteral("#1f8cff"), QStringLiteral("#0969da"));
    style.replace(QStringLiteral("#49a0ff"), QStringLiteral("#218bff"));
    style.replace(QStringLiteral("#1f72c7"), QStringLiteral("#0969da"));
    style.replace(QStringLiteral("#2484e7"), QStringLiteral("#0757b8"));
    style.replace(QStringLiteral("#2f343a"), QStringLiteral("#f3f4f6"));
    style.replace(QStringLiteral("#3a4048"), QStringLiteral("#eaeef2"));
    style.replace(QStringLiteral("#3a3f46"), QStringLiteral("#d0d7de"));
    style.replace(QStringLiteral("#4b5563"), QStringLiteral("#d0d7de"));
    style.replace(QStringLiteral("#f1f3f4"), QStringLiteral("#24292f"));
    style.replace(QStringLiteral("#e8eaed"), QStringLiteral("#24292f"));
    style.replace(QStringLiteral("#c5cbd3"), QStringLiteral("#57606a"));
    style.replace(QStringLiteral("#aeb4bf"), QStringLiteral("#57606a"));
    style.replace(QStringLiteral("#f0c7d2"), QStringLiteral("#b42318"));
    return style;
}

QString menuStyle()
{
    if (isLightTheme()) {
        return QStringLiteral(R"(
            QMenu {
                background: #ffffff;
                color: #24292f;
                border: 1px solid #d0d7de;
                padding: 4px;
            }
            QMenu::item {
                padding: 7px 28px 7px 12px;
                border-radius: 4px;
            }
            QMenu::item:selected {
                background: #0969da;
                color: #ffffff;
            }
            QMenu::separator {
                height: 1px;
                background: #d0d7de;
                margin: 4px 6px;
            }
        )");
    }

    return QStringLiteral(R"(
        QMenu {
            background: #15171a;
            color: #f1f3f4;
            border: 1px solid #3a3f46;
            padding: 4px;
        }
        QMenu::item {
            padding: 7px 28px 7px 12px;
            border-radius: 4px;
        }
        QMenu::item:selected {
            background: #1f8cff;
            color: #ffffff;
        }
        QMenu::separator {
            height: 1px;
            background: #3a3f46;
            margin: 4px 6px;
        }
    )");
}

QString stripTerminalControls(const QString& value)
{
    QString output;
    output.reserve(value.size());

    for (qsizetype index = 0; index < value.size(); ++index) {
        const QChar ch = value.at(index);

        if (ch.unicode() == 0x1b && index + 1 < value.size() && value.at(index + 1) == QLatin1Char('[')) {
            index += 2;
            while (index < value.size()) {
                const ushort code = value.at(index).unicode();
                if (code >= 0x40 && code <= 0x7e)
                    break;
                ++index;
            }
            continue;
        }

        if (ch.unicode() == 0x9b) {
            while (index < value.size()) {
                const ushort code = value.at(index).unicode();
                if (code >= 0x40 && code <= 0x7e)
                    break;
                ++index;
            }
            continue;
        }

        if ((ch.unicode() == 0xfffd || ch.unicode() == 0x25a1) && index + 1 < value.size()
            && value.at(index + 1) == QLatin1Char('[')) {
            ++index;
            while (index < value.size()) {
                const ushort code = value.at(index).unicode();
                if (code >= 0x40 && code <= 0x7e)
                    break;
                ++index;
            }
            continue;
        }

        if (ch == QLatin1Char('\r')) {
            output.append(QLatin1Char('\n'));
            continue;
        }

        if (ch.unicode() < 0x20 && ch != QLatin1Char('\n') && ch != QLatin1Char('\t'))
            continue;

        output.append(ch);
    }

    return output;
}

QString cleanStatusText(const QString& message)
{
    QString text = stripTerminalControls(message);
    text.remove(QRegularExpression(
        QStringLiteral("\\?\\s*Master password:\\s*\\[(?:input is hidden|hidden)\\]\\s*"),
        QRegularExpression::CaseInsensitiveOption));
    text.replace(QRegularExpression(QStringLiteral("[ \\t]*\\n[ \\t]*")), QStringLiteral(" "));
    text.replace(QRegularExpression(QStringLiteral("\\s{2,}")), QStringLiteral(" "));
    text = text.trimmed();

    return text;
}

QString compactStatusText(const QString& message)
{
    QString text = cleanStatusText(message);

    constexpr qsizetype MaxStatusLength = 180;
    if (text.size() > MaxStatusLength)
        text = text.left(MaxStatusLength - 3).trimmed() + QStringLiteral("...");

    return text;
}

QString defaultServerUrlForMode(const QString& mode)
{
    if (mode == "eu")
        return "https://vault.bitwarden.eu";
    if (mode == "custom")
        return AppSettings::customBitwardenServerUrl();

    return "https://vault.bitwarden.com";
}

// Result-row settings read once per refresh instead of once per row.
struct ResultDisplay
{
    bool username = true;
    bool uri = false;
    bool type = false;
    bool icons = true;
    bool favicons = true;
    int rowHeight = 38;

    static ResultDisplay fromSettings()
    {
        ResultDisplay display;
        display.username = AppSettings::showResultUsername();
        display.uri = AppSettings::showResultUri();
        display.type = AppSettings::showResultType();
        display.icons = AppSettings::showResultIcons();
        display.favicons = display.icons && AppSettings::fetchFaviconsFromWeb();
        display.rowHeight = qMax(38, AppSettings::quickFontSize() + 28);
        return display;
    }
};

QString displayName(const VaultItem& item, const ResultDisplay& display)
{
    const QString name = item.name.isEmpty() ? QCoreApplication::translate("QuickWindow", "(unnamed item)") : item.name;
    QStringList fields;

    if (display.username && !item.username.isEmpty())
        fields.push_back(item.username);

    if (display.uri && !item.uris.isEmpty()) {
        QUrl url(item.uris.constFirst());
        QString host = url.host();
        if (host.isEmpty())
            host = item.uris.constFirst();
        fields.push_back(host);
    }

    if (display.type && !item.type.isEmpty())
        fields.push_back(item.type);

    if (fields.isEmpty())
        return name;

    return QString("%1 - %2").arg(name, fields.join(QStringLiteral(" · ")));
}

QUrl normalizedItemUrl(const QString& value)
{
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty())
        return {};

    static const QRegularExpression schemeRegex(QStringLiteral("^[a-zA-Z][a-zA-Z0-9+.-]*:"));
    if (schemeRegex.match(trimmed).hasMatch())
        return QUrl(trimmed);

    return QUrl(QStringLiteral("https://") + trimmed);
}

QUrl webUrlForItemUri(const QString& value)
{
    const QUrl url = normalizedItemUrl(value);
    const QString scheme = url.scheme().toLower();
    if ((scheme != QStringLiteral("http") && scheme != QStringLiteral("https")) || url.host().isEmpty())
        return {};

    return url;
}

QString faviconHostForItem(const VaultItem& item)
{
    for (const QString& uri : item.uris) {
        const QUrl url = webUrlForItemUri(uri);
        const QString host = url.host().trimmed().toLower();
        if (!host.isEmpty())
            return host;
    }

    return {};
}

QUrl faviconUrlForItem(const VaultItem& item)
{
    for (const QString& uri : item.uris) {
        const QUrl sourceUrl = webUrlForItemUri(uri);
        const QString host = sourceUrl.host().trimmed().toLower();
        if (host.isEmpty())
            continue;

        QUrl faviconUrl;
        faviconUrl.setScheme(QStringLiteral("https"));
        faviconUrl.setHost(host);
        faviconUrl.setPath(QStringLiteral("/favicon.ico"));
        return faviconUrl;
    }

    return {};
}

QIcon makeResultIcon(const VaultItem& item)
{
    QPixmap pixmap(22, 22);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRectF box(2.0, 2.0, 18.0, 18.0);
    QColor background("#315b9f");
    if (item.kind == ItemKind::SecureNote)
        background = QColor("#6b6075");
    else if (item.kind == ItemKind::Card)
        background = QColor("#3d7d73");
    else if (item.kind == ItemKind::Identity)
        background = QColor("#5f6f8b");
    else if (item.kind == ItemKind::SshKey)
        background = QColor("#8a5b3a");

    painter.setPen(Qt::NoPen);
    painter.setBrush(background);
    painter.drawRoundedRect(box, 5, 5);

    QPen pen(QColor("#ffffff"), 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    if (item.kind == ItemKind::SecureNote) {
        painter.drawRoundedRect(QRectF(7, 5.5, 8, 11), 1.5, 1.5);
        painter.drawLine(QPointF(9, 9), QPointF(13, 9));
        painter.drawLine(QPointF(9, 12), QPointF(13, 12));
    } else if (item.kind == ItemKind::Card) {
        painter.drawRoundedRect(QRectF(5.5, 7, 11, 8), 1.5, 1.5);
        painter.drawLine(QPointF(5.8, 10), QPointF(16.2, 10));
    } else if (item.kind == ItemKind::Identity) {
        painter.drawEllipse(QRectF(8, 5, 6, 6));
        painter.drawArc(QRectF(5.5, 10, 11, 8), 25 * 16, 130 * 16);
    } else if (item.kind == ItemKind::SshKey) {
        painter.drawEllipse(QRectF(5.5, 7, 5, 5));
        painter.drawLine(QPointF(10.5, 9.5), QPointF(16.5, 9.5));
        painter.drawLine(QPointF(14.5, 9.5), QPointF(14.5, 12));
        painter.drawLine(QPointF(16.5, 9.5), QPointF(16.5, 11.5));
    } else {
        painter.drawEllipse(QRectF(5, 5, 12, 12));
        painter.drawLine(QPointF(5, 11), QPointF(17, 11));
        painter.drawArc(QRectF(8, 5, 6, 12), 90 * 16, 180 * 16);
        painter.drawArc(QRectF(8, 5, 6, 12), -90 * 16, 180 * 16);
    }

    if (item.hasTotp()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#5bd6ff"));
        painter.drawEllipse(QRectF(14.2, 14.2, 5.2, 5.2));
    }

    return QIcon(pixmap);
}

QString shortcutMarkup(const QString& shortcut, const QString& label, const QString& labelColor = QString())
{
    const QString shortcutColor = isLightTheme() ? QStringLiteral("#57606a") : QStringLiteral("#aeb4bf");
    const QString effectiveLabelColor = labelColor.isEmpty()
        ? (isLightTheme() ? QStringLiteral("#24292f") : QStringLiteral("#e8eaed"))
        : labelColor;

    return QStringLiteral("<span style=\"color:#aeb4bf;font-weight:800;\">%1</span><span style=\"color:%3;font-weight:650;\"> %2</span>")
        .arg(shortcut.toHtmlEscaped(), label.toHtmlEscaped(), effectiveLabelColor)
        .replace(QStringLiteral("#aeb4bf"), shortcutColor);
}

QString itemSearchText(const VaultItem& item)
{
    QStringList values;
    values << item.name
           << item.username
           << item.type
           << item.notes
           << item.folderId
           << item.organizationId
           << item.collectionIds
           << item.uris;
    for (const VaultDetailSection& section : item.providerSections) {
        if (!section.searchable)
            continue;
        for (const VaultDetailField& field : section.fields) {
            values.push_back(field.name);
            if (!field.sensitive)
                values.push_back(field.value);
        }
    }
    return values.join(QLatin1Char('\n')).toLower();
}

int itemMatchGroup(const VaultItem& item, const QString& needle)
{
    if (item.name.compare(needle, Qt::CaseInsensitive) == 0)
        return 0;
    if (item.name.startsWith(needle, Qt::CaseInsensitive))
        return 1;
    if (item.username.startsWith(needle, Qt::CaseInsensitive))
        return 2;
    for (const QString& uri : item.uris) {
        if (uri.contains(needle, Qt::CaseInsensitive))
            return 3;
    }
    return 4;
}

}

QuickWindow::QuickWindow(QWidget* parent, PasswordManager::ProviderFactory factory)
    : QWidget(parent)
    , m_session(std::move(factory))
    , m_actions(m_session)
{
    setObjectName("quickWindow");
    setWindowTitle("peekpass");
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, false);

    m_search = new QLineEdit(this);
    m_search->setObjectName("searchEdit");
    m_search->setClearButtonEnabled(true);
    m_search->setPlaceholderText(QCoreApplication::translate("QuickWindow", "Password search"));
    m_searchIconAction = m_search->addAction(makeSearchIcon(), QLineEdit::LeadingPosition);
    m_search->installEventFilter(this);

    m_list = new QListWidget(this);
    m_list->setObjectName("resultList");
    m_list->setVisible(false);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setUniformItemSizes(true);
    m_list->setTextElideMode(Qt::ElideRight);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_list->installEventFilter(this);

    m_faviconManager = new QNetworkAccessManager(this);
    connect(m_faviconManager, &QNetworkAccessManager::finished, this, [this](QNetworkReply* reply) {
        handleFaviconFinished(reply);
    });

    m_status = new QLabel(this);
    m_status->setObjectName("statusLabel");
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    m_status->setMaximumHeight(42);
    m_status->setVisible(false);

    m_busyBar = new QProgressBar(this);
    m_busyBar->setObjectName("busyBar");
    m_busyBar->setRange(0, 0);
    m_busyBar->setTextVisible(false);
    m_busyBar->setFixedHeight(3);
    m_busyBar->setVisible(false);

    m_authPanel = new QWidget(this);
    m_authPanel->setObjectName("authPanel");
    m_authPanel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_authPanel->setVisible(false);

    m_authTitle = new QLabel(m_authPanel);
    m_authTitle->setObjectName("authTitle");

    m_authNote = new QLabel(m_authPanel);
    m_authNote->setObjectName("authNote");
    m_authNote->setTextFormat(Qt::PlainText);
    m_authNote->setWordWrap(true);

    m_authPasswordManagerLabel = new QLabel(m_authPanel);
    m_authPasswordManagerLabel->setObjectName("authFieldLabel");
    m_authAccountLabel = new QLabel(m_authPanel);
    m_authAccountLabel->setObjectName("authFieldLabel");
    m_authServerLabel = new QLabel(m_authPanel);
    m_authServerLabel->setObjectName("authFieldLabel");
    m_authEmailLabel = new QLabel(m_authPanel);
    m_authEmailLabel->setObjectName("authFieldLabel");
    m_authPasswordLabel = new QLabel(m_authPanel);
    m_authPasswordLabel->setObjectName("authFieldLabel");
    m_authMethodLabel = new QLabel(m_authPanel);
    m_authMethodLabel->setObjectName("authFieldLabel");
    m_authCodeLabel = new QLabel(m_authPanel);
    m_authCodeLabel->setObjectName("authFieldLabel");

    m_authAccount = new QLabel(m_authPanel);
    m_authAccount->setObjectName("authAccountText");
    m_authAccount->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_authPasswordManager = new QComboBox(m_authPanel);
    m_authPasswordManager->setObjectName("authPasswordManagerCombo");

    m_authServer = new QComboBox(m_authPanel);
    m_authServer->setObjectName("authServerCombo");

    m_authCustomServer = new QLineEdit(m_authPanel);
    m_authCustomServer->setObjectName("authCustomServerEdit");
    m_authCustomServer->setClearButtonEnabled(true);

    m_authEmail = new QLineEdit(m_authPanel);
    m_authEmail->setObjectName("authEmailEdit");
    m_authEmail->setClearButtonEnabled(true);

    m_authPassword = new QLineEdit(m_authPanel);
    m_authPassword->setObjectName("authPasswordEdit");
    m_authPassword->setEchoMode(QLineEdit::Password);

    m_authMethod = new QComboBox(m_authPanel);
    m_authMethod->setObjectName("authMethodCombo");

    m_authCode = new QLineEdit(m_authPanel);
    m_authCode->setObjectName("authCodeEdit");
    m_authCode->setClearButtonEnabled(true);

    m_authPanel->installEventFilter(this);
    m_authTitle->installEventFilter(this);
    m_authNote->installEventFilter(this);
    m_authPasswordManagerLabel->installEventFilter(this);
    m_authAccountLabel->installEventFilter(this);
    m_authServerLabel->installEventFilter(this);
    m_authEmailLabel->installEventFilter(this);
    m_authPasswordLabel->installEventFilter(this);
    m_authMethodLabel->installEventFilter(this);
    m_authCodeLabel->installEventFilter(this);

    m_authSubmit = new QPushButton(m_authPanel);
    m_authSubmit->setObjectName("authSubmitButton");
    m_authCancel = new QPushButton(m_authPanel);
    m_authCancel->setObjectName("authCancelButton");
    m_authBrowserLogin = new QPushButton(m_authPanel);
    m_authBrowserLogin->setObjectName("browserLoginButton");
    connect(m_authBrowserLogin, &QPushButton::clicked, this, [this] {
        m_session.startExternalLogin();
    });

    m_cliInstall = new QPushButton(m_authPanel);
    m_cliInstall->setObjectName("cliInstallButton");
    connect(m_cliInstall, &QPushButton::clicked, this, [this] {
        const QString url = PasswordManager::providerInfo(m_session.providerId()).cliInstallUrl;
        QDesktopServices::openUrl(QUrl(url));
    });

    m_cliPath = new QPushButton(m_authPanel);
    m_cliPath->setObjectName("cliPathButton");
    connect(m_cliPath, &QPushButton::clicked, this, [this] {
        openSettings(m_session.providerId());
    });

    auto* authForm = new QGridLayout;
    authForm->setContentsMargins(0, 0, 0, 0);
    authForm->setHorizontalSpacing(10);
    authForm->setVerticalSpacing(7);
    authForm->addWidget(m_authPasswordManagerLabel, 0, 0);
    authForm->addWidget(m_authPasswordManager, 0, 1);
    authForm->addWidget(m_authAccountLabel, 1, 0);
    authForm->addWidget(m_authAccount, 1, 1);
    authForm->addWidget(m_authServerLabel, 2, 0);
    authForm->addWidget(m_authServer, 2, 1);
    authForm->addWidget(m_authCustomServer, 3, 1);
    authForm->addWidget(m_authEmailLabel, 4, 0);
    authForm->addWidget(m_authEmail, 4, 1);
    authForm->addWidget(m_authPasswordLabel, 5, 0);
    authForm->addWidget(m_authPassword, 5, 1);
    authForm->addWidget(m_authMethodLabel, 6, 0);
    authForm->addWidget(m_authMethod, 6, 1);
    authForm->addWidget(m_authCodeLabel, 7, 0);
    authForm->addWidget(m_authCode, 7, 1);
    authForm->setColumnStretch(1, 1);

    m_authBusyLabel = new QLabel(m_authPanel);
    m_authBusyLabel->setObjectName("authBusyLabel");
    m_authBusyLabel->setVisible(false);

    auto* authButtons = new QHBoxLayout;
    authButtons->setContentsMargins(0, 0, 0, 0);
    authButtons->setSpacing(8);
    authButtons->addWidget(m_authBusyLabel);
    authButtons->addStretch(1);
    authButtons->addWidget(m_authCancel);
    authButtons->addWidget(m_authBrowserLogin);
    authButtons->addWidget(m_authSubmit);

    auto* cliButtons = new QHBoxLayout;
    cliButtons->addWidget(m_cliInstall);
    cliButtons->addWidget(m_cliPath);
    cliButtons->addStretch(1);

    auto* authLayout = new QVBoxLayout(m_authPanel);
    authLayout->setContentsMargins(0, 0, 0, 0);
    authLayout->setSpacing(6);
    authLayout->addWidget(m_authTitle);
    authLayout->addWidget(m_authNote);
    authLayout->addLayout(authForm);
    authLayout->addLayout(cliButtons);
    authLayout->addLayout(authButtons);

    m_footer = new QWidget(this);
    m_footer->setObjectName("footerBar");
    m_footer->setMinimumHeight(0);
    m_footer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_footerLayout = new QGridLayout(m_footer);
    m_footerLayout->setContentsMargins(0, 0, 0, 0);
    m_footerLayout->setHorizontalSpacing(12);
    m_footerLayout->setVerticalSpacing(2);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(7);
    layout->addWidget(m_search);
    layout->addWidget(m_authPanel, 0, Qt::AlignTop);
    layout->addWidget(m_list);
    layout->addWidget(m_status);
    layout->addWidget(m_footer);

    setStyleSheet(quickWindowStyle(AppSettings::roundedCorners() ? 12 : 0));

    applySettings();

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(60);

    connect(m_search, &QLineEdit::textEdited, this, [this] {
        clearPreservedSearchState();
    });

    connect(m_search, &QLineEdit::textChanged, this, [this] {
        if (m_session.ready() || m_search->text().trimmed().isEmpty()) {
            m_debounce.stop();
            reload();
            return;
        }

        m_debounce.start();
    });

    connect(&m_debounce, &QTimer::timeout, this, [this] {
        reload();
    });

    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        showItemDetails(item);
    });

    connect(m_list, &QListWidget::currentItemChanged, this, [this] {
        updateFooter();
    });

    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QListWidget::customContextMenuRequested, this, [this](const QPoint& position) {
        if (m_authMode != AuthMode::None)
            return;

        QListWidgetItem* item = m_list->itemAt(position);
        if (!item)
            return;

        m_list->setCurrentItem(item);

        const VaultItem* cached = m_session.item(item->data(ItemIdRole).toString());

        QMenu menu(this);
        menu.setStyleSheet(menuStyle());

        QAction* detailsAction = menu.addAction(QCoreApplication::translate("QuickWindow", "Details"));
        menu.addSeparator();
        QAction* copyPasswordAction = menu.addAction(QCoreApplication::translate("QuickWindow", "Copy password"));
        QAction* copyUsernameAction = menu.addAction(QCoreApplication::translate("QuickWindow", "Copy username"));
        QAction* copyTotpAction = menu.addAction(QCoreApplication::translate("QuickWindow", "Copy TOTP"));

        if (cached) {
            copyPasswordAction->setEnabled(cached->hasPassword());
            copyUsernameAction->setEnabled(ItemAction::hasPrimaryValue(*cached));
            copyTotpAction->setEnabled(cached->hasTotp());
        }

        QAction* openWebsiteAction = nullptr;
        const bool hasWebsite = cached && std::any_of(cached->uris.cbegin(), cached->uris.cend(), [](const QString& u) {
            return webUrlForItemUri(u).isValid();
        });
        if (hasWebsite) {
            menu.addSeparator();
            openWebsiteAction = menu.addAction(QCoreApplication::translate("QuickWindow", "Open website"));
        }

        QAction* selectedAction = menu.exec(m_list->viewport()->mapToGlobal(position));
        if (selectedAction == detailsAction)
            showItemDetails(item);
        else if (selectedAction == copyPasswordAction)
            copyPassword(item);
        else if (selectedAction == copyUsernameAction)
            copyUsername(item);
        else if (selectedAction == copyTotpAction)
            copyTotp(item);
        else if (openWebsiteAction && selectedAction == openWebsiteAction)
            openItemWebsite(item);
    });

    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(escape, &QShortcut::activated, this, [this] {
        if (m_authMode != AuthMode::None) {
            if (m_session.authenticating())
                return;
            m_authPassword->clear();
            m_authCode->clear();
        }
        hide();
    });

    auto* copyUsernameShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_C), this);
    connect(copyUsernameShortcut, &QShortcut::activated, this, [this] {
        if (m_authMode != AuthMode::None)
            return;
        if (m_search && m_search->hasFocus() && m_search->hasSelectedText()) {
            m_search->copy();
            return;
        }
        if (AppSettings::shortcutPreset() == QStringLiteral("bitwarden"))
            return;
        copyUsername(currentItem());
    });

    auto* copyPasswordShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C), this);
    connect(copyPasswordShortcut, &QShortcut::activated, this, [this] {
        if (m_authMode == AuthMode::None && AppSettings::shortcutPreset() != QStringLiteral("bitwarden"))
            copyPassword(currentItem());
    });

    auto* copyTotpCtrlShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_C), this);
    connect(copyTotpCtrlShortcut, &QShortcut::activated, this, [this] {
        if (m_authMode == AuthMode::None && AppSettings::shortcutPreset() != QStringLiteral("bitwarden"))
            copyTotp(currentItem());
    });

    auto* detailsShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O), this);
    connect(detailsShortcut, &QShortcut::activated, this, [this] {
        if (m_authMode == AuthMode::None)
            showItemDetails(currentItem());
    });

    auto* copyUsernameReturn = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), this);
    connect(copyUsernameReturn, &QShortcut::activated, this, [this] {
        if (m_authMode == AuthMode::None && AppSettings::shortcutPreset() == QStringLiteral("bitwarden"))
            copyUsername(currentItem());
    });

    auto* copyUsernameEnter = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Enter), this);
    connect(copyUsernameEnter, &QShortcut::activated, this, [this] {
        if (m_authMode == AuthMode::None && AppSettings::shortcutPreset() == QStringLiteral("bitwarden"))
            copyUsername(currentItem());
    });

    auto* copyTotpShortcut = new QShortcut(QKeySequence(Qt::ALT | Qt::Key_T), this);
    connect(copyTotpShortcut, &QShortcut::activated, this, [this] {
        if (m_authMode == AuthMode::None && AppSettings::shortcutPreset() == QStringLiteral("bitwarden"))
            copyTotp(currentItem());
    });

    auto* settingsShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma), this);
    connect(settingsShortcut, &QShortcut::activated, this, [this] {
        openSettings();
    });

    auto* syncShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_R), this);
    connect(syncShortcut, &QShortcut::activated, this, [this] {
        syncVault();
    });

    connect(m_authSubmit, &QPushButton::clicked, this, [this] {
        submitAuth();
    });

    connect(m_authCancel, &QPushButton::clicked, this, [this] {
        if (m_session.authenticating())
            return;
        m_authPassword->clear();
        m_authCode->clear();
        hide();
    });

    connect(m_authServer, &QComboBox::currentIndexChanged, this, [this] {
        const bool custom = m_authServer->currentData().toString() == "custom";
        m_authCustomServer->setVisible(custom && m_authMode == AuthMode::Login
            && currentAuthDescriptor().showsServerSelector);
        updateWindowSize();
    });

    connect(m_authPasswordManager, &QComboBox::currentIndexChanged, this, [this] {
        if ((m_authMode != AuthMode::Login && m_authMode != AuthMode::CliSetup) || m_session.authenticating())
            return;

        const QString type = m_authPasswordManager->currentData().toString();
        if (type == AppSettings::passwordManagerType())
            return;

        AppSettings::setPasswordManagerType(type);
        reloadPasswordManager();
        showAuthPanel(AuthMode::Login);

        if (m_settingsChanged)
            m_settingsChanged();

        m_session.refresh();
    });

    connect(m_authEmail, &QLineEdit::returnPressed, this, [this] {
        m_authPassword->setFocus();
    });

    connect(m_authPassword, &QLineEdit::returnPressed, this, [this] {
        submitAuth();
    });

    connect(m_authCode, &QLineEdit::returnPressed, this, [this] {
        submitAuth();
    });

    connect(&m_session, &VaultSession::cacheInvalidated, this, &QuickWindow::clearVaultView);
    connect(&m_session, &VaultSession::busyChanged, this, [this](bool busy, const QString& message) {
        setAuthInputsEnabled(!m_session.authenticating());
        if (m_authMode == AuthMode::CliSetup)
            m_authSubmit->setEnabled(!busy);
        setBusy(busy, message);
        updateFooter();
    });
    connect(&m_session, &VaultSession::errorOccurred, this, [this](const QString& message, bool quiet) {
        if (!quiet || isVisible())
            setStatus(message);
        else if (m_notificationCallback)
            m_notificationCallback(message);
        // A failed sync keeps the cache, so nothing else resets the "Syncing..." hint.
        updateFooter();
    });
    connect(&m_session, &VaultSession::authenticationFinished, this, [this](bool success) {
        m_authPassword->clear();
        if (!success)
            focusAuthPrimaryInput();
    });
    connect(&m_session, &VaultSession::externalLoginStarted, this, [this] {
        setStatus(currentAuthDescriptor().externalLoginStartedMessage);
    });
    connect(&m_session, &VaultSession::authRequired, this,
        [this](VaultAuthStage stage, VaultSession::Presentation presentation, const QString& message) {
            const auto mode = stage == VaultAuthStage::CliSetup ? AuthMode::CliSetup
                : stage == VaultAuthStage::Unlock ? AuthMode::Unlock : AuthMode::Login;
            if (presentation == VaultSession::Presentation::Startup)
                showStartupAuthPanel(mode, message);
            else
                showAuthPanel(mode, message);
        });
    connect(&m_session, &VaultSession::itemsUpdated, this, [this] {
        m_searchTexts.clear();
        const bool hadAuth = m_authMode != AuthMode::None;
        if (hadAuth)
            hideAuthPanel();
        m_search->setEnabled(true);
        if (!m_search->text().trimmed().isEmpty())
            startSearch(m_search->text());
        if (hadAuth && isVisible())
            m_search->setFocus();
        updateFooter();
    });
    connect(&m_session, &VaultSession::syncFinished, this, [this] {
        if (isVisible()) {
            const auto message = QCoreApplication::translate("QuickWindow", "Sync complete");
            setStatus(message);
            QTimer::singleShot(1400, this, [this, message] {
                if (!m_session.working() && (m_status->text() == message
                        || m_search->placeholderText() == message))
                    setStatus({});
            });
        } else if (m_notificationCallback) {
            m_notificationCallback(QCoreApplication::translate("QuickWindow", "Vault sync complete."));
        }
    });
    connect(&m_session, &VaultSession::resetFinished, this, [this] {
        setBusy(false);
        hide();
        if (m_shutdownRequest)
            m_shutdownRequest();
        else
            QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    });

    connect(qApp, &QApplication::focusChanged, this, [this](QWidget* old, QWidget* now) {
        const bool focusLeftWindow = old && (old == this || isAncestorOf(old))
            && !(now && (now == this || isAncestorOf(now)));
        if (focusLeftWindow || !now)
            scheduleFocusLossCheck();
    });

    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationInactive)
            scheduleFocusLossCheck();
    });

#ifdef Q_OS_WIN
    // Create the native window now so lock, sleep and resume notifications arrive even
    // before the quick window is first shown.
    WTSRegisterSessionNotification(reinterpret_cast<HWND>(winId()), NOTIFY_FOR_THIS_SESSION);
#endif
}

QuickWindow::~QuickWindow()
{
#ifdef Q_OS_WIN
    WTSUnRegisterSessionNotification(reinterpret_cast<HWND>(winId()));
#endif
    closeDetailWindows();
}

void QuickWindow::forgetSecrets()
{
    hide();
    closeDetailWindows();
    m_actions.wipeClipboard();
    m_session.scrubSecrets();
}

void QuickWindow::clearVaultView()
{
    closeDetailWindows();
    m_searchTexts.clear();
    m_recentItemIds.clear();
    m_faviconCache.clear();
    m_pendingFavicons.clear();
    clearPreservedSearchState();
    m_list->clear();
    m_list->setVisible(false);
    setAuthInputsEnabled(true);
    updateFooter();
}

void QuickWindow::applySettings()
{
    m_footerKey.clear();
    reloadPasswordManager();
    applyStyle();
    updateAuthTexts();
    if (m_authMode == AuthMode::None)
        m_search->setPlaceholderText(QCoreApplication::translate("QuickWindow", "Password search"));
    m_search->setVisible(m_authMode == AuthMode::None);
    m_footer->setVisible(m_authMode == AuthMode::None && AppSettings::showShortcutHints());
    setWindowOpacity(m_authMode == AuthMode::None ? AppSettings::windowOpacity() : 1.0);
    if (!AppSettings::fetchFaviconsFromWeb())
        m_faviconCache.clear();
    if (!AppSettings::showResultIcons() || !AppSettings::fetchFaviconsFromWeb())
        m_pendingFavicons.clear();
    if (m_session.ready() && m_authMode == AuthMode::None && m_search && !m_search->text().trimmed().isEmpty()) {
        startSearch(m_search->text());
    } else if (m_list) {
        const ResultDisplay display = ResultDisplay::fromSettings();
        for (int rowIndex = 0; rowIndex < m_list->count(); ++rowIndex) {
            QListWidgetItem* row = m_list->item(rowIndex);
            if (!row)
                continue;

            const VaultItem* item = m_session.item(row->data(ItemIdRole).toString());
            row->setSizeHint(QSize(0, display.rowHeight));
            if (item)
                row->setText(displayName(*item, display));
            if (!display.icons || !item) {
                row->setIcon(QIcon());
                continue;
            }

            row->setIcon(makeResultIcon(*item));
            if (display.favicons)
                requestFaviconForRow(row, *item);
        }
    }
    updateFooter();
    updateWindowSize();
    if (isVisible())
        moveToConfiguredPosition();
}

void QuickWindow::reloadPasswordManager()
{
    if (m_session.reloadSettings()) {
        hideAuthPanel();
        if (isVisible())
            m_session.prepareOnShow();
    }
}

void QuickWindow::setSettingsChangedCallback(std::function<void()> callback)
{
    m_settingsChanged = std::move(callback);
}

void QuickWindow::setSettingsDialogStateCallback(std::function<void(bool)> callback)
{
    m_settingsDialogStateCallback = std::move(callback);
}

void QuickWindow::setShutdownRequestCallback(std::function<void()> callback)
{
    m_shutdownRequest = std::move(callback);
}

bool QuickWindow::supportsVaultLock() const
{
    // Only providers that unlock inside peekpass can be locked; for the rest a lock
    // ends the provider session.
    return m_session.authDescriptor(VaultAuthStage::Unlock).flow == VaultAuthFlow::PasswordUnlock;
}

void QuickWindow::prepareForShutdown()
{
    // Kill any running CLI call so quitting does not wait for it to time out.
    CliRunner::abortAll();
    m_debounce.stop();
    m_actions.wipeClipboard();
    closeDetailWindows();
    hide();
}

void QuickWindow::setNotificationCallback(std::function<void(const QString&)> callback)
{
    m_notificationCallback = std::move(callback);
}

bool QuickWindow::eventFilter(QObject* watched, QEvent* event)
{
    const bool authDragSurface = watched == m_authPanel
        || watched == m_authTitle
        || watched == m_authNote
        || watched == m_authPasswordManagerLabel
        || watched == m_authAccountLabel
        || watched == m_authServerLabel
        || watched == m_authEmailLabel
        || watched == m_authPasswordLabel
        || watched == m_authMethodLabel
        || watched == m_authCodeLabel;
    if (authDragSurface) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            if (mouseEvent->button() == Qt::LeftButton) {
                beginWindowDrag(mouseEvent);
                return true;
            }
        } else if (event->type() == QEvent::MouseMove) {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            if (updateWindowDrag(mouseEvent))
                return true;
        } else if (event->type() == QEvent::MouseButtonRelease) {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            if (mouseEvent->button() == Qt::LeftButton && m_dragging) {
                finishWindowDrag();
                return true;
            }
        }
    }

    if ((watched == m_search || watched == m_list) && event->type() == QEvent::KeyPress && m_authMode == AuthMode::None) {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        const Qt::KeyboardModifiers modifiers = keyEvent->modifiers();
        const bool bitwardenPreset = AppSettings::shortcutPreset() == QStringLiteral("bitwarden");

        if (bitwardenPreset) {
            if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
                if (modifiers.testFlag(Qt::ControlModifier))
                    copyUsername(currentItem());
                else if (modifiers == Qt::NoModifier || modifiers == Qt::KeypadModifier)
                    copyPassword(currentItem());
                else
                    return false;
                return true;
            }
            if (keyEvent->key() == Qt::Key_T && modifiers.testFlag(Qt::AltModifier)) {
                copyTotp(currentItem());
                return true;
            }
        } else {
            if (keyEvent->key() == Qt::Key_C && modifiers.testFlag(Qt::ControlModifier)) {
                if (modifiers.testFlag(Qt::ShiftModifier)) {
                    copyPassword(currentItem());
                } else if (modifiers.testFlag(Qt::AltModifier)) {
                    copyTotp(currentItem());
                } else {
                    if (watched == m_search && m_search->hasSelectedText())
                        return false;
                    copyUsername(currentItem());
                }
                return true;
            }
        }

        if (keyEvent->key() == Qt::Key_O
            && modifiers.testFlag(Qt::ControlModifier)
            && modifiers.testFlag(Qt::ShiftModifier)) {
            showItemDetails(currentItem());
            return true;
        }

        if (keyEvent->key() == Qt::Key_Down) {
            moveSelection(1);
            return true;
        }
        if (keyEvent->key() == Qt::Key_Up) {
            moveSelection(-1);
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}

void QuickWindow::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    m_session.setVisible(true);
}

void QuickWindow::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    m_session.setVisible(false);
}

void QuickWindow::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);

    if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::ActivationChange)
        scheduleFocusLossCheck();
}

void QuickWindow::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        beginWindowDrag(event);
        event->accept();
        return;
    }

    QWidget::mousePressEvent(event);
}

void QuickWindow::mouseMoveEvent(QMouseEvent* event)
{
    if (updateWindowDrag(event)) {
        event->accept();
        return;
    }

    QWidget::mouseMoveEvent(event);
}

void QuickWindow::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        finishWindowDrag();
        event->accept();
        return;
    }

    QWidget::mouseReleaseEvent(event);
}

void QuickWindow::beginWindowDrag(QMouseEvent* event)
{
    if (!event)
        return;

    m_dragging = true;
    m_dragMoved = false;
    m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
    m_dragStartPosition = pos();
}

bool QuickWindow::updateWindowDrag(QMouseEvent* event)
{
    if (!event || !m_dragging || !event->buttons().testFlag(Qt::LeftButton))
        return false;

    move(event->globalPosition().toPoint() - m_dragOffset);
    if ((pos() - m_dragStartPosition).manhattanLength() > 2)
        m_dragMoved = true;
    return true;
}

void QuickWindow::finishWindowDrag()
{
    if (!m_dragging)
        return;

    m_dragging = false;
    if (!m_dragMoved)
        return;

    AppSettings::setCustomWindowPositionEnabled(true);
    AppSettings::setWindowPositionX(x());
    AppSettings::setWindowPositionY(y());
}

void QuickWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateWindowMask();

    if (!m_busyBar)
        return;

    m_busyBar->setGeometry(0, height() - m_busyBar->height(), width(), m_busyBar->height());
    m_busyBar->raise();
}

bool QuickWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    if (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG") {
        auto* msg = static_cast<MSG*>(message);
        if (msg && msg->message == WM_POWERBROADCAST
            && (msg->wParam == PBT_APMRESUMEAUTOMATIC || msg->wParam == PBT_APMRESUMESUSPEND)) {
            QTimer::singleShot(5000, this, [this] {
                if (m_authMode == AuthMode::None)
                    m_session.resume();
            });
        }
        // Locking the workstation or going to sleep drops cached secrets; the item list stays.
        if (msg && ((msg->message == WM_POWERBROADCAST && msg->wParam == PBT_APMSUSPEND)
                || (msg->message == WM_WTSSESSION_CHANGE && msg->wParam == WTS_SESSION_LOCK))) {
            forgetSecrets();
        }
    }
#else
    Q_UNUSED(eventType)
    Q_UNUSED(message)
    Q_UNUSED(result)
#endif
    return QWidget::nativeEvent(eventType, message, result);
}

void QuickWindow::showSettings()
{
    openSettings();
}

void QuickWindow::syncVaultNow()
{
    if (m_authMode == AuthMode::None)
        m_session.sync(!isVisible());
}

QString QuickWindow::passwordManagerName() const
{
    return m_session.displayName();
}

void QuickWindow::lockVault(std::function<void(bool success, const QString& error)> done)
{
    m_search->clear();
    hideAuthPanel();
    setStatus({});
    hide();
    m_session.lock(std::move(done));
}

void QuickWindow::preloadVault()
{
    if (m_authMode == AuthMode::None)
        m_session.preload();
}

void QuickWindow::showQuick()
{
    if (isVisible()) {
        const bool focusInside = QApplication::focusWidget()
            && (QApplication::focusWidget() == this || isAncestorOf(QApplication::focusWidget()));
        if (isActiveWindow() || focusInside) {
            if (m_authMode != AuthMode::None && m_session.authenticating())
                return;
            hide();
            return;
        }

        raise();
        activateWindow();
        if (m_authMode == AuthMode::None)
            m_search->setFocus();
        else
            focusAuthPrimaryInput();
        return;
    }

    if (m_session.authenticating() && m_authMode != AuthMode::None) {
        updateWindowSize();
        moveToConfiguredPosition();
        show();
        raise();
        activateWindow();
        return;
    }

    const bool restoreSearch = shouldRestorePreservedSearch();
    hideAuthPanel();
    m_search->setVisible(true);
    m_footer->setVisible(AppSettings::showShortcutHints());
    m_search->setEnabled(true);
    if (!restoreSearch) {
        m_search->clear();
        m_list->clear();
        m_list->setVisible(false);
    }
    setStatus({});
    updateWindowSize();
    moveToConfiguredPosition();
    show();
    raise();
    activateWindow();

    if (m_session.ready()) {
        setBusy(false);
        m_list->setEnabled(true);
        if (restoreSearch)
            restorePreservedSearch();
        else
            m_search->setFocus();
        return;
    }

    m_session.prepareOnShow();
}

void QuickWindow::openSettings(const QString& cliProviderId)
{
    if (m_settingsOpen)
        return;

    m_settingsOpen = true;
    if (m_settingsDialogStateCallback)
        m_settingsDialogStateCallback(true);

    SettingsDialog dialog(isVisible() ? this : nullptr, cliProviderId);
    const int result = dialog.exec();

    // Always report the close first, whatever the outcome; settingsChanged follows only
    // for an accepted save.
    m_settingsOpen = false;
    if (m_settingsDialogStateCallback)
        m_settingsDialogStateCallback(false);

    if (result != QDialog::Accepted)
        return;

    if (dialog.resetRequested()) {
        resetApplicationData();
        return;
    }

    if (dialog.logoutRequested()) {
        const QString providerId = dialog.logoutPasswordManagerType();
        if (providerId == m_session.providerId()) {
            m_search->clear();
            m_authEmail->clear();
        }
        m_session.logout(providerId, [this, providerId](bool ok, const QString& error) {
            if (!ok && !error.isEmpty()) {
                QMessageBox::warning(isVisible() ? this : nullptr,
                    PasswordManager::providerInfo(providerId).logoutFailureTitle, error);
            }
        });
        return;
    }

    reloadPasswordManager();
    if (m_settingsChanged)
        m_settingsChanged();

    applySettings();
    preloadVault();
}

void QuickWindow::resetApplicationData()
{
    if (m_session.resetting())
        return;

    m_debounce.stop();
    hideAuthPanel();
    m_search->clear();
    m_search->setEnabled(false);
    m_footer->hide();
    setWindowOpacity(1.0);
    m_session.resetAll();
    m_search->setPlaceholderText(QCoreApplication::translate("QuickWindow", "Resetting peekpass..."));
    setBusy(true, QCoreApplication::translate("QuickWindow", "Signing out and clearing local data..."));
    moveToConfiguredPosition();
    show();
    raise();
}

void QuickWindow::applyStyle()
{
    const int radius = AppSettings::roundedCorners() ? 12 : 0;
    const int fontSize = AppSettings::quickFontSize();
    const int baseWeight = AppSettings::quickFontBold() ? 700 : 500;
    const int footerFontSize = qMax(9, fontSize - 3);
    const int keycapFontSize = qMax(9, fontSize - 3);
    const int rowMinHeight = qMax(30, fontSize + 20);
    QString fontFamily = AppSettings::quickFontFamily();
    fontFamily.replace('\\', "\\\\");
    fontFamily.replace('"', "\\\"");
    setAttribute(Qt::WA_TranslucentBackground, false);

    QString style = quickWindowStyle(radius);
    style.append(QStringLiteral(R"(
        /* dynamic-style-start */
        #quickWindow, #quickWindow QLabel, #quickWindow QLineEdit, #quickWindow QListWidget, #quickWindow QComboBox, #quickWindow QPushButton {
            font-family: "%1";
        }
        #searchEdit {
            font-size: %2px;
            font-weight: %3;
        }
        #resultList {
            font-size: %4px;
            font-weight: %5;
        }
        #footerText {
            font-size: %6px;
            font-weight: %7;
            padding-left: 1px;
            padding-right: 6px;
        }
        #footerShortcut {
            font-size: %6px;
        }
        #keycapLabel {
            font-size: %8px;
            min-height: 17px;
            padding: 0 5px;
        }
        #resultList::item {
            min-height: %9px;
            padding: 4px 8px;
            border-radius: 5px;
        }
        #authTitle, #detailHeader {
            font-family: "%1";
        }
        /* dynamic-style-end */
    )")
        .arg(fontFamily)
        .arg(fontSize + 1)
        .arg(baseWeight)
        .arg(fontSize)
        .arg(baseWeight)
        .arg(footerFontSize)
        .arg(baseWeight)
        .arg(keycapFontSize)
        .arg(rowMinHeight));
    setStyleSheet(style);
    if (m_searchIconAction)
        m_searchIconAction->setIcon(makeSearchIcon());
    updateWindowMask();

    const QWidgetList topLevelWidgets = QApplication::topLevelWidgets();
    for (QWidget* widget : topLevelWidgets) {
        if (auto* detailDialog = dynamic_cast<ItemDetailDialog*>(widget))
            detailDialog->applyThemeStyle();
    }
}

void QuickWindow::updateWindowMask()
{
    if (!AppSettings::roundedCorners()) {
        clearMask();
        return;
    }

    QPainterPath path;
    path.addRoundedRect(rect(), 12, 12);
    setMask(QRegion(path.toFillPolygon().toPolygon()));
}

void QuickWindow::updateAuthTexts()
{
    if (!m_authPanel)
        return;

    const VaultAuthDescriptor auth = currentAuthDescriptor();
    m_authBrowserLogin->setText(auth.externalLoginLabel);
    m_authBrowserLogin->setVisible(auth.showsExternalLoginButton);
    const bool cliSetup = m_authMode == AuthMode::CliSetup;
    const VaultProviderInfo provider = PasswordManager::providerInfo(m_session.providerId());
    m_cliInstall->setText(QCoreApplication::translate("QuickWindow", "Official installation guide"));
    m_cliInstall->setVisible(cliSetup && !provider.cliInstallUrl.isEmpty());
    m_cliPath->setText(QCoreApplication::translate("QuickWindow", "Set CLI path"));
    m_cliPath->setVisible(cliSetup && !provider.cliInstallUrl.isEmpty());

    {
        const QSignalBlocker blocker(m_authPasswordManager);
        m_authPasswordManager->clear();
        for (const VaultProviderInfo& provider : PasswordManager::providers())
            m_authPasswordManager->addItem(provider.displayName, provider.id);
        const int managerIndex = m_authPasswordManager->findData(PasswordManager::configuredProviderId());
        m_authPasswordManager->setCurrentIndex(managerIndex >= 0 ? managerIndex : 0);
    }

    const QString currentServer = m_authServer->currentData().toString();
    m_authServer->clear();
    m_authServer->addItem("bitwarden.com", "com");
    m_authServer->addItem("bitwarden.eu", "eu");
    m_authServer->addItem(QCoreApplication::translate("QuickWindow", "Custom"), "custom");

    QString serverMode = currentServer.isEmpty() ? AppSettings::bitwardenServerMode() : currentServer;
    int serverIndex = m_authServer->findData(serverMode);
    if (serverIndex < 0)
        serverIndex = 0;
    m_authServer->setCurrentIndex(serverIndex);

    const QString currentMethod = m_authMethod->currentData().toString();
    m_authMethod->clear();
    m_authMethod->addItem(QCoreApplication::translate("QuickWindow", "None"), QString());
    m_authMethod->addItem(QCoreApplication::translate("QuickWindow", "Authenticator app"), "0");
    m_authMethod->addItem(QCoreApplication::translate("QuickWindow", "Email"), "1");
    m_authMethod->addItem(QCoreApplication::translate("QuickWindow", "YubiKey OTP"), "3");

    const int methodIndex = m_authMethod->findData(currentMethod);
    m_authMethod->setCurrentIndex(methodIndex >= 0 ? methodIndex : 0);

    m_authPasswordManagerLabel->setText(QCoreApplication::translate("QuickWindow", "Password manager"));
    m_authAccountLabel->setText(QCoreApplication::translate("QuickWindow", "Account"));
    m_authServerLabel->setText(QCoreApplication::translate("QuickWindow", "Server"));
    m_authEmailLabel->setText(QCoreApplication::translate("QuickWindow", "Email"));
    m_authPasswordLabel->setText(auth.passwordLabel);
    m_authMethodLabel->setText(QCoreApplication::translate("QuickWindow", "Two-step method"));
    m_authCodeLabel->setText(QCoreApplication::translate("QuickWindow", "Two-factor code"));
    m_authCustomServer->setPlaceholderText("https://your.bitwarden.example.com");
    if (auth.showsServerSelector && m_authCustomServer->text().trimmed().isEmpty())
        m_authCustomServer->setText(AppSettings::customBitwardenServerUrl());
    m_authEmail->setPlaceholderText("name@example.com");
    m_authCode->setPlaceholderText(QCoreApplication::translate("QuickWindow", "Only if required"));
    m_authCancel->setText(QCoreApplication::translate("QuickWindow", "Cancel"));

    m_authTitle->setText(auth.title);
    m_authNote->setText(cliSetup || m_authMessage.isEmpty()
        ? auth.note : auth.note + QStringLiteral("\n\n") + m_authMessage);
    m_authNote->setToolTip(cliSetup ? m_authMessage.toHtmlEscaped() : QString());
    m_authSubmit->setText(auth.submitLabel);
}

VaultAuthDescriptor QuickWindow::currentAuthDescriptor() const
{
    if (m_authMode == AuthMode::CliSetup)
        return m_session.authDescriptor(VaultAuthStage::CliSetup);
    return m_session.authDescriptor(
        m_authMode == AuthMode::Unlock ? VaultAuthStage::Unlock : VaultAuthStage::Login);
}

void QuickWindow::updateFooter()
{
    if (!m_footerLayout)
        return;

    const auto hideFooter = [this] {
        if (m_footer) {
            m_footer->setVisible(false);
            m_footer->setFixedHeight(0);
            m_footer->setMinimumHeight(0);
            m_footer->setMaximumHeight(0);
            m_footer->updateGeometry();
        }
        updateWindowSize();
    };

    const auto clearFooter = [this] {
        while (QLayoutItem* item = m_footerLayout->takeAt(0)) {
            if (QWidget* widget = item->widget()) {
                widget->hide();
                widget->deleteLater();
            }
            delete item;
        }
    };

    if (!AppSettings::showShortcutHints() || m_authMode != AuthMode::None) {
        clearFooter();
        m_footerKey.clear();
        hideFooter();
        return;
    }

    const bool bitwardenStyle = AppSettings::shortcutPreset() == QStringLiteral("bitwarden");
    const bool syncing = m_session.syncing();
    const bool lightTheme = isLightTheme();
    // Rebuild the labels only when something they show changes; applySettings() clears the key.
    const QString footerKey = QStringList {
        bitwardenStyle ? QStringLiteral("bitwarden") : QStringLiteral("default"),
        syncing ? QStringLiteral("syncing") : QStringLiteral("idle"),
        lightTheme ? QStringLiteral("light") : QStringLiteral("dark"),
        QCoreApplication::translate("QuickWindow", "Username"),
    }.join(QLatin1Char('|'));
    if (footerKey == m_footerKey && m_footerLayout->count() > 0) {
        updateWindowSize();
        return;
    }
    m_footerKey = footerKey;
    clearFooter();

    if (m_footer) {
        m_footer->setMinimumHeight(0);
        m_footer->setMaximumHeight(QWIDGETSIZE_MAX);
        m_footer->setVisible(true);
    }

    const auto addShortcut = [this](int row,
                                 int column,
                                 const QString& shortcut,
                                 const QString& label,
                                 const QString& labelColor = QString()) {
        auto* widget = new QLabel(m_footer);
        widget->setObjectName("footerShortcut");
        widget->setTextFormat(Qt::RichText);
        widget->setText(shortcutMarkup(shortcut, label, labelColor));
        widget->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        widget->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        widget->ensurePolished();
        widget->setFixedHeight(qMax(20, widget->sizeHint().height()));
        m_footerLayout->setRowMinimumHeight(row, widget->height());
        m_footerLayout->addWidget(widget, row, column);
        widget->show();
        return column + 1;
    };

    const QString usernameShortcut = bitwardenStyle ? QStringLiteral("Ctrl+Enter") : QStringLiteral("Ctrl+C");
    const QString passwordShortcut = bitwardenStyle ? QStringLiteral("Enter") : QStringLiteral("Ctrl+Shift+C");
    const QString totpShortcut = bitwardenStyle ? QStringLiteral("Alt+T") : QStringLiteral("Ctrl+Alt+C");

    int column = 0;
    column = addShortcut(0, column, usernameShortcut, QCoreApplication::translate("QuickWindow", "Username"));
    column = addShortcut(0, column, passwordShortcut, QCoreApplication::translate("QuickWindow", "Password"));
    column = addShortcut(0, column, totpShortcut, QStringLiteral("OTP"));
    addShortcut(0, column, "Ctrl+Shift+O", QCoreApplication::translate("QuickWindow", "Details"));

    column = 0;
    column = addShortcut(1, column, "Esc", QCoreApplication::translate("QuickWindow", "Hide"));
    column = addShortcut(1, column, "Ctrl+,", QCoreApplication::translate("QuickWindow", "Settings"));
    addShortcut(1,
        column,
        "Ctrl+R",
        syncing ? QCoreApplication::translate("QuickWindow", "Syncing...") : QCoreApplication::translate("QuickWindow", "Sync"),
        syncing
            ? (lightTheme ? QStringLiteral("#57606a") : QStringLiteral("#aeb4bf"))
            : QString());

    m_footerLayout->setColumnStretch(12, 1);
    if (m_footer) {
        m_footerLayout->activate();
        const int footerHeight = qMax(44, m_footerLayout->sizeHint().height() + 4);
        m_footer->setFixedHeight(footerHeight);
        m_footer->updateGeometry();
    }
    updateWindowSize();
}

void QuickWindow::updateWindowSize()
{
    const bool expanded = m_list && m_list->isVisible();
    int width = AppSettings::windowWidth();
    if (m_authPanel && m_authPanel->isVisible()) {
        m_authPanel->ensurePolished();
        if (QLayout* authLayout = m_authPanel->layout()) {
            authLayout->invalidate();
            authLayout->activate();
            const int authHeight = qMax(authLayout->sizeHint().height(), authLayout->minimumSize().height());
            if (authHeight > 0)
                m_authPanel->setFixedHeight(authHeight);
        }

        const int minimumAuthWidth = m_authMode == AuthMode::Unlock ? 420 : 500;
        const int maximumAuthWidth = qMax(AppSettings::windowWidth(), minimumAuthWidth);
        const int authContentWidth = m_authPanel->sizeHint().width() + 20;
        width = qMin(maximumAuthWidth, qMax(minimumAuthWidth, authContentWidth));
    } else if (m_authPanel) {
        m_authPanel->setMinimumHeight(0);
        m_authPanel->setMaximumHeight(QWIDGETSIZE_MAX);
    }

    if (m_footer && m_footer->isVisible()) {
        m_footerLayout->activate();
        const int footerFixedHeight = qMax(44, m_footerLayout->sizeHint().height() + 4);
        m_footer->setFixedHeight(footerFixedHeight);
        m_footer->adjustSize();
    } else if (m_footer) {
        m_footer->setFixedHeight(0);
    }

    QLayout* rootLayout = layout();
    const QMargins margins = rootLayout ? rootLayout->contentsMargins() : QMargins(10, 10, 10, 10);
    const int spacing = rootLayout ? qMax(0, rootLayout->spacing()) : 7;
    const int marginHeight = margins.top() + margins.bottom();
    auto visibleHeight = [](const QWidget* widget) {
        if (!widget || !widget->isVisible())
            return 0;

        return qMax(widget->sizeHint().height(), widget->minimumHeight());
    };

    const int searchHeight = visibleHeight(m_search);
    const int authHeight = visibleHeight(m_authPanel);
    const int statusHeight = visibleHeight(m_status);
    const int footerHeight = visibleHeight(m_footer);
    const int fixedWidgetCount =
        (m_search && m_search->isVisible() ? 1 : 0)
        + (m_authPanel && m_authPanel->isVisible() ? 1 : 0)
        + (m_status && m_status->isVisible() ? 1 : 0)
        + (m_footer && m_footer->isVisible() ? 1 : 0);
    const int visibleWidgetCount = fixedWidgetCount + (expanded ? 1 : 0);
    const int spacingHeight = qMax(0, visibleWidgetCount - 1) * spacing;
    const int fixedNonListHeight = marginHeight
        + spacingHeight
        + searchHeight
        + authHeight
        + statusHeight
        + footerHeight;
    const int minimumHeight = m_authPanel && m_authPanel->isVisible() ? 88 : 108;
    int listHeight = 0;
    if (expanded) {
        const int rowHeight = qMax(qMax(38, AppSettings::quickFontSize() + 28), m_list->sizeHintForRow(0));
        const int availableListHeight = qMax(0, AppSettings::windowHeight() - fixedNonListHeight);
        const int naturalRows = qMin(m_list->count(), AppSettings::searchResultLimit());
        const int naturalListHeight = rowHeight * naturalRows + 10;
        listHeight = qMin(naturalListHeight, availableListHeight);
        if (listHeight > 0 && listHeight < 44)
            listHeight = qMin(44, availableListHeight);
        m_list->setFixedHeight(listHeight);
        m_list->setMinimumHeight(listHeight);
        m_list->setMaximumHeight(listHeight);
    } else if (m_list) {
        m_list->setFixedHeight(0);
        m_list->setMinimumHeight(0);
        m_list->setMaximumHeight(0);
    }
    const int compactHeight = searchHeight
        + authHeight
        + listHeight
        + statusHeight
        + footerHeight
        + marginHeight
        + spacingHeight;
    const int desiredHeight = qMax(minimumHeight, compactHeight);
    int height = desiredHeight;
    if (!(m_authPanel && m_authPanel->isVisible()))
        height = qMin(AppSettings::windowHeight(), desiredHeight);
    height = qMax(height, compactHeight);
    if (m_authPanel && m_authPanel->isVisible() && rootLayout) {
        rootLayout->activate();
        height = qMax(height, rootLayout->sizeHint().height());
    }

    setMinimumSize(0, 0);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    resize(width, height);
    setFixedSize(width, height);
}

void QuickWindow::reload()
{
    if (m_authMode != AuthMode::None || !m_search->isEnabled())
        return;

    const QString keyword = m_search->text().trimmed();
    if (keyword.isEmpty()) {
        m_list->setVisible(false);
        m_list->clear();
        m_list->setFixedHeight(0);
        m_list->setMinimumHeight(0);
        m_list->setMaximumHeight(0);
        setStatus({});
        updateFooter();
        if (!m_session.working())
            setBusy(false);
        updateWindowSize();
        return;
    }

    startSearch(keyword);
}

void QuickWindow::startSearch(const QString& keyword)
{
    if (!m_session.ready()) {
        m_session.prepareOnShow();
        return;
    }

    setBusy(false);

    const QVector<const VaultItem*> items = filterCachedItems(keyword);
    const int resultLimit = AppSettings::searchResultLimit();
    const ResultDisplay display = ResultDisplay::fromSettings();
    const QString selectedItemId = currentItem()
        ? currentItem()->data(ItemIdRole).toString()
        : QString();
    const QString preferredItemId = selectedItemId.isEmpty() ? m_preservedItemId : selectedItemId;
    int displayed = 0;

    m_list->setUpdatesEnabled(false);
    if (m_list->viewport())
        m_list->viewport()->setUpdatesEnabled(false);

    {
        const QSignalBlocker blocker(m_list);
        m_list->clear();

        for (const VaultItem* itemPointer : items) {
            if (displayed >= resultLimit)
                break;

            const VaultItem& item = *itemPointer;
            auto* row = new QListWidgetItem(displayName(item, display));
            row->setSizeHint(QSize(0, display.rowHeight));
            row->setData(ItemIdRole, item.id);
            row->setData(FaviconHostRole, faviconHostForItem(item));
            if (display.icons) {
                row->setIcon(makeResultIcon(item));
                if (display.favicons)
                    requestFaviconForRow(row, item);
            }
            m_list->addItem(row);
            ++displayed;
        }
    }

    if (m_list->count() > 0) {
        m_list->setVisible(true);
        m_list->setCurrentRow(0);
        selectItemById(preferredItemId);
    } else {
        m_list->setVisible(false);
    }

    if (m_list->viewport())
        m_list->viewport()->setUpdatesEnabled(true);
    m_list->setUpdatesEnabled(true);
    if (m_list->viewport())
        m_list->viewport()->update();

    if (m_list->count() > 0)
        setStatus({});
    else
        setStatus(QCoreApplication::translate("QuickWindow", "No matches"));

    updateFooter();
    updateWindowSize();
}

QVector<const VaultItem*> QuickWindow::filterCachedItems(const QString& keyword) const
{
    QVector<const VaultItem*> filtered;
    const QString needle = keyword.trimmed().toLower();
    if (needle.isEmpty())
        return filtered;

    // Lowercased search text is built once per item list, not once per keystroke.
    const QVector<VaultItem>& items = m_session.items();
    if (m_searchTexts.size() != items.size()) {
        m_searchTexts.clear();
        m_searchTexts.reserve(items.size());
        for (const VaultItem& item : items)
            m_searchTexts.push_back(itemSearchText(item));
    }

    struct Match
    {
        const VaultItem* item;
        int group;
        int recent;
    };
    QVector<Match> matches;

    const QStringList parts = needle.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    for (int index = 0; index < items.size(); ++index) {
        const QString& haystack = m_searchTexts.at(index);
        bool matched = true;
        for (const QString& part : parts) {
            if (!haystack.contains(part)) {
                matched = false;
                break;
            }
        }

        if (matched) {
            const VaultItem& item = items.at(index);
            matches.push_back({ &item, itemMatchGroup(item, needle), recentItemRank(item.id) });
        }
    }

    std::stable_sort(matches.begin(), matches.end(), [](const Match& left, const Match& right) {
        if (left.group != right.group)
            return left.group < right.group;
        if (left.recent != right.recent)
            return left.recent < right.recent;
        return QString::localeAwareCompare(left.item->name, right.item->name) < 0;
    });

    filtered.reserve(matches.size());
    for (const Match& match : matches)
        filtered.push_back(match.item);
    return filtered;
}

void QuickWindow::restorePreservedSearch()
{
    if (!shouldRestorePreservedSearch())
        return;

    const QString preservedText = m_preservedSearchText;
    const QString preservedItemId = m_preservedItemId;
    clearPreservedSearchState();

    m_search->setText(preservedText);
    m_search->setFocus();

    if (m_session.ready()) {
        startSearch(preservedText);
        selectItemById(preservedItemId);
    }
}

void QuickWindow::clearPreservedSearchState()
{
    m_preservedSearchText.clear();
    m_preservedItemId.clear();
    m_preservedSearchTimer.invalidate();
}

bool QuickWindow::shouldRestorePreservedSearch() const
{
    const int seconds = AppSettings::reopenRetentionSeconds();
    return seconds > 0
        && m_preservedSearchTimer.isValid()
        && m_preservedSearchTimer.elapsed() <= seconds * 1000
        && !m_preservedSearchText.trimmed().isEmpty();
}

void QuickWindow::preserveSearchState()
{
    m_preservedSearchText = m_search ? m_search->text() : QString();
    m_preservedItemId = currentItem() ? currentItem()->data(ItemIdRole).toString() : QString();

    if (m_preservedSearchText.trimmed().isEmpty()) {
        m_preservedSearchTimer.invalidate();
        return;
    }

    m_preservedSearchTimer.restart();
}

void QuickWindow::recordRecentItem(const QString& itemId)
{
    if (itemId.isEmpty())
        return;

    m_recentItemIds.removeAll(itemId);
    m_recentItemIds.prepend(itemId);
    while (m_recentItemIds.size() > MaxRecentItems)
        m_recentItemIds.removeLast();
}

int QuickWindow::recentItemRank(const QString& itemId) const
{
    const int index = m_recentItemIds.indexOf(itemId);
    return index < 0 ? 100000 : index;
}

void QuickWindow::selectItemById(const QString& itemId)
{
    if (itemId.isEmpty() || !m_list)
        return;

    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem* item = m_list->item(row);
        if (item && item->data(ItemIdRole).toString() == itemId) {
            m_list->setCurrentRow(row);
            m_list->scrollToItem(item);
            return;
        }
    }
}

void QuickWindow::moveSelection(int delta)
{
    if (!m_list || !m_list->isVisible() || m_list->count() == 0)
        return;

    int row = m_list->currentRow();
    if (row < 0)
        row = delta > 0 ? -1 : 0;

    row += delta;
    if (row < 0)
        row = m_list->count() - 1;
    else if (row >= m_list->count())
        row = 0;

    m_list->setCurrentRow(row);
    m_list->scrollToItem(m_list->currentItem());
}

void QuickWindow::focusAuthPrimaryInput()
{
    if (m_authMode == AuthMode::None)
        return;

    const VaultAuthDescriptor auth = currentAuthDescriptor();
    if (!auth.showsPassword) {
        if (m_authSubmit)
            m_authSubmit->setFocus();
        return;
    }

    if (auth.showsEmail && m_authEmail && m_authEmail->text().trimmed().isEmpty()) {
        m_authEmail->setFocus();
        return;
    }

    if (m_authPassword) {
        m_authPassword->setFocus();
        m_authPassword->selectAll();
    }
}

void QuickWindow::showStartupAuthPanel(AuthMode mode, const QString& message)
{
    applySettings();
    hideAuthPanel();
    m_search->setVisible(false);
    m_footer->setVisible(false);
    showAuthPanel(mode, message);

    show();
    updateWindowSize();
    moveToConfiguredPosition();
    raise();
    activateWindow();

    focusAuthPrimaryInput();

    QTimer::singleShot(0, this, [this, mode] {
        if (!isVisible() || m_authMode != mode)
            return;

        updateWindowSize();
        moveToConfiguredPosition();
        focusAuthPrimaryInput();
    });
}

void QuickWindow::showAuthPanel(AuthMode mode, const QString& message)
{
    m_authMode = mode;
    m_authMessage = message;
    updateAuthTexts();

    const bool authVisible = mode != AuthMode::None;
    const VaultAuthDescriptor auth = currentAuthDescriptor();
    const bool customServer = m_authServer->currentData().toString() == "custom";
    const QString accountText = m_session.userEmail().isEmpty()
        ? QCoreApplication::translate("QuickWindow", "Signed-in account")
        : m_session.userEmail();

    m_authAccount->setText(accountText);
    m_authPasswordManagerLabel->setVisible(authVisible && auth.showsProviderSelector);
    m_authPasswordManager->setVisible(authVisible && auth.showsProviderSelector);
    m_authAccountLabel->setVisible(authVisible && auth.showsAccount);
    m_authAccount->setVisible(authVisible && auth.showsAccount);
    m_authServerLabel->setVisible(authVisible && auth.showsServerSelector);
    m_authServer->setVisible(authVisible && auth.showsServerSelector);
    m_authCustomServer->setVisible(authVisible && auth.showsServerSelector && customServer);
    m_authEmailLabel->setVisible(authVisible && auth.showsEmail);
    m_authEmail->setVisible(authVisible && auth.showsEmail);
    m_authPasswordLabel->setVisible(authVisible && auth.showsPassword);
    m_authPassword->setVisible(authVisible && auth.showsPassword);
    m_authMethodLabel->setVisible(authVisible && auth.showsTwoFactorMethod);
    m_authMethod->setVisible(authVisible && auth.showsTwoFactorMethod);
    m_authCodeLabel->setVisible(authVisible && auth.showsTwoFactorCode);
    m_authCode->setVisible(authVisible && auth.showsTwoFactorCode);

    m_list->clear();
    m_list->setVisible(false);
    m_authPanel->setVisible(mode != AuthMode::None);
    setWindowOpacity(1.0);
    m_search->setVisible(false);
    m_search->setEnabled(false);
    m_footer->setVisible(false);
    setStatus({});
    if (QLayout* authLayout = m_authPanel->layout())
        authLayout->invalidate();
    if (QLayout* rootLayout = layout())
        rootLayout->invalidate();
    m_authPanel->updateGeometry();
    updateWindowSize();
    moveToConfiguredPosition();

    if (!auth.showsPassword) {
        m_authSubmit->setFocus();
    } else if (auth.showsEmail && m_authEmail->text().trimmed().isEmpty()) {
        m_authEmail->setFocus();
    } else {
        m_authPassword->setFocus();
        m_authPassword->selectAll();
    }
}

void QuickWindow::hideAuthPanel()
{
    m_authMode = AuthMode::None;
    m_authMessage.clear();
    if (m_authPanel)
        m_authPanel->setVisible(false);
    if (m_authPassword)
        m_authPassword->clear();
    if (m_authCode)
        m_authCode->clear();
    if (m_search) {
        m_search->setVisible(true);
        m_search->setPlaceholderText(QCoreApplication::translate("QuickWindow", "Password search"));
    }
    if (m_footer)
        m_footer->setVisible(AppSettings::showShortcutHints());
    setWindowOpacity(AppSettings::windowOpacity());
    updateAuthTexts();
    updateWindowSize();
}

QString QuickWindow::selectedAuthServerUrl() const
{
    if (m_authMode != AuthMode::Login || !currentAuthDescriptor().showsServerSelector)
        return {};

    const QString mode = m_authServer->currentData().toString();
    if (mode == "custom")
        return m_authCustomServer->text().trimmed();

    return defaultServerUrlForMode(mode);
}

void QuickWindow::setBusy(bool busy, const QString& message)
{
    const bool authBusy = m_authMode != AuthMode::None && m_authPanel && m_authPanel->isVisible();

    if (m_authBusyLabel) {
        m_authBusyLabel->setText(authBusy ? message : QString());
        m_authBusyLabel->setVisible(busy && authBusy && !message.isEmpty());
    }

    if (m_busyBar) {
        m_busyBar->setVisible(busy);
        m_busyBar->setGeometry(0, height() - m_busyBar->height(), width(), m_busyBar->height());
        m_busyBar->raise();
    }

    if (authBusy) {
        if (!busy)
            setStatus({});
    } else if (!message.isEmpty()) {
        setStatus(message);
    } else if (!busy) {
        setStatus({});
    }

    updateWindowSize();
}

void QuickWindow::setAuthInputsEnabled(bool enabled)
{
    m_authPasswordManager->setEnabled(enabled);
    m_authServer->setEnabled(enabled);
    m_authCustomServer->setEnabled(enabled);
    m_authEmail->setEnabled(enabled);
    m_authPassword->setEnabled(enabled);
    m_authMethod->setEnabled(enabled);
    m_authCode->setEnabled(enabled);
    m_authCancel->setEnabled(enabled);
    m_authSubmit->setEnabled(enabled);
    m_authBrowserLogin->setEnabled(enabled);
}

void QuickWindow::syncVault()
{
    if (m_authMode == AuthMode::None)
        m_session.sync();
}

void QuickWindow::requestFaviconForRow(QListWidgetItem* row, const VaultItem& item)
{
    if (!row || !m_faviconManager || !AppSettings::showResultIcons() || !AppSettings::fetchFaviconsFromWeb())
        return;

    const QString host = faviconHostForItem(item);
    if (host.isEmpty())
        return;

    row->setData(FaviconHostRole, host);

    if (m_faviconCache.contains(host)) {
        const QIcon cachedIcon = m_faviconCache.value(host);
        if (!cachedIcon.isNull())
            row->setIcon(cachedIcon);
        return;
    }

    if (m_pendingFavicons.contains(host))
        return;

    const QUrl url = faviconUrlForItem(item);
    if (!url.isValid() || url.host().isEmpty())
        return;

    m_pendingFavicons.insert(host);
    fetchFavicon(host, url);
}

void QuickWindow::fetchFavicon(const QString& host, const QUrl& url)
{
    if (!m_faviconManager || host.isEmpty() || !url.isValid())
        return;

    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(2500);
    request.setRawHeader("User-Agent", QByteArrayLiteral("peekpass/" PEEKPASS_VERSION));

    QNetworkReply* reply = m_faviconManager->get(request);
    reply->setProperty("peekpassHost", host);
}

void QuickWindow::handleFaviconFinished(QNetworkReply* reply)
{
    if (!reply)
        return;

    const QString host = reply->property("peekpassHost").toString();

    if (!AppSettings::showResultIcons() || !AppSettings::fetchFaviconsFromWeb()) {
        m_pendingFavicons.remove(host);
        reply->deleteLater();
        return;
    }

    const QVariant statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const bool httpOk = !statusCode.isValid() || statusCode.toInt() < 400;
    const bool ok = reply->error() == QNetworkReply::NoError && httpOk;

    m_pendingFavicons.remove(host);

    if (!m_session.ready()) {
        reply->deleteLater();
        return;
    }

    QIcon icon;
    if (ok) {
        const QByteArray data = reply->read(256 * 1024);
        QPixmap pixmap;
        if (pixmap.loadFromData(data) && !pixmap.isNull()) {
            pixmap = pixmap.scaled(22, 22, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            icon = QIcon(pixmap);
        }
    }

    m_faviconCache.insert(host, icon);
    if (!icon.isNull())
        applyFaviconToVisibleRows(host, icon);

    reply->deleteLater();
}

void QuickWindow::applyFaviconToVisibleRows(const QString& host, const QIcon& icon)
{
    if (!m_list || host.isEmpty() || icon.isNull()
        || !AppSettings::showResultIcons() || !AppSettings::fetchFaviconsFromWeb())
        return;

    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem* item = m_list->item(row);
        if (item && item->data(FaviconHostRole).toString() == host)
            item->setIcon(icon);
    }
}

void QuickWindow::scheduleFocusLossCheck()
{
    if (m_session.resetting() || !AppSettings::closeOnFocusLoss() || !isVisible() || m_authMode != AuthMode::None)
        return;

    QTimer::singleShot(0, this, [this] {
        hideIfFocusLost();
    });
    QTimer::singleShot(150, this, [this] {
        hideIfFocusLost();
    });
}

void QuickWindow::hideIfFocusLost()
{
    if (m_session.resetting() || !AppSettings::closeOnFocusLoss() || !isVisible() || m_authMode != AuthMode::None)
        return;

    if (QApplication::activeModalWidget() || QApplication::activePopupWidget())
        return;

    for (QWidget* widget : QApplication::topLevelWidgets()) {
        if (widget && widget->isVisible() && widget->property("peekpassDetailWindow").toBool())
            return;
    }

    if (QWidget* active = QApplication::activeWindow()) {
        if (active->property("peekpassDetailWindow").toBool())
            return;
    }

    if (isActiveWindow())
        return;

    QWidget* focusWidget = QApplication::focusWidget();
    if (focusWidget && (focusWidget == this || isAncestorOf(focusWidget)))
        return;

    hide();
}

void QuickWindow::submitAuth()
{
    if (m_authMode == AuthMode::None || m_session.authenticating())
        return;

    if (m_authMode == AuthMode::CliSetup) {
        m_session.retryCli();
        return;
    }

    const VaultAuthDescriptor auth = currentAuthDescriptor();
    if (auth.submitVerifiesOnly()) {
        m_session.refresh();
        return;
    }

    QString password = m_authPassword->text();
    const bool loginMode = auth.flow == VaultAuthFlow::CredentialLogin;
    const QString serverMode = m_authServer->currentData().toString();
    const QString serverUrl = selectedAuthServerUrl();
    const QString email = m_authEmail->text();
    const QString method = m_authMethod->currentData().toString();
    const QString code = m_authCode->text();

    if (loginMode && auth.showsServerSelector && serverUrl.isEmpty()) {
        setStatus(QCoreApplication::translate("QuickWindow", "Enter the custom server URL."));
        m_authCustomServer->setFocus();
        password.fill(QChar('\0'));
        return;
    }

    if (loginMode && auth.showsServerSelector) {
        AppSettings::setBitwardenServerMode(serverMode);
        AppSettings::setCustomBitwardenServerUrl(m_authCustomServer->text());
    }

    if (loginMode)
        m_session.login({serverUrl, email, password, method, code});
    else
        m_session.unlock(password);

    password.fill(QChar('\0'));
}

void QuickWindow::copyPassword(QListWidgetItem* item)
{
    copyItem(item, ItemAction::Field::Password, QCoreApplication::translate("QuickWindow", "Password copied. (Clears in 30s)"));
}

void QuickWindow::copyUsername(QListWidgetItem* item)
{
    copyItem(item, ItemAction::Field::Username, QCoreApplication::translate("QuickWindow", "Username copied."));
}

void QuickWindow::copyTotp(QListWidgetItem* item)
{
    copyItem(item, ItemAction::Field::Totp, QCoreApplication::translate("QuickWindow", "TOTP code copied. (Clears in 30s)"));
}

void QuickWindow::copyItem(QListWidgetItem* row, ItemAction::Field field, const QString& message)
{
    if (!row)
        return;
    const QString id = row->data(ItemIdRole).toString();
    if (id.isEmpty())
        return;
    m_actions.execute({id, field, {}, true, true}, [this, id, field, message](const ItemAction::Result& result) {
        if (result.outcome != ItemAction::Outcome::Succeeded) {
            if (!result.error.isEmpty())
                setStatus(result.error);
            return;
        }
        recordRecentItem(id);
        preserveSearchState();
        hide();
        if (AppSettings::notifyOnCopyEnabled() && m_notificationCallback)
            m_notificationCallback(field == ItemAction::Field::Username && result.sensitive
                ? QCoreApplication::translate("QuickWindow", "Value copied. (Clears in 30s)") : message);
    });
}

void QuickWindow::openItemWebsite(QListWidgetItem* item)
{
    if (!item)
        return;

    const QString itemId = item->data(ItemIdRole).toString();
    const VaultItem* cached = m_session.item(itemId);
    if (!cached)
        return;

    QUrl url;
    for (const QString& candidate : cached->uris) {
        url = webUrlForItemUri(candidate);
        if (url.isValid())
            break;
    }
    if (!url.isValid())
        return;

    recordRecentItem(itemId);
    preserveSearchState();
    QDesktopServices::openUrl(url);
    hide();
}

void QuickWindow::showItemDetails(QListWidgetItem* item)
{
    if (!item)
        return;

    const QString itemId = item->data(ItemIdRole).toString();
    if (itemId.isEmpty())
        return;
    const QString title = item->text();
    const QIcon icon = item->icon();
    m_actions.execute({itemId, ItemAction::Field::DetailItem, {}, false, true},
        [this, title, icon](const ItemAction::Result& result) {
            if (result.outcome == ItemAction::Outcome::Succeeded)
                openDetailDialog(result.item, title, icon);
            else if (!result.error.isEmpty())
                setStatus(result.error);
        });
}

void QuickWindow::openDetailDialog(const VaultItem& details, const QString& title, const QIcon& icon)
{
    const QString& itemId = details.id;
    recordRecentItem(itemId);

    for (QWidget* widget : QApplication::topLevelWidgets()) {
        if (widget && widget->isVisible() && widget->property("peekpassDetailWindow").toBool()
            && widget->property("peekpassItemId").toString() == itemId) {
            widget->show();
            widget->raise();
            widget->activateWindow();
            return;
        }
    }

    auto* dialog = new ItemDetailDialog(itemId, title, icon, &m_actions);
    dialog->setDetails(details);

    QScreen* screen = QGuiApplication::screenAt(frameGeometry().center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();

    if (screen) {
        const QRect available = screen->availableGeometry();
        const QRect quickRect = frameGeometry();
        constexpr int Gap = 12;
        int x = quickRect.right() + Gap;
        if (x + dialog->width() > available.right() + 1)
            x = quickRect.left() - Gap - dialog->width();
        if (x < available.left())
            x = available.center().x() - dialog->width() / 2;

        const int maxY = qMax(available.top(), available.bottom() - dialog->height() + 1);
        const int y = qBound(available.top(), quickRect.top(), maxY);
        dialog->move(qBound(available.left(), x, qMax(available.left(), available.right() - dialog->width() + 1)), y);
    }

    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void QuickWindow::closeDetailWindows()
{
    const QWidgetList topLevelWidgets = QApplication::topLevelWidgets();
    for (QWidget* widget : topLevelWidgets) {
        if (widget && widget->property("peekpassDetailWindow").toBool())
            widget->close();
    }
}

void QuickWindow::setStatus(const QString& message)
{
    const QString compactMessage = compactStatusText(message);
    const QString cleanMessage = cleanStatusText(message);

    if (m_search && m_search->isVisible() && m_authMode == AuthMode::None) {
        if (m_search->text().trimmed().isEmpty()) {
            QString searchMessage = compactMessage;
            constexpr qsizetype MaxSearchPlaceholderLength = 70;
            if (searchMessage.size() > MaxSearchPlaceholderLength)
                searchMessage = searchMessage.left(MaxSearchPlaceholderLength - 3).trimmed() + QStringLiteral("...");
            m_search->setPlaceholderText(compactMessage.isEmpty()
                    ? QCoreApplication::translate("QuickWindow", "Password search")
                    : searchMessage);
            m_search->setToolTip(cleanMessage == compactMessage ? QString() : cleanMessage);
            m_status->clear();
            m_status->setVisible(false);
            updateWindowSize();
            return;
        }

        m_search->setPlaceholderText(QCoreApplication::translate("QuickWindow", "Password search"));
        m_search->setToolTip(QString());
    }

    m_status->setText(compactMessage);
    m_status->setToolTip(cleanMessage == compactMessage ? QString() : cleanMessage);
    m_status->setVisible(!compactMessage.isEmpty());
    updateWindowSize();
}

QListWidgetItem* QuickWindow::currentItem() const
{
    return m_list ? m_list->currentItem() : nullptr;
}

void QuickWindow::moveToConfiguredPosition()
{
    QScreen* screen = nullptr;
    if (AppSettings::customWindowPositionEnabled())
        screen = QGuiApplication::screenAt(QPoint(AppSettings::windowPositionX(), AppSettings::windowPositionY()));
    else
        screen = QGuiApplication::screenAt(QCursor::pos());

    if (!screen)
        screen = QGuiApplication::primaryScreen();

    if (!screen)
        return;

    const QRect available = screen->availableGeometry();
    const QPoint centered = available.center() - rect().center();
    int x = centered.x();
    int y = centered.y();

    if (AppSettings::customWindowPositionEnabled()) {
        x = AppSettings::windowPositionX();
        y = AppSettings::windowPositionY();
    }

    const int maxX = qMax(available.left(), available.right() - width() + 1);
    const int maxY = qMax(available.top(), available.bottom() - height() + 1);
    move(qBound(available.left(), x, maxX), qBound(available.top(), y, maxY));
}
