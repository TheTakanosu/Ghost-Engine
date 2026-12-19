#include "resolver.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {

// Each search is a 2-4 s yt-dlp run; four at once fills a new list in a
// minute or so and still leaves the connection to the song playing.
constexpr int kParallel = 4;
// While a video plays, one: a friend of Batin's saw 4K videos stutter as an
// import's covers were looked up (2026-12-19). Not reproduced here, 4K60 with
// four at once dropped nothing; a cover can wait, a video cannot.
constexpr int kParallelWatching = 1;

// After everything else that wants the processor: these are only for covers
// and lengths, and a video may be playing meanwhile.
void inBackground(QProcess *process)
{
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= BELOW_NORMAL_PRIORITY_CLASS;
    });
}

void appendLine(const QString &path, const QString &line)
{
    QFile file(path);
    if (file.open(QIODevice::Append)) {
        QTextStream out(&file);
        out.setEncoding(QStringConverter::Utf8);
        out << line << '\n';
    }
}

} // namespace

CoverResolver::CoverResolver(QObject *parent) : QObject(parent)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(dir);
    m_file = dir + QStringLiteral("/cover-ids.tsv");
    m_durationFile = dir + QStringLiteral("/durations.tsv");
    m_channelFile = dir + QStringLiteral("/channels.tsv");
    m_uploadFile = dir + QStringLiteral("/uploaded.tsv");
    // id <TAB> yyyyMMdd
    QFile uploads(m_uploadFile);
    if (uploads.open(QIODevice::ReadOnly)) {
        QTextStream in(&uploads);
        while (!in.atEnd()) {
            const QStringList parts = in.readLine().split('\t');
            const QDate day = QDate::fromString(parts.value(1), QStringLiteral("yyyyMMdd"));
            if (parts.size() == 2 && day.isValid())
                m_uploads.insert(parts[0], day);
        }
    }

    // query <TAB> id [<TAB> seconds]; an empty id is a search that found nothing.
    QFile file(m_file);
    if (file.open(QIODevice::ReadOnly)) {
        QTextStream in(&file);
        in.setEncoding(QStringConverter::Utf8);
        while (!in.atEnd()) {
            const QStringList parts = in.readLine().split('\t');
            if (parts.size() < 2 || parts[0].isEmpty())
                continue;
            m_known.insert(parts[0]);
            const QString id = parts[1].trimmed();
            if (!id.isEmpty())
                m_ids.insert(parts[0], id);
            if (parts.size() > 2 && parts[2].toInt() > 0)
                m_durations.insert(id, parts[2].toInt());
        }
    }
    // id <TAB> seconds, as mpv reported them.
    QFile durations(m_durationFile);
    if (durations.open(QIODevice::ReadOnly)) {
        QTextStream in(&durations);
        while (!in.atEnd()) {
            const QStringList parts = in.readLine().split('\t');
            if (parts.size() == 2 && parts[1].toInt() > 0)
                m_durations.insert(parts[0], parts[1].toInt());
        }
    }
    // id <TAB> channel name.
    QFile channels(m_channelFile);
    if (channels.open(QIODevice::ReadOnly)) {
        QTextStream in(&channels);
        in.setEncoding(QStringConverter::Utf8);
        while (!in.atEnd()) {
            const QStringList parts = in.readLine().split('\t');
            if (parts.size() == 2 && !parts[1].isEmpty())
                m_channels.insert(parts[0], parts[1]);
        }
    }
}

void CoverResolver::rememberChannel(const QString &id, const QString &channel)
{
    const QString name = channel.trimmed();
    if (id.isEmpty() || name.isEmpty() || name == QStringLiteral("NA") || m_channels.value(id) == name)
        return;
    m_channels.insert(id, name);
    appendLine(m_channelFile, id + '\t' + QString(name).replace('\t', ' '));
}

void CoverResolver::requestUploadDate(const QString &id)
{
    if (id.isEmpty() || m_uploads.contains(id) || m_uploadAsked.contains(id))
        return;
    m_uploadAsked.insert(id);
    m_uploadQueue << id;
    // A moment for the rest of the list to ask too, so they go together.
    if (!m_uploadRunning && m_uploadQueue.size() == 1)
        QTimer::singleShot(400, this, &CoverResolver::startUploads);
}

void CoverResolver::startUploads()
{
    if (m_uploadRunning || m_uploadQueue.isEmpty() || m_ytdlp.isEmpty() || !QFileInfo::exists(m_ytdlp))
        return;
    m_uploadRunning = true;
    const QStringList batch = m_uploadQueue.mid(0, 8);
    m_uploadQueue = m_uploadQueue.mid(batch.size());
    QStringList args{"--no-warnings", "--skip-download", "--no-playlist", "--ignore-no-formats-error",
                     "--ignore-errors", "--print", "%(id)s\t%(upload_date)s"};
    for (const QString &id : batch)
        args << QStringLiteral("https://www.youtube.com/watch?v=") + id;
    auto *process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process] {
        process->deleteLater();
        for (const QString &line : QString::fromUtf8(process->readAllStandardOutput()).split('\n')) {
            const QStringList parts = QString(line).remove('\r').split('\t');
            const QDate day = QDate::fromString(parts.value(1), QStringLiteral("yyyyMMdd"));
            if (parts.size() != 2 || !day.isValid())
                continue;
            m_uploads.insert(parts[0], day);
            appendLine(m_uploadFile, parts[0] + '\t' + parts[1]);
            emit resolved(QString(), parts[0]);
        }
        m_uploadRunning = false;
        startUploads();
    });
    inBackground(process);
    process->start(m_ytdlp, args);
}

void CoverResolver::requestChannel(const QString &id)
{
    if (id.isEmpty() || m_channels.contains(id) || m_lengthAsked.contains(id))
        return;
    m_lengthAsked.insert(id);
    m_queue.enqueue(QStringLiteral("id:") + id);
    startNext();
}

QString CoverResolver::idFor(const QString &query)
{
    if (query.isEmpty())
        return {};
    if (m_known.contains(query))
        return m_ids.value(query);
    m_known.insert(query);
    m_queue.enqueue(query);
    startNext();
    return {};
}

void CoverResolver::rememberDuration(const QString &id, int seconds)
{
    if (id.isEmpty() || seconds <= 0 || m_durations.value(id) == seconds)
        return;
    m_durations.insert(id, seconds);
    appendLine(m_durationFile, id + '\t' + QString::number(seconds));
}

void CoverResolver::requestDuration(const QString &id)
{
    if (id.isEmpty() || m_durations.contains(id) || m_lengthAsked.contains(id))
        return;
    m_lengthAsked.insert(id);
    m_queue.enqueue(QStringLiteral("id:") + id);
    startNext();
}

void CoverResolver::startNext()
{
    if (m_ytdlp.isEmpty() || !QFileInfo::exists(m_ytdlp))
        return;
    const int parallel = watching && watching() ? kParallelWatching : kParallel;
    while (m_running < parallel && !m_queue.isEmpty()) {
        const QString query = m_queue.dequeue();
        auto *process = new QProcess(this);
        // Python's own output encoding, so channel names keep their letters.
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("PYTHONIOENCODING", "utf-8");
        env.insert("PYTHONUTF8", "1");
        process->setProcessEnvironment(env);
        inBackground(process);
        ++m_running;
        connect(process, &QProcess::finished, this, [this, process, query] {
            // id <TAB> seconds <TAB> channel
            static const QRegularExpression line(QStringLiteral(R"(^([A-Za-z0-9_-]{11})\t([^\t]*)(?:\t(.*))?$)"));
            // Several lines for an id search: keep the one that is that video.
            const QString wanted = query.startsWith(QStringLiteral("id:")) ? query.mid(3) : QString();
            QRegularExpressionMatch m;
            for (const QString &out : QString::fromUtf8(process->readAllStandardOutput()).split('\n')) {
                m = line.match(QString(out).remove('\r'));
                if (m.hasMatch() && (wanted.isEmpty() || m.captured(1) == wanted))
                    break;
                m = QRegularExpressionMatch();
            }
            const QString id = m.hasMatch() ? m.captured(1) : QString();
            const int seconds = m.hasMatch() ? int(m.captured(2).toDouble()) : 0;
            rememberChannel(id, m.hasMatch() ? m.captured(3) : QString());
            process->deleteLater();
            --m_running;
            if (query.startsWith(QStringLiteral("id:"))) {
                rememberDuration(id, seconds);
                if (seconds > 0 || !m_channels.value(id).isEmpty())
                    emit resolved(QString(), id);
            } else {
                remember(query, id, seconds);
                if (!id.isEmpty())
                    emit resolved(query, id);
            }
            startNext();
        });
        // A flat search result carries the length too, at no extra cost.
        // A known video's length comes from a flat search for its id: no
        // format selection, so yt-dlp neither extracts the video nor goes
        // looking for ffmpeg (a broken ffmpeg.exe beside it popped up a
        // Windows error box per song).
        if (query.startsWith(QStringLiteral("id:")))
            process->start(m_ytdlp, {"--no-warnings", "--flat-playlist", "--encoding", "utf-8",
                                     "--print", "%(id)s\t%(duration)s\t%(channel)s", "ytsearch3:" + query.mid(3)});
        else
            process->start(m_ytdlp, {"--no-warnings", "--flat-playlist", "--encoding", "utf-8",
                                     "--print", "%(id)s\t%(duration)s\t%(channel)s", "ytsearch1:" + query});
    }
}

void CoverResolver::remember(const QString &query, const QString &id, int seconds)
{
    if (!id.isEmpty())
        m_ids.insert(query, id);
    if (seconds > 0)
        m_durations.insert(id, seconds);
    // A miss is written too (empty id), so it is not searched on every start.
    appendLine(m_file, QString(query).replace('\t', ' ') + '\t' + id +
                           (seconds > 0 ? '\t' + QString::number(seconds) : QString()));
}
