#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <functional>

// What plays, on the Discord profile, told to Discord by the app itself: no
// Python on the PC any more (Batin, 2026-12-25), whose install was most of
// setup's time. ghost_rpc.py still does it for an mpv played without the app
// (GhostPlay, a .m3u opened with mpv); rpc_exporter.lua starts it only when
// the app does not have the card. The card is the same: what is said and
// when follows ghost_rpc.py, where the reasons are written.
class DiscordCard : public QObject {
public:
    explicit DiscordCard(QObject *parent = nullptr);

    // From rpc_exporter.lua (user-data/ghost/card), about every 2 seconds;
    // empty: no mpv.
    void setPlaying(const QVariantMap &card);
    // Settings and the private session, asked at each look.
    std::function<bool(bool song)> allowed;
    std::function<void()> onShown;     // the card is on the profile
    // A video's channel when the player was not told it (a live stream).
    std::function<QString(const QString &id)> channelOf;
    void close();                      // the app quits: off the profile

    // What Discord is given; null: nothing. For one state of the player.
    struct State {
        QString title, videoId, channel, list;
        double position = 0, duration = 0, speed = 1;
        bool paused = false, picture = false, loading = false, ended = false, song = false, live = false;
    };
    static State stateOf(const QVariantMap &card);
    static QJsonObject compose(const State &state, const QString &status, qint64 anchor);

private:
    void look();
    void tryPipe(int number);
    void read();
    void drop();
    void send(int op, const QJsonObject &body);
    void show(const QJsonObject &activity);   // empty: off the profile

    QTimer m_look;
    QLocalSocket m_pipe;
    QTimer m_hello;               // no answer to the handshake: another pipe
    QByteArray m_buffer;
    int m_number = 0;
    bool m_ready = false;

    QVariantMap m_card;
    QElapsedTimer m_heard;        // since the last word from mpv
    bool m_onProfile = false;
    State m_last;                 // what the profile has
    QString m_liveId;             // the stream on air being watched
    QElapsedTimer m_liveSince;    // and since when
    double m_lastPosition = 0;
    QElapsedTimer m_lastLook;
    qint64 m_anchor = 0;          // the second Discord counts from
    int m_sent = 0;               // counts what was sent: a later one wins
};
