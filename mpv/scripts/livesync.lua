-- Live YouTube streams with the sound in step with the picture.
--
-- For a stream on air YouTube gives the picture and the sound as two HLS
-- playlists. ytdl_hook opens them as two streams side by side (edl://),
-- each from its own live edge read a moment apart: one could start a
-- segment (2-5 s) after the other and the sound stayed that far off, while
-- mpv, timing each stream on its own, saw nothing wrong (Batin, 2026-11-09,
-- Jynxzi's stream). The master playlist holds both, read by one demuxer
-- from the same segment numbers, so they start together. Videos that are
-- not live are left as they are.

local utils = require "mp.utils"

-- The highest picture under the quality cap ("height<=1080" in ytdl-format),
-- as a bit rate for mpv's hls-bitrate.
local function bitrate_for(formats)
    local cap = tonumber(string.match(mp.get_property("ytdl-format", ""), "height<=(%d+)")) or 100000
    local best = 0
    for _, f in ipairs(formats) do
        if f.vcodec and f.vcodec ~= "none" and (f.height or 0) <= cap and (f.tbr or 0) > best then
            best = f.tbr
        end
    end
    return best > 0 and math.floor(best * 1000) or nil
end

-- The master playlist with only the picture wanted and its sound. ffmpeg
-- reads two segments of every one of its eight before the first picture,
-- one after another, and YouTube holds the newest back until it is whole: a
-- stream opened in 8 to 18 s (measured, 2026-12-19). Returns a file, or nil
-- to open the whole master as before.
local list_file
-- How long the stream's segments are: 5 s as a rule, 1 s for a stream in low
-- latency. Its playlist's first lines say so; the rest (an hour of them, some
-- megabytes) is not fetched.
local function segment_length(url)
    local got = mp.command_native({
        name = "subprocess", playback_only = false, capture_stdout = true, capture_stderr = true,
        args = {"curl", "-s", "-L", "-m", "3", "-r", "0-1023", url}, capture_size = 4096,
    })
    return got and got.stdout and tonumber(got.stdout:match("#EXT%-X%-TARGETDURATION:(%d+)"))
end

-- ffmpeg reads the sound 32 KB at a time and stamps it with the newest time
-- it has seen. With 1 s segments that is two of them at once: the first sound
-- was stamped a second late, and for its first ten seconds the stream's
-- sound was up to a second off the picture (Batin, 2026-12-24; measured:
-- stamped right from the third segment on). Such a stream is opened a few
-- segments earlier and goes past that part at once, before it is heard.
local short_segments = false
local skip_from = nil
mp.register_event("shutdown", function() if list_file then os.remove(list_file) end end)
local function only_wanted(manifest, rate)
    local got = mp.command_native({
        name = "subprocess", playback_only = false, capture_stdout = true, capture_stderr = true,
        args = {"curl", "-s", "-f", "-L", "-m", "4", manifest},
    })
    if not got or got.status ~= 0 or not got.stdout or not got.stdout:find("^#EXTM3U") then return nil end
    local lines, best = {}, nil
    for line in got.stdout:gmatch("[^\r\n]+") do lines[#lines + 1] = line end
    for i, line in ipairs(lines) do
        local bits = tonumber(line:match("^#EXT%-X%-STREAM%-INF:.-BANDWIDTH=(%d+)"))
        local url = lines[i + 1]
        if bits and url and url:find("^https://") then
            local pick = {bits = bits, info = line, url = url, sound = line:match('AUDIO="([^"]+)"')}
            -- As mpv picks: the highest within the rate, else the lowest.
            if not best or (bits <= rate and (bits > best.bits or best.bits > rate))
                    or (bits > rate and best.bits > rate and bits < best.bits) then
                best = pick
            end
        end
    end
    if not best then return nil end
    short_segments = (segment_length(best.url) or 5) <= 2
    local out, sounds = {"#EXTM3U", "#EXT-X-INDEPENDENT-SEGMENTS"}, 0
    for _, line in ipairs(lines) do
        if best.sound and line:find("^#EXT%-X%-MEDIA:") and line:find('TYPE=AUDIO', 1, true)
                and line:find('GROUP-ID="' .. best.sound .. '"', 1, true) then
            out[#out + 1] = line
            sounds = sounds + 1
        end
    end
    if best.sound and sounds == 0 then return nil end
    out[#out + 1] = best.info
    out[#out + 1] = best.url
    local path = utils.join_path(os.getenv("TEMP") or ".", "ghost-live-" .. utils.getpid() .. ".m3u8")
    list_file = path
    local file = io.open(path, "wb")
    if not file then return nil end
    file:write(table.concat(out, "\n"), "\n")
    file:close()
    return path
end

-- A stream played as sound, opened with its picture (see below) until it
-- plays.
local sound_only = false

-- The app's Normalize volume (@ghostnorm, ffmpeg's dynaudnorm with 500 ms
-- frames over a 31-frame window) looks some 7.5 s of sound ahead. A video
-- has that at once; a stream opened at its newest segment does not, so it
-- sat on its first picture until three more 5 s segments had come: 14 s in
-- the app against 4 s without the filter (measured, Batin, 2026-12-05: live
-- streams opened very late). For a stream it is swapped for a short look
-- ahead (200 ms frames, 5 of them), and the app's own is put back for the
-- next file.
--
-- A video is the same on a slow line, or when YouTube hands it out slowly:
-- the sound comes in step with the picture, at 1.3 times the speed it plays,
-- and the first picture stood still for 5 to 11 s until those 7.5 s were in
-- (Batin, 2026-12-19: "videos open slowly on the music side"; measured on
-- six songs as videos: 0.2-0.6 s without the filter, up to 11 s with it). So
-- with a picture it looks 1 s ahead (250 ms frames, 9 of them: the gain is
-- within 1 dB of the app's own on average). Songs as sound come much faster
-- than they play, and keep the app's.
local VIDEO = "dynaudnorm=f=250:g=9:p=0.9:m=4"
local LIVE = "dynaudnorm=f=200:g=5:p=0.9:m=4"
local kept_norm = nil     -- the app's own graph, while one of these stands in
local put_norm = nil      -- the one standing in

local function norm_graph()
    for _, f in ipairs(mp.get_property_native("af", {}) or {}) do
        if f.label == "ghostnorm" and f.name == "lavfi" and f.params then return f.params.graph end
    end
end

-- First in the chain: the app keeps its equalizer after it.
local function set_norm(graph)
    mp.commandv("af", "remove", "@ghostnorm")
    mp.commandv("af", "pre", "@ghostnorm:lavfi=[" .. graph .. "]")
end

local function restore_norm()
    if not kept_norm then return end
    -- Only over the short one this put there: turned off (or set again) in
    -- the app meanwhile, the app's choice stands.
    if norm_graph() == put_norm then set_norm(kept_norm) end
    kept_norm, put_norm = nil, nil
end

local function short_norm(graph)
    local now = norm_graph()
    if not now or now == graph then return end
    if now ~= put_norm then kept_norm = now end
    put_norm = graph
    set_norm(graph)
end
local function quick_norm() short_norm(LIVE) end

-- Before the sound is set up, so nothing already heard is cut.
mp.add_hook("on_preloaded", 50, function()
    if mp.get_property("vid") ~= "no" and not mp.get_property_native("user-data/ghost/live")
            and mp.get_property("path", ""):find("^%a+://") then
        short_norm(VIDEO)
    end
end)

-- The app shows "LIVE" and "Go live" by this.
mp.register_event("start-file", function()
    mp.set_property_native("user-data/ghost/live", false)
    mp.set_property_native("user-data/ghost/live-near", false)
    sound_only = false
    short_segments = false
    skip_from = nil
    restore_norm()
end)

mp.register_event("playback-restart", function()
    if short_segments and not skip_from then
        skip_from = mp.get_property_number("time-pos")
        if skip_from then mp.commandv("seek", tostring(skip_from + 3.2), "absolute", "exact") end
    end
    if sound_only then
        sound_only = false
        mp.set_property("vid", "no")
    end
end)

-- After ytdl_hook (on_load, 10): it has asked yt-dlp and left the answer.
mp.add_hook("on_load", 11, function()
    local raw = mp.get_property("user-data/mpv/ytdl/json-subprocess-result", "")
    if raw == "" then
        return
    end
    local result = utils.parse_json(raw)
    if not result or result.status ~= 0 or not result.stdout then
        return
    end
    local info = utils.parse_json(result.stdout)
    if not info or not info.is_live or not info.id then
        return
    end
    -- The answer is kept from file to file: only this file's own.
    local path = mp.get_property("path", "")
    if not string.find(path, info.id, 1, true) then
        return
    end
    mp.set_property_native("user-data/ghost/live", true)
    quick_norm()
    -- A stream on air opens at what is on air now, never at a second kept
    -- from before ("pick up where you left off" asked for 1:00:59 of an
    -- hour long window and the picture stayed black).
    mp.set_property("file-local-options/start", "none")
    -- Played as sound (a song list, a radio found in search; the option,
    -- as no track is chosen yet while loading). With the picture off from
    -- the start, mpv took the sound's track only after lavf had read some of
    -- it, and its refresh seek went to the first segment of the hour YouTube
    -- keeps: a radio played from an hour ago. The sound's own playlist did
    -- the same. Opened with the picture, both tracks are taken at once and
    -- it starts at the live edge; the picture goes off once it plays.
    local vid = mp.get_property("file-local-options/vid", "")
    if vid == "" then vid = mp.get_property("options/vid", "auto") end
    local as_sound = vid == "no"
    if as_sound then
        mp.set_property("file-local-options/vid", "auto")
        sound_only = true
    end
    local manifest
    for _, f in ipairs(info.formats or {}) do
        if f.manifest_url and string.find(f.protocol or "", "m3u8", 1, true) then
            manifest = f.manifest_url
            break
        end
    end
    if not manifest then
        return
    end
    -- As sound, a small picture (about 360p, whose sound is the full one;
    -- the smallest carry a thinner sound): it is read but never shown.
    local rate = as_sound and 1000000 or bitrate_for(info.formats or {})
    if rate then
        mp.set_property("file-local-options/hls-bitrate", tostring(rate))
    end
    -- From the newest segment, not ffmpeg's third from the end: YouTube's
    -- are 5 s, so that started 12-16 s behind what is on air, and "Go live"
    -- showed at once (Batin, 2026-11-12). Measured on a stream: the third
    -- from the end played 12-16 s from the end of the timeline, the newest
    -- 1-5 s, without stalling. Other demuxer options are kept.
    -- The newest but one since 2026-12-19: four streams watched for 75 s
    -- each, the newest stopped 0 to 10 times for a moment (each new segment
    -- came just as the last ran out), the one before it never; it plays
    -- 6-10 s from the end, still "LIVE" (within 25 s).
    local lavf = mp.get_property_native("options/demuxer-lavf-o", {}) or {}
    mp.msg.info("live stream: the HLS master playlist, sound and picture together" ..
                (rate and (" (up to " .. rate .. " b/s)") or ""))
    local small = only_wanted(manifest, rate or 100000000)
    -- Six of them: 3 s from the end after what is gone past, never waiting in
    -- 40 s of a stream at 1080p; eight played 6 s from it (2026-12-24).
    mp.set_property_native("user-data/ghost/live-near", short_segments)
    lavf["live_start_index"] = short_segments and "-6" or "-2"
    mp.set_property_native("file-local-options/demuxer-lavf-o", lavf)
    -- A file here, so mpv takes the stream for one on this disk and reads
    -- nothing ahead unless told.
    if small then mp.set_property("file-local-options/cache", "yes") end
    mp.set_property("stream-open-filename", small or manifest)
end)
