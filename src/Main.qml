import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "keylabels.js" as KeyLabels
import "keycode.js" as KeyCode

ApplicationWindow {
    id: win
    width: 1040
    height: 720
    minimumWidth: 880
    minimumHeight: 560
    visible: true
    title: qsTr("Chords")
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color mutedColor: theme.colors.muted || Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.62)
    readonly property color dangerColor: theme.colors.red || theme.foreground
    readonly property color selectionColor: theme.colors.selection || Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.22)
    readonly property color panelColor: theme.colors.lighter_background || theme.background
    readonly property color hairline: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)

    // The list's visible rows (search and filter applied), the selected id, and
    // the loaded detail fields. The backend is the single source of truth for
    // the bindings themselves; these only describe what the window is showing.
    property var shown: []
    property string selectedId: ""
    property string loadedId: ""
    property bool filterChanged: false
    property string folderFilter: "all"
    property string draftFolder: "default"
    property string editingFolderId: ""
    property bool draftOpen: false
    property bool recording: false
    property string recordingTarget: ""
    property string recorderPreview: ""
    property string recorderError: ""
    property string recorderPending: ""
    property var detailConflicts: []
    property var draftConflicts: []
    property bool allowClose: false

    readonly property var emptyBinding: ({
        id: "", keys: "", description: "", shownDescription: "", actionKind: "", action: "",
        options: {}, state: "default", folder: "default", folderName: "Default",
        baseKeys: "", baseDescription: "", baseActionKind: ""
    })
    // Read backend.bindings here, not through a helper: QML only tracks
    // properties a binding itself touches, so a helper would leave the pane
    // stale when the same binding is edited.
    readonly property var currentRaw: {
        let list = backend.bindings
        let id = win.selectedId
        if (id === "")
            return null
        for (let i = 0; i < list.length; ++i)
            if (list[i].id === id)
                return list[i]
        return null
    }
    readonly property var current: win.currentRaw || win.emptyBinding
    readonly property bool hasSelection: win.currentRaw !== null
    readonly property int allCount: backend.bindings.length
    readonly property int changedCount: backend.changeCount

    // Fields only reach the backend when they are committed (Enter, leaving
    // the field, or Save). While the text is still pending, Save and the
    // unsaved label must already see it as work to do.
    readonly property bool draftHasContent: win.draftOpen
        && (draftKeysField.text !== "" || draftNameField.text !== "" || draftCommandField.text !== "")
    readonly property bool hasPendingEdit: {
        if (backend.scanning)
            return false
        if (win.draftOpen)
            return win.draftHasContent
        let binding = win.current
        if (binding.id === "" || binding.state === "removed")
            return false
        if (binding.actionKind !== "opaque") {
            if (detailNameField.text.trim() !== binding.description)
                return true
            if (backend.normalizeKeys(detailKeysField.text) !== binding.keys)
                return true
        }
        if (binding.actionKind === "exec" && detailCommandField.text.trim() !== binding.action)
            return true
        return false
    }

    property int fieldFocusCount: 0

    function noteFieldFocus(active) {
        win.fieldFocusCount = Math.max(0, win.fieldFocusCount + (active ? 1 : -1))
    }

    // Single-key shortcuts are off while a field has the keyboard, and while
    // the recorder is listening.
    readonly property bool fieldFocused: win.fieldFocusCount > 0
    readonly property bool typing: win.fieldFocused || win.recording
    readonly property bool modalOpen: help.opened || quitDialog.opened || folderDialog.opened
    readonly property bool canSingleKey: !win.typing && !win.modalOpen
    readonly property bool commandKeys: !win.recording && !help.opened && !quitDialog.opened && !folderDialog.opened

    function findBinding(id) {
        if (id === "")
            return null
        let list = backend.bindings
        for (let i = 0; i < list.length; ++i)
            if (list[i].id === id)
                return list[i]
        return null
    }

    function folderExists(id) {
        let list = backend.folders
        for (let i = 0; i < list.length; ++i)
            if (list[i].id === id)
                return true
        return false
    }

    function folderName(id) {
        let list = backend.folders
        for (let i = 0; i < list.length; ++i)
            if (list[i].id === id)
                return list[i].name
        return "Default"
    }

    function setFolderFilter(id) {
        if (id !== "all" && !win.folderExists(id))
            return
        if (win.folderFilter === id)
            return
        win.cancelRecording()
        win.commitPendingFields()
        win.folderFilter = id
        win.refreshShown()
    }

    function shownIndex(id) {
        for (let i = 0; i < win.shown.length; ++i)
            if (win.shown[i].id === id)
                return i
        return -1
    }

    function refreshShown() {
        if (win.folderFilter !== "all" && !win.folderExists(win.folderFilter))
            win.folderFilter = "default"
        if (!win.folderExists(win.draftFolder))
            win.draftFolder = "default"
        let list = backend.bindings
        let query = searchField.text.trim().toLowerCase()
        let out = []
        for (let i = 0; i < list.length; ++i) {
            let binding = list[i]
            if (win.filterChanged && binding.state === "default")
                continue
            if (win.folderFilter !== "all" && binding.folder !== win.folderFilter)
                continue
            if (query !== "") {
                let haystack = (binding.shownDescription + " " + binding.description + " " + binding.keys + " "
                                + KeyLabels.chordLabel(binding.keys) + " " + binding.action + " " + binding.state).toLowerCase()
                if (haystack.indexOf(query) === -1)
                    continue
            }
            out.push(binding)
        }
        win.shown = out
        let pos = win.shownIndex(win.selectedId)
        let editing = win.detailFieldActive()
        if (!win.draftOpen && pos === -1 && !editing && !win.recording) {
            if (out.length > 0) {
                win.selectedId = out[0].id
                win.loadDetail(true)
                pos = 0
            } else {
                win.selectedId = ""
                win.loadDetail(true)
            }
        }
        listView.currentIndex = pos
    }

    function detailFieldActive() {
        return detailKeysField.activeFocus || detailNameField.activeFocus || detailCommandField.activeFocus
            || draftKeysField.activeFocus || draftNameField.activeFocus || draftCommandField.activeFocus
    }

    function loadDetail(force) {
        let binding = win.current
        win.loadedId = binding.id
        if (binding.id === "") {
            detailKeysField.text = ""
            detailNameField.text = ""
            detailCommandField.text = ""
            win.detailConflicts = []
            return
        }
        if (force || !detailNameField.activeFocus)
            detailNameField.text = binding.description
        if (force || !detailCommandField.activeFocus)
            detailCommandField.text = binding.actionKind === "exec" ? binding.action : ""
        if (force || !detailKeysField.activeFocus)
            detailKeysField.text = binding.keys
        win.updateDetailConflicts(binding)
    }

    function updateDetailConflicts(binding) {
        if (!binding || binding.id === "" || binding.state === "removed" || binding.actionKind === "opaque")
            win.detailConflicts = []
        else
            win.detailConflicts = backend.conflicts(detailKeysField.text, binding.id)
    }

    function selectBinding(id) {
        if (win.draftOpen)
            win.closeDraftSilently()
        if (win.selectedId === id) {
            win.reloadDetailFromModel()
            return
        }
        win.cancelRecording()
        win.commitPendingFields()
        backend.clearEditError()
        keyCatcher.forceActiveFocus()
        win.selectedId = id
        win.loadDetail(true)
        let pos = win.shownIndex(id)
        if (pos >= 0) {
            listView.currentIndex = pos
            listView.positionViewAtIndex(pos, ListView.Contain)
        }
    }

    function reloadDetailFromModel() {
        win.loadDetail(true)
    }

    function moveSelection(delta) {
        if (win.draftOpen || win.shown.length === 0)
            return
        let pos = win.shownIndex(win.selectedId)
        let next = pos < 0 ? 0 : Math.max(0, Math.min(win.shown.length - 1, pos + delta))
        let target = win.shown[next].id
        if (target !== win.selectedId || win.detailFieldActive()) {
            win.selectBinding(target)
        }
        listView.positionViewAtIndex(next, ListView.Contain)
    }

    function setFilter(changed) {
        if (win.filterChanged === changed)
            return
        win.cancelRecording()
        win.commitPendingFields()
        win.filterChanged = changed
        win.refreshShown()
    }

    function focusSearch() {
        if (win.recording)
            win.cancelRecording()
        searchField.forceInputFocus()
        searchField.selectAll()
    }

    // ------------------------------------------------------------------
    // Committing the detail fields

    function commitName(resetOnFail) {
        let id = win.loadedId
        let binding = win.findBinding(id)
        if (!binding || binding.state === "removed" || binding.actionKind === "opaque")
            return true
        let text = detailNameField.text
        if (text.trim() === binding.description) {
            if (resetOnFail) {
                detailNameField.text = binding.description
                backend.clearEditError()
            }
            return true
        }
        if (backend.changeDescription(id, text))
            return true
        if (resetOnFail) {
            detailNameField.text = binding.description
            backend.clearEditError()
        }
        return false
    }

    function commitCommand(resetOnFail) {
        let id = win.loadedId
        let binding = win.findBinding(id)
        if (!binding || binding.state === "removed" || binding.actionKind !== "exec")
            return true
        let text = detailCommandField.text
        if (text.trim() === binding.action) {
            if (resetOnFail) {
                detailCommandField.text = binding.action
                backend.clearEditError()
            }
            return true
        }
        if (backend.changeCommand(id, text))
            return true
        if (resetOnFail) {
            detailCommandField.text = binding.action
            backend.clearEditError()
        }
        return false
    }

    function commitKeys(resetOnFail) {
        let id = win.loadedId
        let binding = win.findBinding(id)
        if (!binding || binding.state === "removed" || binding.actionKind === "opaque")
            return true
        let text = detailKeysField.text
        if (backend.normalizeKeys(text) === binding.keys) {
            if (resetOnFail) {
                detailKeysField.text = binding.keys
                backend.clearEditError()
            }
            win.updateDetailConflicts(binding)
            return true
        }
        if (backend.changeKeys(id, text))
            return true
        if (resetOnFail) {
            detailKeysField.text = binding.keys
            win.updateDetailConflicts(binding)
            backend.clearEditError()
        }
        return false
    }

    // Escape in a field throws away what was typed there and leaves the field,
    // without committing it to the backend.
    function cancelKeysField() {
        let binding = win.findBinding(win.loadedId)
        if (binding) {
            detailKeysField.text = binding.keys
            win.updateDetailConflicts(binding)
        }
        backend.clearEditError()
        keyCatcher.forceActiveFocus()
    }

    function cancelNameField() {
        let binding = win.findBinding(win.loadedId)
        if (binding)
            detailNameField.text = binding.description
        backend.clearEditError()
        keyCatcher.forceActiveFocus()
    }

    function cancelCommandField() {
        let binding = win.findBinding(win.loadedId)
        if (binding)
            detailCommandField.text = binding.actionKind === "exec" ? binding.action : ""
        backend.clearEditError()
        keyCatcher.forceActiveFocus()
    }

    function commitPendingFields() {
        if (win.draftOpen)
            return true
        let ok = win.commitName(false)
        if (!win.commitCommand(false))
            ok = false
        if (!win.commitKeys(false))
            ok = false
        if (!ok) {
            keyCatcher.forceActiveFocus()
        }
        return ok
    }

    // ------------------------------------------------------------------
    // Actions

    function saveNow() {
        if (backend.scanning || backend.saving)
            return
        if (win.draftOpen) {
            if (win.draftHasContent) {
                if (!win.addDraft())
                    return
            } else if (!win.commitPendingFields()) {
                return
            }
        } else if (!win.commitPendingFields()) {
            return
        }
        if (!backend.dirty)
            return
        backend.save()
    }

    function quitRequested() {
        if (backend.dirty || win.hasPendingEdit)
            quitDialog.open()
        else
            Qt.quit()
    }

    function forceQuit() {
        win.allowClose = true
        quitDialog.close()
        Qt.quit()
    }

    function saveFromDialog() {
        quitDialog.close()
        win.saveNow()
    }

    function toggleHelp() {
        if (help.opened) {
            help.close()
        } else {
            win.cancelRecording()
            help.open()
        }
    }

    function newDraft() {
        if (backend.scanning)
            return
        win.cancelRecording()
        win.commitPendingFields()
        backend.clearEditError()
        keyCatcher.forceActiveFocus()
        draftKeysField.text = ""
        draftNameField.text = ""
        draftCommandField.text = ""
        win.draftConflicts = []
        win.recorderPreview = ""
        win.recorderError = ""
        win.draftFolder = (win.folderFilter !== "all" && win.folderExists(win.folderFilter))
                ? win.folderFilter : "default"
        win.draftOpen = true
        Qt.callLater(function() {
            if (win.draftOpen)
                draftKeysField.forceInputFocus()
        })
    }

    function closeDraftSilently() {
        win.recording = false
        win.recordingTarget = ""
        win.recorderPreview = ""
        win.recorderError = ""
        win.recorderPending = ""
        win.draftOpen = false
    }

    function closeDraft() {
        if (!win.draftOpen)
            return
        win.cancelRecording()
        win.closeDraftSilently()
        backend.clearEditError()
        keyCatcher.forceActiveFocus()
    }

    function addDraft() {
        if (!win.draftOpen)
            return false
        let id = backend.addBinding(draftKeysField.text, draftNameField.text, draftCommandField.text)
        if (id === "")
            return false
        if (win.draftFolder !== "default" && win.folderExists(win.draftFolder))
            backend.setBindingFolder(id, win.draftFolder)
        win.recording = false
        win.recordingTarget = ""
        win.recorderPreview = ""
        win.recorderError = ""
        win.recorderPending = ""
        win.draftOpen = false
        keyCatcher.forceActiveFocus()
        win.selectedId = id
        win.loadDetail(true)
        win.refreshShown()
        let pos = win.shownIndex(id)
        if (pos >= 0) {
            listView.currentIndex = pos
            listView.positionViewAtIndex(pos, ListView.Contain)
        }
        return true
    }

    function removeSelected() {
        if (win.draftOpen || !win.hasSelection || win.current.state === "removed")
            return
        win.cancelRecording()
        win.commitPendingFields()
        backend.removeBinding(win.current.id)
    }

    function restoreSelected() {
        if (win.draftOpen || !win.hasSelection)
            return
        let state = win.current.state
        if (state !== "modified" && state !== "removed")
            return
        win.cancelRecording()
        keyCatcher.forceActiveFocus()
        backend.restoreBinding(win.current.id)
    }

    function primaryAction() {
        if (!win.canSingleKey)
            return
        if (win.draftOpen) {
            win.addDraft()
            return
        }
        if (!win.hasSelection) {
            win.newDraft()
            return
        }
        if (win.current.state === "removed") {
            win.restoreSelected()
            return
        }
        if (win.current.actionKind === "opaque")
            return
        win.startRecording("detail")
    }

    function escapeAction() {
        if (folderDialog.opened) {
            folderDialog.close()
        } else if (quitDialog.opened) {
            quitDialog.close()
        } else if (help.opened) {
            help.close()
        } else if (win.draftOpen) {
            win.closeDraft()
        } else if (searchField.text !== "" || win.filterChanged || win.folderFilter !== "all") {
            searchField.text = ""
            win.filterChanged = false
            win.folderFilter = "all"
            backend.clearEditError()
            win.refreshShown()
            keyCatcher.forceActiveFocus()
        }
    }

    // ------------------------------------------------------------------
    // Folders

    function openNewFolderDialog() {
        if (backend.scanning)
            return
        win.cancelRecording()
        win.commitPendingFields()
        backend.clearEditError()
        win.editingFolderId = ""
        folderNameField.text = ""
        folderDialog.open()
        Qt.callLater(function() {
            if (folderDialog.opened)
                folderNameField.forceInputFocus()
        })
    }

    function openEditFolderDialog() {
        if (win.folderFilter === "all" || win.folderFilter === "default"
                || !win.folderExists(win.folderFilter))
            return
        win.cancelRecording()
        win.commitPendingFields()
        backend.clearEditError()
        win.editingFolderId = win.folderFilter
        folderNameField.text = win.folderName(win.folderFilter)
        folderDialog.open()
        Qt.callLater(function() {
            if (folderDialog.opened)
                folderNameField.forceInputFocus()
        })
    }

    function submitFolderDialog() {
        if (win.editingFolderId === "") {
            let id = backend.addFolder(folderNameField.text)
            if (id === "")
                return
            folderDialog.close()
            win.folderFilter = id
            win.refreshShown()
        } else {
            if (!backend.renameFolder(win.editingFolderId, folderNameField.text))
                return
            folderDialog.close()
            win.refreshShown()
        }
    }

    function deleteFolderFromDialog() {
        let id = win.editingFolderId
        if (id === "" || id === "default")
            return
        if (!backend.removeFolder(id))
            return
        folderDialog.close()
        if (win.folderFilter === id)
            win.folderFilter = "default"
        win.refreshShown()
    }

    // ------------------------------------------------------------------
    // Recording a shortcut

    function startRecording(target) {
        if (backend.scanning)
            return
        win.recorderPreview = ""
        win.recorderError = ""
        win.recorderPending = ""
        backend.clearEditError()
        win.recordingTarget = target
        win.recording = true
        Qt.callLater(function() {
            if (!win.recording)
                return
            if (win.recordingTarget === "draft") {
                if (win.draftOpen)
                    draftRecorder.forceActiveFocus()
            } else if (detailRecorder.visible) {
                detailRecorder.forceActiveFocus()
            }
        })
    }

    function cancelRecording() {
        if (!win.recording)
            return
        win.recording = false
        win.recordingTarget = ""
        win.recorderPreview = ""
        win.recorderError = ""
        win.recorderPending = ""
        keyCatcher.forceActiveFocus()
    }

    function recorderKey(event) {
        let key = event.key
        if (KeyCode.isModifierKey(key)) {
            // Holding modifiers changes the preview, but a pending chord from
            // the previous press stays armed for the confirming press.
            win.recorderPreview = KeyCode.modifiersOnly(KeyCode.modifierFlags(event.modifiers, key))
            win.recorderError = ""
            event.accepted = true
            return
        }
        let mainModifiers = Qt.ShiftModifier | Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier
        if (key === Qt.Key_Escape && (event.modifiers & mainModifiers) === 0) {
            win.cancelRecording()
            event.accepted = true
            return
        }
        let chord = KeyCode.chordFromKey(key, event.modifiers)
        if (chord === "") {
            win.recorderError = "unsupported-key"
            event.accepted = true
            return
        }
        win.recorderPreview = chord
        let verdict = backend.validateKeys(chord)
        if (verdict !== "") {
            win.recorderError = verdict
            win.recorderPending = ""
            event.accepted = true
            return
        }
        // A shortcut that is already taken asks for a second press before it
        // moves; any other chord replaces the pending one.
        if (win.recorderPending === chord) {
            win.applyRecorded(chord)
            event.accepted = true
            return
        }
        let exclude = win.recordingTarget === "detail" ? win.loadedId : ""
        if (backend.conflicts(chord, exclude).length > 0) {
            win.recorderPending = chord
            win.recorderError = ""
            event.accepted = true
            return
        }
        win.applyRecorded(chord)
        event.accepted = true
    }

    function applyRecorded(chord) {
        let target = win.recordingTarget
        win.recording = false
        win.recordingTarget = ""
        win.recorderPreview = ""
        win.recorderError = ""
        win.recorderPending = ""
        keyCatcher.forceActiveFocus()
        if (target === "draft") {
            if (!win.draftOpen)
                return
            draftKeysField.text = chord
            win.draftConflicts = backend.conflicts(chord, "")
            backend.clearEditError()
            Qt.callLater(function() {
                if (win.draftOpen)
                    draftNameField.forceInputFocus()
            })
        } else {
            let binding = win.findBinding(win.loadedId)
            if (!binding)
                return
            if (backend.changeKeys(binding.id, chord)) {
                win.loadDetail(true)
            }
        }
    }

    function recorderConflicts() {
        if (!win.recording || win.recorderPreview === "")
            return []
        let exclude = win.recordingTarget === "detail" ? win.loadedId : ""
        return backend.conflicts(win.recorderPreview, exclude)
    }

    function recorderConflictText() {
        let list = win.recorderConflicts()
        if (list.length === 0)
            return ""
        let names = []
        for (let i = 0; i < list.length; ++i)
            names.push(list[i].shownDescription)
        return qsTr("Already used by %1. Press the same shortcut again to replace it, or Esc to cancel.").arg(names.join(", "))
    }

    // Clicking the on-screen keyboard builds the chord directly. Valid
    // detail chords commit at once; partial ones stay in the field so the
    // next click can finish them.
    function applyKeyboardChord(target, chord) {
        if (chord === "")
            return
        if (target === "draft") {
            if (!win.draftOpen)
                return
            draftKeysField.text = chord
            win.draftConflicts = backend.conflicts(chord, "")
            backend.clearEditError()
            return
        }
        if (!win.hasSelection || win.current.state === "removed"
                || win.current.actionKind === "opaque" || backend.scanning)
            return
        detailKeysField.text = chord
        win.updateDetailConflicts(win.findBinding(win.loadedId))
        backend.clearEditError()
        if (backend.validateKeys(chord) === "")
            win.commitKeys(false)
    }

    function conflictText(list) {
        if (!list || list.length === 0)
            return ""
        let names = []
        for (let i = 0; i < list.length; ++i)
            names.push(list[i].shownDescription)
        return qsTr("Already used by %1. Using this shortcut replaces it.").arg(names.join(", "))
    }

    function stateLabel(state) {
        switch (state) {
        case "modified": return qsTr("Modified")
        case "custom": return qsTr("Custom")
        case "removed": return qsTr("Removed")
        default: return qsTr("Default")
        }
    }

    function stateColor(state) {
        return state === "removed" ? win.mutedColor : theme.accent
    }

    function editErrorText(code) {
        switch (code) {
        case "empty": return qsTr("Enter a shortcut, for example SUPER + F.")
        case "needs-key": return qsTr("Add one key after the modifier, for example SUPER + F.")
        case "bad-key": return qsTr("That is not a shortcut Chords understands. Use modifiers and one key, like SUPER + F.")
        case "needs-modifier": return qsTr("Hold Super, Ctrl, Alt or Shift with another key.")
        case "needs-name": return qsTr("Give the shortcut a name.")
        case "needs-command": return qsTr("Enter the command to run.")
        case "builtin-action": return qsTr("This action is built into Hyprland and can't be edited here.")
        case "needs-folder-name": return qsTr("Enter a folder name.")
        case "folder-exists": return qsTr("A folder with that name already exists.")
        case "unsupported-key": return qsTr("That key can't be recorded. Type the shortcut instead.")
        default: return code
        }
    }

    // ------------------------------------------------------------------
    // Window-level keys. Everything single-key is off while typing.

    Shortcut { sequence: "Q"; enabled: win.canSingleKey; onActivated: win.quitRequested() }
    Shortcut { sequence: "?"; enabled: !win.typing && !quitDialog.opened; onActivated: win.toggleHelp() }
    Shortcut { sequence: "Escape"; enabled: !win.typing; onActivated: win.escapeAction() }

    Shortcut { sequence: "Space"; enabled: win.canSingleKey; onActivated: win.primaryAction() }
    Shortcut { sequence: "N"; enabled: win.canSingleKey; onActivated: win.newDraft() }
    Shortcut { sequence: "Up"; enabled: win.canSingleKey; onActivated: win.moveSelection(-1) }
    Shortcut { sequence: "Down"; enabled: win.canSingleKey; onActivated: win.moveSelection(1) }
    Shortcut { sequence: "S"; enabled: win.canSingleKey; onActivated: win.saveNow() }
    Shortcut { sequence: "R"; enabled: win.canSingleKey; onActivated: win.restoreSelected() }
    Shortcut { sequence: "Delete"; enabled: win.canSingleKey; onActivated: win.removeSelected() }
    Shortcut { sequence: "A"; enabled: win.canSingleKey; onActivated: win.setFilter(false) }
    Shortcut { sequence: "C"; enabled: win.canSingleKey; onActivated: win.setFilter(true) }
    Shortcut { sequence: "/"; enabled: win.canSingleKey; onActivated: win.focusSearch() }
    Shortcut { sequence: "F"; enabled: win.canSingleKey; onActivated: win.openNewFolderDialog() }

    Shortcut { sequence: "Ctrl+S"; enabled: win.commandKeys; onActivated: win.saveNow() }
    Shortcut { sequence: "Ctrl+F"; enabled: win.commandKeys; onActivated: win.focusSearch() }
    Shortcut { sequence: "Ctrl+Z"; enabled: win.canSingleKey; onActivated: backend.undo() }
    Shortcut { sequence: "Ctrl+Shift+Z"; enabled: win.canSingleKey; onActivated: backend.redo() }

    onClosing: function(close) {
        if ((backend.dirty || win.hasPendingEdit) && !win.allowClose) {
            close.accepted = false
            quitDialog.open()
        }
    }

    Component.onCompleted: {
        win.refreshShown()
        win.loadDetail(true)
        keyCatcher.forceActiveFocus()
    }

    Connections {
        target: backend
        function onBindingsChanged() {
            win.refreshShown()
            win.loadDetail(false)
        }
        function onFoldersChanged() {
            if (win.folderFilter !== "all" && !win.folderExists(win.folderFilter))
                win.folderFilter = "default"
            if (!win.folderExists(win.draftFolder))
                win.draftFolder = "default"
            win.refreshShown()
        }
    }

    // Holds focus whenever no field, recorder or popup needs the keyboard.
    // Single-key commands are Shortcuts; '?' is checked here as text so it
    // works on layouts where question mark is not Shift+Slash.
    Item {
        id: keyCatcher
        anchors.fill: parent
        focus: true
        z: -1
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        Keys.onPressed: function(event) {
            // The help popup does not take focus, so these arrive here even
            // while it is open. The text check keeps '?' working on layouts
            // where it is not Shift+Slash.
            if ((event.text === "?" || event.key === Qt.Key_Question) && !win.typing && !quitDialog.opened) {
                win.toggleHelp()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape && help.opened) {
                help.close()
                event.accepted = true
            } else if (help.opened && (event.key === Qt.Key_Up || event.key === Qt.Key_Down)) {
                const step = event.key === Qt.Key_Down ? 48 : -48
                const limit = Math.max(0, helpFlick.contentHeight - helpFlick.height)
                helpFlick.contentY = Math.max(0, Math.min(limit, helpFlick.contentY + step))
                event.accepted = true
            }
        }
    }

    // ------------------------------------------------------------------
    // Header

    Rectangle {
        id: header
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 58
        color: theme.background
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 16
                spacing: 8

                Label {
                    text: qsTr("Chords")
                    color: theme.foreground
                    font.pixelSize: 20
                    font.weight: Font.Bold
                }
                Label {
                    visible: win.width >= 960
                    text: qsTr("Hyprland keybindings")
                    color: win.mutedColor
                    font.pixelSize: 12
                }
                Item { Layout.fillWidth: true }
                Label {
                    objectName: "dirtyLabel"
                    visible: (backend.dirty || win.hasPendingEdit) && !backend.scanning
                    text: qsTr("Unsaved changes")
                    color: theme.accent
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.maximumWidth: 180
                }
                Label {
                    objectName: "scanLabel"
                    visible: backend.scanning
                    text: qsTr("Reading…")
                    color: win.mutedColor
                    font.pixelSize: 12
                }
                AppButton {
                    objectName: "undoButton"
                    compact: true
                    text: qsTr("Undo")
                    enabled: backend.canUndo && !win.recording
                    onClicked: backend.undo()
                }
                AppButton {
                    objectName: "redoButton"
                    compact: true
                    text: qsTr("Redo")
                    enabled: backend.canRedo && !win.recording
                    onClicked: backend.redo()
                }
                AppButton {
                    objectName: "resetButton"
                    compact: true
                    text: qsTr("Reset all")
                    enabled: backend.canResetAll && !backend.scanning && !win.recording
                    onClicked: backend.resetAll()
                }
                AppButton {
                    objectName: "saveButton"
                    compact: true
                    primary: true
                    text: qsTr("Save")
                    enabled: (backend.dirty || win.hasPendingEdit) && !backend.scanning && !backend.saving
                    onClicked: win.saveNow()
                }
            AppButton {
                objectName: "helpButton"
                compact: true
                text: "?"
                onClicked: win.toggleHelp()
            }
        }
    }
    Rectangle {
        id: headerLine
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: header.bottom
        height: 1
        color: win.hairline
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true
    }

    // Banners sit between the header and the panes, so the panes keep their
    // full height when there is nothing to report.
    ColumnLayout {
        id: banners
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: headerLine.bottom
        spacing: 6
        visible: backend.error !== "" || backend.scanWarning !== "" || backend.saveError !== ""
                 || backend.reloadError !== "" || backend.folderError !== ""
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        // Error reading the configuration
        Rectangle {
            visible: backend.error !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 8
            implicitHeight: errorRow.implicitHeight + 16
            radius: theme.radius
            color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.10)
            border.width: 1
            border.color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.45)
            RowLayout {
                id: errorRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 10
                Label {
                    objectName: "errorBanner"
                    Layout.fillWidth: true
                    text: backend.error
                    color: theme.foreground
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
                AppButton {
                    compact: true
                    text: qsTr("Try again")
                    onClicked: backend.reload()
                }
            }
        }

        // Partial scan warning
        Rectangle {
            visible: backend.scanWarning !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 8
            implicitHeight: warningLabel.implicitHeight + 16
            radius: theme.radius
            color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.10)
            border.width: 1
            border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.4)
            Label {
                id: warningLabel
                objectName: "scanBanner"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                text: backend.scanWarning
                color: theme.foreground
                wrapMode: Text.Wrap
                font.pixelSize: 13
            }
        }

        // Folder metadata failed to read or write
        Rectangle {
            visible: backend.folderError !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 8
            implicitHeight: folderErrorRow.implicitHeight + 16
            radius: theme.radius
            color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.10)
            border.width: 1
            border.color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.45)
            RowLayout {
                id: folderErrorRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 10
                Label {
                    objectName: "folderErrorBanner"
                    Layout.fillWidth: true
                    text: backend.folderError
                    color: theme.foreground
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
                AppButton {
                    compact: true
                    text: qsTr("Dismiss")
                    onClicked: backend.clearFolderError()
                }
            }
        }

        // Save refused or failed
        Rectangle {
            visible: backend.saveError !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 8
            implicitHeight: saveRow.implicitHeight + 16
            radius: theme.radius
            color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.10)
            border.width: 1
            border.color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.45)
            RowLayout {
                id: saveRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 10
                Label {
                    objectName: "saveErrorBanner"
                    Layout.fillWidth: true
                    text: backend.saveError
                    color: theme.foreground
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                }
                AppButton {
                    compact: true
                    text: qsTr("Dismiss")
                    onClicked: backend.clearSaveError()
                }
            }
        }

        // Saved, but Hyprland complained
        Rectangle {
            visible: backend.reloadError !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            implicitHeight: reloadCol.implicitHeight + 18
            radius: theme.radius
            color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.10)
            border.width: 1
            border.color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.45)
            ColumnLayout {
                id: reloadCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Saved, but Hyprland reported a problem")
                        color: theme.foreground
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                    AppButton {
                        objectName: "retryReloadButton"
                        compact: true
                        text: qsTr("Retry reload")
                        onClicked: backend.retryReload()
                    }
                    AppButton {
                        objectName: "undoSaveButton"
                        compact: true
                        danger: true
                        visible: backend.canRevertLastSave
                        text: qsTr("Undo save")
                        onClicked: backend.revertLastSave()
                    }
                }
                Label {
                    objectName: "reloadErrorBanner"
                    Layout.fillWidth: true
                    text: backend.reloadError
                    color: theme.foreground
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                }
            }
        }
    }

    // ------------------------------------------------------------------
    // Two panes

    RowLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: banners.visible ? banners.bottom : headerLine.bottom
        anchors.bottom: parent.bottom
        spacing: 0
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        // Left: search, filters and the list
        Rectangle {
            Layout.preferredWidth: 364
            Layout.minimumWidth: 320
            Layout.fillHeight: true
            color: win.panelColor

            Rectangle {
                width: 1
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                color: win.hairline
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                AppField {
                    id: searchField
                    objectName: "searchField"
                    tabStop: !win.draftOpen
                    onFocusActivity: function(active) { win.noteFieldFocus(active) }
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search shortcuts or keys")
                    onTextEdited: {
                        backend.clearEditError()
                        win.refreshShown()
                    }
                    onEscaped: {
                        searchField.text = ""
                        win.refreshShown()
                        keyCatcher.forceActiveFocus()
                    }
                }

                RowLayout {
                    spacing: 6
                    Flickable {
                        id: folderFlick
                        objectName: "folderBar"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 30
                        contentWidth: folderRow.width
                        contentHeight: folderRow.height
                        clip: true
                        flickableDirection: Flickable.HorizontalFlick
                        boundsBehavior: Flickable.StopAtBounds

                        Row {
                            id: folderRow
                            spacing: 6

                            FilterTab {
                                objectName: "folder_all"
                                label: qsTr("All folders")
                                count: win.allCount
                                active: win.folderFilter === "all"
                                onClicked: win.setFolderFilter("all")
                            }

                            Repeater {
                                model: backend.folders
                                delegate: FilterTab {
                                    required property var modelData
                                    objectName: "folder_" + modelData.id
                                    label: modelData.name
                                    count: modelData.count
                                    active: win.folderFilter === modelData.id
                                    onClicked: win.setFolderFilter(modelData.id)
                                }
                            }
                        }
                    }
                    AppButton {
                        objectName: "editFolderButton"
                        visible: win.folderFilter !== "all" && win.folderFilter !== "default"
                        enabled: !backend.scanning
                        compact: true
                        text: qsTr("Edit")
                        onClicked: win.openEditFolderDialog()
                    }
                    AppButton {
                        objectName: "newFolderButton"
                        enabled: !backend.scanning
                        compact: true
                        text: qsTr("+ Folder")
                        onClicked: win.openNewFolderDialog()
                    }
                }

                RowLayout {
                    spacing: 6
                    FilterTab {
                        objectName: "filterAll"
                        label: qsTr("All")
                        count: win.allCount
                        active: !win.filterChanged
                        onClicked: win.setFilter(false)
                    }
                    FilterTab {
                        objectName: "filterChanged"
                        label: qsTr("Changed")
                        count: win.changedCount
                        active: win.filterChanged
                        onClicked: win.setFilter(true)
                    }
                    Item { Layout.fillWidth: true }
                }

                AppButton {
                    objectName: "addButton"
                    Layout.fillWidth: true
                    text: qsTr("New binding")
                    enabled: !backend.scanning
                    onClicked: win.newDraft()
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ListView {
                        id: listView
                        objectName: "bindingList"
                        anchors.fill: parent
                        anchors.topMargin: 2
                        clip: true
                        spacing: 2
                        model: win.shown
                        currentIndex: -1
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {
                policy: helpFlick.contentHeight > helpFlick.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }

                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            required property int index
                            readonly property bool isCurrent: win.selectedId === row.modelData.id && !win.draftOpen

                            width: ListView.view.width
                            height: 62
                            radius: Math.min(4, theme.radius)
                            color: row.isCurrent ? win.selectionColor
                                 : rowMouse.containsMouse ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.055)
                                                    : "transparent"
                            opacity: row.modelData.state === "removed" ? 0.6 : 1

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 10
                                spacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 5

                                    Label {
                                        Layout.fillWidth: true
                                        text: row.modelData.shownDescription
                                        color: theme.foreground
                                        font.pixelSize: 14
                                        font.weight: row.isCurrent ? Font.DemiBold : Font.Medium
                                        font.strikeout: row.modelData.state === "removed"
                                        elide: Text.ElideRight
                                    }
                                    ChordCaps {
                                        keys: row.modelData.keys
                                        pixelSize: 11
                                    }
                                }
                                Label {
                                    visible: row.modelData.state !== "default"
                                    Layout.alignment: Qt.AlignTop | Qt.AlignTrailing
                                    Layout.topMargin: 4
                                    text: win.stateLabel(row.modelData.state)
                                    color: win.stateColor(row.modelData.state)
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                            }

                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                preventStealing: true
                                onClicked: win.selectBinding(row.modelData.id)
                            }
                        }
                    }

                    Label {
                        objectName: "emptyList"
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.margins: 24
                        visible: !backend.scanning && win.shown.length === 0
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: (searchField.text !== "" || win.filterChanged || win.folderFilter !== "all")
                              ? qsTr("No shortcuts match.")
                              : qsTr("No shortcuts yet. Press N to add one.")
                        color: win.mutedColor
                        font.pixelSize: 13
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Saved to %1").arg(backend.bindingsFileDisplay)
                    elide: Text.ElideMiddle
                    color: win.mutedColor
                    opacity: 0.8
                    font.pixelSize: 11
                }
            }
        }

        // Right: the selected binding, or the new-binding draft
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // Scanning the configuration
            ColumnLayout {
                anchors.centerIn: parent
                visible: backend.scanning && !win.hasSelection && !win.draftOpen
                spacing: 12

                BusyIndicator {
                    Layout.alignment: Qt.AlignHCenter
                    running: parent.visible
                    implicitWidth: 36
                    implicitHeight: 36
                    Material.accent: theme.accent
                }
                Label {
                    objectName: "scanningText"
                    text: qsTr("Reading your Hyprland keybindings…")
                    color: win.mutedColor
                    font.pixelSize: 14
                }
            }

            // Nothing selected
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 80, 420)
                visible: !backend.scanning && !win.hasSelection && !win.draftOpen
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: backend.bindings.length === 0 ? qsTr("No shortcuts found") : qsTr("Nothing selected")
                    color: theme.foreground
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Pick a shortcut on the left, or press N to add one.")
                    color: win.mutedColor
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
            }

            // ------------------------------------------------------------------
            // The selected binding

            Item {
                id: detailPane
                objectName: "detailPane"
                anchors.fill: parent
                visible: !win.draftOpen && win.hasSelection && !backend.scanning

                ScrollView {
                    id: detailScroll
                    objectName: "detailScroll"
                    anchors.fill: parent
                    clip: true
                    contentWidth: availableWidth
                    ScrollBar.vertical.policy: ScrollBar.AsNeeded

                    ColumnLayout {
                        width: detailScroll.availableWidth
                        spacing: 0

                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: detailColumn.implicitHeight + 52

                            ColumnLayout {
                                id: detailColumn
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 28
                                spacing: 14

                                // Header
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    RowLayout {
                                        spacing: 8
                                        Rectangle {
                                            implicitWidth: stateLabelItem.implicitWidth + 18
                                            implicitHeight: 22
                                            radius: Math.min(4, theme.radius)
                                            color: Qt.rgba(win.stateColor(win.current.state).r, win.stateColor(win.current.state).g,
                                                           win.stateColor(win.current.state).b, 0.13)
                                            border.width: 1
                                            border.color: Qt.rgba(win.stateColor(win.current.state).r, win.stateColor(win.current.state).g,
                                                                  win.stateColor(win.current.state).b, 0.38)
                                            Label {
                                                id: stateLabelItem
                                                objectName: "stateBadge"
                                                anchors.centerIn: parent
                                                text: win.stateLabel(win.current.state)
                                                color: win.stateColor(win.current.state)
                                                font.pixelSize: 11
                                                font.weight: Font.DemiBold
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                    }

                                    Label {
                                        objectName: "detailTitle"
                                        Layout.fillWidth: true
                                        text: win.current.shownDescription
                                        color: theme.foreground
                                        font.pixelSize: 26
                                        font.weight: Font.Bold
                                        font.strikeout: win.current.state === "removed"
                                        wrapMode: Text.Wrap
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        visible: win.current.state === "removed"
                                        text: qsTr("This shortcut is removed. Restore it to bring it back.")
                                        color: win.mutedColor
                                        font.pixelSize: 13
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: win.current.state === "modified" && win.current.baseKeys !== win.current.keys
                                        text: qsTr("Default shortcut: %1").arg(KeyLabels.chordLabel(win.current.baseKeys))
                                        color: win.mutedColor
                                        font.pixelSize: 13
                                        wrapMode: Text.Wrap
                                    }
                                }

                                // Folder
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Label {
                                        text: qsTr("Folder")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Repeater {
                                            model: backend.folders
                                            delegate: FilterTab {
                                                required property var modelData
                                                objectName: "detailFolder_" + modelData.id
                                                label: modelData.name
                                                count: modelData.count
                                                active: win.current.folder === modelData.id
                                                onClicked: {
                                                    if (!win.commitPendingFields())
                                                        return
                                                    backend.setBindingFolder(win.loadedId, modelData.id)
                                                }
                                            }
                                        }
                                    }
                                }

                                // Rejected edit
                                Rectangle {
                                    objectName: "detailError"
                                    Layout.fillWidth: true
                                    visible: backend.editError !== "" && !win.recording
                                    implicitHeight: detailErrorLabel.implicitHeight + 16
                                    radius: theme.radius
                                    color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.10)
                                    border.width: 1
                                    border.color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.42)
                                    Label {
                                        id: detailErrorLabel
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        text: win.editErrorText(backend.editError)
                                        color: theme.foreground
                                        font.pixelSize: 13
                                        wrapMode: Text.Wrap
                                    }
                                }

                                // Removed: only offer to restore
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: win.current.state === "removed"
                                    spacing: 14

                                    ChordCaps {
                                        keys: win.current.keys
                                        pixelSize: 18
                                    }
                                    RowLayout {
                                        spacing: 8
                                        AppButton {
                                            objectName: "restoreRemovedButton"
                                            compact: true
                                            text: qsTr("Restore shortcut")
                                            onClicked: win.restoreSelected()
                                        }
                                    }
                                }

                                // Shortcut
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: win.current.state !== "removed"
                                    spacing: 8

                                    Label {
                                        text: qsTr("Shortcut")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    ChordCaps {
                                        keys: win.current.keys
                                        pixelSize: 18
                                    }
                                    KeyboardPreview {
                                        objectName: "detailKeyboard"
                                        Layout.fillWidth: true
                                        keys: win.recording && win.recordingTarget === "detail"
                                              ? win.recorderPreview : detailKeysField.text
                                        interactive: !win.recording && win.current.actionKind !== "opaque"
                                                     && win.current.state !== "removed" && !backend.scanning
                                        onChordPicked: function(chord) {
                                            if (!win.recording)
                                                win.applyKeyboardChord("detail", chord)
                                        }
                                    }
                                    RowLayout {
                                        spacing: 8
                                        AppButton {
                                            objectName: "recordButton"
                                            compact: true
                                            text: win.recording && win.recordingTarget === "detail" ? qsTr("Cancel recording")
                                                                                                     : qsTr("Record shortcut")
                                            enabled: win.current.actionKind !== "opaque" && !backend.scanning
                                            onClicked: {
                                                if (win.recording && win.recordingTarget === "detail")
                                                    win.cancelRecording()
                                                else
                                                    win.startRecording("detail")
                                            }
                                        }
                                        Label {
                                            text: qsTr("or press Space")
                                            color: win.mutedColor
                                            font.pixelSize: 12
                                        }
                                    }

                                    // The recorder listens to raw keys while it is open.
                                    Rectangle {
                                        id: detailRecorder
                                        objectName: "recorderArea"
                                        Layout.fillWidth: true
                                        visible: win.recording && win.recordingTarget === "detail"
                                        implicitHeight: recorderColumn.implicitHeight + 26
                                        radius: theme.radius
                                        color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.09)
                                        border.width: 2
                                        border.color: theme.accent
                                        activeFocusOnTab: false

                                        Keys.onPressed: function(event) { win.recorderKey(event) }

                                        ColumnLayout {
                                            id: recorderColumn
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.leftMargin: 14
                                            anchors.rightMargin: 14
                                            spacing: 8

                                            ChordCaps {
                                                visible: win.recorderPreview !== ""
                                                keys: win.recorderPreview
                                                pixelSize: 18
                                            }
                                            Label {
                                                visible: win.recorderPreview === ""
                                                text: qsTr("Press the new shortcut…")
                                                color: theme.accent
                                                font.pixelSize: 18
                                                font.weight: Font.DemiBold
                                            }
                                            Label {
                                                visible: win.recorderError !== ""
                                                Layout.fillWidth: true
                                                text: win.editErrorText(win.recorderError)
                                                color: win.dangerColor
                                                font.pixelSize: 12
                                                wrapMode: Text.Wrap
                                            }
                                            Label {
                                                objectName: "recorderConflict"
                                                visible: win.recorderError === "" && win.recorderConflicts().length > 0
                                                Layout.fillWidth: true
                                                text: win.recorderConflictText()
                                                color: theme.foreground
                                                font.pixelSize: 12
                                                wrapMode: Text.Wrap
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: qsTr("Hold Super, Ctrl, Alt or Shift with a key. Esc cancels.")
                                                color: win.mutedColor
                                                font.pixelSize: 12
                                                wrapMode: Text.Wrap
                                            }
                                        }
                                    }

                                    AppField {
                                        id: detailKeysField
                                        tabStop: !win.draftOpen
                                        objectName: "keysField"
                                        onFocusActivity: function(active) { win.noteFieldFocus(active) }
                                        Layout.fillWidth: true
                                        mono: true
                                        placeholderText: qsTr("e.g. SUPER + SHIFT + K")
                                        readOnly: win.current.actionKind === "opaque"
                                        invalid: backend.editError === "bad-key" || backend.editError === "needs-key"
                                                 || backend.editError === "needs-modifier" || backend.editError === "empty"
                                        onTextEdited: {
                                            backend.clearEditError()
                                            win.updateDetailConflicts(win.findBinding(win.loadedId))
                                        }
                                        onEditingFinished: win.commitKeys(true)
                                        onAccepted: win.commitKeys(false)
                                        onEscaped: win.cancelKeysField()
                                    }
                                    Label {
                                        objectName: "detailConflict"
                                        Layout.fillWidth: true
                                        visible: win.detailConflicts.length > 0 && !win.recording
                                        text: win.conflictText(win.detailConflicts)
                                        color: theme.accent
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Type keys like SUPER + F, use the recorder, or click the keyboard. Hyprland may take its own combinations before Chords sees them, so type those here.")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                }

                                // Name
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: win.current.state !== "removed"
                                    spacing: 8

                                    Label {
                                        text: qsTr("Name")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    AppField {
                                        id: detailNameField
                                        tabStop: !win.draftOpen
                                        objectName: "nameField"
                                        onFocusActivity: function(active) { win.noteFieldFocus(active) }
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("What the shortcut does")
                                        readOnly: win.current.actionKind === "opaque"
                                        invalid: backend.editError === "needs-name"
                                        onTextEdited: backend.clearEditError()
                                        onEditingFinished: win.commitName(true)
                                        onAccepted: win.commitName(false)
                                        onEscaped: win.cancelNameField()
                                    }
                                }

                                // Action
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: win.current.state !== "removed"
                                    spacing: 8

                                    Label {
                                        text: qsTr("Action")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }

                                    AppField {
                                        id: detailCommandField
                                        tabStop: !win.draftOpen
                                        objectName: "commandField"
                                        onFocusActivity: function(active) { win.noteFieldFocus(active) }
                                        Layout.fillWidth: true
                                        mono: true
                                        placeholderText: qsTr("Command to run")
                                        visible: win.current.actionKind === "exec"
                                        invalid: backend.editError === "needs-command"
                                        onTextEdited: backend.clearEditError()
                                        onEditingFinished: win.commitCommand(true)
                                        onAccepted: win.commitCommand(false)
                                        onEscaped: win.cancelCommandField()
                                    }

                                    // Lua and built-in actions are shown, not edited.
                                    Rectangle {
                                        Layout.fillWidth: true
                                        visible: win.current.actionKind === "lua"
                                        implicitHeight: luaBox.implicitHeight + 24
                                        radius: theme.radius
                                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04)
                                        border.width: 1
                                        border.color: win.hairline

                                        Label {
                                            id: luaBox
                                            objectName: "luaAction"
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.leftMargin: 12
                                            anchors.rightMargin: 12
                                            text: win.current.action
                                            color: theme.foreground
                                            font.family: "monospace"
                                            font.pixelSize: 12
                                            wrapMode: Text.WrapAnywhere
                                        }
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: win.current.actionKind === "lua"
                                        text: qsTr("This action is written in Lua. You can change its shortcut and name, or remove it.")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        visible: win.current.actionKind === "opaque"
                                        text: qsTr("This action is built into Hyprland and can't be edited here. You can still remove the shortcut, or restore it later.")
                                        color: win.mutedColor
                                        font.pixelSize: 13
                                        wrapMode: Text.Wrap
                                    }
                                }

                                // Footer actions
                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.topMargin: 6
                                    visible: win.current.state !== "removed"
                                    spacing: 8

                                    AppButton {
                                        objectName: "restoreButton"
                                        compact: true
                                        visible: win.current.state === "modified"
                                        text: qsTr("Restore default")
                                        onClicked: win.restoreSelected()
                                    }
                                    Item { Layout.fillWidth: true }
                                    AppButton {
                                        objectName: "deleteButton"
                                        compact: true
                                        danger: true
                                        text: win.current.state === "custom" ? qsTr("Delete binding") : qsTr("Remove shortcut")
                                        onClicked: win.removeSelected()
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ------------------------------------------------------------------
            // The new-binding draft

            Item {
                id: newPanel
                objectName: "newPanel"
                anchors.fill: parent
                visible: win.draftOpen

                ScrollView {
                    id: draftScroll
                    objectName: "draftScroll"
                    anchors.fill: parent
                    clip: true
                    contentWidth: availableWidth
                    ScrollBar.vertical.policy: ScrollBar.AsNeeded

                    ColumnLayout {
                        width: draftScroll.availableWidth
                        spacing: 0

                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: draftColumn.implicitHeight + 52

                            ColumnLayout {
                                id: draftColumn
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 28
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("New binding")
                                        color: theme.foreground
                                        font.pixelSize: 26
                                        font.weight: Font.Bold
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Give it a shortcut, a name and a command. It takes effect when you save.")
                                        color: win.mutedColor
                                        font.pixelSize: 13
                                        wrapMode: Text.Wrap
                                    }
                                }

                                Rectangle {
                                    objectName: "draftError"
                                    Layout.fillWidth: true
                                    visible: backend.editError !== "" && !win.recording
                                    implicitHeight: draftErrorLabel.implicitHeight + 16
                                    radius: theme.radius
                                    color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.10)
                                    border.width: 1
                                    border.color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.42)
                                    Label {
                                        id: draftErrorLabel
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        text: win.editErrorText(backend.editError)
                                        color: theme.foreground
                                        font.pixelSize: 13
                                        wrapMode: Text.Wrap
                                    }
                                }

                                // Shortcut
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Label {
                                        text: qsTr("Shortcut")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    RowLayout {
                                        spacing: 8
                                        AppButton {
                                            objectName: "draftRecordButton"
                                            compact: true
                                            text: win.recording && win.recordingTarget === "draft" ? qsTr("Cancel recording")
                                                                                                  : qsTr("Record shortcut")
                                            onClicked: {
                                                if (win.recording && win.recordingTarget === "draft")
                                                    win.cancelRecording()
                                                else
                                                    win.startRecording("draft")
                                            }
                                        }
                                        Label {
                                            text: qsTr("or type the keys below")
                                            color: win.mutedColor
                                            font.pixelSize: 12
                                        }
                                    }
                                    Rectangle {
                                        id: draftRecorder
                                        objectName: "draftRecorderArea"
                                        Layout.fillWidth: true
                                        visible: win.recording && win.recordingTarget === "draft"
                                        implicitHeight: draftRecorderColumn.implicitHeight + 26
                                        radius: theme.radius
                                        color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.09)
                                        border.width: 2
                                        border.color: theme.accent
                                        activeFocusOnTab: false

                                        Keys.onPressed: function(event) { win.recorderKey(event) }

                                        ColumnLayout {
                                            id: draftRecorderColumn
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.leftMargin: 14
                                            anchors.rightMargin: 14
                                            spacing: 8

                                            ChordCaps {
                                                visible: win.recorderPreview !== ""
                                                keys: win.recorderPreview
                                                pixelSize: 18
                                            }
                                            Label {
                                                visible: win.recorderPreview === ""
                                                text: qsTr("Press the new shortcut…")
                                                color: theme.accent
                                                font.pixelSize: 18
                                                font.weight: Font.DemiBold
                                            }
                                            Label {
                                                visible: win.recorderError !== ""
                                                Layout.fillWidth: true
                                                text: win.editErrorText(win.recorderError)
                                                color: win.dangerColor
                                                font.pixelSize: 12
                                                wrapMode: Text.Wrap
                                            }
                                            Label {
                                                objectName: "draftRecorderConflict"
                                                visible: win.recorderError === "" && win.recorderConflicts().length > 0
                                                Layout.fillWidth: true
                                                text: win.recorderConflictText()
                                                color: theme.foreground
                                                font.pixelSize: 12
                                                wrapMode: Text.Wrap
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: qsTr("Hold Super, Ctrl, Alt or Shift with a key. Esc cancels.")
                                                color: win.mutedColor
                                                font.pixelSize: 12
                                                wrapMode: Text.Wrap
                                            }
                                        }
                                    }
                                    KeyboardPreview {
                                        objectName: "draftKeyboard"
                                        Layout.fillWidth: true
                                        keys: win.recording && win.recordingTarget === "draft"
                                              ? win.recorderPreview : draftKeysField.text
                                        interactive: !win.recording && !backend.scanning
                                        onChordPicked: function(chord) {
                                            if (!win.recording)
                                                win.applyKeyboardChord("draft", chord)
                                        }
                                    }
                                    AppField {
                                        id: draftKeysField
                                        objectName: "draftKeys"
                                        Keys.onBacktabPressed: function(event) {
                                            keyCatcher.forceActiveFocus()
                                            event.accepted = true
                                        }
                                        onFocusActivity: function(active) { win.noteFieldFocus(active) }
                                        Layout.fillWidth: true
                                        mono: true
                                        placeholderText: qsTr("e.g. SUPER + SHIFT + K")
                                        invalid: backend.editError === "bad-key" || backend.editError === "needs-key"
                                                 || backend.editError === "needs-modifier" || backend.editError === "empty"
                                        onTextEdited: {
                                            backend.clearEditError()
                                            win.draftConflicts = backend.conflicts(draftKeysField.text, "")
                                        }
                                        onAccepted: draftNameField.forceInputFocus()
                                        onEscaped: win.closeDraft()
                                    }
                                    Label {
                                        objectName: "draftConflict"
                                        Layout.fillWidth: true
                                        visible: win.draftConflicts.length > 0 && !win.recording
                                        text: win.conflictText(win.draftConflicts)
                                        color: theme.accent
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Type keys like SUPER + SHIFT + K, use the recorder, or click the keyboard. Hyprland may take its own combinations before Chords sees them, so type those here.")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                }

                                // Name
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Label {
                                        text: qsTr("Name")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    AppField {
                                        id: draftNameField
                                        objectName: "draftName"
                                        onFocusActivity: function(active) { win.noteFieldFocus(active) }
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("What the shortcut does")
                                        invalid: backend.editError === "needs-name"
                                        onTextEdited: backend.clearEditError()
                                        onAccepted: draftCommandField.forceInputFocus()
                                        onEscaped: win.closeDraft()
                                    }
                                }

                                // Action
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Label {
                                        text: qsTr("Action")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    AppField {
                                        id: draftCommandField
                                        objectName: "draftCommand"
                                        Keys.onTabPressed: function(event) {
                                            keyCatcher.forceActiveFocus()
                                            event.accepted = true
                                        }
                                        onFocusActivity: function(active) { win.noteFieldFocus(active) }
                                        Layout.fillWidth: true
                                        mono: true
                                        placeholderText: qsTr("Command to run")
                                        invalid: backend.editError === "needs-command"
                                        onTextEdited: backend.clearEditError()
                                        onAccepted: win.addDraft()
                                        onEscaped: win.closeDraft()
                                    }
                                }

                                // Folder
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Label {
                                        text: qsTr("Folder")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Repeater {
                                            model: backend.folders
                                            delegate: FilterTab {
                                                required property var modelData
                                                objectName: "draftFolder_" + modelData.id
                                                label: modelData.name
                                                count: modelData.count
                                                active: win.draftFolder === modelData.id
                                                onClicked: win.draftFolder = modelData.id
                                            }
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.topMargin: 6
                                    spacing: 8
                                    AppButton {
                                        objectName: "draftAdd"
                                        compact: true
                                        primary: true
                                        text: qsTr("Add binding")
                                        onClicked: win.addDraft()
                                    }
                                    AppButton {
                                        objectName: "draftCancel"
                                        compact: true
                                        text: qsTr("Cancel")
                                        onClicked: win.closeDraft()
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Adds it to the list. Save to write the file and reload Hyprland.")
                                        color: win.mutedColor
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ------------------------------------------------------------------
    // Overlays

    // Help: every shortcut the window answers to.
    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: false
        padding: 26
        closePolicy: Popup.NoAutoClose
        enter: Transition {}
        exit: Transition {}
        readonly property real helpMaxHeight: Overlay.overlay ? Math.max(260, Overlay.overlay.height - 32) : 680
        background: Rectangle {
            color: theme.background
            border.color: win.selectionColor
            radius: theme.radius
        }

        contentItem: Flickable {
            id: helpFlick
            implicitWidth: 510
            implicitHeight: Math.min(helpColumn.implicitHeight, help.helpMaxHeight - 52)
            contentWidth: width
            contentHeight: helpColumn.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                policy: helpFlick.contentHeight > helpFlick.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }

            ColumnLayout {
            id: helpColumn
            width: helpFlick.width - 10
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Keyboard shortcuts")
                color: theme.foreground
                font.pixelSize: 20
                font.weight: Font.Bold
            }

            Repeater {
                model: [
                    { chord: "Space", action: qsTr("Record a shortcut, add the draft, or restore a removed shortcut") },
                    { chord: "N", action: qsTr("New binding") },
                    { chord: "F", action: qsTr("New folder") },
                    { chord: "UP", action: qsTr("Select the shortcut above") },
                    { chord: "DOWN", action: qsTr("Select the shortcut below") },
                    { chord: "/", action: qsTr("Search shortcuts") },
                    { chord: "S", action: qsTr("Save and reload Hyprland") },
                    { chord: "R", action: qsTr("Restore the selected shortcut to its default") },
                    { chord: "DELETE", action: qsTr("Remove the selected shortcut") },
                    { chord: "A", action: qsTr("Show all shortcuts") },
                    { chord: "C", action: qsTr("Show only changed shortcuts") },
                    { chord: "CTRL + Z", action: qsTr("Undo") },
                    { chord: "CTRL + SHIFT + Z", action: qsTr("Redo") },
                    { chord: "?", action: qsTr("Show or hide this help") },
                    { chord: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 12

                    Item {
                        Layout.preferredWidth: 128
                        Layout.preferredHeight: helpCaps.implicitHeight
                        ChordCaps {
                            id: helpCaps
                            keys: modelData.chord
                            pixelSize: 11
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 360
                        text: modelData.action
                        color: theme.foreground
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.topMargin: 4
                implicitHeight: 1
                color: win.hairline
            }
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 500
                text: qsTr("Single-key shortcuts pause while you type in a field; Ctrl+S and Escape still work there. Hyprland handles its own bound combinations before Chords sees them, so type those into the shortcut field instead of recording them.")
                color: win.mutedColor
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 500
                text: qsTr("Chords keeps its bindings inside a marked block in ~/.config/hypr/bindings.lua and leaves the rest of that file alone.")
                color: win.mutedColor
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            }
        }
    }

    // Create or edit a folder.
    Popup {
        id: folderDialog
        objectName: "folderDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        closePolicy: Popup.CloseOnEscape
        enter: Transition {}
        exit: Transition {}
        onClosed: {
            backend.clearEditError()
            win.editingFolderId = ""
            keyCatcher.forceActiveFocus()
        }
        background: Rectangle {
            color: theme.background
            border.color: win.selectionColor
            radius: theme.radius
        }

        contentItem: ColumnLayout {
            id: folderDialogFocus
            spacing: 14
            focus: true
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    win.submitFolderDialog()
                    event.accepted = true
                } else if (event.key === Qt.Key_Escape) {
                    folderDialog.close()
                    event.accepted = true
                }
            }

            Label {
                objectName: "folderDialogTitle"
                text: win.editingFolderId === "" ? qsTr("New folder") : qsTr("Rename folder")
                color: theme.foreground
                font.pixelSize: 20
                font.weight: Font.Bold
                wrapMode: Text.Wrap
            }
            AppField {
                id: folderNameField
                objectName: "folderNameField"
                Layout.preferredWidth: 320
                placeholderText: qsTr("Folder name")
                invalid: backend.editError === "needs-folder-name" || backend.editError === "folder-exists"
                onFocusActivity: function(active) { win.noteFieldFocus(active) }
                onTextEdited: backend.clearEditError()
                onAccepted: win.submitFolderDialog()
                onEscaped: folderDialog.close()
            }
            Label {
                objectName: "folderDialogError"
                Layout.preferredWidth: 320
                visible: backend.editError !== ""
                text: win.editErrorText(backend.editError)
                color: win.dangerColor
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                AppButton {
                    objectName: "folderSubmitButton"
                    compact: true
                    primary: true
                    text: win.editingFolderId === "" ? qsTr("Create") : qsTr("Rename")
                    onClicked: win.submitFolderDialog()
                }
                AppButton {
                    objectName: "folderDeleteButton"
                    compact: true
                    danger: true
                    visible: win.editingFolderId !== ""
                    text: qsTr("Delete folder")
                    onClicked: win.deleteFolderFromDialog()
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    objectName: "folderCancelButton"
                    compact: true
                    text: qsTr("Cancel")
                    onClicked: folderDialog.close()
                }
            }
        }
    }

    // Quit with unsaved changes: save first, discard, or stay.
    Popup {
        id: quitDialog
        objectName: "quitDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        closePolicy: Popup.CloseOnEscape
        enter: Transition {}
        exit: Transition {}
        onOpened: Qt.callLater(function() { if (quitDialog.opened) quitFocus.forceActiveFocus() })
        onClosed: keyCatcher.forceActiveFocus()
        background: Rectangle {
            color: theme.background
            border.color: win.selectionColor
            radius: theme.radius
        }

        contentItem: ColumnLayout {
            id: quitFocus
            spacing: 14
            focus: true
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Q) {
                    win.forceQuit()
                    event.accepted = true
                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    win.saveFromDialog()
                    event.accepted = true
                } else if (event.key === Qt.Key_Escape) {
                    quitDialog.close()
                    event.accepted = true
                }
            }

            Label {
                Layout.preferredWidth: 420
                text: qsTr("Unsaved changes")
                color: theme.foreground
                font.pixelSize: 20
                font.weight: Font.Bold
                wrapMode: Text.Wrap
            }
            Label {
                Layout.preferredWidth: 420
                text: qsTr("Save your changes before quitting? Press Return to save, Q again to quit without saving, or Esc to stay.")
                color: win.mutedColor
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                AppButton {
                    objectName: "dialogSaveButton"
                    compact: true
                    primary: true
                    text: qsTr("Save")
                    onClicked: win.saveFromDialog()
                }
                AppButton {
                    objectName: "dialogDiscardButton"
                    compact: true
                    danger: true
                    text: qsTr("Quit without saving")
                    onClicked: win.forceQuit()
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    objectName: "dialogCancelButton"
                    compact: true
                    text: qsTr("Cancel")
                    onClicked: quitDialog.close()
                }
            }
        }
    }
}
