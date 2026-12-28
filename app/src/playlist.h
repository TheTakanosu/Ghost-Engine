#pragma once

#include <QDateTime>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

// One line a player plays: the bot writes "#EXTINF:-1, <artist> - <track>"
// above the URL or "ytdl://ytsearch1:<query>" it stands for.
struct PlaylistEntry {
    QString title;
    QString target;
    QDateTime added;   // "#GHOST_ADDED:" above it; songs added in the app have one
    int seconds = 0;   // the length in "#EXTINF:<seconds>,", when it is known (-1 there: not)
};

// An .m3u file as the library shows it. The header is only read when listing
// a folder; entries are read on demand, since a library can hold hundreds of
// lists and nobody looks inside most of them.
class Playlist {
public:
    static Playlist peek(const QString &path);

    QString path;
    QString name;         // file name without .m3u
    bool audio = false;   // "#GHOST_AUDIO" near the top: the bot's song lists
    int count = 0;        // entries, counted while peeking
    QStringList preview;  // the first few entries, where a cover is looked for
    QDateTime modified;
    QString folder;       // the library folder it sits in (Music\Ghost Engine\<folder>), or empty
    QString shared;       // "#GHOST_SHARED:<json>": who shared it with this library, as JSON
    // "#GHOST_RADIO" in the header: a song's radio kept from search, which
    // wears the ghost cover until the user picks one.
    bool radio = false;
    // "#GHOST_DESC:<text>" in the header: a short description under the
    // name, one line ("\n" for a break). It goes with the file when shared.
    QString description;

    QVector<PlaylistEntry> readEntries() const;

    // The name lives inside the file as "#PLAYLIST:<name>" (the extended M3U
    // tag for it), so it can hold any character; the file name is only a key.
    static bool writeName(const QString &path, const QString &name);
    // Writes the description in the header; empty removes it.
    static bool writeDescription(const QString &path, const QString &text);

    // Rewrites the entries in `order` (indices into readEntries()), each with
    // the lines above it; an index left out removes that entry. The header,
    // line endings and the file's date stay, so "Date added" does not jump.
    static bool writeOrder(const QString &path, const QVector<int> &order);

    // A new, empty song list, and songs added to the end of one. Each added
    // song carries the moment it was added, so "Date added" means that song
    // and not the whole file; players skip the line as a comment.
    // A song list (#GHOST_AUDIO) unless `audio` is false: a video list.
    static bool create(const QString &path, const QString &name, bool radio = false, bool audio = true);
    static bool append(const QString &path, const QVector<PlaylistEntry> &entries);
    // Lengths put in where the file has none ("#EXTINF:-1, Artist - Title"),
    // by the lower-case title. How many were; -1: the file couldn't be written.
    static int fillLengths(const QString &path, const QHash<QString, int> &seconds);
};
