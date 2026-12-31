import QtQuick
import QtQuick.Controls

AbstractButton {
    id: control
    property string label: ""
    property int count: 0
    property bool active: false

    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    implicitHeight: 30
    implicitWidth: tabRow.implicitWidth + 20

    background: Rectangle {
        radius: Math.min(4, theme.radius)
        color: control.active ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
                              : control.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06)
                                                : "transparent"
        border.width: 1
        border.color: control.active ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.2)
                                     : "transparent"
    }

    contentItem: Item {
        Row {
            id: tabRow
            anchors.centerIn: parent
            spacing: 6
            Label {
                text: control.label
                color: control.active ? theme.foreground : (theme.colors.muted || theme.foreground)
                font.pixelSize: 12
                font.weight: control.active ? Font.DemiBold : Font.Medium
            }
            Label {
                text: Number(control.count).toLocaleString(Qt.locale(), "f", 0)
                color: control.active ? theme.accent : (theme.colors.muted || theme.foreground)
                font.pixelSize: 12
                font.weight: Font.DemiBold
                anchors.baseline: parent.children[0].baseline
            }
        }
    }
}
