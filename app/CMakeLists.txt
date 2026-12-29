# Ghost Engine - the desktop app: a playlist library, editor and settings for
# the mpv setup next to it. Qt Widgets only, so it stays a small window.
cmake_minimum_required(VERSION 3.21)
project(GhostEngine VERSION 1.9.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

# Who made the exe and which version it is, for its Properties, Task Manager
# and the scanners that look: it had none of it until 1.8.7.
configure_file(version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/version.rc @ONLY)

qt_add_executable(GhostEngine WIN32
    src/main.cpp
    src/places.h src/places.cpp
    src/mover.h src/mover.cpp
    src/playlist.h src/playlist.cpp
    src/library.h src/library.cpp
    src/mainwindow.h src/mainwindow.cpp
    src/theme.h src/theme.cpp
    src/lang.h src/lang.cpp
    src/ghostdialog.h src/ghostdialog.cpp
    src/commentsview.h src/commentsview.cpp
    src/livechat.h src/livechat.cpp
    src/tour.h src/tour.cpp
    src/thumbnails.h src/thumbnails.cpp
    src/youtube.h src/youtube.cpp
    src/resolver.h src/resolver.cpp
    src/mpvclient.h src/mpvclient.cpp
    src/volumescale.h src/volumescale.cpp
    src/tiles.h src/tiles.cpp
    src/nowplaying.h src/nowplaying.cpp
    src/icons.h src/icons.cpp
    src/covercrop.h src/covercrop.cpp
    src/settings.h src/settings.cpp
    src/lyrics.h src/lyrics.cpp
    src/offline.h src/offline.cpp
    src/videopage.h src/videopage.cpp
    src/songinfo.h src/songinfo.cpp
    src/nowplayingpanel.h src/nowplayingpanel.cpp
    src/queuepanel.h src/queuepanel.cpp
    src/mediacontrols.h src/mediacontrols.cpp
    src/audiodevices.h src/audiodevices.cpp
    src/ytmusic.h src/ytmusic.cpp
    src/searchpage.h src/searchpage.cpp
    src/listheader.h src/listheader.cpp
    src/equalizer.h src/equalizer.cpp
    src/spotifyimport.h src/spotifyimport.cpp
    src/channelheader.h src/channelheader.cpp
    src/authorcard.h src/authorcard.cpp
    src/notifications.h src/notifications.cpp
    src/fadingmenu.h src/fadingmenu.cpp
    src/subtitlelook.h src/subtitlelook.cpp
    src/signinguide.h src/signinguide.cpp
    src/searchpopup.cpp
    src/elidedlabel.h
    src/episodes.h
    src/interests.h src/interests.cpp
    src/wheelguard.h
    src/backup.h src/backup.cpp
    src/shortcuts.h src/shortcuts.cpp
    src/profile.h src/profile.cpp
    src/discordcard.h src/discordcard.cpp
    src/wrapped.h src/wrapped.cpp
    src/taste.h src/taste.cpp
    src/lyriccard.h src/lyriccard.cpp
    src/autoscroll.h src/autoscroll.cpp
    src/updates.h src/updates.cpp
    src/traymenu.h src/traymenu.cpp
    src/island.h src/island.cpp
    src/tabs.h src/tabs.cpp
    src/storyboard.h src/storyboard.cpp
    ghostengine.rc
    ${CMAKE_CURRENT_BINARY_DIR}/version.rc
)
qt_add_resources(GhostEngine "assets" PREFIX "/" FILES assets/chevron-down.png)
qt_add_resources(GhostEngine "lang" PREFIX "/" FILES lang/tr.json)
# mainwindow.cpp outgrew the default object file sections (2026-12-18).
if(MSVC)
    target_compile_options(GhostEngine PRIVATE /bigobj)
endif()
target_link_libraries(GhostEngine PRIVATE Qt6::Widgets Qt6::Network dwmapi dbghelp windowsapp propsys ole32)
# A .pdb with the release build, so a crash log names the function and line.
if(MSVC)
    target_compile_options(GhostEngine PRIVATE $<$<CONFIG:Release>:/Zi>)
    target_link_options(GhostEngine PRIVATE $<$<CONFIG:Release>:/DEBUG /OPT:REF /OPT:ICF>)
endif()
target_compile_definitions(GhostEngine PRIVATE GHOST_VERSION="${PROJECT_VERSION}")

# Windows' media controls (C++/WinRT): its coroutines want C++20 there.
set_source_files_properties(src/mediacontrols.cpp PROPERTIES COMPILE_OPTIONS "/std:c++20")
