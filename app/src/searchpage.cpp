#include "searchpage.h"
#include "searchpopup.h"
#include "episodes.h"
#include "interests.h"

#include <algorithm>

#include <QDateTime>
#include <QLocale>
#include <QVariantAnimation>
#include <QGridLayout>
#include <QRandomGenerator>
#include <memory>
#include <QApplication>

#include <QSet>

#include "channelheader.h"

#include "icons.h"
#include "listheader.h"
#include "profile.h"
#include "taste.h"
#include "theme.h"
#include "thumbnails.h"
#include "tiles.h"

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QWheelEvent>
#include <QSet>
#include <QSettings>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace {

constexpr int kSongsShown = 5;
constexpr int kVideosShown = 4;
constexpr int kPlaylistsShown = 6;

QLabel *heading(const QString &text)
{
    auto *label = new QLabel(text);
    label->setObjectName("sectionTitle");
    return label;
}

// A section: its heading with an optional "Show all" on the right, then
// whatever goes under it.
QWidget *section(const QString &title, QWidget *body, QPushButton *more = nullptr)
{
    auto *box = new QWidget;
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(8);
    auto *head = new QHBoxLayout;
    head->addWidget(heading(title));
    head->addStretch();
    if (more)
        head->addWidget(more);
    column->addLayout(head);
    column->addWidget(body);
    return box;
}

// An artist's name as two lists' spellings of it compare: case and
// YouTube's " - Topic" aside.
QString artistKey(QString name)
{
    name.remove(QStringLiteral(" - Topic"), Qt::CaseInsensitive);
    return name.simplified().toCaseFolded();
}

// Whether a song is by one of these artists (keys): the whole of its artist
// part, one of several in it ("A, B", "A & B", "A x B", "A feat. B"), or one
// the title features ("Song (feat. B)"). Holds for any artist, no list's own
// spelling assumed.
bool byArtist(const ytmusic::Item &it, const QStringList &keys)
{
    static const QRegularExpression apart(QStringLiteral(R"(\s*(?:,|&|\+|\s+x\s+|\s+feat\.?\s+|\s+ft\.?\s+|\s+with\s+)\s*)"),
                                          QRegularExpression::CaseInsensitiveOption);
    // "(with B)" only in brackets: a bare "with" is often the title's own word.
    static const QRegularExpression featured(QStringLiteral(R"([\(\[](?:feat\.?|ft\.?|with)\s+([^\)\]]+)|\s(?:feat\.?|ft\.?)\s+(.+)$)"),
                                             QRegularExpression::CaseInsensitiveOption);
    QStringList names{it.artist};
    names += it.artist.split(apart, Qt::SkipEmptyParts);
    const QRegularExpressionMatch m = featured.match(it.title);
    if (m.hasMatch())
        names += (m.captured(1).isEmpty() ? m.captured(2) : m.captured(1)).split(apart, Qt::SkipEmptyParts);
    for (const QString &name : names)
        if (keys.contains(artistKey(name)))
            return true;
    return false;
}

QPushButton *linkButton(const QString &text)
{
    auto *b = new QPushButton(text);
    b->setObjectName("link");
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

// The cover a row asks for: a video's own thumbnail by its id, or the
// picture YouTube Music gave for a playlist.
QString coverKey(const ytmusic::Item &item)
{
    return ytmusic::opensPage(item.kind) ? item.thumbnail : item.id;
}


// An artist's About (2026-11-12): a rounded card, the artist's photo dimmed
// on its left fading into it, the first three lines of the text with "Show
// more", and the source (Wikipedia's licence line) small and faint under it.
class AboutCard : public QWidget {
public:
    explicit AboutCard(std::function<QPixmap()> photo, QWidget *parent = nullptr)
        : QWidget(parent), m_photo(std::move(photo))
    {
        // The photo is a box of its own on the left; the text starts right
        // of it (main session's screen test, 2026-11-12).
        auto *column = new QVBoxLayout(this);
        column->setContentsMargins(kPad + photoSide() + 24, kPad, 24, 18);
        column->setSpacing(8);
        setMinimumHeight(photoSide() + 2 * kPad);
        m_body = new QLabel;
        m_body->setWordWrap(true);
        m_body->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_body->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        theme::style(m_body, "color: @textBright; font-size: 10.5pt;");
        m_more = new QPushButton;
        m_more->setObjectName("link");
        m_more->setCursor(Qt::PointingHandCursor);
        m_source = new QLabel;
        m_source->setWordWrap(true);
        theme::style(m_source, "color: @faint; font-size: 8pt;");
        auto *moreRow = new QHBoxLayout;
        moreRow->setContentsMargins(0, 0, 0, 0);
        moreRow->addWidget(m_more);
        moreRow->addStretch();
        column->addWidget(m_body);
        column->addLayout(moreRow);
        column->addSpacing(4);
        column->addWidget(m_source);
        connect(m_more, &QPushButton::clicked, this, [this] {
            m_open = !m_open;
            fit();
        });
    }

    void setText(const QString &about)
    {
        // YouTube Music ends the biography with where it came from.
        QString body = about.trimmed();
        QString source;
        const int from = body.lastIndexOf(QStringLiteral("From Wikipedia"));
        if (from > 0) {
            source = body.mid(from).simplified();
            body = body.left(from).trimmed();
        }
        m_body->setText(body);
        m_source->setText(source);
        m_source->setVisible(!source.isEmpty());
        m_open = false;
        fit();
        update();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        fit();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        // A tone lighter than the page, with a hairline, so its edge shows.
        QPainterPath shape;
        shape.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
        p.fillPath(shape, theme::c().raised);
        p.setPen(QPen(theme::c().line, 1));
        p.drawPath(shape);
        // The photo: a sharp rounded square, only slightly dimmed.
        const int side = photoSide();
        const QRect box(kPad, kPad, side, side);
        QPainterPath round;
        round.addRoundedRect(QRectF(box), 10, 10);
        const QPixmap photo = m_photo ? m_photo() : QPixmap();
        if (photo.isNull()) {
            p.fillPath(round, theme::c().card);
            return;
        }
        const qreal ratio = devicePixelRatioF();
        const QPixmap fitted = photo.scaled(QSize(side, side) * ratio, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const QRect src((fitted.width() - int(side * ratio)) / 2, (fitted.height() - int(side * ratio)) / 2,
                        int(side * ratio), int(side * ratio));
        p.save();
        p.setClipPath(round);
        p.drawPixmap(box, fitted, src);
        p.fillRect(box, QColor(0, 0, 0, 38));   // about 15%
        p.restore();
    }

private:
    static constexpr int kPad = 20;
    static int photoSide() { return int(150 * theme::zoom()); }

    void fit()
    {
        const int width = m_body->width() > 0 ? m_body->width() : this->width() - kPad - photoSide() - 48;
        const int shut = m_body->fontMetrics().lineSpacing() * 3;
        const int full = m_body->heightForWidth(width);
        const bool longer = full > shut + 2;
        m_more->setVisible(longer);
        m_more->setText(m_open ? QStringLiteral("Show less") : QStringLiteral("Show more"));
        m_body->setMaximumHeight(longer && !m_open ? shut : QWIDGETSIZE_MAX);
    }

    std::function<QPixmap()> m_photo;
    QLabel *m_body = nullptr;
    QLabel *m_source = nullptr;
    QPushButton *m_more = nullptr;
    bool m_open = false;
};

// Grey cards over the grid, where the videos will be, until they can all be
// shown (veilHome).
class HomeVeil : public QWidget {
public:
    HomeVeil(QListWidget *grid, tiles::VideoCardDelegate *cards) : QWidget(grid), m_grid(grid), m_cards(cards)
    {
        hide();
        m_fade.setDuration(160);
        m_fade.setStartValue(1.0);
        m_fade.setEndValue(0.0);
        connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_there = v.toReal();
            update();
        });
        connect(&m_fade, &QVariantAnimation::finished, this, &QWidget::hide);
    }
    void cover()
    {
        m_fade.stop();
        m_there = 1;
        setGeometry(m_grid->viewport()->geometry());
        show();
        raise();
        update();
    }
    void lift()
    {
        if (isVisible() && m_fade.state() != QAbstractAnimation::Running)
            m_fade.start();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (size() != m_grid->viewport()->size())
            setGeometry(m_grid->viewport()->geometry());
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(m_there);
        p.fillRect(rect(), theme::panel());
        const QSize card = m_cards->cardSize();
        const int columns = qMax(1, width() / qMax(1, card.width()));
        const QColor grey = theme::c().raised;
        const qreal z = theme::zoom();
        p.setPen(Qt::NoPen);
        p.setBrush(grey);
        for (int y = 0; y < height(); y += qMax(1, card.height()))
            for (int i = 0; i < columns; ++i) {
                const QRectF at = QRectF(i * card.width(), y, card.width(), card.height()).adjusted(8, 8, -8, -4);
                const qreal foot = at.top() + at.width() * 9 / 16;
                p.drawRoundedRect(QRectF(at.left(), at.top(), at.width(), foot - at.top()), 12, 12);
                p.drawEllipse(QRectF(at.left() + 2, foot + 10, 34 * z, 34 * z));
                p.drawRoundedRect(QRectF(at.left() + 46 * z, foot + 13, at.width() * 0.62, 11 * z), 5, 5);
                p.drawRoundedRect(QRectF(at.left() + 46 * z, foot + 13 + 20 * z, at.width() * 0.38, 9 * z), 4, 4);
            }
    }
    void mousePressEvent(QMouseEvent *event) override { event->accept(); }   // no card to open yet

private:
    QListWidget *m_grid;
    tiles::VideoCardDelegate *m_cards;
    QVariantAnimation m_fade;
    qreal m_there = 1;
};

} // namespace

SearchPage::SearchPage(ThumbnailCache &covers, QWidget *parent) : QWidget(parent), m_covers(covers)
{
    m_views = new QStackedWidget;
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(m_views);

    // -- Results --------------------------------------------------------------
    auto *content = new QWidget;
    auto *column = new QVBoxLayout(content);
    column->setContentsMargins(28, 22, 28, 28);
    column->setSpacing(26);

    // Music | YouTube: what the box searches. Remembered between runs.
    auto *modes = new QHBoxLayout;
    modes->setSpacing(8);
    m_musicMode = new QPushButton("Music");
    m_youtubeMode = new QPushButton("YouTube");
    for (QPushButton *b : {m_musicMode, m_youtubeMode}) {
        b->setObjectName("chip");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        modes->addWidget(b);
    }
    m_musicMode->setToolTip("Songs, music videos and playlists from YouTube Music");
    m_youtubeMode->setToolTip("Every video on YouTube, played here instead of in a browser");
    modes->addStretch();
    column->addLayout(modes);
    // The layout decides what the box searches now (the video button in the
    // top bar); the switch stays for the code, out of sight.
    m_musicMode->hide();
    m_youtubeMode->hide();
    m_youtube = QSettings().value("search/youtube", false).toBool();
    m_lastQuery = QSettings().value("search/last").toString();
    m_musicMode->setChecked(!m_youtube);
    m_youtubeMode->setChecked(m_youtube);
    connect(m_musicMode, &QPushButton::clicked, this, [this] { setYouTubeMode(false); });
    connect(m_youtubeMode, &QPushButton::clicked, this, [this] { setYouTubeMode(true); });

    m_status = new QLabel;
    m_status->setObjectName("heroInfo");
    m_status->setWordWrap(true);
    connect(m_status, &QLabel::linkActivated, this, [this] {
        const QString query = m_query;
        m_query.clear();
        setQuery(query);
    });
    column->addWidget(m_status);

    m_libraryChips = new QWidget;
    auto *chips = new QHBoxLayout(m_libraryChips);
    chips->setContentsMargins(0, 0, 0, 0);
    chips->setSpacing(8);
    m_librarySection = section("In your library", m_libraryChips);
    column->addWidget(m_librarySection);

    m_songsList = makeList(false);
    tiles::SongDelegate::underlineArtists(m_songsList);
    m_songsMore = linkButton("Show all");
    m_songsSection = section("Songs", m_songsList, m_songsMore);
    column->addWidget(m_songsSection);
    connect(m_songsMore, &QPushButton::clicked, this, [this] {
        const bool all = m_songsList->count() <= kSongsShown;
        fill(m_songsList, m_songs, all ? m_songs.size() : kSongsShown);
        m_songsMore->setText(all ? "Show less" : "Show all");
    });

    m_videosList = makeList(false);
    m_videosMore = linkButton("Show all");
    m_videosSection = section("Videos", m_videosList, m_videosMore);
    column->addWidget(m_videosSection);
    connect(m_videosMore, &QPushButton::clicked, this, [this] {
        const bool all = m_videosList->count() <= kVideosShown;
        fill(m_videosList, m_videos, all ? m_videos.size() : kVideosShown);
        m_videosMore->setText(all ? "Show less" : "Show all");
    });

    m_artistsList = makeList(false);
    m_artistsSection = section("Artists", m_artistsList);
    column->insertWidget(column->indexOf(m_songsSection) + 1, m_artistsSection);
    m_albumsList = makeList(false);
    m_albumsSection = section("Albums", m_albumsList);
    column->addWidget(m_albumsSection);
    for (QListWidget *list : {m_artistsList, m_albumsList})
        connect(list, &QListWidget::itemClicked, this, [this, list](QListWidgetItem *item) {
            const QVector<ytmusic::Item> &items = list == m_artistsList ? m_artists : m_albums;
            const ytmusic::Item it = items.value(item->data(tiles::kEntryRole).toInt());
            if (it.kind == ytmusic::Kind::Artist)
                openArtist(it.id, it.title);
            else
                openAlbum(it.id, it.title, it.thumbnail);
        });

    m_playlistsList = makeList(false);
    m_playlistsSection = section("Playlists", m_playlistsList);
    column->addWidget(m_playlistsSection);

    m_youtubeList = makeList(false);
    m_youtubeMore = linkButton("Show more");
    auto *moreRow = new QHBoxLayout;
    moreRow->addStretch();
    moreRow->addWidget(m_youtubeMore);
    moreRow->addStretch();
    auto *youtubeBody = new QWidget;
    auto *youtubeColumn = new QVBoxLayout(youtubeBody);
    youtubeColumn->setContentsMargins(0, 0, 0, 0);
    youtubeColumn->setSpacing(10);
    youtubeColumn->addWidget(m_youtubeList);
    youtubeColumn->addLayout(moreRow);
    m_youtubeSection = section("Videos on YouTube", youtubeBody);
    column->addWidget(m_youtubeSection);
    connect(m_youtubeMore, &QPushButton::clicked, this, &SearchPage::moreYouTube);
    // Only the stretch grows: with few results the sections stay together
    // at the top instead of spreading over the page.
    column->addStretch(1);

    m_resultsScroll = new QScrollArea;
    m_resultsScroll->setWidgetResizable(true);
    m_resultsScroll->setFrameShape(QFrame::NoFrame);
    m_resultsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_resultsScroll->setWidget(content);
    m_views->addWidget(m_resultsScroll);

    // A song plays with its radio after it; a video with the other videos
    // found; a playlist opens.
    connect(m_songsList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        playRadio(m_songs.value(item->data(tiles::kEntryRole).toInt()));
    });
    connect(m_videosList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (onPlay)
            onPlay(m_videos, QStringLiteral("Videos: %1").arg(m_query), item->data(tiles::kEntryRole).toInt(), false, false);
    });
    connect(m_youtubeList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (onPlay)
            onPlay(m_ytVideos, QStringLiteral("YouTube: %1").arg(m_query), item->data(tiles::kEntryRole).toInt(), false, false);
    });
    connect(m_playlistsList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        const ytmusic::Item p = m_playlists.value(item->data(tiles::kEntryRole).toInt());
        openPlaylist(p.id, p.title);
    });
    connect(m_playlistsList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        const ytmusic::Item p = m_playlists.value(item->data(tiles::kEntryRole).toInt());
        openPlaylist(p.id, p.title);
    });
    for (auto [list, items] : {std::pair{m_songsList, &m_songs}, std::pair{m_videosList, &m_videos}, std::pair{m_youtubeList, &m_ytVideos}}) {
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list, &QListWidget::customContextMenuRequested, this, [this, list, items](const QPoint &pos) {
            QListWidgetItem *item = list->itemAt(pos);
            if (!item)
                return;
            if (!item->isSelected()) {
                list->clearSelection();
                item->setSelected(true);
            }
            if (onMenu)
                onMenu(picked(list, *items), list->viewport()->mapToGlobal(pos));
        });
    }

    // -- A playlist -------------------------------------------------------------
    // Laid out as the library's list pages are: the same header, folding into
    // a slim bar as the songs scroll, the same columns over the songs.
    auto *listPage = new QWidget;
    auto *listColumn = new QVBoxLayout(listPage);
    listColumn->setContentsMargins(0, 0, 0, 6);
    listColumn->setSpacing(8);
    auto *back = m_listBack = linkButton(QStringLiteral("‹  Back to results"));
    connect(back, &QPushButton::clicked, this, &SearchPage::goBack);
    auto *backRow = new QHBoxLayout;
    backRow->setContentsMargins(28, 10, 28, 0);
    backRow->addWidget(back);
    backRow->addStretch();
    listColumn->addLayout(backRow);
    m_listHeader = new PlaylistHeader([this] { return listCovers(); });
    m_listHeader->setFixedHeight(listheader::tall());
    auto *kicker = m_listKicker = new QLabel("PLAYLIST ON YOUTUBE MUSIC");
    kicker->setObjectName("kicker");
    m_listTitle = new QLabel;
    m_listTitle->setObjectName("bigTitle");
    m_listTitle->setMinimumWidth(10);
    m_listTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_listInfo = new QLabel;
    m_listInfo->setObjectName("heroInfo");
    auto *headingText = new QVBoxLayout;
    headingText->setSpacing(4);
    headingText->addStretch();
    headingText->addWidget(kicker);
    headingText->addWidget(m_listTitle);
    headingText->addWidget(m_listInfo);
    m_listHeadRow = new QHBoxLayout(m_listHeader);
    m_listHeadRow->addLayout(headingText, 1);
    listColumn->addWidget(m_listHeader);

    auto *play = new icons::IconButton(icons::Icon::Play, 52, "Play");
    play->setRound(theme::accent(), theme::accentText(), theme::c().onAccent);
    theme::whenChanged(play, [play] { play->setRound(theme::accent(), theme::accentText(), theme::c().onAccent); });
    auto *shuffle = new icons::IconButton(icons::Icon::Shuffle, 38, "Shuffle all of its songs");
    m_saveButton = new QPushButton("Save to library");
    m_saveButton->setObjectName("primary");
    m_saveButton->setCursor(Qt::PointingHandCursor);
    m_saveButton->setToolTip("Adds this playlist to your library as a .m3u, to play any time");
    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(28, 4, 28, 4);
    actions->setSpacing(18);
    actions->addWidget(play);
    actions->addWidget(shuffle);
    actions->addSpacing(6);
    actions->addWidget(m_saveButton);
    actions->addStretch();
    listColumn->addLayout(actions);
    connect(play, &QAbstractButton::clicked, this, [this] {
        if (onPlay && !m_list.songs.isEmpty())
            onPlay(m_list.songs, m_list.title, 0, false, true);
    });
    connect(shuffle, &QAbstractButton::clicked, this, [this] {
        if (onPlay && !m_list.songs.isEmpty())
            onPlay(m_list.songs, m_list.title, 0, true, true);
    });
    connect(m_saveButton, &QPushButton::clicked, this, [this] {
        if (onSave && !m_list.songs.isEmpty())
            onSave(m_list.title, m_list.songs);
    });

    m_listSongs = makeList(true);
    tiles::SongDelegate::underlineArtists(m_listSongs);
    auto *songsBox = new QVBoxLayout;
    songsBox->setContentsMargins(20, 0, 16, 0);
    songsBox->setSpacing(4);
    songsBox->addWidget(listheader::plainColumns());
    songsBox->addWidget(m_listSongs, 1);
    listColumn->addLayout(songsBox, 1);
    // Not while the bar's handle is held (as on the library's pages): the
    // list's height follows the header's, and the handle jumped rows.
    connect(m_listSongs->verticalScrollBar(), &QScrollBar::valueChanged, this, &SearchPage::foldListHeader);
    connect(m_listSongs->verticalScrollBar(), &QScrollBar::sliderReleased, this, &SearchPage::foldListHeader);
    connect(m_listSongs, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (onPlay)
            onPlay(m_list.songs, m_list.title, item->data(tiles::kEntryRole).toInt(), false, true);
    });
    m_listSongs->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_listSongs, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_listSongs->itemAt(pos);
        if (!item)
            return;
        if (!item->isSelected()) {
            m_listSongs->clearSelection();
            item->setSelected(true);
        }
        if (onMenu)
            onMenu(picked(m_listSongs, m_list.songs), m_listSongs->viewport()->mapToGlobal(pos));
    });
    m_views->addWidget(listPage);

    buildArtistView();

    // -- YouTube home -----------------------------------------------------------
    auto *homePage = new QWidget;
    m_homePage = homePage;
    auto *homeColumn = new QVBoxLayout(homePage);
    homeColumn->setContentsMargins(20, 16, 12, 0);
    homeColumn->setSpacing(10);
    m_homeChips = new QWidget;
    m_homeChips->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // the chips that do not fit hide
    auto *homeChipRow = new QHBoxLayout(m_homeChips);
    homeChipRow->setContentsMargins(8, 0, 0, 0);
    homeChipRow->setSpacing(8);
    homeColumn->addWidget(m_homeChips);
    m_homeStatus = new QLabel;
    m_homeStatus->setObjectName("heroInfo");
    m_homeStatus->setWordWrap(true);
    m_homeStatus->setContentsMargins(8, 0, 0, 0);
    connect(m_homeStatus, &QLabel::linkActivated, this, [this](const QString &link) {
        if (link == QLatin1String("import-subscriptions")) {
            if (onImportSubscriptions)
                onImportSubscriptions();
            return;
        }
        m_homeStatus->hide();
        if (!refreshHome())
            fillHome(true);
    });
    homeColumn->addWidget(m_homeStatus);
    m_topicBox = new QWidget;
    {
        auto *column = new QVBoxLayout(m_topicBox);
        column->setContentsMargins(8, 4, 0, 6);
        column->setSpacing(10);
        auto *name = new QLabel(QStringLiteral("What do you like?"));
        name->setObjectName("sectionTitle");
        auto *about = new QLabel;
        about->setObjectName("heroInfo");
        about->setWordWrap(true);
        about->setText(QStringLiteral("Pick a few, or just search and watch: this page learns from what you watch, on this PC only. "
                                      "Coming from YouTube? <a href=\"import\" style=\"color: %1;\">Import your subscriptions</a>")
                           .arg(theme::accentText().name()));
        connect(about, &QLabel::linkActivated, this, [this] { if (onImportSubscriptions) onImportSubscriptions(); });
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(8);
        const QStringList topics = Interests::topics();
        for (int i = 0; i < topics.size(); ++i) {
            auto *chip = new QPushButton(topics[i]);
            chip->setObjectName("chip");
            chip->setCheckable(true);
            chip->setCursor(Qt::PointingHandCursor);
            chip->setChecked(Interests::picked().contains(topics[i]));
            connect(chip, &QPushButton::clicked, this, [this, topic = topics[i]](bool on) {
                QStringList now = Interests::picked();
                now.removeAll(topic);
                if (on)
                    now.prepend(topic);
                Interests::setPicked(now);
                m_topicSoon.start();
            });
            grid->addWidget(chip, i / 6, i % 6);
        }
        grid->setColumnStretch(6, 1);
        column->addWidget(name);
        column->addWidget(about);
        column->addLayout(grid);
    }
    m_topicBox->hide();
    homeColumn->addWidget(m_topicBox);
    // A few picked one after another make one new page.
    m_topicSoon.setSingleShot(true);
    m_topicSoon.setInterval(700);
    connect(&m_topicSoon, &QTimer::timeout, this, [this] { if (onHome()) fillHome(true); });
    m_inSight.setSingleShot(true);
    m_inSight.setInterval(2500);
    connect(&m_inSight, &QTimer::timeout, this, [this] {
        if (!onHome() || !onHomeShown || !window()->isActiveWindow())
            return;
        QStringList ids;
        const QRect view = m_homeGrid->viewport()->rect();
        for (int i = 0; i < m_homeGrid->count(); ++i)
            if (view.contains(m_homeGrid->visualItemRect(m_homeGrid->item(i)).center()))
                ids << m_homeGrid->item(i)->data(Qt::UserRole).toString();
        onHomeShown(ids);
    });
    // Back online after the Windows start (or a dropped tunnel): what came
    // to nothing is asked for again, the home and a search alike.
    connect(&m_client, &ytmusic::Client::online, this, [this] {
        if (m_home.isEmpty() && m_homeSerial > 0 && !m_homeFixed) {
            m_homeStatus->hide();
            if (!m_homeChannelId.isEmpty())
                showChannel(m_homeChannelId, m_homeChannelName);
            else
                fillHome(true);
        }
        const bool nothing = m_songs.isEmpty() && m_videos.isEmpty() && m_playlists.isEmpty() && m_ytVideos.isEmpty() &&
                             m_artists.isEmpty() && m_albums.isEmpty();
        if (nothing && !m_query.isEmpty() && m_status->isVisible()) {
            const QString query = m_query;
            m_query.clear();
            setQuery(query);
        }
    });
    m_homeGrid = new QListWidget;
    m_homeGrid->setObjectName("songs");
    m_homeGrid->setMouseTracking(true);
    m_homeGrid->setViewMode(QListView::IconMode);
    m_homeGrid->setMovement(QListView::Static);
    m_homeGrid->setFlow(QListView::LeftToRight);
    m_homeGrid->setWrapping(true);
    m_homeGrid->setResizeMode(QListView::Fixed);
    m_homeGrid->setUniformItemSizes(true);
    m_homeGrid->setSelectionMode(QAbstractItemView::ExtendedSelection);
    // No box drawn while dragging over the cards: after "Show less from" it
    // stayed and followed the mouse (Batin, 2026-12-07).
    m_homeGrid->setSelectionRectVisible(false);
    m_homeGrid->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_homeGrid->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_homeGrid->setFrameShape(QFrame::NoFrame);
    m_homeCards = new tiles::VideoCardDelegate([this](const QModelIndex &index) {
        return m_covers.get(index.data(Qt::UserRole).toString(), ThumbnailCache::Size::Card);
    }, m_homeGrid);
    m_homeCards->channelFor = [](const QModelIndex &index) { return index.data(tiles::kSubtitleRole).toString(); };
    m_homeCards->menuDots = true;
    // Channel pictures: one small image per channel from YouTube's picture
    // server, once a session, as a browser fetches them on youtube.com.
    m_avatars = new RemotePictures(this);
    {
        const QVariantMap saved = QSettings().value("youtube/avatarsByName").toMap();
        for (auto it = saved.cbegin(); it != saved.cend(); ++it)
            m_avatarByName.insert(it.key(), it.value().toString());
    }
    m_homeCards->avatarFor = [this](const QModelIndex &index) {
        return m_avatars->get(index.data(tiles::kAvatarRole).toString());
    };
    connect(m_avatars, &RemotePictures::ready, this, [this] { m_homeGrid->viewport()->update(); });
    m_homeGrid->setItemDelegate(m_homeCards);
    m_homeCards->watch(m_homeGrid);
    m_veil = new HomeVeil(m_homeGrid, m_homeCards);
    m_veilTick.setInterval(40);
    connect(&m_veilTick, &QTimer::timeout, this, [this] {
        const qint64 at = m_veilClock.elapsed();
        if (!m_homeGrid->isVisible()) {
            m_veilTick.stop();
            m_veil->hide();
            return;
        }
        if (m_homeGrid->count() == 0) {
            // Nothing came, and nothing is asked for any more.
            if (m_homeLoading)
                m_veilIdle = -1;
            else if (m_veilIdle < 0)
                m_veilIdle = at;
            if (at > 8000 || (m_veilIdle >= 0 && at - m_veilIdle > 300))
                liftVeil();
            return;
        }
        if (m_veilFrom < 0) {
            m_veilFrom = at;
            coversMissing();   // asks for them
        }
        if (m_veilWait.isEmpty() || at - m_veilFrom > 1200)
            liftVeil();
    });
    connect(&m_covers, &ThumbnailCache::ready, this, [this](const QString &id) { m_veilWait.remove(id); });
    // A channel's own page: its header over its videos (Batın, 2026-11-10).
    m_channelHeader = new ChannelHeader(m_avatars);
    m_channelHeader->hide();
    m_channelHeader->onFollow = [this](bool follow) {
        if (onFollow)
            onFollow(m_homeChannelId, m_homeChannelName, follow);
    };
    m_channelHeader->onWheel = [this](QWheelEvent *event) {
        QWheelEvent copy(event->position(), event->globalPosition(), event->pixelDelta(), event->angleDelta(),
                         event->buttons(), event->modifiers(), event->phase(), event->inverted());
        QCoreApplication::sendEvent(m_homeGrid->viewport(), &copy);
    };
    // The header and the videos as one pair with no gap of the layout's
    // between them: the gap is the header's own bottom, so the videos are
    // cut off at its edge and nothing of them shows in it (2026-11-12).
    auto *channelPair = new QWidget;
    auto *pairBox = new QVBoxLayout(channelPair);
    pairBox->setContentsMargins(0, 0, 0, 0);
    pairBox->setSpacing(0);
    pairBox->addWidget(m_channelHeader);
    // As YouTube's own tabs on a channel (Batin, 2026-12-24).
    m_channelTabs = new QWidget;
    auto *tabRow = new QHBoxLayout(m_channelTabs);
    tabRow->setContentsMargins(8, 0, 8, 8);
    tabRow->setSpacing(8);
    const QStringList tabNames{QStringLiteral("All"), QStringLiteral("Videos"), QStringLiteral("Live"), QStringLiteral("Playlists")};
    for (int i = 0; i < tabNames.size(); ++i) {
        auto *tab = new QPushButton(tabNames[i]);
        tab->setObjectName("chip");
        tab->setCheckable(true);
        tab->setCursor(Qt::PointingHandCursor);
        tab->setFocusPolicy(Qt::NoFocus);
        connect(tab, &QPushButton::clicked, this, [this, i] { setChannelTab(i); });
        tabRow->addWidget(tab);
    }
    tabRow->addStretch();
    m_channelTabs->hide();
    pairBox->addWidget(m_channelTabs);
    // Scrolled down, the header folds to one row.
    // Not while the bar's handle is held: the grid grew as the header
    // folded, the range under the mouse shrank, and the handle jumped ten
    // rows at once (Lytra's page, 2026-11-11). It folds once let go.
    // As a list's header on the music side (2026-11-12): it shrinks with the
    // scrolling, one for one, not folded at a point with a glide of its own.
    const auto foldChannel = [this] {
        QScrollBar *bar = m_homeGrid->verticalScrollBar();
        if (!bar->isSliderDown() && m_channelHeader->isVisible())
            m_channelHeader->setScrolled(bar->value());
    };
    connect(m_homeGrid->verticalScrollBar(), &QScrollBar::valueChanged, this, foldChannel);
    connect(m_homeGrid->verticalScrollBar(), &QScrollBar::sliderReleased, this, foldChannel);
    m_homeGrid->installEventFilter(this);
    m_homeGrid->viewport()->installEventFilter(this);
    pairBox->addWidget(m_homeGrid, 1);
    homeColumn->addWidget(channelPair, 1);
    m_views->addWidget(homePage);
    connect(m_homeGrid, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (item->data(tiles::kHiddenRole).toBool())
            return;   // put away: only its Undo
        if (const ytmusic::Item it = m_home.value(item->data(tiles::kEntryRole).toInt()); it.kind == ytmusic::Kind::Playlist) {
            openVideoPlaylist(it.id, it.title);
            return;
        }
        if (onHome() && onHomeOpened)
            onHomeOpened(item->data(Qt::UserRole).toString());
        if (onPlay)
            onPlay(m_home, m_homeChannel.isEmpty() ? QStringLiteral("YouTube") : m_homeChannel,
                   item->data(tiles::kEntryRole).toInt(), false, false);
    });
    m_homeGrid->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_homeGrid, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_homeGrid->itemAt(pos);
        if (!item || item->data(tiles::kHiddenRole).toBool() ||
            m_home.value(item->data(tiles::kEntryRole).toInt()).kind == ytmusic::Kind::Playlist)
            return;
        if (!item->isSelected()) {
            m_homeGrid->clearSelection();
            item->setSelected(true);
        }
        if (onMenu)
            onMenu(picked(m_homeGrid, m_home), m_homeGrid->viewport()->mapToGlobal(pos));
    });
    // Near the end of what is there, the next videos are fetched.
    connect(m_homeGrid->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        m_inSight.start();
        if (value > m_homeGrid->verticalScrollBar()->maximum() - 600)
            homeMore();
    });

    connect(&m_covers, &ThumbnailCache::ready, this, &SearchPage::refreshCovers);
    m_librarySection->hide();
    m_songsSection->hide();
    m_videosSection->hide();
    m_playlistsSection->hide();
    m_youtubeSection->hide();
}

QList<QWidget *> SearchPage::scrollAreas() const
{
    return {m_resultsScroll, m_listSongs, m_homeGrid, m_artistScroll};
}

QListWidget *SearchPage::makeList(bool scrolls)
{
    auto *list = new QListWidget;
    list->setObjectName("songs");
    list->setMouseTracking(true);
    list->setUniformItemSizes(true);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    if (!scrolls) {
        list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        // The wheel goes to the page: a list left a few pixels of its own
        // to scroll took the wheel first, and the page stopped, then jumped.
        list->setProperty("pageScrolls", true);
    }
    // The wheel (above) and the play mark in the number column (eventFilter).
    list->viewport()->installEventFilter(this);
    list->setItemDelegate(new tiles::SongDelegate([this](const QModelIndex &index) {
        return m_covers.get(index.data(Qt::UserRole).toString(), ThumbnailCache::Size::Card);
    }, list));
    // Enter plays what is selected, as a double-click does.
    list->installEventFilter(this);
    return list;
}

void SearchPage::refreshLiked()
{
    const QSet<QString> liked = likedIds ? likedIds() : QSet<QString>();
    const std::pair<QListWidget *, const QVector<ytmusic::Item> *> lists[] = {
        {m_songsList, &m_songs}, {m_listSongs, &m_list.songs}, {m_artistSongs, &m_artist.songs}};
    for (const auto &[list, items] : lists) {
        if (!list)
            continue;
        for (int row = 0; row < list->count(); ++row) {
            QListWidgetItem *item = list->item(row);
            const ytmusic::Item it = items->value(item->data(tiles::kEntryRole).toInt());
            item->setData(tiles::kLikedRole, it.kind == ytmusic::Kind::Song && liked.contains(it.id));
        }
    }
    if (m_artistLiked && !m_artist.id.isEmpty())
        fillArtistLiked();
}

void SearchPage::fill(QListWidget *list, const QVector<ytmusic::Item> &items, int shown)
{
    list->clear();
    const QSet<QString> liked = likedIds ? likedIds() : QSet<QString>();
    for (int i = 0; i < qMin(shown, int(items.size())); ++i) {
        const ytmusic::Item &it = items[i];
        auto *row = new QListWidgetItem(it.title);
        QString byline = it.artist;
        if (it.kind == ytmusic::Kind::Video && !it.extra.isEmpty())
            byline += QStringLiteral("  •  ") + it.extra;
        row->setData(tiles::kArtistRole, byline);
        row->setData(tiles::kNumberRole, QString::number(i + 1));
        // A playlist has no length; a space keeps the row's dash away.
        row->setData(tiles::kDurationRole, ytmusic::opensPage(it.kind) ? QStringLiteral(" ")
                                          : !it.duration.isEmpty() ? it.duration
                                          // A song with no length given (an artist's top songs) shows
                                          // none; only a video without one is live.
                                          : it.kind == ytmusic::Kind::Video ? QStringLiteral("LIVE") : QStringLiteral(" "));
        row->setData(tiles::kAddedRole, it.kind == ytmusic::Kind::Song ? (it.album.isEmpty() ? it.extra : it.album) : ytmusic::opensPage(it.kind) ? it.extra : QString());
        row->setData(tiles::kEntryRole, i);
        row->setData(tiles::kLikedRole, it.kind == ytmusic::Kind::Song && liked.contains(it.id));
        row->setData(Qt::UserRole, coverKey(it));
        row->setToolTip(ytmusic::opensPage(it.kind) ? QStringLiteral("Click to open") : QStringLiteral("Double-click to play"));
        list->addItem(row);
    }
    if (list != m_listSongs)
        fitHeight(list);
}

void SearchPage::fitHeight(QListWidget *list)
{
    const int row = list->sizeHintForRow(0) > 0 ? list->sizeHintForRow(0) : int(56 * theme::zoom());
    list->setFixedHeight(row * list->count() + 4);
}

QVector<ytmusic::Item> SearchPage::picked(QListWidget *list, const QVector<ytmusic::Item> &items) const
{
    QList<QListWidgetItem *> chosen = list->selectedItems();
    std::sort(chosen.begin(), chosen.end(), [list](QListWidgetItem *a, QListWidgetItem *b) { return list->row(a) < list->row(b); });
    QVector<ytmusic::Item> out;
    for (QListWidgetItem *item : chosen)
        out << items.value(item->data(tiles::kEntryRole).toInt());
    return out;
}

void SearchPage::setStatus(const QString &text)
{
    m_status->setText(text);
    m_status->setVisible(!text.isEmpty());
}

void SearchPage::updateEmpty()
{
    if (m_pending > 0)
        return;
    const bool nothing = m_songs.isEmpty() && m_videos.isEmpty() && m_playlists.isEmpty() && m_ytVideos.isEmpty() &&
                         m_artists.isEmpty() && m_albums.isEmpty();
    // Nothing came because nothing answered: say so, with a way to ask again,
    // rather than "nothing found" (the computer had just started, 2026-11-09).
    if (nothing && m_client.unreachable()) {
        setStatus(QStringLiteral("Can't reach %1 right now. Check your connection, then "
                                 "<a href=\"retry\" style=\"color: %2;\">try again</a>.")
                      .arg(m_youtube ? QStringLiteral("YouTube") : QStringLiteral("YouTube Music"),
                           theme::accentText().name()));
        return;
    }
    if (m_youtube) {
        setStatus(nothing ? QStringLiteral("Nothing found on YouTube for “%1”. If every search says this, "
                                           "YouTube may be out of reach from here.").arg(m_query)
                          : QString());
        return;
    }
    setStatus(nothing ? QStringLiteral("Nothing found on YouTube Music for “%1”. If every search says this, "
                                       "YouTube Music may be out of reach from here.").arg(m_query)
                      : QString());
}

void SearchPage::setQuery(const QString &text)
{
    const QString query = text.trimmed();
    // The same search again: nothing to ask when its results are what the
    // page shows. When it shows something else (an artist's page opened by
    // "Go to artist" kept the old search under it), the search is made
    // again: returning here left that page up (Batın, 2026-11-12).
    if (query == m_query && !query.isEmpty()) {
        const bool shown = m_youtube ? m_views->currentWidget() == m_homePage && m_homeSearch &&
                                           m_homeChannel == query
                                     : m_views->currentIndex() == 0;
        if (shown)
            return;
    }
    m_query = query;
    // The music side's last search, for its Back to results; YouTube's are
    // its own (2026-11-12).
    if (!m_youtube && !query.isEmpty() && query != m_lastQuery) {
        m_lastQuery = query;
        if (!SearchPopup::isPrivate())
            QSettings().setValue("search/last", query);
    }
    const int serial = ++m_serial;
    showResults();
    m_songs.clear();
    m_videos.clear();
    m_playlists.clear();
    m_artists.clear();
    m_albums.clear();
    m_ytVideos.clear();
    m_ytNext.clear();
    m_pending = 0;
    for (QListWidget *list : {m_songsList, m_videosList, m_playlistsList, m_youtubeList, m_artistsList, m_albumsList})
        list->clear();
    m_artistsSection->hide();
    m_albumsSection->hide();
    m_songsSection->hide();
    m_videosSection->hide();
    m_playlistsSection->hide();
    m_youtubeSection->hide();
    if (query.isEmpty()) {
        setStatus({});
        m_librarySection->hide();
        return;
    }

    // A video's link pasted on the YouTube side plays it there as the video
    // it is. It went down the music side's way for song links and came up
    // as a song radio there (Batin, 2026-12-05). Its title and channel come
    // from YouTube's own search for its id, which finds it first.
    if (m_youtube && !query.contains(QLatin1String("music.youtube.com"), Qt::CaseInsensitive) &&
        ytmusic::playlistIdIn(query).isEmpty()) {
        const QString videoId = ytmusic::videoIdIn(query);
        if (!videoId.isEmpty()) {
            m_query.clear();   // the same link pasted again plays it again
            // "Copy link at 3:24" from here, or YouTube's own: that second.
            static const QRegularExpression when(QStringLiteral(R"([?&#](?:t|start)=(?:(\d+)h)?(?:(\d+)m)?(?:(\d+)s?)?(?:[&#]|$))"));
            const auto asked = when.match(query);
            const double at = asked.captured(1).toInt() * 3600 + asked.captured(2).toInt() * 60 + asked.captured(3).toInt();
            m_client.searchYouTube(videoId, QString(), [this, serial, videoId, at](QVector<ytmusic::Item> found, QString) {
                if (serial != m_serial || !onPlay)
                    return;
                ytmusic::Item video;
                for (const ytmusic::Item &it : found)
                    if (it.id == videoId) {
                        video = it;
                        break;
                    }
                if (video.id.isEmpty()) {
                    video.kind = ytmusic::Kind::Video;
                    video.id = videoId;
                    video.title = QStringLiteral("YouTube video");
                }
                video.at = at;
                onPlay({video}, video.title, 0, false, false);
            });
            return;
        }
    }

    noteView(QStringLiteral("results:") + query, [this, query] {
        if (m_youtube)
            setYouTubeMode(false);
        if (m_query == query)
            showResults();
        else
            setQuery(query);
    });

    // A pasted link: its playlist opens; a song or video link shows that
    // one, ready to play with its radio.
    const QString listId = ytmusic::playlistIdIn(query);
    const QString videoId = ytmusic::videoIdIn(query);
    m_librarySection->hide();
    if (!listId.isEmpty()) {
        setStatus({});
        m_listFromLink = true;
        openPlaylist(listId, QString());
        return;
    }
    if (query.contains(QLatin1String("open.spotify.com"))) {
        setStatus("Spotify links can't be read here yet. Paste it to the Ghost Engine bot on Discord, then !export: "
                  "the .m3u it gives you lands in your library.");
        return;
    }
    if (!videoId.isEmpty()) {
        setStatus("Finding the song...");
        m_pending = 1;
        m_client.radio(videoId, [this, serial](QVector<ytmusic::Item> items) {
            if (serial != m_serial)
                return;
            m_pending = 0;
            if (!items.isEmpty()) {
                m_songs = {items.first()};
                fill(m_songsList, m_songs, 1);
                m_songsMore->hide();
                m_songsSection->show();
            }
            updateEmpty();
        });
        return;
    }
    if (query.startsWith(QLatin1String("http"), Qt::CaseInsensitive)) {
        // A link with nothing to open here; searching its text finds nonsense.
        setStatus("This link can't be opened here. Paste a YouTube or YouTube Music link to a song or a playlist. "
                  "Mixes made for one viewer (“My mix”) can't be read.");
        return;
    }

    if (m_youtube) {
        searchInGrid(query);
        return;
    }
    // Lists in the library whose name matches, as chips.
    QLayout *chips = m_libraryChips->layout();
    while (QLayoutItem *child = chips->takeAt(0)) {
        delete child->widget();
        delete child;
    }
    const QVector<LibraryMatch> matches = libraryMatches ? libraryMatches(query) : QVector<LibraryMatch>();
    for (int i = 0; i < qMin(6, int(matches.size())); ++i) {
        auto *chip = new QPushButton(matches[i].name);
        chip->setObjectName("chip");
        chip->setCursor(Qt::PointingHandCursor);
        const QString path = matches[i].path;
        connect(chip, &QPushButton::clicked, this, [this, path] { if (onOpenLibrary) onOpenLibrary(path); });
        chips->addWidget(chip);
    }
    static_cast<QHBoxLayout *>(chips)->addStretch();
    m_librarySection->setVisible(!matches.isEmpty());

    setStatus("Searching YouTube Music...");
    m_pending = 5;
    m_client.search(query, ytmusic::Kind::Song, [this, serial](QVector<ytmusic::Item> items) {
        if (serial != m_serial)
            return;
        --m_pending;
        m_songs = items;
        fill(m_songsList, m_songs, kSongsShown);
        m_songsMore->setText("Show all");
        m_songsMore->setVisible(m_songs.size() > kSongsShown);
        m_songsSection->setVisible(!m_songs.isEmpty());
        updateEmpty();
    });
    m_client.search(query, ytmusic::Kind::Video, [this, serial](QVector<ytmusic::Item> items) {
        if (serial != m_serial)
            return;
        --m_pending;
        m_videos = items;
        fill(m_videosList, m_videos, kVideosShown);
        m_videosMore->setText("Show all");
        m_videosMore->setVisible(m_videos.size() > kVideosShown);
        m_videosSection->setVisible(!m_videos.isEmpty());
        updateEmpty();
    });
    m_client.search(query, ytmusic::Kind::Playlist, [this, serial](QVector<ytmusic::Item> items) {
        if (serial != m_serial)
            return;
        --m_pending;
        m_playlists = items.mid(0, kPlaylistsShown);
        fill(m_playlistsList, m_playlists, kPlaylistsShown);
        m_playlistsSection->setVisible(!m_playlists.isEmpty());
        updateEmpty();
    });
    // After the songs, whose search starts a new serial.
    m_client.search(query, ytmusic::Kind::Artist, [this, serial](QVector<ytmusic::Item> items) {
        if (serial != m_serial)
            return;
        --m_pending;
        m_artists = items.mid(0, 3);
        fill(m_artistsList, m_artists, m_artists.size());
        m_artistsSection->setVisible(!m_artists.isEmpty());
        updateEmpty();
    });
    m_client.search(query, ytmusic::Kind::Album, [this, serial](QVector<ytmusic::Item> items) {
        if (serial != m_serial)
            return;
        --m_pending;
        m_albums = items.mid(0, 4);
        fill(m_albumsList, m_albums, m_albums.size());
        m_albumsSection->setVisible(!m_albums.isEmpty());
        updateEmpty();
    });
}

void SearchPage::setYouTubeMode(bool youtube)
{
    m_musicMode->setChecked(!youtube);
    m_youtubeMode->setChecked(youtube);
    if (youtube == m_youtube)
        return;
    m_youtube = youtube;
    QSettings().setValue("search/youtube", youtube);
    // Each side searches only its own: what the other side searched is not
    // carried over and asked again here (2026-11-12).
    m_query.clear();
    setQuery(QString());
}

void SearchPage::prepareYouTubeHome()
{
    if (m_home.isEmpty() && !m_homeLoading)
        fillHome(true);
}

bool SearchPage::onHome() const
{
    return isVisible() && m_views->currentWidget() == m_homePage && m_homeChannel.isEmpty() && m_homeChannelId.isEmpty() &&
           !m_homeSearch && !m_homeFixed;
}

static constexpr qint64 kHomeKeeps = 15 * 60;   // seconds

void SearchPage::showTopics()
{
    m_topicBox->setVisible(m_homeChannel.isEmpty() && m_homeChannelId.isEmpty() && !m_homeSearch && !m_homeFixed &&
                           wantsTopics && wantsTopics());
}

void SearchPage::putAway(const QString &id)
{
    for (int i = 0; i < m_homeGrid->count(); ++i)
        if (m_homeGrid->item(i)->data(Qt::UserRole).toString() == id) {
            delete m_homeGrid->takeItem(i);
            return;   // its place in m_home stays: the others are numbered by it
        }
}

void SearchPage::showYouTubeHome()
{
    showChannelHeader(false);
    if (!m_youtube)
        setYouTubeMode(true);
    m_views->setCurrentWidget(m_homePage);
    // The chips: All, then the channels watched most.
    QLayout *chips = m_homeChips->layout();
    while (QLayoutItem *child = chips->takeAt(0)) {
        delete child->widget();
        delete child;
    }
    QStringList names{QString()};
    if (watchedChannels)
        names += watchedChannels().mid(0, 10);
    for (const QString &name : names) {
        auto *chip = new QPushButton(name.isEmpty() ? QStringLiteral("All") : name);
        chip->setObjectName("chip");
        chip->setCheckable(true);
        chip->setChecked(name == m_homeChannel);
        chip->setCursor(Qt::PointingHandCursor);
        connect(chip, &QPushButton::clicked, this, [this, name] { homeChip(name); });
        chips->addWidget(chip);
    }
    static_cast<QHBoxLayout *>(chips)->addStretch();
    if (m_homeFixed || m_homeSearch || !m_homeChannelId.isEmpty()) {
        m_homeFixed = false;
        m_homeSearch = false;
        m_homeChannelId.clear();
        m_homeChannel.clear();
        for (QPushButton *chip : m_homeChips->findChildren<QPushButton *>())
            chip->setChecked(chip->text() == QLatin1String("All"));
        fillHome(true);
    } else if (m_home.isEmpty() && !m_homeLoading) {
        fillHome(true);
    } else if (m_homeChannel.isEmpty() && !(goingBack && goingBack()) &&
               ((homeVersion && homeVersion() != m_homeVersion) || QDateTime::currentSecsSinceEpoch() - m_homeMade > kHomeKeeps)) {
        // Something was watched since, or it is a quarter old: Home follows, as
        // it is opened, not only on F5 or the next start. Gone Back to, it is
        // as it was left.
        fillHome(true);
    }
    QTimer::singleShot(0, this, [this] {
        fitHomeGrid();
        veilHome();
    });
    // Back on Home: the loading that stopped while it was out of sight
    // (a video's page) goes on until the window is full again (Batin,
    // 2026-11-20: ten cards and nothing to scroll for more).
    QTimer::singleShot(200, this, [this] {
        const QScrollBar *bar = m_homeGrid->verticalScrollBar();
        if (m_homeGrid->isVisible() && bar->maximum() - bar->value() < 600)
            homeMore();
    });
    noteView(QStringLiteral("ythome"), [this] { showYouTubeHome(); });
}

ytmusic::Item SearchPage::videoAt(const QWidget *viewport, const QPoint &at, bool leftClick) const
{
    const bool grid = m_homeGrid && viewport == m_homeGrid->viewport();
    QListWidget *list = grid ? m_homeGrid : m_youtubeList && viewport == m_youtubeList->viewport() ? m_youtubeList : nullptr;
    QListWidgetItem *item = list ? list->itemAt(at) : nullptr;
    if (!item || item->data(tiles::kHiddenRole).toBool())
        return {};
    const QRectF rect(list->visualItemRect(item));
    if (grid && (!tiles::VideoCardDelegate::cardRect(rect).contains(at) ||
                 (leftClick && tiles::VideoCardDelegate::dotsRect(rect).contains(at))))
        return {};
    const ytmusic::Item it = (grid ? m_home : m_ytVideos).value(item->data(tiles::kEntryRole).toInt());
    return it.kind == ytmusic::Kind::Video ? it : ytmusic::Item();
}

void SearchPage::refreshProgress()
{
    // A page gone back to kept the lines it was filled with: the video just
    // watched had none (tried, 2026-12-19).
    if (!m_homeGrid || !progressFor)
        return;
    for (int i = 0; i < m_homeGrid->count(); ++i) {
        QListWidgetItem *card = m_homeGrid->item(i);
        const QString id = card->data(Qt::UserRole).toString();
        if (!id.isEmpty() && card->data(tiles::kProgressRole).isValid())
            card->setData(tiles::kProgressRole, progressFor(id));
    }
}

void SearchPage::showVideos(const QString &title, const QVector<ytmusic::Item> &items)
{
    showYouTubeHome();
    ++m_homeSerial;
    m_homeFixed = true;
    showTopics();
    m_homeSearch = false;
    m_homeChannelId.clear();
    m_homeLoading = false;
    leaveHome();
    m_home.clear();
    m_homeSeen.clear();
    m_homeGrid->clear();
    for (QPushButton *chip : m_homeChips->findChildren<QPushButton *>())
        chip->setChecked(false);
    m_homeStatus->setText(title);
    m_homeStatus->show();
    appendHome(items);
    m_homeGrid->verticalScrollBar()->setValue(0);    // "Following: loading..." and "Following" are one place.
    noteView(QStringLiteral("videos:") + title.section(QLatin1Char(':'), 0, 0),
             [this, title, items] { showVideos(title, items); });
}

// "FearZ - Topic" on a card is "FearZ" in History: one key for both.
static QString avatarKey(const QString &channel)
{
    QString key = channel.trimmed().toLower();
    if (key.endsWith(QLatin1String(" - topic")))
        key.chop(8);
    return key;
}

void SearchPage::rememberAvatar(const QString &channel, const QString &url)
{
    const QString key = avatarKey(channel);
    const QString full = url.startsWith(QLatin1String("//")) ? QStringLiteral("https:") + url : url;
    if (full.isEmpty() || key.isEmpty() || m_avatarByName.value(key) == full)
        return;
    m_avatarByName.insert(key, full);
    if (m_avatarNamesDirty)
        return;
    m_avatarNamesDirty = true;
    QTimer::singleShot(3000, this, [this] {
        m_avatarNamesDirty = false;
        QVariantMap keep;
        for (auto a = m_avatarByName.cbegin(); a != m_avatarByName.cend() && keep.size() < 800; ++a)
            keep.insert(a.key(), a.value());
        QSettings().setValue("youtube/avatarsByName", keep);
    });
}

bool SearchPage::showingVideos(const QString &title) const
{
    return m_homeFixed && m_homeGrid->isVisible() && m_homeStatus->text() == title;
}

int SearchPage::homeScroll() const
{
    return m_homeGrid->verticalScrollBar()->value();
}

void SearchPage::setHomeScroll(int value)
{
    // After the grid has laid its items out, or the bar is still short.
    QTimer::singleShot(0, this, [this, value] { m_homeGrid->verticalScrollBar()->setValue(value); });
}

int SearchPage::appendHome(const QVector<ytmusic::Item> &items)
{
    int added = 0;
    // The home made for the viewer (All): at most three of a channel, so one
    // channel watched lately does not fill it as the Following page would
    // (Batın, 2026-11-12).
    const bool mixed = m_homeChannel.isEmpty() && m_homeChannelId.isEmpty() && !m_homeSearch && !m_homeFixed;
    // Disliked here (the video page's Dislike): never on the home again.
    const QStringList disliked = mixed ? QSettings().value("youtube/disliked").toStringList() : QStringList();
    for (const ytmusic::Item &it : items) {
        if (m_homeSeen.contains(it.id) || disliked.contains(it.id))
            continue;
        const QString channel = it.channelId.isEmpty() ? it.artist : it.channelId;
        if (mixed && !channel.isEmpty() && m_homeByChannel.value(channel) >= 3)
            continue;
        if (mixed && !it.channelId.isEmpty() &&
            QSettings().value("youtube/showLess").toStringList().contains(it.channelId))
            continue;   // "Show less from this channel"
        m_homeSeen.insert(it.id);
        if (!channel.isEmpty())
            ++m_homeByChannel[channel];
        const int i = m_home.size();
        m_home << it;
        auto *row = new QListWidgetItem(it.title);
        QString byline = it.artist;
        if (!it.extra.isEmpty())
            byline += QStringLiteral("  \u00b7  ") + it.extra;
        row->setData(tiles::kSubtitleRole, byline);
        row->setData(tiles::kDurationRole, it.duration.isEmpty() && !m_homeFixed ? QStringLiteral("LIVE") : it.duration);
        row->setData(tiles::kEntryRole, i);
        row->setData(Qt::UserRole, it.kind == ytmusic::Kind::Playlist ? it.thumbnail : it.id);   // whose picture it wears
        if (progressFor)
            row->setData(tiles::kProgressRole, progressFor(it.id));
        QString avatar = it.avatar.startsWith(QLatin1String("//")) ? QStringLiteral("https:") + it.avatar : it.avatar;
        if (!avatar.isEmpty() && !it.channelId.isEmpty())
            m_avatarOf.insert(it.channelId, avatar);
        if (avatar.isEmpty())
            avatar = m_avatarOf.value(it.channelId);
        rememberAvatar(it.artist, avatar);
        if (avatar.isEmpty())
            avatar = m_avatarByName.value(avatarKey(it.artist));
        row->setData(tiles::kAvatarRole, avatar);
        row->setToolTip(it.title + QStringLiteral("\n") + byline);
        m_homeGrid->addItem(row);
        ++added;
    }
    return added;
}

void SearchPage::searchInGrid(const QString &query)
{
    showChannelHeader(false);
    m_homeChannelId.clear();
    // YouTube's results as its home's cards (channel pictures, length,
    // views), page after page as it is scrolled, the chips above.
    m_views->setCurrentWidget(m_homePage);
    ++m_homeSerial;
    m_homeFixed = false;
    m_homeSearch = true;
    m_homeLoading = false;
    leaveHome();
    m_home.clear();
    m_homeSeen.clear();
    m_homeSeeded.clear();
    m_homeSeeds.clear();
    m_homeNext.clear();
    m_homeGrid->clear();
    veilHome();
    m_homeChannel = query;
    for (QPushButton *chip : m_homeChips->findChildren<QPushButton *>())
        chip->setChecked(false);
    m_homeStatus->setText(QStringLiteral("Results for \u201c%1\u201d").arg(query));
    m_homeStatus->show();
    m_homeGrid->verticalScrollBar()->setValue(0);
    homeMore();
    QTimer::singleShot(0, this, &SearchPage::fitHomeGrid);
    noteView(QStringLiteral("grid:") + query, [this, query] {
        if (!m_youtube)
            setYouTubeMode(true);
        searchInGrid(query);
    });
}

void SearchPage::showChannelOf(const ytmusic::Item &video)
{
    if (!video.channelId.isEmpty()) {
        showChannel(video.channelId, video.artist);
        return;
    }
    // Gone on to something else before the answer came: that stays.
    const auto still = [this, id = video.id] {
        return isVisible() && m_views->currentWidget() == m_homePage &&
               std::any_of(m_home.cbegin(), m_home.cend(), [&id](const ytmusic::Item &it) { return it.id == id; });
    };
    m_client.channelOf(video.id, [this, video, still](const ytmusic::Item &channel) {
        if (!still())
            return;
        if (!channel.channelId.isEmpty())
            showChannel(channel.channelId, video.artist.isEmpty() ? channel.artist : video.artist);
        else if (onToast)
            onToast(video.artist.isEmpty() ? QStringLiteral("Couldn't open the channel. Try again in a moment.")
                                           : QStringLiteral("Couldn't open %1's channel. Try again in a moment.").arg(video.artist));
    });
}

void SearchPage::showChannel(const QString &channelId, const QString &name)
{
    if (channelId.isEmpty())
        return;
    if (m_views->currentWidget() != m_homePage)
        showYouTubeHome();
    m_views->setCurrentWidget(m_homePage);
    ++m_homeSerial;
    m_homeFixed = false;
    m_homeSearch = false;
    m_homeLoading = false;
    leaveHome();
    m_home.clear();
    m_homeSeen.clear();
    m_homeSeeded.clear();
    m_homeSeeds.clear();
    m_homeNext.clear();
    m_homeGrid->clear();
    veilHome();
    m_homeChannel.clear();
    m_homeChannelId = channelId;
    m_homeChannelName = name;
    for (QPushButton *chip : m_homeChips->findChildren<QPushButton *>())
        chip->setChecked(false);
    m_homeStatus->hide();
    m_channelTab = 0;
    m_channelLive = {};
    m_channelTabEmpty = false;
    {
        const auto tabs = m_channelTabs->findChildren<QPushButton *>();
        for (int i = 0; i < tabs.size(); ++i)
            tabs[i]->setChecked(i == 0);
    }
    m_channelHeader->reset(channelId, name);
    m_channelHeader->setFollowed(isFollowed && isFollowed(channelId));
    showChannelHeader(true);
    m_homeGrid->verticalScrollBar()->setValue(0);
    homeMore();
    // On air now: its stream leads the videos, the picture ringed in red.
    m_client.liveNow(channelId, [this, channelId](const ytmusic::Item &live) {
        if (channelId != m_homeChannelId || live.id.isEmpty())
            return;
        m_channelHeader->setLive(true);
        ytmusic::Item first = live;
        first.artist = m_homeChannelName;
        m_channelHeader->onWatchLive = [this, first] {
            if (onPlay)
                onPlay({first}, m_homeChannelName, 0, false, false);
        };
        m_channelLive = first;
        pinLive();
    });
    QTimer::singleShot(0, this, &SearchPage::fitHomeGrid);
    if (onChannelShown)
        onChannelShown(channelId, name);
    noteView(QStringLiteral("channel:") + channelId, [this, channelId, name] { showChannel(channelId, name); }, name);
}

void SearchPage::pinLive()
{
    // What is on air is no video of the channel's yet: it leads All, and
    // Videos is its videos alone (Batin, 2026-12-24).
    if (m_channelTab != 0 || m_channelLive.id.isEmpty() || m_home.value(0).id == m_channelLive.id)
        return;
    QVector<ytmusic::Item> items{m_channelLive};
    for (const ytmusic::Item &it : std::as_const(m_home))
        if (it.id != m_channelLive.id)
            items << it;
    m_home.clear();
    m_homeSeen.clear();
    m_homeGrid->clear();
    appendHome(items);
}

void SearchPage::setChannelTab(int tab)
{
    const auto tabs = m_channelTabs->findChildren<QPushButton *>();
    for (int i = 0; i < tabs.size(); ++i)
        tabs[i]->setChecked(i == tab);
    if (tab == m_channelTab || m_homeChannelId.isEmpty())
        return;
    m_channelTab = tab;
    m_channelTabEmpty = false;
    ++m_homeSerial;
    m_homeLoading = false;
    leaveHome();
    m_home.clear();
    m_homeSeen.clear();
    m_homeNext.clear();
    m_homeGrid->clear();
    veilHome();
    pinLive();
    m_homeLoading = false;
    homeMore();
}

void SearchPage::openVideoPlaylist(const QString &id, const QString &title)
{
    const int serial = m_homeSerial;
    m_client.videoPlaylist(id, [this, serial, title](const QVector<ytmusic::Item> &videos) {
        if (serial != m_homeSerial || !isVisible())
            return;   // gone on to something else meanwhile
        if (!videos.isEmpty())
            showVideos(title, videos);
        else if (onToast)
            onToast(QStringLiteral("This playlist couldn't be read. Try again in a moment."));
    });
}

bool SearchPage::refreshHome()
{
    // Asked for by Batin (2026-12-05), as a browser's F5.
    if (!isVisible() || m_views->currentWidget() != m_homePage || m_homeSearch)
        return false;
    if (!m_homeChannelId.isEmpty()) {
        showChannel(m_homeChannelId, m_homeChannelName);
        return true;
    }
    if (m_homeFixed)
        return false;
    m_homeGrid->verticalScrollBar()->setValue(0);
    if (!m_homeChannel.isEmpty())
        homeChip(m_homeChannel);
    else {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        m_homeAsked.removeIf([now](qint64 at) { return now - at >= kHomeKeeps; });
        m_homeFromKept = m_homeAsked.size() >= 3;
        if (!m_homeFromKept)
            m_homeAsked << now;
        fillHome(true);
        m_homeFromKept = false;
    }
    return true;
}

void SearchPage::homeChip(const QString &channel)
{
    showChannelHeader(false);
    m_homeChannelId.clear();
    m_homeSearch = false;
    m_homeFixed = false;
    m_homeChannel = channel;
    for (QPushButton *chip : m_homeChips->findChildren<QPushButton *>())
        chip->setChecked(chip->text() == (channel.isEmpty() ? QStringLiteral("All") : channel));
    fillHome(true);
}

void SearchPage::leaveHome()
{
    // The page about to go: what was in view, or the first screenfuls.
    if (m_homeOfAll && m_homeGrid->count() > 0) {
        QSet<QString> page;
        const int foot = m_homeGrid->isVisible() ? m_homeGrid->viewport()->height() : 0;
        for (int i = 0; i < m_homeGrid->count(); ++i)
            if (i < 16 || m_homeGrid->visualItemRect(m_homeGrid->item(i)).top() < foot)
                page.insert(m_homeGrid->item(i)->data(Qt::UserRole).toString());
        m_homeLately << page;
        while (m_homeLately.size() > 4)
            m_homeLately.removeFirst();
    }
    m_homeOfAll = false;
}

const SearchPage::Kept *SearchPage::kept(const QString &key) const
{
    const auto it = m_kept.constFind(key);
    return it != m_kept.cend() && QDateTime::currentSecsSinceEpoch() - it->at < kHomeKeeps ? &*it : nullptr;
}

void SearchPage::keep(const QString &key, const QVector<ytmusic::Item> &items, const QString &said)
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    for (auto it = m_kept.begin(); it != m_kept.end();)
        it = now - it->at >= kHomeKeeps ? m_kept.erase(it) : std::next(it);
    if (!items.isEmpty() || !said.isEmpty())   // nothing is an answer that failed: asked again
        m_kept.insert(key, {now, items, said});
}

void SearchPage::fillHome(bool reset)
{
    if (reset) {
        leaveHome();
        m_homeOfAll = m_homeChannel.isEmpty();
        ++m_homeSerial;
        m_home.clear();
        m_homeSeen.clear();
        m_homeSeeded.clear();
        m_homeNext.clear();
        m_homeGrid->clear();
        veilHome();
        m_homeLoading = false;
        m_homeSeeds = watchedVideos ? watchedVideos() : QStringList();
        for (const QString &id : m_homeSeeds)
            m_homeSeen.insert(id);   // watched already: not offered again
        m_homeSeeds = m_homeSeeds.mid(0, 18);
        m_homeTitles.clear();
        m_homeLive = 0;
        m_homeVersion = homeVersion ? homeVersion() : 0;
        m_homeMade = QDateTime::currentSecsSinceEpoch();
        m_taste = homeTaste && m_homeChannel.isEmpty() ? homeTaste() : HomeTaste();
        if (!m_taste.seeds.isEmpty())
            m_homeSeeds = m_taste.seeds;
        m_homeByChannel.clear();
        m_homeTurn = 0;
        // What was searched on the YouTube side lately, beside what was
        // watched: the home follows both (Batın, 2026-11-12).
        // The channels followed: their newest videos take a turn too.
        m_homeFollow.clear();
        m_homeFollowAll.clear();
        if (m_homeChannel.isEmpty())
            for (const QString &line : QSettings().value("youtube/following").toStringList()) {
                const QString id = line.section(QLatin1Char(0x09), 0, 0).trimmed();
                if (id.startsWith(QLatin1String("UC"))) {
                    m_homeFollow << id;
                    m_homeFollowAll.insert(id);
                }
            }
        if (!m_taste.follow.isEmpty())
            m_homeFollow = m_taste.follow;
        m_homeQueries.clear();
        if (m_homeChannel.isEmpty())
            for (const QString &q : QSettings().value("search/recentYouTube").toStringList()) {
                // A pasted link opened its video; searched as words, it
                // found the videos named after that link: rickroll jokes
                // titled "https://youtu.be/dQw4w9WgXcQ" (Batin, 2026-12-07).
                if (q.contains(QLatin1String("://")) || q.contains(QLatin1String("youtu.be/")) ||
                    q.contains(QLatin1String("youtube.com/")) || !ytmusic::videoIdIn(q).isEmpty())
                    continue;
                // Searched to find an episode: the series has its own place.
                if (const Episode e = episodeIn(q); m_taste.seriesAt.contains(e.number > 0 ? e.series : plainTitle(q)))
                    continue;
                if (m_homeQueries.size() < 6 && !m_homeQueries.contains(q, Qt::CaseInsensitive))
                    m_homeQueries << q;
            }
        m_homeGrid->verticalScrollBar()->setValue(0);
    }
    if (!m_homeChannel.isEmpty() || (m_homeSeeds.isEmpty() && m_homeQueries.isEmpty() && m_taste.topics.isEmpty())) {
        // A chip, or nothing watched or searched yet: a YouTube search fills the grid.
        QString query = m_homeChannel;
        if (query.isEmpty()) {
            const QStringList channels = watchedChannels ? watchedChannels() : QStringList();
            query = channels.isEmpty() ? QStringLiteral("popular videos") : channels.first();
        }
        m_homeStatus->setText(reset && m_homeChannel.isEmpty() && m_homeSeeds.isEmpty() && m_home.isEmpty()
                                  ? QStringLiteral("Watch a few videos here and this page fills with what YouTube "
                                                   "shows beside them.")
                                  : QString());
        m_homeStatus->setVisible(!m_homeStatus->text().isEmpty());
        homeMore();
        return;
    }
    m_homeStatus->hide();
    homeMore();
}

void SearchPage::homeMore()
{
    showTopics();
    if (m_homeFixed || m_homeLoading || (!m_homeGrid->isVisible() && !m_home.isEmpty()))
        return;
    const int serial = m_homeSerial;
    const auto add = [this, serial](const QVector<ytmusic::Item> &items) {
        if (serial != m_homeSerial)
            return false;
        m_homeLoading = false;
        const bool added = appendHome(items) > 0;
        // Nothing at all because nothing answered: said, and filled in by
        // itself once the network is back (ytmusic::Client::online).
        if (m_home.isEmpty() && m_client.unreachable()) {
            m_homeStatus->setText(QStringLiteral("Can't reach YouTube right now. This page fills in by itself when the "
                                                 "connection is back, or <a href=\"retry\" style=\"color: %1;\">try again</a>.")
                                      .arg(theme::accentText().name()));
            m_homeStatus->show();
        }
        return added;
    };

    // A channel's page: its Videos tab, page after page.
    if (!m_homeChannelId.isEmpty()) {
        // The stream alone under All: its videos are still to come.
        const bool begun = m_home.size() > (m_home.value(0).id == m_channelLive.id && !m_channelLive.id.isEmpty() ? 1 : 0);
        if ((begun && m_homeNext.isEmpty()) || m_channelTabEmpty)
            return;
        m_homeLoading = true;
        m_client.channelVideos(m_homeChannelId, m_homeNext, [this, add, serial](ytmusic::ChannelPage page) {
            if (serial != m_homeSerial)
                return;
            if (page.videos.isEmpty() && m_home.isEmpty() && !page.name.isEmpty()) {
                m_channelTabEmpty = true;   // it has none: not asked again and again
                if (onToast && m_channelTab > 1)
                    onToast(m_channelTab == 2 ? QStringLiteral("%1 has no streams.").arg(page.name)
                                              : QStringLiteral("%1 has no playlists.").arg(page.name));
            }
            m_homeNext = page.next;
            if (!page.name.isEmpty()) {
                m_homeChannelName = page.name;
                m_homeStatus->setText(page.about.isEmpty() ? page.name : page.name + QStringLiteral("  \u00b7  ") + page.about);
                m_channelHeader->setPage(page);
                const QString channel = m_homeChannelId;
                m_client.channelAbout(page.aboutToken, [this, channel](const ytmusic::ChannelAbout &about) {
                    if (channel == m_homeChannelId)
                        m_channelHeader->setAbout(about);
                });
            }
            for (ytmusic::Item &it : page.videos) {
                it.artist = m_homeChannelName;
                if (it.avatar.isEmpty())
                    it.avatar = page.avatar.isEmpty() ? m_avatarOf.value(m_homeChannelId) : page.avatar;
            }
            add(page.videos);
        }, ytmusic::Client::ChannelTab(qMax(0, m_channelTab - 1)));   // All is the videos with what is on air
        return;
    }
    const bool mixed = m_homeChannel.isEmpty() && !m_homeSearch && homeTaste;
    const bool search = !m_homeChannel.isEmpty() || (!mixed && m_homeSeeds.isEmpty() && m_homeQueries.isEmpty() && m_home.isEmpty())
                        || (!mixed && m_homeSeeds.isEmpty() && m_homeQueries.isEmpty() && !m_homeNext.isEmpty());
    if (search) {
        if (!m_home.isEmpty() && m_homeNext.isEmpty())
            return;   // the search's last page is there
        QString query = m_homeChannel;
        if (query.isEmpty()) {
            const QStringList channels = watchedChannels ? watchedChannels() : QStringList();
            query = channels.isEmpty() ? QStringLiteral("popular videos") : channels.first();
        }
        m_homeLoading = true;
        m_client.searchYouTube(query, m_homeNext, [this, add, serial](QVector<ytmusic::Item> items, QString next) {
            if (serial != m_homeSerial)
                return;
            m_homeNext = next;
            add(items);
        });
        return;
    }
    homeRound();
}

namespace {

// "951K views • 2d ago", as YouTube's own lists have it.
QString viewsAndDay(const ytmusic::Client::Watching &now)
{
    QStringList out;
    if (!now.shortCount.isEmpty())
        out << now.shortCount + QStringLiteral(" views");
    static const QRegularExpression day(QStringLiteral(R"(([A-Z][a-z]{2}) (\d{1,2}), (\d{4}))"));
    if (const auto m = day.match(now.started); m.hasMatch()) {
        const QDate date = QLocale::c().toDate(m.captured(1) + QLatin1Char(' ') + m.captured(2) + QLatin1Char(' ') + m.captured(3),
                                               QStringLiteral("MMM d yyyy"));
        const qint64 days = date.isValid() ? date.daysTo(QDate::currentDate()) : -1;
        if (days == 0)
            out << QStringLiteral("today");
        else if (days > 0)
            out << (days < 7 ? QStringLiteral("%1d ago").arg(days) : days < 30 ? QStringLiteral("%1w ago").arg(days / 7)
                    : days < 365 ? QStringLiteral("%1mo ago").arg(days / 30) : QStringLiteral("%1y ago").arg(days / 365));
    }
    return out.join(QStringLiteral("  \u2022  "));
}

bool onAir(const ytmusic::Item &it)
{
    return it.duration.isEmpty() || it.duration.compare(QLatin1String("LIVE"), Qt::CaseInsensitive) == 0;
}

} // namespace

void SearchPage::homeRound()
{
    // A screenful from several places at once, then mixed card by card, as
    // YouTube's home is (Batin, 2026-12-23: "things I could watch, but
    // something feels different"). Before, six from beside one video stood
    // in a row, then six from beside the next, and the 152 channels followed
    // had one turn in five, always from the top of the list.
    // The watched videos used up: beside the page's own cards, but only
    // those of a channel watched or followed. Beside any card, the page
    // wandered from one side list to the next, off what was watched.
    if (m_homeSeeds.isEmpty()) {
        QSet<QString> known;
        for (const QString &name : watchedChannels ? watchedChannels() : QStringList())
            known.insert(name.trimmed().toLower());
        for (int i = 0; i < m_home.size() && m_homeSeeds.size() < 6; ++i)
            if (!m_homeSeeded.contains(m_home[i].id) &&
                (known.contains(m_home[i].artist.trimmed().toLower()) || m_homeFollowAll.contains(m_home[i].channelId)))
                m_homeSeeds << m_home[i].id;
    }
    // Places at hand, in a new order: enough of them for a page, or it asks.
    QVector<QVector<ytmusic::Item>> atHand;
    if (m_homeFromKept && m_home.isEmpty()) {
        QSet<QString> all;
        for (auto it = m_kept.cbegin(); it != m_kept.cend(); ++it)
            if (!it->items.isEmpty() && kept(it.key())) {
                atHand << it->items;
                for (const ytmusic::Item &one : it->items)
                    all.insert(one.id);
            }
        if (all.size() < 48)
            atHand.clear();
        std::shuffle(atHand.begin(), atHand.end(), *QRandomGenerator::global());
    }
    if (atHand.isEmpty() && m_homeSeeds.isEmpty() && m_homeFollow.isEmpty() && m_homeQueries.isEmpty() && m_taste.topics.isEmpty())
        return;
    struct Round {
        QVector<QVector<ytmusic::Item>> from;
        int waiting = 0;
        bool shown = false;
    };
    const auto round = std::make_shared<Round>();
    const int serial = m_homeSerial;
    const bool firstRound = m_home.isEmpty();
    m_homeLoading = true;
    const int least = atHand.isEmpty() ? 8 : 24;   // before what the last pages had may come again
    const auto finish = [this, round, serial, firstRound, least] {
        if (round->shown || serial != m_homeSerial)
            return;
        round->shown = true;
        m_homeLoading = false;
        QVector<ytmusic::Item> picked;
        if (firstRound)
            for (const ytmusic::Item &it : std::as_const(m_taste.goOn)) {
                m_homeSeen.remove(it.id);   // watched, but not to its end
                picked << it;
            }
        // Each place's best first: YouTube's own order there, and how well
        // each fits what is watched, with a little chance so F5 is not the
        // same page again.
        if (m_taste.score)
            for (auto &items : round->from) {
                QVector<QPair<double, ytmusic::Item>> order;
                for (int i = 0; i < items.size(); ++i)
                    order.append({m_taste.score(items[i]) - i * 0.05 + QRandomGenerator::global()->generateDouble() * 0.35, items[i]});
                std::stable_sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
                items.clear();
                for (const auto &one : std::as_const(order))
                    items << one.second;
            }
        // Turn by turn, one from each place, so none leads the page. Never
        // a channel or a series beside itself, nor more than two of a series.
        QHash<QString, int> ofSeries;
        QStringList last;
        const auto keys = [](const ytmusic::Item &it) {
            const Episode e = episodeIn(it.title);
            return QStringList{it.channelId.isEmpty() ? it.artist.trimmed().toLower() : it.channelId, e.number > 0 ? e.series : QString()};
        };
        bool again = false;   // what the last pages had, only when little else is left
        const auto fits = [&](const ytmusic::Item &it, bool apart) {
            if (m_homeSeen.contains(it.id))
                return false;
            if (!again)
                for (const QSet<QString> &page : std::as_const(m_homeLately))
                    if (page.contains(it.id))
                        return false;
            const Episode e = episodeIn(it.title);
            const QString title = e.number > 0 ? e.series + QLatin1Char('#') + QString::number(e.number) : plainTitle(it.title);
            if (m_homeTitles.contains(title) || m_taste.titles.contains(plainTitle(it.title)))
                return false;   // another upload of one shown or watched
            if (e.number > 0) {
                const int at = m_taste.seriesAt.value(e.series, 0);
                // Of a series being watched, what comes next; not what was
                // seen, nor an episode from its middle.
                if (at > 0 && (e.number <= at || e.number > at + 2))
                    return false;
                if (ofSeries.value(e.series) >= 2)
                    return false;
            }
            if (onAir(it) && m_homeLive >= 1 + m_home.size() / 24)
                return false;
            int alike = 0;
            for (const ytmusic::Item &other : std::as_const(picked))
                alike += Interests::alike(it, other);
            if (alike >= 2)
                return false;   // a page of "I Survived 1000 Days in ..."
            // The episode that comes next stays, passed over or not.
            const bool next = e.number > 0 && e.number == m_taste.seriesAt.value(e.series, 0) + 1 && e.number > 1 &&
                              m_taste.timesShown && m_taste.timesShown(it.id) < 90;
            if (m_taste.score && !next && m_taste.score(it) < -5)
                return false;   // shown often and never opened, or "Not interested"
            if (apart)
                for (const QString &key : keys(it))
                    if (!key.isEmpty() && last.contains(key))
                        return false;
            return true;
        };
        const auto take = [&](const ytmusic::Item &it) {
            const Episode e = episodeIn(it.title);
            m_homeTitles.insert(e.number > 0 ? e.series + QLatin1Char('#') + QString::number(e.number) : plainTitle(it.title));
            if (e.number > 0)
                ++ofSeries[e.series];
            m_homeLive += onAir(it);
            picked << it;
            last += keys(it);
            while (last.size() > 6)
                last.removeFirst();
        };
        // The next episode of what is being watched comes first of all.
        if (firstRound)
            for (const auto &items : std::as_const(round->from))
                for (const ytmusic::Item &it : items)
                    if (const Episode e = episodeIn(it.title); e.number > 0 && m_taste.seriesAt.value(e.series, 0) > 0 &&
                        e.number == m_taste.seriesAt.value(e.series) + 1 && !ofSeries.contains(e.series) &&
                        !(m_taste.timesShown && m_taste.timesShown(it.id) >= 3) && fits(it, false))
                        take(it);
        QHash<const void *, int> count;   // four of a place at most
        for (bool any = true; any || (!again && firstRound && picked.size() < least);) {
            if (!any)
                again = true;
            any = false;
            for (auto &items : round->from)
                for (int i = 0; i < items.size(); ++i)
                    if (count.value(&items) < 4 && fits(items[i], true)) {
                        ++count[&items];
                        take(items.takeAt(i));
                        any = true;
                        break;
                    }
        }
        // Nothing at all because nothing answered: said, and filled in by
        // itself once the network is back (ytmusic::Client::online).
        const bool added = appendHome(picked) > 0;
        m_inSight.start();
        if (m_home.isEmpty() && m_client.unreachable()) {
            m_homeStatus->setText(QStringLiteral("Can't reach YouTube right now. This page fills in by itself when the "
                                                 "connection is back, or <a href=\"retry\" style=\"color: %1;\">try again</a>.")
                                      .arg(theme::accentText().name()));
            m_homeStatus->show();
            return;
        }
        // Again until the grid runs past the window's bottom: more came only
        // with the scroll bar near its end, and twelve cards that fit the
        // window left nothing to scroll (Batin, 2026-11-20).
        if (!added || m_homeGrid->count() < 12) {
            QTimer::singleShot(0, this, &SearchPage::homeMore);
            return;
        }
        QTimer::singleShot(120, this, [this] {
            const QScrollBar *bar = m_homeGrid->verticalScrollBar();
            if (bar->maximum() - bar->value() < 600)
                homeMore();
        });
    };
    if (!atHand.isEmpty()) {
        for (ytmusic::Item &it : m_taste.goOn)
            if (const Kept *had = kept(QStringLiteral("w:") + it.id))
                it.extra = had->said;
        round->from = atHand;
        finish();
        return;
    }
    const auto place = [round] {
        round->from.append(QVector<ytmusic::Item>());
        ++round->waiting;
        return int(round->from.size()) - 1;
    };
    const auto arrive = [round, finish](int at, const QVector<ytmusic::Item> &items) {
        round->from[at] = items;
        if (--round->waiting <= 0)
            finish();
    };
    // Places in the order their cards take turns: beside a watched video, a
    // followed channel's newest, and so on, a recent search last.
    QStringList seeds, follow;
    while (seeds.size() < 3 && !m_homeSeeds.isEmpty()) {
        seeds << m_homeSeeds.takeFirst();
        m_homeSeeded.insert(seeds.last());
    }
    while (follow.size() < 4 && !m_homeFollow.isEmpty())
        follow << m_homeFollow.takeFirst();
    // Searched but little watched yet: what was searched for says the most.
    const int turn = m_homeTurn++;
    QStringList queries;
    while (!m_homeQueries.isEmpty() && queries.size() < (m_taste.early ? 2 : 1 - turn % 2))
        queries << m_homeQueries.takeFirst();
    // Subjects: four while little is known, then one now and then of those
    // picked. Each in turn, the week's most watched first, then the month's.
    QStringList topics;
    if (!m_taste.topics.isEmpty()) {
        const int want = m_taste.early ? qBound(1, 6 - int(seeds.size() * 2 + queries.size()), 5) : turn % 2;
        for (int i = 0; i < qMin<int>(want, m_taste.topics.size()); ++i)
            topics << m_taste.topics[(turn * want + i) % m_taste.topics.size()];
    }
    const bool month = turn * qMax<int>(1, topics.size()) / qMax<int>(1, m_taste.topics.size()) % 2;
    if (seeds.isEmpty() && follow.isEmpty() && queries.isEmpty() && turn > 12) {
        m_homeLoading = false;
        return;   // subjects alone: a dozen screens of them is enough
    }
    // Counted first: an answer may come before the last is asked.
    ++round->waiting;
    // What was left in the middle is known from here, without its views and
    // day: asked for, so its card says what the others do.
    if (firstRound)
        for (int i = 0; i < m_taste.goOn.size(); ++i) {
            const QString key = QStringLiteral("w:") + m_taste.goOn[i].id;
            if (const Kept *had = kept(key)) {
                m_taste.goOn[i].extra = had->said;
                continue;
            }
            ++round->waiting;
            m_client.watching(m_taste.goOn[i].id, [this, round, finish, serial, i, key](const ytmusic::Client::Watching &now) {
                keep(key, {}, viewsAndDay(now));
                if (serial == m_homeSerial && i < m_taste.goOn.size())
                    m_taste.goOn[i].extra = viewsAndDay(now);
                if (--round->waiting <= 0)
                    finish();
            });
        }
    for (int i = 0; i < qMax(seeds.size(), follow.size()); ++i) {
        if (i < seeds.size()) {
            const int at = place();
            const QString key = QStringLiteral("r:") + seeds[i];
            if (const Kept *had = kept(key))
                arrive(at, had->items);
            else
                m_client.related(seeds[i], [this, arrive, at, key](QVector<ytmusic::Item> items) {
                    // Further down YouTube's side list drifts off the subject.
                    keep(key, items.mid(0, 14));
                    arrive(at, items.mid(0, 14));
                });
        }
        if (i < follow.size()) {
            const int at = place();
            const QString channel = follow[i];
            const QString key = QStringLiteral("c:") + channel;
            if (const Kept *had = kept(key)) {
                arrive(at, had->items);
                continue;
            }
            m_client.channelVideos(channel, QString(), [this, arrive, at, channel, key](ytmusic::ChannelPage page) {
                QVector<ytmusic::Item> fresh;
                for (ytmusic::Item &it : page.videos) {
                    const int days = daysOld(it.extra);
                    if (fresh.size() >= 2 || days < 0 || days > 30)
                        continue;   // new videos are what a followed channel is for
                    if (it.artist.isEmpty())
                        it.artist = page.name;
                    if (it.channelId.isEmpty())
                        it.channelId = channel;
                    if (it.avatar.isEmpty())
                        it.avatar = page.avatar;
                    fresh << it;
                }
                keep(key, fresh, QStringLiteral("asked"));   // none new is an answer too
                arrive(at, fresh);
            });
        }
    }
    for (const QString &query : std::as_const(queries)) {
        const int at = place();
        const QString key = QStringLiteral("q:") + query;
        const int most = m_taste.early ? 10 : 2;
        if (const Kept *had = kept(key))
            arrive(at, had->items.mid(0, most));
        else
            m_client.topVideos(query, ytmusic::Client::Of::Month, [this, arrive, at, most, key](QVector<ytmusic::Item> items) {
                keep(key, items);
                arrive(at, items.mid(0, most));
            });
    }
    for (const QString &topic : std::as_const(topics)) {
        const int at = place();
        const auto of = month ? ytmusic::Client::Of::Month
                        : Interests::topicsByViews() ? ytmusic::Client::Of::WeekByViews : ytmusic::Client::Of::Week;
        const QString key = QStringLiteral("t%1:%2").arg(int(of)).arg(topic);
        if (const Kept *had = kept(key)) {
            arrive(at, had->items);
            continue;
        }
        m_client.topVideos(Interests::topicQuery(topic), of, [this, arrive, at, key](QVector<ytmusic::Item> items) {
            items.erase(std::remove_if(items.begin(), items.end(), [](const ytmusic::Item &it) { return !Interests::fitForAll(it); }), items.end());
            keep(key, items.mid(0, 12));
            arrive(at, items.mid(0, 12));
        });
    }
    if (--round->waiting <= 0)
        finish();
    // One slow answer does not keep the page empty.
    QTimer::singleShot(5000, this, finish);
}

void SearchPage::showLess(const QString &channelId)
{
    if (channelId.isEmpty())
        return;
    QStringList less = QSettings().value("youtube/showLess").toStringList();
    if (!less.contains(channelId)) {
        less << channelId;
        QSettings().setValue("youtube/showLess", less);
    }
    markHidden(channelId, true);
}

void SearchPage::undoShowLess(const QString &channelId)
{
    QStringList less = QSettings().value("youtube/showLess").toStringList();
    less.removeAll(channelId);
    QSettings().setValue("youtube/showLess", less);
    markHidden(channelId, false);
}

void SearchPage::markHidden(const QString &channelId, bool hidden)
{
    for (int i = 0; i < m_homeGrid->count(); ++i) {
        QListWidgetItem *row = m_homeGrid->item(i);
        if (m_home.value(row->data(tiles::kEntryRole).toInt()).channelId == channelId) {
            row->setData(tiles::kHiddenRole, hidden);
            if (hidden)
                row->setSelected(false);
        }
    }
    m_homeGrid->viewport()->update();
}

bool SearchPage::coversMissing()
{
    m_veilWait.clear();
    const QRect view = m_homeGrid->viewport()->rect();
    for (int i = 0; i < m_homeGrid->count(); ++i) {
        const QListWidgetItem *card = m_homeGrid->item(i);
        const QRect at = m_homeGrid->visualItemRect(card);
        if (at.top() > view.bottom())
            break;
        const QString id = card->data(Qt::UserRole).toString();
        if (at.intersects(view) && !id.isEmpty() && m_covers.get(id, ThumbnailCache::Size::Card).isNull())
            m_veilWait.insert(id);
    }
    return !m_veilWait.isEmpty();
}

void SearchPage::veilHome()
{
    // Cards came up as they were, then their pictures one after another
    // (Batin, 2026-12-25). Now grey cards stand in until those in view have
    // theirs, 1.2 s at most, and give way all at once. Pictures that are at
    // hand need no waiting.
    if (!m_veil || !m_homeGrid->isVisible() || (m_homeGrid->count() > 0 && !coversMissing()))
        return;
    if (!m_veilTick.isActive())
        m_veilClock.start();
    m_veilFrom = m_veilIdle = -1;
    static_cast<HomeVeil *>(m_veil)->cover();
    m_veilTick.start();
}

void SearchPage::liftVeil()
{
    m_veilTick.stop();
    m_veilWait.clear();
    static_cast<HomeVeil *>(m_veil)->lift();
}

void SearchPage::fitHomeGrid()
{
    // As many columns as fit at 360 px or more (YouTube's own: 4 across a
    // 1920 px window with its menu open; Batın, 2026-11-08: 5 felt crowded),
    // sharing the width. The
    // scroll bar's room is always kept: measured with and without it, 15
    // videos fit in 5 columns without the bar, the bar went, the width grew
    // to 5 columns... and the grid flicked between 4 and 5 for ever (seen).
    const int bar = m_homeGrid->verticalScrollBar()->isVisible()
                        ? 0 : m_homeGrid->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, m_homeGrid->verticalScrollBar());
    const int width = m_homeGrid->viewport()->width() - bar - 8;
    if (width <= 0)
        return;
    const int columns = qMax(1, width / int(tiles::videoCardWidth() * theme::zoom()));
    m_homeCards->setCardWidth(width / columns);
    // The chips at their own width, as many as fit, in order: squeezed, their
    // names were cut ("Coffee C", "es Batu" at 160%, 2026-11-10).
    int room = m_homeChips->width() - 16, used = 0;
    bool full = false;
    for (QPushButton *chip : m_homeChips->findChildren<QPushButton *>(Qt::FindDirectChildrenOnly)) {
        const int w = chip->sizeHint().width();
        chip->setMinimumWidth(w);
        full = full || used + w > room;
        chip->setVisible(!full);
        used += w + 8;
    }
    // Laid out again only when the cards' size changed: the channel header
    // folding changes the grid's height every frame of its animation, and a
    // layout of every card each frame made the scrolling stutter.
    if (m_homeGrid->gridSize() != m_homeCards->cardSize()) {
        m_homeGrid->setGridSize(m_homeCards->cardSize());
        m_homeGrid->doItemsLayout();
    }
}

void SearchPage::moreYouTube()
{
    if (m_ytNext.isEmpty())
        return;
    m_youtubeMore->setText("Loading...");
    m_youtubeMore->setEnabled(false);
    const int serial = m_serial;
    m_client.searchYouTube(m_query, m_ytNext, [this, serial](QVector<ytmusic::Item> items, QString next) {
        if (serial != m_serial)
            return;
        // A later page repeats a video now and then; each shows once.
        QSet<QString> seen;
        for (const ytmusic::Item &it : m_ytVideos)
            seen.insert(it.id);
        for (const ytmusic::Item &it : items)
            if (!seen.contains(it.id))
                m_ytVideos << it;
        m_ytNext = next;
        fill(m_youtubeList, m_ytVideos, m_ytVideos.size());
        m_youtubeMore->setText("Show more");
        m_youtubeMore->setEnabled(true);
        m_youtubeMore->setVisible(!next.isEmpty());
    });
}

void SearchPage::playRadio(const ytmusic::Item &song)
{
    if (!onPlay)
        return;
    if (song.id.isEmpty()) {
        if (onToast)
            onToast(QStringLiteral("Couldn't play %1: YouTube Music gave no id for it.").arg(song.title));
        return;
    }
    if (onToast)
        onToast(QStringLiteral("Starting %1 radio...").arg(song.title));
    m_client.radio(song.id, [this, song](QVector<ytmusic::Item> items) {
        // The song itself leads, whatever the radio put first.
        QVector<ytmusic::Item> queue{song};
        for (const ytmusic::Item &it : items)
            if (it.id != song.id && !taste::hidden(it.id, it.target(), it.lineTitle()))
                queue << it;
        onPlay(queue, QStringLiteral("%1 radio").arg(song.title), 0, false, true);
    });
}

void SearchPage::showLocalList(const QString &title, const QString &info, const QVector<ytmusic::Item> &songs,
                               int playing, const QString &saveAs)
{
    ++m_serial;   // a playlist still loading does not land over it
    m_list = {};
    m_list.title = saveAs;   // the name it is saved under
    m_list.songs = songs;
    m_list.ok = true;
    setOrigin(true);
    m_listKicker->setText("RADIO");
    m_listIsRadio = true;
    m_listCoverUrl.clear();
    setListTitle(title);
    m_listInfo->setText(info);
    fill(m_listSongs, songs, songs.size());
    m_saveButton->setText("Save to library");
    m_saveButton->setEnabled(!songs.isEmpty());
    m_views->setCurrentIndex(1);
    if (playing >= 0 && playing < m_listSongs->count()) {
        m_listSongs->setCurrentRow(playing);
        QTimer::singleShot(0, this, [this, playing] {
            if (playing < m_listSongs->count())
                m_listSongs->scrollToItem(m_listSongs->item(playing), QAbstractItemView::PositionAtCenter);
        });
    }
}

void SearchPage::markSaved()
{
    m_saveButton->setText("Saved");
    m_saveButton->setEnabled(false);
}

void SearchPage::showResults()
{
    m_views->setCurrentIndex(0);
}

void SearchPage::backToResults()
{
    // The radio page opened from the player bar may come long after the
    // search: the box emptied, YouTube mode since, or a new run. Its results
    // are shown when they are still here, else the last search is made again
    // (an empty page came back, Batın, 2026-11-11).
    const bool inHand = !m_youtube && !m_query.isEmpty() &&
                        (m_pending > 0 || !m_songs.isEmpty() || !m_videos.isEmpty() || !m_playlists.isEmpty() ||
                         m_status->isVisibleTo(this));
    if (inHand) {
        showResults();
        noteView(QStringLiteral("results:") + m_query, [this, query = m_query] {
            if (m_query == query)
                showResults();
            else
                setQuery(query);
        });
        if (onQueryShown)
            onQueryShown(m_query);
        return;
    }
    const QString query = m_query.isEmpty() || m_youtube ? m_lastQuery : m_query;   // the music side's
    if (m_youtube) {
        m_youtube = false;
        m_musicMode->setChecked(true);
        m_youtubeMode->setChecked(false);
        QSettings().setValue("search/youtube", false);
    }
    m_query.clear();
    setQuery(query);
    if (query.isEmpty())
        setStatus("Nothing searched yet. Type a song, an artist or a link in the box at the top.");
    if (onQueryShown)
        onQueryShown(query);
}

void SearchPage::openPlaylist(const QString &id, const QString &title)
{
    setOrigin(true);
    m_list = {};
    m_list.id = id;
    m_listKicker->setText("PLAYLIST ON YOUTUBE MUSIC");
    m_listIsRadio = false;
    m_listCoverUrl.clear();
    setListTitle(title.isEmpty() ? QStringLiteral("Loading...") : title);
    m_listInfo->setText("Loading the songs...");
    m_listSongs->clear();
    m_saveButton->setText("Save to library");
    m_saveButton->setEnabled(false);
    m_views->setCurrentIndex(1);
    noteView(QStringLiteral("ytlist:") + id, [this, id, title] { openPlaylist(id, title); }, title);
    const int serial = m_serial;
    m_client.playlist(id, [this, serial, title](ytmusic::PlaylistPage page) {
        if (serial != m_serial || page.id != m_list.id)
            return;
        if (page.title.isEmpty())
            page.title = title.isEmpty() ? QStringLiteral("YouTube playlist") : title;
        m_list = page;
        setListTitle(page.title);
        if (!page.ok) {
            m_listInfo->setText("This playlist couldn't be read. It may be private, or a mix made for one viewer.");
            return;
        }
        m_listInfo->setText(page.subtitle.isEmpty() ? QStringLiteral("%1 songs").arg(page.songs.size()) : page.subtitle);
        fill(m_listSongs, page.songs, page.songs.size());
        m_saveButton->setEnabled(true);
    });
}

bool SearchPage::eventFilter(QObject *watched, QEvent *event)
{
    if (m_homeGrid && watched == m_homeGrid->viewport() && event->type() == QEvent::Resize)
        QTimer::singleShot(0, this, &SearchPage::fitHomeGrid);
    // A hidden card's press starts nothing: its release is taken below (Undo),
    // and the grid, never told of it, went on selecting with the mouse up.
    if (m_homeGrid && watched == m_homeGrid->viewport() && event->type() == QEvent::MouseButtonPress) {
        QListWidgetItem *item = m_homeGrid->itemAt(static_cast<QMouseEvent *>(event)->position().toPoint());
        if (item && item->data(tiles::kHiddenRole).toBool())
            return true;
    }
    // The channel's picture on a card opens the channel, as on YouTube. Its
    // place is the card delegate's: under the 16:9 thumbnail, at the left.
    if (m_homeGrid && watched == m_homeGrid->viewport() && event->type() == QEvent::MouseButtonRelease &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        const QPoint at = static_cast<QMouseEvent *>(event)->position().toPoint();
        if (QListWidgetItem *item = m_homeGrid->itemAt(at)) {
            const QRectF rect(m_homeGrid->visualItemRect(item));
            const ytmusic::Item hit = m_home.value(item->data(tiles::kEntryRole).toInt());
            if (item->data(tiles::kHiddenRole).toBool()) {
                if (tiles::VideoCardDelegate::undoRect(rect).contains(at))
                    undoShowLess(hit.channelId);
                return true;
            }
            // The ⋯ right of the title: the card's menu, as a right-click.
            if (tiles::VideoCardDelegate::dotsRect(rect).contains(at) && hit.kind != ytmusic::Kind::Playlist) {
                m_homeGrid->clearSelection();
                item->setSelected(true);
                if (onMenu)
                    onMenu(picked(m_homeGrid, m_home), m_homeGrid->viewport()->mapToGlobal(at));
                return true;
            }
            const QRectF card = rect.adjusted(8, 8, -8, -4);
            const qreal size = qRound(34 * theme::zoom());
            const QRectF circle(card.left() + 2, card.top() + card.width() * 9 / 16 + 10, size, size);
            const ytmusic::Item it = m_home.value(item->data(tiles::kEntryRole).toInt());
            if (circle.adjusted(-4, -4, 4, 4).contains(at) && it.kind == ytmusic::Kind::Video && !it.id.isEmpty()) {
                showChannelOf(it);
                return true;
            }
        }
    }
    // One click opens a video on the YouTube side, as YouTube does (Batin,
    // 2026-12-18; a setting, on by default, never on the music side, where a
    // click picks a row). The double-click is then eaten, or it played twice.
    if ((m_homeGrid && watched == m_homeGrid->viewport()) || (m_youtubeList && watched == m_youtubeList->viewport())) {
        auto *list = static_cast<QListWidget *>(watched->parent());
        const bool single = QSettings().value("youtube/singleClick", true).toBool();
        if (single && event->type() == QEvent::MouseButtonDblClick)
            return true;
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (event->type() == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton)
            m_clickFrom = mouse->position().toPoint();
        if (single && event->type() == QEvent::MouseButtonRelease && mouse->button() == Qt::LeftButton &&
            !(mouse->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) &&
            (mouse->position().toPoint() - m_clickFrom).manhattanLength() < QApplication::startDragDistance()) {
            if (QListWidgetItem *item = list->itemAt(mouse->position().toPoint())) {
                // Between the cards a click opens nothing.
                if (list == m_homeGrid &&
                    !tiles::VideoCardDelegate::cardRect(list->visualItemRect(item)).contains(mouse->position()))
                    return true;
                if (!item->data(tiles::kHiddenRole).toBool()) {
                    emit list->itemDoubleClicked(item);
                    return true;
                }
            }
        }
    }
    // The artist's name under a song's title opens the artist's page, as
    // Spotify's (Batin, 2026-12-05).
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *list = watched->parent() ? qobject_cast<QListWidget *>(watched->parent()) : nullptr;
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QVector<ytmusic::Item> *items = list == m_songsList ? &m_songs : list == m_listSongs ? &m_list.songs
                                              : list == m_artistSongs ? &m_artist.songs : nullptr;
        if (items && list->viewport() == watched && mouse->button() == Qt::LeftButton && !mouse->modifiers()) {
            const QPoint at = mouse->position().toPoint();
            QListWidgetItem *item = list->itemAt(at);
            const ytmusic::Item song = item ? items->value(item->data(tiles::kEntryRole).toInt()) : ytmusic::Item();
            const QString name = item && song.kind == ytmusic::Kind::Song
                ? tiles::SongDelegate::artistAt(list->visualItemRect(item), list->font(),
                                                item->data(tiles::kArtistRole).toString(), QPointF(at))
                : QString();
            if (!name.isEmpty()) {
                const bool fromResults = list == m_songsList;
                openArtistNamed(name, song.id);  // which of that name: the song's
                if (fromResults)
                    setOrigin(true);
                return true;
            }
        }
    }
    // A song row's + (Liked songs): a click likes it, a right-click opens its
    // own menu of lists, as in the library's lists (2026-11-11).
    if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::ContextMenu) {
        auto *list = watched->parent() ? qobject_cast<QListWidget *>(watched->parent()) : nullptr;
        const QVector<ytmusic::Item> *items = list == m_songsList ? &m_songs : list == m_listSongs ? &m_list.songs
                                              : list == m_artistSongs ? &m_artist.songs : nullptr;
        if (items && list->viewport() == watched) {
            const bool menu = event->type() == QEvent::ContextMenu;
            const QPoint at = menu ? static_cast<QContextMenuEvent *>(event)->pos()
                                   : static_cast<QMouseEvent *>(event)->position().toPoint();
            QListWidgetItem *item = list->itemAt(at);
            const ytmusic::Item song = item ? items->value(item->data(tiles::kEntryRole).toInt()) : ytmusic::Item();
            if (item && song.kind == ytmusic::Kind::Song && !song.id.isEmpty() &&
                (menu || static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) &&
                tiles::SongDelegate::likeRect(list->visualItemRect(item)).adjusted(-4, -4, 4, 4).contains(QPointF(at))) {
                if (menu && onLikeMenu)
                    onLikeMenu(song, list->viewport()->mapToGlobal(at));
                else if (!menu && onLike)
                    onLike(song);
                return true;
            }
        }
    }
    // The play mark drawn in a row's number column under the mouse plays
    // that row with one click, as a double-click does; it was only a picture
    // here, unlike in the library's lists (2026-11-11).
    if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseButtonDblClick) {
        auto *list = watched->parent() ? qobject_cast<QListWidget *>(watched->parent()) : nullptr;
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (list && list != m_homeGrid && list != m_playlistsList && list != m_artistsList && list != m_albumsList &&
            list != m_artistAlbums && list != m_artistSingles && list->viewport() == watched &&
            mouse->button() == Qt::LeftButton && !(mouse->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))) {
            QListWidgetItem *item = list->itemAt(mouse->position().toPoint());
            if (item && mouse->position().x() - list->visualItemRect(item).left() < 44) {
                // A double-click there plays once: on the first release.
                if (event->type() == QEvent::MouseButtonRelease)
                    emit list->itemDoubleClicked(item);
                return true;
            }
        }
    }
    if (event->type() == QEvent::Wheel && watched->parent() && watched->parent()->property("pageScrolls").toBool()) {
        // To the page the list sits in: the results, or an artist's page.
        QWidget *page = qobject_cast<QWidget *>(watched->parent()->parent());
        while (page && !qobject_cast<QScrollArea *>(page))
            page = page->parentWidget();
        QCoreApplication::sendEvent(page ? static_cast<QScrollArea *>(page)->viewport() : m_resultsScroll->viewport(), event);
        return true;
    }
    auto *list = qobject_cast<QListWidget *>(watched);
    if (list && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && list->currentItem()) {
            emit list->itemDoubleClicked(list->currentItem());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SearchPage::refreshCovers(const QString &)
{
    for (QListWidget *list : {m_songsList, m_videosList, m_playlistsList, m_youtubeList, m_listSongs, m_homeGrid,
                              m_artistsList, m_albumsList, m_artistSongs, m_artistAlbums, m_artistSingles})
        if (list->isVisible())
            list->viewport()->update();
    if (m_artistHeader && m_artistHeader->isVisible())
        m_artistHeader->update();
    if (m_listHeader->isVisible())
        m_listHeader->update();
}

void SearchPage::noteView(const QString &key, std::function<void()> go, const QString &title)
{
    m_viewKey = key;
    // What Back's list calls this view.
    if (!title.isEmpty())
        m_viewTitle = title;
    else if (key.startsWith(QLatin1String("results:")) || key.startsWith(QLatin1String("grid:")))
        m_viewTitle = QStringLiteral("Search: ") + key.section(QLatin1Char(':'), 1);
    else if (key == QLatin1String("ythome"))
        m_viewTitle = QStringLiteral("YouTube Home");
    else if (key.startsWith(QLatin1String("videos:")))
        m_viewTitle = key.section(QLatin1Char(':'), 1);
    else
        m_viewTitle = key;
    m_viewGo = std::move(go);
    if (onViewChanged)
        onViewChanged();
}

void SearchPage::showChannelHeader(bool shown)
{
    m_channelHeader->setVisible(shown);
    m_channelTabs->setVisible(shown);
    m_homeChips->setVisible(!shown);
}

void SearchPage::refreshFollow()
{
    if (m_channelHeader && !m_homeChannelId.isEmpty())
        m_channelHeader->setFollowed(isFollowed && isFollowed(m_homeChannelId));
}

QVector<QPixmap> SearchPage::listCovers()
{
    // A radio: the ghost, washed in its first song's cover colour (the
    // accent until that cover is here). A playlist: its first covers.
    QVector<QPixmap> covers;
    if (m_listIsRadio) {
        const QString id = m_list.songs.isEmpty() ? QString() : m_list.songs.first().id;
        const QColor colour = tiles::coverColor(id.isEmpty() ? QPixmap() : m_covers.get(id, ThumbnailCache::Size::Card));
        const QColor base = colour.isValid() ? colour : theme::accent();
        if (m_radioCover.isNull() || m_radioColour != base) {
            m_radioCover = tiles::radioCover(512, base);
            m_radioColour = base;
        }
        covers << m_radioCover;
        return covers;
    }
    if (!m_listCoverUrl.isEmpty()) {
        const QPixmap cover = m_covers.get(m_listCoverUrl, ThumbnailCache::Size::Card);
        if (!cover.isNull())
            return {cover};
    }
    for (const ytmusic::Item &song : m_list.songs) {
        const QPixmap cover = m_covers.get(song.id, ThumbnailCache::Size::Card);
        if (!cover.isNull())
            covers << cover;
        if (covers.size() == 4)
            break;
    }
    return covers;
}

void SearchPage::setListTitle(const QString &title)
{
    m_listName = title;
    m_listHeader->setName(title);
    m_listSongs->verticalScrollBar()->setValue(0);
    foldListHeader();
}

void SearchPage::foldListHeader()
{
    if (!m_listHeader || !m_listSongs)
        return;
    QScrollBar *bar = m_listSongs->verticalScrollBar();
    if (bar->isSliderDown())
        return;
    const int tallNow = listheader::tallFor(height());
    m_listHeader->setFixedHeight(listheader::heightFor(listheader::foldFor(bar->value()), tallNow));
    listheader::arrange(m_listHeader, m_listHeadRow, m_listKicker, m_listInfo);
    const int available = m_listHeader->width() - m_listHeader->coverRect().right() - 60;
    QString shown;
    const qreal size = listheader::titlePoints(m_listTitle->font(), m_listName, available,
                                               listheader::foldOf(m_listHeader, tallNow), &shown);
    m_listTitle->setStyleSheet(QStringLiteral("QLabel { font-size: %1pt; }").arg(size));
    m_listTitle->setText(shown);
    m_listHeader->update();
}

void SearchPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    foldListHeader();
    fitArtistTitle();
}

// -- An artist, an album ---------------------------------------------------------

void SearchPage::buildArtistView()
{
    auto *content = new QWidget;
    auto *column = new QVBoxLayout(content);
    column->setContentsMargins(0, 0, 0, 28);
    column->setSpacing(18);
    // The same header as a playlist's, its picture the artist's photo.
    m_artistHeader = new PlaylistHeader([this] {
        const QPixmap photo = m_artist.photo.isEmpty() ? QPixmap() : m_covers.get(m_artist.photo, ThumbnailCache::Size::Card);
        return photo.isNull() ? QVector<QPixmap>() : QVector<QPixmap>{photo};
    });
    m_artistHeader->setFixedHeight(listheader::tall());
    m_artistKicker = new QLabel("ARTIST");
    m_artistKicker->setObjectName("kicker");
    m_artistName = new QLabel;
    m_artistName->setObjectName("bigTitle");
    m_artistName->setMinimumWidth(10);
    m_artistName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_artistInfo = new QLabel;
    m_artistInfo->setObjectName("heroInfo");
    auto *text = new QVBoxLayout;
    text->setSpacing(4);
    text->addStretch();
    text->addWidget(m_artistKicker);
    text->addWidget(m_artistName);
    text->addWidget(m_artistInfo);
    m_artistHeadRow = new QHBoxLayout(m_artistHeader);
    m_artistHeadRow->addLayout(text, 1);
    column->addWidget(m_artistHeader);
    // Back sits in the header's top left corner, over its wash, instead of a
    // strip of its own above it (2026-11-12).
    m_artistBack = linkButton(QStringLiteral("\u2039  Back to results"));
    m_artistBack->setParent(m_artistHeader);
    m_artistBack->adjustSize();
    m_artistBack->move(10, 3);
    m_artistBack->raise();
    connect(m_artistBack, &QPushButton::clicked, this, &SearchPage::goBack);

    auto *play = new icons::IconButton(icons::Icon::Play, 52, "Play its most played songs");
    play->setRound(theme::accent(), theme::accentText(), theme::c().onAccent);
    theme::whenChanged(play, [play] { play->setRound(theme::accent(), theme::accentText(), theme::c().onAccent); });
    auto *shuffle = new icons::IconButton(icons::Icon::Shuffle, 38, "Play shuffled");
    auto *radio = new QPushButton("Radio");
    radio->setObjectName("primary");
    radio->setCursor(Qt::PointingHandCursor);
    radio->setToolTip("Songs like this artist's, from YouTube Music, after its most played");
    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(28, 0, 28, 0);
    actions->setSpacing(18);
    actions->addWidget(play);
    actions->addWidget(shuffle);
    actions->addSpacing(6);
    actions->addWidget(radio);
    actions->addStretch();
    column->addLayout(actions);
    connect(play, &QAbstractButton::clicked, this, [this] {
        if (onPlay && !m_artist.songs.isEmpty())
            onPlay(m_artist.songs, m_artist.name, 0, false, true);
    });
    // Shuffle is all of the artist's songs (YouTube Music's "Songs" list),
    // not only the five shown, which made it "1 of 5" and no different from
    // Play (Batin, 2026-12-05). Radio goes on to other artists' songs.
    connect(shuffle, &QAbstractButton::clicked, this, [this] {
        if (!onPlay || m_artist.songs.isEmpty())
            return;
        if (m_artist.songsList.isEmpty()) {
            onPlay(m_artist.songs, m_artist.name, 0, true, true);
            return;
        }
        const QString artistId = m_artist.id;
        if (onToast)
            onToast(QStringLiteral("Shuffling %1's songs...").arg(m_artist.name));
        m_client.playlist(m_artist.songsList, [this, artistId](ytmusic::PlaylistPage page) {
            if (artistId != m_artist.id || !onPlay)
                return;
            const QVector<ytmusic::Item> songs = page.songs.size() > m_artist.songs.size() ? page.songs : m_artist.songs;
            onPlay(songs, m_artist.name, 0, true, true);
        });
    });
    connect(radio, &QPushButton::clicked, this, [this] {
        if (!m_artist.songs.isEmpty())
            playRadio(m_artist.songs.first());
    });

    auto *sections = new QVBoxLayout;
    sections->setContentsMargins(28, 0, 28, 0);
    sections->setSpacing(26);
    m_artistSongs = makeList(false);
    tiles::SongDelegate::underlineArtists(m_artistSongs);
    m_artistSongsSection = section("Popular", m_artistSongs);
    sections->addWidget(m_artistSongsSection);
    connect(m_artistSongs, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (onPlay)
            onPlay(m_artist.songs, m_artist.name, item->data(tiles::kEntryRole).toInt(), false, true);
    });
    m_artistSongs->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_artistSongs, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_artistSongs->itemAt(pos);
        if (!item)
            return;
        if (!item->isSelected()) {
            m_artistSongs->clearSelection();
            item->setSelected(true);
        }
        if (onMenu)
            onMenu(picked(m_artistSongs, m_artist.songs), m_artistSongs->viewport()->mapToGlobal(pos));
    });
    m_artistLiked = makeList(false);
    m_artistLikedMore = linkButton(QStringLiteral("Show all"));
    m_artistLikedSection = section("Your liked songs", m_artistLiked, m_artistLikedMore);
    m_artistLikedSection->hide();
    sections->addWidget(m_artistLikedSection);
    connect(m_artistLikedMore, &QPushButton::clicked, this, [this] {
        m_artistLikedAll = !m_artistLikedAll;
        fillArtistLiked();
    });
    connect(m_artistLiked, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (onPlay)
            onPlay(m_artistLikedItems, QStringLiteral("%1 · Liked songs").arg(m_artist.name),
                   item->data(tiles::kEntryRole).toInt(), false, true);
    });
    m_artistLiked->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_artistLiked, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *item = m_artistLiked->itemAt(pos);
        if (!item)
            return;
        if (!item->isSelected()) {
            m_artistLiked->clearSelection();
            item->setSelected(true);
        }
        if (onMenu)
            onMenu(picked(m_artistLiked, m_artistLikedItems), m_artistLiked->viewport()->mapToGlobal(pos));
    });
    m_artistAlbums = makeList(false);
    m_artistAlbumsSection = section("Albums", m_artistAlbums);
    sections->addWidget(m_artistAlbumsSection);
    m_artistSingles = makeList(false);
    m_artistSinglesSection = section("Singles & EPs", m_artistSingles);
    sections->addWidget(m_artistSinglesSection);
    for (QListWidget *list : {m_artistAlbums, m_artistSingles})
        connect(list, &QListWidget::itemClicked, this, [this, list](QListWidgetItem *item) {
            const ytmusic::Item it = (list == m_artistAlbums ? m_artist.albums : m_artist.singles)
                                         .value(item->data(tiles::kEntryRole).toInt());
            openAlbum(it.id, it.title, it.thumbnail);
        });
    m_artistAbout = new AboutCard([this] {
        return m_artist.photo.isEmpty() ? QPixmap() : m_covers.get(m_artist.photo, ThumbnailCache::Size::Card);
    });
    m_artistAboutSection = section("About", m_artistAbout);
    sections->addWidget(m_artistAboutSection);
    column->addLayout(sections);
    column->addStretch(1);

    m_artistScroll = new QScrollArea;
    m_artistScroll->setWidgetResizable(true);
    m_artistScroll->setFrameShape(QFrame::NoFrame);
    m_artistScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_artistScroll->setWidget(content);
    m_artistView = m_artistScroll;
    m_views->addWidget(m_artistScroll);
}

void SearchPage::fitArtistTitle()
{
    if (!m_artistHeader)
        return;
    listheader::arrange(m_artistHeader, m_artistHeadRow, m_artistKicker, m_artistInfo);
    const int available = m_artistHeader->width() - m_artistHeader->coverRect().right() - 60;
    QString shown;
    const qreal size = listheader::titlePoints(m_artistName->font(), m_artist.name, available, 0, &shown);
    m_artistName->setStyleSheet(QStringLiteral("QLabel { font-size: %1pt; }").arg(size));
    m_artistName->setText(shown);
}

void SearchPage::fillArtistLiked()
{
    m_artistLikedItems.clear();
    QStringList keys;
    for (const QString &name : {m_artist.name, m_artistAsked})
        if (!artistKey(name).isEmpty() && !keys.contains(artistKey(name)))
            keys << artistKey(name);
    // A song liked under its first artist only ("Metukan - ...") still
    // counts on another credited artist's page when the page lists it.
    // Its singles count by name: Langa's page has "##kayboldumgözlerinde" as
    // a single, not among the five most played.
    QSet<QString> onPage, singles;
    for (const ytmusic::Item &it : m_artist.songs)
        if (!it.id.isEmpty())
            onPage.insert(it.id);
    for (const ytmusic::Item &it : m_artist.singles)
        singles.insert(it.title.trimmed().toLower());
    if (likedSongs && !keys.isEmpty())
        for (const ytmusic::Item &it : likedSongs())
            if (byArtist(it, keys) || (!it.id.isEmpty() && onPage.contains(it.id)) ||
                singles.contains(it.title.trimmed().toLower()))
                m_artistLikedItems << it;
    const int count = m_artistLikedItems.size();
    constexpr int kShown = 5;
    fill(m_artistLiked, m_artistLikedItems, m_artistLikedAll ? count : kShown);
    m_artistLikedMore->setVisible(count > kShown);
    m_artistLikedMore->setText(m_artistLikedAll ? QStringLiteral("Show less") : QStringLiteral("Show all %1").arg(count));
    m_artistLikedSection->setVisible(count > 0);
}

void SearchPage::openArtistNamed(const QString &name, const QString &videoId)
{
    if (name.trimmed().isEmpty())
        return;
    setOrigin(false);   // asked from outside the search: a list, the player bar
    // Shown at once, filled when YouTube Music answers.
    ++m_serial;
    m_artist = {};
    m_artist.name = name.trimmed();
    m_artistInfo->setText("Looking for the artist...");
    for (QListWidget *list : {m_artistSongs, m_artistAlbums, m_artistSingles})
        list->clear();
    for (QWidget *w : {m_artistSongsSection, m_artistLikedSection, m_artistAlbumsSection, m_artistSinglesSection, m_artistAboutSection})
        w->hide();
    m_views->setCurrentWidget(m_artistView);
    fitArtistTitle();
    const int serial = m_serial;
    m_client.findArtistOfSong(name.trimmed(), videoId, [this, serial, name](const QString &id) {
        if (serial != m_serial)
            return;
        if (id.isEmpty()) {
            m_artistInfo->setText(QStringLiteral("YouTube Music has no artist page for %1.").arg(name));
            return;
        }
        openArtist(id, name);
    });
}

void SearchPage::openArtist(const QString &id, const QString &name)
{
    if (m_views->currentWidget() != m_artistView)
        noteOrigin();
    const int serial = ++m_serial;
    m_artist = {};
    m_artist.id = id;
    m_artist.name = name;
    m_artistAsked = name;
    m_artistLikedAll = false;
    m_artistLikedItems.clear();
    m_artistLiked->clear();
    m_artistLikedSection->hide();
    m_artistInfo->setText("Loading...");
    for (QListWidget *list : {m_artistSongs, m_artistAlbums, m_artistSingles})
        list->clear();
    for (QWidget *w : {m_artistSongsSection, m_artistAlbumsSection, m_artistSinglesSection, m_artistAboutSection})
        w->hide();
    m_artistScroll->verticalScrollBar()->setValue(0);
    m_views->setCurrentWidget(m_artistView);
    fitArtistTitle();
    m_artistHeader->setName(name);
    noteView(QStringLiteral("artist:") + id, [this, id, name] { openArtist(id, name); }, name);
    m_client.artist(id, [this, serial](ytmusic::ArtistPage page) {
        if (serial != m_serial)
            return;
        if (!page.ok) {
            m_artistInfo->setText("This artist's page couldn't be read.");
            return;
        }
        m_artist = page;
        m_artistHeader->setName(page.name);
        m_artistInfo->setText(page.audience);
        fill(m_artistSongs, page.songs, page.songs.size());
        fill(m_artistAlbums, page.albums, page.albums.size());
        fill(m_artistSingles, page.singles, page.singles.size());
        m_artistSongsSection->setVisible(!page.songs.isEmpty());
        m_artistAlbumsSection->setVisible(!page.albums.isEmpty());
        m_artistSinglesSection->setVisible(!page.singles.isEmpty());
        fillArtistLiked();
        static_cast<AboutCard *>(m_artistAbout)->setText(page.about);
        m_artistAboutSection->setVisible(!page.about.isEmpty());
        fitArtistTitle();
        m_artistHeader->update();
    });
}

void SearchPage::openAlbum(const QString &id, const QString &title, const QString &cover)
{
    noteOrigin();
    ++m_serial;
    m_list = {};
    m_list.id = id;
    m_listKicker->setText("ALBUM");
    m_listIsRadio = false;
    m_listCoverUrl = cover;
    setListTitle(title.isEmpty() ? QStringLiteral("Loading...") : title);
    m_listInfo->setText("Loading the songs...");
    m_listSongs->clear();
    m_saveButton->setText("Save to library");
    m_saveButton->setEnabled(false);
    m_views->setCurrentIndex(1);
    noteView(QStringLiteral("album:") + id, [this, id, title, cover] { openAlbum(id, title, cover); }, title);
    const int serial = m_serial;
    m_client.album(id, [this, serial, title](ytmusic::PlaylistPage page) {
        if (serial != m_serial || page.id != m_list.id)
            return;
        if (page.title.isEmpty())
            page.title = title;
        m_list = page;
        if (m_listCoverUrl.isEmpty())
            m_listCoverUrl = page.thumbnail;
        setListTitle(page.title);
        if (!page.ok) {
            m_listInfo->setText("This album couldn't be read.");
            return;
        }
        m_listInfo->setText(page.subtitle);
        fill(m_listSongs, page.songs, page.songs.size());
        m_saveButton->setEnabled(true);
        m_listHeader->update();
    });
}

void SearchPage::noteOrigin()
{
    // From the results (this page showing them, or a search box just
    // typed): back to them. From anywhere else (a list, the player bar, an
    // artist's page): plain Back, the app's.
    setOrigin(isVisible() && m_views->currentWidget() == m_resultsScroll && !m_query.isEmpty());
}

void SearchPage::setOrigin(bool fromResults)
{
    m_fromResults = fromResults;
    const QString text = fromResults ? QStringLiteral("\u2039  Back to results") : QStringLiteral("\u2039  Back");
    for (QPushButton *b : {m_listBack, m_artistBack})
        if (b) {
            b->setText(text);
            b->adjustSize();
        }
}

void SearchPage::goBack()
{
    if (m_fromResults || !onBack)
        backToResults();
    else
        onBack();
}
