-- YouTube's machine-translated captions. YouTube often refuses them (HTTP
-- 429) while it gives the video's own captions: mpv then kept the track
-- selected with nothing on screen and nobody was told (Batin, 2026-12-24).
--
-- Each translated track is put in as a small waiting file of our own. Once
-- it is picked its text is fetched here: it is kept on disk and shown, or,
-- refused, the video's own language is shown instead and the translation is
-- asked for a few more times, further and further apart. The app is told by
--   user-data/ghost/captions = {"n": <count>, "what": "refused" | "arrived",
--                               "name": "Turkish", "instead": "English"}

local utils = require "mp.utils"
local msg = require "mp.msg"

local CURL = {"curl"}
local WAITING = "NOTE ghost waiting"
local AGAIN = {20, 60, 180}      -- seconds after each refusal
local KEEP_DAYS = 30

-- Beside the app's other caches. Backslashes, as mpv names an added file:
-- the track is found again by this name.
local dir = (os.getenv("LOCALAPPDATA") or os.getenv("TEMP") or ".") .. "\\TheTakanosu\\Ghost Engine\\cache\\captions"
local wanted = {}                -- file -> {url, name, lang}
local file_no = 0                -- counts videos: an answer for the last one is not used
local count = 0
local instead_id = nil           -- the track shown in a refused one's place
local retry = nil
local fetching = {}              -- file -> true while asked for

local function tell(what, name, instead)
    count = count + 1
    mp.set_property("user-data/ghost/captions", utils.format_json({
        n = count, what = what, name = name, instead = instead or "",
    }))
end

local function head(path)
    local f = io.open(path, "rb")
    if not f then return nil end
    local text = f:read(64) or ""
    f:close()
    return text
end

local function ready(path)
    local text = head(path)
    return text ~= nil and text:find("WEBVTT", 1, true) ~= nil and not text:find(WAITING, 1, true)
end

local function tidy()
    local old = os.time() - KEEP_DAYS * 86400
    for _, name in ipairs(utils.readdir(dir, "files") or {}) do
        local path = dir .. "\\" .. name
        local info = name:find("%.vtt$") and utils.file_info(path)
        if info and info.mtime < old then os.remove(path) end
    end
end

-- The address inside mpv's edl:// wrapping: %<length>%<address>.
local function address(external)
    local n, rest = external:match("%%(%d+)%%(https?://.*)")
    return n and rest:sub(1, tonumber(n)) or external:match("^https?://.*")
end

local function plain(name)
    return (name:gsub(" %(auto%-translated%)$", ""):gsub(" %(Original%)$", ""))
end

local function make_dir()
    if utils.file_info(dir) then return true end
    mp.command_native({name = "subprocess", playback_only = false, capture_stdout = true, capture_stderr = true,
                       args = {"cmd", "/c", "mkdir", dir}})
    return utils.file_info(dir) ~= nil
end

mp.add_hook("on_preloaded", 60, function()
    local translated = {}
    for _, t in ipairs(mp.get_property_native("track-list") or {}) do
        local url = t.type == "sub" and address(t["external-filename"] or "")
        if url and url:find("/api/timedtext", 1, true) and url:find("[?&]tlang=") then
            translated[#translated + 1] = {id = t.id, url = url, name = t.title or t.lang or "?", lang = t.lang or ""}
        end
    end
    if #translated == 0 or not make_dir() then return end
    for _, t in ipairs(translated) do
        local video = t.url:match("[?&]v=([%w_-]+)") or "video"
        local path = dir .. "\\" .. video .. "." .. t.lang:gsub("[^%w-]", "") .. ".vtt"
        if not ready(path) then
            local f = io.open(path, "wb")
            if not f then return end
            f:write("WEBVTT\n\n" .. WAITING .. "\n\n99:00:00.000 --> 99:00:01.000\n \n")
            f:close()
        end
        wanted[path] = t
        mp.commandv("sub-remove", t.id)
        mp.commandv("sub-add", path, "auto", plain(t.name) .. " (auto-translated)", t.lang)
    end
end)

-- The track with this file, or nil.
local function track_of(path)
    for _, t in ipairs(mp.get_property_native("track-list") or {}) do
        if t.type == "sub" and t["external-filename"] == path then return t end
    end
end

-- The video's own captions: the spoken language's first.
local function own()
    local other
    for _, t in ipairs(mp.get_property_native("track-list") or {}) do
        if t.type == "sub" and not wanted[t["external-filename"] or ""] then
            if (t.lang or ""):find("%-orig$") then return t end
            other = other or t
        end
    end
    return other
end

local ask

local function refused(path, try)
    local t, now = wanted[path], track_of(path)
    if now and now.selected then
        local shown = own()
        instead_id = shown and shown.id or false
        mp.set_property_native("sid", shown and shown.id or "no")
        tell("refused", plain(t.name), shown and plain(shown.title or shown.lang or ""))
    end
    if AGAIN[try] then
        if retry then retry:kill() end
        retry = mp.add_timeout(AGAIN[try], function()
            retry = nil
            -- Only while what was put in its place is still what is shown:
            -- another pick, or Off, is an answer of its own.
            local sid = mp.get_property_native("sid")
            if instead_id == nil or sid ~= instead_id then return end
            ask(path, try + 1)
        end)
    end
end

ask = function(path, try)
    local t, video = wanted[path], file_no
    if not t or fetching[path] then return end
    fetching[path] = true
    local part = path .. ".part"
    local args = {}
    for _, a in ipairs(CURL) do args[#args + 1] = a end
    for _, a in ipairs({"-s", "-L", "--compressed", "--max-time", "15", "-o", part, "-w", "%{http_code}"}) do
        args[#args + 1] = a
    end
    local proxy = mp.get_property("http-proxy", "")
    if proxy ~= "" then
        args[#args + 1] = "--proxy"
        args[#args + 1] = proxy
    end
    args[#args + 1] = t.url
    mp.command_native_async({name = "subprocess", args = args, playback_only = false,
                             capture_stdout = true, capture_stderr = true}, function(ok, result)
        fetching[path] = nil
        local code = ok and result and result.stdout or ""
        local good = code == "200" and ready(part)
        if good then
            os.remove(path)
            good = os.rename(part, path)
        else
            os.remove(part)
        end
        msg.info(string.format("%s: %s (%d)", t.name, good and "here" or "refused, HTTP " .. code, try))
        if video ~= file_no then return end
        if not good then return refused(path, try) end
        local track = track_of(path)
        if not track then return end
        -- Still wanted: it is the one picked, or its stand-in is on.
        local sid = mp.get_property_native("sid")
        local late = instead_id ~= nil and sid == instead_id
        local show = track.selected or late
        mp.commandv("sub-remove", track.id)
        mp.commandv("sub-add", path, show and "select" or "auto", track.title, track.lang)
        instead_id = nil
        if late then tell("arrived", plain(t.name)) end
    end)
end

mp.observe_property("current-tracks/sub/external-filename", "string", function(_, path)
    if path and wanted[path] and not ready(path) then
        instead_id = nil
        if retry then
            retry:kill()
            retry = nil
        end
        ask(path, 1)
    end
end)

mp.register_event("start-file", function()
    file_no = file_no + 1
    wanted, instead_id = {}, nil
    if retry then
        retry:kill()
        retry = nil
    end
end)

mp.add_timeout(20, tidy)
