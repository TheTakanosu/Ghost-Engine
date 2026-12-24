#include "livechat.h"

#include "theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace {
constexpr int kPollMs = 3000;
constexpr int kKept = 250;      // messages; the oldest go
} // namespace

// The messages as one text: a widget each would be laid out again with every
// one that comes, some a second. Sizes are YouTube's own chat's: a 24 px
// picture 16 px before the words, 14 px letters, 8 px between messages.
class ChatText : public QTextBrowser {
public:
    ChatText() : m_net(new QNetworkAccessManager(this))
    {
        setOpenLinks(false);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setUndoRedoEnabled(false);
        document()->setDocumentMargin(6);
    }

    bool atEnd() const { return verticalScrollBar()->value() >= verticalScrollBar()->maximum() - 24; }
    void toEnd() { verticalScrollBar()->setValue(verticalScrollBar()->maximum()); }

    void add(const ytmusic::ChatMessage &m)
    {
        const bool follow = atEnd();
        m_messages.append(m);
        // The document keeps every picture it was given: made anew now and
        // then, or hours of a busy chat would only grow. Not while it is read.
        if (++m_since > 1500 && follow) {
            rebuild();
            return;
        }
        while (m_messages.size() > kKept && follow) {
            m_messages.removeFirst();
            QTextCursor first(document());
            first.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
            first.removeSelectedText();
        }
        write(m);
        if (follow)
            toEnd();
    }

    void wipe()
    {
        m_messages.clear();
        clear();
        m_since = 0;
    }

    // In the theme's colours and the zoom's size as they are now: those of
    // the old one stayed white on white (Batin, 2026-12-24).
    void rebuild()
    {
        const bool follow = atEnd();
        const int at = verticalScrollBar()->value();
        clear();
        m_since = 0;
        if (m_messages.size() > kKept)
            m_messages.remove(0, m_messages.size() - kKept);
        for (const ytmusic::ChatMessage &m : std::as_const(m_messages))
            write(m);
        if (follow)
            toEnd();
        else
            verticalScrollBar()->setValue(at);
    }

protected:
    // At the end the wheel is not handed to the page in the same turn of it,
    // as in YouTube's chat: the page slid away under the one reading (Batin,
    // 2026-12-24). After a rest the page scrolls again.
    void wheelEvent(QWheelEvent *event) override
    {
        const QScrollBar *bar = verticalScrollBar();
        const bool can = event->angleDelta().y() > 0 ? bar->value() > bar->minimum() : bar->value() < bar->maximum();
        const bool same = m_wheel.isValid() && m_wheel.elapsed() < 500;
        if (can) {
            QTextBrowser::wheelEvent(event);
            event->accept();
            m_wheel.start();
        } else if (same) {
            event->accept();
            m_wheel.start();
        } else {
            event->ignore();
        }
    }

    QVariant loadResource(int type, const QUrl &url) override
    {
        if (type != QTextDocument::ImageResource)
            return {};
        // Only YouTube's own picture servers: the address comes with a message.
        static const QStringList servers{QStringLiteral(".ggpht.com"), QStringLiteral(".ytimg.com"),
                                         QStringLiteral(".googleusercontent.com"), QStringLiteral(".gstatic.com")};
        const bool face = url.fragment() == QLatin1String("face");
        QUrl from(url);
        from.setFragment(QString());
        const bool known = from.scheme() == QLatin1String("https") &&
                           std::any_of(servers.cbegin(), servers.cend(), [&from](const QString &s) { return from.host().endsWith(s); });
        if (known) {
            QNetworkRequest request(from);
            request.setTransferTimeout(10000);
            QNetworkReply *reply = m_net->get(request);
            connect(reply, &QNetworkReply::finished, this, [this, reply, url, face] {
                reply->deleteLater();
                QPixmap picture;
                if (reply->error() != QNetworkReply::NoError || !picture.loadFromData(reply->readAll()))
                    return;
                document()->addResource(QTextDocument::ImageResource, url, face ? round(picture) : picture);
                viewport()->update();
            });
        }
        if (face)
            return round({});   // its place, a grey disc until it comes
        QPixmap empty(1, 1);
        empty.fill(Qt::transparent);
        return empty;
    }

private:
    // The picture as a disc with the room after it in the same image, so the
    // words of every line begin at one edge.
    static QPixmap round(const QPixmap &picture)
    {
        QPixmap out(80, 48);
        out.fill(Qt::transparent);
        QPainter p(&out);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        QPainterPath disc;
        disc.addEllipse(QRectF(0, 0, 48, 48));
        if (picture.isNull()) {
            p.fillPath(disc, theme::c().raised);
        } else {
            p.setClipPath(disc);
            p.drawPixmap(QRectF(0, 0, 48, 48), picture, QRectF(picture.rect()));
        }
        return out;
    }

    void write(const ytmusic::ChatMessage &m)
    {
        const qreal z = theme::zoom();
        const bool light = theme::c().light;
        // Paid for or joined: its colour behind it, as on YouTube, and words
        // that can be read on that.
        const QColor ground = m.ground ? QColor::fromRgb(QRgb(m.ground)) : QColor();
        const QColor ink = !ground.isValid() ? theme::text()
                         : qGray(ground.rgb()) > 120 ? QColor(0x11, 0x11, 0x11) : QColor(Qt::white);
        const QString name = ground.isValid() ? ink.name()
                           : m.role == ytmusic::ChatMessage::Moderator ? (light ? QStringLiteral("#2f5fe0") : QStringLiteral("#6f9bff"))
                           : m.role == ytmusic::ChatMessage::Member ? (light ? QStringLiteral("#107516") : QStringLiteral("#3fbf6b"))
                                                                    : theme::c().muted.name();
        QString html = QStringLiteral("<img src=\"%1#face\" width=\"%2\" height=\"%3\" style=\"vertical-align: middle;\">")
                           .arg(m.photo.toHtmlEscaped()).arg(qRound(40 * z)).arg(qRound(24 * z));
        const QString author = m.author.toHtmlEscaped();
        // Whose name it is, said and not only coloured (Batin: "why is this
        // man's name blue?").
        if (m.role == ytmusic::ChatMessage::Owner)
            html += QStringLiteral("<span style=\"background-color:#ffd600; color:#111111; font-weight:600;\">&nbsp;%1&nbsp;</span>").arg(author);
        else
            html += QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>").arg(name, author);
        if (m.role == ytmusic::ChatMessage::Moderator)
            html += QStringLiteral("&nbsp;<span style=\"color:%1; font-size:%2pt; font-weight:800;\">MOD</span>").arg(name).arg(7.5 * z);
        html += QStringLiteral("&nbsp;&nbsp;");
        if (!m.amount.isEmpty())
            html += QStringLiteral("<span style=\"color:%1; font-weight:700;\">%2</span>&nbsp; ")
                        .arg(ground.isValid() ? ink.name() : light ? QStringLiteral("#b26a00") : QStringLiteral("#ffb300"),
                             m.amount.toHtmlEscaped());
        if (!m.note.isEmpty())
            html += QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>&nbsp; ").arg(ink.name(), m.note.toHtmlEscaped());
        html += QStringLiteral("<span style=\"color:%1;\">").arg(ink.name());
        const int side = qRound(22 * z);
        for (const ytmusic::ChatMessage::Part &part : m.parts)
            html += part.picture.isEmpty()
                ? part.text.toHtmlEscaped()
                : QStringLiteral("<img src=\"%1\" width=\"%2\" height=\"%2\" style=\"vertical-align: middle;\">")
                      .arg(part.picture.toHtmlEscaped()).arg(side);
        html += QStringLiteral("</span>");
        QTextCursor cursor(document());
        cursor.movePosition(QTextCursor::End);
        if (!document()->isEmpty())
            cursor.insertBlock();
        QTextBlockFormat format;
        format.setLeftMargin(qRound(40 * z));
        format.setTextIndent(-qRound(40 * z));
        format.setBottomMargin(9 * z);
        if (ground.isValid())
            format.setBackground(ground);
        cursor.setBlockFormat(format);
        cursor.insertHtml(html);
    }

    QNetworkAccessManager *m_net;
    QVector<ytmusic::ChatMessage> m_messages;
    QElapsedTimer m_wheel;
    int m_since = 0;   // messages since the document was made anew
};

LiveChatView::LiveChatView(QWidget *parent) : QWidget(parent)
{
    m_open = QSettings().value("video/chat", true).toBool();
    m_heading = new QLabel(QStringLiteral("Live chat"));
    m_heading->setObjectName("sectionTitle");
    m_toggle = new QPushButton;
    m_toggle->setObjectName("link");
    m_toggle->setCursor(Qt::PointingHandCursor);
    m_toggle->setFocusPolicy(Qt::NoFocus);
    m_toggle->setText(QStringLiteral("Hide"));
    connect(m_toggle, &QPushButton::clicked, this, [this] { setOpen(false); });
    m_text = new ChatText;
    // Over the words at the foot, as Sync lyrics is over the lyrics.
    m_newest = new QPushButton(QStringLiteral("Jump to newest"), m_text);
    m_newest->setObjectName("chip");
    m_newest->setCursor(Qt::PointingHandCursor);
    m_newest->setFocusPolicy(Qt::NoFocus);
    m_newest->hide();
    m_text->setFocusPolicy(Qt::ClickFocus);
    theme::style(m_text, QStringLiteral("QTextBrowser { background: @card; border: 1px solid @line; border-radius: 10px;"
                                        " padding: 6px; font-size: 10.5pt; }"));
    theme::whenChanged(this, [this] {
        fit();
        m_text->rebuild();
    });
    connect(m_newest, &QPushButton::clicked, this, [this] { m_text->toEnd(); });
    // Scrolled up to read, it stays there; a way back to what is new.
    const auto showNewest = [this] {
        m_newest->setVisible(m_open && !m_text->atEnd());
        placeNewest();
    };
    connect(m_text->verticalScrollBar(), &QScrollBar::valueChanged, this, showNewest);
    connect(m_text->verticalScrollBar(), &QScrollBar::rangeChanged, this, showNewest);
    m_status = new QLabel;
    theme::style(m_status, QStringLiteral("color: @muted; font-size: 10pt; background: transparent;"));
    m_status->setWordWrap(true);

    auto *head = new QHBoxLayout;
    head->setSpacing(8);
    head->addWidget(m_heading, 1);
    head->addWidget(m_toggle);
    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 10);
    column->setSpacing(8);
    column->addLayout(head);
    column->addWidget(m_text);
    column->addWidget(m_status);

    m_pollTimer.setInterval(kPollMs);
    connect(&m_pollTimer, &QTimer::timeout, this, &LiveChatView::poll);
    connect(&m_dripTimer, &QTimer::timeout, this, &LiveChatView::drip);
    fit();
    hide();
}

void LiveChatView::setVideo(const QString &videoId)
{
    if (videoId == m_video)
        return;
    ++m_generation;
    m_video = videoId;
    m_token.clear();
    m_waiting.clear();
    m_dripTimer.stop();
    m_busy = false;
    m_first = true;
    m_failed = 0;
    m_text->wipe();
    setVisible(m_open && !videoId.isEmpty());
    if (videoId.isEmpty()) {
        m_pollTimer.stop();
        return;
    }
    say(QStringLiteral("Loading the chat…"));
    m_pollTimer.start();
    QTimer::singleShot(0, this, &LiveChatView::poll);
}

void LiveChatView::setOpen(bool open)
{
    m_open = open;
    QSettings().setValue("video/chat", open);
    setVisible(open && !m_video.isEmpty());
    if (onOpenChanged)
        onOpenChanged();
    if (open) {
        fit();
        m_text->toEnd();
        poll();
    }
}

void LiveChatView::setRoom(int height)
{
    if (m_room == height)
        return;
    m_room = height;
    fit();
}

void LiveChatView::fit()
{
    // As tall as the picture beside it, as on YouTube; a height of its own
    // where it is not beside it.
    const int head = m_heading->sizeHint().height() + 8 + 10;
    const int tall = m_room > 0 ? qMax(260, m_room - head) : qRound(440 * theme::zoom());
    if (m_text->height() != tall || m_text->minimumHeight() != tall) {
        const bool follow = m_text->atEnd();
        m_text->setFixedHeight(tall);
        if (follow)
            m_text->toEnd();
    }
    placeNewest();
}

void LiveChatView::placeNewest()
{
    m_newest->adjustSize();
    m_newest->move((m_text->width() - m_newest->width()) / 2, m_text->height() - m_newest->height() - 12);
    m_newest->raise();
}

void LiveChatView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    placeNewest();
}

void LiveChatView::say(const QString &status)
{
    m_status->setText(status);
    m_status->setVisible(m_open && !status.isEmpty());
}

void LiveChatView::poll()
{
    // Closed, minimized or on another page: nothing is asked.
    if (m_video.isEmpty() || !m_open || m_busy || !isVisible() || window()->isMinimized() || !fetchStart || !fetchMore)
        return;
    m_busy = true;
    const int generation = m_generation;
    QPointer<LiveChatView> self(this);
    if (m_token.isEmpty()) {
        fetchStart(m_video, [self, generation](const QString &token) {
            if (!self || generation != self->m_generation)
                return;
            self->m_busy = false;
            self->m_token = token;
            if (!token.isEmpty()) {
                self->poll();
            } else if (++self->m_failed >= 3) {
                self->say(QStringLiteral("This stream has no chat to show."));
                self->m_pollTimer.stop();
            }
        });
        return;
    }
    fetchMore(m_token, [self, generation](const ytmusic::ChatPage &page) {
        if (!self || generation != self->m_generation)
            return;
        self->m_busy = false;
        self->m_token = page.next;   // none: the chat is opened anew
        if (page.next.isEmpty()) {
            if (++self->m_failed >= 5) {
                self->say(QStringLiteral("The chat has ended."));
                self->m_pollTimer.stop();
            }
            return;
        }
        self->m_failed = 0;
        self->say(QString());
        if (self->m_first) {   // what was said before: at once
            self->m_first = false;
            for (const ytmusic::ChatMessage &m : page.messages)
                self->m_text->add(m);
            self->m_text->toEnd();
            return;
        }
        for (const ytmusic::ChatMessage &m : page.messages)
            self->m_waiting.enqueue(m);
        // Let out one by one until the next answer, not all in one jump.
        if (!self->m_waiting.isEmpty())
            self->m_dripTimer.start(qBound(30, kPollMs / int(self->m_waiting.size()), 1000));
    });
}

void LiveChatView::drip()
{
    if (m_waiting.isEmpty()) {
        m_dripTimer.stop();
        return;
    }
    m_text->add(m_waiting.dequeue());
}
