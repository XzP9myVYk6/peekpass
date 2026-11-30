# Translations

Application strings use `QCoreApplication::translate("Context", "English source")`
at their point of use. The shortcut guide uses Qt extraction markers so it can
preview the selected language without switching the whole application. English
source text is shown when a translation is unavailable.

Korean translations live in `translations/peekpass_ko.ts`. With Qt LinguistTools
installed, CMake compiles the catalog with `lrelease`, embeds it at
`:/i18n/peekpass_ko.qm`, and copies it into `translations/` beside the executable.
An external catalog beside the executable or in that directory takes precedence
over the embedded catalog. Non-Windows builds can omit LinguistTools and still
use external catalogs.

To add or update a language:

1. Add its `peekpass_<locale>.ts` to `PEEKPASS_TRANSLATIONS` in `CMakeLists.txt`
   if the catalog is new.
2. Run `lupdate src -locations none -no-obsolete -ts translations/peekpass_<locale>.ts`.
3. Complete the translations in Qt Linguist and build normally.
