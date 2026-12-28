#include "fadingmenu.h"

#include <QAbstractButton>
#include <QApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QHash>
#include <QMouseEvent>
#include <QTimer>
#include <QVariantAnimation>

#include <windows.h>
#include <dwmapi.h>

namespace {

struct Leaving {
    QPointer<QLabel> picture;
    QPointer<QWidget> opener;
};
QList<Leaving> g_leaving;

QLabel *pictureOf(QWidget *menu);
void fade(QLabel *left, QWidget *opener);

QVariantAnimation *fadeOf(const Leaving &l) { return l.picture ? l.picture->findChild<QVariantAnimation *>() : nullptr; }

// What was last pressed or let go, anywhere in the app.
class Hand : public QObject {
public:
    static Hand &self()
    {
        static Hand *hand = [] { auto *h = new Hand; h->setParent(qApp); qApp->installEventFilter(h); return h; }();
        return *hand;
    }
    // The button whose click this is, or nullptr.
    QWidget *clicking() const { return m_since.isValid() && m_since.elapsed() < 250 ? m_button.data() : nullptr; }
    bool justUsed() const { return m_used.isValid() && m_used.elapsed() < 100; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const auto type = event->type();
        if (auto *menu = qobject_cast<QMenu *>(watched); menu && !dynamic_cast<FadingMenu *>(menu))
            qtsOwn(menu, type);
        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease || type == QEvent::KeyPress ||
            type == QEvent::MouseButtonDblClick)
            m_used.start();
        if ((type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease && type != QEvent::MouseButtonDblClick) ||
            !watched->isWidgetType() || static_cast<QMouseEvent *>(event)->button() != Qt::LeftButton)
            return false;
        for (const Leaving &l : std::as_const(g_leaving))
            if (l.opener == watched)
                if (auto *fade = fadeOf(l))
                    fade->setPaused(type != QEvent::MouseButtonRelease);
        if (type == QEvent::MouseButtonRelease) {
            m_button = qobject_cast<QAbstractButton *>(watched);
            m_since.start();
        }
        return false;
    }

private:
    // Qt's own menu over words that can be copied (a comment, a text box) was
    // the one that still went at once. Nothing is told before it hides, so its
    // picture lies under it all along, the same to the eye, and is what fades.
    void qtsOwn(QMenu *menu, QEvent::Type type)
    {
        if (type == QEvent::Show && menu->isWindow() && menu->parentWidget() && !m_under.contains(menu)) {
            QLabel *left = pictureOf(menu);
            left->setPixmap(menu->grab());
            left->setWindowOpacity(1.0);
            m_under.insert(menu, left);
        } else if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease || type == QEvent::KeyPress) {
            if (QLabel *left = m_under.value(menu))
                left->setPixmap(menu->grab());   // with the row it goes by
        } else if (type == QEvent::Hide) {
            if (QLabel *left = m_under.take(menu))
                fade(left, nullptr);
        }
    }

    QHash<QObject *, QPointer<QLabel>> m_under;
    QPointer<QWidget> m_button;
    QElapsedTimer m_since, m_used;
};

QLabel *pictureOf(QWidget *menu)
{
    // Not the menu it is in: that one is gone before the picture is.
    QWidget *owner = menu->parentWidget();
    while (qobject_cast<QMenu *>(owner))
        owner = owner->parentWidget();
    auto *left = new QLabel(owner, Qt::ToolTip | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint |
                                                      Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
    left->setAttribute(Qt::WA_TranslucentBackground);
    left->setAttribute(Qt::WA_ShowWithoutActivating);
    left->setStyleSheet(QStringLiteral("QLabel { background: transparent; border: none; padding: 0; }"));
    left->setGeometry(menu->geometry());
    left->setWindowOpacity(0.0);
    left->show();
    return left;
}

void fadeAway(QWidget *menu, QLabel *left, QWidget *opener)
{
    left->setPixmap(menu->grab());
    left->setGeometry(menu->geometry());
    left->repaint();
    left->setWindowOpacity(1.0);
    DwmFlush();   // on the screen before the menu leaves it
    fade(left, opener);
}

void fade(QLabel *left, QWidget *opener)
{
    auto *fade = new QVariantAnimation(left);
    fade->setDuration(160);
    fade->setStartValue(1.0);
    fade->setEndValue(0.0);
    fade->setEasingCurve(QEasingCurve::OutQuad);   // seen to answer at once
    // Back towards what it came from: up, or down for one above its button.
    const QPoint at = left->pos();
    const int way = opener && opener->mapToGlobal(QPoint()).y() > at.y() ? 1 : -1;
    QObject::connect(fade, &QVariantAnimation::valueChanged, left, [left, at, way](const QVariant &v) {
        left->setWindowOpacity(v.toDouble());
        left->move(at + QPoint(0, way * qRound(6 * (1.0 - v.toDouble()))));
    });
    QObject::connect(fade, &QVariantAnimation::finished, left, &QObject::deleteLater);
    fade->start();
    g_leaving.removeIf([](const Leaving &l) { return !l.picture; });
    g_leaving << Leaving{left, opener};
}

} // namespace

void FadingMenu::watch()
{
    Hand::self();   // made with the first menu, it had missed the click that opened it
}

FadingMenu::~FadingMenu()
{
    delete m_picture;
}

QMenu *FadingMenu::addFading(const QString &title)
{
    auto *menu = new FadingMenu(this);
    menu->m_inside = true;
    menu->setTitle(title);
    addMenu(menu);
    return menu;
}

void FadingMenu::setVisible(bool visible)
{
    if (!visible && isVisible()) {
        if (!m_inside || Hand::self().justUsed())
            fadeAway(this, m_picture ? m_picture.data() : pictureOf(this), property("opener").value<QWidget *>());
        else
            delete m_picture;
        m_picture = nullptr;   // goes by itself
    }
    if (visible && !isVisible()) {
        if (!m_inside && !property("opener").isValid())
            if (QWidget *button = Hand::self().clicking())
                setProperty("opener", QVariant::fromValue<QWidget *>(button));
        if (QWidget *opener = property("opener").value<QWidget *>())
            for (const Leaving &l : std::as_const(g_leaving))
                if (l.opener == opener && l.picture) {
                    if (auto *fade = fadeOf(l))
                        fade->stop();
                    QTimer::singleShot(60, l.picture.data(), &QObject::deleteLater);
                }
        // Before the menu: a window shown over an open menu closed it.
        if (!m_picture)
            m_picture = pictureOf(this);
    }
    QMenu::setVisible(visible);
}
