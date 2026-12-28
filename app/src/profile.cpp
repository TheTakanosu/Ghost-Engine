#include "profile.h"
#include <QLinearGradient>
#include <QMouseEvent>
#include "theme.h"

#include <QDateTime>
#include <QDir>
#include <QRegularExpression>
#include <QTimer>
#include <QEvent>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QtEndian>
#include <algorithm>

QString dataFile(const QString &name)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    return dir + '/' + name;
}

namespace {

// Ghost Engine's own Discord application, the one the Discord card is shown as.
const char *kClientId = "1540451413065469992";


QPixmap rounded(const QPixmap &source, int side, qreal radius, qreal dpr)
{
    // The middle square of the picture, cut round (radius = side / 2) or
    // round-cornered.
    QPixmap out(QSize(side, side) * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath shape;
    shape.addRoundedRect(QRectF(0, 0, side, side), radius, radius);
    p.setClipPath(shape);
    if (source.isNull()) {
        p.fillRect(QRectF(0, 0, side, side), theme::c().raised);
    } else {
        const int edge = qMin(source.width(), source.height());
        p.drawPixmap(QRectF(0, 0, side, side), source,
                     QRect((source.width() - edge) / 2, (source.height() - edge) / 2, edge, edge));
    }
    return out;
}

QPixmap initials(const QString &name, int side, qreal dpr)
{
    // An artist with no photo yet: their first letter on a round tile.
    QPixmap out = rounded(QPixmap(), side, side / 2.0, dpr);
    QPainter p(&out);
    p.setRenderHint(QPainter::TextAntialiasing);
    QFont font;
    font.setPixelSize(side * 2 / 5);
    font.setWeight(QFont::Bold);
    p.setFont(font);
    p.setPen(theme::c().dim);
    p.drawText(QRectF(0, 0, side, side), Qt::AlignCenter, name.left(1).toUpper());
    return out;
}

QString clock(double seconds)
{
    const int s = qMax(0, int(seconds));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

} // namespace

// -- Discord -------------------------------------------------------------------

DiscordProfile::DiscordProfile(QObject *parent) : QObject(parent)
{
    QSettings settings;
    m_id = settings.value("profile/id").toString();
    m_name = settings.value("profile/name").toString();
    m_handle = settings.value("profile/handle").toString();
    m_avatarUrl = settings.value("profile/avatarUrl").toString();
    m_avatar.load(avatarPath());
    connect(&m_pipe, &QLocalSocket::connected, this, [this] {
        const QByteArray body = QJsonDocument(QJsonObject{{"v", 1}, {"client_id", kClientId}}).toJson(QJsonDocument::Compact);
        QByteArray frame(8, 0);
        qToLittleEndian<qint32>(0, frame.data());   // op 0: handshake
        qToLittleEndian<qint32>(body.size(), frame.data() + 4);
        m_pipe.write(frame + body);
    });
    connect(&m_pipe, &QLocalSocket::readyRead, this, &DiscordProfile::read);
    connect(&m_pipe, &QLocalSocket::errorOccurred, this, [this] {
        // Discord takes the first free pipe of ten; another client may hold
        // the first ones.
        if (m_pipe.state() == QLocalSocket::ConnectedState)
            return;
        if (++m_pipeNumber < 10)
            tryPipe();
    });
}

QString DiscordProfile::avatarPath()
{
    return dataFile(QStringLiteral("profile-avatar.png"));
}

void DiscordProfile::refresh()
{
    if (m_pipe.state() != QLocalSocket::UnconnectedState)
        return;
    m_pipeNumber = 0;
    tryPipe();
}

void DiscordProfile::tryPipe()
{
    m_buffer.clear();
    m_pipe.abort();
    m_pipe.connectToServer(QStringLiteral("discord-ipc-%1").arg(m_pipeNumber));
}

void DiscordProfile::read()
{
    m_buffer += m_pipe.readAll();
    if (m_buffer.size() < 8)
        return;
    const qint32 length = qFromLittleEndian<qint32>(m_buffer.constData() + 4);
    if (m_buffer.size() < 8 + length)
        return;
    const QJsonObject answer = QJsonDocument::fromJson(m_buffer.mid(8, length)).object();
    // Said hello, heard who it is: goodbye (op 2), so Discord keeps no
    // second presence for us.
    const QByteArray body = QJsonDocument(QJsonObject{{"v", 1}, {"client_id", kClientId}}).toJson(QJsonDocument::Compact);
    QByteArray frame(8, 0);
    qToLittleEndian<qint32>(2, frame.data());
    qToLittleEndian<qint32>(body.size(), frame.data() + 4);
    m_pipe.write(frame + body);
    m_pipe.flush();
    m_pipe.disconnectFromServer();

    const QJsonObject user = answer.value("data").toObject().value("user").toObject();
    if (answer.value("evt").toString() != QLatin1String("READY") || user.value("id").toString().isEmpty())
        return;
    m_id = user.value("id").toString();
    m_handle = user.value("username").toString();
    m_name = user.value("global_name").toString();
    if (m_name.isEmpty())
        m_name = m_handle;
    QSettings settings;
    settings.setValue("profile/id", m_id);
    settings.setValue("profile/name", m_name);
    settings.setValue("profile/handle", m_handle);
    emit changed();
    fetchAvatar(user.value("avatar").toString());
}

void DiscordProfile::fetchAvatar(const QString &hash)
{
    // No picture of their own: one of Discord's default ones, picked from
    // the id as Discord picks it.
    const QString url = hash.isEmpty()
        ? QStringLiteral("https://cdn.discordapp.com/embed/avatars/%1.png").arg((m_id.toULongLong() >> 22) % 6)
        : QStringLiteral("https://cdn.discordapp.com/avatars/%1/%2.png?size=256").arg(m_id, hash);
    m_avatarUrl = url;
    QSettings().setValue("profile/avatarUrl", url);
    QNetworkReply *reply = m_net.get(QNetworkRequest(QUrl(url)));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        QPixmap picture;
        if (reply->error() != QNetworkReply::NoError || !picture.loadFromData(reply->readAll()))
            return;
        m_avatar = picture;
        picture.save(avatarPath(), "PNG");
        emit changed();
    });
}

static QString keptFile(const QString &name)
{
    // Only the characters a channel id has, so it is always a file name.
    QString safe = name;
    safe.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")), QStringLiteral("_"));
    const QString dir = dataFile(QStringLiteral("pictures"));
    QDir().mkpath(dir);
    return dir + '/' + safe + QStringLiteral(".png");
}

QPixmap RemotePictures::get(const QString &url, const QString &keepAs)
{
    // The one kept on disk under its name, while there is no other: the
    // followed channels' pictures were fetched anew every time the app
    // opened, and with the network slow or down they stayed empty
    // (Batin, 2026-11-12).
    QPixmap kept;
    if (!keepAs.isEmpty()) {
        auto it = m_kept.constFind(keepAs);
        if (it == m_kept.cend()) {
            QPixmap fromDisk;
            fromDisk.load(keptFile(keepAs));
            it = m_kept.insert(keepAs, fromDisk);
        }
        kept = *it;
    }
    if (!url.startsWith(QStringLiteral("https://")))
        return kept;
    auto known = m_pictures.constFind(url);
    if (known != m_pictures.cend())
        return known->isNull() ? kept : *known;
    // A fetch that failed is asked again, but not more than every 30 s
    // (before, one failure left the picture empty until the app closed).
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_failed.contains(url) && now - m_failed.value(url) < 30000)
        return kept;
    m_pictures.insert(url, QPixmap());   // asked; empty until it arrives
    if (!keepAs.isEmpty())
        m_keepAs.insert(url, keepAs);
    // A fetch that hangs ends after 10 s as a failure, so it is tried again:
    // without a limit a stalled request stayed "asked" for good and the
    // picture never came (Batin, 2026-11-12: the followed channels' list
    // empty, the selected one a plain accent circle).
    QNetworkRequest request{QUrl(url)};
    request.setTransferTimeout(10000);
    const qint64 sent = QDateTime::currentMSecsSinceEpoch();
    QNetworkReply *reply = m_net.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, sent] {
        reply->deleteLater();
        const QString name = m_keepAs.take(url);
        QPixmap picture;
        const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        if (reply->error() != QNetworkReply::NoError || !picture.loadFromData(data)) {
            // Beside the app's other network notes.
            QFile log(QDir::temp().filePath(QStringLiteral("ghost-net.log")));
            if (log.size() > 512 * 1024)
                log.remove();
            if (log.open(QIODevice::Append | QIODevice::Text))
                log.write(QStringLiteral("%1 picture status=%2 error=%3 \"%4\" bytes=%5 %6ms %7\n")
                              .arg(QDateTime::currentDateTime().toString(Qt::ISODate))
                              .arg(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt())
                              .arg(int(reply->error())).arg(reply->errorString()).arg(data.size())
                              .arg(QDateTime::currentMSecsSinceEpoch() - sent).arg(url.left(80))
                              .toUtf8());
        }
        if (!picture.isNull()) {
            m_pictures.insert(url, picture);
            m_failed.remove(url);
            if (!name.isEmpty()) {
                m_kept.insert(name, picture);
                // The bytes as they came (JPEG, WebP...): made into a PNG
                // here, each one held the window ~100-200 ms just after
                // opening (measured, 2026-12-07). Read back, its kind is
                // told by what is in it, not by the name.
                QFile keep(keptFile(name));
                if (keep.open(QIODevice::WriteOnly))
                    keep.write(data);
            }
            emit ready(url);
        } else {
            // A stalled connection would hold every later picture too (all
            // ask the same server over one connection): the next try opens
            // a new one.
            if (reply->error() == QNetworkReply::OperationCanceledError || reply->error() == QNetworkReply::TimeoutError)
                m_net.clearConnectionCache();
            m_pictures.remove(url);
            m_failed.insert(url, QDateTime::currentMSecsSinceEpoch());
            // Asked again in a while, so the one waiting for it gets it.
            QTimer::singleShot(31000, this, [this, url] { emit ready(url); });
        }
    });
    return kept;
}

// -- listening -----------------------------------------------------------------

ListeningStats::ListeningStats()
{
    QFile file(dataFile(QStringLiteral("listening.json")));
    if (file.open(QIODevice::ReadOnly))
        m_data = QJsonDocument::fromJson(file.readAll()).object();
    if (!m_data.contains("since"))
        m_data["since"] = QDateTime::currentDateTime().toString(Qt::ISODate);
}

void ListeningStats::save() const
{
    QFile file(dataFile(QStringLiteral("listening.json")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(m_data).toJson(QJsonDocument::Compact));
}

void ListeningStats::played(const QString &title, const QString &artist, const QString &id, const QString &list, bool video)
{
    // A song is the same whether its file or its video played.
    const QString key = (artist + QStringLiteral(" - ") + title).toLower();
    const QString kind = video ? QStringLiteral("videos") : QStringLiteral("songs");
    QJsonObject songs = m_data.value(kind).toObject();
    QJsonObject song = songs.value(key).toObject();
    song["title"] = title;
    song["artist"] = artist;
    if (!id.isEmpty())
        song["id"] = id;
    song["plays"] = song.value("plays").toInt() + 1;
    songs[key] = song;
    m_data[kind] = songs;
    if (keepsHistory()) {
        QJsonArray history = compacted(m_data.value("history").toArray());
        QJsonObject entry{{"at", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"title", title},
                          {"artist", artist}, {"id", id}, {"list", list}};
        if (video)
            entry["video"] = true;
        // The same again right after: one entry, counted (×N), so a song on
        // repeat does not push the rest of the history out.
        if (!history.isEmpty() && sameEntry(history.first().toObject(), entry)) {
            QJsonObject last = history.first().toObject();
            last["times"] = qMax(1, last.value("times").toInt()) + 1;
            last["at"] = entry.value("at");
            history[0] = last;
        } else {
            history.prepend(entry);
        }
        // The last kHistoryMax plays of the last kHistoryDays days.
        const QDateTime oldest = QDateTime::currentDateTime().addDays(-kHistoryDays);
        while (!history.isEmpty() && (history.size() > kHistoryMax ||
               QDateTime::fromString(history.last().toObject().value("at").toString(), Qt::ISODate) < oldest))
            history.removeLast();
        m_data["history"] = history;
    }
    // A video's channel is not an artist one listens to.
    if (!artist.isEmpty() && !video) {
        QJsonObject artists = m_data.value("artists").toObject();
        const QString who = artist.toLower();
        QJsonObject one = artists.value(who).toObject();
        one["name"] = artist;
        one["plays"] = one.value("plays").toInt() + 1;
        artists[who] = one;
        m_data["artists"] = artists;
    }
    if (!list.isEmpty()) {
        QJsonObject lists = m_data.value("lists").toObject();
        lists[list] = lists.value(list).toInt() + 1;
        m_data["lists"] = lists;
    }
    countInYear(title, artist, id, video);
    save();
}

// The year's own counts, the ground of a yearly summary (Wrapped, Batin,
// 2026-12-05: shown some year to come, so counted from now on). On this PC
// only, like everything here; the history setting does not stop them, a
// private session does (nothing is recorded then).
void ListeningStats::countInYear(const QString &title, const QString &artist, const QString &id, bool video)
{
    const QDateTime now = QDateTime::currentDateTime();
    const QString year = QString::number(now.date().year());
    QJsonObject years = m_data.value("years").toObject();
    QJsonObject y = years.value(year).toObject();
    const QString kind = video ? QStringLiteral("videos") : QStringLiteral("songs");
    const QString key = (artist + QStringLiteral(" - ") + title).toLower();
    QJsonObject items = y.value(kind).toObject();
    QJsonObject item = items.value(key).toObject();
    item["title"] = title;
    item["artist"] = artist;
    if (!id.isEmpty())
        item["id"] = id;
    item["plays"] = item.value("plays").toInt() + 1;
    if (!item.contains("first"))
        item["first"] = now.toString(Qt::ISODate);
    items[key] = item;
    y[kind] = items;
    if (!artist.isEmpty() && !video) {
        QJsonObject artists = y.value("artists").toObject();
        QJsonObject one = artists.value(artist.toLower()).toObject();
        one["name"] = artist;
        one["plays"] = one.value("plays").toInt() + 1;
        artists[artist.toLower()] = one;
        y["artists"] = artists;
    }
    const auto bump = [&y](const char *field, const QString &at) {
        QJsonObject o = y.value(QLatin1String(field)).toObject();
        o[at] = o.value(at).toInt() + 1;
        y[QLatin1String(field)] = o;
    };
    bump("days", now.toString(QStringLiteral("MM-dd")));
    bump("hours", QString::number(now.time().hour()));
    y[video ? QStringLiteral("videoPlays") : QStringLiteral("songPlays")] =
        y.value(video ? QStringLiteral("videoPlays") : QStringLiteral("songPlays")).toInt() + 1;
    if (!y.contains("from"))
        y["from"] = now.toString(Qt::ISODate);
    years[year] = y;
    m_data["years"] = years;
}

void ListeningStats::listenedFor(int seconds, bool video)
{
    if (seconds <= 0)
        return;
    const QString year = QString::number(QDate::currentDate().year());
    QJsonObject years = m_data.value("years").toObject();
    QJsonObject y = years.value(year).toObject();
    const QString field = video ? QStringLiteral("videoSeconds") : QStringLiteral("songSeconds");
    y[field] = y.value(field).toInteger() + seconds;
    years[year] = y;
    m_data["years"] = years;
    save();
}

QJsonObject ListeningStats::year(int year) const
{
    return m_data.value("years").toObject().value(QString::number(year)).toObject();
}

bool ListeningStats::keepsHistory()
{
    return QSettings().value("history/keep", true).toBool();
}

void ListeningStats::setKeepHistory(bool on)
{
    QSettings().setValue("history/keep", on);
    if (!on)
        clearHistory();
}

void ListeningStats::clearHistory()
{
    m_data.remove("history");
    save();
}

void ListeningStats::nameChannel(const QString &id, const QString &channel)
{
    if (id.isEmpty() || channel.isEmpty())
        return;
    QJsonArray history = m_data.value("history").toArray();
    bool named = false;
    for (qsizetype i = 0; i < history.size(); ++i) {
        QJsonObject o = history[i].toObject();
        if (o.value("id").toString() != id || !o.value("video").toBool() || !o.value("artist").toString().isEmpty())
            continue;
        o["artist"] = channel;
        history[i] = o;
        named = true;
    }
    if (!named)
        return;
    m_data["history"] = history;
    save();
}

int ListeningStats::forget(const QString &id, const QString &title, const QString &artist)
{
    const auto same = [&](const QJsonObject &o) {
        return id.isEmpty() ? o.value("id").toString().isEmpty() && o.value("title").toString() == title &&
                                  o.value("artist").toString() == artist
                            : o.value("id").toString() == id;
    };
    QJsonArray kept;
    int removed = 0, songPlays = 0;
    for (const QJsonValue &v : m_data.value("history").toArray()) {
        if (same(v.toObject())) {
            ++removed;
            songPlays += !v.toObject().value("video").toBool();
        } else {
            kept.append(v);
        }
    }
    if (!removed)
        return 0;
    m_data["history"] = kept;
    // The years' counts lose them too: a play forgotten is not summed up.
    QJsonObject years = m_data.value("years").toObject();
    for (const QString &year : years.keys()) {
        QJsonObject y = years.value(year).toObject();
        for (const char *kind : {"songs", "videos"}) {
            QJsonObject all = y.value(QLatin1String(kind)).toObject();
            for (const QString &k : all.keys())
                if (same(all.value(k).toObject()) ||
                    (id.isEmpty() && k == (artist + QStringLiteral(" - ") + title).toLower()))
                    all.remove(k);
            y[QLatin1String(kind)] = all;
        }
        years[year] = y;
    }
    m_data["years"] = years;
    // The counts lose as many plays (a count kept longer than the history
    // keeps at most what the history held of it).
    const QString key = (artist + QStringLiteral(" - ") + title).toLower();
    for (const char *kind : {"songs", "videos"}) {
        QJsonObject all = m_data.value(QLatin1String(kind)).toObject();
        for (const QString &k : all.keys()) {
            QJsonObject s = all.value(k).toObject();
            if (id.isEmpty() ? k != key : s.value("id").toString() != id)
                continue;
            const int plays = s.value("plays").toInt() - removed;
            if (plays <= 0) {
                all.remove(k);
            } else {
                s["plays"] = plays;
                all[k] = s;
            }
        }
        m_data[QLatin1String(kind)] = all;
    }
    if (songPlays && !artist.isEmpty()) {
        QJsonObject artists = m_data.value("artists").toObject();
        QJsonObject one = artists.value(artist.toLower()).toObject();
        if (!one.isEmpty()) {
            const int plays = one.value("plays").toInt() - songPlays;
            if (plays <= 0) {
                artists.remove(artist.toLower());
            } else {
                one["plays"] = plays;
                artists[artist.toLower()] = one;
            }
            m_data["artists"] = artists;
        }
    }
    save();
    return removed;
}

bool ListeningStats::sameEntry(const QJsonObject &a, const QJsonObject &b)
{
    if (a.value("video").toBool() != b.value("video").toBool())
        return false;
    const QString ia = a.value("id").toString(), ib = b.value("id").toString();
    if (!ia.isEmpty() && !ib.isEmpty())
        return ia == ib;
    return a.value("title").toString().compare(b.value("title").toString(), Qt::CaseInsensitive) == 0 &&
           a.value("artist").toString().compare(b.value("artist").toString(), Qt::CaseInsensitive) == 0;
}

// Plays in a row of one song as one entry: older histories kept each.
QJsonArray ListeningStats::compacted(const QJsonArray &history)
{
    QJsonArray out;
    for (const QJsonValue &v : history) {
        const QJsonObject o = v.toObject();
        if (!out.isEmpty() && sameEntry(out.last().toObject(), o)) {
            QJsonObject newer = out.last().toObject();   // newest first: keeps its time
            newer["times"] = qMax(1, newer.value("times").toInt()) + qMax(1, o.value("times").toInt());
            out[out.size() - 1] = newer;
        } else {
            out.append(o);
        }
    }
    return out;
}

QList<ListeningStats::Entry> ListeningStats::history() const
{
    QList<Entry> out;
    for (const QJsonValue &v : m_data.value("history").toArray()) {
        const QJsonObject o = v.toObject();
        out.append({QDateTime::fromString(o.value("at").toString(), Qt::ISODate), o.value("title").toString(),
                    o.value("artist").toString(), o.value("id").toString(), o.value("list").toString(),
                    o.value("video").toBool(), qMax(1, o.value("times").toInt())});
    }
    return out;
}

void ListeningStats::sortOutVideos(const QSet<QString> &videoIds)
{
    if (m_data.value("videosApart").toBool() || videoIds.isEmpty())
        return;
    QJsonObject songs = m_data.value("songs").toObject();
    QJsonObject videos = m_data.value("videos").toObject();
    QJsonObject artists = m_data.value("artists").toObject();
    for (const QString &key : songs.keys()) {
        const QJsonObject s = songs.value(key).toObject();
        if (!videoIds.contains(s.value("id").toString()))
            continue;
        QJsonObject v = videos.value(key).toObject(s);
        if (videos.contains(key))
            v["plays"] = v.value("plays").toInt() + s.value("plays").toInt();
        videos[key] = v;
        songs.remove(key);
        // Its plays came off the channel's count as an artist too.
        const QString who = s.value("artist").toString().toLower();
        if (artists.contains(who)) {
            QJsonObject a = artists.value(who).toObject();
            const int left = a.value("plays").toInt() - s.value("plays").toInt();
            if (left > 0) {
                a["plays"] = left;
                artists[who] = a;
            } else {
                artists.remove(who);
            }
        }
    }
    m_data["songs"] = songs;
    m_data["videos"] = videos;
    m_data["artists"] = artists;
    m_data["videosApart"] = true;
    save();
}

QList<ListeningStats::Song> ListeningStats::topVideos(int count) const
{
    QList<Song> all;
    const QJsonObject videos = m_data.value("videos").toObject();
    for (auto it = videos.begin(); it != videos.end(); ++it) {
        const QJsonObject s = it.value().toObject();
        all.append({it.key(), s.value("title").toString(), s.value("artist").toString(),
                    s.value("id").toString(), s.value("plays").toInt()});
    }
    std::stable_sort(all.begin(), all.end(), [](const Song &a, const Song &b) { return a.plays > b.plays; });
    return all.mid(0, count);
}

QList<ListeningStats::Song> ListeningStats::topSongs(int count) const
{
    QList<Song> all;
    const QJsonObject songs = m_data.value("songs").toObject();
    for (auto it = songs.begin(); it != songs.end(); ++it) {
        const QJsonObject s = it.value().toObject();
        all.append({it.key(), s.value("title").toString(), s.value("artist").toString(),
                    s.value("id").toString(), s.value("plays").toInt()});
    }
    std::stable_sort(all.begin(), all.end(), [](const Song &a, const Song &b) { return a.plays > b.plays; });
    return all.mid(0, count);
}

QList<ListeningStats::Count> ListeningStats::topArtists(int count) const
{
    QList<Count> all;
    const QJsonObject artists = m_data.value("artists").toObject();
    for (const QJsonValue &v : artists)
        all.append({v.toObject().value("name").toString(), v.toObject().value("plays").toInt()});
    std::stable_sort(all.begin(), all.end(), [](const Count &a, const Count &b) { return a.plays > b.plays; });
    return all.mid(0, count);
}

QList<ListeningStats::Count> ListeningStats::topArtistsThisMonth(int count) const
{
    const QDateTime since = QDateTime::currentDateTime().addDays(-30);
    QHash<QString, Count> by;
    for (const Entry &e : history()) {
        if (e.video || e.artist.isEmpty() || e.at < since)
            continue;
        Count &c = by[e.artist.toLower()];
        c.name = e.artist;
        c.plays += e.times;
    }
    QList<Count> all = by.values();
    std::stable_sort(all.begin(), all.end(), [](const Count &a, const Count &b) { return a.plays > b.plays; });
    return all.mid(0, count);
}

QList<ListeningStats::Count> ListeningStats::topLists(int count) const
{
    QList<Count> all;
    const QJsonObject lists = m_data.value("lists").toObject();
    for (auto it = lists.begin(); it != lists.end(); ++it)
        all.append({it.key(), it.value().toInt()});
    std::stable_sort(all.begin(), all.end(), [](const Count &a, const Count &b) { return a.plays > b.plays; });
    return all.mid(0, count);
}

QDateTime ListeningStats::since() const
{
    return QDateTime::fromString(m_data.value("since").toString(), Qt::ISODate);
}

bool ListeningStats::empty() const
{
    return m_data.value("songs").toObject().isEmpty() && m_data.value("videos").toObject().isEmpty();
}

// -- page ----------------------------------------------------------------------

ProfilePage::ProfilePage(QWidget *parent) : QWidget(parent)
{
    setObjectName("home");

    // The card at the top, Discord's: round avatar, name, @handle.
    m_avatar = new QLabel;
    m_avatar->setFixedSize(132, 132);
    auto *kicker = new QLabel("PROFILE");
    kicker->setObjectName("kicker");
    m_name = new QLabel;
    m_name->setObjectName("profileName");
    m_info = new QLabel;
    m_info->setObjectName("statLabel");
    auto *who = new QVBoxLayout;
    who->setSpacing(2);
    who->addStretch();
    who->addWidget(kicker);
    who->addWidget(m_name);
    who->addWidget(m_info);
    who->addStretch();
    // The card sits on the user's banner, when one is set (Discord's own is
    // not given to apps, so it is picked here: right-click > Change banner).
    m_head = new BannerHead;
    m_head->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_head, &QWidget::customContextMenuRequested, this, [this](const QPoint &at) {
        if (onBannerMenu)
            onBannerMenu(m_head->mapToGlobal(at));
    });
    auto *head = new QHBoxLayout(m_head);
    head->setContentsMargins(0, 0, 0, 0);
    head->setSpacing(24);
    head->addWidget(m_avatar);
    head->addLayout(who, 1);
    // The yearly summary, while it is open (wrapped.h).
    m_wrapped = new QPushButton;
    m_wrapped->setObjectName("primary");
    m_wrapped->setCursor(Qt::PointingHandCursor);
    m_wrapped->hide();
    connect(m_wrapped, &QPushButton::clicked, this, [this] {
        if (onWrapped)
            onWrapped();
    });
    head->addWidget(m_wrapped, 0, Qt::AlignBottom);

    // A song of the user's choosing, and a few of its lines, under the card
    // (Batin, 2026-12-05): set from a song's menu and from the lyrics.
    m_featured = new QWidget;
    m_featured->setObjectName("statCard");
    m_featured->setAttribute(Qt::WA_StyledBackground);
    m_featured->setCursor(Qt::PointingHandCursor);
    m_featured->installEventFilter(this);
    m_featured->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_featured, &QWidget::customContextMenuRequested, this, [this](const QPoint &at) {
        if (onFeaturedMenu)
            onFeaturedMenu(m_featured->mapToGlobal(at));
    });
    m_featuredCover = new QLabel;
    m_featuredCover->setFixedSize(76, 76);
    auto *featuredKicker = new QLabel(QStringLiteral("ON MY PROFILE"));
    featuredKicker->setObjectName("kicker");
    m_featuredTitle = new QLabel;
    m_featuredTitle->setObjectName("videoTitle");
    m_featuredArtist = new QLabel;
    m_featuredArtist->setObjectName("videoChannel");
    m_featuredLines = new QLabel;
    m_featuredLines->setObjectName("featuredLines");
    m_featuredLines->setWordWrap(true);
    QFont quote = m_featuredLines->font();
    quote.setItalic(true);
    quote.setPointSizeF(quote.pointSizeF() * 1.15);
    m_featuredLines->setFont(quote);
    auto *featuredText = new QVBoxLayout;
    featuredText->setSpacing(2);
    featuredText->addWidget(featuredKicker);
    featuredText->addWidget(m_featuredTitle);
    featuredText->addWidget(m_featuredArtist);
    featuredText->addSpacing(4);
    featuredText->addWidget(m_featuredLines);
    auto *featured = new QHBoxLayout(m_featured);
    featured->setContentsMargins(14, 12, 18, 12);
    featured->setSpacing(16);
    featured->addWidget(m_featuredCover, 0, Qt::AlignTop);
    featured->addLayout(featuredText, 1);
    m_featured->hide();

    // What friends see on Discord, here too.
    m_nowCard = new QWidget;
    m_nowCard->setObjectName("statCard");
    m_nowCard->setAttribute(Qt::WA_StyledBackground);
    m_nowCard->setCursor(Qt::PointingHandCursor);
    m_nowCard->installEventFilter(this);
    m_nowCover = new QLabel;
    m_nowCover->setFixedSize(76, 76);
    m_nowKicker = new QLabel;
    m_nowKicker->setObjectName("kicker");
    m_nowTitle = new QLabel;
    m_nowTitle->setObjectName("videoTitle");
    m_nowArtist = new QLabel;
    m_nowArtist->setObjectName("videoChannel");
    m_nowFrom = new QLabel;
    m_nowFrom->setObjectName("statLabel");
    auto *nowText = new QVBoxLayout;
    nowText->setSpacing(2);
    nowText->addWidget(m_nowKicker);
    nowText->addWidget(m_nowTitle);
    nowText->addWidget(m_nowArtist);
    nowText->addWidget(m_nowFrom);
    auto *now = new QHBoxLayout(m_nowCard);
    now->setContentsMargins(14, 12, 18, 12);
    now->setSpacing(16);
    now->addWidget(m_nowCover);
    now->addLayout(nowText, 1);

    auto section = [](const QString &text) {
        auto *label = new QLabel(text);
        label->setObjectName("sectionTitle");
        return label;
    };
    m_artistsTitle = section("Top artists this month");
    m_artists = new QHBoxLayout;
    m_artists->setSpacing(18);
    m_songsTitle = section("Top songs");
    m_songs = new QVBoxLayout;
    m_songs->setSpacing(4);
    m_videosTitle = section("Top videos");
    m_videos = new QVBoxLayout;
    m_videos->setSpacing(4);
    m_listsTitle = section("Most played playlists");
    // The last plays, songs and videos together, newest first.
    m_historyTitle = section("History");
    m_history = new QVBoxLayout;
    m_history->setSpacing(2);
    m_historyNote = new QLabel;
    m_historyNote->setObjectName("statLabel");
    m_historyNote->setWordWrap(true);
    m_historyMore = new QPushButton("Show more");
    m_historyMore->setObjectName("link");
    m_historyMore->setCursor(Qt::PointingHandCursor);
    connect(m_historyMore, &QPushButton::clicked, this, [this] {
        if (onMoreHistory)
            onMoreHistory();
    });
    m_listsBox = new QVBoxLayout;
    m_listsBox->setContentsMargins(0, 0, 0, 0);
    m_since = new QLabel;
    m_since->setObjectName("statLabel");
    m_since->setWordWrap(true);

    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(28, 22, 28, 16);
    box->setSpacing(12);
    box->addWidget(m_head);
    box->addSpacing(6);
    box->addWidget(m_featured);
    box->addWidget(m_nowCard);
    box->addSpacing(8);
    box->addWidget(m_artistsTitle);
    box->addLayout(m_artists);
    // Top songs and Top videos are left for the yearly summary (Batin,
    // 2026-12-05): the counts stay, kept on this PC, the lists are not shown.
    m_songsTitle->hide();
    m_videosTitle->hide();
    box->addWidget(m_listsTitle);
    box->addLayout(m_listsBox);
    box->addWidget(m_historyTitle);
    box->addWidget(m_historyNote);
    box->addLayout(m_history);
    box->addWidget(m_historyMore, 0, Qt::AlignLeft);
    box->addWidget(m_since);
    box->addStretch();
    setIdle();
}

void ProfilePage::setUser(const QString &name, const QString &handle, const QPixmap &avatar, const QString &counts)
{
    m_avatar->setPixmap(avatar.isNull() ? initials(name, 132, devicePixelRatioF())
                                        : rounded(avatar, 132, 66, devicePixelRatioF()));
    m_name->setText(name);
    m_info->setText(handle.isEmpty() ? counts : QStringLiteral("@") + handle + QStringLiteral("  ·  ") + counts);
}

void ProfilePage::setListening(const QPixmap &cover, const QString &title, const QString &artist,
                               const QString &list, bool paused)
{
    m_nowCover->setPixmap(rounded(cover, 76, 8, devicePixelRatioF()));
    m_nowKicker->setText(paused ? QStringLiteral("PAUSED") : QStringLiteral("LISTENING NOW"));
    m_nowTitle->setText(title);
    m_nowArtist->setText(artist);
    m_nowArtist->setVisible(!artist.isEmpty());
    m_nowList = list;
    m_nowPaused = paused;
    m_nowFrom->setText(list.isEmpty() ? QString() : QStringLiteral("from ") + list);
    m_nowFrom->setVisible(!list.isEmpty());
}

void ProfilePage::setPosition(double seconds, double duration)
{
    // "from IşıklarımOl  ·  1:23 / 3:08"
    QString text = m_nowList.isEmpty() ? QString() : QStringLiteral("from ") + m_nowList;
    if (duration > 0)
        text += (text.isEmpty() ? QString() : QStringLiteral("  ·  ")) + clock(seconds) + QStringLiteral(" / ") + clock(duration);
    m_nowFrom->setText(text);
    m_nowFrom->setVisible(!text.isEmpty());
}

void ProfilePage::setIdle()
{
    m_nowCover->setPixmap(rounded(QPixmap(), 76, 8, devicePixelRatioF()));
    m_nowKicker->setText(QStringLiteral("LISTENING NOW"));
    m_nowTitle->setText(QStringLiteral("Nothing is playing"));
    m_nowArtist->hide();
    m_nowList.clear();
    m_nowFrom->hide();
}

void ProfilePage::setTopArtists(const QList<Artist> &artists)
{
    while (QLayoutItem *item = m_artists->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const qreal dpr = devicePixelRatioF();
    for (const Artist &a : artists) {
        auto *tile = new QWidget;
        auto *photo = new QLabel;
        photo->setFixedSize(120, 120);
        photo->setPixmap(a.photo.isNull() ? initials(a.name, 120, dpr) : rounded(a.photo, 120, 60, dpr));
        auto *name = new QLabel(a.name);
        name->setObjectName("tileName");
        name->setFixedWidth(120);
        name->setText(name->fontMetrics().elidedText(a.name, Qt::ElideRight, 120));
        // No count: how much is the Wrapped's to tell (Batin, 2026-12-05).
        auto *plays = new QLabel(QStringLiteral("Artist"));
        plays->setObjectName("statLabel");
        auto *box = new QVBoxLayout(tile);
        box->setContentsMargins(0, 0, 0, 0);
        box->setSpacing(4);
        box->addWidget(photo);
        box->addWidget(name);
        box->addWidget(plays);
        m_artists->addWidget(tile);
    }
    m_artists->addStretch();
    m_artistsTitle->setVisible(!artists.isEmpty());
}

namespace {

// A small X in a circle that shows under the mouse.
class RoundCross : public QAbstractButton {
public:
    RoundCross()
    {
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        const int side = qRound(26 * theme::zoom());
        setFixedSize(side, side);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -1);
        if (underMouse() || isDown()) {
            p.setPen(Qt::NoPen);
            p.setBrush(isDown() ? theme::c().line : theme::c().raised);
            p.drawEllipse(box);
        }
        const qreal arm = box.width() * 0.17;
        p.setPen(QPen(underMouse() ? theme::c().textBright : theme::c().muted, 1.4, Qt::SolidLine, Qt::RoundCap));
        const QPointF c = box.center();
        p.drawLine(c + QPointF(-arm, -arm), c + QPointF(arm, arm));
        p.drawLine(c + QPointF(arm, -arm), c + QPointF(-arm, arm));
    }
};

void clearLayout(QLayout *layout)
{
    while (QLayoutItem *item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

} // namespace

void ProfilePage::setTopSongs(const QList<Song> &)
{
    // Not shown since 1.7: kept for the yearly summary.
}

void ProfilePage::setTopVideos(const QList<Song> &)
{
}

qreal ProfilePage::bannerAspect() const
{
    // At least 230 high when it has a banner (setBanner), the card's width.
    const int w = qMax(m_head->width(), 600);
    return qBound(2.0, qreal(w) / 230.0, 8.0);
}

void ProfilePage::setBanner(const QPixmap &banner)
{
    m_head->banner = banner;
    m_head->setContentsMargins(banner.isNull() ? QMargins() : QMargins(28, 28, 28, 28));
    m_head->setMinimumHeight(banner.isNull() ? 0 : 230);
    m_head->update();
}

void ProfilePage::setFeatured(const QPixmap &cover, const QString &title, const QString &artist, const QString &lines)
{
    m_featured->setVisible(!title.isEmpty());
    if (title.isEmpty())
        return;
    m_featuredCover->setPixmap(rounded(cover, 76, 8, devicePixelRatioF()));
    m_featuredTitle->setText(title);
    m_featuredArtist->setText(artist);
    m_featuredLines->setText(lines.isEmpty() ? QString() : QStringLiteral("\u201C") + lines + QStringLiteral("\u201D"));
    m_featuredLines->setVisible(!lines.isEmpty());
}

void ProfilePage::setWrapped(int year)
{
    m_wrapped->setVisible(year > 0);
    m_wrapped->setText(QStringLiteral("Your %1 Wrapped").arg(year));
}

void BannerHead::paintEvent(QPaintEvent *)
{
    if (banner.isNull())
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF box = rect();
    QPainterPath clip;
    clip.addRoundedRect(box, 12, 12);
    p.setClipPath(clip);
    // Filled, as a CSS cover: the middle of the picture, cut to the card.
    const QSizeF picture = banner.deviceIndependentSize();
    const qreal scale = qMax(box.width() / picture.width(), box.height() / picture.height());
    const QSizeF drawn = picture * scale;
    p.drawPixmap(QRectF(box.center().x() - drawn.width() / 2, box.center().y() - drawn.height() / 2,
                        drawn.width(), drawn.height()), banner, QRectF(QPointF(0, 0), banner.size()));
    // Darker at the left, where the name is, so it reads on any picture.
    QLinearGradient shade(box.topLeft(), box.topRight());
    shade.setColorAt(0, QColor(0, 0, 0, 170));
    shade.setColorAt(0.6, QColor(0, 0, 0, 90));
    shade.setColorAt(1, QColor(0, 0, 0, 30));
    p.fillRect(box, shade);
}

void ProfilePage::setHistory(const QList<Played> &plays, bool more, bool keeping)
{
    clearLayout(m_history);
    const qreal dpr = devicePixelRatioF();
    for (int i = 0; i < plays.size(); ++i) {
        const Played &p = plays[i];
        auto *row = new QWidget;
        auto *cover = new QLabel;
        cover->setFixedSize(40, 40);
        cover->setPixmap(rounded(p.cover, 40, 5, dpr));
        auto *title = new QLabel(p.title);
        auto *sub = new QLabel(p.subtitle);
        sub->setObjectName("statLabel");
        auto *text = new QVBoxLayout;
        text->setSpacing(0);
        text->addWidget(title);
        text->addWidget(sub);
        auto *when = new QLabel(p.when);
        when->setObjectName("statLabel");
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(4, 2, 12, 2);
        line->setSpacing(12);
        line->addWidget(cover);
        line->addLayout(text, 1);
        if (p.video) {
            auto *kind = new QLabel(QStringLiteral("Video"));
            kind->setObjectName("statLabel");
            line->addWidget(kind);
        }
        line->addWidget(when);
        // Remove from history (Batin, 2026-11-21): every play of it. Drawn,
        // so its hover is a circle (the sheet's radius left a square).
        auto *forget = new RoundCross;
        forget->setToolTip(QStringLiteral("Remove from history"));
        connect(forget, &QAbstractButton::clicked, this, [this, i] { if (onForget) onForget(i); });
        line->addWidget(forget);
        m_history->addWidget(row);
    }
    m_historyNote->setText(keeping ? (plays.isEmpty() ? QStringLiteral("What you play shows up here.") : QString())
                                   : QStringLiteral("History is off. Turn it on in Settings > Privacy."));
    m_historyNote->setVisible(!m_historyNote->text().isEmpty());
    m_historyMore->setVisible(more);
}

void ProfilePage::fillRanked(QVBoxLayout *into, const QList<Song> &songs)
{
    clearLayout(into);
    const qreal dpr = devicePixelRatioF();
    int number = 0;
    for (const Song &s : songs) {
        auto *row = new QWidget;
        auto *place = new QLabel(QString::number(++number));
        place->setObjectName("statLabel");
        place->setFixedWidth(22);
        place->setAlignment(Qt::AlignCenter);
        auto *cover = new QLabel;
        cover->setFixedSize(44, 44);
        cover->setPixmap(rounded(s.cover, 44, 5, dpr));
        auto *title = new QLabel(s.title);
        auto *artist = new QLabel(s.artist);
        artist->setObjectName("statLabel");
        auto *text = new QVBoxLayout;
        text->setSpacing(0);
        text->addWidget(title);
        text->addWidget(artist);
        auto *plays = new QLabel(s.plays == 1 ? QStringLiteral("1 play") : QStringLiteral("%1 plays").arg(s.plays));
        plays->setObjectName("statLabel");
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(4, 2, 12, 2);
        line->setSpacing(12);
        line->addWidget(place);
        line->addWidget(cover);
        line->addLayout(text, 1);
        line->addWidget(plays);
        into->addWidget(row);
    }
}

void ProfilePage::setListsShelf(QListWidget *shelf)
{
    m_listsBox->addWidget(shelf);
}

void ProfilePage::setListsVisible(bool visible)
{
    m_listsTitle->setVisible(visible);
    for (int i = 0; i < m_listsBox->count(); ++i)
        if (QWidget *w = m_listsBox->itemAt(i)->widget())
            w->setVisible(visible);
}

void ProfilePage::setSince(const QDateTime &since, bool empty)
{
    const QString date = QLocale().toString(since.date(), QLocale::LongFormat);
    m_since->setText(empty
        ? QStringLiteral("Your top artists and songs show here once you listen: a song counts after 30 seconds of it.")
        : QStringLiteral("Counted since %1. A song counts after 30 seconds of it.").arg(date));
}

bool ProfilePage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_nowCard && event->type() == QEvent::MouseButtonRelease && onOpenPlaying)
        onOpenPlaying();
    if (watched == m_featured && event->type() == QEvent::MouseButtonRelease && onPlayFeatured &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton)
        onPlayFeatured();
    return QWidget::eventFilter(watched, event);
}
