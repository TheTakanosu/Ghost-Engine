#pragma once

#include <QDialog>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QPair>
#include <functional>

class QAbstractButton;
class QAbstractScrollArea;
class QLabel;
class QNetworkAccessManager;
class QPlainTextEdit;
class QProcess;
class QPushButton;

// Updates come from update.ps1 next to mpv.exe, the same script update.bat
// runs: it downloads, checks every file against its SHA-256 and replaces
// nothing on a mismatch. The app tells it which parts to update (-Only), so
// there is one way to update, not two. What is behind the app finds out by
// itself, by the rules of the script's -Check: PowerShell started unseen every
// day is what malware does, and Defender's behaviour watch quarantined 1.8.5
// on one PC (2026-12-25; that this set it off is likely, not proven).
namespace updates {

struct Part {
    QString key;         // ghost, ytdlp, mpv, node: what -Only takes
    QString name;        // as shown
    QString installed;
    QString latest;
    bool newer = false;
    QString notes;       // the release page, for Ghost Engine
};

QString script();        // update.ps1 beside mpv.exe; empty when there is none

// The second way to a working updater, without the script itself (1.8.6): the
// update.ps1 of the newest release, checked against the SHA-256 GitHub keeps
// for it, put in place of the one here. `done` says whether it changed.
void mendScript(QObject *owner, std::function<void(bool changed)> done);

// The version an update kept for going back to (.previous), or empty.
QString previousVersion();
// Goes back to it: the app is to quit right after, the script opens it again.
bool goBack();

} // namespace updates

// What is installed and what is out, asked in the background; at most one at
// a time.
class UpdateChecker : public QObject {
    Q_OBJECT

public:
    explicit UpdateChecker(QObject *parent = nullptr);
    void check();
    bool running() const { return m_checking; }
    const QList<updates::Part> &parts() const { return m_parts; }
    int newerCount() const;

signals:
    // ok is false when the script is missing and could not be fetched.
    void finished(bool ok);

private:
    void mend();
    bool m_mended = false;
    bool m_checking = false;
    QNetworkAccessManager *m_net = nullptr;
    QList<updates::Part> m_parts;
};

// The parts, each with a box to tick: what is installed, what is out. Ghost
// Engine and yt-dlp come ticked (yt-dlp is what breaks when YouTube changes),
// mpv and node are left to the user. Updating the app itself closes it: the
// script then runs in its own window and opens the app again at the end.
class UpdateDialog : public QDialog {
public:
    UpdateDialog(const QList<updates::Part> &parts, QWidget *parent = nullptr);

    // Told before the app is closed for its own update, and before mpv must
    // go (an mpv update replaces mpv.exe).
    std::function<void()> onQuitForUpdate;
    std::function<void()> onStopPlayer;

    // Once, on the first start after the app closed for its own update: if
    // it is still older than what was being installed, says so, with the
    // release's page and setup as the way on. True: "Try again" was pressed.
    static bool showIfUnfinished(QWidget *parent);

protected:
    // Frameless and rounded like the rest of the app, dragged by any spot
    // that is not a control.
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    void start();
    void run(const QStringList &keys);
    QPoint m_dragFrom;
    QList<QPair<updates::Part, QAbstractButton *>> m_rows;
    QLabel *m_status;
    QPlainTextEdit *m_log;
    QPushButton *m_update;
    QPushButton *m_later;
    QProcess *m_process = nullptr;
};

// Once, the first time a new version opens after an update: what it brings,
// in a few lines, and a link to the release's notes. A fresh install says
// nothing; there is nothing it is new compared to.
class WhatsNewDialog : public QDialog {
public:
    // Shown if this version has notes and an older one ran here before.
    // smooth, if given, is called with the notes' scroll area (the app's
    // gliding wheel scroll).
    // freshInstall: nothing was saved before this start; only the version is
    // noted (1.8.0: the window's place, now saved as it moves, was there by
    // the time this asked, and a new install read as an update).
    // Returns true when the app was updated since it last ran (shown or not).
    static bool showIfUpdated(QWidget *parent, const std::function<void(QAbstractScrollArea *)> &smooth = {},
                              bool freshInstall = false);
    // "Try it" beside a line: closes the window and is told where to go,
    // "playlists", "keys" or "settings:<what to search there>".
    static std::function<void(const QString &where)> onTry;
    // This version's notes again, from the notification it left.
    static void showLatest(QWidget *parent, const std::function<void(QAbstractScrollArea *)> &smooth = {});
    // One version's own notes, from its line in the notifications; the
    // latest ones when it has none here.
    static void showVersion(const QString &version, QWidget *parent,
                            const std::function<void(QAbstractScrollArea *)> &smooth = {});

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    // versions: each version's lines, newest version first.
    WhatsNewDialog(const QString &version, const QList<QPair<QString, QStringList>> &versions, QWidget *parent,
                   const std::function<void(QAbstractScrollArea *)> &smooth, const QString &heading = QString());
    QPoint m_dragFrom;
};
