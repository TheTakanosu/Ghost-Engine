#include "livechat.h"

#include "theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QVBoxLayout>

namespace {
constexpr int kPollMs = 3000;
constexpr int kKept = 250;      // messages; the oldest go
} // namespace

// The messages as one text: a widget each would be laid out again with every
// one that comes, some a second. A channel's own emoji are pictures, fetched
// once each.
class ChatText : public QTextBrowser {
public:
    ChatText() : m_net(new QNetworkAccessManager(this))
    {
        setOpenLinks(false);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setUndoRedoEnabled(false);
        document()->setMaximumBlockCount(kKept);
        document()->setDocumentMargin(4);
    }

    bool atEnd() const { return verticalScrollBar()->value() >= verticalScrollBar()->maximum() - 24; }
    void toEnd() { verticalScrollBar()->setValue(verticalScrollBar()->maximum()); }

    void add(const ytmusic::ChatMessage &m)
    {
        const bool follow = atEnd();
        const QString name = m.role == ytmusic::ChatMessage::Owner ? QStringLiteral("#ffd54a")
                           : m.role == ytmusic::ChatMessage::Moderator ? QStringLiteral("#6f9bff")
                           : m.role == ytmusic::ChatMessage::Member ? QStringLiteral("#3fbf6b")
                                                                    : theme::c().muted.name();
        QString html = QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>&nbsp; ").arg(name, m.author.toHtmlEscaped());
        if (!m.amount.isEmpty())
            html += QStringLiteral("<span style=\"color:#ffb300; font-weight:700;\">%1</span>&nbsp; ").arg(m.amount.toHtmlEscaped());
        const int side = qRound(20 * theme::zoom());
        html += QStringLiteral("<span style=\"color:%1;\">").arg(theme::text().name());
        for (const ytmusic::ChatMessage::Part &part : m.parts)
            html += part.picture.isEmpty()
                ? part.text.toHtmlEscaped()
                : QStringLiteral("<img src=\"%1\" width=\"%2\" height=\"%2\">").arg(part.picture.toHtmlEscaped()).arg(side);
        html += QStringLiteral("</span>");
        QTextCursor cursor(document());
        cursor.movePosition(QTextCursor::End);
        if (!document()->isEmpty())
            cursor.insertBlock();
        QTextBlockFormat format;
        format.setBottomMargin(7 * theme::zoom());
        cursor.setBlockFormat(format);
        cursor.insertHtml(html);
        if (follow)
            toEnd();
    }

protected:
    QVariant loadResource(int type, const QUrl &url) override
    {
        if (type != QTextDocument::ImageResource)
            return {};
        // Only YouTube's own picture servers: the address comes with a message.
        static const QStringList servers{QStringLiteral("ggpht.com"), QStringLiteral("ytimg.com"), QStringLiteral("googleusercontent.com")};
        const bool known = url.scheme() == QLatin1String("https") &&
                           std::any_of(servers.cbegin(), servers.cend(), [&url](const QString &s) { return url.host().endsWith(QLatin1Char('.') + s); });
        if (known && !m_asked.contains(url)) {
            m_asked.insert(url);
            QNetworkRequest request(url);
            request.setTransferTimeout(10000);
            QNetworkReply *reply = m_net->get(request);
            connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
                reply->deleteLater();
                QPixmap picture;
                if (reply->error() != QNetworkReply::NoError || !picture.loadFromData(reply->readAll()))
                    return;
                document()->addResource(QTextDocument::ImageResource, url, picture);
                viewport()->update();
            });
        }
        QPixmap empty(1, 1);   // its room kept until it comes
        empty.fill(Qt::transparent);
        return empty;
    }

private:
    QNetworkAccessManager *m_net;
    QSet<QUrl> m_asked;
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
    connect(m_toggle, &QPushButton::clicked, this, [this] {
        setOpen(!m_open);
        QSettings().setValue("video/chat", m_open);
    });
    m_newest = new QPushButton(QStringLiteral("Newest"));
    m_newest->setObjectName("link");
    m_newest->setCursor(Qt::PointingHandCursor);
    m_newest->setFocusPolicy(Qt::NoFocus);
    m_newest->hide();
    m_text = new ChatText;
    m_text->setFocusPolicy(Qt::ClickFocus);
    theme::style(m_text, QStringLiteral("QTextBrowser { background: @card; border: 1px solid @line; border-radius: 10px;"
                                        " padding: 6px; font-size: 10pt; }"));
    connect(m_newest, &QPushButton::clicked, this, [this] { m_text->toEnd(); });
    // Scrolled up to read, it stays there; a way back to what is new.
    const auto showNewest = [this] { m_newest->setVisible(m_open && !m_text->atEnd()); };
    connect(m_text->verticalScrollBar(), &QScrollBar::valueChanged, this, showNewest);
    connect(m_text->verticalScrollBar(), &QScrollBar::rangeChanged, this, showNewest);
    m_status = new QLabel;
    theme::style(m_status, QStringLiteral("color: @muted; font-size: 10pt; background: transparent;"));
    m_status->setWordWrap(true);

    auto *head = new QHBoxLayout;
    head->setSpacing(8);
    head->addWidget(m_heading, 1);
    head->addWidget(m_newest);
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
    setOpen(m_open);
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
    m_text->clear();
    setVisible(!videoId.isEmpty());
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
    m_toggle->setText(open ? QStringLiteral("Hide") : QStringLiteral("Show"));
    m_text->setVisible(open);
    m_text->setFixedHeight(qRound(440 * theme::zoom()));
    m_status->setVisible(open && !m_status->text().isEmpty());
    m_newest->setVisible(open && !m_text->atEnd());
    if (open)
        poll();
}

void LiveChatView::say(const QString &status)
{
    m_status->setText(status);
    m_status->setVisible(m_open && !status.isEmpty());
}

void LiveChatView::poll()
{
    if (m_text->height() != qRound(440 * theme::zoom()))
        m_text->setFixedHeight(qRound(440 * theme::zoom()));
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
