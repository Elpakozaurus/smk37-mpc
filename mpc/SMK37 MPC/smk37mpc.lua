-----------------------------------------------------------------------------------------------
-- smk37mpc.lua
-- Sends the current track, Q-Link, mixer and transport state to the SMK-37 screen.
-- Protocol: docs/mpc-protocol.md. Controls are not mapped here.
-----------------------------------------------------------------------------------------------

local deviceName = "smk37mpc";   -- Must match the file name; also the listener id.
local outPort = 0;

local TICK_MS = 50;
local PING_TICKS = 20;           -- 1 s; the keyboard leaves the MPC screen after 5 s of silence
local REFRESH_TICKS = 60;        -- repeat everything every 3 s in case a frame was lost
local SETTLE_TICKS = 6;          -- ignore Q-Link changes caused by switching tracks

local PING, TRACK, PARAM, MIXER, TRANSPORT, BYE = 0, 1, 2, 3, 4, 127;

local ticks = 0;
local sent = {};                 -- [type] = last data sent
local qlinkSlot = nil;           -- Q-Link shown on the keyboard
local qlinkSeen = {};            -- [index] = last "name \0 value"
local settle = SETTLE_TICKS;
local boundQLinks = {};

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
    for index = 0, count - 1 do
        local qlink = boundQLinks[index] or read(nil, function() return mpc.controlSurface.qlinks[index]; end);
        if qlink then
            boundQLinks[index] = qlink;
            local now = qlinkText(qlink);
            if qlinkSeen[index] ~= now then
                if settle == 0 and qlinkSeen[index] ~= nil then qlinkSlot = index; end
                qlinkSeen[index] = now;
            end
        end
    end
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
end

--------------------------- REQUIRED FUNCTIONS -------------------------
---------------------------- Called from C++ ---------------------------

function smk37mpc.HandleTimer()
    ticks = ticks + 1;
    local force = ticks % REFRESH_TICKS == 0;
    update(TRACK, trackData(), force);
    update(PARAM, paramData(), force);
    update(MIXER, mixerData(), force);
    update(TRANSPORT, transportData(), force);
    if ticks % PING_TICKS == 0 then send(PING); end
    if settle > 0 then settle = settle - 1; end
end

function smk37mpc.OnLoad()
    ticks, sent, qlinkSlot, qlinkSeen, boundQLinks = 0, {}, nil, {}, {};
    settle = SETTLE_TICKS;
    pcall(function() mpc.tracks.currentTrack.Index:listen(function() onTrackChanged(); end, deviceName); end);
    smk37mpc.timer.Start(TICK_MS);
    log("ready");
end

function smk37mpc.OnUnload()
    smk37mpc.timer.Stop();
    pcall(function() mpc.tracks.currentTrack.Index:stopListening(deviceName); end);
    send(BYE);
    log("OnUnload");
end
