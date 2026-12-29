#pragma once

#include <QString>

// Where everything of an install is (1.9.1):
//
//   <root>\app      this program and the Qt it runs on
//   <root>\player   mpv, mpv.conf, scripts, cookies.txt
//   <root>\tools    yt-dlp and node, a folder each
//   <root>\update   update.ps1, VERSION, what the last update replaced
//
// Until 1.9.0 all of it lay in one folder, C:\mpv. Such an install is moved
// when the app opens (mover.h), so nothing else knows about that one.
namespace places {

bool settled();     // this program runs from an install laid out like that
QString root();
QString player();
QString mpv();      // empty when there is no mpv.exe
QString conf();
QString cookies();
QString ytDlp();
QString node();
QString update();
QString byDefault();   // %LOCALAPPDATA%\Programs\Ghost Engine
void toolsOnPath();    // node, for the yt-dlp that this and mpv start

} // namespace places
