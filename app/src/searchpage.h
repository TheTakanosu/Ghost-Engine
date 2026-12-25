#pragma once

#include "ytmusic.h"

#include <QColor>
#include <QHash>
#include <QPixmap>
#include <QSet>
#include <QTimer>
#include <QElapsedTimer>
#include <QWidget>

#include <functional>

class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class ThumbnailCache;
namespace icons { class IconButton; }
namespace tiles { class VideoCardDelegate; }

// What the top search box finds, as Spotify's search page shows it: lists in
// the library whose name matches, then songs, videos and playlists from
// YouTube Music. A song plays with YouTube Music's radio after it; a
// playlist opens to look at first and is saved to the library from there.
// A pasted YouTube or YouTube Music link opens its playlist, or its song.
// In YouTube mode (the switch at the top) it searches YouTube itself: every
// video, not only music, played on the video page.
class SearchPage : public QWidget {
    Q_OBJECT
public:
    void fitHomeGrid();   // also when the Video card size setting changes
    // How far a video was watched here, 0..1 (its card's red line).
    std::function<double(const QString &id)> progressFor;
    // The YouTube video whose card or row is at a point of one of the lists
    // here (empty id: none; the room between cards is no card's).
    ytmusic::Item videoAt(const QWidget *viewport, const QPoint &at, bool leftClick) const;
    void refreshProgress();   // the red lines of the cards shown, as they are now
    struct LibraryMatch {
        QString name;
        QString path;
    };

    SearchPage(ThumbnailCache &covers, QWidget *parent = nullptr);

    // Searches again unless it is what is already shown.
    void setQuery(const QString &text);
    QString query() const { return m_query; }
    void setRegion(const QString &countryCode) { m_client.setRegion(countryCode); }

    // The two scroll areas, for the app's smooth wheel scrolling.
    QList<QWidget *> scrollAreas() const;

    std::function<QVector<LibraryMatch>(const QString &)> libraryMatches;
    // Plays these in a list of their own; `audio` false for videos.
    std::function<void(const QVector<ytmusic::Item> &, const QString &name, int start, bool shuffle, bool audio)> onPlay;
    std::function<void(const QString &name, const QVector<ytmusic::Item> &)> onSave;
    // A list already in hand (the radio a search started), shown as a
    // playlist is: `playing` marked, Save to library as `saveAs`.
    void showLocalList(const QString &title, const QString &info, const QVector<ytmusic::Item> &songs, int playing,
                       const QString &saveAs);
    void markSaved();
    // The search the page went back to, for the box at the top to show.
    std::function<void(const QString &query)> onQueryShown;
    std::function<void(const QString &path)> onOpenLibrary;
    // The right-click menu for these songs (Play, Add to playlist...).
    std::function<void(const QVector<ytmusic::Item> &, const QPoint &global)> onMenu;
    std::function<void(const QString &)> onToast;
    // A row's + (Liked songs): clicked, and right-clicked for its own menu.
    std::function<void(const ytmusic::Item &)> onLike;
    std::function<void(const ytmusic::Item &, const QPoint &global)> onLikeMenu;
    // The songs in Liked songs (video ids), for the rows' + to show a tick.
    std::function<QSet<QString>()> likedIds;
    // Liked songs itself, newest first ("Artist - Track" split): an artist's
    // page shows the ones by that artist.
    std::function<QVector<ytmusic::Item>()> likedSongs;
    // Liked songs changed: the rows shown tick again.
    void refreshLiked();

    // YouTube mode's home, shown when it is opened with nothing typed: a grid
    // as YouTube's home has, made of what YouTube shows beside the videos
    // watched here last, newest first, and it goes on as it is scrolled.
    // Chips at the top: All, then the channels watched most.
    void showYouTubeHome();
    // The home feed loaded ahead, out of sight, so the first switch to the
    // YouTube side finds it (1.8.0).
    void prepareYouTubeHome();
    // F5: the Home, a channel's page or a chip filled again from the top.
    // False when none of them is shown.
    bool refreshHome();
    // These videos in the home's grid under a title (the History), until a
    // chip or the home is picked again.
    std::function<void()> onImportSubscriptions;   // the "Import your YouTube subscriptions" link on Following
    void showVideos(const QString &title, const QVector<ytmusic::Item> &items);
    // Whether the videos shown are the list showVideos gave this title (the
    // History page, for "Remove from history"); its scroll, to shown again
    // where it was.
    bool showingVideos(const QString &title) const;
    void rememberAvatar(const QString &channel, const QString &url);   // by its name, for the cards that have only that
    int homeScroll() const;
    void setHomeScroll(int value);
    // A channel's own videos, all of them page by page, under its name.
    void showChannel(const QString &channelId, const QString &name);
    // 0 all: what is on air, then its videos; 1 its videos; 2 its streams; 3 its playlists
    void setChannelTab(int tab);
    void pinLive();
    void openVideoPlaylist(const QString &id, const QString &title);
    void showChannelOf(const ytmusic::Item &video);   // its channel looked up first when not known
    // "Show less from this channel": its cards on the home put away (Undo on
    // each), and it is left out of the home from then on (youtube/showLess).
    void showLess(const QString &channelId);
    void undoShowLess(const QString &channelId);
    std::function<void(const QString &channelId, const QString &name)> onChannelShown;
    // The channel page's Follow: asked and told through the app.
    std::function<bool(const QString &channelId)> isFollowed;
    std::function<void(const QString &channelId, const QString &name, bool follow)> onFollow;
    void refreshFollow();
    bool youTubeMode() const { return m_youtube; }
    void setYouTubeMode(bool youtube);
    // The videos watched here, newest first, and the channels watched most.
    std::function<QStringList()> watchedVideos;
    // What the home (All) is made from, by how much was really watched.
    struct HomeTaste {
        std::function<double(const ytmusic::Item &)> score;   // how well a video fits
        std::function<int(const QString &)> timesShown;   // on Home, without being opened
        bool early = false;                 // little is known yet: subjects help out
        QStringList topics;                 // subjects picked, or the usual ones while early
        QStringList seeds;                  // videos to ask beside, the most telling first
        QStringList follow;                 // followed channels, those watched most first
        QVector<ytmusic::Item> goOn;        // left in the middle lately
        QHash<QString, int> seriesAt;       // a series, and the last episode watched of it
        QSet<QString> titles;               // what was watched, as plainTitle
    };
    std::function<HomeTaste()> homeTaste;
    std::function<QStringList()> watchedChannels;

    // A song's radio, then onPlay; the song alone when there is none.
    void playRadio(const ytmusic::Item &song);

    // An artist's page (Spotify's): its picture, its most played songs, its
    // albums and singles, and its radio. By id, or by a name looked up.
    void openArtist(const QString &id, const QString &name);
    QString viewTitle() const { return m_viewTitle; }
    void openArtistNamed(const QString &name, const QString &videoId = {});
    // An album, laid out as a playlist is: played in order, saved to the library.
    void openAlbum(const QString &id, const QString &title, const QString &cover = QString());
    // An artist's or album's Back when it was not opened from the results:
    // the app's own Back.
    std::function<void()> onBack;

    // What the page shows now, as a key and a way to show it again: the
    // app's Back and Forward. onViewChanged after each new view.
    QString viewKey() const { return m_viewKey; }
    std::function<void()> viewRestore() const { return m_viewGo; }
    std::function<void()> onViewChanged;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QListWidget *makeList(bool scrolls);
    void fill(QListWidget *list, const QVector<ytmusic::Item> &items, int shown);
    void fitHeight(QListWidget *list);
    void showResults();
    // The playlist page's "Back to results": the results of the search last
    // made, searched again when they are no longer in hand.
    void backToResults();
    void openPlaylist(const QString &id, const QString &title);
    void refreshCovers(const QString &id);
    void setStatus(const QString &text);
    void updateEmpty();
    void moreYouTube();
    void fillHome(bool reset);
    void homeMore();
    void homeChip(const QString &channel);
    int appendHome(const QVector<ytmusic::Item> &items);
    void searchInGrid(const QString &query);
    QVector<ytmusic::Item> picked(QListWidget *list, const QVector<ytmusic::Item> &items) const;

    ThumbnailCache &m_covers;
    ytmusic::Client m_client;
    QString m_query;
    QString m_lastQuery;   // the last search typed, kept between runs
    int m_serial = 0;

    QStackedWidget *m_views = nullptr;
    QScrollArea *m_resultsScroll = nullptr;
    QLabel *m_status = nullptr;
    QWidget *m_librarySection = nullptr;
    QWidget *m_libraryChips = nullptr;
    QWidget *m_songsSection = nullptr;
    QWidget *m_videosSection = nullptr;
    QWidget *m_playlistsSection = nullptr;
    QListWidget *m_songsList = nullptr;
    QListWidget *m_videosList = nullptr;
    QListWidget *m_playlistsList = nullptr;
    QPushButton *m_songsMore = nullptr;
    QPushButton *m_videosMore = nullptr;
    QVector<ytmusic::Item> m_songs, m_videos, m_playlists;
    int m_pending = 0;

    // YouTube mode.
    bool m_youtube = false;
    QPushButton *m_musicMode = nullptr;
    QPushButton *m_youtubeMode = nullptr;
    QWidget *m_youtubeSection = nullptr;
    QListWidget *m_youtubeList = nullptr;
    QPushButton *m_youtubeMore = nullptr;
    QVector<ytmusic::Item> m_ytVideos;
    QString m_ytNext;

    // YouTube home.
    QWidget *m_homeChips = nullptr;
    QListWidget *m_homeGrid = nullptr;
    QWidget *m_homePage = nullptr;   // the view the grid is on (inside it: the channel pair)
    QLabel *m_homeStatus = nullptr;
    tiles::VideoCardDelegate *m_homeCards = nullptr;
    QWidget *m_channelTabs = nullptr;
    int m_channelTab = 0;
    ytmusic::Item m_channelLive;   // on air now, first under All
    bool m_channelTabEmpty = false;
    QVector<ytmusic::Item> m_home;
    QStringList m_homeQueries;    // recent YouTube searches still to show a few of
    QHash<QString, int> m_homeByChannel;   // on the home so far, per channel
    int m_homeTurn = 0;
    HomeTaste m_taste;
    void homeRound();                       // the next screenful, from several places at once
    QSet<QString> m_homeTitles;             // shown already, as plainTitle or series and episode
    int m_homeLive = 0;
    // Cards come up together, their pictures with them, not one by one.
    void veilHome();
    void liftVeil();
    bool coversMissing();
    QWidget *m_veil = nullptr;
    QTimer m_veilTick;
    QElapsedTimer m_veilClock;
    QSet<QString> m_veilWait;               // cards in view whose picture is still to come
    qint64 m_veilFrom = -1;                 // when its cards were there
    qint64 m_veilIdle = -1;                 // since when nothing is asked for
    // What the last pages of Home showed: the next one is made of others.
    QList<QSet<QString>> m_homeLately;
    // What YouTube answered for Home in the last quarter of an hour. F5 draws
    // other cards from it and asks only for what is new (Batin, 2026-12-25:
    // so that YouTube does not block us).
    struct Kept { qint64 at = 0; QVector<ytmusic::Item> items; QString said; };
    QHash<QString, Kept> m_kept;
    const Kept *kept(const QString &key) const;
    void keep(const QString &key, const QVector<ytmusic::Item> &items, const QString &said = QString());
    void leaveHome();
    // F5 three times in a quarter of an hour may ask YouTube; further ones mix
    // the answers at hand, so the page still changes (Batin, 2026-12-25).
    QList<qint64> m_homeAsked;              // when those were
    bool m_homeFromKept = false;            // this page's first round asks nothing
    bool m_homeOfAll = false;               // the page standing is All, not a chip or a channel
    qint64 m_homeMade = 0;                  // when Home was filled, in seconds
    int m_homeVersion = 0;                  // what homeVersion said when the page was made
    // A new listener's first page (Batin, 2026-12-23): the week's most
    // watched where they live, by subject, and these to pick from. It gives
    // way to what is watched by itself.
    QWidget *m_topicBox = nullptr;
    QTimer m_topicSoon;
    void showTopics();
    QTimer m_inSight;                       // cards that stayed in view count as shown
public:
    std::function<int()> homeVersion;       // another number once there is more to go by
    std::function<bool()> goingBack;        // Back or Forward: the page as it was left
    std::function<bool()> wantsTopics;      // still little to go by
    std::function<void(const QStringList &ids)> onHomeShown;
    std::function<void(const QString &id)> onHomeOpened;
    bool onHome() const;                    // the home made for the viewer, no chip, search or channel
    void putAway(const QString &id);        // "Not interested": its card goes
private:
    void markHidden(const QString &channelId, bool hidden);
    QStringList m_homeFollow;       // followed channels not yet asked for their newest
    QSet<QString> m_homeFollowAll;  // every followed channel
    QStringList m_homeSeeds;      // videos whose side lists are still to ask for
    QSet<QString> m_homeSeen;
    class RemotePictures *m_avatars = nullptr;
    QHash<QString, QString> m_avatarOf;   // channel id -> its picture URL, for rows without one (feeds)
    // A channel's name (lower case) -> its picture URL, kept between starts:
    // History knows only the channel's name (Batin, 2026-11-20: its rows
    // had empty circles).
    QHash<QString, QString> m_avatarByName;
    bool m_avatarNamesDirty = false;
    QSet<QString> m_homeSeeded;   // videos already asked beside
    QString m_homeChannel;        // the chip picked; empty: All
    QString m_homeNext;           // a chip's search, its next page
    bool m_homeLoading = false;
    bool m_homeFixed = false;     // showVideos: nothing more is fetched
    bool m_homeSearch = false;    // the grid shows a search's results, not the home
    QString m_homeChannelId;      // the grid shows this channel's page
    QString m_homeChannelName;
    int m_homeSerial = 0;

    // The playlist view.
    QLabel *m_listKicker = nullptr;
    class PlaylistHeader *m_listHeader = nullptr;   // as the library's list pages have
    class QHBoxLayout *m_listHeadRow = nullptr;
    QString m_listName;
    bool m_listIsRadio = false;       // the ghost cover, not the songs'
    QPixmap m_radioCover;
    QColor m_radioColour;
    QVector<QPixmap> listCovers();
    void setListTitle(const QString &title);
    void foldListHeader();
    QLabel *m_listTitle = nullptr;
    QLabel *m_listInfo = nullptr;
    QListWidget *m_listSongs = nullptr;
    QPushButton *m_saveButton = nullptr;
    QString m_listCoverUrl;           // an album's own picture
    ytmusic::PlaylistPage m_list;

    // The artist view.
    QWidget *m_artistView = nullptr;
    class PlaylistHeader *m_artistHeader = nullptr;
    class QHBoxLayout *m_artistHeadRow = nullptr;
    QLabel *m_artistKicker = nullptr;
    QLabel *m_artistName = nullptr;
    QLabel *m_artistInfo = nullptr;
    QWidget *m_artistAbout = nullptr;
    QListWidget *m_artistSongs = nullptr;
    QListWidget *m_artistAlbums = nullptr;
    QListWidget *m_artistSingles = nullptr;
    QWidget *m_artistSongsSection = nullptr;
    QWidget *m_artistAlbumsSection = nullptr;
    QWidget *m_artistSinglesSection = nullptr;
    QWidget *m_artistAboutSection = nullptr;
    // The songs you liked by this artist (Miras, 2026-12-06), five until
    // "Show all".
    QListWidget *m_artistLiked = nullptr;
    QWidget *m_artistLikedSection = nullptr;
    QPushButton *m_artistLikedMore = nullptr;
    QVector<ytmusic::Item> m_artistLikedItems;
    QString m_artistAsked;   // the name it was opened by, which may differ from the page's
    bool m_artistLikedAll = false;
    void fillArtistLiked();
    QScrollArea *m_artistScroll = nullptr;
    ytmusic::ArtistPage m_artist;
    void buildArtistView();
    QPushButton *m_listBack = nullptr;
    QPushButton *m_artistBack = nullptr;
    bool m_fromResults = true;
    void noteOrigin();
    void setOrigin(bool fromResults);
    void goBack();
    void fitArtistTitle();

    // Search: artists and albums.
    QWidget *m_artistsSection = nullptr;
    QListWidget *m_artistsList = nullptr;
    QWidget *m_albumsSection = nullptr;
    QListWidget *m_albumsList = nullptr;
    QVector<ytmusic::Item> m_artists, m_albums;
    bool m_listFromLink = false;

    void noteView(const QString &key, std::function<void()> go, const QString &title = {});
    QString m_viewTitle;
    void showChannelHeader(bool shown);
    class ChannelHeader *m_channelHeader = nullptr;
    QString m_viewKey;
    std::function<void()> m_viewGo;
    QPoint m_clickFrom;   // where a press on a video grid began (one click plays)
};
