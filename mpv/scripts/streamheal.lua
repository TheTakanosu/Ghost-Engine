-- ==========================================
-- GHOST ENGINE - STREAM HEALER
-- ==========================================
-- YouTube sends a video's picture and its sound as two streams. Now and then
-- the picture's connection ends early and mpv takes that for the end of the
-- video: the sound plays on and the picture stays on its last frame (seen on
-- 2026-11-07: the picture "ended" at 18:06 of a 32:21 video, the sound was
-- downloaded to the end).
--
-- The sound's stream does the same after a long pause: the connection
-- YouTube kept open times out, the ten seconds or so already buffered play,
-- then the picture goes on in silence (Batin, 2026-12-05). Both are healed
-- alike, and after a pause of more than ten minutes the streams are asked
-- for again as playing resumes, before the buffer runs out.
--
-- When playback passes the point where a stream stopped, long
-- before the video's end, the buffers are dropped and the same moment is
-- sought: the picture's stream is asked for again and the video goes on
-- from there. At most once every 20 seconds, so a stream that keeps failing
-- does not keep the player seeking.
--
-- Both streams can stop at once: the line drops for a few seconds, mpv gives
-- up and takes that point for the end of the file. From then on every seek
-- past it came back to it, though the line had long been fine again: "+10
-- does something but does not go forward" (Batin, 2026-12-22; made again
-- with a server that hangs up for 4 seconds). So the stop is healed just
-- before it is reached, and a seek past it asks for the streams again.

local mp = require 'mp'
local msg = require 'mp.msg'

local last_heal = -100

local function check()
    if mp.get_property_bool('pause') or mp.get_property_bool('seeking') or
       mp.get_property_bool('user-data/ghost/live') then
        return   -- a stream on air has no end to stop short of
    end
    local vid = mp.get_property('vid')
    if not vid or vid == 'no' then
        return   -- a song as sound only
    end
    local path = mp.get_property('path', '')
    if not (path:find('^https?://') or path:find('^ytdl://')) then
        return   -- a file on disk does not lose its connection
    end
    local duration = mp.get_property_number('duration')
    local pos = mp.get_property_number('time-pos')
    local state = mp.get_property_native('demuxer-cache-state')
    if not duration or not pos or not state or not state['eof'] then
        return
    end
    for _, stream in ipairs(state['ts-per-stream'] or {}) do
        local stop = stream['cache-end']
        local kind = stream['type']
        if (kind == 'video' or kind == 'audio') and stop and stop < duration - 3 and pos > stop - 3 then
            local now = mp.get_time()
            if now - last_heal < 20 then
                return
            end
            last_heal = now
            msg.warn(string.format('%s stream stopped at %.1f of %.1f, playing at %.1f: asking for it again',
                                   kind, stop, duration, pos))
            mp.commandv('drop-buffers')
            mp.commandv('seek', string.format('%.3f', pos), 'absolute+exact')
            return
        end
    end
end

mp.add_periodic_timer(2, check)

-- The second where a stream of what plays stopped short of its end, or nil.
local function short_stop()
    local path = mp.get_property('path', '')
    if mp.get_property_bool('user-data/ghost/live') or
       not (path:find('^https?://') or path:find('^ytdl://')) then
        return nil
    end
    local duration = mp.get_property_number('duration')
    local state = mp.get_property_native('demuxer-cache-state')
    if not duration or not state or not state['eof'] then return nil end
    local first
    for _, stream in ipairs(state['ts-per-stream'] or {}) do
        local stop, kind = stream['cache-end'], stream['type']
        if (kind == 'video' or kind == 'audio') and stop and stop < duration - 3 and (not first or stop < first) then
            first = stop
        end
    end
    return first
end

-- The app says where a seek is to end as it asks mpv for it. mpv's own seek
-- goes first or last, it does not matter: this one ends at the same second.
mp.register_script_message('ghost-seek-to', function(second)
    local want = tonumber(second)
    local stop = want and short_stop()
    if not stop or want < stop - 1 then return end
    msg.warn(string.format('seek to %.1f past %.1f, where the stream stopped: asking for it again', want, stop))
    last_heal = mp.get_time()
    -- Stopped there, mpv paused itself (keep-open), not the viewer.
    local ended = mp.get_property_bool('eof-reached')
    mp.commandv('drop-buffers')
    mp.commandv('seek', string.format('%.3f', want), 'absolute+exact')
    if ended then mp.set_property_bool('pause', false) end
end)

local paused_at = nil
local holding = false   -- paused by the resume below, not by the listener
mp.observe_property('pause', 'bool', function(_, paused)
    if holding then return end
    if paused then
        paused_at = mp.get_time()
        return
    end
    local since = paused_at
    paused_at = nil
    if not since or mp.get_time() - since < 600 then
        return
    end
    -- A stream on air is not healed this way: its HLS segments are each
    -- asked for on their own, so nothing timed out, and dropping the buffers
    -- made the player reread the playlist with the picture still for some
    -- 9 s while the timeline's end ran on: its handle slid back, then it
    -- jumped to what was on air (Batin, 2026-12-07; measured after 11 min
    -- paused). It goes on from where it was paused, "Go live" shown, as
    -- YouTube's does. Only past the hour or so YouTube keeps of it, when
    -- that moment is gone, it is opened again at what is on air.
    if mp.get_property_bool('user-data/ghost/live') then
        if mp.get_time() - since > 45 * 60 then
            msg.info(string.format('resumed a live stream after %.0f s paused: opening it again at what is on air',
                                   mp.get_time() - since))
            mp.commandv('playlist-play-index', 'current')
        end
        return
    end
    local vid = mp.get_property('vid')
    local path = mp.get_property('path', '')
    local pos = mp.get_property_number('time-pos')
    if not vid or vid == 'no' or not pos or mp.get_property_bool('seeking') or
       not (path:find('^https?://') or path:find('^ytdl://')) then
        return
    end
    msg.info(string.format('resumed after %.0f s paused: asking for the streams again at %.1f',
                           mp.get_time() - since, pos))
    last_heal = mp.get_time()
    -- Held paused while the streams are asked for again, then let go: done
    -- while it played, the half second still buffered played, the picture
    -- stopped for a second and went on (Batin, 2026-12-18: "after 20-30
    -- minutes a video stutters as it starts"). Now one short wait, then it
    -- plays straight on.
    holding = true
    mp.set_property_bool('pause', true)
    mp.commandv('drop-buffers')
    mp.commandv('seek', string.format('%.3f', pos), 'absolute+exact')
    local function release()
        mp.unregister_event(release)
        holding = false
        mp.set_property_bool('pause', false)
    end
    mp.register_event('playback-restart', release)
    -- Never left held: if the seek never answers, playing goes on anyway.
    mp.add_timeout(8, function() if holding then release() end end)
end)

-- A video playing in silence (Batin, 2026-12-11: "sometimes the sound goes
-- as a video starts"). Seen in a test of twelve videos one after another:
-- two of them, YouTube refused the sound's address as it was opened, mpv
-- took that for a sound with nothing in it ("audio EOF reached") and played
-- the whole video without it. The same silence follows when the sound's
-- connection ends a few seconds in. So, while a video's picture plays on,
-- its sound is watched: nothing played for two seconds of picture means
-- it is lost, and the video is opened again from the same moment, which
-- asks YouTube for fresh addresses. The refusal is HTTP 403 for every sound
-- track of that answer alike (tried: AAC after Opus was refused too), so
-- another track of it does not help; a new answer did, the sound back
-- 4 s after it was missed. At most three times for one video, so one whose sound
-- is really gone does not keep reopening.

local silent_since = nil      -- time-pos when the sound was last seen missing
local last_apts = nil
local tries = 0
local resume_at = nil

local function heal_sound(pos)
    tries = tries + 1
    msg.warn(string.format('no sound at %.1f: opening the video again from there', pos))
    resume_at = pos
    mp.commandv('playlist-play-index', 'current')
end

local function forget()
    silent_since = nil
    last_apts = nil
end

mp.register_event('start-file', function()
    forget()
    if not resume_at then tries = 0 end
end)
mp.register_event('seek', forget)
mp.register_event('file-loaded', function()
    if resume_at then
        mp.commandv('seek', string.format('%.3f', resume_at), 'absolute')
        resume_at = nil
    end
end)

mp.add_periodic_timer(1, function()
    if tries >= 3 or resume_at then return end
    if mp.get_property_bool('pause') or mp.get_property_bool('seeking') or
       mp.get_property_bool('paused-for-cache') or mp.get_property_bool('user-data/ghost/live') then
        forget()
        return
    end
    local vid, aid = mp.get_property('vid'), mp.get_property('aid')
    if not vid or vid == 'no' or not aid or aid == 'no' then
        forget()
        return   -- a song as sound only, or a video whose sound is turned off
    end
    local path = mp.get_property('path', '')
    if not (path:find('^https?://') or path:find('^ytdl://')) then return end
    local pos = mp.get_property_number('time-pos')
    local duration = mp.get_property_number('duration')
    if not pos or (duration and pos > duration - 5) then return end
    local apts = mp.get_property_number('audio-pts')
    local playing = apts and (not last_apts or math.abs(apts - last_apts) > 0.05)
    last_apts = apts
    if playing then
        silent_since = nil
        return
    end
    if not silent_since then
        silent_since = pos
    elseif pos - silent_since >= 2 then
        silent_since = nil
        heal_sound(pos)
    end
end)

-- At its very start a video is not let play on in silence for those two
-- seconds (Batin: "better two seconds more of loading, then picture and
-- sound together"): no sound in the first 0.6 s of picture, and it is held
-- and opened again from where it began.
local began_at = nil
mp.register_event('start-file', function() began_at = nil end)
mp.register_event('playback-restart', function()
    if began_at then return end
    began_at = mp.get_property_number('time-pos') or 0
    local id = mp.get_property_number('playlist-playing-pos')
    local function look(left)
        if not began_at or mp.get_property_number('playlist-playing-pos') ~= id or resume_at or tries >= 3 then return end
        if mp.get_property_bool('pause') or mp.get_property_bool('seeking') or mp.get_property_bool('user-data/ghost/live')
           or mp.get_property_number('audio-pts') then return end
        local vid, aid = mp.get_property('vid'), mp.get_property('aid')
        local path = mp.get_property('path', '')
        local pos = mp.get_property_number('time-pos')
        if not vid or vid == 'no' or not aid or aid == 'no' or not pos
           or not (path:find('^https?://') or path:find('^ytdl://')) then return end
        if pos - began_at >= 0.6 then
            heal_sound(math.max(0, began_at))
        elseif left > 0 then
            mp.add_timeout(0.2, function() look(left - 1) end)
        end
    end
    mp.add_timeout(0.3, function() look(15) end)
end)


-- A file that "ends" long before its end: YouTube refused its streams (HTTP
-- 403) and mpv took that for the end, then played the next entry. "Switch
-- to video" on a song went on to the song under it (Batin, 2026-12-18,
-- ghost-mpv.log: 403 on both streams, "finished playback, success", the
-- next entry). The same entry is opened again, from where it was, which
-- asks YouTube for fresh addresses; twice at most for one entry.
local seen_pos, seen_dur, seen_path = nil, nil, nil
local early_tries = {}

local function note_place()
    local pos = mp.get_property_number('time-pos')
    if pos then
        seen_pos = pos
        seen_dur = mp.get_property_number('duration') or seen_dur
        seen_path = mp.get_property('path') or seen_path
    end
end

mp.register_event('start-file', function()
    seen_pos, seen_dur, seen_path = nil, nil, nil
end)
mp.register_event('file-loaded', note_place)
mp.register_event('playback-restart', note_place)
mp.add_periodic_timer(0.5, note_place)

mp.register_event('end-file', function(event)
    if event.reason ~= 'eof' or not event.playlist_entry_id then return end
    if mp.get_property_bool('user-data/ghost/live') then return end
    local pos, dur, path = seen_pos, seen_dur, seen_path or ''
    if not pos or not dur or dur < 30 or pos >= dur - 5 then return end
    if not (path:find('^https?://') or path:find('^ytdl://')) then return end
    local id = event.playlist_entry_id
    local tried = early_tries[id] or 0
    if tried >= 2 then return end
    for index, entry in ipairs(mp.get_property_native('playlist', {})) do
        if entry.id == id then
            early_tries[id] = tried + 1
            msg.warn(string.format('ended at %.1f of %.1f, long before its end: opening it again from there (%d/2)',
                                   pos, dur, tried + 1))
            resume_at = math.max(0, pos - 1)
            mp.commandv('playlist-play-index', tostring(index - 1))
            return
        end
    end
end)

-- The refusal itself (Batin, 2026-12-19: "the video began and for TEN
-- seconds it had no sound"). About one answer in eight from YouTube comes
-- with addresses that are refused from the first moment (HTTP 403), picture
-- and sound alike, and stay refused however long one waits; the next answer
-- is fine (measured: 3 of 24). The sound watch above did bring it back, but
-- only after two silent seconds, a second of timers and a whole new opening.
-- mpv logs the refusal as it happens, mostly before the first picture: the
-- video is opened again right then, from where it was going to start.
-- Songs as sound fail outright instead, and ghost.lua tries those again.
local refused_tries, refused_at = 0, -100
local wanted_start = nil     -- the second this file was asked to begin at
local refused_seen = -100    -- when a 403 was last logged
local loaded = false         -- this file is open: one that never opened is ghost.lua's to retry
local bare_refusal = false   -- a 403 that did not say which address it was

mp.add_hook('on_load', 5, function()
    if resume_at then return end   -- opened again by us: its place is kept
    wanted_start = tonumber(mp.get_property('start', '') or '')
end)

mp.register_event('start-file', function() loaded = false end)
mp.register_event('end-file', function() loaded = false end)

local function playing_video()
    local vid = mp.get_property('vid')
    local path = mp.get_property('path', '')
    return vid and vid ~= 'no' and not mp.get_property_bool('user-data/ghost/live')
        and (path:find('^https?://') or path:find('^ytdl://'))
end

local function heal_refusal()
    if resume_at or not loaded or not playing_video() then return end
    local now = mp.get_time()
    -- Well past the last one: a new trouble (a long video's addresses run
    -- out after some six hours), with tries of its own.
    if now - refused_at > 120 then refused_tries = 0 end
    if refused_tries >= 4 then return end
    refused_tries, refused_at = refused_tries + 1, now
    local pos = mp.get_property_number('time-pos') or 0
    if pos < 1 and wanted_start and wanted_start > pos then pos = wanted_start end
    msg.warn(string.format('YouTube refused this answer\'s addresses (403): asking for new ones, from %.1f (%d/4)',
                           pos, refused_tries))
    resume_at = math.max(0, pos)
    last_heal = now
    mp.commandv('playlist-play-index', 'current')
end

-- A refusal that named no address can be a subtitle's: only when a stream
-- of the video did stop short is it the video's.
local function stopped_short()
    local duration = mp.get_property_number('duration')
    local state = mp.get_property_native('demuxer-cache-state')
    if not duration or not state or not state['eof'] then return false end
    for _, stream in ipairs(state['ts-per-stream'] or {}) do
        local kind, stop = stream['type'], stream['cache-end']
        if (kind == 'video' or kind == 'audio') and (not stop or stop < duration - 3) then return true end
    end
    return false
end

-- The refused address is one of the file playing now: mpv may have gone on
-- to the next entry by the time its message gets here, and that one is not
-- to be opened again for it.
local refused_ei = nil
local function of_this_file()
    if not refused_ei then return false end
    return (mp.get_property('stream-open-filename', '')):find(refused_ei, 1, true) ~= nil
end

-- Refused as the file opened (the sound alone, the picture being fine).
mp.register_event('file-loaded', function()
    loaded = true
    if mp.get_time() - refused_seen < 5 and of_this_file() then heal_refusal() end
end)

mp.enable_messages('error')
mp.register_event('log-message', function(e)
    local text = e.text or ''
    if text:find('Failed to open https://[^/]*googlevideo%.com/videoplayback') then
        bare_refusal = false
        refused_ei = text:match('[?&]ei=([^&]+)') or text:match('/ei/([^/]+)')
        if mp.get_time() - refused_seen < 2 and of_this_file() then heal_refusal() end
    elseif text:find('HTTP error 403', 1, true) then
        refused_seen = mp.get_time()
        bare_refusal = true
        mp.add_timeout(0.5, function()
            if not bare_refusal then return end
            bare_refusal = false
            if stopped_short() then heal_refusal() end
        end)
    end
end)
