#pragma once

#include "DesktopLifecycle.h"

#include <QAbstractNativeEventFilter>
#include <QKeySequence>
#include <QString>

#include <functional>

// Win32 global hotkey adapter: registration plus WM_HOTKEY filtering. What an activation
// does is decided by the handler (DesktopLifecycle).
class WinHotkey : public QAbstractNativeEventFilter, public HotkeyController
{
public:
    WinHotkey() = default;
    ~WinHotkey() override;

    static bool isSupportedHotkey(const QKeySequence& sequence, QString* errorMessage = nullptr);

    void setActivationHandler(std::function<void()> handler);

    bool registerHotkey(const QKeySequence& sequence) override;
    void unregisterHotkey() override;
    QString lastError() const override;

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    std::function<void()> m_activate;
    bool m_registered = false;
    QString m_lastError;
};
