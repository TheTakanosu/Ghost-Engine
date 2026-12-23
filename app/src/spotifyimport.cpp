#include "spotifyimport.h"

#include "ghostdialog.h"

#include <QCloseEvent>
#include <QDateTime>
#include <QLocale>

#include <QDialogButtonBox>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>

namespace spotify {

namespace {
constexpr int kParallel = 4;      // measured: 170 track pages in 24 s, no 429
// A song page started at most this often. Measured 2026-12-05 on the 995
// song list: unpaced (~12 a second) Spotify said 429 at song 188, and then
// kept saying it to that user agent for 5-10 minutes; about 8 a second
// (curl, 4 at a time) read all 995 without one.
constexpr int kGapMs = 200;
constexpr int kAttempts = 5;
// Songs not read after their attempts are asked again at the end, one at a
// time and after a pause, up to this many more times: a friend of Batin's
// got 659 of 995 (2026-12-05) while all 995 read here, so his line or
// Spotify turned some away for a while, and the first pass gave up on them.
constexpr int kExtraPasses = 3;

const QString kPrivate = QStringLiteral(
    "This playlist is private. In Spotify, open it, press Ctrl+A then Ctrl+C, and paste here.");

// The __NEXT_DATA__ of an embed page, its entity, or nothing.
QJsonObject entityOf(const QByteArray &html, bool *notFound)
{
    static const QRegularExpression next(QStringLiteral(R"(<script id="__NEXT_DATA__" type="application/json">(.+?)</script>)"),
                                         QRegularExpression::DotMatchesEverythingOption);
    const auto m = next.match(QString::fromUtf8(html));
    if (!m.hasMatch())
        return {};
    const QJsonObject props = QJsonDocument::fromJson(m.captured(1).toUtf8()).object()
                                  .value("props").toObject().value("pageProps").toObject();
    if (notFound)
        *notFound = props.value("status").toInt() == 404;
    return props.value("state").toObject().value("data").toObject().value("entity").toObject();
}

// Spotify joins artists with a comma and a no-break space.
QString clean(QString s)
{
    return s.replace(QChar(0x00A0), QLatin1Char(' ')).trimmed();
}

QNetworkRequest embed(const QString &path)
{
    QNetworkRequest request(QUrl(QStringLiteral("https://open.spotify.com/embed/") + path));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0");
    request.setRawHeader("Accept", "text/html,application/xhtml+xml");
    request.setTransferTimeout(15000);
    return request;
}
} // namespace

Request parse(const QString &text)
{
    Request r;
    static const QRegularExpression track(QStringLiteral(R"(track[/:]([A-Za-z0-9]{22}))"));
    QSet<QString> seen;
    for (auto it = track.globalMatch(text); it.hasNext();) {
        const QString id = it.next().captured(1);
        if (!seen.contains(id)) {
            seen.insert(id);
            r.trackIds << id;
        }
    }
    if (!r.trackIds.isEmpty()) {
        r.kind = Request::Tracks;
        return r;
    }
    static const QRegularExpression playlist(QStringLiteral(R"(playlist[/:]([A-Za-z0-9]+))"));
    static const QRegularExpression album(QStringLiteral(R"(album[/:]([A-Za-z0-9]+))"));
    if (const auto m = playlist.match(text); m.hasMatch()) {
        r.kind = Request::Playlist;
        r.id = m.captured(1);
        r.privateLink = text.contains(QStringLiteral("pt="));
    } else if (const auto a = album.match(text); a.hasMatch()) {
        r.kind = Request::Album;
        r.id = a.captured(1);
    }
    return r;
}

Importer::Importer(QObject *parent) : QObject(parent) {}

void Importer::cancel()
{
    ++m_serial;
    m_running = 0;
    m_cooling = m_pumpLater = false;
}

void Importer::coolDown()
{
    if (m_cooling)
        return;   // the others in flight came back 429 too: one wait
    // Measured 2026-12-05: once Spotify says 429 it says it to that user
    // agent for 5-10 minutes, and the old retries (4 at a time, every few
    // seconds) sat at "188 / 995" all along. Left alone, then one song
    // to see; 1, 2, 4, 5, 5 minutes.
    m_coolMs = m_coolMs ? qMin(m_coolMs * 2, 300000) : 60000;
    if (++m_coolings > 5) {
        // Spotify still says no after ~17 minutes: keep what came.
        ++m_serial;   // the ones still in flight are dropped
        m_pumpLater = false;
        m_queue.clear();
        m_next = 0;
        m_pass = kExtraPasses;
        m_running = 0;
        pump();
        return;
    }
    m_cooling = true;
    m_slow = true;
    emit cooling(m_coolMs / 1000);
    const int serial = m_serial;
    QTimer::singleShot(m_coolMs, this, [this, serial] {
        if (serial != m_serial)
            return;
        m_cooling = false;
        emit cooling(0);
        pump();
    });
}

void Importer::start(const Request &request)
{
    ++m_serial;
    m_request = request;
    m_tracks.clear();
    m_next = m_running = m_read = m_pass = 0;
    m_cooling = m_slow = m_pumpLater = false;
    m_coolMs = m_coolings = 0;
    m_lastStart.invalidate();
    m_queue.clear();
    if (request.kind == Request::Tracks) {
        m_tracks.resize(request.trackIds.size());
        for (int i = 0; i < m_tracks.size(); ++i)
            m_queue << i;
        emit progress(0, int(m_tracks.size()));
        pump();
    } else {
        fetchList();
    }
}

void Importer::fetchList()
{
    if (m_request.privateLink) {
        emit finished({}, {}, 0, kPrivate);
        return;
    }
    const QString path = (m_request.kind == Request::Album ? QStringLiteral("album/") : QStringLiteral("playlist/")) + m_request.id;
    const int serial = m_serial;
    QNetworkReply *reply = m_net.get(embed(path));
    connect(reply, &QNetworkReply::finished, this, [this, reply, serial] {
        reply->deleteLater();
        if (serial != m_serial)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        bool notFound = status == 404;
        const QJsonObject entity = entityOf(reply->readAll(), &notFound);
        if (notFound) {
            emit finished({}, {}, 0, m_request.kind == Request::Playlist ? kPrivate
                                     : QStringLiteral("Spotify has no album at that link."));
            return;
        }
        if (reply->error() != QNetworkReply::NoError && entity.isEmpty()) {
            emit finished({}, {}, 0, QStringLiteral("Spotify didn't answer: %1").arg(reply->errorString()));
            return;
        }
        QVector<Track> tracks;
        for (const QJsonValue &v : entity.value("trackList").toArray()) {
            const QJsonObject t = v.toObject();
            const QString title = clean(t.value("title").toString());
            if (!title.isEmpty())
                tracks << Track{clean(t.value("subtitle").toString()), title,
                                qRound(t.value("duration").toDouble() / 1000)};
        }
        if (tracks.isEmpty()) {
            emit finished({}, {}, 0, QStringLiteral("That list came back empty."));
            return;
        }
        emit progress(int(tracks.size()), int(tracks.size()));
        emit finished(clean(entity.value("name").toString()), tracks, 0, {});
    });
}

void Importer::pump()
{
    if (m_cooling)
        return;
    const int parallel = m_pass == 0 && !m_slow ? kParallel : 1;
    while (m_running < parallel && m_next < m_queue.size()) {
        const qint64 wait = m_lastStart.isValid() ? kGapMs - m_lastStart.elapsed() : 0;
        if (wait > 0) {
            if (!m_pumpLater) {
                m_pumpLater = true;
                const int serial = m_serial;
                QTimer::singleShot(int(wait), this, [this, serial] {
                    if (serial != m_serial)
                        return;
                    m_pumpLater = false;
                    pump();
                });
            }
            return;
        }
        m_lastStart.start();
        ++m_running;
        fetchTrack(m_queue[m_next++], 0);
    }
    if (m_running != 0 || m_next < m_queue.size())
        return;
    QVector<int> unread;
    for (int i = 0; i < m_tracks.size(); ++i)
        if (m_tracks[i].title.isEmpty())
            unread << i;
    if (!unread.isEmpty() && m_pass < kExtraPasses) {
        // Another round for those, slower: one at a time, after a pause
        // that grows each round.
        ++m_pass;
        m_queue = unread;
        m_next = 0;
        emit retrying(int(unread.size()), m_pass);
        const int serial = m_serial;
        QTimer::singleShot(5000 * m_pass, this, [this, serial] {
            if (serial == m_serial)
                pump();
        });
        return;
    }
    QVector<Track> read;
    for (const Track &t : m_tracks)
        if (!t.title.isEmpty())
            read << t;
    emit finished({}, read, int(unread.size()), read.isEmpty() ? QStringLiteral("None of those songs could be read.") : QString());
}

void Importer::fetchTrack(int index, int attempt)
{
    const int serial = m_serial;
    QNetworkReply *reply = m_net.get(embed(QStringLiteral("track/") + m_request.trackIds[index]));
    connect(reply, &QNetworkReply::finished, this, [this, reply, serial, index, attempt] {
        reply->deleteLater();
        if (serial != m_serial)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Too many requests: the song goes back to the front of the line,
        // its attempts untouched, and nothing is asked until Spotify has
        // been left alone a while (it sends Retry-After: 0, so no hint).
        if (status == 429) {
            --m_running;
            m_queue.insert(m_next, index);
            coolDown();
            return;
        }
        // The server or the line hiccuped: back off and try again, longer
        // each time (Retry-After when given).
        if ((status >= 500 || status == 0) && attempt + 1 < kAttempts) {
            int wait = qMin(1500 * (1 << attempt), 20000);
            const int after = reply->rawHeader("Retry-After").toInt();
            if (after > 0)
                wait = qMin(after, 30) * 1000;
            QTimer::singleShot(wait, this, [this, serial, index, attempt] {
                if (serial == m_serial)
                    fetchTrack(index, attempt + 1);
            });
            return;
        }
        const QJsonObject entity = entityOf(reply->readAll(), nullptr);
        QStringList artists;
        for (const QJsonValue &a : entity.value("artists").toArray())
            artists << clean(a.toObject().value("name").toString());
        const QString title = clean(entity.value("name").toString());
        if (!title.isEmpty() && m_tracks[index].title.isEmpty()) {
            m_tracks[index] = Track{artists.join(QStringLiteral(", ")), title,
                                    qRound(entity.value("duration").toDouble() / 1000)};
            ++m_read;
            // A song came: the next 429 is a new one, waited from the start.
            if (m_coolings) {
                m_coolings = 0;
                m_coolMs = 0;
            }
        }
        --m_running;
        emit progress(m_read, int(m_tracks.size()));
        pump();
    });
}

} // namespace spotify

SpotifyImportDialog::SpotifyImportDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle("Import from Spotify");
    resize(560, 420);
    auto *column = new QVBoxLayout(this);
    auto *about = new QLabel(
        "Paste a Spotify playlist or album link (Spotify shows up to 100 songs of it), or songs copied in the "
        "Spotify app: open the list, press Ctrl+A then Ctrl+C, and paste here. That way private and long lists "
        "come whole.");
    about->setWordWrap(true);
    column->addWidget(about);
    m_text = new QPlainTextEdit;
    m_text->setPlaceholderText("https://open.spotify.com/playlist/...\nor\nhttps://open.spotify.com/track/...\nhttps://open.spotify.com/track/...");
    column->addWidget(m_text, 1);
    m_bar = new QProgressBar;
    m_bar->setTextVisible(false);
    m_bar->hide();
    column->addWidget(m_bar);
    m_status = new QLabel;
    m_status->setWordWrap(true);
    column->addWidget(m_status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_import = buttons->addButton("Import", QDialogButtonBox::AcceptRole);
    column->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, [this] {
        m_importer.cancel();
        m_coolTick->stop();
        m_reading = false;
        reject();
    });
    connect(m_import, &QPushButton::clicked, this, &SpotifyImportDialog::begin);

    connect(&m_importer, &spotify::Importer::progress, this, [this](int done, int total) {
        m_bar->setRange(0, qMax(1, total));
        m_bar->setValue(done);
        m_status->setText(QStringLiteral("%1 / %2   %3")
                              .arg(done)
                              .arg(total)
                              .arg(m_retryNote.isEmpty() ? QStringLiteral("You can keep using Ghost Engine; closing this window keeps the import going.")
                                                         : m_retryNote));
    });
    // Spotify's "too many requests": a countdown, so the window doesn't look
    // stuck at "188 / 995" (it did, 2026-12-05, for minutes).
    m_coolTick = new QTimer(this);
    m_coolTick->setInterval(1000);
    const auto sayCooling = [this] {
        m_status->setText(QStringLiteral("%1 / %2   Spotify asked to slow down: going on in %3 s, one song at a time.")
                              .arg(m_bar->value())
                              .arg(m_bar->maximum())
                              .arg(m_coolLeft));
    };
    connect(m_coolTick, &QTimer::timeout, this, [this, sayCooling] {
        if (--m_coolLeft <= 0) {
            m_coolTick->stop();
            return;
        }
        sayCooling();
    });
    connect(&m_importer, &spotify::Importer::cooling, this, [this, sayCooling](int seconds) {
        m_coolLeft = seconds;
        if (seconds > 0) {
            sayCooling();
            m_coolTick->start();
        } else {
            m_coolTick->stop();
            m_status->setText(QStringLiteral("%1 / %2   Going on, one song at a time.")
                                  .arg(m_bar->value())
                                  .arg(m_bar->maximum()));
        }
    });
    connect(&m_importer, &spotify::Importer::retrying, this, [this](int left, int round) {
        m_retryNote = QStringLiteral("Spotify held back %1 songs: asking again, more slowly (round %2 of 3).").arg(left).arg(round);
        m_status->setText(m_retryNote);
    });
    connect(&m_importer, &spotify::Importer::finished, this,
            [this](QString name, const QVector<spotify::Track> &tracks, int unread, const QString &error) {
        m_reading = false;
        m_coolTick->stop();
        // Put away while it read: it is not brought back over a game or a
        // video in full screen. The list is saved under a name of its own
        // (rename it as any list) and Windows says it is ready (Batin,
        // 2026-12-12: a long import takes 10-15 minutes). An error waits here.
        const bool away = !isVisible();
        if (away && !error.isEmpty()) {
            setAttribute(Qt::WA_ShowWithoutActivating, true);
            show();
            setAttribute(Qt::WA_ShowWithoutActivating, false);
            if (onFailedAway)
                onFailedAway(error);
        }
        m_import->setEnabled(true);
        m_text->setEnabled(true);
        if (!error.isEmpty()) {
            m_bar->hide();
            m_status->setText(error);
            return;
        }
        // One song under two links (Spotify keeps a song's releases apart:
        // a single and its album, 2026-12-05) came in twice: once each.
        QVector<spotify::Track> kept;
        QSet<QString> seen;
        for (const spotify::Track &t : tracks) {
            const QString key = t.artist.toLower() + QLatin1Char('|') + t.title.toLower();
            if (seen.contains(key))
                continue;
            seen.insert(key);
            kept << t;
        }
        const int twice = int(tracks.size() - kept.size());
        if (name.isEmpty() && away)
            name = QStringLiteral("Spotify import, %1").arg(QLocale(QLocale::English).toString(QDateTime::currentDateTime(), QStringLiteral("d MMM HH:mm")));
        if (name.isEmpty()) {
            bool ok = false;
            QStringList notes;
            if (unread)
                notes << QStringLiteral("%1 couldn't be read").arg(unread);
            if (twice)
                notes << QStringLiteral("%1 were the same song twice, kept once").arg(twice);
            name = ghost::getText(this, "Import from Spotify",
                                         QStringLiteral("%1 songs read%2. Name the playlist:")
                                             .arg(kept.size())
                                             .arg(notes.isEmpty() ? QString() : QStringLiteral(" (") + notes.join(QStringLiteral("; ")) + QLatin1Char(')')),
                                         QLineEdit::Normal, "Spotify import", &ok).trimmed();
            if (!ok || name.isEmpty()) {
                m_status->setText("Not saved.");
                return;
            }
        }
        if (onImported)
            onImported(name, kept, away);
        accept();
    });
}

void SpotifyImportDialog::begin()
{
    const spotify::Request request = spotify::parse(m_text->toPlainText());
    if (request.kind == spotify::Request::Nothing) {
        m_status->setText("That isn't a Spotify playlist, album or song link.");
        return;
    }
    m_import->setEnabled(false);
    m_text->setEnabled(false);
    m_reading = true;
    m_retryNote.clear();
    m_bar->show();
    m_bar->setRange(0, 0);
    m_status->setText(request.kind == spotify::Request::Tracks ? QStringLiteral("0 / %1").arg(request.trackIds.size())
                                                               : QStringLiteral("Reading the list..."));
    m_importer.start(request);
}

void SpotifyImportDialog::closeEvent(QCloseEvent *event)
{
    // The window's X while it reads only puts it away: a long list takes a
    // while, and the app stays free meanwhile (Batin, 2026-12-05).
    if (m_reading) {
        event->ignore();
        hide();
        if (onHiddenWhileReading)
            onHiddenWhileReading();
        return;
    }
    QDialog::closeEvent(event);
}
