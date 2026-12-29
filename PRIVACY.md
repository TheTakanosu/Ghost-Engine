# Privacy

Ghost Engine has no server and no account. It collects nothing about you and
sends nothing to us: there is no analytics, no telemetry and no crash
reporting. What it knows stays on your PC.

This page covers the app, the player (mpv and its scripts) and Ghost RPC. The
[Takanosu YT-Indexer](https://github.com/TheTakanosu/Takanosu-YT-Indexer)
Discord bot is a separate project.

## What stays on your PC

| What | Where |
|---|---|
| Your playlists | `Music\Ghost Engine` (and any folder you add) |
| Songs you download | `%LOCALAPPDATA%\TheTakanosu\Ghost Engine\offline` |
| Covers, lyrics, song details and subtitles, kept so they load fast | `%LOCALAPPDATA%\TheTakanosu\Ghost Engine\cache` |
| What you have listened to (play counts, a count for each year of songs, videos, artists, days, hours and time listened, and your history: the last 1,000 plays of the last 90 days) | `%LOCALAPPDATA%\TheTakanosu\Ghost Engine\listening.json` |
| What your YouTube home is made from: the videos you watched and how long, how much you watch each channel and subject (words from the titles), and the home's cards you passed over | `%LOCALAPPDATA%\TheTakanosu\Ghost Engine\interests.json` |
| Your profile's banner, and the song or lyric lines you put on it | `%LOCALAPPDATA%\TheTakanosu\Ghost Engine` and the registry |
| Lyrics pictures you make | only where you save them, or the clipboard; a picture of your own you use for one is not kept |
| Your Discord name and avatar, for the profile card | `%LOCALAPPDATA%\TheTakanosu\Ghost Engine` |
| Settings | the registry, `HKEY_CURRENT_USER\Software\TheTakanosu\Ghost Engine` |
| Player settings and `cookies.txt`, if you add one | the player folder (`%LOCALAPPDATA%\Programs\Ghost Engine\player` by default); yt-dlp is given a copy in `%TEMP%`, so the file itself is never rewritten |
| A short log of what the player did, only if you turn it on in mpv.conf (`script-opts-append=ghost-log=<path>`); off by default | where that line says; it starts empty each time and stops at 5 MB |
| A crash report, if the app ever crashes | `%TEMP%\GhostEngine-crash.txt`; it is never sent anywhere |
| A backup, if you make one (Settings > Backup): your lists, listening history, what your YouTube home is made from, profile pictures, playlist covers and settings; not your downloads or cookies | only the zip you choose; a restore first keeps what you had in `Documents\Ghost Engine before restore <date>.zip` |

The history can be turned off or cleared in Settings > Privacy; turning it
off deletes it. Both empty `interests.json` too, a private session writes
nothing to it, and **Start over** there empties it alone. Deleting these removes everything Ghost Engine knows.
`uninstall.bat`, or Installed apps in Windows, asks what should go. **Only the
app** removes Ghost Engine's folder (with `cookies.txt` in it) and the
shortcuts; the rest stays, so your playlists and downloads survive a
reinstall. **Everything** removes the rest of this table too: your playlists
go to the Recycle Bin, folders you added and backups you made are not touched.

## Who Ghost Engine talks to

Only these, and only for what is listed:

- **Mozilla** (`firefox.settings.services.mozilla.com`,
  `firefox-settings-attachments.cdn.mozilla.net`): only when subtitles are
  first translated to a language, to download that translator. The translating
  is done on your PC; no text is sent. Settings > Subtitles turns it off.
- **YouTube** (`youtube.com`, `music.youtube.com`, `i.ytimg.com`): to play
  songs and videos, find a song's best match, show covers and an artist's
  details. While YouTube is out of reach (the PC just started, no network),
  `youtube.com/generate_204`, an empty page, every few seconds until it answers. Playback goes through [yt-dlp](https://github.com/yt-dlp/yt-dlp),
  which asks YouTube the way a browser would.
- **LRCLIB** (`lrclib.net`): the song's title and artist, to find its lyrics.
- **SponsorBlock** (`sponsor.ajay.app`), only if you turn it on (asked once,
  at your first video; Settings > Playback): the first 4 characters of the
  SHA-256 of the video's ID, never the ID itself, to find the parts to skip.
  SponsorBlock answers for every video sharing those 4 characters and the
  app picks the right one.
- **GitHub** (`api.github.com`, `github.com`): to see whether Ghost Engine,
  yt-dlp or mpv has a newer version, and to download it when you say so.
- **Discord** (`cdn.discordapp.com`): your avatar, for the profile card.
- **nodejs.org**: only when the installer or an update fetches node.
- **GitHub** (`raw.githubusercontent.com`), once a day: a small public file
  (`events.json`) that says whether a yearly event such as Wrapped is on.
  Nothing is sent with it. When Wrapped is on and you open it, your yearly
  summary goes to the page on `thetakanosu.github.io` after the `#` of the
  address, which browsers never send to any server: the page reads it on
  your PC.

None of them gets anything that identifies you beyond what any app's
connection does (your IP address). Opening "Search on Genius" or a link in
the app opens your browser.

## cookies.txt and browser cookies

If you add a `cookies.txt`, or turn on "Use my browser's cookies instead",
your YouTube sign-in is used only to ask YouTube for a song when it wants a
signed-in user. It goes to YouTube and nowhere else, is never copied out of
your PC, and the browser option is off until you turn it on. Treat
`cookies.txt` like a password: do not share it. [How to get one](docs/cookies.md).

With the browser option on, **Import your YouTube subscriptions** (Following)
also reads the list of channels you subscribe to (`youtube.com/feed/channels`),
only when you press it; they are followed here after you confirm, and nothing
is changed on your YouTube account.

## Discord (Ghost RPC)

When it is on, Ghost RPC tells the Discord app on your PC what is playing:
the title, the channel, the playlist's name and the cover. Discord shows that
on your profile, so **your friends and servers see it**. It talks only to
the Discord app on your PC. You can turn songs and videos off separately in
Settings > Discord.

A list you share carries your Discord name, avatar and the artists you play
most, so your friend sees who shared it. Turn this off in Settings > Privacy
("Show your name on lists you share").

## Changes

If this changes, the change is in this file's history on GitHub.
