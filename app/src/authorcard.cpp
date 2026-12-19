#include "authorcard.h"

#include "profile.h"
#include "theme.h"

#include <QDate>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

namespace {

constexpr int kWidth = 320;
constexpr int kFace = 64;

QLabel *line(const QString &style)
{
    auto *label = new QLabel;
    label->setTextFormat(Qt::PlainText);
    theme::style(label, style);
    return label;
}

// "Joined Mar 18, 2015" as YouTube's card says it: "Joined 11 years ago".
QString joinedAgo(QString text)
{
    text.remove(QStringLiteral("Joined"));
    const QDate day = QLocale(QLocale::English).toDate(text.trimmed(), QStringLiteral("MMM d, yyyy"));
    if (!day.isValid())
        return {};
    const QDate now = QDate::currentDate();
    int months = (now.year() - day.year()) * 12 + now.month() - day.month() - (now.day() < day.day() ? 1 : 0);
    const auto ago = [](int n, const char *unit) {
        return QStringLiteral("Joined %1 %2%3 ago").arg(n).arg(QLatin1String(unit), n == 1 ? QString() : QStringLiteral("s"));
    };
    if (months >= 12)
        return ago(months / 12, "year");
    if (months >= 1)
        return ago(months, "month");
    const int days = int(day.daysTo(now));
    return days >= 1 ? ago(days, "day") : QStringLiteral("Joined today");
}

} // namespace

AuthorCard::AuthorCard(RemotePictures *pictures, ytmusic::Client *client, QWidget *parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint), m_pictures(pictures), m_client(client)
{
    setAttribute(Qt::WA_TranslucentBackground);
    const qreal z = theme::zoom();
    setFixedWidth(qRound(kWidth * z));
    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(qRound(16 * z), qRound(16 * z), qRound(16 * z), qRound(16 * z));
    column->setSpacing(qRound(14 * z));

    auto *top = new QHBoxLayout;
    top->setSpacing(qRound(12 * z));
    m_face = new QLabel;
    m_face->setFixedSize(qRound(kFace * z), qRound(kFace * z));
    top->addWidget(m_face, 0, Qt::AlignTop);
    auto *words = new QVBoxLayout;
    words->setSpacing(2);
    m_name = line(QStringLiteral("color: @textBright; font-size: 13pt; font-weight: 700; background: transparent;"));
    m_name->setWordWrap(true);
    m_handle = line(QStringLiteral("color: @textBright; font-size: 9.5pt; font-weight: 600; background: transparent;"));
    m_facts = line(QStringLiteral("color: @muted; font-size: 9pt; background: transparent;"));
    m_facts->setWordWrap(true);
    words->addStretch();
    words->addWidget(m_name);
    words->addWidget(m_handle);
    words->addWidget(m_facts);
    words->addStretch();
    top->addLayout(words, 1);
    column->addLayout(top);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(qRound(8 * z));
    m_follow = new QPushButton;
    m_view = new QPushButton(QStringLiteral("View channel"));
    const int height = qRound(36 * z);
    for (QPushButton *b : {m_follow, m_view}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(height);
        buttons->addWidget(b, 1);
    }
    theme::style(m_view, QStringLiteral("QPushButton { background: @raised; color: @textBright; border: none; border-radius: %1px;"
                                        " font-size: 10pt; font-weight: 600; padding: 0 8px; min-width: 0; }"
                                        "QPushButton:hover { background: @raisedHover; }").arg(height / 2));
    column->addLayout(buttons);
    connect(m_follow, &QPushButton::clicked, this, [this] {
        if (onFollow && follows)
            onFollow(m_id, m_shownName, !follows(m_id));
        showFollow();
    });
    connect(m_view, &QPushButton::clicked, this, [this] {
        const QString id = m_id, name = m_shownName;
        close();
        if (onView)
            onView(id, name);
    });

    m_line = new QFrame;
    m_line->setFixedHeight(1);
    theme::style(m_line, QStringLiteral("background: @line; border: none;"));
    column->addWidget(m_line);
    m_more = new QWidget;
    m_moreBox = new QVBoxLayout(m_more);
    m_moreBox->setContentsMargins(0, 0, 0, 0);
    m_moreBox->setSpacing(qRound(10 * z));
    column->addWidget(m_more);

    connect(m_pictures, &RemotePictures::ready, this, [this](const QString &url) {
        if (isVisible() && url == m_avatar)
            showPicture();
    });
}

void AuthorCard::open(const ytmusic::Comment &comment, const QVector<ytmusic::Comment> &others, const QPoint &global)
{
    const int serial = ++m_serial;
    m_id = comment.channelId;
    m_shownName = comment.author;
    m_avatar = comment.avatar;
    m_at = global;
    m_joined.clear();
    m_counts.clear();
    m_name->setText(comment.author.startsWith(QLatin1Char('@')) ? comment.author.mid(1) : comment.author);
    m_handle->setText(comment.author);
    m_facts->setText(QStringLiteral(" "));   // its line kept, so the card does not grow as it arrives
    showPicture();
    showFollow();

    while (QLayoutItem *item = m_moreBox->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const bool more = others.size() > 1;
    m_line->setVisible(more);
    m_more->setVisible(more);
    if (more) {
        auto *title = line(QStringLiteral("color: @textBright; font-size: 11pt; font-weight: 700; background: transparent;"));
        title->setText(QStringLiteral("On this video"));
        auto *count = line(QStringLiteral("color: @muted; font-size: 9pt; background: transparent;"));
        count->setText(QStringLiteral("%1 comments").arg(others.size()));
        m_moreBox->addWidget(title);
        m_moreBox->addWidget(count);
        int shown = 0;
        for (const ytmusic::Comment &c : others) {
            if (shown == 3)
                break;
            ++shown;
            auto *text = line(QStringLiteral("color: @textBody; font-size: 9.5pt; background: transparent;"));
            text->setText(text->fontMetrics().elidedText(c.text.simplified(), Qt::ElideRight,
                                                         width() - qRound(36 * theme::zoom())));
            text->setToolTip(c.published);
            m_moreBox->addWidget(text);
        }
    }
    place();
    show();

    QPointer<AuthorCard> self(this);
    m_client->channelVideos(m_id, QString(), [self, serial](ytmusic::ChannelPage page) {
        if (!self || serial != self->m_serial || !self->isVisible())
            return;
        if (!page.name.isEmpty()) {
            self->m_name->setText(page.name);
            self->m_shownName = page.name;
        }
        if (!page.handle.isEmpty())
            self->m_handle->setText(page.handle);
        self->m_counts = page.about.section(QStringLiteral("  \u2022  "), 0, 0);   // the subscribers
        if (!self->m_counts.contains(QLatin1String("subscriber")))
            self->m_counts.clear();
        self->showFacts();
        self->m_client->channelAbout(page.aboutToken, [self, serial](ytmusic::ChannelAbout about) {
            if (!self || serial != self->m_serial || !self->isVisible())
                return;
            self->m_joined = joinedAgo(about.joined);
            self->showFacts();
        });
    });
}

void AuthorCard::showFacts()
{
    QStringList facts;
    for (const QString &fact : {m_joined, m_counts})
        if (!fact.isEmpty())
            facts << fact;
    m_facts->setText(facts.isEmpty() ? QStringLiteral(" ") : facts.join(QStringLiteral(" \u2022 ")));
    place();
}

void AuthorCard::showPicture()
{
    const int side = m_face->width();
    const qreal dpr = devicePixelRatioF();
    QPixmap round(QSize(side, side) * dpr);
    round.setDevicePixelRatio(dpr);
    round.fill(Qt::transparent);
    QPainter p(&round);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath circle;
    circle.addEllipse(QRectF(0, 0, side, side));
    const QPixmap picture = m_avatar.isEmpty() ? QPixmap() : m_pictures->get(m_avatar);
    if (picture.isNull()) {
        p.fillPath(circle, theme::c().raised);
    } else {
        p.setClipPath(circle);
        p.drawPixmap(QRectF(0, 0, side, side), picture, QRectF(picture.rect()));
    }
    p.end();
    m_face->setPixmap(round);
}

void AuthorCard::showFollow()
{
    // Follow stands out; once followed it rests, as under a video.
    const bool on = follows && follows(m_id);
    m_follow->setText(on ? QStringLiteral("Following") : QStringLiteral("Follow"));
    const QString shape = QStringLiteral(" border: none; border-radius: %1px; font-size: 10pt; font-weight: 600;"
                                         " padding: 0 8px; min-width: 0; }").arg(m_follow->height() / 2);
    theme::style(m_follow, on ? QStringLiteral("QPushButton { background: @raised; color: @textBright;") + shape +
                                    QStringLiteral("QPushButton:hover { background: @raisedHover; }")
                              : QStringLiteral("QPushButton { background: @textBright; color: @window;") + shape +
                                    QStringLiteral("QPushButton:hover { background: @text; }"));
}

void AuthorCard::place()
{
    // Under the click, inside the screen; over it when there is no room.
    layout()->activate();
    const int tall = layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(width()) : layout()->sizeHint().height();
    resize(width(), tall);
    const QScreen *screen = QGuiApplication::screenAt(m_at);
    const QRect area = (screen ? screen : QGuiApplication::primaryScreen())->availableGeometry();
    const int gap = qRound(14 * theme::zoom());
    QPoint at(m_at.x() - gap, m_at.y() + gap);
    if (at.y() + tall > area.bottom())
        at.setY(m_at.y() - gap - tall);
    at.setX(qBound(area.left() + 8, at.x(), area.right() - width() - 8));
    at.setY(qMax(area.top() + 8, at.y()));
    move(at);
}

void AuthorCard::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath shape;
    shape.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12, 12);
    p.fillPath(shape, theme::c().popup);
    p.setPen(theme::c().line);
    p.drawPath(shape);
}
