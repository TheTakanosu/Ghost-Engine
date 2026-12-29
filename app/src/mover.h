#pragma once

#include <QStringList>

class QWidget;

// Until 1.9.0 the app, the player and its tools lay in one folder, C:\mpv as
// a rule (Batin, 2026-12-29: nobody finds it there, and nothing in it has a
// place). An update still leaves its files there, as the updaters before
// 1.8.6 know no other way; the app then opens from the old folder once, and:
//
//   run()     copies it all to the new layout (places.h), looks that every
//             file arrived whole, turns the shortcuts to it, opens that one
//   finish()  there: once mpv runs, deletes what was copied from the old
//
// Until the new one runs the old folder is as it was: broken off anywhere,
// it starts over. What is not Ghost Engine's stays where it lies.
// C:\mpv goes to %LOCALAPPDATA%\Programs\Ghost Engine; a folder somebody
// picked is kept, and only its inside is put in order.
namespace mover {

bool needed();
int run(const QStringList &files);
void finish(QWidget *window);
// Its line in Windows' Installed apps, with the way to uninstall it.
void listInWindows(const QString &name);

} // namespace mover
