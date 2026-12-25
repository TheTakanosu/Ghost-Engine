# ==========================================
# GHOST ENGINE - DYNAMIC DISCORD RPC
# ==========================================
# Reads the bridge file scripts/rpc_exporter.lua writes every 2 seconds and
# mirrors it into Discord Rich Presence.
#
# Nothing needs to start this: rpc_exporter.lua launches it when mpv opens, and
# it exits once mpv is gone. Run it by hand only to watch what it is doing —
# `ghost_rpc.bat`, or `python ghost_rpc.py` — and it will step aside if the
# copy mpv started is already holding the lock.
#
# Environment overrides (all optional):
#   GHOST_RPC_CLIENT_ID  Discord application id used for the presence
#   GHOST_RPC_BRIDGE     path to ghost_rpc.txt, if it is not next to this file
#   GHOST_RPC_PIPE       force a specific discord-ipc-N socket (0-9)
#   GHOST_RPC_ACTIVITY   force one kind: playing / listening / watching / competing
import asyncio
import os
import re
import sys
import time
from pathlib import Path

# Windows consoles default to cp1252, which cannot encode the emoji in these
# messages — and a redirected stdout (the launcher, or any autostart entry)
# inherits that codec. Printing "connected ✅" then raises UnicodeEncodeError
# and kills the agent at the exact moment it succeeds. Force UTF-8 and never
# let a character take the process down.
for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(encoding="utf-8", errors="replace")

# mpv launches this with pythonw.exe, which has no console, so a missing
# dependency would otherwise be an agent that dies without ever saying why.
# The message is still worth printing: running ghost_rpc.bat by hand is the
# way to see it, and that launcher installs the dependency itself.
#
# Started with a Python that lacks it (another one than setup gave it to, or
# one installed later), the agent installs it into its own Python, as
# ghost_rpc.bat does, quietly and once: before this the presence came only
# after the .bat had been run by hand (a friend of Batin's, 2026-12-05).
def _install_pypresence() -> bool:
    import subprocess
    try:
        subprocess.run(
            [sys.executable, "-m", "pip", "install", "--quiet", "--disable-pip-version-check", "pypresence"],
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), timeout=180, check=True,
        )
        return True
    except Exception:
        return False


try:
    from pypresence import ActivityType, Presence  # noqa: E402
except ImportError:
    if _install_pypresence():
        import importlib
        importlib.invalidate_caches()
    try:
        from pypresence import ActivityType, Presence  # noqa: E402,F811
    except ImportError:
        print("[!] pypresence is not installed. Run ghost_rpc.bat once, or:")
        print("    py -m pip install -r requirements.txt")
        sys.exit(1)

# Public Discord *application* id (not a bot token) — override it with your own
# via GHOST_RPC_CLIENT_ID if you are running your own build.
CLIENT_ID = os.getenv("GHOST_RPC_CLIENT_ID", "1540451413065469992")

# Which discord-ipc-N socket to talk to. Leave unset: pypresence then scans
# 0 through 9 and uses whichever Discord actually opened.
#
# Do not hardcode this. A single Discord client opens `discord-ipc-0`, so
# pinning pipe=1 (as this script used to) only connects when a *second* client
# — Canary, PTB — is already holding pipe 0. That is why the presence appeared
# to depend on having Canary open: with one client running there was nothing on
# pipe 1 and the agent reported "Discord not installed or running".
_pipe = os.getenv("GHOST_RPC_PIPE", "").strip()
PIPE: int | None = int(_pipe) if _pipe.isdigit() else None

# rpc_exporter.lua writes into the mpv config folder. Keeping this script in
# that same folder needs no configuration at all; otherwise point
# GHOST_RPC_BRIDGE at the file.
def _bridge_path() -> Path:
    """Where rpc_exporter.lua is writing.

    In order: the path mpv handed over on the command line, the override
    environment variable, this file's own folder, then mpv's config folder.

    The argument is what makes this reliable. `~~/` in the exporter is mpv's
    *config* directory, and on Windows that is %APPDATA%\\mpv whenever the
    folder exists - not the folder mpv.exe lives in. Both sides working the
    path out separately meant they could disagree, and when they did the
    presence simply never appeared, with nothing on screen to say why.
    """
    if len(sys.argv) > 1 and sys.argv[1].strip():
        return Path(sys.argv[1])

    override = os.getenv("GHOST_RPC_BRIDGE")
    if override:
        return Path(override)

    beside_me = Path(__file__).resolve().parent / "ghost_rpc.txt"
    if beside_me.exists():
        return beside_me

    appdata = os.getenv("APPDATA")
    if appdata:
        in_config = Path(appdata) / "mpv" / "ghost_rpc.txt"
        if in_config.exists():
            return in_config

    return beside_me


BRIDGE_FILE = _bridge_path()

# One agent at a time. mpv launches the agent itself, so opening a second mpv
# window would otherwise start a second agent pushing the same bridge file into
# the same Discord socket, and the two would fight over the card. The loser
# exits immediately; the winner goes on serving both players, since they write
# to the same bridge.
LOCK_FILE = BRIDGE_FILE.with_name("ghost_rpc.lock")

POLL_SECONDS = 2.0
# How long a freshly started agent waits for a player before giving up. mpv
# starts this agent itself and its exporter writes the bridge about two seconds
# later, so nothing by now means there is no player to mirror — and an agent
# with nothing to mirror is exactly the process this is meant never to become.
STARTUP_GRACE = 30.0
# The exporter refreshes every 2 s, so a file older than this means mpv is gone.
# Checking the timestamp replaces the old `tasklist` call, which spawned a
# process on every single tick, forever.
STALE_AFTER = 8.0
# read_bridge() caught the exporter between emptying the file and refilling it.
# The player is alive; this poll just has nothing to say.
MID_WRITE = object()
# A jump larger than this means a seek or a playlist loop, so the elapsed timer
# has to be re-synced rather than left running.
SEEK_THRESHOLD = 3.0
# How far Discord's clock may wander from mpv's before the timer is re-anchored.
# Anything past this is visible next to the player, and buffering mid-track is
# enough to cause it.
DRIFT_TOLERANCE = 3.0
RECONNECT_BACKOFF = (2, 5, 10, 30)
# How long Discord may be gone before an agent that mpv started leaves. The
# exporter looks every 2 s and starts another when Discord is back; it has to
# have seen it gone first, so this is longer than a few of its looks.
DISCORD_GONE_AFTER = 10.0
# mpv hands over the bridge file. Run by hand there is no exporter to start it
# again, so then it goes on waiting for Discord.
STARTED_BY_MPV = len(sys.argv) > 1 and bool(sys.argv[1].strip())

_VIDEO_ID_RE = re.compile(r"(?:v=|/|^)([A-Za-z0-9_-]{11})(?:[?&]|$)")

# mqdefault, not hqdefault. Measured across several videos: default (120x90),
# hqdefault (480x360) and sddefault (640x480) are all 4:3, and YouTube pads the
# 16:9 frame into them with black bars baked into the JPEG — which Discord then
# letterboxes again inside its own box, giving the doubled bars.
#
# mqdefault is 320x180, a clean 16:9, and is one of the sizes YouTube generates
# for every video. hq720 and maxresdefault are also clean at 1280x720 but are
# not guaranteed to exist, and a missing image means no artwork at all — not
# worth the risk for a picture Discord draws about 120 px wide.
THUMBNAIL = "https://i.ytimg.com/vi/{video_id}/mqdefault.jpg"

# Button labels. Discord fits two buttons on one row only while the pair is
# short enough; past that it stacks them, and the API offers no way to ask for
# a row. Measured against the real client, holding everything else constant:
#
#   32 chars  "▶ Watch on YouTube" + "Discord Server"   stacked
#   30 chars  "Watch on YouTube"   + "Discord Server"   one row
#   27 chars  "Watch YouTube"      + "Discord Server"   one row
#   14 chars  "YouTube"            + "Discord"          one row
#
# So the ceiling sits between 30 and 32, and a leading emoji is drawn wider
# than the single character it counts as — dropping "▶" is what bought the row.
# Shortening further to "Watch YouTube" would add margin but reads as watching
# the site rather than the video, so 30 is where this stops.
#
# The second button used to be the Discord server. A friend who sees the card
# is better served by where the player comes from: "Get the app" (27 with the
# first) opens the repository, whose README starts with installing it.
BUTTON_WATCH = "Watch on YouTube"
BUTTON_APP = "Get the app"
APP_PAGE = "https://github.com/TheTakanosu/Ghost-Engine"

# Discord already heads the card with the application's name ("Listening to
# Ghost Engine"), so the name only fills a line nothing else can: the channel
# of a local file, the list of a single video.
BRAND = "Ghost Engine"

# A media player should not report "Playing" — audio is "Listening to", video
# is "Watching".
#
# These must be the enum members, not their integers: pypresence reads
# `.value` off whatever it is handed, so a bare int raises
# "'int' object has no attribute 'value'" on the first update.
ACTIVITY_LISTENING = ActivityType.LISTENING
ACTIVITY_WATCHING = ActivityType.WATCHING

_ACTIVITY_NAMES = {
    "playing": ActivityType.PLAYING,
    "listening": ACTIVITY_LISTENING,
    "watching": ACTIVITY_WATCHING,
    "competing": ActivityType.COMPETING,
}

# Force one activity kind for everything, instead of picking per track.
#
# Worth having because some setups filter by activity kind rather than by
# application: Vencord's IgnoreActivities, for instance, can be configured to
# hide "Listening" but allow "Watching". On such a client an audio track
# reported honestly as Listening simply never appears, and the only way to see
# it is to report it as something the filter lets through.
FORCED_ACTIVITY = _ACTIVITY_NAMES.get(
    os.getenv("GHOST_RPC_ACTIVITY", "").strip().lower()
)


def activity_for(has_video: bool):
    if FORCED_ACTIVITY is not None:
        return FORCED_ACTIVITY
    return ACTIVITY_WATCHING if has_video else ACTIVITY_LISTENING


def compose(state: dict, status: str, anchor: int = 0) -> dict:
    """Builds the presence card.

    Discord lays the card out as: details, then state, then large_text. So the
    three lines are the track, its channel, and the playlist it plays from, as
    Spotify shows track, artist and album — and the artwork is the video's own
    thumbnail rather than a static logo.

    `status` is "playing", "paused" or "loading". Only "playing" carries
    timestamps: a timer next to a paused or still-loading track counts time the
    listener is not hearing.
    """
    payload: dict = {
        "activity_type": activity_for(state["has_video"]),
        "details": state["title"],
        # Discord refuses a state or large_text shorter than two characters.
        "state": state["channel"] if len(state["channel"]) >= 2 else BRAND,
    }
    if len(state["list"]) >= 2:
        payload["large_text"] = f"Playlist: {state['list']}"
    elif payload["state"] != BRAND:
        payload["large_text"] = BRAND

    # No large_image falls back to the application's own icon, which is the
    # right look for a local file with no thumbnail to show.
    if state["video_id"]:
        payload["large_image"] = THUMBNAIL.format(video_id=state["video_id"])

    buttons = []
    if state["video_id"]:
        buttons.append({
            "label": BUTTON_WATCH,
            "url": f"https://www.youtube.com/watch?v={state['video_id']}",
        })
    buttons.append({"label": BUTTON_APP, "url": APP_PAGE})
    payload["buttons"] = buttons

    if status == "paused" and state["ended"]:
        payload["state"] = "🏁 End of the video"
    elif status == "paused":
        payload["state"] = f"⏸️ Paused at {format_timestamp(state['position'])}"
    elif status == "loading":
        payload["state"] = "⏳ Loading…"
    else:
        payload["start"] = anchor
        # With an end as well as a start, Discord draws a progress bar and the
        # track's real length instead of an open-ended counter. Sped up, the
        # bar is as long as the wall-clock time it will take, so it fills
        # exactly as the video ends.
        if state["duration"] > 0:
            payload["end"] = anchor + int(state["duration"] / state["speed"])

    return payload


def format_timestamp(seconds: float) -> str:
    minutes, secs = divmod(int(seconds), 60)
    hours, minutes = divmod(minutes, 60)
    if hours > 0:
        return f"{hours:02d}:{minutes:02d}:{secs:02d}"
    return f"{minutes:02d}:{secs:02d}"


def _line(lines: list[str], index: int, default: str = "") -> str:
    return lines[index].strip() if index < len(lines) else default


def _number(text: str, default: float = 0.0) -> float:
    try:
        return float(text)
    except (TypeError, ValueError):
        return default


def read_bridge():
    """Current player state, None when mpv is not running, or MID_WRITE.

    Freshness is judged by the file's mtime: the exporter rewrites it every
    2 seconds while mpv lives, and stops the moment it exits.

    A fresh file that will not parse is not a closed player. The exporter
    opens the bridge with "w", which empties it before the new lines go in, so
    a read landing in that gap sees nothing or half a file. Both sides tick
    every 2 seconds, so their phases drift into line eventually — reporting
    that as None made the agent decide mpv had closed and exit, which is why
    the presence vanished after the player sat idle for a while.

    Lines past the fourth were added later, so a bridge written by an older
    exporter still reads — it just reports "playing, unknown length, no id".
    """
    try:
        if time.time() - BRIDGE_FILE.stat().st_mtime > STALE_AFTER:
            return None
    except OSError:
        return None

    try:
        lines = BRIDGE_FILE.read_text(encoding="utf-8").splitlines()
    except (OSError, UnicodeDecodeError):
        return MID_WRITE

    if len(lines) < 4:
        return MID_WRITE

    paused = _line(lines, 1).lower() in ("true", "yes")
    core_idle = _line(lines, 4, "no").lower() in ("true", "yes")

    return {
        "title": lines[0][:128],
        "paused": paused,
        # The exporter can be caught mid-write; treat a bad value as the start.
        "position": _number(_line(lines, 2)),
        "has_video": _line(lines, 3, "no") != "no",
        # Idle while not paused means loading or buffering: mpv has the title
        # but no audio is coming out yet.
        "loading": core_idle and not paused,
        "duration": _number(_line(lines, 5)),
        "video_id": video_id_from(_line(lines, 6)),
        "channel": _line(lines, 7),
        # Turned off in Ghost Engine's settings for this kind of playback.
        "hidden": _line(lines, 8, "no").lower() in ("true", "yes"),
        "list": _line(lines, 9)[:100],
        # Playback speed. Discord counts wall-clock seconds, so every timer
        # below divides media time by this. Nonsense reads as normal speed.
        "speed": speed if (speed := _number(_line(lines, 10), 1.0)) > 0 else 1.0,
        # A video left standing at its end.
        "ended": _line(lines, 11, "no").lower() in ("true", "yes"),
    }


_lock_fd: int | None = None


def claim_single_instance() -> bool:
    """True if this process is the only agent, False if another already runs.

    An advisory byte lock, not a pid file: the operating system releases it the
    moment the holder dies, so an agent killed from Task Manager or lost with a
    crashed mpv does not leave a stale claim that blocks every later start.
    """
    global _lock_fd
    try:
        fd = os.open(LOCK_FILE, os.O_RDWR | os.O_CREAT)
    except OSError:
        # A read-only or missing folder is not a reason to refuse to run; the
        # lock is a convenience, not a correctness requirement.
        return True

    try:
        if os.name == "nt":
            import msvcrt

            msvcrt.locking(fd, msvcrt.LK_NBLCK, 1)
        else:
            import fcntl

            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        os.close(fd)
        return False

    # Held for the life of the process — closing the descriptor drops the lock.
    _lock_fd = fd
    return True


def video_id_from(path: str) -> str:
    """Recovers the YouTube id from whatever mpv was handed."""
    match = _VIDEO_ID_RE.search(path or "")
    return match.group(1) if match else ""


def discord_open() -> bool:
    """Whether a Discord is there to talk to; True when that cannot be told."""
    if os.name != "nt":
        return True
    try:
        names = os.listdir("\\\\.\\pipe\\")
    except OSError:
        return True
    return any(re.fullmatch(r"discord-ipc-\d", name) for name in names)


class PresenceAgent:
    """Owns the Discord connection and survives Discord restarting.

    pypresence raises on a dropped pipe, and the previous version swallowed
    that in a bare `except: pass` — so once Discord restarted the loop kept
    spinning against a dead socket and the presence never came back. Here the
    connection state is tracked explicitly and re-established on failure.
    """

    def __init__(self) -> None:
        self.rpc: Presence | None = None
        self._attempt = 0

    def ensure_connected(self) -> bool:
        if self.rpc is not None:
            return True
        try:
            rpc = Presence(CLIENT_ID, pipe=PIPE) if PIPE is not None else Presence(CLIENT_ID)
            rpc.connect()
        except Exception as exc:
            delay = RECONNECT_BACKOFF[min(self._attempt, len(RECONNECT_BACKOFF) - 1)]
            self._attempt += 1
            print(f"[!] Discord not reachable ({exc}). Retrying in {delay}s.")
            time.sleep(delay)
            return False

        self.rpc = rpc
        self._attempt = 0
        print("[+] Ghost Engine RPC Module successfully connected! ✅")
        return True

    def _drop(self, exc: Exception) -> None:
        print(f"[-] Discord connection lost ({exc}). Will reconnect.")
        try:
            if self.rpc is not None:
                self.rpc.close()
        except Exception:
            pass
        self.rpc = None

    def lost(self) -> bool:
        """True once, when Discord has closed the connection.

        A dead pipe used to be noticed only by the next update, and one long
        song sends none: Discord restarted meanwhile, or one of two clients
        closed, and the card stayed away until the song changed. pypresence's
        loop runs only while it sends, so it is given a moment to hear of it.
        """
        if self.rpc is None:
            return False
        try:
            self.rpc.loop.run_until_complete(asyncio.sleep(0.01))
            gone = self.rpc.sock_reader.at_eof() or self.rpc.sock_reader.exception() is not None
        except Exception:
            return False   # another pypresence: as before, the next update tells
        if gone:
            self._drop(ConnectionError("Discord closed it"))
        return gone

    def update(self, **fields) -> bool:
        try:
            self.rpc.update(**fields)
            return True
        except Exception as exc:
            self._drop(exc)
            return False

    def close(self) -> None:
        """Hands the socket back before exit.

        Leaving it to the interpreter means pypresence's asyncio transport is
        collected during shutdown, which prints an "I/O operation on closed
        pipe" traceback over the agent's last line.
        """
        if self.rpc is None:
            return
        try:
            self.rpc.close()
        except Exception:
            pass
        self.rpc = None

    def clear(self) -> bool:
        if self.rpc is None:
            return False
        try:
            self.rpc.clear()
            return True
        except Exception as exc:
            self._drop(exc)
            return False


def run_advanced_ghost_presence() -> None:
    agent = PresenceAgent()

    last_title = ""
    last_pause_state = None
    last_loading = None
    last_ended = None
    last_has_video = None
    last_position = 0.0
    last_speed = 1.0
    last_poll = time.monotonic()
    anchor = 0          # the epoch Discord is counting from
    is_cleared = True
    seen_mpv = False
    started = time.monotonic()
    discord_seen = started

    while True:
        # Read the player before requiring Discord, not after. The reconnect
        # backoff below ends in `continue`, so with Discord shut down the agent
        # would never reach this line — and would sit in that backoff forever
        # waiting to report a player that had already closed. Which is exactly
        # the leftover process this agent is meant not to become.
        state = read_bridge()
        if state is MID_WRITE:
            # Retry shortly rather than a full poll later: the write it caught
            # finishes within milliseconds.
            time.sleep(0.25)
            continue

        # Both questions about whether this process should still exist are
        # settled here, before Discord is involved at all: an unreachable
        # Discord sends the loop back around from the reconnect backoff below,
        # so anything placed after it is unreachable exactly when the agent has
        # the most reason to leave.
        if state is not None:
            seen_mpv = True
        elif seen_mpv:
            # A failed clear means the socket is already gone, and that takes
            # the presence with it, so there is nothing left to show either way.
            if not is_cleared and agent.clear():
                print("[-] MPV process terminated. RPC cleared.")
            print("[*] mpv closed. Agent exiting.")
            agent.close()
            return
        elif time.monotonic() - started > STARTUP_GRACE:
            # Run by hand with no mpv open. The agent's whole life is one mpv
            # session, so there is nothing here worth waiting around for.
            print(f"[*] No mpv within {int(STARTUP_GRACE)}s. Nothing to mirror.")
            agent.close()
            return

        if agent.lost():
            is_cleared = True   # nothing is on the profile: put it there again
            anchor = 0

        if discord_open():
            discord_seen = time.monotonic()
        elif STARTED_BY_MPV:
            if time.monotonic() - discord_seen > DISCORD_GONE_AFTER:
                print("[*] Discord closed. Agent exiting.")
                agent.close()
                return
            time.sleep(POLL_SECONDS)
            continue

        if not agent.ensure_connected():
            continue

        if state is None:
            time.sleep(POLL_SECONDS)
            continue

        if state["hidden"]:
            # Off for this kind: nothing on the profile until it is on again
            # (or the next song is of a kind that is shown).
            if not is_cleared and agent.clear():
                is_cleared = True
                anchor = 0
            time.sleep(POLL_SECONDS)
            continue

        # Has Discord's clock wandered away from the player's? mpv is the truth;
        # anything past the tolerance gets re-anchored. This is what keeps the
        # timer honest through buffering, and it is why the anchor is checked
        # every poll rather than only when the track changes.
        drifted = False
        if anchor and not state["paused"] and not state["loading"]:
            shown = time.time() - anchor
            drifted = abs(shown - state["position"] / state["speed"]) > DRIFT_TOLERANCE

        # A jump is movement the playback itself does not explain: at 2x a
        # 2 s poll moves the position 4 s, which used to read as a seek.
        now = time.monotonic()
        moving = not state["paused"] and not state["loading"]
        expected = (now - last_poll) * state["speed"] if moving else 0.0
        time_jumped = abs(state["position"] - last_position - expected) > SEEK_THRESHOLD * max(1.0, state["speed"])
        last_poll = now
        changed = (
            state["title"] != last_title
            or state["paused"] != last_pause_state
            or state["loading"] != last_loading
            or state["ended"] != last_ended
            # "Listen only audio" turns the picture off on the same video:
            # Watching becomes Listening (Batin, 2026-11-20).
            or state["has_video"] != last_has_video
            or time_jumped
            or state["speed"] != last_speed
            or drifted
            or is_cleared
        )

        if changed:
            if state["paused"] or state["loading"]:
                # Wipe the old presence first: Discord keeps a running timer
                # alive otherwise, so a paused track would still tick upward.
                #
                # "loading" is the one that mattered — mpv has the title while
                # yt-dlp is still resolving the stream, and anchoring a timer
                # there counted the whole load, which is what put the clock
                # several seconds ahead of the audio.
                if not agent.clear():
                    continue
                time.sleep(0.3)
                status = "paused" if state["paused"] else "loading"
                ok = agent.update(**compose(state, status))
                anchor = 0
            else:
                anchor = int(time.time() - state["position"] / state["speed"])
                if drifted:
                    print(f"[~] Re-anchored timer to {format_timestamp(state['position'])}")
                ok = agent.update(**compose(state, "playing", anchor))

            if ok:
                last_title = state["title"]
                last_pause_state = state["paused"]
                last_loading = state["loading"]
                last_ended = state["ended"]
                last_has_video = state["has_video"]
                last_speed = state["speed"]
                is_cleared = False
            else:
                anchor = 0

        last_position = state["position"]
        time.sleep(POLL_SECONDS)


if __name__ == "__main__":
    if not claim_single_instance():
        print("[*] Another agent already has the lock. Nothing to do.")
        sys.exit(0)

    print(f"[*] Bridge file: {BRIDGE_FILE}")
    try:
        run_advanced_ghost_presence()
    except KeyboardInterrupt:
        print("\n[*] Stopped.")
