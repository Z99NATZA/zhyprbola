pragma ComponentBehavior: Bound
import QtQuick

// Menu row "Label: a b c" as plain text, like ToggleRow but with any number of
// choices: the current one is solid, the others faded. Clicking a choice emits
// chosen(value).
// With namePrefix "x", objectNames are "x-choice" and "x-<value>".
Rectangle {
    id: root

    property string namePrefix: ""
    property string label: ""
    property var choices: []
    property var current

    signal chosen(var value)

    objectName: namePrefix === "" ? "" : namePrefix + "-choice"
    implicitWidth: labels.implicitWidth + 24
    implicitHeight: 34
    radius: 7
    color: hover.hovered ? Theme.controlHover : "transparent"

    HoverHandler {
        id: hover
    }

    component Choice: Text {
        color: Theme.text
        font.family: Qt.application.font.family
        font.pixelSize: 14
    }

    Row {
        id: labels
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        Choice {
            text: root.label + ":"
        }

        Repeater {
            model: root.choices

            delegate: Choice {
                id: choice
                required property var modelData
                objectName: root.namePrefix === "" ? "" : root.namePrefix + "-" + modelData
                readonly property bool active: modelData === root.current
                text: String(modelData)
                opacity: active ? 1 : 0.35

                // Wider than the glyph so a single digit is easy to hit.
                MouseArea {
                    anchors.fill: parent
                    anchors.leftMargin: -4
                    anchors.rightMargin: -4
                    anchors.topMargin: -8
                    anchors.bottomMargin: -8
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.chosen(choice.modelData)
                }
            }
        }
    }
}
