#include "mpvclient.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace {

// What the now-playing bar shows. user-data/ghost/source is the video
// songmatch.lua chose, which a search entry's own path does not carry.
const char *const kObserved[] = {
    "media-title", "pause", "time-pos", "duration", "volume",
    "playlist-pos", "playlist-count", "path", "user-data/ghost/source",
    "metadata/by-key/uploader", "metadata/by-key/artist", "chapter-list", "playlist-path", "loop-playlist", "loop-file", "user-data/ghost/audio", "mute", "pid", "playlist", "track-list", "speed", "ytdl-format", "video-params/aspect", "user-data/ghost/video-on", "user-data/ghost/video-panel",
    "user-data/ghost/live",   // livesync.lua: a stream on air
    "current-ao",             // "null" while no sound device could be opened
    "eof-reached",            // a video at its end (keep-open): the Up next card
    "user-data/ghost/skipped",   // sponsorblock.lua: a part skipped (the Undo note)
    "user-data/ghost/gone",      // songmatch.lua: a song no longer on YouTube, skipped
};

} // namespace

MpvClient::MpvClient(QObject *parent) : QObject(parent)
{
    m_retry.setInterval(2000);
    connect(&m_retry, &QTimer::timeout, this, &MpvClient::tryConnect);
    connect(&m_socket, &QLocalSocket::connected, this, &MpvClient::onConnected);
    connect(&m_socket, &QLocalSocket::readyRead, this, &MpvClient::readLines);
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        m_props.clear();
        m_asked.clear();
        emit connectionChanged(false);
        m_retry.start();
    });
    m_retry.start();
    tryConnect();
}

void MpvClient::hurry()
{
    if (connected())
        return;
    m_retry.setInterval(200);
    m_retry.start();
    QTimer::singleShot(15000, this, [this] { m_retry.setInterval(2000); });
}

void MpvClient::tryConnect()
{
    if (m_socket.state() != QLocalSocket::UnconnectedState)
        return;
    m_socket.connectToServer(QString::fromLatin1(kPipe));
}

void MpvClient::onConnected()
{
    m_retry.stop();
    m_retry.setInterval(2000);
    m_buffer.clear();
    int id = 1;
    for (const char *name : kObserved)
        send({{"command", QVariantList{"observe_property", id++, QString::fromLatin1(name)}}});
    emit connectionChanged(true);
}

void MpvClient::readLines()
{
    m_buffer += m_socket.readAll();
    int newline;
    while ((newline = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(newline);
        m_buffer.remove(0, newline + 1);
        const QJsonObject msg = QJsonDocument::fromJson(line).object();
        if (msg.contains("request_id")) {
            if (auto done = m_asked.take(msg.value("request_id").toInt()))
                done(msg.value("error").toString() == QLatin1String("success") ? msg.value("data").toVariant() : QVariant());
            continue;
        }
        const QString event = msg.value("event").toString();
        if (event == "end-file" && msg.value("reason").toString() == "error") {
            emit fileFailed(msg.value("playlist_entry_id").toInt(-1));
            continue;
        }
        if (event == "file-loaded") {
            emit fileLoaded();
            continue;
        }
        if (event != "property-change")
            continue;
        const QString name = msg.value("name").toString();
        const QVariant value = msg.value("data").toVariant();
        m_props.insert(name, value);
        emit propertyChanged(name, value);
    }
}

void MpvClient::send(const QVariantMap &message)
{
    if (!connected())
        return;
    m_socket.write(QJsonDocument(QJsonObject::fromVariantMap(message)).toJson(QJsonDocument::Compact) + '\n');
}

void MpvClient::command(const QVariantList &args)
{
    send({{"command", args}});
}

void MpvClient::get(const QString &name, std::function<void(const QVariant &)> done)
{
    if (!connected())
        return;
    const int id = m_nextRequest++;
    m_asked.insert(id, std::move(done));
    send({{"command", QVariantList{"get_property", name}}, {"request_id", id}});
}

void MpvClient::setProperty(const QString &name, const QVariant &value)
{
    send({{"command", QVariantList{"set_property", name, value}}});
}
