#pragma once

#include <QPixmap>
#include <QWidget>
#include <QSet>
#include <functional>

class QListWidget;
class QTimer;
class QListWidgetItem;
class QPushButton;

// Spotify's queue, at the right where the now playing view is (Batin,
// 2026-12-05): two tabs. Queue: what plays now, what was queued (Add to
// queue, Play next), then the rest of the list. Recently played: the last
// plays from the listening history. The app fills it; this only shows it
// and says what was clicked.
//
// As Spotify's and as a list page here (Miras, 2026-12-06): a click picks a
// row, Ctrl and Shift pick more, Ctrl+A all; a double click plays. Picked
// rows are dragged to a new place (into Next in queue they become queued,
// below it they leave the queue) and Delete takes them out of what plays.
class QueuePanel : public QWidget {
public:
    struct Row {
        enum Kind { Header, Song } kind = Song;
        QString title;
        QString artist;      // a Header's: its button ("Clear queue"), if any
        QPixmap cover;
        int index = -1;      // the place in mpv's list (Queue) or in the history (Recently played)
        qint64 id = 0;       // mpv's entry id (Queue): picked rows stay picked when the list is filled again
        bool playing = false;
        bool queued = false;      // added with Add to queue / Play next
        bool suggested = false;   // added by Autoplay or Recommended
    };

    explicit QueuePanel(QWidget *parent = nullptr);

    void setQueue(const QList<Row> &rows);
    void setRecent(const QList<Row> &rows);
    bool recentShown() const { return m_recentShown; }

    std::function<void()> onClose;
    std::function<void()> onTab;   // the other tab chosen: fill it
    std::function<void()> onClearQueue;
    std::function<void()> onSaveQueue;     // "Save as playlist", on Now playing's heading
    std::function<void(int index)> onPlay;          // a Queue row: play that place
    // Picked Queue rows (mpv places, top to bottom) put before the place
    // `before` (the list's length: at the end); `queued`: dropped into Next
    // in queue rather than below it.
    std::function<void(const QList<int> &indices, int before, bool queued)> onMove;
    std::function<void(const QList<int> &indices)> onRemove;   // Queue rows taken out of what plays
    std::function<void(int index)> onPlayRecent;    // a Recently played row
    std::function<void(const QList<int> &indices)> onQueueRecent;
    std::function<void(int index, bool recent)> onArtist;
    std::function<void(int index, bool recent)> onNever;   // "Don't play this song"
    std::function<void(int index, bool recent)> onNeverArtist;   // "Don't play this artist"

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void showTab(bool recent);
    void fill(const QList<Row> &rows);
    void menuFor(QListWidgetItem *item, const QPoint &global);
    QList<int> pickedRows() const;          // places in the shown rows, top to bottom
    void pickedChanged();
    void removePicked();
    // Dragging picked Queue rows: the gap they would drop into, as the row
    // they would go before (rows.size(): after the last).
    int gapAt(int y) const;
    void showGap(int gap);
    void drop(int gap);
    void endDrag();
    void slideToTop(int row);                // the double-clicked row rises to Now playing

    QPushButton *m_queueTab;
    QPushButton *m_recentTab;
    QListWidget *m_list;
    QList<Row> m_queue;
    QList<Row> m_recent;
    bool m_recentShown = false;
    QSet<qint64> m_pickedIds;      // Queue rows picked, by mpv id
    QSet<int> m_pickedRecent;      // Recently played rows picked, by history place
    bool m_filling = false;
    QPoint m_pressAt;
    int m_pressRow = -1;
    bool m_dragging = false;
    int m_gap = -1;
    QWidget *m_gapLine = nullptr;
    QTimer *m_dragScroll = nullptr;
    int m_scrollStep = 0;
    int m_lastY = 0;
};
