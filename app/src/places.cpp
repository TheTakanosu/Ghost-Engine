#include "places.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace places {

QString byDefault()
{
    return QDir::fromNativeSeparators(qEnvironmentVariable("LOCALAPPDATA")) + QStringLiteral("/Programs/Ghost Engine");
}

namespace {

QString findRoot()
{
    QDir dir(QCoreApplication::applicationDirPath());
    if (dir.dirName().compare(QLatin1String("app"), Qt::CaseInsensitive) == 0 && dir.cdUp() && dir.exists("player"))
        return dir.absolutePath();
    return {};
}

} // namespace

bool settled() { return !findRoot().isEmpty(); }

QString root()
{
    // A build run from its own folder plays with the installed one's player.
    static const QString found = findRoot().isEmpty() ? byDefault() : findRoot();
    return found;
}

QString player() { return root() + QStringLiteral("/player"); }

QString mpv()
{
    const QString exe = player() + QStringLiteral("/mpv.exe");
    return QFileInfo::exists(exe) ? exe : QString();
}

QString conf() { return player() + QStringLiteral("/mpv.conf"); }
QString cookies() { return player() + QStringLiteral("/cookies.txt"); }
QString ytDlp() { return root() + QStringLiteral("/tools/yt-dlp/yt-dlp.exe"); }
QString node() { return root() + QStringLiteral("/tools/node/node.exe"); }
QString update() { return root() + QStringLiteral("/update"); }

void toolsOnPath()
{
    // After what is there: a node of the user's own was used before too.
    if (QFileInfo::exists(node()))
        qputenv("PATH", (qEnvironmentVariable("PATH") + ';' + QDir::toNativeSeparators(QFileInfo(node()).absolutePath())).toLocal8Bit());
}

} // namespace places
