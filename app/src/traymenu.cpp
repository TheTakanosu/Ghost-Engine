#include "lang.h"
#include "traymenu.h"
#include "theme.h"

#include "icons.h"

#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

#include <windows.h>

namespace {

QFrame *line()
{
    auto *rule = new QFrame;
    rule->setFixedHeight(1);
    theme::style(rule, "background: @lineSoft; border: none;");
    return rule;
}

// A row of the menu: the whole width is the button, lit on hover.
QPushButton *row(const QString &label)
{
    auto *button = new QPushButton(label);
    button->setCursor(Qt::PointingHandCursor);
    theme::style(button, 
        "QPushButton { text-align: left; padding: 0 12px; min-height: 28px; max-height: 28px; border: none;"
        " border-radius: 5px; background: transparent; color: @text; font-size: 9pt; font-weight: 400; }"
        "QPushButton:hover { background: @raised; }");
    return button;
}

// The playback buttons, drawn by the app's own icon painter: glyphs from an
// icon font came out as dots in this popup.
icons::IconButton *glyph(icons::Icon icon, const QString &tip)
{
    auto *button = new icons::IconButton(icon, 26, tip);
    button->setColors(theme::c().textSoft, theme::c().strong);
    theme::whenChanged(button, [button] { button->setColors(theme::c().textSoft, theme::c().strong); });
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

// The tick by "Keep running in the tray", drawn for the same reason.
QPixmap tickMark(qreal dpr)
{
    QPixmap mark(QSize(12, 12) * dpr);
    mark.setDevicePixelRatio(dpr);
    mark.fill(Qt::transparent);
    QPainter p(&mark);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(theme::c().text, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(QPolygonF{{2.0, 6.4}, {4.8, 9.0}, {10.0, 3.2}});
    return mark;
}

} // namespace

TrayMenu::TrayMenu(QWidget *parent) : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(232);

    m_now = new QLabel;
    theme::style(m_now, "color: @dim; font-size: 8.5pt; background: transparent; padding: 0 12px;");
    m_now->setMinimumWidth(0);

    auto *previous = glyph(icons::Icon::Previous, T("Previous"));
    m_pause = glyph(icons::Icon::Pause, T("Pause"));
    auto *next = glyph(icons::Icon::Next, T("Next"));
    auto *controls = new QHBoxLayout;
    controls->setContentsMargins(7, 0, 7, 0);
    controls->setSpacing(0);
    controls->addWidget(previous);
    controls->addWidget(m_pause);
    controls->addWidget(next);
    controls->addStretch();

    auto *open = row(T("Open Ghost Engine"));
    auto *keep = row(T("Keep running in the tray"));
    keep->setToolTip(T("Closing the window keeps Ghost Engine and the music going here."));
    m_keepTick = new QLabel;
    m_keepTick->setPixmap(tickMark(devicePixelRatioF()));
    m_keepTick->setStyleSheet("background: transparent;");
    m_keepTick->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *tickRow = new QHBoxLayout(keep);
    tickRow->setContentsMargins(0, 0, 12, 0);
    tickRow->addStretch();
    tickRow->addWidget(m_keepTick);
    auto *updates = row(T("Check for updates..."));
    auto *thanks = row(T("Thanks to..."));
    auto *quit = row(T("Quit Ghost Engine"));

    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(5, 8, 5, 5);
    box->setSpacing(0);
    box->addWidget(m_now);
    box->addSpacing(3);
    box->addLayout(controls);
    box->addSpacing(4);
    for (QWidget *w : std::initializer_list<QWidget *>{line(), open, keep, line(), updates, thanks, line(), quit}) {
        if (qobject_cast<QFrame *>(w)) {   // a rule, with air either side
            box->addSpacing(5);
            box->addWidget(w);
            box->addSpacing(5);
        } else {
            box->addWidget(w);
        }
    }

    // Each closes the menu first, as a menu does.
    const auto act = [this](QAbstractButton *button, std::function<void()> TrayMenu::*what, bool closes) {
        connect(button, &QAbstractButton::clicked, this, [this, what, closes] {
            if (closes)
                hide();
            if (this->*what)
                (this->*what)();
        });
    };
    act(previous, &TrayMenu::onPrevious, false);
    act(m_pause, &TrayMenu::onPlayPause, false);
    act(next, &TrayMenu::onNext, false);
    act(open, &TrayMenu::onOpen, true);
    act(updates, &TrayMenu::onCheckUpdates, true);
    act(thanks, &TrayMenu::onThanks, true);
    act(quit, &TrayMenu::onQuit, true);
    connect(keep, &QPushButton::clicked, this, [this] {
        setKeepRunning(!m_keepRunning);
        if (onKeepRunning)
            onKeepRunning(m_keepRunning);
    });
    setNowPlaying(QString(), QString(), true);
}

void TrayMenu::setNowPlaying(const QString &title, const QString &artist, bool paused)
{
    const QString shown = title.isEmpty() ? T("Nothing playing")
                                          : (artist.isEmpty() ? title : title + QStringLiteral(" · ") + artist);
    m_now->setToolTip(title.isEmpty() ? QString() : shown);
    m_now->setText(m_now->fontMetrics().elidedText(shown, Qt::ElideRight, width() - 10 - 24));
    m_pause->setIcon(paused ? icons::Icon::Play : icons::Icon::Pause);
    m_pause->setToolTip(paused ? T("Play") : T("Pause"));
}

void TrayMenu::setKeepRunning(bool on)
{
    m_keepRunning = on;
    m_keepTick->setVisible(on);
}

void TrayMenu::popupAt(const QPoint &cursor)
{
    m_keepTick->setPixmap(tickMark(devicePixelRatioF()));   // in the theme's text colour
    adjustSize();
    // Up and to the left of the cursor, the way Windows opens a tray menu,
    // then pulled inside the screen whatever side the taskbar is on.
    const QScreen *screen = QGuiApplication::screenAt(cursor);
    const QRect room = screen ? screen->availableGeometry() : QRect(cursor - QPoint(1000, 1000), QSize(2000, 2000));
    QPoint at = cursor - QPoint(width(), height());
    at.setX(qBound(room.left() + 4, at.x(), room.right() - width() - 4));
    at.setY(qBound(room.top() + 4, at.y(), room.bottom() - height() - 4));
    move(at);
    show();
    raise();
    // A tray click leaves the taskbar in front. Windows asks a tray menu to
    // come forward itself (as it does of TrackPopupMenu), so that it takes the
    // keyboard and closes on a click anywhere else; the click gave the right.
    SetForegroundWindow(reinterpret_cast<HWND>(winId()));
    activateWindow();
}

void TrayMenu::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(theme::c().line, 1));
    p.setBrush(theme::c().popup);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 9, 9);
}
