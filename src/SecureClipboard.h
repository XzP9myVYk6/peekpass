#pragma once

#include <QPointer>
#include <QTimer>

class QMimeData;

class SecureClipboard : public QObject
{
public:
    explicit SecureClipboard(int expiryMs = 30000);
    ~SecureClipboard() override;

    bool write(const QString& text, bool sensitive);
    void wipe();

private:
    bool ownsWrittenContent() const;

    QTimer m_expiry;
    QPointer<QMimeData> m_data;
    QByteArray m_token;
    QByteArray m_hash;
};
