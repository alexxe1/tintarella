#include "Updater.h"

#include "I18n.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>

#ifdef Q_OS_UNIX
#include <cstdio>   // rename()
#endif

using i18n::T;

namespace {

const char* const kReleaseApi = "https://api.github.com/repos/alexxe1/tintarella/releases/latest";

// "v1.2.3" -> {1, 2, 3}. Anything that is not a number is ignored.
QList<int> versionParts(const QString& text) {
    QList<int> parts;
    for (const QString& piece : text.trimmed().remove(QLatin1Char('v')).split(QLatin1Char('.')))
        parts << piece.toInt();
    return parts;
}

QNetworkRequest makeRequest(const QUrl& url) {
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "Tintarella-updater");
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return request;
}

} // namespace

Updater::Updater(QObject* parent) : QObject(parent) {}

QString Updater::currentVersion() { return QCoreApplication::applicationVersion(); }

bool Updater::isNewer(const QString& candidate, const QString& current) {
    QList<int> a = versionParts(candidate), b = versionParts(current);
    const qsizetype n = std::max(a.size(), b.size());
    a.resize(n, 0);
    b.resize(n, 0);
    return a > b;
}

// For tests, TINTARELLA_UPDATE_URL points to another place (even a file:// URL).
QUrl Updater::latestReleaseUrl() const {
    const QByteArray custom = qgetenv("TINTARELLA_UPDATE_URL");
    return custom.isEmpty() ? QUrl(QString::fromLatin1(kReleaseApi)) : QUrl(QString::fromUtf8(custom));
}

QString Updater::packageSuffix() const {
#if defined(Q_OS_WIN)
    return QStringLiteral(".zip");
#elif defined(Q_OS_MACOS)
    return QStringLiteral(".dmg");
#else
    return QStringLiteral(".AppImage");
#endif
}

bool Updater::canReplaceItself() const {
#if defined(Q_OS_WIN)
    return QFileInfo(QCoreApplication::applicationDirPath()).isWritable();
#elif defined(Q_OS_MACOS)
    // .../tintarella.app/Contents/MacOS -> the folder that holds the .app
    QDir dir(QCoreApplication::applicationDirPath());
    return dir.cdUp() && dir.cdUp() && dir.cdUp() && QFileInfo(dir.absolutePath()).isWritable();
#else
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    return !appImage.isEmpty() && QFileInfo(QFileInfo(appImage).absolutePath()).isWritable();
#endif
}

// ---------------------------------------------------------------- check

void Updater::check() {
    QNetworkReply* reply = m_net.get(makeRequest(latestReleaseUrl()));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        // A file:// URL has no HTTP status, so only network-level errors count.
        if (reply->error() != QNetworkReply::NoError) {
            emit checkFailed(reply->errorString());
            return;
        }
        const QJsonObject json = QJsonDocument::fromJson(reply->readAll()).object();
        Release release;
        release.version = json.value(QStringLiteral("tag_name")).toString();
        release.version.remove(QLatin1Char('v'));
        release.notes = json.value(QStringLiteral("body")).toString();
        release.pageUrl = QUrl(json.value(QStringLiteral("html_url")).toString());
        if (release.version.isEmpty()) {
            emit checkFailed(T("Unexpected answer from the server."));
            return;
        }
        for (const QJsonValue& value : json.value(QStringLiteral("assets")).toArray()) {
            const QJsonObject asset = value.toObject();
            if (!asset.value(QStringLiteral("name")).toString().endsWith(packageSuffix()))
                continue;
            release.assetUrl = QUrl(asset.value(QStringLiteral("browser_download_url")).toString());
            release.assetSize = qint64(asset.value(QStringLiteral("size")).toDouble());
            const QString digest = asset.value(QStringLiteral("digest")).toString();   // "sha256:..."
            if (digest.startsWith(QStringLiteral("sha256:")))
                release.sha256 = digest.mid(7).toLower();
            break;
        }
        emit checked(isNewer(release.version, currentVersion()), release);
    });
}

// ---------------------------------------------------------------- download

// Where the package goes. On Linux it sits next to the AppImage so the final rename stays
// on the same filesystem (and is atomic); elsewhere a temporary folder is enough.
bool Updater::prepareTarget(QString* error) {
    const QString name = QFileInfo(m_release.assetUrl.path()).fileName();
#ifdef Q_OS_LINUX
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty()) {
        m_packagePath = appImage + QStringLiteral(".update");
        return true;
    }
#endif
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (dir.isEmpty()) {
        *error = T("There is no temporary folder to download to.");
        return false;
    }
    m_packagePath = QDir(dir).filePath(QStringLiteral("tintarella-update-") + name);
    return true;
}

void Updater::download(const Release& release) {
    m_release = release;
    QString error;
    if (release.assetUrl.isEmpty() || !prepareTarget(&error)) {
        emit failed(error.isEmpty() ? T("This release has no package for your system.") : error);
        return;
    }
    m_file = new QFile(m_packagePath, this);
    if (!m_file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit failed(T("Could not write %1").arg(m_packagePath));
        m_file->deleteLater();
        m_file = nullptr;
        return;
    }
    auto* hash = new QCryptographicHash(QCryptographicHash::Sha256);
    QNetworkRequest request = makeRequest(release.assetUrl);
    request.setRawHeader("Accept", "application/octet-stream");
    m_reply = m_net.get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, [this, hash] {
        const QByteArray chunk = m_reply->readAll();
        hash->addData(chunk);
        m_file->write(chunk);
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 done, qint64 total) {
        emit progress(done, total > 0 ? total : m_release.assetSize);
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, hash] {
        QNetworkReply* reply = std::exchange(m_reply, nullptr);
        reply->deleteLater();
        const QByteArray digest = hash->result().toHex();
        delete hash;
        const qint64 size = m_file->size();
        m_file->close();
        m_file->deleteLater();
        m_file = nullptr;
        auto fail = [this](const QString& why) {
            QFile::remove(m_packagePath);
            emit failed(why);
        };
        if (reply->error() == QNetworkReply::OperationCanceledError) {
            QFile::remove(m_packagePath);
            return;   // cancelled by the user: nothing to report
        }
        if (reply->error() != QNetworkReply::NoError)
            return fail(reply->errorString());
        if (m_release.assetSize > 0 && size != m_release.assetSize)
            return fail(T("The download is incomplete."));
        if (!m_release.sha256.isEmpty() && QString::fromLatin1(digest) != m_release.sha256)
            return fail(T("The downloaded file is corrupt (the checksum does not match)."));
        emit downloaded();
    });
}

void Updater::cancel() {
    if (m_reply)
        m_reply->abort();
}

// ---------------------------------------------------------------- install

// The running program cannot overwrite itself on Windows and macOS, so a small script waits
// for it to exit, swaps the files and starts the new version.
void Updater::applyAndQuit() {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    const qint64 pid = QCoreApplication::applicationPid();
#endif
#if defined(Q_OS_WIN)
    const QString script = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                               .filePath(QStringLiteral("tintarella-update.ps1"));
    QFile f(script);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        f.write("param($procId, $zip, $dir, $exe)\n"
                "Wait-Process -Id $procId -ErrorAction SilentlyContinue\n"
                "$tmp = Join-Path $env:TEMP 'tintarella-update'\n"
                "Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue\n"
                "Expand-Archive -Path $zip -DestinationPath $tmp -Force\n"
                "Copy-Item -Path (Join-Path $tmp 'Tintarella\\*') -Destination $dir -Recurse -Force\n"
                "Remove-Item $tmp, $zip -Recurse -Force -ErrorAction SilentlyContinue\n"
                "Start-Process $exe\n");
        f.close();
        QProcess::startDetached(QStringLiteral("powershell"),
            {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
             QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"), QStringLiteral("-File"), script,
             QString::number(pid), m_packagePath, QDir::toNativeSeparators(QCoreApplication::applicationDirPath()),
             QDir::toNativeSeparators(QCoreApplication::applicationFilePath())});
    }
#elif defined(Q_OS_MACOS)
    QDir bundleDir(QCoreApplication::applicationDirPath());   // .../tintarella.app/Contents/MacOS
    bundleDir.cdUp();
    bundleDir.cdUp();
    const QString bundle = bundleDir.absolutePath();
    const QString script = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                               .filePath(QStringLiteral("tintarella-update.sh"));
    QFile f(script);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        f.write("#!/bin/sh\n"
                "PID=\"$1\"; DMG=\"$2\"; APP=\"$3\"\n"
                "while kill -0 \"$PID\" 2>/dev/null; do sleep 0.3; done\n"
                "MNT=$(mktemp -d)\n"
                "hdiutil attach -nobrowse -readonly -mountpoint \"$MNT\" \"$DMG\" >/dev/null || exit 1\n"
                "NEW=$(ls -d \"$MNT\"/*.app | head -n 1)\n"
                "if [ -n \"$NEW\" ]; then rm -rf \"$APP\"; ditto \"$NEW\" \"$APP\"; fi\n"
                "hdiutil detach \"$MNT\" >/dev/null\n"
                "rm -f \"$DMG\"\n"
                "open \"$APP\"\n");
        f.close();
        QFile::setPermissions(script, QFile::permissions(script) | QFile::ExeOwner);
        QProcess::startDetached(QStringLiteral("/bin/sh"), {script, QString::number(pid), m_packagePath, bundle});
    }
#else
    // The AppImage replaces itself: the running copy keeps working until it exits.
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    QFile::setPermissions(m_packagePath, QFile::permissions(m_packagePath) | QFile::ExeOwner | QFile::ExeGroup
                                             | QFile::ExeOther);
    if (std::rename(m_packagePath.toLocal8Bit().constData(), appImage.toLocal8Bit().constData()) == 0)
        QProcess::startDetached(appImage, {});
#endif
    QCoreApplication::quit();
}
