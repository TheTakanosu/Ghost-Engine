-- ==========================================
-- GHOST ENGINE - RPC EXPORTER AGENT
-- ==========================================
-- Tells what mpv is doing every 2 seconds, for Discord Rich Presence.
--
-- Played from Ghost Engine, the app shows the card itself (discordcard.cpp),
-- from user-data/ghost/card; nothing below runs then, and no Python is needed.
-- For an mpv on its own (GhostPlay, a .m3u opened with mpv) it is written to a
-- small bridge file, which ghost_rpc.py reads.
--
-- Bridge format, one value per line:
--   1  media-title
--   2  pause        yes / no
--   3  time-pos     seconds
--   4  vid          video track, or "no" for audio-only
--   5  core-idle    yes / no  -- yes while loading, buffering or paused
--   6  duration     seconds, or empty when unknown
--   7  path         source URL, so the reader can recover the video id
--   8  uploader     channel name, when the source carries one
--   9  hidden       yes when Ghost Engine's settings turn the presence off
--                  for this kind (songs or videos)
--  10  list         the playlist's name, when a .m3u is playing
--  11  speed        playback speed, 1 when normal
--  12  ended        yes once a video has stood at its end for a while
--
-- Lines 5-12 were added later; the reader treats a shorter file as "playing,
-- unknown duration, no id, no channel, no list, normal speed", so an old
-- bridge still works.
--
-- Speed matters because Discord counts in wall-clock time: at 2x a 10-minute
-- video ends in 5 minutes, and a reader that took time-pos as seconds of wall
-- clock saw the timer drift and re-anchored it every poll — the jumping timer
-- a friend of Batin's saw watching a sped-up video (2026-12-06).
--
-- `core-idle` is the important one. A YouTube track takes several seconds to
-- resolve through yt-dlp, and during that gap mpv already knows the title but
-- has not started playing. Reporting it lets the presence anchor its timer to
-- the moment audio actually starts instead of the moment the track was picked
-- — which is what made the Discord timer run a few seconds ahead.
--
-- The bridge path is resolved from the config folder rather than hardcoded, so
-- this works wherever the mpv folder lives.

local utils = require 'mp.utils'

local BRIDGE = mp.command_native({"expand-path", "~~/ghost_rpc.txt"})

-- The name the app gives a list lives inside the file (#PLAYLIST:), since its
-- library files have random names; the bot's exports are named after the list.
-- Read once per list, from its first lines.
local list_names = {}
local function list_name(path)
    if path == "" then return "" end
    if list_names[path] == nil then
        local name
        local file = io.open(path, "r")
        if file then
            for _ = 1, 10 do
                local line = file:read("*l")
                if not line then break end
                name = line:match("^#PLAYLIST:%s*(.-)%s*$")
                if name then break end
            end
            file:close()
        end
        list_names[path] = (name and name ~= "") and name
            or (path:match("([^/\\]+)%.[mM]3[uU]8?$") or "")
    end
    return list_names[path]
end

-- A video left at its end stays paused there (keep-open), and "Paused at
-- 01:16:41" is not what it is. Only after a while: the next one is often
-- picked within seconds, and Autoplay counts 8 of them before it goes on.
local ENDED_AFTER = 10
local ended_at = nil
mp.observe_property("eof-reached", "bool", function(_, ended)
    ended_at = ended and mp.get_time() or nil
end)

-- The app has the card: it says so once it is connected, and starts mpv with
-- the option; on its way out it gives the card back.
local function app_has_card()
    local said = mp.get_property_native("user-data/ghost/app-card")
    if said ~= nil then return said == true end
    return mp.get_opt("ghost-app-card") == "yes"
end

function export_advanced_presence()
    local title = mp.get_property("media-title", "Standing by...")
    local is_paused = mp.get_property("pause", "false")
    local time_pos = mp.get_property("time-pos", "0")
    local vid = mp.get_property("vid", "no")
    local core_idle = mp.get_property("core-idle", "no")
    local duration = mp.get_property("duration", "")
    -- songmatch.lua plays a search entry from the video it picked, while
    -- `path` keeps the search query; the picked video is the one with an id.
    local source = mp.get_property_native("user-data/ghost/source")
    local path = (type(source) == "string" and source ~= "") and source or mp.get_property("path", "")
    -- yt-dlp passes the channel through as an "uploader" tag.
    local uploader = mp.get_property("metadata/by-key/uploader", "")
    -- The app's "Show songs / videos on Discord": a song list is songs, even
    -- played as its videos; anything else is videos. Unset means shown.
    local song = mp.get_property_native("user-data/ghost/audio") == true
    local shown = mp.get_property_native(song and "user-data/ghost/rpc-songs" or "user-data/ghost/rpc-videos")

    local ended = not song and ended_at ~= nil and mp.get_time() - ended_at >= ENDED_AFTER

    if app_has_card() then
        local at = tonumber(time_pos)
        mp.set_property_native("user-data/ghost/card", {
            title = mp.get_property("media-title", ""), paused = is_paused == "yes", position = at or 0,
            picture = vid ~= "no", idle = core_idle == "yes", duration = tonumber(duration) or 0, path = path,
            channel = uploader, list = list_name(mp.get_property("playlist-path", "")),
            speed = mp.get_property_number("speed", 1), ended = ended, song = song,
            live = mp.get_property_native("user-data/ghost/live") == true,
            n = mp.get_time(),   -- never the same twice: the app hears that mpv is there
        })
        return   -- a bridge file that is not written ends a ghost_rpc.py that still runs
    end

    local file = io.open(BRIDGE, "w")
    if file then
        file:write(title .. "\n")
        file:write(is_paused .. "\n")
        file:write(time_pos .. "\n")
        file:write(vid .. "\n")
        file:write(core_idle .. "\n")
        file:write(duration .. "\n")
        file:write(path .. "\n")
        file:write(uploader .. "\n")
        file:write((shown == false and "yes" or "no") .. "\n")
        file:write(list_name(mp.get_property("playlist-path", "")) .. "\n")
        file:write(mp.get_property("speed", "1") .. "\n")
        file:write((ended and "yes" or "no") .. "\n")
        file:close()
    end
end

mp.add_periodic_timer(2, export_advanced_presence)
-- A speed change or a seek is written at once rather than at the next tick,
-- so the Discord timer follows within a moment instead of up to 2 s later.
mp.observe_property("speed", "number", function() export_advanced_presence() end)
mp.register_event("playback-restart", export_advanced_presence)

-- ==========================================
--  Starting the agent
-- ==========================================
-- mpv launches ghost_rpc.py itself, so Rich Presence needs no installation
-- step and leaves nothing behind in Windows' Startup folder. The agent's life
-- is tied to the player: it starts here and exits on its own once this bridge
-- file goes stale, which is what mpv closing looks like from its side.
--
-- And to Discord: it starts only while Discord is open, however late that is
-- opened, and leaves when Discord closes. It used to run without one, asking
-- every 30 seconds.
--
-- The previous design put a shortcut in the Startup folder instead. It worked,
-- but it ran the agent from sign-in to shut-down to serve a player that is
-- usually closed, and Task Manager's Startup tab listed it as `pythonw.exe` —
-- the tab names the program being launched, not the shortcut, and there is no
-- way to change that short of renaming the interpreter, which is a malware
-- technique antivirus software flags.
--
-- `detach` matters: without it mpv kills the agent on shutdown, and a killed
-- agent never clears the presence. Detached, it notices mpv is gone and tidies
-- up after itself. Two mpv windows are safe — the second agent finds the first
-- holding the lock file and exits immediately.

local AGENT = mp.command_native({"expand-path", "~~/ghost_rpc.py"})

local WINDOWS = package.config:sub(1, 1) == "\\"

-- Which Python to start it with. pythonw first: python.exe would flash a
-- console window on every launch.
--
-- The first pythonw.exe on PATH was the only guess, and it went wrong for a
-- friend of Batin's (2026-12-05): the presence came only after ghost_rpc.bat
-- had been run. PATH can lead to another Python than the one pypresence went
-- into, or to none at all in a program started before the installer put
-- Python on it. So, in order: the Python the installer gave pypresence to
-- (written next to the agent), PATH's, then where python.org's installer
-- puts Python for one user, newest first. An agent started with a Python
-- that lacks pypresence installs it itself (ghost_rpc.py).
local function interpreters()
    if not WINDOWS then
        return {"python3", "python"}
    end
    local list = {}
    local noted = io.open(mp.command_native({"expand-path", "~~/ghost_rpc_python.txt"}), "r")
    if noted then
        local path = (noted:read("*l") or ""):gsub("^\239\187\191", ""):gsub("%s+$", "")
        noted:close()
        if path ~= "" and utils.file_info(path) then
            list[#list + 1] = path
        end
    end
    list[#list + 1] = "pythonw.exe"
    list[#list + 1] = "pyw.exe"
    local base = (os.getenv("LOCALAPPDATA") or "") .. "\\Programs\\Python"
    list[#list + 1] = base .. "\\Launcher\\pyw.exe"
    local found = {}
    for _, name in ipairs(utils.readdir(base, "dirs") or {}) do
        local minor = name:match("^Python3(%d+)")
        if minor then
            found[#found + 1] = {tonumber(minor), base .. "\\" .. name .. "\\pythonw.exe"}
        end
    end
    table.sort(found, function(a, b) return a[1] > b[1] end)
    for _, f in ipairs(found) do
        if utils.file_info(f[2]) then
            list[#list + 1] = f[2]
        end
    end
    list[#list + 1] = "python.exe"
    return list
end
local INTERPRETERS = interpreters()

local function start_agent(index)
    if index > #INTERPRETERS then
        mp.msg.warn("Rich Presence off: no Python on PATH. Install it from "
                    .. "python.org with 'Add Python to PATH' ticked.")
        return
    end

    mp.command_native_async({
        name = "subprocess",
        -- The bridge path is handed over rather than worked out twice.
        -- `~~/` is mpv's *config* directory, which is %APPDATA%\mpv whenever
        -- that folder exists - not the folder mpv.exe sits in. The agent
        -- resolves paths relative to itself, so each side reached a different
        -- file and the presence silently never appeared. Measured, not
        -- guessed: expand-path returned %APPDATA%\mpv on two separate
        -- installs while the agent was reading its own folder.
        args = {INTERPRETERS[index], "-u", AGENT, BRIDGE},
        playback_only = false,
        detach = true,
    }, function(ok)
        if ok then
            mp.msg.info("Rich Presence agent started (" .. INTERPRETERS[index] .. ").")
        else
            start_agent(index + 1)
        end
    end)
end

-- GHOST_RPC_DISABLE is set by whoever launched mpv when they want playback
-- without a presence. The GhostPlay Vencord plugin sets it from its own
-- toggle; setting it by hand works just as well. The bridge file is still
-- written either way, so an agent already running keeps working.
if (os.getenv("GHOST_RPC_DISABLE") or "") ~= "" then
    mp.msg.info("Rich Presence off: GHOST_RPC_DISABLE is set.")
    return
end

-- Skip silently when the agent is not installed: the exporter is useful on its
-- own, and someone who only wants the bridge file should not be nagged.
local agent_file = io.open(AGENT, "r")
if not agent_file then return end
agent_file:close()

-- A Discord that is open holds a pipe named discord-ipc-0 to -9. Listing the
-- names takes half a millisecond and connects to nothing.
local function discord_open()
    if not WINDOWS then return true end
    local names = utils.readdir("\\\\.\\pipe\\", "all")
    if not names then return true end   -- cannot tell: as before, let the agent find out
    for _, name in ipairs(names) do
        if name:match("^discord%-ipc%-%d$") then return true end
    end
    return false
end

-- Started once for each time Discord is there; not while Settings keeps what
-- plays off the profile. A second agent finds the first one's lock and leaves,
-- so a Discord that was only restarted costs nothing.
local started = false
local function look_for_discord()
    if app_has_card() or not discord_open() then
        started = false
    elseif not started then
        local song = mp.get_property_native("user-data/ghost/audio") == true
        if mp.get_property_native(song and "user-data/ghost/rpc-songs" or "user-data/ghost/rpc-videos") ~= false then
            started = true
            start_agent(1)
        end
    end
end
mp.add_periodic_timer(2, look_for_discord)
