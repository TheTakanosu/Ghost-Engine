#pragma once

#include "ytmusic.h"

#include <QFrame>
#include <functional>

class QLabel;
class QPushButton;
class QVBoxLayout;
class RemotePictures;

// A commenter's card, as YouTube's (Batin, 2026-12-19): the picture, the
// name, the handle, since when and how many subscribers, Follow and View
// channel, and what else they wrote under this video. YouTube's own also
// lists their comments across the channel; it gives that to signed-in
// browsers only. Opens at once with what the comment knows; the rest comes
// as the channel answers.
class AuthorCard : public QFrame {
public:
    AuthorCard(RemotePictures *pictures, ytmusic::Client *client, QWidget *parent);

    // `others`: their comments loaded under this video, this one too.
    void open(const ytmusic::Comment &comment, const QVector<ytmusic::Comment> &others, const QPoint &global);

    std::function<bool(const QString &channelId)> follows;
    std::function<void(const QString &channelId, const QString &name, bool follow)> onFollow;
    std::function<void(const QString &channelId, const QString &name)> onView;

protected:
    void paintEvent(QPaintEvent *) override;

private:
    void showPicture();
    void showFollow();
    void place();

    RemotePictures *m_pictures;
    ytmusic::Client *m_client;
    QString m_id, m_shownName, m_avatar, m_joined, m_counts;
    QPoint m_at;
    int m_serial = 0;
    QLabel *m_face, *m_name, *m_handle, *m_facts;
    QPushButton *m_follow, *m_view;
    QFrame *m_line;
    QWidget *m_more;
    QVBoxLayout *m_moreBox;
    void showFacts();
};
