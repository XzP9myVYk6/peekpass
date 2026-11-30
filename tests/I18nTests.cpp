#include "I18n.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTranslator>

#include <cstdio>

namespace
{
int failures = 0;

void check(bool condition, const char* description)
{
    if (!condition) {
        std::fprintf(stderr, "%s\n", description);
        ++failures;
    }
}
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    check(I18n::availableLanguageCodes().mid(0, 2) == QStringList{QStringLiteral("en"), QStringLiteral("ko")},
        "English and Korean should be listed first");
    check(I18n::languageName(QStringLiteral(" EN ")) == QStringLiteral("English"),
        "English should use its native name");
    check(I18n::languageName(QStringLiteral("KO")) == QStringLiteral("\ud55c\uad6d\uc5b4"),
        "Korean should use its native name");
    check(I18n::languageName(QStringLiteral("qzz-xy")) == QStringLiteral("qzz_XY"),
        "Unknown language names should fall back to the normalized code");

    QTranslator translator;
#ifdef PEEKPASS_HAS_TRANSLATIONS
    const auto checkKorean = [&] {
        check(I18n::installTranslator(app, translator, QStringLiteral("ko-KR")),
            "Korean regional locale should load the embedded base catalog");
        check(translator.filePath() == QStringLiteral(":/i18n/peekpass_ko.qm"),
            "Korean should come from the embedded catalog when no external catalog exists");
        check(QCoreApplication::translate("Main", "Open") == QStringLiteral("\uc5f4\uae30"),
            "Korean catalog should translate the Open action");
    };
    checkKorean();
#else
    check(!I18n::installTranslator(app, translator, QStringLiteral("ko")),
        "Korean should gracefully fall back to English when there is no catalog");
#endif

    check(I18n::installTranslator(app, translator, QStringLiteral(" EN ")),
        "English reset should succeed");
    check(QCoreApplication::translate("Main", "Open") == QStringLiteral("Open"),
        "English reset should remove the installed translation");

#ifdef PEEKPASS_HAS_TRANSLATIONS
    checkKorean();
#endif
    check(!I18n::installTranslator(app, translator, QStringLiteral("qzz-xy")),
        "An unavailable locale should return false");
    check(QCoreApplication::translate("Main", "Open") == QStringLiteral("Open"),
        "An unavailable locale should remove the installed translation");

    const QDir root(app.arguments().value(1));
    const QDir src(root.filePath(QStringLiteral("src")));
    const auto sources = src.entryList({QStringLiteral("*.cpp"), QStringLiteral("*.h")}, QDir::Files);
    check(!sources.empty(), "The source directory should contain files");
    check(!src.exists(QStringLiteral("Translation" "Catalog.cpp")), "The old catalog source should be absent");
    for (const auto& source : sources) {
        QFile file(src.filePath(source));
        if (!file.open(QIODevice::ReadOnly)) {
            check(false, qPrintable(QStringLiteral("Could not read %1").arg(source)));
            continue;
        }
        const auto contents = file.readAll();
        check(!contents.contains("ui" "Text(") && !contents.contains("Translation" "Catalog"),
            qPrintable(QStringLiteral("Legacy translation helper or catalog in %1").arg(source)));
    }
    return failures == 0 ? 0 : 1;
}
