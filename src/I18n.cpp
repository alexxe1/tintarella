#include "I18n.h"

#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>

namespace i18n {

namespace {
QString g_language = QStringLiteral("en");
QHash<QString, QString> g_table;
}

void setLanguage(const QString& code) {
    g_language = code;
    g_table.clear();
    if (code == QStringLiteral("en"))
        return;   // English is the source text: there is no table

    QFile file(QStringLiteral(":/i18n/%1.json").arg(code));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = root.begin(); it != root.end(); ++it)
        g_table.insert(it.key(), it.value().toString());
}

QString language() {
    return g_language;
}

QString T(const char* english) {
    const QString source = QString::fromUtf8(english);
    const auto it = g_table.constFind(source);
    return it == g_table.constEnd() ? source : it.value();
}

} // namespace i18n
