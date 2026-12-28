-- What the Ghost Engine app's settings page chose, read on every list so a
-- change applies from the next one. mpv.conf (script-opts-append=...) or the
-- app, for the window, sets them; unset means the old behaviour.
--   ghost-audio=standard|saver   a smaller audio stream for song lists
--   ghost-window=no              song lists play with no mpv window: the app
--                                is the player (only the app passes this, so
--                                a list double-clicked in Explorer still
--                                gets a window to stop it from)
local AUDIO_FORMATS = {
    standard = "bestaudio[abr<=130]/bestaudio",
    saver = "bestaudio[abr<=70]/worstaudio/bestaudio",
}

-- A song list switches mpv to sound only: no video track, an audio-only
-- format, a window forced open (or not). Those settings outlive the list,
-- so a video list opened after it in the same mpv played as sound only, with
-- no picture and no window. The video settings in force before are kept
-- here and put back when a list without #GHOST_AUDIO opens. The app, when
-- its video quality changes while a song list plays, passes the new format
-- as ghost-video-format so it is the one put back.
local video_format = mp.get_property("ytdl-format")
local in_audio_mode = false

mp.add_hook("on_load", 50, function()
    local path = mp.get_property("path", "")
    
    if string.match(path, "%.m3u$") then
        local file = io.open(path, "r")
        if file then
            local content = file:read(256)
            file:close()

            local audio = content and string.match(content, "#GHOST_AUDIO") ~= nil
            -- songmatch.lua asks YouTube Music for songs in audio lists.
            mp.set_property_native("user-data/ghost/audio", audio or false)
            mp.set_property_native("user-data/ghost/video-mode", false)
            mp.set_property_native("user-data/ghost/video-once", "")

            if audio then
                if not in_audio_mode then
                    video_format = mp.get_property("ytdl-format")
                    in_audio_mode = true
                end
                mp.set_property("vid", "no")
                mp.set_property("ytdl-format", AUDIO_FORMATS[mp.get_opt("ghost-audio") or ""] or "bestaudio")
                -- Without a video track mpv opens no window at all, which
                -- leaves an audio list playing with no way to seek, pause or
                -- change the volume except from a terminal nobody has open.
                -- force-window gives it the usual window and on-screen
                -- controls with the cover art in place of the video.
                mp.set_property("force-window", mp.get_opt("ghost-window") == "no" and "no" or "yes")
                mp.msg.info("Ghost-Audio is online! Thanks for using our system.")
            elseif in_audio_mode then
                mp.set_property("vid", "auto")
                mp.set_property("ytdl-format", mp.get_opt("ghost-video-format") or video_format)
                mp.set_property("force-window", "no")
                in_audio_mode = false
                mp.msg.info("video list: picture and window are back")
            end
        end
    end
end)

-- The app's now playing view can switch a song list to videos ("Switch to
-- video"): from then on each song plays as its video, picture included,
-- until "Switch to audio" or another list. songmatch.lua looks the songs up
-- on YouTube instead of YouTube Music meanwhile. 9: after songmatch.lua (8)
-- has picked the video, before ytdl_hook (10) opens it.
--
-- "Mini video" is the same for one song only: the entry is named in
-- user-data/ghost/video-once, and the next one plays as sound again.
-- Named here, from mpv's own `path`, at the app's word: the app's copy of
-- `path` could still be the .m3u's just after a list began, and a name
-- that matched no entry was forgotten at once, the song staying sound.
mp.register_script_message("ghost-video-once", function(on)
    local pos = mp.get_property_number("playlist-pos", -1)
    if pos < 0 then return end
    mp.set_property_native("user-data/ghost/video-once", on == "yes" and mp.get_property("path", "") or "")
    local at = mp.get_property_number("time-pos")
    if at then mp.set_property("start", string.format("%.1f", at)) end
    mp.commandv("playlist-play-index", tostring(pos))
end)

mp.add_hook("on_load", 9, function()
    -- Never the list itself. A list opened while songs were playing as
    -- videos still found video-mode on here (the hook at 50 resets it after
    -- this one), and the options set file-local on the .m3u were put back to
    -- the song list's once the .m3u had been read: vid=no and an audio
    -- format, over the video list's own. Its videos then played as sound
    -- only, and so did every list after it until mpv was closed.
    local path = mp.get_property("path", "")
    if string.match(path:lower(), "%.m3u8?$") then return end
    local once = mp.get_property_native("user-data/ghost/video-once")
    local single = type(once) == "string" and once ~= "" and once == mp.get_property("path", "")
    if not single and type(once) == "string" and once ~= "" then
        mp.set_property_native("user-data/ghost/video-once", "")
    end
    local mode = mp.get_property_native("user-data/ghost/video-mode") == true
    local on = mp.get_property_native("user-data/ghost/audio") == true and (mode or single)
    if on then
        mp.set_property("file-local-options/vid", "auto")
        local format = mp.get_property_native("user-data/ghost/video-format") or ""
        if format ~= "" then
            mp.set_property("file-local-options/ytdl-format", format)
        end
    end
    -- The app's "Listen only audio" on a video (not a song list's, which
    -- is sound already): no picture track and a sound-only format, for this
    -- and the next videos until it is switched off. File-local, so nothing
    -- outlives the entry it was set for.
    -- An mpv the app started for listening (to free the picture's memory)
    -- has it as an option until the app says otherwise.
    local listen = mp.get_property_native("user-data/ghost/listen-only")
    if listen == nil then listen = mp.get_opt("ghost-listen") == "yes" end
    if not on and listen == true
            and mp.get_property_native("user-data/ghost/audio") ~= true then
        mp.set_property("file-local-options/vid", "no")
        mp.set_property("file-local-options/ytdl-format", "bestaudio/best")
    end
    -- Before video-on: the app reads both when video-on changes.
    mp.set_property_native("user-data/ghost/video-panel", on and single and not mode)
    mp.set_property_native("user-data/ghost/video-on", on)
end)

-- Opening a song means a YouTube search and an extraction, 3-4 s on a good
-- connection and over 20 s on a slow laptop, and mpv shows nothing meanwhile.
-- An unchanged window reads as a frozen player, so say what is happening.
-- Only once it has taken over a second: a song already resolved opens
-- without a flash of text. It is an overlay of its own rather than an OSD
-- message, so it never covers the cookie or "skipped" notices the other
-- scripts put up meanwhile.
local loading_timer
local loading = mp.create_osd_overlay("ass-events")

local function stop_loading()
    if loading_timer then loading_timer:kill() loading_timer = nil end
    loading:remove()
end

local function ass_escape(text)
    return (text:gsub("\\", "\\\226\129\160"):gsub("{", "\\{"):gsub("\n", " "))
end

mp.register_event("start-file", function()
    stop_loading()
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    local title = pos >= 0 and mp.get_property("playlist/" .. pos .. "/title") or nil
    loading_timer = mp.add_timeout(1, function()
        loading_timer = nil
        -- Inside the Ghost Engine app (mpv drawing into its window, --wid)
        -- the app shows the loading itself; the line over the picture was
        -- in the way (Batin, 2026-11-09).
        if mp.get_property_number("wid", -1) ~= -1 then return end
        -- Top left: the bottom belongs to the on-screen controls.
        loading.data = "{\\an7\\fs28\\bord2}Loading" ..
            (title and (": " .. ass_escape(title:match("^%s*(.-)%s*$"))) or "") .. " ..."
        loading:update()
    end)
end)
mp.register_event("file-loaded", stop_loading)
mp.register_event("end-file", stop_loading)

-- YouTube now and then answers a freshly signed stream URL with 403 even
-- though the next extraction of the same song plays fine. mpv treats that as
-- a broken file and jumps to the next entry, so songs seemed to skip at
-- random. Give each entry a couple of fresh extractions before moving on.
-- More of them when yt-dlp did answer and only the addresses were refused:
-- that is the luck of the draw (up to one answer in three, 2026-12-19) and
-- each try takes 2 s; a video that is gone gets no answer at all.
local MAX_RETRIES = 2
local MAX_REFUSALS = 4
local retries = {}
local answered = {}
mp.add_hook("on_load", 90, function()
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    local id = pos >= 0 and mp.get_property_number("playlist/" .. pos .. "/id")
    if not id then return end
    local open = mp.get_property("stream-open-filename", "")
    answered[id] = open:find("^edl://") ~= nil or open:find("googlevideo.com", 1, true) ~= nil
end)

-- A song whose own video is gone from YouTube ("Video unavailable") failed
-- every try, and mpv went on to the next song as if it were this one (Batin,
-- 2026-12-18: "a song that no longer exists opens another song"). Once the
-- tries are used up, a song of a song list is looked for once more by its
-- name, as an imported song is: songmatch.lua plays the same song from
-- another upload if one is by the same artist, and skips it, saying so,
-- if none is.
local healed = {}

-- Tried again right here, while mpv still holds the entry. Left to fail, mpv
-- began the next song before the end-file handler below could bring this one
-- back: its name, its cover and now and then its first second came in between
-- (2026-12-23). cookies.lua is told, as no failure of the file is seen then.
local function again_in_place()
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    local id = pos >= 0 and mp.get_property_number("playlist/" .. pos .. "/id")
    if not id then return end
    -- Private or taken down (cookies.lua): the answer stays the same.
    local why = mp.get_property("user-data/ghost/wants-login", "")
    if why == "private" or why == "removed" or why == "country" or why == "unavailable" then return end
    local most = answered[id] and MAX_REFUSALS or MAX_RETRIES
    local tried = retries[id] or 0
    if tried >= most then return end
    retries[id] = tried + 1
    mp.msg.warn(string.format("Could not open this song, trying again in place (%d/%d)", tried + 1, most))
    mp.commandv("script-message-to", "cookies", "ghost-refused", tostring(id))
    mp.commandv("playlist-play-index", tostring(pos))
end

-- An address that was handed over as it is (prefetch.lua) fails here, and so
-- does a song yt-dlp had no answer for: one that only opens signed in, which
-- the next try is (cookies.lua).
-- 5: before ytdl_hook's own (10), which would ask yt-dlp about the refused
-- address itself and wait for its answer.
mp.add_hook("on_load_fail", 5, again_in_place)

-- One from ytdl_hook is opened late: mpv calls the song loaded, asks for the
-- address only then and ends it on the refusal. on_unload is the last moment
-- before the next song is chosen. It also runs when the listener skips or
-- quits: mpv must have said that the stream would not open, the entry must
-- still be the chosen one, and it must not have played for a second yet
-- (playback-restart alone comes for a refused song too). mpv's log lines
-- arrive after the hook: hence the wait.
local refused, played = false, false
local playing_timer
mp.enable_messages("error")
mp.register_event("log-message", function(line)
    if line.prefix == "timeline" and line.text:find("failed to load segment", 1, true) then refused = true end
end)
mp.register_event("start-file", function()
    if playing_timer then playing_timer:kill() playing_timer = nil end
    refused, played = false, false
end)
mp.register_event("playback-restart", function()
    if played or playing_timer then return end
    playing_timer = mp.add_timeout(1, function() playing_timer, played = nil, true end)
end)
mp.add_hook("on_unload", 50, function(hook)
    if played or mp.get_property_number("playlist-current-pos", -1)
            ~= mp.get_property_number("playlist-playing-pos", -2) then return end
    hook:defer()
    mp.add_timeout(0.05, function()
        if refused and mp.get_property_number("playlist-current-pos", -1)
                == mp.get_property_number("playlist-playing-pos", -2) then again_in_place() end
        hook:cont()
    end)
end)

mp.register_event("end-file", function(event)
    if event.reason ~= "error" or not event.playlist_entry_id then return end
    local why = mp.get_property("user-data/ghost/wants-login", "")
    if why == "private" or why == "removed" or why == "country" or why == "unavailable" then return end
    local id = event.playlist_entry_id
    local tried = retries[id] or 0

    for index, entry in ipairs(mp.get_property_native("playlist", {})) do
        if entry.id == id then
            local most = answered[id] and MAX_REFUSALS or MAX_RETRIES
            if tried < most then
                retries[id] = tried + 1
                mp.msg.warn(string.format("Could not open this song, trying again (%d/%d)", tried + 1, most))
                mp.commandv("playlist-play-index", tostring(index - 1))
                return
            end
            local file = entry.filename or ""
            local title = entry.title or ""
            if not healed[id] and mp.get_property_native("user-data/ghost/audio") == true
                    and file:find("youtu", 1, true) and not file:find("ytsearch", 1, true)
                    and title:find(" - ", 1, true) then
                healed[id] = true
                mp.msg.warn("this song's video is gone, looking for it by its name: " .. title)
                mp.set_property_native("user-data/ghost/heal-path", file)
                mp.commandv("playlist-play-index", tostring(index - 1))
            end
            return
        end
    end
end)