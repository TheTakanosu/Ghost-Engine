#include "lang.h"
#include "fadingmenu.h"
#include "settings.h"
#include "subtitlelook.h"
#include "updates.h"
#include "audiodevices.h"
#include "wheelguard.h"
#include "backup.h"
#include <QProcess>
#include <QSignalBlocker>
#include <QFileDialog>

#include "equalizer.h"
#include "icons.h"
#include "ghostdialog.h"
#include "taste.h"
#include "theme.h"
#include "ytmusic.h"
#include "volumescale.h"
#include "signinguide.h"

#include <algorithm>

#include <QApplication>
#include <QButtonGroup>
#include <QColorDialog>
#include <QAbstractButton>
#include <QComboBox>
#include <QFontDatabase>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <memory>
#include <tuple>

// -- mpv.conf ------------------------------------------------------------------

namespace startvolume {

bool keepsLast()
{
    const QString chosen = QSettings().value("music/startVolume").toString();
    if (!chosen.isEmpty())
        return chosen != QLatin1String("fixed");
    // Never chosen here: 50 is the level Ghost Engine came with. Any other
    // was written by someone who wants it, and stays theirs.
    bool ok = false;
    const double conf = mpvconf::value("volume").toDouble(&ok);
    return ok && qAbs(conf - 50) < 0.01;
}

double forNext(bool audio)
{
    const bool last = keepsLast();
    // mpv.conf's own level, unless it is above where the volume ends now.
    const double most = volumescale::most();
    const double own = mpvconf::value("volume").toDouble() > most ? most : -1;
    if (audio && !last)
        return own;
    const QSettings settings;
    bool ok = false;
    double level = settings.value(audio ? "music/volume" : "youtube/volume").toDouble(&ok);
    if (!ok)
        return last ? 40 : own;   // the very first start
    // Turned all the way down when it was closed: silence at the next start
    // looks broken, so the level it had before that.
    if (level < 1)
        level = settings.value(audio ? "music/volumeBack" : "youtube/volumeBack", 40).toDouble();
    return qBound(1.0, level, most);
}

} // namespace startvolume

namespace mpvconf {

namespace {

const QString kSection = QStringLiteral("# [Ghost Engine app] Set from the app's Settings page.");

QStringList readLines(bool *crlf)
{
    QFile file(path());
    QByteArray raw;
    if (file.open(QIODevice::ReadOnly))
        raw = file.readAll();
    *crlf = raw.isEmpty() || raw.contains("\r\n");
    QString text = QString::fromUtf8(raw);
    if (text.endsWith('\n'))
        text.chop(text.endsWith(QStringLiteral("\r\n")) ? 2 : 1);
    return text.isEmpty() ? QStringList() : text.split(QRegularExpression(QStringLiteral("\r?\n")));
}

bool writeLines(const QStringList &lines, bool crlf)
{
    QSaveFile file(path());
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QString eol = crlf ? QStringLiteral("\r\n") : QStringLiteral("\n");
    file.write((lines.join(eol) + eol).toUtf8());
    return file.commit();
}

// The line that sets `key`, commented-out ones aside; -1 if none.
int find(const QStringList &lines, const QRegularExpression &line)
{
    for (int i = 0; i < lines.size(); ++i)
        if (line.match(lines[i]).hasMatch())
            return i;
    return -1;
}

QRegularExpression keyLine(const QString &key)
{
    return QRegularExpression(QStringLiteral("^\\s*%1\\s*=(.*)$").arg(QRegularExpression::escape(key)));
}

QRegularExpression optionLine(const QString &name)
{
    return QRegularExpression(QStringLiteral("^\\s*script-opts-append\\s*=\\s*%1=(.*)$")
                                  .arg(QRegularExpression::escape(name)));
}

// New lines go under the app's own heading at the end, made once.
void addLine(QStringList &lines, const QString &line)
{
    int at = lines.indexOf(kSection);
    if (at < 0) {
        if (!lines.isEmpty() && !lines.last().trimmed().isEmpty())
            lines << QString();
        lines << kSection;
        at = int(lines.size()) - 1;
    }
    int end = at + 1;
    while (end < lines.size() && !lines[end].trimmed().isEmpty() && !lines[end].startsWith('#'))
        ++end;
    lines.insert(end, line);
}

// The last of the app's lines gone: its heading goes too, with the blank
// line before it, so the file is as it was.
void dropEmptySection(QStringList &lines)
{
    const int heading = lines.indexOf(kSection);
    if (heading >= 0 && (heading + 1 >= lines.size() || lines[heading + 1].trimmed().isEmpty() ||
                         lines[heading + 1].startsWith('#'))) {
        lines.removeAt(heading);
        if (heading > 0 && lines[heading - 1].trimmed().isEmpty())
            lines.removeAt(heading - 1);
    }
}

} // namespace

QString path()
{
    // Where the app finds mpv.exe: beside itself, or the default install.
    for (const QString &dir : {QCoreApplication::applicationDirPath(), QStringLiteral("C:/mpv")})
        if (QFileInfo::exists(QDir(dir).filePath("mpv.exe")))
            return QDir(dir).filePath("mpv.conf");
    return QStringLiteral("C:/mpv/mpv.conf");
}

QString value(const QString &key)
{
    bool crlf;
    const QStringList lines = readLines(&crlf);
    const int at = find(lines, keyLine(key));
    if (at < 0)
        return {};
    const QString text = keyLine(key).match(lines[at]).captured(1).trimmed();
    return text.size() > 1 && text.startsWith('"') && text.endsWith('"') ? text.mid(1, text.size() - 2) : text;
}

// To mpv a # starts a comment, also after a "=": a colour went missing unless
// quoted, and mpv opened with its own (found 2026-12-28; the box behind the
// subtitles, 25% dark in Settings, was 69%).
static QString written(const QString &value)
{
    return value.contains('#') && !value.contains('"') ? '"' + value + '"' : value;
}

void mend()
{
    bool crlf;
    QStringList lines = readLines(&crlf);
    static const QRegularExpression colour(QStringLiteral("^(\\s*[a-z-]*color\\s*=\\s*)(#[0-9A-Fa-f]{6,8})\\s*$"));
    bool changed = false;
    for (QString &line : lines)
        if (const auto m = colour.match(line); m.hasMatch()) {
            line = m.captured(1) + written(m.captured(2));
            changed = true;
        }
    if (changed)
        writeLines(lines, crlf);
}

bool setValue(const QString &key, const QString &value)
{
    bool crlf;
    QStringList lines = readLines(&crlf);
    const QString line = key + '=' + written(value);
    const int at = find(lines, keyLine(key));
    if (at >= 0)
        lines[at] = line;
    else
        addLine(lines, line);
    return writeLines(lines, crlf);
}

bool removeValue(const QString &key)
{
    bool crlf;
    QStringList lines = readLines(&crlf);
    const int at = find(lines, keyLine(key));
    if (at < 0)
        return true;
    lines.removeAt(at);
    dropEmptySection(lines);
    return writeLines(lines, crlf);
}

QString option(const QString &name)
{
    bool crlf;
    const QStringList lines = readLines(&crlf);
    const int at = find(lines, optionLine(name));
    return at < 0 ? QString() : optionLine(name).match(lines[at]).captured(1).trimmed();
}

bool setOption(const QString &name, const QString &value)
{
    bool crlf;
    QStringList lines = readLines(&crlf);
    const int at = find(lines, optionLine(name));
    const QString line = QStringLiteral("script-opts-append=") + name + '=' + value;
    if (value.isEmpty()) {
        if (at < 0)
            return true;
        lines.removeAt(at);
        dropEmptySection(lines);
    } else if (at >= 0) {
        lines[at] = line;
    } else {
        addLine(lines, line);
    }
    return writeLines(lines, crlf);
}

} // namespace mpvconf


// -- switch --------------------------------------------------------------------

ToggleSwitch::ToggleSwitch(QWidget *parent) : QAbstractButton(parent)
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(sizeHint());
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF track = QRectF(rect()).adjusted(1, 1, -1, -1);
    p.setPen(Qt::NoPen);
    p.setBrush(isChecked() ? theme::accent() : theme::c().track);
    p.drawRoundedRect(track, track.height() / 2, track.height() / 2);
    const qreal knob = track.height() - 6;
    const qreal x = isChecked() ? track.right() - 3 - knob : track.left() + 3;
    p.setBrush(isChecked() ? theme::c().onAccent : theme::c().textBody);
    p.drawEllipse(QRectF(x, track.top() + 3, knob, knob));
}

// -- page ----------------------------------------------------------------------

namespace {

// The height a video may have; 0 is no cap.
const int kHeights[] = {0, 2160, 1440, 1080, 720, 480};

QString formatFor(int height)
{
    return height > 0 ? QStringLiteral("bestvideo[height<=%1]+bestaudio/best").arg(height)
                      : QStringLiteral("bestvideo+bestaudio/best");
}

QWidget *card(const QString &title, QVBoxLayout *&rows)
{
    auto *box = new QWidget;
    box->setObjectName("statCard");
    box->setAttribute(Qt::WA_StyledBackground);
    rows = new QVBoxLayout(box);
    rows->setContentsMargins(22, 18, 22, 18);
    rows->setSpacing(16);
    auto *heading = new QLabel(title);
    heading->setObjectName("sectionTitle");
    rows->addWidget(heading);
    return box;
}

// The browsers yt-dlp can read YouTube cookies from, as found on this
// computer: a name to show and what --cookies-from-browser is given. The
// Firefox builds are named by their newest profile, since yt-dlp only knows
// Firefox's own folder; the Chromium ones are named outright, and since
// Chrome 127 their cookies are often encrypted past what yt-dlp can read.
struct Browser {
    QString name;
    QString value;
    QDateTime used;   // its cookies last written (Firefox builds only)
};

QList<Browser> findBrowsers()
{
    QList<Browser> found;
    const QString roaming = QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA"));
    const QString local = QDir::fromNativeSeparators(qEnvironmentVariable("LOCALAPPDATA"));
    const std::pair<const char *, const char *> firefoxes[] = {
        {"Firefox", "Mozilla/Firefox/Profiles"}, {"Zen", "zen/Profiles"}, {"LibreWolf", "librewolf/Profiles"},
        {"Waterfox", "Waterfox/Profiles"}, {"Floorp", "Floorp/Profiles"},
    };
    for (const auto &[name, folder] : firefoxes) {
        QFileInfo newest;
        for (const QFileInfo &profile : QDir(roaming + '/' + folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QFileInfo jar(profile.absoluteFilePath() + QStringLiteral("/cookies.sqlite"));
            if (jar.exists() && (!newest.exists() || jar.lastModified() > newest.lastModified()))
                newest = jar;
        }
        if (newest.exists())
            found.append({QString::fromLatin1(name),
                          QStringLiteral("firefox:") + QDir::toNativeSeparators(newest.absolutePath()),
                          newest.lastModified()});
    }
    // The one in use first: it is the one picked when the list opens.
    std::sort(found.begin(), found.end(), [](const Browser &a, const Browser &b) { return a.used > b.used; });
    // Chrome and Edge lock their cookies to themselves (app-bound encryption,
    // measured 2026-12-06: "Failed to decrypt with DPAPI"), so they say what
    // works instead; Brave and Vivaldi may or may not.
    const std::tuple<const char *, const char *, const char *, const char *> chromiums[] = {
        {"Chrome", "Google/Chrome/User Data", "chrome", " (locked, use Takeout)"},
        {"Edge", "Microsoft/Edge/User Data", "edge", " (locked, use Takeout)"},
        {"Brave", "BraveSoftware/Brave-Browser/User Data", "brave", " (may not work)"},
        {"Vivaldi", "Vivaldi/User Data", "vivaldi", " (may not work)"},
    };
    for (const auto &[name, folder, value, note] : chromiums)
        if (QDir(local + '/' + folder).exists())
            found.append({QString::fromLatin1(name) + T(note), QString::fromLatin1(value), {}});
    // Opera keeps its profile in Roaming, and Opera GX in a folder of its
    // own, which yt-dlp is given as the path (Batin, 2026-12-05). Opera GX
    // reads (974 channels, 2026-12-06), so no warning beside it.
    const std::pair<const char *, const char *> operas[] = {
        {"Opera", "Opera Software/Opera Stable"}, {"Opera GX", "Opera Software/Opera GX Stable"},
    };
    for (const auto &[name, folder] : operas)
        if (QDir(roaming + '/' + folder).exists())
            found.append({QString::fromLatin1(name),
                          QStringLiteral("opera:") + QDir::toNativeSeparators(roaming + '/' + folder), {}});
    return found;
}

// A setting: its name and a line on what it does, the control on the right.
void addRow(QVBoxLayout *rows, const QString &name, const QString &about, QWidget *control)
{
    auto *label = new QLabel(name);
    label->setObjectName("settingName");
    // Names wrap as the lines under them do: unwrapped, a long one beside a
    // wide box pushed the row past the page at 160% (the switches were cut).
    label->setWordWrap(true);
    auto *text = new QLabel(about);
    text->setObjectName("statLabel");
    text->setWordWrap(true);
    auto *words = new QVBoxLayout;
    words->setSpacing(2);
    words->addWidget(label);
    words->addWidget(text);
    auto *row = new QHBoxLayout;
    row->setSpacing(24);
    row->addLayout(words, 1);
    row->addWidget(control, 0, Qt::AlignVCenter);
    rows->addLayout(row);
}

} // namespace

namespace settingsearch {
namespace {

// Every word a part of the page says: labels, buttons, a list's choices.
void words(QLayoutItem *item, QString &out);
void words(QWidget *w, QString &out)
{
    if (auto *l = qobject_cast<QLabel *>(w))
        out += QLatin1Char(' ') + l->text();
    else if (auto *b = qobject_cast<QAbstractButton *>(w))
        out += QLatin1Char(' ') + b->text();
    else if (auto *c = qobject_cast<QComboBox *>(w))
        for (int i = 0; i < c->count(); ++i)
            out += QLatin1Char(' ') + c->itemText(i);
    if (w->layout())
        for (int i = 0; i < w->layout()->count(); ++i)
            words(w->layout()->itemAt(i), out);
}
void words(QLayoutItem *item, QString &out)
{
    if (QWidget *w = item->widget())
        words(w, out);
    else if (QLayout *l = item->layout())
        for (int i = 0; i < l->count(); ++i)
            words(l->itemAt(i), out);
}

bool startsRow(QLayoutItem *item)
{
    if (QLayout *l = item->layout())
        for (int i = 0; i < l->count(); ++i) {
            QLayoutItem *in = l->itemAt(i);
            if (in->widget() && in->widget()->objectName() == QLatin1String("settingName"))
                return true;
            if (in->layout() && startsRow(in))
                return true;
        }
    return false;
}

// Hidden by the search only: what the page hid itself stays hidden.
void show(QWidget *w, bool on)
{
    if (!on && !w->isHidden()) {
        w->setProperty("searchHidden", true);
        w->hide();
    } else if (on && w->property("searchHidden").toBool()) {
        w->setProperty("searchHidden", false);
        w->show();
    }
}
void show(QLayoutItem *item, bool on)
{
    if (QWidget *w = item->widget())
        show(w, on);
    else if (QLayout *l = item->layout())
        for (int i = 0; i < l->count(); ++i)
            show(l->itemAt(i), on);
}

bool holds(const QString &text, const QStringList &needles)
{
    for (const QString &n : needles)
        if (!text.contains(n, Qt::CaseInsensitive))
            return false;
    return true;
}

} // namespace

void filter(QWidget *content, const QString &text)
{
    const QStringList needles = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (QWidget *card : content->findChildren<QWidget *>(QStringLiteral("statCard"), Qt::FindDirectChildrenOnly)) {
        QLayout *rows = card->layout();
        if (!rows || rows->count() == 0)
            continue;
        QString title;
        words(rows->itemAt(0), title);
        const bool wholeCard = !needles.isEmpty() && holds(title, needles);
        // Rows: one that starts with a setting's name, and what follows it
        // until the next (an equalizer's sliders, a link under a row).
        QList<QList<QLayoutItem *>> groups;
        for (int i = 1; i < rows->count(); ++i) {
            QLayoutItem *item = rows->itemAt(i);
            if (groups.isEmpty() || startsRow(item))
                groups.append(QList<QLayoutItem *>());
            groups.last().append(item);
        }
        bool any = needles.isEmpty() || wholeCard;
        for (const auto &group : groups) {
            QString said = title;
            for (QLayoutItem *item : group)
                words(item, said);
            const bool on = needles.isEmpty() || wholeCard || holds(said, needles);
            any = any || on;
            for (QLayoutItem *item : group)
                show(item, on);
        }
        show(card, any);
    }
}

bool anyShown(QWidget *content)
{
    for (QWidget *card : content->findChildren<QWidget *>(QStringLiteral("statCard"), Qt::FindDirectChildrenOnly))
        if (!card->isHidden())
            return true;
    return false;
}

} // namespace settingsearch

namespace performance {

const Level &level(int index)
{
    // High is what mpv.conf always had: three minutes or so of 1080p either
    // side of where it plays, so seeking there is instant. Balanced keeps
    // two-thirds of it, Low a short stretch (a seek back further loads again).
    static const Level levels[kLevels] = {
        {"Low", "20M", "10M", 20, 10},
        {"Balanced", "50M", "50M", 60, 20},
        {"High", "75M", "75M", 60, 30},
        {"Highest", "150M", "150M", 100, 30},   // Batin, 2026-12-20: for a PC with memory to spare
    };
    return levels[qBound(0, index, kLevels - 1)];
}

} // namespace performance

// The zoom as Discord shows it: the steps marked above a bar, 100 in the
// accent colour, the handle dragged or the bar clicked to a step.
class ZoomBar : public QWidget {
public:
    std::function<void(qreal)> onPicked;

    explicit ZoomBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(46);
        setCursor(Qt::PointingHandCursor);
    }
    void setZoom(qreal zoom)
    {
        m_step = qBound(0, qRound((zoom - kFirst) * 10), kSteps - 1);
        update();
    }

protected:
    static constexpr qreal kFirst = 0.7;
    static constexpr int kSteps = 10;   // 70 % to 160 %

    qreal xOf(int step) const { return 12 + (width() - 24) * step / qreal(kSteps - 1); }
    int stepAt(qreal x) const { return qBound(0, qRound((x - 12) / (width() - 24) * (kSteps - 1)), kSteps - 1); }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QFont small = font();
        small.setPointSizeF(font().pointSizeF() * 0.8);
        p.setFont(small);
        const qreal line = height() - 12;
        for (int i = 0; i < kSteps; ++i) {
            const int percent = qRound((kFirst + i / 10.0) * 100);
            QRectF text(xOf(i) - 20, 0, 40, line - 12);
            const qreal room = QFontMetricsF(small).horizontalAdvance(QString::number(percent)) / 2 + 1;
            text.moveCenter(QPointF(qBound(room, xOf(i), width() - room), text.center().y()));   // whole at the ends too
            p.setPen(percent == 100 ? theme::accent() : (i == m_step ? theme::c().text : theme::c().muted));
            p.drawText(text, Qt::AlignHCenter | Qt::AlignTop, QString::number(percent));
            p.fillRect(QRectF(xOf(i) - 0.5, line - 9, 1, 5), theme::c().tick);
        }
        const QRectF groove(12, line - 2, width() - 24, 4);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::c().track);
        p.drawRoundedRect(groove, 2, 2);
        p.setBrush(theme::accent());
        p.drawRoundedRect(QRectF(12, line - 2, xOf(m_step) - 12, 4), 2, 2);
        p.setBrush(theme::c().handle);
        p.drawEllipse(QPointF(xOf(m_step), line), 8, 8);
    }
    void mousePressEvent(QMouseEvent *e) override { move(e->position().x()); }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            move(e->position().x());
    }
    // Applied when let go: every step of the whole app laid out again is too
    // much to do while the handle is dragged.
    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (onPicked)
            onPicked(kFirst + m_step / 10.0);
    }

private:
    void move(qreal x)
    {
        m_step = stepAt(x);
        update();
    }
    int m_step = 3;
};

// A bar of a few stops, each a value, as the zoom bar is: the seek step
// (5 to 60 seconds). The usual stop's number is in the accent.
class StepBar : public QWidget {
public:
    std::function<void(int)> onPicked;

    StepBar(QVector<int> values, int usual, QString suffix, QWidget *parent = nullptr)
        : QWidget(parent), m_values(std::move(values)), m_usual(usual), m_suffix(std::move(suffix))
    {
        setMinimumHeight(46);
        setCursor(Qt::PointingHandCursor);
    }
    void setValue(int value)
    {
        m_step = qMax(0, int(m_values.indexOf(value)));
        update();
    }

protected:
    qreal xOf(int step) const { return 12 + (width() - 24) * step / qreal(m_values.size() - 1); }
    int stepAt(qreal x) const { return qBound(0, qRound((x - 12) / (width() - 24) * (m_values.size() - 1)), int(m_values.size()) - 1); }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QFont small = font();
        small.setPointSizeF(font().pointSizeF() * 0.8);
        p.setFont(small);
        const qreal line = height() - 12;
        for (int i = 0; i < m_values.size(); ++i) {
            QRectF text(xOf(i) - 24, 0, 48, line - 12);
            const qreal room = QFontMetricsF(small).horizontalAdvance(QString::number(m_values[i]) + m_suffix) / 2 + 1;
            text.moveCenter(QPointF(qBound(room, xOf(i), width() - room), text.center().y()));   // "60 s" was cut at a large zoom
            p.setPen(m_values[i] == m_usual ? theme::accent() : (i == m_step ? theme::c().text : theme::c().muted));
            p.drawText(text, Qt::AlignHCenter | Qt::AlignTop, QString::number(m_values[i]) + m_suffix);
            p.fillRect(QRectF(xOf(i) - 0.5, line - 9, 1, 5), theme::c().tick);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(theme::c().track);
        p.drawRoundedRect(QRectF(12, line - 2, width() - 24, 4), 2, 2);
        p.setBrush(theme::accent());
        p.drawRoundedRect(QRectF(12, line - 2, xOf(m_step) - 12, 4), 2, 2);
        p.setBrush(theme::c().handle);
        p.drawEllipse(QPointF(xOf(m_step), line), 8, 8);
    }
    void mousePressEvent(QMouseEvent *e) override { move(e->position().x()); }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            move(e->position().x());
    }
    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (onPicked)
            onPicked(m_values.value(m_step));
    }

private:
    void move(qreal x)
    {
        m_step = stepAt(x);
        update();
    }
    QVector<int> m_values;
    int m_usual;
    QString m_suffix;
    int m_step = 1;
};

namespace {

// The languages YouTube captions come in that most people pick; the rest
// are under "More languages". Codes as yt-dlp names the tracks.
struct Language { const char *code; const char *name; };
const Language kCommon[] = {
    {"en", "English"}, {"tr", "Turkish"}, {"de", "German"}, {"es", "Spanish"}, {"fr", "French"},
    {"ru", "Russian"}, {"ar", "Arabic"}, {"pt", "Portuguese"}, {"ja", "Japanese"}, {"ko", "Korean"},
};
const Language kMore[] = {
    {"az", "Azerbaijani"}, {"bg", "Bulgarian"}, {"zh-Hans", "Chinese (Simplified)"}, {"zh-Hant", "Chinese (Traditional)"},
    {"hr", "Croatian"}, {"cs", "Czech"}, {"da", "Danish"}, {"nl", "Dutch"}, {"fi", "Finnish"}, {"ka", "Georgian"},
    {"el", "Greek"}, {"he", "Hebrew"}, {"hi", "Hindi"}, {"hu", "Hungarian"}, {"id", "Indonesian"}, {"it", "Italian"},
    {"kk", "Kazakh"}, {"ku", "Kurdish"}, {"ms", "Malay"}, {"no", "Norwegian"}, {"fa", "Persian"}, {"pl", "Polish"},
    {"ro", "Romanian"}, {"sr", "Serbian"}, {"sv", "Swedish"}, {"th", "Thai"}, {"uk", "Ukrainian"}, {"vi", "Vietnamese"},
};

QString languageName(const QString &code)
{
    for (const Language &l : kCommon)
        if (code == QLatin1String(l.code))
            return T(l.name);
    for (const Language &l : kMore)
        if (code == QLatin1String(l.code))
            return T(l.name);
    return code;
}

} // namespace

// Subtitles: on or off in videos, and the languages in order. The first
// a video has is shown (Batın: "Default", then "Preferred", then the rest),
// dragged up and down to change the order; English to begin with.
void SettingsPage::setSubtitlesOn(bool on)
{
    if (!m_subtitlesOn)
        return;
    const QSignalBlocker quiet(m_subtitlesOn);
    m_subtitlesOn->setChecked(on);
    m_subtitlesOn->update();
}

QWidget *SettingsPage::buildSubtitles()
{
    QVBoxLayout *subs;
    auto *subsCard = card(T("Subtitles"), subs);
    auto *on = new ToggleSwitch;
    addRow(subs, T("Turn subtitles on in videos"),
           T("As you left them at the last video: the subtitle button and C turn this on and off too."), on);
    on->setChecked(QSettings().value("subs/on", false).toBool());
    m_subtitlesOn = on;

    // YouTube mostly refuses its own (429): made by Firefox's translator.
    auto *here = new ToggleSwitch;
    addRow(subs, T("Translate on this PC"),
           T("When YouTube won't translate a video's subtitles, they are translated here. A language is downloaded once, "
           "about 20 MB, from Mozilla."), here);
    here->setChecked(mpvconf::option("ghost-local-translate") != QLatin1String("no"));
    connect(here, &QAbstractButton::toggled, this, [this](bool on) {
        mpvconf::setOption("ghost-local-translate", on ? QString() : QStringLiteral("no"));
        if (onLocalTranslate)
            onLocalTranslate(on);
    });

    auto *name = new QLabel(T("Languages, in order"));
    name->setObjectName("settingName");
    auto *about = new QLabel(T("The first one a video has is shown. Drag a language up or down to change the order; "
                             "right-click one to remove it."));
    about->setObjectName("statLabel");
    about->setWordWrap(true);
    auto *list = new QListWidget;
    list->setObjectName("subLanguages");
    list->setDragDropMode(QAbstractItemView::InternalMove);
    list->setDefaultDropAction(Qt::MoveAction);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setCursor(Qt::OpenHandCursor);
    theme::style(list, QStringLiteral("QListWidget { background: transparent; border: none; outline: none; }"
                                      "QListWidget::item { background: @raised; border-radius: 8px; padding: 6px 12px; margin: 2px 0; }"
                                      "QListWidget::item:hover { background: @raisedHover; }"
                                      "QListWidget::item:selected { background: @pressed; color: @text; }"));
    QStringList saved = QSettings().value("subs/langs", QStringList{"en"}).toStringList();
    if (saved.isEmpty())
        saved = {"en"};
    for (const QString &code : saved) {
        auto *item = new QListWidgetItem(languageName(code));
        item->setData(Qt::UserRole, code);
        list->addItem(item);
    }

    auto *add = new QPushButton(T("Add a language"));
    add->setObjectName("link");
    add->setCursor(Qt::PointingHandCursor);

    const auto codes = [list] {
        QStringList out;
        for (int i = 0; i < list->count(); ++i)
            out << list->item(i)->data(Qt::UserRole).toString();
        return out;
    };
    // Each row says its place: the first is the default, the second the
    // one preferred after it; the list is as tall as its rows.
    const auto relabel = [list] {
        for (int i = 0; i < list->count(); ++i) {
            QListWidgetItem *item = list->item(i);
            const QString lang = languageName(item->data(Qt::UserRole).toString());
            const QString place = i == 0 ? T("  \u2022  Default") : i == 1 ? T("  \u2022  Preferred") : QString();
            item->setText(QStringLiteral("%1.  %2%3").arg(i + 1).arg(lang, place));
        }
        list->setFixedHeight(qMax(1, list->count()) * (list->sizeHintForRow(0) > 0 ? list->sizeHintForRow(0) : 36) + 6);
    };
    const auto save = [this, on, codes, relabel] {
        relabel();
        const QStringList langs = codes();
        QSettings().setValue("subs/on", on->isChecked());
        QSettings().setValue("subs/langs", langs);
        QSettings().remove("subs/first");   // the order here is the one meant
        // mpv shows the first of these a video has; yt-dlp fetches them.
        mpvconf::setOption("ghost-sub-langs", langs.join(','));
        mpvconf::setValue("slang", on->isChecked() ? langs.join(',') : QString());
        if (onSubtitlesChanged)
            onSubtitlesChanged(on->isChecked(), langs);
    };
    relabel();
    connect(on, &QAbstractButton::toggled, this, [this, save] { if (!m_loading) save(); });
    connect(list->model(), &QAbstractItemModel::rowsMoved, this, [save] { QTimer::singleShot(0, save); });
    connect(list, &QListWidget::customContextMenuRequested, this, [list, save](const QPoint &at) {
        QListWidgetItem *item = list->itemAt(at);
        if (!item)
            return;
        FadingMenu menu(list);
        QAction *remove = menu.addAction(T("Remove %1").arg(languageName(item->data(Qt::UserRole).toString())));
        remove->setEnabled(list->count() > 1);   // one language is always there
        if (menu.exec(list->viewport()->mapToGlobal(at)) == remove) {
            delete item;
            save();
        }
    });
    const std::function<void()> saveFn = save;
    connect(add, &QPushButton::clicked, this, [add, list, codes, saveFn] {
        const QStringList have = codes();
        FadingMenu menu(add);
        QMenu *more = nullptr;
        for (int i = 0; i < int(std::size(kCommon) + std::size(kMore)); ++i) {
            const bool common = i < int(std::size(kCommon));
            const Language &l = common ? kCommon[i] : kMore[i - std::size(kCommon)];
            if (!common && !more)
                more = menu.addFading(T("More languages"));
            const QString code = QString::fromLatin1(l.code);
            QAction *a = (common ? &menu : more)->addAction(T(l.name));
            a->setEnabled(!have.contains(code));
            QObject::connect(a, &QAction::triggered, list, [list, code, saveFn] {
                auto *item = new QListWidgetItem(languageName(code));
                item->setData(Qt::UserRole, code);
                list->addItem(item);
                saveFn();
            });
        }
        menu.exec(add->mapToGlobal(QPoint(0, add->height())));
    });

    auto *words = new QVBoxLayout;
    words->setSpacing(2);
    words->addWidget(name);
    words->addWidget(about);
    words->addSpacing(6);
    words->addWidget(list);
    auto *addRowBox = new QHBoxLayout;
    addRowBox->addWidget(add);
    addRowBox->addStretch();
    words->addLayout(addRowBox);
    subs->addLayout(words);

    // The look (Batin, 2026-12-24): seen in the small picture as it is
    // picked, and in the video that is open.
    auto *preview = new sublook::Preview;
    const auto look = std::make_shared<sublook::Look>(sublook::load());
    preview->show(*look);
    auto *font = new QComboBox;
    font->addItem(T("Default"), QString());
    const QStringList installed = QFontDatabase::families();
    for (const char *family : {"Arial", "Roboto", "Segoe UI", "Verdana", "Tahoma", "Trebuchet MS", "Calibri", "Georgia",
                               "Times New Roman", "Comic Sans MS", "Consolas", "Courier New", "Impact"})
        if (installed.contains(QLatin1String(family)))
            font->addItem(QString::fromLatin1(family), QString::fromLatin1(family));
    auto *size = new QComboBox;
    for (int percent : {50, 75, 100, 125, 150, 200, 300})
        size->addItem(QStringLiteral("%1%").arg(percent), percent);
    auto *color = new QComboBox;
    for (const auto &[label, value] : std::initializer_list<std::pair<const char *, QColor>>{
             {"White", QColor(255, 255, 255)}, {"Yellow", QColor(255, 255, 0)}, {"Green", QColor(0, 255, 0)},
             {"Cyan", QColor(0, 255, 255)}, {"Blue", QColor(0, 0, 255)}, {"Magenta", QColor(255, 0, 255)},
             {"Red", QColor(255, 0, 0)}, {"Black", QColor(0, 0, 0)}})
        color->addItem(T(label), value.name());
    color->addItem(T("Custom..."), QStringLiteral("custom"));
    auto *opacity = new QComboBox;
    for (int percent : {25, 50, 75, 100})
        opacity->addItem(QStringLiteral("%1%").arg(percent), percent);
    auto *back = new QComboBox;
    back->addItem(T("None"), 0);
    for (int percent : {25, 50, 75, 100})
        back->addItem(QStringLiteral("%1%").arg(percent), percent);
    auto *place = new QComboBox;
    for (const auto &[label, at] : std::initializer_list<std::pair<const char *, int>>{
             {"Bottom", 100}, {"A little higher", 90}, {"Middle", 55}, {"Top", 0}, {"Custom", -1}})
        place->addItem(T(label), at);
    auto *outline = new QComboBox;
    outline->addItem(T("None"), 0);
    outline->addItem(T("Thin"), 1);
    outline->addItem(T("Normal"), 2);
    // The box says what is set, a value written into mpv.conf by hand too.
    const auto pick = [](QComboBox *box, const QVariant &value, const QString &label) {
        int at = box->findData(value);
        if (at < 0) {
            box->insertItem(0, label, value);
            at = 0;
        }
        box->setCurrentIndex(at);
    };
    const auto showLook = [=] {
        const QSignalBlocker b1(font), b2(size), b3(color), b4(opacity), b5(back), b6(place), b7(outline);
        pick(font, look->font, look->font);
        pick(size, qRound(look->size * 100), QStringLiteral("%1%").arg(qRound(look->size * 100)));
        pick(color, look->color.name(), look->color.name());
        pick(opacity, look->opacity, QStringLiteral("%1%").arg(look->opacity));
        pick(back, look->box, QStringLiteral("%1%").arg(look->box));
        const int known = look->side ? -1 : place->findData(look->position);
        place->setCurrentIndex(known >= 0 ? known : place->findData(-1));
        pick(outline, look->outline, QString());
        preview->show(*look);
    };
    showLook();
    const auto apply = [this, look, showLook] {
        sublook::save(*look);
        showLook();
        if (onSubtitleLook)
            onSubtitleLook(sublook::options(*look));
    };
    for (QComboBox *box : {font, size, color, opacity, outline, back, place})
        box->setMinimumWidth(190);
    connect(font, &QComboBox::activated, this, [=] { look->font = font->currentData().toString(); apply(); });
    connect(size, &QComboBox::activated, this, [=] { look->size = size->currentData().toInt() / 100.0; apply(); });
    connect(opacity, &QComboBox::activated, this, [=] { look->opacity = opacity->currentData().toInt(); apply(); });
    connect(back, &QComboBox::activated, this, [=] { look->box = back->currentData().toInt(); apply(); });
    connect(place, &QComboBox::activated, this, [=] {
        // Custom: from where they are, or a little up from an edge; then
        // dragged in the picture.
        const int at = place->currentData().toInt();
        if (at >= 0)
            look->side = 0;
        look->position = at >= 0 ? at : 80;
        apply();
    });
    connect(outline, &QComboBox::activated, this, [=] { look->outline = outline->currentData().toInt(); apply(); });
    preview->onMoved = [=](int side, int position) {
        look->side = side;
        look->position = position;
        apply();
    };
    connect(color, &QComboBox::activated, this, [=] {
        QColor chosen(color->currentData().toString());
        if (color->currentData().toString() == QLatin1String("custom"))
            chosen = ghost::getColor(look->color, this, T("Subtitle colour"));
        if (chosen.isValid())
            look->color = chosen;
        apply();
    });
    auto *ready = new QWidget;
    auto *readyBox = new QHBoxLayout(ready);
    readyBox->setContentsMargins(0, 0, 0, 0);
    auto *asYouTube = new QPushButton(T("YouTube's look"));
    auto *reset = new QPushButton(T("Reset"));
    for (QPushButton *b : {asYouTube, reset}) {
        b->setObjectName("link");
        b->setCursor(Qt::PointingHandCursor);
        readyBox->addWidget(b);
    }
    connect(asYouTube, &QPushButton::clicked, this, [=] {
        *look = sublook::youTube();
        if (font->findData(look->font) < 0)   // not on this PC
            look->font = QStringLiteral("Arial");
        apply();
    });
    connect(reset, &QPushButton::clicked, this, [=] { *look = sublook::Look(); apply(); });
    subs->addSpacing(8);
    addRow(subs, T("Subtitle look"), T("Applied at once, to the video that is open too."), ready);
    subs->addWidget(preview);
    addRow(subs, T("Subtitle font"), T("The letters subtitles are written in."), font);
    addRow(subs, T("Subtitle size"), T("They also grow and shrink with the video."), size);
    addRow(subs, T("Subtitle colour"), T("Custom takes any RGB or hex."), color);
    addRow(subs, T("Subtitle opacity"), T("How solid the words are."), opacity);
    addRow(subs, T("Subtitle background"), T("A black box behind the words, and how dark it is."), back);
    addRow(subs, T("Subtitle outline"), T("The dark edge around the letters."), outline);
    addRow(subs, T("Subtitle position"), T("Or drag the words in the picture to where you want them."), place);
    return subsCard;
}

SettingsPage::SettingsPage(QWidget *parent) : QWidget(parent)
{
    auto *title = new QLabel(T("Settings"));
    title->setObjectName("pageTitle");

    // Playback: what mpv asks YouTube for. These live in mpv.conf, so an mpv
    // opened from Explorer or Discord follows them too.
    QVBoxLayout *playback;
    auto *playbackCard = card(T("Playback"), playback);
    m_video = new QComboBox;
    for (int h : kHeights)
        m_video->addItem(h > 0 ? T("Up to %1p").arg(h) : T("Best available"), h);
    m_video->setMinimumWidth(190);
    addRow(playback, T("Video quality"),
           T("The highest resolution a video plays at. Lower uses less data and stalls less on a slow connection."), m_video);
    m_autoQuality = new ToggleSwitch;
    addRow(playback, T("Lower quality on a slow connection"),
           T("When a video keeps stopping to load, step down to 720p, then 480p. After ten minutes without a stop, the next video goes back up a step."), m_autoQuality);
    // For those who don't want it at all (Batin, 2026-12-05).
    auto *recommended = m_recommended = new ToggleSwitch;
    recommended->setChecked(QSettings().value("recommended/shown", true).toBool());
    connect(recommended, &QAbstractButton::toggled, this, [this](bool on) {
        QSettings().setValue("recommended/shown", on);
        if (onRecommendedChanged)
            onRecommendedChanged();
    });
    addRow(playback, T("Recommended under playlists"),
           T("Songs like the ones at the end of a playlist, in a sheet under it. Off: no sheet, and nothing is asked for."), recommended);
    // SponsorBlock (1.8.0): asked once at the first video; here to change.
    m_sbOn = new ToggleSwitch;
    m_sbMore = new ToggleSwitch;
    m_sbMusic = new ToggleSwitch;
    const auto sponsorKey = [this](ToggleSwitch *s, const char *key) {
        connect(s, &QAbstractButton::toggled, this, [this, key](bool on) {
            QSettings settings;
            settings.setValue(key, on);
            settings.setValue("sponsorblock/asked", true);
            if (onSponsorChanged)
                onSponsorChanged();
        });
    };
    sponsorKey(m_sbOn, "sponsorblock/on");
    sponsorKey(m_sbMore, "sponsorblock/more");
    sponsorKey(m_sbMusic, "sponsorblock/music");
    addRow(playback, T("Skip sponsors in videos"),
           T("SponsorBlock's community marks the sponsored parts of videos, and they are skipped (Undo plays them). "
           "Only the first 4 characters of a code made from the video's ID are sent, never the ID."), m_sbOn);
    addRow(playback, T("Also skip intros, outros and reminders"),
           T("SponsorBlock's other marks in videos: intros, end screens, previews, self-promotion and asks to subscribe."), m_sbMore);
    addRow(playback, T("Skip the non-music parts of songs"),
           T("Talking, skits and silence at the start or end of a song's video, as SponsorBlock marks them."), m_sbMusic);
    m_audio = new QComboBox;
    m_audio->addItem(T("Best"), QString());
    m_audio->addItem(T("Standard"), QStringLiteral("standard"));
    m_audio->addItem(T("Data saver"), QStringLiteral("saver"));
    m_audio->setMinimumWidth(190);
    addRow(playback, T("Song quality"),
           T("The sound of song lists. Standard is about 128 kbps, Data saver about 64 kbps; Best is YouTube's highest."), m_audio);
    m_volume = new QSlider(Qt::Horizontal);
    m_volume->setRange(0, volumescale::most());
    m_volume->setFixedWidth(150);
    m_volumeValue = new QLabel;
    m_volumeValue->setObjectName("statLabel");
    m_volumeValue->setFixedWidth(34);
    m_volumeStart = new QComboBox;
    m_volumeStart->addItem(T("Where you left it"), true);
    m_volumeStart->addItem(T("Always the same"), false);
    m_volumeStart->setMinimumWidth(190);
    auto *volumeBox = new QWidget;
    auto *volumeRow = new QHBoxLayout(volumeBox);
    volumeRow->setContentsMargins(0, 0, 0, 0);
    volumeRow->addWidget(m_volume);
    volumeRow->addWidget(m_volumeValue);
    volumeRow->addWidget(m_volumeStart);
    addRow(playback, T("Starting volume"),
           T("How loud music is when it starts. A video always goes on at the volume the last one had."), volumeBox);
    m_louder = new ToggleSwitch;
    addRow(playback, T("Louder than 100%"),
           T("The volume bars go on to 130%, for what is too quiet even at 100%. Loud songs may distort there."), m_louder);
    connect(m_louder, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("playback/louder", on);
        m_volume->setMaximum(volumescale::most());
        if (onLouderChanged)
            onLouderChanged();
    });
    // How far Left and Right (and the video's arrows) jump.
    {
        auto *name = new QLabel(T("Seek step"));
        name->setObjectName("settingName");
        auto *about = new QLabel(T("How far the seek keys (Left and Right) and the video's jump buttons go."));
        about->setObjectName("statLabel");
        about->setWordWrap(true);
        auto *bar = new StepBar({5, 10, 15, 20, 30, 60}, 10, QStringLiteral(" s"));
        bar->setValue(QSettings().value("playback/seekStep", 10).toInt());
        bar->onPicked = [](int seconds) {
            QSettings().setValue("playback/seekStep", seconds);
            icons::setSkipSeconds(seconds);
            for (QWidget *w : QApplication::allWidgets())
                w->update();
        };
        auto *words = new QVBoxLayout;
        words->setSpacing(2);
        words->addWidget(name);
        words->addWidget(about);
        words->addSpacing(6);
        words->addWidget(bar);
        playback->addLayout(words);
    }
    m_resume = new ToggleSwitch;
    addRow(playback, T("Pick up where you left off"),
           T("When the app opens, what played last waits in the player bar: a video goes on from where it stopped, a song starts from the top."),
           m_resume);
    connect(m_resume, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("playback/resume", on);
        if (onResumeChanged)
            onResumeChanged();
    });

    // When a list ends, songs like its last one (Spotify's Autoplay).
    m_autoplay = new ToggleSwitch;
    addRow(playback, T("Autoplay"),
           T("When a song list ends and repeat is off, songs like its last one play on, from YouTube Music's radio."),
           m_autoplay);
    connect(m_autoplay, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_loading)
            QSettings().setValue("playback/autoplay", on);
    });
    // "Don't play this song" in a song's menu; a radio's song is hard to
    // find again, so they are listed here.
    auto *never = new QPushButton(T("Show"));
    connect(never, &QPushButton::clicked, this, [this, never] {
        FadingMenu menu(never);
        const QList<taste::Hidden> songs = taste::hiddenSongs();
        const QStringList artists = taste::hiddenArtists();
        // A line of its own: the menu's look leaves a section's title out.
        menu.addAction(songs.isEmpty() && artists.isEmpty() ? T("None yet") : T("Click one to play it again:"))->setEnabled(false);
        for (const QString &artist : artists.mid(0, 25))
            menu.addAction(T("Everything by ") + QString(artist).replace('&', QStringLiteral("&&")), this, [this, artist] {
                taste::unhideArtist(artist);
                if (onNeverChanged)
                    onNeverChanged();
            });
        if (!artists.isEmpty() && !songs.isEmpty())
            menu.addSeparator();
        for (const taste::Hidden &h : songs.mid(0, 25))
            menu.addAction(QString(h.name).replace('&', QStringLiteral("&&")), this, [this, h] {
                taste::unhide(h.id, h.target, h.name);
                if (onNeverChanged)
                    onNeverChanged();
            });
        if (songs.size() + artists.size() > 1) {
            menu.addSeparator();
            menu.addAction(T("Play all %1 again").arg(songs.size() + artists.size()), this, [this, songs, artists] {
                for (const QString &artist : artists)
                    taste::unhideArtist(artist);
                for (const taste::Hidden &h : songs)
                    taste::unhide(h.id, h.target, h.name);
                if (onNeverChanged)
                    onNeverChanged();
            });
        }
        menu.exec(never->mapToGlobal(QPoint(0, never->height() + 4)));
    });
    addRow(playback, T("Songs and artists you don't play"),
           T("Passed over in lists, shuffles and radios. Right-click a song and choose Don't play this song, or Don't play this artist."), never);
    m_skipSilence = new ToggleSwitch;
    addRow(playback, T("Skip silence at the end"),
           T("When a song ends in silence, the next one starts. Pauses inside a song stay."), m_skipSilence);
    connect(m_skipSilence, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("playback/skipSilence", on);
        if (onSkipSilenceChanged)
            onSkipSilenceChanged(on);
    });
    // Where the sound goes (Batin, 2026-12-07), as Spotify's device menu:
    // headphones while the speakers stay Windows' default.
    m_audioDevice = new QComboBox;
    m_audioDevice->setMinimumWidth(190);
    m_audioDevice->setMaximumWidth(240);
    addRow(playback, T("Sound output"),
           T("Where songs and videos play: Windows' default, or one device of your own. If that one is unplugged, "
           "the default plays instead."), m_audioDevice);
    connect(m_audioDevice, &QComboBox::activated, this, [this] {
        const QString device = m_audioDevice->currentData().toString();
        QSettings().setValue("playback/audioDevice", device);
        if (onAudioDeviceChanged)
            onAudioDeviceChanged(device);
    });
    m_normalize = new ToggleSwitch;
    addRow(playback, T("Normalize volume"),
           T("Brings loud and quiet songs closer to one level. Slow and gentle, so a song's own quiet and loud parts stay."),
           m_normalize);
    connect(m_normalize, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("playback/normalize", on);
        if (onNormalizeChanged)
            onNormalizeChanged(on);
    });

    // A ten-band equalizer, as Spotify's: on and off, presets, and a
    // slider a band, applied while it plays.
    m_eqOn = new ToggleSwitch;
    addRow(playback, T("Equalizer"), T("Bass, mids and treble, ten bands from 31 Hz to 16 kHz. Changes are heard at once."), m_eqOn);
    m_eqPanel = new QWidget;
    auto *eqColumn = new QVBoxLayout(m_eqPanel);
    eqColumn->setContentsMargins(0, 0, 0, 0);
    eqColumn->setSpacing(10);
    auto *presetRow = new QHBoxLayout;
    auto *presetLabel = new QLabel(T("Preset"));
    presetLabel->setObjectName("statLabel");
    m_eqPreset = new QComboBox;
    for (const equalizer::Preset &preset : equalizer::presets())
        m_eqPreset->addItem(T(preset.name), preset.name);
    m_eqPreset->addItem(T("Custom"));
    presetRow->addWidget(presetLabel);
    presetRow->addWidget(m_eqPreset);
    presetRow->addStretch();
    eqColumn->addLayout(presetRow);
    auto *bands = new QHBoxLayout;
    bands->setSpacing(6);
    for (int i = 0; i < equalizer::kBands; ++i) {
        auto *slider = new QSlider(Qt::Vertical);
        slider->setRange(-equalizer::kMaxGain, equalizer::kMaxGain);
        slider->setPageStep(3);
        slider->setFixedHeight(qRound(130 * theme::zoom()));
        slider->setToolTip(QStringLiteral("%1 Hz").arg(equalizer::frequencies()[i]));
        auto *name = new QLabel(equalizer::bandName(i));
        name->setObjectName("statLabel");
        name->setAlignment(Qt::AlignCenter);
        auto *value = new QLabel("0");
        value->setObjectName("statLabel");
        value->setAlignment(Qt::AlignCenter);
        auto *band = new QVBoxLayout;
        band->setSpacing(4);
        band->addWidget(value, 0, Qt::AlignHCenter);
        band->addWidget(slider, 0, Qt::AlignHCenter);
        band->addWidget(name, 0, Qt::AlignHCenter);
        bands->addLayout(band, 1);
        m_eqSliders << slider;
        connect(slider, &QSlider::valueChanged, this, [this, i, value](int g) {
            value->setText(g > 0 ? QStringLiteral("+%1").arg(g) : QString::number(g));
            if (m_loading)
                return;
            QVector<int> gains;
            for (QSlider *s : m_eqSliders)
                gains << s->value();
            equalizer::setGains(gains);
            const QString preset = equalizer::presetFor(gains);
            m_eqPreset->blockSignals(true);
            m_eqPreset->setCurrentText(preset.isEmpty() ? T("Custom") : preset);
            m_eqPreset->blockSignals(false);
            if (onEqualizerChanged)
                onEqualizerChanged(i);
        });
    }
    eqColumn->addLayout(bands);
    auto *dbNote = new QLabel(QStringLiteral("±%1 dB").arg(equalizer::kMaxGain));
    dbNote->setObjectName("statLabel");
    eqColumn->addWidget(dbNote);
    playback->addWidget(m_eqPanel);
    connect(m_eqOn, &QAbstractButton::toggled, this, [this](bool on) {
        m_eqPanel->setVisible(on);
        if (m_loading)
            return;
        equalizer::setEnabled(on);
        if (onEqualizerChanged)
            onEqualizerChanged(-1);
    });
    connect(m_eqPreset, &QComboBox::currentTextChanged, this, [this](const QString &name) {
        if (m_loading)
            return;
        for (const equalizer::Preset &preset : equalizer::presets())
            if (preset.name == name) {
                equalizer::setGains(preset.gains);
                showEqualizer();
                if (onEqualizerChanged)
                    onEqualizerChanged(-1);
            }
    });

    // Windows' own list of what opens at sign-in, so the setting is
    // whatever that list says (Task Manager's Startup apps can turn it off
    // too).
    m_startup = new ToggleSwitch;
    addRow(playback, T("Open Ghost Engine when Windows starts"),
           T("It opens minimised, or only in the tray when \"Keep running in the tray\" is on, "
           "with what played last waiting in the player bar."), m_startup);
    connect(m_startup, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings run(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"), QSettings::NativeFormat);
        if (on)
            run.setValue(QStringLiteral("Ghost Engine"), QStringLiteral("\"%1\" --startup").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
        else
            run.remove(QStringLiteral("Ghost Engine"));
    });

    // The player window (Batın's "app only / mpv only").
    QVBoxLayout *window;
    auto *windowCard = card(T("Player"), window);
    m_window = new ToggleSwitch;
    addRow(window, T("Show the mpv window for song lists"),
           T("Off: songs play inside Ghost Engine with no extra window, and closing Ghost Engine stops them. "
           "Video lists follow the setting below."), m_window);
    m_embedVideo = new ToggleSwitch;
    addRow(window, T("Play videos inside Ghost Engine"),
           T("Video lists play on a page of the app, with the list beside the video. "
           "Off: they open in mpv's own window. Either way it is mpv playing."), m_embedVideo);
    connect(m_embedVideo, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_loading)
            QSettings().setValue("player/embedVideo", on);
    });
    // Batın, 2026-11-08: the corner player coming up by itself on every
    // switch got in the way; it is a choice now.
    m_miniOnLeave = new ToggleSwitch;
    // Comments under a video (1.8.0): read only, loaded when scrolled to.
    auto *comments = new ToggleSwitch;
    comments->setChecked(QSettings().value("video/comments", true).toBool());
    connect(comments, &QAbstractButton::toggled, this, [](bool on) { QSettings().setValue("video/comments", on); });
    addRow(window, T("Comments under videos"),
           T("The top comments under a video's description, loaded when you scroll to them. Read only: nothing is written "
           "or liked. Takes effect from the next video."), comments);
    addRow(window, T("Corner player when you leave a video"),
           T("On: going to another page keeps the video playing in a small window in the corner. "
           "Off: it goes on with its sound, and the mini player button on the video's page still opens one."),
           m_miniOnLeave);
    connect(m_miniOnLeave, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_loading)
            QSettings().setValue("video/miniOnLeave", on);
    });
    // One click on a video's card plays it, as on YouTube (Batin, 2026-12-18).
    m_singleClick = new ToggleSwitch;
    addRow(window, T("Open videos with one click"),
           T("On the YouTube side: one click on a video's card or row plays it, as on YouTube. "
           "Off: a double-click, as on the music side. Tabs have their own setting below."),
           m_singleClick);
    connect(m_singleClick, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_loading)
            QSettings().setValue("youtube/singleClick", on);
    });
    // Tabs (Batin, 2026-11-20).
    m_instantPlay = new ToggleSwitch;
    addRow(window, T("Instant Play for tabs"),
           T("On: clicking a tab plays its video at once. "
           "Off: the tab opens with its cover and a play button, and plays when you press it."),
           m_instantPlay);
    connect(m_instantPlay, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_loading)
            QSettings().setValue("video/instantPlay", on);
    });
    m_rememberTabs = new ToggleSwitch;
    addRow(window, T("Remember last tabs"),
           T("Your video tabs are kept when you close Ghost Engine, and are there the next time it starts."),
           m_rememberTabs);
    connect(m_rememberTabs, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("youtube/rememberTabs", on);
        if (onTabsChanged)
            onTabsChanged();   // kept, or forgotten, at once
    });
    m_collapsedTabs = new ToggleSwitch;
    addRow(window, T("Collapsed tabs"),
           T("All your video tabs behind one button in the top bar; rest the mouse on it or click it to see them."),
           m_collapsedTabs);
    connect(m_collapsedTabs, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("youtube/collapsedTabs", on);
        if (onTabsChanged)
            onTabsChanged();
    });

    QVBoxLayout *downloads;
    auto *downloadsCard = card(T("Downloads"), downloads);
    m_offlineQuality = new QComboBox;
    m_offlineQuality->addItem(T("Best"), QString());
    m_offlineQuality->addItem(T("Standard"), QStringLiteral("standard"));
    m_offlineQuality->addItem(T("Data saver"), QStringLiteral("saver"));
    m_offlineQuality->setMinimumWidth(190);
    addRow(downloads, T("Download quality"),
           T("The sound of songs downloaded from now on. Only songs are downloaded, as YouTube serves them; "
           "they play from your disk, at once and without the internet."), m_offlineQuality);
    // One row per downloaded list, between the quality and the total.
    m_listsBox = new QWidget;
    auto *listsLayout = new QVBoxLayout(m_listsBox);
    listsLayout->setContentsMargins(0, 0, 0, 0);
    listsLayout->setSpacing(8);
    downloads->addWidget(m_listsBox);
    m_offlineUsed = new QLabel;
    m_offlineUsed->setObjectName("statLabel");
    auto *clear = new QPushButton(T("Remove all downloads"));
    clear->setObjectName("chip");
    clear->setCursor(Qt::PointingHandCursor);
    connect(clear, &QPushButton::clicked, this, [this] {
        if (ghost::Box::question(this, T("Remove all downloads"),
                T("Delete every downloaded song? The playlists stay; their songs play from YouTube again.")) != QMessageBox::Yes)
            return;
        if (onRemoveDownloads)
            onRemoveDownloads();
        load();
    });
    addRow(downloads, T("On this computer"), QString(), clear);
    // The summary sits under "On this computer", where the description goes.
    {
        auto *row = downloads->itemAt(downloads->count() - 1)->layout();
        auto *words = row->itemAt(0)->layout();
        static_cast<QLabel *>(words->itemAt(1)->widget())->hide();
        words->addWidget(m_offlineUsed);
    }
    connect(m_offlineQuality, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_loading)
            QSettings().setValue("offline/quality", m_offlineQuality->currentData().toString());
    });

    QVBoxLayout *look;
    auto *lookCard = card(T("Appearance"), look);
    // The zoom bar takes the card's whole width under its name.
    {
        auto *name = new QLabel(T("Zoom"));
        name->setObjectName("settingName");
        auto *about = new QLabel(T("The size of everything in the app. Ctrl + and Ctrl -, or Ctrl and the mouse wheel, change it too."));
        about->setObjectName("statLabel");
        about->setWordWrap(true);
        m_zoom = new ZoomBar;
        m_zoom->onPicked = [this](qreal zoom) {
            if (onZoomChanged)
                onZoomChanged(zoom);
        };
        auto *words = new QVBoxLayout;
        words->setSpacing(2);
        words->addWidget(name);
        words->addWidget(about);
        words->addSpacing(6);
        words->addWidget(m_zoom);
        look->addLayout(words);
    }
    // The built-in themes; more come with the marketplace.
    // Read as the app starts, so it opens again for it.
    auto *language = new QComboBox;
    language->addItem(QStringLiteral("English"), QStringLiteral("en"));
    language->addItem(QStringLiteral("T\u00fcrk\u00e7e"), QStringLiteral("tr"));
    language->setMinimumWidth(190);
    language->setCurrentIndex(qMax(0, language->findData(lang::chosen())));
    addRow(look, T("Language"), T("Ghost Engine closes and opens again in the language you pick. What comes from YouTube stays as it is there."), language);
    connect(language, &QComboBox::activated, this, [this, language] {
        const QString code = language->currentData().toString();
        if (code == lang::chosen())
            return;
        if (ghost::Box::question(this, T("Language"), T("Ghost Engine closes and opens again in the new language. Now?")) != QMessageBox::Yes) {
            language->setCurrentIndex(qMax(0, language->findData(lang::chosen())));
            return;
        }
        lang::choose(code);
        openAgain();
    });

    m_theme = new QComboBox;
    m_theme->addItem(T("Purple (default)"), int(theme::Kind::Default));
    m_theme->addItem(T("Black"), int(theme::Kind::Black));
    m_theme->addItem(T("Light"), int(theme::Kind::Light));
    m_theme->addItem(T("Match Windows"), int(theme::Kind::System));
    m_theme->setMinimumWidth(190);
    addRow(look, T("Theme"), T("Black is all greys. Match Windows is Light when Windows is light and Purple when it is dark."), m_theme);
    m_searchMiddle = new ToggleSwitch;
    addRow(look, T("Search in the middle of the window"),
           T("On: a search button in the top bar opens the box over the page, with what you searched before and "
           "suggestions. Off: the box stays in the top bar. The Search shortcut (Ctrl+K) opens the middle one either way."), m_searchMiddle);
    connect(m_searchMiddle, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("search/middle", on);
        if (onSearchPlaceChanged)
            onSearchPlaceChanged(on);
    });
    // Which country YouTube ranks results for (Batın, 2026-11-08). The words
    // searched matter more, so it mostly shows in short or English searches
    // and the YouTube home page.
    m_region = new QComboBox;
    {
        const QLocale::Territory own = QLocale::codeToTerritory(ytmusic::windowsRegion());
        m_region->addItem(own != QLocale::AnyTerritory
                              ? QStringLiteral("Windows (%1)").arg(QLocale::territoryToString(own))
                              : QStringLiteral("Windows"),
                          QString());
        QList<QPair<QString, QString>> countries;
        for (int t = 1; t <= int(QLocale::LastTerritory); ++t) {
            const QString code = QLocale::territoryToCode(QLocale::Territory(t));
            if (code.size() == 2 && code.at(0).isLetter())
                countries.append({QLocale::territoryToString(QLocale::Territory(t)), code});
        }
        std::sort(countries.begin(), countries.end(), [](const auto &a, const auto &b) {
            return QString::localeAwareCompare(a.first, b.first) < 0;
        });
        for (const auto &c : countries)
            m_region->addItem(c.first, c.second);
        m_region->setMaxVisibleItems(16);
        m_region->setMinimumWidth(190);
    }
    m_layoutSwitch = new QComboBox;
    m_layoutSwitch->addItem(T("Ghost intro"), "ghost");
    m_layoutSwitch->addItem(T("Slide"), "slide");
    m_layoutSwitch->addItem(T("Instant"), "instant");
    m_layoutSwitch->setMinimumWidth(190);
    addRow(look, T("Music and YouTube switch"),
           T("How the video button changes the layout. Ghost intro: the ghost comes up for a moment. "
           "Slide: the new layout slides in. Instant: no animation at all."), m_layoutSwitch);
    connect(m_layoutSwitch, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_loading)
            QSettings().setValue("look/layoutSwitch", m_layoutSwitch->currentData().toString());
    });
    // What the app is used for, and the island (Batın, 2026-11-12).
    m_usage = new QComboBox;
    m_usage->addItem(T("Music and YouTube"), "both");
    m_usage->addItem(T("Music only"), "music");
    m_usage->addItem(T("YouTube only"), "youtube");
    m_usage->setMinimumWidth(190);
    addRow(look, T("Use Ghost Engine for"),
           T("Music only or YouTube only hides the video button in the top bar and keeps the app on that side."),
           m_usage);
    connect(m_usage, &QComboBox::currentIndexChanged, this, [this] {
        if (m_loading)
            return;
        QSettings().setValue("look/usage", m_usage->currentData().toString());
        if (onUsageChanged)
            onUsageChanged();
    });
    m_island = new ToggleSwitch;
    addRow(look, T("Floating island"),
           T("The pill in the middle of the top bar saying what plays, on the music and the YouTube side. "
           "Off: it never shows."), m_island);
    connect(m_island, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("look/island", on);
        if (onIslandChanged)
            onIslandChanged();
    });
    addRow(look, T("Search region"),
           T("The country YouTube ranks searches and the YouTube home page for. What you type matters more, "
           "so it shows most in short or English searches."), m_region);
    connect(m_region, &QComboBox::currentIndexChanged, this, [this] {
        if (m_loading)
            return;
        const QString code = m_region->currentData().toString();
        if (code.isEmpty())
            QSettings().remove("search/region");
        else
            QSettings().setValue("search/region", code);
        if (onRegionChanged)
            onRegionChanged();
    });
    // The accent over any theme (Batın, 2026-11-02: "e.g. 100,20,255"): the
    // theme's own, a few ready ones, or any colour by RGB or hex.
    {
        auto *box = new QWidget;
        auto *row = new QHBoxLayout(box);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        auto *group = new QButtonGroup(box);
        group->setExclusive(true);
        const auto swatch = [](const QColor &color, const QString &tip) {
            auto *b = new QPushButton;
            b->setCheckable(true);
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(tip);
            theme::style(b, QStringLiteral("QPushButton { background: %1; border-radius: 12px; border: 2px solid @window; padding: 0;"
                                           " min-width: 22px; max-width: 22px; min-height: 22px; max-height: 22px; }"
                                           "QPushButton:hover { border-color: @muted; }"
                                           "QPushButton:checked { border-color: @text; }").arg(color.name()));
            return b;
        };
        auto *own = new QPushButton(T("Theme"));
        own->setObjectName("chip");
        own->setCheckable(true);
        own->setCursor(Qt::PointingHandCursor);
        own->setToolTip(T("The theme's own accent"));
        group->addButton(own);
        row->addWidget(own);
        static const std::pair<const char *, QColor> ready[] = {
            {"Violet", QColor(100, 20, 255)}, {"Blue", QColor(64, 140, 255)}, {"Teal", QColor(32, 196, 180)},
            {"Green", QColor(60, 200, 110)}, {"Gold", QColor(240, 190, 60)}, {"Orange", QColor(255, 128, 52)},
            {"Red", QColor(236, 72, 84)}, {"Pink", QColor(240, 96, 170)},
        };
        QList<QPushButton *> swatches;
        for (const auto &[name, color] : ready) {
            QPushButton *b = swatch(color, T(name));
            b->setProperty("accent", color);
            group->addButton(b);
            row->addWidget(b);
            swatches << b;
        }
        // The one picked by hand, shown once there is one.
        QPushButton *mine = swatch(Qt::black, T("Your colour"));
        group->addButton(mine);
        row->addWidget(mine);
        auto *pick = new QPushButton(T("Custom..."));
        pick->setObjectName("link");
        pick->setCursor(Qt::PointingHandCursor);
        pick->setToolTip(T("Any colour, by RGB or hex"));
        row->addWidget(pick);
        auto *app = static_cast<QApplication *>(QCoreApplication::instance());
        const auto show = [=] {
            const QColor now = theme::customAccent();
            bool matched = !now.isValid();
            own->setChecked(!now.isValid());
            for (QPushButton *b : swatches)
                if (now.isValid() && b->property("accent").value<QColor>() == now) {
                    b->setChecked(true);
                    matched = true;
                }
            mine->setVisible(now.isValid() && !matched);
            if (now.isValid() && !matched) {
                mine->setProperty("accent", now);
                theme::style(mine, QStringLiteral("QPushButton { background: %1; border-radius: 12px; border: 2px solid @text; padding: 0;"
                                                  " min-width: 22px; max-width: 22px; min-height: 22px; max-height: 22px; }").arg(now.name()));
                mine->setChecked(true);
            }
        };
        show();
        connect(own, &QPushButton::clicked, this, [=] { theme::setAccent(*app, QColor()); show(); });
        for (QPushButton *b : swatches)
            connect(b, &QPushButton::clicked, this, [=] { theme::setAccent(*app, b->property("accent").value<QColor>()); show(); });
        connect(pick, &QPushButton::clicked, this, [=] {
            const QColor start = theme::customAccent().isValid() ? theme::customAccent() : theme::accent();
            // Applied on OK only: restyling the app while picking froze it
            // for a moment each time (Batin, 2026-12-06).
            const QColor chosen = ghost::getColor(start, this, T("Accent colour"));
            if (chosen.isValid()) {
                theme::setAccent(*app, chosen);
                show();
            }
        });
        row->addStretch();
        addRow(look, T("Accent colour"), T("Buttons, the playing song, bars and links. Theme keeps the theme's own; Custom takes any RGB or hex."), box);
    }
    m_covers = new QComboBox;
    m_covers->addItem(T("Rounded corners"), false);
    m_covers->addItem(T("Circles"), true);
    m_covers->setMinimumWidth(190);
    addRow(look, T("Playlist covers"), T("The shape of playlist covers in the library, on Home and on a playlist's page."), m_covers);
    m_volumeNumber = new ToggleSwitch;
    addRow(look, T("Show the volume as a number"), T("A percentage next to the volume bar."), m_volumeNumber);
    m_cardSize = new QComboBox;
    m_cardSize->addItem(T("Small"), 0);
    m_cardSize->addItem(T("Medium"), 1);
    m_cardSize->addItem(T("Large"), 2);
    m_cardSize->setMinimumWidth(190);
    addRow(look, T("Video card size"),
           T("How big the video cards and their pictures are on YouTube's Home, a channel's page and video lists. "
           "Bigger cards, fewer in a row."), m_cardSize);
    connect(m_cardSize, &QComboBox::currentIndexChanged, this, [this] {
        if (m_loading)
            return;
        QSettings().setValue("youtube/cardSize", m_cardSize->currentData().toInt());
        if (onCardSizeChanged)
            onCardSizeChanged();
    });

    QVBoxLayout *speed;
    auto *speedCard = card(T("Performance"), speed);
    m_memory = new QComboBox;
    for (int i = 0; i < performance::kLevels; ++i)
        m_memory->addItem(T(performance::level(i).name), i);
    m_memory->setMinimumWidth(190);
    addRow(speed, T("Memory use"),
           T("How much of a video is kept around where it plays, and how many covers the app keeps ready. "
           "High seeks a few minutes either way at once, Highest twice as far; Low uses the least memory and loads again "
           "when you seek further."), m_memory);
    m_memoryNow = new QLabel;
    m_memoryNow->setObjectName("statLabel");
    m_memoryNow->setWordWrap(true);
    addRow(speed, T("Right now"), QString(), new QWidget);
    {
        // The figures stand where the description goes.
        auto *row = speed->itemAt(speed->count() - 1)->layout();
        auto *words = row->itemAt(0)->layout();
        static_cast<QLabel *>(words->itemAt(1)->widget())->hide();
        words->addWidget(m_memoryNow);
    }
    m_memoryTimer = new QTimer(this);
    m_memoryTimer->setInterval(2000);
    connect(m_memoryTimer, &QTimer::timeout, this, [this] {
        m_memoryNow->setText(memoryUsage ? memoryUsage() : QString());
    });
    connect(m_memory, &QComboBox::currentIndexChanged, this, [this] {
        if (m_loading || m_memory->currentData().toInt() < 0)
            return;
        const int index = m_memory->currentData().toInt();
        const performance::Level &l = performance::level(index);
        mpvconf::setValue("demuxer-max-bytes", QString::fromLatin1(l.ahead));
        mpvconf::setValue("demuxer-max-back-bytes", QString::fromLatin1(l.back));
        mpvconf::setValue("demuxer-readahead-secs", QString::number(l.aheadSecs));
        QSettings().setValue("performance/memory", index);
        if (onMemoryChanged)
            onMemoryChanged(index);
    });

    // YouTube sign-in: only for when YouTube asks to confirm this is no bot,
    // or for an age-restricted song. Made easy here, never done for the user:
    // the cookies stay where they are, and the browser is read only once the
    // user turned it on.
    QVBoxLayout *signIn;
    auto *signInCard = card(T("YouTube sign-in"), signIn);
    m_cookiesFile = new QLabel;
    m_cookiesFile->setObjectName("statLabel");
    m_cookiesFile->setWordWrap(true);
    auto *openFolder = new QPushButton(T("Open the mpv folder"));
    openFolder->setObjectName("link");
    openFolder->setCursor(Qt::PointingHandCursor);
    connect(openFolder, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(mpvconf::path()).absolutePath()));
    });
    addRow(signIn, "cookies.txt",
           T("Put next to mpv.exe, it lets a song through when YouTube asks to confirm you're not a bot."),
           openFolder);
    signIn->addWidget(m_cookiesFile);
    m_browser = new QComboBox;
    m_browser->setMinimumWidth(190);
    m_cookiesBrowser = new ToggleSwitch;
    auto *browserBox = new QWidget;
    auto *browserRow = new QHBoxLayout(browserBox);
    browserRow->setContentsMargins(0, 0, 0, 0);
    browserRow->setSpacing(12);
    browserRow->addWidget(m_browser);
    browserRow->addWidget(m_cookiesBrowser);
    addRow(signIn, T("Use my browser's cookies instead"),
           T("When a song fails, yt-dlp reads your YouTube sign-in from the browser, so it never goes "
           "stale, and Following imports your subscriptions from it. Firefox, Zen, the other Firefox builds and "
           "Opera GX work; Chrome and Edge lock theirs away. Other browser... takes any profile folder."),
           browserBox);
    auto *guide = new QPushButton(T("When do I need this, and how? In three pictures"));
    guide->setObjectName("link");
    guide->setCursor(Qt::PointingHandCursor);
    connect(guide, &QPushButton::clicked, this, &SettingsPage::showSignInGuide);
    auto *guideRow = new QHBoxLayout;
    guideRow->addWidget(guide);
    guideRow->addStretch();
    signIn->addLayout(guideRow);
    connect(m_cookiesBrowser, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        if (on) {
            ghost::Box ask(QMessageBox::Question, T("Use your browser's cookies?"),
                T("When a song fails, yt-dlp will read your YouTube sign-in from ") + m_browser->currentText() +
                    T(" on this computer and send it to YouTube, the way the browser itself does.\n\n"
                    "Nothing leaves your computer otherwise, and you can turn this off at any time. "
                    "A separate Google account is the safe choice: YouTube may restrict an account it "
                    "takes for a bot."),
                QMessageBox::NoButton, this);
            QPushButton *yes = ask.addButton(T("Turn on"), QMessageBox::AcceptRole);
            ask.setDefaultButton(ask.addButton(QMessageBox::Cancel));
            ask.exec();
            if (ask.clickedButton() != yes) {
                m_loading = true;
                m_cookiesBrowser->setChecked(false);
                m_loading = false;
                return;
            }
        }
        saveCookiesBrowser();
    });
    connect(m_browser, &QComboBox::currentIndexChanged, this, [this] {
        if (m_loading)
            return;
        if (m_browser->currentData().toString() == QLatin1String("?other") && !pickOtherBrowser()) {
            const QSignalBlocker quiet(m_browser);
            m_browser->setCurrentIndex(m_lastBrowser);
            return;
        }
        m_lastBrowser = m_browser->currentIndex();
        m_cookiesBrowser->setEnabled(true);
        if (m_cookiesBrowser->isChecked())
            saveCookiesBrowser();
    });

    QVBoxLayout *discord;
    auto *discordCard = card("Discord", discord);
    m_presenceSongs = new ToggleSwitch;
    addRow(discord, T("Show songs on Discord"), T("What you listen to, on your Discord profile (Ghost RPC)."), m_presenceSongs);
    m_presenceVideos = new ToggleSwitch;
    addRow(discord, T("Show videos on Discord"), T("What you watch, on your Discord profile (Ghost RPC)."), m_presenceVideos);

    // The listening history, kept on this PC only (PRIVACY.md).
    QVBoxLayout *privacyRows;
    auto *privacyCard = card(T("Privacy"), privacyRows);
    m_history = new ToggleSwitch;
    addRow(privacyRows, T("Keep a listening history"),
           T("The last songs and videos you played, on your profile. Turning it off deletes it."), m_history);
    auto *clearHistory = new QPushButton(T("Clear history"));
    connect(clearHistory, &QPushButton::clicked, this, [this] {
        if (ghost::Box::question(this, T("Clear history"), T("Delete your listening history? Your top songs and artists stay."),
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes &&
            onClearHistory)
            onClearHistory();
    });
    addRow(privacyRows, T("Your history"), QString(), clearHistory);
    auto *resetHome = new QPushButton(T("Start over"));
    connect(resetHome, &QPushButton::clicked, this, [this] {
        if (ghost::Box::question(this, T("YouTube's Home"), T("Forget what your YouTube home has learned? Your history, playlists and the "
                                 "channels you follow stay."), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes &&
            onResetHome)
            onResetHome();
    });
    addRow(privacyRows, T("YouTube's Home"),
           T("Made on this PC from the videos you watch and how long. Start over to have it forget them."), resetHome);
    m_private = new ToggleSwitch;
    addRow(privacyRows, T("Private session"),
           T("Until you turn it off or close Ghost Engine: nothing goes to your history or top songs, and Discord shows nothing."),
           m_private);
    // Shared lists say who shared them ("Shared by srew"); off, they go
    // without a name (Batin, 2026-12-05).
    m_shareName = new ToggleSwitch;
    addRow(privacyRows, T("Show your name on lists you share"),
           T("Off: a list you share arrives without \"Shared by\", your picture or the artists you play most."), m_shareName);
    connect(m_shareName, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_loading)
            QSettings().setValue("share/showName", on);
    });
    connect(m_private, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_loading && onPrivateChanged)
            onPrivateChanged(on);
    });
    connect(m_history, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_loading && onHistoryChanged)
            onHistoryChanged(on);
    });

    m_confPath = new QLabel;
    m_confPath->setObjectName("statLabel");
    m_confPath->setWordWrap(true);
    auto *openConf = new QPushButton(T("Open mpv.conf"));
    openConf->setObjectName("link");
    openConf->setCursor(Qt::PointingHandCursor);
    connect(openConf, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(mpvconf::path()));
    });
    // What the app keeps and who it talks to, written out on GitHub.
    auto *privacy = new QPushButton(T("Privacy"));
    privacy->setObjectName("link");
    privacy->setCursor(Qt::PointingHandCursor);
    privacy->setToolTip(T("What Ghost Engine keeps on your PC and who it talks to."));
    connect(privacy, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral(
            "https://github.com/TheTakanosu/Ghost-Engine/blob/main/PRIVACY.md")));
    });
    auto *footer = new QHBoxLayout;
    footer->addWidget(m_confPath, 1);
    footer->addWidget(privacy);
    footer->addWidget(openConf);

    auto *content = new QWidget;
    content->setObjectName("home");
    auto *box = new QVBoxLayout(content);
    box->setContentsMargins(28, 22, 28, 24);
    box->setSpacing(16);
    // A search over the settings (Batin, 2026-12-06: "I can't find the one
    // I'm looking for, sometimes even I"): the rows whose name, line or
    // choices hold every word typed stay, with their cards.
    auto *find = new QLineEdit;
    m_find = find;
    find->setPlaceholderText(T("Search settings"));
    find->setClearButtonEnabled(true);
    // As small as Search in playlist (Batin: "why is it so big?").
    find->setObjectName("songSearch");
    find->setFixedWidth(qRound(240 * theme::zoom()));
    auto *top = new QHBoxLayout;
    top->addWidget(title);
    top->addStretch(1);
    top->addWidget(find, 0, Qt::AlignVCenter);
    auto *nothing = new QLabel(T("No setting matches that."));
    nothing->setObjectName("statLabel");
    nothing->hide();
    box->addLayout(top);
    box->addWidget(nothing);
    box->addWidget(playbackCard);
    box->addWidget(signInCard);
    box->addWidget(windowCard);
    box->addWidget(downloadsCard);
    box->addWidget(lookCard);
    box->addWidget(buildSubtitles());
    {
        QVBoxLayout *keys;
        auto *keysCard = card(T("Help and shortcuts"), keys);
        auto *open = new QPushButton(T("Change keys"));
        open->setObjectName("primary");
        open->setCursor(Qt::PointingHandCursor);
        connect(open, &QPushButton::clicked, this, [this] { if (onShowShortcuts) onShowShortcuts(); });
        auto *tour = new QPushButton(T("Show the tour"));
        tour->setObjectName("primary");
        tour->setCursor(Qt::PointingHandCursor);
        connect(tour, &QPushButton::clicked, this, [this] { if (onShowTour) onShowTour(); });
        addRow(keys, T("A tour of Ghost Engine"),
               T("The five places to know, one at a time, as on the first start."), tour);
        addRow(keys, T("Keys for playing, video and getting around"),
               T("Next, volume, seeking, search and more, each on a key you choose; a mouse's side buttons too. "
               "Ctrl + / opens them from anywhere."), open);
        box->addWidget(keysCard);
    }
    {
        // Found by "update" in the search (Batin, 2026-12-11), and where the
        // top bar's update button is said to be once it is hidden.
        QVBoxLayout *rows;
        auto *updatesCard = card(T("Updates"), rows);
        auto *check = new QPushButton(T("Check for updates"));
        check->setObjectName("primary");
        check->setCursor(Qt::PointingHandCursor);
        connect(check, &QPushButton::clicked, this, [this] { if (onCheckUpdates) onCheckUpdates(); });
        auto *notes = new QPushButton(T("Release notes"));
        notes->setObjectName("primary");
        notes->setCursor(Qt::PointingHandCursor);
        connect(notes, &QPushButton::clicked, this, [this] { if (onReleaseNotes) onReleaseNotes(); });
        addRow(rows, T("Check for updates"),
               T("Ghost Engine, mpv, yt-dlp and Node: what is installed and what is newer. The app also checks by itself "
               "once a day and shows a button in the top bar; a right click on it hides it until a newer version comes."),
               check);
        addRow(rows, T("What's new"), T("The notes of this version, as shown after an update."), notes);
        m_tips = new ToggleSwitch;
        addRow(rows, T("Tips"), T("One line, once, at the moment a feature could help. One a day at most."), m_tips);
        connect(m_tips, &QAbstractButton::toggled, this, [this](bool on) {
            if (!m_loading)
                QSettings().setValue("hints/on", on);
        });
        // Only while an update has kept the version before it.
        m_goBackRow = new QWidget;
        auto *backRow = new QVBoxLayout(m_goBackRow);
        backRow->setContentsMargins(0, 0, 0, 0);
        m_goBack = new QPushButton(T("Go back"));
        m_goBack->setObjectName("primary");
        m_goBack->setCursor(Qt::PointingHandCursor);
        connect(m_goBack, &QPushButton::clicked, this, [this] { if (onGoBack) onGoBack(); });
        addRow(backRow, T("Go back to the version before"),
               T("If the last update gives you trouble. Your playlists and settings stay as they are."), m_goBack);
        rows->addWidget(m_goBackRow);
        box->addWidget(updatesCard);
    }
    box->addWidget(speedCard);
    box->addWidget(discordCard);
    box->addWidget(privacyCard);
    box->addWidget(buildBackup());
    box->addLayout(footer);
    box->addStretch();
    connect(find, &QLineEdit::textChanged, this, [content, nothing](const QString &text) {
        settingsearch::filter(content, text);
        nothing->setVisible(!text.trimmed().isEmpty() && !settingsearch::anyShown(content));
    });
    auto *scroll = new QScrollArea;
    scroll->setWidget(content);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    // Saved as soon as they change.
    connect(m_video, &QComboBox::currentIndexChanged, this, [this] {
        if (m_loading || m_video->currentData().toInt() < 0)
            return;
        const QString format = formatFor(m_video->currentData().toInt());
        mpvconf::setValue("ytdl-format", format);
        if (onVideoFormatChanged)
            onVideoFormatChanged(format);
    });
    connect(m_autoQuality, &QAbstractButton::toggled, this, [this](bool on) {
        if (!m_loading)
            mpvconf::setOption("ghost-auto-quality", on ? QString() : QStringLiteral("no"));
    });
    connect(m_audio, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_loading)
            mpvconf::setOption("ghost-audio", m_audio->currentData().toString());
    });
    connect(m_volume, &QSlider::valueChanged, this, [this](int v) { m_volumeValue->setText(QString::number(v)); });
    connect(m_volume, &QSlider::sliderReleased, this, [this] {
        mpvconf::setValue("volume", QString::number(volumescale::toMpv(m_volume->value()), 'f', 1));
    });
    connect(m_volumeStart, &QComboBox::currentIndexChanged, this, [this] {
        const bool last = m_volumeStart->currentData().toBool();
        m_volume->setVisible(!last);
        m_volumeValue->setVisible(!last);
        if (!m_loading)
            QSettings().setValue("music/startVolume", last ? "last" : "fixed");
    });
    connect(m_window, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("player/window", on);
        if (onPlayerWindowChanged)
            onPlayerWindowChanged(on);
    });
    connect(m_theme, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_loading)
            theme::setKind(*static_cast<QApplication *>(QCoreApplication::instance()),
                           theme::Kind(m_theme->currentData().toInt()));
    });
    connect(m_covers, &QComboBox::currentIndexChanged, this, [this] {
        if (m_loading)
            return;
        QSettings().setValue("look/circleCovers", m_covers->currentData().toBool());
        if (onLookChanged)
            onLookChanged();
    });
    for (ToggleSwitch *toggle : {m_presenceSongs, m_presenceVideos})
        connect(toggle, &QAbstractButton::toggled, this, [this] {
            if (m_loading)
                return;
            QSettings().setValue("presence/songs", m_presenceSongs->isChecked());
            QSettings().setValue("presence/videos", m_presenceVideos->isChecked());
            if (onPresenceChanged)
                onPresenceChanged(m_presenceSongs->isChecked(), m_presenceVideos->isChecked());
        });
    connect(m_volumeNumber, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_loading)
            return;
        QSettings().setValue("look/volumeNumber", on);
        if (onLookChanged)
            onLookChanged();
    });
    WheelGuard::protect(this);
    load();
}

QString SettingsPage::otherName(const QString &value)
{
    // "firefox:C:/.../Profiles/abc.default" -> "Other: abc.default"
    const int colon = value.indexOf(':');
    if (colon < 0 || colon == 1)
        return value;
    return T("Other: ") + QFileInfo(value.mid(colon + 1)).fileName();
}

bool SettingsPage::pickOtherBrowser()
{
    // A browser not listed (Batin, 2026-12-05): its profile folder, the one
    // that holds its cookies. A Firefox build keeps cookies.sqlite in it, a
    // Chromium one Network\Cookies (or Cookies), under the profile or under
    // "User Data\Default".
    const QString folder = QFileDialog::getExistingDirectory(this,
        T("Choose the browser's profile folder (the one with its cookies)"), QDir::homePath());
    if (folder.isEmpty())
        return false;
    QString value;
    const QDir dir(folder);
    if (dir.exists(QStringLiteral("cookies.sqlite")))
        value = QStringLiteral("firefox:") + QDir::toNativeSeparators(folder);
    else if (dir.exists(QStringLiteral("Network/Cookies")) || dir.exists(T("Cookies")) ||
             dir.exists(QStringLiteral("Default/Network/Cookies")))
        value = QStringLiteral("chromium:") + QDir::toNativeSeparators(folder);
    if (value.isEmpty()) {
        ghost::Box::information(this, T("Other browser"),
            T("No cookies were found in that folder.\n\nPick the browser's profile folder: for a Firefox build "
            "the one with cookies.sqlite in it, for a Chrome-like one its \"User Data\" folder. "
            "Or put a cookies.txt next to mpv.exe instead."));
        return false;
    }
    const QSignalBlocker quiet(m_browser);
    int at = m_browser->findData(value);
    if (at < 0) {
        at = m_browser->count() - 1;   // before "Other browser..."
        m_browser->insertItem(at, otherName(value), value);
    }
    m_browser->setCurrentIndex(at);
    return true;
}

void SettingsPage::showSignInGuide()
{
    load();   // the browsers as they are now, also when opened from a note
    QList<QPair<QString, QString>> browsers;
    for (int i = 0; i < m_browser->count(); ++i)
        if (const QString value = m_browser->itemData(i).toString(); !value.isEmpty() && value != QLatin1String("?other"))
            browsers << qMakePair(m_browser->itemText(i), value);
    SignInGuide guide(browsers, mpvconf::option("ghost-cookies-browser"), [this](const QString &value) {
        // The guide has said what this does: not asked a second time.
        const bool was = m_loading;
        m_loading = true;
        if (const int at = m_browser->findData(value); at >= 0 && !value.isEmpty())
            m_browser->setCurrentIndex(at);
        m_lastBrowser = m_browser->currentIndex();
        m_cookiesBrowser->setEnabled(true);
        m_cookiesBrowser->setChecked(!value.isEmpty());
        m_loading = was;
        saveCookiesBrowser();
    }, window());
    guide.exec();
}

void SettingsPage::saveCookiesBrowser()
{
    const QString browser = m_cookiesBrowser->isChecked() ? m_browser->currentData().toString() : QString();
    mpvconf::setOption("ghost-cookies-browser", browser);
    if (onCookiesBrowserChanged)
        onCookiesBrowserChanged(browser);
}

void SettingsPage::load()
{
    m_loading = true;
    m_tips->setChecked(QSettings().value("hints/on", true).toBool());
    {
        const QString before = updates::previousVersion();
        m_goBackRow->setVisible(!before.isEmpty());
        m_goBack->setText(T("Go back to %1").arg(before));
    }
    {
        // The sheet's own close button turns it off too (1.7.9).
        const QSignalBlocker quiet(m_recommended);
        m_recommended->setChecked(QSettings().value("recommended/shown", true).toBool());
    }
    for (auto [s, key] : {std::pair{m_sbOn, "sponsorblock/on"}, std::pair{m_sbMore, "sponsorblock/more"},
                          std::pair{m_sbMusic, "sponsorblock/music"}}) {
        const QSignalBlocker quiet(s);
        s->setChecked(QSettings().value(key, false).toBool());
    }
    const QFileInfo jar(QFileInfo(mpvconf::path()).absolutePath() + QStringLiteral("/cookies.txt"));
    m_cookiesFile->setText(jar.exists()
        ? T("Found, saved %1. mpv says so when it expires.")
              .arg(QLocale().toString(jar.lastModified().date(), QLocale::ShortFormat))
        : T("None yet. Most songs play without it."));
    // The browsers as found now; one saved but no longer found stays listed.
    const QString chosen = mpvconf::option("ghost-cookies-browser");
    m_browser->clear();
    for (const Browser &b : findBrowsers())
        m_browser->addItem(b.name, b.value);
    if (!chosen.isEmpty() && m_browser->findData(chosen) < 0)
        m_browser->addItem(otherName(chosen), chosen);
    // Any other browser: its profile folder, picked by hand.
    m_browser->addItem(T("Other browser..."), QStringLiteral("?other"));
    m_browser->setCurrentIndex(chosen.isEmpty() ? 0 : m_browser->findData(chosen));
    m_lastBrowser = m_browser->currentIndex();
    m_cookiesBrowser->setChecked(!chosen.isEmpty());
    m_cookiesBrowser->setEnabled(!m_browser->currentData().toString().isEmpty() || !chosen.isEmpty());
    // A format written by hand, not one of ours, is shown as such and left
    // alone until another is picked.
    const QString format = mpvconf::value("ytdl-format");
    const QRegularExpressionMatch cap = QRegularExpression(QStringLiteral(R"(^bestvideo\[height<=(\d+)\]\+bestaudio/best$)")).match(format);
    int index = -1;
    if (format.isEmpty() || format == formatFor(0))
        index = format.isEmpty() ? m_video->findData(1080) : 0;
    else if (cap.hasMatch())
        index = m_video->findData(cap.captured(1).toInt());
    const int custom = m_video->findData(-1);
    if (index < 0) {
        if (custom < 0)
            m_video->addItem(T("Custom (set in mpv.conf)"), -1);
        index = m_video->findData(-1);
    } else if (custom >= 0) {
        m_video->removeItem(custom);
    }
    m_video->setCurrentIndex(index);
    m_autoQuality->setChecked(mpvconf::option("ghost-auto-quality") != "no");
    m_audio->setCurrentIndex(qMax(0, m_audio->findData(mpvconf::option("ghost-audio"))));
    bool ok = false;
    const double volume = mpvconf::value("volume").toDouble(&ok);
    m_louder->setChecked(volumescale::louder());
    m_volume->setMaximum(volumescale::most());
    m_volume->setValue(ok ? qRound(volumescale::toBar(volume)) : 100);
    m_volumeValue->setText(QString::number(m_volume->value()));
    const bool lastVolume = startvolume::keepsLast();
    m_volumeStart->setCurrentIndex(lastVolume ? 0 : 1);
    m_volume->setVisible(!lastVolume);
    m_volumeValue->setVisible(!lastVolume);
    QSettings settings;
    m_window->setChecked(settings.value("player/window", false).toBool());
    m_embedVideo->setChecked(settings.value("player/embedVideo", true).toBool());
    m_theme->setCurrentIndex(qMax(0, m_theme->findData(int(theme::kind()))));
    m_covers->setCurrentIndex(settings.value("look/circleCovers").toBool() ? 1 : 0);
    m_cardSize->setCurrentIndex(qBound(0, settings.value("youtube/cardSize", 1).toInt(), 2));
    m_volumeNumber->setChecked(settings.value("look/volumeNumber", false).toBool());
    m_presenceSongs->setChecked(settings.value("presence/songs", true).toBool());
    m_history->setChecked(settings.value("history/keep", true).toBool());
    m_resume->setChecked(settings.value("playback/resume", true).toBool());
    m_autoplay->setChecked(settings.value("playback/autoplay", true).toBool());
    m_normalize->setChecked(settings.value("playback/normalize", true).toBool());
    m_skipSilence->setChecked(settings.value("playback/skipSilence", false).toBool());
    fillAudioDevices();
    m_eqOn->setChecked(equalizer::enabled());
    m_eqPanel->setVisible(equalizer::enabled());
    showEqualizer();
    m_searchMiddle->setChecked(QSettings().value("search/middle", false).toBool());
    m_usage->setCurrentIndex(qMax(0, m_usage->findData(QSettings().value("look/usage", "both").toString())));
    m_island->setChecked(QSettings().value("look/island", true).toBool());
    // On unless turned off (Batin, 2026-12-18: back on Home, the video goes on in the corner).
    m_miniOnLeave->setChecked(QSettings().value("video/miniOnLeave", true).toBool());
    m_instantPlay->setChecked(QSettings().value("video/instantPlay", false).toBool());
    m_singleClick->setChecked(QSettings().value("youtube/singleClick", true).toBool());
    m_rememberTabs->setChecked(QSettings().value("youtube/rememberTabs", true).toBool());
    m_collapsedTabs->setChecked(QSettings().value("youtube/collapsedTabs", false).toBool());
    m_layoutSwitch->setCurrentIndex(qMax(0, m_layoutSwitch->findData(QSettings().value("look/layoutSwitch", "ghost").toString())));
    m_region->setCurrentIndex(qMax(0, m_region->findData(QSettings().value("search/region").toString().toUpper())));
    m_startup->setChecked(QSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                                    QSettings::NativeFormat).contains(QStringLiteral("Ghost Engine")));
    m_presenceVideos->setChecked(settings.value("presence/videos", true).toBool());
    m_shareName->setChecked(settings.value("share/showName", true).toBool());
    m_offlineQuality->setCurrentIndex(qMax(0, m_offlineQuality->findData(settings.value("offline/quality").toString())));
    m_zoom->setZoom(theme::zoom());
    // The level whose three values mpv.conf has; values set by hand show as such.
    int memory = -1;
    for (int i = 0; i < performance::kLevels; ++i) {
        const performance::Level &l = performance::level(i);
        if (mpvconf::value("demuxer-max-bytes") == QLatin1String(l.ahead) &&
            mpvconf::value("demuxer-max-back-bytes") == QLatin1String(l.back) &&
            mpvconf::value("demuxer-readahead-secs") == QString::number(l.aheadSecs))
            memory = i;
    }
    const int customMemory = m_memory->findData(-1);
    if (memory < 0 && customMemory < 0)
        m_memory->addItem(T("Custom (set in mpv.conf)"), -1);
    else if (memory >= 0 && customMemory >= 0)
        m_memory->removeItem(customMemory);
    m_memory->setCurrentIndex(m_memory->findData(memory));
    m_memoryNow->setText(memoryUsage ? memoryUsage() : QString());
    m_offlineUsed->setText(downloadsSummary ? downloadsSummary() : QString());
    // The downloaded lists, built again each time the page is shown.
    QLayout *rows = m_listsBox->layout();
    while (QLayoutItem *item = rows->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QList<DownloadedList> lists = downloadedLists ? downloadedLists() : QList<DownloadedList>();
    for (const DownloadedList &l : lists) {
        auto *row = new QWidget;
        row->setObjectName("downloadRow");
        row->setAttribute(Qt::WA_StyledBackground);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(10, 6, 10, 6);
        line->setSpacing(12);
        auto *cover = new QLabel;
        cover->setFixedSize(36, 36);
        cover->setPixmap(l.cover);
        auto *name = new QLabel(l.name);
        name->setObjectName("settingName");
        QString detail = QStringLiteral("%1 %2 · %3 MB").arg(l.songs).arg(T(l.songs == 1 ? "song" : "songs"))
                             .arg(double(l.bytes) / (1024 * 1024), 0, 'f', 1);
        if (l.toGo > 0)
            detail += T(" · downloading, %1 to go").arg(l.toGo);
        auto *size = new QLabel(detail);
        size->setObjectName("statLabel");
        auto *words = new QVBoxLayout;
        words->setSpacing(0);
        words->addWidget(name);
        words->addWidget(size);
        auto *drop = new QPushButton(QString(QChar(0xE711)));   // a cross
        drop->setObjectName("glyph");
        drop->setToolTip(T("Remove this list's download"));
        drop->setCursor(Qt::PointingHandCursor);
        const QString path = l.path, listName = l.name;
        connect(drop, &QPushButton::clicked, this, [this, path, listName] {
            if (ghost::Box::question(this, T("Remove download"),
                    T("Remove the downloaded songs of \"%1\"?").arg(listName)) != QMessageBox::Yes)
                return;
            if (onRemoveListDownload)
                onRemoveListDownload(path);
            load();
        });
        line->addWidget(cover);
        line->addLayout(words, 1);
        line->addWidget(drop);
        rows->addWidget(row);
    }
    m_listsBox->setVisible(!lists.isEmpty());
    m_confPath->setText(T("Playback settings are kept in %1, and updates keep them.")
                            .arg(QDir::toNativeSeparators(mpvconf::path())));
    m_loading = false;
}

void SettingsPage::openAgain()
{
    // Opened again once this one is gone: a plain second start would only
    // bring this one to the front and leave ("--relaunch" waits).
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--relaunch")},
                            QFileInfo(QCoreApplication::applicationFilePath()).absolutePath());
    if (onQuit)
        onQuit();
    else
        qApp->quit();
}

void SettingsPage::search(const QString &words)
{
    m_find->setText(words);
}

void SettingsPage::showZoom(qreal zoom)
{
    m_zoom->setZoom(zoom);
}

void SettingsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_memoryTimer->start();   // the figures, only while they can be seen
}

void SettingsPage::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_memoryTimer->stop();
}

void SettingsPage::setPrivate(bool on)
{
    if (!m_private || m_private->isChecked() == on)
        return;
    const bool was = m_loading;
    m_loading = true;
    m_private->setChecked(on);
    m_loading = was;
}

void SettingsPage::showEqualizer()
{
    // The sliders and the preset as kept, without telling anyone.
    const bool was = m_loading;
    m_loading = true;
    const QVector<int> gains = equalizer::gains();
    for (int i = 0; i < m_eqSliders.size(); ++i)
        m_eqSliders[i]->setValue(gains.value(i));
    const QString preset = equalizer::presetFor(gains);
    m_eqPreset->setCurrentText(preset.isEmpty() ? T("Custom") : preset);
    m_loading = was;
}

QWidget *SettingsPage::buildBackup()
{
    // Your lists, history, pictures and settings in one zip, to keep or to
    // bring to another PC (Batin, 2026-12-05). Nothing is sent anywhere.
    QVBoxLayout *rows;
    auto *backupCard = card(T("Backup"), rows);
    auto *make = new QPushButton(T("Back up..."));
    make->setCursor(Qt::PointingHandCursor);
    connect(make, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, T("Back up Ghost Engine"), backup::suggestedPath(),
                                                          "Zip (*.zip)");
        if (path.isEmpty())
            return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QString error;
        const bool ok = backup::create(path, &error);
        QApplication::restoreOverrideCursor();
        if (!ok) {
            ghost::Box::warning(this, T("Back up"), error);
            return;
        }
        ghost::Box box(QMessageBox::Information, T("Back up"),
                        T("Backed up to %1.").arg(QDir::toNativeSeparators(path)), QMessageBox::Ok, this);
        QPushButton *show = box.addButton(T("Show in folder"), QMessageBox::ActionRole);
        box.exec();
        if (box.clickedButton() == show)
            QProcess::startDetached(QStringLiteral("explorer.exe"),
                                    {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
    });
    addRow(rows, T("Back up your library"),
           T("Your lists, listening history, profile pictures, playlist covers and settings, in one zip. "
           "Songs kept for offline and your YouTube sign-in stay out."),
           make);
    auto *bring = new QPushButton(T("Restore..."));
    bring->setCursor(Qt::PointingHandCursor);
    connect(bring, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, T("Restore a backup"), QFileInfo(backup::suggestedPath()).absolutePath(), T("Ghost Engine backup (*.zip)"));
        if (path.isEmpty())
            return;
        if (ghost::Box::question(this, T("Restore"),
                                  T("Put the backup's lists, history, pictures and settings in place? Lists with the same "
                                  "name are replaced; the others stay. What you have now is backed up first, and "
                                  "Ghost Engine opens again after."),
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QString error, saved;
        const bool ok = backup::restore(path, &error, &saved);
        QApplication::restoreOverrideCursor();
        if (!ok) {
            ghost::Box::warning(this, T("Restore"), error);
            return;
        }
        ghost::Box::information(this, T("Restore"),
                                 T("Restored. What you had before is in %1.\n\nGhost Engine opens again now.")
                                     .arg(QDir::toNativeSeparators(saved)));
        openAgain();
    });
    addRow(rows, T("Restore a backup"), T("From a zip made here, on this PC or another."), bring);
    return backupCard;
}

void SettingsPage::fillAudioDevices()
{
    // Asked again each time Settings loads: a headset plugged in since shows.
    const QSignalBlocker quiet(m_audioDevice);
    m_audioDevice->clear();
    m_audioDevice->addItem(T("System default"), QString());
    const QString wanted = QSettings().value("playback/audioDevice").toString();
    bool found = wanted.isEmpty();
    for (const audiodevices::Device &d : audiodevices::list()) {
        m_audioDevice->addItem(d.label, d.mpvName);
        found = found || d.mpvName == wanted;
    }
    if (!found)   // picked before, not plugged in now: kept, and said so
        m_audioDevice->addItem(T("Your device (not connected)"), wanted);
    m_audioDevice->setCurrentIndex(qMax(0, m_audioDevice->findData(wanted)));
}
