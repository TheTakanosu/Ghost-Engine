#include "taste.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <algorithm>
#include <cmath>
#include <random>

namespace taste {

namespace {

const char *const kKey = "music/hidden";

QString plain(const QString &name)
{
    return name.simplified().toLower();
}

bool same(const Hidden &h, const QString &id, const QString &target, const QString &name)
{
    if (!id.isEmpty() && h.id == id)
        return true;
    if (!target.isEmpty() && h.target == target)
        return true;
    return name.contains(QStringLiteral(" - ")) && plain(h.name) == plain(name);
}

// Asked for every song of a list: read once, kept until it changes.
QList<Hidden> &kept()
{
    static QList<Hidden> all = [] {
        QList<Hidden> out;
        for (const QJsonValue &v : QJsonDocument::fromJson(QSettings().value(kKey).toByteArray()).array()) {
            const QJsonObject o = v.toObject();
            out << Hidden{o.value("id").toString(), o.value("target").toString(), o.value("name").toString()};
        }
        return out;
    }();
    return all;
}

void save()
{
    QJsonArray all;
    for (const Hidden &h : std::as_const(kept()))
        all.append(QJsonObject{{"id", h.id}, {"target", h.target}, {"name", h.name}});
    QSettings().setValue(kKey, QJsonDocument(all).toJson(QJsonDocument::Compact));
}

} // namespace

QVector<int> shuffled(const QVector<Song> &songs, const QList<ListeningStats::Entry> &history,
                      const QDateTime &now, quint32 seed)
{
    // A play counts in full today and half as much after a week.
    QHash<QString, double> byId, byName;
    for (const ListeningStats::Entry &e : history) {
        if (e.video || e.at > now)
            continue;
        const double days = e.at.secsTo(now) / 86400.0;
        const double heat = e.times * std::pow(0.5, days / 7.0);
        if (!e.id.isEmpty())
            byId[e.id] += heat;
        if (!e.artist.isEmpty())
            byName[plain(e.artist + QStringLiteral(" - ") + e.title)] += heat;
    }
    // Weighted random order (Efraimidis and Spirakis): the song with the
    // smallest -ln(u)/weight first. Never 0: every song has its chance.
    std::mt19937 rng(seed);
    QVector<QPair<double, int>> keys;
    keys.reserve(songs.size());
    for (int i = 0; i < songs.size(); ++i) {
        const double heat = qMin(10.0, qMax(byId.value(songs[i].id), byName.value(plain(songs[i].name))));
        const double weight = 1.0 / (1.0 + 2.0 * heat);
        const double u = (double(rng()) + 0.5) / 4294967296.0;
        keys.append({-std::log(u) / weight, i});
    }
    std::sort(keys.begin(), keys.end());
    QVector<int> order;
    order.reserve(songs.size());
    for (const auto &k : std::as_const(keys))
        order << k.second;
    return order;
}

QList<Hidden> hiddenSongs()
{
    return kept();
}

bool hidden(const QString &id, const QString &target, const QString &name)
{
    for (const Hidden &h : std::as_const(kept()))
        if (same(h, id, target, name))
            return true;
    return false;
}

void hide(const Hidden &song)
{
    if (hidden(song.id, song.target, song.name))
        return;
    kept().prepend(song);
    save();
}

void unhide(const QString &id, const QString &target, const QString &name)
{
    kept().removeIf([&](const Hidden &h) { return same(h, id, target, name); });
    save();
}

} // namespace taste
