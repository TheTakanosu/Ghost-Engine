#pragma once

// The floating island in the middle of the top bar (Batın's idea,
// 2026-11-08): while a YouTube video plays and its page is not open, a pill
// says what is playing; a click goes to the video, the pointer resting on it
// opens it downward into a card with the picture, the channel and buttons.
// It replaces the corner player that came up by itself.

#include <QPair>
#include <QWidget>
#include <functional>

class MpvClient;
class ThumbnailCache;
class QVariantAnimation;
class QTimer;
namespace icons { class IconButton; }
class QPushButton;

class NowIsland : public QWidget {
public:
    NowIsland(MpvClient *mpv, ThumbnailCache *covers, QWidget *parent);

    std::function<bool()> shouldShow;   // a video playing whose page is not open
    std::function<void()> onOpen;       // to the video's page
    std::function<void()> onMini;       // the corner player instead
    std::function<bool()> miniThere;   // the corner player is on screen: no button for it
    std::function<void(int by)> onStep;   // next (1), previous (-1); when set, instead of mpv's own
    std::function<void()> onPlayPause;  // when set, instead of cycling mpv's pause
    std::function<void()> onStop;       // the card's X: what plays is closed
    // The free stretch of the top bar, left and right x in the window: the
    // pill sits in its middle and no wider (it lay over the search box in a
    // narrow window, Impeccable review B1, 2026-11-10).
    std::function<QPair<int, int>()> freeSpan;

    // Shows or hides it and lays it out again: on a new video, a page
    // change, a resize of the window.
    void refresh();
    void fitVolume();   // to where the volume ends (Settings)

protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setOpen(bool open);
    void closeNow();
    void place();
    QRectF body() const;

    MpvClient *m_mpv;
    ThumbnailCache *m_covers;
    QVariantAnimation *m_anim;
    qreal m_open = 0;      // 0 the pill, 1 the card
    bool m_wantOpen = false;
    QTimer *m_hover;
    QString m_title, m_channel, m_videoId;
    bool m_audio = false;   // a song, not a video
    icons::IconButton *m_play;
    icons::IconButton *m_previous = nullptr;
    icons::IconButton *m_next = nullptr;
    class QSlider *m_volume = nullptr;
    class QPushButton *m_volumeIcon = nullptr;
    void showSpeaker();   // crossed out while silent
    QPushButton *m_openButton;
    QPushButton *m_miniButton;
    QPushButton *m_closeButton = nullptr;
};
