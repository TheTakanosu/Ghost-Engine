#pragma once

#include "ytmusic.h"

#include <QHash>
#include <QPixmap>
#include <QWidget>
#include <QUrl>
#include <functional>

class QLabel;
class QNetworkAccessManager;
class QPushButton;
class QVBoxLayout;

// A video's comments under its description (1.8.0, Batin): read only, top
// comments first, 20 at a time as the page scrolls; a comment's replies
// open under it, 10 at a time. Nothing is asked for until the section is
// scrolled near, so a video watched without reading costs nothing.
class CommentsView : public QWidget {
public:
    using Done = std::function<void(ytmusic::CommentsPage)>;
    explicit CommentsView(QWidget *parent = nullptr);

    std::function<void(const QString &videoId, Done)> fetchFirst;
    std::function<void(const QString &token, Done)> fetchMore;
    // A comment's links, times and hashtags made links as in the
    // description (Batin, 2026-12-11), and what a click on one does.
    std::function<QString(const QString &text)> linkify;
    std::function<void(const QUrl &url)> onLink;
    // A comment's picture or name clicked: its author's channel card.
    // With it, every comment of theirs loaded so far under this video.
    std::function<void(const ytmusic::Comment &comment, const QVector<ytmusic::Comment> &theirs, const QPoint &global)> onAuthor;

    // A new video: what was shown goes, and its comments load when seen.
    void setVideo(const QString &videoId);
    // How far the section's top and bottom are from the bottom of what the
    // page shows (negative: on screen). Loads the first page, or the next.
    void seen(int topBelowView, int bottomBelowView);

private:
    void load(bool more);
    QWidget *row(const ytmusic::Comment &c, bool reply);
    void repliesInto(QWidget *box, QPushButton *button, const QString &token);
    void avatarInto(QLabel *label, const QString &url, int side);

    QVBoxLayout *m_list;
    QLabel *m_heading;
    QLabel *m_status;
    QString m_video;
    QString m_next;
    bool m_started = false;
    bool m_loading = false;
    int m_generation = 0;    // answers for an older video are dropped
    QVector<ytmusic::Comment> m_loaded;   // what is shown, replies too
    QNetworkAccessManager *m_net;
    QHash<QString, QPixmap> m_avatars;
};
