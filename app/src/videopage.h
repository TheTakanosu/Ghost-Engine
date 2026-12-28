#pragma once

#include "ytmusic.h"

#include <QHash>
#include <QPixmap>
#include <QString>
#include <QVariant>
#include <QVector>
#include <QElapsedTimer>
#include <QPointer>
#include <QWidget>
#include <functional>

class QGridLayout;
class QLabel;
class QAbstractScrollArea;
class QScrollArea;
class QListWidget;
class QPushButton;
class QSlider;
class QTextBrowser;
namespace icons { class IconButton; }

// The window mpv draws into (it is started with --wid). A plain Windows
// window, not a Qt widget: a native Qt widget made Qt turn the widgets
// around it native too, and the window's top bar then took the clicks that
// drag the window. This one Qt never sees; it is placed, cut and shown here.
class NativeSurface {
public:
    explicit NativeSurface(QWidget *window);
    WId winId() const { return WId(m_hwnd); }
    // What a window drew, wherever it is and whatever lies over it.
    static QPixmap pictureOf(WId window);
    // Into this window (the main window or the mini player), at this place
    // in its client area, in Qt's pixels.
    void place(QWidget *window, const QRect &rect);
    QRect geometry() const { return m_rect; }
    void setCorner(int radius);
    void setVisibleArea(const QRect &area);   // its own coordinates; empty: all
    void setVisible(bool visible);
    // Back on top of its siblings: Qt opens a child window of its own over
    // the whole window once the video page shows, which would cover it.
    void keepOnTop();

private:
    void clip();
    void *m_hwnd = nullptr;
    QRect m_rect;
    qreal m_dpr = 1;
    int m_corner = 12;
    QRect m_visible;
};

// The page a video list plays on, laid out like YouTube's watch page: the
// player large on the left, the title, channel and description under it,
// the list's videos down the right. With the library collapsed it becomes a
// cinema: only the player, as large as the page lets it be.
//
// The picture is mpv itself, drawing into surface() (started with --wid).
// The surface is not part of the page: it is a native window over the main
// window, which the main window puts over screen() here, or small in a
// corner (the mini player) while another page is open. Native windows sit
// above everything the app paints, so the controls over the picture and the
// mini player's buttons are small windows of their own, kept on top of it.
class VideoPage : public QWidget {
public:
    static constexpr int kMiniLeast = 220;   // the mini player's width at the least, its buttons still in it
    explicit VideoPage(QWidget *parent = nullptr);

    // Made once the main window is set up, as a child of host; its handle
    // stays valid for as long as the app runs.
    void attachSurface(QWidget *host);
    NativeSurface *surface() const { return m_surface; }
    void setSurfaceCorner(int radius);
    void setSurfaceVisibleArea(const QRect &area);   // its own coordinates; empty: all
    // The window over the picture's visible part (global coordinates).
    void placeOverPicture(const QRect &picture, const QRect &visible);
    // The picture's floating windows go under any dialog that is open.
    void keepUnderDialogs();
    // The page's scrolling area, the part of the window the picture may show in.
    QWidget *viewport() const;
    QAbstractScrollArea *scrollArea() const;
    // Where the picture goes on this page.
    QWidget *screen() const { return m_screen; }
    // Painted where the picture is, under mpv's window: seen while a panel
    // edge is dragged and mpv's window is out of the way.
    void setStill(const QPixmap &still) { m_still = still; m_screen->update(); }
    // The see-through bar of controls laid over the picture, the page-coloured
    // corners laid over its square ones (a window region cannot be smoothed),
    // and the mini player: a small window of its own that the surface moves
    // into, with its buttons on top. All owned by the main window.
    QWidget *controls() const { return m_controls; }
    QWidget *corners() const { return m_corners; }
    // The Up next card over the picture when a video has ended: the next
    // one's name, and with Autoplay on a count down to it (Batin,
    // 2026-11-20). `seconds` 0: no count, only Play.
    QWidget *upNext() const { return m_upNext; }
    struct NextUp {
        QString id;
        QString title;
        QString channel;
        QString length;   // "17:54" on the picture
        QPixmap cover;
    };
    // One counted down to, or (seconds 0) up to three to choose from.
    void showUpNext(const QVector<NextUp> &videos, int seconds);
    void setUpNextCover(const QString &id, const QPixmap &cover);   // once it has come
    void hideUpNext();
    bool upNextShown() const { return m_upNextOn; }
    // The whole picture and what shows of it, global; hidden when empty.
    void placeUpNext(const QRect &picture, const QRect &visible);
    void setAutoplay(bool on);
    // Just opened by a click elsewhere: that click's release is not a
    // click on the picture.
    void ignorePictureClicks();
    // A menu was open and this click put it away: it does not pause too.
    void popupClosedByClick();
    // Where the wheel goes over the picture: the page, or (the picture in the
    // now playing view) that view.
    void setWheelTarget(QWidget *viewport) { m_wheelTarget = viewport; }
    QWidget *miniWindow() const { return m_miniWindow; }
    // Its edges being dragged: a still stands in for mpv, which stays hidden.
    bool miniSizing() const;
    bool miniShown() const { return m_miniWindow && m_miniWindow->isVisible(); }
    // Put away for good, also when Qt thinks it already is: pinned, it kept
    // itself up through the app's minimising behind Qt's back, and Qt's
    // hide() then did nothing.
    void hideMini();
    QWidget *mini() const { return m_mini; }
    void setOwner(QWidget *window);

    struct Entry {
        QString title;
        QString target;   // the playlist line, as mpv's "path" has it
    };
    // `playlist`: one of the library's, in a box of its own beside the
    // picture that scrolls by itself, what YouTube suggests under it
    // (setRelated), as on YouTube. Else the list is the whole side.
    void setList(const QString &name, const QVector<Entry> &entries, bool playlist = false);
    void setRelated(const QVector<Entry> &entries, bool more = false);   // more: after those there
    QVector<Entry> related() const;   // those under a playlist, as they stand
    std::function<void(const QString &target, const QString &title)> onPickRelated;
    std::function<double(const QString &target)> watchedFor;   // 0..1, a row's red line
    void setPlaying(const QString &target, const QString &title, const QString &channel, const QString &link);
    // The description, and a line over it such as "1,234 views · Oct 2, 2026".
    // meta: short ("607K views · 1d ago"); fullMeta, when the box is opened.
    void setDescription(const QString &text, const QString &meta = {}, const QString &fullMeta = {});
    // The comments under the description (1.8.0): set per video by the
    // window, which also gives them their YouTube requests.
    class CommentsView *comments() const { return m_comments; }
    class LiveChatView *chat() const { return m_chat; }
    void showSubtitlesButton();
    void showChatButton();
    void setLiveChat(const QString &videoId);   // a stream on air: its chat, in place of comments
    void checkComments();
    // What mpv says: position and length in seconds, paused or not, its
    // tracks (for the subtitles menu), the height cap, the speed, the
    // volume and the picture's shape.
    void setTimes(double position, double duration);
    void clearTimes();   // another video opens: not the last one's time
    // A stream on air: "LIVE" in red at its edge, "Go live" once behind.
    void setLive(bool live, bool behind);
    void setPaused(bool paused);
    // Where the playing video is in its list: previous/next only in a list.
    void setListPlace(int position, int count);
    // The video's chapters (mpv's chapter-list: time and title each), as
    // YouTube shows them: gaps in the seek line, the one playing beside the
    // time, and a list under the description.
    void setChapters(const QVariantList &chapters);
    const QVector<QPair<double, QString>> &chapters() const { return m_chapters; }
    double duration() const { return m_duration; }
    bool paused() const { return m_paused; }
    void setTracks(const QVariantList &tracks);
    void setQualityCap(int height);   // 0: best
    // The tallest picture this video has (0: not known yet): the quality menu
    // offers no more than that.
    void setAvailableHeight(int height) { m_maxHeight = height; }
    void setSpeed(double speed);
    void setVolume(int volume);   // 0 while muted
    void fitVolume();             // to where the volume ends (Settings)
    void setAspect(double aspect);
    // mpv was moved to its own window: the player area says so instead.
    void setPoppedOut(bool out);
    // Only the player, filling the screen.
    void setFullScreen(bool full);
    // The controls over the small picture in the now playing view: play,
    // the time and full screen, without what only fits the page's width.
    void setControlsCompact(bool compact);
    // Only the player, as large as the page lets it be. The bar's cinema
    // button (T) asks for it or for the normal view, the list beside.
    void setCinema(bool cinema);
    bool cinema() const { return m_cinema; }
    std::function<void()> onCinema;
    void refreshCovers() const;

    std::function<QPixmap(const QString &target)> coverFor;
    std::function<QString(const QString &target)> lengthFor;
    std::function<QString(const QString &target)> channelFor;
    std::function<void(const QString &target)> onPick;
    // The video of the list beside the picture at a point: target and title.
    std::pair<QString, QString> rowAt(const QWidget *viewport, const QPoint &at) const;
    std::function<void(const QString &target, const QString &title, const QPoint &global)> onListMenu;   // right-clicked in the list
    std::function<void()> onPopOut;
    std::function<void()> onSwitchToAudio;
    std::function<void()> onAbout;   // the (i) button
    // The channel under the title: a click opens its page; Follow beside it,
    // once the channel is known (it comes with the description).
    void setChannel(const QString &channelId, bool following);
    void setChannelFace(const QPixmap &face);   // null: none
    void setChannelName(const QString &name);   // when the player had none
    void setSubscribers(qlonglong count);       // under the name; below 0: none known
    // The line over the description alone, which stays open or folded.
    void setMeta(const QString &meta, const QString &fullMeta);
    void setLiveSince(qint64 began) { m_liveSince = began; m_liveOffset = 0; }   // 0: not known
    static QString compactCount(qlonglong count);   // 1.23K, 12.3K, 1.23M
    void setSubscribersText(const QString &text);   // as YouTube words it: "527M subscribers"
    // Like (1), dislike (-1) or neither (0), for this app only.
    void setRating(int rating);
    std::function<void(int rating)> onRate;
    std::function<void(const QPoint &global)> onSave;   // its menu, opened there
    // The sound's languages of a dubbed video (none: the button hides), the
    // original's code, and the one picked; a pick reopens it at that second.
    void setAudioTracks(const QList<QPair<QString, QString>> &tracks, const QString &original, const QString &picked);
    std::function<void(const QString &lang)> onAudioLanguage;   // empty: the original
    // The channel's bell beside Following (shown while followed).
    void setNotify(bool on);
    std::function<void()> onNotify;
    QString titleText() const;
    QString channelText() const;
    std::function<void()> onOpenChannel;
    std::function<void(const ytmusic::Comment &, const QVector<ytmusic::Comment> &, const QPoint &global)> onCommentAuthor;
    std::function<void()> onFollow;
    // A song list's song shown as its video: "Switch to audio" instead of the pop out.
    void setSongVideo(bool song);
    // Repeat this video (mpv's loop-file), lit while on.
    void setRepeat(bool on);
    // Listen only audio: no picture is fetched; the picture's place says so
    // and holds a way back to the video.
    void setListenOnly(bool on);
    bool listenOnly() const { return m_listenOnly; }
    // A tab opened, not yet played (Batin, 2026-11-20): its cover in the
    // picture's place with a play button; mpv waits paused behind it.
    void setCover(bool on, const QPixmap &cover = {});
    bool coverShown() const { return m_coverOn; }
    std::function<void()> onCoverPlay;
    // The timeline's picture for a second (Batin, 2026-11-20): shown over
    // the seek line under the mouse, and while the handle is dragged.
    std::function<QPixmap(double seconds)> previewAt;
    void refreshSeekPreview();   // a sheet of pictures came
    std::function<void()> onBringBack;
    std::function<void()> onFullScreen;
    std::function<void()> onTogglePause;
    std::function<void()> onPrevious;
    std::function<void()> onNext;
    std::function<void(double seconds)> onSeek;      // to this second
    std::function<void(double seconds)> onSkip;      // by this many
    std::function<void(double seconds)> onScrub;     // to here, quickly, while the handle is dragged
    std::function<void()> onToggleSubtitles;               // the small video's button: on or off
    std::function<void(const QVariant &sid)> onSubtitle;   // a track id, or "no"
    std::function<void(int height)> onQuality;       // 0: best
    std::function<void()> onRepeat;                  // repeat this video on or off
    std::function<void()> onAutoplay;                // Autoplay on or off
    std::function<void(int)> onUpNextPlay;           // one of the Up next card's: clicked, or its count reached 0
    std::function<void(bool on)> onDim;              // the picture darkened behind the Up next card
    std::function<void()> onUpNextCancel;            // the count stopped
    std::function<void(bool on)> onListenOnly;       // sound only, or the video again
    std::function<void(double speed)> onSpeed;
    std::function<void(int volume)> onVolume;
    std::function<void()> onToggleMute;
    std::function<void()> onScreenMoved;   // screen() moved or changed size
    std::function<void()> onScrolled;      // the page scrolled: mpv's window must follow now
    std::function<void()> onNearEnd;       // scrolled to the side list's last rows: more of it, if there is
    std::function<void()> onMinimize;      // to the mini player
    std::function<void()> onGoLive;        // back to a stream's live edge
    std::function<void()> onRestore;       // the mini player was clicked
    std::function<void()> onCloseMini;
    std::function<void(bool on)> onMiniPinned;
    std::function<void(const QPoint &at, bool sized)> onMiniMoved;   // dragged there, or by an edge
    std::function<void(const QSize &size)> onMiniResized;

protected:
    void resizeEvent(QResizeEvent *) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void fitList();
    void dimPicture(bool on);   // behind the Up next card
    void fitPlayer();
    void placeScreen();
    QWidget *buildControls();
    QWidget *buildMini();
    void setExpanded(bool expanded);
    void arrange();
    bool sideFits() const;

    NativeSurface *m_surface = nullptr;
    QWidget *m_screen;          // the picture's place, under the surface
    QWidget *m_away;            // shown in its place while mpv is popped out
    QWidget *m_player;          // holds the screen, centred at the picture's shape
    QWidget *m_controls;
    QWidget *m_mini;
    QWidget *m_miniWindow;
    QPointer<QWidget> m_wheelTarget;
    QPixmap m_still;
    QWidget *m_corners;
    QGridLayout *m_grid;
    QScrollArea *m_page;
    QWidget *m_content;
    int m_under = 0;            // the height under the player, the description closed
    QWidget *m_info;
    QWidget *m_side;
    QLabel *m_title;
    QLabel *m_channel;
    QLabel *m_channelFace = nullptr;
    QLabel *m_subscribers = nullptr;
    QString m_metaShort, m_metaFull;
    QPushButton *m_audio = nullptr;
    QPushButton *m_barMenu = nullptr;   // Autoplay, repeat, listen only, language
    QPushButton *m_bell = nullptr;
    QList<QPair<QString, QString>> m_tracks2;   // the dubs: code, name
    QHash<QString, QString> m_trackName;
    QString m_originalLang, m_audioNow;
    bool m_controlsCompactNow = false;
    QPushButton *m_save = nullptr;
    QPushButton *m_moreActions = nullptr;
    QPushButton *m_aboutButton = nullptr;
    bool m_songVideo = false;
    QPushButton *m_like = nullptr;
    QPushButton *m_dislike = nullptr;
    int m_rating = 0;
    QLabel *m_listName;
    QLabel *m_listCount = nullptr;      // "2 / 5" beside a playlist's name
    QWidget *m_listBox = nullptr;       // round the name and the rows
    QLabel *m_relatedName = nullptr;
    QListWidget *m_relatedList = nullptr;
    bool m_playlist = false;
    QString m_listNow;                  // the row last scrolled to
    QPushButton *m_youtube;
    QPushButton *m_popOut = nullptr;
    QPushButton *m_toAudio = nullptr;
    class CommentsView *m_comments = nullptr;
    class LiveChatView *m_chat = nullptr;
    QPushButton *m_chatButton = nullptr;
    QWidget *m_card;            // the description's box
    QLabel *m_meta;
    QTextBrowser *m_description = nullptr;
    QPushButton *m_more;
    QListWidget *m_list;
    icons::IconButton *m_play;
    icons::IconButton *m_miniPlay;
    QSlider *m_miniSeek = nullptr;
    QLabel *m_miniTime = nullptr;
    QPushButton *m_miniMute = nullptr;
    QSlider *m_miniVolume = nullptr;
    QPushButton *m_miniSubs = nullptr;
    bool m_miniDragging = false;
    QSlider *m_seek;
    QLabel *m_seekTip = nullptr;   // the time the handle is at, over it while dragged
    QElapsedTimer m_scrubClock;
    void showSeekTip(int value);
    void showSeekPreview(int value);   // the picture and the time over this point
    void hideSeekPreview();
    QWidget *m_seekPreview = nullptr;
    int m_previewValue = -1;
    QList<QWidget *> m_wideOnly;   // left out over the small picture in the now playing view
    QLabel *m_time;
    QPushButton *m_live = nullptr;
    bool m_isLive = false;
    qint64 m_liveSince = 0;     // when the stream began, seconds since 1970
    double m_liveOffset = 0;    // how much of it came before the timeline's start
    double liveOffset(double duration);
    QPushButton *m_mute;
    QSlider *m_volume;
    QPushButton *m_subs;
    QPushButton *m_repeat;
    QPushButton *m_autoplay;
    QPushButton *m_cinemaButton = nullptr;
    QWidget *m_upNext = nullptr;
    bool m_upNextOn = false;
    bool m_dimmed = false;
    QPushButton *m_listen;
    QPushButton *m_backToVideo;
    QPushButton *m_coverPlay = nullptr;
    bool m_coverOn = false;
    QPixmap m_coverPix;   // its own: the still is the playing video's, set while the window is sized   // on the picture's place while listening only
    bool m_listenOnly = false;
    int m_corner = 12;            // the picture's, for what stands in its place
    QPushButton *m_quality;
    QPushButton *m_speed;
    QVariantList m_tracks;
    int m_cap = 0;
    int m_maxHeight = 0;
    double m_speedNow = 1;
    double m_duration = 0;
    double m_positionNow = 0;   // for a link to this moment
    bool m_showLeft = false;    // the time shows what is left
    QString m_timesLink;        // the video the times shown are of
    QVector<QPair<double, QString>> m_chapters;
    QPushButton *m_chapter = nullptr;   // the one playing, beside the time
    QWidget *m_chapterMarks = nullptr;  // the gaps over the seek line
    QString m_descriptionText;          // as given, for the chapters added under it
    int chapterAt(double seconds) const;
    void showDescription();
    QWidget *m_previousButton = nullptr, *m_nextButton = nullptr;
    double m_aspect = 16.0 / 9.0;
    bool m_dragging = false;
    bool m_paused = false;
    bool m_popped = false;
    QString m_link;
    QString m_channelId;
    class QPushButton *m_follow = nullptr;
    bool m_full = false;
    bool m_cinema = false;
    bool m_stacked = false;   // the list under the description
    bool m_expanded = false;
    bool m_hasDescription = false;
    bool m_pinned = false;      // the mini player kept above other programs
    QString m_pageOf;           // the video the page was last put at its top for
    QWidget *m_owner = nullptr; // the main window
public:
    bool miniPinned() const { return m_pinned; }
private:
};
