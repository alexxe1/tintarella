#include "MainWindow.h"

#include <QApplication>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    // Se mira la paleta del sistema ANTES de imponer la nuestra, para saber si
    // el modo "Sistema" tiene que ser claro u oscuro.
    const bool systemDark = QApplication::palette().color(QPalette::Window).lightness() < 128;
    QApplication::setOrganizationName(QStringLiteral("Tintarella"));
    QApplication::setApplicationName(QStringLiteral("Tintarella"));
    QApplication::setStyle(QStringLiteral("Fusion"));   // respeta bien las paletas propias

    MainWindow window(systemDark);
    window.show();
    return QApplication::exec();
}
