import QtQuick
import QtQuick.Controls
import "keylabels.js" as KeyLabels

// One keycap on the on-screen keyboard. Clicking it is handled by the parent
// preview; highlighted keys follow the accent so the current chord is obvious.
Item {
    id: root

    property string token: ""
    property string label: ""
    property real units: 1
    property real unitWidth: 32
    property real gap: 4
    property real keyHeight: 30
    property bool active: false
    property bool interactive: true

    readonly property bool blank: token === ""
    readonly property bool modifier: KeyLabels.isModifier(token)
    readonly property string keyLabel: label !== "" ? label : KeyLabels.keyLabel(token)
    readonly property int capRadius: Math.min(5, theme.radius)
    readonly property int fontSize: {
        const length = Math.max(1, root.keyLabel.length)
        let size = Math.round(root.keyHeight * 0.30)
        if (length <= 1)
            size = Math.round(root.keyHeight * 0.43)
        else if (length === 2)
            size = Math.round(root.keyHeight * 0.37)
        else if (length <= 4)
            size = Math.round(root.keyHeight * 0.32)
        const byWidth = Math.floor((root.width - 4) / (length * 0.72))
        return Math.max(7, Math.min(size, byWidth))
    }

    signal keyClicked(string token)

    objectName: token === "" ? "" : "key_" + token
    implicitWidth: Math.max(1, units * unitWidth - gap)
    implicitHeight: keyHeight
    width: implicitWidth
    height: implicitHeight

    Rectangle {
        id: cap
        anchors.fill: parent
        visible: !root.blank
        radius: root.capRadius
        clip: true
        color: {
            if (root.active)
                return mouse.pressed ? Qt.darker(theme.accent, 1.12) : theme.accent
            if (mouse.pressed)
                return Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.17)
            if (mouse.containsMouse && root.interactive)
                return Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.11)
            return Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b,
                            root.modifier ? 0.045 : 0.07)
        }
        border.width: root.active ? 0 : 1
        border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b,
                              root.modifier ? 0.13 : 0.17)
        opacity: root.interactive || root.active ? 1 : 0.78

        Behavior on color {
            ColorAnimation { duration: 90 }
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: root.active ? 2 : 1
            color: root.active ? Qt.rgba(0, 0, 0, 0.18) : Qt.rgba(0, 0, 0, 0.15)
        }

        Label {
            anchors.fill: parent
            anchors.leftMargin: 1
            anchors.rightMargin: 1
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: root.keyLabel
            elide: Text.ElideRight
            maximumLineCount: 1
            color: root.active ? theme.accentForeground
                               : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b,
                                          root.modifier ? 0.72 : 0.94)
            font.pixelSize: root.fontSize
            font.weight: root.active || !root.modifier ? Font.DemiBold : Font.Medium
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: root.interactive && !root.blank
        hoverEnabled: true
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.keyClicked(root.token)
    }
}
