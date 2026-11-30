#pragma once

#include "ItemAction.h"

#include <QPointer>

#include <QDialog>
#include <QIcon>
#include <QPoint>
#include <QString>
#include <QTimer>
#include <QVector>

class QGridLayout;
class QLabel;
class QMouseEvent;
class QProgressBar;
class QPushButton;
class QResizeEvent;
class QVBoxLayout;

class ItemDetailDialog : public QDialog
{
public:
    ItemDetailDialog(const QString& itemId,
        const QString& fallbackTitle,
        const QIcon& itemIcon,
        ItemAction* actions = nullptr,
        QWidget* parent = nullptr);
    ~ItemDetailDialog() override;

    QString itemId() const;
    void setDetails(const VaultItem& details);
    void setError(const QString& errorMessage);
    void applyThemeStyle();

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct LiveTotpBinding
    {
        QString secretOrUri;
        bool useItemFallback = false;
        QLabel* codeLabel = nullptr;
        QLabel* timerLabel = nullptr;
    };

    void updateWindowMask();
    void rebuildContent();
    void requestCopy(QPushButton* button, ItemAction::Request request);
    void updateLiveTotpRows();

    QString m_itemId;
    QString m_fallbackTitle;
    QIcon m_itemIcon;
    QPointer<ItemAction> m_actions;
    VaultItem m_details;
    bool m_hasDetails = false;
    QString m_errorMessage;

    QVBoxLayout* m_contentLayout = nullptr;
    QLabel* m_windowTitleLabel = nullptr;
    QPushButton* m_closeIconButton = nullptr;
    QPushButton* m_closeButton = nullptr;
    QLabel* m_loadingLabel = nullptr;
    QProgressBar* m_loadingBar = nullptr;
    QVector<QString> m_rowSecrets;
    QVector<LiveTotpBinding> m_liveTotpBindings;
    QTimer m_totpTimer;

    bool m_dragging = false;
    QPoint m_dragOffset;
};
