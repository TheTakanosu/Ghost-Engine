#include "lang.h"
#include "mover.h"
#include "ghostdialog.h"
#include "places.h"
#include "theme.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QLabel>
#include <QLockFile>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <optional>

#include <windows.h>
#include <shlobj.h>
#include <tlhelp32.h>

namespace mover {

namespace {

const QString kManifest = QStringLiteral("/update/moved-from.txt");
const char *kMarker = "/.ghost-engine";

QString native(const QString &path) { return QDir::toNativeSeparators(path); }
const wchar_t *wide(const QString &text) { return reinterpret_cast<const wchar_t *>(text.utf16()); }
bool same(const QString &a, const QString &b)
{
    return QDir::cleanPath(a).compare(QDir::cleanPath(b), Qt::CaseInsensitive) == 0;
}

// Where a file of the old folder belongs in the new one. Empty: Ghost
// Engine's, but of no more use. Nothing: not Ghost Engine's, left alone.
std::optional<QString> newPlace(const QString &rel)
{
    const QString low = rel.toLower();
    const QString top = low.section('/', 0, 0);
    const auto in = [](const QString &dir, const QString &rel) { return dir + '/' + rel; };
    if (low.contains('/')) {
        static const QSet<QString> app{"generic", "iconengines", "imageformats", "networkinformation", "platforms", "styles", "tls"};
        // The last four are mpv's own names for what a user adds to it.
        static const QSet<QString> player{"scripts", "captions", "mpv", "script-opts", "fonts", "shaders", "watch_later"};
        static const QSet<QString> gone{"doc", "installer", "__pycache__", ".previous", ".previous.new", "_internal.old"};
        if (top == QLatin1String("_internal"))
            return in("tools/yt-dlp", rel);
        return app.contains(top) ? std::optional(in("app", rel)) : player.contains(top) ? std::optional(in("player", rel))
             : gone.contains(top) ? std::optional(QString()) : std::nullopt;
    }
    static const QSet<QString> app{"ghostengine.pdb", "dxcompiler.dll", "dxil.dll", "d3dcompiler_47.dll", "opengl32sw.dll"};
    static const QSet<QString> player{"mpv.exe", "mpv.com", "d3dcompiler_43.dll", "vulkan-1.dll", "mpv.conf.bak", ".mpv.conf.shipped",
                                      ".mpv.conf.bak-checked", "cookies.txt", "ghost_rpc.py", "ghost_rpc.bat",
                                      "ghost_rpc_python.txt", "requirements.txt", "ghost-matches.tsv"};
    static const QSet<QString> update{"update.ps1", "update.bat", "uninstall.ps1", "conf-merge.ps1", "version"};
    static const QSet<QString> gone{"mpv-register.bat", "mpv-unregister.bat", "updater.bat", "ghost_rpc.txt", "ghost_rpc.lock",
                                    ".ytdlp-checked", "yt-dlp.exe.old", ".ghost-engine"};
    if (low == QFileInfo(QCoreApplication::applicationFilePath()).fileName().toLower() || low == QLatin1String("ghostengine.exe") ||
        app.contains(low))
        return in("app", rel);
    if (low.endsWith(QLatin1String(".dll")))
        for (const char *kind : {"qt6", "icu", "msvcp", "vcruntime", "concrt", "vccorlib"})
            if (low.startsWith(QLatin1String(kind)))
                return in("app", rel);
    if (player.contains(low) || low.endsWith(QLatin1String(".conf")))
        return in("player", rel);
    if (update.contains(low))
        return in("update", rel);
    if (low == QLatin1String("yt-dlp.exe"))
        return in("tools/yt-dlp", rel);
    if (low == QLatin1String("node.exe"))
        return in("tools/node", rel);
    return gone.contains(low) ? std::optional(QString()) : std::nullopt;
}

// The new layout's own folders, when it is made inside the old folder.
bool inNewLayout(const QString &rel)
{
    static const QSet<QString> tops{"app", "player", "tools", "update"};
    return rel.contains('/') && tops.contains(rel.section('/', 0, 0).toLower());
}

QStringList filesIn(const QString &dir)
{
    QStringList out;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);   // links are not followed
    while (it.hasNext()) {
        const QString rel = it.next().mid(dir.size() + 1);
        if (!inNewLayout(rel))
            out << rel;
    }
    return out;
}

QByteArray sum(const QString &path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return file.open(QIODevice::ReadOnly) && hash.addData(&file) ? hash.result() : QByteArray();
}

QString windowsSays(DWORD code) { return qt_error_string(int(code)).trimmed(); }

QString targetFor(const QString &old)
{
    // Another place, for trying it.
    if (const QString asked = qEnvironmentVariable("GHOST_MOVE_TO"); !asked.isEmpty())
        return QDir::cleanPath(QDir::fromNativeSeparators(asked));
    if (!same(old, QStringLiteral("C:/mpv")))
        return old;
    const QString place = places::byDefault();
    const QDir dir(place);
    // Somebody else's files under that name: the inside is put in order here.
    const bool free = !dir.exists() || dir.isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot) ||
                      QFileInfo::exists(place + kMarker) || dir.exists("app/GhostEngine.exe") || dir.exists("player");
    return free ? place : old;
}

// -- what pointed at the old place --------------------------------------------

void turnShortcuts(const QString &old, const QString &fresh)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const QString appData = QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA"));
    const QStringList roots = {QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation),
                               QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
                               appData + QStringLiteral("/Microsoft/Internet Explorer/Quick Launch")};
    const auto turned = [&](const QString &path) {
        const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
        if (!clean.startsWith(old + '/', Qt::CaseInsensitive))
            return QString();
        const auto place = newPlace(clean.mid(old.size() + 1));
        return place && !place->isEmpty() ? native(fresh + '/' + *place) : QString();
    };
    for (const QString &root : roots) {
        // The desktop's own only: what is in folders there can be a whole disk.
        const bool deep = root != roots[1];
        QDirIterator it(root, {QStringLiteral("*.lnk")}, QDir::Files | QDir::Hidden,
                        deep ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
        while (it.hasNext()) {
            const QString lnk = native(it.next());
            IShellLinkW *link = nullptr;
            IPersistFile *file = nullptr;
            if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))))
                return;
            wchar_t target[MAX_PATH] = {}, icon[MAX_PATH] = {};
            int index = 0;
            if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))) && SUCCEEDED(file->Load(wide(lnk), STGM_READWRITE)) &&
                SUCCEEDED(link->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH))) {
                if (const QString to = turned(QString::fromWCharArray(target)); !to.isEmpty()) {
                    link->SetPath(wide(to));
                    link->SetWorkingDirectory(wide(native(QFileInfo(to).absolutePath())));
                    if (SUCCEEDED(link->GetIconLocation(icon, MAX_PATH, &index)))
                        if (const QString drawn = turned(QString::fromWCharArray(icon)); !drawn.isEmpty())
                            link->SetIconLocation(wide(drawn), index);
                    file->Save(nullptr, TRUE);
                }
            }
            if (file)
                file->Release();
            link->Release();
        }
    }
}

// "Open with" and mpv-register.bat's entries, this user's.
void turnFileTypes(const QString &old, const QString &fresh)
{
    const QString classes = QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes");
    QStringList keys{classes + "\\Applications\\GhostEngine.exe", classes + "\\Applications\\mpv.exe",
                     QStringLiteral("HKEY_CURRENT_USER\\Software\\Clients\\Media\\mpv")};
    for (const QString &name : QSettings(classes, QSettings::NativeFormat).childGroups())
        if (name.startsWith(QLatin1String("io.mpv")))
            keys << classes + '\\' + name;
    const QList<QPair<QString, QString>> moved{
        {native(old + "/GhostEngine.exe"), native(fresh + "/app/GhostEngine.exe")}, {native(old + "/mpv.exe"), native(fresh + "/player/mpv.exe")}};
    for (const QString &key : keys) {
        QSettings at(key, QSettings::NativeFormat);
        for (const QString &name : at.allKeys()) {
            const QVariant value = at.value(name);
            if (value.typeId() != QMetaType::QString)
                continue;
            QString text = value.toString();
            for (const auto &[from, to] : moved)
                text.replace(from, to, Qt::CaseInsensitive);
            if (text != value.toString())
                at.setValue(name, text);
        }
    }
}

// Paths into the old folder that mpv.conf names (a shader, a log).
void turnConf(const QString &old, const QString &fresh)
{
    QFile file(fresh + "/player/mpv.conf");
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QByteArray was = file.readAll();
    file.close();
    QString text = QString::fromUtf8(was);
    text.replace(old + '/', fresh + "/player/", Qt::CaseInsensitive);
    text.replace(native(old + '/'), native(fresh + "/player/"), Qt::CaseInsensitive);
    if (text.toUtf8() == was)
        return;
    QSaveFile out(file.fileName());
    if (out.open(QIODevice::WriteOnly) && out.write(text.toUtf8()) >= 0)
        out.commit();
}

// -- the copy ------------------------------------------------------------------

// What went wrong, or empty. Told how far it is, 0 to 100.
QString copyAll(const QString &old, const QString &fresh, const std::function<void(int)> &at)
{
    const QStringList files = filesIn(old);
    struct Copy { QString from, to; qint64 size; };
    QList<Copy> copies;
    QStringList manifest;
    qint64 total = 0;
    Copy app;
    for (const QString &rel : files) {
        const auto place = newPlace(rel);
        if (!place)
            continue;
        manifest << rel;
        if (place->isEmpty())
            continue;
        const Copy one{old + '/' + rel, fresh + '/' + *place, QFileInfo(old + '/' + rel).size()};
        total += one.size;
        if (same(one.from, QCoreApplication::applicationFilePath()))
            app = one;
        else
            copies << one;
    }
    QFile::remove(fresh + kManifest);
    QFile::remove(app.to);
    if (!QDir().mkpath(fresh + "/update"))
        return T("Windows does not let a folder be made at %1.").arg(native(fresh));
    const QStorageInfo disk(fresh);
    if (disk.isValid() && disk.bytesAvailable() < total + (50 << 20))
        return T("There is not enough room on %1: about %2 MB is needed for a moment.")
            .arg(native(disk.rootPath())).arg((total >> 20) + 50);
    qint64 done = 0;
    const auto bring = [&](const Copy &one) -> QString {
        QDir().mkpath(QFileInfo(one.to).absolutePath());
        SetFileAttributesW(wide(native(one.to)), FILE_ATTRIBUTE_NORMAL);
        // Held for a moment by Defender or a player closing: asked again.
        DWORD error = 0;
        for (int tries = 0; tries < 6; ++tries) {
            error = CopyFileW(wide(native(one.from)), wide(native(one.to)), FALSE) ? 0 : GetLastError();
            if (!error && sum(one.from) != sum(one.to))
                error = ERROR_CRC;
            if (!error || error == ERROR_DISK_FULL)
                break;
            QThread::msleep(500);
        }
        if (error)
            return T("%1 could not be copied: %2").arg(QFileInfo(one.from).fileName(), windowsSays(error));
        done += one.size;
        at(int(done * 100 / qMax<qint64>(1, total)));
        return {};
    };
    for (const Copy &one : std::as_const(copies))
        if (const QString wrong = bring(one); !wrong.isEmpty())
            return wrong;
    turnConf(old, fresh);
    QFile marker(fresh + kMarker);
    if (!marker.exists() && marker.open(QIODevice::WriteOnly)) {
        marker.write("Ghost Engine's folder: uninstall.bat removes all of it.\r\n");
        marker.close();
        SetFileAttributesW(wide(native(marker.fileName())), FILE_ATTRIBUTE_HIDDEN);
    }
    // Written when all is there: what the new one may delete.
    QSaveFile list(fresh + kManifest);
    if (!list.open(QIODevice::WriteOnly) || list.write((old + '\n' + manifest.join('\n')).toUtf8()) < 0 || !list.commit())
        return T("%1 could not be copied: %2").arg(QStringLiteral("moved-from.txt"), list.errorString());
    // Last of all, and under its name only when whole: with it the new place
    // counts as made (whole()), without it a copy broken off starts over.
    const QString name = app.to;
    app.to += QStringLiteral(".new");
    if (const QString wrong = bring(app); !wrong.isEmpty())
        return wrong;
    if (!MoveFileExW(wide(native(app.to)), wide(native(name)), MOVEFILE_REPLACE_EXISTING))
        return T("%1 could not be copied: %2").arg(QFileInfo(name).fileName(), windowsSays(GetLastError()));
    return {};
}

// An install that can be opened is there: this copy, made before and broken
// off after its end, or one that setup put there.
bool whole(const QString &fresh, const QString &exe)
{
    return QFileInfo::exists(exe) && QFileInfo::exists(fresh + "/player/mpv.exe");
}

// -- the window ----------------------------------------------------------------

class Window : public QDialog {
public:
    explicit Window(const QString &heading, QWidget *parent = nullptr) : QDialog(parent)
    {
        setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setWindowTitle(QStringLiteral("Ghost Engine"));
        setFixedWidth(520);
        auto *all = new QVBoxLayout(this);
        all->setContentsMargins(28, 24, 28, 22);
        all->setSpacing(14);
        title = new QLabel(heading);
        title->setObjectName("sectionTitle");
        title->setWordWrap(true);
        title->setContentsMargins(0, 0, 0, 0);
        title->setStyleSheet("padding: 0; margin: 0;");
        title->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        text = new QLabel;
        text->setObjectName("statLabel");
        text->setWordWrap(true);
        text->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
        bar = new QProgressBar;
        bar->setTextVisible(false);
        bar->setFixedHeight(6);
        bar->setStyleSheet(QStringLiteral("QProgressBar { background: %1; border: none; border-radius: 3px; }"
                                          "QProgressBar::chunk { background: %2; border-radius: 3px; }")
                               .arg(theme::c().track.name(), theme::accent().name()));
        row = new QHBoxLayout;
        row->setSpacing(10);
        row->addStretch();
        all->addWidget(title);
        all->addWidget(text);
        all->addWidget(bar);
        all->addLayout(row);
        ghost::dragFromAnywhere(this);
    }
    QPushButton *button(const QString &words, bool main)
    {
        auto *b = new QPushButton(words);
        ghost::styleButton(b, main);
        b->setCursor(Qt::PointingHandCursor);
        row->addWidget(b);
        buttons << b;
        return b;
    }
    // As tall as what it says now.
    void fit()
    {
        layout()->activate();
        resize(width(), layout()->totalHeightForWidth(width()));
    }
    void clearButtons()
    {
        for (QPushButton *b : std::as_const(buttons))
            b->deleteLater();
        buttons.clear();
    }

    QLabel *title, *text;
    QProgressBar *bar;
    QHBoxLayout *row;
    QList<QPushButton *> buttons;
    bool closable = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(theme::c().line, 1));
        p.setBrush(theme::c().popup);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
    }
    void reject() override
    {
        if (closable)
            QDialog::reject();
    }
};

QString versionIn(const QString &file)
{
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}

// -- the old folder goes --------------------------------------------------------

// Programs still running from there hold their files: a player that played
// on through the update, a yt-dlp it had asked.
void closeFrom(const QString &old, const QString &fresh)
{
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W one{sizeof(one)};
    for (BOOL more = Process32FirstW(all, &one); more; more = Process32NextW(all, &one)) {
        if (one.th32ProcessID == GetCurrentProcessId())
            continue;
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, one.th32ProcessID);
        if (!process)
            continue;
        wchar_t name[MAX_PATH * 2] = {};
        DWORD size = MAX_PATH * 2;
        if (QueryFullProcessImageNameW(process, 0, name, &size)) {
            const QString path = QDir::fromNativeSeparators(QString::fromWCharArray(name, int(size)));
            if (path.startsWith(old + '/', Qt::CaseInsensitive) && !(same(old, fresh) && inNewLayout(path.mid(old.size() + 1)))) {
                // The one that made the copy closes by itself.
                if (WaitForSingleObject(process, path.endsWith(QLatin1String("GhostEngine.exe"), Qt::CaseInsensitive) ? 8000 : 0) != WAIT_OBJECT_0) {
                    TerminateProcess(process, 0);
                    WaitForSingleObject(process, 3000);
                }
            }
        }
        CloseHandle(process);
    }
    CloseHandle(all);
}

struct Cleared {
    bool played = false;   // mpv runs here
    int stuck = 0;         // Ghost Engine's, still there
    bool others = false;   // files that are not
};

Cleared clearOld(const QString &old, const QString &fresh, const QStringList &manifest)
{
    Cleared out;
    QProcess mpv;
    const QString com = fresh + "/player/mpv.com";
    mpv.start(QFileInfo::exists(com) ? com : fresh + "/player/mpv.exe", {"--version"});
    out.played = mpv.waitForFinished(30000) && mpv.exitStatus() == QProcess::NormalExit && mpv.exitCode() == 0;
    if (!out.played)
        return out;
    closeFrom(old, fresh);
    QSet<QString> dirs;
    for (const QString &rel : manifest) {
        // Only names this knows, and only once their copy is here.
        const auto place = newPlace(rel);
        if (!place || rel.contains(QLatin1String("..")) || inNewLayout(rel))
            continue;
        const QString path = old + '/' + rel;
        if (!QFileInfo::exists(path) || (!place->isEmpty() && !QFileInfo::exists(fresh + '/' + *place)))
            continue;
        SetFileAttributesW(wide(native(path)), FILE_ATTRIBUTE_NORMAL);
        bool gone = false;
        for (int tries = 0; tries < 4 && !(gone = DeleteFileW(wide(native(path)))); ++tries)
            QThread::msleep(300);
        out.stuck += !gone;
        for (QString dir = rel.section('/', 0, -2); !dir.isEmpty(); dir = dir.section('/', 0, -2))
            dirs.insert(dir);
    }
    QStringList deepest(dirs.begin(), dirs.end());
    std::sort(deepest.begin(), deepest.end(), [](const QString &a, const QString &b) { return a.count('/') > b.count('/'); });
    for (const QString &dir : std::as_const(deepest)) {
        SetFileAttributesW(wide(native(old + '/' + dir)), FILE_ATTRIBUTE_NORMAL);
        RemoveDirectoryW(wide(native(old + '/' + dir)));   // only an empty one goes
    }
    if (!same(old, fresh)) {
        RemoveDirectoryW(wide(native(old)));
        for (const QString &rel : filesIn(old))
            out.others = out.others || !newPlace(rel);
    }
    return out;
}

void sayMoved(QWidget *parent, const QString &old, const QString &fresh, const Cleared &cleared)
{
    Window window(same(old, fresh) ? T("Ghost Engine's folder is in order") : T("Ghost Engine has moved"), parent);
    window.closable = true;
    window.bar->hide();
    const auto link = [](const QString &path) {
        return QStringLiteral("<a href=\"%1\" style=\"color: %2;\">%3</a>")
            .arg(QString::fromLatin1(QUrl::fromLocalFile(path).toEncoded()), theme::accentText().name(), native(path).toHtmlEscaped());
    };
    QStringList lines;
    if (same(old, fresh)) {
        lines << T("The app, the player and its tools each have a folder of their own now:") << link(fresh);
    } else {
        const bool there = QFileInfo::exists(old);
        lines << T("From:") + "<br>" + (there ? link(old) : native(old).toHtmlEscaped() + "  ·  " + T("deleted"))
              << T("To:") + "<br>" + link(fresh);
        if (cleared.others)
            lines << T("The files in the old folder that are yours were left there.");
    }
    if (cleared.stuck)
        lines << T("Some of the old files are in use; they are deleted the next time Ghost Engine opens.");
    lines << T("Your playlists and settings are as they were.");
    window.text->setText(lines.join("<br><br>"));
    QObject::connect(window.text, &QLabel::linkActivated, [](const QString &url) { QDesktopServices::openUrl(QUrl(url)); });
    QObject::connect(window.button(T("OK"), true), &QPushButton::clicked, &window, &QDialog::accept);
    window.fit();
    window.exec();
}

} // namespace

bool needed()
{
    if (places::settled())
        return false;
    const QDir here(QCoreApplication::applicationDirPath());
    return here.exists("mpv.exe") && here.exists("scripts/ghost.lua");
}

int run(const QStringList &files)
{
    // Opened twice while it moves: the first goes on.
    QLockFile lock(QDir::temp().filePath("ghost-engine-move.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        return 0;
    const QString old = QDir::cleanPath(QCoreApplication::applicationDirPath());
    const QString fresh = targetFor(old);
    const QString exe = fresh + "/app/" + QFileInfo(QCoreApplication::applicationFilePath()).fileName();

    const QString heading = same(old, fresh) ? T("Ghost Engine is putting its folder in order") : T("Ghost Engine is moving to its new place");
    Window window(heading);
    const QString about = (same(old, fresh) ? QString() : native(old) + QStringLiteral("\n\u2192  ") + native(fresh) + "\n\n") +
                          T("This takes a moment and happens once. Your playlists and settings stay as they are.");
    QPointer<QThread> worker;
    bool moved = false;
    // What a copy that fails may take away again: only a folder it made.
    const bool ours = !QFileInfo::exists(fresh) || QDir(fresh).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    std::function<void()> begin = [&] {
        window.clearButtons();
        window.title->setText(heading);
        window.text->setText(about);
        window.bar->show();
        window.bar->setValue(0);
        window.closable = false;
        window.fit();
        // Everything by reference is this function's, which waits for the thread:
        // a copy of the thread's own is gone by the time its answer is read.
        worker = QThread::create([&] {
            const QString wrong = whole(fresh, exe) ? QString() : copyAll(old, fresh, [&window](int percent) {
                QMetaObject::invokeMethod(&window, [&window, percent] { window.bar->setValue(percent); });
            });
            if (wrong.isEmpty()) {
                turnShortcuts(old, fresh);
                turnFileTypes(old, fresh);
            }
            QMetaObject::invokeMethod(&window, [&, wrong] {
                if (wrong.isEmpty() && QProcess::startDetached(exe, files)) {
                    moved = true;
                    window.accept();
                    return;
                }
                // The old folder is as it was; what was copied is of no use.
                if (ours && !same(old, fresh))
                    QDir(fresh).removeRecursively();
                window.closable = true;
                window.bar->hide();
                window.title->setText(same(old, fresh) ? T("The folder could not be put in order") : T("Ghost Engine could not be moved"));
                window.text->setText(T("Nothing was changed; all of it is where it was.") + "\n\n" +
                                     (wrong.isEmpty() ? T("The copy could not be opened.") : wrong));
                QObject::connect(window.button(T("Close"), false), &QPushButton::clicked, &window, [&] { window.done(0); });
                if (const QString before = versionIn(old + "/.previous/files/VERSION"); !before.isEmpty() && QFileInfo::exists(old + "/update.ps1"))
                    QObject::connect(window.button(T("Back to %1").arg(before), false), &QPushButton::clicked, &window, [&] {
                        QProcess::startDetached("powershell.exe", {"-NoProfile", "-ExecutionPolicy", "Bypass", "-File", native(old + "/update.ps1"),
                                                                   "-Back", "-Unattended", "-Reopen", native(old + "/GhostEngine.exe")});
                        window.done(0);
                    });
                QObject::connect(window.button(T("Try again"), true), &QPushButton::clicked, &window, [&] { begin(); });
                window.fit();
            });
        });
        QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    };
    QTimer::singleShot(0, &window, [&] { begin(); });
    window.exec();
    if (worker)
        worker->wait();
    return moved ? 0 : 1;
}

void finish(QWidget *window)
{
    QFile file(places::root() + kManifest);
    if (!places::settled() || !file.open(QIODevice::ReadOnly))
        return;
    QStringList manifest = QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
    file.close();
    if (manifest.isEmpty())
        return;
    const QString old = manifest.takeFirst(), fresh = places::root();
    QElapsedTimer open;
    open.start();
    QThread *worker = QThread::create([=, guard = QPointer<QWidget>(window)] {
        const Cleared cleared = clearOld(old, fresh, manifest);
        QMetaObject::invokeMethod(qApp, [=] {
            if (!cleared.played)
                return;   // nothing was deleted; the next start looks again
            // Told once; what is stuck is tried at the next few starts.
            QSettings settings;
            const int tries = settings.value("move/tries").toInt() + 1;
            settings.setValue("move/tries", tries);
            if (!cleared.stuck || tries >= 5)
                QFile::remove(fresh + kManifest);
            if (!cleared.stuck || tries >= 5)
                settings.remove("move/tries");
            if (tries != 1)
                return;
            // After What's new, which comes 1.5 s after the window: on a fast
            // disk the old folder is gone sooner, and the two came up one over
            // the other (Batin's PC, 2026-12-29).
            auto *turn = new QTimer(guard ? static_cast<QObject *>(guard) : qApp);
            QObject::connect(turn, &QTimer::timeout, turn, [=] {
                if (open.elapsed() < 2500 || QApplication::activeModalWidget() || !guard)
                    return;
                turn->deleteLater();
                turn->stop();
                sayMoved(guard, old, fresh, cleared);
            });
            turn->start(400);
        });
    });
    QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void listInWindows(const QString &name)
{
    const QString script = places::update() + "/uninstall.ps1";
    if (!places::settled() || !QFileInfo::exists(script))
        return;
    QSettings key("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + name, QSettings::NativeFormat);
    const auto say = [&key](const char *what, const QVariant &value) {
        if (key.value(what) != value)
            key.setValue(what, value);
    };
    say("DisplayName", name);
    say("DisplayVersion", QStringLiteral(GHOST_VERSION));
    say("DisplayIcon", native(QCoreApplication::applicationFilePath()));
    say("Publisher", QStringLiteral("TheTakanosu"));
    say("InstallLocation", native(places::root()));
    say("UninstallString", QStringLiteral("powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"%1\"").arg(native(script)));
    say("URLInfoAbout", QStringLiteral("https://github.com/TheTakanosu/Ghost-Engine"));
    say("NoModify", 1);
    say("NoRepair", 1);
}

} // namespace mover
