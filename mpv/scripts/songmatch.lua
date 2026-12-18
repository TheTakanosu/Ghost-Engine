-- ==========================================
-- GHOST ENGINE - SONG MATCHING FOR SEARCH ENTRIES
-- ==========================================
-- A Spotify import has no video ids, so the bot writes every track as
-- `ytdl://ytsearch1:<track> <artist>` and whatever YouTube ranks first is what
-- plays. Now and then that is a live set, a slowed + reverb edit or a cover:
-- in a sample of 150 real entries about one in ten came out that way.
--
-- This picks the song instead. Audio lists ask YouTube Music for songs first,
-- which returns the studio recordings Spotify has; video lists, and audio
-- entries YouTube Music has nothing for, use a normal search of five results.
-- A candidate is taken only when its title contains the track name and it
-- carries no variant word (live, slowed, cover, remix...) the track itself
-- does not have. When nothing qualifies, YouTube's first result plays if it
-- is at least the same song, and the entry is skipped if it is not.
--
-- The next entry is resolved in the background while the current one plays,
-- so in a list this costs no extra wait. Turn it off with GHOST_NO_SONGMATCH=1.

if (os.getenv("GHOST_NO_SONGMATCH") or "") ~= "" then
    return
end

local utils = require 'mp.utils'

local YTDLP = mp.find_config_file("yt-dlp.exe") or "yt-dlp"
local GIVE_UP_AFTER = 15     -- seconds before a YouTube Music pick still being checked plays
-- With nothing left to bet on, the search goes on this long before the entry
-- plays as is: YouTube's first result for an unknown song is someone else's.
local LAST_RESORT_AFTER = 45
-- Anything longer is a compilation, not the song. It was 15 minutes, which
-- skipped every long piece: a 23-minute concerto movement from a Spotify list
-- never played (Batin, 2026-12-05). A compilation now has to say so in its
-- title (see VARIANTS: "full album", "1 hour", "megamix"...) to be passed over
-- under an hour.
local LONGEST = 60 * 60

-- Normalised forms (see norm below). A word counts only when the track name
-- does not contain it too, so "Gitme Demem (Akustik)" may still be acoustic.
local VARIANTS = {
    "live", "canli", "concert", "konser", "performance", "performans",
    "slowed", "sped up", "speed up", "speedup", "reverb", "nightcore", "8d",
    "cover", "remix", "acoustic", "akustik", "karaoke", "instrumental",
    "extended", "bass boosted", "1 hour", "1 saat",
    "full album", "tam album", "playlist", "compilation",
    "megamix", "mashup", "hours", "saatlik", "loop", "best of", "en iyi sarkilar",
}

-- Shortest YouTube name that may stand for a longer Spotify one (see same_artist).
local SHORTEST_NAME = 5

-- A search YouTube answered with nothing like the track: the entry is skipped
-- rather than played as some other song.
local SKIP = {}

local resolved = {}   -- query -> video id, SKIP, or false to play it as is
local pending = {}    -- query -> list of callbacks waiting for that search
local candidate = {}  -- query -> YouTube Music pick still being checked
local known_as = {}   -- compacted Spotify artist -> shorter name seen on YouTube

-- Lua's lower() only knows ASCII, and Turkish letters are two bytes each.
-- They are folded to plain ASCII rather than lowered: Spotify titles often
-- drop them ("Geri Donme", "Ayse Hatun Onal") while YouTube keeps them.
local TURKISH = {
    ["İ"] = "i", ["I"] = "i", ["ı"] = "i", ["Ş"] = "s", ["ş"] = "s",
    ["Ğ"] = "g", ["ğ"] = "g", ["Ü"] = "u", ["ü"] = "u", ["Ö"] = "o",
    ["ö"] = "o", ["Ç"] = "c", ["ç"] = "c", ["’"] = "'", ["‘"] = "'",
}

local function norm(text)
    text = (text or "")
    for from, to in pairs(TURKISH) do
        text = text:gsub(from, to)
    end
    text = text:lower():gsub("'", ""):gsub("%p", " "):gsub("%s+", " ")
    return " " .. text:match("^%s*(.-)%s*$") .. " "
end

local function has(haystack, needle)
    return haystack:find(needle, 1, true) ~= nil
end

local function compact(text)
    return (norm(text):gsub(" ", ""))
end

-- Whether `names` (titles, channels, credits) name the Spotify artist. Some
-- artists publish under a longer name on Spotify than on YouTube - a second
-- account like "asteriaarchive" whose uploads read "asteria - <song>", or an
-- "X Official" - so a YouTube name the Spotify one starts with counts too.
local function same_artist(names, artist)
    if has(norm(names), norm(artist)) then return true end
    local spotify = compact(artist)
    for name in (names or ""):gmatch("[^,|]+") do
        local short = compact(name)
        if #short >= SHORTEST_NAME and spotify:sub(1, #short) == short then
            -- YouTube's search ranks the shorter name better, so the artist's
            -- next songs are looked up under it too (see resolve).
            known_as[spotify] = name:match("^%s*(.-)%s*$")
            return true
        end
    end
    return false
end

-- "Untouchable (No) - Sped Up" is still "Untouchable": the bare name, without
-- bracketed parts or a " - " suffix, is what a near version has in its title.
local function bare_track(track)
    local bare = track:gsub("%b()", ""):gsub("%b[]", ""):gsub(" %- .*$", "")
    return norm(bare) ~= "  " and norm(bare) or norm(track)
end

-- The artist part of an "<artist> - <track>" upload title, if it has one.
local function title_artist(title)
    return (title or ""):match("^(.-) %- ") or ""
end

local function urlencode(text)
    return (text:gsub("[^%w%-%._~]", function(c)
        return string.format("%%%02X", c:byte())
    end))
end

-- The bot writes `#EXTINF:-1, <artist> - <track>` above `ytsearch1:<track>
-- <artist>`. Splitting the title wherever the query agrees recovers the track
-- and the first credited artist, which is what candidates are compared against.
local function split_title(query, title)
    title = (title or ""):match("^%s*(.-)%s*$")
    local from = 1
    while true do
        local dash = title:find(" - ", from, true)
        if not dash then return nil end
        local artists, track = title:sub(1, dash - 1), title:sub(dash + 3)
        if query == track .. " " .. artists then
            return track, artists:match("^([^,]+)"), artists
        end
        from = dash + 1
    end
end

-- YouTube Music results are songs, so an exact title is the strongest sign.
-- Plain search results are uploads: an exact title there is as often someone's
-- re-upload, and the artist's name in the title or channel matters more.
local function score(entry, index, query, track, artist, songs, video)
    local title = norm(entry.title)
    local wanted = norm(query)
    local channel = entry.channel or entry.uploader or ""
    for _, word in ipairs(VARIANTS) do
        local padded = " " .. word .. " "
        if has(title, padded) and not has(wanted, padded) then return nil end
    end
    if entry.duration and entry.duration > LONGEST then return nil end

    local name = norm(track)
    if not has(title, name) then return nil end
    local points = 60
    if title == name then points = points + (songs and 40 or 10) end

    if artist and same_artist(table.concat({entry.title or "", title_artist(entry.title), channel}, "|"), artist) then
        points = points + 40
    elseif artist and not songs then
        -- An upload whose title and channel never name the artist is some
        -- other song with the same words in it: "Taner & Ayda - Ask Sarkisi
        -- (Sozleri) | simdi kaybettigim asklar" played for yildiz's "simdi
        -- kaybettigim asklar ?", gone from YouTube (Batin, 2026-12-18).
        -- YouTube Music's songs are checked against their credits instead.
        return nil
    end
    channel = norm(channel)
    if video then
        -- A song list switched to videos (ghost.lua): the music video, not
        -- the "Topic" upload with a still picture or an "official audio".
        if has(channel, " topic ") or has(title, " audio ") then points = points - 40 end
        if has(title, " official video ") or has(title, " music video ") or has(title, " klip ")
            or has(title, " video ") then points = points + 15 end
        return points - 2 * index
    end
    if has(channel, " topic ") then points = points + 15 end
    if has(title, " official audio ") then points = points + 10
    elseif has(title, " official ") then points = points + 5 end
    return points - 2 * index
end

local function pick(entries, query, title, songs, video)
    local track, artist = split_title(query, title)
    local best, best_points
    for index, entry in ipairs(entries or {}) do
        local points = entry.id and score(entry, index, query, track, artist, songs, video)
        if points and (not best_points or points > best_points) then
            best, best_points = entry.id, points
        end
    end
    return best
end

local function search(url, done)
    mp.command_native_async({
        name = "subprocess",
        args = {YTDLP, "--no-warnings", "-J", "--flat-playlist", "--playlist-items", "1:5", url},
        capture_stdout = true,
        capture_stderr = true,
        playback_only = false,
    }, function(ok, result)
        local data = ok and result and result.status == 0 and utils.parse_json(result.stdout or "")
        done(data and data.entries or nil)
    end)
end

-- YouTube Music's search list carries titles but no artists, and an artist it
-- does not have still gets someone else's song of the same name. So a pick
-- from there is kept only once the video itself names the expected artist.
-- -J rather than --print: printed text goes out in the console code page and
-- loses Turkish letters, JSON escapes them.
-- With cookies when there are any: an age-restricted song tells nothing about
-- itself to a logged-out request. When it still refuses - asking for a login,
-- or, even logged in, saying "age-restricted" because yt-dlp needs node for
-- such videos and this check runs without it - the pick is kept unchecked.
-- Playback then fails once, ghost.lua retries it with node (cookies.lua) and
-- it opens; with expired cookies the failures are what makes cookies.lua say
-- so, where a skip would not.
-- `everyone` is the whole credit ("Tchaikovsky, Evgeny Kissin, Berlin
-- Philharmonic"): a classical piece names its composer first while the
-- upload is the performer's, so any one of them will do (2026-12-05).
local credited_fully

local function names_match(said, artist, everyone)
    if same_artist(said, artist) then return true end
    for name in (everyone or ""):gmatch("[^,]+") do
        name = name:match("^%s*(.-)%s*$")
        if name ~= "" and same_artist(said, name) then return true end
    end
    return false
end

-- The quick look first: YouTube's oEmbed answer names the channel ("b4r -
-- Topic") in about 0.4 s, where yt-dlp -J takes 2 s and at times 7, all of
-- it before the song could start, and then ytdl_hook asked the same video
-- again (Batin, 2026-12-05: songs opened late). Only a channel that names
-- the artist settles it here; anything else (another name, no answer, no
-- curl) goes on to the full look below, so what is kept does not change.
local CURL = (os.getenv("SystemRoot") or "C:\\Windows") .. "\\System32\\curl.exe"
local function quick_credit(id, artist, everyone, done)
    if not utils.file_info(CURL) then done(false) return end
    mp.command_native_async({
        name = "subprocess",
        args = {CURL, "-s", "-m", "4", "https://www.youtube.com/oembed?format=json&url=https://www.youtube.com/watch?v=" .. id},
        capture_stdout = true,
        capture_stderr = true,
        playback_only = false,
    }, function(ok, result)
        local info = ok and result and result.status == 0 and utils.parse_json(result.stdout or "")
        done(type(info) == "table" and type(info.author_name) == "string" and names_match(info.author_name, artist, everyone))
    end)
end

local function credited(id, artist, done, everyone, doubted)
    if not artist then done(true) return end
    quick_credit(id, artist, everyone, function(settled)
        if settled then done(true) return end
        if doubted then doubted() end
        credited_fully(id, artist, done, everyone)
    end)
end

credited_fully = function(id, artist, done, everyone)
    local args = {YTDLP, "--no-warnings", "-J"}
    local cookies = mp.find_config_file("cookies.txt")
    if cookies then
        -- A copy: yt-dlp writes its jar back to the file it is given, and
        -- once YouTube ended the session that left the user's own export
        -- with no sign-in cookies in it (2026-12-05).
        local from = io.open(cookies, "rb")
        local dir = os.getenv("TEMP") or os.getenv("TMP")
        if from and dir then
            local data = from:read("*a")
            from:close()
            local copy = utils.join_path(dir, "ghost-cookies-songmatch.txt")
            local to = io.open(copy, "wb")
            if to then
                to:write(data)
                to:close()
                args[#args + 1] = "--cookies"
                args[#args + 1] = copy
            end
        elseif from then
            from:close()
        end
    end
    args[#args + 1] = "https://www.youtube.com/watch?v=" .. id
    mp.command_native_async({
        name = "subprocess",
        args = args,
        capture_stdout = true,
        capture_stderr = true,
        playback_only = false,
    }, function(ok, result)
        local info = ok and result and result.status == 0 and utils.parse_json(result.stdout or "")
        if not info then
            local said = result and result.stderr or ""
            done(has(said, "confirm your age") or has(said, "age-restricted"))
            return
        end
        local said = table.concat({info.artist or "", info.uploader or "", info.channel or ""}, "|")
        done(names_match(said, artist, everyone))
    end)
end

-- Every match is also written down, one "query<TAB>id" line each, so the
-- Ghost Engine app can show a cover for a search entry: the search has no
-- video id of its own until this script finds one.
local MATCHES = mp.command_native({"expand-path", "~~/ghost-matches.tsv"})

-- The videos picked for songs in earlier sessions. Only those: a song's own
-- match is looked up afresh each session, as it always was.
do
    local file = io.open(MATCHES, "r")
    if file then
        for line in file:lines() do
            local key, id = line:match("^(video:.-)\t([%w_-]+)%s*$")
            if key then resolved[key] = id end
        end
        file:close()
    end
end

local function remember_match(query, id)
    local file = io.open(MATCHES, "a")
    if file then
        file:write((query:gsub("[\t\r\n]", " ")), "\t", id, "\n")
        file:close()
    end
end

-- `key` is the query, or the query marked as wanting its video (see
-- resolve): a song list switched to videos asks YouTube, not YouTube Music,
-- and keeps that answer apart. Both are written down; a song's video is read
-- back in the next session (see below), so it stays the same video.
local function finish(key, id, query)
    if type(id) == "string" and resolved[key] == nil then remember_match(key, id) end
    resolved[key] = id or false
    local waiting = pending[key] or {}
    pending[key] = nil
    for _, callback in ipairs(waiting) do callback(id) end
end

local function resolve(query, title, audio, done)
    -- A song list switched to videos keeps its answers apart.
    local key = query
    -- A song of a song list looked up as its video ("Switch to video",
    -- "Mini video"): the music video is preferred.
    local video = not audio and mp.get_property_native("user-data/ghost/audio") == true
    if video then key = "video:" .. query end
    if resolved[key] ~= nil then
        done(resolved[key] or nil)
        return
    end
    if pending[key] then
        table.insert(pending[key], done)
        return
    end
    pending[key] = {done}

    local track, artist, everyone = split_title(query, title)
    -- Without the bot's "<artist> - <track>" title there is nothing to check a
    -- candidate against, and an unchecked pick is worse than YouTube's own.
    if not track then
        finish(key, nil, query)
        return
    end
    -- Nothing qualified: YouTube's first result still plays when it is the same
    -- song in another version ("bye - super slowed" as a slowed + reverb edit),
    -- and the entry is skipped when it is some other song or there is none.
    -- A search that failed outright leaves the entry to play as before.
    -- The same name alone is not the same song: "Gülmek İçin" by lorche,
    -- not on YouTube at all, would have played No.1's "Gülmek İçin" (Miras,
    -- 2026-12-11). A near version names the artist in its title or channel.
    local function fallback(entries)
        if not entries then return false end
        local first = entries[1]
        if first and first.id and has(norm(first.title), bare_track(track))
            and names_match(table.concat({first.title or "", first.channel or first.uploader or ""}, "|"), artist, everyone) then
            return first.id
        end
        return SKIP
    end

    local function plain_search()
        search("ytsearch5:" .. query, function(entries)
            local id = pick(entries, query, title, false, video)
            mp.msg.verbose("youtube search for '" .. query .. "': " .. tostring(id))
            local short = artist and known_as[compact(artist)]
            if id or not short then
                finish(key, id or fallback(entries), query)
                return
            end
            local terms = track .. " " .. short
            search("ytsearch5:" .. terms, function(again)
                local found = pick(again, query, title, false, video)
                mp.msg.verbose("youtube search for '" .. terms .. "': " .. tostring(found))
                finish(key, found or fallback(entries), query)
            end)
        end)
    end

    if not audio then
        plain_search()
        return
    end
    search("https://music.youtube.com/search?q=" .. urlencode(query) .. "#songs", function(entries)
        local id = pick(entries, query, title, true, video)
        mp.msg.verbose("youtube music for '" .. query .. "': " .. tostring(id))
        if not id then plain_search() return end
        candidate[key] = id
        credited(id, artist, function(yes)
            if yes then finish(key, id, query) return end
            mp.msg.verbose(id .. " is not by " .. artist .. ", searching youtube")
            -- Not a pick any more: the time limit in on_load played it while
            -- YouTube was still being searched (Miras, 2026-12-11: another
            -- artist's song under the list's title, now and then).
            candidate[key] = nil
            plain_search()
        end, everyone, function()
            -- The channel names someone else ("Göksel - Topic" for lorche's
            -- "Gülmek İçin"): no longer the bet for the time limit, though
            -- the full look may still find the artist among the credits.
            candidate[key] = nil
        end)
    end)
end

local function search_query(path)
    return (path or ""):match("^ytdl://ytsearch%d*:(.+)$")
end

local function entry_title(pos)
    return mp.get_property("playlist/" .. pos .. "/title")
end

-- A song list asks YouTube Music for its songs, unless the app switched it
-- to videos ("Switch to video" in its now playing view): then YouTube, for
-- each song's video.
local function is_audio_list()
    return mp.get_property_native("user-data/ghost/audio") == true
        and mp.get_property_native("user-data/ghost/video-mode") ~= true
end

local function watch_url(id)
    return "https://www.youtube.com/watch?v=" .. id
end

-- 8 runs after cookies.lua (5) and before ytdl_hook (10): the URL has to be
-- swapped before yt-dlp is started on the search query.
mp.add_hook("on_load", 8, function(hook)
    -- `path` stays the search query when the URL is swapped here, so the video
    -- actually playing is published for rpc_exporter.lua (Rich Presence needs
    -- its id for the thumbnail and the YouTube button).
    mp.set_property_native("user-data/ghost/source", "")

    local opening = mp.get_property("stream-open-filename")
    local query = search_query(opening)
    -- A song whose own video is gone (ghost.lua, after its tries): looked
    -- for by its name, "<artist> - <track>", as an imported song is. Never
    -- played as is: that link is dead, and mpv would go on to the next song.
    local healing = false
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    if not query then
        local heal = mp.get_property_native("user-data/ghost/heal-path")
        if type(heal) ~= "string" or heal == "" or heal ~= mp.get_property("path", "") then return end
        mp.set_property_native("user-data/ghost/heal-path", "")
        local named = pos >= 0 and entry_title(pos) or ""
        local artists, track = named:match("^%s*(.-)%s+%-%s+(.-)%s*$")
        if not artists or artists == "" or not track or track == "" then return end
        query = track .. " " .. artists
        healing = true
    end

    -- playlist-playing-pos is the entry being opened. playlist-pos can already
    -- point elsewhere: ghost.lua's retry asks for an index while the next entry
    -- is loading, and that entry's title then met another entry's query.
    local title = pos >= 0 and entry_title(pos) or nil
    local answered = false

    local function use(id)
        if answered then return end
        answered = true
        if healing and (id == nil or id == SKIP) then
            -- Not found by its artist either: said, and on to the next.
            mp.msg.warn("no longer on YouTube, skipping: " .. (title or query))
            mp.osd_message("No longer on YouTube, skipped: " .. (title or query), 5)
            mp.set_property_native("user-data/ghost/gone", title or query)
            hook:cont()
            if pos >= 0 and pos + 1 < mp.get_property_number("playlist-count", 0) then
                mp.commandv("playlist-play-index", tostring(pos + 1))
            end
            return
        end
        -- Moving on to the next entry ends this one without an error, so
        -- ghost.lua does not replay it and cookies.lua does not count it
        -- against the cookies. The last entry has nowhere to go and plays as is.
        if id == SKIP and pos >= 0 and pos + 1 < mp.get_property_number("playlist-count", 0) then
            mp.msg.warn("not found on YouTube, skipping: " .. (title or query))
            mp.osd_message("Not found on YouTube, skipped: " .. (title or query), 4)
            -- The app's note too: in the app mpv has no window to show it in.
            mp.set_property_native("user-data/ghost/gone", title or query)
            hook:cont()
            mp.commandv("playlist-play-index", tostring(pos + 1))
            return
        end
        if id and id ~= SKIP then
            mp.msg.info("matched '" .. query .. "' to " .. id)
            mp.set_property("stream-open-filename", watch_url(id))
            mp.set_property_native("user-data/ghost/source", watch_url(id))
        end
        hook:cont()
    end

    hook:defer()
    -- A slow machine can still be checking the artist when time runs out
    -- (measured: 8.6 s per yt-dlp call on a laptop at 9% battery). The
    -- YouTube Music pick is then a better bet than YouTube's own first
    -- result, which costs one more yt-dlp call and played another upload.
    -- Only a pick not yet turned down: one that named another artist is
    -- dropped from `candidate`, and the search then gets until
    -- LAST_RESORT_AFTER before the entry plays as is.
    mp.add_timeout(GIVE_UP_AFTER, function()
        local id = candidate[query] or candidate["video:" .. query]
        if id then use(id) end
    end)
    mp.add_timeout(LAST_RESORT_AFTER, function() use(nil) end)
    -- "Mini video" asks for this one song's video.
    local once = mp.get_property_native("user-data/ghost/video-once")
    local single = type(once) == "string" and once ~= "" and once == mp.get_property("path", "")
    resolve(query, title, is_audio_list() and not single, use)
end)

-- Resolve the next entry while this one plays; prefetch.lua names it too
-- (ghost-resolve-next) when the queue has put another song next, or the
-- list goes round to its first.
local function resolve_next(next_pos)
    local count = mp.get_property_number("playlist-count", 0)
    if not next_pos or next_pos < 0 or next_pos >= count then return end

    -- Once found, prefetch.lua asks yt-dlp for its stream ahead of time.
    -- resolve() answers at once for a search already done, and joins one
    -- still running.
    local query = search_query(mp.get_property("playlist/" .. next_pos .. "/filename"))
    if query then
        resolve(query, entry_title(next_pos), is_audio_list(), function(id)
            if type(id) == "string" then
                mp.commandv("script-message", "ghost-upcoming", tostring(next_pos), watch_url(id))
            end
        end)
    end
end

mp.register_event("file-loaded", function()
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    if pos >= 0 then resolve_next(pos + 1) end
end)

mp.register_script_message("ghost-resolve-next", function(pos)
    resolve_next(tonumber(pos))
end)
