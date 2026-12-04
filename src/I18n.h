#pragma once

#include <QString>

// Idiomas: el texto base del código está en inglés. Cada idioma es un archivo
// JSON en resources/i18n/ con pares { "texto en inglés": "traducción" }.
// Si falta una traducción se muestra el texto en inglés, así que nada se rompe.
namespace i18n {

void setLanguage(const QString& code);   // "en" o "es"
QString language();

// Devuelve la traducción de `english` en el idioma actual.
// Uso: T("Save"), o T("Layer %1").arg(n) para textos con números.
QString T(const char* english);

} // namespace i18n
