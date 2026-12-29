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

local YTDLP = mp.find_config_file("../tools/yt-dlp/yt-dlp.exe") or mp.find_config_file("yt-dlp.exe") or "yt-dlp"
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
    "megamix", "mega mix", "mashup", "hours", "saatlik", "loop", "best of", "en iyi sarkilar",
}

-- Shortest YouTube name that may stand for a longer Spotify one (see same_artist).
local SHORTEST_NAME = 5

-- A search YouTube answered with nothing like the track: the entry is skipped
-- rather than played as some other song.
local SKIP = {}

local resolved = {}   -- query -> video id, SKIP, or false to play it as is
local pending = {}    -- query -> list of callbacks waiting for that search
local candidate = {}  -- query -> YouTube Music pick still being checked
local near = {}       -- video id -> true: another version, played for want of the song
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

-- Whether a length is the wanted one: a few seconds apart is the same
-- recording from another upload, a slowed or a live one is further off.
local function same_length(seconds, want)
    return math.abs(seconds - want) <= math.max(5, want * 0.03)
end

-- `want`: the song's length in seconds, when it is known.
local function pick(entries, query, title, songs, video, want)
    local track, artist = split_title(query, title)
    local best, best_points
    for index, entry in ipairs(entries or {}) do
        local points = entry.id and score(entry, index, query, track, artist, songs, video)
        if points and want and entry.duration then
            points = points + (same_length(entry.duration, want) and 100 or -100)
        end
        if points and (not best_points or points > best_points) then
            best, best_points = entry, points
        end
    end
    return best and best.id, best and best.duration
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

-- The videos picked for songs in earlier sessions.
-- The songs themselves, once they have played ("song:<seconds>:<1 when it
-- runs as long>@<when>:<query>"): each was searched again every session, some
-- 2 s before the first one started. For a month when the length agrees, for a
-- week when none is known; then YouTube is asked again, as a better upload
-- may have come. "-" for an id: found gone, looked for again.
local KEEP_SURE, KEEP_UNSURE = 30 * 24 * 3600, 7 * 24 * 3600
local kept = {}       -- key -> id, as the file has it
local from_file = {}  -- key -> true: known from before, not searched for now
local fits = {}       -- key -> true: the pick runs as long as the song
-- And the upload that stood in for a song whose own video is gone
-- ("gone:<dead id>", see stand_ins): the dead link is not asked for again.
local stand_ins = {}  -- "<dead id>", or "video:<dead id>" -> the upload played for it
local written = {}    -- the same, as the file has it
do
    local file = io.open(MATCHES, "r")
    if file then
        for line in file:lines() do
            local key, id = line:match("^(video:.-)\t([%w_-]+)%s*$")
            if key then resolved[key], from_file[key] = id, true end
            local seconds, sure, when, song, pick = line:match("^song:(%d+):([01])@(%d+):(.-)\t([%w_-]+)%s*$")
            if seconds then
                local of = tonumber(seconds) > 0 and "length:" .. tonumber(seconds) .. ":" .. song or song
                local age = os.time() - tonumber(when)
                local good = #pick == 11 and age < (sure == "1" and KEEP_SURE or KEEP_UNSURE)
                kept[of], resolved[of], from_file[of] = good and pick or nil, good and pick or nil, good or nil
            end
            -- For a month: then the link itself is tried again, as a video
            -- can come back.
            local dead, day, instead = line:match("^gone:([%w_:-]+)@(%d+)\t([%w_-]+)%s*$")
            if dead and os.time() - tonumber(day) < 30 * 24 * 3600 then
                stand_ins[dead], written[dead] = instead, instead
            end
        end
        file:close()
    end
end
-- prefetch.lua asks for the stand-in instead of the dead link.
mp.set_property_native("user-data/ghost/stand-ins", stand_ins)

local function set_stand_in(dead, id)
    stand_ins[dead] = id
    mp.set_property_native("user-data/ghost/stand-ins", stand_ins)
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
    if type(id) == "string" and resolved[key] == nil then
        remember_match((key:find("^length:") or key:find("^plain:")) and query or key, id)
    end
    resolved[key] = id or false
    local waiting = pending[key] or {}
    pending[key] = nil
    for _, callback in ipairs(waiting) do callback(id) end
end

-- The length of a video, as the app wrote it down when it was last seen:
-- known for a video since gone, too.
local LENGTHS = (os.getenv("LOCALAPPDATA") or "") .. "\\TheTakanosu\\Ghost Engine\\cache\\durations.tsv"
local function known_length(id)
    local file = io.open(LENGTHS, "rb")
    if not file then return nil end
    local text = "\n" .. file:read("*a")
    file:close()
    local length
    local from = 1
    while true do
        local _, last, seconds = text:find("\n" .. id:gsub("%-", "%%-") .. "\t(%d+)", from)
        if not last then return length end
        length, from = tonumber(seconds), last
    end
end

-- A song whose length is known: YouTube Music and YouTube are both asked, and
-- of the uploads that pass as the song the one that runs as long is taken.
-- None does: the best by its name, as without a length, marked as near.
local function resolve_by_length(key, query, title, want, fallback)
    local track, artist, everyone = split_title(query, title)
    local music, plain
    local tried_short = false
    local choose
    function choose()
        local m, m_length = pick(music, query, title, true, false, want)
        local p, p_length = pick(plain, query, title, false, false, want)
        local m_fits = m_length and same_length(m_length, want)
        local p_fits = p_length and same_length(p_length, want)
        mp.msg.verbose(string.format("%d s wanted for '%s': music %s (%s), youtube %s (%s)", want, query,
            tostring(m), tostring(m_length), tostring(p), tostring(p_length)))
        local function from_youtube()
            candidate[key] = nil
            -- The artist's shorter name on YouTube, as in resolve().
            local short = artist and known_as[compact(artist)]
            if short and not p_fits and not tried_short then
                tried_short = true
                search("ytsearch5:" .. track .. " " .. short, function(again)
                    local found, length = pick(again, query, title, false, false, want)
                    if found and (not p or (length and same_length(length, want))) then plain = again end
                    choose()
                end)
                return
            end
            if p and not p_fits then near[p] = true end
            fits[key] = p and p_fits or nil
            finish(key, p or fallback(plain), query)
        end
        if not m or (p_fits and not m_fits) then from_youtube() return end
        credited(m, artist, function(yes)
            if not yes then from_youtube() return end
            if m_length and not m_fits then near[m] = true end
            fits[key] = m_fits or nil
            finish(key, m, query)
        end, everyone, function() candidate[key] = nil end)
    end
    local left = 2
    local function both()
        left = left - 1
        if left > 0 then return end
        -- YouTube Music tells no lengths. YouTube's own answer may have them;
        -- the rest are asked for, three at most.
        local lengths = {}
        for _, entry in ipairs(plain or {}) do
            if entry.id then lengths[entry.id] = entry.duration end
        end
        local asked = 0
        local waiting = 1
        local function answered()
            waiting = waiting - 1
            if waiting == 0 then choose() end
        end
        for index, entry in ipairs(music or {}) do
            if entry.id and not entry.duration and score(entry, index, query, track, artist, true, false) then
                entry.duration = lengths[entry.id] or known_length(entry.id)
                if not entry.duration and asked < 3 then
                    asked = asked + 1
                    waiting = waiting + 1
                    search("ytsearch3:" .. entry.id, function(found)
                        for _, other in ipairs(found or {}) do
                            if other.id == entry.id then entry.duration = other.duration end
                        end
                        answered()
                    end)
                end
            end
        end
        answered()
    end
    search("https://music.youtube.com/search?q=" .. urlencode(query) .. "#songs", function(entries)
        music = entries
        -- What plays if the time runs out before the rest is known.
        candidate[key] = pick(music, query, title, true, false)
        both()
    end)
    search("ytsearch5:" .. query, function(entries) plain = entries both() end)
end

-- What an answer is kept under. A song list switched to videos ("Switch to
-- video", "Mini video") keeps its own, and so does a list of videos: neither
-- is to get the song YouTube Music had for the same words.
local function answer_key(query, sound, want)
    if sound then return want and "length:" .. want .. ":" .. query or query end
    return (mp.get_property_native("user-data/ghost/audio") == true and "video:" or "plain:") .. query
end

-- `want`: the length of the song, when it is known. Answers the key its
-- candidate is kept under.
local function resolve(query, title, audio, done, want)
    -- A song of a song list looked up as its video ("Switch to video",
    -- "Mini video"): the music video is preferred.
    local video = not audio and mp.get_property_native("user-data/ghost/audio") == true
    if not audio then want = nil end
    local key = answer_key(query, audio, want)
    if resolved[key] ~= nil then
        done(resolved[key] or nil)
        return key
    end
    if pending[key] then
        table.insert(pending[key], done)
        return key
    end
    pending[key] = {done}

    local track, artist, everyone = split_title(query, title)
    -- Without the bot's "<artist> - <track>" title there is nothing to check a
    -- candidate against, and an unchecked pick is worse than YouTube's own.
    if not track then
        finish(key, nil, query)
        return key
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
            near[first.id] = true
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

    if want then
        resolve_by_length(key, query, title, want, fallback)
        return key
    end
    if not audio then
        plain_search()
        return key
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
    return key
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

-- "Mini video" asks for this one song's video, "Switch to video" for all.
-- What shows over the picture, in the app's language: it says which at the start.
local function say(english, turkish)
    return mp.get_opt("ghost-lang") == "tr" and turkish or english
end

local function wants_sound(path)
    local once = mp.get_property_native("user-data/ghost/video-once")
    local single = type(once) == "string" and once ~= "" and once == path
    return is_audio_list() and not single
end

local ID = string.rep("[%w_-]", 11)
local function video_id(url)
    url = url or ""
    return url:match("^ytdl://(" .. ID .. ")$")
        or url:match("^https?://[%w%.]*youtube%.com/watch%?.-v=(" .. ID .. ")")
        or url:match("^https?://youtu%.be/(" .. ID .. ")")
end

local function stand_in_key(id, path)
    return (wants_sound(path) and "" or "video:") .. id
end

-- "<artist> - <track>" as the search an imported song has.
local function name_query(title)
    local artists, track = (title or ""):match("^%s*(.-)%s+%-%s+(.-)%s*$")
    if not artists or artists == "" or not track or track == "" then return nil end
    return track .. " " .. artists
end

-- Whether yt-dlp said, of this very video, that it is gone for good. The same
-- words open the answer to someone asking too often ("Video unavailable. This
-- content isn't available, try again later"), and that one passes.
local function said_gone(said, id)
    if type(said) ~= "string" or not has(said, id) then return false end
    if has(said, "try again later") or has(said, "rate-limit") then return false end
    return has(said, "Video unavailable") or has(said, "This video is unavailable") or has(said, "This video has been removed")
        or has(said, "This video is no longer available")
end

local opened = nil        -- {dead =, id =}: the stand-in being opened
local searched = nil      -- {key =, query =, want =, id =, sound =}: the search entry being opened
local told_gone = {}      -- playlist entry id -> how often yt-dlp said "gone" since it last played

-- What cookies.lua asks its second time with: the sign-in, if there is one,
-- and node.
-- node by its place: beside the player it is not (1.9.1).
local NODE = mp.find_config_file("../tools/node/node.exe")
NODE = "node" .. (NODE and ":" .. NODE or "")
local function login_args()
    local args = {"--js-runtimes", NODE}
    local browser = mp.get_opt("ghost-cookies-browser") or ""
    local cookies = mp.find_config_file("cookies.txt")
    local dir = os.getenv("TEMP") or os.getenv("TMP")
    if browser ~= "" then
        args[#args + 1] = "--cookies-from-browser"
        args[#args + 1] = browser
    elseif cookies and dir then
        -- A copy, as yt-dlp writes to the file it is given.
        local from = io.open(cookies, "rb")
        local copy = utils.join_path(dir, "ghost-cookies-next.txt")
        local to = from and io.open(copy, "wb")
        if to then
            to:write(from:read("*a"))
            to:close()
            args[#args + 1] = "--cookies"
            args[#args + 1] = copy
        end
        if from then from:close() end
    end
    return args
end

-- The lengths a list carries ("#EXTINF:<seconds>, <title>"): the app writes
-- them for a list brought over from Spotify, which tells each song's.
local list_lengths = {}   -- query -> seconds
mp.add_hook("on_load", 7, function()
    local path = mp.get_property("path", "")
    if not path:lower():match("%.m3u8?$") then return end
    local file = io.open(path, "rb")
    if not file then return end
    local seconds
    for line in file:lines() do
        line = line:gsub("\r$", "")
        if line:find("^#EXTINF:") then
            seconds = tonumber(line:match("^#EXTINF:%s*(%d+)"))
        elseif line ~= "" and line:sub(1, 1) ~= "#" then
            local query = search_query(line)
            if query and seconds and seconds > 0 then list_lengths[query] = seconds end
            seconds = nil
        end
    end
    file:close()
end)

-- 8 runs after cookies.lua (5) and before ytdl_hook (10): the URL has to be
-- swapped before yt-dlp is started on the search query.
mp.add_hook("on_load", 8, function(hook)
    -- `path` stays the search query when the URL is swapped here, so the video
    -- actually playing is published for rpc_exporter.lua (Rich Presence needs
    -- its id for the thumbnail and the YouTube button).
    mp.set_property_native("user-data/ghost/source", "")
    opened, searched = nil, nil

    local opening = mp.get_property("stream-open-filename")
    local query = search_query(opening)
    -- A song whose own video is gone (ghost.lua, after its tries): looked
    -- for by its name, "<artist> - <track>", as an imported song is. Never
    -- played as is: that link is dead, and mpv would go on to the next song.
    local healing = false
    local dead = nil
    local want = nil
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    if not query then
        local heal = mp.get_property_native("user-data/ghost/heal-path")
        local path = mp.get_property("path", "")
        local own = video_id(opening)
        dead = own and stand_in_key(own, path)
        if type(heal) ~= "string" or heal == "" or heal ~= path then
            local id = dead and mp.get_property_native("user-data/ghost/audio") == true and stand_ins[dead]
            if id then
                mp.msg.info(own .. " is gone from YouTube, playing " .. id .. " for it")
                mp.set_property("stream-open-filename", watch_url(id))
                mp.set_property_native("user-data/ghost/source", watch_url(id))
                opened = {dead = dead, id = id}
            end
            return
        end
        mp.set_property_native("user-data/ghost/heal-path", "")
        query = name_query(pos >= 0 and entry_title(pos))
        if not query then return end
        healing = true
        want = own and known_length(own)
    else
        want = list_lengths[query]
    end

    -- playlist-playing-pos is the entry being opened. playlist-pos can already
    -- point elsewhere: ghost.lua's retry asks for an index while the next entry
    -- is loading, and that entry's title then met another entry's query.
    local title = pos >= 0 and entry_title(pos) or nil
    local answered = false
    local sound = wants_sound(mp.get_property("path", ""))
    if not sound then want = nil end
    local answered_key = answer_key(query, sound, want)   -- resolve() may answer before it returns

    local function use(id)
        if answered then return end
        answered = true
        if healing and (id == nil or id == SKIP) then
            -- Not found by its artist either: said, and on to the next.
            mp.msg.warn("no longer on YouTube, skipping: " .. (title or query))
            mp.osd_message(say("No longer on YouTube, skipped: ", "Artık YouTube'da yok, atlandı: ") .. (title or query), 5)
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
            mp.osd_message(say("Not found on YouTube, skipped: ", "YouTube'da bulunamadı, atlandı: ") .. (title or query), 4)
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
            if healing and dead then opened = {dead = dead, id = id} end
            if not healing then searched = {key = answered_key, query = query, want = want, id = id, sound = sound} end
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
    local key
    mp.add_timeout(GIVE_UP_AFTER, function()
        local id = key and candidate[key]
        if id then use(id) end
    end)
    mp.add_timeout(LAST_RESORT_AFTER, function() use(nil) end)
    key = resolve(query, title, sound, use, want)
end)

local function write_song(song, id)
    remember_match(string.format("song:%d:%d@%d:%s", song.want or 0, fits[song.key] and 1 or 0, os.time(), song.query), id)
end

-- A match from an earlier session whose video is not there any more: looked
-- for again as if it had never been found.
local function forget(song)
    mp.msg.info("no longer there, looking again: '" .. song.query .. "'")
    resolved[song.key], from_file[song.key] = nil, nil
    if kept[song.key] then
        kept[song.key] = nil
        write_song(song, "-")
    end
end

-- 11: right after ytdl_hook (10) has asked yt-dlp. A song of a song list
-- whose video is gone is opened again here and now, before mpv gives the
-- entry up: left to fail, it was tried three times, with the next song started
-- in between, 27 s in all (Batin, 2026-12-23). The order is the one it always
-- had: the link, the link signed in (some videos are "unavailable" only to a
-- visitor), and only when both say gone, another upload by its name.
mp.add_hook("on_load", 11, function()
    local asked = video_id(mp.get_property("stream-open-filename", ""))
    if not asked or mp.get_property_native("user-data/ghost/audio") ~= true then return end
    local result = mp.get_property_native("user-data/mpv/ytdl/json-subprocess-result")
    if type(result) ~= "table" or result.status == 0 then return end
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    if searched and searched.id == asked and from_file[searched.key]
        and (said_gone(result.stderr, asked) or has(result.stderr or "", "Private video")) then
        forget(searched)
        searched = nil
        mp.commandv("playlist-play-index", tostring(pos))
        return
    end
    if not said_gone(result.stderr, asked) then return end

    local entry = pos >= 0 and mp.get_property_number("playlist/" .. pos .. "/id")
    local path = mp.get_property("path", "")
    local query = entry and video_id(path) and name_query(entry_title(pos))
    if not query then return end
    if opened and opened.id == asked then
        -- The stand-in is gone as well: another one is looked for.
        set_stand_in(opened.dead, nil)
        for key, id in pairs(resolved) do
            if id == asked then resolved[key] = nil end
        end
        opened = nil
    end
    told_gone[entry] = (told_gone[entry] or 0) + 1
    if told_gone[entry] > 4 then return end
    if mp.get_property_native("user-data/ghost/ask-login") ~= entry then
        mp.msg.info("said to be gone, asking again signed in: " .. asked)
        mp.set_property_native("user-data/ghost/ask-login", entry)
        -- Looked up meanwhile, so that it is at hand if it is needed.
        resolve(query, entry_title(pos), wants_sound(path), function() end, known_length(video_id(path)))
        mp.commandv("playlist-play-index", tostring(pos))
        return
    end
    mp.set_property_native("user-data/ghost/ask-login", -1)
    mp.msg.warn("this song's video is gone, looking for it by its name: " .. entry_title(pos))
    mp.set_property_native("user-data/ghost/heal-path", path)
    mp.commandv("playlist-play-index", tostring(pos))
end)

-- Kept once it has really played, for the sessions to come. The list's own
-- link is not touched. Another version (slowed, live) is not kept: the next
-- session looks again, and finds the song itself if it is there by then.
mp.register_event("file-loaded", function()
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    local entry = pos >= 0 and mp.get_property_number("playlist/" .. pos .. "/id")
    if entry then told_gone[entry] = nil end
    -- A search entry's song: the pick that passed every check, not a near
    -- version and not one taken because time ran out (resolved has another
    -- answer then, or none yet).
    local song = searched
    searched = nil
    if song and song.sound and resolved[song.key] == song.id and kept[song.key] ~= song.id and not near[song.id] then
        kept[song.key] = song.id
        write_song(song, song.id)
    end
    if not opened then return end
    local dead, id = opened.dead, opened.id
    opened = nil
    if stand_ins[dead] ~= id then set_stand_in(dead, id) end
    if written[dead] ~= id and not near[id] then
        written[dead] = id
        remember_match("gone:" .. dead .. "@" .. os.time(), id)
    end
end)

local resolve_next   -- below

-- prefetch.lua, asking for the next song, was told that its video is gone:
-- found by its name while this one still plays, it opens with no wait.
mp.register_script_message("ghost-next-gone", function(at, id, said)
    local pos = tonumber(at)
    local path = pos and mp.get_property("playlist/" .. pos .. "/filename")
    local title = pos and entry_title(pos)
    -- A search entry whose match from before is gone.
    local wanted = search_query(path)
    if wanted then
        local sound, want = wants_sound(path), list_lengths[wanted]
        if not sound then want = nil end
        local key = answer_key(wanted, sound, want)
        if from_file[key] and resolved[key] == id and said_gone(said, id) then
            forget({key = key, query = wanted, want = want})
            resolve_next(pos)
        end
        return
    end
    local query = name_query(title)
    if not query or video_id(path) ~= id or not said_gone(said, id) then return end
    local dead, sound = stand_in_key(id, path), wants_sound(path)
    -- Signed in first, as when it opens.
    local args = {YTDLP, "--no-warnings", "--simulate", "--no-playlist"}
    for _, arg in ipairs(login_args()) do args[#args + 1] = arg end
    args[#args + 1] = watch_url(id)
    mp.command_native_async({
        name = "subprocess", args = args, capture_stdout = true, capture_stderr = true, playback_only = false,
    }, function(ok, result)
        if not ok or not result or result.status == 0 or not said_gone(result.stderr, id) then return end
        resolve(query, title, sound, function(found)
            if type(found) ~= "string" then return end
            set_stand_in(dead, found)
            mp.commandv("script-message", "ghost-upcoming", tostring(pos), watch_url(found))
        end, known_length(id))
    end)
end)

-- Resolve the next entry while this one plays; prefetch.lua names it too
-- (ghost-resolve-next) when the queue has put another song next, or the
-- list goes round to its first.
function resolve_next(next_pos)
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
        end, list_lengths[query])
    end
end

mp.register_event("file-loaded", function()
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    if pos >= 0 then resolve_next(pos + 1) end
end)

mp.register_script_message("ghost-resolve-next", function(pos)
    resolve_next(tonumber(pos))
end)
