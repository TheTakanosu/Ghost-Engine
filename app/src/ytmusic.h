#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QObject>
#include <QPair>
#include <QString>
#include <QVector>

#include <functional>

// YouTube Music's own search, the queue it makes after a song (its radio)
// and the songs of a playlist, through the same keyless web client the
// Now playing panel uses for artists. Measured on 2026-11-05: a search
// answers in ~0.6 s inside the app, where yt-dlp took ~1.7 s and a ~72 MB
// process of its own per search.
//
// It is YouTube's internal interface, not a published one: the answers are
// read by looking for the row objects wherever they sit, so a layout change
// around them does not break it, and a failed call just reports nothing.
namespace ytmusic {

enum class Kind { Song, Video, Playlist, Artist, Album };

// A row that opens a page of its own (a playlist, an album, an artist)
// instead of playing.
inline bool opensPage(Kind kind) { return kind == Kind::Playlist || kind == Kind::Album || kind == Kind::Artist; }

struct Item {
    Kind kind = Kind::Song;
    QString id;          // a video id, or for a playlist its id without "VL"
    QString title;
    QString artist;      // songs and videos; a playlist's maker
    QString album;
    QString duration;    // "3:12"
    QString extra;       // "143M plays", "28M views", "50 songs"
    QString thumbnail;   // a picture URL YouTube gave with the row
    QString channelId;   // YouTube videos: the channel's "UC..." id, to follow it
    QString avatar;      // and the channel's picture, a small one
    int year = 0;        // an album's or a single's, when its tile says it
    qint64 published = 0;   // a followed channel's video: when, in seconds since 1970
    double at = 0;          // the second a pasted link asked for ("&t=204s")

    // The playlist line it plays as: "#EXTINF:-1, <artist> - <title>" over a
    // watch URL, the way the bot writes the lists.
    QString lineTitle() const;
    QString target() const;
};

// A channel's page: its name and picture, then its videos, newest first.
struct ChannelPage {
    QString name;
    QString avatar;
    QString about;       // "756 subscribers  •  27 videos"
    QString handle;      // "@LofiGirl"
    QString banner;      // the wide picture over the page, empty when it has none
    QString description; // its first lines, as the page shows them
    QString aboutToken;  // for channelAbout: the whole description and the links
    QVector<Item> videos;
    QString next;        // the next page's token, empty at the end
};

// A video's comment (1.8.0, read only), and a page of them: the next page's
// token, empty at the end. A reply has no repliesToken of its own.
struct Comment {
    QString author;        // "@handle"
    QString channelId;     // the author's "UC..." channel, for their card
    QString avatar;
    QString text;
    QString published;     // "2 years ago (edited)"
    QString likes;         // "110K", empty when none
    QString replies;       // "759", empty when none
    QString repliesToken;
    bool creator = false;  // the video's own channel
};
struct CommentsPage {
    QVector<Comment> comments;
    QString next;
    QString count;   // the first page's "1,234": all of the video's, replies too
};

// A channel's About: all of its description, its links, when it started.
struct ChannelAbout {
    QString description;
    QVector<QPair<QString, QString>> links;   // title, address ("discord.com/invite/...")
    QString joined;      // "Joined Mar 18, 2015"
    QString views;       // "2,731,632,938 views"
    QString country;
};

// An artist's page on YouTube Music: its picture, its most played songs and
// what it put out.
struct ArtistPage {
    QString id;          // the "UC..." browse id
    QString name;
    QString audience;    // "6.9M monthly audience"
    QString about;       // the biography, when it has one
    QString photo;       // the wide picture over the page
    QVector<Item> songs;     // the most played, five or so
    QString songsList;   // a playlist of all its songs, empty when none
    QVector<Item> albums;    // Kind::Album, id "MPREb_..."
    QVector<Item> singles;
    bool ok = false;
};

struct PlaylistPage {
    QString id;
    QString title;
    QString subtitle;   // "88 tracks • 6 hours, 34 minutes"
    QString thumbnail;
    QVector<Item> songs;
    bool ok = false;
};

// A playlist id in a pasted YouTube or YouTube Music link ("list=PL..."),
// a video id in one ("v=..." or youtu.be/...), or empty.
QString playlistIdIn(const QString &text);
QString videoIdIn(const QString &text);

// The country searches and the home page are ranked for: the one picked in
// Settings ("search/region"), or Windows' Location (Settings > Time &
// language > Region), not the format locale, which is often en-US.
QString searchRegion();
// Windows' Location as a two-letter code, empty when it is not a country.
QString windowsRegion();

// One message of a live stream's chat: words and a channel's own emoji.
struct ChatMessage {
    enum Role { Viewer, Member, Moderator, Owner };
    struct Part {
        QString text;
        QString picture;   // an emoji's address; the text is its name then
    };
    QString author;
    QString photo;         // their picture's address
    QString amount;        // a Super Chat's, "$5.00"
    Role role = Viewer;
    QString note;          // what happened, beside the words: "Welcome to ...!", "Sent 5 gift memberships"
    quint32 ground = 0;    // a Super Chat's or a new member's colour behind it (0xRRGGBB), 0 for none
    QVector<Part> parts;
};
struct ChatPage {
    QVector<ChatMessage> messages;
    QString next;          // empty: no more to be had with this
};

class Client : public QObject {
    Q_OBJECT
public:
    explicit Client(QObject *parent = nullptr);

    // One kind of result per call, so each shelf fills as its answer comes.
    // A newer search makes the answers of an older one arrive as nothing.
    void search(const QString &query, Kind kind, std::function<void(QVector<Item>)> done);
    // The songs YouTube Music plays after this one, the song itself first.
    void radio(const QString &videoId, std::function<void(QVector<Item>)> done);
    // A playlist's songs, every page of them (up to a few thousand).
    void playlist(const QString &id, std::function<void(PlaylistPage)> done);
    // An album's songs ("MPREb_..."), each with the album's artist.
    void album(const QString &id, std::function<void(PlaylistPage)> done);
    // An artist's page by its "UC..." id; findArtist the id for a name (the
    // first artist YouTube Music finds for it), empty when none.
    void artist(const QString &id, std::function<void(ArtistPage)> done);
    void findArtist(const QString &name, std::function<void(QString id)> done);
    // The same for a song's artist: the artist YouTube Music credits on that
    // video ("Moozy - Topic" is Moozy's, not the biggest Moozy), else the
    // video's channel when its page has that name, else the search.
    void findArtistOfSong(const QString &name, const QString &videoId, std::function<void(QString id)> done);
    void findArtistOnChannel(const QString &name, const QString &channelId, std::function<void(QString id)> done);

    // YouTube's own search (www.youtube.com, every video, not only music),
    // videos only, a page of ~20. `next` continues where the last page ended;
    // the answer brings the token for the page after, empty at the end.
    void searchYouTube(const QString &query, const QString &next,
                       std::function<void(QVector<Item>, QString next)> done);

    // Videos of the week for some words, by YouTube's own filters: the most
    // watched, or in its own order; or the month's. Any number at once.
    enum class Of { WeekByViews, Week, Month };
    void topVideos(const QString &query, Of of, std::function<void(QVector<Item>)> done);

    // What YouTube shows beside a video to watch next (~20), the way its
    // home page is made: the YouTube mode's home is built from these.
    void related(const QString &videoId, std::function<void(QVector<Item>)> done);
    // The same list page by page, as YouTube's watch page goes on while it
    // is scrolled: `next` empty for the first page; the answer brings the
    // token for the page after, empty at the end.
    void relatedPage(const QString &videoId, const QString &next,
                     std::function<void(QVector<Item>, QString next)> done);

    // A channel's latest videos (~15) from its public feed, no sign-in:
    // what the Following page is made of.
    void channelFeed(const QString &channelId, std::function<void(QVector<Item>)> done);
    // The channel's Videos tab, every upload page by page (~30 a page):
    // `next` empty for the first page with the channel's header.
    enum class ChannelTab { Videos, Live, Playlists };
    void channelVideos(const QString &channelId, const QString &next, std::function<void(ChannelPage)> done,
                       ChannelTab tab = ChannelTab::Videos);
    // A YouTube playlist's videos, in its order (the first 500).
    void videoPlaylist(const QString &id, std::function<void(QVector<Item>)> done);
    // The channel's About (from ChannelPage::aboutToken).
    void channelAbout(const QString &token, std::function<void(ChannelAbout)> done);
    // The channel's stream on air now, or an empty item (no id) when none.
    void liveNow(const QString &channelId, std::function<void(Item)> done);

    // The channel a video is on: its id ("UC..."), name (artist) and picture;
    // empty when not known. A play kept in the history has only the name, and
    // a stream's not even that.
    void channelOf(const QString &videoId, std::function<void(Item channel)> done);

    // A stream on air: how many watch it now and "Started streaming 4 hours
    // ago", as its page keeps them fresh. live is false once it has ended.
    struct Watching {
        bool live = false;
        QString title;
        qlonglong count = -1;
        QString shortCount;   // "951K"
        QString started;      // for a video, the day it was put up: "Dec 23, 2026"
    };
    void watching(const QString &videoId, std::function<void(Watching)> done);
    // The stream a channel has on air now (id and title), or an empty item.
    // answered is false when YouTube could not be asked. About 1 KB, where
    // liveNow reads the channel's whole page, some 350.
    void onAir(const QString &channelId, std::function<void(bool answered, Item stream)> done);
    // A stream's chat: the way in, then page by page.
    void chatStart(const QString &videoId, std::function<void(QString token)> done);
    void chat(const QString &token, std::function<void(ChatPage)> done);

    // A video's top comments, 20 at a time; commentsPage with a page's next
    // (or a comment's repliesToken) brings the rest. Nothing is written or
    // liked: the app only reads them.
    void comments(const QString &videoId, std::function<void(CommentsPage)> done);
    void commentsPage(const QString &token, std::function<void(CommentsPage)> done);

    // The region results are ranked for (Turkish songs first in Turkey).
    void setRegion(const QString &countryCode) { m_region = countryCode; }

    // The last request came to nothing because the network did not answer
    // (no name lookup, no connection), not because YouTube said no.
    bool unreachable() const { return m_unreachable; }

signals:
    // The network answers again after a request found it out of reach
    // (Windows just started and the app with it, a tunnel coming up): what
    // came to nothing can be asked for again.
    void online();

private:
    // Out of reach: YouTube is looked for every few seconds (an empty
    // answer, generate_204) until it answers, then online().
    void setUnreachable(bool off);
    QTimer m_probe;
    int m_probes = 0;
    void post(const QString &endpoint, const QJsonObject &body, std::function<void(const QJsonObject &)> done,
              bool youtube = false, int attempt = 0);
    void morePages(PlaylistPage page, const QString &token, int pages, std::function<void(PlaylistPage)> done);

    QNetworkAccessManager m_net;
    bool m_unreachable = false;
    QString m_region;
    int m_searchSerial = 0;
    int m_youtubeSerial = 0;
};

// Of the artists in a search answer whose name is `name` (case aside), the
// one with the largest audience: names are not unique ("NO.1" is three
// artists, and the first was a stranger with 683K while the rapper has
// 5.66M; Batin, 2026-12-05). Empty when none has that name.
QString biggestArtistNamed(const QJsonObject &answer, const QString &name);
// The params of YouTube Music's Artists search tab.
QString artistSearchParams();

} // namespace ytmusic
