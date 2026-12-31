-- Luardex: writes what OBS Studio is doing into the status file that the "OBS の状態" plugin (obs-status) reads.
-- In OBS: Tools > Scripts > "+" > this file. Nothing is sent anywhere, and only that one file is written.
--
-- The file has the names obs-websocket 5 gives GetStreamStatus and GetRecordStatus, in milliseconds:
--   {"stream":{"outputActive":true,"outputDuration":61000},"record":{"outputActive":true,"outputPaused":false,"outputDuration":5000}}
-- It is written when the script is loaded, when streaming or recording starts, stops, pauses or goes on, and once
-- a second while either of them runs. While both are stopped there is no timer.
local obs = obslua

-- tests/portable/BridgePluginsScenario.cpp fills this line in and gives it to the parser of the plugin.
local STATUS_FORMAT = '{"stream":{"outputActive":%s,"outputDuration":%d},"record":{"outputActive":%s,"outputPaused":%s,"outputDuration":%d}}'
-- Where the plugin looks when its setting is empty: its own folder in the profile of Luardex.
local DEFAULT_FILE = "\\DesktopExtension\\plugin-data\\io.github.luardex.obs-status\\status.json"
local SETTING = "status_file"
local INTERVAL_MS = 1000
local RETRIES = 10 -- Seconds for which a status that could not be written is tried again while nothing runs.

local chosen = ""       -- The path of the settings; empty for the usual place.
local touched = nil     -- The file this script has written to: the only one it ever removes.
local ticking = false
local failures = 0      -- Writes that failed one after another.
local closing = false   -- OBS is ending: it is not asked anything any more.
local ready = false     -- This OBS has what the script asks it for.

-- OBS takes paths in UTF-8 and Lua in the code page of Windows. With plain letters the two are the same.
local function plain(text)
    return text:find("[\128-\255]") == nil
end

-- A path of the settings counts once it is whole: on a drive, in plain letters and ending in ".json". OBS may tell
-- the script of every key that is typed, and nothing must be written to the beginnings of a path.
local function whole(path)
    return plain(path) and path:match("^%a:[\\/].+%.[Jj][Ss][Oo][Nn]$") ~= nil
end

-- Nil while there is no place to write to.
local function status_path()
    if chosen ~= "" then
        if whole(chosen) then return chosen end
        return nil
    end
    local base = os.getenv("LOCALAPPDATA")
    if not base or base == "" then return nil end
    return base .. DEFAULT_FILE
end

local function status_text(state)
    return string.format(STATUS_FORMAT, tostring(state.stream), state.stream_ms, tostring(state.record),
        tostring(state.paused), state.record_ms)
end

local IDLE = {stream = false, stream_ms = 0, record = false, paused = false, record_ms = 0}

-- Milliseconds of what an output has sent or written: its frames at the frame rate, as obs-websocket counts them.
-- A paused recording gets no frames, so its time stands still.
local function output_ms(get_output)
    local output = get_output and get_output()
    if not output then return 0 end
    local ms = 0
    local video = obs.obs_video_info()
    if obs.obs_output_get_total_frames and obs.obs_get_video_info(video) and video.fps_num > 0 then
        ms = math.floor(obs.obs_output_get_total_frames(output) * 1000 * video.fps_den / video.fps_num)
    end
    obs.obs_output_release(output)
    return ms
end

-- event: what has just happened, or nil. It counts even where OBS still answers as before it.
local function read_state(event)
    local state = {
        stream = obs.obs_frontend_streaming_active(),
        record = obs.obs_frontend_recording_active(),
        paused = obs.obs_frontend_recording_paused(),
        stream_ms = 0,
        record_ms = 0,
    }
    if event ~= nil then -- Not for the timer: a name that this OBS does not have is nil as well.
        if event == obs.OBS_FRONTEND_EVENT_STREAMING_STARTED then state.stream = true end
        if event == obs.OBS_FRONTEND_EVENT_STREAMING_STOPPED then state.stream = false end
        if event == obs.OBS_FRONTEND_EVENT_RECORDING_STARTED then state.record = true end
        if event == obs.OBS_FRONTEND_EVENT_RECORDING_STOPPED then state.record = false end
        if event == obs.OBS_FRONTEND_EVENT_RECORDING_PAUSED then state.paused = true end
        if event == obs.OBS_FRONTEND_EVENT_RECORDING_UNPAUSED then state.paused = false end
    end
    state.paused = state.record and state.paused
    if state.stream then state.stream_ms = output_ms(obs.obs_frontend_get_streaming_output) end
    if state.record then state.record_ms = output_ms(obs.obs_frontend_get_recording_output) end
    return state
end

-- Over the old file in one step where OBS offers that. Lua alone cannot: the old one is removed first, and the
-- plugin finds no file if it looks in between.
local function replace(temp, path)
    if plain(path) and obs.os_rename and obs.os_rename(temp, path) == 0 then return true end
    if os.rename(temp, path) then return true end
    os.remove(path)
    return os.rename(temp, path) ~= nil
end

-- The whole text goes into a file beside the status file, which then takes its place: the plugin never reads a
-- half-written one. False if it could not be written; the old file, if any, is then still there or is tried again.
local function write(path, text)
    local temp = path .. ".tmp"
    local file = io.open(temp, "wb")
    if not file and plain(path) and obs.os_mkdirs then
        -- Nobody else makes the folder: the plugin only reads.
        local folder = path:match("^(.*)[\\/][^\\/]*$")
        if folder then obs.os_mkdirs(folder) end
        file = io.open(temp, "wb")
    end
    if not file then return false end
    touched = path
    local written = file:write(text)
    file:close()
    return written ~= nil and replace(temp, path)
end

-- Takes away what this script wrote, and nothing else. The plugin then says that it does not know, which is true
-- once nothing tells it any more.
local function forget()
    if not touched then return end
    os.remove(touched .. ".tmp")
    os.remove(touched)
    touched = nil
end

local tick -- Defined below; publish() starts and stops it.

local function set_timer(wanted)
    if wanted == ticking then return end
    if wanted then obs.timer_add(tick, INTERVAL_MS) else obs.timer_remove(tick) end
    ticking = wanted
end

local function publish(event)
    local path = status_path()
    -- A file left at another place would go on saying what was true when it was left.
    if touched and touched ~= path then forget() end
    if not path then
        set_timer(false)
        return
    end
    local state = read_state(event)
    if write(path, status_text(state)) then
        failures = 0
    else
        failures = failures + 1
        if failures == 1 then
            obs.script_log(obs.LOG_WARNING, "Luardex: the status file could not be written: " .. path)
        end
    end
    -- Only while there is time to count, or a status that the file does not have yet.
    set_timer(state.stream or state.record or (failures > 0 and failures <= RETRIES))
end

tick = function()
    publish(nil)
end

local function on_event(event)
    if event == obs.OBS_FRONTEND_EVENT_EXIT or event == obs.OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN then
        if closing then return end
        closing = true
        set_timer(false)
        local path = status_path()
        if path then write(path, status_text(IDLE)) end
    elseif not closing and (event == obs.OBS_FRONTEND_EVENT_STREAMING_STARTED
        or event == obs.OBS_FRONTEND_EVENT_STREAMING_STOPPED
        or event == obs.OBS_FRONTEND_EVENT_RECORDING_STARTED
        or event == obs.OBS_FRONTEND_EVENT_RECORDING_STOPPED
        or event == obs.OBS_FRONTEND_EVENT_RECORDING_PAUSED
        or event == obs.OBS_FRONTEND_EVENT_RECORDING_UNPAUSED) then
        publish(event)
    end
end

-- True if the path is another one than before.
local function take_settings(settings)
    local path = obs.obs_data_get_string(settings, SETTING) or ""
    path = path:gsub("^%s+", ""):gsub("%s+$", "")
    if path == chosen then return false end
    chosen = path
    return true
end

function script_description()
    return "Luardex の「OBS の状態」プラグイン（obs-status）が読む状態ファイルを書き出します。\n"
        .. "配信・録画の開始、停止、一時停止のときと、配信中・録画中の 1 秒ごとに書きます。どこにも送信しません。\n"
        .. "場所を変えるときは、プラグインの設定「状態ファイル」にも同じパスを入れてください。"
end

function script_properties()
    local props = obs.obs_properties_create()
    obs.obs_properties_add_text(props, SETTING, "状態ファイル（空欄で既定の場所。変えるときは半角英数字のフルパスで、.json で終える）",
        obs.OBS_TEXT_DEFAULT)
    return props
end

function script_defaults(settings)
    obs.obs_data_set_default_string(settings, SETTING, "")
end

function script_load(settings)
    take_settings(settings)
    if not (obs.obs_frontend_add_event_callback and obs.obs_frontend_streaming_active
        and obs.obs_frontend_recording_active and obs.obs_frontend_recording_paused) then
        obs.script_log(obs.LOG_ERROR, "Luardex: this OBS does not tell scripts whether it streams or records")
        return
    end
    ready = true
    obs.obs_frontend_add_event_callback(on_event)
    -- At once: the plugin does not use a file from before OBS was started.
    publish(nil)
end

function script_update(settings)
    if take_settings(settings) and ready and not closing then publish(nil) end
end

-- OBS ends, or the script is taken out or loaded again. Taken out while OBS goes on, nothing tells the plugin
-- what happens from now on, so the file goes.
function script_unload()
    if not ready then return end
    set_timer(false)
    obs.obs_frontend_remove_event_callback(on_event)
    if not closing then forget() end
end
