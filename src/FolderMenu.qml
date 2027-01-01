import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A compact folder chooser. The button names the current folder; its menu
// lists every folder and, where asked, the actions that manage them.
AbstractButton {
    id: control

    property string currentId: "all"
    property string optionPrefix: "folderOption_"
    property bool showAll: false
    property bool showManage: false
    property bool showCounts: true
    property bool withPrefix: false
    property real windowWidth: 0
    property real windowHeight: 0

    signal picked(string folderId)
    signal newFolder()
    signal editFolder()
    signal saveFolder()
    signal openFolder()

    readonly property bool custom: currentId !== "all" && currentId !== "default"
    readonly property string currentName: {
        if (currentId === "all")
            return qsTr("All folders")
        let list = backend.folders
        for (let i = 0; i < list.length; ++i)
            if (list[i].id === currentId)
                return list[i].name
        return "Default"
    }

    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    leftPadding: 10
    rightPadding: 10
    topPadding: 0
    bottomPadding: 0
    implicitHeight: 30
    implicitWidth: contentRow.implicitWidth + 20

    background: Rectangle {
        radius: Math.min(4, theme.radius)
        color: menu.opened
               ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.11)
               : control.down
                 ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)
                 : control.hovered
                   ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                   : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04)
        border.width: 1
        border.color: control.custom
                      ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.42)
                      : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)
    }

    contentItem: RowLayout {
        id: contentRow
        spacing: 5

        Label {
            visible: control.withPrefix
            text: qsTr("Folder")
            color: theme.colors.muted || theme.foreground
            font.pixelSize: 11
            font.weight: Font.Medium
        }
        Label {
            Layout.fillWidth: true
            text: control.currentName
            color: theme.foreground
            font.pixelSize: 12
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            maximumLineCount: 1
        }
        Label {
            text: "▾"
            color: theme.colors.muted || theme.foreground
            font.pixelSize: 12
        }
    }

    onClicked: menu.opened ? menu.close() : menu.open()

    readonly property real menuWidth: Math.max(control.width, 230)

    function placeMenu() {
        const position = control.mapToItem(null, 0, 0)
        let px = 0
        if (control.windowWidth > 0) {
            let left = position.x
            if (left + control.menuWidth > control.windowWidth - 8)
                left = control.windowWidth - 8 - control.menuWidth
            if (left < 8)
                left = 8
            px = left - position.x
        }
        let py = control.height + 6
        if (control.windowHeight > 0) {
            let menuHeight = menu.height
            if (menuHeight <= 0 && menu.contentItem)
                menuHeight = menu.contentItem.implicitHeight + menu.padding * 2
            if (position.y + control.height + 6 + menuHeight > control.windowHeight - 8
                    && position.y - 6 - menuHeight >= 8)
                py = -menuHeight - 6
        }
        menu.x = px
        menu.y = py
    }

    Popup {
        id: menu
        objectName: control.optionPrefix + "menu"
        y: control.height + 6
        width: control.menuWidth
        padding: 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onAboutToShow: control.placeMenu()
        onOpened: control.placeMenu()
        onHeightChanged: if (opened) control.placeMenu()
        enter: Transition {}
        exit: Transition {}

        background: Rectangle {
            color: theme.background
            border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.22)
            radius: theme.radius
        }

        contentItem: ColumnLayout {
            spacing: 2
            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
            LayoutMirroring.childrenInherit: true

            FolderMenuItem {
                objectName: control.optionPrefix + "all"
                Layout.fillWidth: true
                visible: control.showAll
                label: qsTr("All folders")
                count: backend.bindings.length
                active: control.currentId === "all"
                showCount: control.showCounts
                onClicked: {
                    menu.close()
                    control.picked("all")
                }
            }

            Repeater {
                model: backend.folders
                delegate: FolderMenuItem {
                    required property var modelData
                    objectName: control.optionPrefix + modelData.id
                    Layout.fillWidth: true
                    label: modelData.name
                    count: modelData.count
                    active: control.currentId === modelData.id
                    showCount: control.showCounts
                    onClicked: {
                        menu.close()
                        control.picked(modelData.id)
                    }
                }
            }

            Rectangle {
                visible: control.showManage
                Layout.fillWidth: true
                Layout.topMargin: 4
                Layout.bottomMargin: 4
                implicitHeight: 1
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
            }

            FolderMenuItem {
                objectName: "newFolderButton"
                Layout.fillWidth: true
                visible: control.showManage
                label: qsTr("New folder")
                showCount: false
                command: true
                onClicked: {
                    menu.close()
                    control.newFolder()
                }
            }

            FolderMenuItem {
                objectName: "editFolderButton"
                Layout.fillWidth: true
                visible: control.showManage && control.custom
                label: qsTr("Rename folder")
                showCount: false
                command: true
                onClicked: {
                    menu.close()
                    control.editFolder()
                }
            }

            Rectangle {
                visible: control.showManage
                Layout.fillWidth: true
                Layout.topMargin: 4
                Layout.bottomMargin: 4
                implicitHeight: 1
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
            }

            FolderMenuItem {
                objectName: "saveFolderButton"
                Layout.fillWidth: true
                visible: control.showManage && control.currentId !== "all"
                label: qsTr("Save folder to file…")
                showCount: false
                command: true
                onClicked: {
                    menu.close()
                    control.saveFolder()
                }
            }

            FolderMenuItem {
                objectName: "openFolderButton"
                Layout.fillWidth: true
                visible: control.showManage
                label: qsTr("Open folder from file…")
                showCount: false
                command: true
                onClicked: {
                    menu.close()
                    control.openFolder()
                }
            }
        }
    }
}
