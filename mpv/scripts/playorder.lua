-- The app's own order for the list playing, put in place in one go.
--
-- ghost-order <JSON array of playlist entry ids> [keep]: those entries, in
-- that order, from the top; any other (added meanwhile) after them. The song
-- playing keeps playing. mpv's own shuffle runs first: it notes each entry's
-- place, which is what playlist-unshuffle goes back to. With "keep" it does
-- not: a list played in the order its page is sorted by is not shuffled.
--
-- ghost-drop <JSON array of ids>: out of the list ("Don't play this song"),
-- except the one playing.
--
-- All of it as one command: mpv sends whoever watches the list the whole of
-- it after every change, and 995 songs moved one by one were 76 MB for the
-- app to read, which stood still for seconds (2026-12-20).
local utils = require 'mp.utils'

local function ids()
    local out = {}
    for i, entry in ipairs(mp.get_property_native("playlist") or {}) do out[i] = entry.id end
    return out
end

mp.register_script_message("ghost-order", function(json, keep)
    local wanted = utils.parse_json(json or "")
    if type(wanted) ~= "table" or #wanted == 0 then return end
    if keep ~= "keep" then mp.commandv("playlist-shuffle") end
    local at = ids()
    local moves = {}
    local place = 1
    for _, id in ipairs(wanted) do
        for from = place, #at do
            if at[from] == id then
                if from ~= place then
                    moves[#moves + 1] = string.format("playlist-move %d %d", from - 1, place - 1)
                    table.insert(at, place, table.remove(at, from))
                end
                place = place + 1
                break
            end
        end
    end
    if #moves > 0 then mp.command(table.concat(moves, ";")) end
end)

mp.register_script_message("ghost-drop", function(json)
    local gone = {}
    for _, id in ipairs(utils.parse_json(json or "") or {}) do gone[id] = true end
    local entries = mp.get_property_native("playlist") or {}
    local removals = {}
    for i = #entries, 1, -1 do
        if gone[entries[i].id] and not entries[i].current then
            removals[#removals + 1] = string.format("playlist-remove %d", i - 1)
        end
    end
    if #removals > 0 then mp.command(table.concat(removals, ";")) end
end)
