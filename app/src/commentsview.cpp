#include "commentsview.h"
#include <QMouseEvent>

#include "theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

// How far below the screen the section may still be when it starts to load:
// about a screen's worth of scrolling ahead, so it is there when reached.
constexpr int kAhead = 400;

QPixmap round(const QPixmap &source, int side, qreal ratio)
{
    const int px = qRound(side * ratio);
    QPixmap out(px, px);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addEllipse(QRectF(0, 0, px, px));
    p.setClipPath(clip);
    p.drawPixmap(QRect(0, 0, px, px),
                 source.scaled(px, px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
    out.setDevicePixelRatio(ratio);
    return out;
}

QLabel *words(const QString &text, const QString &style)
{
    auto *l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setWordWrap(true);
    // The label only: its own menu (Copy) took the see-through ground too.
    theme::style(l, QStringLiteral("QLabel { ") + style + QStringLiteral(" }"));
    return l;
}

} // namespace

namespace {
// A left click (press and release on it) on a widget that has no click of
// its own, such as a label.
class ClickWatch : public QObject {
public:
    ClickWatch(QWidget *on, std::function<void(const QPoint &)> clicked) : QObject(on), m_clicked(std::move(clicked))
    {
        on->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
            m_down = true;
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease && m_down) {
            m_down = false;
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (static_cast<QWidget *>(watched)->rect().contains(mouse->position().toPoint()))
                m_clicked(mouse->globalPosition().toPoint());
            return true;
        }
        return false;
    }

private:
    std::function<void(const QPoint &)> m_clicked;
    bool m_down = false;
};
} // namespace

CommentsView::CommentsView(QWidget *parent) : QWidget(parent), m_net(new QNetworkAccessManager(this))
{
    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(0, 18, 0, 8);
    column->setSpacing(14);
    m_heading = new QLabel(QStringLiteral("Comments"));
    m_heading->setObjectName("sectionTitle");
    column->addWidget(m_heading);
    m_list = new QVBoxLayout;
    m_list->setSpacing(16);
    column->addLayout(m_list);
    m_status = words(QString(), QStringLiteral("color: @muted; font-size: 10pt; background: transparent;"));
    column->addWidget(m_status);
    hide();
}

void CommentsView::setVideo(const QString &videoId)
{
    if (videoId == m_video)
        return;
    ++m_generation;
    m_video = videoId;
    m_loaded.clear();
    m_next.clear();
    m_heading->setText(QStringLiteral("Comments"));
    m_started = false;
    m_loading = false;
    while (QLayoutItem *item = m_list->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }
    m_status->setText(QStringLiteral("Comments load as you scroll here."));
    setVisible(!videoId.isEmpty());
}

void CommentsView::seen(int topBelowView, int bottomBelowView)
{
    if (m_video.isEmpty() || m_loading || !isVisible())
        return;
    if (!m_started) {
        if (topBelowView < kAhead)
            load(false);
    } else if (!m_next.isEmpty() && bottomBelowView < kAhead) {
        load(true);
    }
}

void CommentsView::load(bool more)
{
    if (!fetchFirst || !fetchMore)
        return;
    m_started = true;
    m_loading = true;
    m_status->setText(more ? QStringLiteral("Loading more comments…") : QStringLiteral("Loading comments…"));
    m_status->show();
    const int generation = m_generation;
    QPointer<CommentsView> self(this);
    Done done = [self, generation, more](ytmusic::CommentsPage page) {
        if (!self || generation != self->m_generation)
            return;   // another video by now
        self->m_loading = false;
        for (const ytmusic::Comment &c : page.comments)
            self->m_list->addWidget(self->row(c, false));
        self->m_next = page.next;
        if (!more && !page.count.isEmpty())
            self->m_heading->setText(QStringLiteral("Comments  ·  %1").arg(page.count));
        if (!more && page.comments.isEmpty()) {
            self->m_status->setText(QStringLiteral("No comments to show (they may be turned off)."));
        } else {
            self->m_status->setText(QStringLiteral("Scroll for more comments"));
            self->m_status->setVisible(!page.next.isEmpty());
        }
    };
    if (more)
        fetchMore(m_next, done);
    else
        fetchFirst(m_video, done);
}

QWidget *CommentsView::row(const ytmusic::Comment &c, bool reply)
{
    m_loaded << c;
    const qreal z = theme::zoom();
    auto *box = new QWidget;
    auto *line = new QHBoxLayout(box);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(12);
    const int side = qRound((reply ? 26 : 36) * z);
    auto *face = new QLabel;
    face->setFixedSize(side, side);
    face->setStyleSheet(QStringLiteral("QLabel { background: transparent; }"));
    avatarInto(face, c.avatar, side);
    line->addWidget(face, 0, Qt::AlignTop);

    auto *body = new QVBoxLayout;
    body->setSpacing(3);
    auto *top = new QHBoxLayout;
    top->setSpacing(8);
    auto *name = words(c.author, c.creator
        ? QStringLiteral("color: @onAccent; background: @accent; border-radius: 8px; padding: 0 6px;"
                         " font-size: 9.5pt; font-weight: 600;")
        : QStringLiteral("color: @textBright; font-size: 9.5pt; font-weight: 600; background: transparent;"));
    name->setWordWrap(false);
    // The picture and the name open the author's card (Follow, View
    // channel), as on YouTube (Batin, 2026-12-11).
    if (!c.channelId.isEmpty()) {
        for (QLabel *w : {face, name}) {
            w->setCursor(Qt::PointingHandCursor);
            w->setToolTip(QStringLiteral("%1's channel").arg(c.author));
            new ClickWatch(w, [this, c](const QPoint &global) {
                QVector<ytmusic::Comment> theirs;
                for (const ytmusic::Comment &other : std::as_const(m_loaded))
                    if (other.channelId == c.channelId)
                        theirs << other;
                if (onAuthor)
                    onAuthor(c, theirs, global);
            });
        }
    }
    top->addWidget(name);
    top->addWidget(words(c.published, QStringLiteral("color: @muted; font-size: 9pt; background: transparent;")));
    top->addStretch(1);
    body->addLayout(top);
    auto *text = words(c.text, QStringLiteral("color: @textBody; font-size: 10.5pt; background: transparent;"));
    text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    if (linkify) {
        QString html = linkify(c.text);
        if (html.contains(QLatin1String("<a "))) {
            html.replace(QStringLiteral("<a href"), QStringLiteral("<a style=\"color: %1; text-decoration: none;\" href")
                                                        .arg(theme::accentText().name()));
            text->setTextFormat(Qt::RichText);
            text->setText(html);
            text->setTextInteractionFlags(Qt::TextBrowserInteraction);
            connect(text, &QLabel::linkActivated, this, [this](const QString &link) {
                if (onLink)
                    onLink(QUrl(link));
            });
        }
    }
    body->addWidget(text);
    if (!c.likes.isEmpty() || !c.replies.isEmpty()) {
        auto *foot = new QHBoxLayout;
        foot->setSpacing(14);
        if (!c.likes.isEmpty())
            foot->addWidget(words(QStringLiteral("♥ ") + c.likes,
                                  QStringLiteral("color: @muted; font-size: 9pt; background: transparent;")));
        if (!reply && !c.replies.isEmpty() && !c.repliesToken.isEmpty()) {
            auto *open = new QPushButton(c.replies + (c.replies == QLatin1String("1") ? " reply" : " replies"));
            open->setObjectName("link");
            open->setCursor(Qt::PointingHandCursor);
            auto *replies = new QWidget;
            auto *list = new QVBoxLayout(replies);
            list->setContentsMargins(0, 8, 0, 0);
            list->setSpacing(12);
            replies->hide();
            const QString token = c.repliesToken;
            const QString label = open->text();
            connect(open, &QPushButton::clicked, this, [this, replies, open, token, label] {
                // Opened once, then shown and hidden.
                if (replies->property("loaded").toBool() || replies->property("loading").toBool()) {
                    replies->setVisible(!replies->isVisible());
                    open->setText(replies->isVisible() ? QStringLiteral("Hide replies") : label);
                    return;
                }
                replies->setProperty("loading", true);
                replies->show();
                open->setText(QStringLiteral("Hide replies"));
                repliesInto(replies, nullptr, token);
            });
            foot->addWidget(open);
            foot->addStretch(1);
            body->addLayout(foot);
            body->addWidget(replies);
        } else {
            foot->addStretch(1);
            body->addLayout(foot);
        }
    }
    line->addLayout(body, 1);
    return box;
}

void CommentsView::repliesInto(QWidget *box, QPushButton *button, const QString &token)
{
    if (!fetchMore)
        return;
    const int generation = m_generation;
    QPointer<CommentsView> self(this);
    QPointer<QWidget> into(box);
    QPointer<QPushButton> moreButton(button);
    fetchMore(token, [self, into, moreButton, generation](ytmusic::CommentsPage page) {
        if (!self || !into || generation != self->m_generation)
            return;
        if (moreButton)
            moreButton->deleteLater();   // the "Show more replies" that asked
        into->setProperty("loading", false);
        into->setProperty("loaded", true);
        auto *list = static_cast<QVBoxLayout *>(into->layout());
        for (const ytmusic::Comment &c : page.comments)
            list->addWidget(self->row(c, true));
        if (!page.next.isEmpty()) {
            auto *more = new QPushButton(QStringLiteral("Show more replies"));
            more->setObjectName("link");
            more->setCursor(Qt::PointingHandCursor);
            const QString next = page.next;
            QObject::connect(more, &QPushButton::clicked, self, [self, into, more, next] {
                if (self && into)
                    self->repliesInto(into, more, next);
            });
            list->addWidget(more, 0, Qt::AlignLeft);
        }
    });
}

void CommentsView::avatarInto(QLabel *label, const QString &url, int side)
{
    const qreal ratio = devicePixelRatioF();
    if (url.isEmpty())
        return;
    if (m_avatars.contains(url)) {
        label->setPixmap(round(m_avatars.value(url), side, ratio));
        return;
    }
    QNetworkRequest request{QUrl(url)};
    request.setTransferTimeout(10000);
    QNetworkReply *reply = m_net->get(request);
    QPointer<QLabel> target(label);
    connect(reply, &QNetworkReply::finished, this, [this, reply, target, url, side, ratio] {
        reply->deleteLater();
        QPixmap picture;
        if (reply->error() != QNetworkReply::NoError || !picture.loadFromData(reply->readAll()))
            return;
        m_avatars.insert(url, picture);
        if (target)
            target->setPixmap(round(picture, side, ratio));
    });
}
