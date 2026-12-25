#include "signinguide.h"

#include "ghostdialog.h"
#include "theme.h"

#include <QComboBox>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

namespace {

QLabel *words(const QString &text, double points, const char *colour, int weight = 400)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    theme::style(label, QStringLiteral("font-size: %1pt; font-weight: %2; color: %3; background: transparent;")
                            .arg(points).arg(weight).arg(QLatin1String(colour)));
    return label;
}

// The step drawn in the theme's own colours: no screenshot to grow old.
class StepPicture : public QWidget {
public:
    explicit StepPicture(int step) : m_step(step) { setFixedSize(156, 92); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto &c = theme::c();
        const QColor line = theme::cardSelected();
        p.setPen(Qt::NoPen);
        p.setBrush(c.raised);
        p.drawRoundedRect(rect(), 12, 12);
        QFont f = font();
        f.setPointSizeF(7.5);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        const auto play = [&p](QPointF at, qreal r, const QColor &colour) {
            QPainterPath t;
            t.moveTo(at.x() - r * 0.7, at.y() - r);
            t.lineTo(at.x() + r, at.y());
            t.lineTo(at.x() - r * 0.7, at.y() + r);
            t.closeSubpath();
            p.fillPath(t, colour);
        };
        const auto pill = [&](const QRectF &at, const QColor &fill, const QColor &ink, const QString &text) {
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawRoundedRect(at, at.height() / 2, at.height() / 2);
            p.setPen(ink);
            p.drawText(at, Qt::AlignCenter, text);
        };
        if (m_step == 1) {
            // A browser at YouTube, its Sign in lit.
            p.setBrush(line);
            p.drawRoundedRect(QRectF(12, 12, 132, 68), 7, 7);
            p.setBrush(c.muted);
            for (int i = 0; i < 3; ++i)
                p.drawEllipse(QRectF(19 + i * 8, 18, 4, 4));
            pill(QRectF(47, 15, 90, 11), c.raised, c.muted, QString());
            p.setPen(c.muted);
            f.setPointSizeF(6.5);
            p.setFont(f);
            p.drawText(QRectF(47, 15, 90, 11), Qt::AlignCenter, QStringLiteral("youtube.com"));
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xE5, 0x2B, 0x2B));
            p.drawRoundedRect(QRectF(20, 43, 30, 21), 5, 5);
            play(QPointF(35, 53.5), 5, Qt::white);
            f.setPointSizeF(7.5);
            p.setFont(f);
            pill(QRectF(80, 44, 54, 19), theme::accent(), c.onAccent, QStringLiteral("Sign in"));
        } else if (m_step == 2) {
            // The browser picked, its switch on.
            p.setBrush(line);
            p.drawRoundedRect(QRectF(14, 33, 88, 26), 7, 7);
            p.setPen(theme::text());
            p.drawText(QRectF(24, 33, 60, 26), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("Firefox"));
            p.setPen(QPen(c.muted, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF{QPointF(86, 44), QPointF(90, 48), QPointF(94, 44)});
            p.setPen(Qt::NoPen);
            p.setBrush(theme::accent());
            p.drawRoundedRect(QRectF(111, 37, 32, 18), 9, 9);
            p.setBrush(c.onAccent);
            p.drawEllipse(QRectF(128, 40, 12, 12));
        } else {
            // The song plays.
            p.setBrush(line);
            p.drawRoundedRect(QRectF(14, 22, 48, 48), 7, 7);
            play(QPointF(39, 46), 9, theme::accent());
            p.setPen(Qt::NoPen);
            p.setBrush(theme::text());
            p.drawRoundedRect(QRectF(74, 30, 62, 7), 3.5, 3.5);
            p.setBrush(c.muted);
            p.drawRoundedRect(QRectF(74, 43, 40, 6), 3, 3);
            p.setBrush(line);
            p.drawRoundedRect(QRectF(74, 60, 66, 4), 2, 2);
            p.setBrush(theme::accent());
            p.drawRoundedRect(QRectF(74, 60, 30, 4), 2, 2);
            p.drawEllipse(QRectF(100, 57.5, 9, 9));
        }
    }

private:
    int m_step;
};

} // namespace

SignInGuide::SignInGuide(const QList<QPair<QString, QString>> &browsers, const QString &current,
                         std::function<void(const QString &)> use, QWidget *parent)
    : QDialog(parent), m_use(std::move(use)), m_current(current)
{
    ghost::makeFrameless(this);
    setWindowTitle(QStringLiteral("Signing in to YouTube"));
    setFixedWidth(560);
    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(26, 22, 26, 22);
    box->setSpacing(0);
    box->addWidget(words(QStringLiteral("Signing in to YouTube"), 14, "@textBright", 700));
    box->addSpacing(6);
    box->addWidget(words(QStringLiteral("You probably don't need this: nearly every song and video opens without it. It helps "
                                        "with the few YouTube shows only signed in, such as age-restricted ones, and when "
                                        "YouTube takes you for a bot."), 10, "@textBody"));
    box->addSpacing(16);

    const auto step = [box](int n, const QString &title, const QString &text) {
        auto *side = new QVBoxLayout;
        side->setSpacing(4);
        side->addStretch();
        side->addWidget(words(QStringLiteral("%1. %2").arg(n).arg(title), 11, "@textBright", 600));
        side->addWidget(words(text, 9.5, "@textBody"));
        side->addStretch();
        auto *row = new QHBoxLayout;
        row->setSpacing(18);
        row->addWidget(new StepPicture(n), 0, Qt::AlignVCenter);
        row->addLayout(side, 1);
        box->addLayout(row);
        box->addSpacing(12);
        return side;
    };
    const auto small = [](const QString &text) {
        auto *b = new QPushButton(text);
        b->setCursor(Qt::PointingHandCursor);
        theme::style(b, QStringLiteral("QPushButton { min-height: 28px; max-height: 28px; padding: 0 14px; border-radius: 14px;"
                                       " font-size: 9.5pt; font-weight: 600; color: @textBright; background: @raised; border: none; }"
                                       "QPushButton:hover { background: @cardSelected; }"
                                       "QPushButton:disabled { color: @muted; }"));
        return b;
    };

    auto *first = step(1, QStringLiteral("Sign in to YouTube in your browser"),
                       QStringLiteral("A second Google account is the safe choice: YouTube can restrict one it takes for a bot."));
    auto *open = small(QStringLiteral("Open YouTube"));
    connect(open, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.youtube.com/"))); });
    first->insertSpacing(3, 4);
    first->insertWidget(4, open, 0, Qt::AlignLeft);

    auto *second = step(2, QStringLiteral("Choose that browser here"),
                        browsers.isEmpty() ? QStringLiteral("None that can be read was found on this PC. Firefox works.")
                                           : QStringLiteral("Firefox and its relatives work; Chrome and Edge lock their sign-in away."));
    m_browser = new QComboBox;
    m_browser->setMinimumWidth(170);
    for (const auto &[name, value] : browsers)
        m_browser->addItem(name, value);
    if (const int at = m_browser->findData(current); at >= 0 && !current.isEmpty())
        m_browser->setCurrentIndex(at);
    m_button = small(QString());
    auto *pick = new QHBoxLayout;
    pick->setSpacing(8);
    pick->addWidget(m_browser);
    pick->addWidget(m_button);
    pick->addStretch();
    m_state = words(QString(), 9.5, "@accentText", 600);
    second->insertSpacing(3, 4);
    second->insertLayout(4, pick);
    second->insertWidget(5, m_state);
    m_browser->setVisible(!browsers.isEmpty());
    m_button->setVisible(!browsers.isEmpty());
    connect(m_button, &QAbstractButton::clicked, this, [this] {
        const QString picked = m_browser->currentData().toString();
        m_current = picked == m_current ? QString() : picked;
        if (m_use)
            m_use(m_current);
        showState();
    });
    connect(m_browser, &QComboBox::currentIndexChanged, this, [this] { showState(); });

    step(3, QStringLiteral("Play it again"),
         QStringLiteral("The sign-in is used only when something fails to open without it. Turn it off here or in Settings at any time."));

    auto *safe = words(QStringLiteral("Ghost Engine never asks for your password. When a song fails, yt-dlp, on this PC, reads the "
                                      "sign-in from the browser and sends it to YouTube as the browser does, and to no one else."),
                       9.5, "@textBody");
    theme::style(safe, QStringLiteral("font-size: 9.5pt; color: @textBody; background: @raised; border-radius: 10px; padding: 10px 12px;"));
    box->addWidget(safe);
    box->addSpacing(16);

    auto *file = new QPushButton(QStringLiteral("Use a cookies.txt file instead"));
    file->setObjectName("link");
    file->setCursor(Qt::PointingHandCursor);
    connect(file, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/TheTakanosu/Ghost-Engine/blob/main/docs/cookies.md#the-manual-way-cookiestxt")));
    });
    auto *done = new QPushButton(QStringLiteral("Done"));
    done->setCursor(Qt::PointingHandCursor);
    done->setDefault(true);
    theme::style(done, QStringLiteral("QPushButton { min-height: 36px; max-height: 36px; padding: 0 24px; border-radius: 9px;"
                                      " font-size: 10.5pt; font-weight: 600; color: @onAccent; background: @accent; border: none; }"
                                      "QPushButton:hover { background: @accentHover; }"));
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    auto *foot = new QHBoxLayout;
    foot->addWidget(file);
    foot->addStretch();
    foot->addWidget(done);
    box->addLayout(foot);
    for (QPushButton *b : findChildren<QPushButton *>())
        if (b != done)
            b->setAutoDefault(false);
    showState();
    layout()->activate();
    setFixedHeight(qMax(sizeHint().height(), layout()->heightForWidth(width())));
    ghost::placeOver(this, parent);
}

void SignInGuide::showState()
{
    const bool using_ = !m_current.isEmpty() && m_browser->currentData().toString() == m_current;
    m_button->setText(using_ ? QStringLiteral("Stop using it") : QStringLiteral("Use its sign-in"));
    m_state->setText(m_current.isEmpty() ? QStringLiteral(" ")
                                         : QStringLiteral("\u2713 On: %1").arg(m_browser->itemText(qMax(0, m_browser->findData(m_current)))));
}

void SignInGuide::paintEvent(QPaintEvent *)
{
    ghost::paintFramelessCard(this);
}
