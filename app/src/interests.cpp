#include "interests.h"
#include "episodes.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kFade = 30;        // days for a channel or a subject to count half
constexpr int kVideosMax = 4000, kWordsMax = 2500, kSeenMax = 3000;
constexpr qint64 kDay = 86400;

QString dataPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/interests.json");
}

QString channelKey(QString name)
{
    name = name.trimmed().toLower();
    if (name.endsWith(QLatin1String(" - topic")))
        name.chop(8);
    return name;
}

// What a video adds: a long one more than a short one, not by its length.
double worth(double minutes) { return std::log2(1 + qMax(0.0, minutes)); }

// "1.6M views" in views; 0 when it says none.
double viewsIn(const QString &extra)
{
    static const QRegularExpression count(QStringLiteral(R"(([\d.,]+)\s*([KMB]?)\s*views)"));
    const auto m = count.match(extra);
    if (!m.hasMatch())
        return 0;
    double n = m.captured(1).remove(QLatin1Char(',')).toDouble();
    const QString unit = m.captured(2);
    return n * (unit == QLatin1String("K") ? 1e3 : unit == QLatin1String("M") ? 1e6 : unit == QLatin1String("B") ? 1e9 : 1);
}

} // namespace

int daysOld(const QString &extra)
{
    static const QRegularExpression ago(QStringLiteral(R"((\d+)\s*(second|minute|min|hour|day|week|month|mo|year|s|m|h|d|w|y)[a-z]*\s+ago)"),
                                        QRegularExpression::CaseInsensitiveOption);
    const auto m = ago.match(extra);
    if (!m.hasMatch())
        return -1;
    const int n = m.captured(1).toInt();
    const QString unit = m.captured(2).toLower();
    if (unit == QLatin1String("day") || unit == QLatin1String("d")) return n;
    if (unit.startsWith(QLatin1Char('w'))) return n * 7;
    if (unit == QLatin1String("month") || unit == QLatin1String("mo")) return n * 30;
    if (unit.startsWith(QLatin1Char('y'))) return n * 365;
    return 0;
}

double Interests::now(const Weight &weight, double halfDays)
{
    const double days = (QDateTime::currentSecsSinceEpoch() - weight.at) / double(kDay);
    return weight.w * std::pow(0.5, qMax(0.0, days) / halfDays);
}

void Interests::add(Weight &weight, double by, double halfDays)
{
    weight.w = now(weight, halfDays) + by;
    weight.at = QDateTime::currentSecsSinceEpoch();
}

QStringList Interests::words(const QString &title)
{
    // Its subject words: no numbers, no filler ("full", "bölüm", "official").
    static const QSet<QString> filler = {
        "the", "and", "for", "with", "you", "your", "this", "that", "from", "are", "was", "his", "her", "our", "all", "how", "why",
        "what", "when", "who", "not", "can", "has", "have", "its", "just", "one", "new", "out", "get", "got", "into", "feat", "ft",
        "official", "video", "videos", "full", "part", "episode", "live", "hd", "fps", "best", "most", "ever", "day", "days",
        "bir", "ile", "icin", "için", "çok", "ama", "gibi", "daha", "kadar", "ben", "sen", "biz", "nasıl", "neden", "bölüm", "bolum",
        "kısım", "izle", "tek", "parça", "yeni", "oldu", "olan", "und", "der", "die", "das", "ein", "eine", "mit", "les", "des", "une",
        "los", "las", "del", "por", "para", "con", "que", "com", "não", "uma",
    };
    QStringList out;
    QString word;
    const QString text = title.toLower() + QLatin1Char(' ');
    for (const QChar c : text) {
        if (c.isLetter()) {
            word += c;
            continue;
        }
        if (word.size() >= 3 && !filler.contains(word) && !out.contains(word))
            out << word;
        word.clear();
    }
    return out;
}

Interests::Interests()
{
    QFile file(dataPath());
    if (file.open(QIODevice::ReadOnly))
        m_data = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject videos = m_data.value("videos").toObject();
    for (auto it = videos.begin(); it != videos.end(); ++it) {
        const QJsonObject o = it->toObject();
        m_videos.insert(it.key(), {it.key(), o.value("t").toString(), o.value("c").toString(), o.value("ci").toString(),
                                   o.value("len").toInt(), o.value("min").toDouble(), qint64(o.value("at").toDouble())});
    }
    const auto weights = [this](const char *name, QHash<QString, Weight> &into) {
        const QJsonObject all = m_data.value(QLatin1String(name)).toObject();
        for (auto it = all.begin(); it != all.end(); ++it) {
            const QJsonArray pair = it->toArray();
            into.insert(it.key(), {pair.at(0).toDouble(), qint64(pair.at(1).toDouble())});
        }
    };
    weights("channels", m_channels);
    weights("words", m_words);
    const QJsonObject seen = m_data.value("seen").toObject();
    for (auto it = seen.begin(); it != seen.end(); ++it)
        m_seen.insert(it.key(), {it->toArray().at(0).toInt(), qint64(it->toArray().at(1).toDouble())});
    m_save.setSingleShot(true);
    m_save.setInterval(4000);
    QObject::connect(&m_save, &QTimer::timeout, &m_save, [this] { save(); });
}

Interests::~Interests()
{
    if (m_save.isActive())
        save();
}

void Interests::saveSoon()
{
    if (!m_save.isActive())
        m_save.start();
}

void Interests::save()
{
    m_save.stop();
    // The faintest go when there are too many.
    const auto trim = [](QHash<QString, Weight> &all, int most) {
        if (all.size() <= most)
            return;
        QList<QPair<double, QString>> order;
        for (auto it = all.cbegin(); it != all.cend(); ++it)
            order.append({now(it.value(), kFade), it.key()});
        std::sort(order.begin(), order.end());
        for (int i = 0; i < order.size() - most * 9 / 10; ++i)
            all.remove(order[i].second);
    };
    trim(m_words, kWordsMax);
    trim(m_channels, kWordsMax);
    if (m_videos.size() > kVideosMax) {
        QList<QPair<qint64, QString>> order;
        for (const Video &v : std::as_const(m_videos))
            order.append({v.at, v.id});
        std::sort(order.begin(), order.end());
        for (int i = 0; i < order.size() - kVideosMax * 9 / 10; ++i)
            m_videos.remove(order[i].second);
    }
    const qint64 old = QDateTime::currentSecsSinceEpoch() - 21 * kDay;
    for (auto it = m_seen.begin(); it != m_seen.end();)
        it = it->at < old && it->times < 90 ? m_seen.erase(it) : std::next(it);
    while (m_seen.size() > kSeenMax)
        m_seen.erase(m_seen.begin());

    QJsonObject videos, seen;
    for (const Video &v : std::as_const(m_videos)) {
        QJsonObject o{{"t", v.title}, {"c", v.channel}, {"min", qRound(v.minutes * 100) / 100.0}, {"at", double(v.at)}};
        if (!v.channelId.isEmpty())
            o["ci"] = v.channelId;
        if (v.length > 0)
            o["len"] = v.length;
        videos[v.id] = o;
    }
    const auto weights = [](const QHash<QString, Weight> &all) {
        QJsonObject out;
        for (auto it = all.cbegin(); it != all.cend(); ++it)
            out[it.key()] = QJsonArray{qRound(it->w * 1000) / 1000.0, double(it->at)};
        return out;
    };
    for (auto it = m_seen.cbegin(); it != m_seen.cend(); ++it)
        seen[it.key()] = QJsonArray{it->times, double(it->at)};
    m_data["videos"] = videos;
    m_data["channels"] = weights(m_channels);
    m_data["words"] = weights(m_words);
    m_data["seen"] = seen;
    QDir().mkpath(QFileInfo(dataPath()).absolutePath());
    QSaveFile file(dataPath());
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(m_data).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void Interests::learn(const QString &title, const QString &channel, double gain)
{
    if (const QString key = channelKey(channel); !key.isEmpty())
        add(m_channels[key], gain, kFade);
    const QStringList all = words(title);
    for (const QString &word : all)
        add(m_words[word], gain / std::sqrt(double(all.size())), kFade);
}

void Interests::watched(const Video &video, double seconds)
{
    if (video.id.isEmpty() || seconds <= 0)
        return;
    Video &v = m_videos[video.id];
    const double before = v.minutes;
    v.id = video.id;
    if (!video.title.isEmpty())
        v.title = video.title;
    if (!video.channel.isEmpty())
        v.channel = video.channel;
    if (!video.channelId.isEmpty())
        v.channelId = video.channelId;
    if (video.length > 0)
        v.length = video.length;
    v.minutes += seconds / 60;
    v.at = QDateTime::currentSecsSinceEpoch();
    if (before < 2 && v.minutes >= 2)
        ++m_version;
    // The first minute teaches nothing: opened, looked at, left.
    const double gain = worth(v.minutes - 1) - worth(before - 1);
    if (gain > 0)
        learn(v.title, v.channel, gain);
    m_seen.remove(video.id);
    saveSoon();
}

void Interests::setPast(const QList<Video> &videos)
{
    for (const Video &v : videos) {
        if (v.id.isEmpty() || m_videos.contains(v.id))
            continue;
        m_videos.insert(v.id, v);
        const double gain = worth(v.minutes - 1);
        if (gain <= 0)
            continue;
        // As it had faded to by now.
        const double days = (QDateTime::currentSecsSinceEpoch() - v.at) / double(kDay);
        learn(v.title, v.channel, gain * std::pow(0.5, qMax(0.0, days) / kFade));
    }
    m_data["past"] = true;
    save();
}

void Interests::shown(const QStringList &ids)
{
    const qint64 at = QDateTime::currentSecsSinceEpoch();
    for (const QString &id : ids) {
        Seen &s = m_seen[id];
        if (s.times > 0 && at - s.at < 3 * 3600)
            continue;   // the same sitting
        ++s.times;
        s.at = at;
    }
    saveSoon();
}

void Interests::opened(const QString &id)
{
    if (m_seen.remove(id))
        saveSoon();
}

void Interests::notInterested(const ytmusic::Item &item)
{
    m_seen[item.id] = {99, QDateTime::currentSecsSinceEpoch()};
    for (const QString &word : words(item.title))
        if (auto it = m_words.find(word); it != m_words.end())
            add(*it, -0.5 * now(*it, kFade), kFade);
    if (auto it = m_channels.find(channelKey(item.artist)); it != m_channels.end())
        add(*it, -0.3 * now(*it, kFade), kFade);
    saveSoon();
}

void Interests::forget(const QString &id)
{
    const Video v = m_videos.take(id);
    if (v.id.isEmpty())
        return;
    // What it taught, as much of it as is left.
    const double days = (QDateTime::currentSecsSinceEpoch() - v.at) / double(kDay);
    const double gain = qMax(0.0, worth(v.minutes - 1)) * std::pow(0.5, qMax(0.0, days) / kFade);
    const auto less = [](QHash<QString, Weight> &all, const QString &key, double by) {
        const auto it = all.find(key);
        if (it == all.end())
            return;
        add(*it, -by, kFade);
        if (it->w < 0.02)
            all.erase(it);
    };
    less(m_channels, channelKey(v.channel), gain);
    const QStringList all = words(v.title);
    for (const QString &word : all)
        less(m_words, word, gain / std::sqrt(double(all.size())));
    save();
}

void Interests::clear()
{
    m_videos.clear();
    m_channels.clear();
    m_words.clear();
    m_seen.clear();
    ++m_version;
    m_data = QJsonObject{{"past", true}};   // cleared: not read again from what is left elsewhere
    save();
}

double Interests::channel(const QString &name) const
{
    const auto it = m_channels.constFind(channelKey(name));
    if (it == m_channels.cend())
        return 0;
    const double w = now(*it, kFade);
    return w / (w + 4);
}

QStringList Interests::topChannels(int count) const
{
    QHash<QString, QString> names;   // as written on the video last watched of it
    QHash<QString, qint64> at;
    for (const Video &v : m_videos)
        if (const QString key = channelKey(v.channel); !key.isEmpty() && v.at >= at.value(key)) {
            at[key] = v.at;
            names[key] = v.channel.trimmed();
        }
    QList<QPair<double, QString>> order;
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        order.append({channel(it.key()), it.value()});
    std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    QStringList out;
    for (const auto &one : std::as_const(order))
        if (out.size() < count && one.first > 0.05)
            out << one.second;
    return out;
}

QStringList Interests::seeds(int count) const
{
    struct One { QString id, group; int episode; double late, long_; };
    QList<One> all;
    const qint64 at = QDateTime::currentSecsSinceEpoch();
    const QStringList disliked = QSettings().value("youtube/disliked").toStringList();
    const QStringList liked = QSettings().value("youtube/liked").toStringList();
    QHash<QString, QPair<int, QString>> latest;   // a series, its last episode
    for (const Video &v : m_videos) {
        if (v.minutes < 1.5 || disliked.contains(v.id))
            continue;
        const double days = qMax(0.0, (at - v.at) / double(kDay));
        const double much = worth(v.minutes) * (liked.contains(v.id) ? 1.5 : 1.0);
        const Episode e = episodeIn(v.title);
        const QString channel = channelKey(v.channel);
        all.append({v.id, e.number > 0 ? e.series : channel.isEmpty() ? v.id : channel, e.number,
                    much * std::pow(0.5, days / 5), much * std::pow(0.5, days / 60)});
        if (e.number > latest.value(e.series).first)
            latest[e.series] = {e.number, v.id};
    }
    const auto ranked = [&all](bool late) {
        QList<One> order = all;
        std::sort(order.begin(), order.end(), [late](const One &a, const One &b) { return late ? a.late > b.late : a.long_ > b.long_; });
        return order;
    };
    const QList<One> late = ranked(true), older = ranked(false);
    QStringList out;
    // First one of each group, then whatever is left.
    for (const bool strict : {true, false}) {
        QSet<QString> groups;
        int i = 0, j = 0;
        const auto next = [&](const QList<One> &from, int &k) {
            for (; k < from.size(); ++k) {
                const One &o = from[k];
                const QString id = strict && o.episode > 0 ? latest.value(o.group).second : o.id;
                if (out.contains(id) || (strict && groups.contains(o.group)))
                    continue;
                groups.insert(o.group);
                out << id;
                ++k;
                return;
            }
        };
        while (out.size() < count && (i < late.size() || j < older.size())) {
            next(late, i);
            next(late, i);
            next(older, j);
        }
    }
    return out.mid(0, count);
}

double Interests::score(const ytmusic::Item &item) const
{
    double s = 1.2 * channel(item.artist);
    const QStringList all = words(item.title);
    double about = 0;
    for (const QString &word : all)
        if (const auto it = m_words.constFind(word); it != m_words.cend()) {
            const double w = now(*it, kFade);
            about += w / (w + 3);
        }
    if (!all.isEmpty())
        s += qMin(1.0, 1.3 * about / std::sqrt(double(all.size())));
    if (const int days = daysOld(item.extra); days >= 0)
        s += days <= 2 ? 0.35 : days <= 14 ? 0.2 : days <= 90 ? 0.05 : days > 5 * 365 ? -0.1 : 0;
    if (const double views = viewsIn(item.extra); views > 0)
        s += qBound(-0.2, (std::log10(views) - 4.5) * 0.12, 0.3);
    // Shown before and passed over: less each time, and not a fourth. It took
    // five sittings, and Home was the same page for two days (Batin,
    // 2026-12-25).
    if (const auto seen = m_seen.constFind(item.id); seen != m_seen.cend())
        s -= seen->times >= 3 ? 10 : seen->times == 2 ? 1.4 : 0.6;
    return s;
}

// -- subjects ---------------------------------------------------------------------

QStringList Interests::topics()
{
    return {"Gaming", "Music", "Series", "Movies", "Comedy", "Football", "Technology", "Documentaries", "Cooking", "Cars", "News", "Podcasts"};
}

QString Interests::topicQuery(const QString &topic)
{
    // In the language of the country searched for: "gaming" in Turkey found
    // the world's, "oyun" finds Turkey's.
    static const QHash<QString, QStringList> said = {
        {"tr", {"oyun", "yeni klip %1", "dizi", "yerli film full izle", "komik skeç", "süper lig maç özeti", "teknoloji", "belgesel türkçe", "yemek tarifi", "araba inceleme", "son dakika haber", "podcast türkçe"}},
        {"de", {"gaming deutsch", "musik", "serie folge deutsch", "ganzer film deutsch", "comedy deutsch", "bundesliga highlights", "technik", "doku", "kochen", "autos", "nachrichten", "podcast deutsch"}},
        {"es", {"videojuegos", "música", "serie capítulo completo", "película completa español", "monólogo humor español", "la liga resumen", "tecnología", "documental", "cocina", "coches", "noticias", "podcast español"}},
        {"fr", {"jeux vidéo", "musique clip", "série épisode français", "film complet français", "humour français", "ligue 1 résumé", "technologie", "documentaire", "cuisine", "voitures", "actualités", "podcast français"}},
        {"pt", {"jogos", "música clipe", "série episódio dublado", "filme completo dublado", "stand up comédia brasil", "brasileirão melhores momentos", "tecnologia", "documentário", "receitas", "carros", "notícias", "podcast brasil"}},
        {"en", {"gaming", "new music video", "tv show clips", "full movie english", "stand up comedy special", "football highlights", "tech review", "documentary", "cooking", "cars", "news", "podcast"}},
    };
    static const QHash<QString, QString> speaks = {
        {"TR", "tr"}, {"DE", "de"}, {"AT", "de"}, {"CH", "de"}, {"ES", "es"}, {"MX", "es"}, {"AR", "es"}, {"CO", "es"}, {"CL", "es"},
        {"PE", "es"}, {"FR", "fr"}, {"BE", "fr"}, {"BR", "pt"}, {"PT", "pt"},
    };
    const int i = topics().indexOf(topic);
    return i < 0 ? topic : said.value(speaks.value(ytmusic::searchRegion().toUpper(), "en")).value(i)
                               .replace(QLatin1String("%1"), QString::number(QDate::currentDate().year()));
}

bool Interests::topicsByViews()
{
    // By views, Turkish words find Turkey's week; English, German or Spanish
    // ones found India's, whatever the country asked for. There YouTube's
    // own order, which follows the country, does better (measured, 2026-12-23).
    return ytmusic::searchRegion().compare(QLatin1String("TR"), Qt::CaseInsensitive) == 0;
}

bool Interests::fitForAll(const ytmusic::Item &item)
{
    // What a subject brings to someone we know nothing of: no gambling
    // (a "slot game" led Turkey's "oyun"), no other alphabet, not something
    // hardly anyone watched, not a minute's advert.
    static const QRegularExpression bets(QStringLiteral(R"(\b(slots?|casino|bahis|kumar|rulet|bonanza|bonus buy|betting|iddaa|jackpot|gates of olympus|kaçak iddaa|freespin)\b)"),
                                         QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    if (bets.match(item.title).hasMatch() || bets.match(item.artist).hasMatch())
        return false;
    int letters = 0, other = 0;
    for (const QChar c : item.title)
        if (c.isLetter()) {
            ++letters;
            other += c.script() != QChar::Script_Latin && c.script() != QChar::Script_Common && c.script() != QChar::Script_Inherited;
        }
    if (letters > 0 && other * 4 > letters)
        return false;
    if (const double views = viewsIn(item.extra); views > 0 && views < 20000)
        return false;
    return item.duration.isEmpty() || item.duration.count(QLatin1Char(':')) > 1 || item.duration.section(QLatin1Char(':'), 0, 0).toInt() >= 2;
}

bool Interests::alike(const ytmusic::Item &a, const ytmusic::Item &b)
{
    const QStringList x = words(a.title), y = words(b.title);
    if (qMin(x.size(), y.size()) < 2)
        return false;
    int same = 0;
    for (const QString &word : x)
        same += y.contains(word);
    return same * 2 > qMin(x.size(), y.size());
}

QStringList Interests::picked() { return QSettings().value("youtube/topics").toStringList(); }
void Interests::setPicked(const QStringList &topics) { QSettings().setValue("youtube/topics", topics); }
