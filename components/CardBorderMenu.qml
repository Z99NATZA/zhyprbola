pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls

// Right-click overlay for a card: "Border: show | hide", an optional choice row
// (set choiceLabel and choices) and the card's own opacity, stored per card key.
// Place it as the last child of the card so it sits above the card content.
Item {
    id: root

    property string componentKey: ""
    readonly property bool borderVisible: Theme.cardBorderVisible(componentKey)
    readonly property color borderColor: Theme.cardOutline
    // Optional extra row under Border, e.g. "Width: 1 2 3 4 5".
    property string choiceLabel: ""
    property var choices: []
    property var choice
    // For windows that can be smaller than the menu: open it as its own popup window.
    property bool separateWindow: false
    readonly property alias menuVisible: borderMenu.visible

    signal chosen(var value)

    anchors.fill: parent

    onVisibleChanged: {
        if (!visible) borderMenu.close()
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onClicked: mouse => {
            borderMenu.x = mouse.x
            borderMenu.y = mouse.y
            borderMenu.open()
        }
    }

    Connections {
        target: root.Window.window
        // A separate popup window may take the focus itself; it closes on its own.
        enabled: borderMenu.visible && !root.separateWindow
        function onActiveChanged() {
            if (!root.Window.window.active) borderMenu.close()
        }
    }

    Controls.Popup {
        id: borderMenu
        objectName: root.componentKey + "-border-menu"
        parent: root.parent
        popupType: root.separateWindow ? Controls.Popup.Window : Controls.Popup.Item
        margins: 4
        padding: 4
        focus: true
        closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutside

        // Drawn inside the card window so it shows at once; no open/close animation.
        enter: null
        exit: null

        background: Rectangle {
            radius: 8
            color: Theme.cardSurface
            border.width: 1
            border.color: root.borderColor
        }

        contentItem: Column {
            id: rows
            width: Math.max(borderRow.implicitWidth, opacityRow.implicitWidth,
                choiceRow.visible ? choiceRow.implicitWidth : 0)

            ToggleRow {
                id: borderRow
                width: rows.width
                namePrefix: root.componentKey + "-border"
                label: "Border"
                onText: "show"
                offText: "hide"
                active: root.borderVisible
                onToggled: Theme.toggleCardBorder(root.componentKey)
            }

            ChoiceRow {
                id: choiceRow
                width: rows.width
                visible: root.choices.length > 0
                namePrefix: root.componentKey + "-" + root.choiceLabel.toLowerCase()
                label: root.choiceLabel
                choices: root.choices
                current: root.choice
                onChosen: value => root.chosen(value)
            }

            OpacityRow {
                id: opacityRow
                width: rows.width
                namePrefix: root.componentKey
                componentKey: root.componentKey
            }
        }
    }
}
