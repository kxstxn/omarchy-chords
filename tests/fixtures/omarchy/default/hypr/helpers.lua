o = o or {}
o.bind_commands = {}

function o.bind(keys, description, dispatcher, options)
  local opts = options or {}
  if description then
    opts.description = description
  end
  if type(dispatcher) == "string" then
    dispatcher = hl.dsp.exec_cmd(dispatcher)
  end
  return hl.bind(keys, dispatcher, opts)
end

function o.rebind(keys, description, dispatcher, options)
  hl.unbind(keys)
  return o.bind(keys, description, dispatcher, options)
end

function o.bind_toggle(keys, description, toggle, options)
  return o.bind(keys, description, "omarchy-toggle-" .. toggle, options)
end

function o.launch_terminal()
  local function launch()
    hl.exec_cmd("omarchy-launch-terminal")
  end
  o.bind_commands[launch] = "omarchy-launch-terminal"
  return launch
end
