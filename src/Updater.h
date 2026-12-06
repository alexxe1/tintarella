#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>

class QFile;
class QNetworkReply;

// Looks for a newer release on GitHub, downloads the package for this platform and
// replaces the running app with it:
//   Linux   - the AppImage overwrites itself (only when run as an AppImage),
//   Windows - a PowerShell script unpacks the zip over the install folder,
//   macOS   - a shell script copies the .app out of the dmg.
// Where the app can't replace itself (a distro package, a read-only folder) the
// caller falls back to opening the release page.
class Updater : public QObject {
    Q_OBJECT
public:
    struct Release {
        QString version;   // "1.0.1"
        QString notes;     // release notes (markdown)
        QUrl pageUrl;      // release page
        QUrl assetUrl;     // package for this platform (empty if the release has none)
        qint64 assetSize = 0;
        QString sha256;    // hex; empty if GitHub does not provide it
    };

    explicit Updater(QObject* parent = nullptr);

    static QString currentVersion();
    static bool isNewer(const QString& candidate, const QString& current);

    bool canReplaceItself() const;   // false: only the release page can be offered

    void check();                    // emits checked() or checkFailed()
    void download(const Release& release);   // emits progress() and then downloaded() or failed()
    void cancel();
    void applyAndQuit();             // call once downloaded(), after the window has closed

signals:
    void checked(bool newer, const Updater::Release& release);
    void checkFailed(const QString& reason);
    void progress(qint64 done, qint64 total);
    void downloaded();
    void failed(const QString& reason);

private:
    QUrl latestReleaseUrl() const;
    QString packageSuffix() const;   // which asset belongs to this platform
    bool prepareTarget(QString* error);

    QNetworkAccessManager m_net;
    QNetworkReply* m_reply = nullptr;
    QFile* m_file = nullptr;
    QString m_packagePath;   // where the package is being saved
    Release m_release;
};
