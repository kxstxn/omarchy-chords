// Turns a Qt Quick key event into a Hyprland shortcut string. Kept out of
// QML so the mapping table stays in one readable place. Modifier order matches
// the backend's canonical form: SUPER, CTRL, ALT, SHIFT, then the key.

function modifierFlags(modifiers, key) {
    var mods = modifiers
    if (key === Qt.Key_Shift)
        mods |= Qt.ShiftModifier
    if (key === Qt.Key_Control)
        mods |= Qt.ControlModifier
    if (key === Qt.Key_Alt || key === Qt.Key_AltGr)
        mods |= Qt.AltModifier
    if (key === Qt.Key_Meta || key === Qt.Key_Super_L || key === Qt.Key_Super_R)
        mods |= Qt.MetaModifier
    return mods
}

function isModifierKey(key) {
    return key === Qt.Key_Shift || key === Qt.Key_Control || key === Qt.Key_Alt || key === Qt.Key_AltGr
        || key === Qt.Key_Meta || key === Qt.Key_Super_L || key === Qt.Key_Super_R
        || key === Qt.Key_Hyper_L || key === Qt.Key_Hyper_R
}

var named = {}
named[Qt.Key_Return] = "RETURN"
named[Qt.Key_Enter] = "RETURN"
named[Qt.Key_Escape] = "ESCAPE"
named[Qt.Key_Tab] = "TAB"
named[Qt.Key_Space] = "SPACE"
named[Qt.Key_Backtab] = "TAB"
named[Qt.Key_Backspace] = "BACKSPACE"
named[Qt.Key_Delete] = "DELETE"
named[Qt.Key_Insert] = "INSERT"
named[Qt.Key_Home] = "HOME"
named[Qt.Key_End] = "END"
named[Qt.Key_PageUp] = "PAGEUP"
named[Qt.Key_PageDown] = "PAGEDOWN"
named[Qt.Key_Left] = "LEFT"
named[Qt.Key_Right] = "RIGHT"
named[Qt.Key_Up] = "UP"
named[Qt.Key_Down] = "DOWN"
named[Qt.Key_Print] = "PRINT"
named[Qt.Key_Pause] = "PAUSE"
named[Qt.Key_CapsLock] = "CAPSLOCK"
named[Qt.Key_NumLock] = "NUMLOCK"
named[Qt.Key_ScrollLock] = "SCROLL_LOCK"
named[Qt.Key_Menu] = "MENU"
named[Qt.Key_minus] = "minus"
named[Qt.Key_Equal] = "equal"
named[Qt.Key_BracketLeft] = "bracketleft"
named[Qt.Key_BracketRight] = "bracketright"
named[Qt.Key_Backslash] = "backslash"
named[Qt.Key_Semicolon] = "semicolon"
named[Qt.Key_Apostrophe] = "apostrophe"
named[Qt.Key_QuoteLeft] = "grave"
named[Qt.Key_Comma] = "comma"
named[Qt.Key_Period] = "period"
named[Qt.Key_Slash] = "slash"

// Shifted symbols arrive as their own key codes on XKB layouts: fold them
// back to the physical key, keeping SHIFT in the modifiers.
named[Qt.Key_Exclam] = "1"
named[Qt.Key_At] = "2"
named[Qt.Key_NumberSign] = "3"
named[Qt.Key_Dollar] = "4"
named[Qt.Key_Percent] = "5"
named[Qt.Key_AsciiCircum] = "6"
named[Qt.Key_Ampersand] = "7"
named[Qt.Key_Asterisk] = "8"
named[Qt.Key_ParenLeft] = "9"
named[Qt.Key_ParenRight] = "0"
named[Qt.Key_Underscore] = "minus"
named[Qt.Key_Plus] = "equal"
named[Qt.Key_BraceLeft] = "bracketleft"
named[Qt.Key_BraceRight] = "bracketright"
named[Qt.Key_Bar] = "backslash"
named[Qt.Key_Colon] = "semicolon"
named[Qt.Key_Quotedbl] = "apostrophe"
named[Qt.Key_AsciiTilde] = "grave"
named[Qt.Key_Less] = "comma"
named[Qt.Key_Greater] = "period"
named[Qt.Key_Question] = "slash"

named[Qt.Key_VolumeUp] = "XF86AudioRaiseVolume"
named[Qt.Key_VolumeDown] = "XF86AudioLowerVolume"
named[Qt.Key_VolumeMute] = "XF86AudioMute"
named[Qt.Key_MicMute] = "XF86AudioMicMute"
named[Qt.Key_MediaPlay] = "XF86AudioPlay"
named[Qt.Key_MediaPause] = "XF86AudioPause"
named[Qt.Key_MediaTogglePlayPause] = "XF86AudioPlay"
named[Qt.Key_MediaNext] = "XF86AudioNext"
named[Qt.Key_MediaPrevious] = "XF86AudioPrev"
named[Qt.Key_MediaStop] = "XF86AudioStop"
named[Qt.Key_MediaRecord] = "XF86AudioRecord"
named[Qt.Key_AudioForward] = "XF86AudioForward"
named[Qt.Key_AudioRewind] = "XF86AudioRewind"
named[Qt.Key_MonBrightnessUp] = "XF86MonBrightnessUp"
named[Qt.Key_MonBrightnessDown] = "XF86MonBrightnessDown"
named[Qt.Key_KeyboardBrightnessUp] = "XF86KbdBrightnessUp"
named[Qt.Key_KeyboardBrightnessDown] = "XF86KbdBrightnessDown"
named[Qt.Key_KeyboardLightOnOff] = "XF86KbdLightOnOff"
named[Qt.Key_TouchpadToggle] = "XF86TouchpadToggle"
named[Qt.Key_TouchpadOn] = "XF86TouchpadOn"
named[Qt.Key_TouchpadOff] = "XF86TouchpadOff"
named[Qt.Key_Display] = "XF86Display"
named[Qt.Key_Eject] = "XF86Eject"
named[Qt.Key_PowerOff] = "XF86PowerOff"
named[Qt.Key_Calculator] = "XF86Calculator"
named[Qt.Key_Sleep] = "XF86Sleep"
named[Qt.Key_WakeUp] = "XF86WakeUp"
named[Qt.Key_Back] = "XF86Back"
named[Qt.Key_Forward] = "XF86Forward"
named[Qt.Key_HomePage] = "XF86HomePage"
named[Qt.Key_Mail] = "XF86Mail"
named[Qt.Key_Search] = "XF86Search"
named[Qt.Key_Favorites] = "XF86Favorites"
named[Qt.Key_Refresh] = "XF86Reload"
named[Qt.Key_Stop] = "XF86Stop"
named[Qt.Key_WWW] = "XF86WWW"

function keyToken(key) {
    if (key >= 0x41 && key <= 0x5a)
        return String.fromCharCode(key)
    if (key >= 0x30 && key <= 0x39)
        return String.fromCharCode(key)
    if (key >= 0x01000030 && key <= 0x01000053)
        return "F" + (key - 0x01000030 + 1)
    if (named.hasOwnProperty(key))
        return named[key]
    return ""
}

function modifiersOnly(modifiers) {
    var parts = []
    if (modifiers & Qt.MetaModifier)
        parts.push("SUPER")
    if (modifiers & Qt.ControlModifier)
        parts.push("CTRL")
    if (modifiers & Qt.AltModifier)
        parts.push("ALT")
    if (modifiers & Qt.ShiftModifier)
        parts.push("SHIFT")
    return parts.join(" + ")
}

function chordFromKey(key, modifiers) {
    var token = keyToken(key)
    if (token === "")
        return ""
    var parts = []
    if (modifiers & Qt.MetaModifier)
        parts.push("SUPER")
    if (modifiers & Qt.ControlModifier)
        parts.push("CTRL")
    if (modifiers & Qt.AltModifier)
        parts.push("ALT")
    if (modifiers & Qt.ShiftModifier)
        parts.push("SHIFT")
    parts.push(token)
    return parts.join(" + ")
}
