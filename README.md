# Ghost Engine

[![tests](https://github.com/TheTakanosu/Ghost-Engine/actions/workflows/ci.yml/badge.svg)](https://github.com/TheTakanosu/Ghost-Engine/actions/workflows/ci.yml)

A music and video player for Windows that plays YouTube: your playlists in a
library, synced lyrics, and YouTube itself in one window, with no ads and a
fraction of the memory a browser tab or Spotify takes.

![A video from a playlist: the playlist beside it, recommendations under it](docs/screenshots/video.png)

| | |
|---|---|
| ![A playlist with the now playing view beside it](docs/screenshots/playlist.png) | ![Synced lyrics](docs/screenshots/lyrics.png) |
| ![Home](docs/screenshots/home.png) | ![A playlist in the Light theme](docs/screenshots/light.png) |

<sub>On screen: [Big Buck Bunny](https://studio.blender.org/projects/big-buck-bunny/), © Blender Foundation, CC BY 3.0.</sub>

## What it does

**Songs**
- **Your playlists, as a library.** Import them from Spotify with a link, or
  search and build your own: covers, colours, folders, sorting, search.
- **Synced lyrics**, line by line, and **lyrics as a picture** to share.
- **A shuffle that remembers:** what you haven't heard lately comes first. And
  a song you never want to hear again is passed over, everywhere.
- **A queue** you drag into order, **radio** from any song, **autoplay** when a
  list ends, **normalize volume** and a ten-band **equalizer**.
- **Songs kept on your disk** to play without the internet.

**Videos**
- **YouTube inside the app:** your home feed, the channels you follow (import
  your subscriptions in one click), history, comments, tabs, live streams, and
  a mini player in the corner. A video goes on from where you left it.
- **Sponsors skipped** with [SponsorBlock](https://sponsor.ajay.app), if you
  want it, with an Undo.

**Everywhere**
- **What you play, on your Discord profile**, with the thumbnail and a real
  progress bar.
- **English and Turkish** (Türkçe): Settings > Appearance > Language.
- **Themes** (Purple, Black, Light) **and an accent colour** of your choice, zoom, and a **search in
  Settings** that finds any setting.
- **A backup** of your lists, history and settings in one zip.

### Light enough to leave on while you play

Measured in Counter-Strike 2 on one PC (RX 6800, 32 GB), standing still on the
same spot, 60 seconds a run, frame times from
[PresentMon](https://github.com/GameTechDev/PresentMon), memory as Task
Manager counts it:

| Playing while you game | Average FPS | Memory |
|---|---|---|
| Nothing | 546 | — |
| **Ghost Engine** | 530 | **~100 MB** |
| Spotify | 525–534 | ~720 MB |
| Spotify with a Spicetify theme, window in view | 395 | ~790 MB |

Playing music costs a game a few percent whichever player does it; the
difference is memory, about a seventh, and no need for a Spotify mod to have
the look you want.

---

## Install

> [!IMPORTANT]
> **Windows 11 with Smart App Control on** lets only signed programs run. Ghost
> Engine, mpv and yt-dlp are not signed (a certificate costs money every year),
> so Windows blocks them and the app may not even open. Setup tells you when it
> is on. Windows can't make an exception for one app: the only way is to turn it
> off in **Windows Security > App & browser control**. An up-to-date Windows 11
> lets you turn it back on there; older versions need Windows to be reset for
> that. That is your call.

1. Download **`Ghost-Engine-Install.zip`** from
   [Releases](https://github.com/TheTakanosu/Ghost-Engine/releases/latest)
2. Unpack it anywhere (it makes a folder of its own)
3. Double-click **`install.bat`**

One screen says what gets installed and where. **Enter** installs it; **C**
changes the folder or drive, the Discord card or the desktop shortcut first.
A couple of minutes on a normal connection, **no administrator
rights**, Windows 10 (1803 or newer) or 11. The first time the app opens, a
short tour shows you around.

**This download contains no `.exe` files.** The app is built by GitHub from
this repository's source; mpv, yt-dlp and node come from their own projects at
install time, checked against their published checksums.
[What gets installed, and where it comes from](docs/details.md#what-gets-installed-and-where-it-comes-from).

It goes to `%LOCALAPPDATA%\Programs\Ghost Engine`
([what is where](docs/details.md#where-it-lives)). Undo it with
**`uninstall.bat`**, or from Installed apps in Windows: it asks whether only
the app goes, or your playlists, history and settings too
([what each removes](docs/details.md#uninstalling)).

### Updates

The app checks once a day and shows a download icon in its top bar when
something is newer: Ghost Engine itself, or yt-dlp, which YouTube changes
break every few weeks. Click it, tick what to update, done. **It never
updates by itself.** [How updates work](docs/details.md#staying-current).

---

## Getting started

- **Import from Spotify:** the library's **+** menu, or the welcome card on
  Home. Paste a playlist link; each track is matched to its song on YouTube.
- **Search** at the top finds songs, artists, albums and YouTube videos; paste
  a YouTube link to play it.
- **Double-click** a list or a song to play it. <kbd>Space</kbd> pauses
  anywhere, and **Settings > Help and shortcuts** has every key (and the tour
  again).

Your lists are plain `.m3u` files in `Music\Ghost Engine`, yours to keep. mpv
plays them on its own too: [mpv without the app](docs/details.md#mpv-on-its-own).

## Privacy and legal

Ghost Engine collects nothing about you and has no server.
[Privacy](PRIVACY.md) lists what it keeps on your PC and who it talks to.

It is for personal use. It plays what YouTube serves through
[yt-dlp](https://github.com/yt-dlp/yt-dlp), and keeping to YouTube's terms and
to copyright in what you play or keep on your disk is up to you. It is not
affiliated with YouTube, Google, Spotify or Discord.

## Help

Something not working? [If something is wrong](docs/details.md#if-something-is-wrong)
covers the usual answers, and the [Discord server](https://discord.gg/w6cR8JU3qP)
the rest. [Ghost Engine in detail](docs/details.md) has everything else:
Discord Rich Presence, cookies, Linux and macOS, and the design decisions
behind it.

## Licence

GPL-3.0. See [LICENSE](LICENSE).
