#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonValue>
#include <functional>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <QVariant>

// Talks to a running mpv over its JSON IPC pipe, the one mpv.conf opens with
// input-ipc-server=ghost-mpv. Connects whenever mpv appears, so the app and
// the player can be started in either order.
class MpvClient : public QObject {
    Q_OBJECT

public:
    static constexpr const char *kPipe = "ghost-mpv";

    explicit MpvClient(QObject *parent = nullptr);

    bool connected() const { return m_socket.state() == QLocalSocket::ConnectedState; }
    QVariant property(const QString &name) const { return m_props.value(name); }

    void command(const QVariantList &args);
    void setProperty(const QString &name, const QVariant &value);
    // The volume as YouTube's player has it: the speaker turns the sound off
    // and on again at the level it had, also when that was dragged down to
    // 0 (Batin, 2026-12-19). Every speaker, slider and key goes through these.
    bool silent() const;            // muted, or at 0
    // In the bars' own scale (volumescale.h), not in mpv's.
    int shownVolume() const;        // where a slider stands: 0 while muted
    void setVolume(double bar);     // above 0 also ends a mute
    void stepVolume(int steps);     // a key press each, up or down
    void toggleMute();
    // To a second, or by some. streamheal.lua is told where first: past the
    // point where YouTube's connection was lost mpv goes back to that point
    // however often it is asked, until the stream is asked for again.
    void seekTo(double second);
    void skip(double by);
    // Waits (briefly) until what was sent has left, for a command sent
    // just before the app quits.
    void flush() { m_socket.waitForBytesWritten(300); }
    // An mpv was just started: look for it every fifth of a second for a
    // while instead of every two seconds.
    void hurry();
    // A property not observed, asked once: `done` gets its value (null when
    // mpv has none), or is never called if mpv goes away first.
    void get(const QString &name, std::function<void(const QVariant &)> done);

signals:
    void connectionChanged(bool connected);
    void propertyChanged(const QString &name, const QVariant &value);
    // An entry mpv could not open (each of ghost.lua's retries counts), and
    // one that did open.
    void fileFailed(int entryId);
    void fileLoaded();

private:
    void tryConnect();
    void onConnected();
    void readLines();
    void send(const QVariantMap &message);

    QLocalSocket m_socket;
    QTimer m_retry;
    QByteArray m_buffer;
    QVariantMap m_props;
    // The level the sound comes back at: the last one left standing above 0,
    // not those a drag passes through. A video's and a song's are apart.
    QString volumeBackKey() const;
    QTimer m_volumeRests;
    double m_steppedTo = 0;        // a held key asks again before mpv has answered
    QElapsedTimer m_stepClock;
    void playOnFromEnd();
    double m_wanted = 0;           // where the last seek was to end
    QElapsedTimer m_wantedClock;
    int m_nextRequest = 1000;
    QHash<int, std::function<void(const QVariant &)>> m_asked;
};
