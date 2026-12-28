#include "lang.h"
#include "fadingmenu.h"
#include "mainwindow.h"

#include "authorcard.h"
#include "autoscroll.h"
#include "audiodevices.h"
#include <thread>
#include <QDirIterator>
#include <QTemporaryDir>
#include "backup.h"
#include "lyriccard.h"
#include <QHostInfo>
#include "wrapped.h"

#include "equalizer.h"
#include "island.h"
#include "commentsview.h"
#include "livechat.h"
#include "listheader.h"
#include "tour.h"
#include "searchpopup.h"
#include "notifications.h"
#include "episodes.h"

#include "covercrop.h"
#include "settings.h"
#include "spotifyimport.h"
#include "songinfo.h"
#include "traymenu.h"
#include "updates.h"
#include "videopage.h"
#include "icons.h"
#include "nowplaying.h"
#include "queuepanel.h"
#include "mediacontrols.h"
#include <QStackedLayout>
#include "ghostdialog.h"
#include "taste.h"
#include "theme.h"
#include "tiles.h"
#include "volumescale.h"

#include <utility>
#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QCollator>
#include <QContextMenuEvent>
#include <QColorDialog>
#include <QCoreApplication>
#include <QCursor>
#include <QDropEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QCryptographicHash>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QShortcut>
#include <QHBoxLayout>
#include <QStandardPaths>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWindow>
#include <QInputDialog>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <cmath>
#include <memory>
#include <QPainterPath>
#include <QProxyStyle>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QClipboard>
#include <QMimeData>
#include <QJsonArray>
#include <QStyleHints>
#include <QEasingCurve>
#include <QWidgetAction>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QPointer>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QScreen>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QSettings>
#include <QSplitter>
#include <QSystemTrayIcon>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>
#include <numeric>
#include <random>

#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <dwmapi.h>
#include <shobjidl.h>

namespace {
// SponsorBlock's names, as a sentence says them.
QString sponsorName(const QString &category)
{
    static const QHash<QString, QString> names{
        {"sponsor", "sponsor"}, {"selfpromo", "self-promotion"}, {"interaction", T("reminder to subscribe")},
        {"intro", "intro"}, {"outro", "outro"}, {"preview", "preview"}, {"music_offtopic", T("non-music part")},
    };
    return names.value(category, category);
}
} // namespace

namespace {

constexpr int kTile = 168;          // cover size on the Home shelves
constexpr int kShelfCount = 8;      // tiles on each Home shelf
constexpr int kMinutesPerSong = 3;  // for the "hours of music" estimate
constexpr int kTopBar = 50;         // height of the draggable strip: 8 px under the search box
constexpr int kCompactWidth = 84;   // the library panel, covers only
// These at the zoom: at 100% they held the zoomed title and cover, and at
// 160% the header's text ran up over its top and the covers out of the panel.
int headerTall() { return listheader::tall(); }
int headerShort() { return listheader::folded(); }
int compactWidth() { return qRound(kCompactWidth * theme::zoom()); }
constexpr int kCompactBelow = 150;  // narrower than this, the panel goes compact

// Segoe Fluent Icons (Windows 11) / MDL2 Assets (10): same code points.
const QChar kIconHome(0xE80F), kIconMin(0xE921), kIconMax(0xE922), kIconRestore(0xE923),
    kIconClose(0xE8BB), kIconCollapse(0xE76B), kIconExpand(0xE76C), kIconAdd(0xE710),
    kIconDense(0xE8FD), kIconCovers(0xE8B9);

// "3:16", and "1:31:18" from an hour on, as YouTube writes it.
QString lengthText(int seconds)
{
    const QString tail = QStringLiteral("%1").arg(seconds % 60, 2, 10, QChar('0'));
    return seconds >= 3600 ? QStringLiteral("%1:%2:%3").arg(seconds / 3600).arg(seconds / 60 % 60, 2, 10, QChar('0')).arg(tail)
                           : QStringLiteral("%1:%2").arg(seconds / 60).arg(tail);
}

QString subtitleFor(const Playlist &p)
{
    return QStringLiteral("%1 · %2 %3").arg(p.audio ? T("Songs") : T("Videos")).arg(p.count)
                                       .arg(T(p.audio ? (p.count == 1 ? "song" : "songs")
                                                      : (p.count == 1 ? "video" : "videos")));
}

QPushButton *glyphButton(QChar glyph, const QString &tip, const char *name = "glyph")
{
    auto *b = new QPushButton(QString(glyph));
    b->setObjectName(name);
    b->setToolTip(tip);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QWidget *statCard(QLabel *&value, const QString &label)
{
    auto *card = new QWidget;
    card->setObjectName("statCard");
    card->setAttribute(Qt::WA_StyledBackground);
    value = new QLabel("0");
    value->setObjectName("statValue");
    auto *caption = new QLabel(label);
    caption->setObjectName("statLabel");
    // Onto a second line in a narrow page, rather than holding the page
    // wider than its view and the last card cut off at the right.
    caption->setWordWrap(true);
    auto *box = new QVBoxLayout(card);
    box->setContentsMargins(18, 14, 18, 14);
    box->setSpacing(2);
    box->addWidget(value);
    box->addWidget(caption);
    return card;
}

QLabel *sectionTitle(const QString &text)
{
    auto *label = new QLabel(text);
    label->setObjectName("sectionTitle");
    return label;
}

QString greetingFor(const QTime &now)
{
    if (now.hour() < 5)  return T("Good night");
    if (now.hour() < 12) return T("Good morning");
    if (now.hour() < 18) return T("Good afternoon");
    return T("Good evening");
}

// "#EXTINF:-1, Artist - Track": the bot's titles are artist first.
std::pair<QString, QString> splitTitle(const QString &title)
{
    const int dash = title.indexOf(QStringLiteral(" - "));
    if (dash < 0)
        return {title, QString()};
    return {title.mid(dash + 3).trimmed(), title.left(dash).trimmed()};
}

} // namespace


// A live stream: "LIVE" this close to the end of its timeline, "Go live"
// to this far from it (2026-11-12).
constexpr double kLiveBehind = 25;
constexpr double kLiveGoTo = 12;

// A followed channel's name, kept apart from the row's text (empty when folded).
constexpr int kChannelNameRole = Qt::UserRole + 41;

// Windows 11's Smart App Control lets only signed (or well known) programs
// run, and mpv and yt-dlp are neither: with it on, nothing plays and Windows
// has no per-file exception (issue #8). 1 = on; 2 = evaluation, which only
// watches; 0 or missing = off.
static bool smartAppControlOn()
{
    const QSettings policy(QStringLiteral("HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Control\\CI\\Policy"),
                           QSettings::Registry64Format);
    return policy.value(QStringLiteral("VerifiedAndReputablePolicyState"), 0).toInt() == 1;
}

// mpv reports a loop as "inf", a count, or false (JSON) when off.
static bool mpvLooping(const QVariant &v)
{
    return v.isValid() && v.toString() != QLatin1String("no") && v.toString() != QLatin1String("false");
}

// Recommended under a list (Kaptan, 2026-11-12): a sheet rising from the
// page's bottom, on the page itself with no gap, a step lighter than it, its
// top corners round and a small grip on its top edge. Its bottom corners are
// the page's own.
class RecSheet : public QWidget {
public:
    explicit RecSheet(QWidget *parent = nullptr) : QWidget(parent) { setMouseTracking(true); }

    // Set by the window: the shut height (the grip and the header row), and
    // what a drag of the top edge does.
    std::function<int()> shutHeight;
    std::function<void(int height)> onDrag;      // follows the pointer
    std::function<void(int height)> onDragEnd;   // let go after a drag
    std::function<void()> onClick;               // a plain click: open or shut

    static int grip() { return 16; }   // the band at the top that holds the grip

protected:
    void paintEvent(QPaintEvent *) override
    {
        // Only the rounded sheet: outside its corners the page card (and
        // past the card's own rounded corners the window, with Light's
        // shadow) shows through. Painting the ground there by guess left a
        // square of another colour at the bottom corners in the dark themes
        // and a plain rectangle over the shadow in Light (Batin, 2026-12-05).
        QPainter p(this);
        constexpr qreal r = 12;
        const QRectF box(rect());
        p.setRenderHint(QPainter::Antialiasing);
        // Round at all four corners, a card of its own (Batin, 2026-12-05:
        // square at the top was not what he meant).
        QPainterPath sheet;
        sheet.addRoundedRect(box, r, r);
        const QColor fill = theme::panelRaised();
        p.fillPath(sheet, fill);
        // The grip in one solid colour between the sheet's and the muted
        // text's, so its rounded ends leave no trace of another colour.
        const QColor m = theme::muted();
        const QColor grip(int(fill.red() + (m.red() - fill.red()) * 0.55), int(fill.green() + (m.green() - fill.green()) * 0.55),
                          int(fill.blue() + (m.blue() - fill.blue()) * 0.55));
        const qreal w = qRound(36 * theme::zoom()), h = 4;
        QPainterPath bar;
        bar.addRoundedRect(QRectF(qRound((width() - w) / 2), 6, w, h), h / 2, h / 2);
        p.fillPath(bar, grip);
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || event->position().y() > (shutHeight ? shutHeight() : grip())) {
            QWidget::mousePressEvent(event);
            return;
        }
        m_pressY = event->globalPosition().y();
        m_pressHeight = height();
        m_pressed = true;
        m_dragging = false;
        event->accept();
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_pressed) {
            // Over the grip, the pointer says the sheet can be pulled.
            if (event->position().y() < grip())
                setCursor(Qt::SizeVerCursor);
            else
                unsetCursor();
            return;
        }
        const int moved = qRound(m_pressY - event->globalPosition().y());
        if (!m_dragging && qAbs(moved) < 4)
            return;
        m_dragging = true;
        setCursor(Qt::SizeVerCursor);
        if (onDrag)
            onDrag(m_pressHeight + moved);
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!m_pressed || event->button() != Qt::LeftButton)
            return;
        m_pressed = false;
        if (m_dragging) {
            m_dragging = false;
            if (onDragEnd)
                onDragEnd(m_pressHeight + qRound(m_pressY - event->globalPosition().y()));
        } else if (onClick) {
            onClick();
        }
    }
    void leaveEvent(QEvent *) override
    {
        if (!m_pressed)
            unsetCursor();
    }
    // The pointer set over the grip was the sheet's, so the list inside
    // inherited it: from the grip into the rows the resize arrows stayed
    // (Batin, 2026-12-05). Going into a child gives the plain one back.
    void childEvent(QChildEvent *event) override
    {
        if (event->added() && event->child()->isWidgetType())
            event->child()->installEventFilter(this);
        QWidget::childEvent(event);
    }
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Enter && !m_pressed)
            unsetCursor();
        return QWidget::eventFilter(watched, event);
    }

private:
    bool m_pressed = false;
    bool m_dragging = false;
    qreal m_pressY = 0;
    int m_pressHeight = 0;
};

// Wheel scrolling that glides instead of jumping three rows a notch: each
// notch moves the target 110 px and the view eases to it, as Spotify's does.
class SmoothScroll : public QObject {
public:
    explicit SmoothScroll(QAbstractScrollArea *area) : QObject(area), m_bar(area->verticalScrollBar())
    {
        area->viewport()->installEventFilter(this);
        // Stepped once a frame of the screen, not on Qt's animation clock,
        // which ticks at 60 a second whatever the screen shows: on a 144 or
        // 280 Hz screen the glide moved in visible steps.
        m_tick.setTimerType(Qt::PreciseTimer);
        connect(&m_tick, &QTimer::timeout, this, &SmoothScroll::step);
        // Dragged by its handle: the handle follows the mouse at once, the
        // page at most once a frame of the screen. Moved with every report of a gaming
        // mouse (1000 a second, some 8000), each one laid out and painted
        // the page again and it fell behind the mouse.
        m_bar->setTracking(false);
        m_frame.setSingleShot(true);
        m_frame.setInterval(16);
        connect(m_bar, &QScrollBar::sliderMoved, this, [this](int to) {
            m_dragTo = to;
            if (!m_frame.isActive())
                m_frame.start();
        });
        connect(m_bar, &QScrollBar::sliderPressed, this, [this] {
            m_tick.stop();   // the handle wins over a glide still running
            m_frame.setInterval(frameMs());
        });
        connect(&m_frame, &QTimer::timeout, this, [this] { m_bar->setValue(m_dragTo); });
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() != QEvent::Wheel)
            return false;
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (wheel->modifiers() != Qt::NoModifier || wheel->angleDelta().y() == 0)
            return false;
        const int from = m_tick.isActive() ? m_target : m_bar->value();
        m_target = qBound(m_bar->minimum(), from - wheel->angleDelta().y() * 110 / 120, m_bar->maximum());
        m_start = m_bar->value();
        m_clock.start();
        m_tick.setInterval(frameMs());
        m_tick.start();
        step();
        return true;
    }

private:
    static constexpr qreal kGlideMs = 220;

    // A frame of the screen the page is on: 60 Hz, 144, 280...
    int frameMs() const
    {
        const QScreen *screen = m_bar->screen();
        const qreal hz = screen && screen->refreshRate() > 1 ? screen->refreshRate() : 60;
        return qMax(2, int(1000 / hz));
    }
    void step()
    {
        const qreal t = qMin(1.0, m_clock.elapsed() / kGlideMs);
        m_bar->setValue(qRound(m_start + (m_target - m_start) * m_ease.valueForProgress(t)));
        if (t >= 1.0)
            m_tick.stop();
    }

    QScrollBar *m_bar;
    QTimer m_tick;
    QElapsedTimer m_clock;
    QEasingCurve m_ease{QEasingCurve::OutCubic};
    int m_start = 0;
    int m_target = 0;
    QTimer m_frame;
    int m_dragTo = 0;
};

// The library panel, where lists are dragged into folders, out of them and
// into a new place. Qt's own move would only shuffle rows on screen; the drop
// is handed over instead, and the panel is filled again from the files.
class LibraryList : public QListWidget {
public:
    std::function<void(const QStringList &moving, const QString &target, int position)> onDrop;

protected:
    void dropEvent(QDropEvent *event) override
    {
        if (event->source() != this) {
            event->ignore();
            return;
        }
        QStringList moving;
        for (QListWidgetItem *item : selectedItems())
            moving << item->data(tiles::kKeyRole).toString();
        const QListWidgetItem *target = itemAt(event->position().toPoint());
        const QString targetKey = target ? target->data(tiles::kKeyRole).toString() : QString();
        const int position = int(dropIndicatorPosition());
        event->setDropAction(Qt::IgnoreAction);
        event->accept();
        // After the drag has finished with the rows it is holding.
        QTimer::singleShot(0, this, [this, moving, targetKey, position] {
            if (onDrop)
                onDrop(moving, targetKey, position);
        });
    }
};

MainWindow::MainWindow()
{
    setWindowTitle(QStringLiteral("Ghost Engine"));
    setMinimumSize(760, 520);
    resize(1240, 800);

    // No Windows frame: our own strip at the top moves the window, the edges
    // resize it, and Windows still snaps and animates it (see nativeEvent).
    setWindowFlags(Qt::FramelessWindowHint);
    HWND hwnd = reinterpret_cast<HWND>(winId());
    const int roundCorners = 2;    // DWMWA_WINDOW_CORNER_PREFERENCE: round
    DwmSetWindowAttribute(hwnd, 33, &roundCorners, sizeof(roundCorners));
    const int dark = 1;            // DWMWA_USE_IMMERSIVE_DARK_MODE
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    SetWindowLongW(hwnd, GWL_STYLE,
                   GetWindowLongW(hwnd, GWL_STYLE) | WS_THICKFRAME | WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);

    m_pages = new QStackedWidget;
    m_pages->addWidget(buildHome());
    m_listPage = buildPlaylistPage();
    m_pages->addWidget(m_listPage);
    m_settings = new SettingsPage;
    m_pages->addWidget(m_settings);
    m_lyricsView = new LyricsView;
    m_pages->addWidget(m_lyricsView);
    m_videoPage = new VideoPage;
    // Comments (1.8.0) are asked for with the client that reads channels.
    m_videoPage->comments()->fetchFirst = [this](const QString &id, CommentsView::Done done) {
        m_ytClient.comments(id, done);
    };
    m_videoPage->chat()->fetchStart = [this](const QString &id, std::function<void(QString)> done) { m_ytClient.chatStart(id, done); };
    m_videoPage->chat()->fetchMore = [this](const QString &token, std::function<void(ytmusic::ChatPage)> done) { m_ytClient.chat(token, done); };
    m_videoPage->comments()->fetchMore = [this](const QString &token, CommentsView::Done done) {
        m_ytClient.commentsPage(token, done);
    };
    m_pages->addWidget(m_videoPage);
    m_profilePage = new ProfilePage;
    m_profilePage->onMoreHistory = [this] {
        m_historyShown += 50;
        refreshProfile();
    };
    // A row's X: the rows are the history's first ones, in its order.
    m_profilePage->onForget = [this](int i) {
        const QList<ListeningStats::Entry> history = m_stats.history();
        if (i >= 0 && i < history.size())
            forgetPlay(history[i].id, history[i].title, history[i].artist);
    };
    m_topLists = makeShelf();
    // The covers on Home and on the profile have the library's menu, as the same lists do there.
    for (QListWidget *shelf : {m_recentAdded, m_recentPlayed, m_topLists}) {
        shelf->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(shelf, &QListWidget::customContextMenuRequested, this, [this, shelf](const QPoint &pos) {
            if (QListWidgetItem *item = shelf->itemAt(pos))
                showPlaylistMenu(item->data(tiles::kIndexRole).toInt(), shelf->viewport()->mapToGlobal(pos));
        });
    }
    m_profilePage->setListsShelf(m_topLists);
    m_profilePage->onOpenPlaying = [this] { if (m_mpv.connected()) openPlayingList(); };
    // The banner behind the profile card (Batin, 2026-12-05), picked here:
    // Discord does not give apps the user's own.
    m_profilePage->setBanner(QPixmap(dataFile(QStringLiteral("profile-banner.jpg"))));
    m_profilePage->onBannerMenu = [this](const QPoint &global) {
        FadingMenu menu(this);
        menu.addAction(T("Change banner..."), this, [this] {
            const QString file = QFileDialog::getOpenFileName(this, T("Choose a banner"),
                QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                T("Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
            if (file.isEmpty())
                return;
            QImage image(file);
            if (image.isNull()) {
                toast(T("That picture couldn't be read."));
                return;
            }
            // Placed as the playlists' covers are (Batin, 2026-12-05): moved
            // and zoomed in a frame of the banner's own shape.
            CoverCropDialog crop(image, this, m_profilePage->bannerAspect(), false, T("Choose a banner"));
            if (crop.exec() != QDialog::Accepted)
                return;
            image = crop.cropped();
            if (image.width() > 1920)
                image = image.scaledToWidth(1920, Qt::SmoothTransformation);
            if (!image.save(dataFile(QStringLiteral("profile-banner.jpg")), "JPG", 90)) {
                toast(T("The banner couldn't be saved."));
                return;
            }
            m_profilePage->setBanner(QPixmap::fromImage(image));
        });
        if (QFileInfo::exists(dataFile(QStringLiteral("profile-banner.jpg"))))
            menu.addAction(T("Remove banner"), this, [this] {
                QFile::remove(dataFile(QStringLiteral("profile-banner.jpg")));
                m_profilePage->setBanner(QPixmap());
            });
        // The picture: Discord's unless one is chosen here (Batin, 2026-12-05).
        menu.addSeparator();
        menu.addAction(T("Change picture..."), this, [this] {
            const QString file = QFileDialog::getOpenFileName(this, T("Choose a picture"),
                QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                T("Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
            if (file.isEmpty())
                return;
            const QImage image(file);
            if (image.isNull()) {
                toast(T("That picture couldn't be read."));
                return;
            }
            CoverCropDialog crop(image, this, 1, true, T("Choose a picture"));
            if (crop.exec() != QDialog::Accepted)
                return;
            QImage picked = crop.cropped();
            const int side = qMin(picked.width(), 512);
            picked = picked.scaled(side, side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            if (!picked.save(dataFile(QStringLiteral("profile-picture.png")), "PNG")) {
                toast(T("The picture couldn't be saved."));
                return;
            }
            refreshProfileUser();
        });
        if (!customAvatar().isNull())
            menu.addAction(T("Use Discord picture"), this, [this] {
                QFile::remove(dataFile(QStringLiteral("profile-picture.png")));
                refreshProfileUser();
            });
        menu.exec(global);
    };
    m_profilePage->onPlayFeatured = [this] {
        QSettings settings;
        ytmusic::Item it;
        it.kind = ytmusic::Kind::Song;
        it.id = youtube::videoId(settings.value("profile/songTarget").toString());
        it.title = settings.value("profile/songTitle").toString();
        it.artist = settings.value("profile/songArtist").toString();
        if (!it.id.isEmpty())
            m_searchPage->playRadio(it);
    };
    m_profilePage->onFeaturedMenu = [this](const QPoint &global) {
        FadingMenu menu(this);
        if (!QSettings().value("profile/songLines").toString().isEmpty())
            menu.addAction(T("Remove the lines"), this, [this] {
                QSettings settings;
                setProfileSong(settings.value("profile/songTarget").toString(), settings.value("profile/songTitle").toString(),
                               settings.value("profile/songArtist").toString(), QString());
            });
        menu.addAction(T("Remove from my profile"), this, [this] { setProfileSong(QString(), QString(), QString(), QString()); });
        menu.exec(global);
    };
    m_profilePage->onWrapped = [this] {
        if (m_wrapped.open(m_stats))
            QDesktopServices::openUrl(m_wrapped.pageFor(m_stats));
    };
    connect(&m_wrapped, &Wrapped::changed, this, [this] {
        m_profilePage->setWrapped(m_wrapped.open(m_stats) ? m_wrapped.year() : 0);
    });
    QTimer::singleShot(20000, this, [this] { m_wrapped.check(); });
    m_profilePage->setWrapped(m_wrapped.open(m_stats) ? m_wrapped.year() : 0);
    showProfileSong();
    auto *profileScroll = new QScrollArea;
    profileScroll->setWidget(m_profilePage);
    profileScroll->setWidgetResizable(true);
    profileScroll->setFrameShape(QFrame::NoFrame);
    m_profileScroll = profileScroll;
    m_pages->addWidget(m_profileScroll);
    m_searchPage = new SearchPage(m_covers);
    m_searchPage->setRegion(ytmusic::searchRegion());
    m_ytClient.setRegion(ytmusic::searchRegion());
    m_episodeClient.setRegion(ytmusic::searchRegion());
    m_searchPage->libraryMatches = [this](const QString &query) {
        QVector<SearchPage::LibraryMatch> out;
        for (const Playlist &p : m_library.playlists())
            if (p.audio != m_youtubeLayout && p.name.contains(query, Qt::CaseInsensitive))
                out << SearchPage::LibraryMatch{p.name, p.path};
        return out;
    };
    m_searchPage->onPlay = [this](const QVector<ytmusic::Item> &items, const QString &name, int start, bool shuffle, bool audio) {
        m_startSeconds = !audio && !shuffle && start >= 0 && start < items.size()
            ? (items[start].at > 0 ? items[start].at : keptSecond(items[start].id)) : 0;
        playFound(items, name, start, shuffle, audio);
    };
    m_searchPage->onSave = [this](const QString &name, const QVector<ytmusic::Item> &items) { saveFound(name, items); };
    m_searchPage->onMenu = [this](const QVector<ytmusic::Item> &items, const QPoint &at) { foundMenu(items, at); };
    m_searchPage->onToast = [this](const QString &text) { toast(text); };
    m_searchPage->onLike = [this](const ytmusic::Item &it) { toggleLiked(it.target(), it.lineTitle()); };
    m_searchPage->likedIds = [this] { return likedIds(); };
    // Liked songs as rows (newest first, as the file keeps them), for an
    // artist's page to pick that artist's from.
    m_searchPage->likedSongs = [this] {
        QVector<ytmusic::Item> songs;
        const QString path = likedPath(false);
        if (path.isEmpty())
            return songs;
        for (const PlaylistEntry &e : Playlist::peek(path).readEntries()) {
            const QString id = youtube::videoId(e.target);
            const auto [track, artist] = splitTitle(e.title);
            if (id.isEmpty() || artist.isEmpty())
                continue;
            ytmusic::Item it;
            it.kind = ytmusic::Kind::Song;
            it.id = id;
            it.title = track;
            it.artist = artist;
            songs << it;
        }
        return songs;
    };
    m_searchPage->onLikeMenu = [this](const ytmusic::Item &it, const QPoint &global) {
        likeMenu(it.target(), it.lineTitle(), global);
    };
    // A channel's page is none of the menu's items.
    m_searchPage->isFollowed = [this](const QString &id) { return follows(id); };
    m_searchPage->onFollow = [this](const QString &id, const QString &name, bool follow) { setFollowing(id, name, follow); };
    m_searchPage->onChannelShown = [this](const QString &channelId, const QString &) {
        // A followed channel opened from anywhere (a card, a search) is lit
        // on the left too, as when it is clicked there.
        markYouTubeMenu(-1, -1, channelId);
    };
    // The YouTube home is made from the videos watched here (newest first)
    // and the channels watched most.
    // Newest first, but the newest of each channel before a second of any:
    // the home asks beside a spread of what was watched, not ten videos of
    // the one channel watched last (Batın, 2026-11-12).
    // Liked videos first, newest liked first; disliked ones are no seed
    // (Batin, 2026-11-21: like / dislike, for this app only).
    for (const QString &line : QSettings().value("youtube/watchedParts").toStringList()) {
        const QString id = line.section(QLatin1Char('|'), 0, 0);
        if (!id.isEmpty() && line.contains(QLatin1Char('|')) && !m_watched.contains(id)) {
            m_watchedOrder << id;
            m_watched.insert(id, line.section(QLatin1Char('|'), 1).toDouble());
        }
    }
    m_searchPage->progressFor = [this](const QString &id) { return m_watched.value(id, 0.0); };
    m_searchPage->watchedVideos = [this] {
        QStringList first, rest;
        QSet<QString> channels;
        const QStringList disliked = QSettings().value("youtube/disliked").toStringList();
        // Two of the last twelve liked, others each day: six, always the
        // newest, filled Home with the same game and the same videos (Batin,
        // 2026-12-07).
        const QStringList liked = QSettings().value("youtube/liked").toStringList().mid(0, 12);
        for (int i = 0; i < qMin<int>(2, liked.size()); ++i)
            first << liked[(QDate::currentDate().dayOfYear() * 2 + i) % liked.size()];
        for (const ListeningStats::Entry &e : m_stats.history()) {
            if (!e.video || e.id.isEmpty() || first.contains(e.id) || rest.contains(e.id) || disliked.contains(e.id))
                continue;
            const QString channel = e.artist.trimmed().toLower();
            if (channel.isEmpty() || !channels.contains(channel)) {
                channels.insert(channel);
                first << e.id;
            } else {
                rest << e.id;
            }
        }
        return first + rest;
    };
    m_searchPage->homeVersion = [this] { return m_interests.version(); };
    m_searchPage->goingBack = [this] { return m_navigating; };
    m_searchPage->wantsTopics = [this] { return m_interests.seeds(6).size() < 6 && following().size() < 5; };
    m_searchPage->onHomeShown = [this](const QStringList &ids) {
        if (!m_private && ListeningStats::keepsHistory())
            m_interests.shown(ids);
    };
    m_searchPage->onHomeOpened = [this](const QString &id) { m_interests.opened(id); };
    m_searchPage->homeTaste = [this] {
        // From Interests: two months of videos were lost on the history,
        // whose last 1000 plays are mostly songs (Batin, 2026-12-23).
        interestsPast();
        SearchPage::HomeTaste out;
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const QStringList disliked = QSettings().value("youtube/disliked").toStringList();
        QList<Interests::Video> latest = m_interests.videos().values();
        std::sort(latest.begin(), latest.end(), [](const Interests::Video &a, const Interests::Video &b) { return a.at > b.at; });
        for (const Interests::Video &v : std::as_const(latest)) {
            const double part = m_watched.value(v.id, v.length > 0 ? qMin(1.0, v.minutes * 60 / v.length) : -1);
            if (v.minutes < 2 && part < 0.5)
                continue;
            out.titles.insert(plainTitle(v.title));
            const Episode episode = episodeIn(v.title);
            if (episode.number > 0 && (part < 0 || part > 0.5))
                out.seriesAt[episode.series] = qMax(out.seriesAt.value(episode.series), episode.number);
            // Left in the middle in the last ten days: on from there.
            if (out.goOn.size() < 2 && part > 0.05 && part < 0.9 && v.minutes >= 3 && now - v.at < 10 * 86400 && v.length > 0 &&
                !disliked.contains(v.id) && m_watched.contains(v.id) &&
                m_interests.timesShown(v.id) < 3) {   // passed over three times: History has it
                ytmusic::Item it;
                it.kind = ytmusic::Kind::Video;
                it.id = v.id;
                it.title = v.title;
                it.artist = v.channel;
                it.channelId = v.channelId;
                it.duration = lengthText(v.length);
                out.goOn << it;
            }
        }
        out.seeds = m_interests.seeds(24);
        out.score = [this](const ytmusic::Item &it) { return m_interests.score(it); };
        out.timesShown = [this](const QString &id) { return m_interests.timesShown(id); };
        const QStringList liked = QSettings().value("youtube/liked").toStringList();
        for (const QString &id : liked.mid(0, 6))
            if (!out.seeds.contains(id))
                out.seeds << id;
        out.early = m_interests.seeds(6).size() < 6;
        // Drawn anew within each eight, the most telling still first: always
        // the same three led, and beside a video YouTube offers the same.
        if (!out.early)
            for (int i = 0; i < out.seeds.size(); i += 8)
                std::shuffle(out.seeds.begin() + i, out.seeds.begin() + qMin<int>(i + 8, out.seeds.size()),
                             *QRandomGenerator::global());
        out.topics = Interests::picked();
        if (out.early) {
            // Those picked twice as often as the usual ones.
            QStringList usual{T("Gaming"), T("Series"), T("Comedy"), T("Music"), T("Technology"), T("Football"), T("Movies"), T("Documentaries")};
            if (!out.topics.isEmpty())
                usual = usual.mid(0, 0);
            out.topics += usual;
        }
        // The channels followed: those watched most, one of the rest after
        // each, drawn anew every time, so all of them get to show.
        QStringList often, seldom;
        auto all = following();
        std::shuffle(all.begin(), all.end(), *QRandomGenerator::global());
        std::stable_sort(all.begin(), all.end(), [this](const auto &a, const auto &b) {
            return m_interests.channel(a.second) > m_interests.channel(b.second);
        });
        for (const auto &[id, name] : std::as_const(all))
            (m_interests.channel(name) > 0.1 ? often : seldom) << id;
        // Among those watched most, too: the same one's newest video led
        // every page (Batin, 2026-12-25).
        for (int i = 0; i < often.size(); i += 8)
            std::shuffle(often.begin() + i, often.begin() + qMin<int>(i + 8, often.size()), *QRandomGenerator::global());
        while (!often.isEmpty() || !seldom.isEmpty()) {
            if (!often.isEmpty())
                out.follow << often.takeFirst();
            if (!seldom.isEmpty())
                out.follow << seldom.takeFirst();
        }
        return out;
    };
    m_searchPage->watchedChannels = [this] {
        interestsPast();
        return m_interests.topChannels(60);
    };
    m_searchPage->onOpenLibrary = [this](const QString &path) {
        const auto &all = m_library.playlists();
        for (int i = 0; i < all.size(); ++i)
            if (all[i].path.compare(path, Qt::CaseInsensitive) == 0)
                openPlaylist(i);
    };
    m_searchPage->onQueryShown = [this](const QString &query) {
        // The box says what the results are for, without searching again.
        const QSignalBlocker quiet(m_search);
        m_searchTimer.stop();
        m_search->setText(query);
        if (!query.isEmpty())
            markYouTubeMenu(kYtSearch);   // results again: Search is lit
    };
    m_pages->addWidget(m_searchPage);
    {
        auto *page = new ShortcutsPage;
        page->onToast = [this](const QString &text) { toast(text); };
        auto *scroll = new QScrollArea;
        scroll->setWidget(page);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        m_shortcutsScroll = scroll;
        m_pages->addWidget(scroll);
    }
    {
        // The YouTube side's Playlists (Batin, 2026-11-21): every video list
        // as a tile, its count on the cover, "..." for its menu.
        auto *page = new QWidget;
        page->setObjectName("panel");
        page->setAttribute(Qt::WA_StyledBackground);   // the page's card, as the other pages have
        auto *box = new QVBoxLayout(page);
        box->setContentsMargins(24, 20, 16, 8);
        box->setSpacing(12);
        auto *title = new QLabel(T("Playlists"));
        title->setObjectName("videoTitle");
        box->addWidget(title);
        m_ytPlaylistsGrid = makeShelf();
        m_ytPlaylistsGrid->setWrapping(true);
        m_ytPlaylistsGrid->setResizeMode(QListView::Adjust);
        m_ytPlaylistsGrid->setMinimumHeight(0);
        m_ytPlaylistsGrid->setMaximumHeight(QWIDGETSIZE_MAX);
        m_ytPlaylistsGrid->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_ytPlaylistsGrid->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_ytPlaylistsGrid->setContextMenuPolicy(Qt::CustomContextMenu);
        m_ytPlaylistsGrid->viewport()->installEventFilter(this);
        connect(m_ytPlaylistsGrid, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
            if (QListWidgetItem *item = m_ytPlaylistsGrid->itemAt(pos))
                playlistTileMenu(item->data(tiles::kIndexRole).toInt(), m_ytPlaylistsGrid->viewport()->mapToGlobal(pos));
        });
        box->addWidget(m_ytPlaylistsGrid, 1);
        m_ytPlaylistsPage = page;
        m_pages->addWidget(page);
    }
    m_videoPage->coverFor = [this](const QString &target) {
        return m_covers.get(idForTarget(target), ThumbnailCache::Size::Card);
    };
    m_videoPage->channelFor = [this](const QString &target) { return videoByline(idForTarget(target)); };
    m_videoPage->lengthFor = [this](const QString &target) {
        const QString id = idForTarget(target);
        if (m_onAir.contains(id))
            return T("LIVE");   // its hour of timeline is no length
        const int seconds = m_resolver.durationFor(id);
        if (seconds <= 0) {
            m_resolver.requestDuration(id);
            return QString();
        }
        return seconds >= 3600 ? QStringLiteral("%1:%2:%3").arg(seconds / 3600).arg(seconds / 60 % 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'))
                               : QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
    };
    m_videoPage->onPick = [this](const QString &target) {
        if (m_preview) {
            playPreview(target);   // a tab's page: from its list
            return;
        }
        // The entry's place in mpv's list, which a shuffle may have moved.
        const QVariantList list = m_mpv.property("playlist").toList();
        for (int i = 0; i < list.size(); ++i)
            if (list[i].toMap().value("filename").toString() == target) {
                playVideoEntry(i);
                m_mpv.setProperty("pause", false);
                return;
            }
    };
    AutoScroll::taken = [this](QWidget *on, QMouseEvent *mouse) { return tabClick(on, mouse); };
    m_videoPage->onListMenu = [this](const QString &target, const QString &title, const QPoint &at) {
        const QString id = idForTarget(target);
        FadingMenu menu(this);
        bool inList = false;
        for (const QVariant &e : m_mpv.property("playlist").toList())
            inList = inList || e.toMap().value("filename").toString() == target;
        menu.addAction(T("Play"), this, [this, target, title, inList] {
            if (inList)
                m_videoPage->onPick(target);
            else
                m_videoPage->onPickRelated(target, title);
        });
        // Kept with the list it is in, so its tab goes on from there.
        menu.addAction(T("Open in new tab"), this, [this, target, title] { openRowInTab(target, title); });
        if (!id.isEmpty())
            menu.addAction(T("Copy video link"), this, [this, id] { copyLink(id, false); });
        menu.exec(at);
    };
    m_videoPage->onPopOut = [this] {
        m_videoPoppedOut = true;
        m_videoPage->setPoppedOut(true);
        setVideoFullScreen(false);
        schedulePlace();
        restartPlayer(QueuedPlay{playingListPath(), false, m_mpv.property("playlist-pos").toInt(), {}},
                      m_mpv.property("time-pos").toDouble());
    };
    m_videoPage->onBringBack = [this] {
        m_videoPoppedOut = false;
        m_videoPage->setPoppedOut(false);
        restartPlayer(QueuedPlay{playingListPath(), false, m_mpv.property("playlist-pos").toInt(), {}},
                      m_mpv.property("time-pos").toDouble());
    };
    m_videoPage->onFullScreen = [this] {
        // Asked for from the picture in the now playing view: by way of the
        // video page, and back where it was afterwards.
        if (!m_videoFull && m_pages->currentWidget() != m_videoPage) {
            m_fullFromPanel = true;
            showVideoPage();
        }
        setVideoFullScreen(!m_videoFull);
    };
    m_videoPage->onTogglePause = [this] { togglePause(); };
    // The timeline's pictures: the playing video's storyboard (not a tab
    // page's: there the controls are the other video's and are hidden).
    m_videoPage->previewAt = [this](double seconds) {
        const QString path = m_mpv.property("path").toString();
        QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
        if (id.isEmpty())
            id = youtube::videoId(path);
        const QPixmap got = !id.isEmpty() && id == m_storyboard.video() ? m_storyboard.frameAt(seconds) : QPixmap();
        return got;
    };
    m_storyboard.onReady = [this] { m_videoPage->refreshSeekPreview(); };
    // A tab's cover: Play starts what waits paused behind it.
    m_videoPage->onCoverPlay = [this] {
        if (m_preview)
            playPreview();
        else
            m_mpv.setProperty("pause", false);
    };
    // Stopped at the end (keep-open), the next or previous one plays,
    // not paused as the end left it.
    m_videoPage->onPrevious = [this] {
        m_playNextUnpaused = m_mpv.property("eof-reached").toBool();
        stepEntry(-1);
    };
    m_videoPage->onNext = [this] {
        m_playNextUnpaused = m_mpv.property("eof-reached").toBool();
        stepEntry(1);
    };
    m_videoPage->onVolume = [this](int v) { m_mpv.setVolume(v); };
    m_videoPage->onToggleMute = [this] { m_mpv.toggleMute(); };
    // At once, not after the next turn of the event loop: the page has
    // already scrolled, and a frame with the picture still at its old place
    // read as a little jump while scrolling.
    m_videoPage->onScreenMoved = [this] { placeWithPage(); };
    // While the page scrolls, mpv's window moves in the same step as the
    // page, or the old picture is seen for a moment over the top bar.
    m_videoPage->onNearEnd = [this] {
        if (m_sideId.isEmpty())
            moreRelated();
        else
            askSide(true);
    };
    m_videoPage->watchedFor = [this](const QString &target) { return m_watched.value(youtube::videoId(target), 0.0); };
    // A suggestion under a playlist: played on its own, the playlist left,
    // as on YouTube.
    m_videoPage->onPickRelated = [this](const QString &target, const QString &title) {
        ytmusic::Item it;
        it.kind = ytmusic::Kind::Video;
        it.id = youtube::videoId(target);
        it.title = title;
        if (!it.id.isEmpty())
            playFound({it}, title, 0, false, false);
    };
    m_videoPage->onScrolled = [this] {
        // The page is painted where it now is first, then mpv's window is
        // moved over it, in the same step: no jump between the two.
        m_videoPage->viewport()->repaint();
        placeSurface();
    };
    m_videoPage->onMinimize = [this] {
        // Back to where the video was opened from, the video in the corner.
        m_miniAsked = true;
        setVideoFullScreen(false);
        QWidget *back = m_beforeVideo && m_beforeVideo != m_videoPage ? m_beforeVideo.data() : nullptr;
        if (back)
            m_pages->setCurrentWidget(back);
        else
            showHome();
    };
    m_videoPage->onRestore = [this] {
        // From a mini player pinned over a minimised app: the app comes back.
        if (isMinimized())
            ShowWindow(reinterpret_cast<HWND>(winId()), SW_RESTORE);
        activateWindow();
        showVideoPage();
    };
    m_videoPage->onMiniMoved = [this](const QPoint &at, bool sized) {
        // Let go near a corner of the page, it takes that corner, as
        // Discord's does (Batin, 2026-12-18), and keeps it as the window
        // moves or changes size; anywhere else, it stays where it was put.
        QWidget *mini = m_videoPage->miniWindow();
        // Pinned, it is over every program and has nothing to do with the
        // page: it took the corners of an app lying behind another window
        // (Batin, 2026-12-24). The corner it had is kept for the unpinning.
        if (m_videoPage->miniPinned()) {
            m_pinnedAt = at;
            return;
        }
        const QRect pages(m_pages->mapToGlobal(QPoint()), m_pages->size());
        const QSize size = mini->size();
        // Sized by an edge, it stays where the edge was let go: it jumped to
        // the corner near it (Batin, 2026-12-19). In its corner still (the
        // far edge pulled), it keeps that corner.
        const int gap = 16, reach = sized ? 3 : qRound(90 * theme::zoom());
        const QPoint corners[4] = {QPoint(pages.left() + gap, pages.top() + gap),
                                   QPoint(pages.right() - size.width() - gap, pages.top() + gap),
                                   QPoint(pages.left() + gap, pages.bottom() - size.height() - gap),
                                   QPoint(pages.right() - size.width() - gap, pages.bottom() - size.height() - gap)};
        int corner = -1;
        for (int i = 0; i < 4; ++i)
            if ((at - corners[i]).manhattanLength() < reach * 2 && qAbs(at.x() - corners[i].x()) < reach &&
                qAbs(at.y() - corners[i].y()) < reach)
                corner = i;
        m_miniCorner = corner;
        QPoint where = at;
        if (corner >= 0) {
            where = corners[corner];
            mini->move(where);
            if (m_videoPage->surface())
                m_videoPage->surface()->place(mini, QRect(QPoint(0, 0), mini->size()));
        }
        m_miniAt = where;
    };
    m_videoPage->onMiniPinned = [this](bool on) {
        if (on) {
            m_pinnedAt = m_videoPage->miniWindow()->pos();
            return;
        }
        // The app's again: back in the corner it had, or, if it was in none,
        // left where it is.
        m_pinnedAt.reset();
        if (m_miniCorner < 0)
            m_miniAt = m_videoPage->miniWindow()->pos();
        m_miniPages = QRect();
        schedulePlace();
    };
    m_videoPage->onMiniResized = [this](const QSize &size) {
        // mpv's window follows the mini player's edges as they are dragged.
        if (m_videoPage->surface() && m_videoPage->miniWindow()->isVisible()) {
            m_videoPage->surface()->place(m_videoPage->miniWindow(), QRect(QPoint(0, 0), size));
            m_miniWidth = size.width();
        }
    };
    // Kept until 1.8.8, when it opened where it was last left.
    for (const char *old : {"video/miniAt", "video/miniCorner", "video/miniWidth"})
        QSettings().remove(QLatin1String(old));
    m_videoPage->onCloseMini = [this] {
        m_miniClosed = true;
        m_miniFresh = true;
        m_mpv.setProperty("pause", true);
        schedulePlace();
    };
    m_videoPage->onSeek = [this](double s) { m_mpv.seekTo(s); };
    m_videoPage->onSkip = [this](double s) { m_mpv.skip(s); };
    m_videoPage->onScrub = [this](double s) { m_mpv.command({"seek", s, "absolute+keyframes"}); };
    m_videoPage->onToggleSubtitles = [this] { toggleSubtitles(); };
    m_videoPage->onSubtitle = [this](const QVariant &sid) {
        m_subtitlePicked.start();
        keepSubtitles(sid);
        m_mpv.setProperty("sid", sid);
    };
    m_videoPage->onSpeed = [this](double s) { m_mpv.setProperty("speed", s); };
    // The dub's language for this and the next videos (empty: as YouTube
    // gives it, the original), this one reopened at the same second.
    m_videoPage->onAudioLanguage = [this](const QString &lang) {
        m_audioLang = lang;
        static const QRegularExpression cap(QStringLiteral(R"(height<=(\d+))"));
        const int height = cap.match(m_mpv.property("ytdl-format").toString()).captured(1).toInt();
        m_mpv.setProperty("ytdl-format", videoFormat(height));
        m_mpv.setProperty("start", QString::number(m_mpv.property("time-pos").toDouble(), 'f', 1));
        armStartReset(m_mpv.property("playlist-pos").toInt());
        m_mpv.command({"playlist-play-index", m_mpv.property("playlist-pos").toInt()});
        toast(lang.isEmpty() ? T("Audio: original") : T("Audio: %1 (when a video has it)").arg(
                                   T(QLocale::languageToString(QLocale(lang).language()))));
    };
    m_videoPage->onQuality = [this](int height) {
        // The cap for this and the next videos, this one reopened at the
        // same second (quality.lua does the same when it steps down).
        const QString format = videoFormat(height);
        m_mpv.command({"script-message", "ghost-quality-picked"});   // quality.lua leaves it alone
        m_mpv.setProperty("ytdl-format", format);
        m_mpv.setProperty("start", QString::number(m_mpv.property("time-pos").toDouble(), 'f', 1));
        armStartReset(m_mpv.property("playlist-pos").toInt());
        m_mpv.command({"playlist-play-index", m_mpv.property("playlist-pos").toInt()});
    };
    // Autoplay (Batin, 2026-11-20): off, a video stops at its end with the
    // next one offered; on, the next one plays after a count of 8.
    m_videoPage->setAutoplay(QSettings().value("video/autoplay", false).toBool());
    m_videoPage->onSave = [this](const QPoint &at) {
        const ytmusic::Item it = playingVideoItem();
        if (it.id.isEmpty())
            return;
        FadingMenu menu(this);
        bool kept = false;
        for (const ytmusic::Item &w : watchLater())
            kept = kept || w.id == it.id;
        menu.addAction(kept ? T("Remove from Watch later") : T("Save to Watch later"), this,
                       [this, it, kept] { setWatchLater({it}, !kept); });
        menu.addSeparator();
        fillAddTo(&menu, {PlaylistEntry{it.lineTitle(), it.target(), {}}}, QString(), true);
        menu.exec(at);
    };
    m_videoPage->onRate = [this](int r) {
        if (m_ratedId.isEmpty())
            return;
        QSettings settings;
        QStringList liked = settings.value("youtube/liked").toStringList();
        QStringList disliked = settings.value("youtube/disliked").toStringList();
        liked.removeAll(m_ratedId);
        disliked.removeAll(m_ratedId);
        if (r == 1)
            liked.prepend(m_ratedId);
        else if (r == -1)
            disliked.prepend(m_ratedId);
        settings.setValue("youtube/liked", liked.mid(0, 500));
        settings.setValue("youtube/disliked", disliked.mid(0, 2000));
        // With its name and channel, for the Liked videos page.
        QJsonArray kept;
        if (r == 1) {
            const ytmusic::Item it = playingVideoItem();
            kept.append(QJsonObject{{"id", m_ratedId}, {"title", it.title}, {"channel", it.artist}, {"channelId", it.channelId}});
        }
        for (const QJsonValue &v : QJsonDocument::fromJson(settings.value("youtube/likedVideos").toByteArray()).array())
            if (v.toObject().value("id").toString() != m_ratedId && kept.size() < 500)
                kept.append(v);
        settings.setValue("youtube/likedVideos", QJsonDocument(kept).toJson(QJsonDocument::Compact));
        if (m_ytNav.size() > 4 && m_ytNav[4]->isChecked())
            showLikedVideos();
        m_videoPage->setRating(r);
        toast(r == 1 ? T("Liked: more like this on your home")
                     : r == -1 ? T("Disliked: it won't be on your home") : T("Rating removed"));
    };
    // Cinema or the normal view (Batin, 2026-11-21): the bar's button and T,
    // kept for the next video.
    m_videoPage->setCinema(QSettings().value("video/cinema", false).toBool());
    m_videoPage->onCinema = [this] {
        const bool on = !m_videoPage->cinema();
        QSettings().setValue("video/cinema", on);
        m_videoPage->setCinema(on);
        schedulePlace();   // mpv's window follows the player's new size
    };
    m_videoPage->onAutoplay = [this] {
        const bool on = !QSettings().value("video/autoplay", false).toBool();
        QSettings().setValue("video/autoplay", on);
        m_videoPage->setAutoplay(on);
        if (m_videoPage->upNextShown())
            offerNextVideo();   // the card shown again the new way
    };
    m_videoPage->onUpNextCancel = [this] { offerNextVideo(false); };
    // Darkened by mpv, in the picture itself: a dark window laid over it
    // followed a frame late as the page scrolled, and blinked.
    m_videoPage->onDim = [this](bool on) {
        if (on)
            m_mpv.command({"osd-overlay", 63, "ass-events",
                           "{\\an7\\pos(0,0)\\bord0\\shad0\\1c&H000000&\\1a&H32&\\p1}m 0 0 l 4000 0 4000 720 0 720", 0, 720});
        else
            m_mpv.command({"osd-overlay", 63, "none", ""});
    };
    m_videoPage->onUpNextPlay = [this](int which) {
        const UpNext next = m_upNext.value(which);
        m_videoPage->hideUpNext();
        // At its end mpv paused it (keep-open), and unpaused there it paused
        // again at once, still at the end: the next one is unpaused once it
        // has begun (seen, 2026-11-20).
        m_playNextUnpaused = true;
        // The one the card named: disliked ones between are passed over. By
        // its line, as the list may have changed since the card came up.
        if (next.pos < 0) {
            if (!next.target.isEmpty() && m_videoPage->onPickRelated)
                m_videoPage->onPickRelated(next.target, next.title);
            return;
        }
        const QVariantList entries = m_mpv.property("playlist").toList();
        int pos = next.pos;
        if (entries.value(pos).toMap().value("filename").toString() != next.target)
            for (pos = entries.size() - 1; pos >= 0; --pos)
                if (entries[pos].toMap().value("filename").toString() == next.target)
                    break;
        if (pos >= 0 && pos != m_mpv.property("playlist-pos").toInt() + 1)
            playVideoEntry(pos);
        else
            stepEntry(1);
    };
    m_videoPage->onRepeat = [this] {
        m_mpv.setProperty("loop-file", mpvLooping(m_mpv.property("loop-file")) ? "no" : "inf");
    };
    m_videoPage->onListenOnly = [this](bool on) {
        // ghost.lua opens this and the next videos with no picture and a
        // sound-only format while it is set; this one reopens at the same
        // second, as a quality change does.
        m_videoPage->setListenOnly(on);
        m_mpv.setProperty("user-data/ghost/listen-only", on);
        // Turned on: a new mpv at the same second that never opens a
        // picture. The same one kept what drawing the picture had taken,
        // ~200 MB, where a song's mpv uses ~50 (Batin, 2026-11-20).
        const QString list = playingListPath();
        if (on && m_mpv.connected() && m_mpvEmbedded && !list.isEmpty() && QFileInfo::exists(list)) {
            restartPlayer(QueuedPlay{list, false, m_mpv.property("playlist-pos").toInt(), {}},
                          m_mpv.property("time-pos").toDouble());
            schedulePlace();
            return;
        }
        if (m_mpv.connected()) {
            m_mpv.setProperty("start", QString::number(m_mpv.property("time-pos").toDouble(), 'f', 1));
            armStartReset(m_mpv.property("playlist-pos").toInt());
            m_mpv.command({"playlist-play-index", m_mpv.property("playlist-pos").toInt()});
        }
        schedulePlace();
    };
    // The video page's keys (arrows, F, I) are shortcuts now: see
    // runShortcut and Settings > Keyboard shortcuts.
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(escape, &QShortcut::activated, this, [this] { if (m_videoFull) setVideoFullScreen(false); });
    m_lyricsView->onSeek = [this](double seconds) { m_mpv.seekTo(seconds); };
    // A few lines as a picture to share (Batin, 2026-12-05).
    m_lyricsView->onCopied = [this] {
        tip(QStringLiteral("share"), T("Lyrics copied. They can be a picture too"), T("Share as picture"),
            [this] { m_lyricsView->shareLines(); });
    };
    m_lyricsView->onShareLines = [this](const QString &lines) {
        {   // found by itself: no tip for it
            QSettings settings;
            QStringList shown = settings.value("hints/shown").toStringList();
            if (!shown.contains(QStringLiteral("share")))
                settings.setValue("hints/shown", shown << QStringLiteral("share"));
        }
        const auto [artist, track] = playingSong();
        QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
        if (id.isEmpty())
            id = idForTarget(playingTarget());
        // Over the window, not a window of its own (Batin, 2026-12-05).
        const LyricCardDialog::Who who{m_profile.known() ? m_profile.name() : QString(),
                                       m_profile.known() ? m_profile.handle() : QString(),
                                       customAvatar().isNull() ? m_profile.avatar() : customAvatar()};
        new LyricCardDialog(lines, track.isEmpty() ? m_mpv.property("media-title").toString() : track, artist,
                            m_covers.get(id, ThumbnailCache::Size::Hero), who, this);
    };
    m_lyricsView->onPutOnProfile = [this](const QString &lines) {
        const auto [artist, track] = playingSong();
        const QString target = playingTarget();
        if (track.isEmpty() || target.isEmpty()) {
            toast(T("Play the song to put its lines on your profile."));
            return;
        }
        setProfileSong(target, track, artist, lines);
    };
    connect(&m_lyricsSource, &LyricsSource::ready, this, [this](const QString &key, const Lyrics &lyrics) {
        if (key == m_lyricsKey) {
            m_lyricsView->setLyrics(lyrics, m_mpv.property("media-title").toString());
            m_lyrics = lyrics;
            m_panel->setLyrics(lyrics, false);
            m_panel->setPosition(m_mpv.property("time-pos").toDouble());
        }
    });

    auto *mainPanel = new QWidget;
    mainPanel->setObjectName("panel");
    mainPanel->setAttribute(Qt::WA_StyledBackground);
    m_mainPanel = mainPanel;
    theme::whenChanged(mainPanel, [this] { applyLayoutColors(); });
    auto *mainBox = new QVBoxLayout(mainPanel);
    mainBox->setContentsMargins(0, 0, 0, 0);
    mainBox->setSpacing(0);
    mainBox->addWidget(m_pages, 1);
    // Under a list's page, its Recommended sheet, on the page card itself;
    // a soft shadow falls up from its top edge over the songs.
    mainBox->addWidget(m_recCard);
    m_recShade = new tiles::Shade(mainPanel, false);
    m_recCard->installEventFilter(this);
    connect(m_pages, &QStackedWidget::currentChanged, this, [this] { updateRecCard(); });

    // The now playing view, Spotify's, at the right of the page: a panel of
    // its own, its width the user's.
    m_panel = new NowPlayingPanel;
    m_rightSplit = new QSplitter(Qt::Horizontal);
    m_rightSplit->addWidget(mainPanel);
    // The queue takes its place when asked for (Batin, 2026-12-05: as
    // Spotify's): one pane, two pages, the width shared.
    m_queuePanel = new QueuePanel;
    m_rightPane = new QWidget;
    m_rightStack = new QStackedLayout(m_rightPane);
    m_rightStack->setContentsMargins(0, 0, 0, 0);
    m_rightStack->addWidget(m_panel);
    m_rightStack->addWidget(m_queuePanel);
    m_rightSplit->addWidget(m_rightPane);
    m_rightSplit->setStretchFactor(0, 1);
    m_rightSplit->setStretchFactor(1, 0);
    m_rightSplit->handle(1)->installEventFilter(this);
    m_rightSplit->setHandleWidth(8);
    m_rightSplit->setChildrenCollapsible(false);
    m_rightSplit->setSizes({940, 340});
    m_panelOpen = QSettings().value("panel/open", true).toBool();
    m_queueOpen = QSettings().value("panel/queue", false).toBool();
    m_panel->onClose = [this] {
        m_panelOpen = false;
        QSettings().setValue("panel/open", false);
        updatePanelVisibility();
    };
    m_queuePanel->onClose = m_panel->onClose;
    m_queuePanel->onTab = [this] { refreshQueue(); };
    m_queuePanel->onPlay = [this](int index) {
        // A song further down the list: what was queued before it is not
        // skipped (syncQueue drops queued songs behind the playing one) but
        // moved to play right after it, as Spotify keeps its queue.
        const QVariantList entries = m_mpv.property("playlist").toList();
        const int pos = m_mpv.property("playlist-pos").toInt();
        if (index < 0 || index >= entries.size())
            return;
        QList<qint64> ids;
        for (const QVariant &v : entries)
            ids << v.toMap().value("id").toLongLong();
        const qint64 target = ids[index];
        if (!m_queueIds.contains(target)) {
            for (int i = index - 1; i > pos; --i) {
                if (!m_queueIds.contains(ids[i]))
                    continue;
                // Each goes right after the target, the later ones first, so
                // they keep their order. mpv puts it before the entry named.
                const int from = int(ids.indexOf(ids[i]));
                const int before = int(ids.indexOf(target)) + 1;
                m_mpv.command({"playlist-move", from, before});
                const qint64 moved = ids.takeAt(from);
                ids.insert(before > from ? before - 1 : before, moved);
            }
        }
        m_mpv.command({"playlist-play-index", int(ids.indexOf(target))});
    };
    m_queuePanel->onRemove = [this](const QList<int> &indices) {
        // From the end, so the places hold.
        QList<int> sorted = indices;
        std::sort(sorted.begin(), sorted.end(), std::greater<int>());
        const int pos = m_mpv.property("playlist-pos").toInt();
        for (int i : sorted)
            if (i != pos)
                m_mpv.command({"playlist-remove", i});
        if (sorted.size() > 1)
            toast(T("%1 removed from queue").arg(sorted.size()));
    };
    m_queuePanel->onMove = [this](const QList<int> &indices, int before, bool queued) {
        // Dragged rows go, in the order shown, before the entry `before`
        // named; dropped into Next in queue they are queued, below it not
        // (Miras, 2026-12-06: Spotify's queue reorders by dragging).
        const QVariantList entries = m_mpv.property("playlist").toList();
        const int pos = m_mpv.property("playlist-pos").toInt();
        QList<qint64> ids;
        for (const QVariant &v : entries)
            ids << v.toMap().value("id").toLongLong();
        QList<qint64> moving;
        for (int i : indices)
            if (i >= 0 && i < ids.size() && i != pos)
                moving << ids[i];
        if (moving.isEmpty())
            return;
        // The entry they go before, skipping any being moved; 0: the end.
        qint64 anchor = 0;
        for (int i = qMax(before, pos + 1); i < ids.size() && !anchor; ++i)
            if (!moving.contains(ids[i]))
                anchor = ids[i];
        for (qint64 id : moving) {
            const int from = int(ids.indexOf(id));
            const int to = anchor ? int(ids.indexOf(anchor)) : int(ids.size());
            if (from != to && from + 1 != to)
                m_mpv.command({"playlist-move", from, to});
            ids.removeAt(from);
            ids.insert(to > from ? to - 1 : to, id);
            if (queued)
                m_queueIds.insert(id);
            else
                m_queueIds.remove(id);
        }
        refreshQueue();
    };
    m_queuePanel->onClearQueue = [this] {
        // From the end, so the places hold; the playing one stays.
        const QVariantList entries = m_mpv.property("playlist").toList();
        const int pos = m_mpv.property("playlist-pos").toInt();
        for (int i = int(entries.size()) - 1; i > pos; --i)
            if (m_queueIds.contains(entries[i].toMap().value("id").toLongLong()))
                m_mpv.command({"playlist-remove", i});
        toast(T("Queue cleared"));
    };
    const auto recentEntry = [this](int index) -> std::optional<PlaylistEntry> {
        const QList<ListeningStats::Entry> history = m_stats.history();
        if (index < 0 || index >= history.size() || history[index].id.isEmpty())
            return std::nullopt;
        const ListeningStats::Entry &e = history[index];
        return PlaylistEntry{e.artist.isEmpty() ? e.title : e.artist + QStringLiteral(" - ") + e.title,
                             QStringLiteral("https://www.youtube.com/watch?v=") + e.id, {}};
    };
    m_queuePanel->onPlayRecent = [this, recentEntry](int index) {
        // As Spotify: it plays now, and the list goes on after it.
        if (const auto e = recentEntry(index)) {
            queueSongs({*e}, true);
            m_mpv.command({"playlist-next"});
        }
    };
    m_queuePanel->onQueueRecent = [this, recentEntry](const QList<int> &indices) {
        QVector<PlaylistEntry> songs;
        for (int index : indices)
            if (const auto e = recentEntry(index))
                songs << *e;
        queueSongs(songs, false);
    };
    m_queuePanel->onNeverMenu = [this](QMenu *menu, int index, bool recent) {
        if (recent) {
            const QList<ListeningStats::Entry> history = m_stats.history();
            if (index < 0 || index >= history.size())
                return;
            const ListeningStats::Entry &e = history[index];
            neverAction(menu, e.id.isEmpty() ? QString() : QStringLiteral("https://www.youtube.com/watch?v=") + e.id,
                        e.artist.isEmpty() ? e.title : e.artist + QStringLiteral(" - ") + e.title);
            return;
        }
        const QVariantMap e = m_mpv.property("playlist").toList().value(index).toMap();
        neverAction(menu, e.value("filename").toString(), entryName(e));
    };
    m_queuePanel->onSaveQueue = [this] { saveQueue(); };
    m_queuePanel->onArtist = [this](int index, bool recent) {
        if (recent) {
            const QList<ListeningStats::Entry> history = m_stats.history();
            if (index >= 0 && index < history.size())
                goToArtist(history[index].artist);
            return;
        }
        const QVariantList entries = m_mpv.property("playlist").toList();
        if (index >= 0 && index < entries.size()) {
            const QVariantMap e = entries[index].toMap();
            QString title = e.value("title").toString();
            if (title.isEmpty())
                title = addedTitle(e.value("filename").toString());
            const QString artist = splitTitle(title).second;
            if (!artist.isEmpty())
                goToArtist(artist, idForTarget(e.value("filename").toString()));
        }
    };
    m_panel->onSwitchVideo = [this] { setSongVideo(!(songVideo() && !panelVideo())); };
    m_panel->onMiniVideo = [this] { setPanelVideo(!panelVideo()); };
    m_panel->coverArea()->installEventFilter(this);
    if (auto *scroll = qobject_cast<QScrollArea *>(m_panel->scrollArea()))
        connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, &MainWindow::placeWithPage);
    m_panel->onOpenLyrics = [this] {
        if (m_pages->currentWidget() != m_lyricsView)
            toggleLyrics();
    };
    m_panel->onArtist = [this] {
        if (openPlayingChannel())
            return;
        const QString artist = playingSong().first;
        QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
        if (id.isEmpty())
            id = idForTarget(m_mpv.property("path").toString());
        goToArtist(artist.isEmpty() ? m_mpv.property("metadata/by-key/uploader").toString() : artist, id);
    };
    m_panel->onAbout = [this] {
        if (m_nowPlaying->detached()) {   // the song waiting in the bar, not the video
            QSettings settings;
            const QString id = settings.value("resume/id").toString();
            if (!id.isEmpty())
                showSongInfo(QStringLiteral("https://www.youtube.com/watch?v=") + id, settings.value("resume/title").toString(),
                             settings.value("resume/artist").toString());
            return;
        }
        const QString source = m_mpv.property("user-data/ghost/source").toString();
        const auto [artist, track] = playingSong();
        const bool video = !m_mpv.property("user-data/ghost/audio").toBool();
        showSongInfo(source.isEmpty() ? m_mpv.property("path").toString() : source,
                     track.isEmpty() || video ? m_mpv.property("media-title").toString() : track,
                     video ? m_mpv.property("metadata/by-key/uploader").toString() : artist, true, video);
    };
    m_panel->onPlayNext = [this] { m_mpv.command({"playlist-next"}); };
    m_panel->onFollow = [this] {
        setFollowing(m_panelChannelId, m_panelChannelName, !follows(m_panelChannelId));
    };
    connect(&m_artists, &ArtistLookup::ready, this, [this](const QString &channel) {
        if (channel == m_panelChannel)
            m_panel->setArtist(m_artists.known(channel));
        if (m_pages->currentWidget() == m_profileScroll)
            m_profileSoon.start();
    });
    m_profileSoon.setSingleShot(true);
    m_profileSoon.setInterval(150);
    connect(&m_profileSoon, &QTimer::timeout, this, &MainWindow::refreshProfile);
    connect(&m_profile, &DiscordProfile::changed, this, &MainWindow::refreshProfileUser);
    m_profile.refresh();
    QTimer::singleShot(0, this, &MainWindow::refreshProfileUser);
    m_panelSoon.setSingleShot(true);
    m_panelSoon.setInterval(150);
    connect(&m_panelSoon, &QTimer::timeout, this, &MainWindow::refreshPanel);
    m_videoPage->onSwitchToAudio = [this] { setSongVideo(false); };
    m_videoPage->onAbout = [this] { m_panel->onAbout(); };
    // A commenter's card: their name, Follow and View channel.
    m_videoPage->onCommentAuthor = [this](const ytmusic::Comment &c, const QVector<ytmusic::Comment> &theirs, const QPoint &global) {
        auto *card = new AuthorCard(&m_pictures, &m_ytClient, this);
        card->setAttribute(Qt::WA_DeleteOnClose);
        card->follows = [this](const QString &id) { return follows(id); };
        card->onFollow = [this](const QString &id, const QString &name, bool on) { setFollowing(id, name, on); };
        card->onView = [this](const QString &id, const QString &name) {
            if (!m_youtubeLayout)
                setYouTubeLayout(true, false);
            showYouTube();
            markYouTubeMenu(-1, -1, id);
            m_searchPage->showChannel(id, name);
        };
        card->open(c, theirs, global);
    };
    m_videoPage->onFollow = [this] {
        const QString name = m_mpv.property("metadata/by-key/uploader").toString();
        setFollowing(m_videoChannelId, name, !follows(m_videoChannelId));
    };
    m_videoPage->onOpenChannel = [this] { openPlayingChannel(true); };

    m_split = new QSplitter(Qt::Horizontal);
    m_leftStack = new QStackedWidget;
    m_leftStack->addWidget(buildLibrary());
    m_leftStack->addWidget(buildYouTubeSidebar());
    m_split->addWidget(m_leftStack);
    m_split->addWidget(m_rightSplit);
    m_split->setStretchFactor(1, 1);
    m_split->setHandleWidth(8);
    m_split->setChildrenCollapsible(false);
    m_split->setSizes({300, 940});
    m_split->handle(1)->installEventFilter(this);
    connect(m_split, &QSplitter::splitterMoved, this, [this] {
        m_unfoldTo = 0;
        setLibraryCompact(m_split->sizes().value(0) < compactBelow());
        syncSearchWidth();
        updatePanelVisibility();
        m_splitMoved.start();
        // The controls over the picture follow the edge at once, from the
        // page as it is laid out now.
        startSurfaceDrag();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        placeSurface();
        // And painted now where the picture was: left for later, a strip of
        // what stood there before stayed for a moment.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
    });
    connect(m_rightSplit, &QSplitter::splitterMoved, this, [this] {
        m_splitMoved.start();
        startSurfaceDrag();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        placeSurface();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
    });
    m_surfaceDragEnd.setSingleShot(true);
    m_surfaceDragEnd.setInterval(180);
    connect(&m_surfaceDragEnd, &QTimer::timeout, this, [this] {
        if (QApplication::mouseButtons() & Qt::LeftButton) {
            m_surfaceDragEnd.start();   // held still, not let go yet
            return;
        }
        m_surfaceDrag = false;
        placeSurface();
        m_panelSoon.start();   // the cover back from the held frame
    });

    m_nowPlaying = new NowPlayingBar(&m_mpv, &m_covers);
    m_nowPlaying->onStep = [this](int by) { stepEntry(by); };
    m_nowPlaying->onShuffleMode = [](bool on) { QSettings().setValue("music/shuffle", on); };
    m_nowPlaying->onResume = [this] { resume(); };
    m_markSoon.setSingleShot(true);
    m_markSoon.setInterval(250);
    connect(&m_markSoon, &QTimer::timeout, this, &MainWindow::markPlaying);
    m_resumeSave.setInterval(10000);
    connect(&m_resumeSave, &QTimer::timeout, this, &MainWindow::saveResume);
    m_resumeSave.start();
    connect(&m_mpv, &MpvClient::connectionChanged, this, [this](bool on) {
        if (!on)
            showResume();
        updateBarDetached();
    });
    QTimer::singleShot(0, this, &MainWindow::showResume);
    // After an update, once: what the new version brings.
    // Notifications: 15 s after opening, then every 30 minutes.
    // Followed artists' new songs, a minute after opening and every six hours.
    m_releasesTimer.setInterval(6 * 60 * 60 * 1000);
    connect(&m_releasesTimer, &QTimer::timeout, this, &MainWindow::checkReleases);
    m_releasesTimer.start();
    QTimer::singleShot(60000, this, &MainWindow::checkReleases);
    QTimer::singleShot(0, this, &MainWindow::showReleases);
    m_watchingTimer.setInterval(30 * 1000);
    connect(&m_watchingTimer, &QTimer::timeout, this, &MainWindow::refreshWatching);
    m_notifyTimer.setInterval(30 * 60 * 1000);
    connect(&m_notifyTimer, &QTimer::timeout, this, &MainWindow::checkNotifications);
    m_notifyTimer.start();
    QTimer::singleShot(15000, this, &MainWindow::checkNotifications);
    QTimer::singleShot(0, this, &MainWindow::refreshBell);   // the bell is made further down: called here, its dot never showed at start
    m_videoPage->onNotify = [this] {
        if (!m_videoChannelId.isEmpty())
            setNotify(m_videoChannelId, m_videoPage->channelText(), !notifyChannels().contains(m_videoChannelId));
    };
    WhatsNewDialog::onTry = [this](const QString &where) {
        if (where == QLatin1String("playlists")) {
            if (m_youtubeLayout)
                showYtPlaylists();
            else
                setYouTubeLayout(true, true, [this] { showYtPlaylists(); });
        } else if (where == QLatin1String("keys")) {
            showShortcuts();
        } else if (where.startsWith(QLatin1String("settings:"))) {
            showSettings();
            m_settings->search(T(where.mid(9)));
        }
    };
    // Or, its own update having stopped short, the way on (1.6).
    QTimer::singleShot(1500, this, [this] {
        if (UpdateDialog::showIfUnfinished(this)) {
            // What stopped it may be the script: the published one first.
            updates::mendScript(this, [this](bool) { showUpdates(); });
            return;
        }
        if (WhatsNewDialog::showIfUpdated(this, [](QAbstractScrollArea *area) { new SmoothScroll(area); }, m_firstRun)) {
            // Left in the notifications too, for notes closed by mistake
            // (Batin, 2026-12-18).
            QSettings settings;
            QJsonArray news = QJsonDocument::fromJson(settings.value("youtube/notifications").toByteArray()).array();
            news.prepend(QJsonObject{{"kind", "release"}, {"version", QStringLiteral(GHOST_VERSION)},
                                     {"title", T("New release notes: Ghost Engine %1").arg(QStringLiteral(GHOST_VERSION))},
                                     {"channel", "Ghost Engine"},
                                     {"published", double(QDateTime::currentSecsSinceEpoch())}, {"unread", true}});
            settings.setValue("youtube/notifications", QJsonDocument(news).toJson(QJsonDocument::Compact));
            refreshBell();
        }
        // Said once per version: otherwise all the user sees is a song that
        // never starts. A failed Play says it again (with "Why?").
        if (smartAppControlOn()) {
            QSettings settings;
            if (settings.value("warnings/smartAppControl").toString() != QLatin1String(GHOST_VERSION)) {
                settings.setValue("warnings/smartAppControl", QStringLiteral(GHOST_VERSION));
                explainSmartAppControl();
            }
        }
        // The tour, once, on a new install only: one updated from before
        // 1.8.0 already knows its way (What's new tells it what changed).
        QSettings settings;
        if (!settings.value("tour/seen", false).toBool()) {
            settings.setValue("tour/seen", true);
            if (m_firstRun)
                startTour();
        }
    });
    m_settings->onShowTour = [this] { startTour(); };
    m_settings->onCheckUpdates = [this] { checkForUpdates(true); };
    m_settings->onCardSizeChanged = [this] {
        m_searchPage->fitHomeGrid();
        fitVideoGrid();
    };
    m_settings->onGoBack = [this] {
        const QString before = updates::previousVersion();
        if (before.isEmpty() ||
            ghost::Box::question(this, T("Go back"), T("Go back to Ghost Engine %1? The app closes and opens again. "
                                                                 "Your playlists and settings stay as they are.").arg(before)) != QMessageBox::Yes)
            return;
        if (updates::goBack())
            quitForReal();
        else
            toast(T("It couldn't be started. Run update.bat -Back in the mpv folder instead."));
    };
    m_settings->onReleaseNotes = [this] {
        WhatsNewDialog::showLatest(this, [](QAbstractScrollArea *area) { new SmoothScroll(area); });
    };
    // Opened on the songs' side, the YouTube side is made ready while the
    // app is idle: its menu filled, its home feed loaded, its widgets styled.
    // The first switch built all of that during the intro and stuttered;
    // later ones did not (Batin, 2026-12-06).
    QTimer::singleShot(4000, this, [this] {
        if (m_youtubeLayout || QSettings().value("look/usage", "both").toString() == QLatin1String("music"))
            return;
        fillYouTubeSidebar();
        m_searchPage->prepareYouTubeHome();
        if (QWidget *side = m_leftStack->widget(1))
            side->ensurePolished();
        m_searchPage->ensurePolished();
    });
    m_settings->onLookChanged = [this] { applyLook(); };
    m_settings->onSearchPlaceChanged = [this](bool middle) { setSearchMiddle(middle); };
    m_settings->onUsageChanged = [this] { applyUsage(); };
    m_settings->onIslandChanged = [this] { m_island->refresh(); };
    m_settings->onTabsChanged = [this] { tabsChanged(); };
    m_settings->onRegionChanged = [this] {
        m_searchPage->setRegion(ytmusic::searchRegion());
        m_ytClient.setRegion(ytmusic::searchRegion());
    m_episodeClient.setRegion(ytmusic::searchRegion());
    };
    m_settings->onResumeChanged = [this] { showResume(); };
    m_settings->onNormalizeChanged = [this](bool) { applyNormalize(); };
    m_settings->onLouderChanged = [this] {
        const int most = volumescale::most();
        if (m_mpv.property("volume").toDouble() > most)
            m_mpv.setProperty("volume", most);
        m_mpv.setProperty("volume-max", most);
        m_nowPlaying->fitVolume();
        m_videoPage->fitVolume();
        m_island->fitVolume();
    };
    m_settings->onSkipSilenceChanged = [this](bool on) { m_mpv.setProperty("user-data/ghost/skip-silence", on); };
    m_settings->onNeverChanged = [this] { markNeverRows(); };
    m_nowPlaying->onShuffle = [this] {
        shufflePlaying();
        tip(QStringLiteral("shuffle"), T("Shuffle plays what you haven't heard lately first"));
    };
    // At once, while it plays: mpv moves the sound over without stopping.
    m_settings->onAudioDeviceChanged = [this](const QString &) {
        if (m_mpv.connected()) {
            const QString device = audiodevices::chosen();
            m_mpv.setProperty("audio-device", device.isEmpty() ? QStringLiteral("auto") : device);
        }
    };
    m_settings->onEqualizerChanged = [this](int band) { applyEqualizer(band); };
    m_settings->onHistoryChanged = [this](bool on) {
        m_stats.setKeepHistory(on);
        if (!on) {
            forgetWatched(QString());   // "Turning it off deletes it": the red lines too
            m_interests.clear();
        }
        refreshProfile();
    };
    m_settings->onResetHome = [this] {
        m_interests.clear();
        Interests::setPicked({});
        toast(T("Your YouTube home starts over"));
    };
    m_settings->onClearHistory = [this] {
        m_stats.clearHistory();
        forgetWatched(QString());   // the red lines on the cards are history too
        m_interests.clear();
        refreshProfile();
        toast(T("History cleared"));
    };
    m_settings->onZoomChanged = [this](qreal zoom) { changeZoom(zoom - theme::zoom()); };
    // Settings > Performance: mpv takes the new cache at once (the file
    // playing keeps what it has loaded), the covers' budget too.
    const auto applyMemory = [this](int index) {
        const performance::Level &l = performance::level(index);
        m_covers.setMemoryBudget(l.coversMb);
        if (!m_mpv.connected())
            return;
        m_mpv.setProperty("demuxer-max-bytes", QString::fromLatin1(l.ahead) + "iB");
        m_mpv.setProperty("demuxer-max-back-bytes", QString::fromLatin1(l.back) + "iB");
        m_mpv.setProperty("demuxer-readahead-secs", l.aheadSecs);
    };
    m_settings->onMemoryChanged = applyMemory;
    m_covers.setMemoryBudget(performance::level(QSettings().value("performance/memory", performance::kDefault).toInt()).coversMb);
    m_settings->memoryUsage = [this] { return memoryUsage(); };
    // cookies.lua reads it on the next retry, so a running mpv is told too.
    m_settings->onCookiesBrowserChanged = [this](const QString &browser) {
        m_mpv.command({"change-list", "script-opts", "append", "ghost-cookies-browser=" + browser});
    };
    // The app has the card (discordcard.h), so rpc_exporter.lua starts no
    // ghost_rpc.py; what is turned off is told it all the same, for an mpv
    // that plays on after the app.
    const auto applyPresence = [this] {
        if (!m_mpv.connected())
            return;
        QSettings settings;
        m_mpv.setProperty("user-data/ghost/app-card", true);
        m_mpv.setProperty("user-data/ghost/rpc-songs", !m_private && settings.value("presence/songs", true).toBool());
        m_mpv.setProperty("user-data/ghost/rpc-videos", !m_private && settings.value("presence/videos", true).toBool());
    };
    m_applyPresence = applyPresence;
    m_card.allowed = [this](bool song) {
        return !m_private && QSettings().value(song ? "presence/songs" : "presence/videos", true).toBool();
    };
    m_card.onShown = [this] { tellPresence(); };
    m_card.channelOf = [this](const QString &id) { return m_resolver.channelFor(id); };
    connect(&m_mpv, &MpvClient::connectionChanged, this, [this](bool on) { if (!on) m_card.setPlaying({}); });
    m_settings->onPrivateChanged = [this](bool on) { setPrivateSession(on); };
    m_settings->onPresenceChanged = [applyPresence](bool, bool) {
        QSettings().setValue("presence/told", true);   // found by themselves
        applyPresence();
    };
    m_settings->onSponsorChanged = [this] {
        m_sbId.clear();   // asked again for the video playing, with the new choice
        sponsorCheck();
    };
    m_settings->onRecommendedChanged = [this] {
        updateRecCard();
        if (QSettings().value("recommended/shown", true).toBool() && m_recBox && m_recBox->isHidden())
            loadRecommended(true, false);
    };
    connect(&m_mpv, &MpvClient::connectionChanged, this, [applyPresence](bool on) { if (on) applyPresence(); });
    applyPresence();   // an mpv that was there before the app: connected already, and it said so to nobody
    m_settings->downloadsSummary = [this] {
        const int n = m_offline.songCount();
        return n == 0 ? T("Nothing downloaded yet.")
                      : QStringLiteral("%1 %2, %3 MB").arg(n).arg(T(n == 1 ? "song" : "songs"))
                            .arg(double(m_offline.bytesUsed()) / (1024 * 1024), 0, 'f', 1);
    };
    m_settings->onRemoveDownloads = [this] { m_offline.removeAll(); };
    m_settings->onShowShortcuts = [this] { showShortcuts(); };
    m_settings->onQuit = [this] { quitForReal(); };
    m_searchPage->onImportSubscriptions = [this] { importSubscriptions(); };
    // To a player already open too: its next video asks yt-dlp for these
    // and shows the first it has.
    m_lastSubtitle = QSettings().value("subs/last").toString();
    m_settings->onSubtitlesChanged = [this](bool on, const QStringList &languages) {
        if (!m_mpv.connected())
            return;
        m_mpv.command({"change-list", "script-opts", "append", "ghost-sub-langs=" + languages.join(',')});
        m_mpv.setProperty("slang", on ? subtitleOrder(languages) : QString());
    };
    m_settings->onLocalTranslate = [this](bool on) {
        if (m_mpv.connected())
            m_mpv.command({"change-list", "script-opts", "append", QStringLiteral("ghost-local-translate=") + (on ? "yes" : "no")});
    };
    m_settings->onSubtitleLook = [this](const QList<QPair<QString, QString>> &options) {
        if (m_mpv.connected())
            for (const auto &[name, value] : options)
                m_mpv.command({"set", name, value});   // "set" reads text as mpv.conf does
    };
    m_settings->downloadedLists = [this] {
        QList<SettingsPage::DownloadedList> out;
        const auto &all = m_library.playlists();
        for (int i = 0; i < all.size(); ++i) {
            if (!m_offline.isMarked(all[i].path))
                continue;
            const QStringList targets = targetsOf(all[i]);
            QPixmap cover(72, 72);   // drawn at 2x for a 36 px square
            cover.fill(Qt::transparent);
            QPainter p(&cover);
            tiles::paintCollage(p, QRectF(0, 0, 72, 72), coversFor(i), all[i].name, 12);
            p.end();
            cover.setDevicePixelRatio(2);
            out.append({all[i].path, all[i].name, cover, m_offline.filesFor(targets),
                        m_offline.bytesFor(targets), m_offline.pending(all[i].path)});
        }
        return out;
    };
    m_settings->onRemoveListDownload = [this](const QString &path) {
        const auto &all = m_library.playlists();
        for (int i = 0; i < all.size(); ++i)
            if (all[i].path == path) {
                m_offline.remove(path, targetsOf(all[i]), [this](const QString &file) {
                    for (const Playlist &other : m_library.playlists())
                        if (QFileInfo(other.path).fileName() == file)
                            return targetsOf(other);
                    return QStringList();
                });
                return;
            }
    };
    m_settings->onVideoFormatChanged = [this](const QString &format) {
        // From the next video. While a song list plays, ghost.lua is told
        // instead: it puts this format back when a video list opens.
        if (!m_mpv.connected())
            return;
        m_mpv.command({"script-message", "ghost-quality-picked"});
        if (m_mpv.property("user-data/ghost/audio").toBool())
            m_mpv.command({"change-list", "script-opts", "append", QStringLiteral("ghost-video-format=") + format});
        else
            m_mpv.setProperty("ytdl-format", format);
    };
    m_settings->onPlayerWindowChanged = [this](bool shown) {
        sendWindowChoice();
        // A song list playing now shows or hides its window at once.
        if (m_mpv.connected() && m_mpv.property("user-data/ghost/audio").toBool())
            m_mpv.setProperty("force-window", shown ? "yes" : "no");
    };
    m_nowPlaying->canLike = [this] {
        return m_mpv.connected() && !playingTarget().isEmpty() && m_mpv.property("user-data/ghost/audio").toBool();
    };
    m_nowPlaying->isLiked = [this] {
        const QString path = likedPath(false);
        const QString id = youtube::videoId(playingTarget());
        if (path.isEmpty() || id.isEmpty())
            return false;
        for (const PlaylistEntry &e : Playlist::peek(path).readEntries())
            if (youtube::videoId(e.target) == id)
                return true;
        return false;
    };
    m_nowPlaying->onLike = [this] { toggleLiked(); };
    m_nowPlaying->onSleepMenu = [this](const QPoint &global) { sleepMenu(global); };
    m_sleep.setSingleShot(true);
    connect(&m_sleep, &QTimer::timeout, this, [this] {
        m_mpv.setProperty("pause", true);
        toast(T("Sleep timer: paused"));
    });
    // "End of this song": paused as the next one starts.
    // SponsorBlock: the parts of each new video, and the note when one is skipped.
    connect(&m_mpv, &MpvClient::propertyChanged, this, [this](const QString &name) {
        if (name == "path" || name == "user-data/ghost/source" || name == "user-data/ghost/audio") {
            sponsorCheck();
        } else if (name == "user-data/ghost/captions") {
            captionsSaid(m_mpv.property("user-data/ghost/captions").toString());
        } else if (name == "user-data/ghost/gone") {
            // songmatch.lua: a song's video is gone and no other upload of it
            // by its artist was found; it was skipped (2026-12-18).
            const QString gone = m_mpv.property("user-data/ghost/gone").toString().trimmed();
            if (!gone.isEmpty()) {
                toast(T("No longer on YouTube, skipped: %1").arg(gone), 6000);
                m_mpv.setProperty("user-data/ghost/gone", QString());
            }
        } else if (name == "user-data/ghost/wants-login") {
            const QString why = m_mpv.property("user-data/ghost/wants-login").toString();
            // Nothing opens it any more: it leaves the bell's menu too.
            if (why == QLatin1String("private") || why == QLatin1String("removed"))
                forgetNotice(youtube::videoId(m_mpv.property("user-data/ghost/closed").toString()));
            // With Autoplay off nothing starts by itself: mpv went on to a
            // video only suggested beside the one that was asked for.
            const QString shut = m_mpv.property("user-data/ghost/closed").toString();
            if (!why.isEmpty() && why != QLatin1String("age") && why != QLatin1String("bot") && !shut.isEmpty() &&
                !m_mpv.property("user-data/ghost/audio").toBool() && !QSettings().value("video/autoplay", false).toBool()) {
                const QVariantList entries = m_mpv.property("playlist").toList();
                qsizetype at = 0;
                while (at < entries.size() && entries[at].toMap().value("filename").toString() != shut)
                    ++at;
                const QString next = entries.value(at + 1).toMap().value("filename").toString();
                if (at < entries.size() && (next.isEmpty() || m_suggestedTitles.contains(next)))
                    m_mpv.command({"stop", "keep-playlist"});
            }
            if (why == QLatin1String("private"))
                toast(T("This video is private: its owner has hidden it."), 8000);
            else if (why == QLatin1String("removed"))
                toast(T("This video is no longer on YouTube."), 8000);
            else if (why == QLatin1String("country"))
                toast(T("This video isn't shown in your country."), 8000);
            else if (why == QLatin1String("unavailable"))
                toast(T("YouTube says this video is unavailable. It may have been taken down."), 8000);
            else if (!why.isEmpty())
                toastWithAction(why == QLatin1String("age")
                                    ? T("YouTube shows this one only signed in: it is age-restricted.")
                                    : T("YouTube takes you for a bot and wants a sign-in for this one."),
                                T("Show me how"), [this] { m_settings->showSignInGuide(); }, 15000);
        } else if (name == "user-data/ghost/card") {
            m_card.setPlaying(m_mpv.property("user-data/ghost/card").toMap());
        } else if (name == "user-data/ghost/skipped") {
            const QJsonObject s = QJsonDocument::fromJson(m_mpv.property("user-data/ghost/skipped").toString().toUtf8()).object();
            if (s.isEmpty())
                return;
            const double start = s.value("start").toDouble();
            const int n = s.value("n").toInt();
            toastWithAction(T("Skipped ") + sponsorName(s.value("category").toString()), T("Undo"),
                            [this, start, n] {
                                m_mpv.setProperty("user-data/ghost/skip-undo",
                                                  QString::number(start, 'f', 3) + QLatin1Char('|') + QString::number(n));
                            });
        }
    });
    connect(&m_mpv, &MpvClient::propertyChanged, this, [this](const QString &name) {
        if (!m_sleepAtSongEnd || (name != "path" && name != "playlist-pos"))
            return;
        const QString now = m_mpv.property("path").toString() + QString::number(m_mpv.property("playlist-pos").toInt());
        if (now == m_sleepSong)
            return;
        m_sleepAtSongEnd = false;
        m_mpv.setProperty("pause", true);
        toast(T("Sleep timer: paused"));
    });
    m_nowPlaying->onArtist = [this](const QString &name) {
        // No mpv yet (the app just opened, the bar waiting where it left
        // off): the artist kept with that song.
        // Or a video playing on the YouTube side: the bar keeps the song
        // waiting, and its artist is that song's, not the video's channel
        // (Batin, 2026-12-11: Metukan opened Jynxzi Esports).
        if (!m_mpv.connected() || m_nowPlaying->detached()) {
            goToArtist(name.isEmpty() ? QSettings().value("resume/artist").toString() : name,
                       QSettings().value("resume/id").toString());
            return;
        }
        if (openPlayingChannel())
            return;
        const QString artist = name.isEmpty() ? playingSong().first : name;
        QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
        if (id.isEmpty())
            id = idForTarget(m_mpv.property("path").toString());
        goToArtist(artist.isEmpty() ? m_mpv.property("metadata/by-key/uploader").toString() : artist, id);
    };
    m_searchPage->onBack = [this] { goHistory(false); };
    m_nowPlaying->onLikeMenu = [this](const QPoint &global) {
        const auto [artist, track] = playingSong();
        likeMenu(playingTarget(), track.isEmpty() ? m_mpv.property("media-title").toString().trimmed()
                                                  : (artist.isEmpty() ? track : artist + QStringLiteral(" - ") + track),
                 global);
    };
    m_nowPlaying->positionText = [this] { return positionText(); };
    m_nowPlaying->numberFor = [this] {
        // The number the song has where it is shown: its row in the open
        // list when that is the one playing, else its place in the file.
        if (m_playingRow >= 0)
            return m_songs->item(m_playingRow)->data(tiles::kNumberRole).toInt();
        const QString list = playingListPath();
        const QString path = m_mpv.property("path").toString();
        if (list.isEmpty() || path.isEmpty())
            return 0;
        if (list != m_numberedList) {
            m_numberedList = list;
            m_numberedEntries.clear();
            Playlist p;
            p.path = list;
            for (const PlaylistEntry &e : p.readEntries())
                m_numberedEntries << e.target;
        }
        // Twice in the file: the one nearest mpv's place (see markPlaying).
        const int expected = playingFileIndex();
        int best = -1;
        for (int i = 0; i < m_numberedEntries.size(); ++i)
            if (m_numberedEntries[i] == path && (best < 0 || (expected >= 0 && qAbs(i - expected) < qAbs(best - expected))))
                best = i;
        return best + 1;
    };
    connect(m_nowPlaying, &NowPlayingBar::openPlaying, this, &MainWindow::openPlayingList);
    connect(m_nowPlaying, &NowPlayingBar::toggleLyrics, this, &MainWindow::toggleLyrics);
    connect(m_nowPlaying, &NowPlayingBar::toggleQueue, this, [this] {
        // Open on the queue: closes. Else the queue, the pane opened if shut.
        setQueueOpen(!(m_panelOpen && m_queueOpen));
    });
    connect(m_nowPlaying, &NowPlayingBar::togglePanel, this, [this] {
        // Open on the queue: back to the now playing view, still open.
        if (m_panelOpen && m_queueOpen) {
            m_queueOpen = false;
            QSettings().setValue("panel/queue", false);
            updatePanelVisibility();
            refreshPanel();
            return;
        }
        m_panelOpen = !m_panelOpen;
        QSettings().setValue("panel/open", m_panelOpen);
        updatePanelVisibility();
        if (m_panelOpen)
            refreshPanel();
        if (m_panelOpen && !panelFits())
            toast(T("Make the window wider to see the now playing view"));
    });

    auto *root = new QVBoxLayout;
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addWidget(buildTopBar());
    // The same gap on every side of the two panels.
    auto *body = new QHBoxLayout;
    body->setContentsMargins(8, 0, 8, 0);   // and 8 above and below on Light: see applyLayoutColors
    m_bodyBox = body;
    body->addWidget(m_split);
    root->addLayout(body, 1);
    root->addWidget(m_nowPlaying);
    auto *central = new QWidget;
    central->setObjectName("central");
    central->setLayout(root);
    setCentralWidget(central);
    QTimer::singleShot(0, this, [this] { applyLayoutColors(); });

    // The island: a YouTube video playing whose page is not open.
    m_media = new MediaControls(this);
    m_media->onPlayPause = [this] { togglePause(); };
    m_media->onPlay = [this] {
        if (m_mpv.property("eof-reached").toBool())
            togglePause();   // a video at its end: from its start
        else if (m_mpv.connected())
            m_mpv.setProperty("pause", false);
    };
    m_media->onPause = [this] { if (m_mpv.connected()) m_mpv.setProperty("pause", true); };
    m_media->onNext = [this] { if (m_mpv.connected()) stepEntry(1); };
    m_media->onPrevious = [this] { if (m_mpv.connected()) stepEntry(-1); };
    m_media->onKeep = [this] {
        if (!m_mpv.connected())
            return;
        if (m_mpv.property("user-data/ghost/audio").toBool()) {
            toggleLiked();
        } else {
            const ytmusic::Item it = playingVideoItem();
            if (it.id.isEmpty())
                return;
            bool kept = false;
            for (const ytmusic::Item &w : watchLater())
                kept = kept || w.id == it.id;
            setWatchLater({it}, !kept);
            toast(kept ? T("Removed from Watch later") : T("Saved to Watch later"));
        }
        m_mediaShown.clear();
        updateMedia();
    };
    // On a thread of its own: it opens every shortcut in the Start menu to
    // find the app's, ~800 ms of the window frozen 4 s after opening, just
    // when one is likely to switch to YouTube (measured, Batin, 2026-12-07).
    QTimer::singleShot(4000, this, [] {
        std::thread([] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            MediaControls::tagShortcuts();
            if (SUCCEEDED(com))
                CoUninitialize();
        }).detach();
    });
    m_island = new NowIsland(&m_mpv, &m_covers, this);
    m_island->onStep = [this](int by) { stepEntry(by); };
    m_island->shouldShow = [this] {
        // On both sides, for a song as for a video (Batın, 2026-11-12); a
        // video's not over its own page or full screen. Off in Settings.
        if (!QSettings().value("look/island", true).toBool() || !m_mpv.connected())
            return false;
        // Nothing loaded (stopped, a closed tab's video): no empty island.
        if (m_mpv.property("path").toString().isEmpty())
            return false;
        if (m_mpv.property("user-data/ghost/audio").toBool())
            return true;
        return !m_videoFull && (m_pages->currentWidget() != m_videoPage || m_preview);
    };
    m_island->freeSpan = [this] {
        // From the last thing on the left (the search box, or its button) to
        // the first on the right (Update, the profile).
        // Not from the tabs: they keep to the island's left, so it stays in
        // the middle (Batin, 2026-11-20).
        QWidget *leftmost = m_search->isVisible() ? static_cast<QWidget *>(m_search) : m_searchButton;
        QWidget *rightmost = m_updateButton->isVisible() ? m_updateButton
                           : m_profileButton->isVisible() ? m_profileButton : m_gearButton;
        int left = leftmost->mapTo(this, QPoint(leftmost->width(), 0)).x();
        const int right = rightmost->mapTo(this, QPoint(0, 0)).x();
        // A narrow window: the tabs (folded) reach past the island's half,
        // so it starts after them and narrows rather than covering them.
        if (m_tabStrip && m_tabStrip->isVisible()) {
            const int tabsRight = m_tabStrip->mapTo(this, QPoint(m_tabStrip->width(), 0)).x() + 8;
            if (tabsRight > (left + right) / 2 - qRound(235 * theme::chromeZoom()))
                left = tabsRight;
        }
        return QPair<int, int>(left, right);
    };
    m_island->onStop = [this] {
        // The card's X: what plays is closed, as closing mpv's window does.
        endPreview(false);
        if (m_mpv.connected()) {
            m_mpv.command({"quit"});
            m_mpv.flush();
        }
        if (m_pages->currentWidget() == m_videoPage)
            m_pages->setCurrentWidget(m_beforeVideo ? m_beforeVideo.data() : m_pages->widget(0));
    };
    m_island->onOpen = [this] {
        endPreview();
        // A song from the YouTube side: its list is on the music side.
        if (m_youtubeLayout && m_mpv.property("user-data/ghost/audio").toBool() && !songVideo())
            setYouTubeLayout(false, true, [this] { openPlayingList(); });
        else
            openPlayingList();
    };
    m_island->onPlayPause = [this] { togglePause(); };
    m_island->miniThere = [this] { return m_videoPage->miniWindow()->isVisible(); };
    m_island->onMini = [this] {
        m_miniAsked = true;
        m_pictureAway = false;
        m_miniClosed = false;
        placeSurface();
    };
    m_chromeButtons << m_island;   // clicked, not a place to drag the window by

    // A stream on air, opened from its master playlist (livesync.lua): the
    // timeline is the last hour or so and its end is what is on air now.
    // Behind = more than 12 s from that end; "Go live" goes to it on the
    // timeline (reopening the stream, as first done, left it where it was
    // after a click on the timeline: Batın, 2026-11-09).
    const auto showLive = [this] {
        m_videoPage->setLive(m_mpv.property("user-data/ghost/live").toBool(), m_liveBehind);
        showVideoChannel();   // LIVE on its picture
    };
    connect(&m_pictures, &RemotePictures::ready, this, [this](const QString &url) {
        if (!m_videoChannelId.isEmpty() && url == m_channelAvatars.value(m_videoChannelId))
            showVideoChannel();
    });
    // Live, measured in the app (2026-11-12): it plays steadily some 16-20 s
    // from the end of the timeline, and right at the end it waits for each
    // new segment and falls back. That is how the HLS demuxer keeps the end
    // of the list: playing at 1.05x for 100 s did not bring it closer (it
    // only played the music fast), so the speed is left alone. "LIVE" up to
    // 25 s from the end; "Go live" takes it 12 s from the end.
    connect(&m_mpv, &MpvClient::propertyChanged, this, [this, showLive](const QString &name) {
        const bool live = m_mpv.property("user-data/ghost/live").toBool();
        if (name == "user-data/ghost/live") {
            m_liveBehind = false;
            showLive();
        } else if (live && (name == "time-pos" || name == "duration" || name == "pause")) {
            const double at = m_mpv.property("time-pos").toDouble();
            const double end = m_mpv.property("duration").toDouble();
            // Sped up it soon has nothing left to play, and stopped at every
            // new second (Batin, 2026-12-24: 3x on a stream). Caught up, it
            // goes on at the speed things happen.
            const bool closeBy = m_mpv.property("user-data/ghost/live-near").toBool();
            if (name == "time-pos" && end > 0 && end - at < (closeBy ? 5 : 10) && m_mpv.property("speed").toDouble() > 1.001) {
                m_mpv.setProperty("speed", 1.0);
                toast(T("Caught up with the stream: back to normal speed."));
            }
            const bool behind = end > 0 && end - at > kLiveBehind;
            if (behind != m_liveBehind) {
                m_liveBehind = behind;
                showLive();
            }
        }
    });
    m_videoPage->onGoLive = [this, showLive] {
        const double end = m_mpv.property("duration").toDouble();
        m_mpv.setProperty("pause", false);
        // Not the very end: there it waits for each new segment and falls
        // back to where the next one is anyway (measured, 2026-11-12).
        if (end > 0)
            m_mpv.command({"seek", qMax(0.0, end - (m_mpv.property("user-data/ghost/live-near").toBool() ? 4 : kLiveGoTo)), "absolute"});
        else
            m_mpv.command({"playlist-play-index", "current"});
        m_liveBehind = false;
        showLive();
    };
    connect(m_pages, &QStackedWidget::currentChanged, m_island, [this] { m_island->refresh(); });

    // mpv's window lives over the whole window, not in the page, so it can
    // also sit in a corner while another page is open.
    m_videoPage->attachSurface(central);
    m_videoPage->setOwner(this);
    m_placeTimer = new QTimer(this);
    m_placeTimer->setSingleShot(true);
    m_placeTimer->setInterval(0);
    connect(m_placeTimer, &QTimer::timeout, this, &MainWindow::placeSurface);
    m_videoMouse = new QTimer(this);
    m_videoMouse->setInterval(200);
    connect(m_videoMouse, &QTimer::timeout, this, &MainWindow::watchVideoMouse);
    m_videoMouse->start();
    connect(m_pages, &QStackedWidget::currentChanged, this, &MainWindow::schedulePlace);
    connect(m_pages, &QStackedWidget::currentChanged, this, &MainWindow::updatePanelVisibility);
    connect(&m_mpv, &MpvClient::connectionChanged, this, [this] { m_panelSoon.start(); });
    connect(&m_mpv, &MpvClient::connectionChanged, this, [this](bool on) {
        m_eqInChain = false;   // a new mpv has none
        if (on) {
            applyNormalize();   // and the equalizer after it
            m_mpv.command({"change-list", "script-opts", "append", QStringLiteral("ghost-lang=") + (lang::turkish() ? "tr" : "en")});
            m_mpv.setProperty("user-data/ghost/skip-silence", QSettings().value("playback/skipSilence", false).toBool());
        }
    });

    QSettings settings;
    m_firstRun = !settings.contains("window/geometry");   // nothing saved yet: a new install
    restoreGeometry(settings.value("window/geometry").toByteArray());
    // Ended by force during a full-screen video, that was kept as the window's
    // place (until 1.8.9): it opened with no video, in full screen's style, off
    // the screen by a taskbar on the left (Batin, 2026-12-29). Maximised then.
    if (windowState() & Qt::WindowFullScreen)
        setWindowState((windowState() & ~Qt::WindowFullScreen) | Qt::WindowMaximized);
    // To the pixel: Qt's own moves a window at a screen's corner by its title
    // bar, which this one has not. Only where it is all on a screen.
    if (const QRect place = settings.value("window/place").toRect(); !isMaximized() && place.isValid()) {
        for (const QScreen *screen : QGuiApplication::screens())
            if (screen->availableGeometry().contains(place)) {
                setGeometry(place);
                break;
            }
    } else if (isMaximized()) {
        m_normalAtStart = settings.value("window/normalPlace").toRect();   // once it is shown
    }
    m_split->restoreState(settings.value("window/split").toByteArray());
    setSearchMiddle(settings.value("search/middle", false).toBool());
    // A theme, accent or zoom put the YouTube menu's buttons back to their
    // first style (names left-aligned): folded, its icons stood off centre
    // until the window was resized (Batin, 2026-11-20).
    theme::whenChanged(this, [this] {
        QTimer::singleShot(0, this, [this] {
            if (!m_ytSidebar)
                return;
            setYtCompact(m_ytCompact);
            m_ytChannelPad = -1;
            padYtChannels();
        });
    });
    m_visitSoon.setSingleShot(true);
    m_visitSoon.setInterval(0);
    connect(&m_visitSoon, &QTimer::timeout, this, &MainWindow::noteVisit);
    connect(m_pages, &QStackedWidget::currentChanged, this, [this] {
        m_visitSoon.start();
        if (m_preview && m_pages->currentWidget() != m_videoPage)
            endPreview();
    });
    // The YouTube menu's row (Home, History...) lit only while its page is
    // what shows: on a video it read as still being on Home (Batin, 2026-11-20).
    connect(m_pages, &QStackedWidget::currentChanged, this, [this] {
        const bool there = m_pages->currentWidget() == m_searchPage;
        for (int i = 0; i < m_ytNav.size(); ++i)
            m_ytNav[i]->setChecked(there && i == m_ytMark);
        if (m_ytSearchNav)
            m_ytSearchNav->setChecked(there && m_ytMark == kYtSearch);
    });
    m_searchPage->onViewChanged = [this] { m_visitSoon.start(); };
    if (settings.value("layout/youtube", false).toBool())
        QTimer::singleShot(0, this, [this] { setYouTubeLayout(true, false); });
    QTimer::singleShot(0, this, [this] { applyUsage(); });
    m_rightSplit->restoreState(settings.value("window/panelSplit").toByteArray());
    setLibraryCompact(m_split->sizes().value(0) < compactBelow());

    m_resolver.setYtDlp(QFileInfo(findMpv()).absoluteDir().filePath("yt-dlp.exe"));
    m_resolver.watching = [this] { return videoShowing() && !m_mpv.property("pause").toBool(); };
    m_offline.setYtDlp(QFileInfo(findMpv()).absoluteDir().filePath("yt-dlp.exe"));
    // The same video mpv would play: the entry's own, songmatch's match for
    // a search, the one found for its cover, else the search itself.
    m_offline.sourceFor = [this](const QString &target) -> QString {
        QString id = youtube::videoId(target);
        if (id.isEmpty()) {
            const QString query = youtube::searchQuery(target);
            if (query.isEmpty())
                return {};
            id = m_matches.idFor(query);
            if (id.isEmpty())
                id = m_resolver.idFor(query);
            if (id.isEmpty())
                return QStringLiteral("ytsearch1:") + query;
        }
        return QStringLiteral("https://www.youtube.com/watch?v=") + id;
    };
    connect(&m_offline, &OfflineStore::changed, this, [this](const QString &list) {
        // Marks on the open list's songs, and its button.
        const auto &all = m_library.playlists();
        if (m_open >= 0 && (list.isEmpty() || all[m_open].path == list))
            for (int row = 0; row < m_songs->count(); ++row)
                m_songs->item(row)->setData(tiles::kOfflineRole, m_offline.has(m_songs->item(row)->data(Qt::UserRole).toString()));
        showDownloadState();
        if (m_pages->currentWidget() == m_settings)
            m_settings->load();
    });
    auto repaint = [this] {
        for (QListWidget *v : {m_libraryList, m_recentAdded, m_recentPlayed, m_topLists, m_songs})
            v->viewport()->update();
        m_playlistCover->update();
        m_nowPlaying->refreshCover();
        tintLyrics();
        m_videoPage->refreshCovers();
    };
    connect(&m_resolver, &CoverResolver::resolved, this, [this, repaint] {
        fillDurations();
        repaint();
    });
    connect(&m_covers, &ThumbnailCache::ready, this, repaint);
    connect(&m_covers, &ThumbnailCache::ready, this, [this](const QString &id) {
        // The one a video opens behind, here only now.
        if (!m_frameWaitPath.isEmpty() && !m_surfaceDrag && id == youtube::videoId(m_frameWaitPath))
            m_videoPage->setStill(waitingCover());
    });
    connect(&m_covers, &ThumbnailCache::ready, this, [this] {
        updateMedia();   // the media box's cover, once it came
        if (m_panel->isVisible() || m_queuePanel->isVisible())
            m_panelSoon.start();
        if (m_pages->currentWidget() == m_profileScroll)
            m_profileSoon.start();
    });
    connect(&m_mpv, &MpvClient::propertyChanged, this, [this, repaint](const QString &name) {
        if (name == "media-title" || name == "pause")
            updateTray();
        if (name == "pause")
            updateMedia();
        // A song played since the last look may have given a list its cover.
        if (name == "user-data/ghost/source")
            QTimer::singleShot(500, repaint);
        if (name == "playlist-pos" || name == "playlist-path" || name == "path")
            markPlaying();
        // mpv sends a new song's place, path and list one by one; marked
        // between them, a queued song's row stayed lit after the list came
        // back (seen with a list page open, right after reopening). Once
        // they have all come, the marks are made again.
        if (name == "playlist-pos" || name == "playlist-path" || name == "path" || name == "playlist")
            m_markSoon.start();
        if (name == "playlist" || name == "playlist-pos")
            syncQueue();
        if (name == "playlist-count")
            placeSurface();   // an empty mpv shows no picture
        if (name == "loop-file")
            m_videoPage->setRepeat(mpvLooping(m_mpv.property("loop-file")));
        // A video stops at its end rather than going on by itself; songs go
        // on as ever. Only inside the app (mpv's own window keeps mpv's ways).
        if (name == "pid")
            m_keepOpen.clear();   // a new mpv: told again
        if (name == "user-data/ghost/audio" || name == "path")
            updateBarDetached();
        if (name == "user-data/ghost/audio" || name == "path" || name == "pid") {
            const bool video = m_mpvEmbedded && !m_mpv.property("user-data/ghost/audio").toBool();
            const QString want = video ? QStringLiteral("always") : QStringLiteral("no");
            if (want != m_keepOpen) {
                m_keepOpen = want;
                m_mpv.setProperty("keep-open", want);
            }
        }
        // A speed is the video's it was set on: mpv kept it for whatever
        // played next, so the next video, and a song started from the music
        // side, came at 2x too (Batin, 2026-12-05). Each new file is at 1x.
        if (name == "path") {
            const QString path = m_mpv.property("path").toString();
            if (!path.isEmpty() && path != m_speedPath) {
                m_speedPath = path;
                if (m_lastKindVideo && mpvLooping(m_mpv.property("loop-file")))
                    m_mpv.setProperty("loop-file", "no");   // it was the last video's
                const QVariant speed = m_mpv.property("speed");
                if (speed.isValid() && !qFuzzyCompare(speed.toDouble(), 1.0))
                    m_mpv.setProperty("speed", 1.0);
            }
        }
        if (name == "path" && m_playNextUnpaused && !m_mpv.property("path").toString().isEmpty()) {
            m_playNextUnpaused = false;
            m_mpv.setProperty("pause", false);
        }
        if (name == "eof-reached" || name == "path" || name == "playlist-pos") {
            if (name == "eof-reached" && m_mpv.property("eof-reached").toBool())
                offerNextVideo();
            else if (m_videoPage->upNextShown())
                m_videoPage->hideUpNext();
            schedulePlace();
        }
        // The path and the kind too: a list of one song has the place and the
        // count its own file had, and nothing came after it.
        if (name == "playlist-pos" || name == "playlist-count" || name == "loop-playlist" || name == "loop-file" ||
            name == "path" || name == "user-data/ghost/audio")
            maybeAutoplay();
        if (name == "playlist" || name == "playlist-count" || name == "playlist-path" || name == "path" ||
            name == "playlist-pos") {
            applyPendingOrder();
            applyPendingShuffle();
            dropNever();
        }
        // A song's lyrics are looked up once its length is known, which
        // tells versions of it apart.
        if (name == "duration")
            lookUpLyrics();
        if (name == "time-pos" && m_pages->currentWidget() == m_lyricsView)
            m_lyricsView->setPosition(m_mpv.property("time-pos").toDouble());
        if (name == "user-data/ghost/source" || name == "path")
            tintLyrics();
        if (name == "user-data/ghost/source" && !songVideo()) {
            const QString query = youtube::searchQuery(m_mpv.property("path").toString());
            const QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
            if (!query.isEmpty() && !id.isEmpty())
                m_matches.remember(query, id);
        }
        if (name == "path" || name == "media-title" || name == "metadata/by-key/uploader" ||
            name == "playlist-path" || name == "user-data/ghost/source")
            updateVideoPage();
        // YouTube's volume is its own (Batin, 2026-11-20): the level a video
        // was left at is where the next one plays, and music keeps its own;
        // switching between them puts each back.
        // Not before ghost.lua has said which side it is: that read as a video.
        const bool sideKnown = !m_mpv.property("user-data/ghost/audio").isNull();
        if (name == "volume" && sideKnown && m_mpv.connected() && !m_mpv.property("path").toString().isEmpty())
            QSettings().setValue(m_mpv.property("user-data/ghost/audio").toBool() ? "music/volume" : "youtube/volume",
                                 m_mpv.property("volume").toDouble());
        if (name == "user-data/ghost/audio" && sideKnown && m_mpv.connected()) {
            // A video always at YouTube's level; songs at theirs only when
            // coming back from a video in the same mpv (a new one was started
            // at startvolume::forNext).
            const bool audio = m_mpv.property("user-data/ghost/audio").toBool();
            const QVariant want = QSettings().value(audio ? "music/volume" : "youtube/volume");
            const double level = qMin(want.toDouble(), double(volumescale::most()));
            if (want.isValid() && (!audio || m_lastKindVideo) &&
                qAbs(level - m_mpv.property("volume").toDouble()) > 0.5)
                m_mpv.setProperty("volume", level);
            // The sound turned off is a side's own too: a video muted left
            // the next song silent.
            if (audio == m_lastKindVideo) {
                m_sideMuted[audio ? 1 : 0] = m_mpv.property("mute").toBool();
                if (m_sideMuted[audio ? 0 : 1] != m_mpv.property("mute").toBool())
                    m_mpv.setProperty("mute", m_sideMuted[audio ? 0 : 1]);
                // Repeat this video is that video's, repeat this song the
                // music side's: mpv has one switch for both.
                const bool one = mpvLooping(m_mpv.property("loop-file"));
                if (!audio)
                    m_songRepeat = one;
                if (one != (audio && m_songRepeat))
                    m_mpv.setProperty("loop-file", audio && m_songRepeat ? "inf" : "no");
            }
            m_lastKindVideo = !audio;
        }
        // The video's shape known: a narrow one keeps it in the 16:9 frame.
        if (name == "user-data/ghost/audio" || name == "video-params/aspect")
            schedulePlace();
        if (name == "path" || name == "user-data/ghost/source" || name == "media-title" || name == "playlist-pos" ||
            name == "playlist" || name == "playlist-path" || name == "user-data/ghost/audio" ||
            name == "user-data/ghost/video-on" || name == "metadata/by-key/uploader" ||
            name == "user-data/ghost/video-panel" || name == "video-params/aspect")
            m_panelSoon.start();
        if (name == "time-pos" && m_panel->isVisible())
            m_panel->setPosition(m_mpv.property("time-pos").toDouble());
        if (name == "time-pos")
            trackListening();
        // A tab's cover goes once it plays, or once another video comes.
        if (m_videoPage->coverShown()) {
            const QString path = m_mpv.property("path").toString();
            // A tab's page (preview) keeps it whatever the other video does.
            bool off = !m_preview && name == "pause" && !m_mpv.property("pause").toBool() && m_mpv.connected();
            if (!m_preview && name == "path" && !path.isEmpty() && path == m_coverTarget)
                off = true;   // the picked video is what mpv has now
            if (off) {
                m_videoPage->setCover(false);
                m_coverTarget.clear();
                schedulePlace();
            }
        }
        // Where each video was left, for Back to it.
        // Not while a file changes: time-pos is gone for a moment then, and
        // read as 0 it wrote over the second the video was left at.
        const QVariant timePos = name == "time-pos" ? m_mpv.property("time-pos") : QVariant();
        const bool timeKnown = timePos.isValid() && !timePos.isNull() && timePos.toDouble() > 0.5;
        // Left in its last seconds, a video is kept as watched: it opens
        // from its start again, as on YouTube (it ended at once otherwise).
        const double runs = m_mpv.property("duration").toDouble();
        const double kept = timeKnown && runs > 30 && timePos.toDouble() > runs - 10 ? 0.0 : timePos.toDouble();
        if (timeKnown && m_mpv.property("path").toString() == m_lastPath) {
            m_lastPos = kept;
            m_lastWasVideo = !m_mpv.property("user-data/ghost/audio").toBool() && !m_mpv.property("user-data/ghost/live").toBool();
        }
        if (!m_frameWaitPath.isEmpty() && name == "time-pos" && timePos.isValid() && !timePos.isNull() &&
            m_mpv.property("path").toString() == m_frameWaitPath && m_mpv.property("video-params/aspect").isValid()) {
            m_frameWaitPath.clear();   // its first frame is up
            schedulePlace();
        }
        if (name == "time-pos" && timeKnown)
            prepareNextVideo();
        if (name == "path") {
            const QString path = m_mpv.property("path").toString();
            // Another video in the app: its thumbnail until its first frame.
            if (!path.isEmpty() && path != m_lastPath && m_mpvEmbedded && !m_videoPage->listenOnly() &&
                !m_mpv.property("user-data/ghost/audio").toBool() && !path.endsWith(QLatin1String(".m3u"), Qt::CaseInsensitive)) {
                m_frameWaitPath = path;
                m_videoPage->setStill(waitingCover());
                QTimer::singleShot(8000, this, [this, path] {
                    if (m_frameWaitPath == path) {
                        m_frameWaitPath.clear();
                        schedulePlace();
                    }
                });
                schedulePlace();
            }
            if (!path.isEmpty() && path != m_lastPath) {
                m_videoPage->clearTimes();
                if (!m_lastPath.isEmpty())
                    m_videoSeconds.insert(m_lastPath, m_lastPos);
                // Left for another: its place now, not at the last
                // save (every ten seconds).
                if (const QString left = youtube::videoId(m_lastPath);
                    m_lastPos > 5 && m_lastWasVideo && !left.isEmpty() && m_resolver.durationFor(left) > 60)
                    rememberWatched(left, m_lastPos / m_resolver.durationFor(left));
                m_lastPath = path;
                m_lastPos = 0;
                // Another video on the video page is another place.
                if (m_pages->currentWidget() == m_videoPage)
                    m_visitSoon.start();
            }
        }
        // The tab that plays keeps its second, for when it is left.
        if (timeKnown && m_tabStrip->current >= 0) {
            VideoTab &tab = m_tabStrip->tabs[m_tabStrip->current];
            if (tab.target == m_mpv.property("path").toString())
                tab.seconds = kept;
        }
        if (name == "path" || name == "user-data/ghost/audio" || name == "media-title" ||
            name == "user-data/ghost/source" || name == "metadata/by-key/uploader")
            m_tabsSoon.start();
        if (m_pages->currentWidget() == m_profileScroll) {
            if (name == "path" || name == "user-data/ghost/source" || name == "media-title" || name == "pause" ||
                name == "playlist-pos" || name == "playlist-path")
                m_profileSoon.start();
            if (name == "time-pos" || name == "duration")
                m_profilePage->setPosition(m_mpv.property("time-pos").toDouble(), m_mpv.property("duration").toDouble());
        }
        if (name == "user-data/ghost/video-on")
            songVideoChanged();
        if (name == "path" && m_findingMini && m_mpv.property("path").toString() != m_miniPath) {
            m_findingMini = false;
            m_panelSoon.start();
        }
        if (name == "metadata/by-key/uploader" && !m_mpv.property("user-data/ghost/audio").toBool()) {
            const QString source = m_mpv.property("user-data/ghost/source").toString();
            m_resolver.rememberChannel(youtube::videoId(source.isEmpty() ? m_mpv.property("path").toString() : source),
                                       m_mpv.property("metadata/by-key/uploader").toString());
        }
        // Over the picture and on the mini player, whichever page is open.
        if (name == "pause")
            m_videoPage->setPaused(m_mpv.property("pause").toBool());
        if (name == "volume" || name == "mute")
            m_videoPage->setVolume(m_mpv.shownVolume());
        if (name == "video-params/aspect")
            m_videoPage->setAspect(m_mpv.property("video-params/aspect").toDouble());
        // The video page's own controls, also over the picture in the now
        // playing view.
        if (m_pages->currentWidget() == m_videoPage || panelVideo() || m_videoPage->miniShown()) {
            if (name == "chapter-list")
                m_videoPage->setChapters(m_mpv.property("chapter-list").toList());
            if (name == "playlist-pos" || name == "playlist-count" || name == "path")
                m_videoPage->setListPlace(m_mpv.property("playlist-pos").toInt(), m_mpv.property("playlist-count").toInt());
            if (name == "time-pos" || name == "duration")
                m_videoPage->setTimes(m_mpv.property("time-pos").isValid() ? m_mpv.property("time-pos").toDouble() : -1,
                                      m_mpv.property("duration").isValid() ? m_mpv.property("duration").toDouble() : -1);
            if (name == "track-list")
                m_videoPage->setTracks(m_mpv.property("track-list").toList());
            if (name == "speed")
                m_videoPage->setSpeed(m_mpv.property("speed").toDouble());
            if (name == "ytdl-format") {
                static const QRegularExpression cap(QStringLiteral(R"(height<=(\d+))"));
                m_videoPage->setQualityCap(cap.match(m_mpv.property("ytdl-format").toString()).captured(1).toInt());
            }
        }
        // A reload at a second has started playing: later files start at 0.
        // Only once the old file has gone (time-pos unavailable in between):
        // the old one's next tick came first and put `start` back before
        // the reload, so a video changed to 720p at 3:49 began at 0:00
        // (Batin, 2026-12-11).
        if (name == "time-pos" && m_resetStart && !m_mpv.property("time-pos").isValid())
            m_resetStartReloaded = true;
        if (name == "time-pos" && m_resetStart && m_resetStartReloaded && m_mpv.property("time-pos").toDouble() > 0) {
            m_resetStart = false;
            m_mpv.setProperty("start", "none");
        }
        // ...or once another entry comes up: the one reloaded at a second
        // never played (that second past its end), and the next must not
        // start there too.
        // A list just given to mpv is at 0 (the list file itself) before it
        // is at its entry: read as another entry, that put `start` back and
        // the video began at 0:00 (tried, 2026-12-19).
        if (name == "playlist-pos" && m_resetStart) {
            const int at = m_mpv.property("playlist-pos").toInt();
            if (at == m_resetStartPos) {
                m_resetStartThere = true;
            } else if (m_resetStartThere || at > m_resetStartPos) {
                m_resetStart = false;
                m_mpv.setProperty("start", "none");
                m_startLost.start();
            }
        } else if (name == "playlist-pos" && m_startLost.isValid() && m_startSecond > 1) {
            // Back on it within seconds: opened again after a refusal.
            if (m_startLost.elapsed() > 8000) {
                m_startLost.invalidate();
            } else if (m_mpv.property("playlist-pos").toInt() == m_resetStartPos) {
                m_startLost.invalidate();
                const double second = m_startSecond;
                m_mpv.setProperty("start", QString::number(second, 'f', 1));
                armStartReset(m_resetStartPos);
                m_startSecond = second;   // it may be refused once more
            }
        }
        // mpv knows the length of what it plays; keep it for the list.
        if (name == "duration") {
            const QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString().isEmpty()
                ? m_mpv.property("path").toString() : m_mpv.property("user-data/ghost/source").toString());
            if (!m_mpv.property("user-data/ghost/live").toBool())   // a stream's is its last hour
                m_resolver.rememberDuration(id, int(m_mpv.property("duration").toDouble()));
            fillDurations();
        }
    });

    for (QAbstractScrollArea *area : {static_cast<QAbstractScrollArea *>(m_songs),
                                      static_cast<QAbstractScrollArea *>(m_libraryList),
                                      static_cast<QAbstractScrollArea *>(m_homeScroll)})
        new SmoothScroll(area);
    new SmoothScroll(m_videoPage->scrollArea());
    for (QWidget *area : m_searchPage->scrollAreas())
        new SmoothScroll(qobject_cast<QAbstractScrollArea *>(area));
    new SmoothScroll(qobject_cast<QAbstractScrollArea *>(m_panel->scrollArea()));
    m_songs->viewport()->installEventFilter(this);

    // Lists added, changed or deleted on disk show up without Refresh.
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_rescanSoon.start(); });
    m_rescanSoon.setSingleShot(true);
    m_rescanSoon.setInterval(600);
    connect(&m_rescanSoon, &QTimer::timeout, this, [this] {
        // Our own move just changed the folder, and the user may already be
        // dragging the next list; filling the panel again would drop it.
        if (QApplication::mouseButtons() != Qt::NoButton) {
            m_rescanSoon.start();
            return;
        }
        // Scanned first: a list that has just arrived in Downloads is only
        // known to the library after it.
        rescan();
        if (QSettings().value("library/autoImport").toBool())
            importStray(false);
    });

    FadingMenu::watch();
    qApp->installEventFilter(this);
    // Closing the app crashed it (GhostEngine-crash.txt, 1.6.0, twice on
    // 2026-12-02): the window's children go one by one, and a yt-dlp still
    // running for the song's details told the right panel, already gone,
    // that it had finished; the player's pipe, closed on the way out, said
    // so to slots of a window half taken apart. Before anything is taken
    // down, nothing in the app hears from those any more, and the helpers
    // still running are stopped.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        QList<QProcess *> helpers = findChildren<QProcess *>();
        helpers += m_resolver.findChildren<QProcess *>();
        helpers += m_offline.findChildren<QProcess *>();
        for (QProcess *process : std::as_const(helpers)) {
            process->disconnect();
            if (process->state() != QProcess::NotRunning)
                process->kill();
        }
        m_mpv.disconnect();
    });
    icons::setSkipSeconds(QSettings().value("playback/seekStep", 10).toInt());
    for (auto [keys, step] : {std::pair{QKeySequence::ZoomIn, 0.1}, std::pair{QKeySequence::ZoomOut, -0.1}}) {
        auto *shortcut = new QShortcut(keys, this);
        connect(shortcut, &QShortcut::activated, this, [this, step] { changeZoom(step); });
    }
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_0), this), &QShortcut::activated, this, [this] { changeZoom(0); });
    // F5 fills the YouTube Home (or the channel or chip shown) again, as in
    // a browser (Batin, 2026-12-05); on the music side, the library.
    connect(new QShortcut(QKeySequence(Qt::Key_F5), this), &QShortcut::activated, this, [this] {
        // On a lone video's page, its suggestions.
        if (m_pages->currentWidget() == m_videoPage && refreshRelated())
            return;
        if (!m_searchPage->refreshHome())
            rescan();
    });
    const qreal savedZoom = QSettings().value("window/zoom", 1.0).toReal();
    if (!qFuzzyCompare(savedZoom, 1.0))
        QTimer::singleShot(0, this, [this, savedZoom] { applyZoom(qBound(0.7, qRound(savedZoom * 10) / 10.0, 1.6)); });   // no "120%" at opening

    applyLook();
    buildTray();
    m_updates = new UpdateChecker(this);
    connect(m_updates, &UpdateChecker::finished, this, [this](bool ok) {
        const int behind = ok ? m_updates->newerCount() : 0;
        // Hidden with a right click until something newer than what was
        // hidden comes (Batin, 2026-12-18): yt-dlp changes often, and left
        // hidden for good, videos would one day stop opening for no reason
        // the user could see.
        m_updateButton->setVisible(behind > 0 && updateSignature() != QSettings().value("updates/hidden").toString());
        m_updateButton->setToolTip(behind == 1 ? T("An update is available")
                                               : T("%1 updates are available").arg(behind));
        if (!m_updateAsked)
            return;
        m_updateAsked = false;
        if (!ok)
            ghost::Box::information(this, T("Updates"), T("Couldn't check for updates. Check your connection, "
                                                      "or run update.bat in the mpv folder."));
        else
            showUpdates();
    });
    // Once a day at most, a little after opening, in the background.
    QTimer::singleShot(8000, this, [this] {
        const QDateTime last = QSettings().value("updates/checkedAt").toDateTime();
        if (!last.isValid() || last.secsTo(QDateTime::currentDateTime()) > 20 * 3600)
            checkForUpdates(false);
    });
    // A cookies.txt that YouTube has signed out says nothing until songs
    // stop opening; it was found so with every sign-in cookie gone, after a
    // day of videos that would not open (Batin, 2026-12-05). Said once a run.
    QTimer::singleShot(12000, this, [this] {
        if (mpvconf::option("ghost-cookies-browser").isEmpty() && cookiesSignedOut())
            toast(T("Your cookies.txt is signed out of YouTube: YouTube ended that session.\n"
                                 "Settings > YouTube sign-in can use your browser's sign-in instead, which doesn't run out."),
                  20000);
    });
    connect(&m_mpv, &MpvClient::fileFailed, this, &MainWindow::songFailed);
    // A song that has not opened after 20 s: when YouTube's address cannot
    // even be found, nothing would ever say so. Seen with Proton VPN on and
    // a DNS tool (the user's tunnel) sending youtube.com to its own resolver,
    // which stopped answering: every song stayed at "--:--" (2026-12-05).
    m_openingWatch.setSingleShot(true);
    m_openingWatch.setInterval(20000);
    connect(&m_openingWatch, &QTimer::timeout, this, [this] {
        if (!m_mpv.connected() || m_mpv.property("time-pos").isValid() || m_dnsWarned)
            return;
        QHostInfo::lookupHost(QStringLiteral("music.youtube.com"), this, [this](const QHostInfo &info) {
            if (info.error() == QHostInfo::NoError || m_dnsWarned)
                return;
            m_dnsWarned = true;
            playLog(QStringLiteral("music.youtube.com not resolved: %1").arg(info.errorString()));
            toast(T("YouTube can't be reached: this connection can't find its address.\n"
                                 "A VPN, or a tool that changes DNS for YouTube, is probably in the way."), 20000);
        });
    });
    connect(&m_mpv, &MpvClient::propertyChanged, this, [this](const QString &name) {
        if (name == QLatin1String("path") && !m_mpv.property("path").toString().isEmpty())
            m_openingWatch.start();
    });
    connect(&m_mpv, &MpvClient::fileLoaded, this, [this] {
        m_openingWatch.stop();
        m_dnsWarned = false;   // it works again: said again if it stops
        // Started with no sound device (a monitor's speakers asleep, a
        // headset off), mpv plays into nothing rather than ending every song
        // at once (--audio-fallback-to-null), and keeps that for the songs
        // after. Each new song asks for the real device again (2026-11-11).
        if (m_mpv.property("current-ao").toString() == QLatin1String("null"))
            m_mpv.command({"ao-reload"});
        m_failedSongs.clear();
        if (m_failNoticeShown && m_toast)
            m_toast->hide();
        m_failNoticeShown = false;
    });
    connect(&m_mpv, &MpvClient::connectionChanged, this, [this](bool on) {
        schedulePlace();
        if (!on) {
            m_mpvEmbedded = false;
            m_failedSongs.clear();   // the next mpv numbers its entries anew
            // Nothing plays: no tab is what plays.
            if (m_tabStrip && m_tabStrip->current >= 0 && !m_restartPlay) {
                m_tabStrip->current = -1;
                tabsChanged();
            }
            if (m_restartPlay) {
                const QueuedPlay q = *m_restartPlay;
                m_restartPlay.reset();
                QTimer::singleShot(200, this, [this, q] { play(q.path, q.shuffle, q.startAt, q.order); });
            }
            return;
        }
        playLog(QStringLiteral("mpv answered (pid %1)").arg(m_launchPid));
        m_launchPid = 0;
        // A new mpv numbers its entries from 1 again: what the queue knew
        // of the last one's would match the wrong songs.
        m_queueIds.clear();
        m_knownIds.clear();
        m_queuePending.clear();
        m_autoplayTitles.clear();
        m_autoplayFor.clear();
        m_mpvEmbedded = m_launching.isValid() && m_launchEmbedded;
        m_keepAspect = -1;
        sendWindowChoice();
        m_lastKindVideo = false;
        // Listening only goes on in a new mpv too.
        if (m_videoPage->listenOnly())
            m_mpv.setProperty("user-data/ghost/listen-only", true);
        m_launching.invalidate();
        // A Play pressed while mpv was starting goes to it now.
        if (m_queuedPlay) {
            const QueuedPlay q = *m_queuedPlay;
            m_queuedPlay.reset();
            m_startSeconds = q.seconds;
            play(q.path, q.shuffle, q.startAt, q.order);
        }
        // Once mpv has said which process it is, any other mpv this app
        // started (two Plays before the first one answered, in an older
        // build) is closed.
        QTimer::singleShot(1500, this, [this] { closeExtraPlayers(false); });
    });
    for (const QString &folder : QSettings().value("library/openFolders").toStringList())
        m_openFolders.insert(folder);
    if (QSettings().value("library/dense").toBool())
        setLibraryDense(true);
    rescan();
    showHome();
    QTimer::singleShot(800, this, [this] { importStray(true); });
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Kept running in the tray (Settings off by default): the window goes,
    // the music does not.
    if (!m_quitting && m_tray && QSettings().value("tray/keepRunning", false).toBool()) {
        hide();
        event->ignore();
        return;
    }
    saveResume();   // before mpv goes
    m_card.close();
    if (m_mpv.connected()) {   // one that plays on gets its card from ghost_rpc.py, if it can
        m_mpv.setProperty("user-data/ghost/app-card", false);
        m_mpv.flush();
    }
    if (m_mpvEmbedded && m_mpv.connected()) {
        m_mpv.command({"quit"});
        m_mpv.flush();
    }
    if (!QSettings().value("player/window", false).toBool() && m_mpv.connected() &&
        m_mpv.property("user-data/ghost/audio").toBool()) {
        m_mpv.command({"quit"});
        m_mpv.flush();
        closeExtraPlayers(true);
    }
    QSettings settings;
    if (!m_videoFull)   // the place it had before is kept
        keepGeometry();
    settings.setValue("window/split", m_split->saveState());
    settings.setValue("window/panelSplit", m_rightSplit->saveState());
    QMainWindow::closeEvent(event);
    if (m_tray)
        m_tray->hide();
    // The tray keeps Qt from quitting on the last window by itself.
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}

void MainWindow::quitForReal()
{
    m_quitting = true;
    close();
}

// -- window chrome -----------------------------------------------------------

bool MainWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
{
    MSG *msg = static_cast<MSG *>(message);
    if (m_media && m_media->handle(message)) {
        *result = 0;
        return true;
    }
    if (msg->message == WM_NCCALCSIZE && msg->wParam == TRUE) {
        // The whole window is client area. Maximised, Windows still puts the
        // invisible resize border outside the screen; take it back in.
        if (IsZoomed(msg->hwnd) && !m_videoFull) {
            // Its normal place, before Qt hears of it and writes its own over
            // it (see keepNormalPlaceOnScreen).
            WINDOWPLACEMENT wp{sizeof(wp)};
            if (!m_wasZoomed && GetWindowPlacement(msg->hwnd, &wp)) {
                const RECT &r = wp.rcNormalPosition;
                m_normalTold = QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
            }
            auto *params = reinterpret_cast<NCCALCSIZE_PARAMS *>(msg->lParam);
            const int frame = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
            params->rgrc[0].left += frame;
            params->rgrc[0].top += frame;
            params->rgrc[0].right -= frame;
            params->rgrc[0].bottom -= frame;
        }
        m_wasZoomed = IsZoomed(msg->hwnd);
        *result = 0;
        return true;
    }
    // About to be sized: the picture is taken now, while all is in its place.
    // Told only after it, the page had been laid out anew, and parts of it, or
    // the desktop, were in the frame held (Batin, 2026-12-28).
    if (msg->message == WM_WINDOWPOSCHANGING && !m_surfaceDrag && m_pressedStill.isNull() && !IsIconic(msg->hwnd) &&
        m_videoPage && videoShowing()) {
        const auto *to = reinterpret_cast<const WINDOWPOS *>(msg->lParam);
        RECT now{};
        GetWindowRect(msg->hwnd, &now);
        if (!(to->flags & SWP_NOSIZE) && (to->cx != now.right - now.left || to->cy != now.bottom - now.top)) {
            m_pressedStill = grabStill();
            QTimer::singleShot(300, this, [this] { m_pressedStill = QPixmap(); });   // not for a later one
        }
    }
    // Full screen is the whole screen. Windows counts a window's kept place
    // from the work area's corner: put back at it, with the taskbar on the
    // left, the window came out moved by the taskbar's width, part of the
    // video off the screen (Batin, 2026-12-28). Whoever asks for another
    // place, it is that screen's.
    if (msg->message == WM_WINDOWPOSCHANGING && m_videoFull && m_fullSettled && !IsIconic(msg->hwnd)) {
        auto *to = reinterpret_cast<WINDOWPOS *>(msg->lParam);
        RECT now{};
        GetWindowRect(msg->hwnd, &now);
        const bool stays = to->flags & SWP_NOMOVE, same = to->flags & SWP_NOSIZE;
        RECT want{stays ? now.left : to->x, stays ? now.top : to->y, 0, 0};
        want.right = want.left + (same ? now.right - now.left : to->cx);
        want.bottom = want.top + (same ? now.bottom - now.top : to->cy);
        MONITORINFO screen{sizeof(screen)};
        const HMONITOR on = MonitorFromRect(&want, MONITOR_DEFAULTTONULL);   // none: being minimised
        if (!(stays && same) && on && GetMonitorInfo(on, &screen) && !EqualRect(&want, &screen.rcMonitor)) {
            to->x = screen.rcMonitor.left;
            to->y = screen.rcMonitor.top;
            to->cx = screen.rcMonitor.right - screen.rcMonitor.left;
            to->cy = screen.rcMonitor.bottom - screen.rcMonitor.top;
            to->flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
        }
    }
    if (msg->message == WM_NCHITTEST) {
        // Qt's own DPI handling, as in Elite: Windows' raw pixels drift on a
        // scaled laptop screen.
        const QPoint pos = mapFromGlobal(QCursor::pos());
        if (!isMaximized()) {
            const int w = width(), h = height(), m = 6;
            const bool l = pos.x() < m, r = pos.x() > w - m, t = pos.y() < m, b = pos.y() > h - m;
            if (l && t) { *result = HTTOPLEFT; return true; }
            if (r && t) { *result = HTTOPRIGHT; return true; }
            if (l && b) { *result = HTBOTTOMLEFT; return true; }
            if (r && b) { *result = HTBOTTOMRIGHT; return true; }
            if (l) { *result = HTLEFT; return true; }
            if (r) { *result = HTRIGHT; return true; }
            if (t) { *result = HTTOP; return true; }
            if (b) { *result = HTBOTTOM; return true; }
        }
        if (pos.y() < kTopBar) {
            // Buttons and the search box in the strip stay clickable; the rest
            // of it is the title bar Windows drags, snaps and double-clicks.
            QWidget *child = childAt(pos);
            for (QWidget *w = child; w; w = w->parentWidget())
                if (m_chromeButtons.contains(w))
                    return QMainWindow::nativeEvent(eventType, message, result);
            *result = HTCAPTION;
            return true;
        }
    }
    return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::WindowStateChange && m_maxButton)
        m_maxButton->setText(QString(isMaximized() ? kIconRestore : kIconMax));
    if (event->type() == QEvent::WindowStateChange) {
        schedulePlace();   // the windows over the picture go and come with it
        QTimer::singleShot(0, this, [this] {
            keepNormalPlaceOnScreen();
            keepFrameStyle();
        });
    }
    // Brought up from the taskbar, Windows gives the keys back to the window
    // that last had them, which can be mpv's inside the picture: Space and
    // the other keys then went to mpv instead of here.
    if (event->type() == QEvent::ActivationChange && isActiveWindow())
        QTimer::singleShot(0, this, [this] {
            const HWND focus = GetFocus();
            DWORD pid = 0;
            if (focus)
                GetWindowThreadProcessId(focus, &pid);
            if (!focus || pid != GetCurrentProcessId())
                SetFocus(reinterpret_cast<HWND>(winId()));
        });
    QMainWindow::changeEvent(event);
}

QWidget *MainWindow::buildTopBar()
{
    m_backButton = glyphButton(QChar(0xE76B), T("Go back (Alt+Left)"), "pill");
    m_forwardButton = glyphButton(QChar(0xE76C), T("Go forward (Alt+Right)"), "pill");
    connect(m_backButton, &QPushButton::clicked, this, [this] { goHistory(false); });
    // Right-click: the places before (or after), newest first, as a
    // browser's Back and Forward (Batin, 2026-12-11).
    for (QPushButton *b : {m_backButton, m_forwardButton}) {
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(b, &QPushButton::customContextMenuRequested, this,
                [this, b](const QPoint &at) { historyMenu(b == m_forwardButton, b->mapToGlobal(at)); });
    }
    connect(m_forwardButton, &QPushButton::clicked, this, [this] { goHistory(true); });
    m_backButton->setEnabled(false);
    m_forwardButton->setEnabled(false);
    auto *home = glyphButton(kIconHome, T("Home"), "pill");
    connect(home, &QPushButton::clicked, this, &MainWindow::showHome);
    // YouTube: its own home and search, every video and not only music.
    auto *youtube = glyphButton(QChar(0xE714), T("YouTube layout (click again for music)"), "pill");
    m_youtubeButton = youtube;
    connect(youtube, &QPushButton::clicked, this, [this] { setYouTubeLayout(!m_youtubeLayout, true); });
    m_profileButton = new QPushButton;
    m_profileButton->setObjectName("profileButton");
    m_profileButton->setToolTip(T("Profile"));
    m_profileButton->setCursor(Qt::PointingHandCursor);
    m_profileButton->setFixedSize(36, 36);
    m_profileButton->setIconSize(QSize(28, 28));
    connect(m_profileButton, &QPushButton::clicked, this, &MainWindow::showProfile);
    // Right-clicked: the profile's menu, with the private session.
    m_profileButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_profileButton, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        FadingMenu menu(this);
        menu.addAction(T("Profile"), this, &MainWindow::showProfile);
        QAction *priv = menu.addAction(T("Private session"), this, [this](bool on) { setPrivateSession(on); });
        priv->setCheckable(true);
        priv->setChecked(m_private);
        priv->setToolTip(T("Nothing goes to your history, top songs or Discord until you turn it off or close the app"));
        menu.exec(m_profileButton->mapToGlobal(pos));
    });

    m_search = new QLineEdit;
    m_search->setObjectName("topSearch");
    m_search->setPlaceholderText(T("What do you want to play?"));
    // A magnifier at the start, as Spotify's box has: without it the box
    // read as an empty strip and the search went unnoticed.
    {
        auto *glass = m_search->addAction(QIcon(), QLineEdit::LeadingPosition);
        const auto paintGlass = [glass] {
            QPixmap pixmap(32, 32);
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::TextAntialiasing);
            QFont font(QStringLiteral("Segoe Fluent Icons"));
            font.setPixelSize(20);
            painter.setFont(font);
            painter.setPen(theme::c().dim);
            painter.drawText(pixmap.rect(), Qt::AlignCenter, QString(QChar(0xE721)));
            glass->setIcon(QIcon(pixmap));
        };
        paintGlass();
        theme::whenChanged(m_search, paintGlass);
    }
    m_search->setToolTip(T("Songs, videos and playlists on YouTube Music, with your own lists that match on top. "
                         "A YouTube playlist link opens that playlist."));
    m_search->setClearButtonEnabled(true);
    m_search->setFixedWidth(360);
    // YouTube Music is asked once typing pauses, or at once with Enter.
    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(450);
    connect(&m_searchTimer, &QTimer::timeout, this, &MainWindow::runSearch);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (text.trimmed().isEmpty())
            runSearch();
        else
            m_searchTimer.start();
    });
    connect(m_search, &QLineEdit::returnPressed, this, [this] {
        m_searchTimer.stop();
        runSearch();
    });

    auto *minimize = glyphButton(kIconMin, T("Minimize"), "chrome");
    m_maxButton = glyphButton(kIconMax, T("Maximize"), "chrome");
    auto *close = glyphButton(kIconClose, T("Close"), "chromeClose");
    auto *gear = glyphButton(QChar(0xE713), T("Settings"), "pill");
    m_gearButton = gear;
    connect(gear, &QPushButton::clicked, this, &MainWindow::showSettings);
    // Only there while something is behind, in the accent colour: noticed,
    // never in the way, and nothing opens by itself.
    m_updateButton = glyphButton(QChar(0xE896), T("Updates are available"), "pill");
    theme::style(m_updateButton, QStringLiteral("color: @accentText;"));
    m_updateButton->hide();
    connect(m_updateButton, &QPushButton::clicked, this, &MainWindow::showUpdates);
    m_updateButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_updateButton, &QWidget::customContextMenuRequested, this, [this](const QPoint &at) {
        FadingMenu menu(this);
        menu.addAction(T("Hide this update"), this, [this] {
            QSettings().setValue("updates/hidden", updateSignature());
            m_updateButton->hide();
            toast(T("Hidden until the next new version. Settings > Updates still has it."));
        });
        menu.addSeparator();
        menu.addAction(T("You can always open it in Settings"))->setEnabled(false);
        menu.addAction(T("The next new version shows this button again"))->setEnabled(false);
        menu.exec(m_updateButton->mapToGlobal(at));
    });
    connect(minimize, &QPushButton::clicked, this, &MainWindow::showMinimized);
    // Through Windows itself rather than Qt's showMaximized(): Qt resizes a
    // frameless window to the screen, so Windows took the full size for the
    // normal one, and dragging the window off maximised kept it full size.
    connect(m_maxButton, &QPushButton::clicked, this, [this] {
        HWND hwnd = reinterpret_cast<HWND>(winId());
        ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
    });
    connect(close, &QPushButton::clicked, this, &MainWindow::close);
    m_chromeButtons = {m_backButton, m_forwardButton, m_profileButton, home, youtube, m_search, m_updateButton, gear, minimize, m_maxButton, close};

    m_topBar = new QWidget;
    m_topBar->setObjectName("topBar");
    m_topBar->setAttribute(Qt::WA_StyledBackground);
    m_topBar->setFixedHeight(kTopBar);
    auto *row = new QHBoxLayout(m_topBar);
    row->setContentsMargins(8, 0, 0, 0);
    row->setSpacing(8);
    row->addWidget(m_backButton);
    row->addWidget(m_forwardButton);
    row->addWidget(home);
    row->addWidget(youtube);
    m_searchButton = glyphButton(QChar(0xE721), T("Search"), "pill");
    connect(m_searchButton, &QPushButton::clicked, this, &MainWindow::openSearch);
    m_chromeButtons << m_searchButton;   // clicked, not a place to drag the window by
    row->addWidget(m_searchButton);
    row->addWidget(m_search);
    // The tabs after the search, the island centred in what is left.
    m_tabStrip = new TabStrip;
    m_tabStrip->hide();
    m_tabStrip->cover = [this](const QString &id) { return m_covers.get(id, ThumbnailCache::Size::Card); };
    m_tabStrip->onPick = [this](int i) { pickTab(i); };
    m_tabStrip->onClose = [this](int i) { closeTab(i); };
    m_tabStrip->onMenu = [this](int i, const QPoint &at) { tabMenu(i, at); };
    m_tabStrip->onMore = [this](const QPoint &at) { showAllTabs(at); };
    m_chromeButtons << m_tabStrip;   // clicked, not a place to drag the window by
    connect(&m_covers, &ThumbnailCache::ready, this, [this](const QString &id) {
        if (m_videoPage->upNextShown())
            for (const UpNext &next : std::as_const(m_upNext))
                if (idForTarget(next.target) == id)
                    m_videoPage->setUpNextCover(id, m_covers.get(id, ThumbnailCache::Size::Hero));
    });
    connect(&m_covers, &ThumbnailCache::ready, m_tabStrip, [this](const QString &id) {
        m_tabStrip->update();
        if (m_videoPage && m_videoPage->coverShown() && id == m_coverId)
            m_videoPage->setCover(true, m_covers.get(id, ThumbnailCache::Size::Hero));
    });
    // A moment after mpv's properties change, once they agree with each
    // other (the list's kind can come after the entry's path).
    m_tabsSoon.setSingleShot(true);
    m_tabsSoon.setInterval(400);
    connect(&m_tabsSoon, &QTimer::timeout, this, &MainWindow::syncTabs);
    {
        // Kept from the last time, none of them loaded (Settings > Remember
        // last tabs, on unless turned off).
        const QJsonArray saved = QSettings().value("youtube/rememberTabs", true).toBool()
            ? QJsonDocument::fromJson(QSettings().value("youtube/tabs").toByteArray()).array() : QJsonArray();
        for (const QJsonValue &v : saved) {
            const QJsonObject o = v.toObject();
            VideoTab t{o.value("target").toString(), o.value("id").toString(), o.value("title").toString(),
                       o.value("channel").toString(), o.value("list").toString(), o.value("seconds").toDouble()};
            if (!t.target.isEmpty())
                m_tabStrip->tabs << t;
        }
        m_tabStrip->changed();
        // Shown once the layout is known (they were loaded and never shown,
        // Batin, 2026-11-20).
        QTimer::singleShot(0, this, [this] { tabsChanged(); });
    }
    row->addWidget(m_tabStrip, 3);
    row->addStretch(2);
    row->addWidget(m_updateButton);
    // New videos of the channels whose bell is on (Batin, 2026-11-21), where
    // the profile was on the YouTube side; a red dot while some are unread.
    m_bellButton = glyphButton(QChar(0xEA8F), T("Notifications"), "pill");
    m_bellDot = new QLabel(m_bellButton);
    m_bellDot->setFixedSize(8, 8);
    m_bellDot->setStyleSheet(QStringLiteral("background: #ff4d4d; border-radius: 4px;"));
    m_bellDot->move(m_bellButton->sizeHint().width() - 13, 5);
    m_bellDot->hide();
    m_bellButton->hide();   // shown by the YouTube layout (it was on the music side too, seen in Sandbox)
    connect(m_bellButton, &QPushButton::clicked, this, &MainWindow::showNotifications);
    m_chromeButtons << m_bellButton;   // clicked, not a place to drag the window by
    row->addWidget(m_bellButton);
    row->addWidget(m_profileButton);
    row->addWidget(gear);
    row->addSpacing(10);
    row->addWidget(minimize);
    row->addWidget(m_maxButton);
    row->addWidget(close);
    return m_topBar;
}

// -- library panel -----------------------------------------------------------

QWidget *MainWindow::buildLibrary()
{
    m_libraryTitle = new QLabel(T("Your Library"));
    m_libraryTitle->setObjectName("panelTitle");
    // Cut short with "..." rather than running under the buttons beside it.
    m_libraryTitle->setMinimumWidth(0);
    m_libraryTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_collapse = glyphButton(kIconCollapse, T("Collapse library"));
    connect(m_collapse, &QPushButton::clicked, this, [this] {
        const bool compact = !m_compact;
        m_unfoldTo = 0;
        const int left = compact ? compactWidth() : qRound(300 * theme::zoom());
        const QList<int> before = m_split->sizes();
        // Nothing is drawn until it is settled: in a small window the library
        // opened as far as the page let it (a strip of covers) for a frame
        // and folded back, a flick (Batın, 2026-11-11).
        setUpdatesEnabled(false);
        // Room made first: in a small window the page and the now playing
        // view kept the library at its covers-only width, and it was drawn
        // as the full panel squeezed into that.
        m_libraryWanted = left;
        updatePanelVisibility();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        setUpdatesEnabled(true);
        openLeftPanel(left, !compact, [this, compact, before](int got) {
            setUpdatesEnabled(false);
            m_libraryWanted = -1;
            if (!compact && got < compactBelow()) {
                // Still no room: back as it was, with a word why.
                m_split->setSizes(before);
                updatePanelVisibility();
                toast(T("Make the window wider to open the library"));
            } else {
                setLibraryCompact(got < compactBelow());
            }
            setUpdatesEnabled(true);
        });
    });
    auto *add = glyphButton(kIconAdd, T("New folder, add a folder, refresh"));
    m_addButton = add;
    connect(add, &QPushButton::clicked, this, [this, add] { showLibraryMenu(add->mapToGlobal(QPoint(0, add->height()))); });
    // Covers or one line per list, as Spotify's "Compact" view.
    m_viewToggle = glyphButton(kIconDense, T("Compact list"));
    connect(m_viewToggle, &QPushButton::clicked, this, [this] { setLibraryDense(!m_rowDelegate->dense()); });

    // The library's own search, apart from the top box (Batın, 2026-11-06),
    // as Spotify's "Search in Your Library": a magnifier that opens a box
    // under the title; it filters only this panel.
    m_libraryFind = glyphButton(QChar(0xE721), T("Search in Your Library"));
    m_librarySearch = new QLineEdit;
    m_librarySearch->setObjectName("songSearch");
    m_librarySearch->setPlaceholderText(T("Search in Your Library"));
    m_librarySearch->setClearButtonEnabled(true);
    m_librarySearch->hide();
    m_librarySearch->installEventFilter(this);
    connect(m_librarySearch, &QLineEdit::textChanged, this, &MainWindow::refill);
    // Opens it; it closes with Esc or when left empty (a toggle here met
    // the box closing itself as the click took the focus away).
    connect(m_libraryFind, &QPushButton::clicked, this, [this] {
        m_librarySearch->show();
        m_librarySearch->setFocus();
    });

    m_libraryHead = new QWidget;
    auto *head = new QHBoxLayout(m_libraryHead);
    head->setContentsMargins(0, 0, 0, 0);
    head->addWidget(m_collapse);
    head->addWidget(m_libraryTitle, 1);
    head->addWidget(m_libraryFind);
    head->addWidget(m_viewToggle);
    head->addWidget(add);

    m_chips = new QButtonGroup(this);
    m_chipRow = new QWidget;
    auto *chips = new QHBoxLayout(m_chipRow);
    chips->setContentsMargins(0, 0, 0, 0);
    chips->setSpacing(6);
    int id = 0;
    for (const char *label : {"All", "Songs", "Downloaded", "Imported"}) {
        auto *chip = new QPushButton(T(label));
        chip->setObjectName("chip");
        chip->setCheckable(true);
        chip->setChecked(id == 0);
        chip->setCursor(Qt::PointingHandCursor);
        m_chips->addButton(chip, id++);
        chips->addWidget(chip);
    }
    chips->addStretch();
    connect(m_chips, &QButtonGroup::idClicked, this, [this](int which) {
        m_filter = static_cast<Filter>(which);
        refill();
    });

    auto *library = new LibraryList;
    library->onDrop = [this](const QStringList &moving, const QString &target, int position) {
        libraryDrop(moving, target, position);
    };
    library->setDragDropMode(QAbstractItemView::InternalMove);
    library->setDefaultDropAction(Qt::MoveAction);
    library->setDropIndicatorShown(true);
    m_libraryList = library;
    m_libraryList->setObjectName("library");
    m_libraryList->setMouseTracking(true);
    m_libraryList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    // Names are cut with "..." to the panel's width: nothing to scroll
    // sideways, and the two bars' meeting corner showed as a black square.
    m_libraryList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_libraryList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_libraryEmpty = new QLabel;
    m_libraryEmpty->setObjectName("statLabel");
    m_libraryEmpty->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_libraryEmpty->setWordWrap(true);
    m_libraryEmpty->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_libraryEmpty->hide();
    auto *emptyLayout = new QVBoxLayout(m_libraryList->viewport());
    emptyLayout->setContentsMargins(12, 24, 12, 0);
    emptyLayout->addWidget(m_libraryEmpty);
    emptyLayout->addStretch();
    m_rowDelegate = new tiles::RowDelegate([this](const QModelIndex &index) {
        return coversFor(index.data(tiles::kIndexRole).toInt());
    }, m_libraryList);
    m_libraryList->setItemDelegate(m_rowDelegate);
    connect(m_libraryList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        const QString folder = item->data(tiles::kFolderRole).toString();
        if (folder.isEmpty()) {
            openPlaylist(item->data(tiles::kIndexRole).toInt());
            // Found by a song in it: open on that song, the rest filtered out.
            const QString match = item->data(tiles::kMatchRole).toString();
            if (!match.isEmpty())
                m_songSearch->setText(match);
            return;
        }
        // A folder opens and closes in place. A double-click arrives as a
        // second click too; it must not close what the first one opened.
        if (folder == m_lastToggled && m_toggleClock.isValid() &&
            m_toggleClock.elapsed() < QApplication::doubleClickInterval())
            return;
        m_lastToggled = folder;
        m_toggleClock.start();
        if (m_openFolders.contains(folder))
            m_openFolders.remove(folder);
        else
            m_openFolders.insert(folder);
        saveOpenFolders();
        refill();
    });
    connect(m_libraryList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (!item->data(tiles::kFolderRole).toString().isEmpty())
            return;
        const auto &all = m_library.playlists();
        const int i = item->data(tiles::kIndexRole).toInt();
        playLog(QStringLiteral("double-click on library row %1").arg(i));
        if (i >= 0 && i < all.size())
            play(all[i].path);
    });
    connect(m_libraryList, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_libraryList->itemAt(pos);
        if (!item)
            return;
        const QString folder = item->data(tiles::kFolderRole).toString();
        if (!folder.isEmpty()) {
            FadingMenu menu(this);
            const QString folderKey = item->data(tiles::kKeyRole).toString();
            menu.addAction(item->data(tiles::kPinnedRole).toBool() ? T("Unpin folder") : T("Pin folder"), this,
                           [this, folderKey] { togglePin(folderKey); });
            menu.addAction(T("New playlist here..."), this, [this, folder] { newPlaylist(folder); });
            menu.addAction(T("Rename folder"), this, [this, folder] { renameFolder(folder); });
            menu.addAction(T("Show in folder"), this, [folder] {
                QProcess::startDetached("explorer.exe", {QDir::toNativeSeparators(Library::homeFolder() + '/' + folder)});
            });
            menu.addSeparator();
            menu.addAction(T("Delete folder (keeps its playlists)"), this, [this, folder] { deleteFolder(folder); });
            menu.exec(m_libraryList->viewport()->mapToGlobal(pos));
            return;
        }
        showPlaylistMenu(item->data(tiles::kIndexRole).toInt(), m_libraryList->viewport()->mapToGlobal(pos));
    });

    auto *panel = new QWidget;
    panel->setObjectName("libraryPanel");
    panel->setAttribute(Qt::WA_StyledBackground);
    panel->setMinimumWidth(compactWidth());
    // Compact or not follows the panel's real width, judged whenever it
    // changes: read in the constructor it was not laid out yet, looked
    // narrow, and the panel opened compact at full width.
    panel->installEventFilter(this);
    m_libraryPanel = panel;
    auto *box = new QVBoxLayout(panel);
    box->setContentsMargins(10, 14, 6, 10);
    box->setSpacing(10);
    box->addWidget(m_libraryHead);
    box->addWidget(m_librarySearch);
    box->addWidget(m_chipRow);
    box->addWidget(m_libraryList, 1);
    return panel;
}

void MainWindow::showPlaylistMenu(int index, const QPoint &at)
{
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    const Playlist list = all[index];
    const QString path = list.path;
    FadingMenu menu(this);
    menu.addAction(T("Play"), this, [this, path] { play(path); });
    menu.addAction(T("Shuffle"), this, [this, path] { play(path, true); });
    const QString listKey = QFileInfo(path).fileName();
    menu.addSeparator();
    menu.addAction(QSettings().value("library/pinned").toStringList().contains(listKey) ? T("Unpin playlist") : T("Pin playlist"), this,
                   [this, listKey] { togglePin(listKey); });
    // Only lists in the library proper go into its folders; one in
    // Downloads or an added folder is imported first.
    const QString home = Library::homeFolder();
    const QString dir = QDir::cleanPath(QFileInfo(path).absolutePath());
    if (dir.compare(home, Qt::CaseInsensitive) == 0 || dir.startsWith(home + '/', Qt::CaseInsensitive)) {
        QMenu *into = menu.addFading(T("Move to folder"));
        for (const QString &f : m_library.subfolders())
            if (f != list.folder)
                into->addAction(f, this, [this, path, f] { moveToFolder(path, f); });
        if (!into->isEmpty())
            into->addSeparator();
        into->addAction(T("New folder..."), this, [this, path] { newFolder(path); });
        if (!list.folder.isEmpty())
            menu.addAction(T("Take out of \"") + list.folder + "\"", this, [this, path] { moveToFolder(path, QString()); });
    }
    menu.addAction(T("Rename"), this, [this, index] { renamePlaylist(index); });
    menu.addAction(T("Change cover..."), this, [this, index] { chooseCover(index); });
    const QString colorKey = "headerColor/" + QFileInfo(path).fileName();
    menu.addAction(T("Header colour..."), this, [this, index, colorKey] {
        // From the colour the header shows (the cover's when none was chosen,
        // not the accent: Batin, 2026-12-06), and the open list's header
        // follows the pick as it is made; Cancel puts it back.
        const QColor saved = QSettings().value(colorKey).value<QColor>();
        const QColor start = saved.isValid() ? saved
                                             : listheader::coverTint(coversFor(index), m_library.playlists().value(index).name);
        auto *header = static_cast<PlaylistHeader *>(m_playlistCover);
        const bool live = index == m_open;
        const QColor picked = ghost::getColor(start, this, T("Header colour"), [header, live](const QColor &c) {
            if (live)
                header->setTint(c);
        });
        if (!picked.isValid()) {
            if (live)
                header->setTint(saved);
            return;
        }
        QSettings().setValue(colorKey, picked);
        if (index == m_open)
            static_cast<PlaylistHeader *>(m_playlistCover)->setTint(picked);
    });
    if (QSettings().contains(colorKey))
        menu.addAction(T("Header colour from the cover"), this, [this, index, colorKey] {
            QSettings().remove(colorKey);
            if (index == m_open)
                static_cast<PlaylistHeader *>(m_playlistCover)->setTint(QColor());
        });
    if (QFileInfo::exists(customCoverPath(path)))
        menu.addAction(T("Remove custom image"), this, [this, index] { removeCover(index); });
    if (list.audio || m_offline.isMarked(path))
        menu.addAction(m_offline.isMarked(path) ? T("Remove download") : T("Download"), this, [this, index] { toggleDownload(index); });
    menu.addAction(all[index].description.isEmpty() ? T("Add a description...") : T("Edit description..."), this,
                   [this, index] { editDescription(index); });
    menu.addAction(T("Share"), this, [this, index] { shareList(index); });
    menu.addAction(T("Export a copy..."), this, [this, index] { exportPlaylist(index); });
    menu.addAction(T("Export as text for Spotify..."), this, [this, index] { exportPlaylistText(index); });
    menu.addAction(T("Show in folder"), this, [path] {
        QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(path)});
    });
    menu.addSeparator();
    menu.addAction(T("Delete"), this, [this, index] { deletePlaylist(index); });
    menu.exec(at);
}

void MainWindow::setLibraryCompact(bool compact)
{
    m_compact = compact;
    m_libraryTitle->setVisible(!compact);
    m_chipRow->setVisible(!compact);
    m_addButton->setVisible(!compact);
    m_viewToggle->setVisible(!compact);
    m_libraryFind->setVisible(!compact);
    if (compact) {
        m_librarySearch->clear();
        m_librarySearch->hide();
    }
    m_collapse->setText(QString(compact ? kIconExpand : kIconCollapse));
    m_collapse->setToolTip(compact ? T("Expand library") : T("Collapse library"));
    m_rowDelegate->setCompact(compact);
    // The video page's cinema is its own button's now (Batin, 2026-11-21),
    // not the library's folding.
    // A scroll bar in a cover-wide panel would cut the covers off.
    m_libraryList->setVerticalScrollBarPolicy(compact ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    m_libraryList->doItemsLayout();
    // Rows are wider than the panel while it is dragged from covers-only to
    // full and back, and the list had scrolled sideways with them: the covers
    // stood cut off at the panel's left edge.
    m_libraryList->horizontalScrollBar()->setValue(0);
}

void MainWindow::showLibraryMenu(const QPoint &at)
{
    FadingMenu menu(this);
    menu.addAction(T("New playlist..."), this, [this] { newPlaylist(); });
    menu.addAction(T("New folder..."), this, [this] { newFolder(); });
    menu.addAction(T("Import from Spotify..."), this, &MainWindow::importSpotify);
    menu.addSeparator();
    menu.addAction(T("Add a folder with playlists..."), this, &MainWindow::addFolder);
    menu.addAction(T("Refresh"), this, &MainWindow::rescan);
    menu.addSeparator();
    menu.addAction(T("Open the library folder"), this, [] {
        QProcess::startDetached("explorer.exe", {QDir::toNativeSeparators(Library::homeFolder())});
    });
    menu.exec(at);
}

void MainWindow::setLibraryDense(bool dense)
{
    m_rowDelegate->setDense(dense);
    QSettings().setValue("library/dense", dense);
    m_viewToggle->setText(QString(dense ? kIconCovers : kIconDense));
    m_viewToggle->setToolTip(dense ? T("List with covers") : T("Compact list"));
    refill();
    m_libraryList->doItemsLayout();
}

QStringList MainWindow::arranged(const QStringList &keys, const QString &level) const
{
    QSettings settings;
    const QStringList pinned = settings.value("library/pinned").toStringList();
    const QStringList placed = settings.value("library/order/" + (level.isEmpty() ? QStringLiteral("_top") : level)).toStringList();
    QStringList out, fresh, rest;
    for (const QString &k : pinned)
        if (keys.contains(k))
            out << k;
    for (const QString &k : keys)
        if (!pinned.contains(k) && !placed.contains(k))
            fresh << k;
    for (const QString &k : placed)
        if (keys.contains(k) && !pinned.contains(k))
            rest << k;
    return out + fresh + rest;
}

void MainWindow::libraryDrop(const QStringList &moving, const QString &targetKey, int position)
{
    if (moving.isEmpty())
        return;
    const auto &all = m_library.playlists();
    auto folderOf = [&](const QString &key) -> QString {
        if (key.startsWith(QStringLiteral("folder:")))
            return QString();
        for (const Playlist &p : all)
            if (QFileInfo(p.path).fileName() == key)
                return p.folder;
        return QString();
    };
    // Where the rows land: which level (the library, or a folder) and before
    // which row of it. QAbstractItemView: 0 on the item, 1 above, 2 below,
    // 3 the empty space under the rows.
    QString dest, before;
    bool atEnd = false, atStart = false;
    if (targetKey.isEmpty() || position == 3) {
        atEnd = true;
    } else if (targetKey.startsWith(QStringLiteral("folder:"))) {
        const QString folder = targetKey.mid(7);
        if (position == 0) {
            dest = folder;
            atEnd = true;
        } else if (position == 1) {
            before = targetKey;
        } else if (m_openFolders.contains(folder)) {
            dest = folder;   // just under an open folder's row: first in it
            atStart = true;
        } else {
            // After a closed folder, at the top level: before what follows it.
            QStringList top;
            for (int r = 0; r < m_libraryList->count(); ++r) {
                const auto *item = m_libraryList->item(r);
                if (!item->data(tiles::kInFolderRole).toBool())
                    top << item->data(tiles::kKeyRole).toString();
            }
            const int at = top.indexOf(targetKey);
            before = at + 1 < top.size() ? top[at + 1] : QString();
            atEnd = before.isEmpty();
        }
    } else {
        dest = folderOf(targetKey);
        before = targetKey;
        if (position == 2) {
            // After a list: before the next row of the same level.
            QStringList level;
            for (int r = 0; r < m_libraryList->count(); ++r) {
                const auto *item = m_libraryList->item(r);
                const QString k = item->data(tiles::kKeyRole).toString();
                if (item->data(tiles::kInFolderRole).toBool() == !dest.isEmpty() &&
                    (dest.isEmpty() || folderOf(k) == dest))
                    level << k;
            }
            const int at = level.indexOf(targetKey);
            before = at + 1 < level.size() ? level[at + 1] : QString();
            atEnd = before.isEmpty();
        }
    }
    if (moving.contains(before))
        return;   // dropped onto itself

    // Folders stay at the top level; lists change folder on disk first.
    QStringList placed;
    QString reopen;
    const QString openPath = m_open >= 0 ? all[m_open].path : QString();
    for (const QString &key : moving) {
        if (key.startsWith(QStringLiteral("folder:"))) {
            if (dest.isEmpty())
                placed << key;
            continue;
        }
        QString newKey = key;
        if (folderOf(key) != dest) {
            QString path;
            for (const Playlist &p : all)
                if (QFileInfo(p.path).fileName() == key)
                    path = p.path;
            const QString moved = m_library.moveToSubfolder(path, dest);
            if (moved.isEmpty())
                continue;
            movedPlayed(path, moved);
            if (path == openPath)
                reopen = moved;
            newKey = QFileInfo(moved).fileName();
            if (newKey != key)
                renameKey(key, newKey);
        }
        placed << newKey;
    }
    if (placed.isEmpty()) {
        rescan();
        return;
    }

    // The level's order as it is shown now, with the moved rows put in.
    QStringList current;
    for (int r = 0; r < m_libraryList->count(); ++r) {
        const auto *item = m_libraryList->item(r);
        const QString k = item->data(tiles::kKeyRole).toString();
        const bool inFolder = item->data(tiles::kInFolderRole).toBool();
        if (dest.isEmpty() ? !inFolder : (inFolder && folderOf(k) == dest))
            current << k;
    }
    for (const QString &k : moving)
        current.removeAll(k);
    for (const QString &k : placed)
        current.removeAll(k);
    const int at = atStart ? 0 : atEnd || before.isEmpty() ? int(current.size()) : qMax(0, int(current.indexOf(before)));
    for (int i = 0; i < placed.size(); ++i)
        current.insert(at + i, placed[i]);
    QSettings().setValue("library/order/" + (dest.isEmpty() ? QStringLiteral("_top") : dest), current);
    if (!dest.isEmpty()) {
        m_openFolders.insert(dest);
        saveOpenFolders();
    }
    if (!reopen.isEmpty())
        reopenAfter(reopen);
    else
        rescan();
}

void MainWindow::togglePin(const QString &key)
{
    QSettings settings;
    QStringList pinned = settings.value("library/pinned").toStringList();
    if (pinned.contains(key))
        pinned.removeAll(key);
    else
        pinned << key;
    settings.setValue("library/pinned", pinned);
    refill();
}

void MainWindow::renameKey(const QString &from, const QString &to)
{
    // A folder renamed, or a list moved under a new file name: its pin and
    // place go with it.
    QSettings settings;
    QStringList pinned = settings.value("library/pinned").toStringList();
    pinned.replaceInStrings(QRegularExpression("^" + QRegularExpression::escape(from) + "$"), to);
    settings.setValue("library/pinned", pinned);
    settings.beginGroup("library/order");
    for (const QString &level : settings.childKeys()) {
        QStringList order = settings.value(level).toStringList();
        order.replaceInStrings(QRegularExpression("^" + QRegularExpression::escape(from) + "$"), to);
        settings.setValue(level, order);
    }
    if (from.startsWith(QStringLiteral("folder:")) && settings.contains(from.mid(7))) {
        settings.setValue(to.mid(7), settings.value(from.mid(7)));
        settings.remove(from.mid(7));
    }
    settings.endGroup();
}

void MainWindow::saveOpenFolders()
{
    QSettings().setValue("library/openFolders", QStringList(m_openFolders.begin(), m_openFolders.end()));
}

void MainWindow::newFolder(const QString &thenMove)
{
    bool ok = false;
    const QString typed = ghost::getText(this, T("New folder"), T("Folder name:"), QLineEdit::Normal, QString(), &ok);
    const QString name = Library::cleanFolderName(typed);
    if (!ok || name.isEmpty())
        return;
    if (!m_library.subfolders().contains(name, Qt::CaseInsensitive) && !m_library.createSubfolder(name)) {
        ghost::Box::warning(this, T("New folder"), T("The folder couldn't be made."));
        return;
    }
    m_openFolders.insert(name);
    saveOpenFolders();
    if (!thenMove.isEmpty())
        moveToFolder(thenMove, name);
    else
        rescan();
}

void MainWindow::moveToFolder(const QString &path, const QString &folder)
{
    const bool wasOpen = m_open >= 0 && m_library.playlists()[m_open].path == path;
    const QString moved = m_library.moveToSubfolder(path, folder);
    if (moved.isEmpty()) {
        ghost::Box::warning(this, T("Move to folder"), T("The playlist couldn't be moved."));
        return;
    }
    movedPlayed(path, moved);
    if (wasOpen)
        reopenAfter(moved);
    else
        rescan();
}

void MainWindow::renameFolder(const QString &folder)
{
    bool ok = false;
    const QString typed = ghost::getText(this, T("Rename folder"), T("Folder name:"), QLineEdit::Normal, folder, &ok);
    const QString name = Library::cleanFolderName(typed);
    if (!ok || name.isEmpty() || name == folder)
        return;
    const QString openPath = m_open >= 0 ? m_library.playlists()[m_open].path : QString();
    if (!m_library.renameSubfolder(folder, name)) {
        ghost::Box::warning(this, T("Rename folder"), T("The folder couldn't be renamed. Is a list in it playing?"));
        return;
    }
    const QString from = Library::homeFolder() + '/' + folder + '/';
    const QString to = Library::homeFolder() + '/' + name + '/';
    for (const Playlist &p : m_library.playlists())
        if (p.folder == folder)
            movedPlayed(p.path, to + QFileInfo(p.path).fileName());
    if (m_openFolders.remove(folder))
        m_openFolders.insert(name);
    saveOpenFolders();
    renameKey(QStringLiteral("folder:") + folder, QStringLiteral("folder:") + name);
    if (openPath.startsWith(from, Qt::CaseInsensitive))
        reopenAfter(to + openPath.mid(from.size()));
    else
        rescan();
}

void MainWindow::deleteFolder(const QString &folder)
{
    if (ghost::Box::question(this, T("Delete folder"),
            T("Delete the folder \"%1\"?\n\nIts playlists stay in your library.").arg(folder)) != QMessageBox::Yes)
        return;
    const QString openPath = m_open >= 0 ? m_library.playlists()[m_open].path : QString();
    QString reopen;
    for (const Playlist &p : m_library.playlists()) {
        if (p.folder != folder)
            continue;
        const QString to = Library::homeFolder() + '/' + QFileInfo(p.path).fileName();
        movedPlayed(p.path, to);
        if (p.path == openPath)
            reopen = to;
    }
    if (!m_library.dissolveSubfolder(folder))
        ghost::Box::warning(this, T("Delete folder"),
            T("Its playlists were moved out, but the folder has other files in it, so it was left in place."));
    m_openFolders.remove(folder);
    saveOpenFolders();
    if (!reopen.isEmpty())
        reopenAfter(reopen);
    else
        rescan();
}

// -- pages ---------------------------------------------------------------------

QWidget *MainWindow::buildHome()
{
    m_greeting = new QLabel;
    m_greeting->setObjectName("pageTitle");

    m_statsRow = new QWidget;
    auto *stats = new QHBoxLayout(m_statsRow);
    stats->setContentsMargins(0, 0, 0, 0);
    stats->setSpacing(12);
    stats->addWidget(statCard(m_statLists, T("playlists")));
    stats->addWidget(statCard(m_statSongs, T("songs")));
    stats->addWidget(statCard(m_statHours, T("hours of music, roughly")));
    stats->addWidget(statCard(m_statNew, T("added this week")));

    m_recentAdded = makeShelf();
    m_recentPlayed = makeShelf();
    m_recentPlayedTitle = sectionTitle(T("Jump back in"));

    // A first start shows zeros and empty shelves, and nothing says where a
    // list comes from. The app makes them itself now (the Discord bot is
    // retired, Batın 2026-12-05): from Spotify, or song by song from the
    // search. A .m3u is still opened, for the bot's old lists.
    m_welcome = new QWidget;
    m_welcome->setObjectName("welcome");
    m_welcome->setAttribute(Qt::WA_StyledBackground);
    auto *welcomeTitle = new QLabel(T("Begin your adventure"));
    welcomeTitle->setObjectName("welcomeTitle");
    auto *welcomeText = new QLabel(
        T("Bring your playlists over from Spotify, or search for a song and start a list of your own."));
    welcomeText->setObjectName("welcomeText");
    welcomeText->setWordWrap(true);
    auto *fromSpotify = new QPushButton(T("Import from Spotify"));
    fromSpotify->setObjectName("welcomeAction");
    fromSpotify->setCursor(Qt::PointingHandCursor);
    connect(fromSpotify, &QPushButton::clicked, this, &MainWindow::importSpotify);
    auto *search = new QPushButton(T("Search"));
    search->setObjectName("videoAction");
    search->setCursor(Qt::PointingHandCursor);
    connect(search, &QPushButton::clicked, this, &MainWindow::openSearch);
    auto *openFile = new QPushButton(T("Open a .m3u"));
    openFile->setObjectName("welcomeLink");
    openFile->setCursor(Qt::PointingHandCursor);
    connect(openFile, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, T("Open a playlist"),
            QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), T("Playlists (*.m3u *.m3u8)"));
        if (!files.isEmpty())
            importFiles(files);
    });
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(10);
    buttons->addWidget(fromSpotify);
    buttons->addWidget(search);
    buttons->addStretch();
    buttons->addWidget(openFile);
    auto *welcomeBox = new QVBoxLayout(m_welcome);
    welcomeBox->setContentsMargins(22, 18, 22, 18);
    welcomeBox->setSpacing(8);
    welcomeBox->addWidget(welcomeTitle);
    welcomeBox->addWidget(welcomeText);
    welcomeBox->addSpacing(4);
    welcomeBox->addLayout(buttons);
    m_welcome->hide();

    auto *page = new QWidget;
    page->setObjectName("home");
    auto *box = new QVBoxLayout(page);
    box->setContentsMargins(28, 22, 28, 16);
    box->setSpacing(12);
    box->addWidget(m_greeting);
    box->addSpacing(4);
    box->addWidget(m_welcome);
    box->addWidget(m_statsRow);
    box->addSpacing(10);
    m_recentAddedTitle = sectionTitle(T("Recently added"));
    box->addWidget(m_recentAddedTitle);
    box->addWidget(m_recentAdded);
    box->addWidget(m_recentPlayedTitle);
    box->addWidget(m_recentPlayed);
    {
        auto *title = sectionTitle(T("New from artists you follow"));
        m_releasesTitle = title;
        m_releases = new QListWidget;
        m_releases->setObjectName("grid");
        m_releases->setViewMode(QListView::IconMode);
        m_releases->setMovement(QListView::Static);
        m_releases->setWrapping(false);
        m_releases->setFlow(QListView::LeftToRight);
        m_releases->setUniformItemSizes(true);
        m_releases->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_releases->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_releases->setFrameShape(QFrame::NoFrame);
        m_releases->setIconSize(QSize(qRound(150 * theme::zoom()), qRound(150 * theme::zoom())));
        m_releases->setGridSize(QSize(qRound(176 * theme::zoom()), qRound(214 * theme::zoom())));
        m_releases->setFixedHeight(qRound(226 * theme::zoom()));
        m_releases->setWordWrap(true);
        m_releases->setTextElideMode(Qt::ElideRight);
        m_releases->setCursor(Qt::PointingHandCursor);
        connect(m_releases, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
            const QString id = item->data(Qt::UserRole).toString();
            const QString name = item->data(Qt::UserRole + 1).toString();
            const QString cover = item->data(Qt::UserRole + 2).toString();
            m_beforeSearch = m_pages->currentWidget();
            m_pages->setCurrentWidget(m_searchPage);
            m_searchPage->openAlbum(id, name, cover);
            // Seen: it leaves the shelf.
            QSettings settings;
            QJsonArray fresh = QJsonDocument::fromJson(settings.value("music/newReleases").toByteArray()).array();
            for (int i = 0; i < fresh.size(); ++i)
                if (fresh[i].toObject().value("id").toString() == id) {
                    fresh.removeAt(i);
                    break;
                }
            settings.setValue("music/newReleases", QJsonDocument(fresh).toJson(QJsonDocument::Compact));
            showReleases();
        });
        title->hide();
        m_releases->hide();
        box->addWidget(title);
        box->addWidget(m_releases);
    }
    box->addStretch();

    auto *scroll = new QScrollArea;
    m_homeScroll = scroll;
    scroll->setWidget(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    return scroll;
}

void MainWindow::checkReleases()
{
    // Each followed artist's page on YouTube Music, its newest singles and
    // albums. The first look at an artist only notes what is there; after
    // that, what was not there before is new. Every one followed, a request
    // every two seconds: only the first 25 were asked, and with 152 channels
    // followed, most of them not musicians, no artist was (2026-12-19). One
    // with no music of its own is asked again only after a week.
    if (!m_releaseQueue.isEmpty())
        return;   // the last round is still going
    const QVariantMap none = QSettings().value("music/releasesNone").toMap();
    const qint64 week = QDateTime::currentSecsSinceEpoch() - 7 * 86400;
    for (const auto &[id, name] : following())
        if (id.startsWith(QLatin1String("UC")) && none.value(id).toLongLong() < week)
            m_releaseQueue << id;
    askNextRelease();
}

void MainWindow::askNextRelease()
{
    if (m_releaseQueue.isEmpty())
        return;
    const QString artistId = m_releaseQueue.takeFirst();
    if (!m_releaseQueue.isEmpty())
        QTimer::singleShot(2000, this, &MainWindow::askNextRelease);
    {
        m_ytClient.artist(artistId, [this, artistId](ytmusic::ArtistPage page) {
            if (!page.ok)
                return;
            // All it shows: the page leads with what is played most, not with
            // what is newest (Lofi Girl's 2024 single came first).
            const QVector<ytmusic::Item> out = page.singles + page.albums;
            QSettings settings;
            if (out.isEmpty()) {
                QVariantMap none = settings.value("music/releasesNone").toMap();
                none[artistId] = QDateTime::currentSecsSinceEpoch();
                settings.setValue("music/releasesNone", none);
                return;
            }
            QVariantMap seenAll = settings.value("music/releasesSeen").toMap();
            const bool first = !seenAll.contains(artistId);
            QStringList seen = seenAll.value(artistId).toStringList();
            QJsonArray fresh = QJsonDocument::fromJson(settings.value("music/newReleases").toByteArray()).array();
            bool added = false;
            for (const ytmusic::Item &it : std::as_const(out)) {
                if (it.id.isEmpty() || seen.contains(it.id))
                    continue;
                seen << it.id;
                // An older one the page shows today and did not yesterday is
                // not news.
                const QDate today = QDate::currentDate();
                if (first || it.year < (today.month() == 1 ? today.year() - 1 : today.year()))
                    continue;
                fresh.prepend(QJsonObject{{"id", it.id}, {"title", it.title}, {"artist", page.name},
                                          {"cover", it.thumbnail}, {"at", double(QDateTime::currentSecsSinceEpoch())}});
                added = true;
            }
            seenAll[artistId] = seen.mid(qMax<qsizetype>(0, seen.size() - 80));
            settings.setValue("music/releasesSeen", seenAll);
            if (added) {
                while (fresh.size() > 20)
                    fresh.removeLast();
                settings.setValue("music/newReleases", QJsonDocument(fresh).toJson(QJsonDocument::Compact));
                toast(T("New from %1").arg(page.name));
            }
            showReleases();
        });
    }
}

void MainWindow::showReleases()
{
    if (!m_releases)
        return;
    QSettings settings;
    QJsonArray fresh = QJsonDocument::fromJson(settings.value("music/newReleases").toByteArray()).array();
    // Three weeks on the shelf at most.
    const qint64 oldest = QDateTime::currentSecsSinceEpoch() - 21 * 86400;
    for (int i = fresh.size() - 1; i >= 0; --i)
        if (qint64(fresh[i].toObject().value("at").toDouble()) < oldest)
            fresh.removeAt(i);
    m_releases->clear();
    if (!m_releaseNet)
        m_releaseNet = new QNetworkAccessManager(this);
    for (const QJsonValue &v : std::as_const(fresh)) {
        const QJsonObject o = v.toObject();
        auto *row = new QListWidgetItem(o.value("title").toString() + QLatin1Char('\n') + o.value("artist").toString());
        row->setData(Qt::UserRole, o.value("id").toString());
        row->setData(Qt::UserRole + 1, o.value("title").toString());
        row->setData(Qt::UserRole + 2, o.value("cover").toString());
        row->setToolTip(o.value("title").toString() + QStringLiteral(" · ") + o.value("artist").toString());
        row->setTextAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_releases->addItem(row);
        const QString url = o.value("cover").toString();
        if (!url.isEmpty()) {
            QPointer<QListWidget> list(m_releases);
            const QString id = o.value("id").toString();
            QNetworkReply *reply = m_releaseNet->get(QNetworkRequest(QUrl(url)));
            connect(reply, &QNetworkReply::finished, this, [reply, list, id] {
                reply->deleteLater();
                QPixmap picture;
                if (!list || !picture.loadFromData(reply->readAll()))
                    return;
                for (int i = 0; i < list->count(); ++i)
                    if (list->item(i)->data(Qt::UserRole).toString() == id)
                        list->item(i)->setIcon(QIcon(picture));
            });
        }
    }
    const bool any = m_releases->count() > 0;
    m_releasesTitle->setVisible(any);
    m_releases->setVisible(any);
}

QListWidget *MainWindow::makeShelf()
{
    auto *shelf = new QListWidget;
    shelf->setObjectName("grid");
    shelf->setViewMode(QListView::IconMode);
    shelf->setMovement(QListView::Static);
    shelf->setWrapping(false);
    shelf->setFlow(QListView::LeftToRight);
    shelf->setUniformItemSizes(true);
    shelf->setMouseTracking(true);
    shelf->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    shelf->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    shelf->setFixedHeight(kTile + 70 + 26);
    shelf->setItemDelegate(new tiles::TileDelegate(kTile, [this](const QModelIndex &index) {
        return coversFor(index.data(tiles::kIndexRole).toInt());
    }, shelf));
    connect(shelf, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        openPlaylist(item->data(tiles::kIndexRole).toInt());
    });
    connect(shelf, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        const auto &all = m_library.playlists();
        const int i = item->data(tiles::kIndexRole).toInt();
        if (i >= 0 && i < all.size())
            play(all[i].path);
    });
    return shelf;
}

QWidget *MainWindow::buildPlaylistPage()
{
    auto *header = new PlaylistHeader([this] { return coversFor(m_open); });
    m_playlistCover = header;
    header->setFixedHeight(headerTall());
    m_playlistKind = new QLabel;
    m_playlistKind->setObjectName("kicker");
    m_playlistName = new QLabel;
    m_playlistName->setObjectName("bigTitle");
    m_playlistName->setToolTip(T("Double-click to rename"));
    m_nameEdit = new QLineEdit(header);
    m_nameEdit->setObjectName("nameEdit");
    m_nameEdit->hide();
    connect(m_nameEdit, &QLineEdit::editingFinished, this, &MainWindow::finishRename);
    m_nameEdit->installEventFilter(this);
    m_playlistName->installEventFilter(this);
    header->installEventFilter(this);
    header->setMouseTracking(true);
    header->setToolTip(T("Click the cover to choose your own picture"));
    m_playlistName->setMinimumWidth(10);
    m_playlistName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_playlistInfo = new QLabel;
    m_playlistInfo->setObjectName("heroInfo");
    auto *text = new QVBoxLayout;
    text->setSpacing(4);
    text->addStretch();
    text->addWidget(m_playlistKind);
    text->addWidget(m_playlistName);
    m_playlistDesc = new QLabel;
    m_playlistDesc->setObjectName("heroInfo");
    m_playlistDesc->setCursor(Qt::PointingHandCursor);
    m_playlistDesc->setToolTip(T("Click to edit the description"));
    m_playlistDesc->setMinimumWidth(10);
    m_playlistDesc->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_playlistDesc->installEventFilter(this);
    text->addWidget(m_playlistDesc);
    text->addWidget(m_playlistInfo);
    m_sharedBy = new QWidget;
    m_sharedAvatar = new QLabel;
    m_sharedAvatar->setFixedSize(22, 22);
    m_sharedText = new QLabel;
    m_sharedText->setObjectName("heroInfo");
    auto *sharedRow = new QHBoxLayout(m_sharedBy);
    sharedRow->setContentsMargins(0, 2, 0, 0);
    sharedRow->setSpacing(8);
    sharedRow->addWidget(m_sharedAvatar);
    sharedRow->addWidget(m_sharedText, 1);
    m_sharedBy->hide();
    text->addWidget(m_sharedBy);
    connect(&m_pictures, &RemotePictures::ready, this, [this](const QString &url) {
        if (url == m_sharedAvatarUrl && m_open >= 0)
            showSharedBy(m_library.playlists()[m_open].shared);
    });
    m_headRow = new QHBoxLayout(header);
    m_headRow->addLayout(text, 1);

    auto *playButton = new icons::IconButton(icons::Icon::Play, 56, T("Play"));
    playButton->setRound(theme::accent(), theme::accentText(), theme::c().onAccent);
    theme::whenChanged(playButton, [playButton] {
        playButton->setRound(theme::accent(), theme::accentText(), theme::c().onAccent);
    });
    auto *shuffleButton = new icons::IconButton(icons::Icon::Shuffle, 40, T("Shuffle"));
    auto *folderButton = new icons::IconButton(icons::Icon::Folder, 40, T("Show in folder"));
    connect(playButton, &QAbstractButton::clicked, this, [this] {
        // The list's own Play with shuffle on begins anywhere, a song picked at itself.
        playOpen(-1, NowPlayingBar::shuffleMode() && m_library.playlists().value(m_open).audio);
    });
    shuffleButton->setToolTip(T("Shuffle the order of this list"));
    m_pageShuffle = shuffleButton;
    theme::whenChanged(shuffleButton, [this, shuffleButton] {
        const bool on = m_sortKey == SortKey::Shuffled;
        shuffleButton->setColors(on ? theme::accentText() : theme::c().dim, on ? theme::accentText().lighter(120) : theme::c().strong);
    });
    connect(shuffleButton, &QAbstractButton::clicked, this, [this] {
        // On: the songs in a new random order. Off: back to the list's own.
        // Nothing starts playing; Play then follows the order shown.
        if (m_open < 0)
            return;
        if (m_sortKey == SortKey::Shuffled) {
            sortBy(SortKey::Custom);
        } else {
            m_shuffleSeed = QRandomGenerator::global()->generate();
            m_shuffleAt = QDateTime::currentDateTime();
            sortBy(SortKey::Shuffled);
        }
    });
    connect(folderButton, &QAbstractButton::clicked, this, [this] {
        if (m_open >= 0)
            QProcess::startDetached("explorer.exe",
                {"/select,", QDir::toNativeSeparators(m_library.playlists()[m_open].path)});
    });
    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(28, 4, 28, 4);
    actions->setSpacing(18);
    actions->addWidget(playButton);
    actions->addWidget(shuffleButton);
    actions->addWidget(folderButton);
    m_downloadButton = new QPushButton(QString(QChar(0xE896)));
    m_downloadButton->setObjectName("bigGlyph");
    m_downloadButton->setCursor(Qt::PointingHandCursor);
    connect(m_downloadButton, &QPushButton::clicked, this, [this] { toggleDownload(m_open); });
    actions->addWidget(m_downloadButton);
    auto *shareButton = new QPushButton(QString(QChar(0xE72D)));
    shareButton->setObjectName("bigGlyph");
    shareButton->setCursor(Qt::PointingHandCursor);
    shareButton->setToolTip(T("Share: copies the list to paste into a Discord chat"));
    connect(shareButton, &QPushButton::clicked, this, [this] { shareList(m_open); });
    actions->addWidget(shareButton);
    actions->addStretch();
    m_videoSort = new QPushButton(T("Sort"));
    m_videoSort->setObjectName("chip");
    m_videoSort->setCursor(Qt::PointingHandCursor);
    m_videoSort->hide();
    connect(m_videoSort, &QPushButton::clicked, this, [this] {
        FadingMenu menu(this);
        const auto add = [&](const QString &text, SortKey key, bool down) {
            QAction *a = menu.addAction(text, this, [this, key, down] { sortVideos(key, down); });
            a->setCheckable(true);
            a->setChecked(m_sortKey == key && (key == SortKey::Custom || m_sortDescending == down));
        };
        add(T("Manual (drag the videos)"), SortKey::Custom, false);
        menu.addSeparator();
        add(T("Date added (newest)"), SortKey::Added, true);
        add(T("Date added (oldest)"), SortKey::Added, false);
        add(T("Date published (newest)"), SortKey::Published, true);
        add(T("Date published (oldest)"), SortKey::Published, false);
        menu.addSeparator();
        add(T("Title (A to Z)"), SortKey::Title, false);
        add(T("Title (Z to A)"), SortKey::Title, true);
        add(T("Shortest first"), SortKey::Duration, false);
        add(T("Longest first"), SortKey::Duration, true);
        menu.exec(m_videoSort->mapToGlobal(QPoint(0, m_videoSort->height() + 4)));
    });
    actions->addWidget(m_videoSort);
    m_datesSoon.setSingleShot(true);
    m_datesSoon.setInterval(400);
    connect(&m_datesSoon, &QTimer::timeout, this, [this] {
        if (m_open >= 0 && m_videoGrid && m_sortKey == SortKey::Published && !m_cardDragging)
            applySort();
    });
    connect(&m_resolver, &CoverResolver::resolved, this, [this] {
        if (m_videoGrid && m_sortKey == SortKey::Published)
            m_datesSoon.start();
    });
    m_songSearch = new QLineEdit;
    m_songSearch->setObjectName("songSearch");
    m_songSearch->setPlaceholderText(T("Search in playlist"));
    m_songSearch->setClearButtonEnabled(true);
    m_songSearch->setFixedWidth(240);
    connect(m_songSearch, &QLineEdit::textChanged, this, &MainWindow::filterSongs);
    actions->addWidget(m_songSearch);

    // "#  Title · Artist" over the songs, with a hairline under it. Each name
    // sorts by itself, as in Spotify: once up, once down, a third time back
    // to the list's own order ("#" goes straight back).
    auto *columns = new QWidget;
    m_columnsBar = columns;
    columns->setObjectName("columns");
    columns->setAttribute(Qt::WA_StyledBackground);
    auto *colRow = new QHBoxLayout(columns);
    colRow->setContentsMargins(0, 6, 0, 8);
    colRow->setSpacing(0);
    auto sortButton = [this](const QString &text, SortKey key, const QString &tip) {
        auto *b = new QPushButton(text);
        b->setObjectName("columnButton");
        b->setCursor(Qt::PointingHandCursor);
        b->setToolTip(tip);
        b->setProperty("label", text);
        connect(b, &QPushButton::clicked, this, [this, key] { sortBy(key); });
        m_sortButtons.append({key, b});
        return b;
    };
    auto *hash = sortButton("#", SortKey::Custom, T("The list's own order"));
    hash->setFixedWidth(44);
    auto *titleButton = sortButton(T("Title"), SortKey::Title, T("Sort by title"));
    auto *dot = new QLabel(QStringLiteral("·"));
    dot->setObjectName("columnLabel");
    auto *artistButton = sortButton(T("Artist"), SortKey::Artist, T("Sort by artist"));
    colRow->addWidget(hash);
    colRow->addSpacing(4);
    colRow->addWidget(titleButton);
    colRow->addSpacing(6);
    colRow->addWidget(dot);
    colRow->addSpacing(6);
    colRow->addWidget(artistButton);
    colRow->addStretch(1);
    m_addedHeader = sortButton(T("Date added"), SortKey::Added, T("Sort by when songs were added to the list"));
    m_addedHeader->setFixedWidth(tiles::kAddedColumn);
    colRow->addWidget(m_addedHeader);
    auto *clock = sortButton(QString(), SortKey::Duration, T("Sort by length"));
    clock->setFixedSize(tiles::kDurationColumn, 18);
    clock->setObjectName("clockHeader");
    clock->installEventFilter(this);
    colRow->addWidget(clock);
    colRow->addSpacing(8 + 12);   // the rows' right margin, and the scroll bar beside them

    m_songs = new QListWidget;
    m_songs->setObjectName("songs");
    m_songs->setMouseTracking(true);
    m_songs->setUniformItemSizes(true);
    m_songs->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_rowDelegateSongs = new tiles::SongDelegate([this](const QModelIndex &index) {
        return m_covers.get(idForTarget(index.data(Qt::UserRole).toString()), ThumbnailCache::Size::Card);
    }, m_songs);
    m_songs->setItemDelegate(m_rowDelegateSongs);
    // A song list's artist names are links (see the click in eventFilter).
    tiles::SongDelegate::underlineArtists(m_songs, [this] {
        return m_songs->itemDelegate() == m_rowDelegateSongs && m_library.playlists().value(m_open).audio;
    });
    m_cardDelegate = new tiles::VideoCardDelegate([this](const QModelIndex &index) {
        return m_covers.get(idForTarget(index.data(Qt::UserRole).toString()), ThumbnailCache::Size::Hero);
    }, m_songs);
    m_cardDelegate->watch(m_songs);
    m_cardDelegate->channelFor = [this](const QModelIndex &index) {
        return videoByline(idForTarget(index.data(Qt::UserRole).toString()));
    };
    // Scrolling the songs folds the header into a slim bar, as Spotify does:
    // the cover and title shrink over the first 170 px of scrolling.
    // Not while the bar's handle is held: the header's height is taken from
    // the list's, so the range under the mouse changed as it moved and the
    // handle jumped rows. It folds or opens once let go.
    connect(m_songs->verticalScrollBar(), &QScrollBar::valueChanged, this, &MainWindow::foldHeader);
    connect(m_songs->verticalScrollBar(), &QScrollBar::sliderReleased, this, &MainWindow::foldHeader);
    connect(m_songs, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        playLog(QStringLiteral("double-click on row %1 of list %2").arg(m_songs->row(item)).arg(m_open));
        playOpen(m_songs->row(item));
    });
    // Songs are dragged to a new place in the list (in its own order only)
    // and removed with Delete or the menu; Ctrl+Z puts the file back.
    m_songs->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_songs->setDefaultDropAction(Qt::MoveAction);
    m_songs->setDragDropMode(QAbstractItemView::InternalMove);
    connect(m_songs->model(), &QAbstractItemModel::rowsMoved, this, [this] {
        // After the drop has finished, not in the middle of it.
        QTimer::singleShot(0, this, &MainWindow::saveSongOrder);
    });
    m_songs->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_songs, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_songs->itemAt(pos);
        if (!item)
            return;
        if (!m_videoGrid &&
            tiles::SongDelegate::likeRect(m_songs->visualItemRect(item)).adjusted(-4, -4, 4, 4).contains(QPointF(pos))) {
            const QString artist = item->data(tiles::kArtistRole).toString();
            const QString track = item->text();
            likeMenu(item->data(Qt::UserRole).toString(), artist.isEmpty() ? track : artist + QStringLiteral(" - ") + track,
                     m_songs->viewport()->mapToGlobal(pos));
            markLikedRows();
            m_songs->viewport()->update();
            return;
        }
        if (!item->isSelected()) {
            m_songs->clearSelection();
            item->setSelected(true);
        }
        const int count = m_songs->selectedItems().size();
        FadingMenu menu(this);
        menu.addAction(T("Play"), this, [this, item] { playOpen(m_songs->row(item)); });
        if (count == 1) {
            const QString target = item->data(Qt::UserRole).toString();
            const QString title = item->text();
            const QString artist = item->data(tiles::kArtistRole).toString();
            menu.addAction(m_videoGrid ? T("About this video") : T("About this song"), this, [this, target, title, artist] {
                showSongInfo(target, title, artist, false, m_videoGrid);
            });
            if (!artist.isEmpty())
                menu.addAction(T("Go to artist"), this, [this, artist] { goToArtist(artist); });
            // As Spotify's: the song's radio, and a link to send (2026-11-11).
            const QString id = idForTarget(target);
            const bool audio = listIsAudio(m_library.playlists().value(m_open).path);
            if (!id.isEmpty() && audio)
                menu.addAction(T("Go to song radio"), this, [this, id, title, artist] {
                    ytmusic::Item song;
                    song.kind = ytmusic::Kind::Song;
                    song.id = id;
                    song.title = title;
                    song.artist = artist;
                    m_searchPage->playRadio(song);
                });
            if (!id.isEmpty())
                menu.addAction(audio ? T("Copy song link") : T("Copy video link"), this, [this, id, audio] { copyLink(id, audio); });
        }
        if (listIsAudio(m_library.playlists().value(m_open).path)) {
            // In the order the page shows them, not the order they were picked.
            QVector<PlaylistEntry> picked;
            for (int r = 0; r < m_songs->count(); ++r) {
                QListWidgetItem *row = m_songs->item(r);
                if (!row->isSelected())
                    continue;
                const QString artist = row->data(tiles::kArtistRole).toString();
                picked << PlaylistEntry{artist.isEmpty() ? row->text() : artist + QStringLiteral(" - ") + row->text(),
                                        row->data(Qt::UserRole).toString(), {}};
            }
            menu.addAction(T("Add to queue"), this, [this, picked] { queueSongs(picked, false); });
            menu.addAction(T("Play next"), this, [this, picked] { queueSongs(picked, true); });
            if (picked.size() == 1)
                neverAction(&menu, picked.first().target, picked.first().title);
        }
        QMenu *to = menu.addFading(count > 1 ? T("Add %1 %2 to playlist").arg(count).arg(T(m_videoGrid ? "videos" : "songs")) : T("Add to playlist"));
        to->addAction(T("New playlist..."), this, [this] { newPlaylist(QString(), true, m_library.playlists().value(m_open).audio); });
        to->addSeparator();
        const QString here = m_library.playlists().value(m_open).path;
        const bool hereAudio = m_library.playlists().value(m_open).audio;
        const QString home = Library::homeFolder();
        for (const Playlist &p : m_library.playlists()) {
            const QString dir = QDir::cleanPath(QFileInfo(p.path).absolutePath());
            const bool ours = dir.compare(home, Qt::CaseInsensitive) == 0 || dir.startsWith(home + '/', Qt::CaseInsensitive);
            if (p.path == here || !ours || p.audio != hereAudio)
                continue;   // outside the library: the bot's to write; the other kind: the other side's
            const QString path = p.path;
            to->addAction(p.folder.isEmpty() ? p.name : p.folder + QStringLiteral("  ›  ") + p.name,
                          this, [this, path] { addSelectedSongsTo(path); });
        }
        if (count == 1 && m_library.playlists().value(m_open).audio) {
            QListWidgetItem *one = m_songs->selectedItems().value(0);
            if (one)
                menu.addAction(T("Show on my profile"), this, [this, target = one->data(Qt::UserRole).toString(),
                                                            title = one->text(), artist = one->data(tiles::kArtistRole).toString()] {
                    setProfileSong(target, title, artist, QString());
                });
        }
        if (m_videoGrid && count == 1 && m_sortKey == SortKey::Custom && m_songSearch->text().trimmed().isEmpty()) {
            const int row = m_songs->row(item), last = m_songs->count() - 1;
            if (row > 0)
                menu.addAction(T("Move to top"), this, [this, row] { moveCard(row, 0); });
            if (row < last)
                menu.addAction(T("Move to bottom"), this, [this, row, last] { moveCard(row, last); });
        }
        menu.addSeparator();
        menu.addAction(count > 1 ? T("Remove %1 %2 from this playlist").arg(count).arg(T(m_videoGrid ? "videos" : "songs"))
                                 : T("Remove from this playlist"),
                       this, &MainWindow::removeSelectedSongs);
        if (m_undoPath == m_library.playlists().value(m_open).path)
            menu.addAction(T("Undo last change\tCtrl+Z"), this, &MainWindow::undoSongEdit);
        menu.exec(m_songs->viewport()->mapToGlobal(pos));
    });
    auto *remove = new QShortcut(QKeySequence::Delete, m_songs);
    remove->setContext(Qt::WidgetShortcut);
    connect(remove, &QShortcut::activated, this, &MainWindow::removeSelectedSongs);
    auto *undo = new QShortcut(QKeySequence::Undo, m_songs);
    undo->setContext(Qt::WidgetWithChildrenShortcut);
    connect(undo, &QShortcut::activated, this, &MainWindow::undoSongEdit);

    m_emptyHint = new QLabel(T("Nothing here yet.\nRight-click a song in any playlist and choose Add to playlist."));
    m_emptyHint->setObjectName("statLabel");
    m_emptyHint->setAlignment(Qt::AlignCenter);
    m_emptyHint->hide();

    auto *list = new QVBoxLayout;
    list->setContentsMargins(20, 0, 16, 0);
    list->setSpacing(4);
    list->addWidget(columns);
    list->addWidget(m_emptyHint);
    list->addWidget(m_songs, 1);
    buildRecommended();   // a card of its own under the page (see the middle column)

    auto *page = new QWidget;
    auto *box = new QVBoxLayout(page);
    box->setContentsMargins(0, 0, 0, 6);
    box->setSpacing(8);
    box->addWidget(header);
    box->addLayout(actions);
    box->addLayout(list, 1);
    return page;
}

int MainWindow::listPageOverhead() const
{
    // What a list's page needs under its header to stay readable: the
    // buttons, the column names and two songs, with the gaps between.
    if (!m_listPage || !m_listPage->layout())
        return 0;
    QLayout *page = m_listPage->layout();
    const QMargins m = page->contentsMargins();
    int need = m.top() + m.bottom() + 2 * qMax(0, page->spacing());
    if (page->count() > 1)
        need += page->itemAt(1)->sizeHint().height();   // the buttons
    if (page->count() > 2 && page->itemAt(2)->layout() && page->itemAt(2)->layout()->count() > 0)
        need += page->itemAt(2)->layout()->itemAt(0)->sizeHint().height() + 4;   // the column names
    return need + 2 * int(56 * theme::zoom());
}

int MainWindow::headerTallNow() const
{
    // Never taller than the page leaves room for (Batin, 2026-11-12: with
    // Recommended open in a small window, the buttons and the column names
    // lay over the big cover): down to the folded header when it must.
    const int page = m_pages ? m_pages->height() : 0;
    return qBound(listheader::folded(), page - listPageOverhead(), listheader::tallFor(page));
}

void MainWindow::foldHeader()
{
    QScrollBar *bar = m_songs->verticalScrollBar();
    if (bar->isSliderDown())
        return;
    m_playlistCover->setFixedHeight(listheader::heightFor(listheader::foldFor(bar->value()), headerTallNow()));
    layoutHeader();
}

void MainWindow::layoutHeader()
{
    if (!m_playlistCover || !m_headRow)
        return;   // a resize while the window is still being built
    auto *header = static_cast<PlaylistHeader *>(m_playlistCover);
    listheader::arrange(header, m_headRow, m_playlistKind, m_playlistInfo);
    showDescription();
    if (m_open >= 0)
        m_sharedBy->setVisible(header->height() > 150 * theme::zoom() && !m_library.playlists()[m_open].shared.isEmpty());
    fitTitle();
    header->update();
}

void MainWindow::fitTitle()
{
    // The largest size the name fits at, from the header's size down to a
    // floor; a name too long even then is cut with an ellipsis.
    if (m_open < 0)
        return;
    const QString name = m_library.playlists()[m_open].name;
    const auto *header = static_cast<PlaylistHeader *>(m_playlistCover);
    const int available = header->width() - header->coverRect().right() - 60;
    QString shown;
    const qreal size = listheader::titlePoints(m_playlistName->font(), name, available,
                                               listheader::foldOf(header, headerTallNow()), &shown);
    m_titlePt = size;
    const bool renaming = m_nameEdit && m_nameEdit->isVisible();
    m_playlistName->setStyleSheet(titleSheet(size, renaming));
    m_playlistName->setText(shown);
    if (renaming) {
        // Narrowed or widened with the panels, as the songs below are.
        m_nameEdit->setStyleSheet(QStringLiteral("font-size: %1pt;").arg(size));
        placeNameEdit();
    }
}

void MainWindow::placeNameEdit()
{
    // Over the title, wherever the layout has just put it, and never wider
    // than the header (the panels can narrow it while the box is open).
    QRect r = m_playlistName->geometry().adjusted(-8, -4, 8, 4);
    r.setRight(qMin(r.right(), m_playlistCover->width() - 12));
    m_nameEdit->setGeometry(r);
}

QString MainWindow::titleSheet(qreal points, bool hidden)
{
    // The size is the title's own; its tooltip ("Double-click to rename")
    // would otherwise take it too and show at 40 points.
    return theme::css(QStringLiteral("QLabel { font-size: %1pt; %2 } QToolTip { font-size: 9pt; font-weight: 400; color: @text; }"))
        .arg(points).arg(hidden ? QStringLiteral("color: transparent;") : QString());
}

void MainWindow::renamePlaylist(int index)
{
    // Right where the name is, as in Spotify: the title becomes a text box.
    if (index != m_open)
        openPlaylist(index);
    if (m_open < 0)
        return;
    m_nameEdit->setText(m_library.playlists()[m_open].name);
    m_nameEdit->setFont(m_playlistName->font());
    m_nameEdit->setStyleSheet(QStringLiteral("font-size: %1pt;").arg(m_titlePt));
    placeNameEdit();
    // The title stays in the layout, only invisible, so nothing around it moves.
    m_playlistName->setStyleSheet(titleSheet(m_titlePt, true));
    m_nameEdit->show();
    m_nameEdit->raise();
    m_nameEdit->setFocus();
    m_nameEdit->selectAll();
}

void MainWindow::finishRename()
{
    if (!m_nameEdit->isVisible())
        return;
    m_nameEdit->hide();
    fitTitle();
    if (m_open >= 0 && !m_renameCancelled)
        renameTo(m_open, m_nameEdit->text().trimmed());
    m_renameCancelled = false;
}

void MainWindow::renameTo(int index, const QString &typed)
{
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    const Playlist p = all[index];
    if (typed.isEmpty() || typed == p.name)
        return;
    if (!Playlist::writeName(p.path, typed)) {
        ghost::Box::warning(this, T("Rename playlist"), T("The playlist file couldn't be written."));
        return;
    }
    reopenAfter(p.path);

}

void MainWindow::movedPlayed(const QString &from, const QString &to)
{
    // Keep "Jump back in" pointing at a list that moved or was renamed.
    QSettings settings;
    QStringList played = settings.value("recent/played").toStringList();
    for (QString &path : played)
        if (path.compare(from, Qt::CaseInsensitive) == 0)
            path = to;
    settings.setValue("recent/played", played);
}

void MainWindow::importStray(bool ask)
{
    // The bot's exports waiting in Downloads: lists with ytdl:// entries.
    const QString downloads = QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    QStringList stray;
    for (const Playlist &p : m_library.playlists()) {
        if (QDir::cleanPath(QFileInfo(p.path).absolutePath()).compare(downloads, Qt::CaseInsensitive) != 0)
            continue;
        if (!p.shared.isEmpty()) {   // a friend's, through Discord
            stray << p.path;
            continue;
        }
        for (const QString &target : p.preview)
            if (target.startsWith("ytdl://")) { stray << p.path; break; }
    }
    if (stray.isEmpty())
        return;

    QSettings settings;
    if (ask) {
        if (settings.contains("library/autoImport"))
            return;   // asked once already
        const auto answer = ghost::Box::question(this, "Ghost Engine",
            stray.size() == 1
                ? T("There is a playlist from the bot in your Downloads folder.\n\n"
                                 "Move it into your library (Music\\Ghost Engine)? New ones will then "
                                 "move in by themselves while Ghost Engine is open.")
                : T("There are %1 playlists from the bot in your Downloads folder.\n\n"
                                 "Move them into your library (Music\\Ghost Engine)? New ones will then "
                                 "move in by themselves while Ghost Engine is open.").arg(stray.size()));
        settings.setValue("library/autoImport", answer == QMessageBox::Yes);
        if (answer != QMessageBox::Yes)
            return;
    } else if (!settings.value("library/autoImport").toBool()) {
        return;
    }
    const QString openPath = m_open >= 0 ? m_library.playlists()[m_open].path : QString();
    QString reopen;
    for (const QString &path : stray) {
        const QString moved = m_library.importFile(path);
        if (moved.isEmpty())
            continue;
        movedPlayed(path, moved);
        if (path == openPath)
            reopen = moved;
    }
    if (!reopen.isEmpty())
        reopenAfter(reopen);
    else
        rescan();
}

void MainWindow::fillDurations()
{
    for (int row = 0; row < m_songs->count(); ++row) {
        QListWidgetItem *item = m_songs->item(row);
        const QString id = idForTarget(item->data(Qt::UserRole).toString());
        const int seconds = m_resolver.durationFor(id);
        if (seconds <= 0)
            m_resolver.requestDuration(id);
        // Until the upload it plays is known, a song brought over from
        // Spotify shows the length Spotify gave it, not a dash.
        const int shown = seconds > 0 ? seconds : item->data(tiles::kListSecondsRole).toInt();
        item->setData(tiles::kDurationRole, shown > 0 ? lengthText(shown) : QString());
    }
    markLikedRows();
}

void MainWindow::noteItem(const ytmusic::Item &it)
{
    if (it.id.isEmpty() || it.kind != ytmusic::Kind::Video)
        return;
    if (it.duration.isEmpty() || it.duration.compare(QLatin1String("LIVE"), Qt::CaseInsensitive) == 0) {
        if (it.extra.contains(QLatin1String("watching")))
            m_onAir.insert(it.id);
        return;
    }
    m_onAir.remove(it.id);
    static const QRegularExpression young(QStringLiteral(R"((\d+)\s*(second|minute|hour|s|m|min|h)s? ago)"));
    const QRegularExpressionMatch m = young.match(it.extra);
    if (!m.hasMatch())
        return;
    const QString unit = m.captured(2);
    // "16 hours ago" on a channel's page, "16h ago" in the side list.
    const int seconds = unit.startsWith(QLatin1Char('h')) ? 3600 : unit.startsWith(QLatin1Char('m')) ? 60 : 1;
    m_cameAt.insert(it.id, QDateTime::currentSecsSinceEpoch() - m.captured(1).toLongLong() * seconds);
}

QString MainWindow::videoByline(const QString &id)
{
    // "Channel  ·  3 days ago", as YouTube writes under a video; each part
    // is looked up in the background the first time it is asked for.
    QStringList parts;
    const QString channel = m_resolver.channelFor(id);
    if (channel.isEmpty())
        m_resolver.requestChannel(id);
    else
        parts << channel;
    const QDate uploaded = m_resolver.uploadDateFor(id);
    const qint64 hours = m_cameAt.contains(id) ? (QDateTime::currentSecsSinceEpoch() - m_cameAt.value(id)) / 3600 : 24;
    if (m_onAir.contains(id)) {
        parts << T("live now");
    } else if (hours < 24) {   // the day alone made it "1 day ago" past midnight
        parts << (hours < 1 ? T("less than an hour ago") : hours < 2 ? T("1 hour ago")
                                                                      : T("%1 hours ago").arg(hours));
    } else if (!uploaded.isValid()) {
        m_resolver.requestUploadDate(id);
    } else {
        const qint64 days = uploaded.daysTo(QDate::currentDate());
        parts << (days < 1 ? T("today")
                  : days < 2 ? T("1 day ago")
                  : days < 7 ? T("%1 days ago").arg(days)
                  : days < 14 ? T("1 week ago")
                  : days < 31 ? T("%1 weeks ago").arg(days / 7)
                  : days < 60 ? T("1 month ago")
                  : days < 365 ? T("%1 months ago").arg(days / 30)
                  : days < 730 ? T("1 year ago")
                  : T("%1 years ago").arg(days / 365));
    }
    return parts.join(QStringLiteral("  ·  "));
}

QString MainWindow::relativeTime(const QDateTime &when)
{
    const qint64 days = when.daysTo(QDateTime::currentDateTime());
    if (days < 1) return T("Today");
    if (days < 2) return T("Yesterday");
    if (days < 7) return T("%1 days ago").arg(days);
    if (days < 14) return T("1 week ago");
    if (days < 31) return T("%1 weeks ago").arg(days / 7);
    if (days < 60) return T("1 month ago");
    if (days < 365) return T("%1 months ago").arg(days / 30);
    return QLocale().toString(when.date(), QLocale::ShortFormat);
}

void MainWindow::deletePlaylist(int index)
{
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    const Playlist p = all[index];
    if (ghost::Box::question(this, T("Delete playlist"),
            T("Move \"%1\" to the Recycle Bin?").arg(p.name)) != QMessageBox::Yes)
        return;
    if (!QFile::moveToTrash(p.path)) {
        ghost::Box::warning(this, T("Delete playlist"), T("Windows wouldn't move it to the Recycle Bin."));
        return;
    }
    if (index == m_open)
        showHome();
    rescan();
}

void MainWindow::reopenAfter(const QString &path)
{
    m_library.rescan();
    m_open = -1;
    refill();
    const auto &all = m_library.playlists();
    for (int i = 0; i < all.size(); ++i)
        if (all[i].path.compare(path, Qt::CaseInsensitive) == 0)
            openPlaylist(i);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // A menu closed by a click beside it: Windows hands that click on to what
    // is under it, and the video paused (Batin, 2026-12-22). The menu gets
    // the press first, wherever it falls.
    if (event->type() == QEvent::MouseButtonPress && m_videoPage) {
        QWidget *popup = QApplication::activePopupWidget();
        const QPoint at = static_cast<QMouseEvent *>(event)->globalPosition().toPoint();
        if (popup && !popup->rect().contains(popup->mapFromGlobal(at)))
            m_videoPage->popupClosedByClick();
    }
    // On the button that opened it, a click closes the menu as a button is
    // clicked: when let go, not on the press, which felt wrong beside its
    // opening (Batin, 2026-12-28). The menu would close on the press, and the
    // button open it again; so neither sees this click.
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick ||
        event->type() == QEvent::MouseButtonRelease) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        QWidget *popup = QApplication::activePopupWidget();
        const auto *opener = popup ? popup->property("opener").value<QWidget *>() : nullptr;
        const bool on = opener && opener->rect().contains(opener->mapFromGlobal(mouse->globalPosition().toPoint()));
        if (event->type() != QEvent::MouseButtonRelease) {
            m_openerDown = on && mouse->button() == Qt::LeftButton;
            if (m_openerDown)
                return true;
        } else if (m_openerDown && mouse->button() == Qt::LeftButton) {
            m_openerDown = false;
            if (on)
                popup->close();
            return true;
        }
    }
    if (event->type() == QEvent::MouseMove && m_bellHand)
        bellHand(true);
    // Ctrl + click on a video (the wheel's click is asked in AutoScroll,
    // which has it first). Its release, or a quick second press, does nothing.
    if ((event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick ||
         event->type() == QEvent::MouseButtonRelease) && watched->isWidgetType() && m_tabStrip &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (event->type() == QEvent::MouseButtonRelease) {
            if (m_tabClicked) {
                m_tabClicked = false;
                return true;
            }
        } else if (mouse->modifiers() && !shortcuts::capturing() && tabClick(static_cast<QWidget *>(watched), mouse)) {
            m_tabClicked = true;
            return true;
        }
    }
    // Qt does not see every double-click: the first after a dialog closed (a
    // playlist's description) came as two presses, and the song did not
    // play (tried 2026-12-19; twice in Batin's own log, 2026-12-12). Two
    // left presses on the same spot of a list, as quick as a double-click,
    // are one.
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        auto *view = watched->isWidgetType() ? qobject_cast<QAbstractItemView *>(watched->parent()) : nullptr;
        if (view && view->viewport() == watched && mouse->button() == Qt::LeftButton) {
            const bool again = m_pressOn == watched && mouse->timestamp() > m_pressTime &&
                               mouse->timestamp() - m_pressTime < quint64(QGuiApplication::styleHints()->mouseDoubleClickInterval()) &&
                               (mouse->globalPosition().toPoint() - m_pressAt).manhattanLength() < 8 &&
                               !(mouse->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier));
            if (event->type() == QEvent::MouseButtonDblClick) {
                m_pressOn = nullptr;
            } else if (again) {
                m_pressOn = nullptr;
                QMouseEvent twice(QEvent::MouseButtonDblClick, mouse->position(), mouse->scenePosition(), mouse->globalPosition(),
                                  mouse->button(), mouse->buttons(), mouse->modifiers(), mouse->pointingDevice());
                twice.setTimestamp(mouse->timestamp());
                QApplication::sendEvent(watched, &twice);
                return true;
            } else if (m_pressOn != watched || mouse->timestamp() != m_pressTime) {
                m_pressOn = watched;
                m_pressTime = mouse->timestamp();
                m_pressAt = mouse->globalPosition().toPoint();
            }
        }
    }
    // The page shorter or taller (Recommended pulled, the window resized):
    // the header's tall height follows; the card resized: so does the sheet.
    if (watched == m_pages && event->type() == QEvent::Resize && m_playlistCover)
        QTimer::singleShot(0, this, &MainWindow::foldHeader);
    if (watched == m_mainPanel && event->type() == QEvent::Resize && m_recCard)
        QTimer::singleShot(0, this, &MainWindow::fitRecSheet);
    if (watched == m_recCard && m_recShade &&
        (event->type() == QEvent::Move || event->type() == QEvent::Resize || event->type() == QEvent::Show ||
         event->type() == QEvent::Hide)) {
        auto *shade = static_cast<tiles::Shade *>(m_recShade);
        const bool shown = event->type() != QEvent::Hide && m_recCard->isVisibleTo(m_mainPanel);
        shade->setGeometry(0, m_recCard->y() - tiles::Shade::depth(), m_mainPanel->width(), tiles::Shade::depth());
        shade->setStrength(shown ? 1.0 : 0.0);
        if (shown)
            shade->raise();
    }
    // A Playlists tile's "...": its menu, not the list opened.
    if (m_ytPlaylistsGrid && watched == m_ytPlaylistsGrid->viewport() &&
        (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease)) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        QListWidgetItem *item = m_ytPlaylistsGrid->itemAt(mouse->position().toPoint());
        if (item && mouse->button() == Qt::LeftButton &&
            tiles::TileDelegate::moreRect(m_ytPlaylistsGrid->visualItemRect(item)).contains(mouse->position())) {
            if (event->type() == QEvent::MouseButtonRelease)
                playlistTileMenu(item->data(tiles::kIndexRole).toInt(), mouse->globalPosition().toPoint());
            return true;
        }
    }
    // The YouTube menu's card leaves its last 8 px for its shadow, the dark
    // gap's left half: the splitter's handle is only its right half, and
    // the gap could not be taken from its left (Batin, 2026-11-21). That
    // strip hands the mouse on to the handle.
    if (watched == m_ytSidebar && m_split) {
        const QEvent::Type t = event->type();
        if (t == QEvent::MouseMove || t == QEvent::MouseButtonPress || t == QEvent::MouseButtonRelease ||
            t == QEvent::MouseButtonDblClick || t == QEvent::Leave) {
            QWidget *handle = m_split->handle(1);
            const int strip = 8;   // FloatingCard::kShadow - 2, what its card leaves bare
            if (t == QEvent::Leave) {
                if (!m_stripDrag)
                    m_ytSidebar->unsetCursor();
            } else {
                auto *mouse = static_cast<QMouseEvent *>(event);
                const bool over = mouse->position().x() >= m_ytSidebar->width() - strip;
                if (t == QEvent::MouseButtonPress && over && mouse->button() == Qt::LeftButton)
                    m_stripDrag = true;
                if (m_stripDrag || over) {
                    m_ytSidebar->setCursor(Qt::SplitHCursor);
                    QMouseEvent copy(t, handle->mapFromGlobal(mouse->globalPosition()), mouse->scenePosition(),
                                     mouse->globalPosition(), mouse->button(), mouse->buttons(), mouse->modifiers());
                    QApplication::sendEvent(handle, &copy);
                    if (t == QEvent::MouseButtonRelease)
                        m_stripDrag = false;
                    if (t != QEvent::MouseMove || m_stripDrag)
                        return true;
                } else if (t == QEvent::MouseMove) {
                    m_ytSidebar->unsetCursor();
                }
            }
        }
    }
    // A click on a place that takes no focus (the page's empty space, a
    // header, a label) leaves the box being typed in, as in a browser; before,
    // only Esc or Enter did (Batin, 2026-11-12). The boxes that edit
    // something keep what was typed: the rename box saves on leaving, as on
    // Enter. Other windows (a popup, a dialog) are left alone.
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        auto *clicked = static_cast<QWidget *>(watched);
        QWidget *focus = QApplication::focusWidget();
        const bool typing = qobject_cast<QLineEdit *>(focus) || qobject_cast<QTextEdit *>(focus) ||
                            qobject_cast<QPlainTextEdit *>(focus) || qobject_cast<QAbstractSpinBox *>(focus);
        if (typing && clicked != focus && !focus->isAncestorOf(clicked) &&
            clicked->window() == focus->window() && !(clicked->focusPolicy() & Qt::ClickFocus))
            focus->clearFocus();
    }
    if (m_ytChannels && watched == m_ytChannels->viewport() && event->type() == QEvent::Resize)
        padYtChannels();
    if (watched == m_ytSidebar && event->type() == QEvent::Resize) {
        const bool compact = m_ytSidebar->width() < qRound(150 * theme::zoom());
        if (compact != m_ytCompact)
            setYtCompact(compact);
    }
    // The library's search box closes with Esc, or when left empty.
    if (watched == m_librarySearch) {
        // Esc is the window's shortcut for leaving full screen; in the box
        // it is the box's.
        if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            event->accept();
            return true;
        }
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            m_librarySearch->clear();
            m_librarySearch->hide();
            return true;
        }
        if (event->type() == QEvent::FocusOut && m_librarySearch->text().isEmpty())
            QTimer::singleShot(0, m_librarySearch, &QWidget::hide);
    }
    if (dragOrResize(watched, event))
        return true;
    if (event->type() == QEvent::MouseButtonPress && videoShowing() &&
        (watched == m_split->handle(1) || watched == m_rightSplit->handle(1)))
        m_pressedStill = grabStill();
    if (event->type() == QEvent::MouseButtonRelease && watched == m_split->handle(1))
        QTimer::singleShot(0, this, &MainWindow::snapCompactLibrary);
    // Space plays and pauses on every page. Before, only the video page had
    // it; elsewhere it pressed whatever button had the focus, or nothing
    // after the app was brought up from the taskbar.
    if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        QWidget *focus = QApplication::focusWidget();
        const bool typing = qobject_cast<QLineEdit *>(focus) || qobject_cast<QTextEdit *>(focus) ||
                            qobject_cast<QPlainTextEdit *>(focus) || qobject_cast<QAbstractSpinBox *>(focus) ||
                            qobject_cast<QComboBox *>(focus);
        QWidget *active = QApplication::activeWindow();
        const bool ours = active && (active == this || active->parentWidget() == this ||
                                     active == m_videoPage->controls() || active == m_videoPage->corners());
        // Every shortcut is taken here, before the widget with the focus,
        // so a key works on every page; a text box keeps its letters.
        if (ours && !shortcuts::capturing() && !QApplication::activePopupWidget()) {
            const QString action = shortcuts::actionFor(shortcuts::keyOf(key));
            const shortcuts::Action *a = action.isEmpty() ? nullptr : shortcuts::find(action);
            if (a && (!typing || a->whileTyping)) {
                if (!key->isAutoRepeat() || a->repeats)
                    runShortcut(action);
                return true;
            }
            if (action.isEmpty() && !typing && youTubeKey(key)) {
                flashVideoBar();
                return true;
            }
        }
    }
    // The picture and the controls over it are windows that take no focus
    // (WindowDoesNotAcceptFocus), so a click on the video coming from
    // another app left that app in front: the keys pressed next (I, F,
    // Space) went to it, not here (2026-11-11). The app comes forward.
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        QWidget *top = static_cast<QWidget *>(watched)->window();
        if ((top == m_videoPage->corners() || top == m_videoPage->controls()) && !isActiveWindow()) {
            const HWND hwnd = reinterpret_cast<HWND>(winId());
            SetForegroundWindow(hwnd);
            activateWindow();
        }
    }
    // The mouse's side buttons, when one is given something to do.
    if (event->type() == QEvent::MouseButtonPress && !shortcuts::capturing()) {
        const QString action = shortcuts::actionFor(shortcuts::keyOfMouse(static_cast<QMouseEvent *>(event)->button()));
        QWidget *active = QApplication::activeWindow();
        if (!action.isEmpty() && active && (active == this || active->parentWidget() == this)) {
            runShortcut(action);
            return true;
        }
    }
    if (watched == m_pages && (event->type() == QEvent::Resize || event->type() == QEvent::Move))
        schedulePlace();
    if (watched == m_libraryPanel && event->type() == QEvent::Resize && m_rowDelegate && !m_videoFull) {
        fitLibraryHead();
        const bool compact = m_libraryPanel->width() < compactBelow();
        if (compact != m_compact)
            setLibraryCompact(compact);
        if (!(QApplication::mouseButtons() & Qt::LeftButton))
            QTimer::singleShot(0, this, &MainWindow::snapCompactLibrary);
        m_libraryList->horizontalScrollBar()->setValue(0);
        fitLibraryHead();
    }
    if (m_panel && watched == m_panel->coverArea() && (event->type() == QEvent::Resize || event->type() == QEvent::Move))
        schedulePlace();
    // The title moves after fitTitle has run, once the layout gets to it.
    if (watched == m_playlistName && (event->type() == QEvent::Move || event->type() == QEvent::Resize) &&
        m_nameEdit->isVisible())
        placeNameEdit();
    // Esc is also the window's (it leaves full screen) and a shortcut would
    // take it before the box: claim it, so the key below reaches us.
    if (watched == m_nameEdit && event->type() == QEvent::ShortcutOverride &&
        static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        event->accept();
        return true;
    }
    if (watched == m_nameEdit && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        m_renameCancelled = true;
        finishRename();
        return true;
    }
    // Ctrl + wheel zooms, as in a browser; only while the app is the window
    // in use. Windows sends the wheel to whatever is under the pointer, and
    // in a game Ctrl (crouch) and the wheel (weapons) went on and on over
    // Ghost Engine on the second screen: it shrank to 0.7 (Batın, 2026-11-08).
    if (event->type() == QEvent::Wheel && (static_cast<QWheelEvent *>(event)->modifiers() & Qt::ControlModifier) &&
        isActiveWindow()) {
        changeZoom(static_cast<QWheelEvent *>(event)->angleDelta().y() > 0 ? 0.1 : -0.1);
        return true;
    }
    // The play mark in a song's number column starts the list from there.
    // (Filters are installed while the page is still being built, so the
    // song list may not exist yet when the first events arrive.)
    // "Date added" shows over the rows exactly when they have room for it
    // (the same sum SongDelegate makes).
    if (m_songs && watched == m_songs->viewport() && event->type() == QEvent::Resize && m_addedHeader) {
        const qreal rowHeight = 56 * theme::zoom() - 2;
        const qreal coverRight = 44 + 4 + (rowHeight - 12) * 16 / 9;
        const qreal addedLeft = m_songs->viewport()->width() - 4 - 8 - tiles::kDurationColumn - tiles::kAddedColumn;
        m_addedHeader->setVisible(addedLeft - coverRight > 260);
    }
    if (m_songs && watched == m_songs->viewport() && event->type() == QEvent::Resize && m_videoGrid)
        fitVideoGrid();
    if (m_songs && watched == m_songs->viewport() && m_videoGrid && dragCard(event))
        return true;
    if (m_songs && watched == m_songs->viewport() && event->type() == QEvent::MouseButtonRelease && m_videoGrid) {
        // A card is played with one click, as on YouTube.
        auto *mouse = static_cast<QMouseEvent *>(event);
        QListWidgetItem *item = m_songs->itemAt(mouse->position().toPoint());
        if (item && mouse->button() == Qt::LeftButton && !(mouse->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) &&
            m_open >= 0 && tiles::VideoCardDelegate::cardRect(m_songs->visualItemRect(item)).contains(mouse->position())) {
            playOpen(m_songs->row(item));
            return true;
        }
    }
    // A press over the song rows that some other widget took (an overlay,
    // a page still on its way in) is logged by name.
    if (m_songs && m_songs->isVisible() && watched->isWidgetType() && watched != m_songs->viewport() &&
        (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)) {
        const QPoint global = static_cast<QMouseEvent *>(event)->globalPosition().toPoint();
        const QRect rows(m_songs->viewport()->mapToGlobal(QPoint(0, 0)), m_songs->viewport()->size());
        if (rows.contains(global))
            playLog(QStringLiteral("%1 over the rows went to %2 \"%3\"")
                        .arg(event->type() == QEvent::MouseButtonDblClick ? "double-click" : "press")
                        .arg(QString::fromLatin1(watched->metaObject()->className()), watched->objectName()));
    }
    // A double-click on a song plays it, handled here rather than through
    // QListWidget's itemDoubleClicked: that one fires only when the second
    // press lands on the row the view kept from the first, and the first
    // double-click after a list page opened did nothing at all, not even
    // reaching the signal (ghost-play.log, 2026-11-11). Presses and
    // double-clicks are logged, for the next one that does nothing.
    if (m_songs && watched == m_songs->viewport() && !m_videoGrid &&
        (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QPoint at = mouse->position().toPoint();
        QListWidgetItem *item = m_songs->itemAt(at);
        const bool dbl = event->type() == QEvent::MouseButtonDblClick;
        playLog(QStringLiteral("%1 at %2,%3 on row %4, list %5, scrolled %6, focus %7")
                    .arg(dbl ? "double-click" : "press").arg(at.x()).arg(at.y())
                    .arg(item ? m_songs->row(item) : -1).arg(m_open)
                    .arg(m_songs->verticalScrollBar()->value()).arg(m_songs->hasFocus()));
        if (dbl && item && mouse->button() == Qt::LeftButton && m_open >= 0) {
            // The number column and the + play or like on the press's
            // release already; a double-click there does not do it twice.
            const bool handled = mouse->position().x() < 48 ||
                tiles::SongDelegate::likeRect(m_songs->visualItemRect(item)).adjusted(-4, -4, 4, 4).contains(mouse->position());
            if (!handled)
                playOpen(m_songs->row(item));
            return true;
        }
    }
    if (m_songs && watched == m_songs->viewport() && event->type() == QEvent::MouseButtonRelease && !m_videoGrid) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        QListWidgetItem *item = m_songs->itemAt(mouse->position().toPoint());
        // The + left of the length: into Liked songs, or out of it.
        if (item && mouse->button() == Qt::LeftButton &&
            tiles::SongDelegate::likeRect(m_songs->visualItemRect(item)).adjusted(-4, -4, 4, 4).contains(mouse->position())) {
            const QString artist = item->data(tiles::kArtistRole).toString();
            const QString track = item->text();
            toggleLiked(item->data(Qt::UserRole).toString(), artist.isEmpty() ? track : artist + QStringLiteral(" - ") + track);
            return true;
        }
        if (item && mouse->button() == Qt::LeftButton && mouse->position().x() < 48 && m_open >= 0) {
            playOpen(m_songs->row(item));
            return true;
        }
        // The artist's name under the title: the artist's page (2026-12-05).
        if (item && mouse->button() == Qt::LeftButton && !mouse->modifiers() && m_library.playlists().value(m_open).audio) {
            const QString name = tiles::SongDelegate::artistAt(m_songs->visualItemRect(item), m_songs->font(),
                                                               item->data(tiles::kArtistRole).toString(), mouse->position());
            if (!name.isEmpty()) {
                // The song tells which artist of that name (a search entry
                // has its match once played).
                goToArtist(name, idForTarget(item->data(Qt::UserRole).toString()));
                return true;
            }
        }
    }
    if (watched == m_playlistDesc && event->type() == QEvent::MouseButtonRelease && m_open >= 0 &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        editDescription(m_open);
        return true;
    }
    if (m_recList && watched == m_recList->viewport() && event->type() == QEvent::MouseButtonRelease &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        const QPoint at = static_cast<QMouseEvent *>(event)->position().toPoint();
        if (QListWidgetItem *item = m_recList->itemAt(at))
            if (tiles::SongDelegate::likeRect(m_recList->visualItemRect(item)).adjusted(-4, -4, 4, 4).contains(QPointF(at))) {
                addRecommended(m_recList->row(item));
                return true;
            }
    }
    if (watched->objectName() == "clockHeader" && event->type() == QEvent::Paint) {
        auto *w = static_cast<QPushButton *>(watched);
        QPainter p(w);
        const bool active = m_sortKey == SortKey::Duration;
        const QColor ink = active || w->underMouse() ? theme::c().text : theme::muted();
        // The lengths are right-aligned a little in from this edge; the
        // clock sits over the middle of a "3:16".
        icons::paint(p, icons::Icon::Clock, QRectF(w->width() - 25, 1, 16, 16), ink);
        if (active) {
            p.setPen(theme::accent());
            p.drawText(QRectF(0, 0, w->width() - 31, w->height()), Qt::AlignRight | Qt::AlignVCenter,
                       m_sortDescending ? QStringLiteral("▾") : QStringLiteral("▴"));
        }
        return true;
    }
    if (watched == m_playlistCover && m_open >= 0) {
        auto *header = static_cast<PlaylistHeader *>(m_playlistCover);
        if (event->type() == QEvent::ContextMenu) {
            auto *menuEvent = static_cast<QContextMenuEvent *>(event);
            if (header->coverRect().contains(menuEvent->pos())) {
                showPlaylistMenu(m_open, menuEvent->globalPos());
                return true;
            }
        }
        if (event->type() == QEvent::MouseMove)
            header->setCursor(header->coverRect().contains(static_cast<QMouseEvent *>(event)->position().toPoint())
                              ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (event->type() == QEvent::MouseButtonRelease &&
            static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton &&
            header->coverRect().contains(static_cast<QMouseEvent *>(event)->position().toPoint())) {
            chooseCover(m_open);
            return true;
        }
    }
    if (watched == m_playlistName && event->type() == QEvent::MouseButtonDblClick) {
        // On the name itself, and not the second click of a panel edge just
        // dragged over it.
        const QPoint at = static_cast<QMouseEvent *>(event)->position().toPoint();
        const int textWidth = m_playlistName->fontMetrics().horizontalAdvance(m_playlistName->text());
        const bool onText = at.x() <= textWidth + 8;
        const bool dragging = m_splitMoved.isValid() && m_splitMoved.elapsed() < 800;
        if (onText && !dragging)
            renamePlaylist(m_open);
        return true;
    }
    return QMainWindow::eventFilter(watched, event);
}

// The left panel (library or YouTube menu) set to `left` wide, then `done`
// with the width it got. Opening, a window too narrow for it grows by what
// it lacks, as far as the screen goes, rather than saying no; the window
// takes its new size a moment later, so the panel is opened again then. A
// window that still leaves no usable panel goes back to its size.
void MainWindow::openLeftPanel(int left, bool grow, const std::function<void(int)> &done)
{
    const auto open = [this, left] {
        const int total = m_split->sizes().value(0) + m_split->sizes().value(1);
        m_split->setSizes({left, total - left});
        return m_split->sizes().value(0);
    };
    const QList<int> before = m_split->sizes();
    const int got = open();
    if (!grow || got >= left || isMaximized() || isFullScreen() || !screen()) {
        done(got);
        return;
    }
    const QRect room = screen()->availableGeometry();
    const QRect frame = frameGeometry();
    const int more = qMin(left - got, room.width() - frame.width());
    if (more <= 0) {
        done(got);
        return;
    }
    // Not drawn half open meanwhile: as it was until the window is wider.
    m_split->setSizes(before);
    const int x = qBound(room.left(), frame.x(), room.right() + 1 - (frame.width() + more));
    const QRect was = geometry();
    setGeometry(was.translated(x - frame.x(), 0).adjusted(0, 0, more, 0));
    QTimer::singleShot(60, this, [this, open, before, was, done] {
        const int now = open();
        if (now >= qRound(150 * theme::zoom())) {
            done(now);
            return;
        }
        m_split->setSizes(before);
        setGeometry(was);
        done(before.value(0));
    });
}

void MainWindow::snapCompactLibrary()
{
    // Covers only is covers wide: with the chips' width as the line, a
    // panel left between the two (zoomed in, or let go there) stood wide
    // with its covers in the middle of it.
    if (!m_compact || m_videoFull || !m_split)
        return;
    const QList<int> sizes = m_split->sizes();
    if (sizes.value(0) <= compactWidth() + 4)
        return;
    const int total = sizes.value(0) + sizes.value(1);
    m_split->setSizes({compactWidth(), total - compactWidth()});
    syncSearchWidth();
}

void MainWindow::restoreLibraryWidth()
{
    if (m_videoFull || !m_restoreLibraryUntil.isValid() || m_restoreLibraryUntil.elapsed() > 1000)
        return;
    const QList<int> sizes = m_split->sizes();
    const int total = sizes.value(0) + sizes.value(1);
    m_split->setSizes({m_libraryWidthBeforeFull, total - m_libraryWidthBeforeFull});
    setLibraryCompact(m_compactBeforeFull);
    syncSearchWidth();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    saveGeometrySoon();
    fitTabs();
    restoreLibraryWidth();
    // Narrowed until the library is squeezed below its full width, it goes
    // covers-only and covers wide: only a dragged edge did that before, so
    // a small window kept a wide strip with the covers in its middle.
    QTimer::singleShot(0, this, [this] {
        if (!m_split || m_videoFull || isMinimized())
            return;
        if (!m_compact && m_split->sizes().value(0) < compactBelow())
            setLibraryCompact(true);
        snapCompactLibrary();
    });
    layoutHeader();
    syncSearchWidth();
    updatePanelVisibility();
    if (m_playlistCover)
        foldHeader();
    // The picture held still while the window changes size, as while a
    // panel's edge is dragged: mpv redrawn at every size stood a frame at
    // its old size over the list beside it, and on the way into or out of
    // full screen showed in its new place over the old picture, or black
    // (filmed). It comes back once the size has settled.
    if (videoShowing() && !isMinimized()) {
        startSurfaceDrag();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        placeSurface();
    }
    schedulePlace();
}

bool MainWindow::dragOrResize(QObject *watched, QEvent *event)
{
    // The window is dragged by its top strip and resized at its edges
    // through Qt as well as through WM_NCHITTEST: once a video has played,
    // Qt keeps a child window over the whole client area and Windows asks
    // that one where the mouse is, so the strip no longer read as a title
    // bar. Qt still hands the mouse to the widgets, and these calls go to
    // Windows' own move and size loops (snapping included).
    const QEvent::Type type = event->type();
    if (type == QEvent::Leave && watched == this && m_edgeCursor) {
        QGuiApplication::restoreOverrideCursor();
        m_edgeCursor = false;
        return false;
    }
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonDblClick && type != QEvent::MouseMove)
        return false;
    auto *widget = qobject_cast<QWidget *>(watched);
    if (!widget || widget->window() != this || !windowHandle() || m_videoFull)
        return false;
    auto *mouse = static_cast<QMouseEvent *>(event);
    const QPoint at = mapFromGlobal(mouse->globalPosition().toPoint());
    Qt::Edges edges;
    if (!isMaximized()) {
        const int m = 6;
        if (at.x() < m) edges |= Qt::LeftEdge;
        if (at.x() >= width() - m) edges |= Qt::RightEdge;
        if (at.y() < m) edges |= Qt::TopEdge;
        if (at.y() >= height() - m) edges |= Qt::BottomEdge;
    }
    if (type == QEvent::MouseMove) {
        if (mouse->buttons() != Qt::NoButton)
            return false;
        if (edges) {
            const bool diagonal = (edges & (Qt::LeftEdge | Qt::RightEdge)) && (edges & (Qt::TopEdge | Qt::BottomEdge));
            const bool falling = edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge);
            const Qt::CursorShape shape = diagonal ? (falling ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor)
                                          : (edges & (Qt::LeftEdge | Qt::RightEdge)) ? Qt::SizeHorCursor : Qt::SizeVerCursor;
            if (m_edgeCursor)
                QGuiApplication::changeOverrideCursor(shape);
            else
                QGuiApplication::setOverrideCursor(shape);
            m_edgeCursor = true;
        } else if (m_edgeCursor) {
            QGuiApplication::restoreOverrideCursor();
            m_edgeCursor = false;
        }
        return false;
    }
    if (mouse->button() != Qt::LeftButton)
        return false;
    if (type == QEvent::MouseButtonPress && edges) {
        windowHandle()->startSystemResize(edges);
        return true;
    }
    if (at.y() >= kTopBar)
        return false;
    for (QWidget *w = widget; w; w = w->parentWidget())
        if (m_chromeButtons.contains(w))
            return false;   // buttons and the search box stay clickable
    if (type == QEvent::MouseButtonDblClick) {
        HWND hwnd = reinterpret_cast<HWND>(winId());
        ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
    } else {
        windowHandle()->startSystemMove();
    }
    return true;
}

void MainWindow::moveEvent(QMoveEvent *event)
{
    QMainWindow::moveEvent(event);
    saveGeometrySoon();
    keepMiniInCorner();
    schedulePlace();   // the windows over the picture follow
    // Dropped on another screen's top edge, Windows maximises it there but
    // puts the normal place back where the drag began; Qt still calls the
    // window normal at this move, so Windows' own word is asked a bit later.
    QTimer::singleShot(0, this, [this] { keepNormalPlaceOnScreen(); });
}

void MainWindow::startTour()
{
    // From the songs' home, where everything it points at is in view.
    if (m_youtubeLayout)
        setYouTubeLayout(false, false);
    showHome();
    QList<Tour::Step> steps;
    steps.append({m_libraryPanel, {}, T("Your library"),
                  T("Your playlists and folders. The + button makes a new playlist or imports yours "
                                 "from Spotify; right-click a list for its colour, cover and more.")});
    steps.append({m_searchButton, {}, T("Search"),
                  T("Songs, artists, albums and YouTube videos. Paste a YouTube link to play it.")});
    steps.append({m_youtubeButton, {}, T("Songs and videos"),
                  T("This switches to the YouTube side: your home feed, the channels you follow, "
                                 "history, and videos that play right here.")});
    steps.append({m_nowPlaying, {}, T("The player"),
                  T("Play, shuffle and repeat. The microphone shows the lyrics, the list the queue; "
                                 "click the cover to open what is playing.")});
    steps.append({m_gearButton, {}, T("Settings"),
                  T("Quality, themes and colours, Discord, skipping sponsors and more. "
                                 "The search at its top finds any setting.")});
    new Tour(this, steps);
}

void MainWindow::saveGeometrySoon()
{
    // Kept as the window is moved or sized, not only on close: an update,
    // a crash or a forced quit skipped closeEvent, and the window opened
    // again where it was long ago, on the other screen (Batin, 2026-12-06).
    if (!m_geometrySave) {
        m_geometrySave = new QTimer(this);
        m_geometrySave->setSingleShot(true);
        m_geometrySave->setInterval(800);
        connect(m_geometrySave, &QTimer::timeout, this, [this] {
            if (isVisible() && !isMinimized() && !m_videoFull)
                keepGeometry();
        });
    }
    m_geometrySave->start();
}

void MainWindow::keepGeometry()
{
    // Maximised, Qt's own says where the window goes when it is made smaller
    // 16 px in on every side, and a taskbar on the left moved it by its width
    // at every start (Batin, 2026-12-29). Windows' word for it is kept beside.
    QSettings settings;
    settings.setValue("window/geometry", saveGeometry());
    if (!isMaximized()) {
        settings.setValue("window/place", geometry());
        return;
    }
    if (!m_normalAtStart.isNull())
        return;   // not told yet: what is kept stands
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    WINDOWPLACEMENT wp{sizeof(wp)};
    // Maximised by Qt alone, Windows takes the whole screen for its normal place.
    if ((IsZoomed(hwnd) || IsIconic(hwnd)) && GetWindowPlacement(hwnd, &wp)) {
        const RECT &r = wp.rcNormalPosition;
        settings.setValue("window/normalPlace", QRect(r.left, r.top, r.right - r.left, r.bottom - r.top));
    } else {
        settings.remove("window/normalPlace");
    }
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (m_normalAtStart.isNull())
        return;
    // After the show: Windows takes the place a window has then as its normal one.
    QTimer::singleShot(0, this, [this] {
        const QRect place = std::exchange(m_normalAtStart, QRect());
        m_normalTold = QRect();
        const HWND hwnd = reinterpret_cast<HWND>(winId());
        const RECT normal{place.left(), place.top(), place.left() + place.width(), place.top() + place.height()};
        WINDOWPLACEMENT wp{sizeof(wp)};
        if (!place.isValid() || !GetWindowPlacement(hwnd, &wp) || (!IsZoomed(hwnd) && !IsIconic(hwnd)))
            return;
        // On a screen gone since, Qt's choice stands.
        const HMONITOR there = MonitorFromRect(&normal, MONITOR_DEFAULTTONULL);
        if (!there || there != MonitorFromRect(&wp.rcNormalPosition, MONITOR_DEFAULTTONEAREST))
            return;
        wp.rcNormalPosition = normal;
        wp.showCmd = IsIconic(hwnd) ? SW_SHOWMINNOACTIVE : SW_SHOWMAXIMIZED;
        SetWindowPlacement(hwnd, &wp);   // as it is: nothing moves
    });
}

void MainWindow::keepNormalPlaceOnScreen()
{
    // Maximised and taken to another screen (dragged by the strip, or
    // Win+Shift+arrow), the window's normal place stayed on the first one.
    // Minimised and brought back (Win+3, the taskbar), Windows maximises it
    // on the screen of that place: it jumped back to the first screen. The
    // normal place goes along, the same spot on the new screen's work area.
    HWND hwnd = reinterpret_cast<HWND>(winId());
    const QRect told = std::exchange(m_normalTold, QRect());
    if (!IsZoomed(hwnd) || m_videoFull)
        return;
    WINDOWPLACEMENT wp{sizeof(wp)};
    // Qt writes the normal place in the screen's coordinates where Windows
    // counts from the work area: with a taskbar on the left, each time the
    // window was maximised and made smaller it came out 40 px further right
    // (Batin, 2026-12-29). What Windows had goes back.
    if (told.isValid() && GetWindowPlacement(hwnd, &wp)) {
        const RECT right{told.left(), told.top(), told.left() + told.width(), told.top() + told.height()};
        if (!EqualRect(&right, &wp.rcNormalPosition)) {
            wp.rcNormalPosition = right;
            wp.showCmd = SW_SHOWMAXIMIZED;
            SetWindowPlacement(hwnd, &wp);
        }
    }
    MONITORINFO here{sizeof(here)}, was{sizeof(was)};
    if (!GetWindowPlacement(hwnd, &wp) ||
        !GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &here) ||
        !GetMonitorInfo(MonitorFromRect(&wp.rcNormalPosition, MONITOR_DEFAULTTONEAREST), &was) ||
        EqualRect(&was.rcMonitor, &here.rcMonitor))
        return;
    // Placements are in workspace coordinates: each screen's corner is its
    // work area's (the taskbar left out), so a place is kept relative to
    // the screen's corner and fitted to its work area.
    const RECT &normal = wp.rcNormalPosition;
    const int workW = here.rcWork.right - here.rcWork.left, workH = here.rcWork.bottom - here.rcWork.top;
    const int w = std::min<int>(normal.right - normal.left, workW);
    const int h = std::min<int>(normal.bottom - normal.top, workH);
    const int x = here.rcMonitor.left + std::clamp<int>(normal.left - was.rcMonitor.left, 0, workW - w);
    const int y = here.rcMonitor.top + std::clamp<int>(normal.top - was.rcMonitor.top, 0, workH - h);
    wp.rcNormalPosition = {x, y, x + w, y + h};
    wp.showCmd = SW_SHOWMAXIMIZED;
    SetWindowPlacement(hwnd, &wp);   // still maximised: nothing moves
}

void MainWindow::fitLibraryHead()
{
    // Zoomed in, or with the panel narrow, the chips with their counts and
    // the title were wider than the panel and ran over each other.
    if (!m_chips || !m_libraryPanel)
        return;
    const QMargins m = m_libraryPanel->layout()->contentsMargins();
    const int room = m_libraryPanel->width() - m.left() - m.right();
    static const char *names[] = {"All", "Songs", "Downloaded", "Imported"};
    constexpr int kChips = 4;
    // Without their counts the chips are as narrow as they go; the panel
    // goes covers-only below that (they were squashed to "ong", "de").
    for (int i = 0; i < kChips; ++i)
        m_chips->button(i)->setText(T(names[i]));
    m_chips->button(Songs)->hide();   // the same as All since the video lists went to the YouTube side
    m_chipsWidth = m_chipRow->layout()->sizeHint().width() + m.left() + m.right() + 8;
    for (bool counts : {true, false}) {
        for (int i = 0; i < kChips; ++i) {
            QAbstractButton *chip = m_chips->button(i);
            const QVariant count = chip->property("count");
            chip->setText(counts && count.isValid() ? QStringLiteral("%1 %2").arg(T(names[i])).arg(count.toInt())
                                                    : T(names[i]));
        }
        if (m_chipRow->layout()->sizeHint().width() <= room)
            break;
    }
    int buttons = 0;
    for (QWidget *w : std::initializer_list<QWidget *>{m_collapse, m_libraryFind, m_viewToggle, m_addButton})
        buttons += w->sizeHint().width() + m_libraryHead->layout()->spacing();
    m_libraryTitle->setText(m_libraryTitle->fontMetrics().elidedText(T("Your Library"), Qt::ElideRight, qMax(0, room - buttons)));
}

int MainWindow::compactBelow() const
{
    return qMax(kCompactBelow, m_chipsWidth);
}

void MainWindow::syncSearchWidth()
{
    // The search box spans the library panel below it, edge to edge.
    if (!m_search || !m_split)
        return;
    const int panel = m_split->sizes().value(0);
    // Less the Home button (34 px at 100%, as in the style sheet) and its gap.
    const qreal z = theme::chromeZoom();
    int width = qMax(int(220 * z), panel - qRound(34 * z) - 8);
    // And no wider than the bar has room for beside its buttons: zoomed in a
    // narrow window it ran under Home and the profile picture.
    if (m_topBar) {
        const auto *row = m_topBar->layout();
        int others = row->contentsMargins().left() + row->contentsMargins().right() + 10;
        for (QWidget *w : std::as_const(m_chromeButtons))
            if (w != m_search && w != m_tabStrip && w->isVisible())
                others += w->sizeHint().width() + row->spacing();
        width = qMin(width, m_topBar->width() - others - 8);
    }
    m_search->setFixedWidth(qMax(120, width));
}

void MainWindow::openPlayingList()
{
    // A video list goes to its watch page, also while mpv plays it in its own
    // window: that page is where it is brought back from.
    if ((m_mpvEmbedded || m_videoPoppedOut) && m_mpv.connected() &&
        (!m_mpv.property("user-data/ghost/audio").toBool() || songVideo())) {
        // A YouTube video seen from the music layout: its page belongs to
        // the YouTube layout, so the switch comes first (Batın, 2026-11-08:
        // the page opened among the music menus). A song's video stays.
        const bool youtubeVideo = !m_mpv.property("user-data/ghost/audio").toBool();
        if (youtubeVideo && !m_youtubeLayout) {
            setYouTubeLayout(true, true, [this] { showVideoPage(); });
            return;
        }
        showVideoPage();
        return;
    }
    QString playing = playingListPath();
    int at = -1;
    if (playing.isEmpty() && !m_mpv.connected()) {
        // Just started: the bar shows the song kept from the last run, and
        // mpv is not there to say its list until play (2026-11-11).
        QSettings settings;
        playing = settings.value("resume/list").toString();
        if (!playing.isEmpty() && QFileInfo::exists(playing))
            playing = QFileInfo(playing).absoluteFilePath();
        else
            playing.clear();
        at = settings.value("resume/pos", -1).toInt();
    }
    const auto &all = m_library.playlists();
    for (int i = 0; i < all.size(); ++i) {
        if (QFileInfo(all[i].path).absoluteFilePath().compare(playing, Qt::CaseInsensitive) != 0)
            continue;
        openPlaylist(i);
        if (m_playingRow >= 0)
            QTimer::singleShot(0, this, [this] {
                m_songs->scrollToItem(m_songs->item(m_playingRow), QAbstractItemView::PositionAtCenter);
            });
        return;
    }
    // Played from a search (a song's radio, "1 of 50"): its list as a page,
    // the song playing marked, to be kept as "Ghost Engine Radio #n"
    // (Batın, 2026-11-09).
    if (!playing.isEmpty() &&
        QDir::cleanPath(QFileInfo(playing).absolutePath()).compare(foundFolder(), Qt::CaseInsensitive) == 0)
        showRadioList(playing, at);
}

QString MainWindow::playingTarget() const
{
    const QString source = m_mpv.property("user-data/ghost/source").toString();
    const QString id = youtube::videoId(source.isEmpty() ? m_mpv.property("path").toString() : source);
    return id.isEmpty() ? QString() : QStringLiteral("https://www.youtube.com/watch?v=") + id;
}

// Liked songs is newest first: what was just added to its end goes on top.
static void likedOnTop(const QString &path, int before)
{
    const int after = Playlist::peek(path).readEntries().size();
    if (before <= 0 || after <= before)
        return;
    QVector<int> order;
    for (int i = after - 1; i >= before; --i)
        order << i;
    for (int i = 0; i < before; ++i)
        order << i;
    Playlist::writeOrder(path, order);
}

QString MainWindow::likedPath(bool make)
{
    QSettings settings;
    QString path = settings.value("liked/path").toString();
    if (!path.isEmpty() && QFileInfo::exists(path)) {
        // Newest first, as Spotify's Liked songs (Batin, 2026-12-05): the
        // list kept before 1.7 grew at the end, so it is turned over once.
        if (!settings.value("liked/newestFirst").toBool()) {
            const int n = Playlist::peek(path).readEntries().size();
            QVector<int> order;
            for (int i = n - 1; i >= 0; --i)
                order << i;
            if (n < 2 || Playlist::writeOrder(path, order)) {
                settings.setValue("liked/newestFirst", true);
                // The library may have read it the old way round already.
                if (n >= 2)
                    QTimer::singleShot(0, this, [this] { rescan(); });
            }
        }
        return path;
    }
    if (!make)
        return {};
    path = m_library.createPlaylist(QStringLiteral("Liked songs"), QString());
    settings.setValue("liked/newestFirst", true);
    if (!path.isEmpty())
        settings.setValue("liked/path", path);
    m_likedKnown = false;   // its cover follows
    return path;
}

void MainWindow::toggleLiked()
{
    const auto [first, track] = playingSong();
    // Every artist, as YouTube Music credits them: a song liked as "Metukan
    // - ..." showed among Metukan's liked songs but not Langa's or Moozy's
    // (Batin, 2026-12-11). Only a credit that names the first one.
    QString artist = m_mpv.property("metadata/by-key/artist").toString().trimmed();
    if (artist.isEmpty() || !artist.contains(first, Qt::CaseInsensitive))
        artist = first;
    toggleLiked(playingTarget(), track.isEmpty() ? m_mpv.property("media-title").toString().trimmed()
                                                 : (artist.isEmpty() ? track : artist + QStringLiteral(" - ") + track));
    updateMedia();   // the taskbar's like button too
}

void MainWindow::setProfileSong(const QString &target, const QString &title, const QString &artist, const QString &lines)
{
    QSettings settings;
    QString id = youtube::videoId(target);
    if (id.isEmpty())
        id = idForTarget(target);
    if (title.isEmpty() || id.isEmpty()) {
        for (const char *key : {"profile/songTarget", "profile/songTitle", "profile/songArtist", "profile/songLines"})
            settings.remove(QLatin1String(key));
        if (!title.isEmpty())
            toast(T("Play the song once, then put it on your profile."));
    } else {
        settings.setValue("profile/songTarget", QStringLiteral("https://www.youtube.com/watch?v=") + id);
        settings.setValue("profile/songTitle", title);
        settings.setValue("profile/songArtist", artist);
        settings.setValue("profile/songLines", lines);
        toast(lines.isEmpty() ? T("On your profile") : T("On your profile, with those lines"));
    }
    showProfileSong();
}

void MainWindow::showProfileSong()
{
    const QSettings settings;
    const QString id = youtube::videoId(settings.value("profile/songTarget").toString());
    m_profilePage->setFeatured(id.isEmpty() ? QPixmap() : m_covers.get(id, ThumbnailCache::Size::Card),
                               id.isEmpty() ? QString() : settings.value("profile/songTitle").toString(),
                               settings.value("profile/songArtist").toString(), settings.value("profile/songLines").toString());
}

QSet<QString> MainWindow::likedIds()
{
    QSet<QString> liked;
    const QString path = likedPath(false);
    if (!path.isEmpty())
        for (const PlaylistEntry &e : Playlist::peek(path).readEntries())
            liked.insert(youtube::videoId(e.target));
    return liked;
}

void MainWindow::markLikedRows()
{
    const QSet<QString> liked = likedIds();
    if (m_searchPage)
        m_searchPage->refreshLiked();
    for (int row = 0; row < m_songs->count(); ++row) {
        QListWidgetItem *item = m_songs->item(row);
        item->setData(tiles::kLikedRole, liked.contains(idForTarget(item->data(Qt::UserRole).toString())));
    }
}

void MainWindow::toggleLiked(const QString &given, const QString &title)
{
    // A song line found by search (ytdl://ytsearch1:...) is kept as the
    // video it resolved to.
    QString id = youtube::videoId(given);
    if (id.isEmpty())
        id = idForTarget(given);
    if (id.isEmpty()) {
        toast(T("Play the song once, then like it."));
        return;
    }
    const QString target = QStringLiteral("https://www.youtube.com/watch?v=") + id;
    const QString path = likedPath(true);
    if (path.isEmpty()) {
        toast(T("Liked songs couldn't be made."));
        return;
    }
    const QVector<PlaylistEntry> entries = Playlist::peek(path).readEntries();
    QVector<int> keep;
    for (int i = 0; i < entries.size(); ++i)
        if (youtube::videoId(entries[i].target) != id)
            keep << i;
    bool ok;
    if (keep.size() < entries.size()) {
        ok = Playlist::writeOrder(path, keep);
        if (ok)
            toast(T("Removed from Liked songs"));
    } else {
        // A new like goes on top: Liked songs is newest first.
        ok = Playlist::append(path, {PlaylistEntry{title, target, {}}});
        if (ok)
            likedOnTop(path, entries.size());
        if (ok)
            toast(T("Added to Liked songs"));
    }
    if (!ok) {
        toast(T("Liked songs couldn't be written."));
        return;
    }
    // The library shows the new count; the page open stays open (Liked songs
    // too, with the change), where it was.
    rescan();
    markLikedRows();
    m_nowPlaying->refreshLike();
}

void MainWindow::showRadioList(const QString &path, int at)
{
    const Playlist list = Playlist::peek(path);
    const QVector<PlaylistEntry> entries = list.readEntries();
    QVector<ytmusic::Item> songs;
    for (const PlaylistEntry &e : entries) {
        ytmusic::Item it;
        it.kind = list.audio ? ytmusic::Kind::Song : ytmusic::Kind::Video;
        it.id = youtube::videoId(e.target);
        // "<artist> - <title>", as the line was written.
        const int dash = e.title.indexOf(QStringLiteral(" - "));
        it.artist = dash > 0 ? e.title.left(dash).trimmed() : QString();
        it.title = dash > 0 ? e.title.mid(dash + 3).trimmed() : e.title.trimmed();
        const int seconds = m_resolver.durationFor(it.id);
        it.duration = seconds > 0 ? QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'))
                                  : QStringLiteral(" ");
        if (!it.id.isEmpty())
            songs << it;
    }
    int n = 1;
    for (const Playlist &p : m_library.playlists()) {
        static const QRegularExpression numbered(QStringLiteral(R"(^Ghost Engine Radio #(\d+)$)"));
        const auto m = numbered.match(p.name);
        if (m.hasMatch())
            n = qMax(n, m.captured(1).toInt() + 1);
    }
    const QString title = list.name.isEmpty() ? T("Radio") : list.name;
    if (at < 0)
        at = m_mpv.property("playlist-pos").toInt();
    if (m_pages->currentWidget() != m_searchPage) {
        QWidget *now = m_pages->currentWidget();
        m_beforeSearch = now == m_videoPage || now == m_lyricsView ? m_pages->widget(0) : now;
    }
    m_pages->setCurrentWidget(m_searchPage);
    m_searchPage->showLocalList(title, T("Radio  •  %1 songs, playing %2").arg(songs.size()).arg(at + 1),
                                songs, at, QStringLiteral("Ghost Engine Radio #%1").arg(n));
}

void MainWindow::goToArtist(const QString &artists, const QString &videoId)
{
    // "A & B", "A, B & C", "A x B", "A feat. B": the first one's page.
    static const QRegularExpression between(QStringLiteral(R"(\s*(?:,|&| x | X |\bfeat\.?|\bft\.?|\bwith\b)\s*)"));
    const QString name = artists.split(between, Qt::SkipEmptyParts).value(0).trimmed();
    if (name.isEmpty())
        return;
    // An artist is the music side's: from the YouTube side, back to it.
    if (m_youtubeLayout) {
        setYouTubeLayout(false, true, [this, artists, videoId] { goToArtist(artists, videoId); });
        return;
    }
    if (m_pages->currentWidget() != m_searchPage) {
        QWidget *now = m_pages->currentWidget();
        m_beforeSearch = now == m_videoPage || now == m_lyricsView ? m_pages->widget(0) : now;
    }
    m_pages->setCurrentWidget(m_searchPage);
    // The song's video tells which of the artists of that name it is
    // (findArtistOfSong checks the name, so "Moozy, Manzy" still opens Moozy).
    m_searchPage->openArtistNamed(name, videoId);
}

void MainWindow::chooseCover(int index)
{
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    const QString picked = QFileDialog::getOpenFileName(this, T("Choose a cover"),
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
        T("Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
    if (picked.isEmpty())
        return;
    const QImage picture(picked);
    if (picture.isNull()) {
        ghost::Box::warning(this, T("Choose a cover"), T("That picture couldn't be read."));
        return;
    }
    // The user picks the square; it is kept no bigger than the largest
    // place a cover is drawn.
    CoverCropDialog crop(picture, this);
    if (crop.exec() != QDialog::Accepted)
        return;
    QImage image = crop.cropped();
    const int side = qMin(image.width(), 640);
    image = image.scaled(side, side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QString target = customCoverPath(all[index].path);
    QDir().mkpath(QFileInfo(target).absolutePath());
    if (!image.save(target, "JPG", 92)) {
        ghost::Box::warning(this, T("Choose a cover"), T("The cover couldn't be saved."));
        return;
    }
    m_customCovers.remove(target);
    for (QListWidget *v : {m_libraryList, m_recentAdded, m_recentPlayed, m_topLists})
        v->viewport()->update();
    m_playlistCover->update();
}

void MainWindow::removeCover(int index)
{
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    const QString target = customCoverPath(all[index].path);
    QFile::remove(target);
    m_customCovers.remove(target);
    for (QListWidget *v : {m_libraryList, m_recentAdded, m_recentPlayed, m_topLists})
        v->viewport()->update();
    m_playlistCover->update();
}

void MainWindow::showSharedBy(const QString &tag)
{
    // "Shared by srew  ·  listens to BEGE, Jako, Lil Zey", with their avatar.
    const QJsonObject who = QJsonDocument::fromJson(tag.toUtf8()).object();
    const QString name = who.value("name").toString();
    if (name.isEmpty()) {
        m_sharedBy->hide();
        return;
    }
    QString text = T("Shared by <b>%1</b>").arg(name.toHtmlEscaped());
    QStringList top;
    for (const QJsonValue &v : who.value("top").toArray())
        top << v.toString().toHtmlEscaped();
    if (!top.isEmpty())
        text += T("  ·  listens to ") + top.join(QStringLiteral(", "));
    m_sharedText->setText(text);
    m_sharedText->setToolTip(who.value("handle").toString().isEmpty() ? QString()
                                 : QStringLiteral("@") + who.value("handle").toString());
    m_sharedAvatarUrl = who.value("avatar").toString();
    const QPixmap avatar = m_pictures.get(m_sharedAvatarUrl);
    const qreal dpr = devicePixelRatioF();
    QPixmap round(QSize(22, 22) * dpr);
    round.setDevicePixelRatio(dpr);
    round.fill(Qt::transparent);
    QPainter p(&round);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath circle;
    circle.addEllipse(QRectF(0, 0, 22, 22));
    p.setClipPath(circle);
    if (avatar.isNull())
        p.fillRect(QRectF(0, 0, 22, 22), theme::c().raisedHover);
    else
        p.drawPixmap(QRectF(0, 0, 22, 22), avatar, QRectF(avatar.rect()));
    p.end();
    m_sharedAvatar->setPixmap(round);
    m_sharedBy->setVisible(m_playlistCover->height() > 150 * theme::zoom());
}

void MainWindow::shareList(int index)
{
    // A copy of the list with who shares it written in (name, avatar, the
    // artists they play most), put on the clipboard as a file, the way
    // Explorer copies one: Ctrl+V in a Discord chat sends it. Whoever opens
    // it gets it in their library with the card under its name.
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    QFile source(all[index].path);
    if (!source.open(QIODevice::ReadOnly)) {
        toast(T("The playlist couldn't be read"));
        return;
    }
    const QString content = QString::fromUtf8(source.readAll());
    source.close();
    const QString eol = content.contains(QStringLiteral("\r\n")) ? QStringLiteral("\r\n") : QStringLiteral("\n");
    QStringList lines = content.split(QRegularExpression(QStringLiteral("\r?\n")));
    lines.erase(std::remove_if(lines.begin(), lines.end(), [](const QString &l) {
        return l.trimmed().startsWith(QStringLiteral("#GHOST_SHARED:"));   // a friend's card goes, ours comes
    }), lines.end());

    QJsonObject who;
    who["name"] = m_profile.known() ? m_profile.name() : qEnvironmentVariable("USERNAME");
    if (m_profile.known()) {
        who["handle"] = m_profile.handle();
        who["id"] = m_profile.id();
        who["avatar"] = m_profile.avatarUrl();
    }
    QJsonArray top;
    for (const auto &a : m_stats.topArtists(3))
        top.append(a.name);
    if (!top.isEmpty())
        who["top"] = top;
    who["at"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    const QString tag = QStringLiteral("#GHOST_SHARED:") + QString::fromUtf8(QJsonDocument(who).toJson(QJsonDocument::Compact));

    // After the header (#EXTM3U, #PLAYLIST:, #GHOST_AUDIO): #GHOST_AUDIO is
    // looked for in the first bytes only. Not at all when the user keeps
    // their name off shared lists (Settings > Privacy).
    const bool signName = QSettings().value("share/showName", true).toBool();
    int at = 0;
    while (at < lines.size() && lines[at].trimmed().startsWith('#') &&
           !lines[at].trimmed().startsWith(QStringLiteral("#EXTINF")) &&
           !lines[at].trimmed().startsWith(QStringLiteral("#GHOST_ADDED")))
        ++at;
    if (signName)
        lines.insert(at, tag);

    static const QRegularExpression forbidden(QStringLiteral(R"([\\/:*?"<>|]+)"));
    QString clean = all[index].name;
    clean.replace(forbidden, QStringLiteral(" ")).replace(QRegularExpression(QStringLiteral(R"(\s+)")), QStringLiteral(" "));
    clean = clean.trimmed();
    if (clean.isEmpty())
        clean = QStringLiteral("playlist");
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/Ghost Engine share");
    QDir().mkpath(folder);
    const QString target = folder + '/' + clean + QStringLiteral(".m3u");
    QFile out(target);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(lines.join(eol).toUtf8()) < 0) {
        toast(T("The copy to share couldn't be written"));
        return;
    }
    out.close();

    auto *mime = new QMimeData;
    mime->setUrls({QUrl::fromLocalFile(target)});
    // Explorer's own hint that this is a copy, not a move.
    mime->setData(QStringLiteral("application/x-qt-windows-mime;value=\"Preferred DropEffect\""),
                  QByteArray("\x01\x00\x00\x00", 4));
    QGuiApplication::clipboard()->setMimeData(mime);
    toast(T("Copied %1. Paste it into a Discord chat with Ctrl+V").arg(all[index].name));
}

void MainWindow::exportPlaylist(int index)
{
    // A copy to share, under the list's name with what Windows refuses in
    // file names taken out; whoever imports it gets their own random key.
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    static const QRegularExpression forbidden(QStringLiteral(R"([\\/:*?"<>|]+)"));
    QString clean = all[index].name;
    clean.replace(forbidden, QStringLiteral(" ")).replace(QRegularExpression(QStringLiteral(R"(\s+)")), QStringLiteral(" "));
    clean = clean.trimmed();
    if (clean.isEmpty())
        clean = QStringLiteral("playlist");
    const QString target = QFileDialog::getSaveFileName(this, T("Export a copy"),
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) + '/' + clean + ".m3u", T("Playlists (*.m3u)"));
    if (target.isEmpty())
        return;
    QFile::remove(target);
    if (!QFile::copy(all[index].path, target))
        ghost::Box::warning(this, T("Export a copy"), T("The copy couldn't be written there."));
}

void MainWindow::exportPlaylistText(int index)
{
    // One "Artist - Song" a line, which a converter such as TuneMyMusic
    // ("Free text") turns into a Spotify playlist (Batin, 2026-12-05). The
    // app never signs in to Spotify: the text goes on the clipboard and,
    // if wanted, in a file.
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    QStringList lines;
    for (const PlaylistEntry &e : all[index].readEntries()) {
        const QString line = e.title.simplified();
        if (!line.isEmpty())
            lines << line;
    }
    if (lines.isEmpty())
        return;
    const QString text = lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
    QApplication::clipboard()->setText(text);

    ghost::Box box(this);
    box.setWindowTitle(T("Export as text for Spotify"));
    box.setText(T("%1 songs copied as \"Artist - Song\", one a line.").arg(lines.size()));
    box.setInformativeText(T("Paste them into a converter such as TuneMyMusic (Free text) to make the list on Spotify."));
    QPushButton *save = box.addButton(T("Save as a file..."), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Ok);
    box.exec();
    if (box.clickedButton() != save)
        return;
    static const QRegularExpression forbidden(QStringLiteral(R"([\\/:*?"<>|]+)"));
    QString clean = all[index].name;
    clean.replace(forbidden, QStringLiteral(" ")).replace(QRegularExpression(QStringLiteral(R"(\s+)")), QStringLiteral(" "));
    clean = clean.trimmed();
    if (clean.isEmpty())
        clean = QStringLiteral("playlist");
    const QString target = QFileDialog::getSaveFileName(this, T("Export as text"),
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) + '/' + clean + ".txt", T("Text (*.txt)"));
    if (target.isEmpty())
        return;
    QFile file(target);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(text.toUtf8()) < 0)
        ghost::Box::warning(this, T("Export as text"), T("The file couldn't be written there."));
}

namespace {
// Its ground painted by hand: a style sheet's does not hold on a floating
// window, and the number stood bare on the video.
class ZoomPill : public QLabel {
public:
    using QLabel::QLabel;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(theme::c().tick, 1));
            p.setBrush(theme::c().raisedHover);
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), height() / 2.0 - 0.5, height() / 2.0 - 0.5);
        }
        QLabel::paintEvent(event);
    }
};
} // namespace

void MainWindow::changeZoom(qreal step)
{
    // Wheel steps gathered and applied once the wheel rests: each step
    // restyled and laid out every page, and a quick turn of the wheel froze
    // the app until Windows called it not responding (Batin, 2026-11-20).
    // A turn of the wheel is one change (Batin, 2026-11-21: it still jerked
    // through every step): the percentage shows at once, what it applies to
    // waits until the wheel has rested 350 ms, and is drawn in one go.
    const qreal from = m_zoomSoon && m_zoomSoon->isActive() ? m_zoomTarget : theme::zoom();
    m_zoomTarget = step == 0 ? 1.0 : qBound(0.7, qRound((from + step) * 10) / 10.0, 1.6);
    if (!m_zoomSoon) {
        m_zoomSoon = new QTimer(this);
        m_zoomSoon->setSingleShot(true);
        m_zoomSoon->setInterval(350);
        connect(m_zoomSoon, &QTimer::timeout, this, [this] {
            // Ctrl still held: more steps may come. Turned one at a time each
            // was applied by itself, and the app stood still at every one
            // (Batin, 2026-12-24). Applied once, when Ctrl is let go.
            if (QGuiApplication::queryKeyboardModifiers() & Qt::ControlModifier) {
                m_zoomSoon->start(60);
                return;
            }
            applyZoom(m_zoomTarget);
            QTimer::singleShot(700, m_zoomPill, &QWidget::hide);
        });
    }
    if (!m_zoomPill) {
        // A window of its own: mpv's picture is one too, and covered it on a
        // video's page (Batin, 2026-12-24).
        m_zoomPill = new ZoomPill(this, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint |
                                          Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
        m_zoomPill->setAlignment(Qt::AlignCenter);
        m_zoomPill->setAttribute(Qt::WA_TranslucentBackground);
        m_zoomPill->setAttribute(Qt::WA_ShowWithoutActivating);
    }
    // Fixed pixels, not the theme's: it must not change with what it shows.
    // The theme's raised card and its line: dark on dark was not seen.
    m_zoomPill->setStyleSheet(theme::css(QStringLiteral("QLabel { background: transparent; color: @textBright; border: none;"
                                                        " font-size: 15px; font-weight: 700; padding: 0 22px; }")));
    m_zoomPill->setText(T("%1%").arg(qRound(m_zoomTarget * 100)));
    m_zoomPill->resize(120, 44);
    m_zoomPill->move(centralWidget()->mapToGlobal(QPoint((centralWidget()->width() - 120) / 2, 70)));
    m_zoomPill->show();
    m_zoomPill->raise();
    m_zoomSoon->start(350);
}

void MainWindow::applyZoom(qreal zoom)
{
    if (qFuzzyCompare(zoom, theme::zoom()))
        return;
    // Nothing drawn half restyled: the old frame stays until the new one is
    // laid out whole (buttons stood shifted for a moment, and the window
    // looked broken while it restyled).
    setUpdatesEnabled(false);
    if (!m_compact)
        m_unfoldTo = m_split->sizes().value(0);
    theme::setZoom(*static_cast<QApplication *>(QCoreApplication::instance()), zoom);
    QSettings().setValue("window/zoom", theme::zoom());
    for (QListWidget *v : {m_libraryList, m_recentAdded, m_recentPlayed, m_topLists, m_songs})
        v->doItemsLayout();
    for (QListWidget *v : {m_recentAdded, m_recentPlayed, m_topLists})
        v->setFixedHeight(int((kTile + 70 + 26) * theme::zoom()));
    if (m_panel)
        m_panel->setMinimumWidth(qRound(340 * theme::zoom()));
    m_topBar->setFixedHeight(qRound(kTopBar * theme::chromeZoom()));
    m_libraryPanel->setMinimumWidth(compactWidth());
    if (m_compact) {
        const int total = m_split->sizes().value(0) + m_split->sizes().value(1);
        m_split->setSizes({compactWidth(), total - compactWidth()});
    }
    if (m_playlistCover)
        foldHeader();
    syncSearchWidth();
    fitLibraryHead();
    layoutHeader();
    if (m_settings)
        m_settings->showZoom(theme::zoom());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    setUpdatesEnabled(true);
    update();
    schedulePlace();   // mpv's picture follows the page's new sizes
    // Zoomed in, the library folded to its covers for want of room; zoomed
    // back out, it stayed so (2026-12-28).
    QTimer::singleShot(0, this, [this] {
        fitLibraryHead();
        if (!m_compact || m_unfoldTo < compactBelow() || m_videoFull)
            return;
        const int total = m_split->sizes().value(0) + m_split->sizes().value(1);
        m_split->setSizes({m_unfoldTo, total - m_unfoldTo});
        setLibraryCompact(m_split->sizes().value(0) < compactBelow());
        syncSearchWidth();
    });
}

void MainWindow::tieToApp(qint64 pid)
{
    // An mpv playing inside the app ends with it, also when the app does not
    // get to say so (a crash, or ended from Task Manager): before, it played
    // on with nothing left to stop it from. Its own children (yt-dlp, Ghost
    // RPC) go with it. One in its own window is left out and plays on, as
    // it does when the app is closed.
    if (!m_playerJob) {
        m_playerJob = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (m_playerJob)
            SetInformationJobObject(m_playerJob, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    }
    if (HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(pid))) {
        if (m_playerJob)
            AssignProcessToJobObject(m_playerJob, process);
        CloseHandle(process);
    }
}

QString MainWindow::memoryUsage() const
{
    // As Task Manager's Memory column counts it (private working set): the
    // app, mpv, and what mpv started (Ghost RPC for Discord).
    const auto privateMb = [](DWORD pid) -> double {
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!h)
            return 0;
        PROCESS_MEMORY_COUNTERS_EX2 counters{};
        counters.cb = sizeof(counters);
        double mb = 0;
        if (GetProcessMemoryInfo(h, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters), sizeof(counters)))
            mb = counters.PrivateWorkingSetSize / (1024.0 * 1024.0);
        CloseHandle(h);
        return mb;
    };
    // A process's command line (ntdll's ProcessCommandLineInformation, 60).
    const auto commandLine = [](DWORD pid) -> QString {
        using Query = LONG(WINAPI *)(HANDLE, int, PVOID, ULONG, PULONG);
        static const auto query = reinterpret_cast<Query>(
            reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
        HANDLE h = query ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
        if (!h)
            return {};
        QString out;
        ULONG size = 0;
        query(h, 60, nullptr, 0, &size);
        if (size > 0 && size < 65536) {
            QByteArray buffer(int(size), 0);
            if (query(h, 60, buffer.data(), size, &size) >= 0) {
                struct Text { USHORT length, maximum; PWSTR text; };
                const auto *t = reinterpret_cast<const Text *>(buffer.constData());
                out = QString::fromWCharArray(t->text, t->length / 2);
            }
        }
        CloseHandle(h);
        return out;
    };
    const double app = privateMb(GetCurrentProcessId());
    const DWORD mpv = m_mpv.connected() ? DWORD(m_mpv.property("pid").toLongLong()) : 0;
    double player = mpv ? privateMb(mpv) : 0, helpers = 0;
    // What mpv started (yt-dlp), and Ghost RPC wherever it came from: one
    // copy runs for every mpv after the one that started it, which may be
    // gone, so it was no child of this one and was left out (Batin, 2026-11-21).
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        const QString name = QString::fromWCharArray(entry.szExeFile).toLower();
        const bool child = mpv && entry.th32ParentProcessID == mpv;
        const bool rpc = !child && name.startsWith(QStringLiteral("python")) &&
                         commandLine(entry.th32ProcessID).contains(QStringLiteral("ghost_rpc.py"), Qt::CaseInsensitive);
        if (child || rpc)
            helpers += privateMb(entry.th32ProcessID);
    }
    CloseHandle(snapshot);
    QString text = T("About %1 MB: the app %2 MB").arg(qRound(app + player + helpers)).arg(qRound(app));
    if (mpv)
        text += T(", the player %1 MB").arg(qRound(player));
    if (helpers > 0.5)
        text += T(", Discord status %1 MB").arg(qRound(helpers));
    return text + QStringLiteral(".");
}

int MainWindow::playingFileIndex() const
{
    // Where the playing entry is in the list's file, from mpv's place: what
    // was queued or Autoplay added before it does not count. -1 unknown.
    if (!m_mpv.connected())
        return -1;
    const QVariantList entries = m_mpv.property("playlist").toList();
    const int pos = m_mpv.property("playlist-pos").toInt();
    if (pos < 0 || pos >= entries.size())
        return -1;
    int index = pos;
    for (int i = 0; i < pos; ++i) {
        const QVariantMap e = entries[i].toMap();
        if (m_queueIds.contains(e.value("id").toLongLong()) || m_autoplayTitles.contains(e.value("filename").toString()))
            --index;
    }
    return index;
}

void MainWindow::markPlaying()
{
    // The song mpv is on, when the list open here is the one it plays.
    const auto &all = m_library.playlists();
    const bool same = m_open >= 0 && m_open < all.size() && m_mpv.connected() &&
        playingListPath()
            .compare(QFileInfo(all[m_open].path).absoluteFilePath(), Qt::CaseInsensitive) == 0;
    // Matched by the entry itself, not its position: shuffled, mpv's order
    // is no longer the file's.
    const QString current = same ? m_mpv.property("path").toString() : QString();
    // A song twice in the list (a Spotify list had one song under two
    // links, 2026-12-05): the one nearest mpv's place, not the first, which
    // lit row 806 while 961 played.
    int playing = -1;
    int nearest = INT_MAX;
    const int expected = playingFileIndex();
    for (int row = 0; row < m_songs->count() && !current.isEmpty(); ++row) {
        if (m_songs->item(row)->data(Qt::UserRole).toString() != current)
            continue;
        const int distance = expected < 0 ? 0 : qAbs(m_songs->item(row)->data(tiles::kNumberRole).toInt() - 1 - expected);
        if (distance < nearest) {
            nearest = distance;
            playing = row;
        }
    }
    for (int row = 0; row < m_songs->count(); ++row)
        m_songs->item(row)->setData(tiles::kPlayingRole, row == playing);
    m_playingRow = playing;
    if (m_nowPlaying)
        m_nowPlaying->refreshPosition();   // its number may be this row now
}

void MainWindow::toggleLyrics()
{
    // The microphone opens the lyrics and, pressed again, goes back to the
    // page that was open, as Spotify's does.
    if (m_pages->currentWidget() == m_lyricsView) {
        m_pages->setCurrentWidget(m_beforeLyrics ? m_beforeLyrics : m_pages->widget(0));
        m_nowPlaying->setLyricsOpen(false);
        return;
    }
    m_beforeLyrics = m_pages->currentWidget();
    if (m_lyricsKey.isEmpty())
        lookUpLyrics();
    m_lyricsView->setPosition(m_mpv.property("time-pos").toDouble());
    m_pages->setCurrentWidget(m_lyricsView);
    m_nowPlaying->setLyricsOpen(true);
}

std::pair<QString, QString> MainWindow::playingSong() const
{
    // The list's own "Artist - Track" is cleaner than a YouTube title; the
    // title is the fallback for a song opened on its own.
    QString title;
    const QString list = playingListPath();
    const QString path = m_mpv.property("path").toString();
    if (!list.isEmpty()) {
        Playlist p;
        p.path = list;
        for (const PlaylistEntry &e : p.readEntries())
            if (e.target == path) { title = e.title; break; }
    }
    if (title.isEmpty())
        title = m_mpv.property("media-title").toString();
    auto [track, artist] = splitTitle(title);
    if (artist.isEmpty())
        artist = m_mpv.property("metadata/by-key/artist").toString();
    if (artist.isEmpty())
        artist = m_mpv.property("metadata/by-key/uploader").toString().remove(QStringLiteral(" - Topic"));
    // What a lyrics site does not have in its titles: "(Official Video)",
    // "[Lyrics]", "- Super Slowed", "ft. Someone"; and only the first of
    // several artists.
    static const QRegularExpression noise(QStringLiteral(
        R"(\s*[\(\[][^\)\]]*(official|video|lyric|audio|visuali[sz]er|clip|klip|hd|4k|prod|slowed|sped|speed|reverb|nightcore|remix)[^\)\]]*[\)\]])"
        R"(|\s+-\s+((super|ultra)\s+)?(slowed|sped up|speed up|reverb|nightcore).*$)"
        R"(|\s+(ft\.?|feat\.?)\s+.*$)"
        R"(|\s+(\||//)\s+.*$)"), QRegularExpression::CaseInsensitiveOption);   // "NAZAR | Prod. By Bugy"
    track.remove(noise);
    artist = artist.split(QRegularExpression(QStringLiteral(R"(\s*(,|&| x | X |feat\.?|ft\.?)\s*)"))).value(0);
    return {artist.trimmed(), track.trimmed()};
}

void MainWindow::lookUpLyrics()
{
    if (!m_mpv.connected())
        return;
    const auto [artist, track] = playingSong();
    if (track.isEmpty())
        return;
    const QString key = LyricsSource::keyFor(artist, track);
    if (key == m_lyricsKey)
        return;
    m_lyricsKey = key;
    m_lyrics = Lyrics();
    m_panel->setLyrics(m_lyrics, true);
    m_lyricsView->setSearching(artist.isEmpty() ? track : artist + QStringLiteral(" · ") + track);
    m_lyricsView->setSearchText((artist + ' ' + track).trimmed());
    m_lyricsSource.fetch(artist, track, m_mpv.property("duration").toDouble());
}

void MainWindow::tintLyrics()
{
    // The page takes the playing song's cover colour, kept dark enough for
    // white words.
    QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
    if (id.isEmpty())
        id = youtube::videoId(m_mpv.property("path").toString());
    const QPixmap cover = m_covers.get(id, ThumbnailCache::Size::Card);
    if (cover.isNull()) {
        m_lyricsView->setTint(QColor());
        return;
    }
    const QColor avg = cover.toImage().scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixelColor(0, 0);
    m_lyricsView->setTint(QColor::fromHsv(avg.hsvHue(), qMin(avg.hsvSaturation(), 170), qBound(60, avg.value(), 110)));
}

void MainWindow::showShortcuts()
{
    m_open = -1;
    m_libraryList->clearSelection();
    m_pages->setCurrentWidget(m_shortcutsScroll);
    m_nowPlaying->setLyricsOpen(false);
}

void MainWindow::toggleSubtitles()
{
    // On and off, as YouTube's C: mpv's own cycle went through every language
    // before it came to off.
    // On: the one last on, or the first language of Settings it has.
    const QStringList langs = QSettings().value("subs/langs", QStringList{"en"}).toStringList();
    qsizetype best = langs.size();
    QVariant first, last;
    for (const QVariant &v : m_mpv.property("track-list").toList()) {
        const QVariantMap t = v.toMap();
        if (t.value("type").toString() != QLatin1String("sub"))
            continue;
        const QString name = t.value("lang").toString() + QLatin1Char('|') + t.value("title").toString();
        if (t.value("selected").toBool()) {
            keepSubtitles(QStringLiteral("no"));
            m_mpv.setProperty("sid", "no");
            return;
        }
        const QString lang = t.value("lang").toString().remove(QStringLiteral("-orig"));
        qsizetype place = langs.indexOf(lang);
        if (place < 0)
            place = langs.size();
        if (!first.isValid() || place < best) {
            first = t.value("id");
            best = place;
        }
        if (name == m_lastSubtitle)
            last = t.value("id");
    }
    if (first.isValid()) {
        m_subtitlePicked.start();
        m_mpv.setProperty("sid", last.isValid() ? last : first);
        keepSubtitles(last.isValid() ? last : first);
    }
}

void MainWindow::keepSubtitles(const QVariant &sid)
{
    // Turned on or off at one video, they are so at the next, as on YouTube;
    // each video opened without them unless Settings said otherwise (Batin
    // missed them, 2026-12-24). In the language picked, then those of Settings.
    QSettings settings;
    bool on = false;
    QString lang;
    for (const QVariant &v : m_mpv.property("track-list").toList()) {
        const QVariantMap t = v.toMap();
        if (t.value("type").toString() != QLatin1String("sub"))
            continue;
        const QString code = t.value("lang").toString();
        if (t.value("id") == sid) {
            on = true;
            lang = QString(code).remove(QStringLiteral("-orig"));
        }
        if (t.value("id") == sid || (sid.toString() == QLatin1String("no") && t.value("selected").toBool()))
            m_lastSubtitle = code + QLatin1Char('|') + t.value("title").toString();
    }
    if (sid.toString() != QLatin1String("no") && !on)
        return;   // no such track
    settings.setValue("subs/last", m_lastSubtitle);
    settings.setValue("subs/on", on);
    if (on)
        settings.setValue("subs/first", lang);
    const QString order = on ? subtitleOrder(settings.value("subs/langs", QStringList{"en"}).toStringList()) : QString();
    mpvconf::setValue("slang", order);
    m_mpv.setProperty("slang", order);
    m_settings->setSubtitlesOn(on);
}

QString MainWindow::subtitleOrder(const QStringList &languages)
{
    // The one picked last comes first, while Settings still has it.
    QString first = QSettings().value("subs/first").toString();
    QStringList order = languages;
    if (order.removeAll(first) > 0)
        order.prepend(first);
    return order.join(',');
}

void MainWindow::captionsSaid(const QString &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    const QString name = T(o.value("name").toString());
    if (name.isEmpty())
        return;
    if (o.value("what").toString() == QLatin1String("arrived")) {
        toast(T("%1 subtitles are here").arg(name));
        return;
    }
    if (o.value("what").toString() == QLatin1String("download")) {
        toast(T("Downloading the %1 translator, %2 MB, only this once").arg(name).arg(o.value("size").toInt()), 6000);
        return;
    }
    const bool blocked = o.value("what").toString() == QLatin1String("blocked");
    // Picked by hand: always said. Subtitles that come on by themselves
    // would say it at every video while YouTube refuses.
    const bool picked = m_subtitlePicked.isValid() && m_subtitlePicked.elapsed() < 20000;
    if (!picked && m_captionsTold.isValid() && m_captionsTold.elapsed() < 30 * 60 * 1000)
        return;
    m_captionsTold.start();
    if (blocked) {
        toast(T("YouTube is refusing all subtitles on your connection for now. Trying again in %1 min.")
                  .arg(o.value("size").toInt()), 8000);
        return;
    }
    const QString instead = T(o.value("instead").toString());
    toast(instead.isEmpty() ? T("%1 subtitles can't be had right now. Trying again shortly.").arg(name)
                            : T("%1 subtitles can't be had right now. Showing %2, trying again shortly.").arg(name, instead),
          6000);
}

void MainWindow::flashVideoBar()
{
    // A key changed something on the video: its bar comes up for a moment,
    // as YouTube's, and shows what.
    if (!m_surfaceOnPage || !m_barFits || searchOpen() || m_mpv.property("user-data/ghost/audio").toBool())
        return;
    m_barFlash.start();
    QWidget *controls = m_videoPage->controls();
    if (!controls->isVisible() && !QApplication::activeModalWidget()) {
        controls->show();
        controls->raise();
    }
}

bool MainWindow::youTubeKey(QKeyEvent *key)
{
    // YouTube's own keys on the watch page: K, J and L, 0 to 9, Home and End,
    // the arrows for the volume, Shift+N and Shift+P, < and > for the speed,
    // the comma and the full stop frame by frame while paused.
    if (!m_mpv.connected() || m_mpv.property("user-data/ghost/audio").toBool() ||
        !(m_videoFull || m_pages->currentWidget() == m_videoPage))
        return false;
    const Qt::KeyboardModifiers held = key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    if (held)
        return false;
    const bool shift = key->modifiers() & Qt::ShiftModifier;
    const double length = m_mpv.property("duration").toDouble();
    const bool live = m_mpv.property("user-data/ghost/live").toBool();
    const auto speed = [this](double by) {
        const double now = m_mpv.property("speed").isValid() ? m_mpv.property("speed").toDouble() : 1.0;
        const double to = qBound(0.25, now + by, 5.0);
        m_mpv.setProperty("speed", to);
    };
    const int k = key->key();
    if (k >= Qt::Key_0 && k <= Qt::Key_9 && !shift) {
        if (length > 0 && !live && !key->isAutoRepeat())
            m_mpv.seekTo(length * (k - Qt::Key_0) / 10.0);
        return true;
    }
    switch (k) {
    case Qt::Key_K:
        if (!key->isAutoRepeat())
            togglePause();
        return true;
    case Qt::Key_J:
        m_mpv.skip(-10);
        return true;
    case Qt::Key_L:
        m_mpv.skip(10);
        return true;
    case Qt::Key_Home:
        if (!live)
            m_mpv.seekTo(0);
        return true;
    case Qt::Key_End:
        if (length > 0 && !live)
            m_mpv.seekTo(qMax(0.0, length - 0.5));
        return true;
    case Qt::Key_Up:
        m_mpv.stepVolume(1);
        return true;
    case Qt::Key_Down:
        m_mpv.stepVolume(-1);
        return true;
    case Qt::Key_N:
    case Qt::Key_P:
        if (!shift)
            return false;
        if (!key->isAutoRepeat()) {
            m_playNextUnpaused = m_mpv.property("eof-reached").toBool();
            stepEntry(k == Qt::Key_N ? 1 : -1);
        }
        return true;
    case Qt::Key_Less:
        speed(-0.25);
        return true;
    case Qt::Key_Greater:
        speed(0.25);
        return true;
    case Qt::Key_Comma:
    case Qt::Key_Period:
        if (!m_mpv.property("pause").toBool())
            return false;
        m_mpv.command({k == Qt::Key_Period ? "frame-step" : "frame-back-step"});
        return true;
    default:
        return false;
    }
}

void MainWindow::runShortcut(const QString &action)
{
    const bool playing = m_mpv.connected();
    static const QStringList shown = {"playPause", "forward", "back", "volumeUp", "volumeDown", "mute", "subtitles"};
    if (shown.contains(action))
        flashVideoBar();
    if (action == QLatin1String("playPause") && playing && !m_mpv.property("user-data/ghost/audio").toBool())
        togglePause();   // a video: at its end, from its start again
    else if (action == QLatin1String("playPause") || action == QLatin1String("shuffle") || action == QLatin1String("repeat"))
        m_nowPlaying->press(action);
    else if (action == QLatin1String("next") && playing)
        stepEntry(1);
    else if (action == QLatin1String("previous") && playing)
        stepEntry(-1);
    else if (action == QLatin1String("forward") && playing)
        m_mpv.skip(icons::skipSeconds());
    else if (action == QLatin1String("back") && playing)
        m_mpv.skip(-icons::skipSeconds());
    else if (action == QLatin1String("volumeUp") && playing)
        m_mpv.stepVolume(1);
    else if (action == QLatin1String("volumeDown") && playing)
        m_mpv.stepVolume(-1);
    else if (action == QLatin1String("mute") && playing)
        m_mpv.toggleMute();
    else if (action == QLatin1String("subtitles") && playing)
        toggleSubtitles();
    else if (action == QLatin1String("fullScreen")) {
        if (m_videoFull || m_pages->currentWidget() == m_videoPage)
            setVideoFullScreen(!m_videoFull);
    } else if (action == QLatin1String("cinema")) {
        if (!m_videoFull && m_pages->currentWidget() == m_videoPage && m_videoPage->onCinema)
            m_videoPage->onCinema();
    } else if (action == QLatin1String("mini")) {
        if (m_videoPage->onMinimize && m_pages->currentWidget() == m_videoPage)
            m_videoPage->onMinimize();
    } else if (action == QLatin1String("search")) {
        // The Search shortcut (Ctrl+K unless changed) opens the middle box either way.
        if (m_videoFull)
            setVideoFullScreen(false);
        openSearchPopup();
    } else if (action == QLatin1String("goBack") || action == QLatin1String("goForward")) {
        goHistory(action == QLatin1String("goForward"));
    } else if (action == QLatin1String("librarySearch")) {
        if (m_compact)
            m_collapse->click();
        m_libraryFind->click();
    } else if (action == QLatin1String("home"))
        showHome();
    else if (action == QLatin1String("lyrics"))
        toggleLyrics();
    else if (action == QLatin1String("settings"))
        showSettings();
    else if (action == QLatin1String("shortcuts"))
        showShortcuts();
}

void MainWindow::showSettings()
{
    m_open = -1;
    m_libraryList->clearSelection();
    m_settings->load();
    m_pages->setCurrentWidget(m_settings);
    m_nowPlaying->setLyricsOpen(false);
}

void MainWindow::applyLook()
{
    QSettings settings;
    tiles::setCircleCovers(settings.value("look/circleCovers").toBool());
    m_nowPlaying->setVolumeNumber(settings.value("look/volumeNumber", false).toBool());
    m_nowPlaying->refreshCover();
    for (QListWidget *v : {m_libraryList, m_recentAdded, m_recentPlayed, m_topLists})
        v->viewport()->update();
    m_playlistCover->update();
}

void MainWindow::sendWindowChoice()
{
    // Only to an mpv the app talks to: an mpv opened from Explorer keeps
    // its window, so a song list there can always be stopped.
    if (m_mpv.connected())
        m_mpv.command({"change-list", "script-opts", "append",
                       QSettings().value("player/window", false).toBool() ? "ghost-window=yes" : "ghost-window=no"});
}

void MainWindow::showProfile()
{
    m_open = -1;
    m_libraryList->clearSelection();
    m_profile.refresh();   // a new avatar or name since the last look
    refreshProfile();
    m_pages->setCurrentWidget(m_profileScroll);
    m_nowPlaying->setLyricsOpen(false);
}

void MainWindow::refreshProfileUser()
{
    // Discord's name and picture; before Discord has ever answered, the
    // Windows user's name.
    const bool known = m_profile.known();
    const QString name = known ? m_profile.name() : qEnvironmentVariable("USERNAME");
    const QString counts = T("%1 playlists  ·  %2 songs and videos").arg(m_statLists->text(), m_statSongs->text());
    m_profilePage->setUser(name, known ? m_profile.handle() : QString(),
                           customAvatar().isNull() ? m_profile.avatar() : customAvatar(), known ? counts : counts + T("  ·  Open Discord to show your profile"));

    // The same face, small, at the top left.
    const qreal dpr = devicePixelRatioF();
    QPixmap icon(QSize(28, 28) * dpr);
    icon.setDevicePixelRatio(dpr);
    icon.fill(Qt::transparent);
    QPainter p(&icon);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath circle;
    circle.addEllipse(QRectF(0, 0, 28, 28));
    p.setClipPath(circle);
    const QPixmap avatar = customAvatar().isNull() ? m_profile.avatar() : customAvatar();
    if (avatar.isNull()) {
        p.fillRect(QRectF(0, 0, 28, 28), theme::c().raisedHover);
        QFont icons(QStringLiteral("Segoe Fluent Icons"));
        icons.setPixelSize(14);
        p.setFont(icons);
        p.setPen(theme::c().textSoft);
        p.drawText(QRectF(0, 0, 28, 28), Qt::AlignCenter, QString(QChar(0xE77B)));
    } else {
        const int edge = qMin(avatar.width(), avatar.height());
        p.drawPixmap(QRectF(0, 0, 28, 28), avatar,
                     QRect((avatar.width() - edge) / 2, (avatar.height() - edge) / 2, edge, edge));
    }
    p.end();
    m_profileButton->setIcon(QIcon(icon));
    m_profileButton->setToolTip(name.isEmpty() ? T("Profile") : name);
    if (m_ytProfile) {
        m_ytProfile->setIcon(QIcon(icon));
        m_ytProfile->setText(m_ytCompact ? QString() : m_profileButton->toolTip());
    }
}

void MainWindow::rememberWatched(const QString &id, double part)
{
    // To five seconds or so: a video goes on from here, not only its card's
    // red line. Part of the history: none is kept in a private session, or
    // with the history off.
    if (m_private || !ListeningStats::keepsHistory())
        return;
    part = qBound(0.0, part, 1.0);
    const int length = m_resolver.durationFor(id);
    const double step = length > 0 ? qMin(0.01, 5.0 / length) : 0.01;
    if (qAbs(part - m_watched.value(id, -1)) < step)
        return;
    m_watched.insert(id, part);
    m_watchedOrder.removeAll(id);
    m_watchedOrder.prepend(id);
    while (m_watchedOrder.size() > 400)
        m_watched.remove(m_watchedOrder.takeLast());
    writeWatched();
}

void MainWindow::forgetWatched(const QString &id)
{
    if (id.isEmpty()) {
        m_watched.clear();
        m_watchedOrder.clear();
    } else if (!m_watched.remove(id)) {
        return;
    } else {
        m_watchedOrder.removeAll(id);
    }
    writeWatched();
}

void MainWindow::writeWatched()
{
    // "id|0.42" lines: a list of pairs went into the registry flattened and
    // came back as nothing.
    QStringList kept;
    for (const QString &one : std::as_const(m_watchedOrder))
        kept << one + QLatin1Char('|') + QString::number(m_watched.value(one), 'f', 5);
    QSettings().setValue("youtube/watchedParts", kept);
    m_searchPage->refreshProgress();
    // The open video list's cards and the list beside the picture too.
    if (m_videoGrid && m_songs)
        for (int row = 0; row < m_songs->count(); ++row) {
            QListWidgetItem *card = m_songs->item(row);
            card->setData(tiles::kProgressRole, m_watched.value(youtube::videoId(card->data(Qt::UserRole).toString()), 0.0));
        }
    if (m_videoPage)
        m_videoPage->refreshCovers();
}

double MainWindow::keptSecond(const QString &id) const
{
    // As YouTube: a card with a red line goes on from there, a little
    // before; one watched to its end (or barely begun) starts over (Batin,
    // 2026-12-19: from History the line showed and the video began at 0:00).
    const int length = m_resolver.durationFor(id);
    const double at = m_watched.value(id, 0.0) * length;
    if (length <= 60 || at <= 5 || at >= length * 0.95 || at > length - 10)
        return 0;
    return at - 2;
}

void MainWindow::saveResume()
{
    // Private: the bar would show it at the next start (2026-12-28).
    if (m_private)
        return;
    if (!m_mpv.connected())
        return;
    const QString list = playingListPath();
    const QString path = m_mpv.property("path").toString();
    if (list.isEmpty() || path.isEmpty() || !QFileInfo::exists(list))
        return;
    // Songs only: the bar is the music side's, and after a video it opened
    // on that video (Batin, 2026-12-05: the last song is what to go on with).
    if (!m_mpv.property("user-data/ghost/audio").toBool()) {
        // A video: how far it was watched, for its card's red line.
        QString videoId = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
        if (videoId.isEmpty())
            videoId = youtube::videoId(path);
        const double duration = m_mpv.property("duration").toDouble();
        // No second yet: still opening, and 0 would wipe what is kept.
        if (!videoId.isEmpty() && duration > 60 && m_mpv.property("time-pos").isValid() &&
            !m_mpv.property("user-data/ghost/live").toBool()) {
            rememberWatched(videoId, m_mpv.property("time-pos").toDouble() / duration);
        }
        return;
    }
    auto [artist, track] = playingSong();
    if (track.isEmpty())
        track = m_mpv.property("media-title").toString();
    QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
    if (id.isEmpty())
        id = idForTarget(path);
    // The place in the list's own file: queued songs before it do not count.
    // A queued song or one Autoplay added is in no file: what is kept is
    // the list's own song that comes next, so Play goes on with the list
    // rather than not saving at all (the bar showed a list from an hour
    // before, 2026-11-11).
    const QVariantList entries = m_mpv.property("playlist").toList();
    const int at = m_mpv.property("playlist-pos").toInt();
    int filePos = at;
    for (int i = 0; i < qMin(at, int(entries.size())); ++i)
        if (m_queueIds.contains(entries[i].toMap().value("id").toLongLong()))
            --filePos;
    const QVector<PlaylistEntry> own = Playlist::peek(list).readEntries();
    // Shuffled, or with songs passed over, mpv's place is not the file's:
    // the song named here and the one Play started were two.
    if (own.value(filePos).target != path) {
        int nearest = -1;
        for (int i = 0; i < own.size(); ++i)
            if (own[i].target == path && (nearest < 0 || qAbs(i - filePos) < qAbs(nearest - filePos)))
                nearest = i;
        if (nearest >= 0)
            filePos = nearest;
    }
    double second = m_mpv.property("time-pos").toDouble();
    if ((playingQueued() || filePos >= own.size()) && !own.isEmpty()) {
        second = 0;
        filePos = qBound(0, filePos, int(own.size()) - 1);
        const PlaylistEntry &e = own[filePos];
        const auto [t, a] = splitTitle(e.title);
        track = t.isEmpty() ? e.title : t;
        artist = a;
        id = idForTarget(e.target);
    }
    QSettings settings;
    settings.setValue("resume/list", list);
    settings.setValue("resume/pos", filePos);
    settings.setValue("resume/at", second);
    settings.setValue("resume/duration", m_mpv.property("duration").toDouble());
    settings.setValue("resume/title", track);
    settings.setValue("resume/artist", artist);
    settings.setValue("resume/id", id);
    // A video goes on from its second; a song starts again from the top
    // (Batın: a song heard from its middle is not much of a song).
    settings.setValue("resume/video", !m_mpv.property("user-data/ghost/audio").toBool());
}

void MainWindow::showResume()
{
    QSettings settings;
    const QString list = settings.value("resume/list").toString();
    if (!settings.value("playback/resume", true).toBool() || list.isEmpty() || !QFileInfo::exists(list)) {
        m_nowPlaying->setResume({}, {}, {}, 0, 0);
        return;
    }
    const QString artist = settings.value("resume/artist").toString();
    const QString name = Playlist::peek(list).name;
    const bool video = settings.value("resume/video").toBool();
    m_nowPlaying->setResume(settings.value("resume/title").toString(),
                            artist.isEmpty() ? name : artist + QStringLiteral("  ·  ") + name,
                            settings.value("resume/id").toString(), video ? settings.value("resume/at").toDouble() : 0,
                            settings.value("resume/duration").toDouble());
}

void MainWindow::updateBarDetached()
{
    if (!m_nowPlaying)
        return;
    // A video playing (or paused) while the music side shows: the bar is the
    // music's, so it shows the last song, waiting; the video is the island's,
    // and the island or the YouTube button goes back to it.
    const bool detached = !m_youtubeLayout && m_mpv.connected() && !m_mpv.property("path").toString().isEmpty() &&
                          !m_mpv.property("user-data/ghost/audio").toBool();
    if (detached && !m_nowPlaying->detached())
        showResume();
    const bool changed = detached != m_nowPlaying->detached();
    m_nowPlaying->setDetached(detached);
    if (changed && m_panel) {
        m_panelFacts.clear();   // the view's song changes with the side
        m_panelSoon.start();
    }
}

void MainWindow::resume()
{
    // The same list from the same song: a video from its second, a song
    // from the top. Shuffle starts afresh.
    QSettings settings;
    const QString list = settings.value("resume/list").toString();
    if (list.isEmpty() || !QFileInfo::exists(list))
        return;
    m_startSeconds = settings.value("resume/video").toBool() ? settings.value("resume/at").toDouble() : 0;
    play(list, false, settings.value("resume/pos").toInt());
}

void MainWindow::refreshProfile()
{
    refreshProfileUser();
    if (!m_videosSorted) {
        // Before 1.3.1 every play counted as a song: the ones whose video is
        // in a video list were videos, and go over to Top videos.
        m_videosSorted = true;
        QSet<QString> ids;
        for (const Playlist &p : m_library.playlists())
            if (!p.audio)
                for (const PlaylistEntry &e : p.readEntries())
                    if (const QString id = youtube::videoId(e.target); !id.isEmpty())
                        ids.insert(id);
        m_stats.sortOutVideos(ids);
    }

    // What friends see on Discord.
    const QString path = m_mpv.connected() ? m_mpv.property("path").toString() : QString();
    if (path.isEmpty()) {
        m_profilePage->setIdle();
    } else {
        const auto [artist, track] = playingSong();
        QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
        if (id.isEmpty())
            id = idForTarget(path);
        const QString list = playingListPath();
        m_profilePage->setListening(m_covers.get(id, ThumbnailCache::Size::Card),
                                    track.isEmpty() ? m_mpv.property("media-title").toString() : track, artist,
                                    list.isEmpty() ? QString() : Playlist::peek(list).name,
                                    m_mpv.property("pause").toBool());
        m_profilePage->setPosition(m_mpv.property("time-pos").toDouble(), m_mpv.property("duration").toDouble());
    }

    QList<ProfilePage::Artist> artists;
    for (const auto &a : m_stats.topArtistsThisMonth(6)) {
        const ArtistInfo *info = m_artists.known(ArtistLookup::keyFor(a.name));
        if (!info)
            m_artists.fetch(a.name, QString());   // the photo, once found
        artists.append({a.name, info ? info->photo : QPixmap(), a.plays});
    }
    m_profilePage->setTopArtists(artists);

    QList<ProfilePage::Song> songs;
    for (const auto &s : m_stats.topSongs(5))
        songs.append({s.title, s.artist, m_covers.get(s.id, ThumbnailCache::Size::Card), s.plays});
    m_profilePage->setTopSongs(songs);
    QList<ProfilePage::Song> videos;
    for (const auto &s : m_stats.topVideos(5))
        videos.append({s.title, s.artist, m_covers.get(s.id, ThumbnailCache::Size::Card), s.plays});
    m_profilePage->setTopVideos(videos);

    QList<ProfilePage::Played> plays;
    const QList<ListeningStats::Entry> history = m_stats.history();
    const QDateTime now = QDateTime::currentDateTime();
    for (const auto &e : history.mid(0, m_historyShown)) {
        const qint64 ago = e.at.secsTo(now);
        const QString when = ago < 60 ? T("just now")
                           : ago < 3600 ? T("%1 min ago").arg(ago / 60)
                           : ago < 86400 ? T("%1 h ago").arg(ago / 3600)
                           : ago < 2 * 86400 ? QStringLiteral("yesterday")
                           : QLocale().toString(e.at.date(), QLocale::ShortFormat);
        const QString list = e.list.isEmpty() ? QString() : Playlist::peek(e.list).name;
        const QString sub = e.artist.isEmpty() ? list
                          : list.isEmpty() ? e.artist : e.artist + QStringLiteral("  ·  ") + list;
        plays.append({e.times > 1 ? QStringLiteral("%1  \u00D7%2").arg(e.title).arg(e.times) : e.title, sub, when,
                      m_covers.get(e.id, ThumbnailCache::Size::Card), e.video});
    }
    m_profilePage->setHistory(plays, history.size() > m_historyShown, ListeningStats::keepsHistory());

    const auto &all = m_library.playlists();
    QVector<int> lists;
    for (const auto &l : m_stats.topLists(kShelfCount))
        for (int i = 0; i < all.size(); ++i)
            if (all[i].path.compare(l.name, Qt::CaseInsensitive) == 0) { lists << i; break; }
    fillShelf(m_topLists, lists);
    m_profilePage->setListsVisible(!lists.isEmpty());
    m_profilePage->setSince(m_stats.since(), m_stats.empty());
}

void MainWindow::tellInterests()
{
    const double seconds = m_interestSeconds;
    m_interestSeconds = 0;
    if (seconds <= 0 || m_interestNow.id.isEmpty() || m_private || !ListeningStats::keepsHistory())
        return;
    // Its name and channel, while it is still what mpv has.
    if (youtube::videoId(m_mpv.property("path").toString()) == m_interestNow.id) {
        m_interestNow.title = m_mpv.property("media-title").toString();
        m_interestNow.channel = m_mpv.property("metadata/by-key/uploader").toString();
        if (m_ratedId == m_interestNow.id)
            m_interestNow.channelId = m_videoChannelId;
        if (!m_mpv.property("user-data/ghost/live").toBool())
            m_interestNow.length = int(m_mpv.property("duration").toDouble());
    }
    m_interests.watched(m_interestNow, seconds);
}

void MainWindow::interestsPast()
{
    // The history's videos, those it had already dropped (the counts keep
    // every one, without its day), and the red lines for how much of each.
    if (!m_interests.needsPast())
        return;
    QList<Interests::Video> past;
    QSet<QString> there;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const auto minutes = [this](const QString &id, int plays) {
        const int length = m_resolver.durationFor(id);
        if (const auto part = m_watched.constFind(id); part != m_watched.cend() && length > 0)
            return *part * length / 60.0;
        // Unknown: a play is counted from half a minute on; a few minutes
        // each, no more than the video has.
        const double each = length > 0 ? qMin(4.0, length / 60.0 * 0.5) : 3.0;
        return qMin(30.0, each * plays);
    };
    if (ListeningStats::keepsHistory())
        for (const ListeningStats::Entry &e : m_stats.history())
            if (e.video && !e.id.isEmpty() && !there.contains(e.id)) {
                there.insert(e.id);
                past.append({e.id, e.title, e.artist, QString(), m_resolver.durationFor(e.id), minutes(e.id, e.times),
                             e.at.toSecsSinceEpoch()});
            }
    const qint64 oldest = past.isEmpty() ? now : past.last().at;
    const qint64 since = m_stats.since().isValid() ? m_stats.since().toSecsSinceEpoch() : oldest;
    if (ListeningStats::keepsHistory())
        for (const ListeningStats::Song &s : m_stats.topVideos(5000))
            if (!s.id.isEmpty() && !there.contains(s.id)) {
                there.insert(s.id);
                past.append({s.id, s.title, s.artist, QString(), m_resolver.durationFor(s.id), minutes(s.id, s.plays), (oldest + since) / 2});
            }
    m_interests.setPast(past);
}

void MainWindow::trackListening()
{
    // Only seconds actually heard: a seek or a pause adds nothing.
    const QString path = m_mpv.property("path").toString();
    const double now = m_mpv.property("time-pos").toDouble();
    const double step = now - m_listenLast;
    m_listenLast = now;
    if (path != m_listenPath || (step < -5 && now < 2)) {   // another song, or this one again
        // The one that ended: its time heard, for the year's total.
        if (m_listenCounted && !m_private)
            m_stats.listenedFor(int(m_listenSeconds), m_listenVideo);
        m_listenPath = path;
        m_listenSeconds = 0;
        m_listenCounted = false;
        return;
    }
    if (m_mpv.property("pause").toBool() || step <= 0 || step > 2)
        return;
    m_listenSeconds += step;
    // For YouTube's Home: the minutes really watched, told as they pass.
    if (!m_mpv.property("user-data/ghost/audio").toBool()) {
        const QString id = youtube::videoId(path);
        if (id != m_interestNow.id) {
            tellInterests();
            m_interestNow = {};
            m_interestNow.id = id;
        }
        m_interestSeconds += step;
        if (m_interestSeconds >= 20)
            tellInterests();
    }
    if (m_listenCounted || m_listenSeconds < 30 || path.isEmpty())
        return;
    m_listenCounted = true;
    const auto [artist, track] = playingSong();
    QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
    if (id.isEmpty())
        id = idForTarget(path);
    // On the video page it is a video; a song in the mini video is a song.
    const bool video = !m_mpv.property("user-data/ghost/audio").toBool() || (songVideo() && !panelVideo());
    m_listenVideo = video;
    // mpv has no channel for a stream on air; YouTube's answer about it does.
    if (video && artist.isEmpty() && !m_private)
        QTimer::singleShot(0, this, &MainWindow::nameChannels);
    if (!m_private)
        m_stats.played(track.isEmpty() ? m_mpv.property("media-title").toString() : track, artist, id, playingListPath(), video);
    if (m_pages->currentWidget() == m_profileScroll)
        m_profileSoon.start();
}

namespace {

// The YouTube menu's card: rounded, a little lighter than the window, with a
// soft shadow under it, so it seems to float beside the page. Painted once
// per change (no effect redrawing it off screen), so it costs nothing while
// the page scrolls or a game runs.
class FloatingCard : public QWidget {
public:
    using QWidget::QWidget;
    static constexpr int kShadow = 10;
    // Raised (2026-11-08 trial): its shadow is drawn by the layer under
    // the cards, the card fills its place and needs no hairline.
    bool raisedLook = false;
    QColor raisedFill;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (raisedLook) {
            QPainterPath card;
            card.addRoundedRect(QRectF(rect()).adjusted(0, 0, -(kShadow - 2), 0), 16, 16);
            p.fillPath(card, raisedFill);
            return;
        }
        // The card's top, bottom and left edges are the page card's and the
        // library's (Batın, 2026-11-08: they were 4 and 10 px off); the
        // shadow falls only to the right, towards the page.
        // No shadow in any theme: on Light it read as dark edges round the
        // card (Batin, 2026-12-18); the card's own colour on the ground
        // makes it float, as on Black.
        const QRectF body = QRectF(rect()).adjusted(0.5, 0.5, -(kShadow - 2) - 0.5, -0.5);
        QPainterPath card;
        card.addRoundedRect(body, 16, 16);
        p.fillPath(card, theme::c().cardAlt);   // a step lighter than a card, off the darker page
        p.setPen(QPen(theme::c().line, 1));
        p.drawPath(card);
    }
};

// The soft shadows under the raised cards, on the window's grey ground.
// A layer of its own under everything, painted only when the cards move or
// change size (no graphics effect redrawing a card on every scroll).
class ShadowLayer : public QWidget {
public:
    explicit ShadowLayer(QWidget *ground) : QWidget(ground)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        ground->installEventFilter(this);
        setGeometry(ground->rect());
    }
    std::function<QList<QRect>()> cards;   // in the ground's coordinates
    void follow(QWidget *card) { card->installEventFilter(this); }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Resize || event->type() == QEvent::Move || event->type() == QEvent::Show ||
            event->type() == QEvent::Hide) {
            if (watched == parent())
                setGeometry(parentWidget()->rect());
            update();
        }
        return false;
    }
    void paintEvent(QPaintEvent *) override
    {
        if (!cards)
            return;
        // On a dark ground a shadow cannot be seen as one: it only showed as
        // darker pixels round the cards' corners (Batin, 2026-11-12), so
        // there the cards sit flat on the ground.
        // On Light too (Batin, 2026-12-18): the shadows read as dark edges
        // round the panels; there, as on Black, the panels float on the
        // ground by their colour alone.
        return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        constexpr int kSpread = 14;
        for (const QRect &r : cards()) {
            for (int i = kSpread; i > 0; --i) {
                QPainterPath ring;
                // Round on all four sides, a pixel lower than the card.
                ring.addRoundedRect(QRectF(r).adjusted(-i * 0.7, -i * 0.7 + 1, i * 0.7, i * 0.7 + 1), 14 + i * 0.7, 14 + i * 0.7);
                p.fillPath(ring, QColor(0, 0, 0, 7));
            }
        }
    }
};

} // namespace

static QString ytProfileSheet(bool compact);

QWidget *MainWindow::buildYouTubeSidebar()
{
    auto *panel = new FloatingCard;
    m_ytSidebar = panel;
    panel->installEventFilter(this);   // wide or icons only, by its width
    panel->setMouseTracking(true);     // its shadow strip shows the splitter's cursor
    panel->setMinimumWidth(qRound(76 * theme::zoom()));
    theme::whenChanged(panel, [panel] { panel->update(); });
    auto *box = new QVBoxLayout(panel);
    box->setContentsMargins(10, 12, FloatingCard::kShadow + 8, 12);
    box->setSpacing(2);

    const QString navStyle = QStringLiteral(
        "QPushButton { text-align: left; padding: 0 12px; min-height: 38px; border: none; border-radius: 10px;"
        " background: transparent; color: @text; font-size: 10.5pt; }"
        "QPushButton:hover { background: @raised; }"
        "QPushButton:checked { background: @raisedHover; color: @textBright; font-weight: 700; }");
    const auto sectionTitle = [&](const QString &text) {
        auto *label = new QLabel(text);
        theme::style(label, QStringLiteral("color: @dim; font-size: 8.5pt; font-weight: 600; background: transparent;"));
        label->setContentsMargins(12, 12, 0, 4);
        box->addWidget(label);
        m_ytWide << label;
        return label;
    };

    // The top: the button that folds the menu to icons, and the title.
    auto *fold = glyphButton(QChar(0xE700), T("Collapse or expand the menu"));
    connect(fold, &QPushButton::clicked, this, [this] {
        const bool opening = m_ytCompact;
        const int left = opening ? qRound(250 * theme::zoom()) : qRound(76 * theme::zoom());
        openLeftPanel(left, opening, [this](int got) {
            setUpdatesEnabled(false);
            setYtCompact(got < qRound(150 * theme::zoom()));
            setUpdatesEnabled(true);
        });
    });
    auto *title = new QLabel("YouTube");
    title->setObjectName("panelTitle");
    auto *top = new QHBoxLayout;
    top->setContentsMargins(2, 0, 0, 6);
    top->setSpacing(8);
    top->addWidget(fold);
    top->addWidget(title, 1);
    box->addLayout(top);
    m_ytWide << title;

    const auto nav = [&](QChar glyph, const QString &text) {
        auto *b = new QPushButton;
        b->setProperty("glyph", QString(glyph));
        b->setProperty("label", text);
        b->setText(QString(glyph) + QStringLiteral("    ") + text);
        b->setToolTip(text);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        theme::style(b, navStyle);
        QFont f = b->font();
        f.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Segoe Fluent Icons"), QStringLiteral("Segoe MDL2 Assets")});
        b->setFont(f);
        box->addWidget(b);
        return b;
    };
    QPushButton *search = nav(QChar(0xE721), T("Search"));
    m_ytSearchNav = search;
    // Lit while search results are open; a click opens the box and leaves
    // the row as the page has it.
    connect(search, &QPushButton::clicked, this, [this] {
        m_ytSearchNav->setChecked(m_ytMark == kYtSearch);
        openSearch();
    });
    QPushButton *home = nav(kIconHome, T("Home"));
    QPushButton *followingNav = nav(QChar(0xE734), T("page|Following"));
    m_ytNav << home;
    sectionTitle(T("Collection"));
    // As YouTube's "You" (Batin, 2026-11-21): Playlists instead of the list
    // of video lists, and Liked videos.
    QPushButton *history = nav(QChar(0xE81C), T("History"));
    QPushButton *playlists = nav(QChar(0xE8FD), T("Playlists"));
    QPushButton *later = nav(QChar(0xE823), T("Watch later"));
    QPushButton *liked = nav(QChar(0xE8E1), T("Liked videos"));
    // indexes kept: 0 Home, 1 History, 2 Following, 3 Watch later, 4 Liked videos, 5 Playlists
    m_ytNav << history << followingNav << later << liked << playlists;
    connect(later, &QPushButton::clicked, this, &MainWindow::showWatchLater);
    connect(liked, &QPushButton::clicked, this, &MainWindow::showLikedVideos);
    connect(playlists, &QPushButton::clicked, this, &MainWindow::showYtPlaylists);
    connect(home, &QPushButton::clicked, this, &MainWindow::showYouTube);
    connect(history, &QPushButton::clicked, this, &MainWindow::showVideoHistory);
    connect(followingNav, &QPushButton::clicked, this, [this] { showFollowing(); });

    const QString listStyle = QStringLiteral(
        "QListWidget { background: transparent; }"
        "QListWidget::item { min-height: 34px; padding-left: 12px; border-radius: 8px; color: @text; }"
        "QListWidget::item:hover { background: @raised; }"
        "QListWidget::item:selected { background: @raisedHover; color: @textBright; }");
    // Kept for marking the list open, never shown: the Playlists page has them.
    m_ytLists = new QListWidget;
    m_ytLists->setObjectName("songs");
    m_ytLists->setFrameShape(QFrame::NoFrame);
    m_ytLists->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_ytLists->setMouseTracking(true);
    theme::style(m_ytLists, listStyle);
    connect(m_ytLists, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        openPlaylist(item->data(Qt::UserRole).toInt());
    });
    m_ytLists->hide();

    sectionTitle(T("Channels you follow"));
    m_ytChannels = new QListWidget;
    m_ytChannels->setObjectName("songs");
    m_ytChannels->setFrameShape(QFrame::NoFrame);
    m_ytChannels->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_ytChannels->setMouseTracking(true);
    m_ytChannels->viewport()->installEventFilter(this);
    // No colour on the rows themselves, so a live channel's red shows.
    theme::style(m_ytChannels, QString(listStyle)
                                   .replace(QStringLiteral("QListWidget { background: transparent; }"),
                                            QStringLiteral("QListWidget { background: transparent; color: @text; }"))
                                   .replace(QStringLiteral("border-radius: 8px; color: @text; }"), QStringLiteral("border-radius: 8px; }")));
    connect(m_ytChannels, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (item->data(kChannelNameRole).toString() == QLatin1String("__more__")) {
            showMoreChannels(!m_ytChannelsAll);
            return;
        }
        const QString id = item->data(Qt::UserRole).toString();
        // Always the channel, on air or not: the stream is its first card
        // there, and its picture on the page starts it (Batin, 2026-12-05:
        // a click in the menu jumped straight into the stream).
        if (!id.isEmpty()) {
            showYouTube();
            markYouTubeMenu(-1, -1, id);
            m_searchPage->showChannel(id, item->data(kChannelNameRole).toString());
        }
    });
    m_ytChannels->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_ytChannels, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_ytChannels->itemAt(pos);
        if (!item || item->data(Qt::UserRole).toString().isEmpty())
            return;
        const QString id = item->data(Qt::UserRole).toString(), name = item->data(kChannelNameRole).toString();
        FadingMenu menu(this);
        if (m_liveNow.contains(id) && m_searchPage->onPlay)
            menu.addAction(T("Watch live"), this, [this, id, name] {
                const ytmusic::Item live = m_liveNow.value(id);
                m_searchPage->onPlay({live}, live.artist.isEmpty() ? name : live.artist, 0, false, false);
            });
        const bool bell = notifyChannels().contains(id);
        menu.addAction(bell ? T("Turn off notifications") : T("Notify me of new videos"), this,
                       [this, id, name, bell] { setNotify(id, name, !bell); });
        menu.addAction(T("Unfollow %1").arg(name), this, [this, id, name] { setFollowing(id, name, false); });
        menu.exec(m_ytChannels->viewport()->mapToGlobal(pos));
    });
    box->addWidget(m_ytChannels, 1);
    // Folded, the followed channels stay as their pictures alone (Batın, 2026-11-10).

    // The bottom left: who is listening, Discord's face and name.
    m_ytProfile = new QPushButton;
    m_ytProfile->setCursor(Qt::PointingHandCursor);
    m_ytProfile->setIconSize(QSize(28, 28));
    theme::style(m_ytProfile, ytProfileSheet(false));
    connect(m_ytProfile, &QPushButton::clicked, this, &MainWindow::showProfile);
    // Folded to icons, the lists go and this keeps the icons at the top.
    auto *filler = new QWidget;
    filler->setObjectName("ytFiller");
    filler->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    filler->hide();
    box->addWidget(filler, 1);
    box->addSpacing(8);
    box->addWidget(m_ytProfile);
    return panel;
}

static QString ytProfileSheet(bool compact)
{
    return QStringLiteral(
               "QPushButton { text-align: %1; padding: 6px %2px; min-height: 40px; border: none; border-radius: 12px;"
               " background: @cardAlt; color: @textBright; font-weight: 600; }"
               "QPushButton:hover { background: @cardAltHover; }")
        .arg(compact ? QStringLiteral("center") : QStringLiteral("left"))
        .arg(compact ? 0 : 10);
}

void MainWindow::setYtCompact(bool compact)
{
    // Wide: icons with their names, the lists and the profile's name; narrow:
    // icons alone, centred, as the library's covers-only view.
    m_ytCompact = compact;
    for (QWidget *w : m_ytWide)
        w->setVisible(!compact);
    if (auto *filler = m_ytSidebar->findChild<QWidget *>("ytFiller"))
        filler->setVisible(false);
    // The followed channels: names when wide, pictures alone (centred) when folded.
    for (int i = 0; i < m_ytChannels->count(); ++i) {
        QListWidgetItem *row = m_ytChannels->item(i);
        const QString name = row->data(kChannelNameRole).toString();
        if (name == QLatin1String("__more__"))
            continue;   // its arrow stays, folded too (showMoreChannels)
        if (name.isEmpty())
            row->setHidden(compact);
        else
            row->setText(compact ? QString() : name);
    }
    // Folding showed the "Show more" row's inner name, "__more__", and a
    // blank box when folded (Batin, 2026-12-11).
    showMoreChannels(m_ytChannelsAll);
    // Folded, the scroll bar took its width from the pictures and pushed them
    // left of the icons above (Batin, 2026-12-18): the wheel still scrolls.
    m_ytChannels->setVerticalScrollBarPolicy(compact ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    padYtChannels();
    for (QPushButton *b : m_ytSidebar->findChildren<QPushButton *>()) {
        const QString glyph = b->property("glyph").toString();
        if (glyph.isEmpty())
            continue;
        b->setText(compact ? glyph : glyph + QStringLiteral("    ") + b->property("label").toString());
        b->setStyleSheet(b->styleSheet().replace(compact ? QStringLiteral("text-align: left") : QStringLiteral("text-align: center"),
                                                 compact ? QStringLiteral("text-align: center") : QStringLiteral("text-align: left")));
    }
    if (m_ytProfile) {
        m_ytProfile->setText(compact ? QString() : m_profileButton->toolTip());
        // The face alone sits in the middle (Batın, 2026-11-08: it was off to the left).
        theme::style(m_ytProfile, ytProfileSheet(compact));
    }
}

// The pictures of the folded menu sit in the middle of the list as it is now:
// worked out once, when the menu folded, the list could still be wide and
// the pictures stood off to the right, cut by the edge (Batın, 2026-11-11).
void MainWindow::padYtChannels()
{
    if (!m_ytChannels)
        return;
    // In the sheet's own units: theme::style multiplies every px by the zoom,
    // and worked out in screen pixels the pictures went right as the zoom
    // grew (Batin, 2026-11-21). The pictures themselves are 26 px at any zoom.
    const int left = m_ytCompact ? qMax(0, qRound(((m_ytChannels->viewport()->width() - 26) / 2.0 - 2) / theme::zoom())) : 12;
    if (left == m_ytChannelPad)
        return;
    m_ytChannelPad = left;
    const QString sheet = m_ytChannels->property("ghostThemeSheet").toString();
    static const QRegularExpression pad(QStringLiteral(R"(padding-left: \d+px)"));
    theme::style(m_ytChannels, QString(sheet).replace(pad, QStringLiteral("padding-left: %1px").arg(left)));
}

void MainWindow::fillYouTubeSidebar()
{
    // The library's video lists (the song lists stay in the music layout).
    fillYtPlaylists();
    m_ytLists->clear();
    const auto &all = m_library.playlists();
    for (int i = 0; i < all.size(); ++i) {
        if (all[i].audio)
            continue;
        auto *row = new QListWidgetItem(all[i].name);
        row->setData(Qt::UserRole, i);
        row->setToolTip(T("%1 videos").arg(all[i].count));
        m_ytLists->addItem(row);
    }
    if (!m_ytLists->count()) {
        auto *row = new QListWidgetItem(T("No video lists yet"));
        row->setFlags(Qt::NoItemFlags);
        m_ytLists->addItem(row);
    }
    m_ytChannels->clear();
    if (m_channelAvatars.isEmpty()) {
        QSettings saved;
        saved.beginGroup(QStringLiteral("youtube/avatars"));
        for (const QString &id : saved.childKeys())
            m_channelAvatars.insert(id, saved.value(id).toString());
        // A picture come in: only the rows of the channels that use it. All
        // of them were drawn again for each picture, and the pictures of a
        // hundred and more followed channels came in one by one just after
        // opening: the app froze for up to a second at a time there
        // (measured, Batin, 2026-12-07: the first switch to YouTube stuttered).
        connect(&m_pictures, &RemotePictures::ready, this, [this](const QString &url) {
            for (int i = 0; i < m_ytChannels->count(); ++i) {
                const QString id = m_ytChannels->item(i)->data(Qt::UserRole).toString();
                if (!id.isEmpty() && m_channelAvatars.value(id) == url)
                    markLiveRow(i);
            }
        });
    }
    for (const auto &[id, name] : following()) {
        auto *row = new QListWidgetItem(m_ytCompact ? QString() : name);
        row->setData(Qt::UserRole, id);
        row->setData(kChannelNameRole, name);
        row->setToolTip(T("Click for its videos, right-click to unfollow"));
        m_ytChannels->addItem(row);
    }
    // A long list tires the eye (Batin, 2026-12-11): the first few, then
    // "Show more"; all of them end with "Show less", as YouTube's own.
    if (m_ytChannels->count() > kChannelsShown + 2) {
        auto *more = new QListWidgetItem;
        more->setData(kChannelNameRole, QStringLiteral("__more__"));
        more->setHidden(m_ytCompact);
        m_ytChannels->addItem(more);
        showMoreChannels(m_ytChannelsAll);
    }
    if (!m_ytChannels->count()) {
        auto *row = new QListWidgetItem(T("None yet: Follow on a video's channel card"));
        row->setFlags(Qt::NoItemFlags);
        row->setHidden(m_ytCompact);
        m_ytChannels->addItem(row);
    }
    markLive();
    // Who is on air: now, then every few minutes while the YouTube layout
    // is on screen (Batın, 2026-11-08: a live channel's name in red).
    if (!m_liveTimer) {
        m_liveTimer = new QTimer(this);
        m_liveTimer->setInterval(2 * 60 * 1000);
        connect(m_liveTimer, &QTimer::timeout, this, [this] {
            if (m_ytSidebar && m_ytSidebar->isVisible() && !isMinimized())
                checkLive();
        });
        m_liveTimer->start();
        checkLive();
    }
}

void MainWindow::checkLive()
{
    // Six at a time, about 1 KB each, and each row marked as its answer
    // comes. Every channel's whole page was asked for at once, 350 KB each:
    // with many followed all of them timed out, none was ever marked, and
    // the stream being watched lost the line to them (Batin, 2026-12-24:
    // Jynxzi on air and not shown so).
    const auto channels = std::make_shared<QList<QPair<QString, QString>>>(following());
    const int serial = ++m_liveSerial;
    const auto next = std::make_shared<int>(0);
    const auto mark = [this](const QString &id) {
        for (int i = 0; i < m_ytChannels->count(); ++i)
            if (m_ytChannels->item(i)->data(Qt::UserRole).toString() == id)
                markLiveRow(i);
    };
    // The step holds itself only weakly; the request under way holds it.
    const auto step = std::make_shared<std::function<void()>>();
    *step = [this, channels, serial, next, mark, weak = std::weak_ptr(step)] {
        const auto self = weak.lock();
        if (!self || serial != m_liveSerial || *next >= channels->size())
            return;
        const auto [id, name] = channels->at((*next)++);
        const auto told = [this, serial, mark, self, id = id, name = name](bool answered, ytmusic::Item live) {
            if (serial != m_liveSerial)
                return;
            if (answered && live.id != m_liveNow.value(id).id) {
                live.artist = name;
                if (live.id.isEmpty())
                    m_liveNow.remove(id);
                else
                    m_liveNow.insert(id, live);
                mark(id);
            }
            (*self)();
        };
        if (m_channelAvatars.contains(id)) {
            m_ytClient.onAir(id, told);
            return;
        }
        // Its page only for a channel whose picture is not known yet.
        m_ytClient.liveNow(id, [this, told, mark, id = id](const ytmusic::Item &live) {
            const QString avatar = live.avatar.startsWith(QLatin1String("//")) ? QStringLiteral("https:") + live.avatar : live.avatar;
            if (!avatar.isEmpty()) {
                m_channelAvatars.insert(id, avatar);
                QSettings().setValue(QStringLiteral("youtube/avatars/") + id, avatar);
                mark(id);
            }
            told(!avatar.isEmpty() || !live.id.isEmpty(), live);
        });
    };
    for (int i = 0; i < 6; ++i)
        (*step)();
}

QPixmap MainWindow::channelFace(const QString &id, bool live, int shown)
{
    // A channel's own picture, round; one on air has a red ring and a small
    // LIVE under it, as YouTube draws it (Batın, 2026-11-10). Drawn at 26 and
    // scaled to the size asked for.
    const qreal dpr = 2;
    const int side = 26;
    QPixmap pm(QSize(shown, shown) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.scale(qreal(shown) / side, qreal(shown) / side);
        const QRectF circle = live ? QRectF(3, 2, side - 6, side - 6) : QRectF(1, 1, side - 2, side - 2);
        QPainterPath round;
        round.addEllipse(circle);
        const QPixmap picture = m_pictures.get(m_channelAvatars.value(id), id);   // kept on disk too
        if (picture.isNull()) {
            p.fillPath(round, theme::c().raised);
        } else {
            p.save();
            p.setClipPath(round);
            p.drawPixmap(circle, picture, QRectF(picture.rect()));
            p.restore();
        }
        if (live) {
            const QColor red(0xE5, 0x2B, 0x2B);
            p.setPen(QPen(red, 1.6));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(circle.adjusted(-1.5, -1.5, 1.5, 1.5));
            const QRectF tag(4, side - 9, side - 8, 9);
            p.setPen(Qt::NoPen);
            p.setBrush(red);
            p.drawRoundedRect(tag, 2, 2);
            QFont f(QStringLiteral("Segoe UI"));
            f.setPixelSize(7);
            f.setBold(true);
            p.setFont(f);
            p.setPen(Qt::white);
            p.drawText(tag, Qt::AlignCenter, T("LIVE"));
        }
    }
    return pm;
}

void MainWindow::showVideoChannel()
{
    // The channel's picture beside its name under the video, with LIVE when
    // the stream is on air (Batın, 2026-11-12). A channel not followed has
    // no picture kept: asked once, as the live check asks for followed ones.
    const QString id = m_videoChannelId;
    if (id.isEmpty()) {
        m_videoPage->setChannelFace(QPixmap());
        return;
    }
    if (!m_channelAvatars.contains(id) && !m_avatarAsked.contains(id)) {
        m_avatarAsked.insert(id);
        m_ytClient.liveNow(id, [this, id](const ytmusic::Item &live) {
            const QString avatar = live.avatar.startsWith(QLatin1String("//")) ? QStringLiteral("https:") + live.avatar : live.avatar;
            if (avatar.isEmpty())
                return;
            m_channelAvatars.insert(id, avatar);
            if (id == m_videoChannelId)
                showVideoChannel();
        });
    }
    const bool live = m_mpv.property("user-data/ghost/live").toBool();
    m_videoPage->setChannelFace(channelFace(id, live, 36));
}

void MainWindow::markLive()
{
    // Twenty rows at a turn of the event loop: a hundred and more followed
    // channels drawn at once held the window ~200 ms.
    m_ytChannels->setIconSize(QSize(26, 26));
    const int pass = ++m_markLivePass;
    const auto step = std::make_shared<std::function<void(int)>>();
    // The step holds itself only weakly; the timer waiting for the next
    // turn holds it, so it goes when the last turn is done.
    *step = [this, pass, weak = std::weak_ptr(step)](int from) {
        if (pass != m_markLivePass)
            return;   // marked again meanwhile: that pass does all of it
        const int to = qMin(from + 20, m_ytChannels->count());
        for (int i = from; i < to; ++i)
            markLiveRow(i);
        if (to < m_ytChannels->count())
            if (const auto next = weak.lock())
                QTimer::singleShot(0, this, [next, to] { (*next)(to); });
    };
    (*step)(0);
}

void MainWindow::markLiveRow(int i)
{
    QListWidgetItem *row = m_ytChannels->item(i);
    const QString id = row ? row->data(Qt::UserRole).toString() : QString();
    if (id.isEmpty())
        return;
    const bool live = m_liveNow.contains(id);
    row->setIcon(QIcon(channelFace(id, live, 26)));
    if (live) {
        row->setForeground(QColor(0xFF, 0x4D, 0x4D));
        row->setToolTip(T("%1 · live now: %2\nClick for the channel, right-click to watch live")
                            .arg(row->data(kChannelNameRole).toString(), m_liveNow.value(id).title));
    } else {
        row->setData(Qt::ForegroundRole, QVariant());
        row->setToolTip(row->data(kChannelNameRole).toString() + T("\nClick for its videos, right-click to unfollow"));
    }
}

QList<QPair<QString, QString>> MainWindow::following() const
{
    QList<QPair<QString, QString>> out;
    for (const QString &line : QSettings().value("youtube/following").toStringList()) {
        const int tab = line.indexOf('\t');
        if (tab > 0)
            out.append({line.left(tab), line.mid(tab + 1)});
    }
    return out;
}

bool MainWindow::follows(const QString &channelId) const
{
    for (const auto &[id, name] : following())
        if (id == channelId)
            return true;
    return false;
}

void MainWindow::setFollowing(const QString &channelId, const QString &name, bool on)
{
    if (channelId.isEmpty())
        return;
    if (!on) {   // unfollowed: its bell goes with it
        QStringList bells = notifyChannels();
        if (bells.removeAll(channelId))
            QSettings().setValue("youtube/notify", bells);
    }
    QStringList lines;
    for (const auto &[id, n] : following())
        if (id != channelId)
            lines << id + '\t' + n;
    if (on)
        lines.prepend(channelId + '\t' + (name.isEmpty() ? channelId : name));
    QSettings().setValue("youtube/following", lines);
    toast(on ? T("Following %1").arg(name) : T("Unfollowed %1").arg(name));
    m_liveNow.remove(channelId);
    fillYouTubeSidebar();
    updateFollowButton();
    // A channel just followed may be on air now: ask about it at once.
    if (on)
        m_ytClient.liveNow(channelId, [this, channelId](const ytmusic::Item &live) {
            bool still = false;
            for (const auto &[id, n] : following())
                still = still || id == channelId;
            if (!live.id.isEmpty() && still) {
                m_liveNow.insert(channelId, live);
                markLive();
            }
        });
}

void MainWindow::importSubscriptions()
{
    // The channels someone follows on YouTube (Batin, 2026-12-05/06). With
    // "Use my browser's cookies" on, one click: yt-dlp reads the browser's
    // youtube.com/feed/channels as the browser itself would (282 channels in
    // 1.5 s). Otherwise Google Takeout's subscriptions.csv, or its zip as it
    // came. Only on a click, and nothing is followed before the count is
    // confirmed.
    const QString browser = mpvconf::option("ghost-cookies-browser");
    QString browserName;
    if (!browser.isEmpty()) {
        const QString kind = browser.section(QLatin1Char(':'), 0, 0);
        browserName = browser.contains(QLatin1String("zen"), Qt::CaseInsensitive) ? QStringLiteral("Zen")
                                                                                     : kind.left(1).toUpper() + kind.mid(1);
    }
    ghost::Box ask(QMessageBox::Information, T("Import your YouTube subscriptions"), QString(),
                    QMessageBox::Cancel, this);
    QPushButton *fromBrowser = nullptr;
    if (!browserName.isEmpty()) {
        ask.setText(T("Bring the channels you're subscribed to on YouTube, from the account signed in "
                                   "in %1 (the same one Ghost Engine already uses for YouTube sign-in).\n\n"
                                   "Or use Google Takeout's file instead.").arg(browserName));
        fromBrowser = ask.addButton(T("Import from %1").arg(browserName), QMessageBox::AcceptRole);
    } else {
        ask.setText(T("YouTube gives you your subscriptions as a file:\n\n"
                                   "1. On Google Takeout, press \"Deselect all\", then tick \"YouTube and YouTube Music\".\n"
                                   "2. Under \"All YouTube data included\", keep only \"subscriptions\".\n"
                                   "3. Make the export and download it.\n"
                                   "4. Pick the zip (or subscriptions.csv in it) here.\n\n"
                                   "Quicker: turn on Settings > YouTube sign-in > \"Use my browser's cookies\", "
                                   "and they come in one click."));
    }
    QPushButton *open = ask.addButton(T("Open Google Takeout"), QMessageBox::ActionRole);
    QPushButton *pick = ask.addButton(T("Pick the file..."), QMessageBox::ActionRole);
    ask.setDefaultButton(fromBrowser ? fromBrowser : pick);
    ask.exec();
    if (ask.clickedButton() == open) {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://takeout.google.com/")));
        return;
    }
    if (fromBrowser && ask.clickedButton() == fromBrowser) {
        subscriptionsFromBrowser(browser, browserName);
        return;
    }
    if (ask.clickedButton() != pick)
        return;
    const QString path = QFileDialog::getOpenFileName(this, T("Your YouTube subscriptions"),
                                                      QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                                      T("Takeout export or subscriptions.csv (*.zip *.csv)"));
    if (path.isEmpty())
        return;
    QString csvPath = path;
    QTemporaryDir unpacked;
    if (path.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive)) {
        QString error;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool ok = unpacked.isValid() && backup::unzip(path, unpacked.path(), &error);
        QApplication::restoreOverrideCursor();
        if (!ok) {
            toast(T("That zip couldn't be opened."));
            return;
        }
        csvPath.clear();
        QDirIterator it(unpacked.path(), {QStringLiteral("subscriptions*.csv")}, QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext())
            csvPath = it.next();
        if (csvPath.isEmpty()) {
            toast(T("No subscriptions in that zip: on Takeout, tick YouTube's \"subscriptions\"."));
            return;
        }
    }
    QFile file(csvPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        toast(T("That file couldn't be read."));
        return;
    }
    // "Channel Id,Channel Url,Channel Title", a title in quotes when it has
    // a comma (and a quote doubled inside it).
    const auto fields = [](const QString &line) {
        QStringList out;
        QString cell;
        bool quoted = false;
        for (int i = 0; i < line.size(); ++i) {
            const QChar c = line.at(i);
            if (quoted) {
                if (c == QLatin1Char('"') && i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"')) {
                    cell += c;
                    ++i;
                } else if (c == QLatin1Char('"')) {
                    quoted = false;
                } else {
                    cell += c;
                }
            } else if (c == QLatin1Char('"')) {
                quoted = true;
            } else if (c == QLatin1Char(',')) {
                out << cell;
                cell.clear();
            } else {
                cell += c;
            }
        }
        out << cell;
        return out;
    };
    QList<QPair<QString, QString>> found;
    const QString text = QString::fromUtf8(file.readAll());
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QStringList cells = fields(line.trimmed());
        found.append({cells.value(0).trimmed(), cells.value(2).trimmed()});
    }
    followImported(found, T("this file"));
}

void MainWindow::subscriptionsFromBrowser(const QString &browser, const QString &browserName)
{
    toast(T("Reading your subscriptions from %1...").arg(browserName));
    // YouTube's channels page comes in pages that shift between asks: one
    // read missed about one channel in seven (120 of 140 for Batin, the
    // rest repeated). It is read again until a read brings nothing new: 2 at
    // least, 5 at most (140 after the second, then nothing more in five).
    auto found = std::make_shared<QList<QPair<QString, QString>>>();
    auto seen = std::make_shared<QSet<QString>>();
    auto read = std::make_shared<std::function<void(int)>>();
    *read = [this, browser, browserName, found, seen, read](int round) {
        auto *proc = new QProcess(this);
        connect(proc, &QProcess::finished, this, [this, proc, browserName, found, seen, read, round](int code) {
            proc->deleteLater();
            const QJsonObject page = QJsonDocument::fromJson(proc->readAllStandardOutput()).object();
            int fresh = 0;
            for (const QJsonValue &v : page.value("entries").toArray()) {
                const QJsonObject e = v.toObject();
                const QString id = e.value("channel_id").toString(e.value("id").toString());
                if (id.isEmpty() || seen->contains(id))
                    continue;
                seen->insert(id);
                found->append({id, e.value("title").toString(e.value("channel").toString())});
                ++fresh;
            }
            if (found->isEmpty() && (code != 0 || round == 0)) {
                *read = nullptr;   // let it go
                ghost::Box::warning(this, T("Import your YouTube subscriptions"),
                                     T("%1 didn't give your subscriptions. Is YouTube signed in there? "
                                                    "Close %1 and try again, or use Google Takeout's file.")
                                         .arg(browserName));
                return;
            }
            if (round < 4 && (round == 0 || fresh > 0)) {
                (*read)(round + 1);
                return;
            }
            *read = nullptr;
            followImported(*found, browserName);
        });
        proc->start(QFileInfo(findMpv()).absoluteDir().filePath("yt-dlp.exe"),
                    {QStringLiteral("--no-warnings"), QStringLiteral("--cookies-from-browser"), browser,
                     QStringLiteral("--flat-playlist"), QStringLiteral("-J"),
                     QStringLiteral("https://www.youtube.com/feed/channels")});
    };
    (*read)(0);
}

void MainWindow::followImported(const QList<QPair<QString, QString>> &channels, const QString &from)
{
    QList<QPair<QString, QString>> found;
    QSet<QString> seen;
    for (const auto &[id, name] : channels) {
        if (!id.startsWith(QLatin1String("UC")) || id.size() != 24 || seen.contains(id))
            continue;   // a header line, or not a channel
        seen.insert(id);
        found.append({id, name.isEmpty() ? id : name});
    }
    if (found.isEmpty()) {
        toast(T("No channels there. From Takeout it should be subscriptions.csv."));
        return;
    }
    QStringList lines;
    QSet<QString> already;
    for (const auto &[id, name] : following()) {
        lines << id + QLatin1Char('\t') + name;
        already.insert(id);
    }
    int added = 0;
    for (const auto &[id, name] : std::as_const(found))
        if (!already.contains(id)) {
            lines << id + QLatin1Char('\t') + name;
            ++added;
        }
    if (added == 0) {
        toast(T("You follow all %1 of them already.").arg(found.size()));
        return;
    }
    if (ghost::Box::question(this, T("Import your YouTube subscriptions"),
                              T("Follow %1 channel%2 from %3?%4")
                                  .arg(added)
                                  .arg(added == 1 ? QString() : T("s"))
                                  .arg(from)
                                  .arg(found.size() > added ? T(" (%1 you follow already.)").arg(found.size() - added)
                                                            : QString()),
                              QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Yes) != QMessageBox::Yes)
        return;
    QSettings().setValue("youtube/following", lines);
    fillYouTubeSidebar();
    updateFollowButton();
    toast(T("Following %1 more channel%2").arg(added).arg(added == 1 ? QString() : T("s")));
    showFollowing();
}

void MainWindow::showFollowing(const QString &onlyChannel)
{
    static bool tied = false;
    if (!tied) {
        tied = true;
        // Following found the network out of reach (Windows had just
        // started): asked again once it answers, if it is still on screen.
        connect(&m_ytClient, &ytmusic::Client::online, this, [this] {
            if (!m_followWaiting || m_pages->currentWidget() != m_searchPage)
                return;
            const QString channel = *m_followWaiting;
            m_followWaiting.reset();
            showFollowing(channel);
        });
    }
    showYouTube();
    if (onlyChannel.isEmpty())
        markYouTubeMenu(2);
    else
        markYouTubeMenu(-1, -1, onlyChannel);
    QList<QPair<QString, QString>> channels;
    QString title = T("page|Following");
    for (const auto &c : following())
        if (onlyChannel.isEmpty() || c.first == onlyChannel) {
            channels << c;
            if (!onlyChannel.isEmpty())
                title = c.second;
        }
    if (channels.isEmpty()) {
        m_searchPage->showVideos(T("Following: no channels yet. Play a video, then press Follow on its channel "
                                                "card (right panel), or right-click a video. Or <a href=\"import-subscriptions\" "
                                                "style=\"color: %1;\">import your YouTube subscriptions</a>.")
                                     .arg(theme::accentText().name()),
                                 {});
        return;
    }
    // The import link from the start, not only once every channel's videos
    // have come (Batin, 2026-12-06: it showed up late, after the videos).
    const QString importLink = onlyChannel.isEmpty()
        ? T("  \u00b7  <a href=\"import-subscriptions\" style=\"color: %1;\">Import your YouTube subscriptions</a>")
              .arg(theme::accentText().name())
        : QString();
    m_searchPage->showVideos(title + T(": loading...") + importLink, {});
    // Every channel's feed, then all of them together, newest first.
    const int serial = ++m_followSerial;
    auto all = std::make_shared<QVector<ytmusic::Item>>();
    auto waiting = std::make_shared<int>(channels.size());
    // Each channel's own Videos tab (lengths, pictures, no Shorts); its
    // public feed if that fails. Its ages ("3 days ago") give the order.
    m_followWaiting.reset();
    const auto finish = [this, serial, all, waiting, title, onlyChannel] {
        if (serial != m_followSerial || --*waiting > 0)
            return;
        std::stable_sort(all->begin(), all->end(), [](const ytmusic::Item &a, const ytmusic::Item &b) { return a.published > b.published; });
        QString shown = title;
        if (onlyChannel.isEmpty())
            shown += T("  ·  <a href=\"import-subscriptions\" style=\"color: %1;\">Import your YouTube "
                                    "subscriptions</a>").arg(theme::accentText().name());
        if (all->isEmpty() && m_ytClient.unreachable()) {
            m_followWaiting = onlyChannel;
            m_searchPage->showVideos(shown + T(": can't reach YouTube right now. This fills in by itself "
                                                            "when the connection is back."), {});
            return;
        }
        m_searchPage->showVideos(shown, *all);
    };
    for (const auto &[id, name] : channels) {
        const QString channelId = id, channelName = name;
        // Many channels (a whole YouTube account imported, 282 for Batin):
        // each one's public feed, ~15 KB, rather than its Videos tab, ~500 KB
        // (that was 140 MB each time Following opened). The feed has no
        // lengths; with a few channels the tab's richer page is worth it.
        const bool light = channels.size() > 30;
        const auto viaFeed = [this, serial, all, finish, channelId] {
            m_ytClient.channelFeed(channelId, [this, serial, all, finish](QVector<ytmusic::Item> items) {
                if (serial != m_followSerial)
                    return;
                const qint64 now = QDateTime::currentSecsSinceEpoch();
                for (ytmusic::Item &it : items) {
                    const qint64 ago = now - it.published;
                    const QString when = ago < 3600 ? QStringLiteral("%1 minutes ago").arg(qMax<qint64>(1, ago / 60))
                                       : ago < 86400 ? QStringLiteral("%1 hours ago").arg(ago / 3600)
                                       : ago < 86400 * 30 ? QStringLiteral("%1 days ago").arg(ago / 86400)
                                       : ago < 86400 * 365 ? QStringLiteral("%1 months ago").arg(ago / (86400 * 30))
                                                           : QStringLiteral("%1 years ago").arg(ago / (86400 * 365));
                    const qint64 views = it.extra.toLongLong();
                    const QString count = views >= 1000000 ? QStringLiteral("%1M views").arg(views / 1000000)
                                        : views >= 1000 ? QStringLiteral("%1K views").arg(views / 1000)
                                                        : QStringLiteral("%1 views").arg(views);
                    it.extra = count + QStringLiteral("  •  ") + when;
                }
                *all += items;
                finish();
            });
        };
        if (light) {
            viaFeed();
            continue;
        }
        m_ytClient.channelVideos(channelId, {}, [this, serial, all, finish, channelId, channelName, viaFeed](ytmusic::ChannelPage page) {
            if (serial != m_followSerial)
                return;
            if (page.videos.isEmpty()) {
                viaFeed();
                return;
            }
            // "5 hours ago", "Streamed 2 weeks ago": about when, for the order.
            static const QRegularExpression age(QStringLiteral("(\\d+)\\s+(second|minute|hour|day|week|month|year)s?\\s+ago"));
            const qint64 now = QDateTime::currentSecsSinceEpoch();
            for (ytmusic::Item &it : page.videos) {
                it.artist = page.name.isEmpty() ? channelName : page.name;
                if (it.avatar.isEmpty())
                    it.avatar = page.avatar;
                const QRegularExpressionMatch m = age.match(it.extra);
                if (m.hasMatch()) {
                    static const QHash<QString, qint64> unit{{"second", 1}, {"minute", 60}, {"hour", 3600}, {"day", 86400},
                                                             {"week", 7 * 86400}, {"month", 30 * 86400}, {"year", 365 * 86400}};
                    it.published = now - m.captured(1).toLongLong() * unit.value(m.captured(2));
                }
            }
            *all += page.videos;
            finish();
        });
    }
}

void MainWindow::updateFollowButton()
{
    if (!m_videoChannelId.isEmpty()) {
        m_videoPage->setChannel(m_videoChannelId, follows(m_videoChannelId));
        m_videoPage->setNotify(notifyChannels().contains(m_videoChannelId));
    }
    m_panel->setFollow(!m_panelChannelId.isEmpty(), follows(m_panelChannelId));
    m_searchPage->refreshFollow();
}

QVector<ytmusic::Item> MainWindow::watchLater() const
{
    QVector<ytmusic::Item> out;
    const QJsonArray saved = QJsonDocument::fromJson(QSettings().value("youtube/watchLater").toByteArray()).array();
    for (const QJsonValue &v : saved) {
        const QJsonObject o = v.toObject();
        ytmusic::Item it;
        it.kind = ytmusic::Kind::Video;
        it.id = o.value("id").toString();
        it.title = o.value("title").toString();
        it.artist = o.value("channel").toString();
        it.channelId = o.value("channelId").toString();
        it.avatar = o.value("avatar").toString();
        it.duration = o.value("length").toString();
        if (!it.id.isEmpty())
            out << it;
    }
    return out;
}

void MainWindow::setWatchLater(const QVector<ytmusic::Item> &items, bool keep)
{
    QVector<ytmusic::Item> list = watchLater();
    QSet<QString> ids;
    for (const ytmusic::Item &it : items)
        ids.insert(it.id);
    list.erase(std::remove_if(list.begin(), list.end(), [&ids](const ytmusic::Item &it) { return ids.contains(it.id); }), list.end());
    if (keep)
        list = items + list;   // newest first
    QJsonArray saved;
    for (const ytmusic::Item &it : list)
        saved.append(QJsonObject{{"id", it.id}, {"title", it.title}, {"channel", it.artist}, {"channelId", it.channelId},
                                 {"avatar", it.avatar}, {"length", it.duration}});
    QSettings().setValue("youtube/watchLater", QJsonDocument(saved).toJson(QJsonDocument::Compact));
    toast(keep ? (items.size() == 1 ? T("Saved to Watch later") : T("%1 videos saved to Watch later").arg(items.size()))
               : T("Removed from Watch later"));
    if (m_ytNav.size() > 3 && m_ytNav[3]->isChecked())
        showWatchLater();
}

void MainWindow::showWatchLater()
{
    showYouTube();
    markYouTubeMenu(3);
    const QVector<ytmusic::Item> items = watchLater();
    m_searchPage->showVideos(items.isEmpty() ? T("Watch later: nothing yet. Right-click a video, then Save to Watch later.")
                                             : T("Watch later"), items);
}

void MainWindow::nameChannels()
{
    // A stream played before 1.8.7 is in the history without its channel:
    // no name, no picture (Batin, 2026-12-24). Looked up, a few at a time.
    int asked = 0;
    for (const ListeningStats::Entry &e : m_stats.history()) {
        if (!e.video || e.id.isEmpty() || !e.artist.isEmpty() || m_channelNamesAsked.contains(e.id))
            continue;
        m_channelNamesAsked.insert(e.id);
        m_ytClient.channelOf(e.id, [this, id = e.id](const ytmusic::Item &channel) {
            if (channel.artist.isEmpty()) {
                m_channelNamesAsked.remove(id);   // asked again next time
                return;
            }
            m_stats.nameChannel(id, channel.artist);
            m_searchPage->rememberAvatar(channel.artist, channel.avatar);
            if (m_ytNav.size() > 1 && m_ytNav[1]->isChecked() && m_searchPage->showingVideos(T("History"))) {
                const int at = m_searchPage->homeScroll();
                showVideoHistory();
                m_searchPage->setHomeScroll(at);
            }
        });
        if (++asked >= 6)
            break;
    }
}

void MainWindow::showVideoHistory()
{
    showYouTube();
    markYouTubeMenu(1);
    QVector<ytmusic::Item> items;
    QSet<QString> seen;
    const QDateTime now = QDateTime::currentDateTime();
    for (const ListeningStats::Entry &e : m_stats.history()) {
        if (!e.video || e.id.isEmpty() || seen.contains(e.id))
            continue;
        seen.insert(e.id);
        ytmusic::Item it;
        it.kind = ytmusic::Kind::Video;
        it.id = e.id;
        it.title = e.title;
        it.artist = e.artist;
        const qint64 days = e.at.daysTo(now);
        it.extra = days <= 0 ? T("watched today") : days == 1 ? T("watched yesterday")
                                                                           : T("watched %1 days ago").arg(days);
        items << it;
    }
    m_searchPage->showVideos(T("History"), items);
    nameChannels();
}

namespace {

// A widget as it is on screen with mpv's picture in it (a widget's own grab
// sees that window black), and only this app: Windows draws the window for
// us (PrintWindow, full content), so a window lying over it (Discord, a
// browser) is not in the picture as it was with a screen grab.
QPixmap grabWithVideo(QWidget *widget, QRect part = {})
{
#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif
    QWidget *top = widget->window();
    const HWND hwnd = reinterpret_cast<HWND>(top->winId());
    RECT r;
    if (!GetWindowRect(hwnd, &r))
        return {};
    const int w = r.right - r.left, h = r.bottom - r.top;
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(dc, bitmap);
    const bool drawn = PrintWindow(hwnd, dc, PW_RENDERFULLCONTENT);
    SelectObject(dc, old);
    const QImage whole = drawn ? QImage::fromHBITMAP(bitmap) : QImage();
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    if (whole.isNull())
        return {};
    const qreal dpr = top->devicePixelRatioF();
    if (part.isNull())
        part = widget->rect();   // all of it, or `part` of it in its own coordinates
    const QPoint at = (widget->mapToGlobal(part.topLeft()) * dpr) - QPoint(r.left, r.top);
    QPixmap out = QPixmap::fromImage(whole.copy(QRect(at, part.size() * dpr)));
    out.setDevicePixelRatio(dpr);
    return out;
}

// The app's ghost (assets/make_icon.py's shape, on its 256 grid) as a path:
// drawn, not a picture, so it is sharp at any size and takes the accent.
QPainterPath ghostPath(qreal shift)
{
    static const QPointF body[] = {{56, 226}, {56, 96}, {104, 40}, {160, 40}, {212, 92}, {212, 196}, {198, 232},
                                   {176, 206}, {154, 236}, {132, 208}, {110, 236}, {88, 208}};
    static const QPointF eyes[2][4] = {{{90, 106}, {120, 96}, {120, 138}, {90, 148}},
                                       {{140, 96}, {170, 106}, {170, 148}, {140, 138}}};
    QPainterPath path;
    QPolygonF outline;
    for (const QPointF &p : body)
        outline << p + QPointF(shift, shift);
    path.addPolygon(outline);
    path.closeSubpath();
    for (const auto &eye : eyes) {
        QPolygonF hole;
        for (const QPointF &p : eye)
            hole << p + QPointF(shift, shift);
        QPainterPath cut;
        cut.addPolygon(hole);
        cut.closeSubpath();
        path = path.subtracted(cut);
    }
    return path;
}

// The switch between the two layouts as a short intro, the way a game or a
// TV app opens on its mark (Batın, 2026-11-08): the ghost comes up over the
// old page, floats a moment with the layout's name, and grows away to show
// the new one. ~0.75 s; the pages under it are pictures taken before.
class GhostIntro : public QWidget
{
public:
    GhostIntro(QWidget *parent, const QPixmap &before, const QPixmap &after, const QString &name)
        : QWidget(parent), m_before(before), m_after(after), m_name(name)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *run = new QVariantAnimation(this);
        run->setDuration(760);
        run->setStartValue(0.0);
        run->setEndValue(1.0);
        connect(run, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_t = v.toReal();
            update();
        });
        connect(run, &QAbstractAnimation::finished, this, &QObject::deleteLater);
        run->start();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.drawPixmap(0, 0, m_t < 0.45 ? m_before : m_after);
        // The veil: up fast, held, away at the end.
        const qreal veil = m_t < 0.22 ? m_t / 0.22 : m_t > 0.68 ? qMax(0.0, 1 - (m_t - 0.68) / 0.32) : 1.0;
        QColor back = theme::window();
        back.setAlphaF(veil);
        p.fillRect(rect(), back);
        // The ghost: pops in (a little overshoot), floats, grows away.
        qreal scale, alpha;
        if (m_t < 0.4) {
            const qreal k = m_t / 0.4;
            scale = 0.55 + 0.45 * QEasingCurve(QEasingCurve::OutBack).valueForProgress(k);
            alpha = qMin(1.0, k * 1.6);
        } else if (m_t < 0.66) {
            scale = 1.0;
            alpha = 1.0;
        } else {
            const qreal k = (m_t - 0.66) / 0.34;
            scale = 1.0 + 0.7 * QEasingCurve(QEasingCurve::InCubic).valueForProgress(k);
            alpha = 1 - k;
        }
        const qreal side = qMin(width(), height()) * 0.22;
        const qreal floatY = std::sin(m_t * 3.14159265358979 * 2) * side * 0.04;
        const QPointF centre(width() / 2.0, height() / 2.0 - side * 0.18 + floatY);
        p.save();
        p.setOpacity(alpha);
        // A soft glow of the accent behind it.
        QColor glow = theme::accent();
        QRadialGradient halo(centre, side * scale);
        glow.setAlphaF(0.28);
        halo.setColorAt(0, glow);
        glow.setAlphaF(0);
        halo.setColorAt(1, glow);
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(centre, side * scale, side * scale);
        p.translate(centre);
        p.rotate(std::sin(m_t * 3.14159265358979 * 3) * 4 * (1 - m_t));   // a small sway as it moves
        p.scale(side * scale / 256.0, side * scale / 256.0);
        p.translate(-134, -138);
        p.setBrush(QColor(42, 46, 48));
        p.drawPath(ghostPath(-8));
        p.setBrush(theme::accent());
        p.drawPath(ghostPath(0));
        p.restore();
        // The layout's name under it, in only while the ghost holds.
        const qreal word = m_t < 0.25 ? 0 : m_t < 0.4 ? (m_t - 0.25) / 0.15 : m_t < 0.62 ? 1 : qMax(0.0, 1 - (m_t - 0.62) / 0.12);
        if (word > 0) {
            p.setOpacity(word);
            QFont f = font();
            f.setPixelSize(qMax(14, int(side * 0.16)));
            f.setWeight(QFont::DemiBold);
            f.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
            p.setFont(f);
            p.setPen(theme::c().textBright);
            p.drawText(QRectF(0, centre.y() + side * 0.62, width(), side * 0.4), Qt::AlignHCenter | Qt::AlignTop, m_name);
        }
    }

private:
    QPixmap m_before, m_after;
    QString m_name;
    qreal m_t = 0;
};

} // namespace

void MainWindow::applyLayoutColors()
{
    // Batın, 2026-11-08: a grey ground under the whole window and the cards
    // a step lighter on it, each with a soft shadow, as if they stood off it
    // (Black has no room for a shadow, so the ground goes grey). First the
    // YouTube layout, then the music layout too, so the two read as one app.
    if (!m_mainPanel || !centralWidget())
        return;
    auto *menu = static_cast<FloatingCard *>(m_ytSidebar);
    const QColor ground = theme::ground();   // Black 18, Light ~240
    const QColor page = theme::panel();      // Black 24, Light 255
    const QColor raised = theme::panelRaised();
    // The library, the page and the now playing panel are all "#panel"-like
    // cards on the ground; the YouTube menu is a step lighter still.
    // Set only when it changes (a theme): setting the same sheet again
    // restyles every widget in the window, ~90 ms that froze each switch
    // between songs and videos (Batin, 2026-12-06: "it stutters").
    const QString sheet = QStringLiteral(
        "QWidget#central, QWidget#topBar, QWidget#nowPlaying { background: %1; }"
        "QSplitter::handle { background: transparent; }"
        "QWidget#libraryPanel, QWidget#panel { background: %2; border-radius: 12px; }")
                              .arg(ground.name(), page.name());
    if (centralWidget()->styleSheet() != sheet)
        centralWidget()->setStyleSheet(sheet);
    // On Light the cards' shadow shows on all four sides (Batin, 2026-11-12:
    // it fell only into the gaps between them, the top and bottom edges met
    // the strip and the bar flat), so there the cards stand 8 px off them as
    // they do off each other. The dark themes have no shadow and keep the
    // cards against the strip and the bar.
    if (m_bodyBox) {
        const int edge = theme::c().light ? 8 : 0;
        // The YouTube side has no song bar under the cards: they stand off
        // the window's bottom edge as off each other, floating (Batin,
        // 2026-11-20: flush with the edge they looked cut off).
        m_bodyBox->setContentsMargins(8, edge, 8, m_youtubeLayout ? 8 : edge);
    }
    if (menu) {
        menu->raisedLook = true;
        menu->raisedFill = raised;
        menu->update();
    }
    if (!m_shadows) {
        auto *layer = new ShadowLayer(centralWidget());
        layer->cards = [this] {
            QList<QRect> out;
            QWidget *ground = centralWidget();
            const auto add = [&](QWidget *w, int trimRight = 0) {
                if (w && w->isVisible() && w->width() > 0)
                    out << QRect(w->mapTo(ground, QPoint(0, 0)), w->size() - QSize(trimRight, 0));
            };
            add(m_ytSidebar, FloatingCard::kShadow - 2);
            add(m_libraryPanel);
            add(m_mainPanel);
            add(m_rightPane);   // the now playing view or the queue: their pane
            return out;
        };
        for (QWidget *w : {static_cast<QWidget *>(m_mainPanel), m_ytSidebar, m_libraryPanel, m_rightPane})
            if (w)
                static_cast<ShadowLayer *>(layer)->follow(w);
        m_shadows = layer;
    }
    m_shadows->show();
    m_shadows->lower();
    m_shadows->update();
}
void MainWindow::holdSurfaceWhile(QObject *animation)
{
    // mpv's picture is a window over the app that no widget can lie on
    // (it is put back on top whenever the page moves), so while the switch
    // plays it is put away, the sound going on, and comes back after.
    m_surfaceHeld = true;
    placeSurface();
    connect(animation, &QObject::destroyed, this, [this] {
        m_surfaceHeld = false;
        placeSurface();
    });
}

void MainWindow::applyUsage()
{
    // Music only / YouTube only (Settings > Appearance): the video button is
    // gone and the app stays on that side (Batın, 2026-11-12).
    const QString usage = QSettings().value("look/usage", "both").toString();
    m_youtubeButton->setVisible(usage == QLatin1String("both"));
    if (usage == QLatin1String("music") && m_youtubeLayout)
        setYouTubeLayout(false, false);
    else if (usage == QLatin1String("youtube") && !m_youtubeLayout)
        setYouTubeLayout(true, false);
}

void MainWindow::setYouTubeLayout(bool youtube, bool animate, const std::function<void()> &then)
{
    {
        const QString usage = QSettings().value("look/usage", "both").toString();
        if (usage == QLatin1String("music"))
            youtube = false;
        else if (usage == QLatin1String("youtube"))
            youtube = true;
        // Held on its side already: only what was to follow.
        if (usage != QLatin1String("both") && youtube == m_youtubeLayout) {
            if (then)
                then();
            return;
        }
    }
    // How the layouts change: the ghost intro (default), a slide, or at once.
    const QString style = QSettings().value("look/layoutSwitch", "ghost").toString();
    const bool slideStyle = style == QLatin1String("slide");
    // The page as it is, to slide away; not over a video, whose picture is a
    // window of its own the slide could not carry.
    // Over a video (its picture is mpv's own window, which a widget's grab
    // sees black) the page is taken from the screen, and the cover is made a
    // window of its own so it can lie over mpv's (Batın, 2026-11-08: the
    // intro did not show while a video was open).
    // What changes runs from the cards' top to the window's bottom: the song
    // bar shows on one side only, so the cards are taller on the other. Only
    // the cards were taken before, and the strip where the bar had been
    // showed the new side through the old one (Batin, 2026-11-20).
    const auto changing = [this] {
        const QPoint at = m_split->mapTo(this, QPoint(0, 0));
        const QWidget *ground = centralWidget();
        return QRect(ground->mapTo(this, QPoint(0, 0)).x(), at.y(), ground->width(),
                     ground->mapTo(this, QPoint(0, ground->height())).y() - at.y());
    };
    const QRect area = changing();
    QPixmap before;
    const bool overVideo = videoShowing();
    if (animate && style != QLatin1String("instant") && isVisible() && !isMinimized()) {
        if (overVideo) {
            before = grabWithVideo(this, area);
            if (before.isNull())
                before = grab(area);
        } else {
            before = grab(area);
        }
    }
    // Each layout keeps its own left width: the library's covers and the
    // YouTube menu are folded or opened apart.
    if (animate && youtube != m_youtubeLayout)
        QSettings().setValue(m_youtubeLayout ? "layout/ytWidth" : "layout/libraryWidth", m_split->sizes().value(0));
    m_youtubeLayout = youtube;
    QSettings().setValue("layout/youtube", youtube);
    updateBarDetached();
    if (m_nowPlaying && m_pages && m_videoPage)
        m_nowPlaying->setVisible(!youtube && !m_videoFull && !(m_pages->currentWidget() == m_videoPage && !m_videoPoppedOut));
    updatePanelVisibility();
    // The splitter gives the now playing view's room back on its next turn;
    // the switch takes its picture of the new side before that, and the
    // view's place showed empty through the intro (Batin, 2026-11-20).
    if (m_rightSplit)
        m_rightSplit->refresh();
    tabsChanged();   // the tabs are the YouTube side's
    // The YouTube menu has the profile at its foot: the top one only on the
    // music side (Batin, 2026-11-20).
    if (m_profileButton)
        m_profileButton->setVisible(!youtube);
    if (m_bellButton)
        m_bellButton->setVisible(youtube);
    SearchPopup::setYouTube(youtube);
    {
        const int wanted = QSettings().value(youtube ? "layout/ytWidth" : "layout/libraryWidth", -1).toInt();
        const int total = m_split->sizes().value(0) + m_split->sizes().value(1);
        if (animate && wanted > 0 && total > wanted)
            m_split->setSizes({wanted, total - wanted});
    }
    theme::style(m_youtubeButton, youtube ? QStringLiteral("color: @accentText;") : QString());
    m_leftStack->setCurrentIndex(youtube ? 1 : 0);
    applyLayoutColors();
    if (youtube) {
        fillYouTubeSidebar();
        showYouTube();
    } else {
        // What was typed for YouTube is not a music search (2026-11-12).
        {
            const QSignalBlocker quiet(m_search);
            m_search->clear();
        }
        m_searchTimer.stop();
        m_search->setPlaceholderText(T("What do you want to play?"));
        if (m_searchPage->youTubeMode())
            m_searchPage->setYouTubeMode(false);
        showHome();
    }
    if (then)
        then();
    if (before.isNull())
        return;
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    const QPixmap after = grab(area);
    if (!slideStyle) {
        // A child of the window itself, as mpv's picture is: only a sibling
        // can be raised over it.
        auto *intro = new GhostIntro(this, before, after, youtube ? "YouTube" : T("Music"));
        if (overVideo)
            holdSurfaceWhile(intro);
        intro->setGeometry(area);
        intro->show();
        intro->raise();
        return;
    }
    auto *cover = new QWidget(this);
    if (overVideo)
        holdSurfaceWhile(cover);
    cover->setGeometry(area);
    cover->setAttribute(Qt::WA_TransparentForMouseEvents);
    const int w = area.width();
    const int dir = youtube ? 1 : -1;   // YouTube comes in from the right, music from the left
    auto *old = new QLabel(cover);
    old->setPixmap(before);
    old->setGeometry(0, 0, w, area.height());
    auto *fresh = new QLabel(cover);
    fresh->setPixmap(after);
    fresh->setGeometry(dir * w, 0, w, area.height());
    cover->show();
    cover->raise();
    auto *group = new QParallelAnimationGroup(cover);
    for (auto [label, from, to] : {std::tuple{old, 0, -dir * w}, std::tuple{fresh, dir * w, 0}}) {
        auto *slide = new QPropertyAnimation(label, "pos", group);
        slide->setDuration(240);
        slide->setEasingCurve(QEasingCurve::OutCubic);
        slide->setStartValue(QPoint(from, 0));
        slide->setEndValue(QPoint(to, 0));
        group->addAnimation(slide);
    }
    connect(group, &QAbstractAnimation::finished, cover, &QObject::deleteLater);
    group->start();
}

void MainWindow::markYouTubeMenu(int nav, int list, const QString &channel)
{
    m_followWaiting.reset();   // another page now: Following is not brought back over it
    m_ytMark = nav;
    for (int i = 0; i < m_ytNav.size(); ++i)
        m_ytNav[i]->setChecked(i == nav);
    if (m_ytSearchNav)
        m_ytSearchNav->setChecked(nav == kYtSearch);
    const auto mark = [](QListWidget *rows, const QVariant &key) {
        if (!rows)
            return;
        QListWidgetItem *hit = nullptr;
        for (int i = 0; i < rows->count() && key.isValid() && !hit; ++i)
            if (rows->item(i)->data(Qt::UserRole) == key)
                hit = rows->item(i);
        if (hit) {
            rows->setCurrentItem(hit);
        } else {
            rows->clearSelection();
            rows->setCurrentItem(nullptr);
        }
    };
    mark(m_ytLists, list >= 0 ? QVariant(list) : QVariant());
    mark(m_ytChannels, channel.isEmpty() ? QVariant() : QVariant(channel));
}

void MainWindow::showYouTube()
{
    // YouTube's pages are the YouTube side's: "Go to channel" on a video
    // found from the music side opened the channel beside the music library
    // (Batin, 2026-12-24).
    if (!m_youtubeLayout && QSettings().value("look/usage", "both").toString() != QLatin1String("music")) {
        setYouTubeLayout(true, false);
        if (m_youtubeLayout)
            return;   // it came through here
    }
    markYouTubeMenu(0);
    QWidget *now = m_pages->currentWidget();
    if (now != m_searchPage)
        m_beforeSearch = now == m_videoPage || now == m_lyricsView ? m_pages->widget(0) : now;
    if (now == m_lyricsView)
        m_beforeLyrics = nullptr;
    {
        const QSignalBlocker quiet(m_search);
        m_search->clear();
    }
    m_searchTimer.stop();
    m_searchPage->setYouTubeMode(true);
    m_searchPage->setQuery(QString());
    m_searchPage->showYouTubeHome();
    m_search->setPlaceholderText(T("Search YouTube"));
    m_pages->setCurrentWidget(m_searchPage);
}

void MainWindow::showHome()
{
    if (m_youtubeLayout) {
        showYouTube();
        return;
    }
    // The music home: the box searches music again.
    if (m_searchPage->youTubeMode())
        m_searchPage->setYouTubeMode(false);
    m_search->setPlaceholderText(T("What do you want to play?"));
    m_open = -1;
    m_libraryList->clearSelection();
    m_pages->setCurrentIndex(0);
}

void MainWindow::openPlaylist(int index, bool keepView)
{
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    // A video list belongs to the YouTube side, wherever it was opened from.
    if (!all[index].audio && !m_youtubeLayout && QSettings().value("look/usage", "both").toString() != QLatin1String("music")) {
        setYouTubeLayout(true, true, [this, index, keepView] { openPlaylist(index, keepView); });
        return;
    }
    // Reopened after its file changed (a drag, a removal, a rescan): stay
    // where the list was scrolled and keep the search.
    const int scrolled = keepView ? m_songs->verticalScrollBar()->value() : 0;
    const QString searched = keepView ? m_songSearch->text() : QString();
    m_open = index;
    // The library shows which list is open, however it was opened (a row,
    // the island's or the bar's cover, the profile): Batin, 2026-11-12, the
    // cover went to Liked songs and the row stayed on the list before.
    {
        QListWidgetItem *mark = nullptr;
        for (int r = 0; r < m_libraryList->count() && !mark; ++r) {
            QListWidgetItem *row = m_libraryList->item(r);
            if (row->data(tiles::kFolderRole).toString().isEmpty() && row->data(tiles::kIndexRole).toInt() == index &&
                row->data(tiles::kIndexRole).isValid())
                mark = row;
        }
        if (mark) {
            if (m_libraryList->currentItem() != mark)
                m_libraryList->setCurrentItem(mark);
        } else {
            m_libraryList->clearSelection();
            m_libraryList->setCurrentItem(nullptr);
        }
    }
    markYouTubeMenu(-1, index);   // a video list's row on the YouTube menu
    const Playlist &p = all[index];
    m_playlistKind->setText(p.audio ? T("PLAYLIST  ·  SONGS") : T("PLAYLIST  ·  VIDEOS"));
    m_playlistInfo->setText(subtitleFor(p) + T("  ·  added ") +
                            QLocale().toString(p.modified.date(), QLocale::ShortFormat));
    showSharedBy(p.shared);
    showDescription();
    static_cast<PlaylistHeader *>(m_playlistCover)->setName(p.name);
    static_cast<PlaylistHeader *>(m_playlistCover)->setTint(
        QSettings().value("headerColor/" + QFileInfo(p.path).fileName()).value<QColor>());

    setVideoGrid(!p.audio);
    // Recommendations for another list are asked again; the same list
    // (reopened after a change) keeps the ones shown, less any added.
    if (!p.audio) {
        m_recBox->hide();
        updateRecCard();
        m_recFor.clear();
    } else if (p.path != m_recFor) {
        m_recFor = p.path;
        m_recAutoArmed = true;
        setRecommendedOpen(false);
        QTimer::singleShot(0, this, [this] { loadRecommended(true); });
    } else {
        QTimer::singleShot(0, this, [this] { showRecommended(false); });
    }
    m_songSearch->blockSignals(true);
    m_songSearch->setText(searched);
    m_songSearch->blockSignals(false);
    m_songs->clear();
    const QString added = relativeTime(p.modified);
    int entryIndex = 0;
    for (const PlaylistEntry &entry : p.readEntries()) {
        const auto [track, artist] = splitTitle(entry.title);
        auto *row = new QListWidgetItem(track);
        row->setData(Qt::UserRole, entry.target);
        row->setData(tiles::kEntryRole, entryIndex++);
        row->setData(tiles::kArtistRole, artist);
        row->setData(tiles::kListSecondsRole, entry.seconds);
        row->setData(tiles::kAddedRole, entry.added.isValid() ? relativeTime(entry.added) : added);
        row->setData(tiles::kAddedAtRole, entry.added.isValid() ? entry.added : p.modified);
        row->setData(tiles::kOfflineRole, m_offline.has(entry.target));
        if (!p.audio)
            row->setData(tiles::kProgressRole, m_watched.value(youtube::videoId(entry.target), 0.0));
        m_songs->addItem(row);
    }
    // Each list keeps the sort it was last shown with, as in Spotify.
    const QStringList sort = QSettings().value("sort/" + QFileInfo(p.path).fileName()).toStringList();
    m_sortKey = static_cast<SortKey>(sort.value(0).toInt());
    m_shuffleSeed = sort.value(2).toUInt();
    m_shuffleAt = QDateTime::fromString(sort.value(3), Qt::ISODate);   // none before 1.8.5: a plain shuffle
    m_sortDescending = sort.value(1) == "desc";
    markNeverRows();
    fillDurations();
    applySort();   // and filterSongs, which shows the empty hint
    showDownloadState();
    m_pages->setCurrentIndex(1);
    m_visitSoon.start();   // another list on the same page is another place
    if (keepView) {
        m_songs->verticalScrollBar()->setValue(scrolled);
    } else {
        m_songs->scrollToTop();
        m_playlistCover->setFixedHeight(headerTallNow());
    }
    layoutHeader();
    // Ask for every song's cover now rather than as each row scrolls into
    // view, so the list fills in while it is being looked at. A few at a
    // time: read in one go, 200 covers held the window still for 0.3 s and
    // a list of 1000 for over a second (2026-12-19).
    const int round = ++m_coverRound;
    QStringList targets;
    for (int row = 0; row < m_songs->count(); ++row)
        targets << m_songs->item(row)->data(Qt::UserRole).toString();
    askCovers(round, targets, 0);
}

void MainWindow::askCovers(int round, const QStringList &targets, int from)
{
    if (round != m_coverRound)
        return;   // another list is open now
    QElapsedTimer spent;
    spent.start();
    int at = from;
    while (at < targets.size() && spent.elapsed() < 6)
        m_covers.get(idForTarget(targets[at++]), ThumbnailCache::Size::Card);
    if (at < targets.size())
        QTimer::singleShot(4, this, [this, round, targets, at] { askCovers(round, targets, at); });
}

// -- songs: sort, search, reorder ---------------------------------------------

void MainWindow::sortBy(SortKey key)
{
    // Up, down, then back to the list's own order.
    if (key == SortKey::Custom || key != m_sortKey) {
        m_sortKey = key;
        m_sortDescending = false;
    } else if (!m_sortDescending) {
        m_sortDescending = true;
    } else {
        m_sortKey = SortKey::Custom;
        m_sortDescending = false;
    }
    saveSort();
    applySort();
}

void MainWindow::sortVideos(SortKey key, bool descending)
{
    m_sortKey = key;
    m_sortDescending = descending;
    saveSort();
    applySort();
}

void MainWindow::saveSort()
{
    if (m_open >= 0) {
        const QString file = QFileInfo(m_library.playlists()[m_open].path).fileName();
        QSettings settings;
        if (m_sortKey == SortKey::Custom)
            settings.remove("sort/" + file);
        else
            settings.setValue("sort/" + file, QStringList{QString::number(int(m_sortKey)),
                                                          m_sortDescending ? "desc" : "asc",
                                                          QString::number(m_shuffleSeed),
                                                          m_shuffleAt.toString(Qt::ISODate)});
    }
}

void MainWindow::applySort()
{
    QVector<QListWidgetItem *> items;
    while (m_songs->count() > 0)
        items << m_songs->takeItem(0);
    const QCollator collator = [] { QCollator c; c.setNumericMode(true); c.setCaseSensitivity(Qt::CaseInsensitive); return c; }();
    auto seconds = [this](const QListWidgetItem *item) {
        const int known = m_resolver.durationFor(idForTarget(item->data(Qt::UserRole).toString()));
        return known > 0 ? known : item->data(tiles::kListSecondsRole).toInt();   // as the row shows it
    };
    auto published = [this](const QListWidgetItem *item) {
        const QString id = idForTarget(item->data(Qt::UserRole).toString());
        const QDate date = m_resolver.uploadDateFor(id);
        if (!date.isValid())
            m_resolver.requestUploadDate(id);
        return date;
    };
    auto entry = [](const QListWidgetItem *item) { return item->data(tiles::kEntryRole).toInt(); };
    if (m_videoSort) {
        const char *names[] = {"Manual", "Title", "Channel", "Date added", "Length", "Shuffled", "Date published"};
        m_videoSort->setText(T("Sort: %1").arg(T(names[qBound(0, int(m_sortKey), 6)])));
    }
    const SortKey key = m_sortKey;
    const bool down = m_sortDescending;
    // A shuffled list keeps its order across visits: the same seed gives the
    // same permutation of the file's entries.
    QVector<int> rank(items.size());
    if (key == SortKey::Shuffled) {
        if (m_shuffleAt.isValid()) {
            QVector<PlaylistEntry> songs(items.size());
            for (const QListWidgetItem *item : std::as_const(items)) {
                const QString artist = item->data(tiles::kArtistRole).toString();
                if (const int i = entry(item); i >= 0 && i < songs.size())
                    songs[i] = {artist.isEmpty() ? item->text() : artist + QStringLiteral(" - ") + item->text(),
                                item->data(Qt::UserRole).toString(), {}};
            }
            const QVector<int> order = shuffleOrder(songs, m_shuffleAt, m_shuffleSeed);
            for (int place = 0; place < order.size(); ++place)
                rank[order[place]] = place;
        } else {
            std::iota(rank.begin(), rank.end(), 0);
            std::shuffle(rank.begin(), rank.end(), std::mt19937(m_shuffleSeed));
        }
    }
    std::stable_sort(items.begin(), items.end(), [&](const QListWidgetItem *a, const QListWidgetItem *b) {
        int c = 0;
        switch (key) {
        case SortKey::Title:
            c = collator.compare(a->text(), b->text());
            break;
        case SortKey::Artist:
            c = collator.compare(a->data(tiles::kArtistRole).toString(), b->data(tiles::kArtistRole).toString());
            if (c == 0)
                c = collator.compare(a->text(), b->text());
            break;
        case SortKey::Duration: {
            // Lengths still unknown go last either way.
            const int x = seconds(a), y = seconds(b);
            if ((x > 0) != (y > 0))
                return x > 0;
            c = x - y;
            break;
        }
        case SortKey::Added: {
            // Songs added here carry their own moment; the bot's arrive
            // together with the list, and among those the file's order is
            // the order they came in.
            const QDateTime x = a->data(tiles::kAddedAtRole).toDateTime(), y = b->data(tiles::kAddedAtRole).toDateTime();
            c = x < y ? -1 : x > y ? 1 : 0;
            break;
        }
        case SortKey::Published: {
            // Not known yet: last either way; they come in as they are asked.
            const QDate x = published(a), y = published(b);
            if (x.isValid() != y.isValid())
                return x.isValid();
            c = x < y ? -1 : x > y ? 1 : 0;
            break;
        }
        case SortKey::Shuffled:
            c = rank.value(entry(a)) - rank.value(entry(b));
            break;
        case SortKey::Custom:
            break;
        }
        if (c == 0)
            c = entry(a) - entry(b);   // ties keep the file's order
        return down ? c > 0 : c < 0;
    });
    for (int row = 0; row < items.size(); ++row) {
        items[row]->setData(tiles::kNumberRole, row + 1);
        m_songs->addItem(items[row]);
    }

    for (const auto &[k, button] : m_sortButtons) {
        const bool active = k == m_sortKey && k != SortKey::Custom;
        if (!button->property("label").toString().isEmpty())
            button->setText(button->property("label").toString() +
                            (active ? (m_sortDescending ? QStringLiteral("  ▾") : QStringLiteral("  ▴")) : QString()));
        button->setProperty("active", active);
        button->style()->unpolish(button);
        button->style()->polish(button);
        button->update();
    }
    if (m_pageShuffle) {
        auto *b = static_cast<icons::IconButton *>(m_pageShuffle);
        const bool on = m_sortKey == SortKey::Shuffled;
        b->setColors(on ? theme::accentText() : theme::c().dim, on ? theme::accentText().lighter(120) : theme::c().strong);
        b->setDot(on);
    }
    filterSongs();
    markPlaying();
}

void MainWindow::filterSongs()
{
    const QString needle = m_songSearch->text().trimmed();
    int shown = 0;
    for (int row = 0; row < m_songs->count(); ++row) {
        QListWidgetItem *item = m_songs->item(row);
        const bool hide = !needle.isEmpty() &&
            !item->text().contains(needle, Qt::CaseInsensitive) &&
            !item->data(tiles::kArtistRole).toString().contains(needle, Qt::CaseInsensitive);
        item->setHidden(hide);
        shown += hide ? 0 : 1;
    }
    // An empty list says how to fill it; a search that hides every song
    // says so instead of leaving a blank page.
    m_emptyHint->setText(m_songs->count() == 0
        ? T("Nothing here yet.\nRight-click a song in any playlist and choose Add to playlist.")
        : T("No songs match \"%1\".").arg(needle));
    m_emptyHint->setVisible(shown == 0);
    // A drag moves songs in the file, so only where the rows are the file's
    // own order, all of them shown.
    const bool canDrag = m_sortKey == SortKey::Custom && needle.isEmpty() && !m_videoGrid;
    m_songs->setDragDropMode(canDrag ? QAbstractItemView::InternalMove : QAbstractItemView::NoDragDrop);
}

QVector<int> MainWindow::shownOrder() const
{
    QVector<int> order;
    for (int row = 0; row < m_songs->count(); ++row)
        order << m_songs->item(row)->data(tiles::kEntryRole).toInt();
    return order;
}

// -- a video list's cards dragged to another place, as on YouTube -------------------

int MainWindow::cardDropRow(const QPoint &at)
{
    // The place between two cards nearest the mouse: 0 before the first.
    int best = -1, closest = INT_MAX;
    for (int row = 0; row < m_songs->count(); ++row) {
        const QRect card = m_songs->visualItemRect(m_songs->item(row));
        if (at.y() < card.top() || at.y() > card.bottom())
            continue;
        const int away = qAbs(at.x() - card.center().x());
        if (away < closest) {
            closest = away;
            best = at.x() > card.center().x() ? row + 1 : row;
        }
    }
    if (best < 0)
        best = at.y() < 0 ? 0 : m_songs->count();
    return best;
}

bool MainWindow::dragCard(QEvent *event)
{
    const auto stop = [this] {
        m_cardDrag = -1;
        m_cardDragging = false;
        if (m_cardMark)
            m_cardMark->hide();
        m_songs->viewport()->unsetCursor();
    };
    if (event->type() == QEvent::MouseButtonPress) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        QListWidgetItem *item = m_songs->itemAt(mouse->position().toPoint());
        m_cardDrag = item && mouse->button() == Qt::LeftButton && !mouse->modifiers() &&
                             tiles::VideoCardDelegate::cardRect(m_songs->visualItemRect(item)).contains(mouse->position())
                         ? m_songs->row(item) : -1;
        m_cardPress = mouse->position().toPoint();
        m_cardDragging = false;
        return false;
    }
    if (event->type() == QEvent::MouseMove && m_cardDrag >= 0) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (!(mouse->buttons() & Qt::LeftButton)) {
            stop();
            return false;
        }
        const QPoint at = mouse->position().toPoint();
        if (!m_cardDragging) {
            if ((at - m_cardPress).manhattanLength() < QApplication::startDragDistance() * 2)
                return true;
            m_cardDragging = true;
            if (m_sortKey != SortKey::Custom || !m_songSearch->text().trimmed().isEmpty())
                toast(m_sortKey != SortKey::Custom ? T("Set Sort to Manual to move videos")
                                                   : T("Clear the search to move videos"));
        }
        if (m_sortKey != SortKey::Custom || !m_songSearch->text().trimmed().isEmpty())
            return true;   // said above; let go, it plays nothing
        m_songs->viewport()->setCursor(Qt::ClosedHandCursor);
        QScrollBar *bar = m_songs->verticalScrollBar();
        if (at.y() < 40)
            bar->setValue(bar->value() - 24);
        else if (at.y() > m_songs->viewport()->height() - 40)
            bar->setValue(bar->value() + 24);
        if (!m_cardMark) {
            m_cardMark = new QWidget(m_songs->viewport());
            m_cardMark->setAttribute(Qt::WA_TransparentForMouseEvents);
            m_cardMark->setAttribute(Qt::WA_StyledBackground);
        }
        const int to = cardDropRow(at);
        // At the end of a row the mark stays on it, not before the next one's first.
        const bool after = to > 0 && (to == m_songs->count() ||
            at.y() <= m_songs->visualItemRect(m_songs->item(to - 1)).bottom());
        const QRect card = m_songs->visualItemRect(m_songs->item(after ? to - 1 : to));
        m_cardMark->setStyleSheet(QStringLiteral("background: %1; border-radius: 2px;").arg(theme::accent().name()));
        m_cardMark->setGeometry(qBound(0, after ? card.right() - 1 : card.left() - 1, m_songs->viewport()->width() - 4),
                                card.top() + 8, 4, m_cardDelegate->cardSize().width() * 9 / 16);
        m_cardMark->show();
        m_cardMark->raise();
        return true;
    }
    if (event->type() == QEvent::MouseButtonRelease && m_cardDrag >= 0) {
        const bool dragged = m_cardDragging;
        const int from = m_cardDrag;
        const int to = cardDropRow(static_cast<QMouseEvent *>(event)->position().toPoint());
        const bool can = m_sortKey == SortKey::Custom && m_songSearch->text().trimmed().isEmpty();
        stop();
        if (!dragged)
            return false;
        if (can)
            QTimer::singleShot(0, this, [this, from, to] { moveCard(from, to > from ? to - 1 : to); });
        return true;
    }
    return false;
}

void MainWindow::moveCard(int from, int to)
{
    if (m_sortKey != SortKey::Custom || from == to || from < 0 || to < 0 || from >= m_songs->count() || to >= m_songs->count())
        return;
    m_songs->insertItem(to, m_songs->takeItem(from));
    saveSongOrder();
}

void MainWindow::saveSongOrder()
{
    if (m_open < 0 || m_sortKey != SortKey::Custom)
        return;
    const QVector<int> order = shownOrder();
    bool moved = false;
    for (int i = 0; i < order.size(); ++i)
        moved |= order[i] != i;
    if (!moved)
        return;
    const QString path = m_library.playlists()[m_open].path;
    QFile before(path);
    if (before.open(QIODevice::ReadOnly)) {
        m_undoPath = path;
        m_undoBytes = before.readAll();
    }
    if (!Playlist::writeOrder(path, order))
        ghost::Box::warning(this, "Ghost Engine", T("The playlist file couldn't be written."));
    rescan();
}

void MainWindow::removeSelectedSongs()
{
    if (m_open < 0 || m_songs->selectedItems().isEmpty())
        return;
    QSet<int> gone;
    for (QListWidgetItem *item : m_songs->selectedItems())
        gone << item->data(tiles::kEntryRole).toInt();
    const Playlist &p = m_library.playlists()[m_open];
    QVector<int> keep;
    for (int i = 0; i < p.count; ++i)
        if (!gone.contains(i))
            keep << i;
    QFile before(p.path);
    if (before.open(QIODevice::ReadOnly)) {
        m_undoPath = p.path;
        m_undoBytes = before.readAll();
    }
    // The list playing: mpv drops them too, so the bar's "N of M" and Next
    // follow at once; it had the old list until another one was played
    // (Batin, 2026-12-05). The song playing plays on.
    QMultiHash<QString, int> goneTargets;
    if (m_mpv.connected() && QFileInfo(p.path).absoluteFilePath().compare(playingListPath(), Qt::CaseInsensitive) == 0) {
        const QVector<PlaylistEntry> entries = p.readEntries();
        for (int i : gone)
            goneTargets.insert(entries.value(i).target, i);
    }
    if (!Playlist::writeOrder(p.path, keep))
        ghost::Box::warning(this, "Ghost Engine", T("The playlist file couldn't be written."));
    else if (!goneTargets.isEmpty()) {
        const QVariantList mpvList = m_mpv.property("playlist").toList();
        const int pos = m_mpv.property("playlist-pos").toInt();
        for (int i = int(mpvList.size()) - 1; i >= 0; --i) {
            const QString target = mpvList[i].toMap().value("filename").toString();
            if (i != pos && goneTargets.contains(target)) {
                goneTargets.remove(target, goneTargets.value(target));
                m_mpv.command({"playlist-remove", i});
            }
        }
    }
    rescan();
}

void MainWindow::addSelectedSongsTo(const QString &path)
{
    // Songs the list already has are not added twice.
    const Playlist target = Playlist::peek(path);
    QSet<QString> has;
    for (const PlaylistEntry &e : target.readEntries())
        has << e.target;
    const QVector<PlaylistEntry> all = m_library.playlists().value(m_open).readEntries();
    QVector<PlaylistEntry> adding;
    QList<QListWidgetItem *> picked = m_songs->selectedItems();
    std::sort(picked.begin(), picked.end(), [this](QListWidgetItem *a, QListWidgetItem *b) { return m_songs->row(a) < m_songs->row(b); });
    for (QListWidgetItem *item : picked) {
        const PlaylistEntry e = all.value(item->data(tiles::kEntryRole).toInt());
        if (!e.target.isEmpty() && !has.contains(e.target)) {
            adding << e;
            has << e.target;
        }
    }
    if (adding.isEmpty()) {
        toast(T("Already in %1").arg(target.name));
        return;
    }
    if (!Playlist::append(path, adding)) {
        ghost::Box::warning(this, T("Add to playlist"), T("The playlist file couldn't be written."));
        return;
    }
    if (path == likedPath(false))
        likedOnTop(path, int(target.count));
    toast(adding.size() == 1 ? T("Added to %1").arg(target.name)
                             : T("%1 songs added to %2").arg(adding.size()).arg(target.name));
    rescan();
}

void MainWindow::newPlaylist(const QString &folder, bool addSelected, bool audio)
{
    bool ok = false;
    const QString name = ghost::getText(this, T("New playlist"), T("Playlist name:"), QLineEdit::Normal,
                                               QString(), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    const QString path = m_library.createPlaylist(name, folder, false, audio);
    if (path.isEmpty()) {
        ghost::Box::warning(this, T("New playlist"), T("The playlist couldn't be made."));
        return;
    }
    if (addSelected && m_open >= 0 && !m_songs->selectedItems().isEmpty()) {
        addSelectedSongsTo(path);   // stays on the list the songs came from
        return;
    }
    if (!folder.isEmpty()) {
        m_openFolders.insert(folder);
        saveOpenFolders();
    }
    reopenAfter(path);
}

void MainWindow::toast(const QString &text, int ms)
{
    // A short note at the bottom of the window, gone by itself.
    if (!m_toast) {
        m_toast = new QLabel(this);
        m_toast->setObjectName("toast");
        m_toast->setAlignment(Qt::AlignCenter);
        m_toastTimer.setSingleShot(true);
        connect(&m_toastTimer, &QTimer::timeout, m_toast, &QWidget::hide);
        connect(m_toast, &QLabel::linkActivated, this, [this] {
            const auto action = m_toastAction;
            m_toastAction = nullptr;
            m_toast->hide();
            if (action)
                action();
        });
    }
    m_toastAction = nullptr;
    m_toast->setTextFormat(Qt::PlainText);
    m_toast->setText(text);
    m_toast->adjustSize();
    m_toast->resize(m_toast->width() + 36, m_toast->height() + 16);
    m_toast->move((width() - m_toast->width()) / 2, height() - m_nowPlaying->height() - m_toast->height() - 16);
    m_toast->show();
    m_toast->raise();
    m_toastTimer.start(ms);
}

void MainWindow::tip(const QString &id, const QString &text, const QString &link, std::function<void()> action)
{
    QSettings settings;
    QStringList shown = settings.value("hints/shown").toStringList();
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    if (!settings.value("hints/on", true).toBool() || shown.contains(id) || settings.value("hints/day").toString() == today ||
        !isVisible() || isMinimized() || !isActiveWindow() || m_videoFull || (m_toast && m_toast->isVisible()))
        return;   // not seen: it waits for the next time
    settings.setValue("hints/shown", shown << id);
    settings.setValue("hints/day", today);
    if (link.isEmpty())
        toast(text, 8000);
    else
        toastWithAction(text, link, std::move(action), 10000);
}

void MainWindow::tellPresence()
{
    // Not one of the tips, which can be turned off: this is about what others
    // see. Said while the card is really there, and only when it is looked at.
    QSettings settings;
    if (settings.value("presence/told").toBool() || !m_mpv.connected())
        return;
    const bool song = m_mpv.property("user-data/ghost/audio").toBool();
    const bool shown = !m_private && settings.value(song ? "presence/songs" : "presence/videos", true).toBool();
    if (!shown || !isVisible() || isMinimized() || !isActiveWindow() || m_videoFull || (m_toast && m_toast->isVisible())) {
        QTimer::singleShot(5000, this, [this] { tellPresence(); });
        return;
    }
    settings.setValue("presence/told", true);
    toastWithAction(T("What you play here shows on your Discord profile."), T("Settings"),
                    [this] {
                        showSettings();
                        m_settings->search(QStringLiteral("Discord"));
                    }, 12000);
}

void MainWindow::tipSkipped()
{
    // Told on the third time the same song is passed over in its first 20
    // seconds. Someone who hides songs already knows.
    const double at = m_mpv.property("time-pos").toDouble();
    const QString target = m_mpv.property("path").toString();
    if (at <= 0 || at > 20 || target.isEmpty() || taste::anyHidden())
        return;
    QSettings settings;
    QVariantMap skips = settings.value("hints/skips").toMap();
    const QString key = QString::fromLatin1(QCryptographicHash::hash(target.toUtf8(), QCryptographicHash::Md5).toHex().left(12));
    const int times = skips.value(key).toInt() + 1;
    if (skips.size() > 200)
        skips.clear();
    skips.insert(key, times);
    settings.setValue("hints/skips", skips);
    if (times < 3)
        return;
    auto [artist, track] = playingSong();
    const QString name = artist.isEmpty() ? track : artist + QStringLiteral(" - ") + track;
    // After the next song's own change of the page.
    QTimer::singleShot(900, this, [this, target, name, track = track] {
        tip(QStringLiteral("never"), T("You keep skipping %1").arg(track.isEmpty() ? T("this song") : track),
            T("Don't play it again"), [this, target, name] { setNever(target, name, true); });
    });
}

void MainWindow::toastWithAction(const QString &text, const QString &link, std::function<void()> action, int ms)
{
    toast(text, ms);
    m_toastAction = std::move(action);
    m_toast->setTextFormat(Qt::RichText);
    m_toast->setText(text.toHtmlEscaped() + QStringLiteral("  ·  <a href='act' style='color:%1; text-decoration:none'><b>%2</b></a>")
                                              .arg(theme::accent().name(), link.toHtmlEscaped()));
    m_toast->adjustSize();
    m_toast->resize(m_toast->width() + 36, m_toast->height() + 16);
    m_toast->move((width() - m_toast->width()) / 2, height() - m_nowPlaying->height() - m_toast->height() - 16);
}

void MainWindow::sponsorAsk()
{
    // Once, the first time a video plays: SponsorBlock is another server
    // the app would talk to, so it is the listener's to turn on.
    if (m_sbAsking || QSettings().value("sponsorblock/asked", false).toBool())
        return;
    m_sbAsking = true;
    QTimer::singleShot(1500, this, [this] {
        const auto answer = ghost::Box::question(this, T("Skip sponsors in videos?"),
            T("Ghost Engine can skip the sponsored parts of videos, as SponsorBlock's community marks them.\n\n"
                           "To find them it sends SponsorBlock the first 4 characters of a code made from the video's ID, "
                           "never the ID itself. Settings > Playback changes this, and can skip intros and outros too."),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        QSettings settings;
        settings.setValue("sponsorblock/asked", true);
        settings.setValue("sponsorblock/on", answer == QMessageBox::Yes);
        m_sbAsking = false;
        m_sbId.clear();
        sponsorCheck();
    });
}

void MainWindow::sponsorCheck()
{
    if (!m_mpv.connected())
        return;
    QString source = m_mpv.property("user-data/ghost/source").toString();
    QString id = youtube::videoId(source);
    if (id.isEmpty())
        id = youtube::videoId(m_mpv.property("path").toString());
    if (id == m_sbId)
        return;
    m_sbId = id;
    m_mpv.setProperty("user-data/ghost/skip-segments", QString());
    if (id.isEmpty())
        return;
    const bool song = m_mpv.property("user-data/ghost/audio").toBool();
    QSettings settings;
    if (!song && !settings.value("sponsorblock/asked", false).toBool()) {
        sponsorAsk();
        return;
    }
    QStringList categories;
    if (song) {
        if (settings.value("sponsorblock/music", false).toBool())
            categories << "music_offtopic";
    } else if (settings.value("sponsorblock/on", false).toBool()) {
        categories << "sponsor";
        if (settings.value("sponsorblock/more", false).toBool())
            categories << "selfpromo" << "interaction" << "intro" << "outro" << "preview";
    }
    if (categories.isEmpty())
        return;
    if (!m_sbNet)
        m_sbNet = new QNetworkAccessManager(this);
    // The k-anonymity lookup: the first 4 hex of the ID's SHA-256; the
    // answer holds every video sharing them, and the right one is picked here.
    const QString prefix = QString::fromLatin1(
        QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex().left(4));
    QUrl url(QStringLiteral("https://sponsor.ajay.app/api/skipSegments/") + prefix);
    QUrlQuery query;
    query.addQueryItem("categories", QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(categories)).toJson(QJsonDocument::Compact)));
    query.addQueryItem("actionType", "skip");
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setTransferTimeout(8000);
    QNetworkReply *reply = m_sbNet->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        reply->deleteLater();
        if (id != m_sbId || reply->error() != QNetworkReply::NoError)
            return;   // another video by now, or nothing marked (404) or no network
        QJsonArray parts;
        for (const QJsonValue &video : QJsonDocument::fromJson(reply->readAll()).array()) {
            if (video.toObject().value("videoID").toString() != id)
                continue;
            for (const QJsonValue &seg : video.toObject().value("segments").toArray()) {
                const QJsonObject o = seg.toObject();
                const QJsonArray at = o.value("segment").toArray();
                if (at.size() == 2)
                    parts.append(QJsonArray{at[0].toDouble(), at[1].toDouble(), o.value("category").toString()});
            }
        }
        if (parts.isEmpty())
            return;
        const QJsonObject given{{"id", id}, {"segments", parts}};
        m_mpv.setProperty("user-data/ghost/skip-segments",
                          QString::fromUtf8(QJsonDocument(given).toJson(QJsonDocument::Compact)));
    });
}

bool MainWindow::cookiesSignedOut() const
{
    // The Netscape file's account cookies, as cookies.lua counts them.
    QFile file(QFileInfo(findMpv()).absoluteDir().filePath("cookies.txt"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    static const QSet<QString> session{"SID", "HSID", "SSID", "APISID", "SAPISID", "LOGIN_INFO",
                                       "__Secure-1PSID", "__Secure-3PSID"};
    bool youtube = false;
    int signedIn = 0;
    while (!file.atEnd()) {
        QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith(QLatin1String("#HttpOnly_")))
            line = line.mid(10);
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        const QStringList f = line.split('\t');
        if (f.size() < 7 || !f[0].contains(QLatin1String("youtube.com")))
            continue;
        youtube = true;
        if (session.contains(f[5]))
            ++signedIn;
    }
    // __Secure-3PSID alone outlives a session that has ended.
    return youtube && signedIn < 2;
}

void MainWindow::songFailed(int entryId)
{
    // Every song failing in a row is rarely the songs: YouTube wants proof
    // that this is no bot (or the connection is down), and mpv only moves
    // on in silence. Said once two different songs have failed, and said
    // again with each further one, so it stays up for as long as songs keep
    // failing; the first song that opens takes it away.
    if (entryId < 0 || m_failedSongs.contains(entryId))
        return;
    // Why is known, and said with the way out of it: not covered by a guess.
    if (!m_mpv.property("user-data/ghost/wants-login").toString().isEmpty())
        return;
    m_failedSongs.insert(entryId);
    if (m_failedSongs.size() < 2)
        return;
    m_failNoticeShown = true;
    const bool haveCookies = QFileInfo::exists(QFileInfo(findMpv()).absoluteDir().filePath("cookies.txt"));
    if (!mpvconf::option("ghost-cookies-browser").isEmpty()) {
        toast(T("Songs aren't opening, even with your browser's cookies.\n"
                             "Check that you're signed in to YouTube in that browser."), 20000);
        return;
    }
    toastWithAction(haveCookies && cookiesSignedOut() ? T("Songs aren't opening, and your cookies.txt is signed out of YouTube.")
                    : haveCookies ? T("Songs aren't opening. Your cookies.txt has probably expired.")
                                  : T("Songs aren't opening. If your internet works, YouTube is probably checking for bots."),
                    T("What to do"), [this] { m_settings->showSignInGuide(); }, 20000);
}

void MainWindow::checkForUpdates(bool asked)
{
    m_updateAsked = m_updateAsked || asked;
    QSettings().setValue("updates/checkedAt", QDateTime::currentDateTime());
    m_updates->check();
}

void MainWindow::showUpdates()
{
    if (m_updates->parts().isEmpty()) {
        checkForUpdates(true);
        return;
    }
    // Up to date or not, the same window: it lists what is installed.
    UpdateDialog dialog(m_updates->parts(), this);
    dialog.onStopPlayer = [this] {
        if (m_mpv.connected()) {
            m_mpv.command({"quit"});
            m_mpv.flush();
        }
    };
    dialog.onQuitForUpdate = [this] { quitForReal(); };
    dialog.exec();
    // What was updated in place is current now; ask again for the button.
    if (!m_quitting)
        checkForUpdates(false);
}

// The app's icon as the exe carries it (ghostengine.rc), at the sizes a tray
// draws: Qt's window icon comes from there too, but not as a QIcon.
static QIcon exeIcon()
{
    QIcon icon;
    for (int size : {16, 20, 24, 32, 48}) {
        HICON h = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), L"IDI_ICON1", IMAGE_ICON, size, size, 0));
        if (h) {
            icon.addPixmap(QPixmap::fromImage(QImage::fromHICON(h)));
            DestroyIcon(h);
        }
    }
    return icon;
}

void MainWindow::buildTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    QApplication::setQuitOnLastWindowClosed(false);   // closeEvent quits instead
    m_tray = new QSystemTrayIcon(exeIcon(), this);
    m_tray->setToolTip("Ghost Engine");
    // Our own menu rather than setContextMenu's Windows one, so it looks like
    // the app: opened on a right click (Context), a left click shows or hides.
    m_trayMenu = new TrayMenu(this);
    m_trayMenu->onPrevious = [this] { stepEntry(-1); };
    m_trayMenu->onPlayPause = [this] { togglePause(); };
    m_trayMenu->onNext = [this] { stepEntry(1); };
    m_trayMenu->onOpen = [this] { bringToFront(); };
    m_trayMenu->onCheckUpdates = [this] { checkForUpdates(true); };
    m_trayMenu->onThanks = [this] { showThanks(); };
    m_trayMenu->onQuit = [this] { quitForReal(); };
    m_trayMenu->onKeepRunning = [](bool on) { QSettings().setValue("tray/keepRunning", on); };
    m_trayMenu->setKeepRunning(QSettings().value("tray/keepRunning", false).toBool());
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason why) {
        if (why == QSystemTrayIcon::Context) {
            updateTray();
            m_trayMenu->popupAt(QCursor::pos());
        } else if (why == QSystemTrayIcon::Trigger) {
            if (isVisible() && !isMinimized())
                hide();
            else
                bringToFront();
        }
    });
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, &MainWindow::openImported);
    updateTray();
    m_tray->show();
}

void MainWindow::notifyWindows(const QString &title, const QString &text)
{
    if (!MediaControls::notify(title, text, this, [this] { openImported(); }) && m_tray)
        m_tray->showMessage(title, text, exeIcon());
}

void MainWindow::openImported()
{
    bringToFront();
    if (m_importedPath.isEmpty())
        return;
    if (m_youtubeLayout)
        setYouTubeLayout(false, false);
    reopenAfter(m_importedPath);
    m_importedPath.clear();
}

void MainWindow::updateTray()
{
    if (!m_tray)
        return;
    const QString title = m_mpv.connected() ? m_mpv.property("media-title").toString() : QString();
    const QString artist = m_mpv.connected() ? m_mpv.property("metadata/by-key/uploader").toString() : QString();
    m_trayMenu->setNowPlaying(title, artist, !m_mpv.connected() || m_mpv.property("pause").toBool());
    m_tray->setToolTip(title.isEmpty() ? QStringLiteral("Ghost Engine")
                                       : QStringLiteral("Ghost Engine\n") + title.left(100));
}

void MainWindow::showThanks()
{
    // What Ghost Engine stands on, each with where it lives.
    ghost::Box box(this);
    box.setWindowTitle(T("Thanks to"));
    box.setTextFormat(Qt::RichText);
    box.setText(QStringLiteral("<b>Ghost Engine " GHOST_VERSION) + T(
        "</b> by TheTakanosu stands on the work of:<br><br>"
        "<a href='https://mpv.io'>mpv</a>, the player, in "
        "<a href='https://github.com/shinchiro/mpv-winbuild-cmake'>shinchiro's Windows builds</a><br>"
        "<a href='https://github.com/yt-dlp/yt-dlp'>yt-dlp</a>, which turns YouTube links into music<br>"
        "<a href='https://www.qt.io'>Qt</a>, which draws this app<br>"
        "<a href='https://lrclib.net'>LRCLIB</a>, for the lyrics<br>"
        "<a href='https://nodejs.org'>Node.js</a>, for YouTube's JavaScript checks<br>"
        "<a href='https://github.com/qwertyquerty/pypresence'>pypresence</a>, for the Discord card<br><br>"
        "And everyone who tried it early and said what was wrong."));
    box.setTextInteractionFlags(Qt::TextBrowserInteraction);
    box.exec();
}

void MainWindow::undoSongEdit()
{
    if (m_undoPath.isEmpty() || m_open < 0 || m_library.playlists()[m_open].path != m_undoPath)
        return;
    QFile file(m_undoPath);
    const QDateTime modified = QFileInfo(m_undoPath).lastModified();
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    file.write(m_undoBytes);
    file.setFileTime(modified, QFileDevice::FileModificationTime);
    file.close();
    m_undoPath.clear();
    m_undoBytes.clear();
    rescan();
}

void MainWindow::playOpen(int row, bool shuffle)
{
    // The row as shown; mpv plays the file, so it is told the entry, and the
    // order the rows are shown in when that is not the file's.
    if (m_open < 0) {
        playLog(QStringLiteral("playOpen row %1: no list open").arg(row));
        return;
    }
    const QVector<int> order = shownOrder();
    const int entry = row < 0 ? -1 : order.value(row, 0);   // -1: from the top
    const bool sorted = m_sortKey != SortKey::Custom;
    play(m_library.playlists()[m_open].path, shuffle, entry, sorted && !shuffle ? order : QVector<int>{});
}

// An mpv option value that may hold commas: "%<bytes>%<text>".
static QString mpvQuoted(const QString &text)
{
    return QLatin1Char('%') + QString::number(text.toUtf8().size()) + QLatin1Char('%') + text;
}

// Entry ids for playorder.lua.
static QString jsonIds(const QVariantList &ids)
{
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(ids)).toJson(QJsonDocument::Compact));
}

void MainWindow::applyPendingOrder()
{
    // Once mpv has expanded the .m3u, move its entries into the shown order.
    // Moving never restarts the song that is playing.
    if (m_pendingOrder.isEmpty() || !m_mpv.connected())
        return;
    // While mpv opens the .m3u itself, "path" is the list; once it is a song
    // the list has been expanded and the count is the new one, not the last.
    const QString list = QFileInfo(m_pendingPath).absoluteFilePath();
    if (QFileInfo(m_mpv.property("playlist-path").toString()).absoluteFilePath().compare(list, Qt::CaseInsensitive) != 0 ||
        QFileInfo(m_mpv.property("path").toString()).absoluteFilePath().compare(list, Qt::CaseInsensitive) == 0 ||
        m_mpv.property("playlist-count").toInt() != m_pendingOrder.size())
        return;
    const QVariantList entries = m_mpv.property("playlist").toList();
    if (entries.size() != m_pendingOrder.size() ||
        entries.value(m_mpv.property("playlist-pos").toInt()).toMap().value("filename") != m_mpv.property("path"))
        return;   // the last list's still: its own comes in a moment
    QVariantList order;
    for (int entry : std::as_const(m_pendingOrder))
        order << entries.value(entry).toMap().value("id");
    m_mpv.command({"script-message", "ghost-order", jsonIds(order), "keep"});
    m_pendingOrder.clear();
}

// -- shuffle, and songs not to play ----------------------------------------------

QVector<int> MainWindow::shuffleOrder(const QVector<PlaylistEntry> &entries, const QDateTime &at, quint32 seed)
{
    QVector<taste::Song> songs;
    songs.reserve(entries.size());
    for (const PlaylistEntry &e : entries)
        songs << taste::Song{idForTarget(e.target), e.title};
    return taste::shuffled(songs, m_stats.history(), at, seed);
}

void MainWindow::shufflePlaying()
{
    const QVariantList entries = m_mpv.property("playlist").toList();
    if (entries.size() < 2)
        return;
    QVariantList order, queued, restIds;
    QVector<PlaylistEntry> rest;
    for (const QVariant &v : entries) {
        const QVariantMap e = v.toMap();
        const QVariant id = e.value("id");
        if (e.value("current").toBool()) {
            order << id;
        } else if (m_queueIds.contains(id.toLongLong())) {
            queued << id;
        } else {
            const QString target = e.value("filename").toString();
            const QString title = e.value("title").toString();
            rest << PlaylistEntry{title.isEmpty() ? m_autoplayTitles.value(target) : title, target, {}};
            restIds << id;
        }
    }
    order += queued;
    for (int i : shuffleOrder(rest, QDateTime::currentDateTime(), QRandomGenerator::global()->generate()))
        order << restIds[i];
    m_mpv.command({"script-message", "ghost-order", jsonIds(order)});
}

void MainWindow::applyPendingShuffle()
{
    // As applyPendingOrder: once the .m3u has become its songs.
    if (!m_pendingShuffle || !m_mpv.connected())
        return;
    const QString list = QFileInfo(m_pendingPath).absoluteFilePath();
    const QString path = m_mpv.property("path").toString();
    if (path.isEmpty() ||
        QFileInfo(m_mpv.property("playlist-path").toString()).absoluteFilePath().compare(list, Qt::CaseInsensitive) != 0 ||
        QFileInfo(path).absoluteFilePath().compare(list, Qt::CaseInsensitive) == 0)
        return;
    // mpv sends its properties one by one: only when they tell of one list.
    const QVariantList entries = m_mpv.property("playlist").toList();
    const int pos = m_mpv.property("playlist-pos").toInt();
    if (entries.size() != m_mpv.property("playlist-count").toInt() || pos < 0 ||
        entries.value(pos).toMap().value("filename").toString() != path)
        return;
    m_pendingShuffle = false;
    shufflePlaying();
}

bool MainWindow::isNever(const QString &target, const QString &name)
{
    return taste::anyHidden() && taste::hidden(idForTarget(target), target, name);
}

void MainWindow::setNever(const QString &target, const QString &name, bool on)
{
    if (target.isEmpty() && name.isEmpty())
        return;
    const QString id = idForTarget(target);
    const QString shown = name.isEmpty() ? T("this song") : name;
    if (on) {
        taste::hide({id, target, shown});
        const QString path = m_mpv.property("path").toString();
        const bool playing = m_mpv.connected() && !path.isEmpty() && m_mpv.property("user-data/ghost/audio").toBool() &&
                             (path == target || (!id.isEmpty() && youtube::videoId(playingTarget()) == id));
        // Where it stood in what plays, for Undo to put it back there.
        const QString list = playingListPath();
        int place = -1;
        QString line, title;
        const QVariantList entries = m_mpv.property("playlist").toList();
        for (int i = 0; i < entries.size() && place < 0 && m_mpv.connected(); ++i) {
            const QVariantMap e = entries[i].toMap();
            line = e.value("filename").toString();
            title = entryName(e);
            if (playing ? e.value("current").toBool() : taste::songHidden(idForTarget(line), line, title))
                place = i;
        }
        toastWithAction(T("Won't play again: %1").arg(shown), T("Undo"),
                        [this, target, name, list, place, line, title, playing] {
            setNever(target, name, false);
            if (place < 0 || !m_mpv.connected() || playingListPath() != list)
                return;
            for (const QVariant &v : m_mpv.property("playlist").toList())
                if (v.toMap().value("filename").toString() == line)
                    return;   // still there
            const int at = qMin(place, m_mpv.property("playlist-count").toInt());
            QVariantList command{"loadfile", line, "insert-at", at};
            if (!title.isEmpty())
                command << QStringLiteral("force-media-title=") + mpvQuoted(title);
            m_putBack.insert(line, title.trimmed());
            m_mpv.command(command);
            if (playing)
                m_mpv.command({"playlist-play-index", at});
        });
        // Playing now: on to the next one; the only one of its list stops.
        if (playing) {
            if (m_mpv.property("playlist-count").toInt() > 1)
                m_mpv.command({"playlist-next"});
            else
                m_mpv.setProperty("pause", true);
        }
        dropNever();
    } else {
        taste::unhide(id, target, shown);
        toast(T("Plays again: %1").arg(shown));
    }
    markNeverRows();
}

QString MainWindow::addedTitle(const QString &target) const
{
    for (const QHash<QString, QString> *titles : {&m_queueTitles, &m_autoplayTitles, &m_suggestedTitles, &m_putBack})
        if (const QString title = titles->value(target); !title.isEmpty())
            return title;
    return {};
}

QString MainWindow::entryName(const QVariantMap &entry) const
{
    const QString title = entry.value("title").toString().trimmed();   // "#EXTINF:200, Artist": mpv keeps the space
    const QString target = entry.value("filename").toString();
    if (title.contains(QStringLiteral(" - ")))
        return title;
    const QString known = addedTitle(target);
    if (!known.isEmpty())
        return known;
    if (entry.value("current").toBool()) {
        const auto [artist, track] = playingSong();
        if (!artist.isEmpty() && !track.isEmpty())
            return artist + QStringLiteral(" - ") + track;
    }
    return title;
}

void MainWindow::setNeverArtist(const QString &artist, bool on)
{
    if (artist.isEmpty())
        return;
    if (!on) {
        taste::unhideArtist(artist);
        toast(T("Plays again: %1").arg(artist));
        markNeverRows();
        return;
    }
    taste::hideArtist(artist);
    // Their songs in what plays, and where they stood, for Undo.
    struct Gone { int at; QString line, title; };
    QVector<Gone> gone;
    const QString list = playingListPath();
    const QVariantList entries = m_mpv.property("playlist").toList();
    int current = -1, next = -1, first = -1;
    if (m_mpv.connected() && m_mpv.property("user-data/ghost/audio").toBool()) {
        for (int i = 0; i < entries.size(); ++i) {
            const QVariantMap e = entries[i].toMap();
            const QString line = e.value("filename").toString(), title = entryName(e);
            const bool theirs = isNever(line, title);
            if (e.value("current").toBool() && theirs)
                current = i;
            if (!theirs && first < 0)
                first = i;
            if (!theirs && current >= 0 && next < 0)
                next = i;
            if (theirs && !m_queueIds.contains(e.value("id").toLongLong()) && !m_queuePending.contains(line) &&
                !taste::songHidden(idForTarget(line), line, title))
                gone << Gone{i, line, title};
        }
        // Playing now: on to the next one that is not theirs; none, it stops.
        if (current >= 0) {
            if (next < 0 && m_mpv.property("loop-playlist").toString() != QLatin1String("no"))
                next = first;
            if (next >= 0)
                m_mpv.command({"playlist-play-index", next});
            else
                m_mpv.setProperty("pause", true);
        }
    }
    const bool wasPlaying = current >= 0 && next >= 0;
    toastWithAction(T("Won't play again: %1").arg(artist), T("Undo"),
                    [this, artist, list, gone, wasPlaying, current] {
        setNeverArtist(artist, false);
        if (gone.isEmpty() || !m_mpv.connected() || playingListPath() != list)
            return;
        QSet<QString> there;
        for (const QVariant &v : m_mpv.property("playlist").toList())
            there.insert(v.toMap().value("filename").toString());
        // From the top, so each finds the place it had.
        int count = m_mpv.property("playlist-count").toInt();
        for (const Gone &g : gone) {
            if (there.contains(g.line))
                continue;
            QVariantList command{"loadfile", g.line, "insert-at", qMin(g.at, count++)};
            if (!g.title.isEmpty())
                command << QStringLiteral("force-media-title=") + mpvQuoted(g.title);
            m_putBack.insert(g.line, g.title.trimmed());
            m_mpv.command(command);
        }
        if (wasPlaying)
            m_mpv.command({"playlist-play-index", qMin(current, count - 1)});
    });
    dropNever();
    markNeverRows();
}

void MainWindow::neverAction(QMenu *menu, const QString &target, const QString &name)
{
    // Hidden by its artist: the way back is the artist's.
    const QString by = taste::hiddenArtistOf(name);
    const bool never = taste::songHidden(idForTarget(target), target, name);
    if (never || by.isEmpty())
        menu->addAction(never ? T("Play this song again") : T("Don't play this song"), this,
                        [this, target, name, never] { setNever(target, name, !never); });
    if (!by.isEmpty())
        menu->addAction(T("Play %1 again").arg(QString(by).replace('&', QStringLiteral("&&"))), this,
                        [this, by] { setNeverArtist(by, false); });
    else if (const QString artist = taste::mainArtist(name); !artist.isEmpty())
        menu->addAction(T("Don't play this artist"), this, [this, artist] { setNeverArtist(artist, true); });
}

void MainWindow::saveQueue()
{
    // What plays and all that comes after it, in that order, as it is now:
    // the list plays on while its name is typed.
    const QVariantList playing = m_mpv.property("playlist").toList();
    const int pos = m_mpv.property("playlist-pos").toInt();
    QHash<QString, int> seconds;   // mpv's list has no lengths; the file it came from may
    if (const QString list = playingListPath(); !list.isEmpty())
        for (const PlaylistEntry &e : Playlist::peek(list).readEntries())
            seconds.insert(e.target, e.seconds);
    QVector<PlaylistEntry> entries;
    QSet<QString> has;
    for (int i = qMax(0, pos); i < playing.size(); ++i) {
        const QVariantMap e = playing[i].toMap();
        const QString target = e.value("filename").toString();
        if (target.isEmpty() || has.contains(target))
            continue;
        has << target;
        const QString name = entryName(e);
        entries << PlaylistEntry{name.isEmpty() ? target : name, target, {}, seconds.value(target)};
    }
    if (entries.isEmpty())
        return;
    bool ok = false;
    const QString name = ghost::getText(this, T("Save as playlist"),
                                        entries.size() == 1 ? T("Playlist name:")
                                                            : T("%1 songs, from the one playing on. Playlist name:").arg(entries.size()),
                                        QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    const QString path = m_library.createPlaylist(name);
    if (path.isEmpty() || !Playlist::append(path, entries)) {
        ghost::Box::warning(this, T("Save as playlist"), T("The playlist file couldn't be written."));
        return;
    }
    toast(T("Saved to your library: %1").arg(name));
    rescan();
}

void MainWindow::dropNever()
{
    // Out of mpv's list, never out of the file. The one playing stays (it
    // was asked for by hand), and so does one put in the queue.
    if (!taste::anyHidden() || m_pendingShuffle || !m_pendingOrder.isEmpty() || !m_mpv.connected() ||
        !m_mpv.property("user-data/ghost/audio").toBool())
        return;
    QVariantList gone;
    const QVariantList entries = m_mpv.property("playlist").toList();
    for (const QVariant &v : entries) {
        const QVariantMap e = v.toMap();
        const QString target = e.value("filename").toString();
        if (e.value("current").toBool() || m_queueIds.contains(e.value("id").toLongLong()) || m_queuePending.contains(target))
            continue;
        if (isNever(target, entryName(e)))
            gone << e.value("id");
    }
    if (!gone.isEmpty())
        m_mpv.command({"script-message", "ghost-drop", jsonIds(gone)});
}

void MainWindow::markNeverRows()
{
    for (int row = 0; row < m_songs->count(); ++row) {
        QListWidgetItem *item = m_songs->item(row);
        const QString artist = item->data(tiles::kArtistRole).toString();
        item->setData(tiles::kNeverRole, isNever(item->data(Qt::UserRole).toString(),
                                                 artist.isEmpty() ? item->text() : artist + QStringLiteral(" - ") + item->text()));
    }
}

// -- content -------------------------------------------------------------------

void MainWindow::rescan()
{
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    const QString openPath = m_open >= 0 ? m_library.playlists().value(m_open).path : QString();
    m_library.rescan();
    m_watcher.addPaths(m_library.watchPaths());
    m_open = -1;
    refill();
    // The list that was open is read again where it was; the page shown
    // stays: liking a song on the search page jumped to the list left open
    // behind it (2026-12-05).
    const int shownPage = m_pages ? m_pages->currentIndex() : -1;
    const auto &all = m_library.playlists();
    for (int i = 0; i < all.size(); ++i)
        if (all[i].path == openPath) {
            openPlaylist(i, true);
            if (shownPage >= 0 && m_pages->currentIndex() != shownPage)
                m_pages->setCurrentIndex(shownPage);
        }
    for (const Playlist &p : all)
        if (m_offline.isMarked(p.path))
            m_offline.topUp(p.path, targetsOf(p));
}

QStringList MainWindow::targetsOf(const Playlist &p) const
{
    QStringList targets;
    for (const PlaylistEntry &e : p.readEntries())
        targets << e.target;
    return targets;
}

void MainWindow::toggleDownload(int index)
{
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    const Playlist p = all[index];
    if (!p.audio && !m_offline.isMarked(p.path))
        return;   // songs only; a video list marked before 1.8.6 can still be let go
    if (!m_offline.isMarked(p.path)) {
        m_offline.download(p.path, targetsOf(p));
        toast(T("Downloading %1").arg(p.name));
        return;
    }
    if (ghost::Box::question(this, T("Remove download"),
            T("Remove the downloaded songs of \"%1\"? They play from YouTube again.").arg(p.name)) != QMessageBox::Yes)
        return;
    m_offline.remove(p.path, targetsOf(p), [this](const QString &file) {
        for (const Playlist &other : m_library.playlists())
            if (QFileInfo(other.path).fileName() == file)
                return targetsOf(other);
        return QStringList();
    });
}

void MainWindow::showDownloadState()
{
    // Off: grey. Downloading: violet, with how many are left. Done: violet.
    if (!m_downloadButton || m_open < 0)
        return;
    const QString path = m_library.playlists()[m_open].path;
    const bool marked = m_offline.isMarked(path);
    m_downloadButton->setVisible(m_library.playlists()[m_open].audio || marked);
    const int left = m_offline.pending(path);
    theme::style(m_downloadButton, marked ? QStringLiteral("color: @accentText;") : QString());
    m_downloadButton->setToolTip(!marked ? T("Download for offline listening")
                                 : left > 0 ? T("Downloading, %1 to go. Click to remove the download.").arg(left)
                                            : T("Downloaded. Click to remove the download."));
}

QString MainWindow::updateSignature() const
{
    // What is behind, by version: the same parts at the same versions are
    // the same update; any newer one is a new one.
    QStringList parts;
    if (m_updates)
        for (const updates::Part &p : m_updates->parts())
            if (p.newer)
                parts << p.key + QLatin1Char('=') + p.latest;
    parts.sort();
    return parts.join(QLatin1Char(';'));
}

bool MainWindow::isImported(const Playlist &p) const
{
    // Brought in, not made here: shared with this library, or a list of
    // searches (a Spotify import, a bot's export) rather than of videos
    // picked in the app.
    if (!p.shared.isEmpty())
        return true;
    for (const QString &target : p.preview)
        if (target.contains(QLatin1String("ytsearch")))
            return true;
    return false;
}

void MainWindow::refill()
{
    const auto &all = m_library.playlists();
    int songLists = 0, items = 0, fresh = 0, downloaded = 0, imported = 0;
    const QDateTime weekAgo = QDateTime::currentDateTime().addDays(-7);
    // The music side shows song lists only (Batin, 2026-12-23): a video list
    // made on the YouTube side came up here, with a Download beside it.
    for (const Playlist &p : all) {
        if (!p.audio)
            continue;
        ++songLists;
        downloaded += m_offline.isMarked(p.path) ? 1 : 0;
        imported += isImported(p) ? 1 : 0;
        items += p.count;
        fresh += p.modified > weekAgo ? 1 : 0;
    }
    m_chips->button(AllLists)->setProperty("count", songLists);
    m_chips->button(Songs)->setProperty("count", songLists);
    m_chips->button(Downloaded)->setProperty("count", downloaded);
    m_chips->button(Imported)->setProperty("count", imported);
    fitLibraryHead();

    // library panel
    const QString needle = m_librarySearch ? m_librarySearch->text().trimmed() : QString();
    m_libraryList->clear();
    auto shown = [&](const Playlist &p) {
        return p.audio && !((m_filter == Downloaded && !m_offline.isMarked(p.path)) ||
                 (m_filter == Imported && !isImported(p))) &&
               (needle.isEmpty() || p.name.contains(needle, Qt::CaseInsensitive));
    };
    const QStringList pinned = QSettings().value("library/pinned").toStringList();
    QHash<QString, int> byKey;
    for (int i = 0; i < all.size(); ++i)
        byKey.insert(QFileInfo(all[i].path).fileName(), i);
    auto addList = [&](int i, bool inFolder) {
        const Playlist &p = all[i];
        const QString key = QFileInfo(p.path).fileName();
        auto *row = new QListWidgetItem(p.name);
        row->setData(tiles::kIndexRole, i);
        row->setData(tiles::kKeyRole, key);
        row->setData(tiles::kPinnedRole, needle.isEmpty() && pinned.contains(key));
        row->setData(tiles::kSubtitleRole, m_rowDelegate->dense() ? T("Playlist") : subtitleFor(p));
        row->setData(tiles::kInFolderRole, inFolder);
        row->setFlags(row->flags() & ~Qt::ItemIsDropEnabled);
        row->setToolTip(p.name);
        m_libraryList->addItem(row);
        if (i == m_open)
            m_libraryList->setCurrentItem(row);
    };
    // A search looks through every list, in a folder or not, so nothing it
    // finds hides; the order is then the newest first, and nothing drags.
    m_libraryList->setDragDropMode(needle.isEmpty() ? QAbstractItemView::InternalMove : QAbstractItemView::NoDragDrop);
    if (!needle.isEmpty()) {
        // Lists by name first, then lists holding a song (title or artist)
        // that matches, each saying which song.
        QVector<int> bySong;
        QHash<int, QStringList> songsIn;
        for (int i = 0; i < all.size(); ++i) {
            const Playlist &p = all[i];
            if (shown(p)) {
                addList(i, false);
                continue;
            }
            if (!p.audio || (m_filter == Downloaded && !m_offline.isMarked(p.path)) ||
                (m_filter == Imported && !isImported(p)))
                continue;
            auto cached = m_titleCache.constFind(p.path);
            if (cached == m_titleCache.constEnd() || cached->first != p.modified) {
                QStringList titles;
                for (const PlaylistEntry &entry : p.readEntries())
                    titles << entry.title;
                cached = m_titleCache.insert(p.path, {p.modified, titles});
            }
            QStringList found;
            for (const QString &title : cached->second)
                if (title.contains(needle, Qt::CaseInsensitive))
                    found << title;
            if (!found.isEmpty()) {
                bySong << i;
                songsIn.insert(i, found);
            }
        }
        for (int i : bySong) {
            addList(i, false);
            QListWidgetItem *row = m_libraryList->item(m_libraryList->count() - 1);
            const QStringList &found = songsIn[i];
            const QString first = splitTitle(found.first()).first;
            row->setData(tiles::kSubtitleRole, found.size() == 1
                ? T("Song: %1").arg(first)
                : T("%1 songs · %2").arg(found.size()).arg(first));
            row->setData(tiles::kMatchRole, needle);
            row->setToolTip(found.mid(0, 8).join('\n') + (found.size() > 8 ? QStringLiteral("\n...") : QString()));
        }
        m_libraryEmpty->setText(T("No playlists or songs match \"%1\".").arg(needle));
    } else {
        // Folders, then lists newest first, until the user places them.
        QStringList top;
        for (const QString &folder : m_library.subfolders())
            top << QStringLiteral("folder:") + folder;
        for (int i = 0; i < all.size(); ++i)
            if (all[i].folder.isEmpty() && shown(all[i]))
                top << QFileInfo(all[i].path).fileName();
        for (const QString &key : arranged(top, QString())) {
            if (!key.startsWith(QStringLiteral("folder:"))) {
                addList(byKey.value(key), false);
                continue;
            }
            const QString folder = key.mid(7);
            QStringList inside;
            bool songs = false, videos = false;
            for (int i = 0; i < all.size(); ++i) {
                if (all[i].folder != folder)
                    continue;
                (all[i].audio ? songs : videos) = true;
                if (shown(all[i]))
                    inside << QFileInfo(all[i].path).fileName();
            }
            if (videos && !songs)
                continue;   // a folder of video lists only: the YouTube side's
            const bool open = m_openFolders.contains(folder);
            auto *row = new QListWidgetItem(folder);
            row->setData(tiles::kIndexRole, -1);
            row->setData(tiles::kKeyRole, key);
            row->setData(tiles::kPinnedRole, pinned.contains(key));
            row->setData(tiles::kFolderRole, folder);
            row->setData(tiles::kOpenRole, open);
            row->setData(tiles::kSubtitleRole, T("Folder · %1 %2").arg(inside.size())
                                                   .arg(T(inside.size() == 1 ? "playlist" : "playlists")));
            row->setFlags(row->flags() | Qt::ItemIsDropEnabled);   // a list dropped on it goes in
            row->setToolTip(folder);
            m_libraryList->addItem(row);
            if (open)
                for (const QString &k : arranged(inside, folder))
                    addList(byKey.value(k), true);
        }
    }
    m_libraryEmpty->setVisible(!needle.isEmpty() && m_libraryList->count() == 0);

    // Home
    m_greeting->setText(greetingFor(QTime::currentTime()));
    m_statLists->setText(QString::number(songLists));
    m_statSongs->setText(QString::number(items));
    m_statHours->setText(QString::number((items * kMinutesPerSong + 30) / 60));
    m_statNew->setText(QString::number(fresh));
    m_welcome->setVisible(!songLists);
    // An empty library: the welcome alone, not four zeros and an empty
    // shelf under it.
    m_statsRow->setVisible(songLists > 0);
    m_recentAddedTitle->setVisible(songLists > 0);
    m_recentAdded->setVisible(songLists > 0);

    QVector<int> newest;
    for (int i = 0; i < all.size() && newest.size() < kShelfCount; ++i)
        if (all[i].audio)
            newest << i;   // the library is already newest first
    fillShelf(m_recentAdded, newest);

    QVector<int> played;
    for (const QString &path : QSettings().value("recent/played").toStringList()) {
        for (int i = 0; i < all.size(); ++i)
            if (all[i].audio && all[i].path.compare(path, Qt::CaseInsensitive) == 0) { played << i; break; }
        if (played.size() >= kShelfCount)
            break;
    }
    fillShelf(m_recentPlayed, played);
    m_recentPlayedTitle->setVisible(!played.isEmpty());
    m_recentPlayed->setVisible(!played.isEmpty());
}

void MainWindow::fillShelf(QListWidget *shelf, const QVector<int> &indices)
{
    const auto &all = m_library.playlists();
    shelf->clear();
    for (int i : indices) {
        auto *tile = new QListWidgetItem(all[i].name);
        tile->setData(tiles::kIndexRole, i);
        tile->setData(tiles::kSubtitleRole, subtitleFor(all[i]));
        shelf->addItem(tile);
    }
}

// -- covers --------------------------------------------------------------------

QString MainWindow::idForTarget(const QString &target)
{
    // An entry's own video, or the one songmatch.lua matched for its search,
    // or - for songs nobody has played yet - a lookup made for the picture.
    QString id = youtube::videoId(target);
    if (!id.isEmpty())
        return id;
    const QString query = youtube::searchQuery(target);
    id = m_matches.idFor(query);
    return id.isEmpty() ? m_resolver.idFor(query) : id;
}

QString MainWindow::customCoverPath(const QString &playlistPath)
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
           QStringLiteral("/playlist-covers/") + QFileInfo(playlistPath).completeBaseName() + QStringLiteral(".jpg");
}

QVector<QPixmap> MainWindow::coversFor(int index)
{
    const auto &all = m_library.playlists();
    QVector<QPixmap> covers;
    if (index < 0 || index >= all.size())
        return covers;
    // Painted for every row on every repaint, so the disk is asked once.
    const QString custom = customCoverPath(all[index].path);
    auto cached = m_customCovers.constFind(custom);
    if (cached == m_customCovers.constEnd())
        cached = m_customCovers.insert(custom, QFileInfo::exists(custom) ? QPixmap(custom) : QPixmap());
    if (!cached->isNull())
        return {*cached};
    // Liked songs has a cover of its own, not its first song's, until one is
    // chosen for it (Batın, 2026-11-11).
    // Painted for every row on every repaint: the path is read once, and
    // compared as text (QFileInfo's == asks the disk).
    if (!m_likedKnown) {
        m_likedFile = QDir::cleanPath(QSettings().value("liked/path").toString());
        m_likedKnown = true;
    }
    if (!m_likedFile.isEmpty() && m_likedFile.compare(QDir::cleanPath(all[index].path), Qt::CaseInsensitive) == 0) {
        const QColor accent = theme::accent();
        if (m_likedCover.isNull() || m_likedAccent != accent) {
            m_likedCover = tiles::likedCover(640, accent);
            m_likedAccent = accent;
        }
        return {m_likedCover};
    }
    // A saved radio: the ghost on its first song's colour, as on the radio
    // page. Lists saved before the mark are known by their name.
    static const QRegularExpression radioName(QStringLiteral(R"(^Ghost Engine Radio #\d+$)"));
    if (all[index].radio || radioName.match(all[index].name).hasMatch()) {
        const QStringList first = coverIds(all[index], 1);
        const QColor found = first.isEmpty() ? QColor()
                                             : tiles::coverColor(m_covers.get(first.first(), ThumbnailCache::Size::Card));
        const QColor base = found.isValid() ? found : theme::accent();
        RadioCover &drawn = m_radioCovers[all[index].path];
        if (drawn.picture.isNull() || drawn.colour != base) {
            drawn.picture = tiles::radioCover(640, base);
            drawn.colour = base;
        }
        return {drawn.picture};
    }
    for (const QString &id : coverIds(all[index], 4))
        covers << m_covers.get(id, ThumbnailCache::Size::Card);
    return covers;
}

QStringList MainWindow::coverIds(const Playlist &p, int wanted)
{
    QStringList ids;
    for (const QString &target : p.preview) {
        const QString id = idForTarget(target);
        if (!id.isEmpty() && !ids.contains(id))
            ids << id;
        if (ids.size() >= wanted)
            break;
    }
    return ids;
}

// -- actions -------------------------------------------------------------------

QString MainWindow::playingListPath() const
{
    const QString mpvSays = m_mpv.property("playlist-path").toString();
    if (mpvSays.isEmpty())
        // Queued, Autoplay's, or a lone video's suggestions (added to its
        // file and to mpv's list by hand, so mpv names no list for them):
        // the list they came after. Without it the video page stayed on the
        // first video while the next played (seen, 2026-11-20).
        return m_mpv.connected() && (playingAdded() || m_putBack.contains(m_mpv.property("path").toString()) ||
                                      m_suggestedTitles.contains(m_mpv.property("path").toString()))
                   ? m_lastListPath : QString();
    const QFileInfo info(mpvSays);
    QString path = info.absoluteFilePath();
    if (!info.exists())
        for (const Playlist &p : m_library.playlists())
            if (QFileInfo(p.path).fileName().compare(info.fileName(), Qt::CaseInsensitive) == 0) {
                path = QFileInfo(p.path).absoluteFilePath();
                break;
            }
    m_lastListPath = path;
    return path;
}

void MainWindow::explainSmartAppControl()
{
    ghost::Box box(this);
    box.setWindowTitle(T("Smart App Control is on"));
    box.setText(T("Windows' Smart App Control is on. It only lets signed programs run, and mpv and yt-dlp, "
        "the parts of Ghost Engine that play songs and videos, are not signed. While it is on, "
        "songs and videos won't play.\n\n"
        "Windows has no way to allow just these files. The only way around it is to turn Smart App "
        "Control off (Windows Security > App & browser control). On many Windows versions it can't be "
        "turned back on without resetting Windows, so that is your call."));
    QPushButton *open = box.addButton(T("Open Windows Security"), QMessageBox::ActionRole);
    box.setDefaultButton(box.addButton(QMessageBox::Ok));
    box.exec();
    if (box.clickedButton() == open)
        QDesktopServices::openUrl(QUrl(QStringLiteral("windowsdefender://appbrowser")));
}

QString MainWindow::findMpv() const
{
    // The installer puts the app in the mpv folder; C:\mpv is its default.
    for (const QString &dir : {QCoreApplication::applicationDirPath(), QStringLiteral("C:/mpv")}) {
        const QString exe = QDir(dir).filePath("mpv.exe");
        if (QFileInfo::exists(exe))
            return exe;
    }
    return {};
}

void MainWindow::play(const QString &path, bool shuffle, int startAt, const QVector<int> &order)
{
    rememberPlayed(path);
    // Shuffle is a way of listening, not one list's (Batin, 2026-12-23, as
    // Spotify's): on, the next lists play shuffled too, from the song picked.
    // A radio keeps its own order, and videos have theirs.
    const bool songs = listIsAudio(path);
    const bool found = QDir::cleanPath(QFileInfo(path).absolutePath()).compare(foundFolder(), Qt::CaseInsensitive) == 0;
    if (shuffle && songs)
        QSettings().setValue("music/shuffle", true);
    const bool keepShuffled = songs && !found && NowPlayingBar::shuffleMode();
    m_nowPlaying->expectList(shuffle || keepShuffled);
    m_miniClosed = false;
    m_pictureAway = false;
    m_pendingPath = path;
    m_pendingOrder = keepShuffled ? QVector<int>() : order;
    m_pendingShuffle = shuffle || keepShuffled;
    if (shuffle) {
        // The order's own first song starts it: mpv opened the file's first
        // and shuffled the rest, so a list always began with the same one.
        const QVector<PlaylistEntry> entries = Playlist::peek(path).readEntries();
        for (int i : shuffleOrder(entries, QDateTime::currentDateTime(), QRandomGenerator::global()->generate()))
            if (!isNever(entries[i].target, entries[i].title)) {
                startAt = i;
                break;
            }
    }
    if (startAt < 0) {
        const QVector<PlaylistEntry> entries = songs && taste::anyHidden() ? Playlist::peek(path).readEntries() : QVector<PlaylistEntry>();
        startAt = order.value(0, 0);
        for (int place = 0; place < entries.size(); ++place) {
            const int i = order.value(place, place);
            if (i < entries.size() && !isNever(entries[i].target, entries[i].title)) {
                startAt = i;
                break;
            }
        }
    }
    // A video goes on from its red line from a playlist too: it began at
    // 0:00 there, and ten seconds later that was what was kept (Batin,
    // 2026-12-22, Kiraz Mevsimi).
    if (m_startSeconds <= 0 && !listIsAudio(path))
        m_startSeconds = keptSecond(youtube::videoId(Playlist::peek(path).readEntries().value(startAt).target));
    // A list that never loads should not reorder a later one.
    const int serial = ++m_pendingSerial;
    if (!order.isEmpty())
        QTimer::singleShot(15000, this, [this, serial] { if (m_pendingSerial == serial) m_pendingOrder.clear(); });
    // An mpv already open takes the list over IPC, so a second window does
    // not start on top of the first.
    playLog(QStringLiteral("play %1 at %2, connected %3, launching %4 ms, pid %5")
                .arg(QFileInfo(path).fileName()).arg(startAt).arg(m_mpv.connected())
                .arg(m_launching.isValid() ? m_launching.elapsed() : -1).arg(m_launchPid));
    // A Play while the mpv just started is still opening waits for it; but
    // not for one that ended before it answered: that one never will, and
    // every Play for the next 15 seconds did nothing.
    if (!m_mpv.connected() && m_launching.isValid() && m_launching.elapsed() < 15000) {
        if (m_launchPid > 0 && processAlive(m_launchPid)) {
            m_queuedPlay = QueuedPlay{path, shuffle, startAt, order, m_startSeconds};   // the latest click wins
            m_startSeconds = 0;   // its own, not a later Play's
            playLog(QStringLiteral("  queued until mpv answers"));
            return;
        }
        playLog(QStringLiteral("  the mpv started last is gone; starting another"));
        m_launching.invalidate();
    }
    const bool audio = listIsAudio(path);
    m_playedAudio = audio;
    const int embed = embedFor(audio);
    if (m_mpv.connected()) {
        // An mpv drawing in the wrong place (in the app for a song list that
        // wants its own window, or outside for a video) is started again.
        if (embed != -1 && bool(embed) != m_mpvEmbedded) {
            restartPlayer(QueuedPlay{path, shuffle, startAt, order}, m_startSeconds);
            return;
        }
        // A list chosen now starts at 0, whatever a reload left set; a tab
        // (or a resume) at its second, for that entry only.
        m_resetStart = false;
        m_startLost.invalidate();
        m_startSecond = m_startSeconds;
        if (m_startSeconds > 1) {
            m_resumePath = QStringLiteral("*");   // the entry that loads next
            m_resumeClock.start();
            m_mpv.setProperty("start", QString::number(m_startSeconds, 'f', 1));
            armStartReset(startAt, true);
        } else {
            m_mpv.setProperty("start", "none");
        }
        m_startSeconds = 0;
        const bool paused = m_loadPaused;
        m_loadPaused = false;
        if (paused)
            m_mpv.setProperty("pause", true);   // before it loads: it never starts
        m_mpv.command({"loadfile", path, "replace", -1, QStringLiteral("playlist-start=%1").arg(startAt)});
        if (!paused)
            m_mpv.setProperty("pause", false);
        if (!audio && m_mpvEmbedded)
            showVideoPage();
        return;
    }
    const QString mpv = findMpv();
    if (mpv.isEmpty()) {
        ghost::Box::warning(this, "Ghost Engine",
                             T("mpv.exe wasn't found. Install Ghost Engine with install.bat first."));
        return;
    }
    QStringList args{QStringLiteral("--input-ipc-server=%1").arg(MpvClient::kPipe),
                     QStringLiteral("--script-opts-append=ghost-app-card=yes"),   // before the app is connected
                     QStringLiteral("--script-opts-append=ghost-lang=") + (lang::turkish() ? "tr" : "en"),   // what the scripts show
                     // No sound device: play on in silence, in real time; it
                     // ended every song at once and the list raced (2026-11-11).
                     QStringLiteral("--audio-fallback-to-null=yes"),
                     // Windows' media box is the app's (MediaControls): mpv's
                     // own was a second one, named "Unknown app".
                     QStringLiteral("--media-controls=no"),
                     // A video YouTube gives only as HLS (a playlist of
                     // segments): a segment whose connection broke was not
                     // asked for again and the picture froze there (Batin,
                     // 2026-12-11, "Failed to open segment 167"). Five tries.
                     QStringLiteral("--demuxer-lavf-o-append=seg_max_retry=5")};
    if (!QSettings().value("player/window", false).toBool())
        args << QStringLiteral("--script-opts-append=ghost-window=no");
    // The sound output picked in Settings, when it is plugged in.
    if (const QString device = audiodevices::chosen(); !device.isEmpty())
        args << QStringLiteral("--audio-device=%1").arg(device);
    // Given at the start, not set once connected: that was heard as a jump.
    if (const double level = startvolume::forNext(audio); level >= 0)
        args << QStringLiteral("--volume=%1").arg(level);
    // mpv's own keys and wheel end where the bars do.
    if (!volumescale::louder())
        args << QStringLiteral("--volume-max=100");
    if (m_loadPaused)
        args << "--pause";
    if (m_videoPage->listenOnly())
        args << QStringLiteral("--script-opts-append=ghost-listen=yes");
    m_loadPaused = false;
    if (startAt > 0)
        args << QStringLiteral("--playlist-start=%1").arg(startAt);
    m_startSecond = m_startSeconds;
    if (m_startSeconds > 1) {
        args << QStringLiteral("--start=%1").arg(m_startSeconds, 0, 'f', 1);
        m_resumeClock.start();
        // --start is mpv's for every file it opens, not this one's: left
        // set, each later song began at that second, past the end of a short
        // one, and failed (Batin, 2026-11-12: nothing would play, every
        // song "could not be opened", mpv stuck at start=266.2).
        armStartReset(startAt, true);
    }
    m_startSeconds = 0;
    // Inside the app whenever videos may show there, so a video list later
    // does not need mpv started again. Keys go to the app (it passes them
    // on), mouse and mpv's own controls stay mpv's.
    m_launchEmbedded = embed == 1 || (embed == -1 && embedFor(false) == 1);
    if (m_launchEmbedded)
        args << QStringLiteral("--wid=%1").arg(qulonglong(m_videoPage->surface()->winId()))
             << "--input-vo-keyboard=no"
             // Drawn the classic way (blit) rather than handed to Windows'
             // compositor as a layer of its own (flip): as a layer, the cut
             // the app makes at the page's top edge reached it a frame late
             // and a strip of the video showed above the page while scrolling.
             << "--d3d11-flip=no"
             // Nothing loaded: black, not mpv's logo and "Drop files or URLs".
             << "--script-opts-append=osc-idlescreen=no";
    args << "--" << path;
    // From mpv's own folder, the way a double-click on the .m3u starts it, so
    // its scripts and the presence agent behave the same.
    qint64 pid = 0;
    if (QProcess::startDetached(mpv, args, QFileInfo(mpv).absolutePath(), &pid)) {
        playLog(QStringLiteral("  started mpv %1%2").arg(pid).arg(m_launchEmbedded ? " (in the app)" : ""));
        m_launchedPids << pid;
        m_launchPid = pid;
        if (m_launchEmbedded)
            tieToApp(pid);
        m_launching.start();
        m_mpv.hurry();
        if (!audio && m_launchEmbedded)
            showVideoPage();
        // Ended before it answered (it happens on a first start now and
        // then): a Play waiting for it is played by a new one, once.
        auto *watch = new QTimer(this);
        watch->setInterval(500);
        connect(watch, &QTimer::timeout, this, [this, watch, pid, tries = 0]() mutable {
            if (m_mpv.connected() || m_launchPid != pid || ++tries > 30) {
                watch->deleteLater();
                return;
            }
            if (processAlive(pid))
                return;
            watch->deleteLater();
            playLog(QStringLiteral("  mpv %1 ended before it answered").arg(pid));
            m_launching.invalidate();
            m_launchPid = 0;
            if (m_queuedPlay) {
                const QueuedPlay q = *m_queuedPlay;
                m_queuedPlay.reset();
                m_startSeconds = q.seconds;
                play(q.path, q.shuffle, q.startAt, q.order);
            }
        });
        watch->start();
    } else {
        const DWORD error = GetLastError();
        playLog(QStringLiteral("  mpv could not be started: %1 (error %2)").arg(mpv).arg(error));
        // ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION (4551): an Application
        // Control policy, Smart App Control on a home PC, refused it.
        if (error == 4551 || smartAppControlOn())
            toastWithAction(T("Windows' Smart App Control blocked mpv, so nothing can play."), T("Why?"),
                            [this] { explainSmartAppControl(); }, 8000);
        else
            toast(T("mpv couldn't be started. Try again, or reinstall Ghost Engine."));
    }
}

bool MainWindow::listIsAudio(const QString &path) const
{
    for (const Playlist &p : m_library.playlists())
        if (p.path.compare(path, Qt::CaseInsensitive) == 0)
            return p.audio;
    return Playlist::peek(path).audio;
}

int MainWindow::embedFor(bool audio) const
{
    const bool videosInside = QSettings().value("player/embedVideo", true).toBool() && !m_videoPoppedOut;
    if (!audio)
        return videosInside ? 1 : 0;
    // A song list draws nothing unless it was asked to have a window; that
    // window must then be mpv's own, not one hidden in the app.
    return QSettings().value("player/window", false).toBool() ? 0 : -1;
}

void MainWindow::armStartReset(int entry, bool newList)
{
    // mpv's `start` is one for all files: set to reload an entry at a
    // second, it is put back to none once that entry plays or another comes.
    m_resetStart = true;
    m_resetStartPos = entry;
    m_resetStartThere = !newList;
    if (newList)
        m_startLost.invalidate();
    else
        m_startSecond = 0;
    m_resetStartReloaded = !m_mpv.connected() || !m_mpv.property("time-pos").isValid();
}

void MainWindow::playVideoEntry(int index)
{
    // Another entry of the list playing, from its own red line.
    const QVariantMap entry = m_mpv.property("playlist").toList().value(index).toMap();
    const double at = m_mpv.property("user-data/ghost/audio").toBool()
                          ? 0 : keptSecond(youtube::videoId(entry.value("filename").toString()));
    m_resetStart = false;
    m_startLost.invalidate();
    m_mpv.setProperty("start", at > 1 ? QString::number(at, 'f', 1) : QStringLiteral("none"));
    m_startSecond = at;
    if (at > 1) {
        m_resumeClock.start();
        armStartReset(index, true);
    }
    m_mpv.command({"playlist-play-index", index});
}

void MainWindow::stepEntry(int by)
{
    if (by > 0 && m_mpv.property("user-data/ghost/audio").toBool())
        tipSkipped();
    // Spotify's Previous: a song past its third second starts again, and
    // only from there does it go to the one before.
    if (by < 0 && m_mpv.property("user-data/ghost/audio").toBool() && m_mpv.property("time-pos").toDouble() > 3) {
        m_mpv.seekTo(0);
        return;
    }
    const int to = m_mpv.property("playlist-pos").toInt() + by;
    if (!m_mpv.property("user-data/ghost/audio").toBool() && to >= 0 && to < m_mpv.property("playlist-count").toInt())
        playVideoEntry(to);
    else
        m_mpv.command({by > 0 ? "playlist-next" : "playlist-prev"});
}

void MainWindow::restartPlayer(const QueuedPlay &q, double seconds)
{
    if (q.path.isEmpty())
        return;
    m_startSeconds = seconds;
    if (!m_mpv.connected()) {
        play(q.path, q.shuffle, q.startAt, q.order);
        return;
    }
    m_restartPlay = q;   // started once the old mpv has gone
    m_mpv.command({"quit"});
}

void MainWindow::showVideoPage()
{
    updateVideoPage();
    m_videoPage->setPaused(m_mpv.property("pause").toBool());
    m_videoPage->setTracks(m_mpv.property("track-list").toList());
    m_videoPage->setSpeed(m_mpv.property("speed").isValid() ? m_mpv.property("speed").toDouble() : 1.0);
    static const QRegularExpression cap(QStringLiteral(R"(height<=(\d+))"));
    m_videoPage->setQualityCap(cap.match(m_mpv.property("ytdl-format").toString()).captured(1).toInt());
    m_videoPage->setListPlace(m_mpv.property("playlist-pos").toInt(), m_mpv.property("playlist-count").toInt());
    m_videoPage->setChapters(m_mpv.property("chapter-list").toList());
    m_videoPage->setVolume(m_mpv.shownVolume());
    m_videoPage->setCinema(QSettings().value("video/cinema", false).toBool());
    m_miniClosed = false;
    m_pictureAway = false;
    m_miniAsked = false;
    // A key here is a shortcut (I, F, Space), not a letter for the search
    // box the video was found with, which kept the focus.
    if (QWidget *focus = QApplication::focusWidget();
        focus && (qobject_cast<QLineEdit *>(focus) || qobject_cast<QTextEdit *>(focus)) && focus->window() == this)
        focus->clearFocus();
    if (m_pages->currentWidget() != m_videoPage) {
        m_beforeVideo = m_pages->currentWidget();
        m_videoPage->ignorePictureClicks();
    }
    m_pages->setCurrentWidget(m_videoPage);
    m_nowPlaying->setLyricsOpen(false);
    schedulePlace();
}

void MainWindow::setVideoGrid(bool grid)
{
    // Videos as cards, YouTube's way; songs as rows, Spotify's.
    if (grid != m_videoGrid) {
        m_videoGrid = grid;
        m_songs->setViewMode(grid ? QListView::IconMode : QListView::ListMode);
        m_songs->setItemDelegate(grid ? static_cast<QAbstractItemDelegate *>(m_cardDelegate) : m_rowDelegateSongs);
        m_songs->setMovement(QListView::Static);
        m_songs->setFlow(grid ? QListView::LeftToRight : QListView::TopToBottom);
        m_songs->setWrapping(grid);
        // Laid out again by fitVideoGrid on every resize, at once: the view's
        // own Adjust waits 100 ms, and while a panel's edge was dragged the
        // cards stood in the old flow (two columns where three now fit),
        // jumping back and forth (filmed).
        m_songs->setResizeMode(QListView::Fixed);
        if (!grid)
            m_songs->setGridSize(QSize());
        m_columnsBar->setVisible(!grid);
        m_videoSort->setVisible(grid);
    }
    fitVideoGrid();
    // Again once the page is laid out: opened from another page, the list's
    // width was still the old one and the cards stood at half the width.
    QTimer::singleShot(0, this, &MainWindow::fitVideoGrid);
}

void MainWindow::fitVideoGrid()
{
    // As many columns as fit at 360 px or more, sharing the width: the same
    // cards as the YouTube pages (2026-11-08).
    if (!m_videoGrid)
        return;
    // 8 px to spare: with 4 the view wrapped the last column whenever the
    // cards came to within 4 px of its edge (measured: 3 x 321 in 967 went
    // to two columns), and dragging an edge flicked between the two.
    // The scroll bar's room is always kept, whether it shows or not. Five
    // videos fitted without it at one card size and needed it at another:
    // the bar came, the cards shrank, it went, they grew... each step inside
    // the last, until the stack ran out and the app closed (Batin,
    // 2026-12-22, the crash dump). Caught half way, a column stayed empty.
    if (m_fittingGrid)
        return;
    const QScrollBar *bar = m_songs->verticalScrollBar();
    const int width = m_songs->viewport()->width() - 8 -
        (bar->isVisible() ? 0 : m_songs->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, bar));
    if (width <= 0)
        return;
    m_fittingGrid = true;
    const int columns = qMax(1, width / int(tiles::videoCardWidth() * theme::zoom()));
    m_cardDelegate->setCardWidth(width / columns);
    if (m_songs->gridSize() != m_cardDelegate->cardSize())
        m_songs->setGridSize(m_cardDelegate->cardSize());
    m_songs->doItemsLayout();
    m_fittingGrid = false;
}

bool MainWindow::videoShowing() const
{
    // Until ghost.lua has said which it is, what was asked for: a song just
    // started read as a video and the small player blinked, black (Batin,
    // 2026-12-25).
    const QVariant said = m_mpv.property("user-data/ghost/audio");
    const bool audio = said.isNull() ? m_playedAudio : said.toBool();
    return m_mpvEmbedded && m_mpv.connected() && !m_videoPoppedOut && (!audio || songVideo());
}

void MainWindow::placeWithPage()
{
    // While the page scrolls: the page is drawn first, then the picture is
    // put where it now is, one right after the other so both reach the
    // screen in the same frame. Placed before the page was drawn, or after
    // the next turn of the loop, one of the two was a frame behind, and the
    // picture jumped and settled.
    if (m_placeWithPage)
        return;
    m_placeWithPage = true;
    QMetaObject::invokeMethod(this, [this] {
        m_placeWithPage = false;
        QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
        placeSurface();
    }, Qt::QueuedConnection);
}

void MainWindow::startSurfaceDrag()
{
    if (!videoShowing())
        return;
    if (!m_surfaceDrag) {
        m_surfaceDrag = true;
        // The frame on screen right now, held still while the edge moves (as
        // if paused for a moment); the thumbnail when the picture is partly
        // scrolled away and no whole frame is there to take.
        // Taken when the edge was pressed if it was: by the first move the
        // page had already been drawn moved over part of the picture, and a
        // fast drag held a frame with the picture twice in it.
        QPixmap still = std::exchange(m_pressedStill, QPixmap());
        if (still.isNull())
            still = grabStill();
        if (still.isNull()) {
            QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
            if (id.isEmpty())
                id = idForTarget(m_mpv.property("path").toString());
            still = m_covers.get(id, ThumbnailCache::Size::Hero);
            if (still.isNull())
                still = m_covers.get(id, ThumbnailCache::Size::Card);
        }
        if (still.isNull())
            still = blackStill();
        m_videoPage->setStill(still);
        if (panelVideo())
            m_panel->setCover(still);
    }
    m_surfaceDragEnd.start();
}

QPixmap MainWindow::blackStill()
{
    // Nothing at all let the page's background through where the video is.
    QPixmap black(16, 9);
    black.fill(Qt::black);
    return black;
}

// What stands for a video until its first frame: its thumbnail, the small one
// it had on its card while the large one comes, black while neither is here.
QPixmap MainWindow::waitingCover()
{
    const QString id = youtube::videoId(m_frameWaitPath);
    QPixmap cover = id.isEmpty() ? QPixmap() : m_covers.get(id, ThumbnailCache::Size::Hero);
    if (cover.isNull() && !id.isEmpty())
        cover = m_covers.get(id, ThumbnailCache::Size::Card);
    return cover.isNull() ? blackStill() : cover;
}

QPixmap MainWindow::grabStill() const
{
    // Asked of mpv's window, not taken off the screen: whatever lay over that
    // place, or stood there once the window had moved, was held instead.
    NativeSurface *surface = m_videoPage->surface();
    if (!surface || !m_frameWaitPath.isEmpty() || !IsWindowVisible(reinterpret_cast<HWND>(surface->winId())))
        return {};   // still opening: its thumbnail
    return NativeSurface::pictureOf(surface->winId());
}

void MainWindow::schedulePlace()
{
    if (m_placeTimer)
        m_placeTimer->start();   // once, after the layout has settled
}

// The corner player in a corner of the page keeps that corner as the window is
// moved and as the page changes size: the song bar coming in under it, the
// player covered the bar's Play button (2026-12-24). Pinned, it stays put.
void MainWindow::keepMiniInCorner()
{
    QWidget *mini = m_videoPage ? m_videoPage->miniWindow() : nullptr;
    if (!mini)
        return;
    // But for its first second: the song bar comes in just after it opens, and
    // a pinned one stood over it.
    const bool settling = m_miniOpened.isValid() && m_miniOpened.elapsed() < 1000 && m_pinnedAt == mini->pos();
    const bool pinned = m_videoPage->miniPinned();
    if (!mini->isVisible() || isMinimized() || (pinned && !settling) || m_videoPage->miniSizing() ||
        m_miniCorner < 0 || m_miniCorner > 3)
        return;
    const QRect pages(m_pages->mapToGlobal(QPoint()), m_pages->size());
    if (pages == m_miniPages)
        return;
    m_miniPages = pages;
    mini->move(m_miniCorner % 2 ? pages.right() - mini->width() - 16 : pages.left() + 16,
               m_miniCorner >= 2 ? pages.bottom() - mini->height() - 16 : pages.top() + 16);
    if (pinned)
        m_pinnedAt = mini->pos();
}

void MainWindow::placeSurface()
{
    NativeSurface *surface = m_videoPage->surface();
    if (!surface)
        return;
    QWidget *host = this;   // the main window, whose client area the surface is placed in
    // A pinned mini player stays while the app is minimised.
    const bool minimized = isMinimized();
    const bool video = videoShowing() && (!minimized || m_videoPage->miniPinned());
    // Another tab's page, its cover waiting for Play, while a video plays:
    // the one playing goes to the corner, as on any other page. It vanished
    // instead (Batin, 2026-12-11: "a new tab and the mini video is gone").
    const bool previewing = video && m_videoPage->coverShown() && m_mpv.connected() &&
                            !m_mpv.property("path").toString().isEmpty() &&
                            !m_mpv.property("user-data/ghost/audio").toBool() &&
                            m_mpv.property("playlist-count").toInt() > 0;
    const bool onPage = video && !minimized && m_pages->currentWidget() == m_videoPage && !previewing;
    // "Mini video" plays where the now playing view's cover is, while the
    // view is open; else in the corner, as any video.
    const bool inPanel = video && !onPage && !minimized && panelVideo() && m_panel->isVisible();
    // Leaving the video's page for another page: the picture goes away and
    // the sound goes on, unless the corner player was asked for (its button
    // on the page, or Settings > Player).
    if (video && !onPage && !inPanel && !previewing && m_surfaceOnPage && !m_miniAsked &&
        !QSettings().value("video/miniOnLeave", true).toBool())
        m_pictureAway = true;
    // Listening only: no picture to show, on the page or in the corner.
    // A tab's cover too: its picture is the cover until Play.
    // Or nothing loaded at all (the list stopped, a tab closed): mpv's own
    // "Drop files or URLs" screen stood where the video was (Batin,
    // 2026-12-06). Its list empties when it stops; between two files it
    // does not, so the picture does not blink from one to the next.
    const bool empty = m_mpv.connected() && m_mpv.property("playlist-count").toInt() == 0;
    const bool listen = (m_videoPage->listenOnly() && !m_mpv.property("user-data/ghost/audio").toBool()) ||
                        (m_videoPage->coverShown() && !previewing) || empty;
    // The music side keeps the corner player too: kept off it for a day, and
    // wanted back (Batin, 2026-12-19).
    const bool mini = video && !onPage && !inPanel && !m_miniClosed && (!m_pictureAway || previewing) && !listen;
    if (onPage || inPanel)
        m_miniFresh = true;
    if (!minimized)
        m_pagesSeen = QRect(m_pages->mapToGlobal(QPoint()), m_pages->size());
    QWidget *miniWindow = m_videoPage->miniWindow();
    if ((m_surfaceDrag || m_surfaceHeld) && (onPage || inPanel)) {
        // Put away until the edge is let go; the thumbnail stands in.
        surface->setVisible(false);
        m_videoPage->hideMini();
        m_videoPage->corners()->hide();
        m_videoPage->controls()->hide();
        m_surfaceOnPage = false;
        m_barFits = false;
        m_videoArea = QRect();
        return;
    }
    QRect visible;   // of the picture, in the host's coordinates
    m_videoPage->setWheelTarget(inPanel ? m_panel->scrollArea()->findChild<QWidget *>("qt_scrollarea_viewport") : nullptr);
    if (inPanel) {
        QWidget *cover = m_panel->coverArea();
        QWidget *scroll = m_panel->scrollArea();
        const QRect picture(host->mapFromGlobal(cover->mapToGlobal(QPoint())), cover->size());
        const QRect view(host->mapFromGlobal(scroll->mapToGlobal(QPoint())), scroll->size());
        visible = picture & view;
        m_videoPage->setSurfaceCorner(8);
        m_videoPage->setSurfaceVisibleArea(visible.isEmpty() ? QRect(0, 0, 1, 1) : visible.translated(-picture.topLeft()));
        surface->place(this, picture);
        m_videoPage->hideMini();
    } else if (onPage) {
        // The page scrolls the picture up and out of view: only what is
        // inside the page's scrolling area shows.
        QWidget *screen = m_videoPage->screen();
        m_videoPage->setSurfaceCorner(m_videoFull ? 0 : 12);
        const QRect picture(host->mapFromGlobal(screen->mapToGlobal(QPoint())), screen->size());
        const QRect view(host->mapFromGlobal(m_videoPage->viewport()->mapToGlobal(QPoint())), m_videoPage->viewport()->size());
        visible = picture & view;
        m_videoPage->setSurfaceVisibleArea(visible.isEmpty() ? QRect(0, 0, 1, 1) : visible.translated(-picture.topLeft()));
        surface->place(this, picture);
        m_videoPage->hideMini();
    } else if (mini) {
        // Each time it opens: bottom right of the page, in one size. It came
        // up where it was last left, over another program on another screen,
        // and had to be looked for (Batin, 2026-12-28). Dragged, sized or
        // pinned it stays so until the video is back on its page or closed.
        const bool fresh = m_miniFresh && !miniWindow->isVisible();
        if (fresh) {
            m_miniFresh = false;
            m_miniOpened.start();
            m_miniCorner = 3;
            m_miniAt.reset();
            m_pinnedAt.reset();
            m_miniWidth = 0;
        }
        const double aspect = qBound(0.5, m_mpv.property("video-params/aspect").isValid()
                                              ? m_mpv.property("video-params/aspect").toDouble() : 16.0 / 9.0, 2.6);
        // Minimised, the page is nowhere: a pinned one goes by where it was.
        const QRect pages = m_pagesSeen;
        // By the window, not the page: the same with the menu on the left open
        // or folded. Between 384 and 573 px; an upright video no
        // taller than 60% of the page. Never smaller than its buttons need.
        const double zoom = theme::zoom();
        const int usual = int(qMin(qBound(384 * zoom, width() * 0.305, 573 * qMax(1.0, zoom)),
                                   pages.height() * 0.6 * aspect));
        const int w = m_miniWidth > 0 ? m_miniWidth : qMax(VideoPage::kMiniLeast, usual);
        const QSize size(w, int(w / aspect));
        QPoint at = m_miniAt.value_or(QPoint(pages.right() - size.width() - 16, pages.bottom() - size.height() - 16));
        // Pinned, it is the screen's: where it was left. In a corner: that
        // corner of the page as it is now.
        if (m_videoPage->miniPinned() && m_pinnedAt)
            at = *m_pinnedAt;
        else if (m_miniCorner >= 0 && m_miniCorner < 4)
            at = QPoint(m_miniCorner % 2 ? pages.right() - size.width() - 16 : pages.left() + 16,
                        m_miniCorner >= 2 ? pages.bottom() - size.height() - 16 : pages.top() + 16);
        if (const QScreen *screen = QGuiApplication::screenAt(at + QPoint(size.width() / 2, size.height() / 2)); !screen)
            at = QPoint(pages.right() - size.width() - 16, pages.bottom() - size.height() - 16);
        if (m_videoPage->miniPinned() && !m_pinnedAt)
            m_pinnedAt = at;
        if (!miniWindow->isVisible()) {
            miniWindow->setGeometry(QRect(at, size));
            m_miniPages = pages;
        } else {
            keepMiniInCorner();
        }
        m_videoPage->setSurfaceCorner(0);   // the window's own corners are round
        m_videoPage->setSurfaceVisibleArea(QRect());
        // While a layout switch plays the corner player waits, hidden with
        // the picture in it: put away on its own the picture came back for
        // a moment in the window's top-left corner (Batin, 2026-11-08).
        surface->place(miniWindow, QRect(QPoint(0, 0), miniWindow->size()));
        miniWindow->setVisible(!m_surfaceHeld);
    } else {
        m_videoPage->hideMini();
    }
    const bool framed = m_frameWaitPath.isEmpty();
    surface->setVisible((onPage && !listen && framed) || (mini && !m_videoPage->miniSizing() && framed) ||
                        (inPanel && !visible.isEmpty()));
    m_surfaceOnPage = onPage || inPanel;   // the controls come over it on hover
    // Scrolled out of sight Windows stops showing it and mpv counts dropped
    // frames: diaglog.lua leaves those out.
    const int unseen = onPage && visible.isEmpty() ? 1 : 0;
    if (m_mpv.connected() && unseen != m_unseen) {
        m_unseen = unseen;
        m_mpv.setProperty("user-data/ghost/unseen", bool(unseen));
    }

    // mpv fills its window when the window already has the video's shape,
    // so no hairline of black is left at its edges; in full screen it keeps
    // the shape and draws its black around it.
    if (m_mpv.connected() && m_mpvEmbedded && (onPage || mini || inPanel)) {
        // On the page a video narrower than 16:9 sits in a 16:9 frame, its
        // shape kept with black at its sides.
        const double shape = m_mpv.property("video-params/aspect").isValid()
                                 ? m_mpv.property("video-params/aspect").toDouble() : 16.0 / 9.0;
        // Kept too while the shape is not yet known or the window is being
        // sized (opened, restored with Win+3): stretched to the frame for a
        // moment, then banded, it flickered (Batin, 2026-11-20).
        const bool known = m_mpv.property("video-params/aspect").isValid() && m_frameWaitPath.isEmpty();
        const int keep = onPage && (m_videoFull || !known || shape < 16.0 / 9.0 - 0.02) ? 1 : 0;
        if (keep != m_keepAspect) {
            m_keepAspect = keep;
            m_mpv.setProperty("keepaspect", bool(keep));
        }
    }

    const QRect global(host->mapToGlobal(surface->geometry().topLeft()), surface->geometry().size());
    m_videoArea = onPage || inPanel ? QRect(host->mapToGlobal(visible.topLeft()), visible.size()) : QRect();
    m_videoPage->setControlsCompact(inPanel);
    if (searchOpen() || (onPage && listen))   // "Back to video" takes the clicks there
        m_videoPage->corners()->hide();
    else if (onPage)
        m_videoPage->placeOverPicture(global, m_videoArea);
    else if (inPanel)   // click to pause, double-click for full screen there too
        m_videoPage->placeOverPicture(global, m_videoArea);
    else
        m_videoPage->corners()->hide();
    // The controls sit on the picture's bottom edge, so only while that is
    // in view.
    QWidget *controls = m_videoPage->controls();
    // Not over a tab's cover: those are the other video's controls
    // (Batin, 2026-11-20: its timeline could be dragged from a tab's page).
    m_barFits = (onPage || inPanel) && !m_videoArea.isEmpty() && m_videoArea.bottom() >= global.bottom() - 1 &&
                !m_videoPage->coverShown();
    if (m_barFits) {
        const int h = controls->sizeHint().height();
        controls->setGeometry(global.left(), global.bottom() + 1 - h, global.width(), h);
        if (searchOpen())
            controls->hide();
        else if (controls->isVisible())
            controls->raise();
        m_videoPage->keepUnderDialogs();
    } else {
        controls->hide();
    }
    // The Up next card over the middle of the picture.
    const bool cardThere = onPage && !searchOpen() && !listen;
    m_videoPage->placeUpNext(cardThere ? global : QRect(), cardThere ? m_videoArea : QRect());
    // The song bar is for songs: on the video page the controls over the
    // picture stand in for it.
    // Nor on the YouTube side at all: the video's own controls and the
    // floating island do its work there, and the song bar made it look like
    // the music side (Batin, 2026-11-20).
    m_nowPlaying->setVisible(!m_youtubeLayout && !m_videoFull && !(m_pages->currentWidget() == m_videoPage && !m_videoPoppedOut));
}

bool MainWindow::openPlayingChannel(bool always)
{
    // A YouTube video (not a song of a song list): its name leads to its
    // channel on the YouTube side, not to a YouTube Music artist of a
    // similar name (Batin, 2026-11-20: "YusufTe 2" opened cakal).
    const QString id = !m_videoChannelId.isEmpty() ? m_videoChannelId : m_panelChannelId;
    // A song (or a song's video) has its artist's page instead.
    if (id.isEmpty() || (!always && m_mpv.property("user-data/ghost/audio").toBool()))
        return false;
    const QString name = m_mpv.property("metadata/by-key/uploader").toString();
    if (!m_youtubeLayout)
        setYouTubeLayout(true, !always);
    showYouTube();
    markYouTubeMenu(-1, -1, id);
    m_searchPage->showChannel(id, name);
    return true;
}

void MainWindow::offerNextVideo(bool count)
{
    // Opened at a kept second that was its very end: from its start, not
    // the Up next card a moment after Play (Batin, 2026-11-20).
    if (m_resumeClock.isValid() && m_resumeClock.elapsed() < 15000 && m_mpv.property("eof-reached").toBool() &&
        m_mpvEmbedded && !m_mpv.property("user-data/ghost/audio").toBool()) {
        m_resumeClock.invalidate();
        m_videoPage->hideUpNext();
        m_mpv.command({"seek", 0, "absolute"});
        m_mpv.setProperty("pause", false);
        return;
    }
    // A YouTube video ended (keep-open stopped it): the next entry offered
    // on the Up next card, counted down when Autoplay is on.
    if (!m_mpvEmbedded || m_mpv.property("user-data/ghost/audio").toBool() ||
        !m_mpv.property("eof-reached").toBool()) {
        m_videoPage->hideUpNext();
        return;
    }
    const QVariantList entries = m_mpv.property("playlist").toList();
    const int pos = m_mpv.property("playlist-pos").toInt();
    // "Ended" long before its end: YouTube's connection dropped and mpv took
    // that for the end, the seek line left at 2:05 of 3:12 (Batin, 2026-11-21,
    // twice; streamheal.lua only heals the picture while the sound goes on,
    // and nothing when listening only). Opened again at that second, at most
    // three times a video.
    {
        const QString path = m_mpv.property("path").toString();
        const double duration = m_mpv.property("duration").toDouble();
        const double at = m_mpv.property("time-pos").toDouble();
        // Three in a row, not three in a whole episode: a line that drops
        // now and then left a long video stuck at the fourth.
        if (path != m_healPath || (m_healClock.isValid() && m_healClock.elapsed() > 60000)) {
            m_healPath = path;
            m_heals = 0;
        }
        if (pos >= 0 && duration > 30 && at > 1 && at < duration - 5 && m_heals < 3 &&
            (path.startsWith(QLatin1String("http")) || path.startsWith(QLatin1String("ytdl")))) {
            ++m_heals;
            m_healClock.start();
            m_videoPage->hideUpNext();
            playLog(QStringLiteral("stream ended early at %1 of %2: opened again there (%3)")
                        .arg(at, 0, 'f', 1).arg(duration, 0, 'f', 1).arg(m_heals));
            m_mpv.setProperty("start", QString::number(qMax(0.0, at - 1), 'f', 1));
            armStartReset(pos);
            m_mpv.setProperty("pause", false);
            m_mpv.command({"playlist-play-index", pos});
            const int s = int(at);
            const QString clock = s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'))
                                            : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
            toast(T("The video's connection dropped at %1; picking it up again").arg(clock));
            return;
        }
    }
    // The next ones not disliked here (Batin, 2026-11-21: Dislike reaches
    // Up next too): one to count down to when Autoplay is on, three to
    // choose from when it is off (Batin, 2026-12-23). A playlist offers its
    // own next video first, then what YouTube suggests under it.
    m_upNext.clear();
    if (pos < 0) {
        m_videoPage->hideUpNext();
        return;
    }
    const QStringList disliked = QSettings().value("youtube/disliked").toStringList();
    QSet<QString> taken{youtube::videoId(m_mpv.property("path").toString())};
    const auto offer = [&](const QString &target, const QString &title, int at) {
        const QString id = youtube::videoId(target);
        if (disliked.contains(id) || (!id.isEmpty() && taken.contains(id)))
            return;
        taken.insert(id);
        m_upNext.append({target, title, at});
    };
    const QVector<VideoPage::Entry> related = m_videoPage->related();
    const int own = related.isEmpty() ? 3 : 1;
    for (int i = pos + 1; i < entries.size() && m_upNext.size() < own; ++i) {
        const QVariantMap entry = entries[i].toMap();
        const QString target = entry.value("filename").toString();
        QString title = entry.value("title").toString();
        if (title.isEmpty())
            title = addedTitle(target);
        offer(target, title.isEmpty() ? target : title, i);
    }
    const bool counts = count && !m_upNext.isEmpty() && QSettings().value("video/autoplay", false).toBool();
    if (counts)
        m_upNext.resize(1);
    else
        for (int i = 0; i < related.size() && m_upNext.size() < 3; ++i)
            offer(related[i].target, related[i].title, -1);
    if (m_upNext.isEmpty()) {
        m_videoPage->hideUpNext();   // the last: nothing comes next
        return;
    }
    QVector<VideoPage::NextUp> videos;
    for (const UpNext &next : std::as_const(m_upNext)) {
        const QString id = idForTarget(next.target);
        videos.append({id, next.title, m_resolver.channelFor(id), m_videoPage->lengthFor(next.target),
                       m_covers.get(id, ThumbnailCache::Size::Hero)});
    }
    m_videoPage->showUpNext(videos, counts ? 8 : 0);
    schedulePlace();
}

bool MainWindow::searchOpen() const
{
    return m_searchPopup && m_searchPopup->isVisible();
}

void MainWindow::watchVideoMouse()
{
    // mpv's window takes the mouse, so the app does not hear it move there;
    // where it is gets looked at a few times a second instead. The controls
    // show while it moves on the picture and go once it has rested, unless
    // the video is paused or a menu of theirs is open.
    if (m_videoPage->surface())
        m_videoPage->surface()->keepOnTop();
    QWidget *controls = m_videoPage->controls();
    if (!m_surfaceOnPage || !m_barFits || searchOpen()) {
        controls->hide();
        return;
    }
    const QRect area = m_videoArea;
    const QPoint at = QCursor::pos();
    POINT pt;
    GetCursorPos(&pt);
    const HWND top = GetAncestor(WindowFromPoint(pt), GA_ROOT);
    // Not when another program's window is over it.
    const bool over = area.contains(at) &&
                      (top == reinterpret_cast<HWND>(winId()) || top == reinterpret_cast<HWND>(controls->winId()) ||
                       top == reinterpret_cast<HWND>(m_videoPage->corners()->winId()));
    if (at != m_lastVideoMouse) {
        m_lastVideoMouse = at;
        m_videoMouseStill = 0;
        if (over && !controls->isVisible() && !QApplication::activeModalWidget()) {
            controls->show();
            controls->raise();
        }
        m_videoPage->keepUnderDialogs();
    } else {
        ++m_videoMouseStill;
    }
    const bool onBar = controls->isVisible() && controls->geometry().contains(at);
    // On the bar itself the mouse once kept it up for good: a friend of
    // Batin's parks the pointer down there to get it off the picture, and the
    // bar stayed over the video (2026-12-18). Resting there, it goes too,
    // after a little longer than over the picture.
    const bool restingOnBar = onBar && m_videoMouseStill >= 20 && !QApplication::mouseButtons();   // 4 seconds
    const bool flash = m_barFlash.isValid() && m_barFlash.elapsed() < 1800;
    const bool keep = flash || (onBar && !restingOnBar) || QApplication::activePopupWidget() || (over && m_videoPage->paused());
    if (controls->isVisible() && !keep && (!over || m_videoMouseStill >= 12))   // 2.4 seconds
        controls->hide();
}

void MainWindow::updateVideoPage()
{
    if (!m_videoPage || m_preview || (m_mpv.property("user-data/ghost/audio").toBool() && !songVideo()))
        return;
    const QString list = playingListPath();
    if (list.isEmpty())
        return;
    if (list != m_videoListPath) {
        m_videoListPath = list;
        Playlist p = Playlist::peek(list);
        QVector<VideoPage::Entry> entries;
        for (const PlaylistEntry &e : p.readEntries())
            entries.append({e.title, e.target});
        // In the order mpv plays them: a sorted or shuffled list was shown
        // here in its file's own.
        {
            const QVariantList playing = m_mpv.property("playlist").toList();
            QHash<QString, int> place;
            for (int i = 0; i < playing.size(); ++i)
                place.insert(playing[i].toMap().value("filename").toString(), i);
            if (playing.size() == entries.size())
                std::stable_sort(entries.begin(), entries.end(), [&place](const VideoPage::Entry &a, const VideoPage::Entry &b) {
                    return place.value(a.target, INT_MAX) < place.value(b.target, INT_MAX);
                });
        }
        const bool playlist = QDir::cleanPath(QFileInfo(list).absolutePath()).compare(foundFolder(), Qt::CaseInsensitive) != 0;
        m_videoPage->setList(p.name, entries, playlist);
        m_sideId.clear();
        if (playlist)
            ;   // its suggestions go under it (askSide)
        else if (entries.size() == 1)
            extendSingleVideo(list, youtube::videoId(entries.first().target));
        else
            adoptRelated(list, p.readEntries());
    }
    const QString path = m_mpv.property("path").toString();
    QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
    if (id.isEmpty())
        id = youtube::videoId(path);
    m_videoPage->setPlaying(path, m_mpv.property("media-title").toString(),
                            m_mpv.property("metadata/by-key/uploader").toString(),
                            id.isEmpty() ? QString() : QStringLiteral("https://www.youtube.com/watch?v=") + id);
    m_videoPage->setAvailableHeight(0);   // until this video's sizes are known
    if (id.isEmpty())
        return;
    describeVideo(id);
    if (QDir::cleanPath(QFileInfo(list).absolutePath()).compare(foundFolder(), Qt::CaseInsensitive) == 0) {
        offerEpisodes(list, id);
    } else if (id != m_sideId) {
        m_sideId = id;
        askSide(false);
    }
}

void MainWindow::askSide(bool more)
{
    // What YouTube suggests beside the video, under a playlist's own box
    // (Batin, 2026-12-23): the next episodes first, when it is one.
    if (more && (m_sideBusy || m_sideId.isEmpty() || m_sideNext.isEmpty()))
        return;
    const QString id = m_sideId;
    if (!more) {
        m_sideNext.clear();
        m_sideSeen = {id};
        for (const PlaylistEntry &e : Playlist::peek(playingListPath()).readEntries())
            m_sideSeen.insert(youtube::videoId(e.target));
        m_videoPage->setRelated({});
    }
    m_sideBusy = true;
    QString title;
    const QVector<PlaylistEntry> own = Playlist::peek(playingListPath()).readEntries();
    for (const PlaylistEntry &e : own)
        if (youtube::videoId(e.target) == id)
            title = e.title;
    // The episodes the playlist holds are not offered again beside it, nor
    // another upload of them.
    const QString series = episodeIn(title).series;
    QSet<int> known;
    for (const PlaylistEntry &e : own)
        if (const Episode it = episodeIn(e.title); it.number > 0 && it.series == series)
            known.insert(it.number);
    const auto show = [this, series, known](const QVector<ytmusic::Item> &items) {
        QVector<VideoPage::Entry> add;
        for (const ytmusic::Item &it : items) {
            if (it.id.isEmpty() || m_sideSeen.contains(it.id))
                continue;
            if (const Episode e = episodeIn(it.title); e.number > 0 && e.series == series && known.contains(e.number))
                continue;
            m_sideSeen.insert(it.id);
            add.append({it.title, it.target()});
        }
        m_videoPage->setRelated(add, true);
    };
    const auto page = [this, id, show] {
        m_ytClient.relatedPage(id, m_sideNext, [this, id, show](QVector<ytmusic::Item> items, const QString &after) {
            for (const ytmusic::Item &it : std::as_const(items))
                noteItem(it);
            if (id != m_sideId)
                return;
            m_sideBusy = false;
            m_sideNext = after;
            show(rankRelated(items, m_mpv.property("metadata/by-key/uploader").toString()));
        });
    };
    if (more) {
        page();
        return;
    }
    findEpisodes(title, id, known, [this, id, show, page](const QVector<ytmusic::Item> &episodes) {
        if (id != m_sideId)
            return;
        show(episodes);
        page();
    });
}

void MainWindow::findEpisodes(const QString &title, const QString &id, const QSet<int> &known,
                              std::function<void(const QVector<ytmusic::Item> &)> done)
{
    // The three episodes after this one, by YouTube's own search: Batin
    // (2026-12-22) watched a first episode and was offered the 16th.
    const Episode now = episodeIn(title);
    if (now.number <= 0) {
        done({});
        return;
    }
    const auto found = std::make_shared<QMap<int, ytmusic::Item>>();
    const auto rank = std::make_shared<QHash<int, int>>();
    const int length = m_resolver.durationFor(id);
    const QString channel = m_mpv.property("metadata/by-key/uploader").toString().trimmed().toLower();
    const int serial = ++m_episodeSerial;
    const auto ask = std::make_shared<std::function<void(int)>>();
    *ask = [this, now, known, done, found, rank, length, channel, serial, id, weak = std::weak_ptr(ask)](int step) {
        // One search brings its neighbours most of the time; what is still
        // missing is asked for by its own number.
        int want = 0;
        for (int n = now.number + 1 + step; n <= now.number + 3 && !want; ++n, ++step)
            if (!known.contains(n) && !found->contains(n))
                want = n;
        if (!want) {
            done(QVector<ytmusic::Item>(found->cbegin(), found->cend()));
            return;
        }
        const auto self = weak.lock();
        m_episodeClient.searchYouTube(now.before + QString::number(want) + now.after, {},
            [this, now, known, found, rank, length, channel, serial, id, step, self](QVector<ytmusic::Item> items, const QString &) {
                if (serial != m_episodeSerial)
                    return;   // another video by now
                for (const ytmusic::Item &it : std::as_const(items)) {
                    const Episode e = episodeIn(it.title);
                    if (it.id.isEmpty() || it.id == id || e.series != now.series || e.number <= now.number ||
                        e.number > now.number + 3 || known.contains(e.number))
                        continue;
                    int seconds = 0;
                    for (const QString &part : it.duration.split(':'))
                        seconds = seconds * 60 + part.toInt();
                    if (length > 0 && seconds > 0 && seconds < length / 2)
                        continue;   // cut short: not the episode
                    // The same channel's before another's.
                    const int score = !channel.isEmpty() && it.artist.trimmed().toLower() == channel ? 2 : 1;
                    if (score > rank->value(e.number)) {
                        rank->insert(e.number, score);
                        found->insert(e.number, it);
                    }
                }
                if (self)
                    (*self)(step);
            });
    };
    (*ask)(0);
}

void MainWindow::offerEpisodes(const QString &list, const QString &id)
{
    // Beside a video opened on its own (a search, Home): its next episodes
    // right after it, those already further down the list brought up.
    if (id == m_episodesFor)
        return;
    const QVector<PlaylistEntry> entries = Playlist::peek(list).readEntries();
    int at = -1;
    for (int i = 0; i < entries.size() && at < 0; ++i)
        if (youtube::videoId(entries[i].target) == id)
            at = i;
    if (at < 0)
        return;
    m_episodesFor = id;
    const Episode now = episodeIn(entries[at].title);
    if (now.number <= 0)
        return;
    QSet<int> known;
    for (const PlaylistEntry &e : entries)
        if (const Episode it = episodeIn(e.title); it.series == now.series)
            known.insert(it.number);
    findEpisodes(entries[at].title, id, known, [this, list, id](const QVector<ytmusic::Item> &episodes) {
        placeEpisodes(list, id, episodes, 6);
    });
}

void MainWindow::placeEpisodes(const QString &list, const QString &id, const QVector<ytmusic::Item> &episodes, int tries)
{
    if (playingListPath() != list || m_episodesFor != id)
        return;
    QVector<PlaylistEntry> entries = Playlist::peek(list).readEntries();
    const int at = m_mpv.property("playlist-pos").toInt();
    // The file and mpv's list have to be the same, entry for entry: another
    // addition may be on its way there (addRelated).
    if (entries.size() != m_mpv.property("playlist-count").toInt() ||
        youtube::videoId(entries.value(at).target) != id) {
        if (tries > 0)
            QTimer::singleShot(700, this, [this, list, id, episodes, tries] { placeEpisodes(list, id, episodes, tries - 1); });
        return;
    }
    QVector<PlaylistEntry> add;
    for (const ytmusic::Item &it : episodes) {
        bool there = false;
        for (const PlaylistEntry &e : std::as_const(entries))
            there = there || youtube::videoId(e.target) == it.id;
        if (!there)
            add << PlaylistEntry{it.lineTitle(), it.target(), {}};
    }
    if (!add.isEmpty() && !Playlist::append(list, add))
        return;
    for (const PlaylistEntry &e : std::as_const(add)) {
        m_mpv.command({"loadfile", e.target, "append"});
        m_suggestedTitles.insert(e.target, e.title);
        m_relatedSeen.insert(youtube::videoId(e.target));
    }
    entries += add;
    const Episode now = episodeIn(entries[at].title);
    QVector<int> order(entries.size());
    std::iota(order.begin(), order.end(), 0);
    int to = at + 1;
    bool moved = false;
    for (int n = now.number + 1; n <= now.number + 3; ++n) {
        int from = -1;
        for (int i = to; i < order.size() && from < 0; ++i)
            if (const Episode e = episodeIn(entries[order[i]].title); e.number == n && e.series == now.series)
                from = i;
        if (from < 0)
            continue;
        if (from != to) {
            order.move(from, to);
            m_mpv.command({"playlist-move", QString::number(from), QString::number(to)});
            moved = true;
        }
        ++to;
    }
    if (moved)
        Playlist::writeOrder(list, order);
    if (moved || !add.isEmpty()) {
        m_videoListPath.clear();   // read again, in the new order
        // Once mpv's list says so too, or it would be put back in the old one.
        QTimer::singleShot(300, this, &MainWindow::updateVideoPage);
    }
}

QVector<ytmusic::Item> MainWindow::rankRelated(const QVector<ytmusic::Item> &items, const QString &channel) const
{
    // What YouTube suggests to nobody in particular (no account is asked):
    // Batin's Up next was full of videos he would never pick (2026-12-05).
    // Kept in YouTube's order within each tier, ahead: the same channel,
    // the channels followed, then those watched here; the channels he asked
    // to see less of, and videos disliked, go.
    const QStringList less = QSettings().value("youtube/showLess").toStringList();
    const QStringList disliked = QSettings().value("youtube/disliked").toStringList();
    QSet<QString> followedIds, followedNames;
    for (const auto &[id, name] : following()) {
        followedIds << id;
        followedNames << name.trimmed().toLower();
    }
    const QString same = channel.trimmed().toLower();
    QVector<QPair<int, ytmusic::Item>> scored;
    for (const ytmusic::Item &it : items) {
        if (it.id.isEmpty() || disliked.contains(it.id) || (!it.channelId.isEmpty() && less.contains(it.channelId)))
            continue;
        const QString name = it.artist.trimmed().toLower();
        int score = 0;
        if (!same.isEmpty() && name == same)
            score = 3;
        else if (followedIds.contains(it.channelId) || followedNames.contains(name))
            score = 2;
        else if (m_interests.channel(name) > 0.2)
            score = 1;
        scored.append({score, it});
    }
    // Put away on Home, it does not come back beside a video.
    scored.erase(std::remove_if(scored.begin(), scored.end(), [this](const auto &a) { return m_interests.putAway(a.second.id); }), scored.end());
    std::stable_sort(scored.begin(), scored.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QVector<ytmusic::Item> out;
    for (const auto &s : std::as_const(scored))
        out << s.second;
    return out;
}

void MainWindow::extendSingleVideo(const QString &list, const QString &id)
{
    // One video played on its own (its menu's Play, or picked up again
    // later) had a side list of itself alone (Batin, 2026-11-20). As on
    // YouTube, what it suggests next comes after it: added to the end of the
    // list's file, which is one of the app's own (never a library list), and
    // of mpv's list, so nothing that plays is reloaded.
    if (id.isEmpty() || m_extendedLists.contains(list) ||
        !QFileInfo(list).absolutePath().startsWith(QFileInfo(foundFolder()).absoluteFilePath(), Qt::CaseInsensitive))
        return;
    m_extendedLists.insert(list);
    m_relatedList = list;
    m_relatedId = id;
    m_relatedNext.clear();
    m_relatedAsked = true;
    m_relatedEmpty = 0;
    m_relatedSeen = {id};
    for (const PlaylistEntry &e : Playlist::peek(list).readEntries())
        m_relatedSeen.insert(youtube::videoId(e.target));
    addRelated(list, id, {});
}

void MainWindow::prepareNextVideo()
{
    // The next video of a playlist asked for while this one's last minute
    // plays, so it opens in about a second (prefetch.lua). Only one that is
    // to come: a playlist's own next, or what Autoplay goes on to. What is
    // merely suggested beside a video is not asked for, and each only once
    // (Batin, 2026-12-28: no needless questions to YouTube).
    const QString path = m_mpv.property("path").toString();
    if (path.isEmpty() || path == m_preparedFor || m_mpv.property("user-data/ghost/audio").toBool() ||
        m_mpv.property("user-data/ghost/live").toBool() || m_mpv.property("pause").toBool())
        return;
    const double end = m_mpv.property("duration").toDouble(), at = m_mpv.property("time-pos").toDouble();
    if (end <= 0 || at < 5 || (end - at) / qMax(0.25, m_mpv.property("speed").toDouble()) > 60)
        return;
    m_preparedFor = path;
    const QStringList disliked = QSettings().value("youtube/disliked").toStringList();
    const bool autoplay = QSettings().value("video/autoplay", false).toBool();
    const QVariantList entries = m_mpv.property("playlist").toList();
    for (int i = m_mpv.property("playlist-pos").toInt() + 1; i > 0 && i < entries.size(); ++i) {
        const QString target = entries[i].toMap().value("filename").toString();
        const QString id = youtube::videoId(target);
        if (disliked.contains(id))
            continue;   // passed over at the end too
        const bool own = !m_suggestedTitles.contains(target) &&
                         QDir::cleanPath(QFileInfo(playingListPath()).absolutePath()).compare(foundFolder(), Qt::CaseInsensitive) != 0;
        if (!id.isEmpty() && (own || autoplay))
            m_mpv.command({"script-message", "ghost-prepare", target});
        return;
    }
}

void MainWindow::adoptRelated(const QString &list, const QVector<PlaylistEntry> &entries)
{
    // A lone video's list already grown in an earlier run (the app was
    // closed and opened again): it goes on as well (Batin, 2026-12-06: it
    // stayed at 21). Its first page is asked again when the end is reached,
    // the videos already there left out.
    if (list == m_relatedList || entries.isEmpty() ||
        !QFileInfo(list).absolutePath().startsWith(QFileInfo(foundFolder()).absoluteFilePath(), Qt::CaseInsensitive))
        return;
    const QString id = youtube::videoId(entries.first().target);
    if (id.isEmpty())
        return;
    m_extendedLists.insert(list);
    m_relatedList = list;
    m_relatedId = id;
    m_relatedNext.clear();
    m_relatedAsked = false;
    m_relatedBusy = false;
    m_relatedEmpty = 0;
    m_relatedSeen.clear();
    for (const PlaylistEntry &e : entries)
        m_relatedSeen.insert(youtube::videoId(e.target));
}

void MainWindow::addRelated(const QString &list, const QString &id, const QString &next)
{
    m_relatedAsked = true;
    m_relatedBusy = true;
    m_ytClient.relatedPage(id, next, [this, list, id](QVector<ytmusic::Item> items, const QString &after) {
        if (list != m_relatedList || id != m_relatedId)
            return;   // a newer side list asked meanwhile: its answer counts
        m_relatedBusy = false;
        if (playingListPath() != list)
            return;
        m_relatedNext = after;
        items = rankRelated(items, m_mpv.property("metadata/by-key/uploader").toString());
        QVector<PlaylistEntry> add;
        // A video disliked here is not suggested again (Batin, 2026-11-21).
        const QStringList disliked = QSettings().value("youtube/disliked").toStringList();
        for (const ytmusic::Item &it : items) {
            if (it.id.isEmpty() || m_relatedSeen.contains(it.id) || disliked.contains(it.id))
                continue;
            noteItem(it);
            m_relatedSeen.insert(it.id);
            add << PlaylistEntry{it.lineTitle(), it.target(), {}};
            if (add.size() >= 20)
                break;
        }
        if (add.isEmpty()) {
            // All of it there already (a list grown before): on to the next
            // page by itself, a few at most, so scrolling does not stop here.
            if (!after.isEmpty() && ++m_relatedEmpty <= 3)
                addRelated(list, id, after);
            return;
        }
        m_relatedEmpty = 0;
        if (!Playlist::append(list, add))
            return;
        // mpv names them only from a list file: the panel's "Next in queue"
        // showed their address, so their names are kept here. They are the
        // list's own now (in its file), not Autoplay's, and count as such.
        for (const PlaylistEntry &e : add) {
            m_mpv.command({"loadfile", e.target, "append"});
            m_suggestedTitles.insert(e.target, e.title);
        }
        m_videoListPath.clear();   // read again, with them
        updateVideoPage();
    });
}

void MainWindow::moreRelated()
{
    // The side list goes on as the page is scrolled to its end, as YouTube's
    // does (Batin, 2026-12-05: it stopped at twenty).
    if (m_relatedBusy || m_relatedList.isEmpty() || playingListPath() != m_relatedList)
        return;
    if (m_relatedAsked && m_relatedNext.isEmpty())
        return;   // YouTube has no more
    addRelated(m_relatedList, m_relatedId, m_relatedNext);
}

bool MainWindow::refreshRelated()
{
    // F5 on a lone video's page: what was suggested and not yet played goes,
    // and YouTube is asked again for the video playing now (Batin,
    // 2026-12-05), as a browser's reload of the watch page would.
    const QString list = playingListPath();
    if (list.isEmpty() || list != m_relatedList || m_relatedBusy)
        return false;
    const int pos = m_mpv.property("playlist-pos").toInt();
    const QVector<PlaylistEntry> entries = Playlist::peek(list).readEntries();
    if (pos < 0 || entries.size() != m_mpv.property("playlist-count").toInt())
        return false;   // mpv's list and the file are not the same: nothing to cut safely
    const QString id = youtube::videoId(entries.value(pos).target);
    if (id.isEmpty())
        return false;
    QVector<int> keep;
    for (int i = 0; i <= pos; ++i)
        keep << i;
    if (keep.size() < entries.size()) {
        if (!Playlist::writeOrder(list, keep))
            return false;
        for (int i = int(entries.size()) - 1; i > pos; --i)
            m_mpv.command({"playlist-remove", QString::number(i)});
    }
    m_relatedId = id;
    m_relatedNext.clear();
    m_relatedEmpty = 0;
    m_relatedSeen.clear();
    for (int i = 0; i <= pos; ++i)
        m_relatedSeen.insert(youtube::videoId(entries.value(i).target));
    m_videoListPath.clear();
    updateVideoPage();
    addRelated(list, id, {});
    return true;
}

void MainWindow::refreshWatching()
{
    // Only while it can be seen: nothing is asked for a page put away.
    if (m_watchingId.isEmpty() || isMinimized() || m_pages->currentWidget() != m_videoPage)
        return;
    m_ytClient.watching(m_watchingId, [this, id = m_watchingId](const ytmusic::Client::Watching &now) {
        if (id != m_watchingId || now.count < 0)
            return;
        const QString what = now.live ? T(" watching now") : T(" views");
        const auto line = [&](const QString &count) {
            return now.started.isEmpty() ? count + what : count + what + QStringLiteral("  ·  ") + lang::fromYouTube(now.started);
        };
        m_watchingShort = line(VideoPage::compactCount(now.count));
        m_watchingFull = line((lang::turkish() ? QLocale(QLocale::Turkish) : QLocale(QLocale::English)).toString(now.count));
        m_videoPage->setMeta(m_watchingShort, m_watchingFull);
        if (!now.live) {   // it has ended: these are its last words
            m_watchingTimer.stop();
            m_descriptions.remove(id);
            m_onAir.remove(id);
        }
    });
}

void MainWindow::describeVideo(const QString &id)
{
    if (m_watchingId != id) {   // the stream shown before
        m_watchingTimer.stop();
        m_watchingId.clear();
        m_watchingShort.clear();
        m_watchingFull.clear();
        m_videoPage->setLiveChat(QString());
    }
    // Only for videos, only once each: one yt-dlp call that downloads
    // nothing, after the video has started, so it never delays playing.
    // The first line yt-dlp prints is "views|upload date", the rest is the
    // description.
    auto show = [this, id](const QString &whole) {
        // The storyboard's formats come first (a JSON line), when asked for.
        QString printed = whole;
        if (printed.startsWith(QLatin1Char('['))) {
            const qsizetype end = printed.indexOf(QLatin1Char('\n'));
            const QString formats = printed.left(end < 0 ? printed.size() : end);
            printed = end < 0 ? QString() : printed.mid(end + 1);
            if (!m_preview || m_previewTab.id != id)
                m_storyboard.setVideo(id, formats.toUtf8());
        }
        // Then every format's language and note: a video dubbed into other
        // languages has a sound format for each (Batin, 2026-11-21).
        if (printed.startsWith(QLatin1Char('['))) {
            const qsizetype end = printed.indexOf(QLatin1Char('\n'));
            const QJsonArray all = QJsonDocument::fromJson(printed.left(end < 0 ? printed.size() : end).toUtf8()).array();
            printed = end < 0 ? QString() : printed.mid(end + 1);
            QList<QPair<QString, QString>> tracks;   // code, as shown
            QString original;
            for (const QJsonValue &v : all) {
                const QJsonObject f = v.toObject();
                const QString lang = f.value("language").toString();
                if (lang.isEmpty() || f.value("vcodec").toString() != QLatin1String("none") ||
                    f.value("acodec").toString() == QLatin1String("none"))
                    continue;
                const QString note = f.value("format_note").toString();
                if (note.contains(QLatin1String("original"), Qt::CaseInsensitive))
                    original = lang;
                bool known = false;
                for (const auto &t : tracks)
                    known = known || t.first == lang;
                if (!known) {
                    const QLocale locale(lang);
                    QString name = locale.language() == QLocale::C ? lang : T(QLocale::languageToString(locale.language()));
                    if (lang.contains(QLatin1Char('-')))
                        name += QStringLiteral(" (%1)").arg(lang.section(QLatin1Char('-'), 1));   // zh-Hans, zh-Hant
                    tracks.append({lang, name});
                }
            }
            if (!m_preview || m_previewTab.id == id)
                m_videoPage->setAudioTracks(tracks.size() > 1 ? tracks : QList<QPair<QString, QString>>(), original, m_audioLang);
        }
        const qsizetype newline = printed.indexOf('\n');
        const QStringList facts = printed.left(newline < 0 ? printed.size() : newline).split('|');
        const QString text = newline < 0 ? QString() : printed.mid(newline + 1);
        // Short ("607K views · 1 day ago"), the whole when the box is opened
        // (Batin, 2026-11-21).
        const QLocale english(lang::turkish() ? QLocale::Turkish : QLocale::English);
        QStringList meta, full;
        bool counted = false;
        // On air: who watches now, not everyone who has (Batin, 2026-12-24:
        // "332K views, 1 day ago" under a stream four hours old).
        const bool onAir = facts.value(6).trimmed() == QLatin1String("is_live");
        const qlonglong views = facts.value(onAir ? 5 : 0).trimmed().toLongLong(&counted);
        if (counted && onAir) {
            meta << VideoPage::compactCount(views) + T(" watching now");
            full << english.toString(views) + T(" watching now");
        } else if (counted) {
            meta << VideoPage::compactCount(views) + (views == 1 ? T(" view") : T(" views"));
            full << english.toString(views) + (views == 1 ? T(" view") : T(" views"));
        }
        // The moment it came out when YouTube gives it: the day alone (and
        // YouTube's, not here) made a video some hours old "1 day ago".
        bool timed = false;
        const qint64 at = facts.value(7).trimmed().section(QLatin1Char('.'), 0, 0).toLongLong(&timed);
        const QDate date = timed && at > 0 ? QDateTime::fromSecsSinceEpoch(at).date()
                                           : QDate::fromString(facts.value(1).trimmed(), QStringLiteral("yyyyMMdd"));
        if (date.isValid()) {
            const qint64 minutes = timed && at > 0 ? qMax<qint64>(0, (QDateTime::currentSecsSinceEpoch() - at) / 60) : -1;
            const qint64 days = minutes >= 0 ? minutes / 1440 : date.daysTo(QDate::currentDate());
            const auto ago = [](qint64 n, const char *unit) {
                return T("%1 %2%3 ago").arg(n).arg(T(unit)).arg(n == 1 ? QString() : T("s"));
            };
            const QString age = minutes >= 0 && minutes < 60 ? ago(qMax<qint64>(1, minutes), "minute")
                              : minutes >= 0 && minutes < 1440 ? ago(minutes / 60, "hour") : QString();
            if (onAir) {
                const QString began = age.isEmpty() ? T("Started streaming on ") + english.toString(date, T("MMM d"))
                                                    : T("Started streaming ") + age;
                meta << began;
                full << began;
            } else {
                meta << (!age.isEmpty() ? age : days <= 0 ? T("today") : days < 7 ? ago(days, "day")
                         : days < 31 ? ago(days / 7, "week") : days < 365 ? ago(days / 30, "month") : ago(days / 365, "year"));
                full << english.toString(date, T("MMM d, yyyy"));
            }
        }
        m_videoPage->setDescription(text, meta.join(QStringLiteral("  ·  ")), full.join(QStringLiteral("  ·  ")));
        if (onAir) {
            m_onAir.insert(id);
            m_resolver.forgetDuration(id);
        } else {
            m_onAir.remove(id);
        }
        m_videoPage->setLiveSince(onAir && timed ? at : 0);
        m_videoPage->setLiveChat(onAir ? id : QString());
        if (onAir && timed)
            m_cameAt.remove(id);
        if (onAir && m_watchingId == id) {
            if (!m_watchingShort.isEmpty())   // shown again: newer than what was kept
                m_videoPage->setMeta(m_watchingShort, m_watchingFull);
        } else if (onAir) {
            m_watchingId = id;
            m_watchingTimer.start();
            refreshWatching();   // what is kept from the first look may be hours old
        }
        // "144, 240, 360, ...": the heights of every format the video has.
        int tallest = 0;
        for (const QString &h : facts.value(3).split(QLatin1Char(',')))
            tallest = qMax(tallest, h.trimmed().toInt());
        m_videoPage->setAvailableHeight(tallest);
        m_videoChannelId = facts.value(2).trimmed().startsWith(QLatin1String("UC")) ? facts.value(2).trimmed() : QString();
        m_videoPage->setChannel(m_videoChannelId, follows(m_videoChannelId));
        m_videoPage->setNotify(notifyChannels().contains(m_videoChannelId));
        // The subscribers as YouTube's own page words them ("527M
        // subscribers"), once a channel: yt-dlp's count lost the M for
        // MrBeast (527), so it is only what is shown when that page fails.
        bool known = false;
        const qlonglong subscribers = facts.value(4).trimmed().toLongLong(&known);
        const qlonglong fallback = known ? subscribers : -1;
        if (m_videoChannelId.isEmpty()) {
            m_videoPage->setSubscribers(fallback);
        } else if (m_subscriberText.contains(m_videoChannelId)) {
            m_videoPage->setSubscribersText(m_subscriberText.value(m_videoChannelId));
        } else {
            m_videoPage->setSubscribers(-1);
            const QString channelId = m_videoChannelId;
            m_ytClient.channelVideos(channelId, {}, [this, channelId, fallback](ytmusic::ChannelPage page) {
                static const QRegularExpression words(QStringLiteral(R"(([\d.,]+\s*[KMB]?)\s*subscribers?)"),
                                                      QRegularExpression::CaseInsensitiveOption);
                const QRegularExpressionMatch m = words.match(page.about);
                if (m.hasMatch())
                    m_subscriberText.insert(channelId, m.captured(0).trimmed());
                if (m_videoChannelId != channelId)
                    return;
                if (m.hasMatch())
                    m_videoPage->setSubscribersText(m.captured(0).trimmed());
                else
                    m_videoPage->setSubscribers(fallback);
            });
        }
        // Its name, when mpv had none for it (a live stream has no uploader).
        const QString name = facts.mid(8).join(QLatin1Char('|')).trimmed();
        if (!name.isEmpty() && name != QLatin1String("NA"))
            m_videoPage->setChannelName(name);
        m_resolver.rememberChannel(id, name);   // the Discord card's too
        m_ratedId = id;
        m_videoPage->setRating(rating(id));
        showVideoChannel();
    };
    if (m_descriptions.contains(id)) {
        if (!m_preview || m_previewTab.id == id)
            show(m_descriptions.value(id));
        return;
    }
    if (m_describing == id)
        return;
    m_describing = id;
    auto *proc = new QProcess(this);
    // Python's own output encoding, so Turkish letters arrive as they are.
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    proc->setProcessEnvironment(env);
    connect(proc, &QProcess::finished, this, [this, proc, id, show] {
        proc->deleteLater();
        const QString text = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
        if (m_describing == id)
            m_describing.clear();
        const auto shown = [this, id] {
            const QString source = m_mpv.property("user-data/ghost/source").toString();
            const QString now = youtube::videoId(source.isEmpty() ? m_mpv.property("path").toString() : source);
            return m_preview ? m_previewTab.id == id : now == id;
        };
        // yt-dlp came back with nothing (YouTube or the line hiccuped): the
        // page had no channel picture, Follow, views or description, and
        // kept the nothing for the rest of the session (Batin, 2026-12-05,
        // the same call worked a minute later). Not kept; asked again a few
        // seconds on while the video is still the one shown, and again the
        // next time it is opened.
        if (!text.contains(QLatin1Char('|'))) {
            const QStringList said = QString::fromUtf8(proc->readAllStandardError()).trimmed().split(QLatin1Char('\n'));
            const int tries = ++m_describeTries[id];
            playLog(QStringLiteral("describe %1 failed (try %2, exit %3): %4")
                        .arg(id).arg(tries).arg(proc->exitCode()).arg(said.last().left(200)));
            if (tries <= 3)
                QTimer::singleShot(3000 * tries, this, [this, id, shown] {
                    if (shown())
                        describeVideo(id);
                });
            return;
        }
        m_describeTries.remove(id);
        m_descriptions.insert(id, text);
        if (shown())
            show(text);
    });
    proc->start(QFileInfo(findMpv()).absoluteDir().filePath("yt-dlp.exe"),
                {"--skip-download", "--no-playlist", "--no-warnings", "--encoding", "utf-8",
                 // First line: the first formats, where the storyboards are.
                 "--print", "%(formats.0:6)j",
                 // Second: each format's language, note and codecs, for dubs.
                 "--print", "%(formats.:.{language,format_note,vcodec,acodec})j",
                 "--print", "%(view_count)s|%(upload_date)s|%(channel_id)s|%(formats.:.height)l|%(channel_follower_count)s|"
                            "%(concurrent_view_count)s|%(live_status)s|%(release_timestamp,timestamp)s|%(channel)s",
                 "--print", "description",
                 QStringLiteral("https://www.youtube.com/watch?v=") + id});
}

void MainWindow::fillCurious(SongInfoDialog *dialog)
{
    // Each value asked of mpv; the rows are shown once all have answered.
    static const QList<QPair<QString, QString>> asked = {
        {"video-params/w", ""}, {"video-params/h", ""}, {"container-fps", ""}, {"estimated-vf-fps", ""},
        {"video-codec", ""}, {"hwdec-current", ""}, {"video-bitrate", ""}, {"audio-codec-name", ""},
        {"audio-params/samplerate", ""}, {"audio-params/channel-count", ""}, {"audio-bitrate", ""},
        {"demuxer-cache-duration", ""}, {"frame-drop-count", ""}, {"decoder-frame-drop-count", ""},
        {"file-format", ""}, {"current-ao", ""}, {"ytdl-format", ""}};
    QPointer<SongInfoDialog> alive(dialog);
    auto values = std::make_shared<QVariantMap>();
    auto left = std::make_shared<int>(asked.size());
    for (const auto &[name, unused] : asked) {
        m_mpv.get(name, [this, alive, values, left, name = name](const QVariant &v) {
            values->insert(name, v);
            if (--*left > 0 || !alive)
                return;
            const QVariantMap &m = *values;
            const auto kbps = [](const QVariant &bits) {
                return bits.isNull() ? QString() : QStringLiteral("%1 kbps").arg(qRound(bits.toDouble() / 1000));
            };
            QList<QPair<QString, QString>> rows;
            const auto add = [&rows](const QString &n, const QString &v) {
                if (!v.trimmed().isEmpty())
                    rows.append({n, v});
            };
            if (m.value("video-params/w").toInt() > 0) {
                const double fps = m.value("estimated-vf-fps").toDouble() > 0 ? m.value("estimated-vf-fps").toDouble()
                                                                             : m.value("container-fps").toDouble();
                add(T("Picture"), QStringLiteral("%1 x %2%3").arg(m.value("video-params/w").toInt()).arg(m.value("video-params/h").toInt())
                                   .arg(fps > 0 ? T(" at %1 fps").arg(fps, 0, 'f', fps < 30 && qRound(fps) != fps ? 2 : 0) : QString()));
                add(T("Video codec"), m.value("video-codec").toString());
                add(T("Video bitrate"), kbps(m.value("video-bitrate")));
                const QString hw = m.value("hwdec-current").toString();
                add(T("Decoding"), hw.isEmpty() || hw == QLatin1String("no") ? T("Processor (software)")
                                                                          : T("Graphics card (%1)").arg(hw));
                add(T("Frames dropped"), T("%1 shown late, %2 by the decoder")
                                          .arg(m.value("frame-drop-count").toInt()).arg(m.value("decoder-frame-drop-count").toInt()));
            }
            QString sound = m.value("audio-codec-name").toString();
            if (m.value("audio-params/samplerate").toInt() > 0)
                sound += QStringLiteral(", %1 kHz").arg(m.value("audio-params/samplerate").toDouble() / 1000.0, 0, 'g', 3);
            if (m.value("audio-params/channel-count").toInt() > 0)
                sound += m.value("audio-params/channel-count").toInt() == 2 ? T(", stereo")
                         : m.value("audio-params/channel-count").toInt() == 1 ? T(", mono")
                         : T(", %1 channels").arg(m.value("audio-params/channel-count").toInt());
            add(T("Sound"), sound);
            add(T("Sound bitrate"), kbps(m.value("audio-bitrate")));
            if (!m.value("demuxer-cache-duration").isNull())
                add(T("Loaded ahead"), T("%1 s").arg(m.value("demuxer-cache-duration").toDouble(), 0, 'f', 1));
            add(T("Container"), m.value("file-format").toString());
            add(T("Format asked"), m.value("ytdl-format").toString());
            add(T("Sound output"), m.value("current-ao").toString());
            alive->setCurious(rows);
        });
    }
}

void MainWindow::showSongInfo(const QString &target, const QString &title, const QString &artist, bool playing,
                              bool video)
{
    // Its own video if the entry names one, the one matched for its search
    // otherwise, or YouTube's first answer to the search.
    auto *dialog = new SongInfoDialog(title, artist, this);
    QPointer<SongInfoDialog> alive(dialog);
    if (video)
        dialog->setKicker(T("VIDEO"));
    if (playing && m_mpv.connected()) {
        // Kept up while open: what is loaded ahead and the dropped frames move.
        fillCurious(dialog);
        auto *tick = new QTimer(dialog);
        tick->setInterval(1000);
        connect(tick, &QTimer::timeout, dialog, [this, alive] { if (alive) fillCurious(alive); });
        tick->start();
    }
    const QString known = idForTarget(target);
    auto cover = [this, alive](const QString &id) {
        if (!alive || id.isEmpty())
            return;
        alive->setProperty("videoId", id);
        alive->setCover(m_covers.get(id, ThumbnailCache::Size::Card));
    };
    cover(known);
    // A picture not downloaded yet comes when it is.
    connect(&m_covers, &ThumbnailCache::ready, dialog, [this, alive](const QString &id) {
        if (alive && id == alive->property("videoId").toString())
            alive->setCover(m_covers.get(id, ThumbnailCache::Size::Card));
    });
    dialog->show();
    auto fill = [this, alive, known, cover](const QString &printed) {
        if (!alive)
            return;
        const songinfo::Facts facts = songinfo::parse(printed);
        alive->setFacts(facts);
        if (known.isEmpty())
            cover(facts.id);
    };
    const QString query = youtube::searchQuery(target);
    const QString url = !known.isEmpty() ? QStringLiteral("https://www.youtube.com/watch?v=") + known
                        : !query.isEmpty() ? QStringLiteral("ytsearch1:") + query
                                           : target;
    fetchSongInfo(known.isEmpty() ? target : known, url, [fill, alive](const QString &printed) {
        if (printed.isEmpty()) {
            if (alive)
                alive->setFailed();
            return;
        }
        fill(printed);
    });
}

void MainWindow::fetchSongInfo(const QString &key, const QString &url, std::function<void(const QString &)> done)
{
    // One yt-dlp call per song and session; what it printed is kept, empty
    // when it failed (and then asked again next time).
    if (m_songInfo.contains(key)) {
        done(m_songInfo.value(key));
        return;
    }
    auto *proc = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    proc->setProcessEnvironment(env);
    connect(proc, &QProcess::finished, this, [this, proc, key, done] {
        proc->deleteLater();
        const QString printed = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
        if (!printed.isEmpty())
            m_songInfo.insert(key, printed);
        done(printed);
    });
    proc->start(QFileInfo(findMpv()).absoluteDir().filePath("yt-dlp.exe"), songinfo::ytDlpArguments(url));
}

// -- the now playing view ----------------------------------------------------------

void MainWindow::updatePanelVisibility()
{
    if (!m_panel)
        return;
    const bool playing = m_mpv.connected() && !m_mpv.property("path").toString().isEmpty();
    // Not over a video: its page has the list at its side already.
    const bool was = m_panel->isVisible();
    const bool queueWas = m_queuePanel->isVisible();
    // The music side's: on the YouTube side the island leads back to what
    // plays (Batin, 2026-11-20).
    m_rightStack->setCurrentWidget(m_queueOpen ? static_cast<QWidget *>(m_queuePanel) : m_panel);
    // Detached (a video waits on the YouTube side), the view shows the song
    // waiting in the bar, so there is one only if a song waits.
    const bool waiting = !m_nowPlaying->detached() || !QSettings().value("resume/title").toString().isEmpty();
    m_rightPane->setVisible(m_panelOpen && playing && waiting && !m_youtubeLayout && m_pages->currentWidget() != m_videoPage && !m_videoFull && panelFits());
    m_nowPlaying->setPanelOpen(m_panelOpen && !m_queueOpen);
    m_nowPlaying->setQueueOpen(m_panelOpen && m_queueOpen);
    if ((m_panel->isVisible() && !was) || (m_queuePanel->isVisible() && !queueWas))
        m_panelSoon.start();   // filled again once it is back
}

bool MainWindow::panelFits() const
{
    // In a window too narrow for the page beside it the view is left out
    // (still open, it comes back as the window widens): squeezed in, its
    // right side and its close button were past the window's edge.
    const qreal z = theme::zoom();
    const int library = m_libraryWanted >= 0 ? m_libraryWanted : m_split->sizes().value(0);
    return width() - 32 - library - qRound(340 * z) >= qRound(380 * z);
}

void MainWindow::refreshPanel()
{
    // "Loading the video..." ends when the video is there, even if the word
    // that it came was missed.
    if (m_findingVideo && songVideo() && !panelVideo())
        m_findingVideo = false;
    if (m_findingMini && panelVideo())
        m_findingMini = false;
    // A video list (a YouTuber, not a song): no lyrics, a channel.
    const bool videoPlaying = m_mpv.connected() && !m_mpv.property("path").toString().isEmpty() &&
                              !m_mpv.property("user-data/ghost/audio").toBool();
    m_nowPlaying->setLyricsShown(!videoPlaying);
    m_panel->setChannelMode(videoPlaying);
    updateMedia();
    updatePanelVisibility();
    if (m_queuePanel->isVisible())
        refreshQueue();
    if (!m_panel->isVisible())
        return;
    // A video plays on the YouTube side while the music side shows: the view
    // is the music's, the song waiting in the bar, never the video (Batin,
    // 2026-12-18: "Spotify stays Spotify, YouTube stays YouTube").
    if (m_nowPlaying->detached()) {
        QSettings settings;
        const QString waitingList = settings.value("resume/list").toString();
        const QString waitingId = settings.value("resume/id").toString();
        const QString waitingArtist = settings.value("resume/artist").toString();
        m_panel->setChannelMode(false);
        m_panel->setList(waitingList.isEmpty() ? QString() : Playlist::peek(waitingList).name);
        m_panel->setSong(settings.value("resume/title").toString(), waitingArtist);
        m_panel->setCover(m_covers.get(waitingId, ThumbnailCache::Size::Hero));
        m_panel->setVideoState(false, false, false, false, false);
        m_panel->setCoverAspect(1.0);
        m_panel->setLyrics(Lyrics(), false);
        m_panel->setNext(QString(), QString(), QPixmap());
        if (!waitingId.isEmpty() && waitingId != m_panelFacts) {
            m_panelFacts = waitingId;
            m_panelChannel.clear();
            m_panelChannelId.clear();
            updateFollowButton();
            m_panel->setCredits({}, false);
            m_panel->setArtist(nullptr);
            fetchSongInfo(waitingId, QStringLiteral("https://www.youtube.com/watch?v=") + waitingId,
                          [this, waitingId, waitingArtist](const QString &printed) {
                if (waitingId != m_panelFacts)
                    return;
                const songinfo::Facts facts = songinfo::parse(printed);
                m_panel->setCredits(facts.credits, true);
                m_panelChannelId = facts.channelId;
                m_panelChannelName = waitingArtist;
                updateFollowButton();
                m_panelChannel = ArtistLookup::keyFor(waitingArtist.isEmpty() ? facts.channelId : waitingArtist);
                m_panel->setArtist(m_artists.known(m_panelChannel));
                m_artists.fetch(waitingArtist, facts.channelId);
            });
        }
        return;
    }
    const QString path = m_mpv.property("path").toString();
    const QString list = playingListPath();
    m_panel->setList(list.isEmpty() ? QString() : Playlist::peek(list).name);
    const auto [artist, track] = playingSong();
    m_panel->setSong(track.isEmpty() ? m_mpv.property("media-title").toString() : track, artist);
    QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
    if (id.isEmpty())
        id = idForTarget(path);
    m_panel->setCover(m_covers.get(id, ThumbnailCache::Size::Hero));
    const bool mini = panelVideo();
    m_panel->setVideoState(m_mpv.property("user-data/ghost/audio").toBool(), songVideo() && !mini, m_findingVideo,
                           mini, m_findingMini);
    // The picture's shape while the video plays in the cover's place.
    const double aspect = m_mpv.property("video-params/aspect").toDouble();
    m_panel->setCoverAspect(mini || m_findingMini ? (aspect > 0.5 && aspect < 2.6 ? aspect : 16.0 / 9.0) : 1.0);
    m_panel->setPosition(m_mpv.property("time-pos").toDouble());

    // Credits and the artist, once per video.
    if (!id.isEmpty() && id != m_panelFacts) {
        m_panelFacts = id;
        m_panelChannel.clear();
        m_panelChannelId.clear();
        updateFollowButton();
        m_panel->setCredits({}, false);
        m_panel->setArtist(nullptr);
        fetchSongInfo(id, QStringLiteral("https://www.youtube.com/watch?v=") + id, [this, id](const QString &printed) {
            if (id != m_panelFacts)
                return;
            const songinfo::Facts facts = songinfo::parse(printed);
            m_panel->setCredits(facts.credits, true);
            // A YouTube video (not a song) is about its channel, as the card
            // says: MusicCat's "Lady Gaga - Paparazzi (Lyrics)" showed Lady
            // Gaga under "About the channel" (Batin, 2026-11-20). A song,
            // or a song's video, keeps its artist.
            const bool youtubeVideo = !m_mpv.property("user-data/ghost/audio").toBool();
            const QString artist = youtubeVideo ? QString() : playingSong().first;
            m_panelChannelId = facts.channelId;
            m_panelChannelName = artist.isEmpty() ? m_mpv.property("metadata/by-key/uploader").toString() : artist;
            updateFollowButton();
            m_panelChannel = ArtistLookup::keyFor(artist.isEmpty() ? facts.channelId : artist);
            m_panel->setArtist(m_artists.known(m_panelChannel));
            m_artists.fetch(artist, facts.channelId);
        });
    }

    // What plays next: the next entry of mpv's list, with the name the list
    // gives it.
    const QVariantList entries = m_mpv.property("playlist").toList();
    const int pos = m_mpv.property("playlist-pos").toInt();
    if (pos >= 0 && pos + 1 < entries.size()) {
        const QVariantMap next = entries[pos + 1].toMap();
        const QString target = next.value("filename").toString();
        QString nextTitle = next.value("title").toString();
        if (nextTitle.isEmpty())
            nextTitle = addedTitle(target);   // queue, Autoplay, a lone video's suggestions
        auto [nextTrack, nextArtist] = splitTitle(nextTitle);
        if (nextTrack.isEmpty())
            nextTrack = target;
        m_panel->setNext(nextTrack, nextArtist, m_covers.get(idForTarget(target), ThumbnailCache::Size::Card));
    } else {
        m_panel->setNext(QString(), QString(), QPixmap());
    }
}

QPixmap MainWindow::customAvatar() const
{
    return QPixmap(dataFile(QStringLiteral("profile-picture.png")));
}

void MainWindow::updateMedia()
{
    if (!m_media)
        return;
    const QString path = m_mpv.connected() ? m_mpv.property("path").toString() : QString();
    m_media->setActive(!path.isEmpty());
    if (path.isEmpty()) {
        m_mediaShown.clear();
        return;
    }
    m_media->setPlaying(!m_mpv.property("pause").toBool());
    const bool video = !m_mpv.property("user-data/ghost/audio").toBool();
    QString title, artist, list;
    if (video) {
        title = m_mpv.property("media-title").toString();
        artist = m_mpv.property("metadata/by-key/uploader").toString();
    } else {
        const auto [a, t] = playingSong();
        title = t.isEmpty() ? m_mpv.property("media-title").toString() : t;
        artist = a;
        const QString listPath = playingListPath();
        list = listPath.isEmpty() ? QString() : Playlist::peek(listPath).name;
    }
    QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
    if (id.isEmpty())
        id = idForTarget(path);
    const QPixmap cover = m_covers.get(id, ThumbnailCache::Size::Hero);
    // Given again only when it changed (a cover is a PNG each time).
    const QString shown = title + QLatin1Char('|') + artist + QLatin1Char('|') + list + QLatin1Char('|') + id +
                          (cover.isNull() ? QStringLiteral("|-") : QStringLiteral("|c"));
    if (shown != m_mediaShown) {
        m_mediaShown = shown;
        m_media->setInfo(title, artist, list, cover.toImage(), video);
    }
    if (video) {
        const QString vid = playingVideoItem().id;
        bool kept = false;
        for (const ytmusic::Item &w : watchLater())
            kept = kept || w.id == vid;
        m_media->setKept(kept, true, !vid.isEmpty());
    } else {
        m_media->setKept(m_nowPlaying->isLiked && m_nowPlaying->isLiked(), false,
                         m_nowPlaying->canLike && m_nowPlaying->canLike());
    }
}

void MainWindow::setQueueOpen(bool open)
{
    // As Spotify's queue button: opens the pane on the queue, or closes it.
    m_queueOpen = open;
    m_panelOpen = open;
    QSettings().setValue("panel/queue", open);
    QSettings().setValue("panel/open", open);
    updatePanelVisibility();
    if (open) {
        refreshQueue();
        if (!panelFits())
            toast(T("Make the window wider to see the queue"));
    }
}

void MainWindow::refreshQueue()
{
    if (!m_queuePanel || !m_queuePanel->isVisible())
        return;
    using Row = QueuePanel::Row;
    const auto header = [](const QString &title, const QString &button = QString()) {
        Row r;
        r.kind = Row::Header;
        r.title = title;
        r.artist = button;
        return r;
    };
    QList<Row> rows;
    if (m_queuePanel->recentShown()) {
        // The listening history, newest first: what Settings > Privacy keeps.
        const QList<ListeningStats::Entry> history = m_stats.history();
        QSet<QString> seen;   // each once, where it last played (a video watched five times was five rows)
        for (int i = 0; i < history.size() && rows.size() < 50; ++i) {
            const ListeningStats::Entry &e = history[i];
            // Songs only: the queue is the music side's, and a video in it
            // looked out of place among them (Batin, 2026-12-05).
            if (e.video)
                continue;
            const QString key = e.id.isEmpty() ? e.artist + QLatin1Char('|') + e.title : e.id;
            if (seen.contains(key))
                continue;
            seen.insert(key);
            Row r;
            r.title = e.title;
            r.artist = e.artist;
            r.index = i;
            r.cover = m_covers.get(e.id, ThumbnailCache::Size::Card);
            rows << r;
        }
        if (rows.isEmpty())
            rows << header(ListeningStats::keepsHistory() ? T("Nothing played yet")
                                                          : T("History is off (Settings > Privacy)"));
        m_queuePanel->setRecent(rows);
        return;
    }
    const QVariantList entries = m_mpv.property("playlist").toList();
    const int pos = m_mpv.property("playlist-pos").toInt();
    const auto song = [this, &entries, pos](int i) {
        const QVariantMap e = entries[i].toMap();
        const QString target = e.value("filename").toString();
        QString title = e.value("title").toString();
        if (title.isEmpty())
            title = addedTitle(target);
        auto [track, artist] = splitTitle(title);
        if (i == pos) {
            // The playing one as the bar names it (mpv's own title for a video).
            const auto [playingArtist, playingTrack] = playingSong();
            track = playingTrack.isEmpty() ? m_mpv.property("media-title").toString() : playingTrack;
            artist = playingArtist;
        }
        Row r;
        r.title = track.isEmpty() ? target : track;
        r.artist = artist;
        r.index = i;
        r.playing = i == pos;
        r.id = e.value("id").toLongLong();
        r.queued = m_queueIds.contains(r.id);
        r.suggested = !r.queued && m_autoplayTitles.contains(target);
        r.cover = m_covers.get(idForTarget(target), ThumbnailCache::Size::Card);
        return r;
    };
    if (pos >= 0 && pos < entries.size()) {
        // Songs only: a video list's rest is its channel's or YouTube's.
        const bool songs = m_mpv.property("user-data/ghost/audio").toBool() && pos + 1 < entries.size();
        rows << header(T("Now playing"), songs ? T("Save as playlist") : QString());
        rows << song(pos);
    }
    QList<Row> queued, rest;
    for (int i = qMax(0, pos + 1); i < entries.size(); ++i) {
        const bool inQueue = m_queueIds.contains(entries[i].toMap().value("id").toLongLong());
        if (inQueue)
            queued << song(i);
        else if (rest.size() < 50)   // a thousand-song list: the next fifty, as Spotify shows
            rest << song(i);
    }
    if (!queued.isEmpty()) {
        rows << header(T("Next in queue"), T("Clear queue"));
        rows.last().queued = true;   // a drop below it queues the song
        rows << queued;
    }
    if (!rest.isEmpty()) {
        const QString list = playingListPath();
        const QString name = list.isEmpty() ? QString() : Playlist::peek(list).name;
        rows << header(name.isEmpty() ? T("Next up") : T("Next from: ") + name);
        rows << rest;
    }
    if (rows.isEmpty())
        rows << header(T("Nothing is playing"));
    m_queuePanel->setQueue(rows);
}

bool MainWindow::songVideo() const
{
    return m_mpv.connected() && m_mpv.property("user-data/ghost/video-on").toBool();
}

bool MainWindow::panelVideo() const
{
    return songVideo() && m_mpv.property("user-data/ghost/video-panel").toBool();
}

void MainWindow::setPanelVideo(bool on)
{
    // ghost.lua plays the entry named in video-once as its video and forgets
    // it at the next song. Starts again at the same second, as the switch.
    if (!m_mpv.connected() || on == panelVideo())
        return;
    if (on) {
        QString format = mpvconf::value("ytdl-format");
        if (format.isEmpty())
            format = QStringLiteral("bestvideo[height<=?1080]+bestaudio/best");
        m_mpv.setProperty("user-data/ghost/video-format", format);
        m_findingMini = true;
        m_miniPath = m_mpv.property("path").toString();
        // Not found in time, or another song came first: the button is the
        // button again rather than "Loading the video..." for good.
        QTimer::singleShot(30000, this, [this, path = m_miniPath] {
            if (m_findingMini && m_miniPath == path) {
                m_findingMini = false;
                refreshPanel();
            }
        });
    }
    // ghost.lua names the entry from mpv's own path and replays it at the
    // same second.
    armStartReset(m_mpv.property("playlist-pos").toInt());
    m_mpv.command({"script-message", "ghost-video-once", on ? "yes" : "no"});
    refreshPanel();
    schedulePlace();
}

void MainWindow::setSongVideo(bool on)
{
    // The whole list turns to videos from this song on, until "Switch to
    // audio" or another list: ghost.lua plays each song as its video,
    // songmatch.lua finds it on YouTube. This song starts again at the same
    // second.
    if (!m_mpv.connected() || on == (songVideo() && !panelVideo()))
        return;
    if (on && panelVideo()) {
        // Already a video in the view: the list goes on as videos from here,
        // on the video page, with nothing to load again.
        m_mpv.setProperty("user-data/ghost/video-mode", true);
        m_mpv.setProperty("user-data/ghost/video-panel", false);
        m_mpv.setProperty("user-data/ghost/video-once", QString());   // or "Switch to audio" would keep it
        showVideoPage();
        refreshPanel();
        return;
    }
    if (on) {
        QString format = mpvconf::value("ytdl-format");
        if (format.isEmpty())
            format = QStringLiteral("bestvideo[height<=?1080]+bestaudio/best");
        m_mpv.setProperty("user-data/ghost/video-format", format);
        m_findingVideo = true;
        m_wantVideoPage = true;
    }
    m_mpv.setProperty("user-data/ghost/video-mode", on);
    m_mpv.setProperty("user-data/ghost/video-once", QString());
    m_mpv.setProperty("start", QString::number(m_mpv.property("time-pos").toDouble(), 'f', 1));
    armStartReset(m_mpv.property("playlist-pos").toInt());
    m_mpv.command({"playlist-play-index", m_mpv.property("playlist-pos").toInt()});
    refreshPanel();
}

void MainWindow::songVideoChanged()
{
    schedulePlace();
    m_findingVideo = false;
    m_findingMini = false;
    m_videoPage->setSongVideo(songVideo() && !panelVideo());
    if (songVideo()) {
        // Inside the app the video opens on its page; in mpv's own window,
        // there.
        if (m_wantVideoPage && m_mpvEmbedded)
            showVideoPage();
        m_wantVideoPage = false;
        return;
    }
    // Back to songs: off the video page.
    if (m_pages->currentWidget() == m_videoPage && m_mpv.property("user-data/ghost/audio").toBool()) {
        setVideoFullScreen(false);
        QWidget *back = m_beforeVideo && m_beforeVideo != m_videoPage ? m_beforeVideo.data() : nullptr;
        if (back)
            m_pages->setCurrentWidget(back);
        else
            showHome();
    }
}

void MainWindow::setVideoFullScreen(bool full)
{
    // Only the picture, the whole screen; Esc or F comes back.
    if (full == m_videoFull)
        return;
    m_videoFull = full;
    m_fullSettled = false;
    startSurfaceDrag();   // the frame on screen now, before anything moves
    // The library's width is kept: hidden, the panel reads as narrowed and
    // would come back in its covers-only form.
    if (full) {
        m_libraryWidthBeforeFull = m_split->sizes().value(0);
        m_compactBeforeFull = m_compact;
    }
    m_topBar->setVisible(!full);
    updatePanelVisibility();
    m_split->widget(0)->setVisible(!full);
    schedulePlace();
    // No gap around the picture either.
    if (auto *body = centralWidget()->layout()->itemAt(1)->layout())
        body->setContentsMargins(full ? 0 : 8, 0, full ? 0 : 8, 0);
    m_videoPage->setFullScreen(full);
    if (!full && m_fullFromPanel) {
        m_fullFromPanel = false;
        // It was watched small (the corner player, or the now playing
        // view): small again. The way through the video page had reset this,
        // and the picture went away (2026-11-11).
        m_miniAsked = true;
        m_miniClosed = false;
        m_pictureAway = false;
        QWidget *back = m_beforeVideo && m_beforeVideo != m_videoPage ? m_beforeVideo.data() : nullptr;
        if (back)
            m_pages->setCurrentWidget(back);
        else
            showHome();
    }
    if (!full)
        // Once the window has settled back into its size: each resize on the
        // way out of full screen squeezed the panel again. Put back on every
        // resize for a moment, and once more after it.
        m_restoreLibraryUntil.start();
        QTimer::singleShot(150, this, &MainWindow::restoreLibraryWidth);
        QTimer::singleShot(600, this, &MainWindow::restoreLibraryWidth);
    // Full screen, Windows 11's round corners and 1 px border would show the
    // desktop at the screen's edges.
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    const int corners = full ? 1 : 2;   // DWMWA_WINDOW_CORNER_PREFERENCE: none, round
    DwmSetWindowAttribute(hwnd, 33, &corners, sizeof(corners));
    const COLORREF border = full ? 0xFFFFFFFE : 0xFFFFFFFF;   // DWMWA_BORDER_COLOR: none, the default
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));
    // The taskbar is told, so it stays behind.
    ITaskbarList2 *bar = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&bar)))) {
        if (SUCCEEDED(bar->HrInit()))
            bar->MarkFullscreenWindow(hwnd, full);
        bar->Release();
    }
    if (full) {
        m_wasMaximized = isMaximized();
        if (m_wasMaximized) {
            // On the way out Qt puts the window at its normal size and only
            // then maximises it: two frames of a small window with the
            // desktop around it (filmed). Its normal size is made the whole
            // work area meanwhile, and the real one put back after.
            WINDOWPLACEMENT wp{sizeof(wp)};
            MONITORINFO screen{sizeof(screen)}, primary{sizeof(primary)};
            if (GetWindowPlacement(hwnd, &wp) &&
                GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &screen) &&
                GetMonitorInfo(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &primary)) {
                m_normalPlace = QRect(QPoint(wp.rcNormalPosition.left, wp.rcNormalPosition.top),
                                      QPoint(wp.rcNormalPosition.right - 1, wp.rcNormalPosition.bottom - 1));
                // Placements are in work area coordinates (the primary's).
                OffsetRect(&screen.rcWork, -primary.rcWork.left, -primary.rcWork.top);
                wp.rcNormalPosition = screen.rcWork;
                SetWindowPlacement(hwnd, &wp);
            }
        }
        showFullScreen();
        QTimer::singleShot(400, this, [this] { m_fullSettled = m_videoFull; });
        m_videoPage->setFocus();
    } else if (m_wasMaximized) {
        // Straight back to maximised: through showNormal() the window stood
        // two frames at its normal size, the desktop showing around it
        // (filmed).
        setWindowState(Qt::WindowMaximized);
        WINDOWPLACEMENT wp{sizeof(wp)};
        if (m_normalPlace.isValid() && GetWindowPlacement(hwnd, &wp)) {
            wp.rcNormalPosition = {m_normalPlace.left(), m_normalPlace.top(), m_normalPlace.right() + 1, m_normalPlace.bottom() + 1};
            SetWindowPlacement(hwnd, &wp);   // still maximised: nothing moves
        }
        m_normalPlace = QRect();
        m_normalTold = QRect();   // that was the work area
    } else {
        showNormal();
    }
}

void MainWindow::closeExtraPlayers(bool all)
{
    // mpv processes this app started that are not the one it talks to (or,
    // closing with no window, every one of them): ended, so none plays on
    // where nobody can see or stop it. Each is checked to still be mpv.exe,
    // since Windows reuses process ids.
    const qint64 ours = m_mpv.property("pid").toLongLong();
    if (!all && ours <= 0) {
        // mpv has not said which process it is yet (on a first start it can
        // be busy opening the first song for seconds): the one just started
        // was taken for a stray and ended, and the first Play did nothing.
        if (m_mpv.connected())
            QTimer::singleShot(1500, this, [this] { closeExtraPlayers(false); });
        return;
    }
    QList<qint64> keep;
    for (qint64 pid : std::as_const(m_launchedPids)) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
        if (!h)
            continue;   // gone already
        wchar_t name[MAX_PATH];
        DWORD size = MAX_PATH;
        DWORD code = 0;
        const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
        const bool isMpv = QueryFullProcessImageNameW(h, 0, name, &size) &&
                           QString::fromWCharArray(name, int(size)).endsWith(QStringLiteral("mpv.exe"), Qt::CaseInsensitive);
        if (alive && isMpv) {
            if (all || pid != ours) {
                playLog(QStringLiteral("closing mpv %1 (talking to %2)").arg(pid).arg(ours));
                TerminateProcess(h, 0);
            }
            else
                keep << pid;
        }
        CloseHandle(h);
    }
    m_launchedPids = keep;
}

void MainWindow::rememberPlayed(const QString &path)
{
    if (m_private)
        return;   // it put the list first on Home and in the library
    // What was played from a search is not a list of the library.
    if (QDir::cleanPath(QFileInfo(path).absolutePath()).compare(foundFolder(), Qt::CaseInsensitive) == 0)
        return;
    QSettings settings;
    QStringList played = settings.value("recent/played").toStringList();
    played.removeAll(path);
    played.prepend(path);
    settings.setValue("recent/played", played.mid(0, 20));

    // The list just played goes to the top of the library, as Spotify's
    // Recents does, and its folder to the top with it; pinned ones stay
    // above. The level's whole order is written, so a list never placed
    // (just added) no longer sits above it.
    const QString key = QFileInfo(path).fileName();
    QString folder;
    for (const Playlist &p : m_library.playlists())
        if (QFileInfo(p.path).fileName() == key)
            folder = p.folder;
    const auto toFront = [this, &settings](const QString &level, const QString &front) {
        QStringList keys;
        if (level.isEmpty()) {
            for (const QString &f : m_library.subfolders())
                keys << QStringLiteral("folder:") + f;
            for (const Playlist &p : m_library.playlists())
                if (p.folder.isEmpty())
                    keys << QFileInfo(p.path).fileName();
        } else {
            for (const Playlist &p : m_library.playlists())
                if (p.folder == level)
                    keys << QFileInfo(p.path).fileName();
        }
        if (!keys.contains(front))
            return;
        const QStringList pinned = settings.value("library/pinned").toStringList();
        QStringList order;
        for (const QString &k : arranged(keys, level))
            if (!pinned.contains(k) && k != front)
                order << k;
        order.prepend(front);
        settings.setValue("library/order/" + (level.isEmpty() ? QStringLiteral("_top") : level), order);
    };
    toFront(folder, key);
    if (!folder.isEmpty())
        toFront(QString(), QStringLiteral("folder:") + folder);
    QTimer::singleShot(0, this, &MainWindow::refill);
}

void MainWindow::importFiles(const QStringList &paths)
{
    QString last;
    for (const QString &path : paths) {
        if (!path.endsWith(".m3u", Qt::CaseInsensitive) && !path.endsWith(".m3u8", Qt::CaseInsensitive))
            continue;
        const QString moved = m_library.importFile(path);
        if (!moved.isEmpty())
            last = moved;
    }
    if (last.isEmpty())
        return;
    m_library.rescan();
    refill();
    const auto &all = m_library.playlists();
    for (int i = 0; i < all.size(); ++i)
        if (all[i].path.compare(last, Qt::CaseInsensitive) == 0)
            openPlaylist(i);
    bringToFront();
}

void MainWindow::bringToFront()
{
    // Back as it was left: from the tray, from the taskbar, maximised or not.
    // showNormal() would also take a maximised window down to its normal size.
    show();
    if (isMinimized())
        ShowWindow(reinterpret_cast<HWND>(winId()), SW_RESTORE);
    raise();
    activateWindow();
}

void MainWindow::showMinimizedAtStartup()
{
    // Left maximised, opened minimised at sign-in: Qt called the window
    // maximised but never told Windows, which brought it back from the
    // taskbar at its normal size. The two disagreed from then on: a gap at
    // the screen's edge, no snapping to the top, FancyZones not seeing it.
    const bool maximized = isMaximized();
    showMinimized();
    HWND hwnd = reinterpret_cast<HWND>(winId());
    WINDOWPLACEMENT wp{sizeof(wp)};
    if (maximized && GetWindowPlacement(hwnd, &wp)) {
        wp.flags |= WPF_RESTORETOMAXIMIZED;
        wp.showCmd = SW_SHOWMINNOACTIVE;
        SetWindowPlacement(hwnd, &wp);
    }
    keepFrameStyle();
}

void MainWindow::keepFrameStyle()
{
    // The frame bits make Windows treat the frameless window as a window:
    // snapping, maximising by dragging to the top, FancyZones. Full screen
    // goes without them on purpose.
    if (windowState() & Qt::WindowFullScreen)
        return;
    HWND hwnd = reinterpret_cast<HWND>(winId());
    const LONG want = WS_THICKFRAME | WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    const LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    if ((style & want) != want) {
        SetWindowLongW(hwnd, GWL_STYLE, style | want);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void MainWindow::addFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, T("Add a folder with playlists"));
    if (folder.isEmpty())
        return;
    m_library.addFolder(folder);
    rescan();
}

QString MainWindow::foundFolder()
{
    return QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/search"));
}

void MainWindow::runSearch()
{
    const QString text = m_search->text().trimmed();
    if (text.isEmpty() && m_searchPage->youTubeMode() && m_pages->currentWidget() == m_searchPage) {
        // Emptied in YouTube mode: its home again.
        m_searchPage->setQuery(QString());
        m_searchPage->showYouTubeHome();
        markYouTubeMenu(0);
        return;
    }
    if (text.isEmpty()) {
        // Emptied: back where the search started from.
        if (m_pages->currentWidget() == m_searchPage)
            m_pages->setCurrentWidget(m_beforeSearch ? m_beforeSearch : m_pages->widget(0));
        m_searchPage->setQuery(QString());
        return;
    }
    if (m_pages->currentWidget() != m_searchPage) {
        QWidget *now = m_pages->currentWidget();
        // The video page keeps its own way back; the search returns home then.
        m_beforeSearch = now == m_videoPage || now == m_lyricsView ? m_pages->widget(0) : now;
        if (now == m_lyricsView)
            m_beforeLyrics = nullptr;
    }
    m_searchPage->setQuery(text);
    m_pages->setCurrentWidget(m_searchPage);
    SearchPopup::remember(text);
    markYouTubeMenu(kYtSearch);
}

void MainWindow::openSearch()
{
    // The middle box when that is chosen; else the top one.
    if (!QSettings().value("search/middle", false).toBool()) {
        m_search->setFocus();
        m_search->selectAll();
        return;
    }
    openSearchPopup();
}

void MainWindow::openSearchPopup()
{
    if (!m_searchPopup) {
        m_searchPopup = new SearchPopup(this);
        m_searchPopup->onSearch = [this](const QString &text) {
            {
                const QSignalBlocker quiet(m_search);
                m_search->setText(text);
            }
            m_searchTimer.stop();
            runSearch();
        };
        // The video's controls and click catcher are windows of their own
        // over the picture, raised as the mouse moves there; while the box
        // is open they would come up over it, so they wait until it closes.
        m_searchPopup->onShown = [this](bool shown) {
            if (shown) {
                m_videoPage->controls()->hide();
                m_videoPage->corners()->hide();
            } else {
                placeSurface();
            }
        };
    }
    m_searchPopup->open(m_search->text(), m_youtubeLayout ? T("Search YouTube")
                                                          : T("What do you want to play?"));
}

void MainWindow::setSearchMiddle(bool middle)
{
    m_search->setVisible(!middle);
    m_searchButton->setVisible(middle);
}

void MainWindow::playFound(const QVector<ytmusic::Item> &items, const QString &name, int start, bool shuffle, bool audio)
{
    // A list file of its own in the app's cache, as the bot writes them, so
    // mpv, the scripts and "pick up where you left off" treat it as any
    // other. A file per list: one being played is never rewritten under it.
    const QString dir = foundFolder();
    QDir().mkpath(dir);
    QByteArray body = "#EXTM3U\r\n";
    if (audio)
        body += "#GHOST_AUDIO\r\n";
    body += QStringLiteral("#PLAYLIST:%1\r\n").arg(name).toUtf8();
    for (const ytmusic::Item &it : items) {
        noteItem(it);
        body += QStringLiteral("#EXTINF:-1, %1\r\n%2\r\n").arg(it.lineTitle(), it.target()).toUtf8();
    }
    const QString path = dir + '/' + QString::fromLatin1(QCryptographicHash::hash(body, QCryptographicHash::Sha1).toHex().left(16)) + QStringLiteral(".m3u");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(body) != body.size()) {
        toast(T("Couldn't start it: the search list couldn't be written."));
        return;
    }
    file.close();
    // The newest 30 are kept (one may be what plays, or what resumes later).
    QFileInfoList old = QDir(dir).entryInfoList({"*.m3u"}, QDir::Files, QDir::Time);
    for (int i = 30; i < old.size(); ++i)
        QFile::remove(old[i].absoluteFilePath());
    play(path, shuffle, qBound(0, start, int(items.size()) - 1));
}

void MainWindow::saveFound(const QString &name, const QVector<ytmusic::Item> &items)
{
    // A radio kept from a search is marked so: it wears the radio page's
    // ghost cover (drawn, not a picture file) until Change cover... gives it
    // one, and keeps it renamed (Batın, 2026-11-11).
    const bool radio = name.startsWith(QStringLiteral("Ghost Engine Radio #"));
    const QString path = m_library.createPlaylist(name, QString(), radio);
    if (path.isEmpty()) {
        ghost::Box::warning(this, T("Save to library"), T("The playlist couldn't be made."));
        return;
    }
    QVector<PlaylistEntry> entries;
    for (const ytmusic::Item &it : items)
        entries << PlaylistEntry{it.lineTitle(), it.target(), {}};
    if (!Playlist::append(path, entries)) {
        ghost::Box::warning(this, T("Save to library"), T("The playlist file couldn't be written."));
        return;
    }
    toast(T("Saved to your library: %1").arg(name));
    m_searchPage->markSaved();
    reopenAfter(path);
}

void MainWindow::foundMenu(const QVector<ytmusic::Item> &items, const QPoint &global)
{
    if (items.isEmpty())
        return;
    const bool videos = items.first().kind == ytmusic::Kind::Video;
    FadingMenu menu(this);
    menu.addAction(items.size() > 1 ? T("Play these %1").arg(items.size()) : T("Play"), this,
                   [this, items, videos] {
                       m_startSeconds = videos ? keptSecond(items.first().id) : 0;
                       playFound(items, items.size() > 1 ? T("Search: %1").arg(m_searchPage->query()) : items.first().title, 0, false, !videos); });
    if (items.size() == 1 && videos && !items.first().id.isEmpty()) {
        const ytmusic::Item it = items.first();
        menu.addAction(T("Open in new tab"), this, [this, it] {
            openInTab(VideoTab{it.target(), it.id, it.title, it.artist, QString(), 0});
        });
    }
    if (items.size() == 1 && !videos)
        menu.addAction(T("Play with its radio"), this, [this, items] { m_searchPage->playRadio(items.first()); });
    if (items.size() == 1 && !videos && !items.first().artist.isEmpty())
        menu.addAction(T("Go to artist"), this, [this, artist = items.first().artist] { goToArtist(artist); });
    if (items.size() == 1 && !videos && !items.first().id.isEmpty())
        menu.addAction(T("Show on my profile"), this, [this, it = items.first()] {
            setProfileSong(it.target(), it.title, it.artist, QString());
        });
    {
        // Videos too (Batin, 2026-11-20): after what plays, as a song.
        QVector<PlaylistEntry> picked;
        for (const ytmusic::Item &it : items)
            picked << PlaylistEntry{it.lineTitle(), it.target(), {}};
        menu.addAction(T("Add to queue"), this, [this, picked] { queueSongs(picked, false); });
        menu.addAction(T("Play next"), this, [this, picked] { queueSongs(picked, true); });
        if (picked.size() == 1 && items.first().kind == ytmusic::Kind::Song)
            neverAction(&menu, picked.first().target, picked.first().title);
    }
    if (items.size() == 1 && !items.first().id.isEmpty() && items.first().kind != ytmusic::Kind::Playlist) {
        const QString id = items.first().id;
        menu.addAction(videos ? T("Copy video link") : T("Copy song link"), this, [this, id, videos] { copyLink(id, !videos); });
    }
    if (videos) {
        bool allKept = true;
        QSet<QString> kept;
        for (const ytmusic::Item &it : watchLater())
            kept.insert(it.id);
        for (const ytmusic::Item &it : items)
            allKept = allKept && kept.contains(it.id);
        menu.addAction(allKept ? T("Remove from Watch later") : T("Save to Watch later"), this,
                       [this, items, allKept] { setWatchLater(items, !allKept); });
    }
    if (items.size() == 1 && videos && rating(items.first().id) == 1)
        menu.addAction(T("Remove from Liked videos"), this, [this, id = items.first().id] { unlikeVideo(id); });
    if (items.size() == 1 && videos && !items.first().channelId.isEmpty()) {
        const ytmusic::Item it = items.first();
        menu.addAction(T("Go to %1").arg(it.artist.isEmpty() ? T("the channel") : it.artist), this,
                       [this, it] {
            showYouTube();
            markYouTubeMenu(-1, -1, it.channelId);
            m_searchPage->showChannel(it.channelId, it.artist);
        });
    }
    if (items.size() == 1 && videos && !items.first().channelId.isEmpty()) {
        const ytmusic::Item it = items.first();
        const bool on = follows(it.channelId);
        menu.addAction(on ? T("Unfollow %1").arg(it.artist) : T("Follow %1").arg(it.artist), this,
                       [this, it, on] { setFollowing(it.channelId, it.artist, !on); });
        if (m_searchPage->onHome())
            menu.addAction(T("Not interested"), this, [this, it] {
                m_interests.notInterested(it);
                m_searchPage->putAway(it.id);
                toast(T("Noted: less like this on your home"));
            });
        if (!on)
            menu.addAction(T("Show less from %1").arg(it.artist), this,
                           [this, it] { m_searchPage->showLess(it.channelId); });
    }
    QMenu *to = menu.addFading(items.size() > 1 ? T("Add %1 songs to playlist").arg(items.size()) : T("Add to playlist"));
    QVector<PlaylistEntry> entries;
    for (const ytmusic::Item &it : items)
        entries << PlaylistEntry{it.lineTitle(), it.target(), {}};
    fillAddTo(to, entries, QString(), videos);
    // On the History page (Batin, 2026-11-21): as the profile's X.
    if (items.size() == 1 && videos && !items.first().id.isEmpty() && m_searchPage->showingVideos(T("History"))) {
        const ytmusic::Item it = items.first();
        menu.addSeparator();
        menu.addAction(T("Remove from history"), this, [this, it] { forgetPlay(it.id, it.title, it.artist); });
    }
    menu.exec(global);
}

// -- notifications ---------------------------------------------------------------
// The channels with their bell on are asked for their newest videos through
// their public feed (one small request each), 15 s after the app opens and
// every 30 minutes; what was not there the last time is a notification. A
// channel's first look only learns what it has, so turning a bell on does not
// bring its whole page in.

QStringList MainWindow::notifyChannels() const
{
    return QSettings().value("youtube/notify").toStringList();
}

void MainWindow::setNotify(const QString &channelId, const QString &name, bool on)
{
    QStringList ids = notifyChannels();
    ids.removeAll(channelId);
    if (on)
        ids << channelId;
    QSettings().setValue("youtube/notify", ids);
    if (on) {
        // Turned on again: what came while it was off is not news (a video
        // of 26 days before was announced, tried 2026-12-19).
        QVariantMap seen = QSettings().value("youtube/notifySeen").toMap();
        seen.remove(channelId);
        QSettings().setValue("youtube/notifySeen", seen);
        checkNotifications();   // learns what it has now
    }
    toast(on ? T("You'll be told about new videos from %1").arg(name)
             : T("No more notifications from %1").arg(name));
    if (m_videoChannelId == channelId)
        m_videoPage->setNotify(on);
}

void MainWindow::checkNotifications()
{
    const QStringList ids = notifyChannels();
    for (const QString &channelId : ids) {
        m_ytClient.channelFeed(channelId, [this, channelId](QVector<ytmusic::Item> items) {
            if (items.isEmpty() || !notifyChannels().contains(channelId))
                return;
            QSettings settings;
            QVariantMap seenAll = settings.value("youtube/notifySeen").toMap();
            const bool first = !seenAll.contains(channelId);
            QStringList seen = seenAll.value(channelId).toStringList();
            QJsonArray news = QJsonDocument::fromJson(settings.value("youtube/notifications").toByteArray()).array();
            int added = 0;
            QString lastTitle, lastChannel;
            for (const ytmusic::Item &it : items) {
                if (it.id.isEmpty() || seen.contains(it.id))
                    continue;
                seen.prepend(it.id);
                if (first)
                    continue;
                news.prepend(QJsonObject{{"id", it.id}, {"title", it.title}, {"channel", it.artist}, {"channelId", channelId},
                                         {"published", double(it.published ? it.published : QDateTime::currentSecsSinceEpoch())},
                                         {"unread", true}});
                ++added;
                lastTitle = it.title;
                lastChannel = it.artist;
            }
            seenAll[channelId] = seen.mid(0, 30);
            settings.setValue("youtube/notifySeen", seenAll);
            while (news.size() > 60)
                news.removeLast();
            settings.setValue("youtube/notifications", QJsonDocument(news).toJson(QJsonDocument::Compact));
            refreshBell();
            if (added == 1)
                toast(T("New from %1: %2").arg(lastChannel, lastTitle));
            else if (added > 1)
                toast(T("%1 new videos from the channels you get notified about").arg(added));
        });
    }
}

void MainWindow::forgetNotice(const QString &videoId)
{
    if (videoId.isEmpty())
        return;
    QSettings settings;
    QJsonArray news = QJsonDocument::fromJson(settings.value("youtube/notifications").toByteArray()).array();
    const qsizetype before = news.size();
    for (qsizetype i = before - 1; i >= 0; --i)
        if (news[i].toObject().value("id").toString() == videoId)
            news.removeAt(i);
    if (news.size() == before)
        return;
    settings.setValue("youtube/notifications", QJsonDocument(news).toJson(QJsonDocument::Compact));
    refreshBell();
}

void MainWindow::refreshBell()
{
    if (!m_bellDot)
        return;
    int unread = 0;
    for (const QJsonValue &v : QJsonDocument::fromJson(QSettings().value("youtube/notifications").toByteArray()).array())
        unread += v.toObject().value("unread").toBool();
    m_bellDot->setVisible(unread > 0);
    m_bellButton->setToolTip(unread ? T("Notifications: %1 new").arg(unread) : T("Notifications"));
}

// The wheel over a menu stays there: what the menu leaves over, Windows
// offers to the window that owns it, and the page behind moved.
class WheelStays : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() != QEvent::Wheel)
            return false;
        event->accept();
        return true;
    }
};

// The hand stays over the bell while its menu is open: it turned to an arrow
// under a mouse that had not moved.
void MainWindow::bellHand(bool open)
{
    const bool on = open && m_bellButton->rect().contains(m_bellButton->mapFromGlobal(QCursor::pos()));
    m_bellHand = open;
    if (!open) {
        // Given back once the bell has the mouse again, with its own hand.
        QTimer::singleShot(60, this, [this] {
            if (m_handSet && !m_bellHand) {
                m_handSet = false;
                QGuiApplication::restoreOverrideCursor();
            }
        });
    } else if (on != m_handSet) {
        m_handSet = on;
        if (on)
            QGuiApplication::setOverrideCursor(Qt::PointingHandCursor);
        else
            QGuiApplication::restoreOverrideCursor();
    }
}

void MainWindow::showNotifications()
{
    QSettings settings;
    QJsonArray news = QJsonDocument::fromJson(settings.value("youtube/notifications").toByteArray()).array();
    QList<Notice> notices;
    for (int i = 0; i < news.size(); ++i) {
        QJsonObject o = news[i].toObject();
        Notice n;
        n.title = o.value("title").toString();
        n.channel = o.value("channel").toString();
        n.channelId = o.value("channelId").toString();
        n.videoId = o.value("id").toString();
        n.version = o.value("version").toString();
        n.published = qint64(o.value("published").toDouble());
        n.unread = o.value("unread").toBool();
        n.release = o.value("kind").toString() == QLatin1String("release");
        notices << n;
        o["unread"] = false;   // seen now: the dot goes
        news[i] = o;
    }
    settings.setValue("youtube/notifications", QJsonDocument(news).toJson(QJsonDocument::Compact));
    refreshBell();

    // Still a menu, so it opens and closes as every other one does.
    FadingMenu menu(this);
    menu.setProperty("opener", QVariant::fromValue<QWidget *>(m_bellButton));   // which closes it too
    menu.installEventFilter(new WheelStays(&menu));
    auto *panel = new NotificationsPanel;
    new SmoothScroll(panel->scroll());
    panel->face = [this](const QString &id, int side) { return channelFace(id, false, side); };
    panel->cover = [this](const QString &id) { return m_covers.get(id, ThumbnailCache::Size::Card); };
    connect(&m_pictures, &RemotePictures::ready, panel, [panel] { panel->refresh(); });
    connect(&m_covers, &ThumbnailCache::ready, panel, [panel] { panel->refresh(); });
    // A channel not followed has no picture kept: asked for once.
    for (const Notice &n : std::as_const(notices)) {
        const QString id = n.channelId;
        if (id.isEmpty() || m_channelAvatars.contains(id) || m_avatarAsked.contains(id))
            continue;
        m_avatarAsked.insert(id);
        m_ytClient.liveNow(id, [this, id, panel = QPointer<NotificationsPanel>(panel)](const ytmusic::Item &live) {
            const QString avatar = live.avatar.startsWith(QLatin1String("//")) ? QStringLiteral("https:") + live.avatar : live.avatar;
            if (avatar.isEmpty())
                return;
            m_channelAvatars.insert(id, avatar);
            if (panel)
                panel->refresh();
        });
    }
    panel->onOpen = [this, &menu](const Notice &n) {
        menu.close();
        if (n.release) {
            QTimer::singleShot(0, this, [this, version = n.version] {
                WhatsNewDialog::showVersion(version, this, [](QAbstractScrollArea *area) { new SmoothScroll(area); });
            });
            return;
        }
        ytmusic::Item it;
        it.kind = ytmusic::Kind::Video;
        it.id = n.videoId;
        it.title = n.title;
        it.artist = n.channel;
        it.channelId = n.channelId;
        m_startSeconds = keptSecond(it.id);
        playFound({it}, it.title, 0, false, false);
    };
    // One can go without clearing them all, and the menu stays open
    // meanwhile (Batin, 2026-12-18).
    panel->onRemove = [this, &menu](const Notice &n) {
        QSettings s;
        QJsonArray all = QJsonDocument::fromJson(s.value("youtube/notifications").toByteArray()).array();
        for (int i = 0; i < all.size(); ++i) {
            const QJsonObject o = all[i].toObject();
            if (o.value("id").toString() == n.videoId && o.value("version").toString() == n.version &&
                qint64(o.value("published").toDouble()) == n.published) {
                all.removeAt(i);
                break;
            }
        }
        s.setValue("youtube/notifications", QJsonDocument(all).toJson(QJsonDocument::Compact));
        refreshBell();
        if (all.isEmpty())
            menu.close();
    };
    panel->onClear = [this, &menu] {
        QSettings().remove("youtube/notifications");
        refreshBell();
        menu.close();
    };
    panel->setNotices(notices, notifyChannels().isEmpty()
                                   ? T("No notifications. Turn on a channel's bell, next to Follow under its video.")
                                   : T("No new videos yet from the channels with their bell on."));
    // Down to the screen's edge at most, and no taller than YouTube's.
    const QPoint under = m_bellButton->mapToGlobal(QPoint(m_bellButton->width(), m_bellButton->height() + 4));
    const int room = screen()->availableGeometry().bottom() - under.y() - 24;
    panel->setMostHeight(qMin(qRound(600 * theme::zoom()), room));
    auto *action = new QWidgetAction(&menu);
    action->setDefaultWidget(panel);
    menu.addAction(action);
    // The menu measures an action again only when told it changed.
    panel->onResized = [panel, action] { action->setData(panel->height()); };
    // The bell stays lit while its menu is open, and under the mouse after.
    const auto lit = [this](bool open) {
        m_bellButton->setAttribute(Qt::WA_UnderMouse, m_bellButton->rect().contains(m_bellButton->mapFromGlobal(QCursor::pos())));
        m_bellButton->setProperty("lit", open);
        m_bellButton->style()->unpolish(m_bellButton);
        m_bellButton->style()->polish(m_bellButton);
        m_bellButton->update();
    };
    lit(true);
    bellHand(true);
    menu.exec(under - QPoint(menu.sizeHint().width(), 0));
    bellHand(false);
    lit(false);
}

QString MainWindow::videoFormat(int height) const
{
    // The picture up to its cap, the sound in the dub's language when one
    // was picked and the video has it, otherwise as YouTube gives it.
    const QString picture = height > 0 ? QStringLiteral("bestvideo[height<=%1]").arg(height) : QStringLiteral("bestvideo");
    if (m_audioLang.isEmpty())
        return picture + QStringLiteral("+bestaudio/best");
    return QStringLiteral("%1+bestaudio[language=%2]/%1+bestaudio/best").arg(picture, m_audioLang);
}

ytmusic::Item MainWindow::playingVideoItem() const
{
    // The video the page shows: its own when a tab's page is previewed, else
    // the one mpv plays.
    ytmusic::Item it;
    it.kind = ytmusic::Kind::Video;
    if (!m_ratedId.isEmpty()) {
        it.id = m_ratedId;
    } else {
        const QString source = m_mpv.property("user-data/ghost/source").toString();
        it.id = youtube::videoId(source.isEmpty() ? m_mpv.property("path").toString() : source);
    }
    it.title = m_videoPage->titleText();
    it.artist = m_videoPage->channelText();
    it.channelId = m_videoChannelId;
    return it;
}

QVector<ytmusic::Item> MainWindow::likedVideos() const
{
    QVector<ytmusic::Item> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(QSettings().value("youtube/likedVideos").toByteArray()).array()) {
        const QJsonObject o = v.toObject();
        ytmusic::Item it;
        it.kind = ytmusic::Kind::Video;
        it.id = o.value("id").toString();
        it.title = o.value("title").toString();
        it.artist = o.value("channel").toString();
        it.channelId = o.value("channelId").toString();
        // When it came out and how long it is (Batin, 2026-12-11), as the
        // other video pages say them; looked up the first time.
        const QDate uploaded = m_resolver.uploadDateFor(it.id);
        if (uploaded.isValid())
            it.extra = relativeTime(uploaded.startOfDay()).toLower();
        else
            const_cast<CoverResolver &>(m_resolver).requestUploadDate(it.id);
        if (const int seconds = m_resolver.durationFor(it.id); seconds > 0)
            it.duration = seconds >= 3600 ? QStringLiteral("%1:%2:%3").arg(seconds / 3600).arg(seconds / 60 % 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'))
                                          : QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
        else
            const_cast<CoverResolver &>(m_resolver).requestDuration(it.id);
        if (!it.id.isEmpty())
            out << it;
    }
    return out;
}

void MainWindow::showYtPlaylists()
{
    showYouTube();
    fillYtPlaylists();
    m_pages->setCurrentWidget(m_ytPlaylistsPage);
    markYouTubeMenu(5);
}

void MainWindow::fillYtPlaylists()
{
    if (!m_ytPlaylistsGrid)
        return;
    const auto &all = m_library.playlists();
    m_ytPlaylistsGrid->clear();
    for (int i = 0; i < all.size(); ++i) {
        if (all[i].audio)
            continue;
        auto *tile = new QListWidgetItem(all[i].name);
        tile->setData(tiles::kIndexRole, i);
        tile->setData(tiles::kSubtitleRole, T("Playlist"));
        tile->setData(tiles::kBadgeRole, all[i].count == 1 ? T("1 video") : T("%1 videos").arg(all[i].count));
        tile->setData(tiles::kMoreRole, true);
        m_ytPlaylistsGrid->addItem(tile);
    }
}

void MainWindow::playlistTileMenu(int index, const QPoint &global)
{
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    const Playlist p = all[index];
    FadingMenu menu(this);
    menu.addAction(T("Play"), this, [this, p] { play(p.path); });
    menu.addAction(T("Shuffle"), this, [this, p] { play(p.path, true); });
    menu.addAction(T("Add to queue"), this, [this, p] { queueSongs(p.readEntries(), false); });
    menu.addAction(T("Play next"), this, [this, p] { queueSongs(p.readEntries(), true); });
    menu.addSeparator();
    menu.addAction(T("Remove from library"), this, [this, index] {
        deletePlaylist(index);
        fillYtPlaylists();
    });
    menu.exec(global);
}

void MainWindow::showLikedVideos()
{
    showYouTube();
    markYouTubeMenu(4);
    const QVector<ytmusic::Item> items = likedVideos();
    m_searchPage->showVideos(items.isEmpty() ? T("Liked videos: nothing yet. Press Like under a video.")
                                             : T("Liked videos"), items);
}

void MainWindow::unlikeVideo(const QString &id)
{
    QSettings settings;
    QStringList liked = settings.value("youtube/liked").toStringList();
    liked.removeAll(id);
    settings.setValue("youtube/liked", liked);
    QJsonArray kept;
    for (const QJsonValue &v : QJsonDocument::fromJson(settings.value("youtube/likedVideos").toByteArray()).array())
        if (v.toObject().value("id").toString() != id)
            kept.append(v);
    settings.setValue("youtube/likedVideos", QJsonDocument(kept).toJson(QJsonDocument::Compact));
    if (m_ratedId == id)
        m_videoPage->setRating(0);
    if (m_searchPage->showingVideos(T("Liked videos")))
        showLikedVideos();
    toast(T("Removed from Liked videos"));
}

int MainWindow::rating(const QString &id)
{
    QSettings settings;
    return settings.value("youtube/liked").toStringList().contains(id) ? 1
         : settings.value("youtube/disliked").toStringList().contains(id) ? -1 : 0;
}

void MainWindow::forgetPlay(const QString &id, const QString &title, const QString &artist)
{
    m_interests.forget(id);
    const int removed = m_stats.forget(id, title, artist);
    if (!removed)
        return;
    forgetWatched(id);
    refreshProfile();
    if (m_searchPage->showingVideos(T("History"))) {
        const int at = m_searchPage->homeScroll();
        showVideoHistory();
        m_searchPage->setHomeScroll(at);
    }
    toast(removed == 1 ? T("Removed from history: %1").arg(title)
                       : T("Removed from history: %1 (%2 plays)").arg(title).arg(removed));
}


// "New playlist...", then every list of the library these can be added to.
void MainWindow::openRowInTab(const QString &target, const QString &title)
{
    // The row's line under the name is "channel  ·  when": the channel only.
    const QString channel = (m_videoPage->channelFor ? m_videoPage->channelFor(target) : QString())
                                .section(QStringLiteral("  ·  "), 0, 0).trimmed();
    openInTab(VideoTab{target, idForTarget(target), title, channel, playingListPath(), 0});
}

bool MainWindow::tabClick(QWidget *on, QMouseEvent *mouse)
{
    const QString action = shortcuts::actionFor(shortcuts::keyOfClick(mouse));
    if ((action != QLatin1String("newTab") && action != QLatin1String("newTab2")) || !m_youtubeLayout)
        return false;
    const QPoint at = mouse->position().toPoint();
    const bool left = mouse->button() == Qt::LeftButton;
    if (const ytmusic::Item it = m_searchPage->videoAt(on, at, left); !it.id.isEmpty()) {
        openInTab(VideoTab{it.target(), it.id, it.title, it.artist, QString(), 0});
        return true;
    }
    if (const auto [target, title] = m_videoPage->rowAt(on, at); !target.isEmpty()) {
        openRowInTab(target, title);
        return true;
    }
    // A playlist's videos. There Ctrl and Shift with the left button pick
    // several, to move or remove them.
    if (!left && m_videoGrid && m_open >= 0 && on == m_songs->viewport())
        if (QListWidgetItem *item = m_songs->itemAt(at);
            item && tiles::VideoCardDelegate::cardRect(m_songs->visualItemRect(item)).contains(at)) {
            const QString target = item->data(Qt::UserRole).toString(), id = idForTarget(target);
            openInTab(VideoTab{target, id, item->text(), videoByline(id).section(QStringLiteral("  ·  "), 0, 0).trimmed(),
                               m_library.playlists()[m_open].path, 0});
            return true;
        }
    return false;
}

void MainWindow::openInTab(const VideoTab &tab)
{
    // Kept, not opened: the tab waits with its name and cover. What plays
    // becomes a tab beside it, so the two can be gone between.
    if (tab.target.isEmpty())
        return;
    syncTabs();
    for (int i = 0; i < m_tabStrip->tabs.size(); ++i)
        if (m_tabStrip->tabs[i].target == tab.target) {
            toast(i == m_tabStrip->current ? T("That's what plays") : T("Already in a tab"));
            return;
        }
    const bool video = m_mpv.connected() && !m_mpv.property("path").toString().isEmpty() &&
                       !m_mpv.property("user-data/ghost/audio").toBool();
    if (m_tabStrip->tabs.isEmpty() && video) {
        m_tabStrip->tabs << VideoTab{};
        m_tabStrip->current = 0;
        syncTabs();   // fills it from what plays
    }
    m_tabStrip->tabs << tab;
    tabsChanged();
    toast(T("Opened in a new tab"));
}

void MainWindow::pickTab(int index)
{
    if (index < 0 || index >= m_tabStrip->tabs.size())
        return;
    if (index == m_tabStrip->current) {
        // Already what plays: its page.
        endPreview();
        if (!m_youtubeLayout)
            setYouTubeLayout(true, true, [this] { showVideoPage(); });
        else
            showVideoPage();
        return;
    }
    // Instant Play off (the default): only its page; what plays goes on
    // until Play there (Batin, 2026-11-20).
    if (!QSettings().value("video/instantPlay", false).toBool()) {
        if (!m_youtubeLayout)
            setYouTubeLayout(true, true, [this, index] { startPreview(index); });
        else
            startPreview(index);
        return;
    }
    endPreview(false);
    // The one left keeps the second it was at (time-pos keeps it); the one
    // picked opens at its own, from its list when it came from one.
    const VideoTab tab = m_tabStrip->tabs[index];
    m_tabStrip->current = index;
    tabsChanged();
    // Until mpv has it, what still plays is the one left, not this tab's.
    m_tabPending = tab.target;
    QTimer::singleShot(20000, this, [this, t = tab.target] { if (m_tabPending == t) m_tabPending.clear(); });
    m_startSeconds = tab.seconds > 5 ? tab.seconds - 2 : keptSecond(youtube::videoId(tab.target));   // a little before, as YouTube resumes
    if (!tab.list.isEmpty() && QFileInfo::exists(tab.list)) {
        const QVector<PlaylistEntry> entries = Playlist::peek(tab.list).readEntries();
        for (int i = 0; i < entries.size(); ++i)
            if (entries[i].target == tab.target) {
                play(tab.list, false, i);
                return;
            }
    }
    ytmusic::Item item;
    item.kind = ytmusic::Kind::Video;
    item.id = tab.id.isEmpty() ? youtube::videoId(tab.target) : tab.id;
    item.title = tab.title;
    item.artist = tab.channel;
    if (item.id.isEmpty()) {
        m_startSeconds = 0;
        toast(T("This tab's video couldn't be found."));
        return;
    }
    playFound({item}, tab.title, 0, false, false);
}

void MainWindow::closeTab(int index)
{
    if (index < 0 || index >= m_tabStrip->tabs.size())
        return;
    // The tab of what plays, also when the strip had lost track of it (the
    // video went on and a new tab came for the next one).
    const bool playing = index == m_tabStrip->current ||
                         (m_mpv.connected() && !m_tabStrip->tabs[index].target.isEmpty() &&
                          m_tabStrip->tabs[index].target == m_mpv.property("path").toString());
    if (index == m_tabStrip->viewing)
        endPreview();
    else if (m_tabStrip->viewing > index)
        --m_tabStrip->viewing;
    m_tabStrip->tabs.removeAt(index);
    if (m_tabStrip->current > index)
        --m_tabStrip->current;
    else if (playing)
        m_tabStrip->current = -1;
    // What plays closed while others wait: the next one opens, as a
    // browser's does. The last one closed closes the video too, as the
    // island's X does (Batin's friend, 2026-12-05: it played on, the island
    // up, and took another X to stop).
    if (playing && !m_tabStrip->tabs.isEmpty()) {
        // Stopped first: with Instant Play off the next tab only shows its
        // cover, and the closed one played on under it, the island up
        // (Batin, 2026-12-05).
        if (m_mpv.connected())
            m_mpv.command({"stop"});
        pickTab(qMin(index, int(m_tabStrip->tabs.size()) - 1));
        return;
    }
    tabsChanged();
    if (playing && m_island && m_island->onStop)
        m_island->onStop();
}

void MainWindow::syncTabs()
{
    if (!m_tabStrip || m_tabStrip->tabs.isEmpty() || !m_mpv.connected())
        return;
    const QString path = m_mpv.property("path").toString();
    if (path.isEmpty())
        return;
    if (!m_tabPending.isEmpty()) {
        if (path != m_tabPending)
            return;
        m_tabPending.clear();
    }
    QVector<VideoTab> &tabs = m_tabStrip->tabs;
    int &current = m_tabStrip->current;
    // A song is not a tab's: the tab that played is left where it was.
    if (m_mpv.property("user-data/ghost/audio").toBool()) {
        if (current >= 0) {
            current = -1;
            tabsChanged();
        }
        return;
    }
    if (current < 0) {
        // A video opened another way while tabs wait: it is a tab of its own,
        // unless one is this very video.
        for (int i = 0; i < tabs.size() && current < 0; ++i)
            if (tabs[i].target == path)
                current = i;
        if (current < 0) {
            tabs << VideoTab{};
            current = int(tabs.size()) - 1;
        }
    }
    VideoTab &tab = tabs[current];
    if (tab.target != path) {
        // Gone on in its tab (the next of its list, a pick from the right):
        // the tab is that one now, from its start.
        tab.target = path;
        tab.seconds = 0;
        tab.list = playingListPath();
        tab.title.clear();
        tab.channel.clear();
        tab.id.clear();
    }
    if (tab.list.isEmpty())
        tab.list = playingListPath();
    QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
    if (id.isEmpty())
        id = youtube::videoId(path);
    if (!id.isEmpty())
        tab.id = id;
    const QString title = m_mpv.property("media-title").toString();
    if (!title.isEmpty() && !title.startsWith(QStringLiteral("http")) && !title.startsWith(QStringLiteral("ytdl")))
        tab.title = title;
    if (tab.title.isEmpty())
        tab.title = m_suggestedTitles.value(path, m_queueTitles.value(path));
    const QString uploader = m_mpv.property("metadata/by-key/uploader").toString();
    if (!uploader.isEmpty())
        tab.channel = uploader;
    tabsChanged();
}

void MainWindow::tabsChanged()
{
    if (!m_tabStrip)
        return;
    m_tabStrip->changed();
    // Shown on the YouTube side while a tab waits beside what plays.
    bool waiting = false;
    for (int i = 0; i < m_tabStrip->tabs.size(); ++i)
        waiting = waiting || i != m_tabStrip->current;
    const bool show = m_youtubeLayout && waiting;
    if (show != m_tabStrip->isVisible()) {
        m_tabStrip->setVisible(show);
        if (m_island)
            QTimer::singleShot(0, m_island, [this] { m_island->refresh(); });
    }
    fitTabs();
    // Kept for the next start; the one that plays too, at its second.
    QJsonArray saved;
    if (waiting && QSettings().value("youtube/rememberTabs", true).toBool())
        for (const VideoTab &t : std::as_const(m_tabStrip->tabs))
            saved.append(QJsonObject{{"target", t.target}, {"id", t.id}, {"title", t.title},
                                     {"channel", t.channel}, {"list", t.list}, {"seconds", qRound(t.seconds)}});
    QSettings().setValue("youtube/tabs", QJsonDocument(saved).toJson(QJsonDocument::Compact));
}

void MainWindow::tabMenu(int index, const QPoint &global)
{
    if (index < 0 || index >= m_tabStrip->tabs.size())
        return;
    const VideoTab tab = m_tabStrip->tabs[index];
    FadingMenu menu(this);
    menu.addAction(index == m_tabStrip->current ? T("Go to video") : T("Play"), this,
                   [this, index] { pickTab(index); });
    if (!tab.id.isEmpty())
        menu.addAction(T("Copy video link"), this, [this, id = tab.id] { copyLink(id, false); });
    menu.addSeparator();
    menu.addAction(T("Close tab"), this, [this, index] { closeTab(index); });
    if (m_tabStrip->tabs.size() > 1)
        menu.addAction(T("Close other tabs"), this, [this, index] {
            const VideoTab keep = m_tabStrip->tabs[index];
            const bool wasPlaying = index == m_tabStrip->current;
            m_tabStrip->tabs = {keep};
            m_tabStrip->current = wasPlaying ? 0 : -1;
            tabsChanged();
        });
    menu.addAction(T("Close all tabs"), this, [this] {
        m_tabStrip->tabs.clear();
        m_tabStrip->current = -1;
        tabsChanged();
    });
    menu.exec(global);
}

void MainWindow::startPreview(int index)
{
    // A tab's page without touching what plays (Batin, 2026-11-20): its
    // cover, name, channel, description and what comes with it; mpv goes on
    // with the other video, heard, until Play.
    if (index < 0 || index >= m_tabStrip->tabs.size())
        return;
    VideoTab tab = m_tabStrip->tabs[index];
    if (tab.id.isEmpty())
        tab.id = youtube::videoId(tab.target);
    m_preview = true;
    m_previewTab = tab;
    m_previewItems.clear();
    m_tabStrip->viewing = index;
    tabsChanged();
    m_videoPage->hideUpNext();
    m_coverTarget.clear();
    m_coverId = tab.id;
    m_videoPage->setCover(true, m_covers.get(tab.id, ThumbnailCache::Size::Hero));
    m_videoPage->setPlaying(tab.target, tab.title, tab.channel,
                            tab.id.isEmpty() ? QString() : QStringLiteral("https://www.youtube.com/watch?v=") + tab.id);
    m_videoPage->setChannelName(tab.channel);
    m_videoListPath.clear();   // the playing one's list is read again after
    bool listed = false;
    if (!tab.list.isEmpty() && QFileInfo::exists(tab.list)) {
        const Playlist p = Playlist::peek(tab.list);
        QVector<VideoPage::Entry> entries;
        for (const PlaylistEntry &e : p.readEntries())
            entries.append({e.title, e.target});
        if (entries.size() > 1) {
            m_videoPage->setList(p.name, entries);
            listed = true;
        }
    }
    if (!listed) {
        // On its own: what YouTube suggests after it, as a lone video gets.
        m_videoPage->setList(tab.title, {{tab.title, tab.target}});
        if (!tab.id.isEmpty())
            m_ytClient.related(tab.id, [this, id = tab.id](QVector<ytmusic::Item> items) {
                for (const ytmusic::Item &it : std::as_const(items))
                    noteItem(it);
                if (!m_preview || m_previewTab.id != id)
                    return;
                items = rankRelated(items, m_previewTab.channel);
                ytmusic::Item self;
                self.kind = ytmusic::Kind::Video;
                self.id = id;
                self.title = m_previewTab.title;
                self.artist = m_previewTab.channel;
                QVector<ytmusic::Item> all{self};
                QSet<QString> seen{id};
                const QStringList disliked = QSettings().value("youtube/disliked").toStringList();
                for (const ytmusic::Item &it : items)
                    if (!it.id.isEmpty() && !seen.contains(it.id) && !disliked.contains(it.id) && all.size() < 21) {
                        seen.insert(it.id);
                        all << it;
                    }
                m_previewItems = all;
                QVector<VideoPage::Entry> entries;
                for (const ytmusic::Item &it : std::as_const(all))
                    entries.append({it.lineTitle(), it.target()});
                m_videoPage->setList(m_previewTab.title, entries);
                m_videoPage->setPlaying(m_previewTab.target, m_previewTab.title, m_previewTab.channel,
                                        QStringLiteral("https://www.youtube.com/watch?v=") + id);
            });
    }
    m_videoPage->setPlaying(tab.target, tab.title, tab.channel,
                            tab.id.isEmpty() ? QString() : QStringLiteral("https://www.youtube.com/watch?v=") + tab.id);
    if (!tab.id.isEmpty())
        describeVideo(tab.id);
    if (m_pages->currentWidget() != m_videoPage) {
        m_beforeVideo = m_pages->currentWidget();
        m_videoPage->ignorePictureClicks();
        m_pages->setCurrentWidget(m_videoPage);
    }
    if (m_island)
        m_island->refresh();
    schedulePlace();
}

void MainWindow::endPreview(bool showPlaying)
{
    if (!m_preview)
        return;
    m_preview = false;
    m_previewItems.clear();
    m_tabStrip->viewing = -1;
    m_videoPage->setCover(false);
    m_coverTarget.clear();
    tabsChanged();
    if (showPlaying) {
        m_videoListPath.clear();
        updateVideoPage();
    }
    if (m_island)
        m_island->refresh();
    schedulePlace();
}

void MainWindow::playPreview(const QString &target)
{
    // Play on a tab's page: what played stops, this one starts, at the
    // tab's second when it is the tab's own video. The cover stays until
    // mpv has it, so the old picture never shows under its name.
    if (!m_preview)
        return;
    const VideoTab tab = m_previewTab;
    const QString want = target.isEmpty() ? tab.target : target;
    const int index = m_tabStrip->viewing;
    const QVector<ytmusic::Item> items = m_previewItems;
    m_preview = false;
    m_previewItems.clear();
    m_tabStrip->viewing = -1;
    if (index >= 0 && index < m_tabStrip->tabs.size())
        m_tabStrip->current = index;
    tabsChanged();
    m_tabPending = want;
    QTimer::singleShot(20000, this, [this, want] { if (m_tabPending == want) m_tabPending.clear(); });
    m_coverTarget = want;
    m_coverArrived = false;
    m_startSeconds = want == tab.target && tab.seconds > 5 ? tab.seconds - 2 : keptSecond(youtube::videoId(want));
    if (!tab.list.isEmpty() && QFileInfo::exists(tab.list)) {
        const QVector<PlaylistEntry> entries = Playlist::peek(tab.list).readEntries();
        for (int i = 0; i < entries.size(); ++i)
            if (entries[i].target == want) {
                play(tab.list, false, i);
                return;
            }
    }
    if (!items.isEmpty()) {
        for (int i = 0; i < items.size(); ++i)
            if (items[i].target() == want) {
                playFound(items, tab.title, i, false, false);
                return;
            }
    }
    ytmusic::Item item;
    item.kind = ytmusic::Kind::Video;
    item.id = youtube::videoId(want).isEmpty() ? tab.id : youtube::videoId(want);
    item.title = tab.title;
    item.artist = tab.channel;
    if (item.id.isEmpty()) {
        m_startSeconds = 0;
        m_videoPage->setCover(false);
        return;
    }
    playFound({item}, tab.title, 0, false, false);
}

void MainWindow::showAllTabs(const QPoint &belowRight)
{
    // Every tab as a list under the chip, the cover, the name and the
    // channel; a click plays it, its X closes it.
    auto *popup = new QFrame(this, Qt::Popup | Qt::FramelessWindowHint);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setAttribute(Qt::WA_TranslucentBackground);
    auto *body = new QFrame(popup);
    body->setObjectName("tabsPopup");
    const theme::Palette &c = theme::c();
    body->setStyleSheet(QStringLiteral("QFrame#tabsPopup { background: %1; border: 1px solid %2; border-radius: 12px; }"
                                       "QLabel { color: %3; background: transparent; }"
                                       "QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }")
                            .arg(c.popup.name(), c.line.name(), c.muted.name()));
    auto *outer = new QVBoxLayout(popup);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(body);
    auto *box = new QVBoxLayout(body);
    box->setContentsMargins(8, 10, 8, 8);
    box->setSpacing(4);
    auto *head = new QLabel(T("Tabs  ·  %1").arg(m_tabStrip->tabs.size()));
    head->setContentsMargins(8, 0, 0, 2);
    box->addWidget(head);
    auto *list = new TabStrip(true);
    list->cover = m_tabStrip->cover;
    const auto refill = [this, list, head] {
        list->tabs = m_tabStrip->tabs;
        list->current = m_tabStrip->current;
        list->changed();
        head->setText(T("Tabs  ·  %1").arg(m_tabStrip->tabs.size()));
    };
    refill();
    auto *scroll = new QScrollArea;
    scroll->setWidget(list);
    scroll->setWidgetResizable(false);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFixedWidth(list->width() + 12);
    const auto fit = [scroll, list, popup] {
        scroll->setFixedHeight(qMin(list->height(), 9 * qRound(58 * theme::chromeZoom()) + 8));
        popup->adjustSize();
    };
    fit();
    box->addWidget(scroll);
    connect(&m_covers, &ThumbnailCache::ready, list, [list] { list->update(); });
    list->onPick = [this, popup](int i) {
        popup->close();
        pickTab(i);
    };
    list->onClose = [this, popup, refill, fit](int i) {
        const bool playing = i == m_tabStrip->current;
        closeTab(i);
        if (m_tabStrip->tabs.size() < 2 || playing) {
            popup->close();
            return;
        }
        refill();
        fit();
    };
    list->onMenu = [this, popup](int i, const QPoint &at) {
        popup->close();
        tabMenu(i, at);
    };
    popup->adjustSize();
    QPoint at(belowRight.x() - popup->width(), belowRight.y());
    if (const QScreen *screen = QGuiApplication::screenAt(belowRight)) {
        const QRect area = screen->availableGeometry();
        at.setX(qBound(area.left(), at.x(), area.right() - popup->width()));
        at.setY(qMin(at.y(), area.bottom() - popup->height()));
    }
    popup->move(at);
    popup->show();
}

void MainWindow::fitTabs()
{
    // From the search to the first button on the right, less the island's
    // room: past that the tabs go behind the "+N" chip (Batin, 2026-11-20:
    // a full strip squeezed the island, then ran under it).
    if (!m_tabStrip || !m_topBar || !m_tabStrip->isVisible())
        return;
    QWidget *leftmost = m_search->isVisible() ? static_cast<QWidget *>(m_search) : m_searchButton;
    QWidget *rightmost = m_updateButton->isVisible() ? m_updateButton
                       : m_profileButton->isVisible() ? m_profileButton : m_gearButton;
    const int left = leftmost->mapTo(m_topBar, QPoint(leftmost->width(), 0)).x() + 8;
    const int right = rightmost->mapTo(m_topBar, QPoint(0, 0)).x();
    // The island is centred between the two; the tabs end before its half.
    const int centre = (left - 8 + right) / 2;
    const int half = qRound(235 * theme::chromeZoom());
    const int space = centre - half - left - 12;
    // Folded behind "Tabs N" by the setting, or when not even one tab and
    // the "+N" chip fit beside the island.
    m_tabStrip->collapsed = false;
    const int unfolded = m_tabStrip->smallest();
    m_tabStrip->collapsed = QSettings().value("youtube/collapsedTabs", false).toBool() || space < unfolded;
    const int room = qMax(m_tabStrip->smallest(), space);
    m_tabStrip->changed();
    if (m_tabStrip->maximumWidth() != room) {
        m_tabStrip->setMaximumWidth(room);
        if (m_island)
            QTimer::singleShot(0, m_island, [this] { m_island->refresh(); });
    }
}

void MainWindow::togglePause()
{
    // A video stopped at its end (keep-open): Play starts it again, as
    // YouTube's does (Batin, 2026-11-20: the button did nothing there).
    if (m_mpv.property("eof-reached").toBool()) {
        m_videoPage->hideUpNext();
        m_mpv.command({"seek", 0, "absolute"});
        m_mpv.setProperty("pause", false);
        return;
    }
    m_mpv.command({"cycle", "pause"});
}

void MainWindow::fillAddTo(QMenu *to, const QVector<PlaylistEntry> &entries, const QString &skip, bool videos)
{
    const auto addTo = [this, entries](const QString &path) {
        const Playlist target = Playlist::peek(path);
        QSet<QString> has;
        for (const PlaylistEntry &e : target.readEntries())
            has << e.target;
        QVector<PlaylistEntry> adding;
        for (const PlaylistEntry &e : entries)
            if (!has.contains(e.target)) {
                adding << e;
                has << e.target;
            }
        if (adding.isEmpty()) {
            toast(T("Already in %1").arg(target.name));
            return;
        }
        if (!Playlist::append(path, adding)) {
            ghost::Box::warning(this, T("Add to playlist"), T("The playlist file couldn't be written."));
            return;
        }
        if (path == likedPath(false))
            likedOnTop(path, int(target.count));
        toast(adding.size() == 1 ? T("Added to %1").arg(target.name)
                                 : T("%1 songs added to %2").arg(adding.size()).arg(target.name));
        rescan();
    };
    to->addAction(T("New playlist..."), this, [this, addTo, videos] {
        bool ok = false;
        const QString name = ghost::getText(this, T("New playlist"), T("Playlist name:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || name.isEmpty())
            return;
        const QString path = m_library.createPlaylist(name, QString(), false, !videos);
        if (path.isEmpty()) {
            ghost::Box::warning(this, T("New playlist"), T("The playlist couldn't be made."));
            return;
        }
        addTo(path);
    });
    to->addSeparator();
    const QString home = Library::homeFolder();
    for (const Playlist &p : m_library.playlists()) {
        const QString dir = QDir::cleanPath(QFileInfo(p.path).absolutePath());
        const bool ours = dir.compare(home, Qt::CaseInsensitive) == 0 || dir.startsWith(home + '/', Qt::CaseInsensitive);
        if (!ours || p.path == skip)
            continue;   // lists outside the library are the bot's to write
        // Each side its own lists: a Spotify user's many song lists buried
        // the few video lists on the YouTube side (Batin, 2026-11-20).
        if (p.audio == videos)
            continue;
        const QString path = p.path;
        to->addAction(p.folder.isEmpty() ? p.name : p.folder + QStringLiteral("  ›  ") + p.name, this, [addTo, path] { addTo(path); });
    }
}

bool MainWindow::likedHas(const QString &target)
{
    QString id = youtube::videoId(target);
    if (id.isEmpty())
        id = idForTarget(target);
    const QString path = likedPath(false);
    if (path.isEmpty() || id.isEmpty())
        return false;
    for (const PlaylistEntry &e : Playlist::peek(path).readEntries())
        if (youtube::videoId(e.target) == id)
            return true;
    return false;
}

// The + of Liked songs, right-clicked: the lists to add the song to at once,
// as Spotify's, and out of Liked songs when it is there (2026-11-11).
void MainWindow::likeMenu(const QString &target, const QString &title, const QPoint &global)
{
    if (target.isEmpty())
        return;
    FadingMenu menu(this);
    if (likedHas(target)) {
        menu.addAction(T("Remove from Liked songs"), this, [this, target, title] { toggleLiked(target, title); });
    }
    neverAction(&menu, target, title);
    menu.addSeparator();
    QMenu *to = &menu;
    to->addSection(T("Add to playlist"));
    fillAddTo(to, {PlaylistEntry{title, target, {}}}, likedPath(false));
    menu.exec(global);
}

// A song's link on YouTube Music, a video's on YouTube, on the clipboard.
void MainWindow::copyLink(const QString &id, bool song)
{
    QGuiApplication::clipboard()->setText(song ? QStringLiteral("https://music.youtube.com/watch?v=") + id
                                               : QStringLiteral("https://www.youtube.com/watch?v=") + id);
    toast(song ? T("Song link copied") : T("Video link copied"));
}

void MainWindow::queueSongs(const QVector<PlaylistEntry> &songs, bool next)
{
    if (songs.isEmpty())
        return;
    if (!m_mpv.connected() || m_mpv.property("playlist-pos").toInt() < 0) {
        toast(T("Play something first, then add to the queue."));
        return;
    }
    const QVariantList entries = m_mpv.property("playlist").toList();
    const int pos = m_mpv.property("playlist-pos").toInt();
    int at = pos + 1;
    // Add to queue goes after what is queued already; Play next before it.
    if (!next)
        while (at < entries.size() && m_queueIds.contains(entries[at].toMap().value("id").toLongLong()))
            ++at;
    for (const PlaylistEntry &e : songs) {
        QVariantList command{"loadfile", e.target, "insert-at", at++};
        if (!e.title.isEmpty())
            command << QStringLiteral("force-media-title=") + mpvQuoted(e.title);
        m_mpv.command(command);
        m_queuePending << e.target;
        m_queueTitles.insert(e.target, e.title);
    }
    // A stream has no end to wait for: said, or it looks as if nothing came.
    if (m_mpv.property("user-data/ghost/live").toBool())
        toast(T("Added. It plays when the stream ends, or press Next."));
    else if (next)
        toast(songs.size() == 1 ? T("Plays next") : T("%1 play next").arg(songs.size()));
    else
        toast(songs.size() == 1 ? T("Added to queue") : T("%1 added to queue").arg(songs.size()));
}

void MainWindow::syncQueue()
{
    const QVariantList entries = m_mpv.property("playlist").toList();
    const int pos = m_mpv.property("playlist-pos").toInt();
    QSet<qint64> ids;
    for (const QVariant &v : entries) {
        const QVariantMap entry = v.toMap();
        const qint64 id = entry.value("id").toLongLong();
        ids.insert(id);
        // A new entry with a target the queue just loaded is the queue's.
        if (!m_knownIds.contains(id) && m_queuePending.removeOne(entry.value("filename").toString()))
            m_queueIds.insert(id);
    }
    // A new list replaced the old one (no entry left from it): what
    // Autoplay put in went with it, and must not label the new list's songs.
    if (!m_knownIds.isEmpty() && !m_knownIds.intersects(ids)) {
        m_autoplayTitles.clear();
        m_autoplayFor.clear();
    }
    m_knownIds = ids;
    m_queueIds.intersect(ids);   // a new list replaced them
    // What is queued changed what the row marks and the "N of M" say.
    QTimer::singleShot(0, this, [this] { markPlaying(); });
    if (m_queueIds.isEmpty()) {
        if (m_queuePending.isEmpty())
            m_queueTitles.clear();
        return;
    }
    // Played: out of the list, from the end so the places hold. Only when
    // the list and the place agree: mpv sends them one by one, and a new
    // place read against the list before a move took a song that was not
    // played for a queued one and removed it (2026-12-05, a song clicked in
    // the queue view, the queued one moved after it).
    if (pos < 0 || pos >= entries.size() || !entries[pos].toMap().value("current").toBool())
        return;
    for (int i = qMin(pos, int(entries.size())) - 1; i >= 0; --i) {
        const qint64 id = entries[i].toMap().value("id").toLongLong();
        if (m_queueIds.contains(id)) {
            m_queueIds.remove(id);
            m_mpv.command({"playlist-remove", i});
        }
    }
}

bool MainWindow::playingAdded() const
{
    return playingQueued() || m_autoplayTitles.contains(m_mpv.property("path").toString());
}

QString MainWindow::positionText()
{
    // The list's own order: queued songs and Autoplay's are not counted in
    // it, and say where they come from instead, as Spotify does (a queue of
    // two in a list of three read "1 of 5", 2026-11-11).
    if (!m_mpv.connected())
        return {};
    if (playingQueued())
        return T("From queue");
    if (m_autoplayTitles.contains(m_mpv.property("path").toString()))
        return T("Autoplay");
    const QVariantList entries = m_mpv.property("playlist").toList();
    int added = 0;
    for (const QVariant &v : entries) {
        const QVariantMap e = v.toMap();
        if (m_queueIds.contains(e.value("id").toLongLong()) || m_autoplayTitles.contains(e.value("filename").toString()))
            ++added;
    }
    const int count = int(entries.size()) - added;
    if (count <= 0)
        return {};
    int number = m_nowPlaying->numberFor ? m_nowPlaying->numberFor() : 0;
    if (number <= 0) {
        const int pos = m_mpv.property("playlist-pos").toInt();
        number = pos + 1;
        for (int i = 0; i < qMin(pos, int(entries.size())); ++i)
            if (m_queueIds.contains(entries[i].toMap().value("id").toLongLong()))
                --number;
    }
    return T("%1 of %2").arg(number).arg(count);
}

bool MainWindow::playingQueued() const
{
    const QVariantList entries = m_mpv.property("playlist").toList();
    const int pos = m_mpv.property("playlist-pos").toInt();
    return pos >= 0 && pos < entries.size() && m_queueIds.contains(entries[pos].toMap().value("id").toLongLong());
}

void MainWindow::maybeAutoplay()
{
    if (!m_mpv.connected() || !QSettings().value("playback/autoplay", true).toBool() ||
        !m_mpv.property("user-data/ghost/audio").toBool())
        return;
    const auto looping = [](const QVariant &v) {
        return v.isValid() && v.toString() != QLatin1String("no") && v.toString() != QLatin1String("false");
    };
    if (looping(m_mpv.property("loop-playlist")) || looping(m_mpv.property("loop-file")))
        return;   // repeat on: the list itself comes again
    const int pos = m_mpv.property("playlist-pos").toInt();
    const int count = m_mpv.property("playlist-count").toInt();
    if (count <= 0 || pos != count - 1)
        return;
    const QVariantList entries = m_mpv.property("playlist").toList();
    const QString target = entries.value(pos).toMap().value("filename").toString();
    QString id = youtube::videoId(target);
    if (id.isEmpty())
        id = idForTarget(target);
    if (id.isEmpty() || id == m_autoplayFor)
        return;
    m_autoplayFor = id;
    m_ytClient.radio(id, [this, id](QVector<ytmusic::Item> items) {
        // Only while that song is still the last one playing.
        const QVariantList now = m_mpv.property("playlist").toList();
        const int at = m_mpv.property("playlist-pos").toInt();
        if (m_autoplayFor != id || at != now.size() - 1 || items.isEmpty())
            return;
        QSet<QString> have;
        for (const QVariant &v : now)
            have.insert(youtube::videoId(v.toMap().value("filename").toString()));
        int added = 0;
        for (const ytmusic::Item &it : items) {
            if (it.id.isEmpty() || it.id == id || have.contains(it.id) || added >= 25 ||
                taste::hidden(it.id, it.target(), it.lineTitle()))
                continue;
            have.insert(it.id);
            const QString title = it.lineTitle();
            m_mpv.command({"loadfile", it.target(), "append", -1, QStringLiteral("force-media-title=") + mpvQuoted(title)});
            m_autoplayTitles.insert(it.target(), title);
            ++added;
        }
        if (added > 0)
            toast(T("Autoplay: songs like this one come next"));
    });
}

void MainWindow::applyNormalize()
{
    if (!m_mpv.connected())
        return;
    // ffmpeg's dynaudnorm, set slow: 500 ms frames and a 31-frame window
    // move the gain over about 15 seconds, so a song's own build-ups and
    // quiet parts stay and nothing pumps; it aims peaks at 0.9 (headroom,
    // no clipping) and lifts at most 4x (+12 dB), so a hushed intro or a
    // noisy live take is not blown up. No compression (s=0). Measured on
    // mpv 0.41: it adds no start-up delay. On by default since Batın heard
    // it (2026-11-11): the difference is clear and it stops the loud jumps.
    // Turned off, it stays off (the setting is kept).
    m_mpv.command({"af", "remove", "@ghostnorm"});
    if (QSettings().value("playback/normalize", true).toBool())
        m_mpv.command({"af", "add", "@ghostnorm:lavfi=[dynaudnorm=f=500:g=31:p=0.9:m=4]"});
    // The equalizer stays last, after it (see applyEqualizer).
    m_eqInChain = false;
    applyEqualizer(-1);
}

void MainWindow::playLog(const QString &line)
{
    QFile log(QDir::temp().filePath(QStringLiteral("ghost-play.log")));
    if (log.size() > 256 * 1024)
        log.remove();
    if (log.open(QIODevice::Append | QIODevice::Text))
        log.write((QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz ")) + line + '\n').toUtf8());
}

bool MainWindow::processAlive(qint64 pid)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!h)
        return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
}

// -- back and forward ---------------------------------------------------------

MainWindow::Place MainWindow::herePlace()
{
    Place p;
    p.youtube = m_youtubeLayout;
    QWidget *now = m_pages->currentWidget();
    if (now == m_videoPage) {
        // Each video its own place: Back from one opened on the page goes
        // to the one before, at its second (Batin, 2026-11-20).
        const QString path = m_mpv.connected() ? m_mpv.property("path").toString() : QString();
        const QString list = playingListPath();
        QString id = youtube::videoId(m_mpv.property("user-data/ghost/source").toString());
        if (id.isEmpty())
            id = youtube::videoId(path);
        const QString title = m_mpv.property("media-title").toString();
        p.key = QStringLiteral("video:") + path;
        p.title = m_mpv.property("media-title").toString();
        p.coverId = id;
        p.go = [this, path, list, id, title] {
            if (!m_mpv.connected() || path.isEmpty())
                return;
            if (m_mpv.property("path").toString() == path) {
                if (!m_mpv.property("user-data/ghost/audio").toBool())
                    showVideoPage();
                return;
            }
            const double at = m_videoSeconds.value(path);
            m_startSeconds = at > 5 ? at - 2 : 0;
            m_videoArrival = path;
            QTimer::singleShot(20000, this, [this, path] { if (m_videoArrival == path) m_videoArrival.clear(); });
            if (!list.isEmpty() && QFileInfo::exists(list)) {
                const QVector<PlaylistEntry> entries = Playlist::peek(list).readEntries();
                for (int i = 0; i < entries.size(); ++i)
                    if (entries[i].target == path) {
                        play(list, false, i);
                        return;
                    }
            }
            if (id.isEmpty()) {
                m_startSeconds = 0;
                m_videoArrival.clear();
                return;
            }
            ytmusic::Item item;
            item.kind = ytmusic::Kind::Video;
            item.id = id;
            item.title = title;
            playFound({item}, title, 0, false, false);
        };
    } else if (now == m_lyricsView) {
        p.key = QStringLiteral("lyrics");
        p.title = T("Lyrics");
        p.go = [this] {
            if (m_pages->currentWidget() != m_lyricsView)
                toggleLyrics();
        };
    } else if (now == m_settings) {
        p.key = QStringLiteral("settings");
        p.title = T("Settings");
        p.go = [this] { showSettings(); };
    } else if (now == m_shortcutsScroll) {
        p.key = QStringLiteral("shortcuts");
        p.go = [this] { showShortcuts(); };
    } else if (now == m_profileScroll) {
        p.key = QStringLiteral("profile");
        p.title = T("Profile");
        p.go = [this] { showProfile(); };
    } else if (now == m_searchPage) {
        const QString text = m_search->text();
        const std::function<void()> view = m_searchPage->viewRestore();
        // Which of the YouTube menu's rows was lit (Home, History...): lit again.
        const int nav = m_ytMark;
        p.key = QStringLiteral("search:") + m_searchPage->viewKey();
        p.title = m_searchPage->viewTitle();
        p.go = [this, text, view, nav] {
            QWidget *was = m_pages->currentWidget();
            if (was != m_searchPage)
                m_beforeSearch = was == m_videoPage || was == m_lyricsView ? m_pages->widget(0) : was;
            {
                const QSignalBlocker quiet(m_search);
                m_search->setText(text);
            }
            m_searchTimer.stop();
            if (view)
                view();
            m_pages->setCurrentWidget(m_searchPage);
            markYouTubeMenu(nav);
        };
    } else if (m_pages->currentIndex() == 1 && m_open >= 0 && m_open < m_library.playlists().size()) {
        // By its file: the indexes move as lists are added or sorted.
        const QString path = m_library.playlists()[m_open].path;
        p.key = QStringLiteral("list:") + path;
        p.title = m_library.playlists()[m_open].name;
        p.go = [this, path] {
            const auto &all = m_library.playlists();
            for (int i = 0; i < all.size(); ++i)
                if (all[i].path == path) {
                    openPlaylist(i);
                    return;
                }
            showHome();   // the list is gone
        };
    } else if (m_pages->currentIndex() == 0) {
        p.key = QStringLiteral("home");
        p.title = T("Home");
        p.go = [this] { showHome(); };
    } else {
        const int index = m_pages->currentIndex();
        p.key = QStringLiteral("page:%1").arg(index);
        p.go = [this, index] { m_pages->setCurrentIndex(index); };
    }
    return p;
}

void MainWindow::noteVisit()
{
    // Back went to a video mpv has not opened yet: noted once it has.
    if (!m_videoArrival.isEmpty()) {
        if (m_mpv.property("path").toString() != m_videoArrival)
            return;
        m_videoArrival.clear();
    }
    const Place now = herePlace();
    if (m_navigating) {
        // Arrived by Back or Forward: no new step.
        m_navigating = false;
        m_here = now;
        updateHistoryButtons();
        return;
    }
    if (now.key == m_here.key && now.youtube == m_here.youtube) {
        m_here = now;   // the same place, maybe filled in since ("Following: loading...")
        return;
    }
    if (!m_here.key.isEmpty()) {
        m_backPlaces << m_here;
        if (m_backPlaces.size() > 50)
            m_backPlaces.removeFirst();
    }
    m_forwardPlaces.clear();
    m_here = now;
    updateHistoryButtons();
}

void MainWindow::goHistory(bool forward)
{
    QVector<Place> &from = forward ? m_forwardPlaces : m_backPlaces;
    QVector<Place> &to = forward ? m_backPlaces : m_forwardPlaces;
    if (from.isEmpty())
        return;
    m_visitSoon.stop();
    const Place target = from.takeLast();
    to << herePlace();
    m_navigating = true;
    if (m_videoFull)
        setVideoFullScreen(false);
    if (target.youtube != m_youtubeLayout)
        setYouTubeLayout(target.youtube, true, target.go);
    else if (target.go)
        target.go();
    // Even when nothing changed on screen, the arrival is noted.
    m_visitSoon.start();
}

void MainWindow::updateHistoryButtons()
{
    if (m_backButton)
        m_backButton->setEnabled(!m_backPlaces.isEmpty());
    if (m_forwardButton)
        m_forwardButton->setEnabled(!m_forwardPlaces.isEmpty());
}

// -- Recommended songs -----------------------------------------------------------

QWidget *MainWindow::buildRecommended()
{
    // A sheet rising from the page's bottom (see RecSheet): shut, only its
    // header row shows; opened, it grows upward over the page's room
    // (Batin, 2026-11-12: first a dark rule, then a card apart whose gap
    // read as a black strip).
    auto *sheet = new RecSheet;
    m_recCard = sheet;
    m_recCard->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *cardBox = new QVBoxLayout(m_recCard);
    // As much under the header row as the grip's band over it, so the row
    // sits in the middle of the shut sheet (it sat low, 2026-11-12).
    cardBox->setContentsMargins(20, RecSheet::grip(), 16, RecSheet::grip());
    m_recBox = new QWidget;
    cardBox->addWidget(m_recBox);
    auto *column = new QVBoxLayout(m_recBox);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(4);
    auto *head = new QHBoxLayout;
    m_recToggle = new QPushButton;
    m_recToggle->setObjectName("columnButton");
    m_recToggle->setCursor(Qt::PointingHandCursor);
    m_recToggle->setToolTip(T("Show or hide songs recommended for this list"));
    theme::style(m_recToggle, "font-size: 12pt; font-weight: 700; color: @text;");
    m_recRefresh = new QPushButton(T("Refresh"));
    m_recRefresh->setObjectName("link");
    m_recRefresh->setCursor(Qt::PointingHandCursor);
    m_recRefresh->setToolTip(T("Other songs"));
    m_recStatus = new QLabel;
    m_recStatus->setObjectName("heroInfo");
    head->addWidget(m_recToggle);
    head->addSpacing(10);
    head->addWidget(m_recStatus);
    head->addStretch();
    head->addWidget(m_recRefresh);
    // Off from the sheet itself, not only in Settings (Batin, 2026-12-06:
    // "did we add a close button? I couldn't find it").
    auto *recClose = new QPushButton(QString(QChar(0xE8BB)));
    recClose->setObjectName("glyph");
    recClose->setCursor(Qt::PointingHandCursor);
    recClose->setToolTip(T("Turn off recommendations (Settings > Playback turns them back on)"));
    connect(recClose, &QPushButton::clicked, this, [this] {
        QSettings().setValue("recommended/shown", false);
        updateRecCard();
        toast(T("Recommendations off. Settings > Playback turns them back on."));
    });
    head->addSpacing(12);
    head->addWidget(recClose);
    head->addSpacing(14);
    column->addLayout(head);
    m_recList = new QListWidget;
    m_recList->setObjectName("songs");
    m_recList->setMouseTracking(true);
    m_recList->setUniformItemSizes(true);
    m_recList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_recList->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_recList->setItemDelegate(new tiles::SongDelegate([this](const QModelIndex &index) {
        return m_covers.get(index.data(Qt::UserRole).toString(), ThumbnailCache::Size::Card);
    }, m_recList));
    m_recList->viewport()->installEventFilter(this);
    m_recList->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
    column->addWidget(m_recList, 1);
    m_recWanted = QSettings().value("recommended/height", 0).toInt();

    // Pulled by its top edge (the grip, the header row) it follows the
    // pointer; let go near the bottom it shuts, elsewhere it stays at that
    // height, kept for next time (Batin, 2026-11-12).
    sheet->shutHeight = [this] { return recShutHeight(); };
    sheet->onClick = [this] {
        m_recAutoArmed = false;
        setRecommendedOpen(!m_recOpen);
    };
    sheet->onDrag = [this](int height) {
        // Pulled past shut (below the song bar) the height goes under 0,
        // and -1 is "no drag": the sheet was drawn open until let go
        // (Batin, 2026-11-20).
        m_recDragHeight = qMax(0, height);
        fitRecSheet();
    };
    sheet->onDragEnd = [this](int height) {
        m_recDragHeight = -1;
        m_recAutoArmed = false;
        const int shut = recShutHeight();
        if (height < shut + 40) {
            setRecommendedOpen(false);
            return;
        }
        const int natural = recNaturalHeight();
        m_recWanted = height >= natural - 8 ? 0 : qMax(height, shut);
        QSettings().setValue("recommended/height", m_recWanted);
        setRecommendedOpen(true);
    };

    // Shut by default (it takes no room until asked for), opened with its
    // header (2026-11-12).
    setRecommendedOpen(false);
    connect(m_recToggle, &QPushButton::clicked, this, [this] {
        m_recAutoArmed = false;
        setRecommendedOpen(!m_recOpen);
    });
    // Reaching the list's end no longer pulls the sheet up (Batin,
    // 2026-12-05: it jumped up under him at the end of every list); only its
    // header or its grip open it.
    connect(m_recRefresh, &QPushButton::clicked, this, [this] {
        if (m_recPool.size() < 5)
            loadRecommended(false, true);
        else
            showRecommended(true);
    });
    connect(m_recList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        const ytmusic::Item song = m_recShown.value(m_recList->row(item));
        if (!song.id.isEmpty())
            m_searchPage->playRadio(song);
    });
    m_recList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_recList, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_recList->itemAt(pos);
        if (!item)
            return;
        const int row = m_recList->row(item);
        FadingMenu menu(this);
        menu.addAction(T("Add to this playlist"), this, [this, row] { addRecommended(row); });
        menu.addAction(T("Play with its radio"), this, [this, row] { m_searchPage->playRadio(m_recShown.value(row)); });
        menu.addAction(T("Go to artist"), this, [this, row] { goToArtist(m_recShown.value(row).artist); });
        menu.addAction(T("Don't play this song"), this, [this, row] {
            const ytmusic::Item song = m_recShown.value(row);
            setNever(song.target(), song.lineTitle(), true);
            showRecommended(false);   // another in its place
        });
        if (const QString artist = taste::mainArtist(m_recShown.value(row).lineTitle()); !artist.isEmpty())
            menu.addAction(T("Don't play this artist"), this, [this, artist] {
                setNeverArtist(artist, true);
                showRecommended(false);
            });
        menu.exec(m_recList->viewport()->mapToGlobal(pos));
    });
    m_recBox->hide();
    m_recCard->hide();
    return m_recCard;
}

void MainWindow::updateRecCard()
{
    // Only under a list's page, and only once there is something for it.
    if (m_recCard)
        m_recCard->setVisible(m_recBox && !m_recBox->isHidden() && m_pages && m_pages->currentWidget() == m_listPage &&
                              QSettings().value("recommended/shown", true).toBool());
}

void MainWindow::setRecommendedOpen(bool open)
{
    m_recOpen = open;
    m_recToggle->setText(T("Recommended  %1").arg(open ? QStringLiteral("\u25BE") : QStringLiteral("\u25B8")));
    m_recRefresh->setVisible(open);
    fitRecSheet();
}

int MainWindow::recShutHeight() const
{
    // The grip's band, the header row, as much again under it.
    int row = 0;
    for (QWidget *w : {static_cast<QWidget *>(m_recToggle), static_cast<QWidget *>(m_recStatus), static_cast<QWidget *>(m_recRefresh)})
        row = qMax(row, w->sizeHint().height());
    return 2 * RecSheet::grip() + row;
}

int MainWindow::recNaturalHeight() const
{
    // Open with every song shown: the shut sheet, the gap, the rows.
    const int rows = m_recList->count();
    if (rows == 0)
        return recShutHeight();
    return recShutHeight() + 4 + int(56 * theme::zoom()) * rows + 4;
}

void MainWindow::fitRecSheet()
{
    // The sheet's height: shut, open (all of its songs, or the height it was
    // left at), or where a drag has it. At most ~70% of the page card.
    const int shut = recShutHeight();
    // At most ~70% of the page card, and never so much that the list's page
    // has less than its folded header, its buttons, column names and two
    // songs: a smaller window, or one made smaller later, pulls a height
    // kept from before down to that too.
    const int panel = m_mainPanel ? m_mainPanel->height() : 900;
    const int limit = qMax(shut, qMin(int(panel * 0.7), panel - listheader::folded() - listPageOverhead()));
    const int most = qMax(shut, qMin(recNaturalHeight(), limit));
    int height = shut;
    if (m_recDragHeight >= 0)
        height = qBound(shut, m_recDragHeight, limit);
    else if (m_recOpen)
        height = qBound(shut, m_recWanted > 0 ? m_recWanted : recNaturalHeight(), most);
    m_recList->setVisible(height > shut + 4);
    m_recCard->setFixedHeight(height);
}

void MainWindow::loadRecommended(bool fresh, bool advance)
{
    if (m_open < 0 || m_library.playlists()[m_open].path != m_recFor)
        return;
    if (!QSettings().value("recommended/shown", true).toBool())
        return;   // turned off in Settings: nothing asked for
    if (fresh) {
        m_recPool.clear();
        m_recShown.clear();
        m_recSeen.clear();
        m_recSeed = 0;
        m_recList->clear();
    }
    const QVector<PlaylistEntry> entries = m_library.playlists()[m_open].readEntries();
    // The radio of a song near the end: the last first, then one further
    // back each time the shown ones run out. Lists made before the app kept
    // video ids (searches, imports, files) have none in their lines: the id
    // the covers were found with is used, else the song is looked up by its
    // name (2026-11-12: such lists only said "Nothing more to find").
    QString seed, query;
    for (int back = m_recSeed; back < entries.size() && seed.isEmpty() && query.isEmpty(); ++back) {
        const PlaylistEntry &e = entries[entries.size() - 1 - back];
        seed = idForTarget(e.target);
        if (seed.isEmpty()) {
            query = youtube::searchQuery(e.target);
            if (query.isEmpty())
                query = e.title.trimmed();
        }
        m_recSeed = back + 3;
    }
    m_recBox->show();
    updateRecCard();
    if (seed.isEmpty() && query.isEmpty()) {
        m_recStatus->setText(entries.isEmpty() ? T("Add a song first: they are found from its radio.")
                                               : T("Nothing more to find."));
        m_recList->clear();
        fitRecSheet();
        return;
    }
    m_recStatus->setText(T("Finding songs..."));
    const int serial = ++m_recSerial;
    const QString forList = m_recFor;
    const auto askRadio = [this, serial, forList, advance](const QString &id) {
        m_ytClient.radio(id, [this, serial, forList, advance](QVector<ytmusic::Item> items) {
            if (serial != m_recSerial || forList != m_recFor)
                return;
            for (const ytmusic::Item &it : items)
                if (!it.id.isEmpty() && !m_recSeen.contains(it.id)) {
                    m_recSeen.insert(it.id);
                    m_recPool << it;
                }
            showRecommended(advance);
        });
    };
    if (!seed.isEmpty()) {
        askRadio(seed);
        return;
    }
    // Videos, not songs: a song search would end one the user is making.
    m_ytClient.search(query, ytmusic::Kind::Video, [this, serial, forList, advance, askRadio](QVector<ytmusic::Item> items) {
        if (serial != m_recSerial || forList != m_recFor)
            return;
        if (items.isEmpty() || items.first().id.isEmpty())
            showRecommended(advance);   // what there is; Refresh tries further back
        else
            askRadio(items.first().id);
    });
}

void MainWindow::showRecommended(bool refresh)
{
    if (m_open < 0 || m_library.playlists()[m_open].path != m_recFor)
        return;
    // Never one already in the list (added since, or there from the start).
    QSet<QString> inList;
    for (const PlaylistEntry &e : m_library.playlists()[m_open].readEntries())
        inList.insert(idForTarget(e.target));
    const auto keep = [&inList](const ytmusic::Item &it) {
        return !inList.contains(it.id) && !taste::hidden(it.id, it.target(), it.lineTitle());
    };
    QVector<ytmusic::Item> next;
    QVector<ytmusic::Item> stillShown;
    for (const ytmusic::Item &it : m_recShown)
        if (keep(it))
            stillShown << it;
    // Refresh (the shown ones all still there, and more in the pool): the next five.
    if (!refresh && stillShown.size() >= 5) {
        next = stillShown;
    } else {
        if (!refresh)
            next = stillShown;
        while (next.size() < 5 && !m_recPool.isEmpty()) {
            const ytmusic::Item it = m_recPool.takeFirst();
            if (keep(it))
                next << it;
        }
    }
    m_recShown = next;
    m_recList->clear();
    for (int i = 0; i < m_recShown.size(); ++i) {
        const ytmusic::Item &it = m_recShown[i];
        auto *row = new QListWidgetItem(it.title);
        row->setData(Qt::UserRole, it.id);
        row->setData(tiles::kArtistRole, it.artist);
        row->setData(tiles::kNumberRole, QString::number(i + 1));
        row->setData(tiles::kDurationRole, it.duration.isEmpty() ? QStringLiteral(" ") : it.duration);
        row->setToolTip(T("Double-click to play, + to add to this playlist"));
        m_recList->addItem(row);
    }
    fitRecSheet();
    m_recStatus->setText(m_recShown.isEmpty() ? T("Nothing found this time.")
                                              : T("Based on the songs at the end of this list"));
    m_recBox->show();
    updateRecCard();
    // Too few left for the next Refresh: ask further back now.
    if (m_recPool.size() < 5 && !m_recShown.isEmpty() && refresh)
        loadRecommended(false);
}

void MainWindow::addRecommended(int row)
{
    if (m_open < 0 || row < 0 || row >= m_recShown.size())
        return;
    const ytmusic::Item song = m_recShown[row];
    const QString path = m_library.playlists()[m_open].path;
    if (!Playlist::append(path, {PlaylistEntry{song.lineTitle(), song.target(), {}}})) {
        toast(T("The playlist couldn't be written."));
        return;
    }
    toast(T("Added to %1").arg(m_library.playlists()[m_open].name));
    // The list shows it at its end; this one's place takes the next.
    rescan();
}

// -- A list's description ----------------------------------------------------------

void MainWindow::showDescription()
{
    if (!m_playlistDesc || m_open < 0)
        return;
    const QString text = m_library.playlists()[m_open].description;
    // On the open header only, and not in the slim bar it folds into.
    const bool room = m_playlistCover->height() > 200 * theme::zoom();
    const QString shown = text.isEmpty() ? T("Add a description") : QString(text).replace('\n', QStringLiteral("  "));
    m_playlistDesc->setText(QFontMetrics(m_playlistDesc->font()).elidedText(shown, Qt::ElideRight, qMax(60, m_playlistCover->width() - static_cast<PlaylistHeader *>(m_playlistCover)->coverRect().right() - 60)));
    m_playlistDesc->setToolTip(text.isEmpty() ? T("Click to add a description")
                                              : text + T("\n\nClick to edit"));
    theme::style(m_playlistDesc, text.isEmpty() ? "color: @muted; font-style: italic;" : "color: @textSoft;");
    m_playlistDesc->setVisible(room);
}

void MainWindow::editDescription(int index)
{
    const auto &all = m_library.playlists();
    if (index < 0 || index >= all.size())
        return;
    const QString path = all[index].path;
    bool ok = false;
    const QString text = ghost::getMultiLineText(this, T("Description"), T("A few words about %1:").arg(all[index].name),
                                                        all[index].description, &ok);
    if (!ok)
        return;
    if (!Playlist::writeDescription(path, text.left(300))) {
        toast(T("The playlist file couldn't be written."));
        return;
    }
    rescan();
}

void MainWindow::setPrivateSession(bool on)
{
    if (m_private == on)
        return;
    m_private = on;
    m_settings->setPrivate(on);
    m_nowPlaying->setPrivate(on);
    SearchPopup::setPrivate(on);
    m_profileButton->setToolTip(on ? T("Profile (private session)") : T("Profile"));
    if (m_applyPresence)
        m_applyPresence();
    toast(on ? T("Private session on: nothing is written down, Discord shows nothing")
             : T("Private session off"));
}

void MainWindow::sleepMenu(const QPoint &global)
{
    FadingMenu menu(this);
    const bool on = m_sleep.isActive() || m_sleepAtSongEnd;
    QString state = T("Sleep timer");
    if (m_sleep.isActive())
        state += T(": %1 min left").arg(qMax(1, (m_sleep.remainingTime() + 59999) / 60000));
    else if (m_sleepAtSongEnd)
        state += T(": end of this song");
    menu.addAction(state)->setEnabled(false);
    menu.addSeparator();
    for (int minutes : {5, 15, 30, 45, 60, 90})
        menu.addAction(T("%1 minutes").arg(minutes), this, [this, minutes] {
            m_sleepAtSongEnd = false;
            m_sleep.start(minutes * 60 * 1000);
            toast(T("Pausing in %1 minutes").arg(minutes));
        });
    menu.addAction(T("End of this song"), this, [this] {
        m_sleep.stop();
        m_sleepAtSongEnd = true;
        m_sleepSong = m_mpv.property("path").toString() + QString::number(m_mpv.property("playlist-pos").toInt());
        toast(T("Pausing when this song ends"));
    });
    if (on) {
        menu.addSeparator();
        menu.addAction(T("Turn off the sleep timer"), this, [this] {
            m_sleep.stop();
            m_sleepAtSongEnd = false;
            toast(T("Sleep timer off"));
        });
    }
    menu.exec(global);
}

void MainWindow::applyEqualizer(int band)
{
    if (!m_mpv.connected())
        return;
    // Measured on mpv 0.41 with a tone playing (2026-11-12): adding,
    // rebuilding and removing the filter moved the playback clock no more
    // than doing nothing did (+-40 ms of polling), and af-command changes a
    // band in place, so a slider is followed as it moves.
    const QVector<int> gains = equalizer::gains();
    if (!equalizer::enabled()) {
        m_mpv.command({"af", "remove", "@ghosteq"});
        m_eqInChain = false;
        return;
    }
    int most = 0;
    for (int g : gains)
        most = qMax(most, g);
    if (m_eqInChain) {
        // Already there: the bands change in place, a preset's ten at once,
        // with nothing rebuilt.
        for (int b = 0; b < equalizer::kBands; ++b)
            if (band < 0 || b == band)
                m_mpv.command({"af-command", "ghosteq", "g", QString::number(gains.value(b)), QStringLiteral("equalizer@b%1").arg(b)});
        m_mpv.command({"af-command", "ghosteq", "volume", QStringLiteral("%1dB").arg(-most), "volume@pre"});
        return;
    }
    // Last in the chain, after Normalize: Normalize's dynaudnorm looks some
    // seconds ahead, and with the equalizer before it a change was heard
    // only about five seconds later (Batin, 2026-12-18). Its own pre-gain
    // keeps boosts from clipping.
    m_mpv.command({"af", "remove", "@ghosteq"});
    m_mpv.command({"af", "add", QStringLiteral("@ghosteq:") + equalizer::filter(gains)});
    m_eqInChain = true;
}

void MainWindow::importSpotify()
{
    // A window of its own, not one that holds the app: a long list of
    // track links takes a while, and songs and playlists stay at hand
    // meanwhile (Batin, 2026-12-05). One at a time: asked again, it comes
    // to the front.
    if (m_spotifyImport) {
        m_spotifyImport->show();
        m_spotifyImport->raise();
        m_spotifyImport->activateWindow();
        return;
    }
    auto *dialog = new SpotifyImportDialog(this);
    m_spotifyImport = dialog;
    dialog->setWindowModality(Qt::NonModal);
    connect(dialog, &QDialog::finished, dialog, &QObject::deleteLater);
    dialog->onHiddenWhileReading = [this] {
        toast(T("Still importing from Spotify: you'll get a notification when it's ready"));
    };
    dialog->onFailedAway = [this](const QString &error) {
        notifyWindows(T("The Spotify import stopped"), error);
    };
    dialog->onImported = [this](const QString &name, const QVector<spotify::Track> &tracks, bool away) {
        // As the bot writes a Spotify list: each song a YouTube search,
        // found when it plays (songmatch picks the right upload).
        QVector<PlaylistEntry> entries;
        for (const spotify::Track &t : tracks)
            entries << PlaylistEntry{t.artist.isEmpty() ? t.title : t.artist + QStringLiteral(" - ") + t.title,
                                     QStringLiteral("ytdl://ytsearch1:%1 %2").arg(t.title, t.artist).trimmed(), {}, t.seconds};
        // Brought over before: a list of the same name with at least half its
        // songs in this one. It is brought up to date, not made twice: what is
        // new goes to its end, lengths it lacks are filled in, and nothing in
        // it is moved or taken out.
        const auto key = [](const QString &title) { return title.simplified().toLower(); };
        QHash<QString, int> lengths;
        for (const PlaylistEntry &e : std::as_const(entries))
            lengths.insert(key(e.title), e.seconds);
        QString path;
        QSet<QString> has;
        const QString home = Library::homeFolder();
        for (const Playlist &p : m_library.playlists()) {
            const QString dir = QDir::cleanPath(QFileInfo(p.path).absolutePath());
            const bool ours = dir.compare(home, Qt::CaseInsensitive) == 0 || dir.startsWith(home + '/', Qt::CaseInsensitive);
            if (!ours || !p.audio || key(p.name) != key(name))
                continue;
            QSet<QString> titles;
            for (const PlaylistEntry &e : p.readEntries())
                titles << key(e.title);
            int both = 0;
            for (const QString &t : std::as_const(titles))
                both += lengths.contains(t);
            if (both > 0 && both * 2 >= titles.size()) {
                path = p.path;
                has = titles;
                break;
            }
        }
        const bool again = !path.isEmpty();
        int filled = 0;
        if (again) {
            filled = Playlist::fillLengths(path, lengths);
            entries.removeIf([&](const PlaylistEntry &e) { return has.contains(key(e.title)); });
        } else {
            path = m_library.createPlaylist(name);
            if (path.isEmpty()) {
                ghost::Box::warning(this, T("Import from Spotify"), T("The playlist couldn't be made."));
                return;
            }
        }
        if (filled < 0 || (!entries.isEmpty() && !Playlist::append(path, entries))) {
            ghost::Box::warning(this, T("Import from Spotify"), T("The playlist file couldn't be written."));
            return;
        }
        if (again) {
            QStringList news;
            if (!entries.isEmpty())
                news << (entries.size() == 1 ? T("1 new song") : T("%1 new songs").arg(entries.size()));
            if (filled > 0)
                news << (filled == 1 ? T("1 length filled in") : T("%1 lengths filled in").arg(filled));
            toast(news.isEmpty() ? T("Already up to date: %1").arg(name)
                                 : T("Brought up to date: %1 (%2)").arg(name, news.join(QStringLiteral(", "))), 6000);
        } else {
            toast(T("Imported %1 songs: %2").arg(tracks.size()).arg(name));
        }
        // Windows' own notification, when the app was not being looked at.
        if ((away || QGuiApplication::applicationState() != Qt::ApplicationActive)) {
            m_importedPath = path;
            notifyWindows(T("Your Spotify playlist is ready"),
                          T("%1 · %2 songs").arg(name).arg(tracks.size()));
        }
        // On the YouTube side, or with a video on its page, the list waits in
        // the library: opening it took the page from the video being watched
        // (2026-12-19).
        if (away || m_youtubeLayout || m_pages->currentWidget() == m_videoPage) {
            rescan();
            return;
        }
        reopenAfter(path);
    };
    dialog->show();
}

void MainWindow::showMoreChannels(bool all)
{
    // The row clicked was the list's current one, the last: once the rows
    // were laid out again the list scrolled to keep it in view, to the very
    // bottom a moment after "Show more" (Batin, 2026-12-11). Not current, and
    // the place in the list kept.
    const int scrolled = m_ytChannels->verticalScrollBar()->value();
    m_ytChannels->setCurrentItem(nullptr);
    m_ytChannels->clearSelection();
    QTimer::singleShot(0, this, [this, scrolled, all] {
        m_ytChannels->verticalScrollBar()->setValue(all ? scrolled : 0);
    });
    m_ytChannelsAll = all;
    const int count = m_ytChannels->count();
    if (count == 0 || m_ytChannels->item(count - 1)->data(kChannelNameRole).toString() != QLatin1String("__more__"))
        return;
    for (int i = 0; i < count - 1; ++i)
        m_ytChannels->item(i)->setHidden(!all && i >= kChannelsShown);
    QListWidgetItem *more = m_ytChannels->item(count - 1);
    more->setText(m_ytCompact ? QString() : all ? T("Show less") : T("Show more"));
    more->setToolTip(all ? T("Show less") : T("Show more"));
    more->setHidden(false);
    // YouTube's arrow: down to show more, up to show less, in the place a
    // channel's picture has.
    const qreal dpr = devicePixelRatioF();
    QPixmap arrow(QSize(26, 26) * dpr);
    arrow.setDevicePixelRatio(dpr);
    arrow.fill(Qt::transparent);
    {
        QPainter p(&arrow);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(theme::c().text, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const qreal y = all ? 15.5 : 10.5, dy = all ? -5 : 5;
        p.drawPolyline(QPolygonF{QPointF(8, y), QPointF(13, y + dy), QPointF(18, y)});
    }
    more->setIcon(QIcon(arrow));
}

namespace {
// Room for a 16:9 picture beside each place in Back's list: a menu's icons
// are square at the style's small size, and a square cut of a thumbnail
// showed half of each face (Batin, 2026-12-11).
class WideMenuIcons : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;
    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override
    {
        if (metric == PM_SmallIconSize)
            return 32;
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
};
} // namespace

QIcon MainWindow::placeIcon(const Place &place)
{
    // A video's own picture, whole; the rest a glyph of its kind of page,
    // in the same 32x18 room so the names line up.
    const qreal dpr = devicePixelRatioF();
    QPixmap box(QSize(32, 18) * dpr);
    box.setDevicePixelRatio(dpr);
    box.fill(Qt::transparent);
    QPainter p(&box);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if (!place.coverId.isEmpty()) {
        const QPixmap cover = m_covers.get(place.coverId, ThumbnailCache::Size::Card);
        if (!cover.isNull()) {
            QPainterPath round;
            round.addRoundedRect(QRectF(0, 0, 32, 18), 3, 3);
            p.setClipPath(round);
            // Its middle at 16:9 (a 4:3 thumbnail has bars above and below).
            const qreal h = qMin<qreal>(cover.height(), cover.width() * 9.0 / 16.0);
            p.drawPixmap(QRectF(0, 0, 32, 18), cover, QRectF(0, (cover.height() - h) / 2.0, cover.width(), h));
            p.end();
            return QIcon(box);
        }
    }
    const QString k = place.key;
    QChar glyph(0xE80F);   // home
    if (k.startsWith(QLatin1String("video:"))) glyph = QChar(0xE714);
    else if (k == QLatin1String("lyrics")) glyph = QChar(0xE8D6);
    else if (k == QLatin1String("settings")) glyph = QChar(0xE713);
    else if (k == QLatin1String("profile")) glyph = QChar(0xE77B);
    else if (k.startsWith(QLatin1String("list:"))) glyph = QChar(0xE8FD);
    else if (k.contains(QLatin1String("results:")) || k.contains(QLatin1String("grid:"))) glyph = QChar(0xE721);
    else if (k.contains(QLatin1String("channel:")) || k.contains(QLatin1String("artist:"))) glyph = QChar(0xE77B);
    else if (k.contains(QLatin1String("album:")) || k.contains(QLatin1String("ytlist:"))) glyph = QChar(0xE8FD);
    QFont f(QStringLiteral("Segoe Fluent Icons"));
    f.setPixelSize(13);
    p.setFont(f);
    p.setPen(theme::c().dim);
    p.drawText(QRectF(0, 0, 32, 18), Qt::AlignCenter, QString(glyph));
    p.end();
    return QIcon(box);
}

void MainWindow::historyMenu(bool forward, const QPoint &global)
{
    QVector<Place> &places = forward ? m_forwardPlaces : m_backPlaces;
    if (places.isEmpty())
        return;
    WideMenuIcons wide;   // before the menu: it outlives it
    FadingMenu menu(this);
    menu.setStyle(&wide);
    const int shown = qMin<int>(places.size(), 15);
    for (int i = 0; i < shown; ++i) {
        const Place &place = places[places.size() - 1 - i];
        QString name = place.title.simplified();
        if (name.isEmpty())
            name = place.key.startsWith(QLatin1String("video:")) ? QStringLiteral("Video") : place.key;
        name = QFontMetrics(menu.font()).elidedText(name, Qt::ElideRight, 380);
        menu.addAction(placeIcon(place), name, this, [this, i, forward] {
            // The places passed over go to the other side behind this one,
            // as in a browser: walking back from there meets them in order.
            QVector<Place> &from = forward ? m_forwardPlaces : m_backPlaces;
            QVector<Place> passed;
            for (int step = 0; step < i && from.size() > 1; ++step)
                passed << from.takeLast();
            goHistory(forward);
            (forward ? m_backPlaces : m_forwardPlaces) << passed;
            updateHistoryButtons();
        });
    }
    menu.exec(global);
}
