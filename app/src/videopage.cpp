#include <algorithm>
#include "fadingmenu.h"
#include "elidedlabel.h"
#include "videopage.h"

#include "commentsview.h"
#include "livechat.h"

#include "icons.h"
#include "theme.h"
#include "tiles.h"
#include "volumescale.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QClipboard>
#include <QGuiApplication>
#include <QApplication>
#include <QDialog>
#include <QSet>
#include <QElapsedTimer>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLinearGradient>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QFile>
#include <QDir>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QScreen>
#include <QScrollBar>
#include <QSlider>
#include <QWidgetAction>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QWindow>

#include <cmath>
#include <QLocale>

#include <windows.h>
#include <dwmapi.h>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

// Steps of the seek bar: fine enough to land on a second in a long video.
constexpr int kSeekSteps = 10000;

namespace {

constexpr int kSideWidth = 400;          // the list on the right
constexpr int kTargetRole = Qt::UserRole + 40;
constexpr int kNowRole = Qt::UserRole + 41;
constexpr int kCollapsedLines = 3;       // of the description, before "...more"
const int kHeights[] = {0, 2160, 1440, 1080, 720, 480, 360};
const double kSpeeds[] = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 3.0};
const QColor kGlyph(236, 236, 241);

QString clock(double seconds)
{
    if (seconds < 0)
        return QStringLiteral("--:--");
    const int s = int(seconds);
    return s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'))
                     : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

// The description as YouTube shows it: links, timestamps that jump the
// video there, and hashtags, all clickable.
QString linkify(const QString &text)
{
    static const QRegularExpression re(
        QStringLiteral(R"((https?://[^\s<]+)|(?<![\w:])((?:\d{1,2}:)?\d{1,2}:\d{2})(?![\w:])|(?<![\w&/])(#[\p{L}\p{N}_]+))"),
        QRegularExpression::UseUnicodePropertiesOption);
    const QString escaped = text.toHtmlEscaped();
    QString out;
    qsizetype last = 0;
    auto it = re.globalMatch(escaped);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += escaped.mid(last, m.capturedStart() - last);
        if (!m.captured(1).isEmpty()) {
            out += QStringLiteral("<a href=\"%1\">%1</a>").arg(m.captured(1));
        } else if (!m.captured(2).isEmpty()) {
            int seconds = 0;
            for (const QString &part : m.captured(2).split(':'))
                seconds = seconds * 60 + part.toInt();
            out += QStringLiteral("<a href=\"seek:%1\">%2</a>").arg(seconds).arg(m.captured(2));
        } else {
            const QString tag = m.captured(3);
            out += QStringLiteral("<a href=\"https://www.youtube.com/hashtag/%1\">%2</a>").arg(tag.mid(1), tag);
        }
        last = m.capturedEnd();
    }
    out += escaped.mid(last);
    out.replace('\n', QStringLiteral("<br>"));
    return out;
}

// A window the app has put away stays away. Windows, or another program that
// hides every window and brings them back, could show it again behind Qt's
// back: the mini player's empty frame, its buttons working, stood over the
// video's own page (Batin, 2026-12-24). Qt marks a window visible before it
// shows it, so its own showing is never stopped.
static void keepPutAway(const QWidget *w, void *message)
{
    const MSG *msg = static_cast<MSG *>(message);
    if (msg->message == WM_WINDOWPOSCHANGING && !w->isVisible())
        reinterpret_cast<WINDOWPOS *>(msg->lParam)->flags &= ~UINT(SWP_SHOWWINDOW);
}

// A see-through window of its own, kept over the picture by the main window
// that owns it: nothing the app paints can be on top of mpv's window.
class Floating : public QWidget {
public:
    Floating()
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
    }
    int corner = 12;   // the picture's, so nothing shows past its round corners

protected:
    bool nativeEvent(const QByteArray &, void *message, qintptr *) override
    {
        keepPutAway(this, message);
        return false;
    }
};

// The controls over the picture's bottom edge, on a shade that fades into
// the video, as YouTube's do.
class ControlsBar : public Floating {
public:
    std::function<void()> fit;   // its width or what is in it changed

protected:
    bool event(QEvent *event) override
    {
        const bool done = Floating::event(event);
        if (fit && (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest))
            fit();
        return done;
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath shape;
        shape.addRoundedRect(QRectF(rect()).adjusted(0, -corner, 0, 0), corner, corner);
        QLinearGradient shade(0, 0, 0, height());
        shade.setColorAt(0, QColor(0, 0, 0, 0));
        shade.setColorAt(0.4, QColor(0, 0, 0, 130));
        shade.setColorAt(1, QColor(0, 0, 0, 215));
        p.fillPath(shape, shade);
    }
};

// The timeline's picture over the seek line, with the time under it, as
// YouTube shows while the mouse is on its timeline.
class SeekPreview : public Floating {
public:
    QPixmap picture;
    QString time;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF frame(1, 1, width() - 2, height() - 26);
        QPainterPath round;
        round.addRoundedRect(frame, 8, 8);
        p.fillPath(round, QColor(0, 0, 0, 200));
        if (!picture.isNull()) {
            p.save();
            p.setClipPath(round);
            p.drawPixmap(frame, picture, QRectF(picture.rect()));
            p.restore();
        }
        p.setPen(QPen(QColor(255, 255, 255, 220), 1.5));
        p.drawPath(round);
        QFont f = font();
        f.setPointSizeF(9.5);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        const QFontMetrics fm(f);
        const int tw = fm.horizontalAdvance(time) + 16;
        const QRectF pill((width() - tw) / 2.0, height() - 22, tw, 20);
        QPainterPath back;
        back.addRoundedRect(pill, 10, 10);
        p.fillPath(back, QColor(0, 0, 0, 190));
        p.setPen(Qt::white);
        p.drawText(pill, Qt::AlignCenter, time);
    }
};

// The play button on a tab's cover: a dark disc, smaller than the glyph
// button was, and a triangle drawn in its optical middle (Batin,
// 2026-11-20: the disc too big, the glyph off centre).
class CoverPlayButton : public QPushButton {
public:
    explicit CoverPlayButton(QWidget *parent) : QPushButton(parent) { setAttribute(Qt::WA_Hover); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, underMouse() ? 190 : 140));
        p.drawEllipse(r);
        // The triangle's centre of mass at the disc's centre: its box is
        // moved right by a sixth of its width.
        const qreal h = r.height() * 0.36;
        const qreal w = h * 0.9;
        const QPointF c = r.center() + QPointF(w / 6, 0);
        QPainterPath tri;
        tri.moveTo(c.x() - w / 2, c.y() - h / 2);
        tri.lineTo(c.x() + w / 2, c.y());
        tri.lineTo(c.x() - w / 2, c.y() + h / 2);
        tri.closeSubpath();
        p.setBrush(Qt::white);
        p.drawPath(tri);
    }
};

// Over the middle of the picture when a video has ended: "Up next", the
// next video's name, the count, and its two buttons (children placed by
// hand). Painted here: a style sheet does not hold on these floating windows.
class UpNextCard : public Floating {
public:
    // One video counted down to (Autoplay on), or up to three to choose from,
    // side by side, as YouTube's end screen (Batin, 2026-12-23). Where three
    // do not fit, the first alone with its Play button.
    QVector<VideoPage::NextUp> videos;
    bool row = false;        // the three side by side
    int left = 0;            // seconds still to count; 0: no count
    QPushButton *play = nullptr;
    QPushButton *cancel = nullptr;
    QTimer tick;
    std::function<void(int)> picked;

    // As YouTube's (Batin, 2026-12-23: a small picture in a box at an odd
    // place): the count over a large picture, the name and the channel under
    // it, the buttons as wide as the picture together. The video behind is
    // dimmed by mpv, so the card has no box of its own.
    static constexpr int kCount = 28, kButtons = 36, kGap = 20;
    static int textTall() { return QFontMetrics(titleFont()).lineSpacing() * 2 + 26; }
    static int tall(int wide) { return kCount + wide * 9 / 16 + 12 + textTall() + 12 + kButtons; }
    static int rowTall(int wide) { return kCount + wide * 9 / 16 + 12 + textTall(); }
    static QFont titleFont()
    {
        QFont f = QApplication::font();
        f.setPointSizeF(12);
        f.setWeight(QFont::DemiBold);
        return f;
    }
    int shown() const { return row ? int(videos.size()) : qMin(1, int(videos.size())); }
    QRect picture(int i) const
    {
        const int n = qMax(1, shown());
        const int wide = (width() - (n - 1) * kGap) / n;
        return {i * (wide + kGap), kCount, wide, wide * 9 / 16};
    }
    // The video under the mouse: its picture, and in a row its words too.
    int at(const QPoint &point) const
    {
        for (int i = 0; i < shown(); ++i) {
            QRect r = picture(i);
            if (row)
                r.setBottom(height());
            if (r.contains(point))
                return i;
        }
        return -1;
    }
    void lay()
    {
        cancel->setVisible(!row && left > 0);
        play->setVisible(!row);
        const int y = height() - kButtons;
        if (cancel->isVisibleTo(this)) {
            const int half = (width() - 8) / 2;
            cancel->setGeometry(0, y, half, kButtons);
            play->setGeometry(width() - half, y, half, kButtons);
        } else {
            play->setGeometry(0, y, width(), kButtons);
        }
    }

protected:
    void resizeEvent(QResizeEvent *) override { lay(); }
    void mousePressEvent(QMouseEvent *event) override { m_pressed = at(event->position().toPoint()); }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const int i = at(event->position().toPoint());
        if (event->button() == Qt::LeftButton && i >= 0 && i == m_pressed && picked)
            picked(i);
        m_pressed = -1;
    }
    void mouseMoveEvent(QMouseEvent *event) override { light(at(event->position().toPoint())); }
    void leaveEvent(QEvent *) override { light(-1); }
    void hideEvent(QHideEvent *) override { light(-1); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.fillRect(rect(), QColor(0, 0, 0, 1));   // the mouse stays on the card between its parts
        QFont f = font();
        f.setPointSizeF(10);
        p.setFont(f);
        p.setPen(QColor(200, 200, 206));
        const QRect head(0, 0, width(), kCount - 6);
        const QString said = left > 0 ? QStringLiteral("Up next in ") : row ? QStringLiteral("Watch next") : QStringLiteral("Up next");
        p.drawText(head, Qt::AlignLeft | Qt::AlignVCenter, said);
        if (left > 0) {
            const int past = QFontMetrics(f).horizontalAdvance(said);
            f.setWeight(QFont::Bold);
            p.setFont(f);
            p.setPen(Qt::white);
            p.drawText(head.adjusted(past, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, QString::number(left));
        }
        for (int i = 0; i < shown(); ++i)
            paintVideo(p, videos[i], picture(i), row && i == m_over);
    }

private:
    void light(int i)
    {
        setCursor(i >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (m_over == i)
            return;
        m_over = i;
        update();
    }
    void paintVideo(QPainter &p, const VideoPage::NextUp &video, const QRect &pic, bool lit)
    {
        const QPixmap &cover = video.cover;
        QPainterPath round;
        round.addRoundedRect(QRectF(pic), 10, 10);
        p.save();
        p.setClipPath(round);
        if (!cover.isNull()) {
            const qreal scale = qMax(pic.width() / qreal(cover.width()), pic.height() / qreal(cover.height()));
            const QSizeF cut(pic.width() / scale, pic.height() / scale);
            p.drawPixmap(QRectF(pic), cover, QRectF(QPointF((cover.width() - cut.width()) / 2, (cover.height() - cut.height()) / 2), cut));
        } else {
            p.fillRect(pic, QColor(40, 40, 48));
        }
        p.restore();
        if (lit) {
            p.setPen(QPen(QColor(255, 255, 255, 230), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(pic).adjusted(1, 1, -1, -1), 9, 9);
        }
        if (!video.length.isEmpty()) {
            QFont tiny = font();
            tiny.setPointSizeF(9);
            tiny.setWeight(QFont::DemiBold);
            const QFontMetrics fm(tiny);
            const QRectF badge(pic.right() - fm.horizontalAdvance(video.length) - 16, pic.bottom() - fm.height() - 11,
                               fm.horizontalAdvance(video.length) + 10, fm.height() + 4);
            QPainterPath b;
            b.addRoundedRect(badge, 5, 5);
            p.fillPath(b, QColor(0, 0, 0, 200));
            p.setFont(tiny);
            p.setPen(Qt::white);
            p.drawText(badge, Qt::AlignCenter, video.length);
        }
        const QFontMetrics fm(titleFont());
        p.setFont(titleFont());
        p.setPen(Qt::white);
        const QRect box(pic.left(), pic.bottom() + 12, pic.width(), fm.lineSpacing() * 2);
        // Two lines, broken at words: cut until it fits them, with its "…".
        QString shown = video.title;
        const auto fits = [&](const QString &text) {
            return fm.boundingRect(QRect(0, 0, box.width(), 10000), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, text).height() <=
                   fm.lineSpacing() * 2;
        };
        for (QString left = video.title; !fits(shown) && left.contains(QLatin1Char(' '));) {
            left.truncate(left.lastIndexOf(QLatin1Char(' ')));
            shown = left + QStringLiteral("…");
        }
        p.drawText(box, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, shown);
        if (!video.channel.isEmpty()) {
            const int used = qMin(box.height(), fm.boundingRect(box, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, shown).height());
            QFont minor = font();
            minor.setPointSizeF(10);
            p.setFont(minor);
            p.setPen(QColor(170, 170, 176));
            const QFontMetrics sm(minor);
            p.drawText(QRect(pic.left(), box.top() + used + 3, pic.width(), sm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                       sm.elidedText(video.channel, Qt::ElideRight, pic.width()));
        }
    }

    int m_over = -1;
    int m_pressed = -1;
};

// A button of the Up next card: a pill, "Play now" the brighter one.
class CardButton : public QPushButton {
public:
    CardButton(const QString &text, bool strong, QWidget *parent) : QPushButton(text, parent), m_strong(strong)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath pill;
        pill.addRoundedRect(QRectF(rect()), height() / 2.0, height() / 2.0);
        const int base = m_strong ? 78 : 38;
        const int up = isDown() ? 30 : underMouse() ? 18 : 0;
        p.fillPath(pill, QColor(base + up, base + up, base + up + 2, 245));
        QFont f = font();
        f.setPointSizeF(10);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(rect(), Qt::AlignCenter, text());
    }

private:
    bool m_strong;
};

// Laid over the visible part of the picture. Its corners are the page's
// colour, cut round with antialiasing (the window region under it can only
// cut in whole pixels, which left a stair of black dots). The rest is all
// but clear, so the mouse comes here rather than to mpv: a click pauses, a
// double click goes full screen, the wheel scrolls the page, as on YouTube.
class CornerMask : public Floating {
public:
    QRect picture;             // the whole picture, in this window's coordinates
    std::function<void()> clicked;
    std::function<void()> doubleClicked;
    std::function<void(QWheelEvent *)> wheeled;
    // What lies on the picture (its controls, the up next card), put back
    // over it after a click: Windows lifts the window clicked to the top,
    // and the mask then lay over the controls and took their clicks. After
    // a menu (1x, 1080p) closed by a click on the picture, the button stayed
    // lit and a click on it paused the video instead (Batin, 2026-12-07).
    std::function<void()> keepOthersOver;

    void reshape() { update(); }
    // The video page has just come up, opened by a double-click on a list:
    // that click's release, handled once the page was built, landed on the
    // picture and paused the video before it had started (Qt makes up the
    // press it never saw, so checking for one was not enough).
    // A click made there since is one: it was lost too, and a paused video
    // back from the mini player took two (Batin, 2026-12-28). Qt's made-up
    // press comes with the button already up.
    void ignoreOpeningClick() { m_opened.start(); }
    // A menu closed by a click beside it: that click is the menu's.
    void ignoreClicksBriefly() { m_quiet.start(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(0, 0, 0, 1));
        if (corner <= 0)
            return;
        QPainterPath outside;
        outside.addRect(QRectF(rect()));
        QPainterPath shape;
        shape.addRoundedRect(QRectF(picture.isEmpty() ? rect() : picture), corner, corner);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillPath(outside.subtracted(shape), theme::panel());   // the panel the page sits on
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        QWidget::mousePressEvent(event);
        m_real = GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000;
        m_swallow = isQuiet();   // its release too, however long it is held
        if (keepOthersOver)
            QTimer::singleShot(0, this, [this] { if (keepOthersOver) keepOthersOver(); });
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (keepOthersOver)
            QTimer::singleShot(0, this, [this] { if (keepOthersOver) keepOthersOver(); });
        const bool quiet = isQuiet() || m_swallow;
        m_swallow = m_real = false;
        if (event->button() == Qt::LeftButton && !quiet && !m_double && clicked)
            clicked();
        m_double = false;
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        m_double = true;
        if (doubleClicked && !isQuiet())
            doubleClicked();
    }
    void wheelEvent(QWheelEvent *event) override
    {
        if (wheeled)
            wheeled(event);
    }

private:
    bool isQuiet() const
    {
        return (m_quiet.isValid() && m_quiet.elapsed() < 600) || (!m_real && m_opened.isValid() && m_opened.elapsed() < 600);
    }
    QElapsedTimer m_quiet, m_opened;
    bool m_real = false;   // the press down now was made by the mouse, here
    bool m_double = false;
    bool m_swallow = false;
};

// The mini player: a note window of its own, so it can be dragged
// anywhere on the screen. mpv's surface is moved into it; Windows 11
// rounds its corners smoothly. Its face, a window of its own on top,
// moves with it.
class MiniWindow : public QWidget {
public:
    MiniWindow() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus)
    {
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAutoFillBackground(true);
        QPalette p = palette();
        p.setColor(QPalette::Window, Qt::black);
        setPalette(p);
    }
    QWidget *face = nullptr;
    double aspect = 16.0 / 9.0;
    bool pinned = false;
    std::function<void(const QSize &)> resized;

    // While its edges are dragged, mpv draws each new size a moment late and
    // the corner being pulled showed black. For the drag, mpv's window steps
    // aside and a still of the picture, stretched with the window, stands in.
    void beginSizing()
    {
        const HWND hwnd = reinterpret_cast<HWND>(winId());
        m_surface = FindWindowExW(hwnd, nullptr, L"GhostEngineVideo", nullptr);
        if (!m_surface || !IsWindowVisible(m_surface))
            return;
        // What mpv drew, without the face on top.
        m_still = NativeSurface::pictureOf(WId(m_surface));
        if (m_still.isNull())
            return;
        repaint();
        ShowWindow(m_surface, SW_HIDE);
    }
    bool sizing() const { return !m_still.isNull(); }
    void endSizing()
    {
        if (m_still.isNull())
            return;
        m_still = QPixmap();
        if (m_surface)
            ShowWindow(m_surface, SW_SHOWNA);
        update();
    }

    // Larger or smaller around its middle, the video's shape kept.
    void zoomBy(double factor)
    {
        const QRect screen = this->screen() ? this->screen()->availableGeometry() : QRect(0, 0, 1920, 1080);
        const int w = qBound(VideoPage::kMiniLeast, int(width() * factor), int(screen.width() * 0.9));
        const QSize size(w, int(w / aspect));
        QRect r(QPoint(), size);
        r.moveCenter(geometry().center());
        setGeometry(r);
    }
    // Pinned, it stays above every program's windows and is no longer the
    // main window's: Windows would hide it with the main window.
    void applyPin(QWidget *owner)
    {
        // Through Qt's own window setting: Qt puts back the stacking it knows
        // of whenever it shows the window. It keeps the main window as the
        // owner too; WM_SHOWWINDOW below keeps a pinned one up anyway.
        Q_UNUSED(owner);
        winId();
        for (QWidget *w : {static_cast<QWidget *>(this), face})
            if (w && w->windowHandle())
                w->windowHandle()->setFlag(Qt::WindowStaysOnTopHint, pinned);
        addFrame();
    }
    // A sizing frame, so Windows can resize it; none of it is drawn, the
    // whole window is client area.
    void addFrame()
    {
        const HWND hwnd = reinterpret_cast<HWND>(winId());
        const LONG style = GetWindowLongW(hwnd, GWL_STYLE);
        if (!(style & WS_THICKFRAME)) {
            SetWindowLongW(hwnd, GWL_STYLE, style | WS_THICKFRAME);
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
    }

protected:
    void showEvent(QShowEvent *) override
    {
        addFrame();
        const int round = 2;   // DWMWA_WINDOW_CORNER_PREFERENCE: round
        DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()), 33, &round, sizeof(round));
        face->show();
        follow();
    }
    void hideEvent(QHideEvent *) override { face->hide(); }
    void paintEvent(QPaintEvent *) override
    {
        if (m_still.isNull())
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawPixmap(rect(), m_still);
    }
    void moveEvent(QMoveEvent *) override { follow(); }
    void resizeEvent(QResizeEvent *) override
    {
        follow();
        if (resized)
            resized(size());
    }
    bool nativeEvent(const QByteArray &, void *message, qintptr *result) override
    {
        keepPutAway(this, message);
        const MSG *msg = static_cast<MSG *>(message);
        if (msg->message == WM_SHOWWINDOW && !msg->wParam && msg->lParam == SW_PARENTCLOSING && pinned) {
            // The main window is being minimised: Windows hides the windows
            // it owns. Pinned, the mini player stays.
            *result = 0;
            return true;
        }
        if (msg->message == WM_NCCALCSIZE && msg->wParam) {
            *result = 0;   // no frame drawn: all of it is the picture
            return true;
        }
        if (msg->message == WM_SIZING) {
            // Kept at the video's shape whichever edge is dragged.
            RECT *r = reinterpret_cast<RECT *>(msg->lParam);
            const int edge = int(msg->wParam);
            const qreal dpr = devicePixelRatioF();
            const int minWidth = int(VideoPage::kMiniLeast * dpr);
            if (r->right - r->left < minWidth) {
                if (edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT)
                    r->left = r->right - minWidth;
                else
                    r->right = r->left + minWidth;
            }
            if (edge == WMSZ_TOP || edge == WMSZ_BOTTOM) {
                // The width follows the height here, so the least is kept in
                // the height: pulled by these edges it shrank to 24 x 14 and
                // could not be taken hold of again (Batin, 2026-12-24).
                const int least = qCeil(minWidth / aspect);
                if (r->bottom - r->top < least) {
                    if (edge == WMSZ_TOP)
                        r->top = r->bottom - least;
                    else
                        r->bottom = r->top + least;
                }
                r->right = r->left + int((r->bottom - r->top) * aspect);
            } else {
                const int h = int((r->right - r->left) / aspect);
                if (edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT)
                    r->top = r->bottom - h;
                else
                    r->bottom = r->top + h;
            }
            *result = TRUE;
            return true;
        }
        return false;
    }

private:
    HWND m_surface = nullptr;
    QPixmap m_still;

    void follow()
    {
        // Its face stays on top of it: Windows put the mini window back
        // over it after its frame was changed, hiding the buttons.
        if (face) {
            face->setGeometry(geometry());
            if (face->isVisible())
                SetWindowPos(reinterpret_cast<HWND>(face->winId()), pinned ? HWND_TOPMOST : HWND_TOP, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
};

// The mini player's face: double-clicked, it goes back to the video (one
// click did, and it was mostly by mistake: Batin, 2026-12-28); dragged, it
// takes the mini player along; with the mouse on it, it darkens and shows
// its buttons. Never quite clear, or clicks would fall through to mpv.
class MiniFace : public Floating {
public:
    std::function<void()> twice;
    std::function<void(const QPoint &, bool sized)> moved;
    QWidget *carry = nullptr;   // the mini player's window
    QList<QWidget *> buttons;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath shape;
        shape.addRoundedRect(QRectF(rect()), corner, corner);
        p.fillPath(shape, QColor(0, 0, 0, m_hot ? 120 : 1));
        if (m_hot) {
            p.setPen(QColor(255, 255, 255, 40));
            p.drawPath(shape);
        }
    }
    void enterEvent(QEnterEvent *) override { setHot(true); }
    void leaveEvent(QEvent *) override { setHot(false); }
    // Which edge the mouse is on, as WM_SIZING names them; 0: none.
    int edgeAt(const QPoint &at) const
    {
        const int band = 8;
        const bool left = at.x() < band, right = at.x() >= width() - band;
        const bool top = at.y() < band, bottom = at.y() >= height() - band;
        if (top && left) return WMSZ_TOPLEFT;
        if (top && right) return WMSZ_TOPRIGHT;
        if (bottom && left) return WMSZ_BOTTOMLEFT;
        if (bottom && right) return WMSZ_BOTTOMRIGHT;
        if (left) return WMSZ_LEFT;
        if (right) return WMSZ_RIGHT;
        if (top) return WMSZ_TOP;
        if (bottom) return WMSZ_BOTTOM;
        return 0;
    }
    // Windows' own move and size loops: as smooth as any window's.
    void runLoop(WPARAM command)
    {
        if (!carry)
            return;
        auto *mini = static_cast<MiniWindow *>(carry);
        const bool sizing = (command & 0xFFF0) == SC_SIZE;
        if (sizing)
            mini->beginSizing();
        ReleaseCapture();
        // Returns once the drag has ended.
        SendMessageW(reinterpret_cast<HWND>(carry->winId()), WM_SYSCOMMAND, command, 0);
        if (sizing)
            mini->endSizing();
        if (moved)
            moved(carry->pos(), sizing);
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        m_press = event->globalPosition().toPoint();
        m_pressed = true;
        m_second = false;
        if (const int edge = edgeAt(event->position().toPoint())) {
            m_pressed = false;
            runLoop(SC_SIZE | WPARAM(edge));
        }
    }
    // Its release opens the video: opened on the press, the release would
    // fall on what is under the mini player by then.
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        mousePressEvent(event);
        m_second = m_pressed && event->button() == Qt::LeftButton;
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!(event->buttons() & Qt::LeftButton)) {
            static const Qt::CursorShape shapes[] = {Qt::ArrowCursor, Qt::SizeHorCursor, Qt::SizeHorCursor,
                Qt::SizeVerCursor, Qt::SizeFDiagCursor, Qt::SizeBDiagCursor, Qt::SizeVerCursor,
                Qt::SizeBDiagCursor, Qt::SizeFDiagCursor};
            setCursor(shapes[edgeAt(event->position().toPoint())]);
            return;
        }
        if (!m_pressed || (event->globalPosition().toPoint() - m_press).manhattanLength() < 5)
            return;
        m_pressed = false;
        runLoop(SC_MOVE | HTCAPTION);
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        if (m_pressed && rect().contains(event->position().toPoint())) {
            // A button that had not shown yet (the mouse came in too fast for
            // the hover) is still the one clicked, not the video behind it.
            for (QWidget *b : std::as_const(buttons))
                if (b->geometry().contains(event->position().toPoint())) {
                    m_pressed = false;
                    setHot(true);
                    if (auto *button = qobject_cast<QAbstractButton *>(b))
                        button->click();
                    return;   // a bar or the time: shown, not the video opened
                }
            m_pressed = false;
            if (m_second && twice)
                twice();
        }
        m_pressed = m_second = false;
    }
    void resizeEvent(QResizeEvent *) override { placeButtons(); }
    void wheelEvent(QWheelEvent *event) override
    {
        if (zoomed && event->angleDelta().y() != 0)
            zoomed(std::pow(1.1, event->angleDelta().y() / 120.0));
    }
    bool nativeEvent(const QByteArray &, void *message, qintptr *result) override
    {
        // The main window is being minimised: Windows hides every window in
        // its chain, this one too. Pinned, the buttons stay with the picture.
        keepPutAway(this, message);
        const MSG *msg = static_cast<MSG *>(message);
        if (msg->message == WM_SHOWWINDOW && !msg->wParam && msg->lParam == SW_PARENTCLOSING && carry
            && static_cast<MiniWindow *>(carry)->pinned) {
            *result = 0;
            return true;
        }
        return false;
    }

public:
    std::function<void(double)> zoomed;

private:
    QPoint m_press;
    bool m_pressed = false;
    bool m_second = false;   // the press down now is a double-click's
    // As YouTube's mini player (Batın, 2026-11-11): back, play and forward in
    // the middle; back to the video and pin at the top left, close at the
    // top right; along the bottom the seek bar, and under it the sound and
    // the time on the left, subtitles and full screen on the right.
    // buttons: 0 play, 1 back to the video, 2 pin, 3 close, 4 back, 5 forward,
    // 6 seek bar, 7 time, 8 mute, 9 volume, 10 subtitles, 11 full screen.
    void placeButtons()
    {
        if (buttons.size() < 4)
            return;
        const int w = width(), h = height();
        QWidget *play = buttons[0];
        play->move((w - play->width()) / 2, (h - play->height()) / 2 - (buttons.size() >= 12 ? 8 : 0));
        buttons[1]->move(8, 8);
        buttons[2]->move(8 + buttons[1]->width() + 4, 8);
        buttons[3]->move(w - buttons[3]->width() - 8, 8);
        if (buttons.size() < 12)
            return;
        const int gap = qMax(8, w / 14);
        buttons[4]->move(play->x() - gap - buttons[4]->width(), play->y() + (play->height() - buttons[4]->height()) / 2);
        buttons[5]->move(play->geometry().right() + 1 + gap, play->y() + (play->height() - buttons[5]->height()) / 2);
        // The row along the bottom, and the bar just over it.
        const int rowH = buttons[8]->height();
        const int rowY = h - rowH - 6;
        buttons[6]->setGeometry(10, rowY - 16, w - 20, 16);
        int x = 8;
        buttons[8]->move(x, rowY);
        x += buttons[8]->width() + 2;
        // The volume bar only where there is room for it.
        m_volumeRoom = w >= 300;
        buttons[9]->setGeometry(x, rowY + (rowH - 18) / 2, 64, 18);
        if (m_volumeRoom)
            x += 64 + 8;
        int right = w - 8 - buttons[11]->width();
        buttons[11]->move(right, rowY);
        if (subtitles) {
            right -= buttons[10]->width() + 2;
            buttons[10]->move(right, rowY);
        }
        const int timeW = qMax(0, qMin(buttons[7]->sizeHint().width(), right - x - 4));
        buttons[7]->setGeometry(x, rowY, timeW, rowH);
    }
    void setHot(bool hot)
    {
        m_hot = hot;
        placeButtons();
        for (int i = 0; i < buttons.size(); ++i)
            buttons[i]->setVisible(hot && (i != 9 || m_volumeRoom) && (i != 10 || subtitles));
        update();
    }
    bool m_hot = false;
    bool m_volumeRoom = true;

public:
    bool subtitles = false;   // the video has some: the button is there
    void refresh() { if (m_hot) setHot(true); }
};

// A video in the list on the right: its thumbnail, title, and length, as in
// YouTube's "up next".
class VideoRow : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    std::function<QPixmap(const QString &)> cover;
    std::function<QString(const QString &)> length;
    std::function<QString(const QString &)> channel;
    std::function<double(const QString &)> watched;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return {100, int(84 * theme::zoom())};   // as wide as the list
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF row = QRectF(option.rect).adjusted(2, 3, -2, -3);
        const bool now = index.data(kNowRole).toBool();
        const bool hover = option.state & QStyle::State_MouseOver;
        if (now || hover) {
            QPainterPath bg;
            bg.addRoundedRect(row, 8, 8);
            p->fillPath(bg, now ? theme::cardSelected() : theme::cardHover());
        }
        const QString target = index.data(kTargetRole).toString();
        const QRectF thumb(row.left() + 6, row.top() + 5, (row.height() - 10) * 16 / 9, row.height() - 10);
        tiles::paintCover(*p, thumb, cover ? cover(target) : QPixmap(), index.data(Qt::DisplayRole).toString(), 6);
        // On air: red round its picture, as on the cards. Some videos draw
        // LIVE on their own picture to be taken for one (Batin, 2026-12-24).
        const QString len = length ? length(target) : QString();
        if (len == QLatin1String("LIVE")) {
            p->setPen(QPen(QColor(0xE5, 0x2B, 0x2B), 2));
            p->setBrush(Qt::NoBrush);
            p->drawRoundedRect(thumb.adjusted(1, 1, -1, -1), 5, 5);
        }
        // How far it was watched, as on the cards.
        if (const double part = watched ? watched(target) : 0.0; part > 0.002) {
            QPainterPath round;
            round.addRoundedRect(thumb, 6, 6);
            p->save();
            p->setClipPath(round);
            const QRectF track(thumb.left(), thumb.bottom() - 3, thumb.width(), 3);
            p->fillRect(track, QColor(255, 255, 255, 90));
            p->fillRect(QRectF(track.left(), track.top(), qMax(4.0, track.width() * qMin(1.0, part)), track.height()),
                        QColor(0xE5, 0x2B, 0x2B));
            p->restore();
        }
        if (!len.isEmpty()) {
            QFont f = option.font;
            f.setPointSizeF(f.pointSizeF() * 0.85);
            f.setWeight(QFont::DemiBold);
            const QFontMetricsF fm(f);
            const QRectF badge(thumb.right() - fm.horizontalAdvance(len) - 12, thumb.bottom() - fm.height() - 6,
                               fm.horizontalAdvance(len) + 8, fm.height() + 2);
            QPainterPath b;
            b.addRoundedRect(badge, 4, 4);
            p->fillPath(b, len == QLatin1String("LIVE") ? QColor(0xE5, 0x2B, 0x2B) : QColor(0, 0, 0, 190));
            p->setFont(f);
            p->setPen(Qt::white);
            p->drawText(badge, Qt::AlignCenter, len);
        }
        const QRectF text(thumb.right() + 10, row.top() + 6, row.right() - thumb.right() - 16, row.height() - 12);
        QFont title = option.font;
        title.setWeight(QFont::DemiBold);
        p->setFont(title);
        p->setPen(now ? theme::accentText() : theme::text());
        const QFontMetricsF tm(title);
        const QRectF titleBox(text.left(), text.top(), text.width(), tm.lineSpacing() * 2);
        const QString shown = tm.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, titleBox.width() * 2 - 20);
        p->drawText(titleBox, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, shown);
        // The channel goes right under the title, on its second line when
        // the title takes only one.
        const qreal used = qMin(titleBox.height(),
                                tm.boundingRect(titleBox, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, shown).height());
        const QString by = channel ? channel(target) : QString();
        if (!by.isEmpty()) {
            QFont note = option.font;
            note.setPointSizeF(note.pointSizeF() * 0.9);
            p->setFont(note);
            p->setPen(theme::c().muted);
            p->drawText(QRectF(text.left(), titleBox.top() + used + 1, text.width(), QFontMetricsF(note).lineSpacing()),
                        Qt::AlignLeft | Qt::AlignVCenter, QFontMetricsF(note).elidedText(by, Qt::ElideRight, text.width()));
        }
        p->restore();
    }
};

QPushButton *action(const QString &glyph, const QString &label)
{
    auto *b = new QPushButton(glyph + QStringLiteral("  ") + label);
    b->setObjectName("videoAction");
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

// A button over the video: its glyph or text, and on hover a soft round
// behind it the size of the button, a circle for glyphs and a pill for text.
// How much larger than at 100% the video's bar is drawn: the zoom, to 120% as
// the window's own controls, and no more than there is room for beside the time.
qreal g_barZoom = 1.0;

class FlatButton : public QPushButton {
public:
    // grows: with the app's zoom, as the video's bar does; the small video's
    // buttons keep to its size.
    FlatButton(const QString &text, bool glyph, int size, qreal pointSize, bool grows = true)
        : QPushButton(text), m_glyph(glyph), m_grows(grows), m_size(size), m_point(pointSize)
    {
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setFlat(true);
    }
    void setOn(bool on) { m_on = on; update(); }
    bool isOn() const { return m_on; }
    void setPip(bool pip) { m_pip = pip; update(); }   // a small screen in a big one
    // What a click gives: 1 the cinema (a wide screen), 2 the normal view
    // (a screen with the list beside it).
    void setView(int view) { m_view = view; update(); }

    QSize sizeHint() const override
    {
        const int side = qRound(m_size * grown());
        if (m_glyph)
            return {side, side};
        QFont f = font();
        f.setPointSizeF(m_point * grown());
        f.setWeight(QFont::DemiBold);
        return {int(QFontMetricsF(f).horizontalAdvance(text())) + qRound(18 * grown()), side};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

    // The mouse gone while its menu was open: no leave came, and the button
    // stayed lit (Batin, 2026-12-24).
    void unlight()
    {
        setAttribute(Qt::WA_UnderMouse, false);
        update();
    }

protected:
    void hideEvent(QHideEvent *event) override
    {
        QPushButton::hideEvent(event);
        unlight();   // the bar went away under the mouse: the same
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -1);
        // On is lit as well as coloured: Black's accent is as white as the
        // icon, and the colour alone said nothing there.
        if (underMouse() || isDown() || m_on) {
            QPainterPath round;
            round.addRoundedRect(box, box.height() / 2, box.height() / 2);
            p.fillPath(round, QColor(255, 255, 255, isDown() ? 46 : m_on ? 56 : 30));
        }
        QFont f = font();
        if (m_glyph)
            f.setFamilies({QStringLiteral("Segoe Fluent Icons"), QStringLiteral("Segoe MDL2 Assets")});
        f.setPointSizeF(m_point * grown());
        if (!m_glyph)
            f.setWeight(QFont::DemiBold);
        p.setFont(f);
        // On the picture: light whatever the theme.
        const QColor ink = m_on ? theme::accentText() : QColor(240, 240, 245);
        if (m_pip) {
            const qreal w = height() * 0.5, h = w * 0.72;
            const QRectF screen(box.center().x() - w / 2, box.center().y() - h / 2, w, h);
            p.setPen(QPen(ink, 1.4));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(screen, 2, 2);
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawRoundedRect(QRectF(screen.center().x() + 0.5, screen.center().y() + 0.5,
                                     screen.width() / 2 - 2.5, screen.height() / 2 - 2.5), 1, 1);
            return;
        }
        if (m_view) {
            const qreal w = height() * 0.56, h = height() * (m_view == 1 ? 0.3 : 0.4);
            const QRectF screen = QRectF(box.center().x() - w / 2, box.center().y() - h / 2, w, h).toAlignedRect()
                                      .toRectF().adjusted(0.5, 0.5, -0.5, -0.5);
            p.setPen(QPen(ink, 1.4));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(screen, 2, 2);
            if (m_view == 2) {
                // The list's column on the right.
                p.setPen(Qt::NoPen);
                p.setBrush(ink);
                p.drawRoundedRect(QRectF(screen.right() - screen.width() * 0.3, screen.top() + 2.5,
                                         screen.width() * 0.3 - 2.5, screen.height() - 5), 1, 1);
            }
            return;
        }
        p.setPen(ink);
        p.drawText(rect(), Qt::AlignCenter, text());
    }

private:
    qreal grown() const { return m_grows ? g_barZoom : 1.0; }
    bool m_glyph;
    bool m_grows;
    int m_size;
    qreal m_point;
    bool m_on = false;
    bool m_pip = false;
    int m_view = 0;
};

// The chapter's name, as much of it as there is room for. In a narrow window
// it kept its whole width and ran over the time beside it (2026-12-28).
class ChapterButton : public QPushButton {
public:
    using QPushButton::QPushButton;
    QSize sizeHint() const override
    {
        const QFontMetrics m(font());
        return {qMin(m.horizontalAdvance(text()), 240) + sides() + 1, QPushButton::sizeHint().height()};
    }
    QSize minimumSizeHint() const override { return {0, sizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const QFontMetrics m(font());
        const int room = width() - sides();
        if (room < m.horizontalAdvance(QStringLiteral("Mmm")))
            return;   // a letter or two says nothing
        QPainter p(this);
        p.setPen(underMouse() ? QColor(255, 255, 255) : QColor(232, 232, 232));
        p.drawText(rect().adjusted(6, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   kBefore + m.elidedText(text(), Qt::ElideRight, room) + kAfter);
    }

private:
    int sides() const { return QFontMetrics(font()).horizontalAdvance(kBefore + kAfter) + 12; }
    const QString kBefore = QStringLiteral("\u00B7  "), kAfter = QStringLiteral("  \u203A");
};

QPushButton *glyphButton(const QString &glyph, const QString &tip, qreal pointSize = 10.5)
{
    auto *b = new FlatButton(glyph, true, 30, pointSize);
    b->setToolTip(tip);
    return b;
}

// A control's menu over it, kept on the button's own screen: a tall one (a
// dubbed video's 25 languages) ran past the screen's top, and Windows put it
// on the main screen instead (seen, 2026-11-21: over a game being played).
void execAbove(QMenu &menu, QWidget *button)
{
    const QSize size = menu.sizeHint();
    const QRect room = button->screen() ? button->screen()->availableGeometry() : QRect();
    QPoint at = button->mapToGlobal(QPoint(0, -size.height()));
    if (room.isValid()) {
        at.setY(qMax(room.top(), at.y()));
        at.setX(qBound(room.left(), at.x(), room.right() - size.width()));
    }
    const QPointer<QWidget> there(button);
    menu.exec(at);
    if (there && !button->rect().contains(button->mapFromGlobal(QCursor::pos())))
        static_cast<FlatButton *>(button)->unlight();
}

QPushButton *textButton(const QString &text, const QString &tip)
{
    auto *b = new FlatButton(text, false, 30, 9.5);
    b->setToolTip(tip);
    return b;
}

QPushButton *miniButton(const QString &glyph, const QString &tip)
{
    auto *b = new FlatButton(glyph, true, 26, 8.5, false);
    b->setToolTip(tip);
    b->setFixedSize(b->sizeHint());   // no layout places these: they keep their size
    return b;
}

icons::IconButton *iconButton(icons::Icon icon, int size, const QString &tip)
{
    auto *b = new icons::IconButton(icon, size, tip);
    b->setColors(kGlyph, Qt::white);
    return b;
}

} // namespace

QPixmap NativeSurface::pictureOf(WId window)
{
    const HWND hwnd = reinterpret_cast<HWND>(window);
    RECT r{};
    GetClientRect(hwnd, &r);
    const int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0)
        return {};
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(dc, bitmap);
    const bool ok = PrintWindow(hwnd, dc, PW_RENDERFULLCONTENT);
    SelectObject(dc, old);
    QPixmap picture;
    if (ok)
        picture = QPixmap::fromImage(QImage::fromHBITMAP(bitmap));
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    return picture;
}

NativeSurface::NativeSurface(QWidget *window)
{
    static const wchar_t *kClass = L"GhostEngineVideo";
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        // The panels' colour: while the picture is being made larger, mpv
        // draws the new part a moment later, and black there stood out.
        wc.hbrBackground = nullptr;   // painted with the theme's colour below
        RegisterClassW(&wc);
        registered = true;
    }
    m_hwnd = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 1, 1,
                             reinterpret_cast<HWND>(window->winId()), nullptr, GetModuleHandleW(nullptr), nullptr);
    m_dpr = window->devicePixelRatioF();
    // The panels' colour, the theme's: while the picture is made larger, or
    // before its first frame, this shows, and a fixed dark violet stood out
    // in Black and Light.
    const auto paint = [hwnd = static_cast<HWND>(m_hwnd)] {
        static HBRUSH brush = nullptr;
        const QColor c = theme::panel();
        HBRUSH next = CreateSolidBrush(RGB(c.red(), c.green(), c.blue()));
        SetClassLongPtrW(hwnd, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(next));
        if (brush)
            DeleteObject(brush);
        brush = next;
        InvalidateRect(hwnd, nullptr, TRUE);
    };
    paint();
    theme::whenChanged(window, paint);
}

void VideoPage::ignorePictureClicks()
{
    // Again once the app is free: building the page can take longer than
    // the quiet spell, and the release waits behind it.
    auto *mask = static_cast<CornerMask *>(m_corners);
    mask->ignoreOpeningClick();
    QTimer::singleShot(0, mask, [mask] { mask->ignoreOpeningClick(); });
}

void VideoPage::popupClosedByClick()
{
    static_cast<CornerMask *>(m_corners)->ignoreClicksBriefly();
}

bool VideoPage::miniSizing() const
{
    return m_miniWindow && static_cast<MiniWindow *>(m_miniWindow)->sizing();
}

void NativeSurface::place(QWidget *window, const QRect &rect)
{
    // mpv's window goes into the mini player's window and back: the same
    // handle, given another parent, so mpv never notices.
    const HWND hwnd = static_cast<HWND>(m_hwnd);
    const HWND parent = reinterpret_cast<HWND>(window->winId());
    HWND left = nullptr;   // the window it has just gone from
    if (GetParent(hwnd) != parent) {
        left = GetAncestor(hwnd, GA_ROOT);
        SetParent(hwnd, parent);
    }
    const qreal dpr = window->devicePixelRatioF();
    const bool resized = rect.size() != m_rect.size() || dpr != m_dpr;
    m_rect = rect;
    m_dpr = dpr;
    // The cut first, then the move: the other way round, for a moment the
    // old cut stood at the new place.
    if (resized)
        clip();
    SetWindowPos(hwnd, HWND_TOP, int(rect.x() * dpr), int(rect.y() * dpr), int(rect.width() * dpr),
                 int(rect.height() * dpr), SWP_NOACTIVATE);
    // mpv may draw one more frame into the window it left, at its new place
    // there: the top-left corner. With the page scrolled past the picture
    // nothing else was drawn again, and that frame stayed there behind the
    // corner player (2026-12-19). So the old window draws itself again, now
    // and once mpv has noticed.
    if (left && left != GetAncestor(parent, GA_ROOT)) {
        const auto redraw = [left] {
            if (IsWindow(left))
                RedrawWindow(left, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        };
        redraw();
        for (int after : {50, 200, 600})
            QTimer::singleShot(after, qApp, redraw);
    }
}

void NativeSurface::setCorner(int radius)
{
    if (radius == m_corner)
        return;
    m_corner = radius;
    clip();
}

void NativeSurface::setVisibleArea(const QRect &area)
{
    // The page scrolls the picture up under the top bar, as YouTube's does;
    // only its part inside the page shows.
    if (area == m_visible)
        return;
    m_visible = area;
    clip();
}

void NativeSurface::setVisible(bool visible)
{
    ShowWindow(static_cast<HWND>(m_hwnd), visible ? SW_SHOWNA : SW_HIDE);
}

void NativeSurface::keepOnTop()
{
    const HWND hwnd = static_cast<HWND>(m_hwnd);
    if (IsWindowVisible(hwnd) && GetWindow(GetParent(hwnd), GW_CHILD) != hwnd)
        SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void NativeSurface::clip()
{
    // Round corners a little tighter than the round the corner mask paints
    // over them, so the picture reaches under its smooth edge everywhere.
    const qreal dpr = m_dpr;
    const int w = int(m_rect.width() * dpr), h = int(m_rect.height() * dpr), r = int(2 * m_corner * 0.6 * dpr);
    HRGN shape = r > 0 ? CreateRoundRectRgn(0, 0, w + 1, h + 1, r, r) : CreateRectRgn(0, 0, w, h);
    if (!m_visible.isEmpty()) {
        HRGN shown = CreateRectRgn(int(m_visible.left() * dpr), int(m_visible.top() * dpr),
                                   int((m_visible.right() + 1) * dpr), int((m_visible.bottom() + 1) * dpr));
        CombineRgn(shape, shape, shown, RGN_AND);
        DeleteObject(shown);
    }
    SetWindowRgn(static_cast<HWND>(m_hwnd), shape, TRUE);
}

// The gaps between a video's chapters, drawn over the seek line.
class ChapterMarks : public QWidget {
public:
    ChapterMarks(VideoPage *page, QSlider *seek) : QWidget(seek), m_page(page), m_seek(seek)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(seek->rect());
        show();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const double length = m_page->duration();
        if (length <= 0)
            return;
        QPainter p(this);
        const int handle = 12;
        const int y = height() / 2;
        for (const auto &[at, title] : m_page->chapters()) {
            if (at <= 0.5 || at >= length)
                continue;
            const int x = handle / 2 + QStyle::sliderPositionFromValue(0, 100000, int(at / length * 100000), width() - handle);
            // Cut out, not painted: the bar's own see-through background,
            // and the picture under it, shows in the gap (Batin, 2026-12-11).
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.fillRect(QRect(x - 1, y - 4, 3, 8), Qt::transparent);
        }
    }

private:
    VideoPage *m_page;
    QSlider *m_seek;
};

VideoPage::VideoPage(QWidget *parent) : QWidget(parent)
{
    // The player area: the picture's place, centred at the video's shape so
    // the page shows around it rather than black bars.
    m_player = new QWidget;
    m_player->setMinimumWidth(320);
    m_player->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_player->installEventFilter(this);
    m_screen = new QWidget(m_player);
    m_screen->setObjectName("videoScreen");
    m_screen->setAttribute(Qt::WA_StyledBackground);
    m_screen->installEventFilter(this);
    // Listening only: the picture's place says so, with the way back.
    m_backToVideo = action(QString(QChar(0xE714)), "Back to video");
    m_backToVideo->setParent(m_screen);
    m_backToVideo->hide();
    connect(m_backToVideo, &QPushButton::clicked, this, [this] { if (onListenOnly) onListenOnly(false); });
    m_coverPlay = new CoverPlayButton(m_screen);
    m_coverPlay->setCursor(Qt::PointingHandCursor);
    m_coverPlay->setToolTip(QStringLiteral("Play"));
    m_coverPlay->setFixedSize(56, 56);
    m_coverPlay->hide();
    connect(m_coverPlay, &QPushButton::clicked, this, [this] { if (onCoverPlay) onCoverPlay(); });

    // While mpv plays in its own window, this stands where the picture was.
    m_away = new QWidget(m_player);
    m_away->setObjectName("videoAway");
    m_away->setAttribute(Qt::WA_StyledBackground);
    m_away->hide();
    auto *awayText = new QLabel("Playing in mpv's own window");
    awayText->setObjectName("sectionTitle");
    awayText->setAlignment(Qt::AlignCenter);
    auto *back = new QPushButton("Bring it back here");
    back->setObjectName("primary");
    back->setCursor(Qt::PointingHandCursor);
    connect(back, &QPushButton::clicked, this, [this] { if (onBringBack) onBringBack(); });
    auto *awayBox = new QVBoxLayout(m_away);
    awayBox->addStretch();
    awayBox->addWidget(awayText);
    awayBox->addSpacing(12);
    awayBox->addWidget(back, 0, Qt::AlignHCenter);
    awayBox->addStretch();

    m_controls = buildControls();
    {
        auto *card = new UpNextCard;
        card->play = new CardButton(QStringLiteral("Play now"), true, card);
        card->cancel = new CardButton(QStringLiteral("Cancel"), false, card);
        card->setMouseTracking(true);
        card->resize(320, UpNextCard::tall(320));
        card->tick.setInterval(1000);
        connect(&card->tick, &QTimer::timeout, this, [this, card] {
            if (--card->left <= 0) {
                card->tick.stop();
                if (onUpNextPlay)
                    onUpNextPlay(0);
                return;
            }
            card->update();
        });
        connect(card->play, &QPushButton::clicked, this, [this, card] {
            card->picked(0);
        });
        card->picked = [this, card](int i) {
            card->tick.stop();
            if (onUpNextPlay)
                onUpNextPlay(i);
        };
        connect(card->cancel, &QPushButton::clicked, this, [this, card] {
            // Not that one: three to choose from, as with Autoplay off.
            card->tick.stop();
            if (onUpNextCancel)
                onUpNextCancel();
        });
        m_upNext = card;
    }
    m_mini = buildMini();
    m_corners = new CornerMask;

    m_title = new QLabel;
    m_title->setObjectName("videoTitle");
    m_title->setWordWrap(true);
    m_channel = new QLabel;
    m_channel->setObjectName("videoChannel");
    m_channel->installEventFilter(this);
    // The channel's picture before its name (LIVE on it when on air).
    m_channelFace = new QLabel;
    m_channelFace->installEventFilter(this);
    m_channelFace->hide();
    m_follow = new QPushButton("Follow");
    m_follow->setObjectName("chip");
    m_follow->setCheckable(true);
    m_follow->setCursor(Qt::PointingHandCursor);
    m_follow->setToolTip("Its new videos on your Following page");
    m_follow->hide();
    connect(m_follow, &QPushButton::clicked, this, [this] { if (onFollow) onFollow(); });
    // The channel's bell, beside Following (Batin, 2026-11-21): its new
    // videos in Notifications.
    m_bell = new QPushButton(QString(QChar(0xEA8F)));
    m_bell->setObjectName("chip");
    m_bell->setCheckable(true);
    m_bell->setCursor(Qt::PointingHandCursor);
    {
        QFont f = m_bell->font();
        f.setFamilies({QStringLiteral("Segoe Fluent Icons"), QStringLiteral("Segoe MDL2 Assets")});
        m_bell->setFont(f);
    }
    m_bell->hide();
    connect(m_bell, &QPushButton::clicked, this, [this] {
        m_bell->setChecked(!m_bell->isChecked());   // the app says what it is now
        if (onNotify)
            onNotify();
    });
    // A song from a song list shown as its video goes back to being a song.
    m_toAudio = action(QString(QChar(0xEC4F)), "Switch to audio");
    m_toAudio->hide();
    connect(m_toAudio, &QPushButton::clicked, this, [this] { if (onSwitchToAudio) onSwitchToAudio(); });
    // Save to a list or Watch later (Batin, 2026-11-21), and the rest behind
    // "..." ("Open in mpv's window" and "Watch on YouTube" were too long a row).
    m_save = action(QString(QChar(0xE8F4)), "Save");
    m_save->setToolTip("Save to Watch later or a video list");
    connect(m_save, &QPushButton::clicked, this, [this] {
        if (onSave)
            onSave(m_save->mapToGlobal(QPoint(0, m_save->height() + 4)));
    });
    // (i): what is known of the video, and "For the curious", what mpv says
    // of it as it plays (Batin, 2026-12-18).
    m_aboutButton = action(QString(QChar(0xE946)), QString());
    m_aboutButton->setText(QString(QChar(0xE946)));
    m_aboutButton->setToolTip("About this video");
    connect(m_aboutButton, &QPushButton::clicked, this, [this] { if (onAbout) onAbout(); });
    m_moreActions = action(QString(QChar(0xE712)), QString());
    m_moreActions->setText(QString(QChar(0xE712)));
    m_moreActions->setToolTip("More");
    connect(m_moreActions, &QPushButton::clicked, this, [this] {
        FadingMenu menu(this);
        if (!m_songVideo)
            menu.addAction(QStringLiteral("Open in mpv's window"), this, [this] { if (onPopOut) onPopOut(); });
        if (!m_link.isEmpty()) {
            // From where it is now (Batin, 2026-12-07), as YouTube's "Copy
            // video URL at current time" does: "&t=204s". Not on air, and
            // not in the first seconds, where the start is the same.
            const int at = int(m_positionNow);
            const bool timed = !m_isLive && at >= 5;
            const auto linkAt = [this, at] {
                QUrl url(m_link);
                QUrlQuery query(url);
                query.removeAllQueryItems(QStringLiteral("t"));
                query.addQueryItem(QStringLiteral("t"), QString::number(at) + QLatin1Char('s'));
                url.setQuery(query);
                return url.toString();
            };
            if (timed) {
                menu.addAction(QStringLiteral("Watch on YouTube from %1").arg(clock(at)), this, [this, linkAt] {
                    if (!m_paused && onTogglePause)
                        onTogglePause();   // one place playing it, not two
                    QDesktopServices::openUrl(QUrl(linkAt()));
                });
            } else {
                menu.addAction(QStringLiteral("Watch on YouTube"), this, [this] { QDesktopServices::openUrl(QUrl(m_link)); });
            }
            menu.addAction(m_isLive ? QStringLiteral("Copy live link") : QStringLiteral("Copy video link"), this, [this] { QGuiApplication::clipboard()->setText(m_link); });
            if (timed)
                menu.addAction(QStringLiteral("Copy link at %1").arg(clock(at)), this,
                               [linkAt] { QGuiApplication::clipboard()->setText(linkAt()); });
        }
        if (!menu.isEmpty())
            menu.exec(m_moreActions->mapToGlobal(QPoint(0, m_moreActions->height() + 4)));
    });
    // The channel's subscribers under its name, as on YouTube (Batin, 2026-11-21).
    m_subscribers = new QLabel;
    m_subscribers->setObjectName("statLabel");
    m_subscribers->hide();
    auto *names = new QVBoxLayout;
    names->setSpacing(0);
    names->addWidget(m_channel);
    names->addWidget(m_subscribers);
    // Like and dislike, for this app only (Batin, 2026-11-21): what the home
    // is made from, nothing sent to YouTube.
    m_like = action(QString(QChar(0xE8E1)), "Like");
    m_like->setCheckable(true);
    m_like->setToolTip("More like this on your home (only in this app)");
    m_dislike = action(QString(QChar(0xE8E0)), QString());
    m_dislike->setText(QString(QChar(0xE8E0)));
    m_dislike->setCheckable(true);
    m_dislike->setToolTip("Not on your home again (only in this app)");
    // One pill, as YouTube's: like on the left, dislike on the right with a
    // line between (Batin, 2026-12-11). No count: nothing goes to YouTube.
    m_like->setProperty("pill", "left");
    m_dislike->setProperty("pill", "right");
    connect(m_like, &QPushButton::clicked, this, [this] { if (onRate) onRate(m_rating == 1 ? 0 : 1); });
    connect(m_dislike, &QPushButton::clicked, this, [this] { if (onRate) onRate(m_rating == -1 ? 0 : -1); });
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addWidget(m_channelFace);
    buttons->addLayout(names);
    buttons->addSpacing(6);
    buttons->addWidget(m_follow);
    buttons->addWidget(m_bell);
    buttons->addStretch(1);
    auto *rate = new QHBoxLayout;
    rate->setSpacing(0);
    rate->addWidget(m_like);
    rate->addWidget(m_dislike);
    buttons->addLayout(rate);
    buttons->addWidget(m_save);
    buttons->addWidget(m_toAudio);
    buttons->addWidget(m_aboutButton);
    buttons->addWidget(m_moreActions);

    // The description in a box, as YouTube has it under the player: views
    // and date in bold, a few lines, the rest with "...more" or a click on
    // the box; links, timestamps and hashtags clickable.
    m_card = new QWidget;
    m_card->setObjectName("videoDescCard");
    m_card->setAttribute(Qt::WA_StyledBackground);
    m_card->setCursor(Qt::PointingHandCursor);
    m_card->installEventFilter(this);
    m_card->hide();
    m_meta = new QLabel;
    m_meta->setObjectName("videoMeta");
    m_description = new QTextBrowser;
    m_description->setObjectName("videoDescription");
    m_description->setFrameShape(QFrame::NoFrame);
    m_description->setOpenLinks(false);
    m_description->document()->setDocumentMargin(0);
    const auto linkColour = [this] {
        m_description->document()->setDefaultStyleSheet(
            QStringLiteral("a { color: %1; text-decoration: none; }").arg(theme::accentText().name()));
    };
    linkColour();
    theme::whenChanged(m_description, [this, linkColour] {
        linkColour();
        showDescription();   // the links written in the last theme's colour
    });
    m_description->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_description->viewport()->installEventFilter(this);
    connect(m_description, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        if (url.scheme() == "seek") {
            if (onSeek)
                onSeek(url.path().toDouble());
        } else {
            QDesktopServices::openUrl(url);
        }
    });
    m_more = new QPushButton;
    m_more->setObjectName("videoMore");
    m_more->setCursor(Qt::PointingHandCursor);
    connect(m_more, &QPushButton::clicked, this, [this] { setExpanded(!m_expanded); });
    auto *card = new QVBoxLayout(m_card);
    card->setContentsMargins(14, 12, 14, 10);
    card->setSpacing(6);
    card->addWidget(m_meta);
    card->addWidget(m_description);
    card->addWidget(m_more, 0, Qt::AlignLeft);

    m_info = new QWidget;
    auto *info = new QVBoxLayout(m_info);
    info->setContentsMargins(4, 12, 4, 0);
    info->setSpacing(6);
    info->addWidget(m_title);
    info->addLayout(buttons);
    info->addSpacing(6);
    info->addWidget(m_card);
    m_comments = new CommentsView;
    m_comments->linkify = linkify;
    m_comments->onAuthor = [this](const ytmusic::Comment &c, const QVector<ytmusic::Comment> &theirs, const QPoint &global) {
        if (onCommentAuthor)
            onCommentAuthor(c, theirs, global);
    };
    m_comments->onLink = [this](const QUrl &url) {
        if (url.scheme() == "seek") {
            if (onSeek)
                onSeek(url.path().toDouble());
        } else {
            QDesktopServices::openUrl(url);
        }
    };
    info->addWidget(m_comments);

    // The whole page scrolls, as YouTube's does: the picture goes up and out
    // of view while the description and the list are read.
    m_content = new QWidget;
    m_content->setAutoFillBackground(false);
    m_page = new QScrollArea;
    m_page->setObjectName("videoInfo");
    m_page->setWidget(m_content);
    m_page->setWidgetResizable(true);
    m_page->setFrameShape(QFrame::NoFrame);
    m_page->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_page->viewport()->setAutoFillBackground(false);
    connect(m_page->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        if (onScrolled)
            onScrolled();
        // Six rows or so before the end, so the next ones are there in time.
        if (onNearEnd && value >= m_page->verticalScrollBar()->maximum() - int(500 * theme::zoom()))
            onNearEnd();
        checkComments();
    });

    m_listName = new ElidedLabel;
    m_listName->setObjectName("sectionTitle");
    m_listCount = new QLabel;
    m_listCount->setObjectName("statLabel");
    m_listCount->hide();
    const auto makeRows = [this] {
        auto *list = new QListWidget;
        list->setObjectName("songs");
        list->setMouseTracking(true);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        auto *rows = new VideoRow(list);
        rows->cover = [this](const QString &t) { return coverFor ? coverFor(t) : QPixmap(); };
        rows->length = [this](const QString &t) { return lengthFor ? lengthFor(t) : QString(); };
        rows->channel = [this](const QString &t) { return channelFor ? channelFor(t) : QString(); };
        rows->watched = [this](const QString &t) { return watchedFor ? watchedFor(t) : 0.0; };
        // All of it shows: the page scrolls, not the list (a playlist's box
        // aside, see fitList).
        list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setItemDelegate(rows);
        // Right-clicked: its menu, with Open in new tab (Batin, 2026-11-20).
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list, &QListWidget::customContextMenuRequested, this, [this, list](const QPoint &pos) {
            QListWidgetItem *item = list->itemAt(pos);
            if (item && onListMenu)
                onListMenu(item->data(kTargetRole).toString(), item->text(), list->viewport()->mapToGlobal(pos));
        });
        return list;
    };
    m_list = makeRows();
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (onPick)
            onPick(item->data(kTargetRole).toString());
    });
    m_relatedName = new QLabel(QStringLiteral("Recommended"));
    m_relatedName->setObjectName("sectionTitle");
    m_relatedName->hide();
    m_relatedList = makeRows();
    m_relatedList->hide();
    connect(m_relatedList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (onPickRelated)
            onPickRelated(item->data(kTargetRole).toString(), item->text());
    });
    m_side = new QWidget;
    m_side->setFixedWidth(kSideWidth);
    auto *side = new QVBoxLayout(m_side);
    side->setContentsMargins(0, 0, 0, 0);
    side->setSpacing(8);
    m_listBox = new QWidget;
    m_listBox->setObjectName("sideBox");
    m_listBox->setAttribute(Qt::WA_StyledBackground);
    m_listBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);   // as tall as its rows, no gap over them
    auto *box = new QVBoxLayout(m_listBox);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(8);
    auto *nameRow = new QHBoxLayout;
    nameRow->setSpacing(8);
    nameRow->addWidget(m_listName, 1);
    nameRow->addWidget(m_listCount);
    box->addLayout(nameRow);
    box->addWidget(m_list);
    m_chat = new LiveChatView;
    m_chat->onOpenChanged = [this] { showChatButton(); };
    side->addWidget(m_chat);
    side->addWidget(m_listBox);
    side->addWidget(m_relatedName);
    side->addWidget(m_relatedList);
    side->addStretch();

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(m_page);
    m_grid = new QGridLayout(m_content);
    m_grid->setContentsMargins(24, 20, 20, 12);
    m_grid->setHorizontalSpacing(20);
    m_grid->setVerticalSpacing(0);
    m_grid->setColumnStretch(0, 1);
    m_grid->setRowStretch(1, 1);
    arrange();
}

void VideoPage::arrange()
{
    // Beside the player, the list runs down the right. In the cinema the
    // player takes the whole width and the list sits under it, beside the
    // description, as in YouTube's theatre mode.
    for (QWidget *w : {m_player, m_info, m_side})
        m_grid->removeWidget(w);
    // Too narrow for the list beside anything (a small window with the
    // library open): it goes under the description, the width of the page,
    // or the page would be wider than its view and the picture cut off.
    m_stacked = !m_full && !sideFits();
    const bool wide = m_cinema || m_full || m_stacked;
    m_grid->addWidget(m_player, 0, 0, 1, wide ? 2 : 1);
    if (m_stacked) {
        m_grid->addWidget(m_info, 1, 0, 1, 2, Qt::AlignTop);
        m_grid->addWidget(m_side, 2, 0, 1, 2);
        m_side->setMinimumWidth(0);
        m_side->setMaximumWidth(QWIDGETSIZE_MAX);
    } else {
        m_grid->addWidget(m_info, 1, 0, Qt::AlignTop);
        if (wide)
            m_grid->addWidget(m_side, 1, 1);
        else
            m_grid->addWidget(m_side, 0, 1, 2, 1);
        m_side->setFixedWidth(kSideWidth);
    }
    m_side->layout()->setContentsMargins(0, wide ? 14 : 0, 0, 0);
}

bool VideoPage::sideFits() const
{
    // What is left beside the list must hold the description's buttons.
    const QMargins m = m_grid->contentsMargins();
    const int left = width() - 12 - m.left() - m.right() - m_grid->horizontalSpacing() - kSideWidth;
    return left >= qMax(380, m_info->minimumSizeHint().width());
}

void VideoPage::attachSurface(QWidget *host)
{
    if (!m_surface)
        m_surface = new NativeSurface(host->window());
}

void VideoPage::setSurfaceCorner(int radius)
{
    if (radius != m_corner) {
        m_corner = radius;
        if (m_listenOnly)
            m_screen->update();
    }
    m_surface->setCorner(radius);
    static_cast<Floating *>(m_controls)->corner = radius;
    m_controls->update();
    static_cast<MiniFace *>(m_mini)->corner = radius > 0 ? radius : 8;
    auto *corners = static_cast<CornerMask *>(m_corners);
    if (corners->corner != radius) {
        corners->corner = radius;
        corners->reshape();
    }
}

QWidget *VideoPage::viewport() const
{
    return m_page->viewport();
}

QAbstractScrollArea *VideoPage::scrollArea() const
{
    return m_page;
}

void VideoPage::setSurfaceVisibleArea(const QRect &area)
{
    m_surface->setVisibleArea(area);
}

void VideoPage::placeOverPicture(const QRect &picture, const QRect &visible)
{
    auto *catcher = static_cast<CornerMask *>(m_corners);
    if (visible.isEmpty()) {
        m_corners->hide();
        return;
    }
    catcher->picture = picture.translated(-visible.topLeft());
    m_corners->setGeometry(visible);
    m_corners->update();
    m_corners->show();
    // Not over a question the app is asking: raised over it as the video
    // loaded, the all but clear mask took the clicks meant for its buttons,
    // and "Skip sponsors in videos?" could not be answered (Batin's friend,
    // 2026-12-18: it showed on top, the clicks went under).
    if (!QApplication::activeModalWidget())
        m_corners->raise();
    keepUnderDialogs();
}

void VideoPage::keepUnderDialogs()
{
    // A dialog that leaves the app free (Import from Spotify) is not modal,
    // so the checks above passed it by: the all but clear mask lay over it,
    // a click on its text box paused the video behind and one on its Import
    // button sought it (Batin, 2026-12-19: "the video freezes while a
    // playlist is imported"). Put right behind the dialog rather than the
    // dialog lifted, which would bring it over other programs' windows.
    QSet<HWND> dialogs;
    for (QWidget *w : QApplication::topLevelWidgets())
        if (w->isVisible() && qobject_cast<QDialog *>(w))
            dialogs.insert(reinterpret_cast<HWND>(w->winId()));
    if (dialogs.isEmpty())
        return;
    HWND lowest = nullptr;
    bool wrong = false;   // one of ours is over a dialog
    QSet<HWND> ours;
    const QList<QWidget *> floating{m_corners, m_controls, m_upNext, m_seekPreview};
    for (QWidget *w : floating)
        if (w && w->isVisible())
            ours.insert(reinterpret_cast<HWND>(w->winId()));
    bool seen = false;
    for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) {
        if (dialogs.contains(h)) {
            lowest = h;
            wrong = wrong || seen;
        } else if (ours.contains(h)) {
            seen = true;
        }
    }
    if (!lowest || !wrong)
        return;
    for (QWidget *w : floating)   // the last one put there is the topmost
        if (w && w->isVisible())
            SetWindowPos(reinterpret_cast<HWND>(w->winId()), lowest, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void VideoPage::setOwner(QWidget *window)
{
    m_owner = window;
    for (QWidget *w : {m_controls, m_corners, m_miniWindow, m_upNext, m_seekPreview})
        w->setParent(window, w->windowFlags());
    auto *catcher = static_cast<CornerMask *>(m_corners);
    catcher->clicked = [this] { if (onTogglePause) onTogglePause(); };
    catcher->keepOthersOver = [this] {
        if (QApplication::activeModalWidget())
            return;
        for (QWidget *over : {m_controls, m_upNext})
            if (over && over->isVisible())
                SetWindowPos(reinterpret_cast<HWND>(over->winId()), HWND_TOP, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        keepUnderDialogs();
    };
    catcher->doubleClicked = [this] {
        // The first click of the two paused it.
        if (onTogglePause) onTogglePause();
        if (onFullScreen) onFullScreen();
    };
    catcher->wheeled = [this](QWheelEvent *event) {
        QWidget *target = m_wheelTarget ? m_wheelTarget.data() : m_page->viewport();
        QWheelEvent copy(target->mapFromGlobal(event->globalPosition()), event->globalPosition(),
                         event->pixelDelta(), event->angleDelta(), event->buttons(), event->modifiers(),
                         event->phase(), event->inverted());
        QApplication::sendEvent(target, &copy);
    };
    static_cast<MiniWindow *>(m_miniWindow)->resized = [this](const QSize &size) {
        if (onMiniResized) onMiniResized(size);
    };
    // The face over the mini player belongs to it, so it stays on top of it.
    m_mini->setParent(m_miniWindow, m_mini->windowFlags());
}

QWidget *VideoPage::buildControls()
{
    auto *bar = new ControlsBar;
    auto *previous = iconButton(icons::Icon::Previous, 32, "Previous video");
    m_play = iconButton(icons::Icon::Pause, 36, "Play / pause (Space)");
    auto *next = iconButton(icons::Icon::Next, 32, "Next video");
    m_previousButton = previous;
    m_nextButton = next;
    auto *back10 = iconButton(icons::Icon::Back10, 32, "Back (Left); the step is in Settings > Playback");
    auto *fwd10 = iconButton(icons::Icon::Forward10, 32, "Forward (Right); the step is in Settings > Playback");
    connect(previous, &QAbstractButton::clicked, this, [this] { if (onPrevious) onPrevious(); });
    connect(m_play, &QAbstractButton::clicked, this, [this] { if (onTogglePause) onTogglePause(); });
    connect(next, &QAbstractButton::clicked, this, [this] { if (onNext) onNext(); });
    connect(back10, &QAbstractButton::clicked, this, [this] { if (onSkip) onSkip(-icons::skipSeconds()); });
    connect(fwd10, &QAbstractButton::clicked, this, [this] { if (onSkip) onSkip(icons::skipSeconds()); });

    m_mute = glyphButton(QString(QChar(0xE767)), "Mute");
    connect(m_mute, &QPushButton::clicked, this, [this] { if (onToggleMute) onToggleMute(); });
    m_volume = new QSlider(Qt::Horizontal);
    m_volume->setRange(0, volumescale::most());
    m_volume->setFixedWidth(84);
    m_volume->setCursor(Qt::PointingHandCursor);
    connect(m_volume, &QSlider::valueChanged, this, [this](int v) {
        if (m_volume->isSliderDown() || m_volume->underMouse())
            if (onVolume)
                onVolume(v);
    });

    m_seek = new QSlider(Qt::Horizontal);
    m_seek->setObjectName("seek");
    m_seek->setRange(0, kSeekSteps);
    m_seek->setCursor(Qt::PointingHandCursor);
    m_seek->setMouseTracking(true);
    m_seek->installEventFilter(this);
    m_seekPreview = new SeekPreview;
    // The chapters' gaps over the seek line, as YouTube's; clicks go through.
    m_chapterMarks = new ChapterMarks(this, m_seek);
    connect(m_seek, &QSlider::sliderPressed, this, [this] {
        m_dragging = true;
        m_scrubClock.invalidate();
        showSeekTip(m_seek->value());
    });
    // The picture follows the handle while it is dragged, as on YouTube: a
    // quick seek to the nearest keyframe a few times a second, and the exact
    // one where it is let go.
    connect(m_seek, &QSlider::sliderMoved, this, [this](int value) {
        showSeekTip(value);
        showSeekPreview(value);
        if (m_duration <= 0 || !onScrub)
            return;
        if (!m_scrubClock.isValid() || m_scrubClock.elapsed() > 120) {
            m_scrubClock.start();
            onScrub(m_duration * value / kSeekSteps);
        }
    });
    connect(m_seek, &QSlider::sliderReleased, this, [this] {
        m_dragging = false;
        m_seekTip->hide();
        hideSeekPreview();
        if (onSeek && m_duration > 0)
            onSeek(m_duration * m_seek->value() / kSeekSteps);
    });
    // The wheel there moved the handle and not the video, as it once did in
    // the song bar: it scrolls the page instead.
    m_seek->installEventFilter(this);
    m_time = new QLabel(QStringLiteral("--:-- / --:--"));
    m_time->setObjectName("videoTime");
    // A click shows what is left (-38:00 / 40:00), another what has passed
    // (Batin, 2026-12-11). Kept for the next videos.
    m_time->setCursor(Qt::PointingHandCursor);
    m_time->setToolTip(QStringLiteral("Show the time left"));
    m_time->installEventFilter(this);
    m_showLeft = QSettings().value("video/timeLeft", false).toBool();
    // The chapter playing, as YouTube's "· Title ›": a click opens the
    // description at its chapter list.
    m_chapter = new ChapterButton;
    m_chapter->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_chapter->setObjectName("videoChapter");
    m_chapter->setCursor(Qt::PointingHandCursor);
    m_chapter->setFlat(true);
    m_chapter->setToolTip(QStringLiteral("Show the chapters"));
    m_chapter->setStyleSheet(QStringLiteral("QPushButton { color: #e8e8e8; background: transparent; border: none; padding: 0 6px; }"
                                            "QPushButton:hover { color: #ffffff; }"));
    m_chapter->hide();
    connect(m_chapter, &QPushButton::clicked, this, [this] {
        setExpanded(true);
        QTimer::singleShot(0, this, [this] {
            if (auto *area = findChild<QScrollArea *>())
                area->ensureWidgetVisible(m_card, 0, 40);
        });
    });
    // A stream on air (Batın, 2026-11-09): a red "LIVE" at its edge; paused
    // or wound back, "Go live" takes it to what is on air now.
    m_live = new QPushButton;
    m_live->setCursor(Qt::PointingHandCursor);
    m_live->setFlat(true);
    m_live->hide();
    connect(m_live, &QPushButton::clicked, this, [this] { if (onGoLive) onGoLive(); });

    // Subtitles, quality and speed open note menus, as YouTube's gear does.
    m_subs = glyphButton(QString(QChar(0xE7F0)), "Subtitles");
    connect(m_subs, &QPushButton::clicked, this, [this] {
        FadingMenu menu(this);
        bool any = false;
        bool on = false;
        // The video's own first, YouTube's machine translations apart
        // (captions.lua names them): those may be refused.
        const QString byMachine = QStringLiteral(" (auto-translated)");
        QVariantList tracks = m_tracks;
        std::stable_partition(tracks.begin(), tracks.end(), [&](const QVariant &v) {
            return !v.toMap().value("title").toString().endsWith(byMachine);
        });
        bool apart = false;
        for (const QVariant &v : std::as_const(tracks)) {
            const QVariantMap t = v.toMap();
            if (t.value("type").toString() != "sub")
                continue;
            const bool machine = t.value("title").toString().endsWith(byMachine);
            if (machine && any && !apart)
                menu.addSeparator();
            apart |= machine;
            any = true;
            QString name = t.value("title").toString();
            const QString lang = t.value("lang").toString();
            if (name.isEmpty())
                name = lang.isEmpty() ? QStringLiteral("Track %1").arg(t.value("id").toInt()) : lang;
            else if (!lang.isEmpty() && !machine)
                name += QStringLiteral(" (%1)").arg(lang);
            QAction *a = menu.addAction(name);
            a->setCheckable(true);
            a->setChecked(t.value("selected").toBool());
            on |= t.value("selected").toBool();
            const QVariant id = t.value("id");
            connect(a, &QAction::triggered, this, [this, id] { if (onSubtitle) onSubtitle(id); });
        }
        if (!any) {
            menu.addAction("This video has no subtitles")->setEnabled(false);
        } else {
            menu.addSeparator();
            QAction *off = menu.addAction("Off");
            off->setCheckable(true);
            off->setChecked(!on);
            connect(off, &QAction::triggered, this, [this] { if (onSubtitle) onSubtitle(QStringLiteral("no")); });
        }
        execAbove(menu, m_subs);
    });
    m_quality = textButton(QStringLiteral("Auto"), "Quality");
    connect(m_quality, &QPushButton::clicked, this, [this] {
        FadingMenu menu(this);
        QList<int> heights;
        for (int h : kHeights)
            if (h == 0 || m_maxHeight <= 0 || h <= m_maxHeight)
                heights << h;
        // A video smaller than every step (240p) still offers its own size.
        if (m_maxHeight > 0 && !heights.contains(m_maxHeight))
            heights.insert(1, m_maxHeight);
        for (int h : heights) {
            QAction *a = menu.addAction(h > 0 ? QStringLiteral("Up to %1p").arg(h) : QStringLiteral("Best available"));
            a->setCheckable(true);
            a->setChecked(h == m_cap);
            connect(a, &QAction::triggered, this, [this, h] { if (onQuality) onQuality(h); });
        }
        execAbove(menu, m_quality);
    });
    m_speed = textButton(QStringLiteral("1x"), "Speed");
    connect(m_speed, &QPushButton::clicked, this, [this] {
        FadingMenu menu(this);
        // Any speed up to 5x on a slider, applied as it moves; the usual
        // ones below it (a friend of Batin's watches at 3.5x, 2026-12-05).
        auto *row = new QWidget;
        auto *rowBox = new QVBoxLayout(row);
        rowBox->setContentsMargins(14, 8, 14, 6);
        rowBox->setSpacing(4);
        auto *value = new QLabel(QStringLiteral("%1x").arg(m_speedNow, 0, 'f', 2));
        value->setAlignment(Qt::AlignCenter);
        value->setStyleSheet(QStringLiteral("font-weight: 600;"));
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setRange(5, 100);   // in 0.05x steps: 0.25x .. 5x
        slider->setValue(qBound(5, qRound(m_speedNow * 20), 100));
        slider->setMinimumWidth(200);
        slider->setFocusPolicy(Qt::NoFocus);
        rowBox->addWidget(value);
        rowBox->addWidget(slider);
        connect(slider, &QSlider::valueChanged, this, [this, value](int v) {
            const double s = v / 20.0;
            value->setText(QStringLiteral("%1x").arg(s, 0, 'f', 2));
            if (onSpeed)
                onSpeed(s);
        });
        auto *custom = new QWidgetAction(&menu);
        custom->setDefaultWidget(row);
        menu.addAction(custom);
        menu.addSeparator();
        for (double s : kSpeeds) {
            QAction *a = menu.addAction(s == 1.0 ? QStringLiteral("Normal") : QStringLiteral("%1x").arg(s));
            a->setCheckable(true);
            a->setChecked(qFuzzyCompare(s, m_speedNow));
            connect(a, &QAction::triggered, this, [this, s] { if (onSpeed) onSpeed(s); });
        }
        execAbove(menu, m_speed);
    });
    // This glyph draws larger than the rest at the same size.
    auto *full = glyphButton(QString(QChar(0xE740)), "Full screen (F)", 9);
    connect(full, &QPushButton::clicked, this, [this] { if (onFullScreen) onFullScreen(); });

    auto *row = new QHBoxLayout;
    row->setSpacing(4);
    row->addWidget(previous);
    row->addWidget(m_play);
    row->addWidget(next);
    row->addSpacing(6);
    row->addWidget(back10);
    row->addWidget(fwd10);
    row->addSpacing(6);
    row->addWidget(m_mute);
    row->addWidget(m_volume);
    row->addSpacing(12);
    row->addWidget(m_time);
    row->addWidget(m_chapter);
    row->addSpacing(8);
    row->addWidget(m_live);
    row->addStretch();
    // Repeat and listen only, beside the mini player (Batin, 2026-11-20).
    m_repeat = glyphButton(QString(QChar(0xE8EE)), "Repeat this video");
    connect(m_repeat, &QPushButton::clicked, this, [this] { if (onRepeat) onRepeat(); });
    m_listen = glyphButton(QString(QChar(0xE7F6)), "Listen only audio");
    connect(m_listen, &QPushButton::clicked, this, [this] { if (onListenOnly) onListenOnly(!m_listenOnly); });
    m_autoplay = textButton(QStringLiteral("Autoplay"), "Play the next video when this one ends");
    connect(m_autoplay, &QPushButton::clicked, this, [this] { if (onAutoplay) onAutoplay(); });
    // Autoplay, repeat, listen only and the dub's language live in one menu
    // behind the bar's last button (Batin, 2026-12-18: four buttons in a row
    // crowded it). The buttons stay, unseen, as the place their state is kept.
    for (QPushButton *b : {m_autoplay, m_repeat, m_listen}) {
        b->setParent(bar);
        b->hide();
    }
    m_barMenu = glyphButton(QString(QChar(0xE700)), "Autoplay, repeat, listen only, audio language");
    connect(m_barMenu, &QPushButton::clicked, this, [this] {
        FadingMenu menu(this);
        QAction *autoplay = menu.addAction(QStringLiteral("Autoplay"));
        autoplay->setCheckable(true);
        autoplay->setChecked(static_cast<FlatButton *>(m_autoplay)->isOn());
        connect(autoplay, &QAction::triggered, this, [this] { if (onAutoplay) onAutoplay(); });
        QAction *repeat = menu.addAction(QStringLiteral("Repeat this video"));
        repeat->setCheckable(true);
        repeat->setChecked(static_cast<FlatButton *>(m_repeat)->isOn());
        connect(repeat, &QAction::triggered, this, [this] { if (onRepeat) onRepeat(); });
        if (!m_songVideo) {   // a song's video has "Switch to audio" for that
            QAction *listen = menu.addAction(QStringLiteral("Listen only (audio)"));
            listen->setCheckable(true);
            listen->setChecked(m_listenOnly);
            connect(listen, &QAction::triggered, this, [this] { if (onListenOnly) onListenOnly(!m_listenOnly); });
        }
        if (!m_tracks2.isEmpty()) {
            menu.addSeparator();
            QMenu *lang = menu.addFading(QStringLiteral("Audio language"));
            QAction *first = lang->addAction(m_originalLang.isEmpty() ? QStringLiteral("Original")
                                                                       : QStringLiteral("Original (%1)").arg(m_trackName.value(m_originalLang, m_originalLang)));
            first->setCheckable(true);
            first->setChecked(m_audioNow.isEmpty());
            connect(first, &QAction::triggered, this, [this] { if (onAudioLanguage) onAudioLanguage(QString()); });
            lang->addSeparator();
            for (const auto &[code, name] : std::as_const(m_tracks2)) {
                if (code == m_originalLang)
                    continue;
                QAction *a = lang->addAction(name);
                a->setCheckable(true);
                a->setChecked(code == m_audioNow);
                connect(a, &QAction::triggered, this, [this, code] { if (onAudioLanguage) onAudioLanguage(code); });
            }
        }
        execAbove(menu, m_barMenu);
    });
    auto *miniplayer = glyphButton(QString(), "Mini player (I)");
    static_cast<FlatButton *>(miniplayer)->setPip(true);
    connect(miniplayer, &QPushButton::clicked, this, [this] { if (onMinimize) onMinimize(); });
    row->addWidget(miniplayer);
    // The dub's language, shown only for a video dubbed into others (Batin, 2026-11-21).
    m_audio = textButton(QStringLiteral("EN"), "Audio language");
    m_audio->hide();
    connect(m_audio, &QPushButton::clicked, this, [this] {
        FadingMenu menu(this);
        QAction *first = menu.addAction(m_originalLang.isEmpty() ? QStringLiteral("Original")
                                                                 : QStringLiteral("Original (%1)").arg(m_trackName.value(m_originalLang, m_originalLang)));
        first->setCheckable(true);
        first->setChecked(m_audioNow.isEmpty());
        connect(first, &QAction::triggered, this, [this] { if (onAudioLanguage) onAudioLanguage(QString()); });
        menu.addSeparator();
        for (const auto &[code, name] : std::as_const(m_tracks2)) {
            if (code == m_originalLang)
                continue;
            QAction *a = menu.addAction(name);
            a->setCheckable(true);
            a->setChecked(code == m_audioNow);
            connect(a, &QAction::triggered, this, [this, code] { if (onAudioLanguage) onAudioLanguage(code); });
        }
        execAbove(menu, m_audio);
    });
    m_audio->setParent(bar);   // its menu is the More menu's now
    // The stream's chat, put away or brought back (Batin, 2026-12-24).
    m_chatButton = glyphButton(QString(QChar(0xE8F2)), "Live chat");
    m_chatButton->hide();
    connect(m_chatButton, &QPushButton::clicked, this, [this] { m_chat->setOpen(!m_chat->isOpen()); });
    row->addWidget(m_chatButton);
    row->addWidget(m_subs);
    row->addWidget(m_quality);
    row->addWidget(m_speed);
    // Cinema or the normal view (Batin, 2026-11-21), beside full screen as
    // on YouTube.
    m_cinemaButton = glyphButton(QString(), m_cinema ? QStringLiteral("Normal view (T)") : QStringLiteral("Cinema view (T)"));
    static_cast<FlatButton *>(m_cinemaButton)->setView(m_cinema ? 2 : 1);
    connect(m_cinemaButton, &QPushButton::clicked, this, [this] { if (onCinema) onCinema(); });
    row->addWidget(m_cinemaButton);
    row->addWidget(m_barMenu);
    row->addWidget(full);
    m_wideOnly = {back10, fwd10, m_volume, m_barMenu, miniplayer, m_subs, m_quality, m_speed,
                  m_cinemaButton};   // m_audio is shown by setAudioTracks alone
    m_seekTip = new QLabel(bar);
    m_seekTip->setObjectName("seekTip");
    m_seekTip->setAlignment(Qt::AlignCenter);
    m_seekTip->hide();
    auto *column = new QVBoxLayout(bar);
    // Narrowed over the small picture in the now playing view: the window
    // may be as narrow as what is left in it.
    column->setSizeConstraint(QLayout::SetNoConstraint);
    column->setContentsMargins(14, 30, 14, 8);
    column->setSpacing(2);
    column->addWidget(m_seek);
    column->addLayout(row);
    // Zoomed, only the time and the chapter grew, beside buttons that stayed
    // small (2026-12-28). All of the bar goes with the zoom now, to 120% as
    // the window's own controls do.
    const auto grow = [this, bar, previous, next, back10, fwd10](qreal z) {
        g_barZoom = z;
        for (QWidget *w : std::initializer_list<QWidget *>{previous, next, back10, fwd10})
            w->setFixedSize(qRound(32 * z), qRound(32 * z));
        m_play->setFixedSize(qRound(36 * z), qRound(36 * z));
        m_volume->setFixedWidth(qRound(84 * z));
        QFont words = QApplication::font();
        words.setPointSizeF(words.pointSizeF() / theme::zoom() * z);
        m_time->setFont(words);
        m_chapter->setFont(words);
        for (QPushButton *b : bar->findChildren<QPushButton *>())
            b->updateGeometry();
    };
    grow(theme::chromeZoom());
    theme::whenChanged(bar, [grow] { grow(theme::chromeZoom()); });
    // A narrow picture: at 120% the buttons left the time no room.
    bar->fit = [bar, grow] {
        const int need = bar->layout()->minimumSize().width();
        if (need <= 0 || bar->width() < 100)
            return;
        const qreal most = theme::chromeZoom();
        const qreal room = std::floor(bar->width() * g_barZoom / need * 20) / 20;
        const qreal z = qBound(qMin(1.0, most), room, most);
        // Growing back needs a step more than shrinking: sizes are whole
        // pixels, and it would go back and forth between two.
        if (z > g_barZoom - 0.01 && z < g_barZoom + 0.04)
            return;
        const int bottom = bar->geometry().bottom();
        grow(z);
        bar->layout()->activate();
        const int height = bar->sizeHint().height();
        bar->setGeometry(bar->x(), bottom + 1 - height, bar->width(), height);
    };
    return bar;
}

QWidget *VideoPage::buildMini()
{
    auto *window = new MiniWindow;
    m_miniWindow = window;
    auto *face = new MiniFace;
    face->corner = 8;
    face->carry = window;
    window->face = face;
    face->twice = [this] { if (onRestore) onRestore(); };
    face->moved = [this](const QPoint &at, bool sized) { if (onMiniMoved) onMiniMoved(at, sized); };
    m_miniPlay = new icons::IconButton(icons::Icon::Pause, 40, "Play / pause", face);
    m_miniPlay->setRound(QColor(255, 255, 255, 230), Qt::white, QColor(16, 15, 20));
    connect(m_miniPlay, &QAbstractButton::clicked, this, [this] { if (onTogglePause) onTogglePause(); });
    auto *expand = miniButton(QString(QChar(0xE740)), "Back to the video");
    expand->setParent(face);
    connect(expand, &QPushButton::clicked, this, [this] { if (onRestore) onRestore(); });
    auto *pin = miniButton(QString(QChar(0xE718)), "Keep on top of other windows");
    pin->setParent(face);
    connect(pin, &QPushButton::clicked, this, [this, pin, window] {
        // Above every other program's windows too, as a picture in picture,
        // and still there when the app is minimised.
        m_pinned = !m_pinned;
        static_cast<FlatButton *>(pin)->setOn(m_pinned);
        pin->setToolTip(m_pinned ? "Stop keeping on top" : "Keep on top of other windows");
        window->pinned = m_pinned;
        window->applyPin(m_owner);
        if (onMiniPinned)
            onMiniPinned(m_pinned);
    });
    face->zoomed = [window](double factor) { window->zoomBy(factor); };
    auto *close = miniButton(QString(QChar(0xE8BB)), "Close (pauses the video)");
    close->setParent(face);
    connect(close, &QPushButton::clicked, this, [this] { if (onCloseMini) onCloseMini(); });
    // Back and forward, the bar, the sound, the time, subtitles and full
    // screen, as YouTube's mini player has (Batın, 2026-11-11).
    auto *back = new icons::IconButton(icons::Icon::Back10, 32, "Back (Left)", face);
    back->setColors(QColor(240, 240, 245), Qt::white);
    connect(back, &QAbstractButton::clicked, this, [this] { if (onSkip) onSkip(-icons::skipSeconds()); });
    auto *forward = new icons::IconButton(icons::Icon::Forward10, 32, "Forward (Right)", face);
    forward->setColors(QColor(240, 240, 245), Qt::white);
    connect(forward, &QAbstractButton::clicked, this, [this] { if (onSkip) onSkip(icons::skipSeconds()); });
    m_miniSeek = new QSlider(Qt::Horizontal, face);
    m_miniSeek->setObjectName("seek");
    m_miniSeek->setRange(0, kSeekSteps);
    m_miniSeek->setCursor(Qt::PointingHandCursor);
    connect(m_miniSeek, &QSlider::sliderPressed, this, [this] { m_miniDragging = true; });
    connect(m_miniSeek, &QSlider::sliderReleased, this, [this] {
        m_miniDragging = false;
        if (onSeek && m_duration > 0)
            onSeek(m_duration * m_miniSeek->value() / kSeekSteps);
    });
    m_miniTime = new QLabel(face);
    m_miniTime->setStyleSheet(QStringLiteral("QLabel { color: rgb(240,240,245); background: transparent; }"));
    m_miniTime->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_miniMute = miniButton(QString(QChar(0xE767)), "Mute");
    m_miniMute->setParent(face);
    connect(m_miniMute, &QPushButton::clicked, this, [this] { if (onToggleMute) onToggleMute(); });
    m_miniVolume = new QSlider(Qt::Horizontal, face);
    m_miniVolume->setRange(0, volumescale::most());
    m_miniVolume->setCursor(Qt::PointingHandCursor);
    connect(m_miniVolume, &QSlider::valueChanged, this, [this](int v) {
        if ((m_miniVolume->isSliderDown() || m_miniVolume->underMouse()) && onVolume)
            onVolume(v);
    });
    m_miniSubs = miniButton(QString(QChar(0xE7F0)), "Subtitles");
    m_miniSubs->setParent(face);
    // As the C key: "auto" picked nothing while subtitles do not come on by
    // themselves, and the button did nothing (Batin, 2026-12-25).
    connect(m_miniSubs, &QPushButton::clicked, this, [this] { if (onToggleSubtitles) onToggleSubtitles(); });
    auto *full = miniButton(QString(QChar(0xE1D9)), "Full screen");
    full->setParent(face);
    connect(full, &QPushButton::clicked, this, [this] { if (onFullScreen) onFullScreen(); });
    face->buttons = {m_miniPlay, expand, pin, close, back, forward, m_miniSeek, m_miniTime,
                     m_miniMute, m_miniVolume, m_miniSubs, full};
    face->setMouseTracking(true);   // the resize cursor at its edges
    for (QWidget *b : std::as_const(face->buttons))
        b->hide();
    return face;
}

void VideoPage::setList(const QString &name, const QVector<Entry> &entries, bool playlist)
{
    static_cast<ElidedLabel *>(m_listName)->setFullText(name);
    m_list->clear();
    for (const Entry &e : entries) {
        auto *item = new QListWidgetItem(e.title);
        item->setData(kTargetRole, e.target);
        m_list->addItem(item);
    }
    m_playlist = playlist;
    m_listNow.clear();
    m_listCount->setVisible(playlist);
    m_listBox->layout()->setContentsMargins(playlist ? QMargins(12, 12, 6, 6) : QMargins());
    theme::style(m_listBox, playlist ? QStringLiteral("QWidget#sideBox { border: 1px solid @line; border-radius: 12px; }") : QString());
    m_list->setVerticalScrollBarPolicy(playlist ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    if (!playlist)
        setRelated({});
    fitList();
}

void VideoPage::fitList()
{
    const int row = int(84 * theme::zoom());
    const int all = qMax(1, m_list->count()) * row + 4;
    // A playlist's box is as tall as the picture beside it at most, and
    // five rows or so where it is not beside it.
    const int head = m_listName->sizeHint().height() + 30;
    const int room = m_stacked || m_cinema ? row * 5 : qMax(row * 4, m_player->height() - head);
    m_list->setFixedHeight(m_playlist ? qMin(all, room) : all);
    m_relatedList->setFixedHeight(qMax(1, m_relatedList->count()) * row + 4);
}

void VideoPage::setRelated(const QVector<Entry> &entries, bool more)
{
    if (!more)
        m_relatedList->clear();
    for (const Entry &e : entries) {
        auto *item = new QListWidgetItem(e.title);
        item->setData(kTargetRole, e.target);
        m_relatedList->addItem(item);
    }
    m_relatedName->setVisible(m_relatedList->count() > 0);
    m_relatedList->setVisible(m_relatedList->count() > 0);
    fitList();
}

void VideoPage::setPlaying(const QString &target, const QString &title, const QString &channel, const QString &link)
{
    if (link != m_link)
        setDescription(QString());
    // Its comments, unless Settings turned them off.
    {
        QString id = ytmusic::videoIdIn(link);
        if (id.isEmpty())
            id = ytmusic::videoIdIn(target);
        // Another video starts at the top of its page, as on YouTube: left
        // down in one's comments, the next opened there, its picture out of
        // sight (Batin, 2026-12-24). The same video gone back to stays put.
        if (!id.isEmpty() && id != m_pageOf) {
            m_pageOf = id;
            m_page->verticalScrollBar()->setValue(0);
        }
        const bool chatting = !id.isEmpty() && m_chat->video() == id;
        m_comments->setVideo(!chatting && QSettings().value("video/comments", true).toBool() ? id : QString());
        QTimer::singleShot(0, this, &VideoPage::checkComments);
    }
    m_title->setText(title);
    if (!channel.isEmpty() || link != m_link)
        m_channel->setText(channel);
    if (link != m_link) {
        setChannel(QString(), false);
        setChannelFace(QPixmap());
        setSubscribers(-1);
        setRating(0);
        m_tracks2.clear();   // its own dubs come with its description
        m_audio->hide();
    }
    m_link = link;
    for (int i = 0; i < m_list->count(); ++i) {
        QListWidgetItem *item = m_list->item(i);
        const bool now = item->data(kTargetRole).toString() == target;
        item->setData(kNowRole, now);
        if (now && m_playlist) {
            m_listCount->setText(QStringLiteral("%1 / %2").arg(i + 1).arg(m_list->count()));
            if (m_listNow != target) {   // once for each video: the box stays where it is scrolled after
                m_listNow = target;
                m_list->scrollToItem(item, QAbstractItemView::PositionAtTop);
            }
        }
    }
}

void VideoPage::setSongVideo(bool song)
{
    m_toAudio->setVisible(song);
    m_songVideo = song;   // no "Open in mpv's window" in the "..." menu
    // A song's video has "Switch to audio" for that; the More menu leaves it out.
    m_listen->hide();
}

void VideoPage::setAutoplay(bool on)
{
    static_cast<FlatButton *>(m_autoplay)->setOn(on);
    m_autoplay->setToolTip(on ? QStringLiteral("Autoplay is on: the next video plays when this one ends")
                              : QStringLiteral("Autoplay is off: the video stops at its end"));
}

QVector<VideoPage::Entry> VideoPage::related() const
{
    QVector<Entry> out;
    for (int i = 0; i < m_relatedList->count(); ++i)
        out.append({m_relatedList->item(i)->text(), m_relatedList->item(i)->data(kTargetRole).toString()});
    return out;
}

void VideoPage::setUpNextCover(const QString &id, const QPixmap &cover)
{
    auto *card = static_cast<UpNextCard *>(m_upNext);
    for (NextUp &video : card->videos)
        if (video.id == id)
            video.cover = cover;
    card->update();
}

void VideoPage::showUpNext(const QVector<NextUp> &videos, int seconds)
{
    auto *card = static_cast<UpNextCard *>(m_upNext);
    card->videos = videos;
    for (NextUp &video : card->videos)
        video.title = video.title.trimmed();   // a list's lines begin with a space
    card->left = seconds;
    card->row = false;   // placeUpNext sees whether they fit
    card->lay();
    card->update();
    if (seconds > 0)
        card->tick.start();
    else
        card->tick.stop();
    m_upNextOn = true;
}

void VideoPage::dimPicture(bool on)
{
    if (m_dimmed == on)
        return;
    m_dimmed = on;
    if (onDim)
        onDim(on);
}

void VideoPage::hideUpNext()
{
    auto *card = static_cast<UpNextCard *>(m_upNext);
    card->tick.stop();
    m_upNextOn = false;
    card->hide();
    dimPicture(false);
}

void VideoPage::placeUpNext(const QRect &picture, const QRect &visible)
{
    // Laid out on the whole picture and cut to what shows of it, so it
    // scrolls away with the video. Fitted to the part in view, it shrank and
    // jumped as the page scrolled, and the dark behind it went on and off
    // (Batin, 2026-12-24: hard on the eyes).
    auto *card = static_cast<UpNextCard *>(m_upNext);
    // Clear of the controls along the bottom.
    const int room = picture.height() - 110;
    const int n = int(card->videos.size());
    QSize size;
    bool row = false;
    if (m_upNextOn && n > 1 && card->left <= 0) {
        const int gaps = (n - 1) * UpNextCard::kGap;
        int each = qMin(qBound(150, picture.width() / 4, 380), (picture.width() - 48 - gaps) / n);
        while (each >= 150 && UpNextCard::rowTall(each) > room)
            each -= 10;
        if (each >= 150) {
            row = true;
            size = QSize(each * n + gaps, UpNextCard::rowTall(each));
        }
    }
    if (!row) {
        // A little over YouTube's quarter of the picture's width.
        int wide = qBound(240, picture.width() * 3 / 10, 480);
        while (wide > 140 && UpNextCard::tall(wide) > room)
            wide -= 10;
        if (m_upNextOn && picture.width() >= 300 && UpNextCard::tall(wide) <= room)
            size = QSize(wide, UpNextCard::tall(wide));
    }
    if (card->row != row) {
        card->row = row;
        card->update();
    }
    dimPicture(!size.isEmpty());
    const QRect at(QPoint(picture.center().x() - size.width() / 2, picture.top() + (room - size.height()) / 2 + 20), size);
    const QRect shown = at.intersected(visible);
    if (size.isEmpty() || shown.isEmpty()) {
        card->hide();
        return;
    }
    card->setGeometry(at);
    if (shown == at)
        card->clearMask();
    else
        card->setMask(QRegion(shown.translated(-at.topLeft())));
    card->lay();
    card->show();
    card->raise();
    keepUnderDialogs();
}

void VideoPage::setRepeat(bool on)
{
    static_cast<FlatButton *>(m_repeat)->setOn(on);
    m_repeat->setToolTip(on ? QStringLiteral("Repeat this video: on") : QStringLiteral("Repeat this video"));
}

void VideoPage::setCover(bool on, const QPixmap &cover)
{
    if (on && !cover.isNull())
        m_coverPix = cover;
    if (on == m_coverOn) {
        m_screen->update();
        return;
    }
    m_coverOn = on;
    m_coverPlay->setVisible(on);
    m_backToVideo->setVisible(m_listenOnly && !on);   // the cover's play button, not that one
    m_screen->update();
}

void VideoPage::setListenOnly(bool on)
{
    if (on == m_listenOnly)
        return;
    m_listenOnly = on;
    static_cast<FlatButton *>(m_listen)->setOn(on);
    m_listen->setToolTip(on ? QStringLiteral("Back to video") : QStringLiteral("Listen only audio"));
    m_backToVideo->setVisible(on && !m_coverOn);
    m_quality->setEnabled(!on);
    setQualityCap(m_cap);
    m_screen->update();
}

void VideoPage::setDescription(const QString &text, const QString &meta, const QString &fullMeta)
{
    // "607K views · 1d ago", and opened the whole of it (Batin, 2026-11-21).
    m_metaShort = meta;
    m_metaFull = fullMeta.isEmpty() ? meta : fullMeta;
    m_meta->setText(meta);
    m_meta->setVisible(!meta.isEmpty());
    m_descriptionText = text.trimmed();
    showDescription();
    m_hasDescription = !text.trimmed().isEmpty() || !meta.isEmpty() || !m_chapters.isEmpty();
    m_card->setVisible(m_hasDescription);
    setExpanded(false);
}

void VideoPage::setLiveChat(const QString &videoId)
{
    m_chat->setVideo(videoId);
    showChatButton();
    if (!videoId.isEmpty())
        m_comments->setVideo(QString());   // a stream has none until it ends
}

void VideoPage::setMeta(const QString &meta, const QString &fullMeta)
{
    m_metaShort = meta;
    m_metaFull = fullMeta;
    m_meta->setText(m_expanded ? m_metaFull : m_metaShort);
    m_meta->setVisible(!meta.isEmpty());
}

void VideoPage::showDescription()
{
    QString html = linkify(m_descriptionText);
    // YouTube's "Chapters" under the text: each a time that jumps there.
    // Not when the description lists them itself (most do: the chapters
    // come from it), which showed them twice.
    bool listed = m_chapters.size() > 1;
    for (int i = 1; listed && i < m_chapters.size(); ++i)
        listed = m_descriptionText.contains(clock(m_chapters[i].first));
    if (!m_chapters.isEmpty() && !listed) {
        if (!html.isEmpty())
            html += QStringLiteral("<br><br>");
        html += QStringLiteral("<b>Chapters</b><br>");
        for (const auto &[at, title] : m_chapters)
            html += QStringLiteral("<a href=\"seek:%1\">%2</a>&nbsp;&nbsp;%3<br>")
                        .arg(at).arg(clock(at), title.toHtmlEscaped());
    }
    m_description->setHtml(html);
    m_description->setVisible(!html.isEmpty());
}

int VideoPage::chapterAt(double seconds) const
{
    int found = -1;
    for (int i = 0; i < m_chapters.size(); ++i)
        if (m_chapters[i].first <= seconds + 0.25)
            found = i;
    return found;
}

void VideoPage::setChapters(const QVariantList &chapters)
{
    QVector<QPair<double, QString>> list;
    for (const QVariant &v : chapters) {
        const QVariantMap c = v.toMap();
        list.append({c.value("time").toDouble(), c.value("title").toString().trimmed()});
    }
    if (list == m_chapters)
        return;
    m_chapters = list;
    m_chapter->setVisible(false);
    m_chapterMarks->update();
    showDescription();
    if (!m_chapters.isEmpty()) {
        m_hasDescription = true;
        m_card->setVisible(true);
    }
    setExpanded(m_expanded);
    setTimes(m_positionNow, m_duration);
}

void VideoPage::setExpanded(bool expanded)
{
    m_expanded = expanded;
    m_meta->setText(expanded ? m_metaFull : m_metaShort);
    const int collapsed = m_description->fontMetrics().lineSpacing() * kCollapsedLines + 2;
    m_description->document()->setTextWidth(m_description->viewport()->width());
    const int whole = int(m_description->document()->size().height()) + 2;
    // Open, all of it shows, and the area under the player scrolls instead.
    m_description->setFixedHeight(expanded ? whole : qMin(whole, collapsed));
    m_description->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_description->verticalScrollBar()->setValue(0);

    m_more->setText(expanded ? QStringLiteral("Show less") : QStringLiteral("...more"));
    m_more->setVisible(expanded || whole > collapsed);
    m_card->setCursor(expanded ? Qt::ArrowCursor : Qt::PointingHandCursor);
    // The box's new height is only in the layout's size once it has been
    // laid out again; until then the player would keep the room it needs.
    m_info->layout()->activate();
    fitPlayer();
    QTimer::singleShot(0, this, &VideoPage::fitPlayer);
}

void VideoPage::setLive(bool live, bool behind)
{
    m_isLive = live;
    m_live->setVisible(live);
    showSubtitlesButton();
    if (!live)
        return;
    m_live->setText(behind ? QStringLiteral("●  Go live") : QStringLiteral("●  LIVE"));
    m_live->setToolTip(behind ? QStringLiteral("Back to what is on air now") : QStringLiteral("Watching live"));
    m_live->setEnabled(behind);
    m_live->setStyleSheet(QStringLiteral("QPushButton { background: transparent; border: none; padding: 2px 6px;"
                                         " font-weight: 700; color: %1; }"
                                         "QPushButton:hover { color: #ffffff; }")
                              .arg(behind ? QStringLiteral("#b0b0b0") : QStringLiteral("#ff4d4d")));
}

void VideoPage::setListPlace(int position, int count)
{
    // Previous/next belong to a list of videos (a playlist, a channel's
    // videos played in order): a single video has none, and long videos
    // made them read oddly (Batin, 2026-12-11). Up next and autoplay stay.
    const bool list = count > 1;
    m_previousButton->setVisible(list && position > 0);
    m_nextButton->setVisible(list && position < count - 1);
}

double VideoPage::liveOffset(double duration)
{
    // YouTube gives the last hour of a stream, so its timeline said 1:00 of
    // one four hours old (Batin, 2026-12-24). Held once found: the end comes
    // in steps of a segment, and the clock would jump with it.
    if (!m_isLive || m_liveSince <= 0 || duration <= 0)
        return 0;
    const double before = qMax(0.0, double(QDateTime::currentSecsSinceEpoch() - m_liveSince) - duration);
    if (m_liveOffset <= 0 || qAbs(before - m_liveOffset) > 20)
        m_liveOffset = before;
    return m_liveOffset;
}

void VideoPage::clearTimes()
{
    // The last one's stood there until the new video played, two seconds or
    // more (Batin, 2026-12-28).
    m_timesLink.clear();
    m_duration = -1;
    setTimes(-1, -1);
}

void VideoPage::setTimes(double position, double duration)
{
    // The same video reopened (a quality or dub change, a retry): its
    // length and place are known, so the bar stays there instead of
    // going to --:-- and 0 while it loads (Batin, 2026-12-11).
    if ((position < 0 || duration <= 0) && m_timesLink == m_link && m_duration > 0)
        return;
    if (position >= 0 && duration > 0)
        m_timesLink = m_link;
    if (m_chapterMarks && !qFuzzyCompare(duration + 1, m_duration + 1))
        m_chapterMarks->update();
    m_duration = duration;
    m_positionNow = position;
    // On air the end keeps moving: only how long it has been watched. The
    // bar still shows where it is in the hour or so that can be wound back,
    // its right end being what is on air now.
    if (m_chapter) {
        const int c = m_isLive ? -1 : chapterAt(position);
        const QString title = c >= 0 ? m_chapters[c].second : QString();
        if (!title.isEmpty())
            m_chapter->setText(title);
        m_chapter->setVisible(!title.isEmpty());
    }
    if (m_isLive)
        m_time->setText(clock(position + liveOffset(duration)));
    else if (m_showLeft && duration > 0 && position >= 0)
        m_time->setText(QStringLiteral("-") + clock(qMax(0.0, duration - position)) + QStringLiteral(" / ") + clock(duration));
    else
        m_time->setText(clock(position) + QStringLiteral(" / ") + clock(duration));
    if (!m_dragging)
        m_seek->setValue(duration > 0 && position >= 0 ? int(position / duration * kSeekSteps) : 0);
    if (m_miniTime) {
        m_miniTime->setText(m_time->text());
        if (!m_miniDragging)
            m_miniSeek->setValue(duration > 0 && position >= 0 ? int(position / duration * kSeekSteps) : 0);
    }
}

void VideoPage::setPaused(bool paused)
{
    m_paused = paused;
    m_play->setIcon(paused ? icons::Icon::Play : icons::Icon::Pause);
    m_miniPlay->setIcon(paused ? icons::Icon::Play : icons::Icon::Pause);
}

void VideoPage::showChatButton()
{
    // Not in full screen: the chat is on the page.
    m_chatButton->setVisible(!m_controlsCompactNow && !m_full && !m_chat->video().isEmpty());
    static_cast<FlatButton *>(m_chatButton)->setOn(m_chat->isOpen());
    m_chatButton->setToolTip(m_chat->isOpen() ? QStringLiteral("Hide the live chat") : QStringLiteral("Show the live chat"));
}

void VideoPage::showSubtitlesButton()
{
    // YouTube gives a stream on air none outside its own page: a button that
    // could only say so is left out.
    const bool any = std::any_of(m_tracks.cbegin(), m_tracks.cend(),
                                 [](const QVariant &v) { return v.toMap().value("type").toString() == QLatin1String("sub"); });
    m_subs->setVisible(!m_controlsCompactNow && (!m_isLive || any));
}

void VideoPage::setTracks(const QVariantList &tracks)
{
    m_tracks = tracks;
    showSubtitlesButton();
    bool on = false;
    for (const QVariant &v : tracks)
        if (v.toMap().value("type").toString() == "sub" && v.toMap().value("selected").toBool())
            on = true;
    static_cast<FlatButton *>(m_subs)->setOn(on);
    if (m_miniSubs) {
        static_cast<FlatButton *>(m_miniSubs)->setOn(on);
        bool any = false;
        for (const QVariant &v : tracks)
            if (v.toMap().value("type").toString() == "sub")
                any = true;
        static_cast<MiniFace *>(m_mini)->subtitles = any;
        static_cast<MiniFace *>(m_mini)->refresh();
    }
}

void VideoPage::setQualityCap(int height)
{
    m_cap = height;
    // Listening only, the format is sound's: no picture to have a size.
    if (m_listenOnly)
        m_quality->setText(QStringLiteral("Audio"));
    else
        m_quality->setText(height > 0 ? QStringLiteral("%1p").arg(height) : QStringLiteral("Best"));
}

void VideoPage::setSpeed(double speed)
{
    m_speedNow = speed;
    m_speed->setText(qFuzzyCompare(speed, 1.0) ? QStringLiteral("1x") : QStringLiteral("%1x").arg(QString::number(speed, 'g', 3)));
}

std::pair<QString, QString> VideoPage::rowAt(const QWidget *viewport, const QPoint &at) const
{
    QListWidgetItem *item = viewport == m_list->viewport() ? m_list->itemAt(at)
                            : viewport == m_relatedList->viewport() ? m_relatedList->itemAt(at) : nullptr;
    return item ? std::pair{item->data(kTargetRole).toString(), item->text()} : std::pair<QString, QString>{};
}

void VideoPage::fitVolume()
{
    for (QSlider *bar : {m_volume, m_miniVolume}) {
        if (!bar)
            continue;
        const QSignalBlocker quiet(bar);
        bar->setMaximum(volumescale::most());
    }
}

void VideoPage::setVolume(int volume)
{
    if (!m_volume->isSliderDown()) {
        const QSignalBlocker quiet(m_volume);
        m_volume->setValue(volume);
    }
    m_mute->setText(QString(QChar(volume <= 0 ? 0xE74F : 0xE767)));
    m_mute->setToolTip(volume <= 0 ? "Unmute" : "Mute");
    if (m_miniVolume) {
        if (!m_miniVolume->isSliderDown()) {
            const QSignalBlocker quiet(m_miniVolume);
            m_miniVolume->setValue(volume);
        }
        m_miniMute->setText(m_mute->text());
        m_miniMute->setToolTip(m_mute->toolTip());
    }
}

void VideoPage::setAspect(double aspect)
{
    if (aspect <= 0.1 || qFuzzyCompare(aspect, m_aspect))
        return;
    m_aspect = aspect;
    static_cast<MiniWindow *>(m_miniWindow)->aspect = qBound(0.5, aspect, 2.6);
    placeScreen();
}

void VideoPage::setPoppedOut(bool out)
{
    m_popped = out;
    m_away->setVisible(out);
    m_screen->setVisible(!out);
}

void VideoPage::setFullScreen(bool full)
{
    m_full = full;
    setCinema(m_cinema);
}

void VideoPage::setCinema(bool cinema)
{
    m_cinema = cinema;
    if (m_cinemaButton) {
        static_cast<FlatButton *>(m_cinemaButton)->setView(cinema ? 2 : 1);
        m_cinemaButton->setToolTip(cinema ? QStringLiteral("Normal view (T)") : QStringLiteral("Cinema view (T)"));
    }
    // The seek line moves from under the mouse: its picture was left hanging
    // over the video (seen, 2026-11-21).
    if (m_seekPreview)
        hideSeekPreview();
    m_info->setVisible(!m_full);
    m_side->setVisible(!m_full);
    showChatButton();
    // Full screen is the picture alone: nothing to scroll to.
    m_page->setVerticalScrollBarPolicy(m_full ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    if (m_full)
        m_page->verticalScrollBar()->setValue(0);
    m_grid->setContentsMargins(m_full ? QMargins() : m_cinema ? QMargins(16, 14, 16, 12) : QMargins(24, 20, 20, 12));
    arrange();
    fitPlayer();
}

void VideoPage::refreshCovers() const
{
    m_relatedList->viewport()->update();
    m_list->viewport()->update();
}

void VideoPage::resizeEvent(QResizeEvent *)
{
    if (!m_full && sideFits() == m_stacked)
        arrange();
    fitPlayer();
    if (!m_expanded && m_hasDescription)
        setExpanded(false);   // "...more" only while there is more
}

void VideoPage::setControlsCompact(bool compact)
{
    for (QWidget *w : std::as_const(m_wideOnly))
        w->setVisible(!compact);
    m_controlsCompactNow = compact;
    m_audio->hide();   // in the More menu
    showSubtitlesButton();
    showChatButton();
    m_controls->layout()->activate();
}

void VideoPage::showSeekPreview(int value)
{
    // Only with a picture: the time alone is the tip's (while dragging).
    QPixmap picture = previewAt && m_duration > 0 ? previewAt(m_duration * value / kSeekSteps) : QPixmap();
    m_previewValue = value;
    auto *card = static_cast<SeekPreview *>(m_seekPreview);
    if (picture.isNull() || !m_controls->isVisible()) {
        card->hide();
        if (!m_dragging)
            m_seekTip->hide();
        return;
    }
    // 176 px wide (YouTube's), the frame's shape kept.
    const int w = 176;
    const int h = qMax(40, int(w * double(picture.height()) / qMax(1, picture.width())));
    card->picture = picture;
    card->time = clock(m_duration * value / kSeekSteps + liveOffset(m_duration));
    card->resize(w + 2, h + 2 + 24);
    const int handle = 12;
    const int at = m_seek->x() + handle / 2 + QStyle::sliderPositionFromValue(0, kSeekSteps, value, m_seek->width() - handle);
    const QPoint barTop = m_controls->mapToGlobal(QPoint(0, m_seek->y()));
    const int left = m_controls->mapToGlobal(QPoint(0, 0)).x();
    const int x = qBound(left + 4, m_controls->mapToGlobal(QPoint(at, 0)).x() - card->width() / 2,
                         left + m_controls->width() - card->width() - 4);
    card->move(x, barTop.y() - card->height() - 6);
    card->update();
    card->show();
    card->raise();
    m_seekTip->hide();   // the card says the time
}

void VideoPage::hideSeekPreview()
{
    m_previewValue = -1;
    m_seekPreview->hide();
}

void VideoPage::refreshSeekPreview()
{
    // The mouse still on the seek line (underMouse is not to be trusted on
    // this floating window), or the handle held.
    const bool over = QRect(m_seek->mapToGlobal(QPoint(0, 0)), m_seek->size()).adjusted(0, -6, 0, 6).contains(QCursor::pos());
    if (m_previewValue >= 0 && (over || m_dragging))
        showSeekPreview(m_previewValue);
}

void VideoPage::showSeekTip(int value)
{
    // Over the handle, in the room the bar leaves above the seek line.
    if (m_duration <= 0)
        return;
    const double when = m_duration * value / kSeekSteps;
    const int c = m_isLive ? -1 : chapterAt(when);
    const QString said = clock(when + liveOffset(m_duration));
    m_seekTip->setText(c >= 0 && !m_chapters[c].second.isEmpty() ? m_chapters[c].second + QStringLiteral("  \u00B7  ") + said : said);
    m_seekTip->adjustSize();
    const int handle = 12;
    const int at = m_seek->x() + handle / 2 +
                   QStyle::sliderPositionFromValue(0, kSeekSteps, value, m_seek->width() - handle);
    const int x = qBound(4, at - m_seekTip->width() / 2, m_controls->width() - m_seekTip->width() - 4);
    m_seekTip->move(x, qMax(2, m_seek->y() - m_seekTip->height() - 4));
    m_seekTip->show();
    m_seekTip->raise();
}

void VideoPage::hideMini()
{
    m_miniWindow->hide();
    for (QWidget *w : {m_miniWindow, static_cast<MiniWindow *>(m_miniWindow)->face})
        if (w && w->testAttribute(Qt::WA_WState_Created) && IsWindowVisible(reinterpret_cast<HWND>(w->winId())))
            ShowWindow(reinterpret_cast<HWND>(w->winId()), SW_HIDE);
}

void VideoPage::setChannelFace(const QPixmap &face)
{
    m_channelFace->setPixmap(face);
    m_channelFace->setVisible(!face.isNull());
}

void VideoPage::setChannelName(const QString &name)
{
    // The video's own answer wins over what the list it came from said.
    if (!name.trimmed().isEmpty())
        m_channel->setText(name);
}

void VideoPage::setSubscribers(qlonglong count)
{
    if (count < 0) {
        m_subscribers->hide();
        return;
    }
    m_subscribers->setText(compactCount(count) + (count == 1 ? QStringLiteral(" subscriber") : QStringLiteral(" subscribers")));
    m_subscribers->show();
}

void VideoPage::setSubscribersText(const QString &text)
{
    m_subscribers->setText(text);
    m_subscribers->setVisible(!text.isEmpty());
}

QString VideoPage::compactCount(qlonglong count)
{
    // YouTube's way: three figures at most, 1.23K, 12.3K, 123K, 1.23M.
    const QLocale english(QLocale::English);
    QString figure;
    if (count < 1000) {
        figure = QString::number(count);
    } else {
        const char *units[] = {"K", "M", "B"};
        double value = double(count);
        int unit = -1;
        while (value >= 1000 && unit < 2) {
            value /= 1000;
            ++unit;
        }
        const int decimals = value < 10 ? 2 : value < 100 ? 1 : 0;
        // Cut, not rounded: 999.9K is not yet 1M.
        const double scale = std::pow(10.0, decimals);
        figure = english.toString(std::floor(value * scale) / scale, 'f', decimals);
        while (figure.contains(QLatin1Char('.')) && (figure.endsWith(QLatin1Char('0')) || figure.endsWith(QLatin1Char('.'))))
            figure.chop(1);
        figure += QLatin1String(units[unit]);
    }
    return figure;
}

void VideoPage::setAudioTracks(const QList<QPair<QString, QString>> &tracks, const QString &original, const QString &picked)
{
    m_tracks2 = tracks;
    m_originalLang = original;
    m_trackName.clear();
    bool has = false;
    for (const auto &[code, name] : tracks) {
        m_trackName.insert(code, name);
        has = has || code == picked;
    }
    // The pick applies when this video has it; otherwise it plays the original.
    m_audioNow = has ? picked : QString();
    const QString shown = m_audioNow.isEmpty() ? original : m_audioNow;
    m_audio->setText(shown.isEmpty() ? QStringLiteral("Audio") : shown.section(QLatin1Char('-'), 0, 0).toUpper());
    m_audio->setToolTip(QStringLiteral("Audio language: %1").arg(m_audioNow.isEmpty() ? QStringLiteral("original")
                                                                                     : m_trackName.value(m_audioNow)));
    m_audio->hide();   // in the More menu
}

void VideoPage::setNotify(bool on)
{
    m_bell->setChecked(on);
    m_bell->setToolTip(on ? QStringLiteral("Notifications on: its new videos show under the bell at the top")
                          : QStringLiteral("Get notified of its new videos"));
}

QString VideoPage::titleText() const { return m_title->text(); }
QString VideoPage::channelText() const { return m_channel->text(); }

void VideoPage::setRating(int rating)
{
    m_rating = rating;
    m_like->setChecked(rating == 1);
    m_dislike->setChecked(rating == -1);
}

void VideoPage::setChannel(const QString &channelId, bool following)
{
    m_channelId = channelId;
    m_follow->setVisible(!channelId.isEmpty());
    m_bell->setVisible(!channelId.isEmpty() && following);
    m_follow->setChecked(following);
    m_follow->setText(following ? QStringLiteral("Following") : QStringLiteral("Follow"));
    for (QLabel *label : {m_channel, m_channelFace}) {
        label->setCursor(channelId.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
        label->setToolTip(channelId.isEmpty() ? QString() : QStringLiteral("Open the channel"));
    }
}

bool VideoPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_seek && event->type() == QEvent::Resize && m_chapterMarks)
        m_chapterMarks->setGeometry(m_seek->rect());
    if (watched == m_time && event->type() == QEvent::MouseButtonRelease &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        m_showLeft = !m_showLeft;
        QSettings().setValue("video/timeLeft", m_showLeft);
        m_time->setToolTip(m_showLeft ? QStringLiteral("Show the time passed") : QStringLiteral("Show the time left"));
        setTimes(m_positionNow, m_duration);
        return true;
    }
    // The timeline's picture under the mouse on the seek line.
    if (watched == m_seek && m_seek) {
        if (event->type() == QEvent::MouseMove && !m_dragging) {
            const int handle = 12;
            const int x = static_cast<QMouseEvent *>(event)->position().toPoint().x() - handle / 2;
            showSeekPreview(QStyle::sliderValueFromPosition(0, kSeekSteps, x, m_seek->width() - handle));
        } else if (event->type() == QEvent::Leave && !m_dragging) {
            hideSeekPreview();
        }
    }
    if ((watched == m_channel || watched == m_channelFace) && event->type() == QEvent::MouseButtonRelease &&
        !m_channelId.isEmpty()) {
        if (onOpenChannel)
            onOpenChannel();
        return true;
    }
    // Over the description the wheel scrolled its text inside the card (the
    // first lines went out of it); on YouTube it scrolls the page.
    if (m_description && watched == m_description->viewport() && event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        QWheelEvent copy(m_page->viewport()->mapFromGlobal(wheel->globalPosition()), wheel->globalPosition(),
                         wheel->pixelDelta(), wheel->angleDelta(), wheel->buttons(), wheel->modifiers(),
                         wheel->phase(), wheel->inverted());
        QApplication::sendEvent(m_page->viewport(), &copy);
        return true;
    }
    if (watched == m_seek && event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        QWidget *target = m_wheelTarget ? m_wheelTarget.data() : m_page->viewport();
        QWheelEvent copy(target->mapFromGlobal(wheel->globalPosition()), wheel->globalPosition(),
                         wheel->pixelDelta(), wheel->angleDelta(), wheel->buttons(), wheel->modifiers(),
                         wheel->phase(), wheel->inverted());
        QApplication::sendEvent(target, &copy);
        return true;
    }
    if (watched == m_player && event->type() == QEvent::Resize)
        placeScreen();
    if (watched == m_screen && event->type() == QEvent::Paint && m_coverOn) {
        // The tab's cover, round as the picture, darkened a little under
        // the play button in its middle.
        QPainter p(m_screen);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.fillRect(m_screen->rect(), theme::panel());
        QPainterPath card;
        card.addRoundedRect(QRectF(m_screen->rect()), m_corner, m_corner);
        p.setClipPath(card);
        p.fillRect(m_screen->rect(), Qt::black);
        if (!m_coverPix.isNull()) {
            const QSizeF box = m_screen->size();
            const QSizeF from = m_coverPix.size();
            const qreal scale = qMax(box.width() / from.width(), box.height() / from.height());
            const QSizeF cut(box.width() / scale, box.height() / scale);
            p.drawPixmap(QRectF(QPointF(0, 0), box), m_coverPix,
                         QRectF(QPointF((from.width() - cut.width()) / 2, (from.height() - cut.height()) / 2), cut));
        }
        p.fillRect(m_screen->rect(), QColor(0, 0, 0, 60));
        m_coverPlay->move((m_screen->width() - m_coverPlay->width()) / 2, (m_screen->height() - m_coverPlay->height()) / 2);
        m_coverPlay->raise();
        return true;
    }
    if (watched == m_screen && event->type() == QEvent::MouseButtonRelease && m_coverOn) {
        if (onCoverPlay)
            onCoverPlay();   // anywhere on the cover, as YouTube's
        return true;
    }
    if (watched == m_screen && event->type() == QEvent::Paint && m_listenOnly) {
        // No thumbnail: a line of text and the button under it, as YouTube
        // says what it hides (Batin, 2026-11-20).
        QPainter p(m_screen);
        p.setRenderHint(QPainter::Antialiasing);
        // Round as the picture is (Batin, 2026-11-20: it was square).
        p.fillRect(m_screen->rect(), theme::panel());
        QPainterPath card;
        card.addRoundedRect(QRectF(m_screen->rect()), m_corner, m_corner);
        p.fillPath(card, theme::panelRaised());
        QFont f = m_screen->font();
        f.setPointSizeF(13);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(theme::text());
        const int mid = m_screen->height() / 2;
        p.drawText(QRect(0, mid - 52, m_screen->width(), 30), Qt::AlignCenter, QStringLiteral("Listening to audio only"));
        f.setPointSizeF(10);
        f.setWeight(QFont::Normal);
        p.setFont(f);
        p.setPen(theme::muted());
        p.drawText(QRect(0, mid - 22, m_screen->width(), 22), Qt::AlignCenter,
                   QStringLiteral("The picture is not downloaded. The next videos play as sound too."));
        m_backToVideo->ensurePolished();
        const QSize b = m_backToVideo->sizeHint().expandedTo(QSize(0, 34));
        m_backToVideo->setGeometry((m_screen->width() - b.width()) / 2, mid + 14, b.width(), b.height());
        return true;
    }
    if (watched == m_screen && event->type() == QEvent::Paint && !m_still.isNull()) {
        // The thumbnail filling the picture's place, cut to its shape.
        QPainter p(m_screen);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QSizeF box = m_screen->size();
        QSizeF from = m_still.size();
        const qreal scale = qMax(box.width() / from.width(), box.height() / from.height());
        const QSizeF cut(box.width() / scale, box.height() / scale);
        p.drawPixmap(QRectF(QPointF(0, 0), box), m_still,
                     QRectF(QPointF((from.width() - cut.width()) / 2, (from.height() - cut.height()) / 2), cut));
        return true;
    }
    if ((watched == m_screen || watched == m_player) &&
        (event->type() == QEvent::Move || event->type() == QEvent::Resize) && onScreenMoved)
        onScreenMoved();
    // A click anywhere on the closed description opens it, as on YouTube;
    // a link in it is followed instead.
    if (!m_expanded && event->type() == QEvent::MouseButtonRelease &&
        (watched == m_card || watched == m_description->viewport())) {
        const auto *e = static_cast<QMouseEvent *>(event);
        if (e->button() == Qt::LeftButton &&
            (watched == m_card || m_description->anchorAt(e->position().toPoint()).isEmpty())) {
            setExpanded(true);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void VideoPage::placeScreen()
{
    // In full screen the picture takes it all (mpv draws its black around
    // it); elsewhere the screen is cut to the video's shape and centred.
    const QRect area = m_player->rect();
    QRect r = area;
    if (!m_full) {
        // At least 16:9: a square or upright video gets black bands at its
        // sides (mpv keeps its shape inside) rather than a narrower player,
        // whose controls ran into each other (Batin, 2026-11-20).
        const double frame = qMax(m_aspect, 16.0 / 9.0);
        const int w = qMin(area.width(), int(area.height() * frame));
        const int h = qMin(area.height(), int(w / frame));
        r = QRect(area.x() + (area.width() - w) / 2, area.y() + (area.height() - h) / 2, w, h);
    }
    m_screen->setGeometry(r);
    m_away->setGeometry(area);
}

void VideoPage::fitPlayer()
{
    // The scroll bar's width is always left aside, or its coming and going
    // would change the player's size and so whether it is needed.
    const QMargins m = m_grid->contentsMargins();
    const int viewWidth = m_page->width() - (m_full ? 0 : 12);
    const int viewHeight = m_page->height();
    if (m_full) {
        m_player->setFixedHeight(qMax(180, viewHeight));
        return;
    }
    // 16:9 for the width there is, short enough that the title and the
    // start of the description show under it; the rest scrolls into view.
    // The comments (1.8.0) are in the same column but not what has to show
    // under the picture: counted in, a long list of them shrank the player
    // to its 180 px floor (Batin, 2026-12-07).
    if (!m_expanded) {
        m_under = m_info->sizeHint().height();
        if (m_comments && m_comments->isVisibleTo(m_info))
            m_under -= m_comments->sizeHint().height() + qMax(0, m_info->layout()->spacing());
    }
    const int width = viewWidth - m.left() - m.right() - (m_cinema || m_stacked ? 0 : kSideWidth + 20);
    const int under = m_cinema ? 120 : m_under;
    m_player->setFixedHeight(qMax(180, qMin(width * 9 / 16, viewHeight - under - m.top() - m.bottom())));
    m_chat->setRoom(m_cinema || m_stacked ? 0 : m_player->height());
    fitList();
}

void VideoPage::checkComments()
{
    // Where the comments are against the bottom of what the page shows.
    if (!m_comments || !m_comments->isVisible())
        return;
    const int view = m_page->viewport()->height();
    const int top = m_comments->mapTo(m_page->viewport(), QPoint(0, 0)).y();
    m_comments->seen(top - view, top + m_comments->height() - view);
}
