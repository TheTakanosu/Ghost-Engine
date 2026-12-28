#include "tiles.h"
#include <QScrollBar>
#include <QToolTip>
#include <QSettings>

#include <QRegularExpression>
#include <cmath>

#include "icons.h"
#include "theme.h"

#include <QPixmapCache>
#include <QPainter>
#include <QPainterPath>
#include <QCursor>
#include <QWidget>
#include <QAbstractItemView>
#include <QMouseEvent>

namespace tiles {

int videoCardWidth()
{
    const int size = QSettings().value("youtube/cardSize", 1).toInt();
    return size <= 0 ? 280 : size >= 2 ? 460 : 360;
}


namespace {

// The pin of a pinned row, from the Windows icon font, before its subtitle;
// returns how far the subtitle moves over.
qreal paintPin(QPainter *painter, const QRectF &text, Qt::Alignment vertical)
{
    QFont f(QStringLiteral("Segoe Fluent Icons"));
    f.setPixelSize(11);
    painter->save();
    painter->setFont(f);
    painter->setPen(theme::accentText());
    painter->drawText(text, Qt::AlignLeft | vertical, QString(QChar(0xE718)));
    painter->restore();
    return 16;
}

} // namespace

void paintCover(QPainter &painter, const QRectF &rect, const QPixmap &pixmap,
                const QString &name, qreal radius)
{
    // The cover cut and scaled to this size once, then only copied: drawn
    // anew through an antialiased rounded clip at every frame of a smooth
    // scroll (165 a second here), the search page stuttered.
    if (!pixmap.isNull() && rect.width() >= 1 && rect.height() >= 1) {
        const qreal dpr = painter.device() ? painter.device()->devicePixelRatioF() : 1.0;
        const QSize size = (rect.size() * dpr).toSize();
        const QString key = QStringLiteral("cover:%1:%2x%3:%4").arg(pixmap.cacheKey()).arg(size.width()).arg(size.height()).arg(radius, 0, 'f', 1);
        QPixmap ready;
        if (!QPixmapCache::find(key, &ready)) {
            ready = QPixmap(size);
            ready.fill(Qt::transparent);
            QPainter p(&ready);
            p.setRenderHint(QPainter::Antialiasing);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            const QRectF area(QPointF(0, 0), QSizeF(size));
            QPainterPath round;
            round.addRoundedRect(area, radius * dpr, radius * dpr);
            p.setClipPath(round);
            const QSizeF scaled = QSizeF(pixmap.size()).scaled(area.size(), Qt::KeepAspectRatioByExpanding);
            p.drawPixmap(QRectF(area.center() - QPointF(scaled.width() / 2, scaled.height() / 2), scaled), pixmap, pixmap.rect());
            p.end();
            QPixmapCache::insert(key, ready);
        }
        painter.drawPixmap(rect, ready, QRectF(ready.rect()));
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(rect, radius, radius);
    // Within any clip already set: a collage's cells stay inside its
    // rounded (or round) outline instead of replacing it with square ones.
    painter.setClipPath(clip, Qt::IntersectClip);

    if (!pixmap.isNull()) {
        const QSizeF scaled = QSizeF(pixmap.size()).scaled(rect.size(), Qt::KeepAspectRatioByExpanding);
        const QRectF target(rect.center() - QPointF(scaled.width() / 2, scaled.height() / 2), scaled);
        painter.drawPixmap(target, pixmap, pixmap.rect());
    } else {
        painter.fillRect(rect, theme::placeholderFor(name));
        QFont font = painter.font();
        font.setPixelSize(qMax(10, int(rect.height() * 0.42)));
        font.setWeight(QFont::DemiBold);
        painter.setFont(font);
        painter.setPen(QColor(255, 255, 255, 150));
        painter.drawText(rect, Qt::AlignCenter, name.left(1).toUpper());
    }
    painter.restore();
}

namespace {
bool g_circle = false;
} // namespace

void setCircleCovers(bool circle)
{
    g_circle = circle;
}

qreal playlistRadius(const QRectF &rect, qreal normal)
{
    return g_circle ? qMin(rect.width(), rect.height()) / 2 : normal;
}

void paintCollage(QPainter &painter, const QRectF &rect, const QVector<QPixmap> &covers,
                  const QString &name, qreal radius)
{
    radius = playlistRadius(rect, radius);
    QVector<QPixmap> ready;
    for (const QPixmap &p : covers)
        if (!p.isNull())
            ready << p;
    if (ready.size() < 4) {
        paintCover(painter, rect, ready.value(0), name, radius);
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath clip;
    clip.addRoundedRect(rect, radius, radius);
    painter.setClipPath(clip);
    const qreal w = rect.width() / 2, h = rect.height() / 2;
    for (int i = 0; i < 4; ++i) {
        const QRectF cell(rect.left() + (i % 2) * w, rect.top() + (i / 2) * h, w, h);
        paintCover(painter, cell, ready[i], name, 0);
    }
    painter.restore();
}

QColor coverColor(const QPixmap &cover)
{
    if (cover.isNull())
        return {};
    const QImage small = cover.toImage().scaled(24, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_RGB32);
    // Twelve hue sectors, each pixel weighted by how vivid it is.
    double weight[12] = {}, r[12] = {}, g[12] = {}, b[12] = {};
    for (int y = 0; y < small.height(); ++y)
        for (int x = 0; x < small.width(); ++x) {
            const QColor c = small.pixelColor(x, y);
            if (c.hsvSaturation() < 50 || c.value() < 45 || c.hsvHue() < 0)
                continue;
            const int sector = c.hsvHue() * 12 / 360;
            const double w = c.hsvSaturation() * c.value() / 65025.0;
            weight[sector] += w;
            r[sector] += c.red() * w;
            g[sector] += c.green() * w;
            b[sector] += c.blue() * w;
        }
    int best = 0;
    for (int i = 1; i < 12; ++i)
        if (weight[i] > weight[best])
            best = i;
    // A few vivid pixels on a grey picture do not colour it.
    if (weight[best] < 576 * 0.04)
        return small.scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixelColor(0, 0);
    return QColor(int(r[best] / weight[best]), int(g[best] / weight[best]), int(b[best] / weight[best]));
}

QPixmap radioCover(int side, const QColor &base)
{
    const QColor from = base.isValid() ? base : theme::accent();
    const int hue = from.hsvHue() < 0 ? 0 : from.hsvHue();
    const int sat = from.hsvHue() < 0 ? 0 : qBound(90, from.hsvSaturation(), 210);
    QPixmap out(side, side);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient wash(0, 0, side, side);
    wash.setColorAt(0, QColor::fromHsv(hue, sat, 205));
    wash.setColorAt(1, QColor::fromHsv((hue + 20) % 360, qMin(255, sat + 30), 85));
    p.fillRect(out.rect(), wash);
    const qreal g = side * 0.62;
    const QRectF ghost((side - g) / 2 + side * 0.01, (side - g) / 2 + side * 0.02, g, g);
    icons::paintGhost(p, ghost, Qt::white, QColor::fromHsv(hue, sat, 45, 150));
    return out;
}

QPixmap likedCover(int side, const QColor &accent)
{
    QPixmap out(side, side);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    const int hue = accent.hsvHue() < 0 ? 270 : accent.hsvHue();
    const int sat = accent.hsvHue() < 0 ? 0 : qMax(120, accent.hsvSaturation());
    QLinearGradient wash(0, 0, side, side);
    wash.setColorAt(0, QColor::fromHsv((hue + 330) % 360, qMax(0, sat - 40), 240));
    wash.setColorAt(0.5, QColor::fromHsv(hue, sat, 200));
    wash.setColorAt(1, QColor::fromHsv((hue + 25) % 360, qMin(255, sat + 30), 95));
    p.fillRect(out.rect(), wash);
    // A heart from two arcs and a point, a third of the side across.
    const qreal w = side * 0.40, h = w * 0.88;
    const qreal x = (side - w) / 2, y = (side - h) / 2 + side * 0.02;
    QPainterPath heart;
    heart.moveTo(x + w / 2, y + h);
    heart.cubicTo(x + w * 0.12, y + h * 0.70, x - w * 0.02, y + h * 0.38, x + w * 0.03, y + h * 0.22);
    heart.cubicTo(x + w * 0.10, y + h * 0.00, x + w * 0.42, y - h * 0.04, x + w / 2, y + h * 0.20);
    heart.cubicTo(x + w * 0.58, y - h * 0.04, x + w * 0.90, y + h * 0.00, x + w * 0.97, y + h * 0.22);
    heart.cubicTo(x + w * 1.02, y + h * 0.38, x + w * 0.88, y + h * 0.70, x + w / 2, y + h);
    heart.closeSubpath();
    p.fillPath(heart.translated(0, side * 0.012), QColor(0, 0, 0, 45));
    p.fillPath(heart, Qt::white);
    return out;
}

TileDelegate::TileDelegate(int size, CoversFor coversFor, QObject *parent)
    : QStyledItemDelegate(parent), m_size(size), m_coversFor(std::move(coversFor)) {}

QSize TileDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    const int s = int(m_size * theme::zoom());
    return {s + 24, s + int(70 * theme::zoom())};
}

void TileDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                         const QModelIndex &index) const
{
    const bool selected = option.state & QStyle::State_Selected;
    const bool hover = option.state & QStyle::State_MouseOver;
    const QRectF cell = QRectF(option.rect).adjusted(4, 4, -4, -4);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    if (selected || hover) {
        QPainterPath bg;
        bg.addRoundedRect(cell, 12, 12);
        painter->fillPath(bg, selected ? theme::cardSelected() : theme::cardHover());
    }

    const QRectF cover(cell.left() + 8, cell.top() + 8, cell.width() - 16, cell.width() - 16);
    const QString name = index.data(Qt::DisplayRole).toString();
    paintCollage(*painter, cover, m_coversFor(index), name, 8);
    const QString badge = index.data(kBadgeRole).toString();
    if (!badge.isEmpty()) {
        QFont small = option.font;
        small.setPointSizeF(small.pointSizeF() * 0.85);
        small.setWeight(QFont::DemiBold);
        const QFontMetricsF fm(small);
        const qreal w = fm.horizontalAdvance(badge) + 14, h = fm.height() + 6;
        const QRectF pill(cover.right() - w - 6, cover.bottom() - h - 6, w, h);
        QPainterPath round;
        round.addRoundedRect(pill, h / 2, h / 2);
        painter->fillPath(round, QColor(0, 0, 0, 170));
        painter->setFont(small);
        painter->setPen(Qt::white);
        painter->drawText(pill, Qt::AlignCenter, badge);
    }
    const bool more = index.data(kMoreRole).toBool();
    if (more && (hover || selected)) {
        const QRectF dots = moreRect(option.rect);
        painter->setPen(Qt::NoPen);
        painter->setBrush(theme::text());
        for (int i = -1; i <= 1; ++i)
            painter->drawEllipse(QPointF(dots.center().x(), dots.center().y() + i * 5), 1.6, 1.6);
    }

    QFont titleFont = option.font;
    titleFont.setWeight(QFont::DemiBold);
    painter->setFont(titleFont);
    painter->setPen(theme::text());
    const QRectF titleRect(cover.left(), cover.bottom() + 8, cover.width() - (more ? 22 : 0), 20);
    painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                      QFontMetrics(titleFont).elidedText(name, Qt::ElideRight, int(titleRect.width())));

    painter->setFont(option.font);
    painter->setPen(theme::muted());
    painter->drawText(QRectF(cover.left(), titleRect.bottom() + 2, cover.width(), 18),
                      Qt::AlignLeft | Qt::AlignVCenter, index.data(kSubtitleRole).toString());
    painter->restore();
}

QRectF TileDelegate::moreRect(const QRectF &itemRect)
{
    const QRectF cell = itemRect.adjusted(4, 4, -4, -4);
    const QRectF cover(cell.left() + 8, cell.top() + 8, cell.width() - 16, cell.width() - 16);
    return QRectF(cover.right() - 22, cover.bottom() + 6, 22, 24);
}

RowDelegate::RowDelegate(CoversFor coversFor, QObject *parent)
    : QStyledItemDelegate(parent), m_coversFor(std::move(coversFor)) {}

QSize RowDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    const int h = int((m_dense && !m_compact ? 34 : 64) * theme::zoom());
    return {m_compact ? h : 240, h};
}

void RowDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                        const QModelIndex &index) const
{
    const bool selected = option.state & QStyle::State_Selected;
    const bool hover = option.state & QStyle::State_MouseOver;
    const QRectF row = QRectF(option.rect).adjusted(2, 2, -2, -2);
    const bool lined = m_dense && !m_compact && index.data(kInFolderRole).toBool();

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    if (selected || hover) {
        QPainterPath bg;
        bg.addRoundedRect(lined ? row.adjusted(26, 0, 0, 0) : row, 8, 8);
        painter->fillPath(bg, selected ? theme::cardSelected() : theme::cardHover());
    }
    const QString name = index.data(Qt::DisplayRole).toString();
    const bool folder = !index.data(kFolderRole).toString().isEmpty();
    const qreal indent = index.data(kInFolderRole).toBool() && !m_compact ? (m_dense ? 30 : 18) : 0;

    if (m_dense && !m_compact) {
        // One line: a folder's mark or nothing, the name, then what it is.
        // A thin line down the left of a folder's lists ties them to it.
        if (indent > 0) {
            painter->setPen(QPen(theme::c().tick, 1.5));
            painter->drawLine(QPointF(row.left() + 18, row.top() - 2), QPointF(row.left() + 18, row.bottom() + 2));
        }
        qreal x = row.left() + 10 + indent;
        if (folder) {
            icons::paint(*painter, icons::Icon::Folder, QRectF(x, row.center().y() - 8, 16, 16),
                         index.data(kOpenRole).toBool() ? theme::accentText() : theme::muted());
            x += 24;
        }
        const QRectF text(x, row.top(), row.right() - x - 8, row.height());
        QFont nameFont = option.font;
        nameFont.setWeight(QFont::DemiBold);
        const QString kind = QStringLiteral("  ·  ") + index.data(kSubtitleRole).toString();
        const QFontMetrics nameMetrics(nameFont);
        const QString shownName = nameMetrics.elidedText(name, Qt::ElideRight, int(text.width()));
        painter->setFont(nameFont);
        painter->setPen(selected ? theme::accentText() : theme::text());
        painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter, shownName);
        qreal used = nameMetrics.horizontalAdvance(shownName);
        if (index.data(kPinnedRole).toBool())
            used += 8 + paintPin(painter, text.adjusted(used + 8, 0, 0, 0), Qt::AlignVCenter) - 8;
        painter->setFont(option.font);
        painter->setPen(theme::muted());
        painter->drawText(text.adjusted(used, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(option.font).elidedText(kind, Qt::ElideRight, int(text.width() - used)));
        painter->restore();
        return;
    }

    // Compact, the panel may be narrower than a row is tall.
    const qreal side = m_compact ? qMin(row.height(), row.width()) - 12 : row.height() - 12;
    const QRectF cover(m_compact ? row.center().x() - side / 2 : row.left() + 6 + indent, row.top() + 6, side, side);
    if (folder) {
        QPainterPath tile;
        tile.addRoundedRect(cover, playlistRadius(cover, 6), playlistRadius(cover, 6));
        painter->fillPath(tile, theme::c().raised);
        const qreal mark = side * 0.42;
        icons::paint(*painter, icons::Icon::Folder,
                     QRectF(cover.center().x() - mark / 2, cover.center().y() - mark / 2, mark, mark),
                     index.data(kOpenRole).toBool() ? theme::accentText() : theme::text());
    } else {
        paintCollage(*painter, cover, m_coversFor(index), name, 6);
    }

    if (!m_compact) {
        const QRectF text(cover.right() + 12, row.top() + 10, row.right() - cover.right() - 20, row.height() - 20);
        QFont titleFont = option.font;
        titleFont.setWeight(QFont::DemiBold);
        painter->setFont(titleFont);
        painter->setPen(selected ? theme::accentText() : theme::text());
        painter->drawText(text, Qt::AlignLeft | Qt::AlignTop,
                          QFontMetrics(titleFont).elidedText(name, Qt::ElideRight, int(text.width())));
        QRectF sub = text;
        if (index.data(kPinnedRole).toBool())
            sub.setLeft(sub.left() + paintPin(painter, text, Qt::AlignBottom));
        painter->setFont(option.font);
        painter->setPen(theme::muted());
        painter->drawText(sub, Qt::AlignLeft | Qt::AlignBottom,
                          QFontMetrics(option.font).elidedText(index.data(kSubtitleRole).toString(),
                                                               Qt::ElideRight, int(sub.width())));
    }
    painter->restore();
}

SongDelegate::SongDelegate(CoverFor coverFor, QObject *parent)
    : QStyledItemDelegate(parent), m_coverFor(std::move(coverFor)) {}

QSize SongDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return {400, int(56 * theme::zoom())};
}

void tiles::paintLikeMark(QPainter &painter, const QRectF &ring, bool liked, bool hover)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QPointF c = ring.center();
    const qreal arm = std::round(ring.width() * 0.22) + 0.5;
    if (liked) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(theme::accent());
        painter.drawEllipse(ring);
        QPen pen(theme::c().onAccent, 1.6);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        const qreal s = arm / 4.5;
        painter.drawPolyline(QPolygonF{c + QPointF(-4.0 * s, 0.3 * s), c + QPointF(-1.3 * s, 3.0 * s),
                                       c + QPointF(4.2 * s, -2.6 * s)});
    } else {
        painter.setPen(QPen(hover ? theme::text() : theme::muted(), 1.2));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(ring.adjusted(0.6, 0.6, -0.6, -0.6));
        QPen pen(theme::text(), 1.5);
        pen.setCapStyle(Qt::FlatCap);
        painter.setPen(pen);
        painter.drawLine(QPointF(c.x() - arm, c.y()), QPointF(c.x() + arm, c.y()));
        painter.drawLine(QPointF(c.x(), c.y() - arm), QPointF(c.x(), c.y() + arm));
    }
    painter.restore();
}

tiles::Shade::Shade(QWidget *parent, bool down) : QWidget(parent), m_down(down)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_TranslucentBackground);
    hide();
}

int tiles::Shade::depth()
{
    return qRound(12 * theme::zoom());
}

void tiles::Shade::setStrength(qreal strength)
{
    strength = qBound(0.0, strength, 1.0);
    setVisible(strength > 0.005);
    if (qFuzzyCompare(strength + 1, m_strength + 1))
        return;
    m_strength = strength;
    update();
}

void tiles::Shade::paintEvent(QPaintEvent *)
{
    // Black on the dark themes, about 40% at the edge; on Light far softer.
    QPainter p(this);
    const qreal edge = (theme::c().light ? 0.14 : 0.40) * m_strength;
    QLinearGradient fall(0, m_down ? 0 : height(), 0, m_down ? height() : 0);
    fall.setColorAt(0, QColor(0, 0, 0, qRound(255 * edge)));
    fall.setColorAt(1, QColor(0, 0, 0, 0));
    p.fillRect(rect(), fall);
}

QRectF SongDelegate::likeRect(const QRect &rowRect)
{
    const QRectF row = QRectF(rowRect).adjusted(0, 1, -4, -1);
    const qreal d = 21;   // odd: the + has a pixel row and column of its own at the centre
    const qreal left = std::round(row.right() - kDurationColumn - 8 + 4);
    return {left, std::round(row.center().y() - d / 2), d, d};
}

QString SongDelegate::artistAt(const QRect &rowRect, const QFont &font, const QString &byline, const QPointF &at)
{
    // The same places paint() draws the artist line at.
    const QRectF row = QRectF(rowRect).adjusted(0, 1, -4, -1);
    const qreal side = row.height() - 12;
    const qreal left = row.left() + 44 + 4 + side * 16 / 9 + 14;
    const QFontMetricsF metrics(font);
    const qreal bottom = row.bottom() - 8;
    if (at.y() < bottom - metrics.height() - 2 || at.y() > bottom + 2 || at.x() < left)
        return {};
    // A video's byline goes on after "  •  " with its views: not a name.
    QString names = byline;
    const int dot = names.indexOf(QStringLiteral("  •  "));
    if (dot >= 0)
        names.truncate(dot);
    static const QRegularExpression split(QStringLiteral(R"(, | & | x | feat\. )"));
    qreal x = left;
    int from = 0;
    while (from <= names.size()) {
        const QRegularExpressionMatch m = split.match(names, from);
        const int end = m.hasMatch() ? int(m.capturedStart()) : int(names.size());
        const QString name = names.mid(from, end - from);
        const qreal w = metrics.horizontalAdvance(name);
        if (at.x() >= x && at.x() <= x + w)
            return name.trimmed();
        if (!m.hasMatch())
            break;
        x += w + metrics.horizontalAdvance(m.captured());
        from = int(m.capturedEnd());
    }
    return {};
}

void SongDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                         const QModelIndex &index) const
{
    const bool selected = option.state & QStyle::State_Selected;
    const bool hover = option.state & QStyle::State_MouseOver;
    const QRectF row = QRectF(option.rect).adjusted(0, 1, -4, -1);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    if (selected || hover) {
        QPainterPath bg;
        bg.addRoundedRect(row, 8, 8);
        painter->fillPath(bg, selected ? theme::cardSelected() : theme::cardHover());
    }
    if (index.data(kNeverRole).toBool())
        painter->setOpacity(0.4);   // "Don't play this song": there, but passed over
    // The number column: the song's number, a play mark under the mouse, and
    // a speaker on the song mpv is playing.
    const bool playing = index.data(kPlayingRole).toBool();
    const QRectF number(row.left(), row.top(), 44, row.height());
    if (playing || hover) {
        const QRectF mark(number.center().x() - 8, number.center().y() - 8, 16, 16);
        icons::paint(*painter, playing ? icons::Icon::Playing : icons::Icon::Play, mark,
                     playing ? theme::accentText() : theme::text());
    } else {
        painter->setFont(option.font);
        painter->setPen(theme::muted());
        painter->drawText(number, Qt::AlignCenter, index.data(kNumberRole).toString());
    }

    const qreal side = row.height() - 12;
    const QRectF cover(number.right() + 4, row.top() + 6, side * 16 / 9, side);
    const QString track = index.data(Qt::DisplayRole).toString();
    paintCover(*painter, cover, m_coverFor(index), track, 5);

    // Right-hand columns: when the list was added, and the song's length.
    const QRectF duration(row.right() - kDurationColumn - 8, row.top(), kDurationColumn, row.height());
    const QRectF added(duration.left() - kAddedColumn, row.top(), kAddedColumn, row.height());
    const bool roomy = added.left() - cover.right() > 260;
    painter->setFont(option.font);
    painter->setPen(theme::muted());
    const QString length = index.data(kDurationRole).toString();
    painter->drawText(duration, Qt::AlignRight | Qt::AlignVCenter, length.isEmpty() ? QStringLiteral("–") : length);
    // Liked songs (Batın, 2026-11-07): a + under the mouse, a tick in the
    // accent on a song already liked, as Spotify's.
    const bool liked = index.data(kLikedRole).toBool();
    if (hover || liked) {
        tiles::paintLikeMark(*painter, likeRect(option.rect), liked, false);
        painter->setPen(theme::muted());
    }
    if (roomy)
        painter->drawText(added, Qt::AlignLeft | Qt::AlignVCenter, index.data(kAddedRole).toString());

    const qreal textRight = roomy ? added.left() - 16 : duration.left() - 16;
    const QRectF text(cover.right() + 14, row.top() + 8, textRight - cover.right() - 14, row.height() - 16);
    QFont titleFont = option.font;
    titleFont.setWeight(QFont::DemiBold);
    painter->setFont(titleFont);
    painter->setPen(playing || selected ? theme::accentText() : theme::text());
    painter->drawText(text, Qt::AlignLeft | Qt::AlignTop,
                      QFontMetrics(titleFont).elidedText(track, Qt::ElideRight, int(text.width())));
    QRectF artistLine = text;
    if (index.data(kOfflineRole).toBool()) {
        QFont mark(QStringLiteral("Segoe Fluent Icons"));
        mark.setPixelSize(int(12 * theme::zoom()));
        painter->setFont(mark);
        painter->setPen(theme::accentText());
        painter->drawText(text, Qt::AlignLeft | Qt::AlignBottom, QString(QChar(0xE896)));   // download
        artistLine.setLeft(text.left() + 18 * theme::zoom());
    }
    painter->setFont(option.font);
    painter->setPen(theme::muted());
    painter->drawText(artistLine, Qt::AlignLeft | Qt::AlignBottom,
                      QFontMetrics(option.font).elidedText(index.data(kArtistRole).toString(),
                                                           Qt::ElideRight, int(artistLine.width())));
    // The artist under the mouse: underlined (see underlineArtists).
    if (option.widget && option.widget->property("hoverRow").toInt() == index.row() &&
        !option.widget->property("hoverArtist").toString().isEmpty()) {
        const QString wanted = option.widget->property("hoverArtist").toString();
        QString names = index.data(kArtistRole).toString();
        const int dot = names.indexOf(QStringLiteral("  \u2022  "));
        if (dot >= 0)
            names.truncate(dot);
        static const QRegularExpression split(QStringLiteral(R"(, | & | x | feat\. )"));
        const QFontMetricsF metrics(option.font);
        qreal x = artistLine.left();
        int from = 0;
        while (from <= names.size()) {
            const QRegularExpressionMatch m = split.match(names, from);
            const int end = m.hasMatch() ? int(m.capturedStart()) : int(names.size());
            const QString name = names.mid(from, end - from);
            const qreal w = metrics.horizontalAdvance(name);
            if (name.trimmed() == wanted) {
                const qreal y = artistLine.bottom() - metrics.descent() + 1.5;
                painter->setPen(QPen(theme::muted(), 1));
                painter->drawLine(QPointF(x, y), QPointF(qMin(x + w, artistLine.right()), y));
                break;
            }
            if (!m.hasMatch())
                break;
            x += w + metrics.horizontalAdvance(m.captured());
            from = int(m.capturedEnd());
        }
    }
    painter->restore();
}

VideoCardDelegate::VideoCardDelegate(CoverFor coverFor, QObject *parent)
    : QStyledItemDelegate(parent), m_coverFor(std::move(coverFor))
{
    m_glowTick.setTimerType(Qt::PreciseTimer);
    m_glowTick.setInterval(15);
    connect(&m_glowTick, &QTimer::timeout, this, &VideoCardDelegate::glowStep);
}

void VideoCardDelegate::watch(QAbstractItemView *view)
{
    m_view = view;
    view->viewport()->installEventFilter(this);
    // Scrolled under a mouse that stands still, the card there changes.
    connect(view->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (m_view && m_view->viewport()->underMouse())
            lookUnder(m_view->viewport()->mapFromGlobal(QCursor::pos()), true);
    });
}

bool VideoCardDelegate::eventFilter(QObject *watched, QEvent *event)
{
    if (m_view && watched == m_view->viewport()) {
        if (event->type() == QEvent::MouseMove)
            lookUnder(static_cast<QMouseEvent *>(event)->position().toPoint(), true);
        else if (event->type() == QEvent::Leave || event->type() == QEvent::Hide)
            lookUnder({}, false);
        else if (event->type() == QEvent::ToolTip && m_view->itemDelegate() == this &&
                 !m_under.isValid())
            return true;   // between the cards: nothing to name
    }
    return QStyledItemDelegate::eventFilter(watched, event);
}

void VideoCardDelegate::lookUnder(const QPoint &at, bool inside)
{
    QModelIndex index = inside ? m_view->indexAt(at) : QModelIndex();
    if (index.isValid() && !cardRect(m_view->visualRect(index)).contains(at))
        index = QModelIndex();
    if (m_under == index)
        return;
    m_under = index;
    if (!index.isValid() && m_view->itemDelegate() == this)
        QToolTip::hideText();
    if (index.isValid() && !m_glow.contains(m_under))
        m_glow.insert(m_under, 0.0);
    if (!m_glowTick.isActive()) {
        m_glowClock.start();
        m_glowTick.start();
    }
}

void VideoCardDelegate::glowStep()
{
    const qreal ms = m_glowClock.restart();
    bool moving = false;
    for (auto it = m_glow.begin(); it != m_glow.end();) {
        const bool lit = it.key().isValid() && it.key() == m_under;
        it.value() = qBound(0.0, it.value() + (lit ? ms / 90 : -ms / 200), 1.0);
        if (it.key().isValid() && m_view)
            m_view->viewport()->update(m_view->visualRect(it.key()));
        if (!it.key().isValid() || (!lit && it.value() <= 0)) {
            it = m_glow.erase(it);
            continue;
        }
        moving = moving || !lit || it.value() < 1;
        ++it;
    }
    if (!moving)
        m_glowTick.stop();
}

QSize VideoCardDelegate::cardSize() const
{
    // The thumbnail at 16:9, then room for two lines of title and one more.
    const int text = int(78 * theme::zoom());
    return {m_width, m_width * 9 / 16 + text};
}

QSize VideoCardDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return cardSize();
}

QRectF VideoCardDelegate::dotsRect(const QRectF &item)
{
    const QRectF card = item.adjusted(8, 8, -8, -4);
    const qreal side = qRound(28 * theme::zoom());
    return QRectF(card.right() - side, card.top() + card.width() * 9 / 16 + 6, side, side);
}

QRectF VideoCardDelegate::undoRect(const QRectF &item)
{
    const QRectF card = item.adjusted(8, 8, -8, -4);
    const qreal w = qRound(84 * theme::zoom()), h = qRound(30 * theme::zoom());
    return QRectF(card.center().x() - w / 2, card.top() + card.width() * 9 / 32 + 10, w, h);
}

void VideoCardDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRectF card = QRectF(option.rect).adjusted(8, 8, -8, -4);
    if (index.data(kHiddenRole).toBool()) {
        // Put away: where its picture was, a line saying so and Undo, as
        // YouTube leaves it (Batin, 2026-11-20).
        const QRectF thumb(card.left(), card.top(), card.width(), card.width() * 9 / 16);
        QPainterPath box;
        box.addRoundedRect(thumb, 12, 12);
        painter->fillPath(box, theme::c().raised);
        QFont f = option.font;
        painter->setFont(f);
        painter->setPen(theme::c().muted);
        painter->drawText(QRectF(thumb.left() + 12, thumb.center().y() - 30, thumb.width() - 24, 28),
                          Qt::AlignCenter, QStringLiteral("You'll see less from this channel."));
        const QRectF undo = undoRect(option.rect);
        QPainterPath pill;
        pill.addRoundedRect(undo, undo.height() / 2, undo.height() / 2);
        const bool over = (option.state & QStyle::State_MouseOver) && option.widget &&
                          undo.contains(option.widget->mapFromGlobal(QCursor::pos()));
        // A button seen at once on the card's grey, lit under the mouse.
        painter->fillPath(pill, over ? theme::cardSelected().lighter(135) : theme::cardSelected());
        f.setWeight(QFont::DemiBold);
        painter->setFont(f);
        painter->setPen(theme::text());
        painter->drawText(undo, Qt::AlignCenter, QStringLiteral("Undo"));
        painter->restore();
        return;
    }
    const bool selected = option.state & QStyle::State_Selected;
    const qreal glow = m_view ? m_glow.value(QPersistentModelIndex(index), 0.0)
                              : (option.state & QStyle::State_MouseOver) ? 1.0 : 0.0;
    const bool playing = index.data(kPlayingRole).toBool();
    // What is playing stands on a card of its own too, so it is found at a
    // glance whatever the theme's accent (Black's is near white).
    if (selected || glow > 0 || playing) {
        QPainterPath bg;
        bg.addRoundedRect(card.adjusted(-6, -6, 6, 2), 14, 14);
        QColor light = selected || playing ? theme::cardSelected() : theme::cardHover();
        if (!selected && !playing)
            light.setAlphaF(light.alphaF() * glow);
        painter->fillPath(bg, light);
    }
    const QRectF thumb(card.left(), card.top(), card.width(), card.width() * 9 / 16);
    paintCover(*painter, thumb, m_coverFor ? m_coverFor(index) : QPixmap(), index.data(Qt::DisplayRole).toString(), 12);
    const QString length = index.data(kDurationRole).toString();
    // A stream on air now: red round its picture, its badge and its title
    // (Batın, 2026-11-08). What is playing keeps the accent.
    const QColor liveRed(0xE5, 0x2B, 0x2B);
    const bool live = !playing && length.compare(QLatin1String("LIVE"), Qt::CaseInsensitive) == 0;
    if (playing || live) {
        // Its middle half a pen inside the picture's edge, and its corners as
        // much tighter: with the picture's own 12 the picture showed outside
        // the ring there (Batin, 2026-12-24).
        const qreal pen = playing ? 3.5 : 3;
        QPainterPath ring;
        ring.addRoundedRect(thumb.adjusted(pen / 2, pen / 2, -pen / 2, -pen / 2), 12 - pen / 2, 12 - pen / 2);
        painter->setPen(QPen(playing ? theme::accent() : liveRed, pen));
        painter->drawPath(ring);
    }
    // Watched part way: a red line along the picture's foot, as on YouTube
    // (Batin, 2026-12-11: Liked videos with how far each was watched).
    if (const double watched = index.data(kProgressRole).toDouble(); watched > 0.002 && !live) {
        QPainterPath round;
        round.addRoundedRect(thumb, 12, 12);
        painter->save();
        painter->setClipPath(round);
        const QRectF track(thumb.left(), thumb.bottom() - 4, thumb.width(), 4);
        painter->fillRect(track, QColor(255, 255, 255, 90));
        painter->fillRect(QRectF(track.left(), track.top(), qMax(6.0, track.width() * qMin(1.0, watched)), track.height()), liveRed);
        painter->restore();
    }

    QFont small = option.font;
    small.setPointSizeF(small.pointSizeF() * 0.85);
    small.setWeight(QFont::DemiBold);
    if (!length.isEmpty() || playing) {
        const QString badgeText = playing ? QStringLiteral("Now playing") : length;
        const QFontMetricsF fm(small);
        const QRectF badge(thumb.right() - fm.horizontalAdvance(badgeText) - 16, thumb.bottom() - fm.height() - 10,
                           fm.horizontalAdvance(badgeText) + 10, fm.height() + 4);
        QPainterPath b;
        b.addRoundedRect(badge, 5, 5);
        painter->fillPath(b, playing ? theme::accent() : live ? liveRed : QColor(0, 0, 0, 200));
        painter->setFont(small);
        // On the accent: the theme's text for it, dark on violet or white.
        painter->setPen(playing ? theme::c().onAccent : Qt::white);
        painter->drawText(badge, Qt::AlignCenter, badgeText);
    }

    // A playlist's videos: which one it is, at the picture's top left.
    if (const int number = index.data(kNumberRole).toInt(); number > 0) {
        const QString text = QString::number(number);
        const QFontMetricsF fm(small);
        const QRectF badge(thumb.left() + 8, thumb.top() + 8, qMax(fm.horizontalAdvance(text) + 12, fm.height() + 6), fm.height() + 4);
        QPainterPath b;
        b.addRoundedRect(badge, 5, 5);
        painter->fillPath(b, QColor(0, 0, 0, 170));
        painter->setFont(small);
        painter->setPen(Qt::white);
        painter->drawText(badge, Qt::AlignCenter, text);
    }

    QFont title = option.font;
    title.setPointSizeF(title.pointSizeF() * 1.05);
    title.setWeight(QFont::DemiBold);
    const QFontMetricsF tm(title);
    // The channel's picture, a circle; its place kept while it loads so the
    // text does not jump when it comes.
    qreal indent = 0;
    if (avatarFor) {
        const qreal size = qRound(34 * theme::zoom());
        const QRectF circle(card.left() + 2, thumb.bottom() + 10, size, size);
        QPainterPath round;
        round.addEllipse(circle);
        const QPixmap face = avatarFor(index);
        if (face.isNull()) {
            painter->fillPath(round, theme::c().raised);
        } else {
            painter->save();
            painter->setClipPath(round);
            painter->setRenderHint(QPainter::SmoothPixmapTransform);
            painter->drawPixmap(circle, face, face.rect());
            painter->restore();
        }
        indent = size + 10;
    }
    const qreal dotsRoom = menuDots ? dotsRect(option.rect).width() + 2 : 0;
    const QRectF titleBox(card.left() + 2 + indent, thumb.bottom() + 8, card.width() - 4 - indent - dotsRoom, tm.lineSpacing() * 2);
    if (menuDots && (glow > 0 || selected)) {
        painter->setOpacity(selected ? 1.0 : glow);
        const QRectF dots = dotsRect(option.rect);
        const bool over = option.widget && dots.contains(option.widget->mapFromGlobal(QCursor::pos()));
        if (over) {
            QPainterPath round;
            round.addEllipse(dots);
            painter->fillPath(round, theme::cardSelected());
        }
        painter->setPen(Qt::NoPen);
        painter->setBrush(theme::text());
        const qreal r = 1.8 * theme::zoom();
        for (int i = -1; i <= 1; ++i)
            painter->drawEllipse(QPointF(dots.center().x(), dots.center().y() + i * 5 * theme::zoom()), r, r);
        painter->setBrush(Qt::NoBrush);
        painter->setOpacity(1.0);
    }
    painter->setFont(title);
    painter->setPen(playing ? theme::accentText() : live ? QColor(0xFF, 0x4D, 0x4D) : theme::text());
    // Two lines at most, the second cut with an ellipsis.
    QString text = index.data(Qt::DisplayRole).toString();
    const QString artist = index.data(kArtistRole).toString();
    if (!artist.isEmpty())
        text = artist + QStringLiteral(" - ") + text;
    int fit = 0;
    for (int i = text.size(); i > 0; --i)
        if (tm.horizontalAdvance(text.left(i)) <= titleBox.width()) { fit = i; break; }
    int cut = fit < text.size() ? int(text.left(fit).lastIndexOf(' ')) : fit;
    if (cut <= 0)
        cut = fit;
    painter->drawText(QRectF(titleBox.left(), titleBox.top(), titleBox.width(), tm.lineSpacing()),
                      Qt::AlignLeft | Qt::AlignVCenter, text.left(cut).trimmed());
    if (cut < text.size())
        painter->drawText(QRectF(titleBox.left(), titleBox.top() + tm.lineSpacing(), titleBox.width(), tm.lineSpacing()),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          tm.elidedText(text.mid(cut).trimmed(), Qt::ElideRight, titleBox.width()));

    painter->setFont(small);
    painter->setPen(theme::c().muted);
    // The channel, then when it was added, as YouTube's cards have them.
    QStringList parts;
    const QString byline = channelFor ? channelFor(index) : QString();
    if (!byline.isEmpty())
        parts << byline;
    if (index.data(kOfflineRole).toBool())
        parts << QStringLiteral("Downloaded");
    if (byline.isEmpty() && !index.data(kAddedRole).toString().isEmpty())
        parts << index.data(kAddedRole).toString();   // until the video's own date is known
    const QString under = QFontMetricsF(small).elidedText(parts.join(QStringLiteral("  ·  ")), Qt::ElideRight, titleBox.width());
    // Right under the title: one line of title leaves no gap (Batın, 2026-11-10).
    const qreal underTop = titleBox.top() + tm.lineSpacing() * (cut < text.size() ? 2 : 1) + 2;
    painter->drawText(QRectF(titleBox.left(), underTop, titleBox.width(), QFontMetricsF(small).lineSpacing()),
                      Qt::AlignLeft | Qt::AlignVCenter, under);
    painter->restore();
}

} // namespace tiles

namespace {

// Follows the mouse over a song list for SongDelegate::underlineArtists.
class ArtistHover : public QObject {
public:
    ArtistHover(QAbstractItemView *list, std::function<bool()> enabled)
        : QObject(list), m_list(list), m_enabled(std::move(enabled)) {}

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::MouseMove) {
            const QPointF at = static_cast<QMouseEvent *>(event)->position();
            const QModelIndex index = m_list->indexAt(at.toPoint());
            QString name;
            if (index.isValid() && (!m_enabled || m_enabled()))
                name = tiles::SongDelegate::artistAt(m_list->visualRect(index), m_list->font(),
                                                     index.data(tiles::kArtistRole).toString(), at);
            show(name.isEmpty() ? -1 : index.row(), name);
        } else if (event->type() == QEvent::Leave) {
            show(-1, QString());
        }
        return false;
    }

private:
    void show(int row, const QString &name)
    {
        if (row == m_list->property("hoverRow").toInt() && name == m_list->property("hoverArtist").toString())
            return;
        const int old = m_list->property("hoverRow").toInt();
        m_list->setProperty("hoverRow", row);
        m_list->setProperty("hoverArtist", name);
        if (name.isEmpty())
            m_list->viewport()->unsetCursor();
        else
            m_list->viewport()->setCursor(Qt::PointingHandCursor);
        for (int r : {old, row})
            if (r >= 0)
                m_list->viewport()->update(m_list->visualRect(m_list->model()->index(r, 0)));
    }

    QAbstractItemView *m_list;
    std::function<bool()> m_enabled;
};

} // namespace

void tiles::SongDelegate::underlineArtists(QAbstractItemView *list, std::function<bool()> enabled)
{
    list->setMouseTracking(true);
    list->setProperty("hoverRow", -1);
    list->viewport()->installEventFilter(new ArtistHover(list, std::move(enabled)));
}
