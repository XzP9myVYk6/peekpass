#include "SecureClipboard.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QMimeData>
#include <QUuid>

namespace {
const auto OwnerMime = QStringLiteral("application/x-peekpass-clipboard-owner");
}

SecureClipboard::SecureClipboard(int expiryMs)
{
    m_expiry.setSingleShot(true);
    m_expiry.setInterval(expiryMs);
    connect(&m_expiry, &QTimer::timeout, this, &SecureClipboard::wipe);
}

SecureClipboard::~SecureClipboard()
{
    wipe();
}

bool SecureClipboard::write(const QString& text, bool sensitive)
{
    auto* clipboard = QGuiApplication::clipboard();
    if (!clipboard || text.isEmpty())
        return false;

    m_expiry.stop();
    m_token = QUuid::createUuid().toRfc4122();
    m_hash = QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256);
    auto* data = new QMimeData;
    m_data = data;
    data->setText(text);
    data->setData(OwnerMime, m_token);
    if (sensitive) {
        const QByteArray zero(sizeof(quint32), '\0');
        data->setData(QStringLiteral("application/x-qt-windows-mime;value=\"ExcludeClipboardContentFromMonitorProcessing\""), zero);
        data->setData(QStringLiteral("application/x-qt-windows-mime;value=\"CanIncludeInClipboardHistory\""), zero);
        data->setData(QStringLiteral("application/x-qt-windows-mime;value=\"CanUploadToCloudClipboard\""), zero);
        data->setData(QStringLiteral("x-kde-passwordManagerHint"), QByteArrayLiteral("secret"));
    }

    clipboard->setMimeData(data);
    if (!ownsWrittenContent())
        return false;
    if (sensitive)
        m_expiry.start();
    return true;
}

bool SecureClipboard::ownsWrittenContent() const
{
    const auto* clipboard = QGuiApplication::clipboard();
    const QMimeData* data = clipboard ? clipboard->mimeData() : nullptr;
    return m_data && data == m_data && data->data(OwnerMime) == m_token
        && QCryptographicHash::hash(data->text().toUtf8(), QCryptographicHash::Sha256) == m_hash;
}

void SecureClipboard::wipe()
{
    m_expiry.stop();
    const bool owns = ownsWrittenContent();
    m_data.clear();
    m_token.clear();
    m_hash.clear();
    if (owns)
        QGuiApplication::clipboard()->clear();
}
