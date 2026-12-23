#pragma once

#include <QRegularExpression>
#include <QString>

// "Kiraz Mevsimi 2. Bölüm" is {"kiraz mevsimi", 2}: what a title says before
// its episode number, letters and digits only. No number: 0.
struct Episode {
    QString series;
    int number = 0;
    QString before, after;   // the title up to the number, and the word that goes with it
};

inline Episode episodeIn(const QString &title)
{
    static const auto flags = QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption;
    static const QRegularExpression numberFirst(QStringLiteral(R"((?<!\d)(\d{1,4})(\s*\.?\s*(?:b[öo]l[üu]m|k[ıi]s[ıi]m|episode)\b))"), flags);
    static const QRegularExpression wordFirst(QStringLiteral(R"((?:\bs\d{1,2}\s*[.:]?\s*e|\b(?:b[öo]l[üu]m|k[ıi]s[ıi]m|episode|ep|part|pt|chapter)\s*[.#:]?\s*)(\d{1,4})(?!\d))"), flags);
    // A piece of an episode is not the episode.
    static const QRegularExpression piece(QStringLiteral(R"(fragman|trailer|teaser|preview|promo|özet|recap|kamera arkas|sahne|clip\b|klip\b|reaction|tepki|highlights|shorts?\b)"), flags);
    Episode out;
    if (piece.match(title).hasMatch())
        return out;
    auto m = numberFirst.match(title);
    if (!m.hasMatch())
        m = wordFirst.match(title);
    if (!m.hasMatch())
        return out;
    out.before = title.left(m.capturedStart(1));
    out.after = m.lastCapturedIndex() >= 2 ? m.captured(2) : QString();
    for (const QChar c : title.left(m.capturedStart(0)).toLower())
        if (c.isLetterOrNumber())
            out.series += c;
    if (out.series.size() >= 3)   // "Part 2" alone names no series
        out.number = m.captured(1).toInt();
    return out;
}

// A title as its letters and digits: the same video uploaded again.
inline QString plainTitle(const QString &title)
{
    QString out;
    for (const QChar c : title.toLower())
        if (c.isLetterOrNumber())
            out += c;
    return out;
}
