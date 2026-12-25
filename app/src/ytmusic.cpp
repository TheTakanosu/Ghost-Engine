#include "ytmusic.h"

#include <climits>

#include <memory>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QSettings>
#include <QTimer>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif
#include <QNetworkReply>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>
#include <QXmlStreamReader>

namespace ytmusic {

namespace {

// The filters YouTube Music's own search tabs send.
QString filterFor(Kind kind)
{
    switch (kind) {
    case Kind::Song:     return QStringLiteral("EgWKAQIIAWoKEAoQCRADEAQQBQ==");
    case Kind::Video:    return QStringLiteral("EgWKAQIQAWoKEAoQCRADEAQQBQ==");
    case Kind::Playlist: return QStringLiteral("EgeKAQQoAEABagoQChAJEAMQBBAF");   // community playlists
    case Kind::Artist:   return QStringLiteral("EgWKAQIgAWoKEAoQCRADEAQQBQ==");
    case Kind::Album:    return QStringLiteral("EgWKAQIYAWoKEAoQCRADEAQQBQ==");
    }
    return {};
}

// Every object under `key`, wherever it sits in the answer, in order.
void collect(const QJsonValue &value, const QString &key, QVector<QJsonObject> &out)
{
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (it.key() == key && it.value().isObject())
                out << it.value().toObject();
            else
                collect(it.value(), key, out);
        }
    } else if (value.isArray()) {
        for (const QJsonValue &v : value.toArray())
            collect(v, key, out);
    }
}

QVector<QJsonObject> all(const QJsonValue &value, const QString &key)
{
    QVector<QJsonObject> out;
    collect(value, key, out);
    return out;
}

QJsonObject first(const QJsonValue &value, const QString &key)
{
    const QVector<QJsonObject> found = all(value, key);
    return found.isEmpty() ? QJsonObject() : found.first();
}

QString runs(const QJsonValue &text)
{
    QString out;
    for (const QJsonValue &run : text.toObject().value("runs").toArray())
        out += run.toObject().value("text").toString();
    if (out.isEmpty())
        out = text.toObject().value("simpleText").toString();
    return out;
}

// The smallest picture under a thumbnail object that is still sharp in a
// row (120 px or more), else the largest there is. The largest were 1000 px
// squares, scaled down at every frame of a scroll: the search page stuttered.
QString picture(const QJsonValue &thumbnail)
{
    QString url, largest;
    int best = 0, most = 0;
    const std::function<void(const QJsonValue &)> walk = [&](const QJsonValue &v) {
        if (v.isObject()) {
            const QJsonObject o = v.toObject();
            if (o.value("url").isString()) {
                const int w = o.value("width").toInt();
                if (w >= 120 && (best == 0 || w < best)) {
                    best = w;
                    url = o.value("url").toString();
                }
                if (w >= most) {
                    most = w;
                    largest = o.value("url").toString();
                }
            }
            for (const QJsonValue &child : o)
                walk(child);
        } else if (v.isArray()) {
            for (const QJsonValue &child : v.toArray())
                walk(child);
        }
    };
    walk(thumbnail);
    return url.isEmpty() ? largest : url;
}

bool isDuration(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^\\d{1,2}(:\\d{2}){1,2}$"));
    return re.match(s).hasMatch();
}

QStringList parts(const QString &line)
{
    QStringList out;
    for (const QString &p : line.split(QStringLiteral(" • ")))
        if (!p.trimmed().isEmpty())
            out << p.trimmed();
    // The unfiltered search puts the kind first ("Song • Duman • ...").
    static const QStringList kinds{"Song", "Video", "Playlist", "Artist", "Album", "Single", "EP", "Episode"};
    if (out.size() > 1 && kinds.contains(out.first()))
        out.removeFirst();
    return out;
}

// One row of a search shelf or a playlist page.
Item fromListItem(const QJsonObject &row, Kind kind)
{
    Item item;
    item.kind = kind;
    QStringList columns;
    for (const QJsonValue &c : row.value("flexColumns").toArray())
        columns << runs(c.toObject().value("musicResponsiveListItemFlexColumnRenderer").toObject().value("text"));
    for (const QJsonValue &c : row.value("fixedColumns").toArray()) {
        const QString fixed = runs(c.toObject().value("musicResponsiveListItemFixedColumnRenderer").toObject().value("text"));
        if (isDuration(fixed))
            item.duration = fixed;
    }
    item.title = columns.value(0);
    item.thumbnail = picture(row.value("thumbnail"));

    item.id = row.value("playlistItemData").toObject().value("videoId").toString();
    if (item.id.isEmpty())
        item.id = first(row.value("overlay"), "watchEndpoint").value("videoId").toString();
    if (opensPage(kind)) {
        QString browse = row.value("navigationEndpoint").toObject().value("browseEndpoint").toObject().value("browseId").toString();
        if (browse.startsWith(QLatin1String("VL")))
            browse = browse.mid(2);
        item.id = browse;
    }

    QStringList line = parts(columns.value(1));
    for (int i = line.size() - 1; i >= 0; --i)
        if (isDuration(line[i])) {
            if (item.duration.isEmpty())
                item.duration = line[i];
            line.removeAt(i);
        }
    switch (kind) {
    case Kind::Song:
        item.artist = line.value(0);
        // A search row is "artist • album"; a playlist page has the album
        // in a column of its own.
        item.album = line.size() > 1 ? line.value(1) : columns.value(2);
        if (columns.size() > 2 && columns.value(2).contains(QLatin1String("plays")))
            item.extra = columns.value(2);
        if (item.album == item.extra)
            item.album.clear();
        break;
    case Kind::Video:
        item.artist = line.value(0);
        item.extra = line.value(1);
        break;
    case Kind::Playlist:
    case Kind::Artist:
    case Kind::Album:
        item.artist = line.value(0);
        item.extra = line.size() > 1 ? line.last() : QString();
        break;
    }
    return item;
}

} // namespace

QString Item::lineTitle() const
{
    if (kind == Kind::Video || artist.isEmpty())
        return title;
    return artist + QStringLiteral(" - ") + title;
}

QString Item::target() const
{
    return QStringLiteral("https://www.youtube.com/watch?v=") + id;
}

QString playlistIdIn(const QString &text)
{
    const QUrl url(text.trimmed());
    if (!url.isValid() || !url.host().contains(QLatin1String("youtu")))
        return {};
    const QString list = QUrlQuery(url).queryItemValue("list");
    // Mixes ("RD..." made from a song, a channel or "My mix") are made per
    // viewer and cannot be read as a list; YouTube Music's own playlists
    // ("RDCLAK...") also start with RD and can.
    const bool mix = list.startsWith(QLatin1String("RD")) && !list.startsWith(QLatin1String("RDCLAK"));
    return mix ? QString() : list;
}

QString videoIdIn(const QString &text)
{
    const QUrl url(text.trimmed());
    if (!url.isValid() || !url.host().contains(QLatin1String("youtu")))
        return {};
    QString id = QUrlQuery(url).queryItemValue("v");
    if (id.isEmpty() && url.host().contains(QLatin1String("youtu.be")))
        id = url.path().mid(1);
    if (id.isEmpty() && url.path().startsWith(QLatin1String("/shorts/")))
        id = url.path().mid(8);
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_-]{11}$"));
    return valid.match(id).hasMatch() ? id : QString();
}

QString searchRegion()
{
    const QString picked = QSettings().value("search/region").toString();
    if (picked.size() == 2)
        return picked.toUpper();
    const QString windows = windowsRegion();
    return !windows.isEmpty() ? windows : QLocale::territoryToCode(QLocale::system().territory());
}

QString windowsRegion()
{
#ifdef Q_OS_WIN
    wchar_t geo[16] = {};
    if (GetUserDefaultGeoName(geo, 16) > 0) {
        const QString code = QString::fromWCharArray(geo);
        if (code.size() == 2 && code.at(0).isLetter())   // UN codes like "001" are not countries
            return code.toUpper();
    }
#endif
    return {};
}

Client::Client(QObject *parent) : QObject(parent)
{
    connect(&m_probe, &QTimer::timeout, this, [this] {
        if (++m_probes == 12)
            m_probe.setInterval(20000);
        if (m_probes > 100) {
            m_probe.stop();
            return;
        }
        QNetworkRequest request(QUrl(QStringLiteral("https://www.youtube.com/generate_204")));
        request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0");
        request.setTransferTimeout(4000);
        QNetworkReply *reply = m_net.get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            if (reply->error() == QNetworkReply::NoError && m_unreachable) {
                m_net.clearConnectionCache();
                setUnreachable(false);
            }
        });
    });
}

void Client::post(const QString &endpoint, const QJsonObject &body, std::function<void(const QJsonObject &)> done,
                  bool youtube, int attempt)
{
    const bool retry = attempt > 0;
    // YouTube Music and YouTube answer the same interface, each to its own
    // web client.
    const QString host = youtube ? QStringLiteral("www.youtube.com") : QStringLiteral("music.youtube.com");
    QNetworkRequest request(QUrl(QStringLiteral("https://%1/youtubei/v1/%2?prettyPrint=false").arg(host, endpoint)));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Origin", ("https://" + host).toLatin1());
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0");
    // A request that breaks or gets no answer is tried once more on a fresh
    // connection (a tunnel can drop one); the first try waits less.
    request.setTransferTimeout(retry ? 15000 : 8000);
    QJsonObject client = youtube
        ? QJsonObject{{"clientName", "WEB"}, {"clientVersion", "2.20251101.00.00"}, {"hl", "en"}}
        : QJsonObject{{"clientName", "WEB_REMIX"}, {"clientVersion", "1.20241023.01.00"}, {"hl", "en"}};
    if (!m_region.isEmpty())
        client.insert("gl", m_region);
    QJsonObject full = body;
    full.insert("context", QJsonObject{{"client", client}});
    QNetworkReply *reply = m_net.post(request, QJsonDocument(full).toJson(QJsonDocument::Compact));
    const qint64 sent = QDateTime::currentMSecsSinceEpoch();
    connect(reply, &QNetworkReply::finished, this, [this, reply, endpoint, body, done, youtube, attempt, retry, sent] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        const QJsonObject answer = QJsonDocument::fromJson(data).object();
        // A short note of what went wrong, beside mpv's log: a request
        // that failed, or came back with nothing in it.
        if (reply->error() != QNetworkReply::NoError || answer.isEmpty()) {
            QFile log(QDir::temp().filePath(QStringLiteral("ghost-net.log")));
            if (log.size() > 512 * 1024)
                log.remove();
            if (log.open(QIODevice::Append | QIODevice::Text))
                log.write(QStringLiteral("%1 %2 %3 status=%4 error=%5 \"%6\" bytes=%7 %8ms%9\n")
                              .arg(QDateTime::currentDateTime().toString(Qt::ISODate), youtube ? "yt" : "ytm", endpoint)
                              .arg(status).arg(int(reply->error())).arg(reply->errorString()).arg(data.size())
                              .arg(QDateTime::currentMSecsSinceEpoch() - sent).arg(retry ? QStringLiteral(" retry %1").arg(attempt) : QString())
                              .toUtf8());
        }
        if (reply->error() == QNetworkReply::NoError) {
            setUnreachable(false);
            done(answer);
            return;
        }
        // A server's own "no" (4xx/5xx) is not tried again; a connection
        // that broke or never answered is, once at once, on a new one.
        if (!retry && status == 0) {
            m_net.clearConnectionCache();
            post(endpoint, body, done, youtube, 1);
            return;
        }
        // A network that is not there yet (the computer just started, a
        // tunnel coming up) fails in milliseconds: two more tries, 2 and 4 s
        // later. A request that waited for its timeout is not waited on again.
        const qint64 took = QDateTime::currentMSecsSinceEpoch() - sent;
        if (status == 0 && attempt < 3 && took < 3000) {
            QTimer::singleShot(2000 * attempt, this, [this, endpoint, body, done, youtube, attempt] {
                m_net.clearConnectionCache();
                post(endpoint, body, done, youtube, attempt + 1);
            });
            return;
        }
        setUnreachable(status == 0);
        done(QJsonObject());
    });
}

void Client::setUnreachable(bool off)
{
    const bool was = m_unreachable;
    m_unreachable = off;
    if (!off) {
        m_probe.stop();
        if (was)
            emit online();
        return;
    }
    if (m_probe.isActive())
        return;
    // Every 5 s for the first minute, then every 20 s; after half an hour
    // it is left to a click on "try again".
    m_probes = 0;
    m_probe.setInterval(5000);
    m_probe.start();
}

namespace {

QVector<Item> videoRows(const QJsonObject &answer)
{
    QVector<Item> items;
    for (const QJsonObject &row : all(answer, "videoRenderer")) {
        Item item;
        item.kind = Kind::Video;
        item.id = row.value("videoId").toString();
        item.title = runs(row.value("title"));
        item.artist = runs(row.value("ownerText"));
        item.channelId = first(row.value("ownerText"), "browseEndpoint").value("browseId").toString();
        item.avatar = picture(first(row, "channelThumbnailWithLinkRenderer").value("thumbnail"));
        item.duration = runs(row.value("lengthText"));   // empty for a live stream
        QStringList extra;
        for (const char *key : {"shortViewCountText", "publishedTimeText"}) {
            const QString text = runs(row.value(key));
            if (!text.isEmpty())
                extra << text;
        }
        item.extra = extra.join(QStringLiteral("  •  "));
        item.thumbnail = picture(row.value("thumbnail"));
        if (!item.id.isEmpty() && !item.title.isEmpty())
            items << item;
    }
    return items;
}

} // namespace

void Client::topVideos(const QString &query, Of of, std::function<void(QVector<Item>)> done)
{
    const QString filter = of == Of::Month ? QStringLiteral("EgQIBBAB") : of == Of::Week ? QStringLiteral("EgQIAxAB")
                                                                                         : QStringLiteral("CAMSBAgDEAE=");
    post("search", {{"query", query}, {"params", filter}}, [done](const QJsonObject &answer) { done(videoRows(answer)); }, true);
}

void Client::searchYouTube(const QString &query, const QString &next,
                           std::function<void(QVector<Item>, QString)> done)
{
    // A new search (no token) makes the answers of the older ones nothing.
    if (next.isEmpty())
        ++m_youtubeSerial;
    const int serial = m_youtubeSerial;
    // "EgIQAQ==" is YouTube's own "Type: Video" filter: no channels, no
    // playlists, no Shorts shelves in between.
    const QJsonObject body = next.isEmpty() ? QJsonObject{{"query", query}, {"params", "EgIQAQ=="}}
                                            : QJsonObject{{"continuation", next}};
    post("search", body, [this, serial, done](const QJsonObject &answer) {
        if (serial != m_youtubeSerial)
            return;
        const QVector<Item> items = videoRows(answer);
        done(items, first(answer, "continuationCommand").value("token").toString());
    }, true);
}

void Client::search(const QString &query, Kind kind, std::function<void(QVector<Item>)> done)
{
    if (kind == Kind::Song)
        ++m_searchSerial;   // songs are asked first: one search, one serial
    const int serial = m_searchSerial;
    post("search", {{"query", query}, {"params", filterFor(kind)}}, [this, kind, serial, done](const QJsonObject &answer) {
        if (serial != m_searchSerial)
            return;
        QVector<Item> items;
        for (const QJsonObject &row : all(answer, "musicResponsiveListItemRenderer")) {
            Item item = fromListItem(row, kind);
            if (!item.id.isEmpty() && !item.title.isEmpty())
                items << item;
        }
        done(items);
    });
}

namespace {

// One video in YouTube's newer "lockup" rows (a watch page's side list, a
// channel's videos). `channelLine`: its first line is the channel's name,
// as beside a video; a channel's own page has only views and age.
Item lockupItem(const QJsonObject &row, bool channelLine)
{
    Item item;
    item.kind = Kind::Video;
    if (row.value("contentType").toString() != QLatin1String("LOCKUP_CONTENT_TYPE_VIDEO"))
        return item;
    item.id = row.value("contentId").toString();
    const QJsonObject meta = first(row.value("metadata"), "lockupMetadataViewModel");
    item.title = meta.value("title").toObject().value("content").toString();
    const QJsonArray lines = first(meta, "contentMetadataViewModel").value("metadataRows").toArray();
    // A single line is views and age only: gokalaf's "ÖĞRENCİ İŞİ: HARBİYE"
    // came with no channel line, and "1 day ago" stood in for its channel
    // on the video page (Batin, 2026-12-11).
    channelLine = channelLine && lines.size() >= 2;
    QStringList extra;
    for (int i = 0; i < lines.size(); ++i) {
        for (const QJsonValue &part : lines[i].toObject().value("metadataParts").toArray()) {
            QString text = part.toObject().value("text").toObject().value("content").toString();
            if (text.isEmpty())
                continue;
            if (channelLine && i == 0) {
                if (item.artist.isEmpty())
                    item.artist = text;
                continue;
            }
            // "98K" says "98 thousand views" to a screen reader.
            if (part.toObject().value("accessibilityLabel").toString().endsWith(QLatin1String("views")) &&
                !text.endsWith(QLatin1String("views")))
                text += QStringLiteral(" views");
            extra << text;
        }
    }
    item.extra = extra.join(QStringLiteral("  \u2022  "));
    item.duration = first(row.value("contentImage"), "thumbnailBadgeViewModel").value("text").toString();
    item.channelId = first(row.value("metadata"), "browseEndpoint").value("browseId").toString();
    item.avatar = picture(first(row.value("metadata"), "avatarViewModel").value("image"));
    return item;
}

} // namespace

namespace {

// The first continuationCommand's token under a value: a reply list's, or
// the way on at the end of a page.
QString tokenIn(const QJsonValue &value)
{
    return first(value, "continuationCommand").value("token").toString();
}

Comment commentFrom(const QJsonObject &entity)
{
    const QJsonObject p = entity.value("properties").toObject();
    const QJsonObject author = entity.value("author").toObject();
    const QJsonObject toolbar = entity.value("toolbar").toObject();
    Comment c;
    c.author = author.value("displayName").toString();
    c.channelId = author.value("channelId").toString();
    c.avatar = author.value("avatarThumbnailUrl").toString();
    c.creator = author.value("isCreator").toBool();
    c.text = p.value("content").toObject().value("content").toString();
    c.published = p.value("publishedTime").toString();
    c.likes = toolbar.value("likeCountNotliked").toString().trimmed();
    c.replies = toolbar.value("replyCount").toString().trimmed();
    if (c.likes == QLatin1String("0"))
        c.likes.clear();
    if (c.replies == QLatin1String("0"))
        c.replies.clear();
    return c;
}

} // namespace

void Client::channelOf(const QString &videoId, std::function<void(Item channel)> done)
{
    post("next", {{"videoId", videoId}}, [done](const QJsonObject &answer) {
        const QJsonObject owner = first(answer, "videoOwnerRenderer");
        const QString id = first(owner, "browseEndpoint").value("browseId").toString();
        Item channel;
        if (id.startsWith(QLatin1String("UC"))) {
            channel.channelId = id;
            channel.artist = runs(owner.value("title"));
            channel.avatar = picture(owner.value("thumbnail"));
        }
        done(channel);
    }, true);
}

void Client::watching(const QString &videoId, std::function<void(Watching)> done)
{
    post("updated_metadata", {{"videoId", videoId}}, [done](const QJsonObject &answer) {
        const QJsonObject views = first(answer, "videoViewCountRenderer");
        Watching out;
        out.live = views.value("isLive").toBool();
        out.title = runs(first(answer, "updateTitleAction").value("title"));
        bool ok = false;
        const qlonglong count = views.value("originalViewCount").toString().toLongLong(&ok);
        if (ok)
            out.count = count;
        out.shortCount = views.value("extraShortViewCount").toObject().value("simpleText").toString();
        out.started = first(answer, "updateDateTextAction").value("dateText").toObject().value("simpleText").toString();
        done(out);
    }, true);
}

void Client::onAir(const QString &channelId, std::function<void(bool answered, Item stream)> done)
{
    // Where the channel's /live address leads: to a video when one is on air
    // (or waits to start), to the channel's page when none is.
    post("navigation/resolve_url", {{"url", QStringLiteral("https://www.youtube.com/channel/%1/live").arg(channelId)}},
         [this, channelId, done](const QJsonObject &answer) {
        const QString id = first(answer, "watchEndpoint").value("videoId").toString();
        if (answer.isEmpty() || id.isEmpty()) {
            done(!answer.isEmpty(), Item());
            return;
        }
        watching(id, [id, channelId, done](const Watching &now) {
            Item stream;
            if (now.live) {
                stream.kind = Kind::Video;
                stream.id = id;
                stream.title = now.title;
                stream.channelId = channelId;
            }
            done(now.live || now.count >= 0 || !now.started.isEmpty(), stream);
        });
    }, true);
}

void Client::chatStart(const QString &videoId, std::function<void(QString token)> done)
{
    post("next", {{"videoId", videoId}}, [done](const QJsonObject &answer) {
        const QJsonObject way = first(answer, "liveChatRenderer").value("continuations").toArray().first().toObject();
        done(way.isEmpty() ? QString() : way.begin().value().toObject().value("continuation").toString());
    }, true);
}

void Client::chat(const QString &token, std::function<void(ChatPage)> done)
{
    post("live_chat/get_live_chat", {{"continuation", token}}, [done](const QJsonObject &answer) {
        const QJsonObject chat = first(answer, "liveChatContinuation");
        ChatPage page;
        const QJsonObject way = chat.value("continuations").toArray().first().toObject();
        if (!way.isEmpty())
            page.next = way.begin().value().toObject().value("continuation").toString();
        for (const QJsonValue &v : chat.value("actions").toArray()) {
            const QJsonObject item = v.toObject().value("addChatItemAction").toObject().value("item").toObject();
            const QJsonObject paid = item.value("liveChatPaidMessageRenderer").toObject();
            // Who paid, joined or gave memberships, each its own kind of row.
            const QJsonObject sticker = item.value("liveChatPaidStickerRenderer").toObject();
            const QJsonObject member = item.value("liveChatMembershipItemRenderer").toObject();
            const QJsonObject gifts = item.value("liveChatSponsorshipsGiftPurchaseAnnouncementRenderer").toObject()
                                          .value("header").toObject().value("liveChatSponsorshipsHeaderRenderer").toObject();
            const QJsonObject said = !paid.isEmpty() ? paid : !sticker.isEmpty() ? sticker : !member.isEmpty() ? member
                                   : !gifts.isEmpty() ? gifts : item.value("liveChatTextMessageRenderer").toObject();
            ChatMessage m;
            if (!paid.isEmpty())
                m.ground = quint32(paid.value("bodyBackgroundColor").toDouble()) & 0xFFFFFF;
            else if (!sticker.isEmpty())
                m.ground = quint32(sticker.value("backgroundColor").toDouble()) & 0xFFFFFF;
            else if (!member.isEmpty() || !gifts.isEmpty())
                m.ground = 0x0F9D58;
            if (!sticker.isEmpty()) {
                m.note = QStringLiteral("sent a sticker");
            } else if (!member.isEmpty()) {
                const QString since = runs(member.value("headerPrimaryText"));   // "Member for 5 months"
                m.note = since.isEmpty() ? runs(member.value("headerSubtext")) : since;
            } else if (!gifts.isEmpty()) {
                m.note = runs(gifts.value("primaryText"));
            }
            m.author = runs(said.value("authorName"));
            if (m.author.isEmpty())
                m.author = said.value("authorName").toObject().value("simpleText").toString();
            if (m.author.isEmpty())
                continue;
            m.photo = said.value("authorPhoto").toObject().value("thumbnails").toArray().last().toObject().value("url").toString();
            m.amount = said.value("purchaseAmountText").toObject().value("simpleText").toString();
            for (const QJsonObject &badge : all(said.value("authorBadges"), "liveChatAuthorBadgeRenderer")) {
                const QString icon = badge.value("icon").toObject().value("iconType").toString();
                const ChatMessage::Role role = icon == QLatin1String("OWNER") ? ChatMessage::Owner
                                             : icon == QLatin1String("MODERATOR") ? ChatMessage::Moderator
                                             : badge.contains("customThumbnail") ? ChatMessage::Member : ChatMessage::Viewer;
                m.role = qMax(m.role, role);
            }
            for (const QJsonValue &r : said.value("message").toObject().value("runs").toArray()) {
                const QJsonObject run = r.toObject();
                const QJsonObject emoji = run.value("emoji").toObject();
                // Everyone's emoji come as YouTube's pictures too, not only
                // the channel's own: Windows drew them small and flat.
                if (emoji.isEmpty())
                    m.parts.append({run.value("text").toString(), {}});
                else
                    m.parts.append({emoji.value("isCustomEmoji").toBool() ? emoji.value("shortcuts").toArray().first().toString()
                                                                          : emoji.value("emojiId").toString(),
                                    emoji.value("image").toObject().value("thumbnails").toArray().last().toObject().value("url").toString()});
            }
            if (!m.parts.isEmpty() || !m.amount.isEmpty() || !m.note.isEmpty())
                page.messages << m;
        }
        done(page);
    }, true);
}

void Client::comments(const QString &videoId, std::function<void(CommentsPage)> done)
{
    // The watch page's first answer holds the comments' section with the
    // token that loads them (the browser asks for it as it scrolls there).
    post("next", {{"videoId", videoId}}, [this, done](const QJsonObject &answer) {
        QString token;
        for (const QJsonObject &section : all(answer, "itemSectionRenderer"))
            if (section.value("sectionIdentifier").toString() == QLatin1String("comment-item-section"))
                token = tokenIn(section.value("contents"));
        if (token.isEmpty()) {
            done({});   // comments turned off, or none
            return;
        }
        // How many there are is the comments panel's title ("Comments 2.4M").
        QString count;
        for (const QJsonObject &panel : all(answer, "engagementPanelSectionListRenderer"))
            if (panel.value("panelIdentifier").toString().contains(QLatin1String("comments")))
                count = runs(first(panel.value("header"), "engagementPanelTitleHeaderRenderer").value("contextualInfo"));
        commentsPage(token, [done, count](CommentsPage page) {
            page.count = count.trimmed();
            done(page);
        });
    }, true);
}

void Client::commentsPage(const QString &token, std::function<void(CommentsPage)> done)
{
    post("next", {{"continuation", token}}, [done](const QJsonObject &answer) {
        // The words are kept apart from the list (frameworkUpdates), found
        // by the key each row of the list names.
        QHash<QString, QJsonObject> entities;
        for (const QJsonObject &e : all(answer, "commentEntityPayload"))
            entities.insert(e.value("key").toString(), e);
        CommentsPage page;
        for (const QJsonValue &endpoint : answer.value("onResponseReceivedEndpoints").toArray()) {
            const QJsonObject o = endpoint.toObject();
            const QJsonObject action = o.contains("reloadContinuationItemsCommand")
                ? o.value("reloadContinuationItemsCommand").toObject()
                : o.value("appendContinuationItemsAction").toObject();
            for (const QJsonValue &v : action.value("continuationItems").toArray()) {
                const QJsonObject item = v.toObject();
                if (item.contains("continuationItemRenderer")) {
                    page.next = tokenIn(item);
                    continue;
                }
                // A thread wraps it twice (commentViewModel.commentViewModel),
                // a reply once.
                QJsonObject view = first(item, "commentViewModel");
                if (view.contains("commentViewModel"))
                    view = view.value("commentViewModel").toObject();
                const QString key = view.value("commentKey").toString();
                if (key.isEmpty() || !entities.contains(key))
                    continue;
                Comment c = commentFrom(entities.value(key));
                if (item.contains("commentThreadRenderer"))
                    c.repliesToken = tokenIn(item.value("commentThreadRenderer").toObject().value("replies"));
                if (!c.text.isEmpty())
                    page.comments << c;
            }
        }
        done(page);
    }, true);
}

void Client::related(const QString &videoId, std::function<void(QVector<Item>)> done)
{
    relatedPage(videoId, {}, [done](QVector<Item> items, const QString &) { done(items); });
}

void Client::relatedPage(const QString &videoId, const QString &next,
                         std::function<void(QVector<Item>, QString)> done)
{
    const QJsonObject body = next.isEmpty() ? QJsonObject{{"videoId", videoId}} : QJsonObject{{"continuation", next}};
    post("next", body, [done, first_page = next.isEmpty()](const QJsonObject &answer) {
        QVector<Item> items;
        // The watch page's side list.
        for (const QJsonObject &row : all(answer, "lockupViewModel")) {
            const Item item = lockupItem(row, true);
            if (!item.id.isEmpty() && !item.title.isEmpty())
                items << item;
        }
        // The first page has the comments' token too, ahead of the side
        // list's: only the side list's own is the way on.
        const QJsonValue side = first_page ? QJsonValue(first(answer, "secondaryResults")) : QJsonValue(answer);
        done(items, first(side, "continuationCommand").value("token").toString());
    }, true);
}

namespace {
// A playlist's row on a channel's page: its name, "62 videos", and the video
// whose picture it wears.
Item playlistItem(const QJsonObject &row)
{
    Item item;
    if (row.value("contentType").toString() != QLatin1String("LOCKUP_CONTENT_TYPE_PLAYLIST"))
        return item;
    item.kind = Kind::Playlist;
    item.id = row.value("contentId").toString();
    item.title = first(row.value("metadata"), "lockupMetadataViewModel").value("title").toObject().value("content").toString();
    item.duration = first(row.value("contentImage"), "thumbnailBadgeViewModel").value("text").toString();
    static const QRegularExpression video(QStringLiteral(R"(/vi/([\w-]{11})/)"));
    item.thumbnail = video.match(QString::fromUtf8(QJsonDocument(row.value("contentImage").toObject()).toJson(QJsonDocument::Compact)))
                         .captured(1);
    return item;
}
} // namespace

void Client::videoPlaylist(const QString &id, std::function<void(QVector<Item>)> done)
{
    const auto found = std::make_shared<QVector<Item>>();
    const auto page = std::make_shared<std::function<void(const QJsonObject &, int)>>();
    // Held by the request under way, weakly by itself.
    *page = [this, found, done, weak = std::weak_ptr(page)](const QJsonObject &body, int left) {
        post("browse", body, [found, done, left, self = weak.lock()](const QJsonObject &answer) {
            const qsizetype before = found->size();
            for (const QJsonObject &row : all(answer, "lockupViewModel")) {
                const Item item = lockupItem(row, true);
                if (!item.id.isEmpty() && !item.title.isEmpty())
                    found->append(item);
            }
            const QString next = first(answer, "continuationCommand").value("token").toString();
            if (left > 1 && !next.isEmpty() && found->size() > before)
                (*self)({{"continuation", next}}, left - 1);
            else
                done(*found);
        }, true);
    };
    (*page)({{"browseId", QStringLiteral("VL") + id}}, 5);
}

void Client::channelVideos(const QString &channelId, const QString &next, std::function<void(ChannelPage)> done, ChannelTab tab)
{
    // "EgZ2aWRlb3PyBgQKAjoA" is the channel page's Videos tab.
    const QString which = tab == ChannelTab::Live ? QStringLiteral("EgdzdHJlYW1z8gYECgJ6AA==")
                        : tab == ChannelTab::Playlists ? QStringLiteral("EglwbGF5bGlzdHPyBgQKAkIA")
                                                       : QStringLiteral("EgZ2aWRlb3PyBgQKAjoA");
    const QJsonObject body = next.isEmpty() ? QJsonObject{{"browseId", channelId}, {"params", which}}
                                            : QJsonObject{{"continuation", next}};
    post("browse", body, [channelId, done](const QJsonObject &answer) {
        ChannelPage page;
        const QJsonObject header = first(answer, "pageHeaderViewModel");
        page.name = first(header.value("title"), "dynamicTextViewModel").value("text").toObject().value("content").toString();
        page.avatar = picture(first(header.value("image"), "avatarViewModel").value("image"));
        const QJsonArray rows = first(header.value("metadata"), "contentMetadataViewModel").value("metadataRows").toArray();
        QStringList about;
        for (int i = 1; i < rows.size(); ++i)
            for (const QJsonValue &part : rows[i].toObject().value("metadataParts").toArray()) {
                const QString text = part.toObject().value("text").toObject().value("content").toString();
                if (!text.isEmpty())
                    about << text;
            }
        page.about = about.join(QStringLiteral("  \u2022  "));
        if (!rows.isEmpty())
            page.handle = rows[0].toObject().value("metadataParts").toArray().first().toObject()
                              .value("text").toObject().value("content").toString();
        if (!page.handle.startsWith(QLatin1Char('@')))
            page.handle.clear();
        // The banner at about the width it is shown, not its largest.
        int bestGap = INT_MAX;
        for (const QJsonValue &source : first(header.value("banner"), "imageBannerViewModel").value("image").toObject()
                                            .value("sources").toArray()) {
            const int gap = qAbs(source.toObject().value("width").toInt() - 1700);
            if (gap < bestGap) {
                bestGap = gap;
                page.banner = source.toObject().value("url").toString();
            }
        }
        const QJsonObject preview = first(header.value("description"), "descriptionPreviewViewModel");
        page.description = preview.value("description").toObject().value("content").toString().trimmed();
        page.aboutToken = first(header.value("description"), "continuationCommand").value("token").toString();
        for (const QJsonObject &row : all(answer, "lockupViewModel")) {
            Item item = lockupItem(row, false);
            if (item.id.isEmpty())
                item = playlistItem(row);
            if (item.id.isEmpty() || item.title.isEmpty())
                continue;
            item.channelId = channelId;
            page.videos << item;
        }
        page.next = first(answer, "continuationCommand").value("token").toString();
        done(page);
    }, true);
}

void Client::channelAbout(const QString &token, std::function<void(ChannelAbout)> done)
{
    if (token.isEmpty()) {
        done(ChannelAbout());
        return;
    }
    post("browse", {{"continuation", token}}, [done](const QJsonObject &answer) {
        const QJsonObject view = first(answer, "aboutChannelViewModel");
        ChannelAbout about;
        about.description = view.value("description").toString().trimmed();
        for (const QJsonValue &v : view.value("links").toArray()) {
            const QJsonObject link = v.toObject().value("channelExternalLinkViewModel").toObject();
            const QString title = link.value("title").toObject().value("content").toString();
            const QString address = link.value("link").toObject().value("content").toString();
            if (!address.isEmpty())
                about.links.append({title.isEmpty() ? address : title, address});
        }
        about.joined = view.value("joinedDateText").toObject().value("content").toString();
        about.views = view.value("viewCountText").toString();
        about.country = view.value("country").toString();
        done(about);
    }, true);
}

void Client::liveNow(const QString &channelId, std::function<void(Item)> done)
{
    // "EgdzdHJlYW1z8gYECgJ6AA==" is the channel page's Live tab; a stream on
    // air now carries the red LIVE badge on its picture.
    post("browse", {{"browseId", channelId}, {"params", "EgdzdHJlYW1z8gYECgJ6AA=="}}, [channelId, done](const QJsonObject &answer) {
        // The page's header gives the channel's picture too (the list's rows show it).
        const QString avatar = picture(first(first(answer, "pageHeaderViewModel").value("image"), "avatarViewModel").value("image"));
        for (const QJsonObject &row : all(answer, "lockupViewModel")) {
            bool live = false;
            for (const QJsonObject &badge : all(row.value("contentImage").toObject(), "thumbnailBadgeViewModel"))
                if (badge.value("badgeStyle").toString() == QLatin1String("THUMBNAIL_OVERLAY_BADGE_STYLE_LIVE"))
                    live = true;
            if (!live)
                continue;
            Item item = lockupItem(row, false);
            item.channelId = channelId;
            item.duration.clear();
            item.avatar = avatar;
            if (!item.id.isEmpty()) {
                done(item);
                return;
            }
        }
        Item none;   // not on air: no id, only the picture
        none.avatar = avatar;
        done(none);
    }, true);
}

void Client::channelFeed(const QString &channelId, std::function<void(QVector<Item>)> done)
{
    QNetworkRequest request(QUrl(QStringLiteral("https://www.youtube.com/feeds/videos.xml?channel_id=") + channelId));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0");
    request.setTransferTimeout(15000);
    QNetworkReply *reply = m_net.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, channelId, done] {
        reply->deleteLater();
        QVector<Item> items;
        if (reply->error() != QNetworkReply::NoError) {
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 0)
                setUnreachable(true);
            done(items);
            return;
        }
        setUnreachable(false);
        QXmlStreamReader xml(reply->readAll());
        Item item;
        bool inEntry = false, inAuthor = false, isShort = false;
        while (!xml.atEnd()) {
            xml.readNext();
            const QStringView name = xml.name();
            if (xml.isStartElement()) {
                if (name == u"entry") {
                    inEntry = true;
                    isShort = false;
                    item = Item();
                    item.kind = Kind::Video;
                    item.channelId = channelId;
                } else if (!inEntry) {
                    continue;
                } else if (name == u"author") {
                    inAuthor = true;
                } else if (name == u"link") {
                    // A Short's link is /shorts/<id>; the channel's Videos tab
                    // leaves them out, and so does this, for Following.
                    isShort = isShort || xml.attributes().value("href").contains(u"/shorts/");
                } else if (name == u"videoId") {
                    item.id = xml.readElementText();
                } else if (name == u"title" && item.title.isEmpty()) {
                    item.title = xml.readElementText();
                } else if (name == u"name" && inAuthor) {
                    item.artist = xml.readElementText();
                } else if (name == u"published") {
                    item.published = QDateTime::fromString(xml.readElementText(), Qt::ISODate).toSecsSinceEpoch();
                } else if (name == u"statistics") {
                    item.extra = xml.attributes().value("views").toString();
                }
            } else if (xml.isEndElement()) {
                if (name == u"author") {
                    inAuthor = false;
                } else if (name == u"entry") {
                    inEntry = false;
                    if (!item.id.isEmpty() && !item.title.isEmpty() && !isShort)
                        items << item;
                }
            }
        }
        done(items);
    });
}

void Client::radio(const QString &videoId, std::function<void(QVector<Item>)> done)
{
    post("next", {{"videoId", videoId}, {"playlistId", QStringLiteral("RDAMVM") + videoId}, {"isAudioOnly", true}},
         [done](const QJsonObject &answer) {
        QVector<Item> items;
        for (const QJsonObject &row : all(answer, "playlistPanelVideoRenderer")) {
            Item item;
            item.kind = Kind::Song;
            item.id = row.value("videoId").toString();
            item.title = runs(row.value("title"));
            const QStringList line = parts(runs(row.value("longBylineText")));
            item.artist = line.value(0);
            item.duration = runs(row.value("lengthText"));
            item.thumbnail = picture(row.value("thumbnail"));
            if (!item.id.isEmpty() && !item.title.isEmpty())
                items << item;
        }
        done(items);
    });
}

void Client::playlist(const QString &id, std::function<void(PlaylistPage)> done)
{
    post("browse", {{"browseId", QStringLiteral("VL") + id}}, [this, id, done](const QJsonObject &answer) {
        PlaylistPage page;
        page.id = id;
        QJsonObject header = first(answer, "musicResponsiveHeaderRenderer");
        if (header.isEmpty())
            header = first(answer, "musicDetailHeaderRenderer");
        page.title = runs(header.value("title"));
        page.subtitle = runs(header.value("secondSubtitle"));
        page.thumbnail = picture(header.value("thumbnail"));
        for (const QJsonObject &row : all(answer, "musicResponsiveListItemRenderer")) {
            Item item = fromListItem(row, Kind::Song);
            if (!item.id.isEmpty() && !item.title.isEmpty())
                page.songs << item;
        }
        page.ok = !page.songs.isEmpty();
        QString token = first(answer, "nextContinuationData").value("continuation").toString();
        if (token.isEmpty())
            token = first(answer, "continuationCommand").value("token").toString();
        if (token.isEmpty())
            done(page);
        else
            morePages(page, token, 1, done);
    });
}

void Client::morePages(PlaylistPage page, const QString &token, int pages, std::function<void(PlaylistPage)> done)
{
    // 100 songs a page; 40 pages is far past any list worth importing.
    if (pages > 40) {
        done(page);
        return;
    }
    post("browse", {{"continuation", token}}, [this, page, pages, done](const QJsonObject &answer) mutable {
        int added = 0;
        for (const QJsonObject &row : all(answer, "musicResponsiveListItemRenderer")) {
            Item item = fromListItem(row, Kind::Song);
            if (!item.id.isEmpty() && !item.title.isEmpty()) {
                page.songs << item;
                ++added;
            }
        }
        QString next = first(answer, "nextContinuationData").value("continuation").toString();
        if (next.isEmpty())
            next = first(answer, "continuationCommand").value("token").toString();
        if (added == 0 || next.isEmpty())
            done(page);
        else
            morePages(page, next, pages + 1, done);
    });
}

} // namespace ytmusic

namespace ytmusic {

namespace {
// A tile of an artist's shelf (an album, a single): its id, name and year.
Item fromTwoRow(const QJsonObject &tile)
{
    Item item;
    item.kind = Kind::Album;
    item.title = runs(tile.value("title"));
    item.id = first(tile.value("navigationEndpoint"), "browseEndpoint").value("browseId").toString();
    if (item.id.isEmpty())
        item.id = first(tile.value("title"), "browseEndpoint").value("browseId").toString();
    item.thumbnail = picture(tile.value("thumbnailRenderer"));
    const QStringList line = parts(runs(tile.value("subtitle")));
    item.extra = line.isEmpty() ? QString() : line.last();   // the year
    return item;
}
} // namespace

void Client::album(const QString &id, std::function<void(PlaylistPage)> done)
{
    post("browse", {{"browseId", id}}, [id, done](const QJsonObject &answer) {
        PlaylistPage page;
        page.id = id;
        const QJsonObject header = first(answer, "musicResponsiveHeaderRenderer");
        page.title = runs(header.value("title"));
        const QString artist = runs(header.value("straplineTextOne"));
        QStringList about;
        for (const QString &part : {artist, runs(header.value("subtitle")), runs(header.value("secondSubtitle"))})
            if (!part.trimmed().isEmpty())
                about << part.trimmed();
        page.subtitle = about.join(QStringLiteral("  •  "));
        page.thumbnail = picture(header.value("thumbnail"));
        for (const QJsonObject &row : all(answer, "musicResponsiveListItemRenderer")) {
            Item item = fromListItem(row, Kind::Song);
            // An album's rows leave the artist out: it is the album's.
            if (item.artist.isEmpty() || item.artist.contains(QLatin1String("plays")))
                item.artist = artist;
            if (item.album.isEmpty() || item.album.contains(QLatin1String("plays")))
                item.album = page.title;
            if (!item.id.isEmpty() && !item.title.isEmpty())
                page.songs << item;
        }
        page.ok = !page.songs.isEmpty();
        done(page);
    });
}

void Client::artist(const QString &id, std::function<void(ArtistPage)> done)
{
    post("browse", {{"browseId", id}}, [id, done](const QJsonObject &answer) {
        ArtistPage page;
        page.id = id;
        QJsonObject header = first(answer, "musicImmersiveHeaderRenderer");
        if (header.isEmpty())
            header = first(answer, "musicVisualHeaderRenderer");
        page.name = runs(header.value("title"));
        page.audience = runs(header.value("monthlyListenerCount"));
        page.about = runs(header.value("description"));
        // The widest picture: it is shown large.
        int widest = 0;
        for (const QJsonValue &t : first(header.value("thumbnail"), "musicThumbnailRenderer")
                                       .value("thumbnail").toObject().value("thumbnails").toArray()) {
            const int w = t.toObject().value("width").toInt();
            if (w >= widest && w <= 1200) {
                widest = w;
                page.photo = t.toObject().value("url").toString();
            }
        }
        // The first song shelf: its most played songs.
        const QJsonObject shelf = first(answer, "musicShelfRenderer");
        for (const QJsonObject &row : all(shelf, "musicResponsiveListItemRenderer")) {
            Item item = fromListItem(row, Kind::Song);
            if (item.artist.isEmpty())
                item.artist = page.name;
            if (!item.id.isEmpty() && !item.title.isEmpty())
                page.songs << item;
        }
        QString list = first(shelf.value("bottomEndpoint"), "browseEndpoint").value("browseId").toString();
        if (list.isEmpty())
            list = first(shelf.value("title"), "browseEndpoint").value("browseId").toString();
        page.songsList = list.startsWith(QLatin1String("VL")) ? list.mid(2) : list;
        for (const QJsonObject &carousel : all(answer, "musicCarouselShelfRenderer")) {
            const QString title = runs(first(carousel.value("header"), "musicCarouselShelfBasicHeaderRenderer").value("title"));
            QVector<Item> *into = title == QLatin1String("Albums") ? &page.albums
                                : title.startsWith(QLatin1String("Singles")) ? &page.singles : nullptr;
            if (!into)
                continue;
            for (const QJsonObject &tile : all(carousel.value("contents"), "musicTwoRowItemRenderer")) {
                Item item = fromTwoRow(tile);
                item.artist = page.name;
                // "Single • 2026", "Album • 2024" or the year alone.
                static const QRegularExpression year(QStringLiteral("\\b(19|20)\\d\\d\\b"));
                item.year = year.match(runs(tile.value("subtitle"))).captured(0).toInt();
                if (item.id.startsWith(QLatin1String("MPRE")) && !item.title.isEmpty())
                    *into << item;
            }
        }
        page.ok = !page.name.isEmpty();
        done(page);
    });
}

void Client::findArtistOfSong(const QString &name, const QString &videoId, std::function<void(QString)> done)
{
    if (videoId.isEmpty()) {
        findArtist(name, done);
        return;
    }
    // The name alone can be someone else's: the search took the biggest
    // Moozy, a stranger, for "Göğsünde İzlerim Var" (Batin, 2026-12-11).
    // YouTube Music's own line under the song names its artists with their
    // pages ("Moozy • Göğsünde İzlerim Var • 2026"), or the channel that put
    // it up (a label's: "LNCmusic • 3.7M views").
    post("next", {{"videoId", videoId}}, [this, name, done](const QJsonObject &answer) {
        const auto plain = [](const QString &s) { return s.trimmed().toLower(); };
        QString channel;
        const QJsonObject song = first(answer, "playlistPanelVideoRenderer");
        for (const QJsonValue &v : song.value("longBylineText").toObject().value("runs").toArray()) {
            const QJsonObject run = v.toObject();
            const QJsonObject to = run.value("navigationEndpoint").toObject().value("browseEndpoint").toObject();
            const QString id = to.value("browseId").toString();
            if (!id.startsWith(QLatin1String("UC")))
                continue;
            const QString type = to.value("browseEndpointContextSupportedConfigs").toObject()
                                     .value("browseEndpointContextMusicConfig").toObject().value("pageType").toString();
            if (type == QLatin1String("MUSIC_PAGE_TYPE_ARTIST") && plain(run.value("text").toString()) == plain(name)) {
                done(id);
                return;
            }
            if (channel.isEmpty())
                channel = id;
        }
        findArtistOnChannel(name, channel, done);
    });
}

void Client::findArtistOnChannel(const QString &name, const QString &channelId, std::function<void(QString)> done)
{
    if (channelId.isEmpty()) {
        findArtist(name, done);
        return;
    }
    // A channel whose page is an artist of that name ("Moozy - Topic" opens
    // Moozy's) is the one; a label's has another name: then the search.
    post("browse", {{"browseId", channelId}}, [this, name, channelId, done](const QJsonObject &answer) {
        QJsonObject header = first(answer, "musicImmersiveHeaderRenderer");
        if (header.isEmpty())
            header = first(answer, "musicVisualHeaderRenderer");
        if (runs(header.value("title")).trimmed().compare(name.trimmed(), Qt::CaseInsensitive) == 0)
            done(channelId);
        else
            findArtist(name, done);
    });
}

void Client::findArtist(const QString &name, std::function<void(QString)> done)
{
    post("search", {{"query", name}, {"params", filterFor(Kind::Artist)}}, [name, done](const QJsonObject &answer) {
        // The one whose name is the name asked, else the first whose name
        // holds it or is held by it (letters and digits only, case and
        // accents aside). Any first one opened cakal's page for the YouTube
        // channel "YusufTe 2" (Batin, 2026-11-20): none at all is better.
        const auto plain = [](QString s) {
            s = s.toLower().replace(QChar(0x0131), 'i').normalized(QString::NormalizationForm_D);
            QString out;
            for (const QChar c : s)
                if (c.isLetterOrNumber())
                    out += c;
            return out;
        };
        const QString wanted = plain(name);
        QString closeId;
        for (const QJsonObject &row : all(answer, "musicResponsiveListItemRenderer")) {
            const Item item = fromListItem(row, Kind::Artist);
            if (!item.id.startsWith(QLatin1String("UC")))
                continue;
            const QString got = plain(item.title);
            if (closeId.isEmpty() && !got.isEmpty() && !wanted.isEmpty() && (got.contains(wanted) || wanted.contains(got)))
                closeId = item.id;
        }
        const QString exact = biggestArtistNamed(answer, name);
        done(exact.isEmpty() ? closeId : exact);
    });
}

QString artistSearchParams()
{
    return filterFor(Kind::Artist);
}

QString biggestArtistNamed(const QJsonObject &answer, const QString &name)
{
    // "683K monthly audience", "5.66M monthly audience", "11 subscribers".
    static const QRegularExpression count(QStringLiteral(R"(([\d.,]+)\s*([KMB]?)\s+(?:monthly audience|subscribers|monthly listeners))"),
                                          QRegularExpression::CaseInsensitiveOption);
    QString best;
    double most = -1;
    for (const QJsonObject &row : all(answer, "musicResponsiveListItemRenderer")) {
        const Item item = fromListItem(row, Kind::Artist);
        if (!item.id.startsWith(QLatin1String("UC")) || item.title.trimmed().compare(name.trimmed(), Qt::CaseInsensitive) != 0)
            continue;
        double size = 0;
        const auto m = count.match(QString::fromUtf8(QJsonDocument(row).toJson(QJsonDocument::Compact)));
        if (m.hasMatch()) {
            size = QString(m.captured(1)).remove(',').toDouble();
            const QString unit = m.captured(2).toUpper();
            size *= unit == QLatin1String("K") ? 1e3 : unit == QLatin1String("M") ? 1e6 : unit == QLatin1String("B") ? 1e9 : 1;
        }
        if (size > most) {
            most = size;
            best = item.id;
        }
    }
    return best;
}

} // namespace ytmusic
