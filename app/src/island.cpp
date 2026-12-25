#include "island.h"

#include "icons.h"
#include "mpvclient.h"
#include "theme.h"
#include "thumbnails.h"
#include "youtube.h"
#include "volumescale.h"

#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QLabel>
#include <QSlider>
#include <QTimer>
#include <QVariantAnimation>

namespace {

// Sizes at 100%; the island grows with the top bar it sits in (to 120%,
// theme::chromeZoom), its words too: at the app's 160% the words grew and
// the card did not, and its buttons were cut (2026-11-10).
int z(int v) { return qRound(v * theme::chromeZoom()); }
constexpr int kMargin = 12;       // room round the body for its shadow
#define kTop z(9)                 // the pill sits in the top bar
#define kPillHeight z(32)
#define kCardWidth z(520)
#define kCardHeight z(176)
#define kThumbW z(192)
#define kThumbH z(108)

// A button drawn as a pill by hand: a style sheet's round corners did not
// hold on the island's see-through ground and they came out square (Batın).
class PillButton : public QPushButton {
public:
    PillButton(const QString &text, QWidget *parent) : QPushButton(text, parent)
    {
        setAttribute(Qt::WA_Hover);
        QFont f = font();
        f.setWeight(QFont::DemiBold);
        setFont(f);
        setFixedSize(QFontMetrics(f).horizontalAdvance(text) + 26, 28);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const theme::Palette &c = theme::c();
        QPainterPath pill;
        pill.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), height() / 2.0, height() / 2.0);
        p.fillPath(pill, isDown() ? c.pressed : underMouse() ? c.raisedHover : c.raised);
        p.setPen(c.textBright);
        p.drawText(rect(), Qt::AlignCenter, text());
    }
};

// The card's X, painted like the pills (a style sheet does not hold here).
class CloseMark : public QPushButton {
public:
    explicit CloseMark(QWidget *parent) : QPushButton(parent) { setAttribute(Qt::WA_Hover); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (underMouse() || isDown()) {
            QPainterPath dot;
            dot.addEllipse(QRectF(rect()).adjusted(1, 1, -1, -1));
            p.fillPath(dot, QColor(255, 255, 255, isDown() ? 80 : 50));
        }
        QFont g(QStringLiteral("Segoe Fluent Icons"));
        g.setPixelSize(qMax(9, height() * 2 / 5));
        p.setFont(g);
        p.setPen(underMouse() ? QColor(Qt::white) : QColor(255, 255, 255, 170));
        p.drawText(rect(), Qt::AlignCenter, QString(QChar(0xE711)));
    }
};

QColor mixed(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

} // namespace

NowIsland::NowIsland(MpvClient *mpv, ThumbnailCache *covers, QWidget *parent)
    : QWidget(parent), m_mpv(mpv), m_covers(covers)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    hide();

    m_anim = new QVariantAnimation(this);
    m_anim->setDuration(200);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_open = v.toReal();
        place();
        update();
    });
    // The pointer has to rest a moment before it opens, so a quick click on
    // the pill goes straight to the video; leaving closes it after a beat.
    m_hover = new QTimer(this);
    m_hover->setSingleShot(true);
    connect(m_hover, &QTimer::timeout, this, [this] { setOpen(m_wantOpen); });

    const auto textButton = [this](const QString &text, const QString &tip) {
        auto *b = new PillButton(text, this);
        b->setCursor(Qt::PointingHandCursor);
        b->setToolTip(tip);
        b->hide();
        return b;
    };
    m_play = new icons::IconButton(icons::Icon::Pause, 30, "Play / pause", this);
    m_play->hide();
    connect(m_play, &QAbstractButton::clicked, this, [this] {
        if (onPlayPause)
            onPlayPause();
        else
            m_mpv->command({"cycle", "pause"});
    });
    // Previous, next and the volume on the card too (Batin, 2026-12-18): the
    // island is both sides', so a song can be steered from the YouTube side.
    m_previous = new icons::IconButton(icons::Icon::Previous, 24, "Previous", this);
    m_previous->hide();
    connect(m_previous, &QAbstractButton::clicked, this, [this] { onStep ? onStep(-1) : m_mpv->command({"playlist-prev"}); });
    m_next = new icons::IconButton(icons::Icon::Next, 24, "Next", this);
    m_next->hide();
    connect(m_next, &QAbstractButton::clicked, this, [this] { onStep ? onStep(1) : m_mpv->command({"playlist-next"}); });
    m_volume = new QSlider(Qt::Horizontal, this);
    m_volume->setRange(0, volumescale::most());
    m_volume->setFocusPolicy(Qt::NoFocus);
    m_volume->setCursor(Qt::PointingHandCursor);
    m_volume->setToolTip("Volume");
    m_volume->hide();
    connect(m_volume, &QSlider::valueChanged, this, [this](int v) { m_mpv->setVolume(v); });
    // A speaker before it: alone, the bar read as the video's seek line.
    // It mutes as the player's does.
    m_volumeIcon = new QPushButton(QString(QChar(0xE767)), this);
    m_volumeIcon->setFocusPolicy(Qt::NoFocus);
    m_volumeIcon->setCursor(Qt::PointingHandCursor);
    m_volumeIcon->setToolTip("Mute");
    connect(m_volumeIcon, &QPushButton::clicked, this, [this] { m_mpv->toggleMute(); });
    QFont glyphs = m_volumeIcon->font();
    glyphs.setFamilies({QStringLiteral("Segoe Fluent Icons"), QStringLiteral("Segoe MDL2 Assets")});
    glyphs.setPointSizeF(10);
    m_volumeIcon->setFont(glyphs);
    m_volumeIcon->hide();
    m_openButton = textButton("Open", "Go to the video's page");
    connect(m_openButton, &QPushButton::clicked, this, [this] {
        closeNow();
        if (onOpen)
            onOpen();
    });
    m_miniButton = textButton("Mini player", "Keep watching in a small window in the corner");
    connect(m_miniButton, &QPushButton::clicked, this, [this] {
        setOpen(false);
        if (onMini)
            onMini();
    });
    // Closes what plays (Batin, 2026-11-20), at the card's top right.
    m_closeButton = new CloseMark(this);
    m_closeButton->setCursor(Qt::PointingHandCursor);
    m_closeButton->setToolTip("Stop and close the player");
    m_closeButton->setFixedSize(z(28), z(28));
    m_closeButton->hide();
    connect(m_closeButton, &QPushButton::clicked, this, [this] {
        closeNow();
        if (onStop)
            onStop();
    });
    const auto fitFont = [this] {
        QFont f = font();
        f.setPointSizeF(10 * theme::chromeZoom());
        setFont(f);
        for (QPushButton *b : {static_cast<QPushButton *>(m_openButton), static_cast<QPushButton *>(m_miniButton)}) {
            QFont bold = f;
            bold.setWeight(QFont::DemiBold);
            b->setFont(bold);
            b->setFixedSize(QFontMetrics(bold).horizontalAdvance(b->text()) + 26, z(28));
        }
    };
    fitFont();
    const auto styleVolume = [this] {
        m_volume->setStyleSheet(QStringLiteral(
            "QSlider::groove:horizontal { height: 4px; border-radius: 2px; background: %1; }"
            "QSlider::sub-page:horizontal { height: 4px; border-radius: 2px; background: %2; }"
            "QSlider::handle:horizontal { width: 12px; height: 12px; margin: -4px 0; border-radius: 6px; background: %3; }")
            .arg(theme::c().line.name(), theme::accent().name(), theme::c().handle.name()));
    };
    styleVolume();
    theme::whenChanged(this, [this, fitFont, styleVolume] {
        styleVolume();
        m_previous->setColors(theme::c().textBright, theme::accent());
        m_next->setColors(theme::c().textBright, theme::accent());
        m_play->setColors(theme::c().textBright, theme::accent());
        fitFont();
        place();
        update();
    });
    m_play->setColors(theme::c().textBright, theme::accent());
    m_previous->setColors(theme::c().textBright, theme::accent());
    m_next->setColors(theme::c().textBright, theme::accent());

    connect(m_mpv, &MpvClient::propertyChanged, this, [this](const QString &name) {
        if (name == "volume" || name == "mute")
            showSpeaker();
        if ((name == "volume" || name == "mute") && !m_volume->isSliderDown()) {
            const QSignalBlocker quiet(m_volume);
            m_volume->setValue(m_mpv->shownVolume());
        }
        if (name == "media-title" || name == "metadata/by-key/uploader" || name == "user-data/ghost/source" ||
            name == "path" || name == "user-data/ghost/audio")
            refresh();
        if (name == "pause")
            m_play->setIcon(m_mpv->property("pause").toBool() ? icons::Icon::Play : icons::Icon::Pause);
    });
    connect(m_mpv, &MpvClient::connectionChanged, this, [this] { refresh(); });
    connect(m_covers, &ThumbnailCache::ready, this, [this](const QString &id) {
        if (id == m_videoId)
            update();
    });
    parent->installEventFilter(this);
}

void NowIsland::fitVolume()
{
    const QSignalBlocker quiet(m_volume);
    m_volume->setMaximum(volumescale::most());
}

void NowIsland::showSpeaker()
{
    const bool silent = m_mpv->silent();
    m_volumeIcon->setText(QString(QChar(silent ? 0xE74F : 0xE767)));
    m_volumeIcon->setToolTip(silent ? "Unmute" : "Mute");
}

void NowIsland::refresh()
{
    const bool wanted = m_mpv->connected() && shouldShow && shouldShow();
    if (!wanted) {
        m_anim->stop();
        m_open = 0;
        m_wantOpen = false;
        hide();
        return;
    }
    m_title = m_mpv->property("media-title").toString();
    m_channel = m_mpv->property("metadata/by-key/uploader").toString();
    QString id = youtube::videoId(m_mpv->property("user-data/ghost/source").toString());
    if (id.isEmpty())
        id = youtube::videoId(m_mpv->property("path").toString());
    m_videoId = id;
    // A song: no corner player, and Open goes to its list (2026-11-12).
    m_audio = m_mpv->property("user-data/ghost/audio").toBool();
    m_openButton->setToolTip(m_audio ? QStringLiteral("Go to the playlist") : QStringLiteral("Go to the video's page"));
    m_play->setIcon(m_mpv->property("pause").toBool() ? icons::Icon::Play : icons::Icon::Pause);
    place();
    show();
    raise();
    update();
}

QRectF NowIsland::body() const
{
    return QRectF(kMargin, kTop, width() - 2 * kMargin, height() - kTop - kMargin);
}

void NowIsland::place()
{
    QWidget *host = parentWidget();
    if (!host)
        return;
    // The pill as wide as its words (within reason), the card a set size.
    QFont f = font();
    f.setWeight(QFont::DemiBold);
    const int words = QFontMetrics(f).horizontalAdvance(QStringLiteral("Now playing  ·  ") + m_title);
    int pillW = qBound(220, words + 56, 420);
    int centre = host->width() / 2;
    if (freeSpan) {
        const auto [left, right] = freeSpan();
        if (right - left > 120) {
            pillW = qMin(pillW, right - left - 16 - 2 * kMargin);
            pillW = qMax(pillW, 120);
            centre = (left + right) / 2;
        }
    }
    const qreal t = m_open;
    const int w = int(pillW + (kCardWidth - pillW) * t) + 2 * kMargin;
    const int h = int(kPillHeight + (kCardHeight - kPillHeight) * t) + kTop + kMargin;
    setGeometry(qBound(0, centre - w / 2, qMax(0, host->width() - w)), 0, w, h);

    // The buttons only once the card is mostly open.
    const bool shown = t > 0.85;
    const QRectF b = body();
    const int y = int(b.bottom()) - z(40);
    const int x = int(b.left()) + 12 + kThumbW + z(14);
    // previous, play, next, then Open and the corner player; the volume above.
    m_previous->move(x - 2, y + 5);
    m_play->move(x + z(26), y + 2);
    m_next->move(x + z(58), y + 5);
    const int textAt = x + z(90);
    m_openButton->move(textAt, y + 4);
    m_miniButton->move(textAt + m_openButton->width() + 8, y + 4);
    m_volumeIcon->setGeometry(x, y - z(26), z(20), z(20));
    m_volumeIcon->setStyleSheet(QStringLiteral("QPushButton { color: %1; background: transparent; border: none; padding: 0; "
                                               "font-family: 'Segoe Fluent Icons', 'Segoe MDL2 Assets'; font-size: 10pt; }"
                                               "QPushButton:hover { color: %2; }").arg(theme::c().muted.name(), theme::c().textBright.name()));
    m_volume->setGeometry(x + z(24), y - z(26), int(b.right()) - 16 - x - z(24), z(20));
    {
        const QSignalBlocker quiet(m_volume);
        m_volume->setValue(m_mpv->shownVolume());
        showSpeaker();
    }
    for (QWidget *button : {static_cast<QWidget *>(m_play), static_cast<QWidget *>(m_openButton),
                            static_cast<QWidget *>(m_miniButton), static_cast<QWidget *>(m_previous),
                            static_cast<QWidget *>(m_next), static_cast<QWidget *>(m_volume),
                            static_cast<QWidget *>(m_volumeIcon)})
        button->setVisible(shown && !(button == m_miniButton && (m_audio || (miniThere && miniThere()))));
    m_closeButton->move(int(b.right()) - m_closeButton->width() - 8, int(b.top()) + 8);
    m_closeButton->setVisible(shown);
    if (shown)
        m_closeButton->raise();
}

bool NowIsland::eventFilter(QObject *watched, QEvent *event)
{
    // The window resized: still in the middle of the top bar.
    if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible())
        place();
    return false;
}

void NowIsland::setOpen(bool open)
{
    const qreal target = open ? 1.0 : 0.0;
    if (qFuzzyCompare(m_open + 1, target + 1) && m_anim->state() != QAbstractAnimation::Running)
        return;
    m_anim->stop();
    m_anim->setStartValue(m_open);
    m_anim->setEndValue(target);
    m_anim->start();
}

void NowIsland::enterEvent(QEnterEvent *)
{
    m_wantOpen = true;
    m_hover->start(m_open > 0 ? 0 : 350);
}

void NowIsland::leaveEvent(QEvent *)
{
    m_wantOpen = false;
    m_hover->start(250);
}

void NowIsland::mousePressEvent(QMouseEvent *event)
{
    // The pill, or the card's picture and words: to the video.
    if (event->button() != Qt::LeftButton || !body().contains(event->position()))
        return;
    closeNow();
    if (onOpen)
        onOpen();
}

void NowIsland::closeNow()
{
    // Back to the pill at once, laid out and painted so (Batin, 2026-11-12:
    // after a click on the cover the card stayed open over the list).
    m_hover->stop();
    m_anim->stop();
    m_open = 0;
    m_wantOpen = false;
    place();
    update();
}

void NowIsland::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const theme::Palette &c = theme::c();
    const QRectF b = body();
    const qreal t = m_open;
    const qreal radius = kPillHeight / 2.0 + (18 - kPillHeight / 2.0) * t;

    // A soft shadow that grows as it opens.
    for (int i = 10; i > 0; --i) {
        QPainterPath ring;
        ring.addRoundedRect(b.adjusted(-i * 0.7, -i * 0.3 + 2, i * 0.7, i + 2), radius + i * 0.7, radius + i * 0.7);
        p.fillPath(ring, QColor(0, 0, 0, int(4 + 6 * t)));
    }
    QPainterPath shape;
    shape.addRoundedRect(b, radius, radius);
    p.fillPath(shape, mixed(c.cardAlt, c.raised, 0.5));
    p.setPen(QPen(c.line, 1));
    p.drawPath(shape);

    // Three bars of the accent, as a sound wave, then the words.
    const auto bars = [&](qreal x, qreal cy, qreal alpha) {
        p.setPen(Qt::NoPen);
        QColor a = theme::accent();
        a.setAlphaF(alpha);
        p.setBrush(a);
        const qreal heights[3] = {9, 15, 11};
        for (int i = 0; i < 3; ++i)
            p.drawRoundedRect(QRectF(x + i * 5, cy - heights[i] / 2, 3, heights[i]), 1.5, 1.5);
    };
    QFont bold = font();
    bold.setWeight(QFont::DemiBold);
    if (t < 1) {
        const qreal alpha = 1 - qMin(1.0, t * 2.5);
        const qreal cy = b.top() + kPillHeight / 2.0;
        bars(b.left() + 16, cy, alpha);
        p.setFont(bold);
        QColor muted = c.muted, bright = c.textBright;
        muted.setAlphaF(alpha);
        bright.setAlphaF(alpha);
        const QRectF text(b.left() + 38, b.top(), b.width() - 52, kPillHeight);
        const QString lead = QStringLiteral("Now playing  ·  ");
        const qreal leadW = QFontMetricsF(bold).horizontalAdvance(lead);
        p.setPen(muted);
        p.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, lead);
        p.setPen(bright);
        p.drawText(text.adjusted(leadW, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetricsF(bold).elidedText(m_title, Qt::ElideRight, text.width() - leadW));
    }
    if (t > 0.4) {
        const qreal alpha = (t - 0.4) / 0.6;
        p.setOpacity(alpha);
        // The picture, 16:9, round cornered.
        const QRectF thumb(b.left() + 12, b.top() + 12, kThumbW, qMin<qreal>(kThumbH, b.height() - 24));
        QPainterPath round;
        round.addRoundedRect(thumb, 10, 10);
        const QPixmap cover = m_videoId.isEmpty() ? QPixmap() : m_covers->get(m_videoId, ThumbnailCache::Size::Card);
        if (cover.isNull()) {
            p.fillPath(round, c.raised);
        } else {
            p.save();
            p.setClipPath(round);
            const QSizeF s = QSizeF(cover.size()).scaled(thumb.size(), Qt::KeepAspectRatioByExpanding);
            p.drawPixmap(QRectF(thumb.center() - QPointF(s.width() / 2, s.height() / 2), s), cover, cover.rect());
            p.restore();
        }
        // Words beside it: what is playing, two lines; the channel.
        const QRectF words(thumb.right() + 14, thumb.top(), b.right() - thumb.right() - 26 - z(30), 64);   // short of the X
        bars(words.left(), words.top() + 7, 1);
        p.setFont(font());
        p.setPen(c.muted);
        p.drawText(QRectF(words.left() + 20, words.top(), words.width() - 20, 14), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("Now playing"));
        QFont title = bold;
        title.setPointSizeF(title.pointSizeF() * 1.05);
        p.setFont(title);
        p.setPen(c.textBright);
        const QFontMetricsF tm(title);
        QString first = m_title, second;
        if (tm.horizontalAdvance(m_title) > words.width()) {
            int cut = m_title.size();
            while (cut > 0 && tm.horizontalAdvance(m_title.left(cut)) > words.width())
                --cut;
            const int space = m_title.left(cut).lastIndexOf(' ');
            if (space > 0)
                cut = space;
            first = m_title.left(cut).trimmed();
            second = tm.elidedText(m_title.mid(cut).trimmed(), Qt::ElideRight, words.width());
        }
        p.drawText(QRectF(words.left(), words.top() + 20, words.width(), tm.height()), Qt::AlignLeft | Qt::AlignVCenter, first);
        if (!second.isEmpty())
            p.drawText(QRectF(words.left(), words.top() + 20 + tm.height(), words.width(), tm.height()),
                       Qt::AlignLeft | Qt::AlignVCenter, second);
        if (!m_channel.isEmpty()) {
            p.setFont(font());
            p.setPen(c.muted);
            p.drawText(QRectF(words.left(), words.top() + 22 + 2 * tm.height(), words.width(), 16),
                       Qt::AlignLeft | Qt::AlignVCenter, QFontMetricsF(font()).elidedText(m_channel, Qt::ElideRight, words.width()));
        }
        p.setOpacity(1);
    }
}
