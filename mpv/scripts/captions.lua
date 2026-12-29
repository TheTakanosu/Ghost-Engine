-- YouTube's captions, ours to lay out and, if need be, to translate.
--
-- mpv drew YouTube's automatic captions as they come, two overlapping ones
-- at a time that jump about, and its machine translations as nothing at all:
-- YouTube answers those with HTTP 429 (Batin, 2026-12-24). A dubbed video
-- has some twenty "original" languages, and its English was offered as a
-- translation from Ukrainian, beside the English that is spoken in it
-- (2026-12-25).
--
-- So each automatic track is put in as a small waiting file of our own. Once
-- it is picked, captions/captions.cjs (node) fetches its text, lays it out,
-- translates it on this computer when YouTube won't, and it is shown. The
-- first language of Settings > Subtitles is made ready as a video opens, for
-- who uses subtitles: they are on in Settings, or one was picked since mpv
-- was opened.
-- The app is told by
--   user-data/ghost/captions = {"n": <count>, "name": "Turkish", "instead": "English",
--                               "what": "download" | "refused" | "blocked" | "arrived",
--                               "size": <MB, or minutes until YouTube is asked again>}

local utils = require "mp.utils"
local msg = require "mp.msg"

local WAITING = "NOTE ghost waiting"
local PART = "NOTE ghost part"
local AGAIN = {20, 60, 180}      -- seconds after each refusal
local KEEP_DAYS = 30
local AHEAD = 300                -- seconds made ready before anyone asks

-- Beside the app's other caches. Backslashes, as mpv names an added file:
-- the track is found again by this name.
local dir = (os.getenv("LOCALAPPDATA") or os.getenv("TEMP") or ".") .. "\\TheTakanosu\\Ghost Engine\\cache\\captions"
local home = (debug.getinfo(1, "S").source:match("^@(.*)[/\\]scripts[/\\]") or "."):gsub("/", "\\")
local NODE = "node"
for _, at in ipairs({"\\..\\tools\\node\\node.exe", "\\node.exe"}) do
    if NODE == "node" and utils.file_info(home .. at) then NODE = home .. at end
end
local TOOL = home .. "\\captions\\captions.cjs"

local wanted = {}                -- file -> {source, from, to, name}
local shown = {}                 -- file -> which writing of it mpv has read
local first = nil                -- the file of the first language wanted
local spoken = nil
local file_no = 0                -- counts videos: an answer for the last one is not used
local count = 0
local instead_id = nil           -- the track shown in a refused one's place
local retry, running = nil, nil
local used = false

local function tell(what, name, instead, size)
    count = count + 1
    mp.set_property("user-data/ghost/captions", utils.format_json({
        n = count, what = what, name = name, instead = instead or "", size = size or 0,
    }))
end

local function read(path, bytes)
    local f = io.open(path, "rb")
    if not f then return nil end
    local text = f:read(bytes) or ""
    f:close()
    return text
end

-- "ready", "part" or "waiting"
local function state(path)
    local text = read(path, 64)
    if not text or not text:find("WEBVTT", 1, true) or text:find(WAITING, 1, true) then return "waiting" end
    return text:find(PART, 1, true) and "part" or "ready"
end

local function writing(path)
    local info = utils.file_info(path) or {}
    return (info.size or 0) .. "/" .. (info.mtime or 0)
end

local function tidy()
    local old = os.time() - KEEP_DAYS * 86400
    for _, name in ipairs(utils.readdir(dir, "files") or {}) do
        local info = utils.file_info(dir .. "\\" .. name)
        if info and info.mtime < old then os.remove(dir .. "\\" .. name) end
    end
end

local function make_dir()
    if utils.file_info(dir) then return true end
    mp.command_native({name = "subprocess", playback_only = false, capture_stdout = true, capture_stderr = true,
                       args = {"cmd", "/c", "mkdir", dir}})
    return utils.file_info(dir) ~= nil
end

-- The address inside mpv's edl:// wrapping: %<length>%<address>.
local function address(external)
    local n, rest = external:match("%%(%d+)%%(https?://.*)")
    return n and rest:sub(1, tonumber(n)) or external:match("^https?://.*")
end

local function plain(name)
    return (name:gsub(" %([^()]*%)$", ""))
end

-- "en" of "en-orig", "en-US" and "en"; Chinese keeps its script.
local function base(lang)
    lang = (lang or ""):gsub("%-orig$", "")
    if lang:find("^zh") then return lang end
    return (lang:match("^[^-]+") or ""):gsub("^iw$", "he")
end

local function languages()
    local list = {}
    local said = mp.get_opt("ghost-sub-langs")
    if not said or said == "" then said = "tr,en" end
    for lang in said:gmatch("[^,]+") do list[#list + 1] = lang end
    return list
end

local function tracks(kind)
    local out = {}
    for _, t in ipairs(mp.get_property_native("track-list") or {}) do
        if t.type == kind then out[#out + 1] = t end
    end
    return out
end

local function spoken_language()
    local any
    for _, t in ipairs(tracks("audio")) do
        if t.lang and (t.selected or not any) then any = t.lang end
    end
    return any and base(any)
end

mp.add_hook("on_preloaded", 60, function()
    if not utils.file_info(TOOL) then return end
    local by_hand, heard, offered = {}, {}, {}
    local ours = {}
    for _, t in ipairs(tracks("sub")) do
        local url = address(t["external-filename"] or "")
        if url and url:find("/api/timedtext", 1, true) then
            local lang = base(t.lang)
            local one = {id = t.id, url = url, lang = lang, name = plain(t.title or t.lang or "?")}
            if url:find("[?&]tlang=") then
                offered[lang] = one
                ours[#ours + 1] = one
            elseif url:find("[?&]kind=asr") then
                heard[lang] = heard[lang] or one
                heard[#heard + 1] = one
                ours[#ours + 1] = one
            else
                -- Ours to fetch too: refused, mpv showed nothing and said nothing.
                by_hand[lang] = by_hand[lang] or one
                by_hand[#by_hand + 1] = one
                ours[#ours + 1] = one
            end
        end
    end
    if #ours == 0 or not make_dir() then return end
    -- Without a word on what is spoken: the only one heard, or English.
    spoken = spoken_language()
    if not spoken or not (heard[spoken] or by_hand[spoken]) then
        spoken = #heard == 1 and heard[1].lang or heard.en and "en" or (heard[1] or by_hand[1] or {}).lang
    end
    local source = by_hand[spoken] or heard[spoken] or by_hand[1] or heard[1]

    local add, seen = {}, {}
    local function own(lang)
        if heard[lang] and not seen[lang] then
            seen[lang] = true
            add[#add + 1] = {source = heard[lang].url, from = lang, name = heard[lang].name, lang = lang, how = "auto-generated"}
        end
    end
    local langs = languages()
    for _, lang in ipairs(langs) do
        local b = base(lang)
        if by_hand[b] and not seen["hand " .. b] then
            seen["hand " .. b] = true
            add[#add + 1] = {source = by_hand[b].url, from = b, name = by_hand[b].name, lang = lang, how = "", hand = true}
        end
        if heard[b] then
            own(b)
        elseif offered[b] and not by_hand[b] and not seen[b] and source then
            seen[b] = true
            add[#add + 1] = {source = source.url, from = source.lang, to = lang, name = offered[b].name, lang = lang, how = "auto-translated"}
        end
    end
    own(spoken)
    for _, t in ipairs(ours) do mp.commandv("sub-remove", t.id) end
    for _, t in ipairs(add) do
        local video = t.source:match("[?&]v=([%w_-]+)") or "video"
        local path = (dir .. "\\" .. video .. "." .. t.from .. (t.hand and "-written" or "") .. (t.to and "." .. t.to .. "-3" or "") .. ".vtt"):gsub("[^%w%-_.\\: ]", "")
        if t.to then   -- translated as before (1.8.7): made again, from the text on the disk
            for _, old in ipairs({".vtt", "-2.vtt"}) do
                local before = path:gsub("%-3%.vtt$", old)
                os.remove(before)
                os.remove(before .. ".json")
            end
        end
        if not utils.file_info(path) then
            local f = io.open(path, "wb")
            if f then
                f:write("WEBVTT\n\n" .. WAITING .. "\n\n99:00:00.000 --> 99:00:01.000\n \n")
                f:close()
            end
        end
        wanted[path], shown[path] = t, writing(path)
        t.raw = path:gsub("[^\\]*$", "") .. video .. "." .. t.from:gsub("[^%w-]", "") ..
                    ((t.source:find("[?&]kind=asr")) and "" or "-written") .. ".json3"
        if not first and base(langs[1] or "") == base(t.lang) then first = path end
        mp.commandv("sub-add", path, "auto", t.name .. (t.how ~= "" and " (" .. t.how .. ")" or ""), t.lang)
    end
end)

-- The track with this file, or nil.
local function track_of(path)
    for _, t in ipairs(tracks("sub")) do
        if t["external-filename"] == path then return t end
    end
end

-- Read again from its file, if it is the one shown or its stand-in is. One
-- nobody picked is left alone: added again it has another number, and a menu
-- open at that moment picked the old one, which is nothing.
local function reload(path)
    local track = track_of(path)
    local late = instead_id ~= nil and mp.get_property_native("sid") == instead_id
    if not track or not (track.selected or late) or shown[path] == writing(path) then return false end
    shown[path] = writing(path)
    mp.commandv("sub-remove", track.id)
    mp.commandv("sub-add", path, "select", track.title, track.lang)
    if late then instead_id = nil end
    return late
end

-- What to show meanwhile: the spoken language, if it is one the user reads.
-- Arabic in place of English helped nobody (Batin, 2026-12-25).
local function stand_in(path)
    for _, lang in ipairs(languages()) do
        for _, t in ipairs(tracks("sub")) do
            local file = t["external-filename"] or ""
            if file ~= path and base(t.lang) == base(lang) and not (wanted[file] and wanted[file].to) then return t end
        end
    end
end

local make

local function refused(path, try, minutes)
    local t, now = wanted[path], track_of(path)
    if now and now.selected then
        local shown = not minutes and t.to and stand_in(path)
        instead_id = shown and shown.id or nil
        if shown then mp.set_property_native("sid", shown.id) end
        if minutes then tell("blocked", t.name, nil, minutes)
        else tell("refused", t.name, shown and plain(shown.title or shown.lang or "")) end
    end
    -- Refused as a connection: not asked again before its time.
    local wait = minutes and minutes * 60 + 5 or AGAIN[try]
    if wait then
        if retry then retry:kill() end
        retry = mp.add_timeout(wait, function()
            retry = nil
            -- Another pick, or Off, is an answer of its own.
            local again = track_of(path)
            local late = instead_id ~= nil and mp.get_property_native("sid") == instead_id
            if again and (again.selected or late) and not running then make(path, try + 1) end
        end)
    end
end

local function stop()
    if running then
        running.timer:kill()
        mp.abort_async_command(running.command)
        running = nil
    end
end

-- try: 0 as a video opens, before anyone asked; then 1, 2...
make = function(path, try)
    local t, video = wanted[path], file_no
    if not t then return end
    stop()
    local ahead = try == 0
    local job = path .. ".job"
    local f = io.open(job, "wb")
    if not f then return end
    f:write(utils.format_json({
        source = t.source, from = t.from, to = t.to or "", out = path, at = mp.get_property_number("time-pos") or 0,
        ["until"] = ahead and AHEAD or 0, ["local"] = mp.get_opt("ghost-local-translate") ~= "no", fetch = not ahead,
        raw = t.raw, asked = try == 1,
    }))
    f:close()
    local this = {path = path}
    local saying
    this.timer = mp.add_periodic_timer(0.3, function()
        local now = track_of(path)
        if not now then return end
        local said = read(path .. ".state", 64)
        if said and said ~= saying then
            saying = said
            local mb = said:match("^download (%d+)")
            if mb and now.selected then tell("download", t.name, nil, tonumber(mb)) end
        end
        -- The first lines are there before the last.
        if state(path) == "part" then reload(path) end
    end)
    this.command = mp.command_native_async({name = "subprocess", args = {NODE, TOOL, job}, playback_only = false,
                                            capture_stdout = true, capture_stderr = true}, function(ok, result)
        os.remove(job)
        if running ~= this then return end
        this.timer:kill()
        running = nil
        local code = ok and result and result.status or -1
        msg.info(string.format("%s: %s", t.name, ok and result and (result.stdout or ""):gsub("%s+$", "") or "node did not start"))
        if code ~= 0 and result and (result.stderr or "") ~= "" then msg.warn(result.stderr:sub(1, 400)) end
        if video ~= file_no then return end
        if code == 0 then
            if reload(path) then tell("arrived", t.name) end
            local now = track_of(path)
            if now and now.selected and state(path) ~= "ready" then make(path, 1) end   -- picked meanwhile: the rest
        elseif ahead then
            local now = track_of(path)
            if now and now.selected then make(path, 1) end
        else
            refused(path, try, code == 6 and tonumber((result.stdout or ""):match("blocked (%d+)")) or nil)
        end
    end)
    running = this
end

mp.observe_property("current-tracks/sub/external-filename", "string", function(_, path)
    if not path or not wanted[path] then return end
    used = true
    if state(path) ~= "waiting" then reload(path) end   -- made ready since it was added
    if state(path) == "ready" then return end
    if running and running.path == path then return end
    instead_id = nil
    if retry then
        retry:kill()
        retry = nil
    end
    make(path, 1)
end)

mp.register_event("file-loaded", function()
    local video, path = file_no, first
    if not path or not (used or mp.get_property("slang", "") ~= "") then return end
    mp.add_timeout(2, function()
        if video == file_no and not running and state(path) == "waiting" then make(path, 0) end
    end)
end)

mp.register_event("start-file", function()
    file_no = file_no + 1
    wanted, shown, first, spoken, instead_id = {}, {}, nil, nil, nil
    stop()
    if retry then
        retry:kill()
        retry = nil
    end
end)

mp.add_timeout(20, tidy)
