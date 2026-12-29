# Ghost Engine in detail

The [README](../README.md) is the short version. This is the rest: what the
installer fetches and checks, how updates work, mpv without the app, Discord,
cookies, what to do when something is wrong, and why things are the way they
are.

- [Linux and macOS](#linux-and-macos)
- [What gets installed, and where it comes from](#what-gets-installed-and-where-it-comes-from)
- [Staying current](#staying-current)
- [mpv on its own](#mpv-on-its-own)
- [Discord Rich Presence](#discord-rich-presence)
- [The Vencord plugin](#the-vencord-plugin-optional-from-the-bots-days)
- [If something is wrong](#if-something-is-wrong)
- [Design decisions](#design-decisions)

## Linux and macOS

The installer is Windows-only — it is a `.bat` that leans on `tar.exe` and the
Windows mpv builds. **Everything it installs is not.** mpv, the Lua scripts, the
Python presence agent and the `.m3u` files the bot produces all work the same on
Linux and macOS, so the setup is a copy rather than an installer:

```bash
# mpv from your package manager, with yt-dlp beside it
sudo apt install mpv yt-dlp        # or: brew install mpv yt-dlp
pip install --user pypresence      # only if you want Rich Presence

# then drop the payload into mpv's config folder
mkdir -p ~/.config/mpv
cp -r mpv/* ~/.config/mpv/
```

`rpc_exporter.lua` already looks for `python3` on those platforms, and GhostPlay
already knows where mpv usually lives on each. A native installer for them is
worth writing if people ask for it; until then this is four commands and it is
the same set of files.

---

## What gets installed, and where it comes from

**This download contains no `.exe` files.** Everything executable is fetched
from the project that publishes it, at install time:

| | From | Checked |
|---|---|---|
| `GhostEngine.exe` and the Qt libraries beside it | Built by GitHub from this repository's source when a version is tagged ([the workflow](../.github/workflows/release.yml); each run's log is public), attached to the [release](https://github.com/TheTakanosu/Ghost-Engine/releases/latest) | ✅ SHA-256, against the one GitHub records for the file |
| `mpv.exe` | [shinchiro's Windows builds](https://github.com/shinchiro/mpv-winbuild-cmake/releases) — the ones mpv.io points at | — |
| `yt-dlp.exe` + `_internal` (`yt-dlp_win.zip`) | [yt-dlp releases](https://github.com/yt-dlp/yt-dlp/releases/latest) | ✅ SHA-256, against the sum yt-dlp publishes with the release |
| `node.exe` *(skipped if a node 22+ is already there; an older one is left alone)* | [nodejs.org](https://nodejs.org/dist/), the current LTS | ✅ SHA-256, against the sums node publishes |

The rest is ours and small: `mpv.conf`, a handful of Lua scripts and a Python
agent, all of which you can read in this repo in about five minutes. The app
is ours too, and nobody's machine builds it but GitHub's, from the source you
can read here.

This is on purpose. An installer that hands you binaries asks you to trust
whoever built them; one that fetches from the source and verifies the checksum
does not. If yt-dlp's file does not match its published sum, the install stops
and says so rather than carrying on.

**It also means yt-dlp is current.** That matters more than it sounds: YouTube
changes its player often and yt-dlp ships fixes within days. A bundled copy
would be broken within weeks, and it would look like *this* was what broke.

## Where it lives

`%LOCALAPPDATA%\Programs\Ghost Engine`, unless you pick another folder in
setup. **Settings > Open Ghost Engine's folder** opens it. Inside:

| Folder | What is in it |
|---|---|
| `app` | `GhostEngine.exe` and its Qt libraries |
| `player` | mpv, `mpv.conf`, `scripts`, and your `cookies.txt` if you add one |
| `tools` | yt-dlp and node |
| `update` | `update.bat`, `uninstall.ps1`, and the last version, to go back to |

**Until 1.9.0 all of it lay in one folder, `C:\mpv`.** From 1.9.1 the app moves
itself, once, the first time it opens after the update: it copies everything,
compares every file, turns the shortcuts, and deletes the old folder only once
mpv has run in the new place. Files of your own in the old folder are left
there, and the app shows you both places when it is done. If the move cannot
be finished, nothing is changed and it says why. A folder you had picked
yourself, `D:\mpv` say, stays where it is; only its inside is put in order.

Something else on your PC that starts `C:\mpv\mpv.exe` has to be pointed at
`player\mpv.exe` in the new folder.

## Uninstalling

`uninstall.bat` from the download, or **Installed apps** in Windows. It asks
what should go, and nothing goes until you pick; Enter or a wrong key asks
again.

| You pick | What goes | What stays |
|---|---|---|
| **1, only the app** | the folder above with all that is in it (`cookies.txt` and your `mpv.conf` changes too), the shortcuts, its line in Installed apps, starting with Windows, file associations | your playlists, history, downloads and settings; it says where. Install again and they are found by themselves |
| **2, everything** | all of that, and your history, downloads, pictures, settings and Ghost Engine's temporary files, for good; your playlists (`Music\Ghost Engine`) to the Recycle Bin | folders you added to the library, and backups you made |
| **Q** | nothing | everything |

**2** first shows each thing that would go, with its size, and then wants the
word `DELETE` typed. Where Windows has no Recycle Bin for your playlists (a
network drive, a USB stick, a bin turned off) they are left where they are
rather than deleted for good. `uninstall.bat -Unattended` asks nothing and
removes only the app.

## Staying current

Two things fall behind: yt-dlp, which breaks when YouTube changes its player,
and Ghost Engine itself. mpv checks both — **at most once a day, in the
background, never blocking playback** — and puts a line on screen when either
has a newer release:

```
yt-dlp is out of date (2026.08.19 → 2026.09.11)
Videos may stop resolving.
Ghost Engine 1.3.0 is out (you have 1.2.5).
Run update.bat in Ghost Engine's update folder.
```

The app checks too, once a day: when something is behind, a download icon
appears in its top bar, and the tray icon's **Check for updates...** asks at
any time. It opens a window with a box for each part (Ghost Engine, yt-dlp,
mpv, node), what you have and what is out; tick what to update. Behind it runs
the same `update.ps1`, with the same checks. Updating Ghost Engine itself
closes the app, updates in a window of its own and opens the app again.

`update.bat` in the `update` folder does the same without the app:

- **Ghost Engine:** a newer release is installed straight away, the app with
  it (an open app is closed first, after asking); both zips are checked
  against the SHA-256 GitHub records for them. A newer **pre-release** (a
  test build) is only offered: it is labelled as one and installs only if you
  answer yes. `cookies.txt` is never touched.
- **An update that breaks is undone.** The files it is about to replace are
  kept first, in a hidden `.previous` folder (about 40 MB); if something fails
  half way they are put back. To go back later yourself: **Settings > Updates >
  Go back**, or `update.bat -Back`. The move to the new folder in 1.9.1 leaves
  the version before it behind, so there is nothing to go back to until the
  next update.
- **The updater can be mended.** Before it works, `update.ps1` looks at the one
  published with the newest release and uses that when it is another, checked
  like every other file. Should the one in your folder be missing or broken,
  the app fetches it by itself.
- **Your `mpv.conf` changes stay.** If you set `volume=20`, it is still 20
  after an update, and settings the release adds are added around it. Values
  you left alone follow the release; a line you deleted stays deleted. The
  file from before the merge is kept as `mpv.conf.bak`, and the installer
  handles a second run the same way.
  An update from 1.2.5 or 1.2.6 replaced a changed `mpv.conf` once and left
  yours as `mpv.conf.bak`; the next update brings those changes back from it.
- **yt-dlp:** fetched from yt-dlp's own release and checked against its
  published SHA-256, the same rules as the installer.
- **node:** left alone while yt-dlp accepts it (22 or newer). An older one is
  replaced with the current LTS, checked against node's published SHA-256.
- **mpv:** replaced with the latest Windows build when the one installed is
  more than a month behind it (close mpv first). The installer keeps an mpv
  that is already there, so this is what stops an old build lingering: a
  December 2025 build lost its playlist menu, console and stats until restart
  whenever the window was minimised during a song change, and mpv fixed that a
  week later.

Nothing is replaced when a checksum does not match. Reopen mpv afterwards; an
open player keeps the scripts it started with.

**It never updates by itself.** A media player that silently replaces files on
your disk because you opened a video is not a trade anyone agreed to, and on a
metered connection it is worse than rude. It tells you; you run `update.bat`.

The Ghost Engine check needs an install from 1.2.5 or later, which writes a
`VERSION` file; older installs only hear about yt-dlp until they are installed
once more. Turn the checks off with `GHOST_NO_UPDATE_CHECK=1`, or by deleting
`scripts/updatecheck.lua`.

---

## mpv on its own

The app is optional: mpv plays the lists by itself too. Drag a `.m3u` onto
`mpv.exe` in the `player` folder. To open them with a double-click, run
`mpv.exe --register` there once and pick mpv in Windows; setup changes no file
types.

An audio export announces itself in the console with `Ghost-Audio is online!`
and plays with no video track but a normal window. A video export plays
normally. Both loop.

Useful keys once it is playing: <kbd>Space</kbd> pause, <kbd>&larr;</kbd>
<kbd>&rarr;</kbd> seek, <kbd>&uarr;</kbd> <kbd>&darr;</kbd> volume,
<kbd>&lt;</kbd> <kbd>&gt;</kbd> previous / next track, <kbd>q</kbd> quit.

### Spotify imports play the song, not a live version

A Spotify playlist has no YouTube ids, so each track is written as a search
and, left alone, whatever YouTube ranks first would play — now and then a live
set, a slowed + reverb edit or a cover. `scripts/songmatch.lua` picks instead:
audio lists ask YouTube Music for songs first, and a result is used only when its
title has the track name, it carries no variant word (live, slowed, cover,
remix, acoustic...) the track itself lacks, and the video names the expected
artist. When nothing passes, YouTube's first result still plays if it is the
same song in another version (`bye - super slowed` as a slowed + reverb edit);
if it is some other song, or YouTube has nothing, the entry is skipped with a
short on-screen note instead of playing the wrong track. The next track is
resolved while the current one plays, so it adds no wait between songs. Turn it
off with `GHOST_NO_SONGMATCH=1`.

**Slow connection, lower resolution.** Videos open at up to 1080p. If one keeps
stopping to buffer (twice within a minute), mpv switches to 720p for the rest
of the session and reopens the video where it was; if it still stalls, 480p.
After ten minutes without a stop, the next video you open goes back up a step;
reopening mpv starts at 1080p again.
Song lists fetch audio only and are not affected, and a `ytdl-format` you
wrote yourself without a height limit is left alone. Turn it off with
`GHOST_NO_AUTO_QUALITY=1`, or by deleting `scripts/quality.lua`.

The artist check knows that some artists use a longer name on Spotify than on
YouTube: a YouTube name the Spotify one starts with counts as the same artist,
so `Asteriaarchive` matches uploads titled `asteria - <song>`, and the same goes
for any other second account or `X Official` name. Once such a name has been
seen, the artist's next songs that the Spotify name does not find are searched
again under it. There is no per-artist list to keep up. Age-restricted songs
are checked with your cookies.txt and still opened when YouTube refuses the
check, so they reach the cookie retry below instead of being skipped.
Rich Presence still gets the picked video's id, thumbnail and button.

---

## Discord Rich Presence

Unless you turned the Discord card off in setup, there is nothing else to do: while Discord is
open and something plays, Ghost Engine shows it on your profile. Open Discord later and the
card comes then. No Python is needed for it (since 1.8.8), and nothing runs beside the app.

An mpv played without the app (GhostPlay, a `.m3u` opened with mpv, Linux and macOS) still
gets its card from a small Python agent, `ghost_rpc.py`: with Python and `pypresence`
installed, mpv starts it while Discord is open, and it leaves a few seconds after mpv or
Discord closes. Nothing is added to Windows' startup.

The card shows the track, the channel, the playlist, the video's thumbnail and a
progress bar, with buttons to watch it on YouTube and to get Ghost Engine,
and reports **Listening** for audio and **Watching** for video.

To turn it off for one session, set `GHOST_RPC_DISABLE=1` before starting mpv.
For mpv without the app, `ghost_rpc.bat` in the `player` folder prints what the
agent is doing, or why it cannot reach Discord.

### cookies.txt

Optional, and **never share it**: it holds live Google session cookies, and
anyone who gets that file can sign into your account. You do not need one for
normal playback — add one only if you hit age-restricted videos or rate
limiting. Drop it next to `mpv.exe` and `mpv.conf`, and `scripts/cookies.lua`
picks it up. It is in `.gitignore`, so it cannot end up in a commit.
[docs/cookies.md](cookies.md) walks through getting one, and through the
app's other way: **Settings → YouTube sign-in** can let yt-dlp read the
sign-in straight from your browser (off until you turn it on), so there is no
file to export or renew.

Songs are opened without it first, and only a song that fails is retried with
cookies and node. That is on purpose: logged in, YouTube hands out stream links
that mpv cannot open (see [Design decisions](#design-decisions)), so using the
cookies for every song would break the ones that play fine without them. An
age-restricted song fails its first try, then plays on the retry.

**Cookies do not last.** Every cookie has an expiry date, and YouTube also
replaces them early whenever you use the same account in your browser — the old
file then stops working long before its dates say so. Either way the symptom is
the same: songs that will not open, while the same videos still play without
cookies. mpv tells you when this is the likely reason:

```
Your YouTube cookies expired on 2026-09-30.
Export a fresh cookies.txt from your browser and put it next to mpv.exe.
```

or, when a song fails even after its retries with cookies,
`A song would not open even with retries. If this keeps happening, your
cookies.txt has probably expired.` Renewing means exporting a new file the
same way you made the first one and replacing the old one; deleting it also
works and plays everything that does not need a login. yt-dlp is given a copy,
so the file itself is never rewritten.

---

## The Vencord plugin (optional, from the bot's days)

> The Discord bot this plugin was made for is retired as of 1.8.0: the app does
> everything it did. The plugin still plays `.m3u` links posted in Discord.

**[vencord-plugin/](../vencord-plugin/)** adds a play button to the bot's messages
in Discord, so a playlist opens in your mpv without downloading the `.m3u`
first.

It is optional in the strongest sense: it needs a client modification, and the
bot and this setup both work completely without it. Its README covers what it
does, how to build it, and the threat model — it hands things from Discord to a
local process, so who is allowed to trigger that is spelled out rather than
assumed.

The part of it that decides what may reach your player has its own tests, run on
every push: nineteen hostile entries that must be refused — `file://`, `edl://`,
UNC shares, a scheme smuggled behind `ytdl://` — and nine real ones that must
keep working. `npm test`, or `node --test "tests/*.test.ts"`; no dependencies,
because Node runs the plugin's own source.

---

## If something is wrong

**The app does not open, or Windows says it blocked it.** On Windows 11 this is
usually Smart App Control, which lets only signed programs run; Ghost Engine,
mpv and yt-dlp are not signed. It has no exception for one app. Turning it off
is in Windows Security > App & browser control. An up-to-date Windows 11 lets you
turn it back on there; older versions need Windows to be reset for that.

**Videos will not play.** Almost always yt-dlp being out of date against a
YouTube change — use the app's Update window, or `update.bat` in the `update` folder. mpv normally warns you
about this on its own before it gets that far. If it still fails, node is worth
installing; YouTube increasingly asks the player to run JavaScript, and a song
that fails is retried with node.

**Age-restricted songs fail even with cookies.txt.** The cookies have expired or
been replaced by YouTube — see [cookies.txt](#cookiestxt). The retry needs node
too, so install it if you skipped it.

**No window on an audio playlist.** You are on an older copy of `ghost.lua`;
re-run `install.bat`.

**The Discord card not showing.** Discord has to be open on the same PC, and both
sides have to allow it: Settings > Discord in Ghost Engine, and Activity Privacy >
Share your activity in Discord. For mpv without the app, run `ghost_rpc.bat` and
read what it says; usually `pypresence` is missing (`py -m pip install pypresence`).

**Nothing above helped:** [Discord](https://discord.gg/w6cR8JU3qP).

---

## Design decisions

Places where the obvious choice was rejected, and why. Most of these were measured against the real client rather than reasoned about.

**Discord fits two RPC buttons on one row only under ~30 characters.** Measured:
`Watch on YouTube` + `Discord Server` (30) sat in a row; adding a `▶` (32) stacked them.
The second button is now `Get the app` (27 together).
There is no API for asking. `Watch YouTube` would add margin but reads as watching the
site rather than the video.

**The Rich Presence timer anchors to playback, not to the track change.** yt-dlp takes
several seconds to resolve a track, and mpv knows the title before audio starts —
anchoring there counted the whole load and put the clock seconds ahead. The exporter
reports `core-idle`, so the agent shows the track without a timer until sound actually
starts, and re-anchors if the clock drifts more than 3 s.

**mpv starts the Rich Presence agent; Windows does not.** The agent used to be
installed as a Startup-folder shortcut, which meant it ran from sign-in to shut-down to
serve a player that is closed most of the day — and Task Manager's Startup tab labelled
the row `pythonw.exe`, because that tab names the program being launched rather than the
shortcut. `rpc_exporter.lua` now spawns the agent when mpv opens, and the agent exits a
few seconds after mpv is gone. There is no startup entry to recognise or to remove, and
nothing to install.

**The interpreter is not renamed for a prettier Task Manager row.** That was the other
way to fix the label: copying `pythonw.exe` to `GhostEngineRPC.exe` works and does
produce a nicer one — but renaming an interpreter to disguise it is a textbook malware
technique that antivirus software flags. Shipping a compiled `.exe` instead trades a
readable Python file for an unsigned binary a stranger should trust *less*.

**The agent reads the player before it requires Discord.** The reconnect backoff ends in
a `continue`, so checking the connection first meant an agent that could not reach
Discord never got as far as reading the bridge — and would sit in that backoff forever
waiting to report a player that had already closed, which is precisely the leftover
process the design is meant to avoid. The same check covers the other end: an agent that
has not seen a player within 30 seconds of starting leaves too, so there is no state in
which it waits indefinitely for an mpv that is never coming. An advisory lock file,
released by the operating system when its holder dies, keeps a second mpv window from
starting a second agent.

**Audio exports still get a window.** `#GHOST_AUDIO` sets `vid=no`, and with no video
track mpv opens no window at all — leaving a playlist running with no way to seek, pause
or change the volume short of a terminal nobody has open. `ghost.lua` sets `force-window`
alongside it, so an audio list gets the usual window and on-screen controls.

**node is the retry, not the first try.** With yt-dlp 2026.10.21, stream URLs resolved
with node's help answered mpv with 403 for every entry of a playlist, while the same
songs resolved without node played. So `cookies.lua` leaves node out at first and adds
it only when ghost.lua retries an entry that failed. Its hook runs at priority 5,
ahead of mpv's own ytdl_hook at 10: at 40 it had been setting options that only reached
the *next* file.

**Cookies are the retry too.** With valid cookies, YouTube gives yt-dlp only web-client
stream URLs. Those need node, and they answer 403 unless they are fetched in ranged chunks
the way yt-dlp downloads. mpv asks for the whole file. Measured on one song: yt-dlp
downloaded it with cookies and node, mpv got 403 for the same URL, and the same URL played
with a `range=` added. The song played without cookies too. So cookies join node on the
retry, where they are what an age-restricted song needs, and that retry gets a TV-client
URL that opens.

**yt-dlp is the folder build, not the single exe.** The single `yt-dlp.exe` unpacks about
140 files into `%TEMP%` every time it runs, and Defender scans every one of them again:
measured here, 1.2 s and 100–300 % of a core in Defender for each song, plus a leftover
`_MEI` folder whenever mpv stopped yt-dlp early. The `yt-dlp_win.zip` build keeps those files
in `_internal` beside the exe, so Defender scans them once: 0.5 s and almost no Defender
time. Nobody has to add an exclusion. `update.bat` moves an older install over even when
its yt-dlp is already current.

**Config files are found with `find_config_file`, not `~~/`.** The installer puts
`mpv.conf` and the scripts next to `mpv.exe`, but `~~/` means `%APPDATA%\mpv` as soon as that folder
exists, and mpv creates it itself. A `cookies.txt` next to `mpv.exe` was silently never
used, and the update check could miss the yt-dlp beside it.
