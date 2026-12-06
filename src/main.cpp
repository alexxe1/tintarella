#include "I18n.h"
#include "MainWindow.h"

#include <QApplication>
#include <QFileOpenEvent>
#include <QIcon>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

#ifdef Q_OS_WIN
#include <QDir>
#include <shlobj.h>   // SHChangeNotify
#endif

namespace {

// macOS sends a double-clicked .tnt as an event instead of a command-line argument.
class FileOpenFilter : public QObject {
public:
    explicit FileOpenFilter(MainWindow* window) : QObject(window), m_window(window) {}
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::FileOpen) {
            m_window->openPath(static_cast<QFileOpenEvent*>(event)->file());
            return true;
        }
        return QObject::eventFilter(watched, event);
    }
private:
    MainWindow* m_window;
};

#ifdef Q_OS_WIN
// Windows: .tnt files open with this program and show the document icon stored in the .exe
// (only for the current user, so no administrator rights are needed).
void registerFileType() {
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QString command = QStringLiteral("\"%1\" \"%2\"").arg(exe, QStringLiteral("%1"));
    QSettings classes(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes"), QSettings::NativeFormat);
    if (classes.value(QStringLiteral("Tintarella.Document/shell/open/command/.")).toString() == command)
        return;   // already registered for this copy of the program
    classes.setValue(QStringLiteral(".tnt/."), QStringLiteral("Tintarella.Document"));
    classes.setValue(QStringLiteral("Tintarella.Document/."), QStringLiteral("Tintarella notebook"));
    classes.setValue(QStringLiteral("Tintarella.Document/DefaultIcon/."), exe + QStringLiteral(",1"));
    classes.setValue(QStringLiteral("Tintarella.Document/shell/open/command/."), command);
    classes.sync();
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}
#endif

} // namespace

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
    app.installEventFilter(new FileOpenFilter(&window));
    window.show();
#ifdef Q_OS_WIN
    registerFileType();
#endif
    // A file passed on the command line (double click in the file manager).
    const QStringList args = QApplication::arguments();
    if (args.size() > 1)
        window.openPath(args.at(1));
    return QApplication::exec();
}
