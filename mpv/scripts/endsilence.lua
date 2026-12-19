-- The silence some songs end with, skipped (Settings > Playback, off unless
-- turned on; the app says so in user-data/ghost/skip-silence).
--
-- ffmpeg's silencedetect passes the sound through untouched and notes where
-- a silence began and ended. Only one that goes on to the end counts: in the
-- song's last 20 seconds, and with no sound after it so far. A longer one is
-- left alone, a hidden track may follow it. First in the filter chain, so
-- Normalize volume cannot lift the quiet part above the mark; it also reads
-- several seconds ahead then, and a pause followed by sound is known in time.
-- Without Normalize nothing is known ahead: the silence must have lasted
-- longer, or a pause of 3 seconds near the end lost the song's last notes.
local LABEL = "ghostsil"
local LAST = 20      -- seconds before the end a silence may begin
local BREATH = 1     -- seconds of it still heard, when known ahead
local PATIENCE = 4   -- and when not

local timer
local done = false   -- this song was skipped already
local seen, ahead    -- the silence looked at, and whether it was known before it was heard

local function off(value)
    return value == nil or value == false or value == "no"
end

local function look()
    if done or mp.get_property_native("pause") or mp.get_property_native("seeking") then return end
    if mp.get_property_native("user-data/ghost/audio") ~= true
            or mp.get_property_native("user-data/ghost/live") == true
            or mp.get_property_native("user-data/ghost/video-on") == true
            or not off(mp.get_property_native("loop-file")) then
        return
    end
    local found = mp.get_property_native("af-metadata/" .. LABEL)
    if type(found) ~= "table" then return end
    local start = tonumber(found["lavfi.silence_start"])
    local over = tonumber(found["lavfi.silence_end"])
    local pos = mp.get_property_number("time-pos")
    local duration = mp.get_property_number("duration")
    if not start or not pos or not duration then return end
    if over and over > start then return end          -- sound came back
    if start < 1 or duration - start > LAST then return end
    if seen ~= start then seen, ahead = start, pos < start + BREATH end
    if pos < start + (ahead and BREATH or PATIENCE) or duration - pos < 1 then return end
    local last = mp.get_property_number("playlist-pos", 0) >= mp.get_property_number("playlist-count", 0) - 1
    if last and off(mp.get_property_native("loop-playlist")) then return end   -- it ends by itself
    done = true
    mp.msg.info(string.format("silence from %.1f of %.1f s, on to the next", start, duration))
    mp.commandv("playlist-next")
end

mp.register_event("start-file", function() done, seen, ahead = false, nil, nil end)

mp.observe_property("user-data/ghost/skip-silence", "native", function(_, on)
    if on == true and not timer then
        mp.commandv("af", "pre", "@" .. LABEL .. ":lavfi=[silencedetect=n=-50dB:d=2]")
        timer = mp.add_periodic_timer(0.25, look)
    elseif on ~= true and timer then
        timer:kill()
        timer = nil
        mp.commandv("af", "remove", "@" .. LABEL)
    end
end)
