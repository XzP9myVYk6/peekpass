#include "ItemDetailDialog.h"

#include "AppSettings.h"
#include "ItemDetailModel.h"
#include "TotpGenerator.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShortcut>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>
#include <QtGlobal>

namespace
{
bool isLightTheme()
{
    return AppSettings::theme() == QStringLiteral("light");
}

QString detailDialogStyleSheet()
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
            QLabel, QPushButton {
                font-family: "%1";
            }
            QLabel {
                color: #24292f;
            }
            #detailWindowTitle {
                color: #57606a;
                font-size: 13px;
                font-weight: 800;
            }
            #detailHeader {
                color: #111827;
                font-size: 18px;
                font-weight: 800;
            }
            #detailBadge {
                background: #eaeef2;
                color: #57606a;
                border: 1px solid #d0d7de;
                border-radius: 5px;
                padding: 2px 8px;
                font-size: 11px;
                font-weight: 700;
            }
            #detailSubtle {
                color: #57606a;
                font-size: 12px;
            }
            #detailCard {
                background: #ffffff;
                border: 1px solid #d0d7de;
                border-radius: 8px;
            }
            #detailSectionTitle {
                color: #111827;
                font-size: 13px;
                font-weight: 800;
            }
            #detailLabel {
                color: #57606a;
                font-size: 12px;
                font-weight: 700;
                min-width: 92px;
            }
            #detailValue {
                color: #111827;
                font-size: 13px;
                font-weight: 700;
            }
            #detailMonoValue {
                color: #111827;
                font-family: Consolas, "Cascadia Mono", monospace;
                font-size: 13px;
                font-weight: 700;
            }
            #detailTotpCode {
                color: #0969da;
                font-family: Consolas, "Cascadia Mono", monospace;
                font-size: 16px;
                font-weight: 800;
                letter-spacing: 1px;
            }
            #detailTotpTimer {
                background: #eef6ff;
                color: #0969da;
                border: 1px solid #b6d7ff;
                border-radius: 5px;
                padding: 2px 7px;
                font-size: 11px;
                font-weight: 700;
            }
            #detailTotpTimerWarning {
                background: #fff1f1;
                color: #b42318;
                border: 1px solid #f0b8b8;
                border-radius: 5px;
                padding: 2px 7px;
                font-size: 11px;
                font-weight: 700;
            }
            #detailLoading {
                color: #b42318;
                font-size: 12px;
            }
            QScrollArea {
                background: transparent;
                border: 0;
            }
            QScrollArea > QWidget > QWidget {
                background: transparent;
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
            QPlainTextEdit {
                background: #f8f9fa;
                color: #24292f;
                border: 1px solid #d0d7de;
                border-radius: 6px;
                padding: 8px;
                selection-background-color: #0969da;
                selection-color: #ffffff;
                font-family: Consolas, "Cascadia Mono", monospace;
                font-size: 12px;
            }
            QProgressBar {
                background: rgba(0, 0, 0, 35);
                border: 0;
                border-radius: 1px;
                max-height: 3px;
            }
            QProgressBar::chunk {
                background: #218bff;
                border-radius: 1px;
            }
            QPushButton {
                background: #0969da;
                color: #ffffff;
                border: 1px solid #218bff;
                border-radius: 6px;
                padding: 5px 10px;
                font-size: 12px;
                font-weight: 700;
            }
            QPushButton:hover {
                background: #0757b8;
            }
            QPushButton#detailSecondaryButton, QPushButton#detailCloseButton {
                background: #f3f4f6;
                color: #24292f;
                border: 1px solid #d0d7de;
            }
            QPushButton#detailSecondaryButton:hover, QPushButton#detailCloseButton:hover {
                background: #eaeef2;
            }
            QPushButton#detailCloseIconButton {
                background: transparent;
                color: #57606a;
                border: 1px solid transparent;
                border-radius: 6px;
                padding: 2px 8px;
                font-size: 14px;
                font-weight: 800;
            }
            QPushButton#detailCloseIconButton:hover {
                background: #eaeef2;
                color: #111827;
            }
        )").arg(fontFamily);
    }

    return QStringLiteral(R"(
        QDialog {
            background: #202124;
            border: 1px solid #0b0c0f;
            color: #e8eaed;
            font-family: "%1";
        }
        QLabel, QPushButton {
            font-family: "%1";
        }
        QLabel {
            color: #e8eaed;
        }
        #detailWindowTitle {
            color: #aeb4bf;
            font-size: 13px;
            font-weight: 800;
        }
        #detailHeader {
            color: #ffffff;
            font-size: 18px;
            font-weight: 800;
        }
        #detailBadge {
            background: #252a30;
            color: #c5cbd3;
            border: 1px solid #3a3f46;
            border-radius: 5px;
            padding: 2px 8px;
            font-size: 11px;
            font-weight: 700;
        }
        #detailSubtle {
            color: #aeb4bf;
            font-size: 12px;
        }
        #detailCard {
            background: #15171a;
            border: 1px solid #3a3f46;
            border-radius: 8px;
        }
        #detailSectionTitle {
            color: #ffffff;
            font-size: 13px;
            font-weight: 800;
        }
        #detailLabel {
            color: #aeb4bf;
            font-size: 12px;
            font-weight: 700;
            min-width: 92px;
        }
        #detailValue {
            color: #ffffff;
            font-size: 13px;
            font-weight: 700;
        }
        #detailMonoValue {
            color: #ffffff;
            font-family: Consolas, "Cascadia Mono", monospace;
            font-size: 13px;
            font-weight: 700;
        }
        #detailTotpCode {
            color: #5bd6ff;
            font-family: Consolas, "Cascadia Mono", monospace;
            font-size: 16px;
            font-weight: 800;
            letter-spacing: 1px;
        }
        #detailTotpTimer {
            background: #192638;
            color: #6bb6ff;
            border: 1px solid #2b4c7e;
            border-radius: 5px;
            padding: 2px 7px;
            font-size: 11px;
            font-weight: 700;
        }
        #detailTotpTimerWarning {
            background: #3a1d22;
            color: #f0c7d2;
            border: 1px solid #8c3b4a;
            border-radius: 5px;
            padding: 2px 7px;
            font-size: 11px;
            font-weight: 700;
        }
        #detailLoading {
            color: #f0c7d2;
            font-size: 12px;
        }
        QScrollArea {
            background: transparent;
            border: 0;
        }
        QScrollArea > QWidget > QWidget {
            background: transparent;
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
        QPlainTextEdit {
            background: #101214;
            color: #f1f3f4;
            border: 1px solid #3a3f46;
            border-radius: 6px;
            padding: 8px;
            selection-background-color: #1f8cff;
            selection-color: #ffffff;
            font-family: Consolas, "Cascadia Mono", monospace;
            font-size: 12px;
        }
        QProgressBar {
            background: rgba(255, 255, 255, 35);
            border: 0;
            border-radius: 1px;
            max-height: 3px;
        }
        QProgressBar::chunk {
            background: #49a0ff;
            border-radius: 1px;
        }
        QPushButton {
            background: #1f72c7;
            color: #ffffff;
            border: 1px solid #49a0ff;
            border-radius: 6px;
            padding: 5px 10px;
            font-size: 12px;
            font-weight: 700;
        }
        QPushButton:hover {
            background: #2484e7;
        }
        QPushButton#detailSecondaryButton, QPushButton#detailCloseButton {
            background: #2f343a;
            color: #f1f3f4;
            border: 1px solid #4b5563;
        }
        QPushButton#detailSecondaryButton:hover, QPushButton#detailCloseButton:hover {
            background: #3a4048;
        }
        QPushButton#detailCloseIconButton {
            background: transparent;
            color: #aeb4bf;
            border: 1px solid transparent;
            border-radius: 6px;
            padding: 2px 8px;
            font-size: 14px;
            font-weight: 800;
        }
        QPushButton#detailCloseIconButton:hover {
            background: #2f343a;
            color: #ffffff;
        }
    )").arg(fontFamily);
}

QGridLayout* makeDetailForm()
{
    auto* form = new QGridLayout;
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(9);
    form->setColumnStretch(1, 1);
    return form;
}

QString linkedSingleWebsiteMarkup(const QString& uri)
{
    const QString displayText = uri.trimmed();
    if (displayText.isEmpty())
        return {};

    const QUrl url = ItemDetailModel::webUrlForItemUri(displayText);
    if (!url.isValid())
        return displayText.toHtmlEscaped();

    const QString linkColor = isLightTheme() ? QStringLiteral("#0969da") : QStringLiteral("#6bb6ff");
    const QString href = QString::fromUtf8(url.toEncoded()).toHtmlEscaped();
    return QStringLiteral("<a style=\"color:%1; text-decoration:none;\" href=\"%2\">%3</a>")
        .arg(linkColor, href, displayText.toHtmlEscaped());
}
}

ItemDetailDialog::ItemDetailDialog(const QString& itemId,
    const QString& fallbackTitle,
    const QIcon& itemIcon,
    ItemAction* actions,
    QWidget* parent)
    : QDialog(parent)
    , m_itemId(itemId)
    , m_fallbackTitle(fallbackTitle)
    , m_itemIcon(itemIcon)
    , m_actions(actions)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setProperty("peekpassDetailWindow", true);
    setProperty("peekpassItemId", m_itemId);
    setWindowTitle(QCoreApplication::translate("QuickWindow", "Details"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    resize(560, 660);
    setMinimumSize(460, 420);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 14, 18, 16);
    root->setSpacing(12);

    auto* headerRow = new QHBoxLayout;
    headerRow->setContentsMargins(0, 0, 0, 0);
    m_windowTitleLabel = new QLabel(QCoreApplication::translate("QuickWindow", "Details"), this);
    m_windowTitleLabel->setTextFormat(Qt::PlainText);
    m_windowTitleLabel->setObjectName("detailWindowTitle");
    m_windowTitleLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    headerRow->addWidget(m_windowTitleLabel);
    headerRow->addStretch(1);

    m_closeIconButton = new QPushButton(QStringLiteral("\u00D7"), this);
    m_closeIconButton->setObjectName("detailCloseIconButton");
    m_closeIconButton->setToolTip(QCoreApplication::translate("QuickWindow", "Close (Esc)"));
    connect(m_closeIconButton, &QPushButton::clicked, this, &QDialog::close);
    headerRow->addWidget(m_closeIconButton);
    root->addLayout(headerRow);

    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content = new QWidget(scrollArea);
    m_contentLayout = new QVBoxLayout(content);
    m_contentLayout->setContentsMargins(0, 0, 4, 0);
    m_contentLayout->setSpacing(12);
    scrollArea->setWidget(content);
    root->addWidget(scrollArea, 1);

    m_loadingLabel = new QLabel(QCoreApplication::translate("QuickWindow", "Loading item details..."), content);
    m_loadingLabel->setObjectName("detailLoading");
    m_loadingBar = new QProgressBar(content);
    m_loadingBar->setRange(0, 0);
    m_loadingBar->setTextVisible(false);
    m_loadingBar->setFixedHeight(3);
    m_contentLayout->addWidget(m_loadingLabel);
    m_contentLayout->addWidget(m_loadingBar);
    m_contentLayout->addStretch(1);

    auto* footerRow = new QHBoxLayout;
    footerRow->addStretch(1);
    m_closeButton = new QPushButton(QCoreApplication::translate("QuickWindow", "Close"), this);
    m_closeButton->setObjectName("detailCloseButton");
    connect(m_closeButton, &QPushButton::clicked, this, &QDialog::close);
    footerRow->addWidget(m_closeButton);
    root->addLayout(footerRow);

    auto* escapeShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(escapeShortcut, &QShortcut::activated, this, &QDialog::close);

    m_totpTimer.setInterval(1000);
    connect(&m_totpTimer, &QTimer::timeout, this, [this] {
        updateLiveTotpRows();
    });

    applyThemeStyle();
}

ItemDetailDialog::~ItemDetailDialog()
{
    m_totpTimer.stop();
    for (QString& secret : m_rowSecrets)
        scrubSecretString(secret);
    m_rowSecrets.clear();
    for (LiveTotpBinding& binding : m_liveTotpBindings)
        scrubSecretString(binding.secretOrUri);
    m_liveTotpBindings.clear();
    m_details.scrub();
}

QString ItemDetailDialog::itemId() const
{
    return m_itemId;
}

void ItemDetailDialog::setDetails(const VaultItem& details)
{
    m_details.scrub();
    m_details = details;
    m_hasDetails = true;
    m_errorMessage.clear();
    rebuildContent();
}

void ItemDetailDialog::setError(const QString& errorMessage)
{
    m_details.scrub();
    m_hasDetails = false;
    m_errorMessage = errorMessage;
    rebuildContent();
}

void ItemDetailDialog::applyThemeStyle()
{
    const QString titleText = QCoreApplication::translate("QuickWindow", "Details");
    setWindowTitle(titleText);
    if (m_windowTitleLabel)
        m_windowTitleLabel->setText(titleText);
    if (m_closeIconButton)
        m_closeIconButton->setToolTip(QCoreApplication::translate("QuickWindow", "Close (Esc)"));
    if (m_closeButton)
        m_closeButton->setText(QCoreApplication::translate("QuickWindow", "Close"));
    if (m_loadingLabel && !m_hasDetails && m_errorMessage.isEmpty())
        m_loadingLabel->setText(QCoreApplication::translate("QuickWindow", "Loading item details..."));

    setStyleSheet(detailDialogStyleSheet());
    updateWindowMask();
    if (m_hasDetails || !m_errorMessage.isEmpty())
        rebuildContent();
}

void ItemDetailDialog::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }

    QDialog::mousePressEvent(event);
}

void ItemDetailDialog::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging && event->buttons().testFlag(Qt::LeftButton)) {
        move(event->globalPosition().toPoint() - m_dragOffset);
        event->accept();
        return;
    }

    QDialog::mouseMoveEvent(event);
}

void ItemDetailDialog::mouseReleaseEvent(QMouseEvent* event)
{
    m_dragging = false;
    QDialog::mouseReleaseEvent(event);
}

void ItemDetailDialog::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    updateWindowMask();
}

void ItemDetailDialog::updateWindowMask()
{
    if (!AppSettings::roundedCorners()) {
        clearMask();
        return;
    }

    QPainterPath path;
    path.addRoundedRect(rect(), 12, 12);
    setMask(QRegion(path.toFillPolygon().toPolygon()));
}

void ItemDetailDialog::rebuildContent()
{
    m_totpTimer.stop();
    for (QString& secret : m_rowSecrets)
        scrubSecretString(secret);
    m_rowSecrets.clear();
    for (LiveTotpBinding& binding : m_liveTotpBindings)
        scrubSecretString(binding.secretOrUri);
    m_liveTotpBindings.clear();
    m_loadingLabel = nullptr;
    m_loadingBar = nullptr;

    while (QLayoutItem* item = m_contentLayout->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }

    if (!m_errorMessage.isEmpty()) {
        auto* errorLabel = new QLabel(m_errorMessage, this);
        errorLabel->setTextFormat(Qt::PlainText);
        errorLabel->setObjectName("detailLoading");
        errorLabel->setWordWrap(true);
        m_contentLayout->addWidget(errorLabel);
        m_contentLayout->addStretch(1);
        return;
    }

    if (!m_hasDetails)
        return;

    const auto makeCard = [this](const QString& title, QWidget* headerRightWidget = nullptr) {
        auto* card = new QWidget(this);
        card->setObjectName("detailCard");
        auto* cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(16, 14, 16, 14);
        cardLayout->setSpacing(10);
        if (!title.isEmpty() || headerRightWidget) {
            auto* headerLayout = new QHBoxLayout;
            headerLayout->setContentsMargins(0, 0, 0, 0);
            headerLayout->setSpacing(8);
            if (!title.isEmpty()) {
                auto* titleLabel = new QLabel(title, card);
                titleLabel->setTextFormat(Qt::PlainText);
                titleLabel->setObjectName("detailSectionTitle");
                headerLayout->addWidget(titleLabel);
            }
            headerLayout->addStretch(1);
            if (headerRightWidget) {
                headerRightWidget->setParent(card);
                headerLayout->addWidget(headerRightWidget);
            }
            cardLayout->addLayout(headerLayout);
        }
        m_contentLayout->addWidget(card);
        return cardLayout;
    };

    const auto addFieldRow = [this](QGridLayout* form, int row, const ItemDetailModel::DetailRow& detail) {
        auto* labelWidget = new QLabel(detail.label, this);
        labelWidget->setTextFormat(Qt::PlainText);
        labelWidget->setObjectName("detailLabel");

        const QString maskedText = detail.sensitive ? detail.maskedValue : detail.displayValue;

        auto* valueWidget = new QLabel(maskedText, this);
        valueWidget->setTextFormat(Qt::PlainText);
        valueWidget->setObjectName("detailValue");
        valueWidget->setWordWrap(true);
        valueWidget->setMinimumWidth(0);
        valueWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        valueWidget->setTextInteractionFlags(Qt::TextSelectableByMouse);
        if (!detail.sensitive && detail.displayValue != detail.rawValue)
            valueWidget->setToolTip(detail.rawValue);

        auto* actionsLayout = new QHBoxLayout;
        actionsLayout->setContentsMargins(0, 0, 0, 0);
        actionsLayout->setSpacing(6);
        actionsLayout->addStretch(1);

        qsizetype secretIndex = -1;
        if ((detail.sensitive && !detail.rawValue.isEmpty())
            || detail.copyAction == ItemDetailModel::CopyAction::CopyValue) {
            QString ownedValue = detail.rawValue;
            ownedValue.detach();
            secretIndex = m_rowSecrets.size();
            m_rowSecrets.push_back(std::move(ownedValue));
        }

        if (detail.sensitive && secretIndex >= 0) {
            auto* toggleButton = new QPushButton(QCoreApplication::translate("QuickWindow", "Show"), this);
            toggleButton->setObjectName("detailSecondaryButton");
            connect(toggleButton, &QPushButton::clicked, valueWidget,
                [this, valueWidget, toggleButton, secretIndex, maskedText] {
                    if (secretIndex < 0 || secretIndex >= m_rowSecrets.size())
                        return;
                    const bool currentlyRevealed = toggleButton->property("peekpassRevealed").toBool();
                    const bool nextRevealed = !currentlyRevealed;
                    toggleButton->setProperty("peekpassRevealed", nextRevealed);
                    toggleButton->setText(nextRevealed ? QCoreApplication::translate("QuickWindow", "Hide") : QCoreApplication::translate("QuickWindow", "Show"));
                    valueWidget->setObjectName(nextRevealed ? "detailMonoValue" : "detailValue");
                    const QString& plainValue = m_rowSecrets.at(secretIndex);
                    valueWidget->setText(nextRevealed ? plainValue : maskedText);
                    valueWidget->setToolTip(nextRevealed ? plainValue : QString());
                    valueWidget->style()->unpolish(valueWidget);
                    valueWidget->style()->polish(valueWidget);
                });
            actionsLayout->addWidget(toggleButton);
        }

        if (detail.copyAction == ItemDetailModel::CopyAction::CopyValue && secretIndex >= 0) {
            const QString copyLabel = QCoreApplication::translate("QuickWindow", "Copy");
            const bool copySensitive = detail.copySensitive;
            auto* copyButton = new QPushButton(copyLabel, this);
            connect(copyButton, &QPushButton::clicked, copyButton, [this, copyButton, secretIndex, copySensitive] {
                if (secretIndex < 0 || secretIndex >= m_rowSecrets.size())
                    return;
                requestCopy(copyButton, {m_itemId, ItemAction::Field::RawText, m_rowSecrets.at(secretIndex), copySensitive, false});
            });
            actionsLayout->addWidget(copyButton);
        }

        form->addWidget(labelWidget, row, 0, Qt::AlignVCenter);
        form->addWidget(valueWidget, row, 1, Qt::AlignVCenter);
        if (actionsLayout->count() > 1)
            form->addLayout(actionsLayout, row, 2, Qt::AlignRight | Qt::AlignVCenter);
        else
            delete actionsLayout;
    };

    const auto addLiveTotpRow = [this](QGridLayout* form, int row, const ItemDetailModel::DetailRow& detail) {
        auto* labelWidget = new QLabel(detail.label, this);
        labelWidget->setTextFormat(Qt::PlainText);
        labelWidget->setObjectName("detailLabel");

        auto* valueRow = new QHBoxLayout;
        valueRow->setContentsMargins(0, 0, 0, 0);
        valueRow->setSpacing(8);

        auto* codeLabel = new QLabel(this);
        codeLabel->setObjectName("detailTotpCode");
        codeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

        auto* timerLabel = new QLabel(this);
        timerLabel->setObjectName("detailTotpTimer");
        timerLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

        valueRow->addWidget(codeLabel);
        valueRow->addWidget(timerLabel);
        valueRow->addStretch(1);

        const QString copyLabel = QCoreApplication::translate("QuickWindow", "Copy code");
        QString totpSecretOrUri = detail.rawValue;
        totpSecretOrUri.detach();
        const bool useItemFallback = detail.totpUseItemFallback;
        const qsizetype bindingIndex = m_liveTotpBindings.size();
        m_liveTotpBindings.push_back({std::move(totpSecretOrUri), useItemFallback, codeLabel, timerLabel});

        auto* copyButton = new QPushButton(copyLabel, this);
        connect(copyButton, &QPushButton::clicked, copyButton,
            [this, copyButton, bindingIndex, useItemFallback] {
                if (bindingIndex < 0 || bindingIndex >= m_liveTotpBindings.size())
                    return;
                requestCopy(copyButton, {m_itemId, ItemAction::Field::Totp, m_liveTotpBindings.at(bindingIndex).secretOrUri, true, useItemFallback});
            });

        form->addWidget(labelWidget, row, 0, Qt::AlignVCenter);
        form->addLayout(valueRow, row, 1, Qt::AlignVCenter);
        form->addWidget(copyButton, row, 2, Qt::AlignRight | Qt::AlignVCenter);
    };

    const auto addWebsiteRow = [this](QGridLayout* form, int row, const ItemDetailModel::DetailRow& detail) {
        const QString trimmed = detail.rawValue;

        auto* labelWidget = new QLabel(detail.label, this);
        labelWidget->setTextFormat(Qt::PlainText);
        labelWidget->setObjectName("detailLabel");

        auto* valueWidget = new QLabel(linkedSingleWebsiteMarkup(trimmed), this);
        valueWidget->setObjectName("detailValue");
        valueWidget->setTextFormat(Qt::RichText);
        valueWidget->setWordWrap(true);
        valueWidget->setMinimumWidth(0);
        valueWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        valueWidget->setTextInteractionFlags(Qt::TextBrowserInteraction | Qt::TextSelectableByMouse);
        valueWidget->setOpenExternalLinks(false);
        if (trimmed.size() > 38)
            valueWidget->setToolTip(trimmed);
        connect(valueWidget, &QLabel::linkActivated, valueWidget, [](const QString& link) {
            QDesktopServices::openUrl(QUrl(link));
        });

        auto* actionsLayout = new QHBoxLayout;
        actionsLayout->setContentsMargins(0, 0, 0, 0);
        actionsLayout->setSpacing(6);
        actionsLayout->addStretch(1);

        const QUrl webUrl = detail.openUrl;
        if (webUrl.isValid()) {
            auto* openButton = new QPushButton(QCoreApplication::translate("QuickWindow", "Open"), this);
            openButton->setObjectName("detailSecondaryButton");
            connect(openButton, &QPushButton::clicked, openButton, [webUrl] {
                QDesktopServices::openUrl(webUrl);
            });
            actionsLayout->addWidget(openButton);
        }

        const QString copyLabel = QCoreApplication::translate("QuickWindow", "Copy");
        auto* copyButton = new QPushButton(copyLabel, this);
        connect(copyButton, &QPushButton::clicked, copyButton, [this, copyButton, trimmed] {
            requestCopy(copyButton, {m_itemId, ItemAction::Field::RawText, trimmed, false, false});
        });
        actionsLayout->addWidget(copyButton);

        form->addWidget(labelWidget, row, 0, Qt::AlignVCenter);
        form->addWidget(valueWidget, row, 1, Qt::AlignVCenter);
        form->addLayout(actionsLayout, row, 2, Qt::AlignRight | Qt::AlignVCenter);
    };

    ItemDetailModel::DetailPresentation presentation = ItemDetailModel::build(m_details, m_fallbackTitle);

    // Header card
    {
        QVBoxLayout* titleCard = makeCard({});
        auto* headerRowLayout = new QHBoxLayout;
        headerRowLayout->setContentsMargins(0, 0, 0, 0);
        headerRowLayout->setSpacing(10);

        if (!m_itemIcon.isNull()) {
            auto* iconLabel = new QLabel(this);
            iconLabel->setPixmap(m_itemIcon.pixmap(28, 28));
            iconLabel->setFixedSize(28, 28);
            headerRowLayout->addWidget(iconLabel, 0, Qt::AlignVCenter);
        }

        auto* titleLabel = new QLabel(presentation.title, this);
        titleLabel->setTextFormat(Qt::PlainText);
        titleLabel->setObjectName("detailHeader");
        titleLabel->setWordWrap(true);
        titleLabel->setMinimumWidth(0);
        titleLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        titleLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        headerRowLayout->addWidget(titleLabel, 1, Qt::AlignVCenter);

        auto* badgeLabel = new QLabel(presentation.badge, this);
        badgeLabel->setTextFormat(Qt::PlainText);
        badgeLabel->setObjectName("detailBadge");
        badgeLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        headerRowLayout->addWidget(badgeLabel, 0, Qt::AlignRight | Qt::AlignVCenter);

        titleCard->addLayout(headerRowLayout);
    }

    for (const ItemDetailModel::DetailSection& section : presentation.sections) {
        if (section.kind == ItemDetailModel::SectionKind::Notes) {
            const QString copyLabel = QCoreApplication::translate("QuickWindow", "Copy");
            auto* copyNotesButton = new QPushButton(copyLabel, this);
            const QString notesText = section.notesText;
            const bool sensitiveNote = section.notesSensitive;
            connect(copyNotesButton, &QPushButton::clicked, copyNotesButton,
                [this, copyNotesButton, notesText, sensitiveNote] {
                    requestCopy(copyNotesButton, {m_itemId, ItemAction::Field::RawText, notesText, sensitiveNote, false});
                });

            QVBoxLayout* notesLayout = makeCard(section.title, copyNotesButton);
            auto* notesEdit = new QPlainTextEdit(section.notesText, this);
            notesEdit->setReadOnly(true);
            notesEdit->setMinimumHeight(section.secureNote ? 160 : 88);
            notesLayout->addWidget(notesEdit);
            continue;
        }

        QVBoxLayout* cardLayout = makeCard(section.title);
        QGridLayout* form = makeDetailForm();
        int row = 0;
        for (const ItemDetailModel::DetailRow& detail : section.rows) {
            switch (detail.kind) {
            case ItemDetailModel::RowKind::LiveTotp:
                addLiveTotpRow(form, row, detail);
                break;
            case ItemDetailModel::RowKind::Website:
                addWebsiteRow(form, row, detail);
                break;
            case ItemDetailModel::RowKind::Field:
                addFieldRow(form, row, detail);
                break;
            }
            ++row;
        }
        cardLayout->addLayout(form);
    }
    presentation.scrub();

    m_contentLayout->addStretch(1);

    if (!m_liveTotpBindings.isEmpty()) {
        updateLiveTotpRows();
        m_totpTimer.start();
    }
}

void ItemDetailDialog::requestCopy(QPushButton* button, ItemAction::Request request)
{
    if (!m_actions)
        return;
    const QString label = button->text();
    button->setEnabled(false);
    m_actions->execute(std::move(request), [button = QPointer<QPushButton>(button), label](const ItemAction::Result& result) {
        if (!button)
            return;
        if (result.outcome != ItemAction::Outcome::Succeeded) {
            button->setToolTip(result.error);
            button->setEnabled(true);
            return;
        }
        button->setToolTip({});
        button->setText(QCoreApplication::translate("QuickWindow", "Copied"));
        QTimer::singleShot(1200, button, [button, label] {
            button->setText(label);
            button->setEnabled(true);
        });
    });
}

void ItemDetailDialog::updateLiveTotpRows()
{
    for (const LiveTotpBinding& binding : m_liveTotpBindings) {
        if (!binding.codeLabel || !binding.timerLabel)
            continue;

        QString errorMessage;
        const TotpCodeInfo info = TotpGenerator::generateTotpInfo(binding.secretOrUri, &errorMessage);
        if (info.code.isEmpty()) {
            binding.codeLabel->setText(QStringLiteral("------"));
            binding.timerLabel->setVisible(false);
            continue;
        }

        binding.codeLabel->setText(TotpGenerator::formatTotpCode(info.code));
        binding.timerLabel->setVisible(true);
        binding.timerLabel->setText(QStringLiteral("%1s").arg(info.remainingSeconds));
        const char* desiredObjectName = info.remainingSeconds <= 5
            ? "detailTotpTimerWarning"
            : "detailTotpTimer";
        if (binding.timerLabel->objectName() != QLatin1String(desiredObjectName)) {
            binding.timerLabel->setObjectName(QString::fromLatin1(desiredObjectName));
            binding.timerLabel->style()->unpolish(binding.timerLabel);
            binding.timerLabel->style()->polish(binding.timerLabel);
        }
    }
}
