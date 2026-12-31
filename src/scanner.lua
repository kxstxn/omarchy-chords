-- Chords binding scanner: evaluates the Hyprland Lua config with stubs that
-- record every bind and unbind, instead of touching the compositor.
local home = os.getenv("HOME") or ""
local omarchy = os.getenv("OMARCHY_PATH") or "/usr/share/omarchy"

package.path = home .. "/.local/state/?.lua;" .. home .. "/.config/?.lua;" .. omarchy .. "/?.lua;" .. package.path

local ops = {}
local phase = "default"

local function quote(value)
  local out = { '"' }
  for i = 1, #value do
    local byte = value:byte(i)
    local char = value:sub(i, i)
    if char == '"' then out[#out + 1] = '\\"'
    elseif char == "\\" then out[#out + 1] = "\\\\"
    elseif char == "\n" then out[#out + 1] = "\\n"
    elseif char == "\r" then out[#out + 1] = "\\r"
    elseif char == "\t" then out[#out + 1] = "\\t"
    elseif byte < 32 then out[#out + 1] = string.format("\\u%04x", byte)
    else out[#out + 1] = char end
  end
  out[#out + 1] = '"'
  return table.concat(out)
end

local function lua_literal(value)
  local value_type = type(value)
  if value_type == "string" then
    return quote(value)
  elseif value_type == "number" or value_type == "boolean" then
    return tostring(value)
  elseif value_type == "table" then
    local parts, keys = {}, {}
    local array_length = #value
    for index = 1, array_length do parts[#parts + 1] = lua_literal(value[index]) end
    for key in pairs(value) do
      if not (type(key) == "number" and key >= 1 and key <= array_length and math.floor(key) == key) then
        keys[#keys + 1] = key
      end
    end
    table.sort(keys, function(left, right) return tostring(left) < tostring(right) end)
    for _, key in ipairs(keys) do
      local prefix = (type(key) == "string" and key:match("^[%a_][%w_]*$")) and (key .. " = ") or ("[" .. lua_literal(key) .. "] = ")
      parts[#parts + 1] = prefix .. lua_literal(value[key])
    end
    return "{ " .. table.concat(parts, ", ") .. " }"
  end
  return "nil"
end

local function options_json(options)
  local keys = {}
  for key, value in pairs(options or {}) do
    local kind = type(value)
    if key ~= "description" and (kind == "string" or kind == "number" or kind == "boolean") then keys[#keys + 1] = key end
  end
  table.sort(keys)
  local parts = {}
  for _, key in ipairs(keys) do
    local value = options[key]
    local encoded = type(value) == "string" and quote(value) or tostring(value)
    parts[#parts + 1] = quote(key) .. ":" .. encoded
  end
  return "{" .. table.concat(parts, ",") .. "}"
end

local function json_string_list(values)
  local parts = {}
  for _, value in ipairs(values) do parts[#parts + 1] = quote(value) end
  return "[" .. table.concat(parts, ",") .. "]"
end

local function lua_bind_literal(value)
  if type(value) == "string" then
    return quote(value)
  elseif type(value) == "number" or type(value) == "boolean" then
    return tostring(value)
  elseif type(value) == "table" then
    local parts, keys = {}, {}
    local array_length = #value
    for index = 1, array_length do parts[#parts + 1] = lua_bind_literal(value[index]) end
    for key in pairs(value) do
      if not (type(key) == "number" and key >= 1 and key <= array_length and math.floor(key) == key) then
        keys[#keys + 1] = key
      end
    end
    table.sort(keys, function(left, right) return tostring(left) < tostring(right) end)
    for _, key in ipairs(keys) do
      local prefix = (type(key) == "string" and key:match("^[%a_][%w_]*$")) and (key .. " = ") or ("[" .. lua_bind_literal(key) .. "] = ")
      parts[#parts + 1] = prefix .. lua_bind_literal(value[key])
    end
    return "{" .. table.concat(parts, ", ") .. "}"
  end
  return "nil"
end

-- A stand-in for values only read while loading config, such as monitors.
local noop
noop = setmetatable({}, {
  __index = function(_, key)
    if type(key) == "number" and key ~= 1 and key ~= 0 then return nil end
    return noop
  end,
  __call = function() return noop end,
  __len = function() return 0 end,
  __lt = function() return false end,
  __le = function() return false end,
  __unm = function() return 0 end,
  __add = function() return 0 end,
  __sub = function() return 0 end,
  __mul = function() return 0 end,
  __div = function() return 0 end,
  __mod = function() return 0 end,
  __idiv = function() return 0 end,
  __pow = function() return 0 end,
  __concat = function(left, right)
    if rawequal(left, noop) then return tostring(right) end
    return tostring(left)
  end,
  __tostring = function() return "" end,
})

local raw_ipairs = ipairs
function ipairs(list)
  if rawequal(list, noop) then return function() end, list, 0 end
  return raw_ipairs(list)
end

local function dsp_proxy(path)
  return setmetatable({ __dsp_path = path }, {
    __index = function(self, key) return dsp_proxy(self.__dsp_path .. "." .. tostring(key)) end,
    __call = function(self, ...)
      local args = {}
      for index = 1, select("#", ...) do args[index] = lua_bind_literal(select(index, ...)) end
      local expr = self.__dsp_path .. "(" .. table.concat(args, ", ") .. ")"
      local first = ...
      if self.__dsp_path == "hl.dsp.exec_cmd" and type(first) == "string" then
        return { __kind = "exec", __arg = first, __expr = expr }
      end
      return { __kind = "lua", __arg = expr, __expr = expr }
    end,
    __tostring = function(self) return self.__dsp_path end,
  })
end

local managed_file = os.getenv("CHORDS_BLOCK_FILE") or ""
local managed_start = tonumber(os.getenv("CHORDS_BLOCK_START") or "0") or 0
local managed_end = tonumber(os.getenv("CHORDS_BLOCK_END") or "0") or 0

-- The managed block's line in bindings.lua, found by walking the call stack:
-- hl.bind is reached through o.bind, so it is never at one fixed depth.
local function managed_line()
  if managed_file == "" or managed_start <= 0 or managed_end < managed_start then return nil end
  for level = 2, 6 do
    local info = debug.getinfo(level, "Sl")
    if not info then break end
    if info.source and info.source:sub(1, 1) == "@" then
      local path = info.source:sub(2)
      if path == managed_file and info.currentline >= managed_start and info.currentline <= managed_end then
        return info.currentline
      end
    end
  end
  return nil
end

local function add_bind(keys, dispatcher, opts)
  opts = opts or {}
  local description = opts.description
  local kind, arg, expr = "opaque", "", ""
  if type(dispatcher) == "table" and dispatcher.__kind then
    kind, arg, expr = dispatcher.__kind, dispatcher.__arg or "", dispatcher.__expr or ""
  elseif type(dispatcher) == "string" then
    kind, arg, expr = "exec", dispatcher, "hl.dsp.exec_cmd(" .. quote(dispatcher) .. ")"
  elseif type(dispatcher) == "function" then
    if o and o.bind_commands and o.bind_commands[dispatcher] then
      local command = o.bind_commands[dispatcher]
      kind, arg, expr = "exec", command, "hl.dsp.exec_cmd(" .. quote(command) .. ")"
    elseif o and o.bind_expressions and o.bind_expressions[dispatcher] then
      local expression = o.bind_expressions[dispatcher]
      kind, arg, expr = "lua", expression, expression
    end
  end
  local line = managed_line()
  ops[#ops + 1] = {
    op = "bind", phase = phase, managed = line ~= nil, line = line or 0,
    keys = tostring(keys or ""), description = description or "",
    kind = kind, arg = arg, expr = expr, options = options_json(opts),
  }
end

local function add_unbind(keys)
  if type(keys) ~= "string" then return end
  local line = managed_line()
  ops[#ops + 1] = {
    op = "unbind", phase = phase, managed = line ~= nil, line = line or 0, keys = keys,
  }
end

hl = setmetatable({
  dsp = dsp_proxy("hl.dsp"),
  bind = function(keys, dispatcher, opts)
    add_bind(keys, dispatcher, opts)
    local handle = {}
    setmetatable(handle, { __index = function() return function() return handle end end })
    return handle
  end,
  unbind = function(keys) add_unbind(keys) end,
  get_config = function() return nil end,
  get_active_window = function() return nil end,
  config = function() end,
  on = function() end,
  timer = function() end,
}, {
  __index = function()
    return noop
  end,
})

-- Label each operation with the layer that made it: Omarchy's defaults or the
-- user's own files. The scanner then knows what remains when Chords' block is
-- taken away, which is the baseline every edit is compared against.
local raw_require = require
function require(name)
  if type(name) ~= "string" then return raw_require(name) end
  local previous = phase
  if name == "hypr" or name:match("^hypr%.") then
    phase = "user"
  elseif name == "default.hypr" or name:match("^default%.hypr%.") then
    phase = "default"
  end
  local first, second = raw_require(name)
  phase = previous
  return first, second
end

local config = home .. "/.config/hypr/hyprland.lua"
local scan_error = nil
local file = io.open(config, "r")
if file then
  file:close()
  debug.sethook(function() error("instruction limit exceeded") end, "", 50000000)
  local ok, err = pcall(dofile, config)
  debug.sethook()
  if not ok then scan_error = tostring(err) end
else
  scan_error = "missing " .. config
end

local parts = {}
for _, op in ipairs(ops) do
  local fields = {
    '"op":' .. quote(op.op),
    '"phase":' .. quote(op.phase),
    '"managed":' .. tostring(op.managed),
    '"line":' .. tostring(op.line),
    '"keys":' .. quote(op.keys),
  }
  if op.op == "bind" then
    fields[#fields + 1] = '"description":' .. quote(op.description)
    fields[#fields + 1] = '"kind":' .. quote(op.kind)
    fields[#fields + 1] = '"arg":' .. quote(op.arg)
    fields[#fields + 1] = '"expr":' .. quote(op.expr)
    fields[#fields + 1] = '"options":' .. op.options
  end
  parts[#parts + 1] = "{" .. table.concat(fields, ",") .. "}"
end
io.write('{"error":' .. (scan_error and quote(scan_error) or "null") .. ',"ops":[' .. table.concat(parts, ",") .. ']}')
io.stdout:flush()
