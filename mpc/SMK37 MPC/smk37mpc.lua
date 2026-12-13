-----------------------------------------------------------------------------------------------
-- smk37mpc.lua
-- Controls the MPC from the SMK-37 and sends state back to its screen and pads.
-- What the keyboard sends: docs/controller-midi.md. Replies: docs/mpc-protocol.md.
-----------------------------------------------------------------------------------------------

local deviceName = "smk37mpc";   -- Must match the file name; also the listener id.
local outPort = 0;

local TICK_MS = 50;
local PING_TICKS = 20;           -- 1 s; the keyboard leaves the MPC screen after 5 s of silence
local REFRESH_TICKS = 60;        -- repeat everything every 3 s in case a frame was lost
local MODE_TICKS = 10;            -- quiet time after SEQ before the pads change
local SETTLE_TICKS = 6;          -- ignore Q-Link changes caused by switching tracks

local PING, TRACK, PARAM, MIXER, TRANSPORT, PADS, NOTICE, KNOB, BYE = 0, 1, 2, 3, 4, 5, 6, 7, 127;

-- What the keyboard sends (channels counted from 0).
local chKeys, chPads, chButtons = 0, 9, 15;
-- Buttons: CC 20 + button number on channel 16.
local ccPrev, ccNext, ccPlay, ccStop, ccRec = 22, 23, 32, 33, 34;
local ccPadMode, ccPlayStart, ccOverdub = 35, 36, 37;
local ccGlobe = 30;
local ccToPads = 68;  -- a pad bank was picked on the keyboard
local ccTrack = 60;   -- GLOBE + PRE 1-8: 60..67
-- Pads of the keyboard's control page: lower row, then upper row.
local ctPlayStart, ctStop, ctOverdub, ctBack, ctForward, ctLeft, ctRight, ctUndo = 40, 41, 42, 43, 44, 45, 46, 47;
local ctPlay, ctLayout, ctRec, ctMetronome, ctLoop, ctStopClips, ctTap, ctRedo = 48, 49, 50, 51, 52, 53, 54, 55;
local ccEncoder, encoders, ccFader = 70, 16, 20;
local padNote, padCount = 36, 64;
local modePads, modeClips, modeMute, modeArm, modeSolo, modeStop, modeScenes = 0, 1, 2, 3, 4, 5, 6;
-- The order SEQ goes through them.
local modeOrder = { modePads, modeClips, modeScenes, modeMute, modeSolo, modeArm, modeStop };
local modeNames = { [0] = "MPC Pads", [1] = "Clips", [2] = "Track Mute", [3] = "Rec Arm", [4] = "Track Solo", [5] = "Clip Stop", [6] = "Scenes" };
local stateStopped = 2;          -- clipProperties State: below this the slot is empty

local ticks = 0;
local sent = {};                 -- [type] = last data sent
local qlinkSlot = nil;           -- Q-Link shown on the keyboard
local qlinkSeen = {};            -- [index] = last "name \0 value"
local settle = SETTLE_TICKS;
local qlinkColumns, qlinkToggled = false, nil;
local globeHeld = false;
local followRow = 0;             -- our clip rows below the top of the MPC's window
local boundQLinks = {};
local padMode = modePads;
local returnMode;               -- the mode a pad bank switch left, for SEQ to restore
local padBankNext = 0;           -- bank whose colours are read next
local sentPads = {};             -- [bank] = last colour data
local watched = {};              -- track, loop and metronome as last seen
local sceneFirst = 0;            -- top scene of the scenes window
local knobSent, knobNext = {}, 0;   -- what the keyboard's knob help was last told
local knobLogged = false;
local windowShape;               -- mode the clip window is set up for, nil: closed
local wantedMode, wantedTick;    -- pad mode SEQ picked, not applied yet
local faderLast = {};            -- [track] = last position, for soft takeover
local faderHeld = {};            -- [track] = true once the fader reached the volume
local lastTap = nil;             -- time of the previous tap tempo hit

local function log(message)
    print("[SMK37 MPC] " .. tostring(message));
end

-- Value of an API property, or the fallback where this MPC version lacks it.
local function read(fallback, get)
    local ok, value = pcall(get);
    if ok and value ~= nil then return value; end
    return fallback;
end

-- Printable ASCII, one "?" per other character, at most `limit` bytes.
local function ascii(value, limit)
    local s = tostring(value or "");
    s = s:gsub("[\194-\244][\128-\191]*", "?"):gsub("[^\32-\126]", "?");
    return s:sub(1, limit);
end

local function send(kind, data)
    smk37mpc.midiOut.SendMIDISysex(string.char(0x7D, 0x4D, 0x50, 1, kind) .. (data or ""), outPort);
end

local function seven(n)
    return math.max(0, math.min(127, math.floor(n)));
end

-- Two large lines the keyboard shows for 5 s, on one of these backgrounds.
local white, cyan, yellow, red, blue, green = 0, 1, 2, 3, 4, 5;
local function notice(colour, top, bottom)
    send(NOTICE, string.char(colour) .. ascii(top, 12) .. "\0" .. ascii(bottom or "", 12));
end

local function trackData()
    local t = mpc.tracks.currentTrack;
    local number = read(0, function() return t.Index.value + 1; end);
    local argb = read(0x808080, function() return t.Colour.value; end);
    return string.char(number % 128, seven(number // 128),
                       seven(((argb >> 16) & 255) // 2),
                       seven(((argb >> 8) & 255) // 2),
                       seven((argb & 255) // 2), 0)
        .. ascii(read("", function() return t.Name.value; end), 20);
end

local function volumeText()
    local db = read(nil, function() return mpc.tracks.currentTrack.VolumeDB.value; end);
    if type(db) ~= "number" then return ""; end
    if db <= -99.9 then return "-INF"; end
    return string.format(db > 0 and "+%.1f dB" or "%.1f dB", db);
end

local function mixerData()
    local t = mpc.tracks.currentTrack;
    local kind = read("", function() return t.Type.value; end);
    local preset = kind;
    if kind == "Plugin" then
        preset = read(kind, function() return t.PluginPresetName.value; end);
    end
    return ascii(volumeText(), 8) .. "\0" .. ascii(preset, 20);
end

local function transportData()
    local s = mpc.sequencer;
    local flags = 0;
    if read(false, function() return s.Playing.value; end) == true then flags = flags | 1; end
    if read(0, function() return s.RecordState.value; end) ~= 0 then flags = flags | 2; end
    if read(0, function() return s.OverdubState.value; end) ~= 0 then flags = flags | 4; end
    if read(false, function() return s.Loop.value; end) == true then flags = flags | 8; end
    local bpm = math.floor(read(0, function() return mpc.project.BPM.value; end) * 10 + 0.5);
    -- Time Correct in 24 PPQN ticks (the MPC counts 960 to a quarter); note repeat
    -- and the arpeggiator follow it. Off reads as less than one tick: 0.
    local tc = math.floor(read(0, function() return s.GetTCPeriod(); end) / 40);
    return string.char(flags, bpm % 128, seven(bpm // 128), seven(tc));
end

local function qlinkText(qlink)
    local name = ascii(read("", function() return qlink.TargetName.value; end), 20);
    local value = ascii(read("", function() return qlink.ValueString.value; end), 12);
    return name .. "\0" .. value;
end

-- Follow the Q-Link that changed last. Right after a track switch every Q-Link
-- changes at once, so those changes only update the reference values.
local function paramData()
    local count = read(0, function() return mpc.controlSurface.qlinks.GetNumQLinks(); end);
    local changes, last = 0, nil;
    for index = 0, count - 1 do
        local qlink = boundQLinks[index] or read(nil, function() return mpc.controlSurface.qlinks[index]; end);
        if qlink then
            boundQLinks[index] = qlink;
            local now = qlinkText(qlink);
            if qlinkSeen[index] ~= now then
                -- The playhead moves by itself during playback.
                if qlinkSeen[index] ~= nil and now:upper():sub(1, 9) ~= "PLAYHEAD\0" then
                    changes, last = changes + 1, index;
                end
                qlinkSeen[index] = now;
            end
        end
    end
    -- Several at once means a project or page change, not a turned knob.
    if settle == 0 and changes == 1 then qlinkSlot = last; end
    if qlinkSlot == nil or qlinkSeen[qlinkSlot] == nil then return "\0\0"; end
    return string.char(seven(qlinkSlot)) .. qlinkSeen[qlinkSlot];
end

local function update(kind, data, force)
    if force or sent[kind] ~= data then
        sent[kind] = data;
        send(kind, data);
        return true;
    end
    return false;
end

local followTrack; -- defined with the clip pads below

local function onTrackChanged()
    settle = SETTLE_TICKS;
    qlinkSlot = nil;
    followTrack();
end

------------------------------------------- PADS ----------------------------------------------

local function aperture()
    return smk37mpc.clipMatrixAperture;
end

local function clipsAvailable()
    return read(false, function() return mpc.features.UseClipWorkflow.value; end) == true;
end

local function trackCount()
    return read(0, function() return mpc.tracks.normalTracks.Count.value; end);
end

-- Clips mode shows two scenes of eight tracks, laid out as on the MPC: the upper
-- pad row is the upper scene, left to right are tracks.
function followTrack()
    if padMode ~= modeClips then return; end
    pcall(function()
        aperture().ActiveMatrix.value = "Normal";
        aperture().MoveToColumn(mpc.tracks.currentTrack.Index.value // 8 * 8);
    end);
end

-- The MPC has crashed (SEGV) while this window was being reopened on every mode
-- change. So it is opened once, stays open in the other modes, and is only
-- reshaped between clips and scenes.
local function windowStep(name, call)
    log("window: " .. name);
    local ok, err = pcall(call);
    if not ok then log("window " .. name .. " failed: " .. tostring(err)); end
end

local function showClipWindow(mode)
    if mode ~= modeClips and mode ~= modeScenes then return; end
    if mode == windowShape then return; end
    local first, scenes = windowShape == nil, mode == modeScenes;
    windowShape, followRow = mode, 0;
    if first then
        windowStep("columns", function() aperture().SetColumns(8); end);
        windowStep("label", function() aperture().SetLabel("SMK-37"); end);
    end
    windowStep("rows", function() aperture().SetRows(scenes and 16 or 2); end);
    windowStep("offset", function() aperture().SetFollowOffsetY(0); end);
    windowStep("follow", function() aperture().SetFollowsTUI(not scenes); end);
    if scenes then
        windowStep("matrix", function() aperture().ActiveMatrix.value = "Normal"; end);
        windowStep("column", function() aperture().MoveToColumn(0); end);
        windowStep("row", function() aperture().MoveToRow(sceneFirst); end);
    end
    if first then windowStep("show", function() aperture().Show(); end); end
end

local function hideClipWindow()
    if windowShape == nil then return; end
    windowShape = nil;
    windowStep("hide", function() aperture().Hide(); end);
end

-- Pads count from the lower left; aperture rows count from the top.
local function cellOfPad(pad)
    return pad % 8, pad < 8 and 1 or 0;
end

-- The keyboard's LEDs take 7 bits per channel.
local function rgb(argb, divide)
    return string.char(((argb >> 16) & 255) // 2 // divide,
                       ((argb >> 8) & 255) // 2 // divide,
                       (argb & 255) // 2 // divide);
end

-- Scenes are read from the left pad of the upper row, then the lower row.
local function sceneRow(pad)
    return (pad + 8) % 16;
end

local function sceneColour(pad)
    return read("\0\0\0", function()
        return rgb(aperture().sceneProperties[sceneRow(pad)].Colour.value, 1);
    end);
end

local function mpcPadColour(index)
    local colour = read(nil, function() return mpc.controlSurface.pads.virtual[index].Colour.value; end);
    if colour == nil and read(-1, function() return mpc.controlSurface.pads.CurrentBank.value; end) == index // 16 then
        colour = read(nil, function() return mpc.controlSurface.pads[index % 16].Colour.value; end);
    end
    return rgb(colour or 0, 1);
end

local function clipColour(pad)
    local column, row = cellOfPad(pad);
    return read("\0\0\0", function()
        local cell = aperture().clipProperties[column][row];
        local state = cell.State.value;
        if state < stateStopped then
            return rgb(cell.Selected.value and 0xFFFFFF or 0, 4);
        elseif state >= 6 then
            return rgb(0xFF0000, 1);
        elseif state > stateStopped then
            return rgb(0x00FF00, 1);
        end
        return rgb(cell.Colour.value, 2);
    end);
end

-- Red, green, blue as sent: a muted track and a track not soloed, at half the
-- brightness of the others. Much lower values hardly show on the pads.
local paleMute, paleSolo = "\64\48\0", "\0\20\64";

-- As on the Launchpad: one colour per mode, pale where it is off. A muted track
-- is the pale one in mute mode.
local function trackColour(index)
    if index >= trackCount() then return "\0\0\0"; end
    if padMode == modeStop then return rgb(0x00FF00, 1); end
    return read("\0\0\0", function()
        local t = mpc.tracks.normalTracks[index];
        if padMode == modeMute then
            if t.Mute.value then return paleMute; end
            return rgb(0xFFC000, 1);
        end
        if padMode == modeSolo then
            if t.Solo.value then return rgb(0x0050FF, 1); end
            return paleSolo;
        end
        return rgb(0xFF0000, t.RecArm.value and 1 or 10);
    end);
end

local function stopTrack(index)
    local ok, err = pcall(function() mpc.clipMatrix.StopClipsOnTrack(index); end);
    if not ok then
        -- Fall back to the script's own window, which reaches the tracks it covers.
        ok, err = pcall(function()
            local a = aperture();
            a.StopClipsOnTrack(index - a.ToGlobalColumn(0));
        end);
    end
    if not ok then log("stop clips failed: " .. tostring(err)); end
end

-- One message per tick: a bank of MPC pads in turn, or the 16 pads of the other modes.
local function updatePads(force)
    local bank, colours = 127, {};
    if padMode == modePads then
        bank = padBankNext;
        padBankNext = (padBankNext + 1) % (padCount // 16);
    end
    for i = 0, 15 do
        if padMode == modePads then
            colours[#colours + 1] = mpcPadColour(bank * 16 + i);
        elseif padMode == modeClips then
            colours[#colours + 1] = clipColour(i);
        elseif padMode == modeScenes then
            colours[#colours + 1] = sceneColour(i);
        else
            colours[#colours + 1] = trackColour(i);
        end
    end
    local data = string.char(bank, padMode) .. table.concat(colours);
    if force or sentPads[bank] ~= data then
        sentPads[bank] = data;
        send(PADS, data);
    end
end

local function mapMpcPads(add)
    for index = 0, padCount - 1 do
        local note = padNote + index;
        if add then
            local ok = pcall(smk37mpc.mappings.pads.AddNoteToVirtualPad, chPads, note, index);
            if not ok and index < 16 then
                pcall(smk37mpc.mappings.pads.AddNoteToMpcPad, chPads, note, index);
            end
        else
            pcall(smk37mpc.mappings.pads.RemoveNoteToVirtualPad, chPads, note);
            pcall(smk37mpc.mappings.pads.RemoveNoteToMpcPad, chPads, note);
        end
    end
end

local function mapScriptPads(add)
    for index = 0, padCount - 1 do
        if add then
            pcall(smk37mpc.mappings.script.AddNoteToScript, chPads, padNote + index);
        else
            pcall(smk37mpc.mappings.script.RemoveNoteToScript, chPads, padNote + index);
        end
    end
end

local function setPadMode(mode)
    -- All other modes share one mapping: remap only to or from the MPC pads.
    local remap = (padMode == modePads) ~= (mode == modePads);
    -- The MPC has crashed while changing modes: log each step to see where.
    if remap then
        log("step: unmap pads");
        if padMode == modePads then mapMpcPads(false); else mapScriptPads(false); end
    end
    padMode, padBankNext, sentPads = mode, 0, {};
    log("step: clip window");
    showClipWindow(mode);
    if remap then
        log("step: map pads");
        if padMode == modePads then mapMpcPads(true); else mapScriptPads(true); end
    end
    log("step: follow track");
    followTrack();
    log("step: done");
end

local modeTitles = {
    [modePads] = { white, "MPC", "PADS" }, [modeClips] = { cyan, "CLIPS" },
    [modeMute] = { yellow, "TRACK", "MUTE" }, [modeSolo] = { blue, "TRACK", "SOLO" },
    [modeArm] = { red, "REC", "ARM" }, [modeStop] = { green, "CLIP", "STOP" },
    [modeScenes] = { white, "LAUNCH", "SCENES" },
};

-- SEQ only picks a mode; it takes effect once the presses stop, so that a burst
-- of them does not remap the pads over and over (the MPC has crashed on it).
local function cyclePadMode(step)
    if returnMode then
        wantedMode, wantedTick, returnMode = returnMode, ticks, nil;
        notice(table.unpack(modeTitles[wantedMode]));
        return;
    end
    local at, mode = 1, nil;
    for i, m in ipairs(modeOrder) do
        if m == (wantedMode or padMode) then at = i; end
    end
    repeat
        at = (at - 1 + step) % #modeOrder + 1;
        mode = modeOrder[at];
    until (mode ~= modeClips and mode ~= modeStop and mode ~= modeScenes) or clipsAvailable();
    wantedMode, wantedTick = mode, ticks;
    notice(table.unpack(modeTitles[mode]));
end

local function toPads()
    local mode = wantedMode or padMode;
    if mode ~= modePads then
        returnMode, wantedMode, wantedTick = mode, modePads, ticks;
    end
end

local function applyPadMode()
    if not wantedMode or ticks - wantedTick < MODE_TICKS then return; end
    local mode = wantedMode;
    wantedMode = nil;
    if mode == padMode then return; end
    log("pad mode: " .. modeNames[mode]);
    setPadMode(mode);
    pcall(function() mpc.ui.ShowTUIFeedback("SMK37 pads: " .. modeNames[mode]); end);
end

local function hitPad(note)
    local row = (note - padNote) % 16;
    if padMode == modeScenes then
        local scene = sceneRow(row);
        local ok, err = pcall(function() aperture().TriggerRow(scene); end);
        if not ok then return log("scene launch failed: " .. tostring(err)); end
        local name = read("", function() return aperture().sceneProperties[scene].Name.value; end);
        return notice(white, "SCENE " .. (sceneFirst + scene + 1), name);
    end
    if padMode == modeClips then
        local column, scene = cellOfPad(row);
        pcall(function()
            aperture().SelectClip(column, scene);
            aperture().TriggerClip(column, scene);
        end);
    elseif row < trackCount() then
        local name = "TRACK " .. (row + 1);
        if padMode == modeStop then
            stopTrack(row);
            return notice(green, name, "STOP");
        end
        pcall(function()
            local t = mpc.tracks.normalTracks[row];
            if padMode == modeMute then
                local on = not t.Mute.value;
                t.Mute.value = on;
                notice(yellow, name, on and "MUTE ON" or "MUTE OFF");
            elseif padMode == modeSolo then
                local on = not t.Solo.value;
                t.Solo.value = on;
                notice(blue, name, on and "SOLO ON" or "SOLO OFF");
            else
                local on = not t.RecArm.value;
                t.RecArm.value = on;
                notice(red, name, on and "ARM ON" or "ARM OFF");
            end
        end);
    end
end

--------------------------------------- KNOBS AND FADERS --------------------------------------

-- Q-Links are numbered along the rows from the bottom left on every screen, but the
-- MPC's own four knobs take a row on some screens and a column on others, and it
-- does not tell scripts which. A pad switches: in rows, knobs 1-4 are the bottom
-- row and 5-8 the row above; in columns, knobs 1-4 go down the left column and
-- 5-8 down the next one.
local function qlinkForKnob(knob)
    if qlinkColumns then return (3 - knob % 4) * 4 + knob // 4; end
    return knob;
end

local function mapKnobs(add)
    for knob = 0, encoders - 1 do
        pcall(smk37mpc.mappings.controlSurface.qlinks.RemoveInfiniteCCToQLink, chKeys, ccEncoder + knob);
        if add then
            pcall(smk37mpc.mappings.controlSurface.qlinks.AddInfiniteCCToQLink,
                  chKeys, ccEncoder + knob, qlinkForKnob(knob));
        end
    end
end

-- The keyboard sends this pad twice on one press.
local function toggleQlinkLayout()
    local now = smk37mpc.timer.Now();
    if qlinkToggled and now - qlinkToggled < 300 then return; end
    qlinkToggled = now;
    qlinkColumns = not qlinkColumns;
    mapKnobs(true);
    notice(white, "Q-LINKS", qlinkColumns and "COLUMNS" or "ROWS");
    log("Q-Links in " .. (qlinkColumns and "columns" or "rows"));
    pcall(function() mpc.ui.ShowTUIFeedback("SMK37 Q-Links: " .. (qlinkColumns and "columns" or "rows")); end);
end

-- A fader takes over a track's volume once it has reached or crossed it, so
-- the level never jumps.
local function moveFader(index, value)
    if index >= trackCount() then return; end
    pcall(function()
        local volume = mpc.tracks.normalTracks[index].Volume;
        local position, current, before = value / 127, volume.value, faderLast[index];
        faderLast[index] = position;
        if not faderHeld[index] then
            local crossed = before and (before - current) * (position - current) <= 0;
            if not crossed and math.abs(position - current) > 0.04 then return; end
            faderHeld[index] = true;
        end
        volume.value = position;
    end);
end

----------------------------------------- BUTTONS ---------------------------------------------

local function selectTrack(forward)
    pcall(function()
        if forward then mpc.tracks.currentTrack.Next(); else mpc.tracks.currentTrack.Previous(); end
    end);
end

-- The MPC's window on the clip matrix stops scrolling before our two rows reach
-- its last ones, so from there on our rows move down inside that window.
local function moveRow(down)
    local screen = mpc.clipMatrixAperture;
    local canScroll = read(true, function()
        local flag = screen.CanMoveDown;
        if type(flag) == "boolean" then return flag; end
        if type(flag) == "function" then return flag(); end
        return flag.value;
    end) ~= false;
    local height = read(8, function() return screen.GetRows(); end);
    if down and not canScroll then
        followRow = math.min(followRow + 1, math.max(height - 2, 0));
    elseif not down and followRow > 0 then
        followRow = followRow - 1;
    else
        screen[down and "MoveDown" or "MoveUp"](1);
        return;
    end
    aperture().SetFollowOffsetY(followRow);
end

-- < and > pick tracks. In clips mode they move the frame on the clip matrix
-- instead: up and down, or sideways while GLOBE is held.
local function moveScenes(forward)
    local wanted = math.max(sceneFirst + (forward and 1 or -1), 0);
    local ok, err = pcall(function() aperture().MoveToRow(wanted); end);
    if not ok then return log("scene window failed: " .. tostring(err)); end
    -- The MPC stops the window at its last scene.
    sceneFirst = read(wanted, function() return aperture().ToGlobalRow(0); end);
    notice(white, "SCENES", (sceneFirst + 1) .. "-" .. (sceneFirst + 16));
end

local function arrow(forward)
    if padMode == modeScenes then return moveScenes(forward); end
    if padMode ~= modeClips then return selectTrack(forward); end
    local ok, err = pcall(function()
        if not globeHeld then
            moveRow(forward);
        else
            mpc.clipMatrixAperture[forward and "MoveRight" or "MoveLeft"](1);
        end
    end);
    log("clip frame " .. (globeHeld and "column" or "row") .. (forward and " +1" or " -1")
        .. ", offset " .. followRow .. (ok and "" or " failed: " .. tostring(err)));
end

local function tapTempo()
    local now = smk37mpc.timer.Now();
    local gap = lastTap and now - lastTap;
    lastTap = now;
    if gap and gap >= 250 and gap <= 2000 then
        mpc.project.BPM.value = 60000 / gap;
    end
end

-- One of the eight tracks around the current one.
local function pickTrack(place)
    local ok, err = pcall(function()
        local index = mpc.tracks.currentTrack.Index.value // 8 * 8 + place;
        if index < mpc.tracks.normalTracks.Count.value then
            mpc.clipMatrix.SelectTrack(index);
        else
            notice(white, "TRACK " .. (index + 1), "EMPTY");
        end
    end);
    if not ok then log("select track failed: " .. tostring(err)); end
end

local actions = {
    [ccPrev] = function() arrow(false); end,
    [ccNext] = function() arrow(true); end,
    [ccPlay] = function() mpc.sequencer.Play(); end,
    [ccStop] = function() mpc.sequencer.Stop(); end,
    [ccRec] = function() mpc.sequencer.Record(); end,
    [ccPadMode] = function() cyclePadMode(1); end,
    [ccToPads] = toPads,
    [ccPlayStart] = function() mpc.sequencer.PlayStart(); end,
    [ccOverdub] = function() mpc.sequencer.Overdub(); end,
    [ctPlayStart] = function() mpc.sequencer.PlayStart(); end,
    [ctStop] = function() mpc.sequencer.Stop(); end,
    [ctOverdub] = function() mpc.sequencer.Overdub(); end,
    [ctPlay] = function() mpc.sequencer.Play(); end,
    [ctRec] = function() mpc.sequencer.Record(); end,
    [ctLayout] = toggleQlinkLayout,
    [ctBack] = function() mpc.sequencer.BarBack(); end,
    [ctForward] = function() mpc.sequencer.BarForward(); end,
    -- The fine step of the locate window (by the TC value).
    [ctLeft] = function() mpc.sequencer.StepBack(); end,
    [ctRight] = function() mpc.sequencer.StepForward(); end,
    [ctUndo] = function() mpc.commandManager.Undo(); notice(white, "UNDO"); end,
    [ctTap] = tapTempo,
    -- Only used if the pad cannot be mapped to the MPC's own metronome control.
    [ctMetronome] = function() mpc.sequencer.MetronomeEnabled.value = not mpc.sequencer.MetronomeEnabled.value; end,
    [ctLoop] = function() mpc.sequencer.Loop.value = not mpc.sequencer.Loop.value; end,
    [ctStopClips] = function() mpc.clipMatrix.StopAllClips(); notice(green, "STOP", "ALL CLIPS"); end,
    [ctRedo] = function() mpc.commandManager.Redo(); notice(white, "REDO"); end,
};
for place = 0, 7 do
    actions[ccTrack + place] = function() pickTrack(place); end;
end

-- The MPC's own metronome control switches it on and off and leaves its
-- play/record setting alone.
local function mapMetronome(add)
    local surface, script = smk37mpc.mappings.controlSurface, smk37mpc.mappings.script;
    pcall(surface.RemoveCCToControl, chButtons, ctMetronome);
    if not add then return; end
    pcall(script.RemoveCCToScript, chButtons, ctMetronome);
    local ok, done = pcall(surface.AddCCToControl, chButtons, ctMetronome, "Metronome");
    log("metronome control: " .. tostring(ok) .. " " .. tostring(done));
    if not ok or done == false then pcall(script.AddCCToScript, chButtons, ctMetronome); end
end

-- Confirmations for what can also change on the MPC itself.
local function watch()
    local track = read(nil, function() return mpc.tracks.currentTrack.Index.value; end);
    local loop = read(nil, function() return mpc.sequencer.Loop.value; end);
    local metronome = read(nil, function() return mpc.sequencer.MetronomeEnabled.value; end);
    if watched.loop ~= nil and loop ~= watched.loop then notice(white, "LOOP", loop and "ON" or "OFF"); end
    if watched.metronome ~= nil and metronome ~= watched.metronome then
        notice(white, "METRONOME", metronome and "ON" or "OFF");
    end
    if watched.track ~= nil and track ~= nil and track ~= watched.track then
        local name = read("", function() return mpc.tracks.currentTrack.Name.value; end);
        notice(white, "TRACK " .. (track + 1), name);
    end
    watched = { track = track, loop = loop, metronome = metronome };
end

local function mapButtons(add)
    local script = smk37mpc.mappings.script;
    if add then
        pcall(script.AddCCToScript, chButtons, ccGlobe);
    else
        pcall(script.RemoveCCToScript, chButtons, ccGlobe);
    end
    for cc in pairs(actions) do
        if add then
            pcall(script.AddCCToScript, chButtons, cc);
        else
            pcall(script.RemoveCCToScript, chButtons, cc);
        end
    end
    for fader = 0, 7 do
        if add then
            pcall(script.AddCCToScript, chKeys, ccFader + fader);
        else
            pcall(script.RemoveCCToScript, chKeys, ccFader + fader);
        end
    end
    mapMetronome(add);
end

--------------------------- REQUIRED FUNCTIONS -------------------------
---------------------------- Called from C++ ---------------------------

function smk37mpc.HandleMIDICC(channel, cc, value)
    if channel == chKeys and cc >= ccFader and cc < ccFader + 8 then
        moveFader(cc - ccFader, value);
    elseif channel == chButtons and cc == ccGlobe then
        globeHeld = value > 0;
    elseif channel == chButtons and value > 0 and actions[cc] then
        actions[cc]();
    end
end

function smk37mpc.HandleMIDINoteOn(channel, note, velocity)
    if channel == chPads and velocity > 0 and padMode ~= modePads
       and note >= padNote and note < padNote + padCount then
        hitPad(note);
    end
end

function smk37mpc.HandleMIDINoteOff(channel, note, velocity)
end

-- Name and position of the Q-Link under each of the 16 knobs, for the keyboard's
-- help screen. Only what changed, two knobs a tick.
local function knobData(knob)
    local index = qlinkForKnob(knob);
    local qlink = read(nil, function() return mpc.controlSurface.qlinks[index]; end);
    local name, position = "", 0;
    if qlink then
        name = ascii(read("", function() return qlink.TargetName.value; end), 20);
        position = read(0, function()
            local p = qlink.GetPosition;
            if type(p) == "function" then return p(); end
            if type(p) == "number" then return p; end
            return p.value;
        end);
    end
    if knob == 0 and name ~= "" and not knobLogged then
        knobLogged = true;
        log("knob 1: " .. name .. " at " .. tostring(position));
    end
    return string.char(knob, seven(position), name ~= "" and 1 or 0) .. name;
end

local function updateKnobs()
    local count = 0;
    for _ = 1, encoders do
        local knob = knobNext;
        knobNext = (knob + 1) % encoders;
        local data = knobData(knob);
        if knobSent[knob] ~= data then
            knobSent[knob] = data;
            send(KNOB, data);
            count = count + 1;
            if count == 2 then break; end
        end
    end
end

function smk37mpc.HandleTimer()
    ticks = ticks + 1;
    local force = ticks % REFRESH_TICKS == 0;
    if update(TRACK, trackData(), force) and not force then settle = SETTLE_TICKS; end
    update(PARAM, paramData(), force);
    update(MIXER, mixerData(), force);
    update(TRANSPORT, transportData(), force);
    updatePads(force or ticks % REFRESH_TICKS < 4);
    if ticks % PING_TICKS == 0 then send(PING); end
    watch();
    applyPadMode();
    if force then knobSent = {}; end
    updateKnobs();
    if settle > 0 then settle = settle - 1; end
end

function smk37mpc.OnLoad()
    ticks, sent, qlinkSlot, qlinkSeen, boundQLinks = 0, {}, nil, {}, {};
    settle = SETTLE_TICKS;
    padMode, padBankNext, lastTap = modePads, 0, nil;
    returnMode, wantedMode = nil, nil;
    knobSent, knobNext, knobLogged = {}, 0, false;
    windowShape = nil;
    sentPads, faderLast, faderHeld, watched = {}, {}, {}, {};
    wantedMode = nil;
    mapButtons(true);
    mapKnobs(true);
    mapMpcPads(true);
    pcall(function() mpc.tracks.currentTrack.Index:listen(function() onTrackChanged(); end, deviceName); end);
    smk37mpc.timer.Start(TICK_MS);
    log("ready");
end

function smk37mpc.OnUnload()
    smk37mpc.timer.Stop();
    pcall(function() mpc.tracks.currentTrack.Index:stopListening(deviceName); end);
    mapButtons(false);
    mapKnobs(false);
    if padMode == modePads then mapMpcPads(false); else mapScriptPads(false); end
    hideClipWindow();
    send(BYE);
    log("OnUnload");
end
