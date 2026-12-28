#include "ghostdialog.h"

#include "theme.h"

#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QApplication>
#include <functional>
#include <QGridLayout>
#include <QLinearGradient>
#include <QRegularExpressionValidator>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QShowEvent>
#include <QTimer>
#include <QVBoxLayout>

namespace ghost {

namespace {

class DragAnywhere : public QObject {
public:
    explicit DragAnywhere(QWidget *window) : QObject(window), m_window(window)
    {
        qApp->installEventFilter(this);   // removed with the window
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (!widget || widget->window() != m_window)
            return false;
        switch (event->type()) {
        case QEvent::MouseButtonPress: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            m_from = QPoint();
            m_moving = false;
            // Buttons click, fields take the caret, scroll bars scroll, and
            // a widget with a drag of its own (the colour area and hue strip,
            // marked "ownDrag") keeps it: dragging there moved the window
            // instead of the colour (Batin, 2026-12-06).
            for (QWidget *w = widget; w && w != m_window; w = w->parentWidget())
                if (qobject_cast<QAbstractButton *>(w) || qobject_cast<QScrollBar *>(w) ||
                    qobject_cast<QLineEdit *>(w) || qobject_cast<QPlainTextEdit *>(w) ||
                    w->property("ownDrag").toBool())
                    return false;
            if (mouse->button() != Qt::LeftButton)
                return false;
            // A label with a link or selectable text keeps its press.
            if (auto *label = qobject_cast<QLabel *>(widget))
                if (label->textInteractionFlags() & (Qt::LinksAccessibleByMouse | Qt::TextSelectableByMouse))
                    return false;
            m_press = mouse->globalPosition().toPoint();
            m_from = m_press - m_window->frameGeometry().topLeft();
            return false;
        }
        case QEvent::MouseMove: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (m_from.isNull() || !(mouse->buttons() & Qt::LeftButton))
                return false;
            const QPoint at = mouse->globalPosition().toPoint();
            if (!m_moving && (at - m_press).manhattanLength() < QApplication::startDragDistance())
                return false;
            m_moving = true;
            m_window->move(at - m_from);
            return true;
        }
        case QEvent::MouseButtonRelease:
            m_from = QPoint();
            if (m_moving) {
                m_moving = false;
                return true;
            }
            return false;
        default:
            return false;
        }
    }

private:
    QWidget *m_window;
    QPoint m_press;
    QPoint m_from;
    bool m_moving = false;
};

QLabel *label(const QString &text, qreal points, const QColor &colour, int weight = QFont::Normal)
{
    auto *l = new QLabel(text);
    QFont f = l->font();
    f.setPointSizeF(points);
    f.setWeight(QFont::Weight(weight));
    l->setFont(f);
    l->setStyleSheet(QStringLiteral("QLabel { color: %1; background: transparent; }").arg(colour.name()));
    l->setWordWrap(true);
    return l;
}

void frameless(QDialog *dialog)
{
    dialog->setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    dialog->setAttribute(Qt::WA_TranslucentBackground);
    dragFromAnywhere(dialog);
}

void paintCard(QWidget *w)
{
    QPainter p(w);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(theme::c().line, 1));
    p.setBrush(theme::c().popup);
    p.drawRoundedRect(QRectF(w->rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
}

// The main button in the accent, the others quiet: as the Updated window.
void styleButton(QPushButton *button, bool main)
{
    button->setCursor(Qt::PointingHandCursor);
    button->setAutoDefault(false);
    theme::style(button, main
        ? QStringLiteral("QPushButton { min-height: 34px; max-height: 34px; padding: 0 20px; border-radius: 9px;"
                         " font-size: 10.5pt; font-weight: 600; color: @onAccent; background: @accent; border: none; }"
                         "QPushButton:hover { background: @accentHover; }")
        : QStringLiteral("QPushButton { min-height: 34px; max-height: 34px; padding: 0 18px; border-radius: 9px;"
                         " font-size: 10.5pt; font-weight: 600; color: @textBright; background: @card; border: 1px solid @line; }"
                         "QPushButton:hover { background: @raised; }"));
}

QString standardText(QMessageBox::StandardButton b)
{
    switch (b) {
    case QMessageBox::Ok: return QStringLiteral("OK");
    case QMessageBox::Save: return QStringLiteral("Save");
    case QMessageBox::SaveAll: return QStringLiteral("Save all");
    case QMessageBox::Open: return QStringLiteral("Open");
    case QMessageBox::Yes: return QStringLiteral("Yes");
    case QMessageBox::YesToAll: return QStringLiteral("Yes to all");
    case QMessageBox::No: return QStringLiteral("No");
    case QMessageBox::NoToAll: return QStringLiteral("No to all");
    case QMessageBox::Abort: return QStringLiteral("Abort");
    case QMessageBox::Retry: return QStringLiteral("Retry");
    case QMessageBox::Ignore: return QStringLiteral("Ignore");
    case QMessageBox::Close: return QStringLiteral("Close");
    case QMessageBox::Cancel: return QStringLiteral("Cancel");
    case QMessageBox::Discard: return QStringLiteral("Discard");
    case QMessageBox::Help: return QStringLiteral("Help");
    case QMessageBox::Apply: return QStringLiteral("Apply");
    case QMessageBox::Reset: return QStringLiteral("Reset");
    case QMessageBox::RestoreDefaults: return QStringLiteral("Restore defaults");
    default: return QString();
    }
}

QMessageBox::ButtonRole standardRole(QMessageBox::StandardButton b)
{
    switch (b) {
    case QMessageBox::Ok: case QMessageBox::Save: case QMessageBox::Open: case QMessageBox::SaveAll:
    case QMessageBox::Retry: case QMessageBox::Ignore:
        return QMessageBox::AcceptRole;
    case QMessageBox::Cancel: case QMessageBox::Close: case QMessageBox::Abort:
        return QMessageBox::RejectRole;
    case QMessageBox::Discard: return QMessageBox::DestructiveRole;
    case QMessageBox::Help: return QMessageBox::HelpRole;
    case QMessageBox::Apply: return QMessageBox::ApplyRole;
    case QMessageBox::Yes: case QMessageBox::YesToAll: return QMessageBox::YesRole;
    case QMessageBox::No: case QMessageBox::NoToAll: return QMessageBox::NoRole;
    case QMessageBox::Reset: case QMessageBox::RestoreDefaults: return QMessageBox::ResetRole;
    default: return QMessageBox::InvalidRole;
    }
}

// Where in the row a role goes, left to right: extra actions, then the
// answer, then the way out (Windows' order: OK Cancel, Yes No).
int rowOrder(QMessageBox::ButtonRole role)
{
    switch (role) {
    case QMessageBox::HelpRole: case QMessageBox::ResetRole: return 0;
    case QMessageBox::ActionRole: return 1;
    case QMessageBox::AcceptRole: case QMessageBox::YesRole: case QMessageBox::ApplyRole: return 2;
    case QMessageBox::DestructiveRole: return 3;
    case QMessageBox::NoRole: return 4;
    default: return 5;   // RejectRole
    }
}

// A dialog with one field: getText and getMultiLineText.
class TextDialog : public QDialog {
public:
    TextDialog(QWidget *parent, const QString &title, const QString &prompt, QWidget *field) : QDialog(parent)
    {
        frameless(this);
        setWindowTitle(title);
        setFixedWidth(420);
        auto *box = new QVBoxLayout(this);
        box->setContentsMargins(24, 18, 24, 20);
        box->setSpacing(0);
        box->addWidget(label(title, 13, theme::c().textBright, QFont::DemiBold));
        if (!prompt.isEmpty()) {
            box->addSpacing(6);
            auto *ask = label(prompt, 10.5, theme::c().textBody);
            ask->setTextFormat(Qt::PlainText);
            box->addWidget(ask);
        }
        box->addSpacing(12);
        theme::style(field, QStringLiteral(
            "QLineEdit, QPlainTextEdit { background: @card; color: @textBright; border: 1px solid @line;"
            " border-radius: 8px; padding: 6px 10px; font-size: 10.5pt; selection-background-color: @accent;"
            " selection-color: @onAccent; }"
            "QLineEdit { padding: 0 10px; min-height: 32px; max-height: 32px; }"
            "QLineEdit:focus, QPlainTextEdit:focus { border-color: @accent; }"));
        box->addWidget(field);
        box->addSpacing(16);
        auto *cancel = new QPushButton("Cancel");
        auto *ok = new QPushButton("OK");
        styleButton(cancel, false);
        styleButton(ok, true);
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        row->addStretch(1);
        row->addWidget(ok);
        row->addWidget(cancel);
        box->addLayout(row);
    }

protected:
    void paintEvent(QPaintEvent *) override { paintCard(this); }
    void showEvent(QShowEvent *event) override
    {
        QDialog::showEvent(event);
        placeOver(this, parentWidget());
    }
};

} // namespace

void dragFromAnywhere(QWidget *window)
{
    new DragAnywhere(window);
}

void makeFrameless(QDialog *dialog)
{
    frameless(dialog);
}

void paintFramelessCard(QWidget *window)
{
    paintCard(window);
}

void placeOver(QWidget *window, QWidget *parent)
{
    QScreen *screen = parent ? parent->window()->screen() : QGuiApplication::primaryScreen();
    const QRect room = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
    const QRect over = parent ? parent->window()->frameGeometry() : room;
    QRect where(QPoint(0, 0), window->size());
    where.moveCenter(over.center());
    where.moveLeft(qBound(room.left(), where.left(), room.right() + 1 - where.width()));
    where.moveTop(qBound(room.top(), where.top(), room.bottom() + 1 - where.height()));
    window->move(where.topLeft());
}

// ---- Box ----

Box::Box(QWidget *parent) : QDialog(parent)
{
    build();
}

Box::Box(QMessageBox::Icon, const QString &title, const QString &text,
                       QMessageBox::StandardButtons buttons, QWidget *parent)
    : QDialog(parent)
{
    build();
    setWindowTitle(title);
    setText(text);
    for (int bit = QMessageBox::FirstButton; bit <= QMessageBox::LastButton; bit <<= 1)
        if (buttons & bit)
            addButton(QMessageBox::StandardButton(bit));
}

void Box::build()
{
    frameless(this);
    setMinimumWidth(360);
    setMaximumWidth(500);
    m_title = label(QString(), 13, theme::c().textBright, QFont::DemiBold);
    m_title->setTextFormat(Qt::PlainText);
    m_text = label(QString(), 10.5, theme::c().textBright);
    m_text->setTextFormat(Qt::PlainText);   // as QMessageBox's AutoText would read plain lines
    m_more = label(QString(), 10, theme::c().textBody);
    m_more->setTextFormat(Qt::PlainText);
    m_more->hide();
    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(24, 18, 24, 20);
    box->setSpacing(0);
    box->addWidget(m_title);
    box->addSpacing(8);
    box->addWidget(m_text);
    box->addSpacing(6);
    box->addWidget(m_more);
    box->addSpacing(14);
    m_row = new QHBoxLayout;
    m_row->setSpacing(8);
    m_row->addStretch(1);
    box->addLayout(m_row);
    connect(this, &QWidget::windowTitleChanged, m_title, &QLabel::setText);
}

void Box::setText(const QString &text)
{
    // QMessageBox's AutoText: a text that looks like HTML is shown as HTML.
    if (m_text->textFormat() != Qt::RichText && Qt::mightBeRichText(text))
        m_text->setTextFormat(Qt::RichText);
    m_text->setText(text);
}

void Box::setInformativeText(const QString &text)
{
    m_more->setText(text);
    m_more->setVisible(!text.isEmpty());
}

void Box::setTextFormat(Qt::TextFormat format)
{
    m_text->setTextFormat(format);
}

void Box::setTextInteractionFlags(Qt::TextInteractionFlags flags)
{
    m_text->setTextInteractionFlags(flags);
    m_text->setOpenExternalLinks(flags & Qt::LinksAccessibleByMouse);
}

QPushButton *Box::add(const QString &text, QMessageBox::ButtonRole role, QMessageBox::StandardButton standard)
{
    auto *button = new QPushButton(text);
    m_buttons << Button{button, role, standard};
    connect(button, &QPushButton::clicked, this, [this, button, role] {
        m_clicked = button;
        if (role == QMessageBox::RejectRole || role == QMessageBox::NoRole)
            QDialog::done(QDialog::Rejected);
        else
            QDialog::done(QDialog::Accepted);
    });
    // Laid out again in role order, each time one is added.
    while (m_row->count() > 1)
        m_row->takeAt(1);
    QList<Button> ordered = m_buttons;
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const Button &a, const Button &b) { return rowOrder(a.role) < rowOrder(b.role); });
    for (const Button &b : ordered)
        m_row->addWidget(b.button);
    restyle();
    return button;
}

QPushButton *Box::addButton(const QString &text, QMessageBox::ButtonRole role)
{
    return add(text, role, QMessageBox::NoButton);
}

QPushButton *Box::addButton(QMessageBox::StandardButton button)
{
    return add(standardText(button), standardRole(button), button);
}

void Box::setDefaultButton(QPushButton *button)
{
    m_default = button;
    restyle();
}

void Box::restyle()
{
    // QMessageBox's default when none is set: the first that answers yes.
    QPushButton *main = m_default;
    if (!main)
        for (const Button &b : m_buttons)
            if (b.role == QMessageBox::AcceptRole || b.role == QMessageBox::YesRole) {
                main = b.button;
                break;
            }
    if (!main && m_buttons.size() == 1)
        main = m_buttons.first().button;
    for (const Button &b : m_buttons) {
        styleButton(b.button, b.button == main);
        b.button->setDefault(b.button == main);
    }
}

QMessageBox::StandardButton Box::standardButton(QAbstractButton *button) const
{
    for (const Button &b : m_buttons)
        if (b.button == button)
            return b.standard;
    return QMessageBox::NoButton;
}

void Box::reject()
{
    // Escape or the window closing: QMessageBox's escape button, the one
    // that says no (Cancel, then No), or the only one there is.
    if (!m_clicked) {
        QPushButton *out = nullptr;
        for (const Button &b : m_buttons)
            if (b.role == QMessageBox::RejectRole)
                out = b.button;
        if (!out)
            for (const Button &b : m_buttons)
                if (b.role == QMessageBox::NoRole)
                    out = b.button;
        if (!out && m_buttons.size() == 1)
            out = m_buttons.first().button;
        if (!out)
            return;   // as QMessageBox: no way out but a button
        m_clicked = out;
    }
    QDialog::reject();
}

int Box::exec()
{
    m_clicked = nullptr;
    if (m_buttons.isEmpty())
        addButton(QMessageBox::Ok);
    adjustSize();
    QDialog::exec();
    // QMessageBox::exec's value: the standard button, or the place of a custom one.
    const QMessageBox::StandardButton standard = standardButton(m_clicked);
    if (standard != QMessageBox::NoButton)
        return standard;
    for (int i = 0; i < m_buttons.size(); ++i)
        if (m_buttons[i].button == m_clicked)
            return i;
    return -1;
}

void Box::paintEvent(QPaintEvent *)
{
    paintCard(this);
}

void Box::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (QPushButton *main = [this]() -> QPushButton * {
            for (const Button &b : m_buttons)
                if (b.button->isDefault())
                    return b.button;
            return nullptr;
        }())
        main->setFocus();
    placeOver(this, parentWidget());
    // Over the video's floating windows too, and with the keyboard: a box
    // asked while a video loaded sat under them, its buttons out of reach
    // (2026-12-18).
    raise();
    activateWindow();
}

QMessageBox::StandardButton Box::ask(QWidget *parent, const QString &title, const QString &text,
                                            QMessageBox::StandardButtons buttons,
                                            QMessageBox::StandardButton defaultButton)
{
    Box box(QMessageBox::NoIcon, title, text, buttons, parent);
    if (defaultButton != QMessageBox::NoButton)
        for (const Button &b : box.m_buttons)
            if (b.standard == defaultButton)
                box.setDefaultButton(b.button);
    box.exec();
    return box.standardButton(box.clickedButton());
}

QMessageBox::StandardButton Box::question(QWidget *parent, const QString &title, const QString &text,
                                                 QMessageBox::StandardButtons buttons,
                                                 QMessageBox::StandardButton defaultButton)
{
    return ask(parent, title, text, buttons, defaultButton);
}

QMessageBox::StandardButton Box::warning(QWidget *parent, const QString &title, const QString &text,
                                                QMessageBox::StandardButtons buttons,
                                                QMessageBox::StandardButton defaultButton)
{
    return ask(parent, title, text, buttons, defaultButton);
}

QMessageBox::StandardButton Box::information(QWidget *parent, const QString &title, const QString &text,
                                                    QMessageBox::StandardButtons buttons,
                                                    QMessageBox::StandardButton defaultButton)
{
    return ask(parent, title, text, buttons, defaultButton);
}

// ---- text ----

QString getText(QWidget *parent, const QString &title, const QString &prompt, QLineEdit::EchoMode mode,
                const QString &text, bool *ok, Qt::WindowFlags, Qt::InputMethodHints hints)
{
    auto *field = new QLineEdit(text);
    field->setEchoMode(mode);
    field->setInputMethodHints(hints);
    field->selectAll();
    TextDialog dialog(parent, title, prompt, field);
    field->setFocus();
    const bool accepted = dialog.exec() == QDialog::Accepted;
    if (ok)
        *ok = accepted;
    return accepted ? field->text() : QString();
}

QString getMultiLineText(QWidget *parent, const QString &title, const QString &prompt, const QString &text, bool *ok,
                         Qt::WindowFlags, Qt::InputMethodHints hints)
{
    auto *field = new QPlainTextEdit(text);
    field->setInputMethodHints(hints);
    field->setTabChangesFocus(true);
    field->setMinimumHeight(120);
    TextDialog dialog(parent, title, prompt, field);
    field->setFocus();
    const bool accepted = dialog.exec() == QDialog::Accepted;
    if (ok)
        *ok = accepted;
    return accepted ? field->toPlainText() : QString();
}


// ---- colour ----

namespace {

// Saturation left to right, brightness top to bottom, for one hue.
class ColourArea : public QWidget {
public:
    std::function<void()> onChange;
    explicit ColourArea(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedSize(300, 190);
        setCursor(Qt::CrossCursor);
        setProperty("ownDrag", true);
    }
    void setHsv(qreal h, qreal s, qreal v) { m_h = h; m_s = s; m_v = v; update(); }
    qreal saturation() const { return m_s; }
    qreal value() const { return m_v; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(rect()), 10, 10);
        p.setClipPath(clip);
        p.fillRect(rect(), QColor::fromHsvF(qMax<qreal>(0, m_h), 1, 1));
        QLinearGradient white(0, 0, width(), 0);
        white.setColorAt(0, Qt::white);
        white.setColorAt(1, QColor(255, 255, 255, 0));
        p.fillRect(rect(), white);
        QLinearGradient black(0, 0, 0, height());
        black.setColorAt(0, QColor(0, 0, 0, 0));
        black.setColorAt(1, Qt::black);
        p.fillRect(rect(), black);
        p.setClipping(false);
        const QPointF at(m_s * (width() - 1), (1 - m_v) * (height() - 1));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::black, 3));
        p.drawEllipse(at, 7, 7);
        p.setPen(QPen(Qt::white, 1.6));
        p.drawEllipse(at, 7, 7);
    }
    void mousePressEvent(QMouseEvent *e) override { pick(e->position()); }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            pick(e->position());
    }

private:
    void pick(const QPointF &at)
    {
        m_s = qBound<qreal>(0, at.x() / (width() - 1), 1);
        m_v = 1 - qBound<qreal>(0, at.y() / (height() - 1), 1);
        update();
        if (onChange)
            onChange();
    }
    qreal m_h = 0, m_s = 1, m_v = 1;
};

// The hue, left to right.
class HueStrip : public QWidget {
public:
    std::function<void()> onChange;
    explicit HueStrip(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedSize(300, 16);
        setCursor(Qt::PointingHandCursor);
        setProperty("ownDrag", true);
    }
    void setHue(qreal h) { m_h = qMax<qreal>(0, h); update(); }
    qreal hue() const { return m_h; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient g(0, 0, width(), 0);
        for (int i = 0; i <= 6; ++i)
            g.setColorAt(i / 6.0, QColor::fromHsvF(qMin(i / 6.0, 0.9999), 1, 1));
        QPainterPath bar;
        bar.addRoundedRect(QRectF(rect()).adjusted(0, 3, 0, -3), 5, 5);
        p.fillPath(bar, g);
        const qreal x = m_h * (width() - 1);
        p.setPen(QPen(Qt::black, 3));
        p.setBrush(QColor::fromHsvF(qMin(m_h, 0.9999), 1, 1));
        p.drawEllipse(QPointF(qBound<qreal>(7, x, width() - 8), height() / 2.0), 7, 7);
        p.setPen(QPen(Qt::white, 1.6));
        p.drawEllipse(QPointF(qBound<qreal>(7, x, width() - 8), height() / 2.0), 7, 7);
    }
    void mousePressEvent(QMouseEvent *e) override { pick(e->position().x()); }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            pick(e->position().x());
    }

private:
    void pick(qreal x)
    {
        m_h = qBound<qreal>(0, x / (width() - 1), 0.9999);
        update();
        if (onChange)
            onChange();
    }
    qreal m_h = 0;
};

// Old colour on the left, the new one on the right.
class Swatch : public QWidget {
public:
    Swatch(const QColor &old, QWidget *parent = nullptr) : QWidget(parent), m_old(old), m_new(old) { setFixedSize(72, 34); }
    void setColour(const QColor &c) { m_new = c; update(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath all;
        all.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
        p.setClipPath(all);
        p.fillRect(QRect(0, 0, width() / 2, height()), m_old);
        p.fillRect(QRect(width() / 2, 0, width() - width() / 2, height()), m_new);
        p.setClipping(false);
        p.setPen(QPen(theme::c().line, 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(all);
    }

private:
    QColor m_old, m_new;
};

class ColourDialog : public QDialog {
public:
    ColourDialog(const QColor &initial, QWidget *parent, const QString &title) : QDialog(parent)
    {
        frameless(this);
        setWindowTitle(title);
        const QColor start = initial.isValid() ? initial : QColor(Qt::white);
        auto *box = new QVBoxLayout(this);
        box->setContentsMargins(24, 18, 24, 20);
        box->setSpacing(0);
        box->addWidget(label(title, 13, theme::c().textBright, QFont::DemiBold));
        box->addSpacing(14);
        m_area = new ColourArea;
        m_hue = new HueStrip;
        box->addWidget(m_area);
        box->addSpacing(10);
        box->addWidget(m_hue);
        box->addSpacing(12);

        // Ready colours: Spotify-ish greens and the usual hues, then greys.
        auto *ready = new QGridLayout;
        ready->setHorizontalSpacing(6);
        ready->setVerticalSpacing(6);
        const QList<QColor> colours{
            QColor("#1ed760"), QColor("#2e77d0"), QColor("#8d67ab"), QColor("#e91429"), QColor("#f59b23"),
            QColor("#ffc864"), QColor("#27856a"), QColor("#509bf5"), QColor("#af2896"), QColor("#e8115b"),
            QColor("#ffffff"), QColor("#b3b3b3"), QColor("#535353"), QColor("#282828"), QColor("#000000")};
        for (int i = 0; i < colours.size(); ++i) {
            auto *b = new QPushButton;
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(colours[i].name());
            b->setStyleSheet(QStringLiteral("QPushButton { background: %1; border: 1px solid %2; border-radius: 6px;"
                                            " min-width: 52px; max-width: 52px; min-height: 22px; max-height: 22px; }"
                                            "QPushButton:hover { border: 2px solid %3; }")
                                 .arg(colours[i].name(), theme::c().line.name(), theme::c().textBright.name()));
            const QColor c = colours[i];
            connect(b, &QPushButton::clicked, this, [this, c] { setColour(c); });
            ready->addWidget(b, i / 5, i % 5);
        }
        box->addLayout(ready);
        box->addSpacing(14);

        m_hex = new QLineEdit;
        m_hex->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("#?[0-9A-Fa-f]{0,6}")), m_hex));
        m_hex->setFixedWidth(92);
        theme::style(m_hex, QStringLiteral(
            "QLineEdit { background: @card; color: @textBright; border: 1px solid @line; border-radius: 8px;"
            " padding: 0 8px; font-size: 10pt; min-height: 28px; max-height: 28px; }"
            "QLineEdit:focus { border-color: @accent; }"));
        m_swatch = new Swatch(start);
        auto *hexRow = new QHBoxLayout;
        hexRow->setSpacing(10);
        hexRow->addWidget(label(QStringLiteral("Hex"), 10.5, theme::c().textBody), 0);
        hexRow->addWidget(m_hex);
        hexRow->addStretch(1);
        hexRow->addWidget(m_swatch);
        box->addLayout(hexRow);
        box->addSpacing(16);

        auto *cancel = new QPushButton("Cancel");
        auto *ok = new QPushButton("OK");
        styleButton(cancel, false);
        styleButton(ok, true);
        ok->setDefault(true);
        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        row->addStretch(1);
        row->addWidget(ok);
        row->addWidget(cancel);
        box->addLayout(row);

        m_area->onChange = [this] {
            m_colour = QColor::fromHsvF(m_hue->hue(), m_area->saturation(), m_area->value());
            shown(true);
        };
        m_hue->onChange = m_area->onChange;
        connect(m_hex, &QLineEdit::textEdited, this, [this](const QString &text) {
            QString t = text.startsWith(QLatin1Char('#')) ? text : QLatin1Char('#') + text;
            if (t.size() != 7)
                return;
            const QColor c(t);
            if (c.isValid())
                setColour(c, false);
        });
        setColour(start);
    }

    QColor colour() const { return m_colour; }
    void setPreview(const std::function<void(const QColor &)> &preview)
    {
        m_preview = preview;
        if (!m_previewSoon) {
            m_previewSoon = new QTimer(this);
            m_previewSoon->setSingleShot(true);
            m_previewSoon->setInterval(150);
            connect(m_previewSoon, &QTimer::timeout, this, [this] {
                if (m_preview)
                    m_preview(m_colour);
            });
        }
    }

protected:
    void paintEvent(QPaintEvent *) override { paintCard(this); }
    void showEvent(QShowEvent *event) override
    {
        QDialog::showEvent(event);
        placeOver(this, parentWidget());
    }

private:
    void setColour(const QColor &c, bool writeHex = true)
    {
        m_colour = c;
        float h, s, v;
        c.getHsvF(&h, &s, &v);
        // A grey has no hue: keep the strip where it was.
        if (h >= 0)
            m_hue->setHue(h);
        m_area->setHsv(m_hue->hue(), s, v);
        shown(writeHex);
    }
    void shown(bool writeHex)
    {
        // Once the pointer rests: the accent restyles the whole app (about a
        // second, measured 2026-12-06), so doing it on every move of a drag
        // would stall the drag.
        if (m_previewSoon)
            m_previewSoon->start();
        m_area->setHsv(m_hue->hue(), m_area->saturation(), m_area->value());
        m_swatch->setColour(m_colour);
        if (writeHex)
            m_hex->setText(m_colour.name());
    }

    ColourArea *m_area;
    HueStrip *m_hue;
    QLineEdit *m_hex;
    Swatch *m_swatch;
    QColor m_colour;
    std::function<void(const QColor &)> m_preview;
    QTimer *m_previewSoon = nullptr;
};

} // namespace

QColor getColor(const QColor &initial, QWidget *parent, const QString &title,
                const std::function<void(const QColor &)> &preview)
{
    ColourDialog dialog(initial, parent, title);
    if (preview)
        dialog.setPreview(preview);
    if (dialog.exec() != QDialog::Accepted)
        return QColor();
    QColor c = dialog.colour();
    return c.toRgb();
}

} // namespace ghost
