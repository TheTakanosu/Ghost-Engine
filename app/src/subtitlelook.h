#pragma once

#include <QColor>
#include <QList>
#include <QPair>
#include <QString>
#include <QWidget>

#include <functional>

// How subtitles look (Batin, 2026-12-24): kept in mpv.conf as mpv's own
// sub-* options, so a video opened outside the app has them too. Untouched,
// nothing is written and mpv's own look stays.
namespace sublook {

struct Look {
    QString font;            // empty: mpv's own
    double size = 1.0;       // sub-scale
    QColor color = Qt::white;
    int opacity = 100;       // of the text, percent
    int box = 0;             // the background behind the words, percent; 0: none
    int outline = 2;         // around the words without a background: 0 none, 1 thin, 2 mpv's own
    int side = 0;            // sub-align-x: -1 left, 0 middle, 1 right
    int position = 100;      // sub-pos: 100 the bottom; 0: from the top down (sub-align-y)
};

Look load();
// Written to mpv.conf; what is mpv's own is taken out of it.
void save(const Look &look);
// The options with a value each, for an mpv that is open.
QList<QPair<QString, QString>> options(const Look &look);
Look youTube();

// Two lines as the video would show them, on a small picture. Dragged by
// the mouse they go where they are wanted: up and down anywhere, sideways to
// the left, the middle or the right, as mpv has them (Batin, 2026-12-25).
class Preview : public QWidget {
public:
    explicit Preview(QWidget *parent = nullptr);
    void show(const Look &look);
    std::function<void(int side, int position)> onMoved;   // let go there

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QRectF frame() const;
    QFont font() const;
    QRectF words() const;   // where the lines stand
    Look m_look;
    bool m_held = false;
    bool m_moved = false;
    QPointF m_grip;         // from the words' bottom middle to the mouse
};

} // namespace sublook
