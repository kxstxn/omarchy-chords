import QtQuick
import QtQuick.Controls

// A plain single-line field with our own frame, so its border, fill and height
// match the rest of the window instead of Material's underline. It is one tab
// stop: Escape leaves the field (which commits it), never closes the window.
FocusScope {
    id: root
    property alias text: input.text
    property string placeholderText: ""
    property bool mono: false
    property bool invalid: false
    property bool readOnly: false
    property bool tabStop: true
    property int pixelSize: 14
    property alias inputItem: input
    property color dangerColor: theme.colors.red || theme.foreground

    signal accepted()
    signal editingFinished()
    signal textEdited()
    signal escaped()
    signal focusActivity(bool active)

    implicitWidth: 220
    implicitHeight: 40
    activeFocusOnTab: !readOnly && tabStop
    onActiveFocusChanged: if (!readOnly) focusActivity(activeFocus)

    function selectAll() {
        input.selectAll()
    }

    function forceInputFocus() {
        input.forceActiveFocus()
    }

    Rectangle {
        anchors.fill: parent
        radius: Math.min(4, theme.radius)
        color: root.readOnly ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.025)
                             : input.activeFocus ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.075)
                                                 : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04)
        border.width: 1
        border.color: root.invalid ? root.dangerColor
                    : input.activeFocus ? theme.accent
                                        : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.17)
    }

    Label {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 13
        anchors.rightMargin: 13
        anchors.verticalCenter: parent.verticalCenter
        visible: input.text.length === 0
        text: root.placeholderText
        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.42)
        font.pixelSize: root.pixelSize
        font.family: root.mono ? "monospace" : ""
        elide: Text.ElideRight
    }

    TextInput {
        id: input
        anchors.fill: parent
        anchors.leftMargin: 13
        anchors.rightMargin: 13
        verticalAlignment: TextInput.AlignVCenter
        color: root.readOnly ? (theme.colors.muted || theme.foreground) : theme.foreground
        selectionColor: theme.accent
        selectedTextColor: theme.accentForeground
        font.pixelSize: root.pixelSize
        font.family: root.mono ? "monospace" : ""
        readOnly: root.readOnly
        activeFocusOnTab: false
        selectByMouse: true
        clip: true
        focus: true

        onTextEdited: root.textEdited()
        onAccepted: root.accepted()
        onActiveFocusChanged: {
            if (!activeFocus)
                root.editingFinished()
        }
        Keys.onEscapePressed: function(event) {
            if (!root.readOnly) {
                // The owner moves focus away (usually to the window), which
                // commits the field. Don't clear focus on the input itself:
                // that would stop Tab from ever focusing it again.
                root.escaped()
                event.accepted = true
            }
        }
    }

    // Clicking anywhere on the frame puts the caret in the field.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        enabled: !root.readOnly
        onPressed: function(mouse) {
            input.forceActiveFocus()
            mouse.accepted = false
        }
    }
}
