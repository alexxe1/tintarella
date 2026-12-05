#include "I18n.h"
#include "MainWindow.h"

#include <QApplication>
#include <QIcon>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    // Se mira la paleta del sistema ANTES de imponer la nuestra, para saber si
    // el modo "Sistema" tiene que ser claro u oscuro.
    const bool systemDark = QApplication::palette().color(QPalette::Window).lightness() < 128;
    QApplication::setOrganizationName(QStringLiteral("Tintarella"));
    QApplication::setApplicationName(QStringLiteral("Tintarella"));
    QApplication::setDesktopFileName(QStringLiteral("tintarella"));   // enlaza la ventana con el .desktop (ícono en el dock)
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/app.svg")));
    QApplication::setStyle(QStringLiteral("Fusion"));   // respeta bien las paletas propias

    // Idioma: inglés por defecto. También se carga la traducción de Qt (botones
    // estándar de los diálogos), si está instalada en el sistema.
    const QString language = QSettings().value(QStringLiteral("language"), QStringLiteral("en")).toString();
    i18n::setLanguage(language);
    QTranslator qtTranslator;
    if (language != QStringLiteral("en")
        && qtTranslator.load(QLocale(language), QStringLiteral("qtbase"), QStringLiteral("_"),
                             QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QApplication::installTranslator(&qtTranslator);

    MainWindow window(systemDark);
    window.show();
    return QApplication::exec();
}
