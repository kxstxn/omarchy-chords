# Chords

![Chords editing Hyprland keybindings in an Omarchy window](screenshot.png)

Chords is an Omarchy app for viewing and editing Hyprland keybindings in a
window instead of editing `~/.config/hypr/bindings.lua` by hand. It reads the
bindings Omarchy supplies together with the ones in your own configuration,
lets you change shortcuts, names and commands, and writes changes atomically
to a marked block at the end of `~/.config/hypr/bindings.lua`. Everything
before and after that block stays byte for byte as it was.

After saving, Chords asks Hyprland to reload and checks `hyprctl configerrors`.
If the reload or configuration check fails, the window says so and offers to
retry or undo the save.

## What it does

- Lists every binding, marking each as Default, Modified, Custom or Removed.
- Edit a shortcut, name or command, or record a new shortcut. Conflicting
  shortcuts are called out inline; assigning one replaces the bindings already
  using it.
- Preview the shortcut on an on-screen keyboard that highlights the keys in
  use. Click its keys to pick a shortcut directly: modifier keys toggle and
  any other key becomes the main key while keeping the held modifiers.
- Add a binding with the **New binding** button or `N`.
- Remove a binding with `Delete` and restore a modified or removed binding
  with `R`.
- Organize shortcuts into folders. Everything starts in the **Default**
  folder; create your own folders with **New folder** in the folder menu or
  `F`, then move a shortcut from the folder menu in its details (or pick one
  when adding a new binding). The same menu filters the list and renames or
  deletes the current folder. Folder assignments are stored in
  `~/.config/chords/folders.json`, separately from your Hyprland bindings.
- Share a folder as a JSON file: choose **Save folder to file…** in the folder
  menu and **Open folder from file…** on the other machine. Opening adds the
  folder automatically (with a numbered name if it already exists), selects
  it, and applies its shortcuts to the working copy; nothing is written to
  `bindings.lua` until you Save.
- Search by description, keys or action, and switch between **All** and
  **Changed** views.
- Undo and redo edits, reset everything back to the defaults, and save with
  `S` or `Ctrl+S`.
- Follows the live Omarchy theme, corner rounding and language (English,
  Danish and Russian ship in the app; right-to-left layouts mirror the
  window). Built-in Lua actions can have their shortcut and name changed but
  not their action; opaque Lua functions can only be removed or restored.
- Remembers what the file looked like before the last save so a failed reload
  can be undone from the window.

### The managed block

Chords only owns the lines between these markers:

```lua
-- >>> chords >>>
-- <<< chords <<<
```

Inside it are `hl.unbind(...)` and `o.bind(...)` calls for the bindings that
differ from the defaults and hand-written configuration. If the markers are
damaged, Chords refuses to save instead of guessing where its block ends.

### Shortcuts

Single-key shortcuts pause while a text field has focus or the shortcut
recorder is listening. `Ctrl+S`, `Ctrl+F` and undo/redo stay available.

| Key | Action |
| --- | --- |
| `?` | Show or hide the shortcut help |
| `Space` | Main action: record the selected shortcut, add the draft, or restore a removed binding |
| `N` | New binding |
| `F` | New folder |
| `Up` / `Down` | Select the binding above or below |
| `/` or `Ctrl+F` | Search bindings |
| `A` | Show all bindings |
| `C` | Show only changed bindings |
| `S` or `Ctrl+S` | Save and reload Hyprland |
| `R` | Restore the selected binding to its default |
| `Delete` | Remove the selected binding |
| `Ctrl+Z` | Undo |
| `Ctrl+Shift+Z` | Redo |
| `Esc` | Cancel a field edit, recording or draft, clear search/filter, or close a dialog |
| `Tab` / `Shift+Tab` | Move between fields; in the new-binding form, `Tab` past the last field returns to the window |
| `Q` | Quit; if there are unsaved changes, asks whether to save, discard or stay |

### Recording shortcuts

The recorder listens for a chord held with Super, Ctrl, Alt or Shift and
warns when the chord is already in use. Hyprland can grab its own
combinations before Chords sees them, so if a shortcut does not reach the
recorder, type it into the shortcut field instead (for example
`SUPER + SHIFT + K`).

## Build, test and install

Chords is built with CMake and Qt 6 (Core, Gui, Network, Qml, Quick,
QuickControls2, DBus and Test for the tests), and needs `lua` and `hyprctl`
at run time.

```sh
bin/build        # configure and compile into build/
bin/test         # build and run the offscreen test suite
```

Install it for the current user so it appears in the Omarchy app launcher:

```sh
cmake --install build --prefix ~/.local
```

The app is also exercised with `omarchy agent look app -- ./build/chords`,
which draws the window offscreen for visual checks.
