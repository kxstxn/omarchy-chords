.pragma library

var punctuation = {
    "minus": "−", "equal": "=", "bracketleft": "[", "bracketright": "]",
    "backslash": "\\", "semicolon": ";", "apostrophe": "'", "grave": "`",
    "comma": ",", "period": ".", "slash": "/"
}

var named = {
    "RETURN": "Enter", "ESCAPE": "Esc", "TAB": "Tab", "SPACE": "Space",
    "BACKSPACE": "⌫", "DELETE": "Del", "INSERT": "Ins", "HOME": "Home",
    "END": "End", "PAGEUP": "PgUp", "PAGEDOWN": "PgDn", "LEFT": "←",
    "RIGHT": "→", "UP": "↑", "DOWN": "↓", "PRINT": "Print", "PAUSE": "Pause",
    "CAPSLOCK": "Caps", "NUMLOCK": "Num", "SCROLL_LOCK": "Scroll", "MENU": "Menu"
}

var media = {
    "XF86AudioRaiseVolume": "Vol +", "XF86AudioLowerVolume": "Vol −",
    "XF86AudioMute": "Mute", "XF86AudioMicMute": "Mic mute",
    "XF86AudioPlay": "Play", "XF86AudioPause": "Pause",
    "XF86AudioNext": "Next", "XF86AudioPrev": "Prev", "XF86AudioStop": "Stop",
    "XF86AudioMedia": "Media", "XF86AudioRecord": "Record",
    "XF86MonBrightnessUp": "Bright +", "XF86MonBrightnessDown": "Bright −",
    "XF86KbdBrightnessUp": "Keys +", "XF86KbdBrightnessDown": "Keys −",
    "XF86KbdLightOnOff": "Key light", "XF86Eject": "Eject", "XF86Display": "Display",
    "XF86PowerOff": "Power", "XF86Calculator": "Calc", "XF86Sleep": "Sleep",
    "XF86WakeUp": "Wake", "XF86TouchpadToggle": "Touchpad",
    "XF86TouchpadOn": "Touchpad on", "XF86TouchpadOff": "Touchpad off",
    "XF86Search": "Search", "XF86Mail": "Mail", "XF86HomePage": "Home page",
    "XF86Back": "Back", "XF86Forward": "Forward", "XF86Reload": "Reload",
    "XF86Stop": "Stop", "XF86WWW": "WWW", "XF86MyComputer": "Computer",
    "XF86Favorites": "Favorites"
}

var modifiers = { "SUPER": "Super", "CTRL": "Ctrl", "ALT": "Alt", "SHIFT": "Shift" }

function isModifier(token) {
    return modifiers.hasOwnProperty(String(token).toUpperCase())
}

function tokens(keys) {
    var text = String(keys || "").trim()
    if (text === "")
        return []
    var parts = text.split(/\s*\+\s*/)
    var result = []
    for (var i = 0; i < parts.length; ++i) {
        var part = parts[i].trim()
        if (part !== "")
            result.push(part)
    }
    return result
}

function keyLabel(token) {
    var original = String(token || "")
    var upper = original.toUpperCase()
    if (modifiers.hasOwnProperty(upper))
        return modifiers[upper]
    if (named.hasOwnProperty(upper))
        return named[upper]
    if (punctuation.hasOwnProperty(original.toLowerCase()))
        return punctuation[original.toLowerCase()]
    if (media.hasOwnProperty(original))
        return media[original]
    if (original.indexOf("code:") === 0)
        return "#" + original.slice(5)
    if (original === "mouse:272" || original === "mouse_down")
        return "Mouse L"
    if (original === "mouse:273" || original === "mouse_up")
        return "Mouse R"
    if (original === "mouse:274")
        return "Mouse M"
    if (original.indexOf("switch:") === 0) {
        var state = original.split(":")[1] || ""
        return state.toLowerCase() === "on" ? "On" : state.toLowerCase() === "off" ? "Off" : "Switch"
    }
    if (original.indexOf("XF86") === 0) {
        var rest = original.slice(4)
        return rest.replace(/([a-z])([A-Z])/g, "$1 $2")
    }
    return original
}

function chordLabel(keys) {
    var list = tokens(keys)
    var labels = []
    for (var i = 0; i < list.length; ++i)
        labels.push(keyLabel(list[i]))
    return labels.join(" + ")
}

var modifierOrder = ["SUPER", "CTRL", "ALT", "SHIFT"]

// Split a chord into modifiers and its main key. Unknown extra tokens collapse
// to the last one, matching how the editor treats an unfinished chord.
function splitChord(keys) {
    var list = tokens(keys)
    var held = {}
    var mainKey = ""
    for (var i = 0; i < list.length; ++i) {
        var upper = list[i].toUpperCase()
        if (modifiers.hasOwnProperty(upper))
            held[upper] = true
        else
            mainKey = list[i]
    }
    return { mods: held, key: mainKey }
}

function chordFromParts(mods, mainKey) {
    var parts = []
    for (var i = 0; i < modifierOrder.length; ++i) {
        if (mods[modifierOrder[i]])
            parts.push(modifierOrder[i])
    }
    if (mainKey !== "")
        parts.push(mainKey)
    return parts.join(" + ")
}

// Pressing a key on the on-screen keyboard toggles a modifier or replaces the
// main key while keeping the modifiers already held.
function pressKey(keys, token) {
    var pressed = String(token || "")
    if (pressed === "")
        return String(keys || "")
    var upper = pressed.toUpperCase()
    var parts = splitChord(keys)
    if (modifiers.hasOwnProperty(upper)) {
        if (parts.mods[upper])
            delete parts.mods[upper]
        else
            parts.mods[upper] = true
        return chordFromParts(parts.mods, parts.key)
    }
    return chordFromParts(parts.mods, pressed)
}
