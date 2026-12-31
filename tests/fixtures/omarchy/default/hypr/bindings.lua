o.bind("SUPER + RETURN", "Terminal", o.launch_terminal())
o.bind("SUPER + SHIFT + F", "File manager", "omarchy-launch-files")
o.bind("SUPER + F", "Full screen", hl.dsp.window.fullscreen({ mode = "fullscreen" }))
o.bind("SUPER + W", "Close window", hl.dsp.window.close(), { locked = true })
o.bind("SUPER + SHIFT + SPACE", "Toggle top bar", "omarchy-toggle-bar")
o.bind("XF86AudioMute", "Mute", "omarchy-audio-mute", { locked = true })
o.bind("SUPER + C", "Universal copy", function() end)
o.bind("SUPER + SHIFT + T", "Terminal", o.launch_terminal())

-- Two defaults sharing a chord, like Omarchy's Alt+Tab pair.
o.bind("ALT + TAB", "Focus on next window", hl.dsp.window.cycle_next())
o.bind("ALT + TAB", "Reveal active window on top", hl.dsp.window.bring_to_top())

for workspace = 1, 3 do
  o.bind("SUPER + code:" .. tostring(workspace + 9), "Switch to workspace " .. workspace,
    hl.dsp.focus({ workspace = tostring(workspace) }))
end
