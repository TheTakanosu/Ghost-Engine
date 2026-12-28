-- ==========================================
-- GHOST ENGINE - STEP DOWN ON A SLOW CONNECTION
-- ==========================================
-- mpv.conf asks for up to 1080p. On a connection that cannot keep up, a video
-- stops every few seconds to refill its cache, and a bigger cache does not
-- help: there is no speed to fill it with. A lower resolution does, which is
-- what YouTube's own player does too.
--
-- So when a video stalls twice within a minute, the rest of this session asks
-- for 720p, and the video playing is reopened at the same moment. Two more
-- stalls go to 480p, the floor. A connection that was slow a minute ago is a
-- poor bet for 1080p, so it goes back up only after ten minutes without a
-- stall, one step at a time, and only as another video opens: what plays is
-- never reopened for it. Reopening mpv starts at 1080p again.
--
-- Only the "height<=N" in ytdl-format is changed, and only when it is there,
-- so someone who wrote their own format in mpv.conf keeps it. Audio lists
-- fetch audio only and are left alone.
--
-- Turn it off with GHOST_NO_AUTO_QUALITY=1, or by deleting this file.

if (os.getenv("GHOST_NO_AUTO_QUALITY") or "") ~= "" then return end

local STEPS = {720, 480}         -- heights to fall back to, in order
local STALLS = 2                 -- this many stalls ...
local WITHIN = 60                -- ... within this many seconds steps down
local CALM = tonumber(mp.get_opt("ghost-quality-calm") or "") or 600   -- seconds without a stall before a step back up
local SETTLE = 3                 -- seconds after a seek or start that do not count

local stalls = {}
local quiet_until = 0
local resume_at = nil
local above = {}                 -- the heights stepped down from, the last one on top
local ours = nil                 -- the height this script asked for last
local last_stall = 0             -- or the last step up

local function current_cap()
    return tonumber((mp.get_property("ytdl-format", "")):match("height<=(%d+)"))
end

local function next_step(cap)
    for _, height in ipairs(STEPS) do
        if height < cap then return height end
    end
end

-- What shows over the picture, in the app's language: it says which at the start.
local function say(english, turkish)
    return mp.get_opt("ghost-lang") == "tr" and turkish or english
end

local function step_down()
    -- Switched off on the app's settings page (script-opts-append=
    -- ghost-auto-quality=no in mpv.conf); read here, so it applies at once.
    if mp.get_opt("ghost-auto-quality") == "no" then return end
    local cap = current_cap()
    local lower = cap and next_step(cap)
    if not lower then return end

    local format = mp.get_property("ytdl-format"):gsub("height<=%d+", "height<=" .. lower)
    if cap ~= ours then above = {} end   -- picked by hand since
    above[#above + 1] = cap
    ours = lower
    mp.set_property("ytdl-format", format)
    stalls = {}
    mp.msg.warn("slow connection, asking for " .. lower .. "p from now on")
    mp.osd_message(say("Slow connection: switching to ", "Bağlantı yavaş, geçilen kalite: ") .. lower .. "p", 4)

    -- Reopen what is playing at the same moment, so the drop helps now and
    -- not only from the next video.
    local pos = mp.get_property_number("time-pos")
    local index = mp.get_property_number("playlist-pos", -1)
    if pos and index >= 0 then
        resume_at = pos
        mp.commandv("playlist-play-index", tostring(index))
    end
end

local function quiet_for(seconds)
    quiet_until = mp.get_time() + seconds
end

mp.observe_property("paused-for-cache", "bool", function(_, waiting)
    if not waiting or mp.get_time() < quiet_until then return end
    if mp.get_property_native("user-data/ghost/audio") == true then return end
    if mp.get_property("vid", "no") == "no" then return end

    local now = mp.get_time()
    local recent = {}
    for _, at in ipairs(stalls) do
        if now - at <= WITHIN then recent[#recent + 1] = at end
    end
    recent[#recent + 1] = now
    stalls = recent
    last_stall = now
    mp.msg.verbose("stalled for cache (" .. #stalls .. " in the last " .. WITHIN .. " s)")
    if #stalls >= STALLS then step_down() end
end)

-- A seek past the cache, or a new file, starts from an empty cache on purpose;
-- that wait is not the connection's fault, however long the server takes to
-- answer. So nothing counts from the seek until playback has resumed and run
-- for SETTLE seconds: the window opens at playback-restart, not at the seek.
mp.register_event("seek", function() quiet_for(math.huge) end)
mp.register_event("start-file", function() quiet_for(math.huge) end)
mp.register_event("playback-restart", function() quiet_for(SETTLE) end)
mp.register_event("file-loaded", function()
    if resume_at then
        mp.commandv("seek", tostring(resume_at), "absolute")
        resume_at = nil
    end
end)

-- Back up a step, before ytdl_hook (10) asks for the video. Only a height
-- this script chose: one picked in the app since then is the user's.
mp.add_hook("on_load", 6, function()
    if #above == 0 or resume_at or mp.get_property_native("user-data/ghost/audio") == true then return end
    local cap = current_cap()
    if not cap then return end   -- a song's format: no height in it
    if cap ~= ours then
        above, ours = {}, nil
        return
    end
    if mp.get_time() - last_stall < CALM then return end
    local height = table.remove(above)
    mp.set_property("ytdl-format", (mp.get_property("ytdl-format"):gsub("height<=%d+", "height<=" .. height)))
    ours = height
    last_stall = mp.get_time()   -- the next step waits as long again
    mp.msg.info("no stalls lately, asking for " .. height .. "p again")
end)

-- The app's quality menu: from here on the height is the user's, also when
-- it is the one this script had come down to.
mp.register_script_message("ghost-quality-picked", function() above, ours = {}, nil end)
