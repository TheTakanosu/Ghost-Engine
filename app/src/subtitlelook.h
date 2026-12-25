#pragma once

#include <QColor>
#include <QList>
#include <QPair>
#include <QString>
#include <QWidget>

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
    int position = 100;      // sub-pos: 100 the bottom; 0: from the top down (sub-align-y)
};

Look load();
// Written to mpv.conf; what is mpv's own is taken out of it.
void save(const Look &look);
// The options with a value each, for an mpv that is open.
QList<QPair<QString, QString>> options(const Look &look);
Look youTube();

// Two lines as the video would show them, on a small picture.
class Preview : public QWidget {
public:
    explicit Preview(QWidget *parent = nullptr);
    void show(const Look &look);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    Look m_look;
};

} // namespace sublook
