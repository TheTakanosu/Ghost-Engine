-- The gap between two songs. Opening a YouTube song means ytdl_hook asking
-- yt-dlp for its stream, ~2.5 s every time, and the song after this one
-- waited for it after this one ended (measured 2.6-2.7 s, Batin 2026-12-05;
-- mpv's prefetch-playlist made no difference: it does not run the hooks).
-- Here yt-dlp is asked while this song still plays, and when the next one
-- opens its stream is handed to mpv directly: ytdl_hook leaves a googlevideo
-- address alone (it is not on its include list), so nothing waits.
--
-- For a song list played as sound (a single stream, the format ghost.lua set
-- for the list) and, since 2026-12-19, for one switched to videos: picture and
-- sound, put together as ytdl_hook does, in the format the app named for them
-- (Batin: "videos open slowly on the music side"; each waited for yt-dlp).
-- Anything else, an answer that no longer fits (another format,
-- other yt-dlp options, an address about to expire) or none at all, and the
-- song opens as it always did. If the address fails, ytdl_hook's on_load_fail
-- and ghost.lua's retry take it from there, and the retry asks yt-dlp again.
local utils = require 'mp.utils'

local YTDLP = mp.find_config_file("../tools/yt-dlp/yt-dlp.exe") or mp.find_config_file("yt-dlp.exe") or "yt-dlp"
local AFTER = 4          -- seconds into a song before the next one is asked for
local KEEP = 6           -- answers kept at most
local SAFE = 120         -- seconds an address must still be good for

local ready = {}         -- video id -> answer
local order = {}         -- ids in the order they were answered
local asking = {}        -- video id -> true while yt-dlp runs
local waiting = {}       -- video id -> what to do when its answer comes (a song opened meanwhile)
local timer = nil
local watched = nil      -- the next entry as last seen, to notice the queue changing it

local ID = string.rep("[%w_-]", 11)

local function video_id(url)
    url = url or ""
    return url:match("^ytdl://(" .. ID .. ")$")
        or url:match("^https?://[%w%.]*youtube%.com/watch%?.-v=(" .. ID .. ")")
        or url:match("^https?://youtu%.be/(" .. ID .. ")")
end

local function raw_options()
    return utils.format_json(mp.get_property_native("options/ytdl-raw-options") or {})
end

-- A song list, played as sound: not switched to videos, not this one song's
-- "Mini video". ghost.lua sets no file-local format for these.
local function songs_as_sound(path)
    if mp.get_property_native("user-data/ghost/audio") ~= true then return false end
    if mp.get_property_native("user-data/ghost/video-mode") == true then return false end
    local once = mp.get_property_native("user-data/ghost/video-once")
    if type(once) == "string" and once ~= "" and once == path then return false end
    return true
end

-- A song list switched to videos ("Switch to video"), or this one song of it.
local function songs_as_video(path)
    if mp.get_property_native("user-data/ghost/audio") ~= true then return false end
    if mp.get_property_native("user-data/ghost/video-mode") == true then return true end
    local once = mp.get_property_native("user-data/ghost/video-once")
    return type(once) == "string" and once ~= "" and once == path
end

-- The format an entry opens with; nil: left to ytdl_hook. The next entry
-- plays as sound after a "Mini video" of this one song.
local function format_for(path)
    local format
    if songs_as_video(path) then
        format = mp.get_property_native("user-data/ghost/video-format")
    elseif songs_as_sound(path) then
        format = mp.get_property("options/ytdl-format", "")
    end
    if type(format) ~= "string" or format == "" or format == "ytdl" then return nil end
    return format
end

-- The picture's and the sound's address as one file, ytdl_hook's way.
local function both_streams(formats)
    if type(formats) ~= "table" or #formats ~= 2 then return nil end
    local edl = "edl://"
    for i, f in ipairs(formats) do
        local url = f.url
        if type(url) ~= "string" or not url:find("^https://") or f.fragments
                or (f.protocol and f.protocol ~= "https" and f.protocol ~= "m3u8_native") then
            return nil
        end
        edl = edl .. (i > 1 and ";" or "") .. "!new_stream;!no_clip;!no_chapters;%" .. #url .. "%" .. url
    end
    return edl, formats[1].url, formats[2].url
end

-- Is the address any good? Some answers (3 of 24 to 18 of 60, measured
-- 2026-12-19) come with every address refused (HTTP 403) from the start, and
-- a song opened from one had to be asked for again with the listener
-- waiting. Tried here while the song before still plays, by an mpv of its
-- own that plays a tenth of a second into nothing (0.2 s; Windows' curl is
-- refused where mpv is not, so it cannot tell).
local MPV = mp.find_config_file("mpv.com") or "mpv"

local function try_address(url, agent, done)
    local args = {MPV, "--no-config", "--load-scripts=no", "--ytdl=no", "--vid=no", "--ao=null",
                  "--untimed", "--length=0.1", "--really-quiet"}
    if agent then table.insert(args, "--user-agent=" .. agent) end
    table.insert(args, "--")
    table.insert(args, url)
    local over = false
    local function finish(good)
        if over then return end
        over = true
        done(good)
    end
    mp.command_native_async({
        name = "subprocess", args = args, capture_stdout = true, capture_stderr = true, playback_only = false,
    }, function(ok, result)
        -- 2: the file could not be played. Anything else says nothing about
        -- the address, and it is kept as it always was.
        finish(not (ok and result and result.status == 2))
    end)
    mp.add_timeout(5, function() finish(true) end)
end

local function keep(id, answer)
    if not ready[id] then table.insert(order, id) end
    ready[id] = answer
    while #order > KEEP do
        ready[table.remove(order, 1)] = nil
    end
end

local ask
local next_entry
function ask(id, format, again)
    if not format or asking[id] then return end
    if ready[id] and ready[id].format == format then return end
    local raw = mp.get_property_native("options/ytdl-raw-options") or {}
    local command = {YTDLP, "--no-warnings", "-J", "--flat-playlist", "--no-playlist", "--format", format}
    for param, arg in pairs(raw) do
        table.insert(command, "--" .. param)
        if arg ~= "" or param == "proxy" then table.insert(command, arg) end
    end
    table.insert(command, "--")
    table.insert(command, "https://www.youtube.com/watch?v=" .. id)
    asking[id] = true
    local options = raw_options()
    mp.command_native_async({
        name = "subprocess",
        args = command,
        capture_stdout = true,
        capture_stderr = true,
        playback_only = false,
    }, function(ok, result)
        asking[id] = nil
        local after = waiting[id]
        waiting[id] = nil
        local json = ok and result and result.status == 0 and utils.parse_json(result.stdout or "")
        if type(json) ~= "table" then
            mp.msg.verbose("prefetch: no answer for " .. id)
            -- Gone from YouTube? songmatch.lua reads the answer, looks for the
            -- song by its name and says so with ghost-upcoming.
            local next_pos, filename = next_entry()
            -- A search entry has no id of its own: songmatch.lua knows if this
            -- is the one it named.
            local its = next_pos and (video_id(filename) == id or filename:find("^ytdl://ytsearch"))
            if not after and its and result and (result.stderr or "") ~= "" then
                mp.commandv("script-message", "ghost-next-gone", tostring(next_pos), id, result.stderr)
            end
            if after then after() end
            return
        end
        -- One stream over https, or a picture and a sound: a live stream or
        -- a fragmented one is ytdl_hook's to put together.
        local url, first = json.url, json.url
        local sound = url
        local headers = json.http_headers
        if json.requested_formats then
            url, first, sound = both_streams(json.requested_formats)
            headers = url and json.requested_formats[1].http_headers
        elseif type(url) ~= "string" or not url:find("^https://") or json.fragments then
            url = nil
        end
        if not url or json.is_live then
            mp.msg.verbose("prefetch: " .. id .. " is not plain https streams, left to ytdl_hook")
            if after then after() end
            return
        end
        asking[id] = true
        waiting[id] = after
        try_address(sound, headers and headers["User-Agent"], function(good)
            asking[id] = nil
            local late = waiting[id]
            waiting[id] = nil
            if not good and (again or 0) < 3 then
                mp.msg.info("prefetch: " .. id .. "'s addresses are refused, asking for new ones")
                waiting[id] = late
                ask(id, format, (again or 0) + 1)
                return
            end
            if good then
                keep(id, {
                    url = url,
                    expire = tonumber(first:match("expire[=/](%d+)")),
                    format = format,
                    options = options,
                    headers = headers,
                    json = json,
                })
                mp.msg.verbose("prefetch: " .. id .. " ready")
            end
            if late then late() end
        end)
    end)
end

-- The entry after the playing one; after the last, the first when the list
-- loops (Ghost's lists do, loop-playlist=inf).
function next_entry()
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    local count = mp.get_property_number("playlist-count", 0)
    if pos < 0 or count < 2 then return nil end
    local next_pos = pos + 1
    if next_pos >= count then
        if mp.get_property("loop-playlist", "no") == "no" then return nil end
        next_pos = 0
    end
    return next_pos, mp.get_property("playlist/" .. next_pos .. "/filename")
end

-- Asks for the next entry: a YouTube address at once, a search through
-- songmatch.lua, which answers with ghost-upcoming once it has the video.
local function ask_next()
    local next_pos, filename = next_entry()
    local format = filename and format_for(filename)
    watched = (filename or "") .. "|" .. (format or "")
    if not next_pos or not format then return end
    local id = video_id(filename)
    if id then
        -- A video known to be gone: the upload played for it instead.
        local instead = mp.get_property_native("user-data/ghost/stand-ins")
        instead = type(instead) == "table" and instead[(songs_as_video(filename) and "video:" or "") .. id]
        ask(instead or id, format)
    elseif (filename or ""):find("^ytdl://ytsearch") then
        mp.commandv("script-message", "ghost-resolve-next", tostring(next_pos))
    end
end

-- A plain YouTube entry is asked for a few seconds into the song, after its
-- own opening has settled; a search is asked for once songmatch.lua has
-- found its video (ghost-upcoming).
mp.register_event("file-loaded", function()
    if timer then timer:kill() end
    watched = nil
    timer = mp.add_timeout(AFTER, function()
        timer = nil
        ask_next()
    end)
end)

-- The queue (Play next, Add to queue), a shuffle or a reorder can put
-- another song next after it was asked for: looked at every few seconds
-- (one property read), and the new one asked for.
mp.add_periodic_timer(3, function()
    if timer or mp.get_property_native("idle-active") then return end
    local _, filename = next_entry()
    -- Switched to videos or back: the same song, in the other format.
    if (filename or "") .. "|" .. (filename and format_for(filename) or "") ~= watched then ask_next() end
end)

mp.register_script_message("ghost-upcoming", function(pos, url)
    local next_pos, filename = next_entry()
    if not next_pos or tonumber(pos) ~= next_pos then return end
    local id = video_id(url)
    if id then ask(id, format_for(filename)) end
end)

local TAGS = {
    title = "title", artist = "artist", album = "album", album_artist = "album_artist",
    composer = "composer", upload_date = "date", genre = "genre", series = "series",
    track = "title", track_number = "track", uploader = "uploader", channel_url = "channel_url",
}
local tags = nil

-- 9: after songmatch.lua (8) has put the video's address in place of a
-- search, before ytdl_hook (10) would ask yt-dlp for it. ghost.lua's hook at
-- 9 sets a file-local format only for videos, which are left alone here, so
-- the two do not depend on each other's order.
local use

mp.add_hook("on_load", 9, function(hook)
    tags = nil
    local path = mp.get_property("path", "")
    if path:lower():match("%.m3u8?$") then return end
    local id = video_id(mp.get_property("stream-open-filename", ""))
    if not id then return end
    -- Skipped to before its answer came: that answer is waited for (it is
    -- already on its way) rather than asking yt-dlp a second time.
    if not ready[id] and asking[id] and format_for(path) then
        hook:defer()
        local done = false
        local function go()
            if done then return end
            done = true
            use(id, path)
            hook:cont()
        end
        waiting[id] = go
        mp.add_timeout(8, go)
        return
    end
    use(id, path)
end)

function use(id, path)
    local answer = ready[id]
    if not answer then return end
    ready[id] = nil
    for i, kept in ipairs(order) do
        if kept == id then table.remove(order, i) break end
    end
    local format = format_for(path)
    if not format then return end
    if answer.format ~= format or answer.options ~= raw_options() then
        mp.msg.verbose("prefetch: " .. id .. " was asked for with other options, left to ytdl_hook")
        return
    end
    if answer.expire and answer.expire < os.time() + SAFE then
        mp.msg.verbose("prefetch: " .. id .. "'s address has run out, left to ytdl_hook")
        return
    end

    -- As ytdl_hook would have: its headers, its title, its tags.
    local headers = answer.headers or {}
    if headers["User-Agent"] then
        mp.set_property("file-local-options/user-agent", headers["User-Agent"])
    end
    local fields = {}
    for _, name in ipairs({"Cookie", "Referer", "X-Forwarded-For"}) do
        if headers[name] then table.insert(fields, name .. ": " .. headers[name]) end
    end
    if #fields > 0 then
        mp.set_property_native("file-local-options/http-header-fields", fields)
    end
    local json = answer.json
    tags = {}
    for key, name in pairs(TAGS) do
        local value = json[key]
        if value ~= nil and value ~= "" and type(value) ~= "table" then tags[name] = tostring(value) end
    end
    mp.set_property("stream-open-filename", answer.url)
    mp.msg.info("prefetch: " .. id .. " opened from its answer, no wait")
end

mp.add_hook("on_preloaded", 11, function()
    if not tags then return end
    for name, value in pairs(tags) do
        mp.set_property("metadata/by-key/" .. name, value)
    end
    tags = nil
end)

-- The next video of a video list, asked for by the app in this one's last
-- minute (ghost-prepare <address>). A video needs more than an address: its
-- subtitles, chapters, dubs and the height wanted by then. So yt-dlp's whole
-- answer is kept in a file and given back to yt-dlp as ytdl_hook asks for the
-- video (--load-info-json): the same answer in 0.7-1.1 s instead of 2-4
-- (measured 2026-12-28), and everything after it goes its usual way.
local PREPARED = utils.join_path(os.getenv("TEMP") or ".", "ghost-next-" .. utils.getpid() .. ".json")
local prepared, preparing, opened_with = nil, nil, false
local prepare_turn = 0
local when_prepared = nil

local function forget_prepared()
    prepared = nil
    os.remove(PREPARED)
end

local function signed_in(raw)
    for name in pairs(raw) do
        if name:find("cookies", 1, true) or name == "js-runtimes" then return true end
    end
    return false
end

local function prepare(id, again)
    local command = {YTDLP, "--no-warnings", "-J", "--flat-playlist", "--no-playlist",
                     "--format", mp.get_property("options/ytdl-format", "")}
    for param, arg in pairs(mp.get_property_native("options/ytdl-raw-options") or {}) do
        -- Not this video's own sign-in, nor the file it was opened from.
        if not param:find("cookies", 1, true) and param ~= "js-runtimes" and param ~= "load-info-json" then
            table.insert(command, "--" .. param)
            if arg ~= "" or param == "proxy" then table.insert(command, arg) end
        end
    end
    table.insert(command, "--")
    table.insert(command, "https://www.youtube.com/watch?v=" .. id)
    prepare_turn = prepare_turn + 1
    local turn = prepare_turn
    preparing = id
    local function finish()
        if turn ~= prepare_turn then return end
        preparing = nil
        local go = when_prepared
        when_prepared = nil
        if go then go() end
    end
    mp.command_native_async({
        name = "subprocess", args = command, capture_stdout = true, capture_stderr = true, playback_only = false,
        capture_size = 64 * 1024 * 1024,
    }, function(ok, result)
        if turn ~= prepare_turn then return end
        local text = ok and result and result.status == 0 and result.stdout or ""
        local json = text ~= "" and utils.parse_json(text)
        local _, first, sound
        if type(json) == "table" and not json.is_live then _, first, sound = both_streams(json.requested_formats) end
        if not first then
            mp.msg.verbose("prefetch: the next video, " .. id .. ", is left to ytdl_hook")
            return finish()
        end
        local headers = json.requested_formats[1].http_headers
        try_address(sound, headers and headers["User-Agent"], function(good)
            if turn ~= prepare_turn then return end
            if not good then
                if again < 2 then return prepare(id, again + 1) end
                return finish()
            end
            local file = io.open(PREPARED, "wb")
            if file then
                file:write(text)
                file:close()
                prepared = {id = id, expire = tonumber(first:match("expire[=/](%d+)"))}
                mp.msg.info("prefetch: the next video, " .. id .. ", is ready")
            end
            finish()
        end)
    end)
end

mp.register_script_message("ghost-prepare", function(url)
    local id = video_id(url)
    if not id or preparing == id or (prepared and prepared.id == id) then return end
    forget_prepared()
    prepare(id, 0)
end)

local function open_prepared(id)
    if not prepared or prepared.id ~= id then return end
    local fresh = not prepared.expire or prepared.expire > os.time() + SAFE
    prepared = nil   -- once: refused, it is asked for anew
    local raw = mp.get_property_native("options/ytdl-raw-options") or {}
    if not fresh or signed_in(raw) then return forget_prepared() end
    raw["load-info-json"] = PREPARED
    mp.set_property_native("file-local-options/ytdl-raw-options", raw)
    opened_with = true
    mp.msg.info("prefetch: " .. id .. " opened from its answer")
end

mp.add_hook("on_load", 9, function(hook)
    if mp.get_property_native("user-data/ghost/audio") == true then return end
    local id = video_id(mp.get_property("stream-open-filename", ""))
    if not id then return end
    if preparing ~= id then return open_prepared(id) end
    -- Gone to while its answer is on its way: that one is waited for.
    hook:defer()
    local done = false
    local function go()
        if done then return end
        done = true
        open_prepared(id)
        hook:cont()
    end
    when_prepared = go
    mp.add_timeout(8, go)
end)

mp.add_hook("on_load", 11, function()   -- ytdl_hook (10) has read it
    if opened_with then
        opened_with = false
        os.remove(PREPARED)
    end
end)
mp.register_event("shutdown", function() os.remove(PREPARED) end)
