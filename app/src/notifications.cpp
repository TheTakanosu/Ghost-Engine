#include "notifications.h"

#include "icons.h"
#include "theme.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QTextLayout>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace {

int z(qreal px) { return qRound(px * theme::zoom()); }

int panelWidth() { return z(440); }
// The scroll bar has a strip of its own, there or not: the rows keep their
// width when a section is opened or folded.
constexpr int kBarStrip = 14;

QString agoText(qint64 published)
{
    const qint64 ago = qMax<qint64>(0, QDateTime::currentSecsSinceEpoch() - published);
    const auto said = [](qint64 n, const char *unit) {
        return QStringLiteral("%1 %2%3 ago").arg(n).arg(QLatin1String(unit), QLatin1String(n == 1 ? "" : "s"));
    };
    if (ago < 60)
        return QStringLiteral("Just now");
    if (ago < 3600)
        return said(ago / 60, "minute");
    if (ago < 86400)
        return said(ago / 3600, "hour");
    const qint64 days = ago / 86400;
    return days < 7 ? said(days, "day") : days < 31 ? said(days / 7, "week")
         : days < 365 ? said(days / 30, "month") : said(days / 365, "year");
}

QFont sized(QFont font, qreal px, QFont::Weight weight = QFont::Normal)
{
    font.setPixelSize(z(px));
    font.setWeight(weight);
    return font;
}

// The text in at most two lines, the second cut short with "…".
QStringList twoLines(const QString &text, const QFont &font, int width)
{
    QTextLayout layout(text, font);
    layout.beginLayout();
    QTextLine first = layout.createLine();
    if (!first.isValid()) {
        layout.endLayout();
        return {text};
    }
    first.setLineWidth(width);
    const int cut = first.textStart() + first.textLength();
    layout.endLayout();
    QStringList lines{text.left(cut).trimmed()};
    if (cut < text.size())
        lines << QFontMetrics(font).elidedText(text.mid(cut).trimmed(), Qt::ElideRight, width);
    return lines;
}

class NoticeRow : public QAbstractButton {
public:
    NoticeRow(const Notice &notice, const NotificationsPanel *panel, QWidget *parent)
        : QAbstractButton(parent), m_notice(notice), m_panel(panel)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setToolTip(notice.title);
        setAccessibleName(notice.title);
        remove = new QPushButton(QString(QChar(0x2715)), this);
        remove->setCursor(Qt::PointingHandCursor);
        remove->setFocusPolicy(Qt::NoFocus);
        remove->setToolTip(QStringLiteral("Remove this notification"));
        theme::style(remove, QStringLiteral("QPushButton { border: none; border-radius: 13px; background: transparent; color: @muted; font-size: 9pt;"
                                            " padding: 0; min-width: 26px; max-width: 26px; min-height: 26px; max-height: 26px; }"
                                            "QPushButton:hover { background: @pressed; color: @textBright; }"));
        const int width = panelWidth() - kBarStrip;
        m_name = sized(font(), 13, QFont::DemiBold);
        m_body = sized(font(), 13);
        m_small = sized(font(), 11.5);
        if (notice.release) {
            setFixedSize(width, z(52));
        } else {
            m_lines = twoLines(QStringLiteral("Uploaded: ") + notice.title.simplified(), m_body, textRight(width) - textLeft());
            const int text = QFontMetrics(m_name).height() + int(m_lines.size()) * QFontMetrics(m_body).height()
                           + z(4) + QFontMetrics(m_small).height();
            setFixedSize(width, qMax(text, z(54)) + 2 * z(10));
        }
        remove->move(width - 26 - z(4), notice.release ? (height() - 26) / 2 : z(8));
    }

    QPushButton *remove;

protected:
    void paintEvent(QPaintEvent *) override
    {
        const theme::Palette &c = theme::c();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (underMouse()) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.raisedHover);
            p.drawRoundedRect(rect(), 8, 8);
        }
        if (m_notice.unread) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.accent);
            p.drawEllipse(QRectF(z(5), (m_notice.release ? height() / 2.0 : z(30)) - z(2.5), z(5), z(5)));
        }
        const int left = textLeft();
        if (m_notice.release) {
            const int side = z(28);
            icons::paintGhost(p, QRectF(z(16) + (z(40) - side) / 2.0, (height() - side) / 2.0, side, side), c.accent, c.pressed);
            const QFontMetrics name(m_name), small(m_small);
            const int room = width() - 26 - z(12) - left;
            int y = (height() - name.height() - small.height()) / 2;
            p.setFont(m_name);
            p.setPen(c.textBright);
            p.drawText(QRect(left, y, room, name.height()), Qt::AlignLeft | Qt::AlignVCenter,
                       QStringLiteral("Ghost Engine %1").arg(m_notice.version));
            y += name.height();
            p.setFont(m_small);
            p.setPen(c.muted);
            p.drawText(QRect(left, y, room, small.height()), Qt::AlignLeft | Qt::AlignVCenter,
                       QStringLiteral("What's new  ·  %1").arg(agoText(m_notice.published)));
            return;
        }
        const int top = z(10);
        if (m_panel->face)
            p.drawPixmap(z(16), top, m_panel->face(m_notice.channelId, z(40)));
        const int right = textRight(width());
        const QRect picture(right + z(12), top, z(96), z(54));
        QPainterPath round;
        round.addRoundedRect(picture, z(6), z(6));
        p.fillPath(round, c.raised);
        const QPixmap cover = m_panel->cover ? m_panel->cover(m_notice.videoId) : QPixmap();
        if (!cover.isNull()) {
            // Brought to its size once: painted down from 320 px it was rough.
            const QSize size = picture.size() * devicePixelRatioF();
            if (m_coverKey != cover.cacheKey() || m_cover.size() != size) {
                m_coverKey = cover.cacheKey();
                m_cover = cover.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            }
            p.save();
            p.setClipPath(round);
            p.drawPixmap(picture, m_cover);
            p.restore();
        }
        int y = top - z(2);
        const auto line = [&](const QString &text, const QFont &font, const QColor &color) {
            const QFontMetrics fm(font);
            p.setFont(font);
            p.setPen(color);
            p.drawText(QRect(left, y, right - left, fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                       fm.elidedText(text, Qt::ElideRight, right - left));
            y += fm.height();
        };
        line(m_notice.channel, m_name, c.textBright);
        for (const QString &part : m_lines)
            line(part, m_body, c.text);
        y += z(4);
        line(agoText(m_notice.published), m_small, c.muted);
    }

private:
    static int textLeft() { return z(16) + z(40) + z(12); }
    static int textRight(int width) { return width - 26 - z(8) - z(96) - z(12); }

    Notice m_notice;
    const NotificationsPanel *m_panel;
    QFont m_name, m_body, m_small;
    QStringList m_lines;
    QPixmap m_cover;
    qint64 m_coverKey = 0;
};

} // namespace

// A section's name, how many it has and an arrow: a click folds it.
class SectionHeading : public QAbstractButton {
public:
    explicit SectionHeading(const QString &title)
    {
        setText(title);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setFixedSize(panelWidth() - kBarStrip, z(34));
    }
    void setCount(int count, int unread)
    {
        m_count = count;
        m_unread = unread;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const theme::Palette &c = theme::c();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (underMouse()) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.raisedHover);
            p.drawRoundedRect(rect(), 8, 8);
        }
        const QRect in = rect().adjusted(z(12), 0, -z(12), 0);
        p.setFont(sized(font(), 13, QFont::DemiBold));
        p.setPen(c.textBright);
        p.drawText(in, Qt::AlignLeft | Qt::AlignVCenter, text());
        QFont glyphs(QStringLiteral("Segoe Fluent Icons"));
        glyphs.setFamilies({QStringLiteral("Segoe Fluent Icons"), QStringLiteral("Segoe MDL2 Assets")});
        glyphs.setPixelSize(z(11));
        p.setFont(glyphs);
        p.setPen(underMouse() ? c.textBright : c.muted);
        const QRect arrow(in.right() - z(14), 0, z(14), height());
        p.drawText(arrow, Qt::AlignCenter, QString(QChar(isChecked() ? 0xE70E : 0xE70D)));
        if (m_count) {
            p.setFont(sized(font(), 11.5));
            p.setPen(m_unread ? c.accentText : c.muted);
            p.drawText(in.adjusted(0, 0, -z(24), 0), Qt::AlignRight | Qt::AlignVCenter,
                       m_unread ? QStringLiteral("%1 new").arg(m_unread) : QString::number(m_count));
        }
    }

private:
    int m_count = 0;
    int m_unread = 0;
};

NotificationsPanel::NotificationsPanel(QWidget *parent) : QWidget(parent)
{
    m_head = new QWidget;
    auto *title = new QLabel(QStringLiteral("Notifications"));
    title->setFont(sized(font(), 17, QFont::Bold));
    theme::style(title, QStringLiteral("QLabel { color: @textBright; background: transparent; font-size: %1px; font-weight: 700; }").arg(z(17)));
    auto *clear = new QPushButton(QStringLiteral("Clear all"));
    clear->setCursor(Qt::PointingHandCursor);
    clear->setFocusPolicy(Qt::NoFocus);
    clear->setToolTip(QStringLiteral("Clear notifications"));
    theme::style(clear, QStringLiteral("QPushButton { background: transparent; border: none; border-radius: 6px; color: @muted; font-size: 9pt; padding: 4px 8px; }"
                                       "QPushButton:hover { background: @raisedHover; color: @textBright; }"));
    connect(clear, &QPushButton::clicked, this, [this] {
        if (onClear)
            onClear();
    });
    m_clear = clear;
    auto *head = new QHBoxLayout(m_head);
    head->setContentsMargins(z(12), z(6), z(10), z(6));
    head->addWidget(title);
    head->addStretch();
    head->addWidget(clear);

    m_content = new QWidget;
    m_content->setAttribute(Qt::WA_TranslucentBackground);
    auto *sections = new QVBoxLayout(m_content);
    sections->setContentsMargins(0, 0, 0, 0);
    sections->setSpacing(z(2));
    m_videos = makeSection(QStringLiteral("Channels"), QStringLiteral("notifications/channelsOpen"), true);
    m_none = new QLabel;
    m_none->setWordWrap(true);
    m_none->setContentsMargins(z(12), z(4), z(12), z(10));
    m_none->setFixedWidth(panelWidth() - kBarStrip);
    theme::style(m_none, QStringLiteral("QLabel { color: @muted; background: transparent; }"));
    m_videos.rows->addWidget(m_none);
    m_updates = makeSection(QStringLiteral("Ghost Engine updates"), QStringLiteral("notifications/updatesOpen"), false);

    m_scroll = new QScrollArea;
    m_scroll->setWidget(m_content);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    m_scroll->viewport()->setAutoFillBackground(false);

    auto *line = new QFrame;
    line->setFixedHeight(1);
    theme::style(line, QStringLiteral("background: @line;"));
    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(z(4));
    box->addWidget(m_head);
    box->addWidget(line);
    box->addWidget(m_scroll);
}

NotificationsPanel::Section NotificationsPanel::makeSection(const QString &title, const QString &setting, bool open)
{
    Section s;
    s.setting = setting;
    s.heading = new SectionHeading(title);
    s.body = new QWidget;
    s.rows = new QVBoxLayout(s.body);
    s.rows->setContentsMargins(0, 0, 0, 0);
    s.rows->setSpacing(0);
    const bool shown = QSettings().value(setting, open).toBool();
    s.heading->setChecked(shown);
    s.body->setVisible(shown);
    auto *sections = static_cast<QVBoxLayout *>(m_content->layout());
    sections->addWidget(s.heading);
    sections->addWidget(s.body);
    connect(s.heading, &QAbstractButton::toggled, this, [this, body = s.body, setting](bool on) {
        QSettings().setValue(setting, on);
        body->setVisible(on);
        fit();
    });
    return s;
}

void NotificationsPanel::addRow(Section &section, const Notice &notice)
{
    auto *row = new NoticeRow(notice, this, section.body);
    section.rows->addWidget(row);
    ++section.count;
    section.unread += notice.unread;
    connect(row, &QAbstractButton::clicked, this, [this, notice] {
        if (onOpen)
            onOpen(notice);
    });
    connect(row->remove, &QPushButton::clicked, this, [this, row, notice, &section] {
        section.rows->removeWidget(row);
        row->hide();
        row->deleteLater();   // its own button's click is still running
        --section.count;
        section.unread -= notice.unread;
        counted();
        fit();
        if (onRemove)
            onRemove(notice);
    });
}

void NotificationsPanel::setNotices(const QList<Notice> &notices, const QString &none)
{
    m_none->setText(none);
    for (const Notice &n : notices)
        addRow(n.release ? m_updates : m_videos, n);
    counted();
    fit();
}

void NotificationsPanel::counted()
{
    m_videos.heading->setCount(m_videos.count, m_videos.unread);
    m_updates.heading->setCount(m_updates.count, m_updates.unread);
    m_none->setVisible(!m_videos.count);
    m_updates.heading->setVisible(m_updates.count);
    m_updates.body->setVisible(m_updates.count && m_updates.heading->isChecked());
    m_clear->setVisible(m_videos.count + m_updates.count);
}

void NotificationsPanel::setMostHeight(int most)
{
    m_most = most;
    fit();
}

void NotificationsPanel::fit()
{
    // The inner layouts first: a hidden body still counted in the sum.
    for (const Section *s : {&m_videos, &m_updates}) {
        s->rows->invalidate();
        s->rows->activate();
    }
    m_content->layout()->invalidate();
    m_content->layout()->activate();
    const int width = panelWidth() - kBarStrip;
    const int wanted = m_content->layout()->sizeHint().height();
    m_content->setFixedSize(width, wanted);
    const int spacing = layout()->spacing();
    const int above = m_head->sizeHint().height() + 1 + 2 * spacing;
    const int list = qMin(wanted, qMax(z(120), m_most - above));
    m_scroll->setFixedSize(panelWidth(), list);
    setFixedSize(panelWidth(), above + list);
    if (onResized)
        onResized();
}

void NotificationsPanel::refresh()
{
    for (QAbstractButton *row : m_content->findChildren<QAbstractButton *>())
        row->update();
}

void NotificationsPanel::mousePressEvent(QMouseEvent *event) { event->accept(); }
void NotificationsPanel::mouseReleaseEvent(QMouseEvent *event) { event->accept(); }
void NotificationsPanel::wheelEvent(QWheelEvent *event) { event->accept(); }
