#include "fadingmenu.h"
#include "queuepanel.h"

#include "theme.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>

namespace {

constexpr int kRowRole = Qt::UserRole;   // the row's place in the shown list

// One row: a cover, the song and its artist; a section's heading in bold.
class RowDelegate : public QStyledItemDelegate {
public:
    explicit RowDelegate(const QList<QueuePanel::Row> *rows, QObject *parent)
        : QStyledItemDelegate(parent), m_rows(rows) {}

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        const qreal z = theme::zoom();
        const auto *row = rowAt(index);
        if (row && row->kind == QueuePanel::Row::Header)
            return QSize(0, qRound(40 * z));
        return QSize(0, qRound(58 * z));
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto *row = rowAt(index);
        if (!row)
            return;
        const qreal z = theme::zoom();
        const theme::Palette &c = theme::c();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        QRect r = option.rect.adjusted(qRound(8 * z), 0, -qRound(8 * z), 0);
        if (row->kind == QueuePanel::Row::Header) {
            QFont f = option.font;
            f.setPointSizeF(f.pointSizeF() * 1.12);
            f.setWeight(QFont::Bold);
            p->setFont(f);
            p->setPen(c.textBright);
            QRect text = r.adjusted(qRound(8 * z), qRound(10 * z), 0, 0);
            if (!row->artist.isEmpty()) {
                QFont b = option.font;
                b.setWeight(QFont::DemiBold);
                const int w = QFontMetrics(b).horizontalAdvance(row->artist) + qRound(8 * z);
                p->setFont(b);
                p->setPen((option.state & QStyle::State_MouseOver) ? c.textBright : c.muted);
                p->drawText(QRect(r.right() - w, text.top(), w, text.height()), Qt::AlignLeft | Qt::AlignVCenter, row->artist);
                text.setRight(r.right() - w - qRound(8 * z));
                p->setFont(f);
                p->setPen(c.textBright);
            }
            p->drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
                        QFontMetrics(f).elidedText(row->title, Qt::ElideRight, text.width()));
            p->restore();
            return;
        }
        const bool picked = option.state & QStyle::State_Selected;
        if (picked || (option.state & QStyle::State_MouseOver)) {
            QPainterPath bg;
            bg.addRoundedRect(QRectF(r).adjusted(0, qRound(2 * z), 0, -qRound(2 * z)), 6 * z, 6 * z);
            p->fillPath(bg, picked ? c.cardSelected : c.raised);
        }
        const int side = qRound(44 * z);
        const QRect cover(r.left() + qRound(8 * z), r.center().y() - side / 2, side, side);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(cover), 4 * z, 4 * z);
        if (!row->cover.isNull()) {
            p->save();
            p->setClipPath(clip);
            const QPixmap scaled = row->cover.scaled(cover.size() * p->device()->devicePixelRatioF(),
                                                     Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            QRectF source(0, 0, scaled.width(), scaled.height());
            const qreal want = qreal(scaled.height());   // square: the middle of a wide picture
            if (scaled.width() > want)
                source = QRectF((scaled.width() - want) / 2, 0, want, want);
            p->drawPixmap(QRectF(cover), scaled, source);
            p->restore();
        } else {
            p->fillPath(clip, theme::placeholderFor(row->title));
        }
        const int textLeft = cover.right() + qRound(12 * z);
        const QRect text(textLeft, r.top(), r.right() - textLeft - qRound(6 * z), r.height());
        QFont title = option.font;
        title.setWeight(QFont::DemiBold);
        const QFontMetrics tm(title);
        const QFontMetrics sm(option.font);
        const int gap = qRound(2 * z);
        const int top = text.center().y() - (tm.height() + gap + sm.height()) / 2;
        p->setFont(title);
        p->setPen(row->playing ? c.accentText : c.textBright);
        p->drawText(QRect(text.left(), top, text.width(), tm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                    tm.elidedText(row->title, Qt::ElideRight, text.width()));
        QString sub = row->artist;
        if (row->suggested)
            sub = sub.isEmpty() ? QStringLiteral("Suggested") : QStringLiteral("Suggested  ·  ") + sub;
        p->setFont(option.font);
        p->setPen(c.muted);
        p->drawText(QRect(text.left(), top + tm.height() + gap, text.width(), sm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                    sm.elidedText(sub, Qt::ElideRight, text.width()));
        p->restore();
    }

    const QueuePanel::Row *rowAt(const QModelIndex &index) const
    {
        const int i = index.data(kRowRole).toInt();
        return i >= 0 && i < m_rows->size() ? &m_rows->at(i) : nullptr;
    }

    const QList<QueuePanel::Row> *m_rows;
};

// The double-clicked row rising to Now playing: a picture of the list as it
// was, slid up over the list being filled again underneath. Rows above the
// playing one (its heading) stay; the old playing row slides away under them.
class Slide : public QWidget {
public:
    Slide(QWidget *parent, const QPixmap &shot, int top) : QWidget(parent), m_shot(shot), m_top(top)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(parent->rect());
    }
    void setOffset(int offset) { m_offset = offset; update(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const qreal ratio = m_shot.devicePixelRatio();
        p.fillRect(rect(), theme::c().window);
        p.drawPixmap(QRect(0, 0, width(), m_top), m_shot, QRectF(0, 0, m_shot.width(), m_top * ratio));
        p.setClipRect(QRect(0, m_top, width(), height() - m_top));
        p.drawPixmap(0, -m_offset, m_shot);
    }

private:
    QPixmap m_shot;
    int m_top;
    int m_offset = 0;
};

} // namespace

QueuePanel::QueuePanel(QWidget *parent) : QWidget(parent)
{
    setObjectName("panel");
    setAttribute(Qt::WA_StyledBackground);
    setMinimumWidth(qRound(340 * theme::zoom()));
    theme::style(this, "QPushButton#qTab { background: transparent; border: none; border-bottom: 2px solid transparent;"
        "  padding: 6px 2px; margin-right: 14px; font-size: 11pt; font-weight: 700; color: @muted; }"
        "QPushButton#qTab:hover { color: @textBright; }"
        "QPushButton#qTab:checked { color: @textBright; border-bottom-color: @accent; }"
        "QListWidget { background: transparent; border: none; outline: none; }"
        "QListWidget::item { background: transparent; border: none; }");

    m_queueTab = new QPushButton("Queue");
    m_recentTab = new QPushButton("Recently played");
    for (QPushButton *tab : {m_queueTab, m_recentTab}) {
        tab->setObjectName("qTab");
        tab->setCheckable(true);
        tab->setCursor(Qt::PointingHandCursor);
    }
    m_queueTab->setChecked(true);
    connect(m_queueTab, &QPushButton::clicked, this, [this] { showTab(false); });
    connect(m_recentTab, &QPushButton::clicked, this, [this] { showTab(true); });
    auto *close = new QPushButton(QString(QChar(0xE8BB)));
    close->setObjectName("glyph");
    close->setToolTip("Hide the queue");
    close->setCursor(Qt::PointingHandCursor);
    connect(close, &QPushButton::clicked, this, [this] { if (onClose) onClose(); });
    auto *top = new QHBoxLayout;
    top->setContentsMargins(16, 10, 10, 4);
    top->setSpacing(0);
    top->addWidget(m_queueTab);
    top->addWidget(m_recentTab);
    top->addStretch(1);
    top->addWidget(close, 0, Qt::AlignVCenter);

    m_list = new QListWidget;
    m_list->setMouseTracking(true);
    m_list->viewport()->setMouseTracking(true);
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setUniformItemSizes(false);
    m_list->setItemDelegate(new RowDelegate(m_recentShown ? &m_recent : &m_queue, m_list));
    m_list->viewport()->installEventFilter(this);
    m_list->viewport()->setCursor(Qt::PointingHandCursor);
    connect(m_list, &QListWidget::itemSelectionChanged, this, [this] { if (!m_filling) pickedChanged(); });
    auto *remove = new QShortcut(QKeySequence::Delete, m_list);
    remove->setContext(Qt::WidgetShortcut);
    connect(remove, &QShortcut::activated, this, &QueuePanel::removePicked);
    // Escape lets go of the picked rows. Not a QShortcut: the window's own
    // Escape makes two, and Qt runs neither (tried, 2026-12-06).
    m_list->installEventFilter(this);

    m_gapLine = new QWidget(m_list->viewport());
    m_gapLine->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_gapLine->setAttribute(Qt::WA_StyledBackground);
    m_gapLine->hide();
    m_dragScroll = new QTimer(this);
    m_dragScroll->setInterval(16);
    connect(m_dragScroll, &QTimer::timeout, this, [this] {
        QScrollBar *bar = m_list->verticalScrollBar();
        bar->setValue(bar->value() + m_scrollStep);
        showGap(gapAt(m_lastY));
    });

    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 8);
    column->setSpacing(4);
    column->addLayout(top);
    column->addWidget(m_list, 1);
}

void QueuePanel::showTab(bool recent)
{
    m_queueTab->setChecked(!recent);
    m_recentTab->setChecked(recent);
    if (recent == m_recentShown)
        return;
    m_recentShown = recent;
    m_list->itemDelegate()->deleteLater();
    m_list->setItemDelegate(new RowDelegate(recent ? &m_recent : &m_queue, m_list));
    fill(recent ? m_recent : m_queue);
    m_list->verticalScrollBar()->setValue(0);
    if (onTab)
        onTab();
}

void QueuePanel::setQueue(const QList<Row> &rows)
{
    m_queue = rows;
    if (!m_recentShown)
        fill(m_queue);
}

void QueuePanel::setRecent(const QList<Row> &rows)
{
    m_recent = rows;
    if (m_recentShown)
        fill(m_recent);
}

void QueuePanel::fill(const QList<Row> &rows)
{
    // Filled again on every change of what plays: the place in the list is
    // kept, so a song ending doesn't throw the view back to the top.
    const int scrolled = m_list->verticalScrollBar()->value();
    m_list->setUpdatesEnabled(false);
    if (m_list->count() != rows.size()) {
        m_filling = true;
        m_list->clear();
        m_filling = false;
        for (int i = 0; i < rows.size(); ++i) {
            auto *item = new QListWidgetItem;
            item->setData(kRowRole, i);
            m_list->addItem(item);
        }
    }
    // Same count: the rows are painted from the list itself, nothing to redo
    // but the sizes (a header where a song was).
    // Headings (and the playing row) can't be picked; picked rows stay
    // picked by their song, wherever the list put them now.
    m_filling = true;
    QSet<qint64> present;
    for (int i = 0; i < rows.size(); ++i) {
        const Row &row = rows[i];
        QListWidgetItem *item = m_list->item(i);
        const bool pickable = row.kind == Row::Song && (m_recentShown || !row.playing);
        item->setFlags(pickable ? Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::ItemIsEnabled);
        if (!m_recentShown && row.id)
            present.insert(row.id);
        item->setSelected(pickable && (m_recentShown ? m_pickedRecent.contains(row.index) : m_pickedIds.contains(row.id)));
    }
    if (!m_recentShown)
        m_pickedIds.intersect(present);
    m_filling = false;
    m_list->doItemsLayout();
    m_list->setUpdatesEnabled(true);
    m_list->verticalScrollBar()->setValue(scrolled);
    m_list->viewport()->update();
}

bool QueuePanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_list) {
        if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
            static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape && !m_list->selectedItems().isEmpty()) {
            event->accept();
            if (event->type() == QEvent::KeyPress)
                m_list->clearSelection();
            return true;
        }
        return QWidget::eventFilter(watched, event);
    }
    if (watched != m_list->viewport())
        return QWidget::eventFilter(watched, event);
    const QList<Row> &rows = m_recentShown ? m_recent : m_queue;
    const auto rowAt = [this, &rows](const QPoint &at) {
        QListWidgetItem *item = m_list->itemAt(at);
        const int i = item ? item->data(kRowRole).toInt() : -1;
        return i >= 0 && i < rows.size() ? i : -1;
    };
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const int i = rowAt(mouse->position().toPoint());
        m_pressRow = -1;
        if (i >= 0 && rows[i].kind == Row::Header)
            return mouse->button() == Qt::LeftButton;   // its button acts on release; picks stay
        if (mouse->button() == Qt::LeftButton && i >= 0 && !m_recentShown && !rows[i].playing) {
            m_pressRow = i;
            m_pressAt = mouse->position().toPoint();
        }
        return false;   // the list picks the row (Ctrl, Shift as usual)
    }
    case QEvent::MouseMove: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (!(mouse->buttons() & Qt::LeftButton) || m_pressRow < 0)
            return false;
        m_lastY = mouse->position().toPoint().y();
        if (!m_dragging) {
            if ((mouse->position().toPoint() - m_pressAt).manhattanLength() < QApplication::startDragDistance())
                return true;
            QListWidgetItem *pressed = m_list->item(m_pressRow);
            if (!pressed || !pressed->isSelected())
                return true;   // Ctrl took it out: nothing to carry
            m_dragging = true;
            m_list->viewport()->setCursor(Qt::ClosedHandCursor);
        }
        showGap(gapAt(m_lastY));
        // Near an edge, the list scrolls on its own, faster the closer.
        const int edge = qRound(36 * theme::zoom());
        const int h = m_list->viewport()->height();
        m_scrollStep = m_lastY < edge ? -qMax(2, (edge - m_lastY) / 3)
                     : m_lastY > h - edge ? qMax(2, (m_lastY - (h - edge)) / 3) : 0;
        if (m_scrollStep && !m_dragScroll->isActive())
            m_dragScroll->start();
        else if (!m_scrollStep)
            m_dragScroll->stop();
        return true;   // a held button moves the picked rows, never picks more
    }
    case QEvent::MouseButtonRelease: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (m_dragging) {
            const int gap = m_gap;
            endDrag();
            drop(gap);
            return true;
        }
        m_pressRow = -1;
        const int i = rowAt(mouse->position().toPoint());
        if (i < 0 || mouse->button() != Qt::LeftButton)
            return false;
        const Row &row = rows[i];
        if (row.kind == Row::Header) {
            // Its button is at the right end of the heading.
            if (!row.artist.isEmpty() && mouse->position().x() > m_list->viewport()->width() * 0.6) {
                if (row.queued && onClearQueue)
                    onClearQueue();
                else if (!row.queued && onSaveQueue)
                    onSaveQueue();
            }
            return true;
        }
        return false;
    }
    case QEvent::MouseButtonDblClick: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const int i = rowAt(mouse->position().toPoint());
        if (i < 0 || mouse->button() != Qt::LeftButton || rows[i].kind == Row::Header)
            return true;
        const Row row = rows[i];
        if (m_recentShown) {
            if (onPlayRecent)
                onPlayRecent(row.index);
        } else if (!row.playing && onPlay) {
            slideToTop(i);
            m_pickedIds.remove(row.id);
            onPlay(row.index);
        }
        return true;
    }
    case QEvent::ContextMenu: {
        auto *menuEvent = static_cast<QContextMenuEvent *>(event);
        if (QListWidgetItem *item = m_list->itemAt(menuEvent->pos()))
            menuFor(item, menuEvent->globalPos());
        return true;
    }
    default:
        return QWidget::eventFilter(watched, event);
    }
}

QList<int> QueuePanel::pickedRows() const
{
    QList<int> picked;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->isSelected())
            picked << m_list->item(i)->data(kRowRole).toInt();
    return picked;
}

void QueuePanel::pickedChanged()
{
    const QList<Row> &rows = m_recentShown ? m_recent : m_queue;
    if (m_recentShown)
        m_pickedRecent.clear();
    else
        m_pickedIds.clear();
    for (int i : pickedRows()) {
        if (i < 0 || i >= rows.size())
            continue;
        if (m_recentShown)
            m_pickedRecent.insert(rows[i].index);
        else
            m_pickedIds.insert(rows[i].id);
    }
}

void QueuePanel::removePicked()
{
    if (m_recentShown || !onRemove)
        return;
    QList<int> indices;
    for (int i : pickedRows())
        if (i >= 0 && i < m_queue.size() && m_queue[i].kind == Row::Song && !m_queue[i].playing)
            indices << m_queue[i].index;
    if (indices.isEmpty())
        return;
    m_pickedIds.clear();
    onRemove(indices);
}

int QueuePanel::gapAt(int y) const
{
    // Nothing goes above the playing row: the first gap is right below it.
    int first = 0;
    for (int i = 0; i < m_queue.size(); ++i)
        if (m_queue[i].playing)
            first = i + 1;
    int gap = int(m_queue.size());
    if (QListWidgetItem *item = m_list->itemAt(QPoint(m_list->viewport()->width() / 2, y))) {
        const int i = item->data(kRowRole).toInt();
        const QRect r = m_list->visualItemRect(item);
        gap = y < r.center().y() ? i : i + 1;
    } else if (y < 0) {
        gap = first;
    }
    return qBound(first, gap, int(m_queue.size()));
}

void QueuePanel::showGap(int gap)
{
    m_gap = gap;
    if (gap < 0 || m_queue.isEmpty()) {
        m_gapLine->hide();
        return;
    }
    const qreal z = theme::zoom();
    const int y = gap < m_list->count() ? m_list->visualItemRect(m_list->item(gap)).top()
                                        : m_list->visualItemRect(m_list->item(m_list->count() - 1)).bottom() + 1;
    const int thick = qMax(2, qRound(2 * z));
    m_gapLine->setStyleSheet(QStringLiteral("background: %1; border-radius: %2px;")
                                 .arg(theme::c().accent.name()).arg(thick / 2));
    m_gapLine->setGeometry(qRound(16 * z), y - thick / 2, m_list->viewport()->width() - qRound(32 * z), thick);
    m_gapLine->show();
    m_gapLine->raise();
}

void QueuePanel::endDrag()
{
    m_dragging = false;
    m_pressRow = -1;
    m_scrollStep = 0;
    m_dragScroll->stop();
    m_gapLine->hide();
    m_list->viewport()->setCursor(Qt::PointingHandCursor);
}

void QueuePanel::drop(int gap)
{
    if (gap < 0 || !onMove)
        return;
    const QList<Row> &rows = m_queue;
    QList<int> indices;
    QSet<int> picked;
    for (int i : pickedRows())
        if (i >= 0 && i < rows.size() && rows[i].kind == Row::Song && !rows[i].playing) {
            indices << rows[i].index;
            picked.insert(i);
        }
    if (indices.isEmpty())
        return;
    // Right below the playing row is the top of the queue; elsewhere the
    // section is the heading above the gap.
    bool queued = false;
    if (gap > 0 && rows[gap - 1].playing) {
        queued = true;
    } else {
        for (int i = gap - 1; i >= 0; --i)
            if (rows[i].kind == Row::Header) {
                queued = rows[i].queued;
                break;
            }
    }
    // Before the first song below the gap that isn't being moved; none: after the last shown.
    int before = -1;
    for (int i = gap; i < rows.size() && before < 0; ++i)
        if (rows[i].kind == Row::Song && !picked.contains(i))
            before = rows[i].index;
    if (before < 0) {
        for (const Row &row : rows)
            if (row.kind == Row::Song)
                before = qMax(before, row.index + 1);
    }
    onMove(indices, before, queued);
}

void QueuePanel::slideToTop(int row)
{
    int playing = -1;
    for (int i = 0; i < m_queue.size(); ++i)
        if (m_queue[i].playing)
            playing = i;
    QScrollBar *bar = m_list->verticalScrollBar();
    if (playing < 0 || row <= playing || row >= m_list->count())
        return;
    if (bar->value() > 0) {
        // Scrolled down: the list glides back to the top instead.
        auto *glide = new QVariantAnimation(this);
        glide->setStartValue(bar->value());
        glide->setEndValue(0);
        glide->setDuration(260);
        glide->setEasingCurve(QEasingCurve::OutCubic);
        connect(glide, &QVariantAnimation::valueChanged, bar, [bar](const QVariant &v) { bar->setValue(v.toInt()); });
        glide->start(QAbstractAnimation::DeleteWhenStopped);
        return;
    }
    const int top = m_list->visualItemRect(m_list->item(playing)).top();
    const int rise = m_list->visualItemRect(m_list->item(row)).top() - top;
    if (rise <= 0)
        return;
    auto *slide = new Slide(m_list->viewport(), m_list->viewport()->grab(), top);
    slide->show();
    slide->raise();
    auto *anim = new QVariantAnimation(slide);
    anim->setStartValue(0);
    anim->setEndValue(rise);
    anim->setDuration(qBound(220, 160 + rise / 3, 420));
    anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(anim, &QVariantAnimation::valueChanged, slide, [slide](const QVariant &v) { slide->setOffset(v.toInt()); });
    connect(anim, &QVariantAnimation::finished, slide, &QObject::deleteLater);
    anim->start();
}

void QueuePanel::menuFor(QListWidgetItem *item, const QPoint &global)
{
    const QList<Row> &rows = m_recentShown ? m_recent : m_queue;
    const int i = item->data(kRowRole).toInt();
    if (i < 0 || i >= rows.size() || rows[i].kind == Row::Header)
        return;
    // As a list page: a row outside the picked ones is picked alone.
    if ((item->flags() & Qt::ItemIsSelectable) && !item->isSelected()) {
        m_list->clearSelection();
        item->setSelected(true);
    }
    const Row row = rows[i];
    const bool recent = m_recentShown;
    QList<int> picked;   // places (mpv's or the history's) of the picked songs
    for (int r : pickedRows())
        if (r >= 0 && r < rows.size() && rows[r].kind == Row::Song && (recent || !rows[r].playing))
            picked << rows[r].index;
    const int count = int(picked.size());
    FadingMenu menu(this);
    if (recent) {
        if (count <= 1)
            menu.addAction("Play", this, [this, row] { if (onPlayRecent) onPlayRecent(row.index); });
        menu.addAction(count > 1 ? QStringLiteral("Add %1 to queue").arg(count) : QStringLiteral("Add to queue"),
                       this, [this, picked] { if (onQueueRecent) onQueueRecent(picked); });
    } else {
        if (!row.playing && count <= 1)
            menu.addAction("Play", this, [this, i, row] {
                slideToTop(i);
                if (onPlay)
                    onPlay(row.index);
            });
        if (!row.playing && count > 0)
            menu.addAction(count > 1 ? QStringLiteral("Remove %1 from queue").arg(count) : QStringLiteral("Remove from queue"),
                           this, &QueuePanel::removePicked);
    }
    if (!row.artist.isEmpty() && count <= 1)
        menu.addAction("Go to artist", this, [this, row, recent] { if (onArtist) onArtist(row.index, recent); });
    if (count <= 1)
        menu.addAction("Don't play this song", this, [this, row, recent] { if (onNever) onNever(row.index, recent); });
    if (!row.artist.isEmpty() && count <= 1)
        menu.addAction("Don't play this artist", this, [this, row, recent] { if (onNeverArtist) onNeverArtist(row.index, recent); });
    if (!menu.isEmpty())
        menu.exec(global);
}
