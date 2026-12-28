#include "mpvclient.h"

#include "volumescale.h"

#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

namespace {

// What the now-playing bar shows. user-data/ghost/source is the video
// songmatch.lua chose, which a search entry's own path does not carry.
const char *const kObserved[] = {
    "media-title", "pause", "time-pos", "duration", "volume",
    "playlist-pos", "playlist-count", "path", "user-data/ghost/source",
    "metadata/by-key/uploader", "metadata/by-key/artist", "chapter-list", "playlist-path", "loop-playlist", "loop-file", "user-data/ghost/audio", "mute", "pid", "playlist", "track-list", "speed", "ytdl-format", "video-params/aspect", "user-data/ghost/video-on", "user-data/ghost/video-panel",
    "user-data/ghost/live",   // livesync.lua: a stream on air
    "user-data/ghost/live-near",   // and one that is played a few seconds from its end
    "current-ao",             // "null" while no sound device could be opened
    "eof-reached",            // a video at its end (keep-open): the Up next card
    "user-data/ghost/skipped",   // sponsorblock.lua: a part skipped (the Undo note)
    "user-data/ghost/captions",  // captions.lua: a translation refused, or here after all
    "user-data/ghost/card",         // rpc_exporter.lua: what plays, for the Discord card
    "user-data/ghost/closed",       // and before it: the address of one that is private or taken down
    "user-data/ghost/wants-login",  // cookies.lua: opens only signed in, and no sign-in is set
    "user-data/ghost/gone",      // songmatch.lua: a song no longer on YouTube, skipped
};

} // namespace

MpvClient::MpvClient(QObject *parent) : QObject(parent)
{
    m_volumeRests.setSingleShot(true);
    m_volumeRests.setInterval(700);
    connect(&m_volumeRests, &QTimer::timeout, this, [this] {
        if (QGuiApplication::mouseButtons() & Qt::LeftButton) {
            m_volumeRests.start();   // still being dragged
            return;
        }
        const double level = property("volume").toDouble();
        if (connected() && level >= 1 && property("user-data/ghost/audio").isValid())
            QSettings().setValue(volumeBackKey(), level);
    });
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
        if (name == QLatin1String("volume") || name == QLatin1String("user-data/ghost/audio"))
            m_volumeRests.start();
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

QString MpvClient::volumeBackKey() const
{
    return property("user-data/ghost/audio").toBool() ? QStringLiteral("music/volumeBack")
                                                      : QStringLiteral("youtube/volumeBack");
}

bool MpvClient::silent() const
{
    return property("mute").toBool() || property("volume").toDouble() < 0.5;
}

int MpvClient::shownVolume() const
{
    // Still heard: a level under the first step is not 0, which is a cross.
    return silent() ? 0 : qMax(1, qRound(volumescale::toBar(property("volume").toDouble())));
}

void MpvClient::setVolume(double bar)
{
    m_stepClock.invalidate();
    setProperty("volume", volumescale::toMpv(bar));
    if (bar > 0 && property("mute").toBool())
        setProperty("mute", false);
}

void MpvClient::stepVolume(int steps)
{
    const bool held = m_stepClock.isValid() && m_stepClock.elapsed() < 400;
    const double from = held ? m_steppedTo : qRound(volumescale::toBar(property("volume").toDouble()));
    m_steppedTo = volumescale::step(from, steps);
    setProperty("volume", volumescale::toMpv(m_steppedTo));
    m_stepClock.start();
    if (steps > 0 && property("mute").toBool())
        setProperty("mute", false);
}

void MpvClient::toggleMute()
{
    if (!silent()) {
        setProperty("mute", true);
        return;
    }
    if (property("volume").toDouble() < 0.5) {
        const double back = QSettings().value(volumeBackKey(), 50).toDouble();
        setProperty("volume", back >= 1 ? back : 50);
    }
    setProperty("mute", false);
}

void MpvClient::seekTo(double second)
{
    m_wanted = qMax(0.0, second);
    m_wantedClock.start();
    command({"script-message", "ghost-seek-to", QString::number(m_wanted, 'f', 3)});
    command({"seek", m_wanted, "absolute"});
    playOnFromEnd();
}

void MpvClient::playOnFromEnd()
{
    // Stopped at its end, a video sought back plays on, as on YouTube; it
    // stayed paused there.
    if (property("eof-reached").toBool() && m_wanted < property("duration").toDouble() - 1)
        setProperty("pause", false);
}

void MpvClient::skip(double by)
{
    // Pressed again before the last one landed: on from where that one was
    // going, not from where the picture still is.
    const bool again = m_wantedClock.isValid() && m_wantedClock.elapsed() < 700;
    m_wanted = qMax(0.0, (again ? m_wanted : property("time-pos").toDouble()) + by);
    m_wantedClock.start();
    command({"script-message", "ghost-seek-to", QString::number(m_wanted, 'f', 3)});
    // "exact": a relative seek otherwise lands on the nearest keyframe, 12
    // or 20 seconds on instead of 10.
    command({"seek", by, "relative+exact"});
    playOnFromEnd();
}

void MpvClient::setProperty(const QString &name, const QVariant &value)
{
    send({{"command", QVariantList{"set_property", name, value}}});
}
