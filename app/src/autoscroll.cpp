#include "autoscroll.h"

#include "shortcuts.h"
#include "tabs.h"
#include "theme.h"

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QCursor>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QScrollBar>
#include <QWidget>

#include <cmath>

namespace {

constexpr int kDead = 10;       // px around the mark where nothing moves
constexpr int kSize = 30;       // the mark's width and height

// The round mark left where the wheel was clicked, with the arrow of the
// way the page is going lit.
class Mark : public QWidget {
public:
    Mark()
        : QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowTransparentForInput |
                               Qt::NoDropShadowWindowHint)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFixedSize(kSize, kSize);
    }
    void setWay(int way)
    {
        if (way != m_way) {
            m_way = way;
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF round = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        p.setPen(QPen(QColor(255, 255, 255, 170), 1.5));
        p.setBrush(QColor(24, 24, 27, 215));
        p.drawEllipse(round);
        const QPointF c = round.center();
        const auto arrow = [&](int dir) {
            QPainterPath path;
            const qreal tip = c.y() + dir * 9.5, base = c.y() + dir * 4;
            path.moveTo(c.x(), tip);
            path.lineTo(c.x() - 4.5, base);
            path.lineTo(c.x() + 4.5, base);
            path.closeSubpath();
            p.setPen(Qt::NoPen);
            p.setBrush(m_way == dir ? theme::accent() : QColor(255, 255, 255, m_way ? 110 : 220));
            p.drawPath(path);
        };
        arrow(-1);
        arrow(1);
        p.setBrush(QColor(255, 255, 255, 220));
        p.drawEllipse(c, 1.8, 1.8);
    }

private:
    int m_way = 0;   // -1 up, 1 down, 0 at rest
};

} // namespace

std::function<bool(QWidget *, QMouseEvent *)> AutoScroll::taken;

AutoScroll::AutoScroll(QObject *parent) : QObject(parent)
{
    m_tick.setTimerType(Qt::PreciseTimer);
    connect(&m_tick, &QTimer::timeout, this, &AutoScroll::step);
    qApp->installEventFilter(this);
}

AutoScroll::~AutoScroll()
{
    stop();
}

QAbstractScrollArea *AutoScroll::areaFor(QWidget *widget, const QPoint &global) const
{
    // The nearest thing up from the click that has somewhere to scroll; an
    // inner list that fits passes it on to the page around it.
    for (QWidget *w = widget; w; w = w->parentWidget()) {
        if (dynamic_cast<TabStrip *>(w))
            return nullptr;   // a tab's middle click closes it
        if (auto *area = qobject_cast<QAbstractScrollArea *>(w)) {
            const QScrollBar *bar = area->verticalScrollBar();
            if (bar && bar->maximum() > bar->minimum())
                return area;
        }
        if (w->isWindow())
            break;
    }
    // The page's own margin beside a list is no part of the list: the one
    // it runs along, a finger's width away (Batin, 2026-12-19: left of the
    // videos the wheel did nothing).
    const int reach = qRound(28 * theme::zoom());
    for (QAbstractScrollArea *area : widget->window()->findChildren<QAbstractScrollArea *>()) {
        const QScrollBar *bar = area->verticalScrollBar();
        if (!area->isVisible() || !bar || bar->maximum() <= bar->minimum())
            continue;
        const QRect r(area->mapToGlobal(QPoint()), area->size());
        if (r.adjusted(-reach, 0, reach, 0).contains(global) && !r.contains(global))
            return area;
    }
    return nullptr;
}

namespace {

// Whether a widget is in a list (an item view): those take the middle button
// for a press like any other, and a list a press was made in drags its
// selected rows when the mouse then moves with a button held.
bool inItemView(QObject *watched)
{
    if (!watched->isWidgetType())
        return false;
    for (QWidget *w = static_cast<QWidget *>(watched); w; w = w->parentWidget()) {
        if (dynamic_cast<TabStrip *>(w))
            return false;
        if (qobject_cast<QAbstractItemView *>(w))
            return true;
        if (w->isWindow())
            break;
    }
    return false;
}

} // namespace

bool AutoScroll::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    if (shortcuts::capturing())
        return false;   // the wheel may be the click being picked
    // The middle button never reaches a list: a quick second click came as a
    // double-click, which a list takes as a press, and moving the mouse with
    // the wheel held then dragged the song under it to another place
    // (Batin, 2026-12-05). Its moves while held do not reach one either: a
    // list drags the rows of its last press whatever button is down.
    if (type == QEvent::MouseMove) {
        const Qt::MouseButtons held = static_cast<QMouseEvent *>(event)->buttons();
        if ((held & Qt::MiddleButton) && !(held & (Qt::LeftButton | Qt::RightButton))) {
            if (m_area && !m_moved && (QCursor::pos() - m_origin).manhattanLength() > kDead * 2)
                m_moved = true;
            if (inItemView(watched))
                return true;
        }
    }
    if (!m_area) {
        const bool middle = (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick ||
                             type == QEvent::MouseButtonRelease) &&
                            static_cast<QMouseEvent *>(event)->button() == Qt::MiddleButton;
        if (!middle)
            return false;
        if (type != QEvent::MouseButtonRelease) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (taken && watched->isWidgetType() && taken(static_cast<QWidget *>(watched), mouse))
                return true;
            if (QAbstractScrollArea *area = watched->isWidgetType() ? areaFor(static_cast<QWidget *>(watched), mouse->globalPosition().toPoint()) : nullptr) {
                start(area, mouse->globalPosition().toPoint());
                return true;
            }
        }
        return inItemView(watched);
    }

    switch (type) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
        // Any click ends it, and does nothing else (as in a browser).
        stop();
        return true;
    case QEvent::MouseButtonRelease:
        if (static_cast<QMouseEvent *>(event)->button() == Qt::MiddleButton) {
            // Held and dragged: it scrolled while held, and stops now.
            if (m_moved && m_pressed.elapsed() > 300)
                stop();
            return true;
        }
        return false;
    case QEvent::MouseMove:
        if (!m_moved && (QCursor::pos() - m_origin).manhattanLength() > kDead * 2)
            m_moved = true;
        return false;
    case QEvent::ShortcutOverride:
        // Escape is also a shortcut of the app's (leaving full screen),
        // which would take it before any key press arrives.
        if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            stop();
            event->accept();
            return true;
        }
        return false;
    case QEvent::KeyPress:
        stop();
        return static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape;
    case QEvent::Wheel:
    case QEvent::ApplicationDeactivate:
        stop();
        return false;
    default:
        return false;
    }
}

void AutoScroll::start(QAbstractScrollArea *area, const QPoint &global)
{
    m_area = area;
    m_origin = global;
    m_carry = 0;
    m_moved = false;
    m_pressed.start();
    m_clock.start();
    auto *mark = new Mark;
    m_mark = mark;
    mark->move(global - QPoint(kSize / 2, kSize / 2));
    mark->show();
    QApplication::setOverrideCursor(Qt::SizeVerCursor);
    const QScreen *screen = area->screen();
    const qreal hz = screen && screen->refreshRate() > 1 ? screen->refreshRate() : 60;
    m_tick.start(qMax(2, int(1000 / hz)));
}

void AutoScroll::stop()
{
    const bool was = m_tick.isActive();
    m_tick.stop();
    m_area = nullptr;
    if (m_mark)
        m_mark->deleteLater();
    m_mark = nullptr;
    if (was)
        QApplication::restoreOverrideCursor();
}

void AutoScroll::step()
{
    if (!m_area || !m_area->isVisible()) {
        stop();
        return;
    }
    const qreal dt = m_clock.restart() / 1000.0;
    const int dy = QCursor::pos().y() - m_origin.y();
    const int way = dy > kDead ? 1 : dy < -kDead ? -1 : 0;
    if (auto *mark = static_cast<Mark *>(m_mark.data()))
        mark->setWay(way);
    if (!way) {
        m_carry = 0;
        return;
    }
    // Pixels a second: gentle near the mark, quick far from it.
    const qreal d = std::abs(dy) - kDead;
    const qreal speed = d * 4 + d * d * 0.04;
    m_carry += way * speed * dt;
    const int move = int(m_carry);
    m_carry -= move;
    if (move) {
        QScrollBar *bar = m_area->verticalScrollBar();
        bar->setValue(bar->value() + move);
    }
}
