#include "lang.h"
#include "nowplaying.h"

#include <QSettings>

#include "icons.h"
#include "mpvclient.h"
#include "settings.h"
#include "theme.h"
#include "thumbnails.h"
#include "tiles.h"
#include "youtube.h"
#include "volumescale.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QPainter>
#include <QSlider>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace {
// The bar's Liked songs button: the same drawn mark as the song rows.
class LikeButton : public QPushButton {
public:
    bool liked = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const int d = (qMin(width(), height()) - 1) | 1;   // odd, so the + falls on whole pixels
        const QRectF ring((width() - d) / 2, (height() - d) / 2, d, d);
        tiles::paintLikeMark(p, ring, liked, underMouse());
    }
    void enterEvent(QEnterEvent *e) override { QPushButton::enterEvent(e); update(); }
    void leaveEvent(QEvent *e) override { QPushButton::leaveEvent(e); update(); }
};
} // namespace

namespace {


QString clock(double seconds)
{
    if (seconds < 0)
        return QStringLiteral("--:--");
    const int s = int(seconds);
    return s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'))
                     : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

QPixmap rounded(const QPixmap &cover, const QString &name, int size)
{
    QPixmap out(size * 2, size * 2);   // drawn at 2x, shown at 1x: crisp on HiDPI
    out.fill(Qt::transparent);
    QPainter p(&out);
    const QRectF box(0, 0, size * 2, size * 2);
    tiles::paintCover(p, box, cover, name, tiles::playlistRadius(box, 12));
    p.end();
    out.setDevicePixelRatio(2);
    return out;
}

// Volume icon drawn like the rest: a speaker and two arcs.
class SpeakerIcon : public QAbstractButton {
public:
    SpeakerIcon()
    {
        setFixedSize(24, 22);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }
    // 0 (or muted) draws a cross; otherwise as many waves as the level earns.
    void setLevel(int volume)
    {
        const int waves = volume <= 0 ? 0 : volume < 50 ? 1 : volume < 75 ? 2 : 3;
        if (waves != m_waves) {
            m_waves = waves;
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor ink = underMouse() ? theme::c().strong : theme::muted();
        p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(ink);
        p.drawPolygon(QPolygonF({{3, 9}, {7, 9}, {11, 5}, {11, 17}, {7, 13}, {3, 13}}));
        p.setBrush(Qt::NoBrush);
        if (m_waves == 0) {
            p.drawLine(QPointF(15, 8), QPointF(21, 14));
            p.drawLine(QPointF(21, 8), QPointF(15, 14));
            return;
        }
        const QRectF arcs[] = {{10, 8, 5, 6}, {10, 5, 9, 12}, {10, 2, 13, 18}};
        for (int i = 0; i < m_waves; ++i)
            p.drawArc(arcs[i], -55 * 16, 110 * 16);
    }
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }

private:
    int m_waves = 2;
};

} // namespace

// mpv reports a loop as "inf", a count, or false (JSON) when off.
static bool looping(const QVariant &v)
{
    return v.isValid() && v.toString() != QLatin1String("no") && v.toString() != QLatin1String("false");
}

NowPlayingBar::NowPlayingBar(MpvClient *mpv, ThumbnailCache *covers, QWidget *parent)
    : QWidget(parent), m_mpv(mpv), m_covers(covers)
{
    setObjectName("nowPlaying");
    setAttribute(Qt::WA_StyledBackground);
    setFixedHeight(90);

    m_cover = new QLabel;
    m_cover->setFixedSize(58, 58);
    m_cover->setCursor(Qt::PointingHandCursor);
    m_cover->setToolTip(T("Show the playlist"));
    m_cover->installEventFilter(this);
    m_title = new QLabel;
    m_title->setObjectName("npTitle");
    m_subtitle = new QWidget;
    auto *names = new QHBoxLayout(m_subtitle);
    names->setContentsMargins(0, 0, 0, 0);
    names->setSpacing(0);
    // The list and the place in it, beside the artist's name but not part of
    // the link (only the name is underlined under the mouse).
    m_where = new QLabel;
    m_where->setObjectName("npSubtitle");
    m_like = new LikeButton;
    m_like->setFixedSize(21, 21);
    m_like->setCursor(Qt::PointingHandCursor);
    m_like->hide();
    connect(m_like, &QPushButton::clicked, this, [this] {
        if (onLike)
            onLike();
        refreshLike();
    });
    m_like->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_like, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        if (onLikeMenu)
            onLikeMenu(m_like->mapToGlobal(pos));
        refreshLike();
    });
    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(8);
    titleRow->addWidget(m_title);
    titleRow->addWidget(m_like, 0, Qt::AlignVCenter);
    m_private = new QLabel(T("Private"));
    m_private->setToolTip(T("Private session: nothing goes to your history, top songs or Discord"));
    theme::style(m_private, "color: @accentText; border: 1px solid @accent; border-radius: 8px; padding: 0 6px; "
                            "font-size: 8pt; font-weight: 700;");
    m_private->hide();
    titleRow->addWidget(m_private, 0, Qt::AlignVCenter);
    titleRow->addStretch(1);
    auto *info = new QVBoxLayout;
    info->setSpacing(2);
    info->addStretch();
    info->addLayout(titleRow);
    auto *subRow = new QHBoxLayout;
    subRow->setContentsMargins(0, 0, 0, 0);
    subRow->setSpacing(0);
    subRow->addWidget(m_subtitle);
    subRow->addWidget(m_where);
    subRow->addStretch(1);
    info->addLayout(subRow);
    info->addStretch();
    auto *leftBox = new QWidget;
    m_leftBox = leftBox;
    auto *left = new QHBoxLayout(leftBox);
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(12);
    left->addWidget(m_cover);
    left->addLayout(info, 1);

    auto *prev = new icons::IconButton(icons::Icon::Previous, 32, T("Previous"));
    m_playPause = new icons::IconButton(icons::Icon::Play, 40, T("Play / pause (right-click: sleep timer)"));
    m_playPause->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_playPause, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        if (onSleepMenu)
            onSleepMenu(m_playPause->mapToGlobal(pos));
    });
    auto *next = new icons::IconButton(icons::Icon::Next, 32, T("Next"));
    const auto colour = [this, prev, next] {
        m_playPause->setRound(theme::text(), theme::c().strong, theme::window());
        for (auto *b : {prev, next})
            b->setColors(theme::c().textBody, theme::c().strong);
        showShuffle();
        showRepeat();
    };
    // Shuffle and repeat act on what is playing, as in Spotify; the shuffle
    // on a playlist page starts that list shuffled instead.
    m_shuffle = new icons::IconButton(icons::Icon::Shuffle, 32, T("Shuffle what is playing"));
    m_repeat = new icons::IconButton(icons::Icon::Repeat, 32, T("Repeat"));
    colour();
    theme::whenChanged(this, colour);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(20);
    buttons->addStretch();
    buttons->addWidget(m_shuffle);
    buttons->addWidget(prev);
    buttons->addWidget(m_playPause);
    buttons->addWidget(next);
    buttons->addWidget(m_repeat);
    buttons->addStretch();

    m_elapsed = new QLabel("--:--");
    m_total = new QLabel("--:--");
    m_elapsed->setObjectName("npTime");
    m_total->setObjectName("npTime");
    m_elapsed->setFixedWidth(44);
    m_total->setFixedWidth(44);
    m_elapsed->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_position = new QSlider(Qt::Horizontal);
    m_position->setObjectName("seek");
    m_position->setRange(0, 1000);
    m_position->installEventFilter(this);
    auto *timeline = new QHBoxLayout;
    timeline->setSpacing(10);
    timeline->addWidget(m_elapsed);
    timeline->addWidget(m_position, 1);
    timeline->addWidget(m_total);
    auto *centerBox = new QWidget;
    auto *center = new QVBoxLayout(centerBox);
    center->setContentsMargins(0, 0, 0, 0);
    center->setSpacing(6);
    center->addLayout(buttons);
    center->addLayout(timeline);

    m_volume = new QSlider(Qt::Horizontal);
    m_volume->setRange(0, volumescale::most());
    m_volume->setFixedWidth(120);
    m_volume->installEventFilter(this);
    auto *rightBox = new QWidget;
    auto *right = new QHBoxLayout(rightBox);
    right->setContentsMargins(0, 0, 0, 0);
    right->addStretch();
    m_panel = new QPushButton(QString(QChar(0xE8A0)));   // a pane opening at the right
    m_panel->setObjectName("glyph");
    m_panel->setToolTip(T("Now playing view"));
    m_panel->setCursor(Qt::PointingHandCursor);
    connect(m_panel, &QPushButton::clicked, this, &NowPlayingBar::togglePanel);
    right->addWidget(m_panel);
    m_queue = new QPushButton(QString(QChar(0xE8FD)));   // lines of a list
    m_queue->setObjectName("glyph");
    m_queue->setToolTip(T("Queue"));
    m_queue->setCursor(Qt::PointingHandCursor);
    connect(m_queue, &QPushButton::clicked, this, &NowPlayingBar::toggleQueue);
    right->addWidget(m_queue);
    m_lyrics = new QPushButton(QString(QChar(0xE720)));   // a microphone
    m_lyrics->setObjectName("glyph");
    m_lyrics->setToolTip(T("Lyrics"));
    m_lyrics->setCursor(Qt::PointingHandCursor);
    connect(m_lyrics, &QPushButton::clicked, this, &NowPlayingBar::toggleLyrics);
    right->addWidget(m_lyrics);
    right->addSpacing(6);
    m_speaker = new SpeakerIcon;
    connect(m_speaker, &QAbstractButton::clicked, this, [this] { m_mpv->toggleMute(); });
    right->addWidget(m_speaker);
    right->addWidget(m_volume);
    m_volumeNumber = new QLabel;
    m_volumeNumber->setObjectName("npVolume");
    m_volumeNumber->setFixedWidth(46);
    m_volumeNumber->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    // Bold digits sit low in their line; two pixels up centres them on the bar.
    m_volumeNumber->setContentsMargins(8, 0, 0, 2);
    m_volumeNumber->setVisible(false);
    right->addWidget(m_volumeNumber, 0, Qt::AlignVCenter);
    connect(m_volume, &QSlider::valueChanged, this, [this](int v) {
        m_volumeNumber->setText(QStringLiteral("%1%").arg(v));
        static_cast<SpeakerIcon *>(m_speaker)->setLevel(v);
    });
    static_cast<SpeakerIcon *>(m_speaker)->setLevel(m_volume->value());   // before mpv says anything

    // Equal side columns keep the controls on the window's centre line,
    // whatever the title on the left is.
    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(16, 8, 20, 10);
    grid->setHorizontalSpacing(16);
    grid->addWidget(leftBox, 0, 0);
    grid->addWidget(centerBox, 0, 1);
    grid->addWidget(rightBox, 0, 2);
    grid->setColumnStretch(0, 3);
    grid->setColumnStretch(1, 4);
    grid->setColumnStretch(2, 3);
    leftBox->setMinimumWidth(0);
    leftBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    rightBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_rightBox = rightBox;

    connect(prev, &QAbstractButton::clicked, this, [this] { if (!m_detached) onStep ? onStep(-1) : m_mpv->command({"playlist-prev"}); });
    connect(next, &QAbstractButton::clicked, this, [this] { if (!m_detached) onStep ? onStep(1) : m_mpv->command({"playlist-next"}); });
    connect(m_playPause, &QAbstractButton::clicked, this, [this] {
        if ((!m_mpv->connected() || m_detached) && !m_resume.title.isEmpty() && onResume)
            onResume();
        else if (!m_detached)
            m_mpv->command({"cycle", "pause"});
    });
    connect(m_shuffle, &QAbstractButton::clicked, this, [this] {
        if (!m_mpv->connected() || m_detached) {
            // Nothing playing: for the list played next.
            if (onShuffleMode)
                onShuffleMode(!shuffleMode());
            m_shuffled = shuffleMode();
            showShuffle();
            return;
        }
        // Unshuffling puts the list back in its own order, the song playing
        // keeps playing.
        if (!m_shuffled && onShuffle)
            onShuffle();
        else
            m_mpv->command({m_shuffled ? "playlist-unshuffle" : "playlist-shuffle"});
        m_shuffled = !m_shuffled;
        if (onShuffleMode)
            onShuffleMode(m_shuffled);
        showShuffle();
    });
    connect(m_repeat, &QAbstractButton::clicked, this, [this] {
        if (m_detached)
            return;
        // Off, the whole list, this song, off again.
        const bool all = looping(m_mpv->property("loop-playlist"));
        const bool one = looping(m_mpv->property("loop-file"));
        if (one) {
            m_mpv->setProperty("loop-file", "no");
            m_mpv->setProperty("loop-playlist", "no");
        } else if (all) {
            m_mpv->setProperty("loop-file", "inf");
        } else {
            m_mpv->setProperty("loop-playlist", "inf");
        }
    });
    connect(m_position, &QSlider::sliderPressed, this, [this] { m_dragging = true; });
    const auto handleTime = [this] {
        const double duration = m_detached ? 0 : m_mpv->property("duration").toDouble();
        if (m_dragging && duration > 0)
            m_elapsed->setText(clock(duration * m_position->value() / 1000.0));
    };
    connect(m_position, &QSlider::sliderPressed, this, handleTime);
    connect(m_position, &QSlider::sliderMoved, this, handleTime);
    connect(m_position, &QSlider::sliderReleased, this, [this] {
        m_dragging = false;
        if (m_detached) {
            showIdle();
            return;
        }
        const double duration = m_mpv->property("duration").toDouble();
        if (duration > 0)
            m_mpv->seekTo(duration * m_position->value() / 1000.0);
    });
    connect(m_volume, &QSlider::sliderMoved, this, [this](int v) { m_mpv->setVolume(v); });
    // A click jumps the handle without moving it, so sliderMoved never
    // comes; letting go sets the volume where the handle is.
    connect(m_volume, &QSlider::sliderReleased, this, [this] { m_mpv->setVolume(m_volume->value()); });
    connect(m_mpv, &MpvClient::propertyChanged, this, [this](const QString &name) { onProperty(name); });
    connect(m_mpv, &MpvClient::connectionChanged, this, [this](bool on) {
        if (!on)
            showIdle();
    });
    showIdle();
}

bool NowPlayingBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_cover && event->type() == QEvent::MouseButtonRelease) {
        if (!m_detached)
            emit openPlaying();
        return true;
    }
    if (event->type() == QEvent::MouseButtonRelease && watched->property("artist").isValid()) {
        if (onArtist)
            onArtist(watched->property("artist").toString());
        return true;
    }
    if (event->type() != QEvent::Wheel)
        return QWidget::eventFilter(watched, event);
    // The wheel moved the seek bar's handle without moving the song. It now
    // does nothing there, and turns the volume up and down on its slider.
    if (watched == m_volume) {
        const int notches = static_cast<QWheelEvent *>(event)->angleDelta().y() / 120;
        const int v = qRound(volumescale::step(m_volume->value(), notches));
        m_volume->setValue(v);
        m_mpv->setVolume(v);
    }
    return true;
}

void NowPlayingBar::setResume(const QString &title, const QString &subtitle, const QString &coverId, double at,
                              double duration)
{
    m_resume = {title, subtitle, coverId, at, duration};
    if (!m_mpv->connected())
        showIdle();
}

void NowPlayingBar::setDetached(bool on)
{
    if (on == m_detached)
        return;
    m_detached = on;
    if (on) {
        showIdle();
        if (m_like)
            m_like->hide();
        return;
    }
    if (!m_mpv->connected()) {
        showIdle();
        return;
    }
    for (const char *name : {"media-title", "path", "pause", "time-pos", "duration", "loop-file", "user-data/ghost/source"})
        onProperty(QLatin1String(name));
    // An mpv just started names its list before it says these are songs: the
    // bar stood detached for that moment and missed it.
    if (m_expect >= 0)
        onProperty(QStringLiteral("playlist-path"));
}

void NowPlayingBar::setSubtitle(const QString &artist, const QString &where)
{
    // Every artist a link of its own, as Spotify's bar: "Release - Topic"
    // led only to Metukan, Langa and Moozy were out of reach (Batin,
    // 2026-12-11). Asked again only when the line changes.
    if (m_subtitle->property("line").toString() != artist) {
        m_subtitle->setProperty("line", artist);
        QLayout *row = m_subtitle->layout();
        while (QLayoutItem *item = row->takeAt(0)) {
            if (QWidget *w = item->widget()) w->deleteLater();
            delete item;
        }
        const QStringList names = artist.split(QStringLiteral(", "), Qt::SkipEmptyParts);
        for (int i = 0; i < names.size(); ++i) {
            if (i > 0) {
                auto *comma = new QLabel(QStringLiteral(", "));
                comma->setObjectName("npSubtitle");
                row->addWidget(comma);
            }
            auto *name = new QLabel(names[i].trimmed());
            name->setObjectName("npSubtitle");
            name->setProperty("artist", names[i].trimmed());
            name->setToolTip(T("Go to %1").arg(names[i].trimmed()));
            theme::hoverLink(name);
            name->installEventFilter(this);
            row->addWidget(name);
        }
    }
    m_subtitle->setVisible(!artist.isEmpty());
    m_where->setText(artist.isEmpty() || where.isEmpty() ? where : QStringLiteral("  \u00B7  ") + where);
}

bool NowPlayingBar::shuffleMode()
{
    return QSettings().value("music/shuffle", false).toBool();
}

void NowPlayingBar::showIdle()
{
    if (!m_mpv->connected()) {
        // What the next song starts at: at 0 with a cross, it looked muted
        // and the speaker could not bring it back.
        double starts = startvolume::forNext(true);
        bool ok = starts >= 0;
        if (!ok)
            starts = mpvconf::value("volume").toDouble(&ok);
        m_volume->setValue(ok ? qRound(volumescale::toBar(starts)) : 100);
    }
    m_playPause->setIcon(icons::Icon::Play);
    if (!m_resume.title.isEmpty()) {
        // Where the last session stopped, waiting for play.
        m_title->setText(m_resume.title);
        const qsizetype dot = m_resume.subtitle.indexOf(QStringLiteral("  \u00B7  "));
        setSubtitle(dot < 0 ? QString() : m_resume.subtitle.left(dot),
                    dot < 0 ? m_resume.subtitle : m_resume.subtitle.mid(dot + 5));
        m_elapsed->setText(clock(m_resume.at));
        m_total->setText(m_resume.duration > 0 ? clock(m_resume.duration) : QStringLiteral("--:--"));
        m_position->setValue(m_resume.duration > 0 ? int(1000 * m_resume.at / m_resume.duration) : 0);
        m_cover->setPixmap(rounded(m_covers->get(m_resume.coverId, ThumbnailCache::Size::Card), m_resume.title, 58));
        m_shuffled = shuffleMode();
        showShuffle();
        showRepeat();
        return;
    }
    m_title->setText(T("Nothing playing"));
    setSubtitle(QString(), T("Pick a playlist and press play"));
    m_elapsed->setText("--:--");
    m_total->setText("--:--");
    m_position->setValue(0);
    m_cover->setPixmap(rounded({}, "G", 58));
    m_shuffled = shuffleMode();
    showShuffle();
    showRepeat();
}

void NowPlayingBar::setLyricsOpen(bool open)
{
    theme::style(m_lyrics, open ? QStringLiteral("color: @accentText;") : QString());
}

void NowPlayingBar::setPanelOpen(bool open)
{
    theme::style(m_panel, open ? QStringLiteral("color: @accentText;") : QString());
}

void NowPlayingBar::setQueueOpen(bool open)
{
    theme::style(m_queue, open ? QStringLiteral("color: @accentText;") : QString());
}

void NowPlayingBar::fitVolume()
{
    m_volume->setMaximum(volumescale::most());
}

void NowPlayingBar::setVolumeNumber(bool shown)
{
    m_volumeNumber->setText(QStringLiteral("%1%").arg(m_volume->value()));
    m_volumeNumber->setVisible(shown);
}

void NowPlayingBar::refreshPosition()
{
    if (m_mpv->connected() && !m_detached)
        onProperty("playlist-pos");
}

void NowPlayingBar::expectList(bool shuffled)
{
    m_expect = shuffled ? 1 : 0;
    m_shuffled = shuffled;
    showShuffle();
}

void NowPlayingBar::showShuffle()
{
    const QColor on = theme::accentText();
    m_shuffle->setColors(m_shuffled ? on : theme::c().dim, m_shuffled ? on.lighter(120) : theme::c().strong);
    m_shuffle->setDot(m_shuffled);
    m_shuffle->setToolTip(m_shuffled ? T("Shuffle is on: back to the list's order") : T("Shuffle what is playing"));
}

void NowPlayingBar::showRepeat()
{
    // Detached, the repeat is the video's, not the waiting song's.
    const bool one = !m_detached && looping(m_mpv->property("loop-file")),
               all = !m_detached && looping(m_mpv->property("loop-playlist"));
    const QColor on = theme::accentText();
    m_repeat->setIcon(one ? icons::Icon::RepeatOne : icons::Icon::Repeat);
    m_repeat->setColors(one || all ? on : theme::c().dim, one || all ? on.lighter(120) : theme::c().strong);
    m_repeat->setDot(one || all);
    m_repeat->setToolTip(one ? T("Repeating this song") : all ? T("Repeating the list") : T("Repeat is off"));
}

void NowPlayingBar::refreshCover()
{
    if (!m_mpv->connected() || m_detached) {
        showIdle();   // the last song's cover, or the G, in the shape the settings ask for
        return;
    }
    QString id = youtube::videoId(m_mpv->property("user-data/ghost/source").toString());
    if (id.isEmpty())
        id = youtube::videoId(m_mpv->property("path").toString());
    const QString title = m_mpv->property("media-title").toString();
    m_cover->setPixmap(rounded(m_covers->get(id, ThumbnailCache::Size::Card), title, 58));
}

void NowPlayingBar::onProperty(const QString &name)
{
    // Detached, only the volume is the bar's: the rest is the video's.
    if (m_detached && name != QLatin1String("mute") && name != QLatin1String("volume"))
        return;
    if (name == "media-title" || name == "metadata/by-key/uploader" || name == "metadata/by-key/artist" || name == "playlist-pos" ||
        name == "playlist-count" || name == "path") {
        const QString title = m_mpv->property("media-title").toString();
        m_title->setText(QFontMetrics(m_title->font()).elidedText(title, Qt::ElideRight, titleRoom()));
        m_title->setToolTip(title);
        refreshLike();
        // The song's artists as YouTube Music credits them ("Metukan, Langa,
        // Moozy"), else the channel: a song's channel can be its label's or
        // a "Release - Topic".
        QString uploader = m_mpv->property("metadata/by-key/artist").toString();
        if (uploader.isEmpty())
            uploader = m_mpv->property("metadata/by-key/uploader").toString().remove(QStringLiteral(" - Topic"));
        const int count = m_mpv->property("playlist-count").toInt();
        const int number = numberFor ? numberFor() : 0;
        const int pos = number > 0 ? number : m_mpv->property("playlist-pos").toInt() + 1;
        QString sub = count > 0 ? T("%1 of %2").arg(pos).arg(count) : QString();
        if (positionText) {
            const QString given = positionText();
            if (!given.isEmpty())
                sub = given;
        }
        setSubtitle(uploader, sub);
    }
    if (name == "media-title" || name == "user-data/ghost/source" || name == "path")
        refreshCover();
    if (name == "pause")
        m_playPause->setIcon(m_mpv->property("pause").toBool() ? icons::Icon::Play : icons::Icon::Pause);
    if (name == "time-pos" || name == "duration") {
        const double pos = m_mpv->property("time-pos").isValid() ? m_mpv->property("time-pos").toDouble() : -1;
        const double duration = m_mpv->property("duration").isValid() ? m_mpv->property("duration").toDouble() : -1;
        if (!m_dragging)
            m_elapsed->setText(clock(pos));   // held, it says where the handle is
        m_total->setText(clock(duration));
        if (!m_dragging)
            m_position->setValue(duration > 0 && pos >= 0 ? int(pos / duration * 1000) : 0);
    }
    if (name == "loop-file" || name == "loop-playlist")
        showRepeat();
    // Between two lists mpv says there is none: what was asked of the next one
    // was used up on that, and a list started shuffled showed shuffle off.
    if (name == "playlist-path" && !m_mpv->property("playlist-path").toString().isEmpty()) {
        // A new list is in its own order, unless this app asked otherwise.
        m_shuffled = m_expect == 1;
        m_expect = -1;
        showShuffle();
    }
    if (name == "mute" || name == "volume")
        static_cast<SpeakerIcon *>(m_speaker)->setLevel(m_mpv->shownVolume());
    if ((name == "mute" || name == "volume") && !m_volume->isSliderDown())
        m_volume->setValue(m_mpv->shownVolume());
}

// The title's room: the left column less the cover and the + beside it.
// Not the label's own width, which is only as wide as the last title was.
int NowPlayingBar::titleRoom() const
{
    const int like = m_like && m_like->isVisible() ? m_like->width() + 8 : 0;
    return qMax(60, (m_leftBox ? m_leftBox->width() : 300) - m_cover->width() - 12 - like - 4);
}

void NowPlayingBar::refreshLike()
{
    if (!m_like)
        return;
    const bool can = !m_detached && canLike && canLike();
    m_like->setVisible(can);
    if (!can)
        return;
    const bool liked = isLiked && isLiked();
    static_cast<LikeButton *>(m_like)->liked = liked;
    m_like->setToolTip(liked ? T("Remove from Liked songs") : T("Add to Liked songs"));
    m_like->update();
}

void NowPlayingBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    // The right column is a fixed share of the bar; narrowed, the volume
    // slider gives way (to 48 px) before the percentage is pushed onto it.
    const QMargins m = layout()->contentsMargins();
    const int column = (width() - m.left() - m.right() - 2 * 16) * 3 / 10;
    int others = m_volumeNumber->width() + 6;
    for (QWidget *w : std::initializer_list<QWidget *>{m_panel, m_queue, m_lyrics, m_speaker})
        others += w->sizeHint().width() + m_rightBox->layout()->spacing();
    // As wide as "130%" in its bold font at this zoom: a fixed 46 px cut the
    // sign off zoomed in.
    QFont bold = m_volumeNumber->font();
    bold.setBold(true);
    m_volumeNumber->setFixedWidth(QFontMetrics(bold).horizontalAdvance(QStringLiteral("130%")) + 12);
    others += m_volumeNumber->width() - 46;
    m_volume->setFixedWidth(qBound(48, column - others, 120));
}

void NowPlayingBar::press(const QString &button)
{
    if (button == QLatin1String("playPause") && m_detached)
        m_mpv->command({"cycle", "pause"});   // the video, not the song waiting
    else if (button == QLatin1String("playPause"))
        m_playPause->click();
    else if (button == QLatin1String("shuffle"))
        m_shuffle->click();
    else if (button == QLatin1String("repeat"))
        m_repeat->click();
}

void NowPlayingBar::setLyricsShown(bool shown)
{
    m_lyrics->setVisible(shown);
}

void NowPlayingBar::setPrivate(bool on)
{
    if (m_private)
        m_private->setVisible(on);
}
