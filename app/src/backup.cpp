#include "backup.h"

#include "library.h"
#include "profile.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace backup {
namespace {

constexpr const char *kMarker = "ghost-backup.json";

// The app's own files beside the lists, by name under its data folder.
const QStringList kDataFiles{QStringLiteral("listening.json"), QStringLiteral("interests.json"), QStringLiteral("profile-avatar.png"),
                             QStringLiteral("profile-banner.jpg"), QStringLiteral("profile-picture.png")};
const QStringList kDataFolders{QStringLiteral("playlist-covers"), QStringLiteral("pictures")};

// Settings that belong to this PC, not to the person: the window's place,
// the update checks, and the browser whose cookies are read (a path).
bool machineKey(const QString &key)
{
    return key.startsWith(QLatin1String("window/")) || key.startsWith(QLatin1String("updates/")) ||
           key.contains(QLatin1String("cookie"), Qt::CaseInsensitive);
}

bool copyTree(const QString &from, const QString &to, QString *error)
{
    QDirIterator it(from, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString file = it.next();
        const QString target = to + '/' + QDir(from).relativeFilePath(file);
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile::remove(target);
        if (!QFile::copy(file, target)) {
            if (error)
                *error = QStringLiteral("Couldn't copy %1.").arg(QDir::toNativeSeparators(file));
            return false;
        }
    }
    return true;
}

// Windows' own PowerShell and .NET's ZipFile, which keeps the names' letters
// (UTF-8): tar.exe wrote "İzah Mix.m3u" back as "Izah Mix.m3u", a second list.
bool zip(bool make, const QString &folder, const QString &zipPath, QString *error)
{
    const auto quoted = [](QString path) {
        return QLatin1Char('\'') + QDir::toNativeSeparators(path).replace(QLatin1Char('\''), QStringLiteral("''")) +
               QLatin1Char('\'');
    };
    const QString script =
        QStringLiteral("$ErrorActionPreference = 'Stop'; Add-Type -AssemblyName System.IO.Compression.FileSystem; ") +
        (make ? QStringLiteral("[IO.Compression.ZipFile]::CreateFromDirectory(%1, %2, 'Optimal', $false)")
                    .arg(quoted(folder), quoted(zipPath))
              : QStringLiteral("[IO.Compression.ZipFile]::ExtractToDirectory(%1, %2)").arg(quoted(zipPath), quoted(folder)));
    QProcess p;
    p.start(QStringLiteral("powershell.exe"),
            {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"), script});
    if (!p.waitForFinished(180000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        if (error)
            *error = QStringLiteral("The zip couldn't be %1: %2")
                         .arg(make ? QStringLiteral("made") : QStringLiteral("read"),
                              QString::fromLocal8Bit(p.readAllStandardError()).trimmed().left(300));
        return false;
    }
    return true;
}

// Each setting as Qt writes it (QDataStream), so it comes back the very same
// type: a number stays a number, a point a point, a date a date. JSON lost
// those (a window's corner came back broken).
QJsonObject settingsJson()
{
    QSettings settings;
    QJsonObject out;
    for (const QString &key : settings.allKeys()) {
        if (machineKey(key))
            continue;
        QByteArray bytes;
        QDataStream stream(&bytes, QIODevice::WriteOnly);
        stream.setVersion(QDataStream::Qt_6_0);
        stream << settings.value(key);
        out.insert(key, QString::fromLatin1(bytes.toBase64()));
    }
    return out;
}

QVariant settingValue(const QJsonValue &value)
{
    QByteArray bytes = QByteArray::fromBase64(value.toString().toLatin1());
    QDataStream stream(&bytes, QIODevice::ReadOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    QVariant out;
    stream >> out;
    return stream.status() == QDataStream::Ok ? out : QVariant();
}

} // namespace

QString suggestedPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
        .filePath(QStringLiteral("Ghost Engine backup %1.zip").arg(QDate::currentDate().toString(Qt::ISODate)));
}

bool create(const QString &zipPath, QString *error)
{
    QTemporaryDir stage;
    if (!stage.isValid()) {
        if (error)
            *error = QStringLiteral("No room for a temporary folder.");
        return false;
    }
    const QString root = stage.path();
    if (!copyTree(Library::homeFolder(), root + QStringLiteral("/lists"), error))
        return false;
    const QString data = QFileInfo(dataFile(QStringLiteral("x"))).absolutePath();
    QDir().mkpath(root + QStringLiteral("/data"));
    for (const QString &name : kDataFiles)
        if (QFileInfo::exists(data + '/' + name) && !QFile::copy(data + '/' + name, root + QStringLiteral("/data/") + name)) {
            if (error)
                *error = QStringLiteral("Couldn't copy %1.").arg(name);
            return false;
        }
    for (const QString &folder : kDataFolders)
        if (QFileInfo(data + '/' + folder).isDir() &&
            !copyTree(data + '/' + folder, root + QStringLiteral("/data/") + folder, error))
            return false;
    QFile settings(root + QStringLiteral("/settings.json"));
    if (!settings.open(QIODevice::WriteOnly) ||
        settings.write(QJsonDocument(settingsJson()).toJson()) < 0) {
        if (error)
            *error = QStringLiteral("Couldn't write the settings.");
        return false;
    }
    settings.close();
    QFile marker(root + '/' + QString::fromLatin1(kMarker));
    marker.open(QIODevice::WriteOnly);
    marker.write(QJsonDocument(QJsonObject{{"app", QCoreApplication::applicationVersion()},
                                           {"made", QDateTime::currentDateTime().toString(Qt::ISODate)},
                                           {"format", 2}})
                     .toJson());
    marker.close();

    QDir().mkpath(QFileInfo(zipPath).absolutePath());
    QFile::remove(zipPath);
    return zip(true, root, zipPath, error);
}

bool restore(const QString &zipPath, QString *error, QString *saved)
{
    QTemporaryDir stage;
    if (!stage.isValid()) {
        if (error)
            *error = QStringLiteral("No room for a temporary folder.");
        return false;
    }
    const QString root = stage.path();
    if (!zip(false, root, zipPath, error))
        return false;
    if (!QFileInfo::exists(root + '/' + QString::fromLatin1(kMarker))) {
        if (error)
            *error = QStringLiteral("This zip isn't a Ghost Engine backup.");
        return false;
    }
    // What is here now, kept first: a restore can be undone with it.
    const QString before = QFileInfo(suggestedPath()).absolutePath() +
                           QStringLiteral("/Ghost Engine before restore %1.zip")
                               .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm")));
    if (!create(before, error))
        return false;
    if (saved)
        *saved = before;

    if (QFileInfo(root + QStringLiteral("/lists")).isDir() &&
        !copyTree(root + QStringLiteral("/lists"), Library::homeFolder(), error))
        return false;
    const QString data = QFileInfo(dataFile(QStringLiteral("x"))).absolutePath();
    if (QFileInfo(root + QStringLiteral("/data")).isDir() && !copyTree(root + QStringLiteral("/data"), data, error))
        return false;
    QFile file(root + QStringLiteral("/settings.json"));
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject values = QJsonDocument::fromJson(file.readAll()).object();
        QSettings settings;
        for (auto it = values.begin(); it != values.end(); ++it)
            if (!machineKey(it.key())) {
                const QVariant value = settingValue(it.value());
                if (value.isValid())
                    settings.setValue(it.key(), value);
            }
        settings.sync();
    }
    return true;
}

bool unzip(const QString &zipPath, const QString &folder, QString *error)
{
    return zip(false, folder, zipPath, error);
}

} // namespace backup
