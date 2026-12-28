#pragma once

#include <functional>

#include "discordcard.h"
#include "interests.h"
#include "library.h"
#include "lyrics.h"
#include "offline.h"
#include "profile.h"
#include "wrapped.h"
#include "mpvclient.h"
#include "nowplayingpanel.h"
#include "resolver.h"
#include "searchpage.h"
#include "shortcuts.h"
#include "storyboard.h"
#include "tabs.h"
#include "thumbnails.h"
#include "youtube.h"

#include <QElapsedTimer>
#include <QHash>
#include <QPixmap>
#include <QPointer>
#include <QFileSystemWatcher>
#include <QSet>
#include <optional>
#include <QMainWindow>
#include <QTimer>

class NowPlayingBar;
class QButtonGroup;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QPushButton;
class QSplitter;
class QStackedWidget;
class QWidget;
namespace tiles { class RowDelegate; class VideoCardDelegate; }

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow();

    // Lists opened with the app (double-clicked .m3u files): moved into the
    // library and shown, the way osu! takes in a skin.
    void importFiles(const QStringList &paths);

protected:
    void closeEvent(QCloseEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void saveGeometrySoon();
    void startTour();          // the first-run tour (1.8.0); Settings shows it again
    bool m_firstRun = false;
    class QTimer *m_geometrySave = nullptr;
    bool dragOrResize(QObject *watched, QEvent *event);
    bool m_edgeCursor = false;   // the resize cursor is shown at a window edge

private:
    // "Videos" gave way to Downloaded and Imported (Batin, 2026-12-18: video
    // lists are made on the YouTube side now).
    enum Filter { AllLists, Songs, Downloaded, Imported };
    bool isImported(const Playlist &p) const;
    QString updateSignature() const;   // the newer parts and their versions
    // How the open list's songs are shown. Custom is the file's own order,
    // the only one a drag can change.
    enum class SortKey { Custom, Title, Artist, Added, Duration, Shuffled, Published };   // kept as numbers: new ones last

    QWidget *buildTopBar();
    QWidget *buildLibrary();
    bool m_youtubeLayout = false;
    class QStackedWidget *m_leftStack = nullptr;
    QPushButton *m_youtubeButton = nullptr;
    QList<QPushButton *> m_ytNav;   // Home, History
    QPushButton *m_ytSearchNav = nullptr;
    int m_ytMark = 0;   // the menu row lit: kYtSearch, an index of m_ytNav, or -1
    class QListWidget *m_ytLists = nullptr;
    class QListWidget *m_ytChannels = nullptr;
    QWidget *m_ytSidebar = nullptr;
    QList<QWidget *> m_ytWide;        // only while the menu is wide: titles, lists
    QPushButton *m_ytProfile = nullptr;
    bool m_ytCompact = false;
    void setYtCompact(bool compact);
    void padYtChannels();
    // Liked songs: the list's file (made on the first like), the song playing.
    QString likedPath(bool make);
    QString playingTarget() const;
    void toggleLiked();
    void toggleLiked(const QString &target, const QString &title);
    void markLikedRows();
    QSet<QString> likedIds();
    // The song (and a few of its lines) shown on the profile; no title clears it.
    void setProfileSong(const QString &target, const QString &title, const QString &artist, const QString &lines);
    void showProfileSong();
    void showRadioList(const QString &path, int at = -1);   // at: the row playing; -1 asks mpv
    // The artist's page on the search page; of several ("A & B"), the first.
    void goToArtist(const QString &artists, const QString &videoId = {});

    // Recommended songs under a song list (Spotify's): from the radio of
    // its last songs, those not in it yet; + adds one, Refresh shows others.
    // Private session (Spotify's): not written down, not on Discord. Not
    // kept: it ends with the app.
    // Sleep timer: pauses after some minutes, or when the song ends.
    QTimer m_sleep;
    bool m_sleepAtSongEnd = false;
    QString m_sleepSong;          // the song playing when "end of song" was picked
    void sleepMenu(const QPoint &global);
    // The equalizer's filter (@ghosteq), before Normalize's; band >= 0 moves
    // one band live (af-command), -1 builds it again.
    void applyEqualizer(int band);
    // Library + > Import from Spotify (no key, as the bot does).
    void importSpotify();
    bool m_private = false;
    std::function<void()> m_applyPresence;
    void tellPresence();   // once: what plays shows on the Discord profile
    void setPrivateSession(bool on);
    QLabel *m_playlistDesc = nullptr;   // the list's description, or "Add a description"
    void editDescription(int index);
    void showDescription();
    QWidget *m_recBox = nullptr;
    QWidget *m_recCard = nullptr;   // a sheet rising from the page's bottom
    QWidget *m_recShade = nullptr;  // its shadow over the songs
    QWidget *m_listPage = nullptr;
    void updateRecCard();
    QListWidget *m_recList = nullptr;
    QPushButton *m_recToggle = nullptr;
    QPushButton *m_recRefresh = nullptr;
    QLabel *m_recStatus = nullptr;
    QVector<ytmusic::Item> m_recPool;   // what the radios gave, not in the list
    QVector<ytmusic::Item> m_recShown;
    QSet<QString> m_recSeen;            // shown once: Refresh brings others
    QString m_recFor;                   // the list they are for
    int m_recSeed = 0;                  // how many songs from the end the next radio starts at
    int m_recSerial = 0;
    QWidget *buildRecommended();
    void setRecommendedOpen(bool open);
    bool m_recOpen = false;
    int m_recWanted = 0;          // the height it was left at, 0 for all its songs
    int m_recDragHeight = -1;     // while its top edge is pulled
    bool m_recAutoArmed = true;   // the end of the list may open it
    int listPageOverhead() const;
    int recShutHeight() const;
    int recNaturalHeight() const;
    void fitRecSheet();
    void loadRecommended(bool fresh, bool advance = false);   // advance: then show the next ones
    void showRecommended(bool refresh);   // refresh: the next ones, not the same
    void addRecommended(int row);
    void openLeftPanel(int left, bool grow, const std::function<void(int)> &done);
    int m_ytChannelPad = -1;
    ytmusic::Client m_ytClient;   // channel feeds for Following
    QHash<QString, ytmusic::Item> m_liveNow;   // followed channel id -> its stream on air
    QHash<QString, QString> m_channelAvatars;  // channel id -> its picture's URL (youtube/avatars)
    class QTimer *m_liveTimer = nullptr;
    int m_liveSerial = 0;
    void checkLive();
    void markLive();
    void markLiveRow(int row);   // one channel's face in the YouTube menu
    int m_markLivePass = 0;
    QPixmap channelFace(const QString &id, bool live, int side);
    void showVideoChannel();
    void applyUsage();
    QSet<QString> m_avatarAsked;   // channels whose picture was asked for once
    QWidget *buildHome();
    QWidget *buildPlaylistPage();
    QListWidget *makeShelf();

    void rescan();
    void refill();
    void fillShelf(QListWidget *shelf, const QVector<int> &indices);
    void openPlaylist(int index, bool keepView = false);
    void sortBy(SortKey key);
    void applySort();
    void filterSongs();
    QVector<int> shownOrder() const;
    void saveSongOrder();
    void removeSelectedSongs();
    void addSelectedSongsTo(const QString &path);
    void newPlaylist(const QString &folder = QString(), bool addSelected = false, bool audio = true);
    void toast(const QString &text, int ms = 2600);
    void songFailed(int entryId);
    bool cookiesSignedOut() const;
    // YouTube's suggestions after a video, the user's channels first.
    QVector<ytmusic::Item> rankRelated(const QVector<ytmusic::Item> &items, const QString &channel) const;
    // Updates (looked for once a day, or asked for) and the tray.
    void checkForUpdates(bool asked);
    void showUpdates();
    void buildTray();
    void updateTray();
    void showThanks();
    void quitForReal();

public:
    void bringToFront();
    void showMinimizedAtStartup();

private:
    void undoSongEdit();
    void applyPendingOrder();
    // Shuffle (taste.h): the list playing in an order that leans away from
    // what was heard lately, the playing song first, then what is queued.
    void shufflePlaying();
    void applyPendingShuffle();
    QVector<int> shuffleOrder(const QVector<PlaylistEntry> &entries, const QDateTime &at, quint32 seed);
    // "Don't play this song": passed over wherever it comes up by itself.
    bool isNever(const QString &target, const QString &name);
    void setNever(const QString &target, const QString &name, bool on);
    void setNeverArtist(const QString &artist, bool on);
    QString entryName(const QVariantMap &entry) const;   // "Artist - Title" of a song in mpv's list
    void saveQueue();
    QHash<QString, QString> m_putBack;   // put back in what plays by an Undo (target -> title): mpv names no list for them
    QString addedTitle(const QString &target) const;   // of one put in mpv's list by hand: mpv has no title for it until it plays
    void neverAction(QMenu *menu, const QString &target, const QString &name);
    void dropNever();
    void markNeverRows();
    void showHome();
    void showYouTube();
    // Lights the YouTube menu's row for the page that is open, and no other:
    // nav is an index of m_ytNav or kYtSearch (-1 none), list a video list's
    // index, channel a followed channel's id.
    static constexpr int kYtSearch = 100;   // past m_ytNav's indexes (4 is Liked videos now)
    void markYouTubeMenu(int nav, int list = -1, const QString &channel = QString());
    // The search: in the top bar, or the box in the middle (SearchPopup).
    void openSearch();
    void openSearchPopup();
    void setSearchMiddle(bool middle);
    class SearchPopup *m_searchPopup = nullptr;
    QPushButton *m_searchButton = nullptr;
    // Two apps in one: the music layout (library, lyrics, artists) and the
    // YouTube one (its own menu, home, channels). The top bar's video button
    // goes from one to the other, the new one sliding in.
    // `then`: a page to open in the new layout (instead of its home), before
    // the switch's animation takes its picture of it.
    void setYouTubeLayout(bool youtube, bool animate, const std::function<void()> &then = {});
    bool m_surfaceHeld = false;   // mpv's picture put away while a layout switch plays
    class QHBoxLayout *m_bodyBox = nullptr;   // the cards' row between the top strip and the bar
    QWidget *m_mainPanel = nullptr;   // the page's card, darker in the YouTube layout
    QWidget *m_shadows = nullptr;     // the cards' shadows on the grey ground
    bool m_liveBehind = false;   // a live stream paused or wound back
    // Videos kept for later in tabs (Batin, 2026-11-20): one mpv, a tab
    // loads nothing until it is clicked, then opens at its second.
    TabStrip *m_tabStrip = nullptr;
    QString m_tabPending;            // a picked tab's entry, until mpv has it
    QTimer m_tabsSoon;               // what plays, settled, told to the tabs
    void openInTab(const VideoTab &tab);
    void pickTab(int index);
    void closeTab(int index);
    void syncTabs();                 // the tab that plays follows what mpv plays
    void tabsChanged();              // shown or not, saved
    void tabMenu(int index, const QPoint &global);
    void showAllTabs(const QPoint &belowRight);   // the "+N" chip's list
    void fitTabs();                  // the strip leaves the island its room
    bool m_loadPaused = false;       // the next play() opens paused (a tab, Instant Play off)
    QString m_coverTarget;           // the tab whose cover stands in for its picture
    QString m_coverId;
    bool m_coverArrived = false;
    // A tab's page shown while something else plays (Batin, 2026-11-20).
    bool m_preview = false;
    VideoTab m_previewTab;
    QVector<ytmusic::Item> m_previewItems;   // its suggestions, when it has no list
    void startPreview(int index);
    void endPreview(bool showPlaying = true);
    void playPreview(const QString &target = {});   // empty: the tab's own video     // mpv has the tab's entry (a later one ends the cover)
    void togglePause();              // at a video's end: from its start again
    // Back and Forward between videos on the video page (Batin, 2026-11-20).
    QHash<QString, double> m_videoSeconds;   // where each video was left
    QString m_lastPath;
    double m_lastPos = 0;
    QString m_videoArrival;          // a video Back went to, until mpv has it
    class NowIsland *m_island = nullptr;   // "Now playing" in the top bar while a video plays off its page
    void applyLayoutColors();
    bool m_pictureAway = false;   // left the video's page: sound only, no corner player
    bool m_miniAsked = false;     // the page's mini player button was pressed
    void holdSurfaceWhile(QObject *animation);
    QWidget *buildYouTubeSidebar();
    void fillYouTubeSidebar();
    void showVideoHistory();
    // Watch later: videos kept to watch, newest first (youtube/watchLater, JSON).
    QVector<ytmusic::Item> watchLater() const;
    void setWatchLater(const QVector<ytmusic::Item> &items, bool keep);
    void showWatchLater();
    // Followed channels, kept as "id<TAB>name" lines in the settings.
    QList<QPair<QString, QString>> following() const;
    bool follows(const QString &channelId) const;
    void setFollowing(const QString &channelId, const QString &name, bool on);
    void showFollowing(const QString &onlyChannel = QString());
    void importSubscriptions();   // into Following: from the browser (yt-dlp) or Google Takeout
    void subscriptionsFromBrowser(const QString &browser, const QString &browserName);
    void followImported(const QList<QPair<QString, QString>> &channels, const QString &from);
    void updateFollowButton();
    int m_followSerial = 0;
    std::optional<QString> m_followWaiting;   // Following came empty for want of a network: shown again when it is back
    QString m_panelChannelId;        // the playing video's channel, for Follow
    QString m_panelChannelName;
    QString m_videoChannelId;        // the video page's channel, from its description
    QString m_ratedId;               // the video its Like / Dislike are for
    QString m_healPath;              // the video last opened again after its stream ended early
    int m_heals = 0;                 // how often, for that one, lately
    QElapsedTimer m_healClock;       // since the last time
    bool m_stripDrag = false;
    // What the Up next card offers: entries of mpv's list (disliked ones
    // passed over), or (pos -1) suggestions from under a playlist.
    struct UpNext { QString target; QString title; int pos = -1; };
    QVector<UpNext> m_upNext;        // the splitter dragged from the YouTube menu's shadow strip
    static int rating(const QString &id);   // 1 liked, -1 disliked, 0 neither
    ytmusic::Item playingVideoItem() const;   // the video page's video
    QString m_audioLang;             // the dub picked (empty: original)
    QHash<QString, QString> m_subscriberText;   // channel id -> "527M subscribers", from its page
    QString videoFormat(int height) const;   // ytdl-format for a cap and m_audioLang
    // Notifications: new videos of the channels whose bell is on.
    QStringList notifyChannels() const;
    void setNotify(const QString &channelId, const QString &name, bool on);
    void checkNotifications();
    void refreshBell();
    void forgetNotice(const QString &videoId);   // a video that is gone, out of the bell's menu
    void showNotifications();
    void bellHand(bool open);
    QPushButton *m_bellButton = nullptr;
    QLabel *m_bellDot = nullptr;
    QTimer m_notifyTimer;
    QVector<ytmusic::Item> likedVideos() const;
    void showLikedVideos();
    void showYtPlaylists();
    void fillYtPlaylists();
    void playlistTileMenu(int index, const QPoint &global);   // Play, Add to queue, Remove from library
    QWidget *m_ytPlaylistsPage = nullptr;
    QListWidget *m_ytPlaylistsGrid = nullptr;
    void showProfile();
    void showSettings();
    void showShortcuts();
    void runShortcut(const QString &action);
    void toggleSubtitles();
    void keepSubtitles(const QVariant &sid);   // on or off, and in which language, for the next videos
    static QString subtitleOrder(const QStringList &languages);
    void captionsSaid(const QString &json);   // captions.lua: a translation refused, or here after all
    QElapsedTimer m_subtitlePicked;  // since one was picked by hand
    QElapsedTimer m_captionsTold;
    QString m_lastSubtitle;          // "lang|title" of the one last on
    void flashVideoBar();
    QElapsedTimer m_barFlash;
    bool youTubeKey(class QKeyEvent *key);   // the video page's, where no shortcut has the key
    void toggleLyrics();
    // The song mpv is on, as artist and track for a lyrics search.
    std::pair<QString, QString> playingSong() const;
    void lookUpLyrics();
    void tintLyrics();
    void applyLook();
    // Song lists play with no mpv window when the user chose so (Settings).
    void sendWindowChoice();
    void markPlaying();
    void layoutHeader();
    void fitTitle();
    void placeNameEdit();
    static QString titleSheet(qreal points, bool hidden);
    qreal m_titlePt = 40;
    void renamePlaylist(int index);
    void finishRename();
    void renameTo(int index, const QString &name);
    void movedPlayed(const QString &from, const QString &to);
    void importStray(bool ask);
    void fillDurations();
    void openPlayingList();
    void exportPlaylist(int index);
    void exportPlaylistText(int index);   // "Artist - Song" lines, for Spotify converters
    void changeZoom(qreal step);
    void applyZoom(qreal zoom);   // changeZoom gathers wheel steps, this applies them once
    QTimer *m_zoomSoon = nullptr;
    QLabel *m_zoomPill = nullptr;   // "120%" at once, while the change waits
    bool m_sideMuted[2] = {false, false};   // the music side's sound off, the YouTube side's
    bool m_lastKindVideo = false;
    bool m_songRepeat = false;       // repeat this song was on when a video took over
    // A new video's first frame awaited: its thumbnail shows meanwhile, not
    // the last frame of the one before (Batin, 2026-11-20).
    QString m_frameWaitPath;
    Storyboard m_storyboard;         // the playing video's timeline pictures
    QElapsedTimer m_resumeClock;     // a video opened at a kept second...
    bool m_playedAudio = false;      // the list last started was songs
    QString m_resumePath;            // ...this one; ended at once, it starts over   // what this mpv played last was a video (volumes per side)
    qreal m_zoomTarget = 1.0;
    static QString relativeTime(const QDateTime &when);
    QString videoByline(const QString &id);
    void deletePlaylist(int index);
    void reopenAfter(const QString &path);
    void syncSearchWidth();
    void fitLibraryHead();
    void foldHeader();
    QString memoryUsage() const;
    void tieToApp(qint64 pid);
    int headerTallNow() const;
    void snapCompactLibrary();
    QPixmap grabStill() const;
    bool panelFits() const;
    int compactBelow() const;
    void setLibraryCompact(bool compact);
    // `order`: the entries in the order to play them, when the list is shown
    // sorted; empty plays the file's order. `startAt` -1: from the top, which
    // is the first song not hidden ("Don't play this song", "... artist").
    void play(const QString &path, bool shuffle = false, int startAt = -1, const QVector<int> &order = {});
    void playOpen(int startAt, bool shuffle = false);
    void addFolder();
    void showLibraryMenu(const QPoint &pos);
    // A playlist's menu, from its row in the library or its cover on its page.
    void showPlaylistMenu(int index, const QPoint &at);
    void setLibraryDense(bool dense);
    void newFolder(const QString &thenMove = QString());
    void moveToFolder(const QString &path, const QString &folder);
    void renameFolder(const QString &folder);
    void deleteFolder(const QString &folder);
    void saveOpenFolders();
    // The library panel's own order: pinned rows first, rows nobody placed
    // yet (new ones) next, then the order the last drag left.
    QStringList arranged(const QStringList &keys, const QString &level) const;
    void libraryDrop(const QStringList &moving, const QString &targetKey, int position);
    void togglePin(const QString &key);
    void renameKey(const QString &from, const QString &to);

    QVector<QPixmap> coversFor(int index);
    // A picture chosen for a list replaces its collage. Kept apart from the
    // .m3u, under the list's file name, which a move or rename keeps.
    static QString customCoverPath(const QString &playlistPath);
    void chooseCover(int index);
    void removeCover(int index);
    QStringList coverIds(const Playlist &p, int wanted);
    QString idForTarget(const QString &target);
    QString findMpv() const;
    void explainSmartAppControl();
    // The file of the list mpv is playing. A list moved into a folder while
    // playing keeps its file name, so it is found by that.
    QString playingListPath() const;
    void rememberPlayed(const QString &path);
    // The top search box: the search page after a short pause in typing,
    // and back to the page before it when the box is emptied.
    void runSearch();
    void playFound(const QVector<ytmusic::Item> &items, const QString &name, int start, bool shuffle, bool audio);
    void saveFound(const QString &name, const QVector<ytmusic::Item> &items);
    void foundMenu(const QVector<ytmusic::Item> &items, const QPoint &global);
    void forgetPlay(const QString &id, const QString &title, const QString &artist);   // out of the history
    // `videos`: only video lists (the YouTube side's), else only song lists.
    void fillAddTo(QMenu *to, const QVector<PlaylistEntry> &entries, const QString &skip = QString(), bool videos = false);
    bool likedHas(const QString &target);
    void likeMenu(const QString &target, const QString &title, const QPoint &global);
    void copyLink(const QString &id, bool song);
    // Add to queue / Play next: the songs go into mpv's list right after
    // the one playing (Play next before the queue, Add to queue after it),
    // and leave it once played, so the list's own order and the playing
    // row's mark (matched by path) stay as they were.
    void queueSongs(const QVector<PlaylistEntry> &songs, bool next);
    void syncQueue();
    bool playingQueued() const;
    // A song the queue or Autoplay put in: in no list's file, and mpv gives
    // it no playlist-path; the list it came between is the one last known.
    bool playingAdded() const;
    mutable QString m_lastListPath;
    QString positionText();   // "3 of 12", "From queue", "Autoplay"
    QSet<qint64> m_queueIds;            // mpv playlist entry ids put in by the queue
    QSet<qint64> m_knownIds;            // every id of mpv's list at the last look
    QStringList m_queuePending;         // targets loaded, ids not seen yet
    QHash<QString, QString> m_queueTitles;   // target -> "Artist - Title", for Next in queue
    // Autoplay: at a song list's last song, with repeat off, its radio is
    // put after it (Settings > Playback > Autoplay).
    void maybeAutoplay();
    void applyNormalize();   // Settings > Playback > Normalize volume, into mpv's audio filters
    QString m_autoplayFor;                   // the song whose radio was asked for
    QHash<QString, QString> m_autoplayTitles;
    QHash<QString, QString> m_suggestedTitles;   // a lone video's suggestions, added to its list
    static QString foundFolder();

    Library m_library;
    ThumbnailCache m_covers;
    youtube::Matches m_matches;
    CoverResolver m_resolver;
    MpvClient m_mpv;
    Filter m_filter = AllLists;
    int m_open = -1;              // playlist shown on the playlist page
    bool m_compact = false;

    // window chrome
    QWidget *m_topBar = nullptr;
    QPushButton *m_maxButton = nullptr;
    QList<QWidget *> m_chromeButtons;

    // library panel
    QSplitter *m_split = nullptr;
    QWidget *m_libraryPanel = nullptr;
    QWidget *m_libraryHead = nullptr;
    QLabel *m_libraryTitle = nullptr;
    QPushButton *m_collapse = nullptr;
    QPushButton *m_viewToggle = nullptr;
    QPushButton *m_addButton = nullptr;
    QPixmap m_likedCover;   // Liked songs' own, drawn in m_likedAccent
    QColor m_likedAccent;
    QString m_likedFile;      // liked/path, cleaned, for coversFor
    bool m_likedKnown = false;
    QHash<QString, QPixmap> m_customCovers;   // by customCoverPath(); a null one: none
    struct RadioCover {
        QColor colour;
        QPixmap picture;
    };
    QHash<QString, RadioCover> m_radioCovers;   // saved radios' ghosts, by path
    QSet<QString> m_openFolders;   // library folders showing their playlists
    // Each list's song titles ("artist - track"), read once per file date,
    // so the library search finds songs without opening hundreds of files
    // on every key.
    QHash<QString, QPair<QDateTime, QStringList>> m_titleCache;
    QLabel *m_libraryEmpty = nullptr;   // over the library while a search finds nothing
    QString m_lastToggled;         // a double-click is two clicks; see buildLibrary
    QElapsedTimer m_toggleClock;
    QWidget *m_chipRow = nullptr;
    QButtonGroup *m_chips = nullptr;
    QLineEdit *m_search = nullptr;
    QLineEdit *m_librarySearch = nullptr;
    QPushButton *m_libraryFind = nullptr;
    QListWidget *m_libraryList = nullptr;
    tiles::RowDelegate *m_rowDelegate = nullptr;

    // pages
    QStackedWidget *m_pages = nullptr;
    struct QueuedPlay { QString path; bool shuffle = false; int startAt = 0; QVector<int> order; double seconds = 0; };
    class SettingsPage *m_settings = nullptr;
    class VideoPage *m_videoPage = nullptr;
    // Video lists play inside the app: mpv draws into the video page (it is
    // started with --wid). One mpv still; it is started again, at the same
    // song and second, when it has to move in or out of the app.
    bool m_mpvEmbedded = false;     // the mpv talked to draws into the page
    bool m_launchEmbedded = false;  // the one being started will
    bool m_videoPoppedOut = false;  // moved to mpv's own window by the user
    bool m_videoFull = false;
    bool m_fullSettled = false;     // full screen is reached: the window is kept there
    QString m_preparedFor;          // the video whose next one was asked for
    void prepareNextVideo();
    static QPixmap blackStill();
    QPixmap waitingCover();
    bool m_wasMaximized = false;
    int m_libraryWidthBeforeFull = 300;
    bool m_compactBeforeFull = false;
    QElapsedTimer m_restoreLibraryUntil;
    void restoreLibraryWidth();
    double m_startSeconds = 0;      // where the next started mpv begins
    std::optional<QueuedPlay> m_restartPlay;
    QString m_videoListPath;
    bool m_resetStart = false;       // a quality change reloaded at a second
    int m_resetStartPos = -1;        // the entry reloaded there
    static constexpr int kChannelsShown = 7;   // followed channels before "Show more"
    bool m_ytChannelsAll = false;
    void showMoreChannels(bool all);
    bool m_resetStartReloaded = false;   // the old file has ended since (time-pos was unavailable)
    void armStartReset(int entry, bool newList = false);
    // An entry YouTube refused at first: mpv is on the next one for a moment
    // before ghost.lua opens it again, and it is to begin at its second still.
    double m_startSecond = 0;
    QElapsedTimer m_startLost;
    bool m_resetStartThere = true;   // that entry is what mpv is at (a new list reaches it through 0)
    void noteItem(const ytmusic::Item &it);   // its age and whether it is on air, for the list beside the video
    QHash<QString, qint64> m_cameAt;   // video id -> when it came out, for those less than a day old
    QSet<QString> m_onAir;   // the streams known to be on air now
    QSet<QString> m_channelNamesAsked;
    void nameChannels();     // the history's videos without a channel
    QHash<QString, QString> m_descriptions;   // video id -> its description
    QString m_describing;            // the id being fetched
    QHash<QString, int> m_describeTries;   // video id -> failed asks in a row
    void describeVideo(const QString &id);
    void refreshWatching();   // a stream on air: how many watch it now
    QTimer m_watchingTimer;
    QString m_watchingId, m_watchingShort, m_watchingFull;
    QHash<QString, QString> m_songInfo;   // a song's entry -> what yt-dlp printed about it
    // `playing`: it is what mpv plays now, so "For the curious" shows mpv's
    // view of it; `video`: a YouTube video, not a song.
    void showSongInfo(const QString &target, const QString &title, const QString &artist, bool playing = false,
                      bool video = false);
    void fillCurious(class SongInfoDialog *dialog);
    void fetchSongInfo(const QString &key, const QString &url, std::function<void(const QString &printed)> done);

    // The now playing view at the right, beside the page.
    class NowPlayingPanel *m_panel = nullptr;
    class QSplitter *m_rightSplit = nullptr;
    ArtistLookup m_artists;

    // The profile page: who is listening (from Discord), what plays now, and
    // what has been played most.
    DiscordProfile m_profile;
    DiscordCard m_card;
    RemotePictures m_pictures;
    // Sharing: a copy of the list with the profile card in it, put on the
    // clipboard as a file to paste into a Discord chat.
    void shareList(int index);
    QWidget *m_sharedBy = nullptr;   // "Shared by" under a received list's name
    QLabel *m_sharedAvatar = nullptr;
    QLabel *m_sharedText = nullptr;
    QString m_sharedAvatarUrl;
    void showSharedBy(const QString &tag);
    ListeningStats m_stats;
    Interests m_interests;           // what YouTube's Home is made from
    Interests::Video m_interestNow;  // the video on, and the seconds of it not told yet
    double m_interestSeconds = 0;
    void tellInterests();
    void interestsPast();            // once, from what the app knew before
    Wrapped m_wrapped;
    int m_historyShown = 20;      // rows of History on the profile; "Show more" adds 50
    bool m_videosSorted = false;  // old song counts that were videos, moved over once
    ProfilePage *m_profilePage = nullptr;
    QWidget *m_profileScroll = nullptr;
    SearchPage *m_searchPage = nullptr;
    QWidget *m_shortcutsScroll = nullptr;
    QWidget *m_beforeSearch = nullptr;
    QTimer m_searchTimer;
    QListWidget *m_topLists = nullptr;
    class QPushButton *m_profileButton = nullptr;
    class QPushButton *m_gearButton = nullptr;
    QTimer m_profileSoon;
    QTimer m_resumeSave;
    QTimer m_markSoon;   // the rows' playing mark once mpv's values have settled
    void refreshProfile();
    // "Pick up where you left off": where mpv is, kept every few seconds and
    // on quitting, then shown in the bar while nothing plays.
    void saveResume();
    void showResume();
    // The music side's bar lets a playing video go to the island (Batin, 2026-12-07).
    void updateBarDetached();
    void resume();
    void refreshProfileUser();
    // A song counts as played after 30 seconds of it.
    void trackListening();
    QString m_listenPath;
    double m_listenLast = 0;
    double m_listenSeconds = 0;
    bool m_listenVideo = false;
    QTimer m_openingWatch;   // a song still not open: is YouTube reachable at all?
    bool m_dnsWarned = false;   // what m_listenSeconds were of
    bool m_listenCounted = false;
    Lyrics m_lyrics;                 // the playing song's, once found
    bool m_panelOpen = true;
    bool m_eqInChain = false;
    QHash<QString, double> m_watched;   // video id -> how far it was watched, 0..1
    // A click bound to "Open a video in a new tab", on a video: opened.
    bool tabClick(QWidget *on, class QMouseEvent *mouse);
    void openRowInTab(const QString &target, const QString &title);
    bool m_bellHand = false;        // the bell's menu is open: bellHand
    bool m_handSet = false;         // and the hand is held over it
    bool m_openerDown = false;      // pressed on the button whose menu is open
    bool m_tabClicked = false;      // that click's release is not a click of its own
    QObject *m_pressOn = nullptr;   // the last left press on a list, for a double-click Qt missed
    quint64 m_pressTime = 0;
    QPoint m_pressAt;
    QStringList m_watchedOrder;        // newest first, 400 kept
    void rememberWatched(const QString &id, double part);
    void forgetWatched(const QString &id);   // empty: all of them
    void writeWatched();
    double keptSecond(const QString &id) const;   // where a video opened again goes on from, 0 for its start
    int m_miniCorner = 3;   // the page corner the corner player keeps (0 TL, 1 TR, 2 BL, 3 BR), -1 where dropped        // @ghosteq is in mpv's audio filters now
    QString m_panelFacts;            // the video whose credits the panel shows
    QString m_panelChannel;          // and its channel, the artist's
    QTimer m_panelSoon;
    void refreshPanel();
    void updatePanelVisibility();
    // The queue at the right, in the now playing view's place.
    void refreshQueue();
    int playingFileIndex() const;
    void setQueueOpen(bool open);
    class QueuePanel *m_queuePanel = nullptr;
    // Windows' media box and the taskbar preview's buttons.
    class MediaControls *m_media = nullptr;
    void updateMedia();
    QPixmap customAvatar() const;   // the profile picture chosen here, else null (Discord's)
    QString m_mediaShown;   // what the media box was last given (title, artist, cover)
    QWidget *m_rightPane = nullptr;
    class QStackedLayout *m_rightStack = nullptr;
    bool m_queueOpen = false;
    // A song of a song list played as its music video, and back.
    bool songVideo() const;
    void setSongVideo(bool on);
    // "Mini video": this one song's video in the now playing view, where its
    // cover was; the next song is sound again.
    bool panelVideo() const;
    void setPanelVideo(bool on);
    bool m_findingMini = false;
    QString m_miniPath;              // the song "Mini video" was asked for
    bool m_fullFromPanel = false;    // full screen asked for from the view
    void songVideoChanged();
    bool m_findingVideo = false;     // asked for, not playing yet
    bool m_wantVideoPage = false;
    bool listIsAudio(const QString &path) const;
    int embedFor(bool audio) const;   // 1 inside the app, 0 outside, -1 either
    void restartPlayer(const QueuedPlay &q, double seconds);
    void playVideoEntry(int index);   // of mpv's list, from its red line
    void stepEntry(int by);           // the next (1) or previous (-1) one
    bool m_lastWasVideo = false;      // m_lastPath is a video, not a song
    void showVideoPage();
    void updateVideoPage();
    // mpv's window over the video page's screen, or small in the corner (the
    // mini player) while a video plays and another page is open; the bar of
    // controls over it shows while the mouse moves on the picture.
    void placeSurface();
    void keepMiniInCorner();
    void placeWithPage();
    // While a panel edge is dragged mpv's window is put away and the
    // thumbnail shows in its place: resized on every step, mpv held up the
    // drag (its window shares this window's input queue).
    void startSurfaceDrag();
    bool m_surfaceDrag = false;
    QPixmap m_pressedStill;
    QRect m_normalPlace;
    QRect m_normalTold;      // what Windows had as it was maximised
    bool m_wasZoomed = false;
    QRect m_normalAtStart;   // in Windows' words, until it is told
    void keepGeometry();
    void keepNormalPlaceOnScreen();
    void keepFrameStyle();
    int m_libraryWanted = -1;
    int m_chipsWidth = 0;
    int m_unfoldTo = 0;   // the library's width before the zoom folded it; 0: it did not
    void *m_playerJob = nullptr;   // kills the embedded mpv when the app ends, however it ends   // the library panel's width the chips need, counts left out   // the library's width about to be set, for panelFits   // the window's normal size while full screen hides it   // the picture as it was when a panel's edge was pressed
    QTimer m_surfaceDragEnd;
    bool m_placeWithPage = false;
    void schedulePlace();
    void watchVideoMouse();
    void extendSingleVideo(const QString &list, const QString &id);
    void adoptRelated(const QString &list, const QVector<PlaylistEntry> &entries);   // a lone video's side list: what YouTube suggests next
    // More of it as the page is scrolled down, and F5 for a fresh one.
    void addRelated(const QString &list, const QString &id, const QString &next);
    void moreRelated();
    // Under a playlist's box on the video page: suggestions for what plays.
    void askSide(bool more);
    QString m_sideId;                 // the video they are for, empty: none under this list
    QString m_sideNext;
    QSet<QString> m_sideSeen;
    bool m_sideBusy = false;
    // "2. Bölüm" after "1. Bölüm": the next three episodes of what plays.
    // `known`: numbers not to look for.
    void findEpisodes(const QString &title, const QString &id, const QSet<int> &known,
                      std::function<void(const QVector<ytmusic::Item> &)> done);
    void offerEpisodes(const QString &list, const QString &id);
    void placeEpisodes(const QString &list, const QString &id, const QVector<ytmusic::Item> &episodes, int tries);
    ytmusic::Client m_episodeClient;  // its own: a newer search silences an older one's answer
    int m_episodeSerial = 0;
    QString m_episodesFor;
    bool refreshRelated();
    QString m_relatedList;            // the lone video's list the side list belongs to
    QString m_relatedId;              // the video it was asked for
    QString m_relatedNext;            // YouTube's token for the next page, empty at the end
    QSet<QString> m_relatedSeen;      // ids in the list already
    bool m_relatedBusy = false;
    bool m_relatedAsked = false;      // its first page was asked for (m_relatedNext means something)
    int m_relatedEmpty = 0;           // pages in a row that brought nothing new
    QSet<QString> m_extendedLists;
    bool searchOpen() const;
    void offerNextVideo(bool count = true);   // count: down to the next, when Autoplay is on   // a video ended: the Up next card
    QString m_keepOpen;      // what mpv's keep-open was set to here
    bool m_playNextUnpaused = false;   // Up next's Play: unpause the next once it begins
    bool openPlayingChannel(bool always = false);   // a playing YouTube video's channel, on the YouTube side   // the search box over the window
    bool videoShowing() const;
    QTimer *m_placeTimer = nullptr;
    QTimer *m_videoMouse = nullptr;
    QPoint m_lastVideoMouse;
    int m_videoMouseStill = 0;
    bool m_surfaceOnPage = false;
    bool m_miniClosed = false;      // the mini player was closed for this video
    std::optional<QPoint> m_miniAt; // where it was dragged to
    QRect m_miniPages;              // the page, on the screen, when it was put in its corner
    std::optional<QPoint> m_pinnedAt; // where it is while pinned over other programs
    int m_miniWidth = 0;            // as it was sized (0: the default)
    QElapsedTimer m_miniOpened;     // since it opened anew
    bool m_miniFresh = true;        // it opens anew next: bottom right, its usual size
    QRect m_pagesSeen;              // the page on the screen, when last not minimised
    QPointer<QWidget> m_beforeVideo; // the page the video page was opened over
    QPointer<class SpotifyImportDialog> m_spotifyImport;   // Import from Spotify, while open
    QString m_speedPath;   // the file the speed was last put back to 1x for
    QRect m_videoArea;              // the picture's visible part, global
    bool m_barFits = false;         // its bottom edge is in view, so the controls can show there
    int m_keepAspect = -1;          // what mpv was last told: its window has the video's shape
    // A video list's page shows its videos as YouTube's grid of cards.
    tiles::VideoCardDelegate *m_cardDelegate = nullptr;
    class QStyledItemDelegate *m_rowDelegateSongs = nullptr;
    QWidget *m_columnsBar = nullptr;
    bool m_videoGrid = false;
    void setVideoGrid(bool grid);
    void fitVideoGrid();
    bool m_fittingGrid = false;   // laying it out resizes the view, which asks for it again
    void setVideoFullScreen(bool full);
    LyricsSource m_lyricsSource;
    OfflineStore m_offline;
    class QPushButton *m_downloadButton = nullptr;
    void showDownloadState();
    void toggleDownload(int index);
    QStringList targetsOf(const Playlist &p) const;
    LyricsView *m_lyricsView = nullptr;
    QString m_lyricsKey;           // the song the lyrics page is for
    QWidget *m_beforeLyrics = nullptr;
    QLabel *m_greeting = nullptr;
    QLabel *m_toast = nullptr;
    QTimer m_toastTimer;
    std::function<void()> m_toastAction;   // the toast's link (Undo), if it has one
    // A toast with a link at its end ("Skipped sponsor · Undo").
    // A tip: one line at the moment a feature could help, each once ever, one
    // a day, off in Settings (Batin, 2026-12-20). `used`: known already.
    void tip(const QString &id, const QString &text, const QString &link = {}, std::function<void()> action = {});
    void tipSkipped();                // a song skipped early: again and again, "Don't play this song"
    void toastWithAction(const QString &text, const QString &link, std::function<void()> action, int ms = 5000);
    // SponsorBlock (1.8.0): the parts of the playing video to skip, asked
    // for by a hash prefix and handed to sponsorblock.lua.
    void sponsorCheck();
    void sponsorAsk();
    class QNetworkAccessManager *m_sbNet = nullptr;
    QString m_sbId;          // the video the parts were asked for
    bool m_sbAsking = false;

    // Back and Forward, as Spotify's arrows: each place visited (a list, a
    // channel, a search, the video page...) as a key and a way to show it again.
    struct Place {
        QString key;
        QString title;          // its name in Back's right-click list
        QString coverId;        // a video's, for its picture there
        bool youtube = false;   // the layout it was in
        std::function<void()> go;
    };
    Place herePlace();
    void noteVisit();
    void goHistory(bool forward);
    void historyMenu(bool forward, const QPoint &global);
    QIcon placeIcon(const Place &place);
    void updateHistoryButtons();
    QVector<Place> m_backPlaces;
    QVector<Place> m_forwardPlaces;
    Place m_here;
    bool m_navigating = false;
    QTimer m_visitSoon;
    QPushButton *m_backButton = nullptr;
    QPushButton *m_forwardButton = nullptr;
    class UpdateChecker *m_updates = nullptr;
    bool m_updateAsked = false;     // the check was asked for, so say "up to date" too
    QPushButton *m_updateButton = nullptr;   // the top bar's, while something is behind
    class QSystemTrayIcon *m_tray = nullptr;
    QString m_importedPath;   // the list its notification opens when clicked
    void notifyWindows(const QString &title, const QString &text);
    void openImported();
    void unlikeVideo(const QString &id);
    void askCovers(int round, const QStringList &targets, int from);
    int m_unseen = -1;      // the picture scrolled out of sight, as mpv was last told
    int m_coverRound = 0;   // the list whose covers are being asked for
    class TrayMenu *m_trayMenu = nullptr;
    bool m_quitting = false;        // Quit, not the window's close button kept in the tray
    QSet<int> m_failedSongs;        // entries that failed since a song last opened
    bool m_failNoticeShown = false;
    QWidget *m_welcome = nullptr;   // Home's card while the library is empty
    QWidget *m_statsRow = nullptr;
    QLabel *m_recentAddedTitle = nullptr;
    QLabel *m_emptyHint = nullptr;
    QLabel *m_statLists = nullptr;
    QLabel *m_statSongs = nullptr;
    QLabel *m_statHours = nullptr;
    QLabel *m_statNew = nullptr;
    QListWidget *m_recentAdded = nullptr;
    // "New from artists you follow" on the music Home (Batin, 2026-12-18):
    // what a followed artist put out since it was last looked at.
    QWidget *m_releasesTitle = nullptr;
    QListWidget *m_releases = nullptr;
    QTimer m_releasesTimer;
    class QNetworkAccessManager *m_releaseNet = nullptr;
    void checkReleases();
    void askNextRelease();
    QStringList m_releaseQueue;   // followed channels still to ask this round
    void showReleases();
    QListWidget *m_recentPlayed = nullptr;
    QLabel *m_recentPlayedTitle = nullptr;
    QWidget *m_playlistCover = nullptr;
    QLabel *m_playlistKind = nullptr;
    QLabel *m_playlistName = nullptr;
    QLabel *m_playlistInfo = nullptr;
    QHBoxLayout *m_headRow = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QElapsedTimer m_splitMoved;      // a panel edge was just dragged
    QLineEdit *m_songSearch = nullptr;
    bool m_renameCancelled = false;
    int m_playingRow = -1;
    QPushButton *m_addedHeader = nullptr;
    QList<std::pair<SortKey, QPushButton *>> m_sortButtons;
    SortKey m_sortKey = SortKey::Custom;
    bool m_sortDescending = false;
    QDateTime m_shuffleAt;         // when it was shuffled: plays since do not move its songs
    quint32 m_shuffleSeed = 0;     // the order a shuffled list is shown in
    QWidget *m_pageShuffle = nullptr;
    // A video list's Sort, YouTube's: the columns' names are a song list's.
    QPushButton *m_videoSort = nullptr;
    void sortVideos(SortKey key, bool descending);
    void saveSort();
    QTimer m_datesSoon;              // upload dates came in: sorted by them again
    // A card dragged to another place in its list.
    int m_cardDrag = -1;             // the row pressed, -1 none
    bool m_cardDragging = false;
    QPoint m_cardPress;
    QWidget *m_cardMark = nullptr;   // where it would go
    int cardDropRow(const QPoint &at);
    bool dragCard(QEvent *event);
    void moveCard(int from, int to);
    // The file as it was before the last drag or removal, for Ctrl+Z.
    QString m_undoPath;
    QByteArray m_undoBytes;
    // Applied to mpv's playlist once it has loaded the list (see play()).
    // One mpv for the app. While the one just started is not answering yet,
    // a second Play waits for it instead of starting another (which, with
    // no window, would play unseen and outlive the app).
    QElapsedTimer m_launching;
    std::optional<QueuedPlay> m_queuedPlay;
    QList<qint64> m_launchedPids;
    qint64 m_launchPid = 0;   // the mpv the last Play started, until it answers
    // A short trail of what Play did (%TEMP%\ghost-play.log, kept small),
    // for a Play that did nothing: called, queued, started, ended early.
    static void playLog(const QString &line);
    static bool processAlive(qint64 pid);
    void closeExtraPlayers(bool all);
    QString m_pendingPath;
    QVector<int> m_pendingOrder;
    bool m_pendingShuffle = false;   // the list opening is to be shuffled once it is there
    int m_pendingSerial = 0;
    // The playing list's entries, for the bar's song number.
    QString m_numberedList;
    QStringList m_numberedEntries;
    QWidget *m_homeScroll = nullptr;
    QFileSystemWatcher m_watcher;
    QTimer m_rescanSoon;
    QListWidget *m_songs = nullptr;

    NowPlayingBar *m_nowPlaying = nullptr;
};
