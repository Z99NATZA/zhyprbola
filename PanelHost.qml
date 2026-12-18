import QtQuick
import QtQuick.Window
import "components"

Window {
    id: host

    property string requestedPanel: "bluetooth"
    readonly property string panelName: requestedPanel === "tasks" || requestedPanel === "task"
        ? "todo" : requestedPanel
    readonly property bool resizablePanel: panelName === "todo" || panelName === "note"
    // Edge panels resize from every edge and corner through invisible strips
    // instead of the bottom-right grip, keeping their default size as a floor.
    readonly property bool edgeResizablePanel: panelName === "todo"
    // Scaled cards resize from every edge and corner to any shape; their content
    // scales evenly to fit. The size is remembered, and they shrink to 70%.
    readonly property bool scaledPanel: panelName === "clock" || panelName === "weather"
    readonly property bool horizontallyResizable: panelName === "key-visualizer"
    // Square panels resize from any corner and stay square. Like free panels,
    // they draw a draft while the size keeps changing.
    readonly property bool squarePanel: panelName === "radial-spectrum"
    readonly property int squareMinimum: 220
    // Free panels resize from every edge and corner, to any shape. While the size
    // keeps changing they draw a draft; they lay out again once it settles.
    readonly property bool freePanel: panelName === "audio-spectrum"
    property bool drafting: false
    readonly property Item panelItem: panelLoader.item as Item
    property bool hostInitialized: false
    readonly property int panelWidth: {
        switch (panelName) {
        case "clock": return backend.clockWidth
        case "weather": return backend.weatherWidth
        case "clock-weather": return 624
        case "key-visualizer": return panelItem ? panelItem.implicitWidth : 180
        case "audio-spectrum": return backend.audioSpectrumWidth
        case "radial-spectrum": return backend.radialSpectrumSize
        case "system-status": return 528
        case "music": return 414
        case "sound": return 384
        case "settings": return 660
        case "note": return 560
        case "todo":
        case "calendar": return 384
        default: return 430
        }
    }
    readonly property int panelHeight: {
        switch (panelName) {
        case "wifi": return 576
        case "clock": return backend.clockHeight
        case "weather": return backend.weatherHeight
        case "clock-weather": return 172
        case "audio-spectrum": return backend.audioSpectrumHeight
        case "radial-spectrum": return backend.radialSpectrumSize
        case "key-visualizer": return panelItem ? panelItem.implicitHeight : 78
        case "system-status": return 195
        case "music": return 254
        case "sound": return sound.error.length > 0 ? 214 : 184
        case "settings": return panelItem ? panelItem.implicitHeight : 510
        case "todo": return 360
        case "note": return 460
        case "calendar": return 314
        default: return 548
        }
    }
    readonly property string panelTitle: {
        if (panelName === "wifi")
            return "Zhyprbola Wi-Fi"
        if (panelName === "clock")
            return "Zhyprbola Clock"
        if (panelName === "weather")
            return "Zhyprbola Weather"
        if (panelName === "clock-weather")
            return "Zhyprbola Clock & Weather"
        if (panelName === "key-visualizer")
            return "Zhyprbola Key Visualizer"
        if (panelName === "system-status")
            return "Zhyprbola System Status"
        if (panelName === "audio-spectrum")
            return "Zhyprbola Audio Spectrum"
        if (panelName === "radial-spectrum")
            return "Zhyprbola Radial Spectrum"
        if (panelName === "music")
            return "Zhyprbola Music Player"
        if (panelName === "sound")
            return "Zhyprbola Sound"
        if (panelName === "todo")
            return "Zhyprbola Tasks"
        if (panelName === "note")
            return "Zhyprbola Note"
        if (panelName === "calendar")
            return "Zhyprbola Calendar"
        if (panelName === "settings")
            return "Zhyprbola Settings"
        return "Zhyprbola Bluetooth"
    }

    visible: panelLoader.status === Loader.Ready
    width: panelWidth
    height: panelHeight
    minimumWidth: squarePanel ? squareMinimum : freePanel ? 330
        : scaledPanel ? (panelName === "clock" ? 246 : 179)
        : horizontallyResizable && panelItem ? panelItem.minimumWidth : panelWidth
    minimumHeight: squarePanel ? squareMinimum : freePanel ? 129 : scaledPanel ? 120 : panelHeight
    // Resizable panels keep their default size as a floor but have no ceiling.
    maximumWidth: resizablePanel || horizontallyResizable || squarePanel || freePanel || scaledPanel
        ? 16777215 : panelWidth
    maximumHeight: resizablePanel || squarePanel || freePanel || scaledPanel
        ? 16777215 : panelHeight
    // Normal windows participate in the compositor's minimize/restore animation.
    flags: Qt.FramelessWindowHint | Qt.Window
    color: "transparent"
    title: panelTitle

    function loadPanel() {
        const files = {
            bluetooth: "BluetoothPanel.qml", wifi: "WifiPanel.qml",
            clock: "Clock.qml", weather: "Weather.qml",
            "clock-weather": "ClockWeather.qml", "key-visualizer": "KeyVisualizer.qml",
            "system-status": "SystemStatus.qml", "audio-spectrum": "AudioSpectrumBubble.qml",
            "radial-spectrum": "RadialSpectrum.qml",
            music: "MusicPlayer.qml", sound: "SoundPanel.qml", todo: "Todo.qml", note: "Note.qml",
            calendar: "Calendar.qml", settings: "SettingsPanel.qml"
        }
        const radio = panelName === "wifi" || panelName === "bluetooth"
        // Radio cards must start in standalone mode, before their anchors run.
        // Setting it after creation can retain an off-window anchored position.
        panelLoader.setSource(Qt.resolvedUrl("components/" + (files[panelName] || "BluetoothPanel.qml")),
            radio ? {standalone: true, opened: true} : {})
    }

    Component.onCompleted: {
        hostInitialized = true
        loadPanel()
    }
    onPanelNameChanged: { if (hostInitialized) loadPanel() }

    function syncActivity() {
        const showing = host.visible && host.visibility !== Window.Minimized
        backend.setPanelActive(showing)
        if ((panelName === "wifi" || panelName === "bluetooth") && panelLoader.item)
            panelLoader.item.opened = showing
        if (panelName === "key-visualizer") {
            if (showing && panelItem) {
                panelItem.forceActiveFocus()
                backend.startKeyCapture()
            } else {
                backend.stopKeyCapture()
            }
        }
    }

    onVisibilityChanged: syncActivity()
    // A width that differs from the bound panel width came from an edge drag.
    onWidthChanged: {
        if (horizontallyResizable && width !== panelWidth) widthSaveTimer.restart()
        if (scaledPanel && hostInitialized) cardSizeSaveTimer.restart()
        followResize()
        followDraftResize()
    }
    onHeightChanged: {
        if (scaledPanel && hostInitialized) cardSizeSaveTimer.restart()
        followResize()
        followDraftResize()
    }

    // Wayland gives no release at the end of a system resize, so a pause in size
    // changes stands for it.
    function followDraftResize() {
        if (!(freePanel || squarePanel) || !hostInitialized) return
        drafting = true
        draftTimer.restart()
    }

    Timer {
        id: draftTimer
        interval: 250
        onTriggered: {
            host.drafting = false
            if (host.freePanel && host.visibility === Window.Windowed)
                backend.setAudioSpectrumSize(host.width, host.height)
        }
    }

    Binding {
        target: host.panelItem
        property: "drafting"
        value: host.drafting
        when: (host.freePanel || host.squarePanel) && host.panelItem !== null
    }

    // Wayland cannot lock the aspect ratio, so answer every resize with the
    // largest square that fits; the compositor keeps the opposite corner fixed.
    // Qt reports a new size before it reports Maximized, so a lone size change
    // waits for the visibility; a running drag is answered within its own frame.
    function followResize() {
        if (!squarePanel || !hostInitialized) return
        if (resizeIdleTimer.running) keepSquare()
        else Qt.callLater(keepSquare)
    }

    function keepSquare() {
        if (visibility !== Window.Windowed) return
        resizeIdleTimer.restart()
        const side = Math.max(squareMinimum, Math.min(width, height))
        if (width !== side) width = side
        if (height !== side) height = side
        sizeSaveTimer.restart()
    }

    Timer {
        id: resizeIdleTimer
        interval: 400
    }

    Timer {
        id: sizeSaveTimer
        interval: 150
        onTriggered: {
            if (host.visibility === Window.Windowed)
                backend.setRadialSpectrumSize(host.width)
        }
    }

    // A maximized card is not a size to remember.
    Timer {
        id: cardSizeSaveTimer
        interval: 150
        onTriggered: {
            if (host.scaledPanel && host.visibility === Window.Windowed)
                backend.setCardSize(host.panelName, host.width, host.height)
        }
    }

    Timer {
        id: widthSaveTimer
        interval: 150
        onTriggered: {
            if (host.horizontallyResizable && host.width !== host.panelWidth)
                backend.setKeyVisualizerSetting("width", host.width)
        }
    }
    onActiveChanged: {
        if (active && panelName === "key-visualizer" && panelItem)
            panelItem.forceActiveFocus()
    }

    Loader {
        id: panelLoader
        objectName: "panel-loader"
        anchors.fill: parent
        focus: true
        visible: host.visible && host.visibility !== Window.Minimized
        onLoaded: host.syncActivity()
    }

    Connections {
        target: panelLoader.item
        ignoreUnknownSignals: true
        function onCloseRequested() { host.showMinimized() }
    }

    MouseArea {
        anchors.fill: parent
        z: -1
        visible: host.panelName === "key-visualizer"
        onClicked: {
            host.requestActivate()
            if (host.panelItem) host.panelItem.forceActiveFocus()
        }
    }

    Repeater {
        model: host.horizontallyResizable ? [Qt.LeftEdge, Qt.RightEdge]
            : host.freePanel || host.edgeResizablePanel || host.scaledPanel
                ? [Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge] : []

        // Invisible edge strips: only the cursor shows that the bubble can be resized.
        MouseArea {
            required property int modelData
            readonly property bool vertical: modelData === Qt.LeftEdge || modelData === Qt.RightEdge
            objectName: "panel-resize-" + ({[Qt.LeftEdge]: "left", [Qt.RightEdge]: "right",
                [Qt.TopEdge]: "top", [Qt.BottomEdge]: "bottom"})[modelData]
            x: modelData === Qt.RightEdge ? host.width - width : 0
            y: modelData === Qt.BottomEdge ? host.height - height : 0
            width: vertical ? 8 : host.width
            height: vertical ? host.height : 8
            z: 300
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            cursorShape: vertical ? Qt.SizeHorCursor : Qt.SizeVerCursor
            onPressed: host.startSystemResize(modelData)
        }
    }

    Repeater {
        model: host.squarePanel || host.freePanel || host.edgeResizablePanel || host.scaledPanel
            ? [Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge,
            Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge] : []

        // Invisible corners, like the edge strips above.
        MouseArea {
            required property int modelData
            readonly property bool atLeft: modelData & Qt.LeftEdge
            readonly property bool atTop: modelData & Qt.TopEdge
            objectName: "panel-resize-" + (atTop ? "top" : "bottom")
                + (atLeft ? "-left" : "-right")
            x: atLeft ? 0 : host.width - width
            y: atTop ? 0 : host.height - height
            width: 24
            height: 24
            // Above the edge strips where they meet.
            z: 301
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            cursorShape: atLeft === atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: {
                if (host.squarePanel) resizeIdleTimer.restart()
                host.startSystemResize(modelData)
            }
        }
    }

    Item {
        id: resizeHandle
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: 28
        height: 28
        visible: host.resizablePanel && !host.edgeResizablePanel
        z: 300

        Canvas {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 7
            anchors.bottomMargin: 7
            width: 13
            height: 13
            opacity: resizeMouse.containsMouse ? 0.72 : 0.34

            onOpacityChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.strokeStyle = Theme.text
                ctx.lineWidth = 1.6
                ctx.lineCap = "round"
                ctx.beginPath()
                ctx.moveTo(5, 12)
                ctx.lineTo(12, 5)
                ctx.moveTo(9, 12)
                ctx.lineTo(12, 9)
                ctx.stroke()
            }
        }

        MouseArea {
            id: resizeMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            cursorShape: Qt.SizeFDiagCursor
            onPressed: host.startSystemResize(Qt.RightEdge | Qt.BottomEdge)
        }
    }

}
