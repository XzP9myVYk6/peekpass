#pragma once

#include "VaultSession.h"
#include "SecureClipboard.h"

class ItemAction : public QObject
{
public:
    enum class Field { Password, Username, Totp, DetailItem, RawText };
    enum class Outcome { Succeeded, Failed, RequiresAuth };

    struct Request {
        QString itemId;
        Field field;
        QString value;
        bool sensitive = true;
        bool allowTotpFallback = true;
    };

    struct Result {
        Outcome outcome = Outcome::Failed;
        QString error;
        VaultItem item;
        bool sensitive = false;
    };

    using Completion = std::function<void(const Result&)>;

    explicit ItemAction(VaultSession& session, int expiryMs = 30000);
    void execute(Request request, Completion completion);
    void wipeClipboard();
    static bool hasPrimaryValue(const VaultItem& item);

private:
    void resolve(Request request, Completion completion);

    VaultSession& m_session;
    SecureClipboard m_clipboard;
};
