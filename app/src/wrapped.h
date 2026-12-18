#pragma once

#include <QDate>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>

class ListeningStats;

// The yearly summary (Wrapped), laid down in 1.7 to be shown in a year to
// come (Batin, 2026-12-05). Two halves, so it can open on the day without
// anyone updating the app:
//
// - When: events.json on the repository's main branch says whether it is
//   open, for which year, from when until when, and the page that shows it.
//   Read at most once a day; a missing or unreadable file means closed.
// - What: the summary is made here from the year's counts in
//   listening.json (ListeningStats::year) and handed to that page after the
//   "#" of its address. A browser never sends that part to any server, so
//   the plays stay on this PC as the privacy page promises; the page only
//   draws them, and can be made and changed later on its own.
class Wrapped : public QObject {
    Q_OBJECT

public:
    explicit Wrapped(QObject *parent = nullptr);
    // Asks events.json again when the last answer is older than a day.
    void check();
    // Open now, with enough played for something to show.
    bool open(const ListeningStats &stats) const;
    int year() const { return m_year; }
    // The summary for `year`: plays, minutes, the top songs, artists and
    // videos, the busiest day and hour. Only those, never the history.
    static QJsonObject summary(const ListeningStats &stats, int year);
    // The page with the summary after its "#".
    QUrl pageFor(const ListeningStats &stats) const;

    static constexpr const char *kEvents =
        "https://raw.githubusercontent.com/TheTakanosu/Ghost-Engine/main/events.json";

signals:
    void changed();

private:
    void read(const QJsonObject &events);

    QNetworkAccessManager m_net;
    int m_year = 0;
    QDate m_opens, m_closes;
    QUrl m_page;
};
