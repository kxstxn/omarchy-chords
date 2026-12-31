import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One row in a folder menu: the folder name with its binding count, marked
// when it is the folder currently in use.
AbstractButton {
    id: control

    property string label: ""
    property int count: 0
    property bool active: false
    property bool showCount: true
    property bool command: false

    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    leftPadding: 10
    rightPadding: 10
    topPadding: 0
    bottomPadding: 0
    implicitHeight: 32
    implicitWidth: row.implicitWidth + 20
    font.pixelSize: 12

    background: Rectangle {
        radius: Math.min(4, theme.radius)
        color: control.down
               ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)
               : control.hovered
                 ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)
                 : control.active
                   ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06)
                   : "transparent"
    }

    contentItem: RowLayout {
        id: row
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: control.label
            color: control.active || control.command ? theme.foreground : (theme.colors.muted || theme.foreground)
            font.pixelSize: 12
            font.weight: control.active || control.command ? Font.DemiBold : Font.Medium
            elide: Text.ElideRight
            maximumLineCount: 1
        }
        Label {
            visible: control.showCount
            text: Number(control.count).toLocaleString(Qt.locale(), "f", 0)
            color: control.active ? theme.accent : (theme.colors.muted || theme.foreground)
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
    }
}
