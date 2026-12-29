-- ==========================================
-- GHOST ENGINE - PORTABLE COOKIE RESOLVER
-- ==========================================
-- mpv hands `ytdl-raw-options` to yt-dlp as literal text, so mpv's own "~~/"
-- shorthand is never expanded there and an absolute path has to be baked in.
-- Hardcoding one in mpv.conf makes the folder machine-specific, and pointing
-- at a cookies.txt that does not exist makes yt-dlp fail on every entry.
--
-- So the path is built here instead: cookies.txt is looked up in mpv's config
-- folders at load time, and cookies are only requested when the file is
-- actually there. find_config_file rather than "~~/": the installer puts
-- everything next to mpv.exe, while "~~/" is %APPDATA%\mpv as soon as that
-- folder exists - and mpv creates it itself.
--
-- Cookies do not last. Each one carries an expiry date, and YouTube also
-- rotates them early whenever the same account is used in the browser. Both
-- end the same way, with songs that will not open, so mpv says which it is:
-- the dates are checked when the first song loads, and the first song that
-- fails is asked again with the cookies and yt-dlp's warnings on.

local utils = require 'mp.utils'

-- node lets yt-dlp solve YouTube's JS challenges, but the stream URLs it gets
-- that way can answer mpv with 403 while the same song plays fine without it
-- (seen with yt-dlp 2026.10.21: every playlist entry failed). Cookies do the
-- same: logged in, YouTube only hands out web-client URLs, which need node and
-- answer 403 unless fetched in ranged chunks the way yt-dlp downloads - mpv
-- asks for the whole file. Measured on one song: without cookies and node it
-- plays, with both mpv gets 403 while yt-dlp downloads it fine.
--
-- So the first try goes without either, which is how almost every song
-- plays, and an entry that failed is retried with cookies and node - an
-- age-restricted song needs both, and gets a URL that does open. ghost.lua
-- replays the entry, this file just remembers which entries failed.
local needs_login = {}

-- The account cookies YouTube signs a session with. Preference and consent
-- cookies expire too, but they do not decide whether a song opens.
local SESSION = {
    SID = true, HSID = true, SSID = true, APISID = true, SAPISID = true,
    LOGIN_INFO = true, ["__Secure-1PSID"] = true, ["__Secure-3PSID"] = true,
}

-- What shows over the picture, in the app's language: it says which at the start.
local function say(english, turkish)
    return mp.get_opt("ghost-lang") == "tr" and turkish or english
end

local function how_to_renew()
    return say("Export a fresh cookies.txt from your browser and put it next to mpv.exe.",
               "Tarayıcından yeni bir cookies.txt al ve mpv.exe'nin yanına koy.")
end

local cookies = mp.find_config_file("cookies.txt")
-- node by its place: beside the player it is not (1.9.1).
local NODE = mp.find_config_file("../tools/node/node.exe")
NODE = "node" .. (NODE and ":" .. NODE or "")
-- And yt-dlp by its, for mpv's own ytdl_hook: it looks beside the player only.
if mp.find_config_file("../tools/yt-dlp/yt-dlp.exe") then
    mp.commandv("change-list", "script-opts", "append", "ytdl_hook-ytdl_path=../tools/yt-dlp/yt-dlp")
end
local checked_dates = false
local asked_youtube = false

-- Or the browser's own cookies, read by yt-dlp where the browser keeps them
-- (Settings > YouTube sign-in, off unless turned on): never stale, nothing to
-- export. "firefox:<profile folder>" also covers Zen, LibreWolf and the other
-- Firefox builds. Asked for on the same retry as cookies.txt, and ahead of it.
local function browser()
    local name = mp.get_opt("ghost-cookies-browser")
    return name ~= "" and name or nil
end

local function warn(text, turkish)   -- the log stays in English
    mp.msg.warn(text)
    mp.osd_message(say(text, turkish) .. "\n" .. how_to_renew(), 10)
end

-- Netscape format: domain, subdomains, path, secure, expiry, name, value.
-- Browsers mark HttpOnly cookies by prefixing the line with "#HttpOnly_";
-- every other line starting with # is a comment.
local function check_dates()
    if checked_dates then return end
    checked_dates = true

    local file = io.open(cookies, "r")
    if not file then return end
    local newest
    for line in file:lines() do
        line = line:gsub("^#HttpOnly_", "")
        local domain, expiry, name = line:match("^([^#\t][^\t]*)\t[^\t]*\t[^\t]*\t[^\t]*\t(%d+)\t([^\t]+)")
        if domain and domain:find("youtube.com", 1, true) and SESSION[name] then
            local at = tonumber(expiry)
            if at and at > 0 and (not newest or at > newest) then newest = at end
        end
    end
    file:close()

    if newest and newest < os.time() then
        warn("Your YouTube cookies expired on " .. os.date("%Y-%m-%d", newest) .. ".",
             "YouTube çerezlerinin süresi doldu (" .. os.date("%d.%m.%Y", newest) .. ").")
    end
end

-- yt-dlp writes its cookie jar back to the file it was given, and when
-- YouTube ends the session that is the export minus every sign-in cookie:
-- the user's cookies.txt was left signed out for good (2026-12-05). It gets
-- a copy instead, made afresh from the user's file each time.
local function working_copy()
    local from = io.open(cookies, "rb")
    if not from then return cookies end
    local data = from:read("*a")
    from:close()
    local dir = os.getenv("TEMP") or os.getenv("TMP")
    if not dir then return cookies end
    local copy = utils.join_path(dir, "ghost-cookies.txt")
    local to = io.open(copy, "wb")
    if not to then return cookies end
    to:write(data)
    to:close()
    return copy
end

local function current_entry_id()
    local pos = mp.get_property_number("playlist-playing-pos", -1)
    if pos < 0 then return nil end
    return mp.get_property_number("playlist/" .. pos .. "/id")
end

local function resolve_raw_options()
    local options = {}
    if cookies then check_dates() end

    local id = current_entry_id()
    -- songmatch.lua: this song's video was said to be gone; asked again
    -- signed in before another upload of it is looked for.
    -- This once: the other upload then opens plainly, as any song does.
    local asked = id and mp.get_property_native("user-data/ghost/ask-login") == id
    if id and (asked or needs_login[id]) then
        if browser() then
            options[#options + 1] = "cookies-from-browser=" .. browser()
            mp.msg.info("retrying with the browser's cookies and node")
        elseif cookies then
            options[#options + 1] = "cookies=" .. working_copy()
            mp.msg.info("retrying with cookies.txt and node")
        else
            mp.msg.info("retrying with node for YouTube's JS challenges")
        end
        options[#options + 1] = "js-runtimes=%" .. #NODE .. "%" .. NODE   -- its length: a path may have a comma
    end

    -- Videos get their subtitles. Most YouTube videos only have automatic
    -- captions, which yt-dlp leaves out unless asked, so the subtitle menu
    -- said there were none. Only the spoken language's own track and
    -- Turkish and English: every caption is offered in some 150 languages,
    -- and each one asked for is downloaded when the video opens. Songs
    -- need none. The brackets keep the commas inside one value.
    -- The languages are the app's Settings > Subtitles list
    -- (script-opts ghost-sub-langs=en,tr), Turkish and English until set.
    if not mp.get_property_native("user-data/ghost/audio", false) then
        local langs = mp.get_opt("ghost-sub-langs")
        if not langs or langs == "" then langs = "tr,en" end
        options[#options + 1] = "write-subs="
        options[#options + 1] = "write-auto-subs="
        options[#options + 1] = "sub-langs=[.*-orig," .. langs .. "]"
    end

    mp.set_property("ytdl-raw-options", table.concat(options, ","))
end

-- mpv runs yt-dlp with --no-warnings, which also hides the one that says
-- YouTube no longer accepts these cookies. Ask once more for the failed entry,
-- in the background and only once per session, with warnings left on.
local function ask_youtube_about_cookies(url)
    if asked_youtube or not cookies or not url then return end
    asked_youtube = true
    mp.command_native_async({
        name = "subprocess",
        args = {mp.find_config_file("../tools/yt-dlp/yt-dlp.exe") or mp.find_config_file("yt-dlp.exe") or "yt-dlp", "--cookies", working_copy(),
                "--simulate", "--no-playlist", url},
        capture_stdout = true,
        capture_stderr = true,
        playback_only = false,
    }, function(ok, result)
        local said = ok and result and ((result.stderr or "") .. (result.stdout or "")) or ""
        if said:find("cookies are no longer valid", 1, true) then
            warn("YouTube no longer accepts your cookies.txt.", "YouTube, cookies.txt dosyanı artık kabul etmiyor.")
        end
    end)
end

local function entry_url(id)
    for _, entry in ipairs(mp.get_property_native("playlist", {})) do
        if entry.id == id and entry.filename then
            return (entry.filename:gsub("^ytdl://", ""))
        end
    end
end

-- yt-dlp only says so while it still recognises the file as an account login,
-- so the plain fact is the dependable signal: a song that failed its first try
-- and both of ghost.lua's retries, which used the cookies.
local GIVE_UP = 3
local failures = {}
local hinted = false

-- An entry yt-dlp did answer for, whose addresses then would not open: that
-- is YouTube refusing that one answer (HTTP 403), as it does for one in three
-- to eight, signed in or not. The next answer is as a rule fine and takes
-- 2 s; with the browser's cookies it took 4 and YouTube then had mpv wait 5
-- more before the address could be used, ten seconds for nothing (Batin,
-- 2026-12-19). So the first two such failures are asked again plainly.
local answered = {}
local refused = {}
mp.add_hook("on_load", 90, function()
    local id = current_entry_id()
    if not id then return end
    local open = mp.get_property("stream-open-filename", "")
    answered[id] = open:find("^edl://") ~= nil or open:find("googlevideo.com", 1, true) ~= nil
end)

-- YouTube asks for a sign-in and none is set: the app says so, and shows how.
mp.add_hook("on_load", 12, function()
    if browser() or cookies then return end
    local result = mp.get_property_native("user-data/mpv/ytdl/json-subprocess-result")
    if type(result) ~= "table" or result.status == 0 or type(result.stderr) ~= "string" then return end
    if not result.stderr:find("ERROR", 1, true) then return end
    local why = result.stderr:find("confirm your age", 1, true) and "age"
        or result.stderr:find("not a bot", 1, true) and "bot" or nil
    if why then mp.set_property("user-data/ghost/wants-login", why) end
end)
-- A video its owner made private, or that was taken down: no sign-in opens it,
-- yet it was asked for three times over and the browser's cookies were blamed
-- (Batin, 2026-12-28). Asked once signed in, in case it is the user's own;
-- then the app says what it is, and nothing asks again (ghost.lua). A song of
-- a song list is looked for by its name instead (songmatch.lua).
local closed = {}
local unavailable = {}
mp.add_hook("on_load", 13, function()
    if mp.get_property_native("user-data/ghost/audio") == true then return end
    local id = current_entry_id()
    local result = mp.get_property_native("user-data/mpv/ytdl/json-subprocess-result")
    if not id or type(result) ~= "table" or result.status == 0 or type(result.stderr) ~= "string" then return end
    local function said(text) return result.stderr:find(text, 1, true) ~= nil end
    local why = (said("Private video") or said("This video is private")) and "private"
        or (said("This video has been removed") or said("This video is no longer available")
            or said("has been terminated")) and "removed"
        or said("available in your country") and "country" or nil
    -- Only "unavailable": mostly gone for good, now and then a slip of
    -- YouTube's, so it is asked once more before it is said. Not the "try
    -- again later" it tells someone who asked too much.
    if not why and (said("Video unavailable") or said("This video is unavailable")) and not said("try again later") then
        unavailable[id] = (unavailable[id] or 0) + 1
        if unavailable[id] > 1 then why = "unavailable" end
    end
    if not why or ((browser() or cookies) and not needs_login[id]) then return end
    closed[id] = true
    mp.msg.info("this video is " .. why .. ", not asking again")
    mp.set_property("user-data/ghost/closed", mp.get_property("path", ""))
    mp.set_property("user-data/ghost/wants-login", why)
end)
-- Each entry anew: the same answer twice would not be told a second time.
mp.add_hook("on_load", 4, function() mp.set_property("user-data/ghost/wants-login", "") end)

local function failed(id)
    if closed[id] then return end
    if answered[id] and not needs_login[id] and (refused[id] or 0) < 2 then
        refused[id] = (refused[id] or 0) + 1
        mp.msg.info("YouTube refused this answer's addresses, asking again without cookies")
        return
    end
    needs_login[id] = true
    ask_youtube_about_cookies(entry_url(id))

    failures[id] = (failures[id] or 0) + 1
    if hinted or failures[id] < GIVE_UP then return end
    if browser() then
        hinted = true
        mp.msg.warn("A song would not open even with the browser's cookies.")
        mp.osd_message(say("A song would not open even with your browser's cookies.\n" ..
                           "Check that you are signed in to YouTube there.",
                           "Bir şarkı tarayıcının çerezleriyle de açılmadı.\n" ..
                           "Orada YouTube'a giriş yaptığından emin ol."), 10)
    elseif cookies then
        hinted = true
        warn("A song would not open even with retries. If this keeps happening, your cookies.txt has probably expired.",
             "Bir şarkı tekrar denenince de açılmadı. Bu sürüp giderse cookies.txt dosyanın süresi dolmuş olabilir.")
    end
end

mp.register_event("end-file", function(event)
    if event.reason == "error" and event.playlist_entry_id then failed(event.playlist_entry_id) end
end)

-- ghost.lua opens a refused song again before mpv counts it as failed.
mp.register_script_message("ghost-refused", function(id)
    id = tonumber(id)
    if id then failed(id) end
end)

-- Lower priorities run first. ytdl_hook starts yt-dlp from its own on_load at
-- 10, so anything later only reaches the next file; 5 puts the options in
-- place for the file being opened, which the node retry depends on.
mp.add_hook("on_load", 5, resolve_raw_options)
