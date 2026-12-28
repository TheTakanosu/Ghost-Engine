#include "lang.h"

#include <QCoreApplication>
#include <QDate>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSettings>
#include <QTranslator>

namespace {

QHash<QString, QString> g_words;
QString g_code = QStringLiteral("en");

// Qt's own words: Cancel, and the Copy and Paste of a box's right click.
class QtWords : public QTranslator {
public:
    using QTranslator::QTranslator;
    bool isEmpty() const override { return false; }
    QString translate(const char *, const char *english, const char *, int) const override
    {
        return g_words.value(QString::fromUtf8(english));
    }
};

} // namespace

namespace lang {

QString chosen()
{
    QSettings settings;
    const QString saved = settings.value("look/language").toString();
    if (!saved.isEmpty())
        return saved;
    // Who used it before keeps the English they know; someone new gets the
    // language Windows is in. Written down once, so an update never turns it.
    const bool before = settings.contains("window/geometry");
    const QStringList windows = QLocale::system().uiLanguages();
    const bool turkish = !windows.isEmpty() && windows.first().startsWith(QLatin1String("tr"), Qt::CaseInsensitive);
    const QString code = !before && turkish ? QStringLiteral("tr") : QStringLiteral("en");
    settings.setValue("look/language", code);
    return code;
}

void choose(const QString &code)
{
    QSettings().setValue("look/language", code);
}

void load()
{
    g_code = chosen();
    g_words.clear();
    QFile file(QStringLiteral(":/lang/%1.json").arg(g_code));
    if (g_code == QLatin1String("en") || !file.open(QIODevice::ReadOnly))
        return;
    // Dates in its way too: 29.12.2026.
    QLocale::setDefault(QLocale(QLocale::Turkish, QLocale::Turkey));
    const QJsonObject words = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = words.begin(); it != words.end(); ++it)
        g_words.insert(it.key(), it.value().toString());
    QCoreApplication::installTranslator(new QtWords(QCoreApplication::instance()));
}

bool turkish() { return g_code == QLatin1String("tr"); }

QString fromYouTube(const QString &text)
{
    if (!turkish() || text.isEmpty())
        return text;
    QString out = text;
    const auto figure = [](QString number, const QString &unit) {
        // 1.26M is 1,26 Mn; 23,726 is 23.726.
        if (unit.isEmpty())
            return number.replace(QLatin1Char(','), QLatin1Char('.'));
        number.replace(QLatin1Char('.'), QLatin1Char(','));
        return number + (unit == QLatin1String("K") ? QStringLiteral(" B") : unit == QLatin1String("M") ? QStringLiteral(" Mn") : QStringLiteral(" Mr"));
    };
    static const QRegularExpression alone(QStringLiteral(R"(^([\d.,]+)([KMB]?)$)"));
    if (const auto m = alone.match(text); m.hasMatch())
        return figure(m.captured(1), m.captured(2));
    static const QHash<QString, QString> things{
        {"view", QStringLiteral("görüntüleme")}, {"subscriber", QStringLiteral("abone")}, {"follower", QStringLiteral("takipçi")},
        {"monthly audience", QStringLiteral("aylık dinleyici")}, {"monthly listener", QStringLiteral("aylık dinleyici")},
        {"video", QStringLiteral("video")}, {"song", QStringLiteral("şarkı")}, {"track", QStringLiteral("parça")}, {"watching now", QStringLiteral("kişi izliyor")},
        {"watching", QStringLiteral("kişi izliyor")}, {"play", QStringLiteral("çalma")}};
    static const QRegularExpression count(QStringLiteral(
        R"(([\d.,]*\d)\s?([KMB]?)\s+(view|subscriber|follower|monthly audience|monthly listener|video|song|track|watching now|watching|play)s?\b)"));
    // On from what was just written, never over it again: "27 video" is the
    // Turkish too, and "1,5 B video" would read as billions.
    for (auto m = count.match(out); m.hasMatch();) {
        const QString said = figure(m.captured(1), m.captured(2)) + QLatin1Char(' ') + things.value(m.captured(3));
        const qsizetype at = m.capturedStart();
        out.replace(at, m.capturedLength(), said);
        m = count.match(out, at + said.size());
    }
    static const QRegularExpression ago(QStringLiteral(
        R"((Streamed |Premiered )?(\d+)\s*(second|minute|min|hour|day|week|month|mo|year|s|m|h|d|w|y)s?\s+ago)"));
    for (auto m = ago.match(out); m.hasMatch(); m = ago.match(out)) {   // no "ago" is left in it
        const QString u = m.captured(3);
        const QString unit = u == QLatin1String("month") || u == QLatin1String("mo") ? QStringLiteral("ay")
            : u.startsWith(QLatin1Char('s')) ? QStringLiteral("saniye") : u.startsWith(QLatin1Char('m')) ? QStringLiteral("dakika")
            : u.startsWith(QLatin1Char('h')) ? QStringLiteral("saat") : u.startsWith(QLatin1Char('d')) ? QStringLiteral("gün")
            : u.startsWith(QLatin1Char('w')) ? QStringLiteral("hafta") : QStringLiteral("yıl");
        out.replace(m.capturedStart(), m.capturedLength(),
                    m.captured(2) + QLatin1Char(' ') + unit + QStringLiteral(" önce") + (m.captured(1).isEmpty() ? QString() : QStringLiteral(" yayınlandı")));
    }
    // A stream's: "Started streaming 4 hours ago", or "on Dec 28, 2026".
    static const QRegularExpression began(QStringLiteral(R"(Started streaming (?:on ([A-Z][a-z]{2} \d{1,2}, \d{4}))?)"));
    if (const auto m = began.match(out); m.hasMatch()) {
        const QDate day = QLocale(QLocale::English).toDate(m.captured(1), QStringLiteral("MMM d, yyyy"));
        if (day.isValid() || m.captured(1).isEmpty())
            out.replace(m.capturedStart(), m.capturedLength(), QStringLiteral("Yayın başlangıcı: ") +
                        (day.isValid() ? QLocale(QLocale::Turkish).toString(day, QStringLiteral("d MMM yyyy")) : QString()));
    }
    static const QRegularExpression joined(QStringLiteral(R"(Joined ([A-Z][a-z]{2} \d{1,2}, \d{4}))"));
    if (const auto m = joined.match(out); m.hasMatch())
        if (const QDate day = QLocale(QLocale::English).toDate(m.captured(1), QStringLiteral("MMM d, yyyy")); day.isValid())
            out.replace(m.capturedStart(), m.capturedLength(), QLocale(QLocale::Turkish).toString(day, QStringLiteral("d MMM yyyy")) + QStringLiteral(" tarihinde katıldı"));
    out.replace(QLatin1String("(edited)"), QStringLiteral("(düzenlendi)"));
    out.replace(QLatin1String("No views"), QStringLiteral("Görüntüleme yok"));
    if (out.endsWith(QLatin1String("today")))
        out.replace(out.size() - 5, 5, QStringLiteral("bugün"));
    return out;
}

} // namespace lang

QString T(const QString &english)
{
    // "page|Following": the same English word where Turkish has another.
    const auto plain = [&english] { return english.startsWith(QLatin1String("page|")) ? english.mid(5) : english; };
    return g_words.isEmpty() ? plain() : g_words.value(english, plain());
}

QString T(const char *english)
{
    return T(QString::fromUtf8(english));
}
