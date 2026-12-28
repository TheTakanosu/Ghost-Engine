#include "lang.h"
#include "mediacontrols.h"

#include "icons.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QStandardPaths>
#include <QWidget>

#include <windows.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <systemmediatransportcontrolsinterop.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.Storage.Streams.h>

namespace wm = winrt::Windows::Media;
namespace ws = winrt::Windows::Storage::Streams;

namespace {

const wchar_t *kAppId = L"TheTakanosu.GhostEngine";

enum Button : UINT { Keep = 1, Previous, PlayPause, Next };

// A white icon for a taskbar button, drawn as the app draws its own.
HICON makeIcon(const std::function<void(QPainter &, const QRectF &)> &draw)
{
    QImage image(32, 32, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    draw(p, QRectF(4, 4, 24, 24));
    p.end();
    return image.toHICON();
}

HICON iconFor(icons::Icon icon)
{
    return makeIcon([icon](QPainter &p, const QRectF &r) { icons::paint(p, icon, r, Qt::white); });
}

// Spotify's: a plus in a circle, a tick in a filled one once kept.
HICON keepIcon(bool kept)
{
    return makeIcon([kept](QPainter &p, const QRectF &r) {
        const QRectF c = r.adjusted(2, 2, -2, -2);
        if (kept) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xf5, 0xc5, 0x18));
            p.drawEllipse(c);
            QPainterPath tick;
            tick.moveTo(c.left() + c.width() * 0.28, c.center().y());
            tick.lineTo(c.left() + c.width() * 0.45, c.top() + c.height() * 0.68);
            tick.lineTo(c.left() + c.width() * 0.74, c.top() + c.height() * 0.34);
            p.setPen(QPen(Qt::black, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(tick);
        } else {
            p.setPen(QPen(Qt::white, 2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c);
            const QPointF m = c.center();
            const qreal a = c.width() * 0.26;
            p.drawLine(QPointF(m.x() - a, m.y()), QPointF(m.x() + a, m.y()));
            p.drawLine(QPointF(m.x(), m.y() - a), QPointF(m.x(), m.y() + a));
        }
    });
}

} // namespace

struct MediaControls::Impl {
    QPointer<QWidget> window;
    HWND hwnd = nullptr;
    wm::SystemMediaTransportControls smtc{nullptr};
    winrt::event_token pressed;
    ITaskbarList3 *taskbar = nullptr;
    UINT taskbarCreated = 0;
    bool buttonsAdded = false;
    bool active = false;
    bool playing = false;
    bool kept = false;
    bool video = false;
    bool keepPossible = false;
    HICON icons[6] = {};   // keep, kept, previous, play, pause, next
    QString title, artist;
};

void MediaControls::claimAppId()
{
    // The id Windows names the app by in its media box.
    SetCurrentProcessExplicitAppUserModelID(kAppId);
}

void MediaControls::tagShortcuts()
{
    // The shortcuts to this exe (Start menu, pinned to the taskbar) are given
    // the same id, so Windows finds the app's name and icon there; without
    // it, "Unknown app", and a pinned one would stand apart from the window.
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QStringList roots = {QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation),
                               QDir::fromNativeSeparators(qEnvironmentVariable("ProgramData")) +
                                   QStringLiteral("/Microsoft/Windows/Start Menu/Programs"),
                               QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA")) +
                                   QStringLiteral("/Microsoft/Internet Explorer/Quick Launch/User Pinned/TaskBar")};

    for (const QString &root : roots) {
        QDirIterator it(root, {QStringLiteral("*.lnk")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString lnk = QDir::toNativeSeparators(it.next());
            IShellLinkW *link = nullptr;
            if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))))
                return;
            IPersistFile *file = nullptr;
            if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
                if (SUCCEEDED(file->Load(reinterpret_cast<const wchar_t *>(lnk.utf16()), STGM_READWRITE))) {
                    wchar_t target[MAX_PATH] = {};
                    if (SUCCEEDED(link->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH)) &&
                        QString::fromWCharArray(target).compare(exe, Qt::CaseInsensitive) == 0) {
                        IPropertyStore *store = nullptr;
                        if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&store)))) {
                            PROPVARIANT now;
                            PropVariantInit(&now);
                            const bool has = SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &now)) &&
                                             now.vt == VT_LPWSTR && wcscmp(now.pwszVal, kAppId) == 0;
                            PropVariantClear(&now);
                            if (!has) {
                                PROPVARIANT id;
                                if (SUCCEEDED(InitPropVariantFromString(kAppId, &id))) {
                                    if (SUCCEEDED(store->SetValue(PKEY_AppUserModel_ID, id)) && SUCCEEDED(store->Commit()))
                                        file->Save(nullptr, TRUE);
                                    PropVariantClear(&id);
                                }
                            }
                            store->Release();
                        }
                    }
                }
                file->Release();
            }
            link->Release();
        }
    }
}

bool MediaControls::notify(const QString &title, const QString &text, QObject *context, const std::function<void()> &clicked)
{
    // The tray's balloon never reached Windows' notifications when tried
    // (2026-12-19), so a toast of the app's own.
    namespace wn = winrt::Windows::UI::Notifications;
    try {
        winrt::Windows::Data::Xml::Dom::XmlDocument xml;
        const QString body = QStringLiteral("<toast><visual><binding template=\"ToastGeneric\"><text>%1</text><text>%2</text>"
                                            "</binding></visual><audio silent=\"true\"/></toast>")
                                 .arg(title.toHtmlEscaped(), text.toHtmlEscaped());
        xml.LoadXml(winrt::hstring(reinterpret_cast<const wchar_t *>(body.utf16()), uint32_t(body.size())));
        auto notifier = wn::ToastNotificationManager::CreateToastNotifier(kAppId);
        if (notifier.Setting() != wn::NotificationSetting::Enabled)
            return false;
        // Kept while it can still be clicked: let go of, its click is lost.
        static wn::ToastNotification last{nullptr};
        last = wn::ToastNotification(xml);
        QPointer<QObject> to(context);
        last.Activated([to, clicked](auto &&, auto &&) {
            if (to && clicked)
                QMetaObject::invokeMethod(to, clicked, Qt::QueuedConnection);
        });
        notifier.Show(last);
        return true;
    } catch (const winrt::hresult_error &) {
        return false;
    }
}

MediaControls::MediaControls(QWidget *window) : QObject(window), d(std::make_unique<Impl>())
{
    d->window = window;
    d->hwnd = reinterpret_cast<HWND>(window->winId());
    d->taskbarCreated = RegisterWindowMessageW(L"TaskbarButtonCreated");
    d->icons[0] = keepIcon(false);
    d->icons[1] = keepIcon(true);
    d->icons[2] = iconFor(icons::Icon::Previous);
    d->icons[3] = iconFor(icons::Icon::Play);
    d->icons[4] = iconFor(icons::Icon::Pause);
    d->icons[5] = iconFor(icons::Icon::Next);
    try {
        auto interop = winrt::get_activation_factory<wm::SystemMediaTransportControls, ISystemMediaTransportControlsInterop>();
        winrt::check_hresult(interop->GetForWindow(d->hwnd, winrt::guid_of<wm::SystemMediaTransportControls>(),
                                                   winrt::put_abi(d->smtc)));
        d->smtc.IsPlayEnabled(true);
        d->smtc.IsPauseEnabled(true);
        d->smtc.IsNextEnabled(true);
        d->smtc.IsPreviousEnabled(true);
        d->smtc.IsEnabled(false);
        // Pressed on Windows' thread: done on the app's.
        QPointer<MediaControls> self(this);
        d->pressed = d->smtc.ButtonPressed([self](auto &&, const wm::SystemMediaTransportControlsButtonPressedEventArgs &args) {
            const auto button = args.Button();
            QMetaObject::invokeMethod(qApp, [self, button] {
                if (!self)
                    return;
                switch (button) {
                case wm::SystemMediaTransportControlsButton::Play:
                    if (self->onPlay) self->onPlay();
                    break;
                case wm::SystemMediaTransportControlsButton::Pause:
                    if (self->onPause) self->onPause();
                    break;
                case wm::SystemMediaTransportControlsButton::Next:
                    if (self->onNext) self->onNext();
                    break;
                case wm::SystemMediaTransportControlsButton::Previous:
                    if (self->onPrevious) self->onPrevious();
                    break;
                default:
                    break;
                }
            }, Qt::QueuedConnection);
        });
    } catch (...) {
        d->smtc = nullptr;   // an old Windows: the taskbar's buttons still come
    }
    CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d->taskbar));
    if (d->taskbar && FAILED(d->taskbar->HrInit())) {
        d->taskbar->Release();
        d->taskbar = nullptr;
    }
    addButtons();   // in case the taskbar's button is there already
}

MediaControls::~MediaControls()
{
    if (d->smtc) {
        try {
            d->smtc.ButtonPressed(d->pressed);
            d->smtc.IsEnabled(false);
        } catch (...) {
        }
    }
    if (d->taskbar)
        d->taskbar->Release();
    for (HICON icon : d->icons)
        if (icon)
            DestroyIcon(icon);
}

void MediaControls::setActive(bool active)
{
    if (active == d->active)
        return;
    d->active = active;
    if (d->smtc) {
        try {
            d->smtc.IsEnabled(active);
            if (!active)
                d->smtc.DisplayUpdater().ClearAll();
        } catch (...) {
        }
    }
    updateButtons();
}

void MediaControls::setPlaying(bool playing)
{
    d->playing = playing;
    if (d->smtc) {
        try {
            d->smtc.PlaybackStatus(!d->active ? wm::MediaPlaybackStatus::Closed
                                   : playing  ? wm::MediaPlaybackStatus::Playing
                                              : wm::MediaPlaybackStatus::Paused);
        } catch (...) {
        }
    }
    updateButtons();
}

void MediaControls::setInfo(const QString &title, const QString &artist, const QString &list, const QImage &cover, bool video)
{
    if (!d->smtc)
        return;
    try {
        auto updater = d->smtc.DisplayUpdater();
        updater.ClearAll();
        updater.AppMediaId(kAppId);
        if (video) {
            updater.Type(wm::MediaPlaybackType::Video);
            updater.VideoProperties().Title(winrt::hstring(reinterpret_cast<const wchar_t *>(title.utf16())));
            updater.VideoProperties().Subtitle(winrt::hstring(reinterpret_cast<const wchar_t *>(artist.utf16())));
        } else {
            updater.Type(wm::MediaPlaybackType::Music);
            updater.MusicProperties().Title(winrt::hstring(reinterpret_cast<const wchar_t *>(title.utf16())));
            updater.MusicProperties().Artist(winrt::hstring(reinterpret_cast<const wchar_t *>(artist.utf16())));
            updater.MusicProperties().AlbumTitle(winrt::hstring(reinterpret_cast<const wchar_t *>(list.utf16())));
        }
        if (!cover.isNull()) {
            QByteArray png;
            QBuffer buffer(&png);
            buffer.open(QIODevice::WriteOnly);
            cover.scaled(300, 300, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(&buffer, "PNG");
            ws::InMemoryRandomAccessStream stream;
            ws::DataWriter writer(stream);
            writer.WriteBytes(winrt::array_view<const uint8_t>(reinterpret_cast<const uint8_t *>(png.constData()),
                                                               reinterpret_cast<const uint8_t *>(png.constData()) + png.size()));
            writer.StoreAsync().get();
            writer.DetachStream();
            stream.Seek(0);
            updater.Thumbnail(ws::RandomAccessStreamReference::CreateFromStream(stream));
        }
        updater.Update();
    } catch (...) {
    }
}

void MediaControls::setKept(bool kept, bool video, bool possible)
{
    d->kept = kept;
    d->video = video;
    d->keepPossible = possible;
    updateButtons();
}

template <size_t N> static void tip(wchar_t (&to)[N], const char *english)
{
    wcsncpy_s(to, reinterpret_cast<const wchar_t *>(T(english).utf16()), _TRUNCATE);
}

void MediaControls::addButtons()
{
    if (!d->taskbar || d->buttonsAdded)
        return;
    THUMBBUTTON buttons[4] = {};
    const UINT ids[4] = {Keep, Previous, PlayPause, Next};
    for (int i = 0; i < 4; ++i) {
        buttons[i].dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
        buttons[i].iId = ids[i];
        buttons[i].dwFlags = THBF_DISABLED;
    }
    buttons[0].hIcon = d->icons[0];
    buttons[1].hIcon = d->icons[2];
    buttons[2].hIcon = d->icons[3];
    buttons[3].hIcon = d->icons[5];
    tip(buttons[0].szTip, "Add to Liked songs");
    tip(buttons[1].szTip, "Previous");
    tip(buttons[2].szTip, "Play");
    tip(buttons[3].szTip, "Next");
    if (SUCCEEDED(d->taskbar->ThumbBarAddButtons(d->hwnd, 4, buttons))) {
        d->buttonsAdded = true;
        updateButtons();
    }
}

void MediaControls::updateButtons()
{
    if (!d->taskbar || !d->buttonsAdded)
        return;
    THUMBBUTTON buttons[4] = {};
    const UINT ids[4] = {Keep, Previous, PlayPause, Next};
    for (int i = 0; i < 4; ++i) {
        buttons[i].dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
        buttons[i].iId = ids[i];
        buttons[i].dwFlags = d->active ? THBF_ENABLED : THBF_DISABLED;
    }
    buttons[0].hIcon = d->icons[d->kept ? 1 : 0];
    if (!d->keepPossible)
        buttons[0].dwFlags = THBF_DISABLED;
    const QString keepTip = d->video ? (d->kept ? T("Remove from Watch later") : T("Save to Watch later"))
                                     : (d->kept ? T("Remove from Liked songs") : T("Add to Liked songs"));
    wcsncpy_s(buttons[0].szTip, reinterpret_cast<const wchar_t *>(keepTip.utf16()), _TRUNCATE);
    buttons[1].hIcon = d->icons[2];
    tip(buttons[1].szTip, "Previous");
    buttons[2].hIcon = d->icons[d->playing ? 4 : 3];
    tip(buttons[2].szTip, d->playing ? "Pause" : "Play");
    buttons[3].hIcon = d->icons[5];
    tip(buttons[3].szTip, "Next");
    d->taskbar->ThumbBarUpdateButtons(d->hwnd, 4, buttons);
}

bool MediaControls::handle(void *message)
{
    MSG *msg = static_cast<MSG *>(message);
    if (d->taskbarCreated && msg->message == d->taskbarCreated) {
        d->buttonsAdded = false;   // Explorer started again: its buttons are new
        addButtons();
        return false;
    }
    if (msg->message == WM_COMMAND && HIWORD(msg->wParam) == THBN_CLICKED) {
        switch (LOWORD(msg->wParam)) {
        case Keep:
            if (onKeep) onKeep();
            return true;
        case Previous:
            if (onPrevious) onPrevious();
            return true;
        case PlayPause:
            if (onPlayPause) onPlayPause();
            return true;
        case Next:
            if (onNext) onNext();
            return true;
        default:
            break;
        }
    }
    return false;
}
