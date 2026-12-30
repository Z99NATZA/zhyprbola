import QtQuick

// Matching On and Off buttons; a light circles the active one, with a dot below it.
Item {
    id: control
    objectName: "radioPowerSwitch"
    property bool checked: false
    property bool busy: false
    property bool pendingChecked: !checked
    property bool animationEnabled: true
    readonly property bool activeOn: busy ? pendingChecked : checked
    readonly property int buttonHeight: 34
    signal powerRequested(bool on)

    implicitWidth: 188
    implicitHeight: buttonHeight + 8

    Row {
        anchors.fill: parent
        spacing: 8

        PowerOption {
            objectName: "radioOnButton"
            powersOn: true
        }

        PowerOption {
            objectName: "radioOffButton"
            powersOn: false
        }
    }

    component PowerOption: Item {
        id: option
        property bool powersOn: false
        readonly property bool active: control.activeOn === powersOn
        readonly property bool pending: active && control.busy

        width: (control.width - 8) / 2
        height: control.buttonHeight
        scale: optionMouse.pressed && !active ? 0.95 : 1
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

        Accessible.role: Accessible.RadioButton
        Accessible.name: powersOn ? "Radio on" : "Radio off"
        Accessible.checkable: true
        Accessible.checked: active
        Accessible.onPressAction: option.request()

        function request() {
            if (enabled && !control.busy && !active)
                control.powerRequested(powersOn)
        }

        Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: height / 2
            color: Theme.heroText
            opacity: optionMouse.containsMouse && !option.active ? 0.85 : 1
            Behavior on opacity { NumberAnimation { duration: 180 } }
        }

        Text {
            anchors.centerIn: parent
            text: option.powersOn ? "On" : "Off"
            color: Theme.heroSurface
            font.family: Qt.application.font.family
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }

        Rectangle {
            objectName: "radioActiveDot"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.bottom
            anchors.topMargin: 2
            width: 6
            height: 6
            radius: 3
            color: Theme.heroText
            opacity: option.active ? 1 : 0
            scale: option.active ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 180 } }
            Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        }

        Canvas {
            id: runningLight
            property real phase: 0
            anchors.fill: parent
            opacity: option.active ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 180 } }

            onPhaseChanged: requestPaint()
            NumberAnimation on phase {
                from: 0
                to: 1
                duration: option.pending ? 900 : 2800
                loops: Animation.Infinite
                running: control.animationEnabled && option.active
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
            id: optionMouse
            anchors.fill: parent
            enabled: !control.busy
            hoverEnabled: true
            cursorShape: option.active ? Qt.ArrowCursor : Qt.PointingHandCursor
            onClicked: option.request()
        }
    }
}
