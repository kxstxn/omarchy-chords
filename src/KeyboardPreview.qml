import QtQuick
import QtQuick.Controls
import "keylabels.js" as KeyLabels

// A compact ANSI-style keyboard that previews the current chord and, when
// interactive, builds a new one as its keys are clicked. Modifier keys toggle
// and any other key replaces the main key, keeping the held modifiers.
Rectangle {
    id: root

    property string keys: ""
    property bool interactive: true

    signal chordPicked(string chord)

    readonly property real padding: 12
    readonly property real gap: 4
    readonly property real rowGap: 4
    readonly property real availableWidth: Math.max(0, width - padding * 2)
    readonly property real boardUnits: 18.5
    readonly property real unitWidth: Math.max(10, (availableWidth + gap) / boardUnits)
    readonly property real keyHeight: Math.max(26, Math.min(36, unitWidth * 0.96))
    readonly property var activeTokens: KeyLabels.tokens(keys)

    readonly property var layoutRows: [
        [
            { token: "ESCAPE", units: 1 }, { token: "", units: 0.5 },
            { token: "F1", units: 1 }, { token: "F2", units: 1 },
            { token: "F3", units: 1 }, { token: "F4", units: 1 },
            { token: "", units: 0.5 },
            { token: "F5", units: 1 }, { token: "F6", units: 1 },
            { token: "F7", units: 1 }, { token: "F8", units: 1 },
            { token: "", units: 0.5 },
            { token: "F9", units: 1 }, { token: "F10", units: 1 },
            { token: "F11", units: 1 }, { token: "F12", units: 1 },
            { token: "", units: 0.5 },
            { token: "", units: 0.5 },
            { token: "PRINT", label: "PrtSc", units: 1 },
            { token: "SCROLL_LOCK", label: "ScrLk", units: 1 },
            { token: "PAUSE", label: "Pause", units: 1 }
        ],
        [
            { token: "grave", units: 1 }, { token: "1", units: 1 }, { token: "2", units: 1 },
            { token: "3", units: 1 }, { token: "4", units: 1 }, { token: "5", units: 1 },
            { token: "6", units: 1 }, { token: "7", units: 1 }, { token: "8", units: 1 },
            { token: "9", units: 1 }, { token: "0", units: 1 }, { token: "minus", units: 1 },
            { token: "equal", units: 1 }, { token: "BACKSPACE", units: 2 },
            { token: "", units: 0.5 },
            { token: "INSERT", units: 1 }, { token: "HOME", units: 1 }, { token: "PAGEUP", units: 1 }
        ],
        [
            { token: "TAB", units: 1.5 }, { token: "Q", units: 1 }, { token: "W", units: 1 },
            { token: "E", units: 1 }, { token: "R", units: 1 }, { token: "T", units: 1 },
            { token: "Y", units: 1 }, { token: "U", units: 1 }, { token: "I", units: 1 },
            { token: "O", units: 1 }, { token: "P", units: 1 }, { token: "bracketleft", units: 1 },
            { token: "bracketright", units: 1 }, { token: "backslash", units: 1.5 },
            { token: "", units: 0.5 },
            { token: "DELETE", units: 1 }, { token: "END", units: 1 }, { token: "PAGEDOWN", units: 1 }
        ],
        [
            { token: "CAPSLOCK", units: 1.75 }, { token: "A", units: 1 }, { token: "S", units: 1 },
            { token: "D", units: 1 }, { token: "F", units: 1 }, { token: "G", units: 1 },
            { token: "H", units: 1 }, { token: "J", units: 1 }, { token: "K", units: 1 },
            { token: "L", units: 1 }, { token: "semicolon", units: 1 },
            { token: "apostrophe", units: 1 }, { token: "RETURN", units: 2.25 }
        ],
        [
            { token: "SHIFT", units: 2.25 }, { token: "Z", units: 1 }, { token: "X", units: 1 },
            { token: "C", units: 1 }, { token: "V", units: 1 }, { token: "B", units: 1 },
            { token: "N", units: 1 }, { token: "M", units: 1 }, { token: "comma", units: 1 },
            { token: "period", units: 1 }, { token: "slash", units: 1 }, { token: "SHIFT", units: 2.75 },
            { token: "", units: 0.5 },
            { token: "", units: 1 }, { token: "UP", units: 1 }, { token: "", units: 1 }
        ],
        [
            { token: "CTRL", units: 1.25 }, { token: "SUPER", units: 1.25 },
            { token: "ALT", units: 1.25 }, { token: "SPACE", units: 7.5 },
            { token: "ALT", units: 1.25 }, { token: "SUPER", units: 1.25 },
            { token: "CTRL", units: 1.25 },
            { token: "", units: 0.5 },
            { token: "LEFT", units: 1 }, { token: "DOWN", units: 1 }, { token: "RIGHT", units: 1 }
        ]
    ]

    // Keys like media or mouse buttons have no cap in the layout; show a
    // highlighted cap above the board so the whole chord stays visible.
    readonly property string extraKey: {
        let board = {}
        for (let row = 0; row < layoutRows.length; ++row) {
            for (let i = 0; i < layoutRows[row].length; ++i) {
                const token = layoutRows[row][i].token
                if (token !== "")
                    board[token.toUpperCase()] = true
            }
        }
        let extra = ""
        for (let i = 0; i < activeTokens.length; ++i) {
            const token = activeTokens[i]
            if (KeyLabels.isModifier(token))
                continue
            if (!board[String(token).toUpperCase()])
                extra = KeyLabels.keyLabel(token)
        }
        return extra
    }

    function isActive(token) {
        if (token === "")
            return false
        const upper = String(token).toUpperCase()
        for (let i = 0; i < activeTokens.length; ++i)
            if (String(activeTokens[i]).toUpperCase() === upper)
                return true
        return false
    }

    implicitWidth: 420
    implicitHeight: keyboardColumn.implicitHeight + padding * 2
    radius: Math.min(8, theme.radius)
    color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.025)
    border.width: 1
    border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.10)

    Column {
        id: keyboardColumn
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: root.padding
        anchors.rightMargin: root.padding
        anchors.topMargin: root.padding
        spacing: root.rowGap

        Rectangle {
            visible: root.extraKey !== ""
            width: Math.max(48, extraLabel.implicitWidth + 24)
            height: root.keyHeight
            radius: Math.min(5, theme.radius)
            color: theme.accent

            Label {
                id: extraLabel
                anchors.centerIn: parent
                text: root.extraKey
                color: theme.accentForeground
                font.pixelSize: Math.max(9, Math.round(root.keyHeight * 0.34))
                font.weight: Font.DemiBold
            }
        }

        Repeater {
            model: root.layoutRows
            delegate: Row {
                id: keyRow
                required property var modelData
                spacing: root.gap

                Repeater {
                    model: keyRow.modelData
                    delegate: KeyboardKey {
                        required property var modelData
                        token: modelData.token
                        label: modelData.label || ""
                        units: modelData.units
                        unitWidth: root.unitWidth
                        gap: root.gap
                        keyHeight: root.keyHeight
                        active: root.isActive(modelData.token)
                        interactive: root.interactive
                        onKeyClicked: function(token) {
                            root.chordPicked(KeyLabels.pressKey(root.keys, token))
                        }
                    }
                }
            }
        }
    }
}
