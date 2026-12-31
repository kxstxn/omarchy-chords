import QtQuick
import QtQuick.Controls

// One physical-looking key. Used in shortcut rows, the detail header and the
// help popup, so every key reads the same everywhere.
Rectangle {
    id: root
    property string label: ""
    property int pixelSize: 12
    property bool modifier: false

    implicitWidth: labelItem.implicitWidth + Math.round(pixelSize * 1.05)
    implicitHeight: Math.round(pixelSize * 2.05)
    radius: Math.min(4, theme.radius)
    color: modifier ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.055)
                    : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.10)
    border.width: 1
    border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, modifier ? 0.14 : 0.2)

    Label {
        id: labelItem
        anchors.centerIn: parent
        text: root.label
        color: root.modifier ? (theme.colors.muted || theme.foreground) : theme.foreground
        font.pixelSize: root.pixelSize
        font.weight: root.modifier ? Font.Medium : Font.DemiBold
    }
}
