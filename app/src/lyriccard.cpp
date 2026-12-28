#include "lang.h"
#include "lyriccard.h"
#include "wheelguard.h"

#include "icons.h"
#include "settings.h"
#include "ghostdialog.h"
#include "theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QBuffer>
#include <QButtonGroup>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QShortcut>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cmath>

namespace lyriccard {

namespace {

constexpr int kWidth = 1080;
constexpr int kMargin = 96;

// Where `source` lands to fill `box` (a CSS cover), zoomed and moved:
// `pan` -1..1 of the room it has to move each way.
QRectF placed(const QRectF &box, const QSizeF &source, qreal zoom, const QPointF &pan)
{
    const qreal scale = qMax(box.width() / source.width(), box.height() / source.height()) * qMax<qreal>(1, zoom);
    const QSizeF drawn = source * scale;
    const QSizeF room = (drawn - box.size()) / 2;
    const QPointF centre = box.center() - QPointF(pan.x() * room.width(), pan.y() * room.height());
    return {centre.x() - drawn.width() / 2, centre.y() - drawn.height() / 2, drawn.width(), drawn.height()};
}

// One pass of a box blur along rows (or columns), radius `r`, with a
// running sum: three passes each way come close to a Gaussian.
void boxPass(QImage &img, int r, bool rows)
{
    const int w = img.width(), h = img.height();
    const int lines = rows ? h : w, length = rows ? w : h;
    QVector<quint32> line(length);
    for (int l = 0; l < lines; ++l) {
        auto at = [&](int i) -> quint32 & {
            return rows ? reinterpret_cast<quint32 *>(img.scanLine(l))[i]
                        : reinterpret_cast<quint32 *>(img.scanLine(i))[l];
        };
        for (int i = 0; i < length; ++i)
            line[i] = at(i);
        int sum[4] = {0, 0, 0, 0};
        auto add = [&](quint32 px, int sign) {
            sum[0] += sign * int(px >> 24);
            sum[1] += sign * int((px >> 16) & 255);
            sum[2] += sign * int((px >> 8) & 255);
            sum[3] += sign * int(px & 255);
        };
        const int span = 2 * r + 1;
        for (int i = -r; i <= r; ++i)
            add(line[qBound(0, i, length - 1)], 1);
        for (int i = 0; i < length; ++i) {
            at(i) = (quint32(sum[0] / span) << 24) | (quint32(sum[1] / span) << 16) | (quint32(sum[2] / span) << 8) |
                    quint32(sum[3] / span);
            add(line[qBound(0, i + r + 1, length - 1)], 1);
            add(line[qBound(0, i - r, length - 1)], -1);
        }
    }
}

// A real blur (the first one only shrank and grew the picture, which
// looked like big pixels, Batin 2026-12-05). Worked on a smaller copy so it
// stays quick, then smoothed back up: nothing sharp is left to show the
// steps. `amount` 0..100; 0 leaves it sharp.
QImage blurred(const QImage &source, int amount)
{
    if (amount <= 0 || source.isNull())
        return source;
    const int work = qMin(source.width(), 480);
    QImage img = source.scaledToWidth(work, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int radius = qMax(1, int(work * 0.045 * amount / 100.0));
    for (int pass = 0; pass < 3; ++pass) {
        boxPass(img, radius, true);
        boxPass(img, radius, false);
    }
    return work == source.width() ? img : img.scaledToWidth(source.width(), Qt::SmoothTransformation);
}

// The picture as it is drawn, made no larger than it will be shown first,
// so a preview's blur is quick.
void drawPicture(QPainter &p, const QRectF &box, const QImage &source, qreal zoom, const QPointF &pan, int blur,
                 qreal deviceScale)
{
    if (source.isNull())
        return;
    const QRectF where = placed(box, source.size(), zoom, pan);
    QImage image = source;
    const int needed = qMax(16, int(where.width() * deviceScale));
    if (image.width() > needed)
        image = image.scaledToWidth(needed, Qt::SmoothTransformation);
    p.drawImage(where, blurred(image, blur));
}

qreal luminance(const QColor &c)
{
    return 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF();
}

QPixmap roundPicture(const QPixmap &source, int side)
{
    QPixmap out(side, side);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath circle;
    circle.addEllipse(QRectF(0, 0, side, side));
    p.setClipPath(circle);
    const QRectF where = placed(QRectF(0, 0, side, side), source.size(), 1, {});
    p.drawPixmap(where, source, QRectF(source.rect()));
    return out;
}

} // namespace

QColor coverColour(const QPixmap &cover)
{
    if (cover.isNull())
        return QColor(70, 52, 140);
    // The most colourful of the cover's 16x16 colours, weighed by how much
    // light it has: an average of a cover is mostly brown.
    const QImage small = cover.toImage().scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QColor best = small.pixelColor(8, 8);
    qreal bestScore = -1;
    for (int y = 0; y < small.height(); ++y)
        for (int x = 0; x < small.width(); ++x) {
            const QColor c = small.pixelColor(x, y);
            const qreal score = c.hsvSaturationF() * (0.35 + c.valueF());
            if (score > bestScore) {
                bestScore = score;
                best = c;
            }
        }
    return QColor::fromHsv(best.hsvHue(), qBound(60, best.hsvSaturation(), 200), qBound(80, best.value(), 170));
}

QSize sizeOf(const Spec &spec)
{
    switch (spec.shape) {
    case Shape::Story: return {kWidth, 1920};
    case Shape::Square: return {kWidth, 1080};
    case Shape::Portrait: return {kWidth, 1350};
    case Shape::Landscape: break;
    }
    return {kWidth, 608};
}

QImage render(const Spec &spec, qreal scale)
{
    const QSize full = sizeOf(spec);
    const int height = full.height();
    QImage image((QSizeF(full) * scale).toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(spec.ground == Ground::Transparent ? Qt::transparent : Qt::black);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.scale(scale, scale);
    const QRectF all(0, 0, kWidth, height);

    // The ground, and whether the words on it are light.
    bool light = true;
    switch (spec.ground) {
    case Ground::CoverColour:
    case Ground::Colour: {
        const QColor base = spec.ground == Ground::Colour && spec.colour.isValid() ? spec.colour : coverColour(spec.cover);
        QLinearGradient ground(all.topLeft(), all.bottomLeft());
        ground.setColorAt(0, base.lighter(112));
        ground.setColorAt(1, base.darker(135));
        p.fillRect(all, ground);
        light = luminance(base) < 0.6;
        break;
    }
    case Ground::BlurredCover:
    case Ground::Picture: {
        if (spec.ground == Ground::BlurredCover)
            drawPicture(p, all, spec.cover.toImage(), 1, {}, qMax(spec.blur, 1), scale);
        else
            drawPicture(p, all, spec.picture, spec.zoom, spec.pan, spec.blur, scale);
        // -100 (all white) .. 0 .. 100 (all black) over it (Batin, 2026-12-05:
        // from white to black, not only darker).
        const int shade = qBound(-100, spec.dim, 100);
        p.fillRect(all, shade >= 0 ? QColor(0, 0, 0, shade * 255 / 100) : QColor(255, 255, 255, -shade * 255 / 100));
        light = shade > -35;
        break;
    }
    case Ground::Transparent:
        break;   // nothing: pasted over a chat or a picture, only the words show
    }
    if (spec.ink == Ink::Light)
        light = true;   // (and Automatic on a transparent ground stays white, for dark chats)
    else if (spec.ink == Ink::Dark)
        light = false;
    const QColor ink = light ? QColor(255, 255, 255) : QColor(18, 18, 18);
    QColor soft = ink;
    soft.setAlphaF(light ? 0.74 : 0.68);

    // Measure first: the song's row, the lines, the foot; then place the
    // block in the middle of what the foot leaves.
    // Everything but the lines is sized to the shape: a 16:9 card kept a
    // story's margins and rows, and its lines had no room to grow (Batin,
    // 2026-12-05).
    const qreal k = qBound(0.5, height / 1350.0, 1.0);
    const qreal margin = kMargin * k;
    const qreal textWidth = kWidth - 2 * margin;
    const qreal coverSide = 132 * k;
    QFont titleFont(QStringLiteral("Segoe UI"));
    titleFont.setPixelSize(int(40 * k));
    titleFont.setWeight(QFont::Bold);
    QFont artistFont(QStringLiteral("Segoe UI"));
    artistFont.setPixelSize(int(32 * k));
    QFont footFont(QStringLiteral("Segoe UI"));
    footFont.setPixelSize(int(30 * k));
    footFont.setWeight(QFont::DemiBold);
    const bool user = !spec.userName.isEmpty() || !spec.userPicture.isNull();
    const qreal songRow = spec.songOnCard ? coverSide + 64 * k : 0;
    const qreal footRow = spec.mark || user ? (60 + 56) * k : 0;
    const qreal room = height - 2 * margin - songRow - footRow;

    const QString words = spec.lines.trimmed();
    const int flags = int(spec.align) | Qt::AlignTop | Qt::TextWordWrap;
    QFont lineFont = spec.font;
    int size = qBound(24, spec.size, 140);
    QRectF used;
    for (;; size -= 2) {
        lineFont.setPixelSize(size);
        used = QFontMetricsF(lineFont).boundingRect(QRectF(0, 0, textWidth, 100000), flags, words);
        if (used.height() <= room || size <= 24)
            break;
    }
    const qreal block = songRow + used.height();
    qreal y = qMax<qreal>(margin, (height - footRow - block) / 2 - (spec.shape == Shape::Story ? 40 : 0));

    if (spec.songOnCard) {
        // The song's row follows the lines' alignment.
        const qreal titleWidth = qMax(QFontMetricsF(titleFont).horizontalAdvance(spec.title),
                                      QFontMetricsF(artistFont).horizontalAdvance(spec.artist));
        const qreal rowWidth = qMin(textWidth, coverSide + 32 * k + titleWidth);
        const qreal left = spec.align & Qt::AlignHCenter ? (kWidth - rowWidth) / 2
                         : spec.align & Qt::AlignRight   ? kWidth - margin - rowWidth
                                                         : margin;
        const QRectF coverBox(left, y, coverSide, coverSide);
        QPainterPath round;
        round.addRoundedRect(coverBox, 14 * k, 14 * k);
        p.save();
        p.setClipPath(round);
        if (spec.cover.isNull())
            p.fillRect(coverBox, QColor(255, 255, 255, 40));
        else
            drawPicture(p, coverBox, spec.cover.toImage(), 1, {}, 0, scale);
        p.restore();
        const qreal textLeft = coverBox.right() + 32 * k;
        const qreal textRight = qMin<qreal>(kWidth - margin, left + rowWidth);
        const QRectF titleBox(textLeft, y + 22 * k, textRight - textLeft, 52 * k);
        p.setFont(titleFont);
        p.setPen(ink);
        p.drawText(titleBox, Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetricsF(titleFont).elidedText(spec.title, Qt::ElideRight, titleBox.width()));
        p.setFont(artistFont);
        p.setPen(soft);
        const QRectF artistBox(textLeft, titleBox.bottom() + 4 * k, titleBox.width(), 44 * k);
        p.drawText(artistBox, Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetricsF(artistFont).elidedText(spec.artist, Qt::ElideRight, artistBox.width()));
        y += songRow;
    }

    p.setFont(lineFont);
    p.setPen(ink);
    p.drawText(QRectF(margin, y, textWidth, used.height() + 4), flags, words);

    // The foot: the mark, and who shared it. Alone, the mark follows the
    // lines' alignment; with a name it is on the left and the name right.
    const qreal footSide = 46 * k;
    const qreal footTop = height - margin - footSide;
    QColor shadow = ink;
    shadow.setAlphaF(0.25);
    if (spec.mark) {
        const QString name = QStringLiteral("Ghost Engine");
        const qreal nameWidth = QFontMetricsF(footFont).horizontalAdvance(name);
        const qreal total = footSide + 14 * k + nameWidth;
        const qreal left = user ? margin
                         : spec.align & Qt::AlignHCenter ? (kWidth - total) / 2
                         : spec.align & Qt::AlignRight   ? kWidth - margin - total
                                                         : margin;
        icons::paintGhost(p, QRectF(left, footTop, footSide, footSide), soft, shadow);
        p.setFont(footFont);
        p.setPen(soft);
        p.drawText(QRectF(left + footSide + 14 * k, footTop, nameWidth + 4, footSide), Qt::AlignLeft | Qt::AlignVCenter, name);
    }
    if (user) {
        const qreal nameWidth = spec.userName.isEmpty() ? 0
            : qMin<qreal>(QFontMetricsF(footFont).horizontalAdvance(spec.userName), textWidth / 2);
        const bool picture = !spec.userPicture.isNull();
        const qreal total = nameWidth + (picture ? footSide + (nameWidth > 0 ? 14 * k : 0) : 0);
        const qreal left = spec.mark ? kWidth - margin - total
                         : spec.align & Qt::AlignHCenter ? (kWidth - total) / 2
                         : spec.align & Qt::AlignRight   ? kWidth - margin - total
                                                         : margin;
        if (picture)
            p.drawPixmap(QRectF(left, footTop, footSide, footSide), roundPicture(spec.userPicture, 138), QRectF(0, 0, 138, 138));
        if (nameWidth > 0) {
            p.setFont(footFont);
            p.setPen(soft);
            p.drawText(QRectF(left + (picture ? footSide + 14 * k : 0), footTop, nameWidth + 4, footSide),
                       Qt::AlignLeft | Qt::AlignVCenter,
                       QFontMetricsF(footFont).elidedText(spec.userName, Qt::ElideRight, nameWidth + 2));
        }
    }
    p.end();
    return image;
}

} // namespace lyriccard

using namespace lyriccard;

// The picture as it will be, drawn at the size it is shown (quick enough to
// follow a slider). A picture of one's own is moved by dragging it and
// zoomed with the wheel.
class LyricCardDialog::Preview : public QWidget {
public:
    std::function<void(const QPointF &moved)> onDrag;   // as fractions of the shown picture
    std::function<void(int steps)> onWheel;
    QImage image;
    QSize full{1080, 1920};
    bool movable = false;

    QSize sizeHint() const override { return {338, 600}; }
    // The scale of 1080 wide that fills the room shown, on this screen.
    qreal renderScale() const
    {
        const QSizeF fit = QSizeF(full).scaled(QSizeF(size()), Qt::KeepAspectRatio);
        return qBound(0.1, fit.width() * devicePixelRatioF() / full.width(), 1.0);
    }
    QRectF shownRect() const
    {
        const QSizeF fit = QSizeF(full).scaled(QSizeF(size()), Qt::KeepAspectRatio);
        return {(width() - fit.width()) / 2, (height() - fit.height()) / 2, fit.width(), fit.height()};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (image.isNull())
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF box = shownRect();
        QPainterPath round;
        round.addRoundedRect(box, 14, 14);
        p.setClipPath(round);
        if (image.hasAlphaChannel()) {
            // A transparent card shows on the usual checks.
            const int cell = 10;
            for (int y = int(box.top()); y < box.bottom(); y += cell)
                for (int x = int(box.left()); x < box.right(); x += cell)
                    p.fillRect(QRect(x, y, cell, cell),
                               ((x - int(box.left())) / cell + (y - int(box.top())) / cell) % 2 ? QColor(70, 70, 74)
                                                                                               : QColor(52, 52, 56));
        }
        p.drawImage(box, image);
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        m_last = event->position();
        if (movable)
            setCursor(Qt::ClosedHandCursor);
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!movable) {
            unsetCursor();
            return;
        }
        if (!(event->buttons() & Qt::LeftButton)) {
            setCursor(Qt::OpenHandCursor);
            return;
        }
        const QRectF box = shownRect();
        const QPointF moved = event->position() - m_last;
        m_last = event->position();
        if (onDrag && box.width() > 0)
            onDrag(QPointF(moved.x() / box.width(), moved.y() / box.height()));
    }
    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (movable)
            setCursor(Qt::OpenHandCursor);
    }
    void wheelEvent(QWheelEvent *event) override
    {
        if (!movable || !onWheel) {
            QWidget::wheelEvent(event);
            return;
        }
        onWheel(event->angleDelta().y() > 0 ? 1 : -1);
    }

private:
    QPointF m_last;
};

namespace {

QLabel *rowLabel(const QString &text)
{
    auto *l = new QLabel(text);
    l->setObjectName("cardLabel");
    return l;
}

// A small pill that stays pressed (Left / Centre / Right, Bold, Italic).
QPushButton *pill(const QString &text)
{
    auto *b = new QPushButton(text);
    b->setObjectName("chip");
    b->setCheckable(true);
    b->setCursor(Qt::PointingHandCursor);
    b->setFixedHeight(30);
    return b;
}

QSlider *slider(int from, int to, int value)
{
    auto *s = new QSlider(Qt::Horizontal);
    s->setRange(from, to);
    s->setValue(value);
    return s;
}

// A setting's name with its switch at the right, as on the Settings page.
QWidget *switchRow(const QString &text, ToggleSwitch *toggle)
{
    auto *row = new QWidget;
    auto *box = new QHBoxLayout(row);
    box->setContentsMargins(0, 2, 0, 2);
    auto *label = new QLabel(text);
    label->setObjectName("cardText");
    box->addWidget(label, 1);
    box->addWidget(toggle);
    return row;
}

} // namespace

LyricCardDialog::LyricCardDialog(const QString &lines, const QString &title, const QString &artist,
                                 const QPixmap &cover, const Who &who, QWidget *host)
    : QWidget(host), m_who(who)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFocusPolicy(Qt::StrongFocus);
    m_spec.lines = lines;
    m_spec.title = title;
    m_spec.artist = artist;
    m_spec.cover = cover;
    // The last look chosen, kept (not a picture of one's own).
    const QSettings settings;
    m_spec.ground = Ground(qBound(0, settings.value("lyriccard/ground", 0).toInt(), 4));
    if (m_spec.ground == Ground::Picture)
        m_spec.ground = Ground::CoverColour;
    m_spec.colour = QColor(settings.value("lyriccard/colour", QStringLiteral("#3a2a6e")).toString());
    m_spec.font = QFont(settings.value("lyriccard/font", QStringLiteral("Segoe UI")).toString());
    m_spec.font.setWeight(settings.value("lyriccard/bold", true).toBool() ? QFont::Bold : QFont::Normal);
    m_spec.font.setItalic(settings.value("lyriccard/italic", false).toBool());
    m_spec.size = settings.value("lyriccard/size", 72).toInt();
    const int align = settings.value("lyriccard/align", 0).toInt();
    m_spec.ink = Ink(qBound(0, settings.value("lyriccard/ink", 0).toInt(), 2));
    m_spec.shape = Shape(qBound(0, settings.value("lyriccard/shape", 0).toInt(), 3));
    m_spec.songOnCard = settings.value("lyriccard/song", true).toBool();
    m_spec.mark = settings.value("lyriccard/mark", true).toBool();
    m_spec.blur = settings.value("lyriccard/blur", 60).toInt();
    m_spec.dim = settings.value("lyriccard/dim", 30).toInt();

    // The panel over the dimmed app.
    m_panel = new QWidget(this);
    m_panel->setObjectName("cardPanel");
    m_panel->setAttribute(Qt::WA_StyledBackground);
    theme::style(m_panel, QStringLiteral(
        "#cardPanel { background: @card; border-radius: 18px; }"
        "QLabel#cardTitle { color: @text; font-size: 15pt; font-weight: 700; }"
        "QLabel#cardLabel { color: @muted; }"
        "QLabel#cardText { color: @text; }"
        "QLabel#cardNote { color: @muted; }"
        "QPlainTextEdit, QComboBox, QSpinBox { background: @raised; border: 1px solid @line; border-radius: 10px;"
        "  padding: 6px 10px; color: @text; }"
        "QPlainTextEdit:focus, QComboBox:focus, QSpinBox:focus { border: 1px solid @accent; }"
        "QComboBox::drop-down { border: none; width: 26px; }"
        "QPushButton#cardButton { background: @raised; border: none; border-radius: 20px; padding: 0 22px;"
        "  min-height: 40px; max-height: 40px; color: @text; font-weight: 600; }"
        "QPushButton#cardButton:hover { background: @pressed; }"
        "QPushButton#cardClose { background: transparent; border: none; border-radius: 13px; color: @muted;"
        "  font-size: 10pt; padding: 0; min-width: 26px; max-width: 26px; min-height: 26px; max-height: 26px; }"
        "QPushButton#cardClose:hover { background: @raised; color: @text; }"
        "QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }"));

    m_preview = new Preview;
    m_preview->setMinimumSize(280, 420);

    m_lines = new QPlainTextEdit(lines);
    m_lines->setPlaceholderText(T("The lines to share"));
    m_lines->setFixedHeight(118);

    m_ground = new QComboBox;
    m_ground->addItems({T("The cover's colour"), T("The cover, blurred"),
                        T("A colour..."), T("A picture..."), T("Transparent")});
    m_ground->setCurrentIndex(int(m_spec.ground));
    m_lastGround = int(m_spec.ground);

    // A picture of one's own: chosen from a file or pasted (most are only
    // ever copied from a page, never saved), then moved and zoomed in the
    // preview.
    auto *choose = new QPushButton(T("Choose..."));
    auto *paste = new QPushButton(T("Paste  (Ctrl+V)"));
    for (QPushButton *b : {choose, paste}) {
        b->setObjectName("chip");
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(30);
    }
    auto *hint = new QLabel(T("Drag the picture to move it, scroll to zoom."));
    hint->setObjectName("cardLabel");
    m_pictureRow = new QWidget;
    auto *pictureBox = new QHBoxLayout(m_pictureRow);
    pictureBox->setContentsMargins(0, 0, 0, 0);
    pictureBox->addWidget(choose);
    pictureBox->addWidget(paste);
    pictureBox->addWidget(hint, 1);

    m_blur = slider(0, 100, m_spec.blur);
    m_dim = slider(-100, 100, m_spec.dim);
    m_blurRow = new QWidget;
    auto *blurBox = new QGridLayout(m_blurRow);
    blurBox->setContentsMargins(0, 0, 0, 0);
    blurBox->setHorizontalSpacing(10);
    blurBox->addWidget(rowLabel(T("Blur")), 0, 0);
    blurBox->addWidget(m_blur, 0, 1);
    blurBox->addWidget(rowLabel(T("Light / dark")), 1, 0);
    blurBox->addWidget(m_dim, 1, 1);

    // Fonts that scale: the old bitmap ones (Fixedsys, Courier) drew a few
    // dots at the card's size. Each name in its own face, in a list no wider
    // than the box.
    m_font = new QComboBox;
    m_font->setMaxVisibleItems(14);
    m_font->view()->setTextElideMode(Qt::ElideRight);
    const QString current = m_spec.font.family();
    // The app's own font first, to find the way back to it (Batin, 2026-12-05).
    m_font->addItem(T("Default (Segoe UI)"), QStringLiteral("Segoe UI"));
    {
        QFont face(QStringLiteral("Segoe UI"));
        face.setPointSizeF(10.5);
        face.setBold(true);
        m_font->setItemData(0, face, Qt::FontRole);
        m_font->setItemData(0, QSize(240, 28), Qt::SizeHintRole);
    }
    m_font->insertSeparator(1);
    for (const QString &family : QFontDatabase::families()) {
        if (!QFontDatabase::isSmoothlyScalable(family) || QFontDatabase::isPrivateFamily(family) ||
            family.startsWith('@'))
            continue;
        m_font->addItem(family, family);
        const int at = m_font->count() - 1;
        QFont face(family);
        face.setPointSizeF(10.5);
        m_font->setItemData(at, face, Qt::FontRole);
        m_font->setItemData(at, QSize(240, 28), Qt::SizeHintRole);
    }
    // A font kept from before that is no longer listed (a bitmap one) falls
    // back to Segoe UI, not to whichever font comes first.
    int fontAt = m_font->findData(current);
    if (fontAt < 0)
        fontAt = m_font->findData(QStringLiteral("Segoe UI"));
    m_font->setCurrentIndex(qMax(0, fontAt));
    m_bold = pill(T("Bold"));
    m_bold->setChecked(m_spec.font.weight() >= QFont::DemiBold);
    m_italic = pill(T("Italic"));
    m_italic->setChecked(m_spec.font.italic());
    m_size = slider(36, 130, m_spec.size);

    auto *left = pill(T("Left"));
    auto *centre = pill(T("Centre"));
    auto *right = pill(T("Right"));
    m_align = new QButtonGroup(this);
    m_align->addButton(left, 0);
    m_align->addButton(centre, 1);
    m_align->addButton(right, 2);
    m_align->button(qBound(0, align, 2))->setChecked(true);

    m_ink = new QComboBox;
    m_ink->addItems({T("Automatic"), T("White"), T("Black")});
    m_ink->setCurrentIndex(int(m_spec.ink));

    m_shape = new QComboBox;
    m_shape->addItems({T("Story  9:16"), T("Square  1:1"), T("Post  4:5"),
                       T("Wide  16:9")});
    m_shape->setCurrentIndex(int(m_spec.shape));
    m_songOnCard = new ToggleSwitch;
    m_songOnCard->setChecked(m_spec.songOnCard);
    m_mark = new ToggleSwitch;
    m_mark->setChecked(m_spec.mark);
    m_showName = new ToggleSwitch;
    m_showName->setChecked(settings.value("lyriccard/name", false).toBool());
    m_showPicture = new ToggleSwitch;
    m_showPicture->setChecked(settings.value("lyriccard/picture", false).toBool());
    const QString shownName = who.handle.isEmpty() ? who.name : QStringLiteral("@") + who.handle;

    auto *form = new QGridLayout;
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(10);
    form->setColumnStretch(1, 1);
    int row = 0;
    auto add = [&](const QString &name, QWidget *w) {
        if (!name.isEmpty())
            form->addWidget(rowLabel(name), row, 0,
                            (w == m_lines ? Qt::AlignTop : Qt::AlignVCenter) | Qt::AlignLeft);
        form->addWidget(w, row++, 1);
    };
    auto addRow = [&](const QString &name, QList<QWidget *> widgets) {
        auto *holder = new QWidget;
        auto *box = new QHBoxLayout(holder);
        box->setContentsMargins(0, 0, 0, 0);
        box->setSpacing(8);
        for (QWidget *w : widgets)
            box->addWidget(w);
        box->addStretch();
        add(name, holder);
    };
    add(T("Lines"), m_lines);
    add(T("Background"), m_ground);
    add(QString(), m_pictureRow);
    add(QString(), m_blurRow);
    add(T("Font"), m_font);
    addRow(T("Style"), {m_bold, m_italic});
    add(T("Size"), m_size);
    addRow(T("Align"), {left, centre, right});
    add(T("Text colour"), m_ink);
    add(T("Shape"), m_shape);
    add(QString(), switchRow(T("Show the song (cover, title, artist)"), m_songOnCard));
    add(QString(), switchRow(T("Ghost Engine at the bottom"), m_mark));
    auto *nameRow = switchRow(T("Your name") + (shownName.isEmpty() ? QString() : QStringLiteral("  (") + shownName + ')'),
                              m_showName);
    nameRow->setEnabled(!shownName.isEmpty());
    add(QString(), nameRow);
    auto *pictureToggleRow = switchRow(T("Your profile picture"), m_showPicture);
    pictureToggleRow->setEnabled(!who.picture.isNull());
    add(QString(), pictureToggleRow);

    auto *formHolder = new QWidget;
    auto *formBox = new QVBoxLayout(formHolder);
    formBox->setContentsMargins(0, 0, 10, 0);
    formBox->addLayout(form);
    formBox->addStretch();
    auto *scroll = new QScrollArea;
    scroll->setWidget(formHolder);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);

    auto *heading = new QLabel(T("Share lyrics as a picture"));
    heading->setObjectName("cardTitle");
    auto *closeX = new QPushButton(QString(QChar(0x2715)));
    closeX->setObjectName("cardClose");
    closeX->setFixedSize(26, 26);   // its frame was bigger than the cross needs (Batin, 2026-12-06)
    closeX->setCursor(Qt::PointingHandCursor);
    auto *top = new QHBoxLayout;
    top->addWidget(heading, 1);
    top->addWidget(closeX);

    m_note = new QLabel;
    m_note->setObjectName("cardNote");
    m_note->setWordWrap(true);
    auto *copy = new QPushButton(T("Copy picture"));
    copy->setObjectName("primary");
    copy->setCursor(Qt::PointingHandCursor);
    auto *saveButton = new QPushButton(T("Save as..."));
    auto *close = new QPushButton(T("Close"));
    for (QPushButton *b : {saveButton, close}) {
        b->setObjectName("cardButton");
        b->setCursor(Qt::PointingHandCursor);
    }
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(10);
    buttons->addWidget(m_note, 1);
    buttons->addWidget(close);
    buttons->addWidget(saveButton);
    buttons->addWidget(copy);

    auto *controls = new QVBoxLayout;
    controls->setSpacing(14);
    controls->addWidget(scroll, 1);
    controls->addLayout(buttons);
    auto *body = new QHBoxLayout;
    body->setSpacing(26);
    body->addWidget(m_preview, 4);
    body->addLayout(controls, 6);
    auto *panelBox = new QVBoxLayout(m_panel);
    panelBox->setContentsMargins(24, 18, 24, 22);
    panelBox->setSpacing(14);
    panelBox->addLayout(top);
    panelBox->addLayout(body, 1);

    // Typing redraws once it pauses; everything else at once (the preview
    // is drawn at its own size, so a slider follows smoothly).
    auto *soon = new QTimer(this);
    soon->setSingleShot(true);
    soon->setInterval(60);
    connect(soon, &QTimer::timeout, this, &LyricCardDialog::refresh);
    connect(m_lines, &QPlainTextEdit::textChanged, soon, qOverload<>(&QTimer::start));
    for (QSlider *s : {m_size, m_blur, m_dim})
        connect(s, &QSlider::valueChanged, this, &LyricCardDialog::refresh);
    for (QAbstractButton *b : std::initializer_list<QAbstractButton *>{m_bold, m_italic, m_songOnCard, m_mark,
                                                                        m_showName, m_showPicture})
        connect(b, &QAbstractButton::toggled, this, &LyricCardDialog::refresh);
    connect(m_font, &QComboBox::currentIndexChanged, this, &LyricCardDialog::refresh);
    connect(m_ink, &QComboBox::currentIndexChanged, this, &LyricCardDialog::refresh);
    connect(m_shape, &QComboBox::currentIndexChanged, this, &LyricCardDialog::refresh);
    connect(m_align, &QButtonGroup::idClicked, this, &LyricCardDialog::refresh);
    connect(m_ground, &QComboBox::activated, this, [this](int index) {
        if (index == int(Ground::Colour)) {
            const QColor picked = ghost::getColor(m_spec.colour, this, T("Background colour"));
            if (!picked.isValid()) {
                const QSignalBlocker quiet(m_ground);
                m_ground->setCurrentIndex(m_lastGround);
                return;
            }
            m_spec.colour = picked;
        } else if (index == int(Ground::Picture) && m_spec.picture.isNull()) {
            // Nothing yet: from the clipboard if a picture is there, else a file.
            const QImage pasted = QApplication::clipboard()->image();
            if (pasted.isNull() || !usePicture(pasted)) {
                const QString file = QFileDialog::getOpenFileName(this, T("Choose a background"),
                    QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                    T("Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
                if (file.isEmpty() || !usePicture(QImage(file))) {
                    const QSignalBlocker quiet(m_ground);
                    m_ground->setCurrentIndex(m_lastGround);
                    return;
                }
            }
        }
        if (index == int(Ground::BlurredCover) && m_blur->value() == 0)
            m_blur->setValue(60);
        m_lastGround = index;
        refresh();
    });
    connect(choose, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(this, T("Choose a background"),
            QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
            T("Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
        if (!file.isEmpty())
            usePicture(QImage(file));
    });
    connect(paste, &QPushButton::clicked, this, [this] {
        if (!usePicture(QApplication::clipboard()->image()))
            m_note->setText(T("No picture on the clipboard: copy one (right-click > Copy image) first."));
    });
    m_preview->onDrag = [this](const QPointF &moved) {
        // The picture follows the pointer one to one: the distance dragged
        // on the card over the room the picture has to move that way.
        if (m_spec.picture.isNull())
            return;
        const QSizeF card = sizeOf(m_spec);
        const QSizeF source = m_spec.picture.size();
        const qreal scale = qMax(card.width() / source.width(), card.height() / source.height()) * qMax<qreal>(1, m_spec.zoom);
        const QSizeF room = (source * scale - card) / 2;
        const auto step = [](qreal pixels, qreal space) { return space > 0.5 ? pixels / space : 0.0; };
        m_spec.pan = QPointF(qBound(-1.0, m_spec.pan.x() - step(moved.x() * card.width(), room.width()), 1.0),
                             qBound(-1.0, m_spec.pan.y() - step(moved.y() * card.height(), room.height()), 1.0));
        refresh();
    };
    m_preview->onWheel = [this](int steps) {
        m_spec.zoom = qBound(1.0, m_spec.zoom * (steps > 0 ? 1.06 : 1 / 1.06), 4.0);
        refresh();
    };
    connect(copy, &QPushButton::clicked, this, &LyricCardDialog::copyPicture);
    connect(saveButton, &QPushButton::clicked, this, &LyricCardDialog::savePicture);
    connect(close, &QPushButton::clicked, this, &QWidget::close);
    connect(closeX, &QPushButton::clicked, this, &QWidget::close);

    // Escape and Ctrl+V wherever the focus is in it (a combo box kept
    // Escape to itself); the lines box keeps Ctrl+V for its own text.
    // Escape is the app's too (leaving full screen): taken before its
    // shortcut sees it, while this is open (see eventFilter).
    qApp->installEventFilter(this);
    auto *pasteKey = new QShortcut(QKeySequence::Paste, this, this, [this] {
        if (!usePicture(QApplication::clipboard()->image()))
            m_note->setText(T("No picture on the clipboard."));
    });
    pasteKey->setContext(Qt::WidgetWithChildrenShortcut);

    // The wheel over the form scrolls it, not the slider or list under the pointer.
    WheelGuard::protect(formHolder);

    host->installEventFilter(this);
    fitToHost();
    raise();
    show();
    setFocus();
    QTimer::singleShot(0, this, &LyricCardDialog::refresh);
}

void LyricCardDialog::fitToHost()
{
    QWidget *host = parentWidget();
    setGeometry(host->rect());
    const QSize room = host->size() - QSize(64, 64);
    const QSize panel(qMin(1060, room.width()), qMin(760, room.height()));
    m_panel->setGeometry((width() - panel.width()) / 2, (height() - panel.height()) / 2, panel.width(), panel.height());
}

bool LyricCardDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize)
        fitToHost();
    if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape &&
        isVisible() && (QApplication::focusWidget() == this || isAncestorOf(QApplication::focusWidget()))) {
        close();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void LyricCardDialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0, 0, 0, 150));
}

void LyricCardDialog::mousePressEvent(QMouseEvent *event)
{
    // A click beside the panel does nothing: a stray one should not lose
    // the work. Close and Escape shut it.
    event->accept();
}

void LyricCardDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        close();
        return;
    }
    if (event->matches(QKeySequence::Paste) && !m_lines->hasFocus()) {
        if (!usePicture(QApplication::clipboard()->image()))
            m_note->setText(T("No picture on the clipboard."));
        return;
    }
    QWidget::keyPressEvent(event);
}

bool LyricCardDialog::usePicture(const QImage &picture)
{
    if (picture.isNull())
        return false;
    m_spec.picture = picture.width() > 2400 ? picture.scaledToWidth(2400, Qt::SmoothTransformation) : picture;
    m_spec.pan = {};
    m_spec.zoom = 1;
    {
        const QSignalBlocker quiet(m_ground);
        m_ground->setCurrentIndex(int(Ground::Picture));
    }
    m_lastGround = int(Ground::Picture);
    if (m_blur->value() >= 60) {
        const QSignalBlocker quiet(m_blur);
        m_blur->setValue(0);   // a picture of one's own starts sharp
    }
    refresh();
    return true;
}

void LyricCardDialog::readControls()
{
    m_spec.lines = m_lines->toPlainText();
    m_spec.ground = Ground(m_ground->currentIndex());
    m_spec.font = QFont(m_font->currentData().toString());
    m_spec.font.setWeight(m_bold->isChecked() ? QFont::Bold : QFont::Normal);
    m_spec.font.setItalic(m_italic->isChecked());
    m_spec.size = m_size->value();
    const int align = m_align->checkedId();
    m_spec.align = align == 1 ? Qt::AlignHCenter : align == 2 ? Qt::AlignRight : Qt::AlignLeft;
    m_spec.ink = Ink(m_ink->currentIndex());
    m_spec.shape = Shape(m_shape->currentIndex());
    m_spec.songOnCard = m_songOnCard->isChecked();
    m_spec.mark = m_mark->isChecked();
    m_spec.blur = m_blur->value();
    m_spec.dim = m_dim->value();
    const QString shownName = m_who.handle.isEmpty() ? m_who.name : QStringLiteral("@") + m_who.handle;
    m_spec.userName = m_showName->isChecked() ? shownName : QString();
    m_spec.userPicture = m_showPicture->isChecked() ? m_who.picture : QPixmap();
}

void LyricCardDialog::refresh()
{
    readControls();
    showPictureControls();
    m_preview->full = sizeOf(m_spec);
    m_preview->movable = m_spec.ground == Ground::Picture;
    m_preview->image = lyriccard::render(m_spec, m_preview->renderScale());
    m_preview->update();
    m_note->clear();
    save();   // the look is kept even when closed without copying
}

void LyricCardDialog::showPictureControls()
{
    m_pictureRow->setVisible(m_spec.ground == Ground::Picture);
    m_blurRow->setVisible(m_spec.ground == Ground::Picture || m_spec.ground == Ground::BlurredCover);
}

void LyricCardDialog::save()
{
    QSettings settings;
    if (m_spec.ground != Ground::Picture)
        settings.setValue("lyriccard/ground", int(m_spec.ground));
    settings.setValue("lyriccard/colour", m_spec.colour.name());
    settings.setValue("lyriccard/font", m_font->currentData().toString());
    settings.setValue("lyriccard/bold", m_bold->isChecked());
    settings.setValue("lyriccard/italic", m_italic->isChecked());
    settings.setValue("lyriccard/size", m_spec.size);
    settings.setValue("lyriccard/align", m_align->checkedId());
    settings.setValue("lyriccard/ink", int(m_spec.ink));
    settings.setValue("lyriccard/shape", int(m_spec.shape));
    settings.setValue("lyriccard/song", m_spec.songOnCard);
    settings.setValue("lyriccard/mark", m_spec.mark);
    settings.setValue("lyriccard/name", m_showName->isChecked());
    settings.setValue("lyriccard/picture", m_showPicture->isChecked());
    settings.setValue("lyriccard/blur", m_spec.blur);
    settings.setValue("lyriccard/dim", m_spec.dim);
}

void LyricCardDialog::copyPicture()
{
    readControls();
    save();
    // As a PNG too: a transparent card keeps its see-through ground only
    // that way (the plain bitmap Windows hands most apps has none).
    const QImage image = lyriccard::render(m_spec);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    auto *data = new QMimeData;
    data->setImageData(image);
    data->setData(QStringLiteral("PNG"), png);
    data->setData(QStringLiteral("image/png"), png);
    QApplication::clipboard()->setMimeData(data);
    m_note->setText(T("Copied: paste it into a chat or a story."));
}

void LyricCardDialog::savePicture()
{
    readControls();
    save();
    QString name = m_spec.title.isEmpty() ? QStringLiteral("lyrics") : m_spec.title + T(" lyrics");
    name.replace(QRegularExpression(QStringLiteral(R"([\\/:*?"<>|]+)")), QStringLiteral(" "));
    const QString file = QFileDialog::getSaveFileName(this, T("Save the picture"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).filePath(name.trimmed() + QStringLiteral(".png")),
        T("PNG picture (*.png)"));
    if (file.isEmpty())
        return;
    m_note->setText(lyriccard::render(m_spec).save(file, "PNG") ? T("Saved.")
                                                     : T("The picture couldn't be saved there."));
}
