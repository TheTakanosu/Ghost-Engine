#pragma once

#include <QString>

// The app in another language. The words stay in the code in English, as they
// are written; T() gives what lang/<code>.json has for them, or the English
// back. So a word without a translation shows in English, and nothing breaks.
// Not for what others read (the Discord card), what is kept in files and
// settings, or anything compared with.
namespace lang {

void load();                       // before anything is drawn
QString chosen();                  // "en", "tr"
void choose(const QString &code);  // from the next start
bool turkish();
// YouTube is asked in English, and its "1.4M views", "7 days ago" are read and
// kept so; this is how they are shown.
QString fromYouTube(const QString &text);

} // namespace lang

QString T(const char *english);
QString T(const QString &english);
