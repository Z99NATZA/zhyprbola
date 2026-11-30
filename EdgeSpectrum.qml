import QtQuick
import QtQuick.Window
import "components"

Window {
    id: edge

    readonly property string edgePosition: backend.edgeSpectrumPosition
    readonly property bool vertical: edgePosition === "left" || edgePosition === "right"
    readonly property int stripSize: 161
    readonly property int barLength: backend.edgeSpectrumSize === "sm" ? 54
        : backend.edgeSpectrumSize === "md" ? 108 : stripSize
    readonly property int screenWidth: edgeScreenWidth > 0
        ? edgeScreenWidth : Screen.width
    readonly property int screenHeight: edgeScreenHeight > 0
        ? edgeScreenHeight : Screen.height
    readonly property int edgeLength: vertical ? screenHeight : screenWidth

    visible: true
    width: vertical ? stripSize : screenWidth
    height: vertical ? screenHeight : stripSize
    // A fixed size leaves Maximize and Resize disabled in the window menu.
    minimumWidth: width
    maximumWidth: width
    minimumHeight: height
    maximumHeight: height
    // Tool windows do not end the app when closed.
    onClosing: Qt.quit()
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
        | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    title: "Zhyprbola Edge Spectrum"

    Item {
        x: (edge.width - width) / 2
        y: (edge.height - height) / 2
        width: edge.edgeLength
        height: edge.stripSize
        rotation: edge.edgePosition === "top" ? 180
            : edge.edgePosition === "left" ? 90
            : edge.edgePosition === "right" ? -90 : 0

        SpectrumBars {
            objectName: "edge-spectrum-bars"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: edge.barLength
            barCount: Math.max(2, 2 * Math.floor((edge.edgeLength + 4) / 34))
            gap: 4
            flatBaseline: true
            minimumBarHeight: 6
            // Bounce only where the music peaks, not along the whole edge.
            peakFocus: true
            sensitivity: 1.8
            adaptiveSmoothing: true
            riseDuration: 30
            fallDuration: 70
            orientation: SpectrumBars.Inward
            wave: backend.edgeSpectrumStyle === "wave"
            line: backend.edgeSpectrumStyle === "line" || lineFill
            lineFill: backend.edgeSpectrumStyle === "fill"
            blocks: backend.edgeSpectrumStyle === "blocks" || dots
            dots: backend.edgeSpectrumStyle === "dots"
            barColor: Theme.accent
            barOpacity: 0.9
        }
    }
}
