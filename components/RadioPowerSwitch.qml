import QtQuick

// Sliding power switch; a light circles it while the radio is on.
Item {
    id: control
    objectName: "radioPowerSwitch"
    property bool checked: false
    property bool busy: false
    property bool pendingChecked: !checked
    property bool animationEnabled: true
    readonly property bool activeOn: busy ? pendingChecked : checked
    signal powerRequested(bool on)

    implicitWidth: 64
    implicitHeight: 34

    Accessible.role: Accessible.CheckBox
    Accessible.name: "Radio power"
    Accessible.checkable: true
    Accessible.checked: activeOn
    Accessible.onPressAction: control.request()
    Accessible.onToggleAction: control.request()

    function request() {
        if (enabled && !busy)
            powerRequested(!checked)
    }

    Rectangle {
        id: track
        anchors.fill: parent
        anchors.margins: 4
        radius: height / 2
        color: control.activeOn ? Theme.heroText
            : switchMouse.containsMouse ? Theme.heroControlHover : Theme.heroControl
        Behavior on color { ColorAnimation { duration: 180 } }

        Rectangle {
            objectName: "radioSwitchKnob"
            x: control.activeOn ? track.width - width - 4 : 4
            anchors.verticalCenter: parent.verticalCenter
            width: track.height - 8
            height: width
            radius: width / 2
            color: control.activeOn ? Theme.heroSurface : Theme.heroText
            Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: 180 } }
        }
    }

    Canvas {
        id: runningLight
        property real phase: 0
        anchors.fill: parent
        opacity: control.activeOn ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 180 } }

        onPhaseChanged: requestPaint()
        NumberAnimation on phase {
            from: 0
            to: 1
            duration: control.busy ? 900 : 2800
            loops: Animation.Infinite
            running: control.animationEnabled && control.activeOn
        }

        onPaint: {
            const context = getContext("2d")
            context.clearRect(0, 0, width, height)
            const inset = 1.5
            const radius = height / 2 - inset
            const straight = width - height
            const arc = Math.PI * radius
            const perimeter = 2 * (straight + arc)

            // Walk clockwise from the start of the top edge.
            function pointAt(position) {
                let d = ((position % perimeter) + perimeter) % perimeter
                if (d < straight)
                    return Qt.point(height / 2 + d, inset)
                d -= straight
                if (d < arc) {
                    const angle = d / radius - Math.PI / 2
                    return Qt.point(width - height / 2 + radius * Math.cos(angle),
                                    height / 2 + radius * Math.sin(angle))
                }
                d -= arc
                if (d < straight)
                    return Qt.point(width - height / 2 - d, height - inset)
                const angle = (d - straight) / radius + Math.PI / 2
                return Qt.point(height / 2 + radius * Math.cos(angle),
                                height / 2 + radius * Math.sin(angle))
            }

            const segments = 28
            const step = perimeter * 0.45 / segments
            const tail = phase * perimeter
            context.strokeStyle = Theme.heroText
            context.lineWidth = 2
            for (let i = 0; i < segments; i++) {
                const from = pointAt(tail + i * step)
                const to = pointAt(tail + (i + 1) * step)
                context.globalAlpha = (i + 1) / segments
                context.beginPath()
                context.moveTo(from.x, from.y)
                context.lineTo(to.x, to.y)
                context.stroke()
            }
            context.globalAlpha = 1
        }
    }

    MouseArea {
        id: switchMouse
        anchors.fill: parent
        enabled: !control.busy
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: control.request()
    }
}
