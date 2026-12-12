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
local SETTLE_TICKS = 6;          -- ignore Q-Link changes caused by switching tracks

local PING, TRACK, PARAM, MIXER, TRANSPORT, PADS, BYE = 0, 1, 2, 3, 4, 5, 127;

-- What the keyboard sends (channels counted from 0).
local chKeys, chPads, chButtons = 0, 9, 15;
local ccShift, ccOctDown, ccOctUp = 20, 24, 25;
local ccLoop, ccEdit, ccQBank, ccPadMode, ccPlay, ccRec = 28, 33, 34, 35, 36, 37;
local ccEncoder, ccFader = 70, 20;
-- Lower pad row on the keyboard's control page, left to right.
local ctPlay, ctStop, ctRec, ctBack, ctForward, ctLeft, ctRight, ctUndo = 40, 41, 42, 43, 44, 45, 46, 47;
local padNote, padCount = 36, 64;

local modePads, modeClips, modeMute, modeArm = 0, 1, 2, 3;
local modeNames = { [0] = "MPC Pads", [1] = "Clips", [2] = "Track Mute", [3] = "Rec Arm" };
local stateStopped = 2;          -- clipProperties State: below this the slot is empty

local ticks = 0;
local sent = {};                 -- [type] = last data sent
local qlinkSlot = nil;           -- Q-Link shown on the keyboard
local qlinkSeen = {};            -- [index] = last "name \0 value"
local settle = SETTLE_TICKS;
local boundQLinks = {};
local shiftHeld = false;
local padMode = modePads;
local qlinkBank = 0;             -- 0: Q-Links 1-8, 1: Q-Links 9-16
local padBankNext = 0;           -- bank whose colours are read next
local sentPads = {};             -- [bank] = last colour data
local faderLast = {};            -- [track] = last position, for soft takeover
local faderHeld = {};            -- [track] = true once the fader reached the volume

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
    return string.char(flags, bpm % 128, seven(bpm // 128));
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

local function followTrack()
    if padMode ~= modeClips then return; end
    pcall(function()
        aperture().ActiveMatrix.value = "Normal";
        aperture().MoveToColumn(mpc.tracks.currentTrack.Index.value);
    end);
end

-- The keyboard's LEDs take 7 bits per channel.
local function rgb(argb, divide)
    return string.char(((argb >> 16) & 255) // 2 // divide,
                       ((argb >> 8) & 255) // 2 // divide,
                       (argb & 255) // 2 // divide);
end

local function mpcPadColour(index)
    local colour = read(nil, function() return mpc.controlSurface.pads.virtual[index].Colour.value; end);
    if colour == nil and read(-1, function() return mpc.controlSurface.pads.CurrentBank.value; end) == index // 16 then
        colour = read(nil, function() return mpc.controlSurface.pads[index % 16].Colour.value; end);
    end
    return rgb(colour or 0, 1);
end

local function clipColour(row)
    return read("\0\0\0", function()
        local cell = aperture().clipProperties[0][row];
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

local function trackColour(index)
    if index >= trackCount() then return "\0\0\0"; end
    return read("\0\0\0", function()
        local t = mpc.tracks.normalTracks[index];
        if padMode == modeMute then
            return rgb(t.Colour.value, t.Mute.value and 8 or 1);
        end
        if t.RecArm.value then return rgb(0xFF0000, 1); end
        return rgb(t.Colour.value, 4);
    end);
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
    if padMode == modePads then mapMpcPads(false); else mapScriptPads(false); end
    padMode, padBankNext, sentPads = mode, 0, {};
    if padMode == modePads then mapMpcPads(true); else mapScriptPads(true); end
    followTrack();
end

local function cyclePadMode(step)
    local mode = padMode;
    repeat
        mode = (mode + step) % 4;
    until mode ~= modeClips or clipsAvailable();
    setPadMode(mode);
    pcall(function() mpc.ui.ShowTUIFeedback("SMK37 pads: " .. modeNames[mode]); end);
end

local function hitPad(note)
    local row = (note - padNote) % 16;
    if padMode == modeClips then
        pcall(function()
            aperture().SelectClip(0, row);
            aperture().TriggerClip(0, row);
        end);
    elseif row < trackCount() then
        pcall(function()
            local t = mpc.tracks.normalTracks[row];
            if padMode == modeMute then
                t.Mute.value = not t.Mute.value;
            else
                t.RecArm.value = not t.RecArm.value;
            end
        end);
    end
end

--------------------------------------- KNOBS AND FADERS --------------------------------------

-- Same order as Akai's MPK: knobs 1-4 are Q-Links 5-8, knobs 5-8 are Q-Links 1-4.
local function qlinkForKnob(knob)
    local row = knob // 4 + 2 * qlinkBank;
    return (row + 1 - (row % 2) * 2) * 4 + knob % 4;
end

local function mapKnobs(add)
    for knob = 0, 7 do
        pcall(smk37mpc.mappings.controlSurface.qlinks.RemoveInfiniteCCToQLink, chKeys, ccEncoder + knob);
        if add then
            pcall(smk37mpc.mappings.controlSurface.qlinks.AddInfiniteCCToQLink,
                  chKeys, ccEncoder + knob, qlinkForKnob(knob));
        end
    end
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

local function pressButton(cc)
    if cc == ccPlay then
        if shiftHeld then mpc.sequencer.Stop(); else mpc.sequencer.TogglePlayStart(); end
    elseif cc == ccRec then
        if shiftHeld then mpc.sequencer.Overdub(); else mpc.sequencer.Record(); end
    elseif cc == ccLoop then
        mpc.sequencer.Loop.value = not mpc.sequencer.Loop.value;
    elseif cc == ccEdit then
        if shiftHeld then mpc.commandManager.Redo(); else mpc.commandManager.Undo(); end
    elseif cc == ccQBank then
        qlinkBank = 1 - qlinkBank;
        mapKnobs(true);
        pcall(function() mpc.ui.ShowTUIFeedback("SMK37 knobs: Q-Links " .. (qlinkBank == 0 and "1-8" or "9-16")); end);
    elseif cc == ccPadMode then
        cyclePadMode(shiftHeld and 3 or 1);
    elseif shiftHeld and (cc == ccOctDown or cc == ccOctUp) then
        selectTrack(cc == ccOctUp);
    end
end

local function pressControl(cc)
    if cc == ctPlay then
        mpc.sequencer.Play();
    elseif cc == ctStop then
        mpc.sequencer.Stop();
    elseif cc == ctRec then
        pressButton(ccRec);
    elseif cc == ctBack then
        mpc.sequencer.BarBack();
    elseif cc == ctForward then
        mpc.sequencer.BarForward();
    elseif cc == ctLeft or cc == ctRight then
        -- The fine step of the locate window (by the TC value); with SHIFT, tracks.
        if shiftHeld then
            selectTrack(cc == ctRight);
        elseif cc == ctLeft then
            mpc.sequencer.StepBack();
        else
            mpc.sequencer.StepForward();
        end
    elseif cc == ctUndo then
        pressButton(ccEdit);
    end
end

local buttons = { ccShift, ccOctDown, ccOctUp, ccLoop, ccEdit, ccQBank, ccPadMode, ccPlay, ccRec,
                  ctPlay, ctStop, ctRec, ctBack, ctForward, ctLeft, ctRight, ctUndo };

local function mapButtons(add)
    local script = smk37mpc.mappings.script;
    for _, cc in ipairs(buttons) do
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
end

--------------------------- REQUIRED FUNCTIONS -------------------------
---------------------------- Called from C++ ---------------------------

function smk37mpc.HandleMIDICC(channel, cc, value)
    if channel == chKeys and cc >= ccFader and cc < ccFader + 8 then
        moveFader(cc - ccFader, value);
    elseif channel ~= chButtons then
        return;
    elseif cc == ccShift then
        shiftHeld = value > 0;
        pcall(smk37mpc.mappings.controlSurface.qlinks.SetQLinkFineAdjust, shiftHeld);
    elseif value > 0 then
        if cc >= ctPlay and cc <= ctUndo then pressControl(cc); else pressButton(cc); end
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

function smk37mpc.HandleTimer()
    ticks = ticks + 1;
    local force = ticks % REFRESH_TICKS == 0;
    if update(TRACK, trackData(), force) and not force then settle = SETTLE_TICKS; end
    update(PARAM, paramData(), force);
    update(MIXER, mixerData(), force);
    update(TRANSPORT, transportData(), force);
    updatePads(force or ticks % REFRESH_TICKS < 4);
    if ticks % PING_TICKS == 0 then send(PING); end
    if settle > 0 then settle = settle - 1; end
end

function smk37mpc.OnLoad()
    ticks, sent, qlinkSlot, qlinkSeen, boundQLinks = 0, {}, nil, {}, {};
    settle = SETTLE_TICKS;
    shiftHeld, padMode, qlinkBank, padBankNext = false, modePads, 0, 0;
    sentPads, faderLast, faderHeld = {}, {}, {};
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
    pcall(smk37mpc.mappings.controlSurface.qlinks.SetQLinkFineAdjust, false);
    mapButtons(false);
    mapKnobs(false);
    if padMode == modePads then mapMpcPads(false); else mapScriptPads(false); end
    send(BYE);
    log("OnUnload");
end
