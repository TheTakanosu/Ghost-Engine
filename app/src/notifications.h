#pragma once

#include <QAbstractButton>
#include <QPixmap>
#include <QString>
#include <QWidget>

#include <functional>

class QScrollArea;
class QVBoxLayout;

// One line of the bell's menu: a channel's new video, or a version's notes.
struct Notice {
    QString title, channel, channelId, videoId, version;
    qint64 published = 0;   // seconds since the epoch
    bool unread = false;
    bool release = false;   // Ghost Engine's own: its notes
};

// The bell's menu as YouTube's (Batin, 2026-12-25): the channel's picture,
// its name, the title and how long ago, and the video's picture. The
// channels' videos on top and Ghost Engine's own updates under them, each
// under a heading that folds; how they were left is kept. The list scrolls
// inside the menu, whose wheel never runs on into the page behind.
class NotificationsPanel : public QWidget {
public:
    explicit NotificationsPanel(QWidget *parent = nullptr);

    // Asked for at each paint, so a picture shows once it is there (refresh).
    std::function<QPixmap(const QString &channelId, int side)> face;
    std::function<QPixmap(const QString &videoId)> cover;
    std::function<void(const Notice &)> onOpen;
    std::function<void(const Notice &)> onRemove;
    std::function<void()> onClear;
    std::function<void()> onResized;   // its size changed: the menu follows

    // `none`: said in place of the videos while there are none.
    void setNotices(const QList<Notice> &notices, const QString &none);
    // How tall it may become, its heading included.
    void setMostHeight(int most);
    void refresh();
    QScrollArea *scroll() const { return m_scroll; }

protected:
    // Kept from the menu, which takes a click on it for a pick and closes.
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    struct Section {
        class SectionHeading *heading = nullptr;
        QWidget *body = nullptr;
        QVBoxLayout *rows = nullptr;
        QString setting;
        int count = 0;
        int unread = 0;
    };
    Section makeSection(const QString &title, const QString &setting, bool open);
    void addRow(Section &section, const Notice &notice);
    void counted();
    void fit();

    QScrollArea *m_scroll;
    QWidget *m_content;
    QWidget *m_head;
    QWidget *m_clear;
    class QLabel *m_none;
    Section m_videos, m_updates;
    int m_most = 560;
};
