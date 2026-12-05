#pragma once

#include <QString>

// Languages: the source text is English. Each language is a JSON file in resources/i18n/
// with { "English text": "translation" } pairs. A missing translation falls back to English.
namespace i18n {

void setLanguage(const QString& code);   // "en" or "es"
QString language();

// Returns the translation of `english` in the current language.
// Usage: T("Save"), or T("Layer %1").arg(n) for text with numbers.
QString T(const char* english);

} // namespace i18n
