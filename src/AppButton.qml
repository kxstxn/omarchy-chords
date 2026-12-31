import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A flat, theme-following button: the theme accent for the main action and a
// quiet bordered surface for everything else. Corners follow Hyprland's.
// Buttons stay out of the tab order: the window's shortcuts and the fields
// own the keyboard, so Space always means the window's main action.
AbstractButton {
    id: control
    property bool primary: false
    property bool danger: false
    property bool compact: false

    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    font.pixelSize: compact ? 12 : 14
    font.weight: primary ? Font.DemiBold : Font.Medium
    implicitHeight: compact ? 32 : 40
    implicitWidth: Math.max(compact ? 64 : 84, contentLabel.implicitWidth + (compact ? 24 : 32))
    opacity: enabled ? 1 : 0.38

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent

    readonly property color dangerColor: theme.colors.red || theme.foreground

    background: Rectangle {
        radius: theme.radius
        color: {
            if (control.primary) {
                if (control.down)
                    return Qt.darker(theme.accent, 1.16)
                if (control.hovered)
                    return Qt.lighter(theme.accent, 1.12)
                return theme.accent
            }
            if (control.danger) {
                if (control.down)
                    return Qt.rgba(control.dangerColor.r, control.dangerColor.g, control.dangerColor.b, 0.22)
                if (control.hovered)
                    return Qt.rgba(control.dangerColor.r, control.dangerColor.g, control.dangerColor.b, 0.12)
                return "transparent"
            }
            if (control.down)
                return Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.16)
            if (control.hovered)
                return Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)
            return "transparent"
        }
        border.width: control.primary ? 0 : 1
        border.color: {
            if (control.danger)
                return Qt.rgba(control.dangerColor.r, control.dangerColor.g, control.dangerColor.b, 0.5)
            return Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.22)
        }
    }

    contentItem: Label {
        id: contentLabel
        text: control.text
        font: control.font
        color: control.primary ? theme.accentForeground : control.danger ? control.dangerColor : theme.foreground
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
