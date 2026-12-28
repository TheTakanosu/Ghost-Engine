#pragma once

#include <QAbstractButton>
#include <QPixmap>
#include <QString>
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QSlider;
class QTimer;
class ZoomBar;

// How much memory the player and the app may keep, from Settings > Performance.
namespace performance {

struct Level {
    const char *name;
    const char *ahead;      // demuxer-max-bytes: video loaded ahead of where it plays
    const char *back;       // demuxer-max-back-bytes: kept behind it, to seek back without loading again
    int aheadSecs;          // demuxer-readahead-secs
    int coversMb;           // covers the app keeps decoded
};
const Level &level(int index);    // 0 Low, 1 Balanced, 2 High
constexpr int kLevels = 4;
constexpr int kDefault = 1;

} // namespace performance

// mpv.conf, read and changed one setting at a time. Lines the app does not
// manage are left exactly as they are, and conf-merge.ps1 keeps the user's
// values through updates, so a setting made here survives one.
namespace mpvconf {

QString path();                                   // mpv.conf next to mpv.exe
QString value(const QString &key);                // "key=value" lines; empty if unset
bool setValue(const QString &key, const QString &value);
void mend();                                      // colours written before 1.8.8, which mpv could not read
bool removeValue(const QString &key);             // its line goes; nothing to do without one
// "script-opts-append=<name>=<value>" lines, read by the Ghost Engine scripts.
QString option(const QString &name);
bool setOption(const QString &name, const QString &value);   // empty removes it

} // namespace mpvconf

// The level a new mpv opens at. Music goes on from where it was left, as
// videos do, unless one level was chosen for every start.
namespace startvolume {

bool keepsLast();
double forNext(bool audio);   // below 0: mpv.conf's own is right

} // namespace startvolume

// An on/off switch drawn as a pill with a knob, as in the rest of the app.
class ToggleSwitch : public QAbstractButton {
public:
    explicit ToggleSwitch(QWidget *parent = nullptr);
    QSize sizeHint() const override { return {44, 24}; }

protected:
    void paintEvent(QPaintEvent *) override;
};

// The Settings page: playback quality, the player window, and the look. Each
// change is saved the moment it is made; there is no Apply button.
class SettingsPage : public QWidget {
public:
    explicit SettingsPage(QWidget *parent = nullptr);
    QWidget *buildSubtitles();
    void setSubtitlesOn(bool on);   // turned on or off at a video: the switch follows, nothing is saved

    // Told when a setting the rest of the app shows changes.
    std::function<void()> onLookChanged;
    std::function<void(bool middle)> onSearchPlaceChanged;
    std::function<void()> onUsageChanged;    // look/usage: both, music, youtube
    std::function<void()> onIslandChanged;   // look/island
    std::function<void()> onRegionChanged;
    std::function<void(bool on)> onHistoryChanged;
    std::function<void()> onResumeChanged;
    std::function<void(bool)> onNormalizeChanged;
    std::function<void()> onLouderChanged;   // the volume bars end elsewhere
    std::function<void(bool)> onSkipSilenceChanged;
    std::function<void()> onNeverChanged;   // a song plays again
    // Sound output picked: its mpv name, empty for the system's default.
    std::function<void(const QString &device)> onAudioDeviceChanged;
    // The equalizer: one band's gain moved (its index), or -1 for the
    // whole of it (turned on or off, a preset).
    std::function<void(int band)> onEqualizerChanged;
    std::function<void()> onClearHistory;
    std::function<void()> onResetHome;      // YouTube's Home starts over
    // Private session: on until it is turned off or the app closes.
    std::function<void(bool on)> onPrivateChanged;
    void setPrivate(bool on);
    // Rich Presence on Discord, for songs and for videos apart.
    std::function<void(bool songs, bool videos)> onPresenceChanged;
    std::function<void()> onRecommendedChanged;
    std::function<void()> onSponsorChanged;   // a SponsorBlock switch turned
    std::function<void(const QString &format)> onVideoFormatChanged;
    std::function<void(bool shown)> onPlayerWindowChanged;
    // Downloads: a line on what is kept, and clearing all of it.
    std::function<QString()> downloadsSummary;
    std::function<void()> onRemoveDownloads;
    std::function<void()> onShowShortcuts;
    std::function<void()> onShowTour;   // the first-run tour, again
    std::function<void()> onCheckUpdates;   // the Updates window, checked now
    std::function<void()> onCardSizeChanged;   // the video cards' size
    std::function<void()> onGoBack;         // to the version before the last update
    std::function<void()> onReleaseNotes;   // this version's notes again
    std::function<void()> onQuit;   // the whole app, as the tray's Quit (a restore opens it again)
    // Subtitles on or off in videos, and the languages in the order wanted.
    std::function<void(bool on, const QStringList &languages)> onSubtitlesChanged;
    std::function<void(bool on)> onLocalTranslate;   // subtitles translated on this PC
    // Their look: mpv options with a value each, for the video that is open.
    std::function<void(const QList<QPair<QString, QString>> &options)> onSubtitleLook;
    // Each downloaded list, shown with its cover and what it takes.
    struct DownloadedList {
        QString path;
        QString name;
        QPixmap cover;
        int songs = 0;
        qint64 bytes = 0;
        int toGo = 0;
    };
    std::function<QList<DownloadedList>()> downloadedLists;
    std::function<void(const QString &path)> onRemoveListDownload;
    // Appearance: the zoom picked on the bar (the same as Ctrl + / Ctrl -).
    std::function<void(qreal zoom)> onZoomChanged;
    // Performance: a level picked, and what the app and its player use now.
    std::function<void(int level)> onMemoryChanged;
    std::function<QString()> memoryUsage;
    // YouTube sign-in: the browser yt-dlp reads cookies from (empty: none).
    std::function<void(const QString &browser)> onCookiesBrowserChanged;
    void showSignInGuide();   // three pictures, and the browser picked there

    // The zoom changed elsewhere (Ctrl + wheel): the bar follows.
    void showZoom(qreal zoom);

    // Opened with this in its search box: the settings that match.
    void search(const QString &words);
    void openAgain();   // the app closes and starts anew

    // Read again from mpv.conf and the app's settings, when the page opens.
    void load();

private:
    class ToggleSwitch *m_recommended = nullptr;
    class ToggleSwitch *m_subtitlesOn = nullptr;
    class ToggleSwitch *m_sbOn = nullptr;
    class ToggleSwitch *m_sbMore = nullptr;
    class ToggleSwitch *m_sbMusic = nullptr;
    QWidget *buildBackup();
    QComboBox *m_video;
    ToggleSwitch *m_autoQuality;
    QComboBox *m_audio;
    QComboBox *m_volumeStart;
    QSlider *m_volume;
    ToggleSwitch *m_louder;
    QLabel *m_volumeValue;
    ToggleSwitch *m_window;
    ToggleSwitch *m_embedVideo;
    QComboBox *m_theme;
    QComboBox *m_region;
    QComboBox *m_layoutSwitch;
    class ToggleSwitch *m_miniOnLeave;
    class ToggleSwitch *m_instantPlay;
    class ToggleSwitch *m_singleClick;
    class QComboBox *m_cardSize = nullptr;
    class ToggleSwitch *m_rememberTabs;
    class ToggleSwitch *m_collapsedTabs;
public:
    std::function<void()> onTabsChanged;   // Collapsed tabs turned on or off
private:
    QComboBox *m_covers;
    ToggleSwitch *m_volumeNumber;
    ToggleSwitch *m_presenceSongs;
    ToggleSwitch *m_history;
    ToggleSwitch *m_private = nullptr;
    ToggleSwitch *m_resume;
    ToggleSwitch *m_autoplay;
    ToggleSwitch *m_normalize;
    ToggleSwitch *m_skipSilence;
    ToggleSwitch *m_tips = nullptr;
    class QLineEdit *m_find = nullptr;
    class QPushButton *m_goBack = nullptr;
    QWidget *m_goBackRow = nullptr;
    QComboBox *m_audioDevice;
    void fillAudioDevices();
    ToggleSwitch *m_eqOn = nullptr;
    QWidget *m_eqPanel = nullptr;
    QComboBox *m_eqPreset = nullptr;
    QVector<QSlider *> m_eqSliders;
    void showEqualizer();
    ToggleSwitch *m_startup;
    ToggleSwitch *m_searchMiddle;
    QComboBox *m_usage = nullptr;
    ToggleSwitch *m_island = nullptr;
    ToggleSwitch *m_presenceVideos;
    ToggleSwitch *m_shareName;
    QLabel *m_confPath;
    QComboBox *m_offlineQuality;
    QLabel *m_offlineUsed;
    QWidget *m_listsBox;
    ZoomBar *m_zoom;
    QComboBox *m_memory;
    QLabel *m_memoryNow;
    QLabel *m_cookiesFile;
    ToggleSwitch *m_cookiesBrowser;
    QComboBox *m_browser;
    void saveCookiesBrowser();
    bool pickOtherBrowser();
    static QString otherName(const QString &value);
    int m_lastBrowser = 0;
    QTimer *m_memoryTimer;
    bool m_loading = false;

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
};
