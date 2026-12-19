#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <functional>
#include <memory>

class QWidget;

// Windows' own media controls for what plays (Batin, 2026-12-05):
// - the media box (the volume flyout, the lock screen, the media keys) with
//   Ghost Engine's name, the cover, title and artist, instead of mpv's
//   "Unknown app";
// - buttons under the taskbar preview, as Spotify's: like (a song) or
//   Watch later (a video), previous, play/pause, next.
// The app tells it what plays; it says what was pressed.
class MediaControls : public QObject {
public:
    explicit MediaControls(QWidget *window);
    ~MediaControls() override;

    // Before any window: the app's id, so Windows can name it (and the Start
    // menu shortcut to it carries the same id).
    static void claimAppId();
    // The shortcuts to this exe given that id (a few seconds after start:
    // it reads every Start menu shortcut).
    static void tagShortcuts();
    // Windows' own notification, under the app's name; clicked runs on the
    // app's thread. False when Windows would not take it (no Start menu
    // shortcut, notifications off): a tray balloon can stand in.
    static bool notify(const QString &title, const QString &text, QObject *context, const std::function<void()> &clicked);

    void setActive(bool active);   // something loaded
    void setPlaying(bool playing);
    void setInfo(const QString &title, const QString &artist, const QString &list, const QImage &cover, bool video);
    // The taskbar's first button: a song's like, or a video's Watch later.
    void setKept(bool kept, bool video, bool possible);

    // A message for the window (from its nativeEvent): the taskbar's buttons.
    bool handle(void *message);

    std::function<void()> onPlayPause;
    std::function<void()> onPlay;
    std::function<void()> onPause;
    std::function<void()> onNext;
    std::function<void()> onPrevious;
    std::function<void()> onKeep;   // like / Watch later

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    void addButtons();
    void updateButtons();
};
