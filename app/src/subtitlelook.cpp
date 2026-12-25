#include "subtitlelook.h"

#include "settings.h"
#include "theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QtMath>

namespace sublook {

namespace {

// mpv's colours are #AARRGGBB with FF for solid, as Qt's HexArgb.
QString argb(QColor color, int percent)
{
    color.setAlpha(qRound(255 * percent / 100.0));
    return color.name(QColor::HexArgb).toUpper();
}

// mpv's own is 1.65; at a small size it closed the letters up.
double outlineSize(int outline) { return outline <= 0 ? 0 : outline == 1 ? 0.8 : 1.65; }

int percentOf(const QColor &color) { return qRound(color.alpha() * 100 / 255.0); }

} // namespace

QList<QPair<QString, QString>> options(const Look &look)
{
    const bool box = look.box > 0;
    return {
        {QStringLiteral("sub-font"), look.font.isEmpty() ? QStringLiteral("sans-serif") : look.font},
        {QStringLiteral("sub-scale"), QString::number(look.size)},
        {QStringLiteral("sub-color"), argb(look.color, look.opacity)},
        // The box is drawn in the "back" colour; its words need no outline,
        // and the shadow's distance is the room around them.
        {QStringLiteral("sub-border-style"), box ? QStringLiteral("background-box") : QStringLiteral("outline-and-shadow")},
        {QStringLiteral("sub-back-color"), box ? argb(Qt::black, look.box) : QStringLiteral("#AF000000")},
        {QStringLiteral("sub-outline-size"), QString::number(box ? 0 : outlineSize(look.outline))},
        {QStringLiteral("sub-shadow-offset"), box ? QStringLiteral("4") : QStringLiteral("0")},
        // Faint words over a solid outline read as dark ones.
        {QStringLiteral("sub-outline-color"), argb(Qt::black, look.opacity)},
        // At the top they hang from it: moved up by sub-pos alone, the first
        // of two large lines went off the picture.
        {QStringLiteral("sub-align-y"), look.position == 0 ? QStringLiteral("top") : QStringLiteral("bottom")},
        {QStringLiteral("sub-align-x"), look.side < 0 ? QStringLiteral("left") : look.side > 0 ? QStringLiteral("right") : QStringLiteral("center")},
        {QStringLiteral("sub-pos"), QString::number(look.position == 0 ? 100 : look.position)},
    };
}

Look load()
{
    Look look;
    look.font = mpvconf::value(QStringLiteral("sub-font"));
    bool ok = false;
    if (const double size = mpvconf::value(QStringLiteral("sub-scale")).toDouble(&ok); ok && size > 0)
        look.size = size;
    if (const QColor color(mpvconf::value(QStringLiteral("sub-color"))); color.isValid()) {
        look.opacity = percentOf(color);
        look.color = QColor(color.rgb());
    }
    if (mpvconf::value(QStringLiteral("sub-border-style")) == QLatin1String("background-box")) {
        const QColor back(mpvconf::value(QStringLiteral("sub-back-color")));
        look.box = back.isValid() ? percentOf(back) : 75;
    }
    const QString side = mpvconf::value(QStringLiteral("sub-align-x"));
    look.side = side == QLatin1String("left") ? -1 : side == QLatin1String("right") ? 1 : 0;
    // The background has none; the one picked for without it is kept here.
    look.outline = QSettings().value(QStringLiteral("subs/outline"), 2).toInt();
    if (const double edge = mpvconf::value(QStringLiteral("sub-outline-size")).toDouble(&ok); ok && !look.box)
        look.outline = edge <= 0 ? 0 : edge < 1.2 ? 1 : 2;
    if (const double at = mpvconf::value(QStringLiteral("sub-pos")).toDouble(&ok); ok)
        look.position = qRound(at);
    if (mpvconf::value(QStringLiteral("sub-align-y")) == QLatin1String("top"))
        look.position = 0;
    return look;
}

void save(const Look &look)
{
    QSettings().setValue(QStringLiteral("subs/outline"), look.outline);
    const auto own = options(Look());
    const auto now = options(look);
    for (int i = 0; i < now.size(); ++i) {
        if (now[i].second == own[i].second)
            mpvconf::removeValue(now[i].first);
        else
            mpvconf::setValue(now[i].first, now[i].second);
    }
}

Look youTube()
{
    Look look;
    look.font = QStringLiteral("Roboto");
    look.box = 75;
    return look;
}

Preview::Preview(QWidget *parent) : QWidget(parent)
{
    setFixedHeight(qRound(210 * theme::zoom()));
    setMinimumWidth(220);
    setMouseTracking(true);
}

void Preview::show(const Look &look)
{
    m_look = look;
    update();
}

namespace {

const QStringList &sample()
{
    static const QStringList lines{QStringLiteral("This is how subtitles look."), QStringLiteral("Altyazılar böyle görünür.")};
    return lines;
}

// mpv counts its sizes on a picture 720 high: 38 of them the text, 34 the
// room under it, 19 at its sides. The text is larger here than on a video,
// to be read at all.
constexpr qreal kLarger = 1.7;

} // namespace

QRectF Preview::frame() const
{
    const qreal wide = qMin<qreal>(width(), height() * 16.0 / 9);
    return {(width() - wide) / 2, 0, wide, qreal(height())};
}

QFont Preview::font() const
{
    QFont font(m_look.font.isEmpty() ? QStringLiteral("Arial") : m_look.font);
    font.setPixelSize(qMax(6, qRound(38 * height() / 720.0 * kLarger * m_look.size)));
    return font;
}

QRectF Preview::words() const
{
    const QFontMetricsF fm(font());
    qreal wide = 0;
    for (const QString &line : sample())
        wide = qMax(wide, fm.horizontalAdvance(line));
    const qreal tall = sample().size() * fm.height();
    const qreal under = 34 * height() / 720.0, beside = 19 * height() / 720.0;
    const qreal bottom = m_look.position == 0 ? under + tall : qMax(tall, (height() - under) * m_look.position / 100.0);
    const QRectF in = frame();
    const qreal left = m_look.side < 0 ? in.left() + beside : m_look.side > 0 ? in.right() - beside - wide : in.center().x() - wide / 2;
    return {left, bottom - tall, wide, tall};
}

void Preview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    // A video's shape, half light and half dark: both have to be readable.
    const QRectF in = frame();
    QPainterPath round;
    round.addRoundedRect(in, 10, 10);
    p.setClipPath(round);
    QLinearGradient ground(in.topLeft(), in.topRight());
    ground.setColorAt(0, QColor(28, 34, 58));
    ground.setColorAt(0.55, QColor(96, 118, 150));
    ground.setColorAt(1, QColor(226, 222, 206));
    p.fillRect(in, ground);

    const QFont letters = font();
    const QFontMetricsF fm(letters);
    const QRectF block = words();
    QColor ink = m_look.color;
    ink.setAlphaF(m_look.opacity / 100.0);
    // One box for both lines, as mpv draws it.
    if (m_look.box > 0)
        p.fillRect(block.adjusted(-4, 0, 4, 0), QColor(0, 0, 0, qRound(255 * m_look.box / 100.0)));
    for (int i = 0; i < sample().size(); ++i) {
        const QString &line = sample()[i];
        const qreal wide = fm.horizontalAdvance(line);
        const qreal x = m_look.side < 0 ? block.left() : m_look.side > 0 ? block.right() - wide : block.center().x() - wide / 2;
        QPainterPath shape;
        shape.addText(QPointF(x, block.top() + i * fm.height() + fm.ascent()), letters, line);
        const qreal edge = m_look.box > 0 ? 0 : outlineSize(m_look.outline) * height() / 720.0 * kLarger;
        if (edge > 0)
            p.strokePath(shape, QPen(QColor(0, 0, 0, ink.alpha()), 2 * edge, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.fillPath(shape, ink);
    }
    if (m_held) {
        p.setPen(QPen(theme::accent(), 1.5, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(block.adjusted(-7, -3, 7, 3).intersected(in.adjusted(1, 1, -1, -1)), 5, 5);
    }
}

void Preview::mousePressEvent(QMouseEvent *event)
{
    const QRectF block = words();
    if (event->button() != Qt::LeftButton || !frame().contains(event->position()))
        return;
    m_held = true;
    m_moved = false;
    // Pressed beside them, they come to the mouse.
    m_grip = block.adjusted(-8, -8, 8, 8).contains(event->position())
                 ? event->position() - QPointF(block.center().x(), block.bottom())
                 : QPointF(0, -block.height() / 2);
    setCursor(Qt::ClosedHandCursor);
    update();
}

void Preview::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_held) {
        setCursor(words().adjusted(-8, -8, 8, 8).contains(event->position()) ? Qt::OpenHandCursor : Qt::ArrowCursor);
        return;
    }
    const QPointF at = event->position() - m_grip;
    const QRectF in = frame(), block = words();
    const qreal under = 34 * height() / 720.0;
    m_look.position = qBound(qCeil(100 * block.height() / (height() - under)), qRound(100 * at.y() / (height() - under)), 100);
    const qreal third = (at.x() - in.left()) / in.width();
    m_look.side = third < 0.33 ? -1 : third > 0.67 ? 1 : 0;
    m_moved = true;
    update();
}

void Preview::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_held || event->button() != Qt::LeftButton)
        return;
    m_held = false;
    setCursor(Qt::OpenHandCursor);
    update();
    if (m_moved && onMoved)
        onMoved(m_look.side, m_look.position);
}

} // namespace sublook
