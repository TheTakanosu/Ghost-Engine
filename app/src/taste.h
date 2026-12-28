#pragma once

#include "profile.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>

// What the listener wants to hear: the order a shuffle plays in, and the
// songs never to play again ("Don't play this song"). Both on this PC only.
namespace taste {

// A song as a list knows it: its video (may be empty) and "Artist - Title".
struct Song { QString id, name; };

// A random order that leans away from what was played lately: each song's
// chance of coming early falls with its plays of the last weeks, so the ones
// not heard for long lead and the ones on repeat come late. The same seed
// and the same history give the same order. Without a history it is a plain
// shuffle.
QVector<int> shuffled(const QVector<Song> &songs, const QList<ListeningStats::Entry> &history,
                      const QDateTime &now, quint32 seed);

struct Hidden { QString id, target, name; };
QList<Hidden> hiddenSongs();   // the last one first
// By its video, its line in a list, or its "Artist - Title" (another upload
// of the same song); a title alone names too many songs to go by.
bool hidden(const QString &id, const QString &target, const QString &name);
bool songHidden(const QString &id, const QString &target, const QString &name);   // the song itself, not by its artist
void hide(const Hidden &song);
void unhide(const QString &id, const QString &target, const QString &name);

// "Don't play this artist": every song that names them before its " - ",
// alone or with others. hidden() says so of their songs too.
QStringList hiddenArtists();   // the last one first
void hideArtist(const QString &artist);
void unhideArtist(const QString &artist);
// Which hidden artist a song ("Artist - Title") is by; empty: none.
QString hiddenArtistOf(const QString &name);
// The artist a song's menu means: the first one named.
QString mainArtist(const QString &name);
bool anyHidden();   // songs or artists

} // namespace taste
