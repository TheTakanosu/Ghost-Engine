#pragma once

#include "ytmusic.h"

#include <QElapsedTimer>
#include <QQueue>
#include <QTimer>
#include <QWidget>
#include <functional>

class ChatText;
class QLabel;
class QPushButton;

// A live stream's chat over the list beside the video (1.8.7, Batin): read
// only, as the comments are; writing would need a Google account. Asked for
// only while it is open and on screen.
class LiveChatView : public QWidget {
public:
    explicit LiveChatView(QWidget *parent = nullptr);

    std::function<void(const QString &videoId, std::function<void(QString token)>)> fetchStart;
    std::function<void(const QString &token, std::function<void(ytmusic::ChatPage)>)> fetchMore;

    void setVideo(const QString &videoId);   // empty: not a stream, nothing shown
    QString video() const { return m_video; }
    void setOpen(bool open);     // closed, all of it goes; the video's bar has the button that brings it back
    bool isOpen() const { return m_open; }
    std::function<void()> onOpenChanged;
    void setRoom(int height);   // the picture's height beside it; 0: not beside it

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void fit();
    void placeNewest();
    void poll();
    void drip();
    void say(const QString &status);

    QLabel *m_heading;
    QLabel *m_status;
    QPushButton *m_toggle;
    QPushButton *m_newest;
    ChatText *m_text;
    QString m_video;
    QString m_token;
    QQueue<ytmusic::ChatMessage> m_waiting;
    QTimer m_pollTimer;
    QTimer m_dripTimer;
    int m_room = 0;
    bool m_open = true;
    bool m_busy = false;
    bool m_first = true;
    int m_failed = 0;
    int m_generation = 0;   // answers for an older stream are dropped
};
