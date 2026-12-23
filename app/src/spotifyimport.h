#pragma once

#include <QDialog>
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QPair>
#include <QStringList>
#include <QVector>

class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTimer;

// Spotify lists brought into the library without a key, as the bot does
// (Takanosu-YT-Indexer vault/spotify.py): the public embed player at
// open.spotify.com/embed/<type>/<id> carries the list in its __NEXT_DATA__.
// A playlist or album link is one page (Spotify gives at most 100 songs);
// a list of track links (Spotify's Ctrl+A, Ctrl+C) is a page each, four at
// a time, so private lists and long ones come too.
namespace spotify {

struct Track {
    QString artist;
    QString title;
    int seconds = 0;   // Spotify's own length: songmatch.lua picks the upload that runs as long
};

// What a pasted text is.
struct Request {
    enum Kind { Nothing, Playlist, Album, Tracks } kind = Nothing;
    QString id;            // a playlist's or album's
    QStringList trackIds;  // Tracks, in order, once each
    bool privateLink = false;   // a playlist link with pt= (shared private)
};
Request parse(const QString &text);

class Importer : public QObject {
    Q_OBJECT
public:
    explicit Importer(QObject *parent = nullptr);
    void start(const Request &request);
    void cancel();

signals:
    void progress(int done, int total);
    // Some songs did not come: asked again, more slowly (round 1, 2, ...).
    void retrying(int left, int round);
    // Spotify said "too many requests": nothing is asked for `seconds`,
    // then one song at a time (0: going on again).
    void cooling(int seconds);
    // `name` empty for a track list (the user names it); `error` set when
    // nothing could be read.
    void finished(const QString &name, const QVector<spotify::Track> &tracks, int unread, const QString &error);

private:
    void fetchList();
    void pump();
    void fetchTrack(int index, int attempt);
    void coolDown();

    QNetworkAccessManager m_net;
    Request m_request;
    QVector<Track> m_tracks;    // by position; an empty title: not read
    QVector<int> m_queue;       // positions still to read in this pass
    int m_next = 0;             // into m_queue
    int m_running = 0;
    int m_read = 0;             // songs read so far
    int m_pass = 0;             // 0, then a slower pass per round of retries
    int m_serial = 0;
    // Spotify's 429 (2026-12-05: after ~190 songs, Retry-After 0, and it
    // stays while it is asked): everything waits, then one at a time.
    bool m_cooling = false;
    bool m_slow = false;        // one at a time since the first 429
    int m_coolMs = 0;           // the last wait; doubles while 429s go on
    int m_coolings = 0;         // waits in a row with no song read between
    QElapsedTimer m_lastStart;  // the last song page asked for (kGapMs apart)
    bool m_pumpLater = false;   // a pump is already set for when the gap is up
};

} // namespace spotify

// "Import from Spotify": paste, Import, watch "312 / 500".
class SpotifyImportDialog : public QDialog {
    Q_OBJECT
public:
    explicit SpotifyImportDialog(QWidget *parent = nullptr);
    // Called with the list read and its name (asked for a track list).
    std::function<void(const QString &name, const QVector<spotify::Track> &tracks, bool away)> onImported;
    // It stopped with an error while out of sight.
    std::function<void(const QString &error)> onFailedAway;
    // Closed while it reads: it goes on out of sight, and the app says when
    // the list is there (a toast, and Windows' notification).
    std::function<void()> onHiddenWhileReading;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void begin();
    bool m_reading = false;
    QString m_retryNote;   // said while songs are asked again
    int m_coolLeft = 0;    // seconds Spotify is left alone, counted down
    QTimer *m_coolTick;
    QPlainTextEdit *m_text;
    QLabel *m_status;
    QProgressBar *m_bar;
    QPushButton *m_import;
    spotify::Importer m_importer;
};
