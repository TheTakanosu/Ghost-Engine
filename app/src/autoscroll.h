#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QTimer>

#include <functional>

class QAbstractScrollArea;
class QMouseEvent;
class QWidget;

// Scrolling with the middle button, as browsers do (a friend of Batin's
// asked, 2026-12-05): a click of the wheel on anything that scrolls puts a
// mark there; the farther the mouse goes above or below it, the faster the
// page moves that way. Another click (any button), Escape or the wheel stops
// it. Held down and dragged instead, it scrolls while held and stops on
// release. One filter on the whole app, so every page that scrolls has it.
// Tabs keep their middle click (close).
class AutoScroll : public QObject {
public:
    explicit AutoScroll(QObject *parent = nullptr);
    ~AutoScroll() override;

    // Asked first about a press of the wheel: true, and the press was for
    // what is under it (a video's card: a new tab), not for scrolling.
    static std::function<bool(QWidget *, QMouseEvent *)> taken;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QAbstractScrollArea *areaFor(QWidget *widget, const QPoint &global) const;
    void start(QAbstractScrollArea *area, const QPoint &global);
    void stop();
    void step();

    QPointer<QAbstractScrollArea> m_area;
    QPointer<QWidget> m_mark;
    QPoint m_origin;
    QTimer m_tick;
    QElapsedTimer m_clock;     // since the last step: the speed is per second
    QElapsedTimer m_pressed;   // since the middle press that started it
    qreal m_carry = 0;         // the part of a pixel not moved yet
    bool m_moved = false;      // the mouse left the dead zone while held
    int m_shape = -1;          // the cursor shown: up, down or both
};
