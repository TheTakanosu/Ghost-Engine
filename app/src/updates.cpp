#include "lang.h"
#include "updates.h"
#include "places.h"

#include "settings.h"
#include "ghostdialog.h"
#include "theme.h"

#include <QVersionNumber>
#include <QSettings>
#include <QAbstractButton>
#include <QApplication>
#include <QScrollBar>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QDesktopServices>
#include <QDate>
#include <QLocale>
#include <QRegularExpression>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>
#include <QTimer>

#include <memory>

namespace updates {

QString script()
{
    const QString path = places::update() + QStringLiteral("/update.ps1");
    return QFileInfo::exists(path) ? path : QString();
}

namespace {



QStringList powershell(const QStringList &args)
{
    return QStringList{"-NoProfile", "-ExecutionPolicy", "Bypass", "-File", QDir::toNativeSeparators(script())} + args;
}

} // namespace

QString previousVersion()
{
    QFile file(places::update() + QStringLiteral("/.previous/files/update/VERSION"));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
}

bool goBack()
{
    const QString app = places::root() + QStringLiteral("/app/GhostEngine.exe");
    return !script().isEmpty() &&
           QProcess::startDetached("powershell.exe", powershell({"-Back", "-Unattended", "-Reopen", QDir::toNativeSeparators(app)}));
}

void mendScript(QObject *owner, std::function<void(bool changed)> done)
{
    const QDir dir(places::update());
    if (!dir.exists("update.ps1") && !dir.exists("VERSION")) {
        done(false);
        return;   // no install here to mend
    }
    auto *net = new QNetworkAccessManager(owner);
    const auto get = [net](const QUrl &url) {
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "Ghost-Engine-MPV-Setup");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(20000);
        return net->get(request);
    };
    const auto finish = [net, done](bool changed) {
        net->deleteLater();
        done(changed);
    };
    QNetworkReply *list = get(QUrl(QStringLiteral("https://api.github.com/repos/TheTakanosu/Ghost-Engine/releases/latest")));
    QObject::connect(list, &QNetworkReply::finished, net, [list, get, finish, dir] {
        list->deleteLater();
        QString url, digest;
        for (const QJsonValue &v : QJsonDocument::fromJson(list->readAll()).object().value("assets").toArray())
            if (v.toObject().value("name").toString() == QLatin1String("update.ps1")) {
                url = v.toObject().value("browser_download_url").toString();
                digest = v.toObject().value("digest").toString().toLower();
            }
        const QString path = dir.filePath("update.ps1");
        const auto sum = [](const QByteArray &bytes) {
            return QStringLiteral("sha256:") + QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        };
        QFile here(path);
        if (url.isEmpty() || digest.isEmpty() || (here.open(QIODevice::ReadOnly) && sum(here.readAll()) == digest)) {
            finish(false);   // none published, out of reach, or the one here already
            return;
        }
        here.close();
        QNetworkReply *file = get(QUrl(url));
        QObject::connect(file, &QNetworkReply::finished, file, [file, finish, path, digest, sum] {
            file->deleteLater();
            const QByteArray bytes = file->readAll();
            QSaveFile out(path);
            finish(file->error() == QNetworkReply::NoError && sum(bytes) == digest && out.open(QIODevice::WriteOnly) &&
                   out.write(bytes) == bytes.size() && out.commit());
        });
    });
}

} // namespace updates

// -- checker -------------------------------------------------------------------

UpdateChecker::UpdateChecker(QObject *parent) : QObject(parent) {}

namespace {

// What the installed programs and GitHub answered, gathered as they come.
struct Answers {
    int left = 1;   // check() itself, until everything is asked
    QString ytdlp, mpv, node;
    bool ytdlpBlocked = false, mpvBlocked = false, nodeBlocked = false;
    QString ghostTag, ghostPage, ytdlpTag, mpvTag;
};

// "v1.3.0-beta.2" -> 1.3.0 and "beta.2"; a release sorts after its own
// pre-releases. The same rules as update.ps1's Read-Tag and Is-Newer.
struct Tag {
    QVersionNumber core;
    QString pre;
    bool valid() const { return core.segmentCount() >= 2; }
};

Tag readTag(QString tag)
{
    tag = tag.trimmed();
    if (tag.startsWith('v'))
        tag.remove(0, 1);
    return {QVersionNumber::fromString(tag.section('-', 0, 0)), tag.section('-', 1)};
}

bool isNewer(const Tag &a, const Tag &b)
{
    if (!b.valid())
        return true;
    if (a.core != b.core)
        return a.core > b.core;
    if (a.pre == b.pre)
        return false;
    if (a.pre.isEmpty() || b.pre.isEmpty())
        return a.pre.isEmpty();
    return a.pre > b.pre;
}

QString withoutV(const QString &tag)
{
    return tag.startsWith('v') ? tag.mid(1) : tag;
}

// Smart App Control refuses unsigned programs, mpv and yt-dlp among them: one
// it will not start cannot be mended by an update, so none is offered.
bool smartAppControlOn()
{
    return QSettings(QStringLiteral("HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Control\\CI\\Policy"),
                     QSettings::NativeFormat).value("VerifiedAndReputablePolicyState").toInt() == 1;
}

} // namespace

int UpdateChecker::newerCount() const
{
    int n = 0;
    for (const updates::Part &p : m_parts)
        n += p.newer;
    return n;
}

void UpdateChecker::check()
{
    if (m_checking)
        return;
    if (updates::script().isEmpty()) {
        mend();
        return;
    }
    m_checking = true;
    const QDir dir(places::root());
    const auto answers = std::make_shared<Answers>();
    const auto done = [this, answers, dir] {
        if (--answers->left > 0)
            return;
        m_checking = false;
        m_parts.clear();

        QFile file(dir.filePath("update/VERSION"));
        const QString installed = file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
        m_parts.append({"ghost", "Ghost Engine", withoutV(installed), withoutV(answers->ghostTag),
                        !answers->ghostTag.isEmpty() && isNewer(readTag(answers->ghostTag), readTag(installed)),
                        answers->ghostPage});

        m_parts.append({"ytdlp", "yt-dlp", answers->ytdlp, answers->ytdlpTag,
                        !answers->ytdlpTag.isEmpty() && !answers->ytdlpBlocked &&
                            (answers->ytdlp != answers->ytdlpTag || !dir.exists("tools/yt-dlp/_internal")), QString()});

        if (dir.exists("player/mpv.exe")) {
            static const QRegularExpression builtOn(QStringLiteral("built on (\\w{3})\\s+(\\d{1,2})\\s+(\\d{4})"));
            const QRegularExpressionMatch m = builtOn.match(answers->mpv);
            const QDate built = m.hasMatch() ? QLocale::c().toDate(m.captured(1) + ' ' + m.captured(2) + ' ' + m.captured(3),
                                                                  T("MMM d yyyy"))
                                             : QDate();
            const QDate latest = QDate::fromString(answers->mpvTag, QStringLiteral("yyyyMMdd"));
            m_parts.append({"mpv", "mpv", built.toString(Qt::ISODate), latest.toString(Qt::ISODate),
                            latest.isValid() && !answers->mpvBlocked && (!built.isValid() || built.daysTo(latest) > 30),
                            QString()});
        }

        if (dir.exists("tools/node/node.exe")) {
            const QVersionNumber version = QVersionNumber::fromString(withoutV(answers->node));
            m_parts.append({"node", "node", withoutV(answers->node), QString(),
                            !version.isNull() && version.majorVersion() < 22, QString()});
        }
        emit finished(true);
    };

    // The installed programs, each asked its version.
    const auto ask = [this, answers, done, dir](const QString &exe, QString Answers::*says, bool Answers::*blocked) {
        if (!dir.exists(exe))
            return;
        ++answers->left;
        auto *process = new QProcess(this);
        connect(process, &QProcess::finished, this, [process, answers, done, says] {
            (*answers).*says = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
            process->deleteLater();
            done();
        });
        connect(process, &QProcess::errorOccurred, this, [process, answers, done, blocked](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart)
                return;   // finished() follows
            (*answers).*blocked = smartAppControlOn();
            process->deleteLater();
            done();
        });
        QTimer::singleShot(30000, process, [process] { process->kill(); });
        process->start(dir.filePath(exe), {"--version"});
    };
    ask("tools/yt-dlp/yt-dlp.exe", &Answers::ytdlp, &Answers::ytdlpBlocked);
    // mpv.exe built since 2026-12-10 is a window program and prints nothing;
    // mpv.com beside it is its console front.
    ask(dir.exists("player/mpv.com") ? "player/mpv.com" : "player/mpv.exe", &Answers::mpv, &Answers::mpvBlocked);
    ask("tools/node/node.exe", &Answers::node, &Answers::nodeBlocked);

    // What is out, from GitHub. One that cannot be reached has no "latest".
    if (!m_net)
        m_net = new QNetworkAccessManager(this);
    const auto get = [this, answers, done](const QString &path, std::function<void(const QJsonDocument &)> read) {
        ++answers->left;
        QNetworkRequest request(QUrl(QStringLiteral("https://api.github.com/repos/") + path));
        request.setHeader(QNetworkRequest::UserAgentHeader, "Ghost-Engine-MPV-Setup");
        request.setRawHeader("Accept", "application/vnd.github+json");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(20000);
        QNetworkReply *reply = m_net->get(request);
        connect(reply, &QNetworkReply::finished, this, [reply, read, done] {
            if (reply->error() == QNetworkReply::NoError)
                read(QJsonDocument::fromJson(reply->readAll()));
            reply->deleteLater();
            done();
        });
    };
    get("TheTakanosu/Ghost-Engine/releases?per_page=20", [answers](const QJsonDocument &json) {
        for (const QJsonValue &v : json.array()) {
            const QJsonObject o = v.toObject();
            const QString tag = o.value("tag_name").toString();
            if (o.value("draft").toBool() || o.value("prerelease").toBool() || !readTag(tag).valid() ||
                !isNewer(readTag(tag), readTag(answers->ghostTag)))
                continue;
            answers->ghostTag = tag;
            answers->ghostPage = o.value("html_url").toString();
        }
    });
    get("yt-dlp/yt-dlp/releases/latest", [answers](const QJsonDocument &json) {
        answers->ytdlpTag = json.object().value("tag_name").toString();
    });
    get("shinchiro/mpv-winbuild-cmake/releases?per_page=1", [answers](const QJsonDocument &json) {
        answers->mpvTag = json.array().first().toObject().value("tag_name").toString();
    });
    done();
}

void UpdateChecker::mend()
{
    // The script that does the updating is gone. Once a run, the published
    // one is fetched in its place.
    if (m_mended) {
        emit finished(false);
        return;
    }
    m_mended = true;
    updates::mendScript(this, [this](bool changed) {
        if (changed)
            check();
        else
            emit finished(false);
    });
}

// -- dialog --------------------------------------------------------------------

namespace {

// A tick box drawn as the app draws its controls: a rounded square, filled
// with the accent and a white tick when on, faint when it cannot be ticked.
class TickBox : public QAbstractButton {
public:
    TickBox()
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(18, 18);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF box = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        if (isChecked()) {
            p.setPen(Qt::NoPen);
            p.setBrush(theme::accent());
            p.drawRoundedRect(box, 4, 4);
            QPen tick(theme::c().onAccent, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(tick);
            p.drawPolyline(QPolygonF{{box.left() + 3.6, box.center().y() + 0.2},
                                     {box.left() + 6.4, box.bottom() - 3.6},
                                     {box.right() - 3.2, box.top() + 4}});
        } else {
            p.setPen(QPen(isEnabled() ? theme::c().faint : theme::c().track, 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(box, 4, 4);
        }
    }
};

QLabel *text(const QString &html, qreal points, const QColor &colour, int weight = QFont::Normal)
{
    auto *label = new QLabel(html);
    QFont f = label->font();
    f.setPointSizeF(points);
    f.setWeight(QFont::Weight(weight));
    label->setFont(f);
    label->setStyleSheet(QStringLiteral("QLabel { color: %1; background: transparent; }").arg(colour.name()));
    label->setWordWrap(true);
    return label;
}

// The update to a version that did not land (1.6, update safety): what is
// installed still runs, and the way on is shown without the script, which
// may be what broke: the release's page and its setup, which installs over
// this one and keeps the playlists, settings and mpv.conf.
class UnfinishedDialog : public QDialog {
public:
    UnfinishedDialog(const QString &now, const QString &wanted, const QString &page, QWidget *parent)
        : QDialog(parent)
    {
        setWindowTitle(T("Update"));
        setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setFixedWidth(430);
        const QString link = QStringLiteral("color: %1; text-decoration: none;").arg(theme::accentText().name());
        const QString setup = QStringLiteral("https://github.com/TheTakanosu/Ghost-Engine/releases/download/v%1/"
                                             "Ghost-Engine-Install.zip").arg(wanted);
        auto *title = text(T("The update to %1 didn't finish").arg(wanted.toHtmlEscaped()), 13,
                           theme::c().textBright, QFont::DemiBold);
        auto *about = text(T("Ghost Engine is still %1 and works as before. Try again from Updates; "
                                          "the update window's red lines said what stopped it.").arg(now.toHtmlEscaped()),
                           10, theme::c().textBody);
        auto *way = text(T("If it stops again: download the <a href='%1' style='%3'>%2 setup</a>, unzip it "
                                        "and run install.bat. It installs over this one; your playlists, settings and "
                                        "mpv.conf stay. <a href='%4' style='%3'>Release page</a>")
                             .arg(setup, wanted.toHtmlEscaped(), link, page),
                         10, theme::c().textBody);
        way->setTextFormat(Qt::RichText);
        way->setOpenExternalLinks(true);
        auto *later = new QPushButton(T("Close"));
        auto *again = new QPushButton(T("Try again"));
        const QString shape = QStringLiteral("min-height: 36px; max-height: 36px; padding: 0 20px; border-radius: 9px;"
                                             " font-size: 10.5pt; font-weight: 600;");
        theme::style(later, QStringLiteral("QPushButton { %1 color: %2; background: transparent; border: 1px solid @tick; }"
                                           "QPushButton:hover { background: @raised; }").arg(shape, theme::c().textBright.name()));
        theme::style(again, QStringLiteral("QPushButton { %1 color: @onAccent; background: %2; border: none; }"
                                           "QPushButton:hover { background: @accentHover; }").arg(shape, theme::accent().name()));
        for (QPushButton *b : {later, again})
            b->setCursor(Qt::PointingHandCursor);
        connect(later, &QPushButton::clicked, this, &QDialog::reject);
        connect(again, &QPushButton::clicked, this, &QDialog::accept);
        auto *buttons = new QHBoxLayout;
        buttons->setSpacing(10);
        buttons->addStretch();
        buttons->addWidget(later);
        buttons->addWidget(again);
        auto *box = new QVBoxLayout(this);
        box->setContentsMargins(24, 18, 24, 22);
        box->setSpacing(0);
        box->addWidget(title);
        box->addSpacing(8);
        box->addWidget(about);
        box->addSpacing(10);
        box->addWidget(way);
        box->addSpacing(18);
        box->addLayout(buttons);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(theme::c().line, 1));
        p.setBrush(theme::c().popup);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton)
            m_dragFrom = event->globalPosition().toPoint() - frameGeometry().topLeft();
        QDialog::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if ((event->buttons() & Qt::LeftButton) && !m_dragFrom.isNull())
            move(event->globalPosition().toPoint() - m_dragFrom);
    }

private:
    QPoint m_dragFrom;
};

} // namespace

bool UpdateDialog::showIfUnfinished(QWidget *parent)
{
    QSettings settings;
    const QString wanted = settings.value("updates/pending").toString();
    const QString page = settings.value("updates/pendingPage").toString();
    settings.remove("updates/pending");
    settings.remove("updates/pendingPage");
    const QString now = QStringLiteral(GHOST_VERSION);
    if (wanted.isEmpty() || QVersionNumber::fromString(now) >= QVersionNumber::fromString(wanted))
        return false;
    UnfinishedDialog dialog(now, wanted,
                            page.isEmpty() ? QStringLiteral("https://github.com/TheTakanosu/Ghost-Engine/releases/tag/v%1").arg(wanted)
                                           : page,
                            parent);
    return dialog.exec() == QDialog::Accepted;
}

UpdateDialog::UpdateDialog(const QList<updates::Part> &parts, QWidget *parent) : QDialog(parent)
{
    ghost::dragFromAnywhere(this);
    setWindowTitle(T("Updates"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(430);

    bool anyNewer = false;
    for (const updates::Part &p : parts)
        anyNewer = anyNewer || p.newer;

    auto *title = text(T("Updates"), 13, theme::c().textBright, QFont::DemiBold);
    auto *close = new QPushButton(QChar(0xE711));
    close->setCursor(Qt::PointingHandCursor);
    close->setFixedSize(28, 28);
    close->setToolTip(T("Close"));
    close->setStyleSheet(theme::css(QStringLiteral(
        "QPushButton { font-family: 'Segoe Fluent Icons', 'Segoe MDL2 Assets'; font-size: 10pt; color: %1;"
        " background: transparent; border: none; border-radius: 14px; }"
        "QPushButton:hover { background: @raised; color: %2; }").arg(theme::c().muted.name(), theme::c().textBright.name())));
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    auto *head = new QHBoxLayout;
    head->addWidget(title, 1);
    head->addWidget(close, 0, Qt::AlignTop);
    auto *about = text(anyNewer ? T("Pick what to update. Each download is checked against its SHA-256.")
                                : T("Everything is up to date."), 10, theme::c().textBody);

    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(24, 18, 18, 22);
    box->setSpacing(0);
    box->addLayout(head);
    box->addSpacing(2);
    box->addWidget(about);
    box->addSpacing(16);

    // A second line on what each part is for, so a tick is an informed one.
    const auto what = [](const QString &key) -> QString {
        if (key == "ghost") return T("The app restarts");
        if (key == "ytdlp") return T("Keeps YouTube working · no restart");
        if (key == "mpv") return T("Optional · closes the player");
        return T("Answers YouTube's JavaScript checks · no restart");
    };
    const QString link = QStringLiteral("color: %1; text-decoration: none;").arg(theme::accentText().name());
    for (const updates::Part &p : parts) {
        auto *tick = new TickBox;
        tick->setChecked(p.newer && (p.key == "ghost" || p.key == "ytdlp"));
        tick->setEnabled(p.newer);
        auto *words = new QVBoxLayout;
        words->setSpacing(2);
        if (p.newer) {
            const QString versions = p.latest.isEmpty() ? p.installed + T(" · too old")
                                                        : p.installed + QStringLiteral(" → ") + p.latest;
            words->addWidget(text(QStringLiteral("<span style='color:%1; font-weight:700'>%2</span>"
                                                 "&nbsp;&nbsp;<span style='color:%3'>%4</span>")
                                      .arg(theme::c().textBright.name(), p.name.toHtmlEscaped(), theme::c().textBody.name(), versions.toHtmlEscaped()),
                                  10.5, theme::c().textBright));
            QString line = what(p.key);
            if (!p.notes.isEmpty())
                line += T(" · <a href='%1' style='%2'>What's new</a>").arg(p.notes, link);
            auto *second = text(line, 9.5, theme::c().muted);
            second->setTextFormat(Qt::RichText);
            second->setOpenExternalLinks(true);
            words->addWidget(second);
        } else {
            const QString state = p.latest.isEmpty() && p.key != "node" ? T("couldn't check for now")
                                                                        : T("up to date");
            words->addWidget(text(QStringLiteral("%1 %2 · %3").arg(p.name, p.installed, state).toHtmlEscaped(), 10.5, theme::c().muted));
        }
        auto *row = new QHBoxLayout;
        row->setSpacing(12);
        row->addWidget(tick, 0, Qt::AlignTop);
        row->addLayout(words, 1);
        box->addLayout(row);
        box->addSpacing(12);
        m_rows.append({p, tick});
    }

    m_status = text(QString(), 9.5, theme::c().textBody);
    m_status->hide();
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMinimumHeight(110);
    theme::style(m_log, QStringLiteral("QPlainTextEdit { background: @window; color: %1; border: 1px solid "
                                        "@line; border-radius: 8px; padding: 6px; font-size: 9pt; }")
                             .arg(theme::c().textBody.name()));
    m_log->hide();
    box->addWidget(m_status);
    box->addWidget(m_log);

    // Later outlined, Update filled with the accent: one strong button.
    m_later = new QPushButton(anyNewer ? T("Later") : T("Close"));
    m_update = new QPushButton;
    const QString shape = QStringLiteral("min-height: 36px; max-height: 36px; padding: 0 20px; border-radius: 9px;"
                                         " font-size: 10.5pt; font-weight: 600;");
    theme::style(m_later, QStringLiteral(
        "QPushButton { %1 color: %2; background: transparent; border: 1px solid @tick; }"
        "QPushButton:hover { background: @raised; }").arg(shape, theme::c().textBright.name()));
    theme::style(m_update, QStringLiteral(
        "QPushButton { %1 color: @onAccent; background: %2; border: none; }"
        "QPushButton:hover { background: @accentHover; }"
        "QPushButton:disabled { background: @track; color: @muted; }").arg(shape, theme::accent().name()));
    for (QPushButton *b : {m_later, m_update})
        b->setCursor(Qt::PointingHandCursor);
    m_update->setVisible(anyNewer);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(10);
    buttons->addStretch();
    buttons->addWidget(m_later);
    buttons->addWidget(m_update);
    box->addSpacing(6);
    box->addLayout(buttons);

    const auto count = [this] {
        int n = 0;
        for (const auto &[part, tick] : m_rows)
            n += tick->isChecked();
        m_update->setText(n ? T("Update %1").arg(n) : T("Update"));
        m_update->setEnabled(n > 0);
    };
    for (const auto &[part, tick] : m_rows)
        connect(tick, &QAbstractButton::toggled, this, count);
    count();
    connect(m_later, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_update, &QPushButton::clicked, this, &UpdateDialog::start);
}

void UpdateDialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(theme::c().line, 1));
    p.setBrush(theme::c().popup);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
}

void UpdateDialog::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        m_dragFrom = event->globalPosition().toPoint() - frameGeometry().topLeft();
    QDialog::mousePressEvent(event);
}

void UpdateDialog::mouseMoveEvent(QMouseEvent *event)
{
    if ((event->buttons() & Qt::LeftButton) && !m_dragFrom.isNull())
        move(event->globalPosition().toPoint() - m_dragFrom);
}

void UpdateDialog::start()
{
    QStringList keys;
    for (const auto &[part, tick] : m_rows)
        if (tick->isChecked())
            keys << part.key;
    if (keys.isEmpty())
        return;
    // A broken script cannot update itself out of it, and the check no longer
    // runs it to find out: the published one is put in its place first. Not
    // on a test build ahead of the last release, whose own script is newer.
    bool behind = true;
    for (const auto &[part, tick] : m_rows)
        if (part.key == "ghost")
            behind = !part.latest.isEmpty() && !isNewer(readTag(part.installed), readTag(part.latest));
    if (!behind) {
        run(keys);
        return;
    }
    m_update->setEnabled(false);
    updates::mendScript(this, [this, keys](bool) {
        m_update->setEnabled(true);
        run(keys);
    });
}

void UpdateDialog::run(const QStringList &keys)
{
    if (keys.contains("mpv") && onStopPlayer)
        onStopPlayer();

    // The app replaces itself: it cannot stay open for that, so the script
    // runs in a window of its own, then opens the app (the installed one).
    if (keys.contains("ghost")) {
        const QString installed = places::root() + QStringLiteral("/app/GhostEngine.exe");
        const QString reopen = QFileInfo::exists(installed) ? installed : QCoreApplication::applicationFilePath();
        const QStringList args = updates::powershell({"-Only", keys.join(','), "-Unattended",
                                                      "-Reopen", QDir::toNativeSeparators(reopen)});
        // What it is meant to become, for the app that opens afterwards: still
        // older than this, it says so and shows the way on (showIfUnfinished).
        for (const auto &[part, tick] : m_rows)
            if (part.key == "ghost" && !part.latest.isEmpty()) {
                QSettings().setValue("updates/pending", part.latest);
                QSettings().setValue("updates/pendingPage", part.notes);
            }
        if (QProcess::startDetached("powershell.exe", args)) {
            accept();
            if (onQuitForUpdate)
                onQuitForUpdate();
        } else {
            QSettings().remove("updates/pending");
            QSettings().remove("updates/pendingPage");
            m_status->setText(T("Could not start update.ps1. Run update.bat in the update folder instead."));
            m_status->show();
        }
        return;
    }

    // The rest updates in place, with the script's lines shown as they come.
    for (const auto &[part, tick] : m_rows)
        tick->setEnabled(false);
    m_update->setEnabled(false);
    m_update->setText(T("Updating..."));
    m_later->setEnabled(false);
    // The window grows for what it shows now (the log, later the status's
    // wrapped lines), as wide as it is: it kept its height, and Close sat
    // over the log's last line (Batin, 2026-12-11).
    const auto grow = [this] {
        layout()->activate();
        const int wanted = layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(width())
                                                          : layout()->totalSizeHint().height();
        if (wanted > height())
            resize(width(), wanted);
    };
    m_log->show();
    QTimer::singleShot(0, this, grow);
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyRead, this, [this] {
        for (const QString &line : QString::fromUtf8(m_process->readAll()).split('\n', Qt::SkipEmptyParts))
            if (!line.trimmed().isEmpty())
                m_log->appendPlainText(line.trimmed());
    });
    connect(m_process, &QProcess::finished, this, [this, grow](int code) {
        // update.ps1 exits with 1 when a part was not updated (1.6; before, 0 always).
        m_status->setText(code == 0 ? T("Done. A list that is playing picks the new yt-dlp up from its next song.")
                                    : T("Something was not updated; the lines above say why. Try again later, or run "
                                      "update.bat in the update folder."));
        m_status->show();
        m_update->hide();
        m_later->setText(T("Close"));
        m_later->setEnabled(true);
        QTimer::singleShot(0, this, grow);
    });
    m_process->start("powershell.exe", updates::powershell({"-Only", keys.join(','), "-Unattended"}));
}

// -- what's new ------------------------------------------------------------------

namespace {

// What each version brings, as its window says it, oldest first. Someone
// coming from further back sees every version's lines since theirs; a
// version with nothing to tell (1.3.2 only mends the installer) adds none.
const QList<QPair<QString, QStringList>> &allNotes()
{
    static const QList<QPair<QString, QStringList>> notes = {
        {QStringLiteral("1.3.1"), {
            "Themes: Purple, Black, Light, or Match Windows. Settings > Appearance.",
            "History on your profile, and your top videos apart from your top songs.",
            "The playlist you play moves to the top of your library.",
            "Pick up where you left off: what played last waits in the player bar.",
            "Fixed: a video list opened after songs played as videos had no picture.",
        }},
        {QStringLiteral("1.3.3"), {
            "Maximised on your second screen, the app now stays there when you minimise it and bring it back (Win+number, the taskbar).",
            "Song lists play with no mpv window by default on new installs. Yours stays as you had it.",
            "Installing and updating work on older Windows 10, and keep going when GitHub's download link fails.",
        }},
        {QStringLiteral("1.3.4"), {
            "Search YouTube Music from the box at the top: a song plays with its radio, a playlist can be previewed and saved to your library. Paste a YouTube link to open it.",
            "Your library has its own search, and long titles are shortened instead of cut.",
            "Accent colour of your own: follow the theme, pick one of eight, or set any RGB/hex. Settings > Appearance.",
            "Keyboard shortcuts page (Ctrl+/): change any key, mouse back/forward buttons included.",
            "Settings: how far the arrow keys seek, subtitles on or off with your language order, and opening Ghost Engine when Windows starts.",
        }},
        {QStringLiteral("1.4.0"), {
            "A YouTube side: the video button at the top switches between Music and YouTube, each with its own menu. Home, History, Watch later and your video lists.",
            "Search all of YouTube, also from the middle of the window (Ctrl+K), with what you searched before and suggestions. Settings > Appearance picks the country results are ranked for.",
            "Follow channels: right-click a video or use Follow under it. Following shows their latest videos, a channel's picture opens its page, and a channel live now is marked in red.",
            "A channel's own page: its banner, picture, about, links and videos, its stream first when it is live. The folded YouTube menu shows the channels you follow as pictures.",
            "Back and Forward at the top left, also Alt+Left / Alt+Right and a mouse's side buttons, through lists, searches, channels and pages in both layouts.",
            "A \"Now playing\" island at the top while you are away from the video: hover it for the picture, the controls, Open and Mini player.",
            "Streams on air open at what is on air now, sound and picture in step. Paused or wound back, \"Go live\" takes you back. A radio played as sound starts live too.",
            "The quality menu offers only the qualities the video has.",
            "Liked songs, with a cover of its own: the + beside the playing song's title, or beside a song's length in a list, adds it; a tick takes it out. Right-click the + to add the song to any playlist.",
            "A song's radio from search opens as a page from the cover in the player bar, with its own cover and Back to results, and Save to library keeps it as Ghost Engine Radio #1, #2...",
            "Right-click a song for Add to queue, Play next, Go to song radio and Copy song link.",
            "Autoplay: when a list ends with repeat off, similar songs play on. Settings > Playback.",
            "Normalize volume evens out loud and quiet songs, on by default. Settings > Playback.",
            "Covers fill their square, without the flat bands YouTube puts beside them.",
            "The mini player has YouTube's controls: back and forward, a seek bar, the time, the sound, subtitles and full screen. It comes back after full screen, and I opens it after a click on the video.",
            "Without a sound device (speakers asleep, headset off) songs no longer race past; pick up where you left off follows radios and the queue too.",
            "Play works the first time after Ghost Engine opens, from a list or a search.",
            "In a small window Expand library and the YouTube menu make the window wider instead of flicking back.",
            "Leaving a video keeps the sound going without a corner player; Settings > Player brings the old way back.",
            "Opened as Windows starts, Ghost Engine waits for the network instead of searching forever, and says when YouTube can't be reached.",
            "The Search shortcut can be changed in Keyboard shortcuts like every other; Escape closes the box in the middle.",
            "The switch between Music and YouTube plays a short ghost intro. Settings > Appearance can make it a slide or instant.",
            "A video whose picture stopped while the sound went on now asks for its picture again by itself.",
            "Lists and sliders in Settings no longer change when the page is scrolled over them.",
        }},
        {QStringLiteral("1.5.0"), {
            "Artist pages: the artist's photo, their most played songs, albums and singles, a Radio and an About card. Open one from the artist's name in the player bar or Now playing, or Go to artist in a song's menu.",
            "Album pages: play an album in order or save it to your library. Search now shows Artists and Albums too.",
            "Recommended under your song lists: songs that fit the list and aren't in it yet. + adds one, a double-click plays it with its radio. Pull the panel up by its grip, or scroll to the end of the list to open it.",
            "Give a playlist a description: click under its name. It is kept in the list's file, so it goes with it when you share it.",
            "Import from Spotify (Library + > Import from Spotify...): paste a playlist or album link, or a list of track links copied from Spotify. No account or key needed.",
            "A ten-band equalizer with presets. Settings > Playback.",
            "Sleep timer: right-click the play button to pause after 5 to 90 minutes or at the end of the song.",
            "Private session: plays stay out of your history and top songs, and Discord shows nothing. Settings > Privacy or right-click your profile. It ends when the app closes.",
            "Music and YouTube searches are kept apart: each side searches its own, with its own earlier searches.",
            "The YouTube Home is built from what you search and watch, a few videos from each channel, instead of filling up with the last channel you watched.",
            "The video page shows the channel's picture and name, with LIVE when it is on air. Click the picture to open the channel.",
            "The floating island shows for songs too, on both the Music and the YouTube side.",
            "Settings > Appearance: \"Use Ghost Engine for\" Music and YouTube, Music only or YouTube only, and a switch for the floating island.",
            "Channel pages scroll smoothly: the header slides away and a one-row header with the picture, name and Follow takes its place.",
            "Live streams stay marked LIVE while they play normally, and Go live no longer shows all the time.",
            "Light theme: the cards have a soft shadow on all four sides.",
            "Followed channels' pictures are kept, so they show at once when the app opens, even before the network is up.",
            "Clicking an empty spot leaves the text box you were typing in.",
            "Fixes: searching again after opening an artist shows the new results; songs no longer skip to the end one after another after a resume; the library highlights the list you opened from the player bar or the island; cleaner corners and a centred + on songs; artist names are underlined under the mouse.",
        }},
        {QStringLiteral("1.6.0"), {
            "Video tabs: right-click a video, then Open in new tab. A tab keeps its place; click it to look at its page while the other video plays on, and press play to switch.",
            "Autoplay for videos: when one ends, Up next shows the next one, counting down when Autoplay is on.",
            "Cinema view: the button next to full screen (or T) makes the video as wide as the page. Your choice is kept.",
            "Pictures over the timeline: hover the seek bar to see where you are going.",
            "Listen only audio: a video's sound without its picture, using far less memory. Repeat for videos too.",
            "Like and Dislike under a video, for this app only: liked videos lead your Home, disliked ones never show up again. Liked videos has its own page.",
            "Save a video to Watch later or a video list from under it. Playlists shows all your video lists, with a menu on each.",
            "Notifications: turn on a channel's bell next to Following, and its new videos show under the bell at the top.",
            "Dubbed videos get a language button on the player: pick the dub you want, or the original.",
            "Remove from history: the X on your profile's history, or right-click on the History page. Your Home follows.",
            "Videos show the channel's subscribers, and \"191M views, 2 years ago\"; open the description for the exact numbers.",
            "Add to queue, Play next and Show less from this channel on videos, with Undo.",
            "If an app update ever stops halfway, Ghost Engine tells you on its next start and shows how to finish it.",
            "Fixes: a video that stopped early because the connection dropped picks up where it was; zoom shows its percentage at once and changes in one go; the Discord status's memory is counted in Settings.",
        }},
        {QStringLiteral("1.7.0"), {
            "Share lyrics as a picture: select lines on the lyrics page and right-click, or press Share as picture. Pick the background (the cover's colour, the blurred cover, a colour, your own picture or transparent), font, size and shape, then copy or save it.",
            "Your profile: a banner (right-click the header > Change banner...), and a song or a few of its lines to show (right-click a song > Show on my profile, or select lyrics > Put these lines on my profile).",
            "Liked songs puts the newest first, and songs you liked show a tick in search, on artist pages and in lists.",
            "Click an artist's name under a song to open the artist. An artist's shuffle plays all of their songs, not only the top five.",
            "Export as text for Spotify: right-click a playlist to copy it as \"Artist - Song\" lines for a converter such as TuneMyMusic.",
            "Sign in with Opera, Opera GX or any other browser's profile folder (Settings > YouTube sign-in). If the cookies.txt sign-in has ended, the app says so.",
            "If songs do not start because YouTube can't be reached (often a VPN or a DNS tool), the app tells you.",
            "Settings > Privacy: keep your name off the lists you share.",
            "Up next on videos puts the same channel, channels you follow and channels you watch first.",
            "Long pieces (concertos, long mixes) play instead of being skipped; full albums and compilations are still left out.",
            "Fixes: cookies.txt is no longer rewritten (and signed out) by the player; a video's sound comes back after a long pause; removing the playing list's songs updates \"N of M\"; no list springs up at a playlist's end; the Recommended handle lets go of the mouse; the artist card says followers; less memory for artist pictures.",
        }},
        {QStringLiteral("1.7.1"), {
            "Scroll with the middle button, as in a browser: click the wheel on any page, move the mouse above or below the mark to scroll that way (faster the farther you go), and click again or press Escape to stop. Or hold the wheel down and drag. A tab's middle click still closes it.",
        }},
        {QStringLiteral("1.7.2"), {
            "Import from Spotify is a window of its own: play songs and open playlists while it reads, or close it and it carries on, coming back when it's done.",
            "Import from Spotify reads long lists whole: a 995 song list stopped at 188 when Spotify said \"too many requests\"; songs are now asked a little slower, and if Spotify still asks to slow down the window counts down a short wait and goes on.",
            "Artists who share a name: the artist page and the card beside the song open the one you are listening to (the biggest of that name), not a stranger with an empty page.",
            "Playback speed up to 5x: a slider in the video's speed menu, beside the usual speeds. A speed belongs to the video it is set on: the next video, and songs, start at 1x.",
            "The channels in the YouTube menu open the channel, live or not; right-click one on air to watch it, or click its picture on the channel page.",
            "F5 fills the YouTube Home (or the channel shown) again.",
            "A YouTube link pasted into the search on the YouTube side plays that video, instead of a song radio on the music side.",
            "Songs from imported lists start sooner: the check that the right artist's upload was found takes a fraction of a second instead of two to seven.",
            "Live streams start in about 4 seconds instead of 15 to 20: Normalize volume no longer waits for sound a stream does not have yet.",
            "Closing the app no longer crashes it now and then.",
            "The mpv window for song lists is off again: since 1.3.3 it came on by itself from the app's second start. Turn it on in Settings > Player if you want it.",
            "Discord Rich Presence starts on its own after setup, with no need to run ghost_rpc.bat: it finds the Python that has what it needs, and installs that if it is missing.",
        }},
        {QStringLiteral("1.7.3"), {
            "The video page shows the channel, its followers, the views, the date and the description again for videos that came out empty (often recent streams), (it happened when the app was started with Windows, among other ways). If YouTube does not answer at once, the page asks again by itself.",
        }},
        {QStringLiteral("1.7.4"), {
            "The queue, as in Spotify: the list button beside the now playing view's shows what plays now, what you queued (Add to queue, Play next; Clear queue) and the rest of the list. Click a song to play it; what you queued still comes right after. Right-click to take one out of the queue.",
            "Recently played, beside the queue: your last songs, each once. Click one to play it now, or right-click to queue it.",
            "Settings > Playback > Recommended under playlists: turn the sheet off if you don't want it.",
            "Your profile shows your top artists this month, without the counts: those are for your Wrapped.",
            "Closing the tab of the video that plays closes the video, as the island's X does.",
            "The bar picks up from the last song you played, not the last video.",
            "Import from Spotify keeps a song once when Spotify lists it under two links, and the song playing is marked in its own place when a list has it twice.",
            "The Recommended sheet's corners are round in every theme, and the queue has its shadow in Light.",
        }},
        {QStringLiteral("1.7.5"), {
            "No more pause between songs: the next song is made ready while this one plays, so it starts right away instead of about 2.5 seconds later.",
            "Windows' media box and the taskbar preview name Ghost Engine, with the cover, title and artist, and have buttons to like the song (or save the video to Watch later), go back, play or pause and skip.",
            "Your profile's banner can be placed like a playlist's cover, and you can pick your own profile picture (or go back to Discord's).",
            "On a video's page the suggestions beside it go on as you scroll down, and F5 brings new ones.",
            "Scrolling the Share lyrics window no longer changes a slider or list the pointer passes over.",
            "The video page no longer shows mpv's \"Drop files or URLs\" screen when nothing is playing: the video's picture stays.",
            "A new library starts with Import from Spotify and Search. The Discord bot is retired: the app does everything it did, and more. Lists it made still open.",
        }},
        {QStringLiteral("1.7.6"), {
            "Opened with Windows before the network is up? Home, a search and Following say YouTube can't be reached yet, and fill in by themselves as soon as it can.",
            "Settings > Backup: your lists, listening history, profile pictures, playlist covers and settings in one zip, to keep or to take to another PC. Restore puts them back (what you had is kept first).",
            "Following can import your YouTube subscriptions: Google Takeout gives them as a file, and the link at the top of Following shows how.",
            "A new library shows only the welcome, without empty counts and shelves.",
        }},
        {QStringLiteral("1.7.7"), {
            "Import your YouTube subscriptions in one click: with Settings > YouTube sign-in > \"Use my browser's cookies\" on, the link at the top of Following brings them from your browser. Google Takeout's zip works too, without unzipping it.",
            "Following with many channels loads quickly and leaves out Shorts.",
        }},
        {QStringLiteral("1.7.8"), {
            "The queue works like a list: click a song to pick it, Ctrl and Shift to pick more, Ctrl+A for all. Drag them to a new place, or press Delete to take them out.",
            "Double-click a song in the queue to play it: it slides up to Now playing.",
            "Watching a video faster than 1x, your Discord status keeps the right time instead of jumping.",
            "With two screens, the app opens where you left it, even after an update; this window and Update's can be dragged from anywhere.",
        }},
        {QStringLiteral("1.7.9"), {
            "Questions, warnings and text boxes now look like the app instead of Windows: dark and round, over the app's window, dragged from anywhere.",
            "A new colour picker for the accent, a playlist's header and the lyrics card: pick in the colour area, type a hex, or click a ready colour. It starts from the colour you see, and a playlist's header changes as you pick (Cancel puts it back).",
            "Search settings: type at the top of Settings to see only the settings that match.",
            "Recommended has a close button: it turns the sheet off (Settings > Playback brings it back).",
            "Settings > YouTube sign-in says which browsers work: Opera GX does; Chrome and Edge lock their cookies, so use Google Takeout for those.",
        }},
        {QStringLiteral("1.8.0"), {
            "Sponsors skipped: with SponsorBlock on (asked at your first video), the sponsored parts of videos are skipped, with an Undo. Settings > Playback can skip intros, outros and the non-music parts of songs too.",
            "Comments under videos: the top comments under the description, with their replies, loaded as you scroll to them. Read only.",
            "A short tour for new installs, and Settings > Help and shortcuts shows it again.",
            "Ghost Engine no longer needs the Discord bot: everything it did is in the app, and the bot is retired.",
            "An artist's page shows the songs you liked by them, under Popular (Miras's idea).",
            "Settings > Playback > Sound output: play on your headphones, speakers or any other device, not only Windows' default.",
            "A video playing while you are on the music side stays in the island; the player bar keeps your last song ready.",
            "A live stream paused for a long while goes on from where you paused it, without the timeline sliding back.",
            "The speed and quality menus no longer leave their button stuck when closed by a click on the video.",
        }},
        {QStringLiteral("1.8.1"), {
            "Chapters: the seek line shows a video's chapters, the one playing is named beside the time, and a list of them is under the description.",
            "Back and Forward list where they lead on a right-click, with each video's picture.",
            "Go to the artist opens the song's own artist, not the biggest one of that name, and the player bar names every artist of a song, each a link.",
            "A song from a Spotify list no longer plays someone else's song when YouTube does not have it.",
            "Links, times and hashtags in comments can be clicked; a time takes the video there.",
            "Watch on YouTube opens at the second you are at, and the ... menu copies a link to that moment.",
            "A video whose sound YouTube refused to send is opened again from the same second, instead of playing on in silence.",
            "A video that froze on a broken piece asks for it again, and a quality change goes on from the same second.",
            "History keeps a song on repeat as one entry (xN), and Channels you follow shows seven, then Show more.",
            "When Windows' Smart App Control blocks mpv or yt-dlp, the app says so, and Update keeps working.",
        }},
        {QStringLiteral("1.8.2"), {
            "Videos start much faster on the music side: the next one is ready before the song ends, and a slow line no longer holds the first picture for up to ten seconds.",
            "When YouTube refuses a video's sound, it is asked for again at once: the video loads a little longer and starts with its sound.",
            "Importing from Spotify no longer gets in a video's way: its window can be clicked over a video, and closed while it reads, Windows tells you when the playlist is ready.",
            "New from artists you follow, on the music Home.",
            "The corner player opens by itself when you leave a video, keeps to a corner of the page when dropped near one, and stays on the music side.",
            "The island's card has previous, next and the volume, and works for a video too.",
            "About this video (i): what is playing, and For the curious its picture, sound and decoder. About this song looks like the app now.",
            "One menu on the video bar for Autoplay, repeat, Listen only and the audio language; the bar hides when the mouse rests on it.",
            "Click a commenter's picture for their card: who they are, Follow and View channel.",
            "Live streams play without the short stops they had every few seconds.",
            "The library has Downloaded and Imported; Liked videos shows when a video came out and how much you watched, and can remove one.",
            "New settings: Video card size, One click opens a video, and Updates. Right-click the update button to hide an update until the next one.",
            "A song that is no longer on YouTube is skipped, and says so, instead of playing a different song.",
            "The equalizer is heard at once, and large lists open without a pause.",
            "Update no longer offers mpv again and again.",
        }},
        {QStringLiteral("1.8.3"), {
            "A video goes on from its red line, wherever you open it: History, Home, search, a channel or a tab. One watched to its end starts over.",
            "The speaker works as YouTube's: it turns the sound off and back on at the level it had, also after you drag the volume to 0. The island's speaker does it too, and a muted video no longer mutes your music.",
            "Live streams open about twice as fast.",
            "A private session leaves no red lines, and Clear history clears them.",
            "A pasted YouTube link with a time (t=2m5s) starts there.",
            "Fixes: the first double-click on a song after closing a window plays it; the volume no longer reads 0% while nothing plays.",
        }},
        {QStringLiteral("1.8.4"), {
            "Click a video with the mouse wheel, or Ctrl + click it, to open it in a new tab. Both can be changed in Settings > Change keys.",
            "Between the videos, and beside them, the wheel's click still scrolls. A video lights up only where a click opens it.",
            "A video's red line shows as soon as you go back to the page it was on.",
            "Fixes: the bell's red dot shows when the app opens; turning a channel's notifications on again no longer announces old videos; turning the history off clears the red lines too.",
        }},
        {QStringLiteral("1.8.5"), {
            "Shuffle plays what you haven't heard lately first, and the songs you have had on repeat later. It also starts with a different song each time.",
            "Don't play this song: right-click a song and it is passed over in lists, shuffles and radios. It stays in your playlist; Settings > Playback lists them and plays them again.",
            "Skip silence at the end: when a song ends in silence, the next one starts. Off until you turn it on in Settings > Playback.",
            "Fixes: a long list started shuffled or sorted no longer holds the app still for some seconds, and the shuffle button shows that it is on; after a shuffled list, Play starts the song the player bar shows; Autoplay goes on after a list of one song.",
        }},
        {QStringLiteral("1.8.6"), {
            "Video playlists work as YouTube's: sort them by date added, date published, title or length, or drag the videos into your own order.",
            "Play a video from a playlist and the playlist stays beside it, with recommendations under it.",
            "Watching a series: the next episodes come right after the one you are on.",
            "A video in a playlist shows its red line, and goes on from it.",
            "YouTube's keys on a video: K, J and L, 0 to 9, Home and End, the up and down arrows, Shift+N and Shift+P, < and >, and the comma and full stop frame by frame. A key that changes something shows the video's bar for a moment.",
            "Previous starts a song again once it is past its third second, and only then goes to the one before. Repeat this video is that video's alone, C turns the subtitles off and on, and a video wound back from its end plays on.",
            "An update that goes wrong puts everything back by itself, and Settings > Updates can go back to the version before.",
            "YouTube's Home learns: from the minutes you really watch, the channels and the subjects, for good and not only from your last plays. What you left half way and the next episode come first, new videos of the channels you follow in between; what you keep passing over goes.",
            "New here? Pick what you like on YouTube's Home and it starts with the week's most watched where you live. Not interested, on a card's menu, and Settings > Privacy > Start over keep it yours.",
            "The end of a video, as on YouTube: with Autoplay on it counts down to the next one, with Autoplay off it shows three to choose from.",
            "Shuffle stays on for the next playlist, as in Spotify, until you turn it off.",
            "Tips: one line, once, when a feature could help. Settings > Updates turns them off.",
            "Memory use has a fourth step, Highest, for a PC with memory to spare.",
            "Video playlists are on the YouTube side only, and are not downloaded.",
            "A playlist brought over from Spotify now keeps each song's length, and the upload that runs as long is the one that plays, not a slowed or a live one. Import a list again to give it the lengths.",
            "Fixes: another video opens at the top of its page, not where the last one was scrolled to; a song whose video is gone from YouTube opens from another upload in seconds, without starting the next song first; a song YouTube refuses for a moment, or opens only signed in, is opened again without jumping to the next one and back; the small video no longer covers the song bar's Play button, can't be shrunk to a speck any more, pinned over other windows stays where you put it, and it no longer leaves an empty frame behind; the app no longer closes when a video playlist just fits the window; skipping forward works again after the connection drops for a moment; a click that closes a menu no longer pauses the video.",
        }},
        {QStringLiteral("1.9.2"), {
            "Uninstalling asks first: only the app, or everything. Only the app leaves your playlists, history and settings for when you install it again, and says where they are. Enter or a wrong key removes nothing.",
            "Everything is shown line by line before it goes, and asks for a word. Playlists go to the Recycle Bin; the folders you added yourself are never touched.",
        }},
        {QStringLiteral("1.9.1"), {
            "Ghost Engine has a place of its own: it moves from C:\\mpv to your Programs folder by itself the first time it opens, and shows you where. The app, the player and its tools each have a folder there. Your playlists and settings stay as they are.",
            "Setup, the updater and uninstall speak Turkish too.",
        }},
        {QStringLiteral("1.9.0"), {
            "Ghost Engine speaks Turkish: Settings > Appearance > Language. Tell us about a word that reads wrong.",
            "The next video of a playlist opens in about a second: it is made ready while the last minute of this one plays. The same for what Autoplay goes on to.",
            "On Discord, a stream on air says Watching live, with its channel and how long you have been watching, instead of a bar that is always full.",
            "Fixes: a video being opened no longer shows the last one's time; with the taskbar on the left or at the top, a full-screen video no longer slides off the screen by its width, and the app closed during one opens in its usual place; the frame held while the window is sized is always the video's, never the desktop behind it; the window opens where it was closed, and at its size, a maximised one too.",
        }},
        {QStringLiteral("1.8.9"), {
            "Don't play this artist, in a song's menu: every song they are on is passed over in lists, shuffles and radios. Settings > Playback > Songs and artists you don't play brings them back.",
            "Keep the queue: Save as playlist, beside Now playing in the queue, makes a playlist of what plays and all that comes after it.",
            "Importing a Spotify playlist again brings the one you have up to date instead of making a second: new songs go to its end and the lengths it lacks are filled in. Nothing you added or moved is touched.",
            "The mini player always opens at the bottom right, in one size, instead of where it was last left. You can still drag, size and pin it while it is open.",
            "A video playlist's cards say which one of the list they are.",
            "Zoomed in, the buttons of the video's bar grow with everything else, up to 120%.",
            "Right-click a cover on Home, or one of your most played lists on your profile, for the menu it has in the library.",
            "A video that its owner hid, that was taken down, or that is not shown in your country, says so at once, instead of trying again and again and blaming your sign-in. A hidden or removed one leaves the bell's menu too, and with Autoplay off no other video starts in its place.",
            "When a slow connection has lowered the quality, it goes back up a step after ten minutes without a stop, with the next video you open.",
        }},
        {QStringLiteral("1.8.8"), {
            "Names stay names in subtitles translated on your PC: a player called Shadow is no longer turned into the word for a shadow, and the Game Awards stay the Game Awards. For English videos.",
            "Those subtitles also understand people better: shouting, stammering, the slang of games and sounds like [laughter] no longer come out as nonsense.",
            "Subtitles stay as you left them: turned on at one video, they are on at the next, in the same language, and off stays off.",
            "Every menu fades out instead of vanishing, and the button that opened it closes it too.",
            "The Discord card is shown by Ghost Engine itself: it needs no Python any more, and setup no longer downloads one. A Python you have is left as it is.",
            "Fixes: the colour, opacity and background you gave subtitles stay when a video is opened again, instead of going back to mpv's own; what Settings > Discord hides stays hidden also when the app is opened over an mpv that was already playing; a private session also keeps no searches, and what it played no longer comes up on Home or in the player bar afterwards; the menu for copying a comment is no longer see-through; in a narrow window a chapter's name no longer runs over the video's time; the library opens again when you zoom back out.",
        }},
        {QStringLiteral("1.8.7"), {
            "Music starts at the volume you left it at, as videos do. Want the same level every time? Settings > Playback > Starting volume. If you had set a level of your own, it stays.",
            "The volume bar is even from end to end: quiet levels are no longer next to silence, and it still opens up near the top. Everything sounds as loud as it did, only the number beside it is another. The bars end at 100% now; Settings > Playback > Louder than 100% brings back 130%.",
            "A channel's picture opens the channel in History too, as it does on Home.",
            "The bell's menu shows each new video with its picture and its channel's. Ghost Engine's own updates have a section of their own under them; click a heading to fold it. The bell closes its menu too.",
            "The mini player goes back to the video with a double-click, no longer with one click by mistake. Its button at the top left does it too.",
            "Subtitles look the way you like: font, size, colour, outline, background and place, in Settings > Subtitles. Drag the words in the picture to put them anywhere; YouTube's own look is one click away.",
            "Automatic subtitles stand still: two lines, the one being said under the one before, instead of jumping up and down.",
            "Subtitles in your language even when YouTube won't translate them: they are translated on your PC, by Firefox's translator, and nothing is sent anywhere. A language is downloaded once, about 20 MB; Settings > Subtitles turns it off.",
            "A dubbed video no longer shows its subtitles in a language you don't know, and the small video's subtitle button works.",
            "YouTube's Home is a different page each time: F5 leaves out what the last pages had, what you passed over makes room sooner, and after 15 minutes it is made anew by itself. Its videos come up together with their pictures, and one left half watched says its views and day too.",
            "A song brought over from Spotify starts in about half the time once you have played it: the video found for it is remembered, and looked for again only when it is gone or some time has passed.",
            "Signing in to YouTube is explained in three pictures, for the few songs and videos that need it: Settings > YouTube sign-in, and from the note when one won't open. Your browser is picked right there.",
            "The Discord card comes by itself when you open Discord, also after Ghost Engine, and nothing runs for it while Discord is closed. The first time it shows, Ghost Engine tells you; Settings > Discord turns it off.",
            "On Discord, a video left at its end says End of the video, not Paused.",
            "Live chat: a stream's chat beside it, to read, with Super Chats and new members in their colours. Hide puts it away and the chat button in the video's bar brings it back; nothing is asked for meanwhile.",
            "Live streams play closer to what is on air, and one sped up goes back to normal speed when it has caught up.",
            "A channel's page has its Live streams and its Playlists beside its Videos.",
            "The channels you follow show LIVE again as soon as they go on air, also with many of them, and a live video has a red frame in the list beside the player.",
            "Zooming (Ctrl + wheel) is applied once, when you let go of Ctrl, takes less than half the time, and no longer slows the app down a little more each time.",
            "A live stream says how many are watching now and when it started, and keeps the number fresh; its clock is the stream's own, and the list beside it says LIVE. A video some hours old says so, not 1 day ago.",
            "Ghost Engine looks for updates by itself, without starting PowerShell, which an antivirus could take for something harmful.",
            "Fixes: a small black window no longer blinks as the first song starts; on the Light theme the bars' knobs are no longer black; a button of the video's bar no longer stays lit after its menu closes; a video's channel opened from the music side opens on the YouTube side; the sound of a live stream is in step with the picture from the start; a stream in History has its channel's name and picture; the dark behind the videos offered at the end no longer blinks as you scroll, and they scroll away with the picture; About this video says video, not song.",
        }},
    };
    return notes;
}

// The versions since seen up to now with their lines, newest first.
QList<QPair<QString, QStringList>> notesSince(const QString &seen, const QString &now)
{
    const auto older = [](const QString &a, const QString &b) {
        return QVersionNumber::fromString(a) < QVersionNumber::fromString(b);
    };
    QList<QPair<QString, QStringList>> out;
    for (const auto &[version, said] : allNotes())
        if ((seen.isEmpty() || older(seen, version)) && !older(now, version) && !said.isEmpty())
            out.prepend({version, said});
    return out;
}

} // namespace

std::function<void(const QString &)> WhatsNewDialog::onTry;

// Where a line's "Try it" leads; most have nowhere to go.
static QString tryFor(const QString &line)
{
    static const QList<QPair<QString, QString>> places = {
        {QStringLiteral("Video playlists work as"), QStringLiteral("playlists")},
        {QStringLiteral("An update that goes wrong"), QStringLiteral("settings:updates")},
        {QStringLiteral("Tips:"), QStringLiteral("settings:Tips")},
        {QStringLiteral("Don't play this song"), QStringLiteral("settings:artists you don't play")},
        {QStringLiteral("Don't play this artist"), QStringLiteral("settings:artists you don't play")},
        {QStringLiteral("Skip silence at the end"), QStringLiteral("settings:Skip silence")},
        {QStringLiteral("Click a video with the mouse wheel"), QStringLiteral("keys")},
        {QStringLiteral("New settings: Video card size"), QStringLiteral("settings:Video card size")},
        {QStringLiteral("Ghost Engine speaks Turkish"), QStringLiteral("settings:Language")},
    };
    for (const auto &[start, where] : places)
        if (line.startsWith(start))
            return where;
    return {};
}

bool WhatsNewDialog::showIfUpdated(QWidget *parent, const std::function<void(QAbstractScrollArea *)> &smooth,
                                   bool freshInstall)
{
    QSettings settings;
    const QString now = QStringLiteral(GHOST_VERSION);
    // An app ahead of its folder's VERSION is one being tried before it is
    // out: its notes wait for the update itself. Shown on the first try, they
    // did not come up when the release did, and the bell dated it hours
    // before (Batin, 2026-12-28).
    QFile file(places::update() + QStringLiteral("/VERSION"));
    if (!updates::script().isEmpty() && file.open(QIODevice::ReadOnly)) {
        const auto folder = QVersionNumber::fromString(withoutV(QString::fromUtf8(file.readAll()).trimmed()));
        if (!folder.isNull() && folder < QVersionNumber::fromString(now))
            return false;
    }
    const QString seen = settings.value("whatsnew/seen").toString();
    // Before 1.3.1 nothing was written here: settings of any other kind
    // mean the app ran before, so this is an update, not an install.
    const bool ranBefore = !freshInstall && (!seen.isEmpty() || settings.contains("window/geometry"));
    settings.setValue("whatsnew/seen", now);
    if (seen == now || !ranBefore)
        return false;
    settings.setValue("whatsnew/from", seen);   // for the notes again, later
    const auto notes = notesSince(seen, now);
    if (notes.isEmpty())
        return true;
    WhatsNewDialog dialog(now, notes, parent, smooth);
    dialog.exec();
    return true;
}

void WhatsNewDialog::showLatest(QWidget *parent, const std::function<void(QAbstractScrollArea *)> &smooth)
{
    const QString now = QStringLiteral(GHOST_VERSION);
    auto notes = notesSince(QSettings().value("whatsnew/from").toString(), now);
    if (notes.isEmpty())
        notes = notesSince(QString(), now).mid(0, 1);
    if (notes.isEmpty())
        return;
    WhatsNewDialog dialog(now, notes, parent, smooth);
    dialog.exec();
}

void WhatsNewDialog::showVersion(const QString &version, QWidget *parent,
                                 const std::function<void(QAbstractScrollArea *)> &smooth)
{
    for (const auto &notes : allNotes())
        if (notes.first == version && !notes.second.isEmpty()) {
            WhatsNewDialog dialog(version, {{notes.first, notes.second}}, parent, smooth,
                                  QStringLiteral("Ghost Engine %1").arg(version));
            dialog.exec();
            return;
        }
    showLatest(parent, smooth);
}

WhatsNewDialog::WhatsNewDialog(const QString &version, const QList<QPair<QString, QStringList>> &versions, QWidget *parent,
                               const std::function<void(QAbstractScrollArea *)> &smooth, const QString &heading)
    : QDialog(parent)
{
    ghost::dragFromAnywhere(this);
    setWindowTitle(T("What's new"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(430);

    auto *title = text(heading.isEmpty() ? T("Updated to %1").arg(version) : heading, 13, theme::c().textBright, QFont::DemiBold);
    auto *about = text(T("What's new:"), 10, theme::c().textBody);
    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(24, 18, 24, 22);
    box->setSpacing(0);
    box->addWidget(title);
    box->addSpacing(4);
    box->addWidget(about);
    box->addSpacing(12);
    // The lines scroll in a box of their own between the title and the
    // button, so the window fits its screen however many versions it tells
    // (1.4.0 and 1.5.0 together run past a 1080 px screen).
    auto *list = new QWidget;
    list->setAttribute(Qt::WA_TranslucentBackground);
    auto *listBox = new QVBoxLayout(list);
    listBox->setContentsMargins(0, 0, 8, 0);   // clear of the scroll bar
    listBox->setSpacing(8);
    // Several versions: each block under its own number, newest on top
    // (1.3.4 to 1.5.0 showed 1.4.0's lines first, all as one list).
    for (int v = 0; v < versions.size(); ++v) {
        if (versions.size() > 1) {
            if (v > 0)
                listBox->addSpacing(10);
            auto *heading = text(versions[v].first, 10, theme::c().textBody, QFont::Bold);
            heading->setTextFormat(Qt::PlainText);
            listBox->addWidget(heading);
        }
        for (const QString &line : versions[v].second) {
            auto *row = new QHBoxLayout;
            row->setSpacing(10);
            auto *dot = text(QStringLiteral("•"), 10.5, theme::accent(), QFont::Bold);
            dot->setWordWrap(false);
            auto *words = text(T(line), 10.5, theme::c().textBright);
            words->setTextFormat(Qt::PlainText);
            row->addWidget(dot, 0, Qt::AlignTop);
            row->addWidget(words, 1, Qt::AlignTop);
            if (const QString where = tryFor(line); !where.isEmpty() && onTry) {
                auto *go = text(T("<a href='go' style='color:%1; text-decoration:none'>Try it</a>")
                                    .arg(theme::accentText().name()), 10.5, theme::c().textBright, QFont::DemiBold);
                go->setWordWrap(false);
                connect(go, &QLabel::linkActivated, this, [this, where] {
                    accept();
                    QTimer::singleShot(0, qApp, [where] { onTry(where); });
                });
                row->addWidget(go, 0, Qt::AlignTop);
            }
            listBox->addLayout(row);
        }
    }
    auto *scroll = new QScrollArea;
    scroll->setWidget(list);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    scroll->viewport()->setAutoFillBackground(false);
    if (smooth)
        smooth(scroll);
    box->addWidget(scroll, 1);
    box->addSpacing(8);
    auto *notes = text(T("<a href='https://github.com/TheTakanosu/Ghost-Engine/releases/tag/v%1' "
                                      "style='color:%2; text-decoration:none'>All the changes</a>")
                           .arg(version, theme::accent().name()), 10, theme::c().textBody);
    notes->setOpenExternalLinks(true);
    auto *ok = new QPushButton(T("Got it"));
    ok->setCursor(Qt::PointingHandCursor);
    theme::style(ok, QStringLiteral(
        "QPushButton { min-height: 36px; max-height: 36px; padding: 0 22px; border-radius: 9px; font-size: 10.5pt;"
        " font-weight: 600; color: @onAccent; background: @accent; border: none; }"
        "QPushButton:hover { background: @accentHover; }"));
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(notes, 1, Qt::AlignVCenter);
    buttons->addWidget(ok);
    box->addSpacing(8);
    box->addLayout(buttons);

    // As tall as the lines need, but at most 80% of the screen it opens on,
    // and placed over the window inside that screen.
    QScreen *screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
    const QRect room = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
    const int listWidth = width() - box->contentsMargins().left() - box->contentsMargins().right();
    const int listHeight = list->heightForWidth(listWidth) > 0 ? list->heightForWidth(listWidth) : list->sizeHint().height();
    scroll->setFixedHeight(listHeight);
    const int rest = box->sizeHint().height() - listHeight;
    const int most = room.height() * 8 / 10;
    if (rest + listHeight > most)
        scroll->setFixedHeight(qMax(80, most - rest));
    setFixedHeight(qMin(most, box->sizeHint().height()));
    const QRect over = parent ? parent->window()->frameGeometry() : room;
    QRect where(QPoint(0, 0), size());
    where.moveCenter(over.center());
    where.moveLeft(qBound(room.left(), where.left(), room.right() + 1 - where.width()));
    where.moveTop(qBound(room.top(), where.top(), room.bottom() + 1 - where.height()));
    move(where.topLeft());
}

void WhatsNewDialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(theme::c().line, 1));
    p.setBrush(theme::c().popup);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
}

void WhatsNewDialog::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        m_dragFrom = event->globalPosition().toPoint() - frameGeometry().topLeft();
    QDialog::mousePressEvent(event);
}

void WhatsNewDialog::mouseMoveEvent(QMouseEvent *event)
{
    if ((event->buttons() & Qt::LeftButton) && !m_dragFrom.isNull())
        move(event->globalPosition().toPoint() - m_dragFrom);
}
