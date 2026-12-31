import QtQuick
import "keylabels.js" as KeyLabels

// A shortcut drawn as individual keycaps. Flow lets a long chord wrap inside a
// narrow list row instead of overflowing it.
Flow {
    id: root
    property string keys: ""
    property int pixelSize: 12
    property color tint: theme.foreground

    spacing: Math.max(4, Math.round(pixelSize * 0.38))

    Repeater {
        model: KeyLabels.tokens(root.keys)
        delegate: KeyCap {
            required property string modelData
            label: KeyLabels.keyLabel(modelData)
            pixelSize: root.pixelSize
            modifier: KeyLabels.isModifier(modelData)
        }
    }
}
