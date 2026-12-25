#include "subtitlelook.h"

#include "settings.h"
#include "theme.h"

#include <QPainter>
#include <QPainterPath>

namespace sublook {

namespace {

// mpv's colours are #AARRGGBB with FF for solid, as Qt's HexArgb.
QString argb(QColor color, int percent)
{
    color.setAlpha(qRound(255 * percent / 100.0));
    return color.name(QColor::HexArgb).toUpper();
}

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
        {QStringLiteral("sub-outline-size"), box ? QStringLiteral("0") : QStringLiteral("1.65")},
        {QStringLiteral("sub-shadow-offset"), box ? QStringLiteral("4") : QStringLiteral("0")},
        // Faint words over a solid outline read as dark ones.
        {QStringLiteral("sub-outline-color"), argb(Qt::black, look.opacity)},
        // At the top they hang from it: moved up by sub-pos alone, the first
        // of two large lines went off the picture.
        {QStringLiteral("sub-align-y"), look.position == 0 ? QStringLiteral("top") : QStringLiteral("bottom")},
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
    if (const double at = mpvconf::value(QStringLiteral("sub-pos")).toDouble(&ok); ok)
        look.position = qRound(at);
    if (mpvconf::value(QStringLiteral("sub-align-y")) == QLatin1String("top"))
        look.position = 0;
    return look;
}

void save(const Look &look)
{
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
    setFixedHeight(qRound(170 * theme::zoom()));
    setMinimumWidth(220);
}

void Preview::show(const Look &look)
{
    m_look = look;
    update();
}

void Preview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    // A video's shape, half light and half dark: both have to be readable.
    const qreal tall = height();
    const QRectF frame((width() - qMin<qreal>(width(), tall * 16 / 9)) / 2, 0, qMin<qreal>(width(), tall * 16 / 9), tall);
    QPainterPath round;
    round.addRoundedRect(frame, 10, 10);
    p.setClipPath(round);
    QLinearGradient ground(frame.topLeft(), frame.topRight());
    ground.setColorAt(0, QColor(28, 34, 58));
    ground.setColorAt(0.55, QColor(96, 118, 150));
    ground.setColorAt(1, QColor(226, 222, 206));
    p.fillRect(frame, ground);

    // mpv counts its sizes on a picture 720 high: 38 of them the text, 34
    // the room under it. Larger here than on a video, to be read at all.
    const qreal scale = tall / 720 * 1.7;
    QFont font(m_look.font.isEmpty() ? QStringLiteral("Arial") : m_look.font);
    font.setPixelSize(qMax(6, qRound(38 * scale * m_look.size)));
    const QFontMetricsF fm(font);
    const QStringList lines{QStringLiteral("This is how subtitles look."), QStringLiteral("Altyazılar böyle görünür.")};
    const qreal block = lines.size() * fm.height();
    const qreal margin = 34 * scale / 1.7;
    const qreal bottom = m_look.position == 0 ? margin + block : qMax(block, (tall - margin) * m_look.position / 100.0);
    QColor ink = m_look.color;
    ink.setAlphaF(m_look.opacity / 100.0);
    for (int i = 0; i < lines.size(); ++i) {
        const qreal wide = fm.horizontalAdvance(lines[i]);
        const QPointF base(frame.center().x() - wide / 2, bottom - block + i * fm.height() + fm.ascent());
        if (m_look.box > 0) {
            const QRectF back(base.x() - 4, base.y() - fm.ascent(), wide + 8, fm.height());
            p.fillRect(back, QColor(0, 0, 0, qRound(255 * m_look.box / 100.0)));
            p.setFont(font);
            p.setPen(ink);
            p.drawText(base, lines[i]);
        } else {
            QPainterPath words;
            words.addText(base, font, lines[i]);
            p.strokePath(words, QPen(QColor(0, 0, 0, ink.alpha()), 2 * 1.65 * scale, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.fillPath(words, ink);
        }
    }
}

} // namespace sublook
