import QtQuick

// The connection name wired down to its status; the wire parts when disconnected.
Item {
    id: link
    property string name: ""
    property string status: ""
    property bool connected: false
    property bool working: false
    property bool animationEnabled: true
    property real phase: 0
    readonly property real wireTop: nameText.y + nameText.height / 2 + 5
    readonly property real wireBottom: statusText.y + statusText.height / 2 - 5
    readonly property real wireLength: wireBottom - wireTop

    implicitHeight: statusText.y + statusText.height

    NumberAnimation on phase {
        from: 0
        to: 1
        duration: link.working ? 700 : 1600
        loops: Animation.Infinite
        running: link.animationEnabled && (link.connected || link.working)
    }

    component Node: Rectangle {
        width: 10
        height: 10
        radius: 5
        color: link.connected ? Theme.heroText : "transparent"
        border.width: 2
        border.color: link.connected ? Theme.heroText : Theme.heroMutedText
        Behavior on color { ColorAnimation { duration: 240 } }
    }

    component Wire: Rectangle {
        x: 4
        width: 2
        height: link.wireLength / 2 - (link.connected ? 0 : 4)
        color: link.connected ? Theme.heroText : Theme.heroMutedText
        Behavior on height { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
    }

    Node { y: link.wireTop - height }
    Wire { y: link.wireTop }
    Wire { y: link.wireBottom - height }
    Node { y: link.wireBottom }

    Rectangle {
        visible: link.animationEnabled && (link.connected || link.working)
        x: 2
        y: link.wireTop + link.phase * (link.wireLength - height)
        width: 6
        height: 6
        radius: 3
        color: Theme.heroText
        opacity: Math.sin(link.phase * Math.PI)
    }

    Text {
        id: nameText
        x: 20
        width: link.width - x
        text: link.name
        color: Theme.heroText
        elide: Text.ElideRight
        font.family: Qt.application.font.family
        font.pixelSize: 20
        font.weight: Font.DemiBold
    }

    Text {
        id: statusText
        x: 20
        y: nameText.height + 8
        width: link.width - x
        text: link.status
        color: link.connected ? Theme.heroText : Theme.heroMutedText
        elide: Text.ElideRight
        font.family: Qt.application.font.family
        font.pixelSize: 12
    }
}
