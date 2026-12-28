#include "discordcard.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QtEndian>
#include <cmath>

namespace {

const char *kClientId = "1540451413065469992";   // Ghost Engine's own application
const char *kAppPage = "https://github.com/TheTakanosu/Ghost-Engine";
const QString kBrand = QStringLiteral("Ghost Engine");
constexpr int kLookMs = 2000;
constexpr qint64 kStaleMs = 8000;      // mpv writes every 2 s
constexpr double kSeek = 3.0;          // a jump the playing itself does not explain
constexpr double kDrift = 3.0;         // Discord's clock against mpv's

QString env(const char *name) { return qEnvironmentVariable(name).trimmed(); }

QString clock(double seconds)
{
    const int s = qMax(0, int(seconds));
    const auto two = [](int n) { return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0')); };
    return (s >= 3600 ? two(s / 3600) + ':' : QString()) + two(s / 60 % 60) + ':' + two(s % 60);
}

// Discord takes 2 to 128 characters.
QString fits(QString text, int most)
{
    text = text.trimmed();
    if (text.size() > most) {
        text.truncate(most);
        if (text.back().isHighSurrogate())
            text.chop(1);
    }
    return text.size() == 1 ? text + QChar(0x200B) : text;
}

} // namespace

DiscordCard::DiscordCard(QObject *parent) : QObject(parent)
{
    connect(&m_pipe, &QLocalSocket::connected, this, [this] {
        const QString own = env("GHOST_RPC_CLIENT_ID");
        send(0, {{"v", 1}, {"client_id", own.isEmpty() ? QString::fromLatin1(kClientId) : own}});
        m_hello.start(5000);
    });
    connect(&m_pipe, &QLocalSocket::readyRead, this, &DiscordCard::read);
    // Discord closed: nothing is on the profile, and the next look finds it
    // again, or another one that is open (Canary beside Discord).
    connect(&m_pipe, &QLocalSocket::disconnected, this, [this] { drop(); });
    connect(&m_pipe, &QLocalSocket::errorOccurred, this, [this] {
        if (m_pipe.state() != QLocalSocket::ConnectedState && !m_ready && m_number < 9 && env("GHOST_RPC_PIPE").isEmpty())
            QTimer::singleShot(0, this, [this, next = m_number + 1] { tryPipe(next); });
    });
    m_hello.setSingleShot(true);
    connect(&m_hello, &QTimer::timeout, this, [this] {
        const int next = m_number + 1;
        m_pipe.abort();
        if (next < 10)
            tryPipe(next);
    });
    m_look.setInterval(kLookMs);
    connect(&m_look, &QTimer::timeout, this, &DiscordCard::look);
}

void DiscordCard::setPlaying(const QVariantMap &card)
{
    m_card = card;
    m_heard.start();
    if (!card.isEmpty() && !m_look.isActive() && env("GHOST_RPC_DISABLE").isEmpty()) {
        m_look.start();
        QTimer::singleShot(0, this, &DiscordCard::look);
    }
}

DiscordCard::State DiscordCard::stateOf(const QVariantMap &card)
{
    static const QRegularExpression id(QStringLiteral("(?:v=|/|^)([A-Za-z0-9_-]{11})(?:[?&]|$)"));
    State s;
    s.title = fits(card.value("title").toString(), 128);
    s.paused = card.value("paused").toBool();
    s.position = card.value("position").toDouble();
    s.duration = card.value("duration").toDouble();
    s.speed = card.value("speed", 1.0).toDouble();
    if (!(s.speed > 0))
        s.speed = 1;
    s.picture = card.value("picture").toBool();
    // Idle while not paused is loading: the title is known, nothing is heard.
    s.loading = card.value("idle").toBool() && !s.paused;
    s.ended = card.value("ended").toBool();
    s.song = card.value("song").toBool();
    s.live = card.value("live").toBool();
    s.videoId = id.match(card.value("path").toString()).captured(1);
    s.channel = card.value("channel").toString().trimmed();
    s.list = card.value("list").toString().trimmed().left(100);
    return s;
}

QJsonObject DiscordCard::compose(const State &s, const QString &status, qint64 anchor)
{
    const QString forced = env("GHOST_RPC_ACTIVITY").toLower();
    const int type = forced == "playing" ? 0 : forced == "listening" ? 2 : forced == "watching" ? 3 : forced == "competing" ? 5
                   : s.picture ? 3 : 2;
    QString state = s.channel.size() >= 2 ? fits(s.channel, 128) : kBrand;
    QJsonObject assets;
    if (s.list.size() >= 2)
        assets["large_text"] = QStringLiteral("Playlist: ") + s.list;
    else if (state != kBrand)
        assets["large_text"] = kBrand;
    QJsonArray buttons;
    if (!s.videoId.isEmpty()) {
        assets["large_image"] = QStringLiteral("https://i.ytimg.com/vi/%1/mqdefault.jpg").arg(s.videoId);
        buttons << QJsonObject{{"label", "Watch on YouTube"}, {"url", "https://www.youtube.com/watch?v=" + s.videoId}};
    }
    buttons << QJsonObject{{"label", "Get the app"}, {"url", kAppPage}};
    QJsonObject card{{"type", type}, {"details", s.title}, {"buttons", buttons}, {"instance", true}};
    if (status == "paused" && s.live && s.ended)
        state = QStringLiteral("\U0001F3C1 The stream has ended");
    else if (status == "paused" && s.live)
        state = QStringLiteral("\u23F8\uFE0F Paused");   // where in the stream says nothing
    else if (status == "paused")
        state = s.ended ? QStringLiteral("\U0001F3C1 End of the video") : QStringLiteral("\u23F8\uFE0F Paused at ") + clock(s.position);
    else if (status == "loading")
        state = QStringLiteral("\u23F3 Loading\u2026");
    else {
        QJsonObject times{{"start", anchor}};
        // Sped up, the bar is as long as the time it will really take.
        // On air there is no end: how long it has been watched counts up. It
        // was a full bar, 59:59 of 59:59 (Batin, 2026-12-28).
        if (s.live)
            state = QStringLiteral("\U0001F534 Watching live") + (state == kBrand ? QString() : QStringLiteral(" \u00B7 ") + state);
        else if (s.duration > 0)
            times["end"] = anchor + qint64(s.duration / s.speed);
        card["timestamps"] = times;
    }
    card["state"] = fits(state, 128);
    if (!assets.isEmpty())
        card["assets"] = assets;
    return card;
}

void DiscordCard::look()
{
    const bool playing = !m_card.value("title").toString().trimmed().isEmpty() && m_heard.isValid() && m_heard.elapsed() < kStaleMs;
    State s = playing ? stateOf(m_card) : State();
    if (!playing || (allowed && !allowed(s.song))) {
        if (m_onProfile)
            show({});
        m_onProfile = false;
        m_anchor = 0;
        if (!playing) {
            // Nothing to say: Discord is left alone until something plays.
            m_look.stop();
            QTimer::singleShot(500, this, [this] {
                if (!m_look.isActive()) {
                    m_pipe.disconnectFromServer();
                    m_card.clear();
                }
            });
        }
        return;
    }
    if (!m_ready) {
        if (m_pipe.state() == QLocalSocket::UnconnectedState) {
            bool set = false;
            const int own = env("GHOST_RPC_PIPE").toInt(&set);
            tryPipe(set ? own : 0);
        }
        return;
    }

    if (s.live) {
        if (s.channel.size() < 2 && channelOf)
            s.channel = channelOf(s.videoId);
        if (m_liveId != s.videoId || !m_liveSince.isValid()) {
            m_liveId = s.videoId;
            m_liveSince.start();
        }
        s.position = m_liveSince.elapsed() / 1000.0;
        s.duration = 0;
        s.speed = 1;   // catching up with what is on air changes nothing here
    } else {
        m_liveId.clear();
        m_liveSince.invalidate();
    }
    const bool moving = !s.paused && !s.loading;
    if (moving && !s.live)
        s.position += m_heard.elapsed() / 1000.0 * s.speed;   // since mpv said it
    const double now = QDateTime::currentMSecsSinceEpoch() / 1000.0;
    const bool drifted = m_anchor && moving && std::abs(now - m_anchor - s.position / s.speed) > kDrift;
    const double expected = moving && m_lastLook.isValid() ? m_lastLook.elapsed() / 1000.0 * s.speed : 0;
    const bool jumped = std::abs(s.position - m_lastPosition - expected) > kSeek * qMax(1.0, s.speed);
    m_lastLook.start();
    m_lastPosition = s.position;
    const bool changed = !m_onProfile || drifted || jumped || s.title != m_last.title || s.paused != m_last.paused ||
        s.loading != m_last.loading || s.ended != m_last.ended || s.picture != m_last.picture || s.speed != m_last.speed ||
        s.live != m_last.live || s.channel != m_last.channel || s.videoId != m_last.videoId;
    if (!changed)
        return;
    m_last = s;
    if (moving) {
        m_anchor = qint64(now - s.position / s.speed);
        show(compose(s, QStringLiteral("playing"), m_anchor));
    } else {
        // Off first: Discord lets a running timer run on under a pause.
        m_anchor = 0;
        show({});
        const int mine = m_sent;
        QTimer::singleShot(300, this, [this, s, mine] {
            if (m_sent == mine && m_ready)
                show(compose(s, s.paused ? QStringLiteral("paused") : QStringLiteral("loading"), 0));
        });
    }
    if (!m_onProfile && onShown)
        QTimer::singleShot(500, this, [this] { if (m_onProfile && onShown) onShown(); });
    m_onProfile = true;
}

void DiscordCard::tryPipe(int number)
{
    m_number = number;
    m_buffer.clear();
    // Another name in tests, so a real Discord is left alone.
    const QString name = env("GHOST_RPC_PIPE_NAME");
    m_pipe.connectToServer((name.isEmpty() ? QStringLiteral("discord-ipc-") : name) + QString::number(number));
}

void DiscordCard::send(int op, const QJsonObject &body)
{
    const QByteArray text = QJsonDocument(body).toJson(QJsonDocument::Compact);
    QByteArray frame(8, 0);
    qToLittleEndian<qint32>(op, frame.data());
    qToLittleEndian<qint32>(text.size(), frame.data() + 4);
    m_pipe.write(frame + text);
    m_pipe.flush();
}

void DiscordCard::show(const QJsonObject &activity)
{
    ++m_sent;
    if (!m_ready)
        return;
    send(1, {{"cmd", "SET_ACTIVITY"}, {"nonce", QString::number(m_sent)},
             {"args", QJsonObject{{"pid", QCoreApplication::applicationPid()},
                                  {"activity", activity.isEmpty() ? QJsonValue() : QJsonValue(activity)}}}});
}

void DiscordCard::read()
{
    m_buffer += m_pipe.readAll();
    while (m_buffer.size() >= 8) {
        const qint32 op = qFromLittleEndian<qint32>(m_buffer.constData());
        const qint32 length = qFromLittleEndian<qint32>(m_buffer.constData() + 4);
        if (length < 0 || length > 1 << 20) {
            m_pipe.abort();
            return;
        }
        if (m_buffer.size() < 8 + length)
            return;
        const QJsonObject said = QJsonDocument::fromJson(m_buffer.mid(8, length)).object();
        m_buffer.remove(0, 8 + length);
        if (op == 3) {
            send(4, said);   // ping, pong
        } else if (op == 2) {
            m_pipe.disconnectFromServer();
            return;
        } else if (!m_ready && said.value("evt").toString() == QLatin1String("READY")) {
            m_hello.stop();
            m_ready = true;
            m_onProfile = false;
            QTimer::singleShot(0, this, &DiscordCard::look);
        }
    }
}

void DiscordCard::drop()
{
    m_hello.stop();
    m_ready = false;
    m_onProfile = false;
    m_anchor = 0;
    m_buffer.clear();
}

void DiscordCard::close()
{
    m_look.stop();
    if (m_ready && m_onProfile) {
        show({});
        m_pipe.waitForBytesWritten(300);
    }
    m_pipe.disconnectFromServer();
}
