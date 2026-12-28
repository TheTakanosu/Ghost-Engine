#include "tour.h"

#include "theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

constexpr int kMargin = 8;   // the lit part's room around its widget

QLabel *label(const QString &text, qreal points, const QColor &colour, int weight = QFont::Normal)
{
    auto *l = new QLabel(text);
    QFont f = l->font();
    f.setPointSizeF(points);
    f.setWeight(QFont::Weight(weight));
    l->setFont(f);
    l->setStyleSheet(QStringLiteral("QLabel { color: %1; background: transparent; }").arg(colour.name()));
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    return l;
}

} // namespace

Tour::Tour(QWidget *window, const QList<Step> &steps) : QWidget(window), m_steps(steps)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFocusPolicy(Qt::StrongFocus);
    setGeometry(window->rect());
    window->installEventFilter(this);

    m_card = new QWidget(this);
    m_card->setObjectName("tourCard");
    m_card->setAttribute(Qt::WA_StyledBackground);
    theme::style(m_card, QStringLiteral("QWidget#tourCard { background: @popup; border: 1px solid @line; border-radius: 14px; }"));
    m_card->setFixedWidth(340);
    auto *box = new QVBoxLayout(m_card);
    box->setContentsMargins(20, 16, 20, 16);
    box->setSpacing(6);
    m_count = label(QString(), 9, theme::c().muted, QFont::DemiBold);
    m_title = label(QString(), 12.5, theme::c().textBright, QFont::DemiBold);
    m_text = label(QString(), 10.5, theme::c().textBody);
    box->addWidget(m_count);
    box->addWidget(m_title);
    box->addWidget(m_text);
    box->addSpacing(8);
    m_skip = new QPushButton(QStringLiteral("Skip tour"));
    m_next = new QPushButton(QStringLiteral("Next"));
    for (QPushButton *b : {m_skip, m_next}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setAutoDefault(false);
    }
    theme::style(m_skip, QStringLiteral(
        "QPushButton { min-height: 32px; max-height: 32px; padding: 0 14px; border-radius: 9px; font-size: 10pt;"
        " font-weight: 600; color: @muted; background: transparent; border: none; }"
        "QPushButton:hover { color: @textBright; }"));
    theme::style(m_next, QStringLiteral(
        "QPushButton { min-height: 32px; max-height: 32px; padding: 0 20px; border-radius: 9px; font-size: 10pt;"
        " font-weight: 600; color: @onAccent; background: @accent; border: none; }"
        "QPushButton:hover { background: @accentHover; }"));
    connect(m_skip, &QPushButton::clicked, this, &Tour::finish);
    connect(m_next, &QPushButton::clicked, this, [this] {
        if (m_index + 1 < m_steps.size())
            show(m_index + 1);
        else
            finish();
    });
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(m_skip);
    row->addWidget(m_next);
    box->addLayout(row);

    QWidget::show();
    raise();
    setFocus();
    show(0);
}

void Tour::show(int index)
{
    m_index = index;
    const Step &step = m_steps[index];
    m_target = step.pick ? step.pick() : step.target.data();
    if (m_target && !m_target->isVisible())
        m_target = nullptr;
    m_count->setText(QStringLiteral("%1 / %2").arg(index + 1).arg(m_steps.size()));
    m_title->setText(step.title);
    m_text->setText(step.text);
    m_skip->setVisible(index + 1 < m_steps.size());
    m_next->setText(index + 1 < m_steps.size() ? QStringLiteral("Next") : QStringLiteral("Done"));
    m_card->adjustSize();
    placeCard();
    update();
}

void Tour::finish()
{
    if (onDone)
        onDone();
    close();
}

QRect Tour::hole() const
{
    if (!m_target)
        return {};
    const QRect r(m_target->mapTo(parentWidget(), QPoint(0, 0)), m_target->size());
    return r.adjusted(-kMargin, -kMargin, kMargin, kMargin).intersected(rect());
}

void Tour::placeCard()
{
    const QRect lit = hole();
    const QSize size = m_card->sizeHint().expandedTo(m_card->size());
    QPoint at;
    if (lit.isEmpty()) {
        at = rect().center() - QPoint(size.width() / 2, size.height() / 2);
    } else if (lit.right() + 16 + size.width() <= width()) {
        at = QPoint(lit.right() + 16, lit.top());                       // to its right
    } else if (lit.bottom() + 16 + size.height() <= height()) {
        at = QPoint(lit.right() - size.width(), lit.bottom() + 16);     // under it
    } else {
        at = QPoint(lit.left() + (lit.width() - size.width()) / 2, lit.top() - 16 - size.height());   // over it
    }
    at.setX(qBound(12, at.x(), width() - size.width() - 12));
    at.setY(qBound(12, at.y(), height() - size.height() - 12));
    m_card->move(at);
    m_card->raise();
}

void Tour::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath dim;
    dim.addRect(QRectF(rect()));
    const QRect lit = hole();
    if (!lit.isEmpty()) {
        QPainterPath light;
        light.addRoundedRect(QRectF(lit), 12, 12);
        dim = dim.subtracted(light);
        p.fillPath(dim, QColor(0, 0, 0, 165));
        p.setPen(QPen(theme::accent(), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(lit).adjusted(1, 1, -1, -1), 12, 12);
    } else {
        p.fillPath(dim, QColor(0, 0, 0, 165));
    }
}

bool Tour::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        setGeometry(parentWidget()->rect());
        placeCard();
        update();
    }
    return QWidget::eventFilter(watched, event);
}

void Tour::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape)
        finish();
    else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Right)
        m_next->click();
    else if (event->key() == Qt::Key_Left && m_index > 0)
        show(m_index - 1);
}
