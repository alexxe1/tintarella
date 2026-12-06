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
    // Read the system palette BEFORE imposing ours, to know whether the "System" theme is light or dark.
    const bool systemDark = QApplication::palette().color(QPalette::Window).lightness() < 128;
    QApplication::setOrganizationName(QStringLiteral("Tintarella"));
    QApplication::setApplicationName(QStringLiteral("Tintarella"));
    QApplication::setApplicationVersion(QStringLiteral(TINTARELLA_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("tintarella"));   // links the window to the .desktop file (dock icon)
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/app.svg")));
    QApplication::setStyle(QStringLiteral("Fusion"));   // Fusion respects custom palettes well

    // Language: English by default. Qt's own translation (standard dialog buttons) is also loaded, if installed.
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
