#pragma once

#include "ytmusic.h"

#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

// "3 days ago", "3d ago", "2mo ago" in days; -1 when it says nothing.
int daysOld(const QString &extra);

// What the YouTube side's Home is made from: the videos watched by their
// minutes, the channels and the subjects they were about, and what was shown
// and passed over. Kept apart from the history (Batin, 2026-12-23): songs and
// videos share its last 1000 plays, and two months of videos had been pushed
// out by songs, all but nine days of them. Here nothing is pushed out; it
// fades, half of it in a month.
//
// Only on this PC (interests.json). Not written in a private session or with
// the history off; Clear history and Remove from history reach it too.
class Interests {
public:
    struct Video {
        QString id, title, channel, channelId;
        int length = 0;          // seconds, 0 unknown
        double minutes = 0;      // really watched, all times together
        qint64 at = 0;           // last watched, seconds since 1970
    };

    Interests();
    ~Interests();

    // `seconds` more of it were watched.
    void watched(const Video &video, double seconds);
    // On Home, in sight for a moment; and one of them opened.
    void shown(const QStringList &ids);
    int timesShown(const QString &id) const { return m_seen.value(id).times; }   // on Home, and passed over
    void opened(const QString &id);
    void notInterested(const ytmusic::Item &item);
    bool putAway(const QString &id) const { return m_seen.value(id).times >= 90; }
    void forget(const QString &id);
    void clear();

    // Once: what the history, the counts and the red lines knew before.
    bool needsPast() const { return !m_data.value("past").toBool(); }
    void setPast(const QList<Video> &videos);

    // Goes up when there is something new to go by: a video watched for two
    // minutes, or all of it forgotten. The home is made again then.
    int version() const { return m_version; }
    const QHash<QString, Video> &videos() const { return m_videos; }
    // How much a channel is watched, 0..1, by name.
    double channel(const QString &name) const;
    QStringList topChannels(int count) const;
    // Videos to ask YouTube beside: two of late for each from further back,
    // one of a channel or series before a second.
    QStringList seeds(int count) const;
    // How well a video fits, about -2..3; below -5: not to be shown.
    double score(const ytmusic::Item &item) const;

    // The subjects a new listener picks from, and what each is searched as
    // where they live.
    static QStringList topics();
    static QString topicQuery(const QString &topic);
    static bool topicsByViews();
    static bool fitForAll(const ytmusic::Item &item);
    // Titles that say mostly the same ("I Survived 1000 Days in ...").
    static bool alike(const ytmusic::Item &a, const ytmusic::Item &b);
    static QStringList picked();
    static void setPicked(const QStringList &topics);

private:
    struct Weight { double w = 0; qint64 at = 0; };
    static double now(const Weight &weight, double halfDays);
    static void add(Weight &weight, double by, double halfDays);
    static QStringList words(const QString &title);
    void learn(const QString &title, const QString &channel, double gain);
    void saveSoon();
    void save();

    QJsonObject m_data;
    QHash<QString, Video> m_videos;
    QHash<QString, Weight> m_channels;   // by lower-case name
    QHash<QString, Weight> m_words;
    struct Seen { int times = 0; qint64 at = 0; };
    QHash<QString, Seen> m_seen;         // shown on Home and not opened
    QTimer m_save;
    int m_version = 0;
};
