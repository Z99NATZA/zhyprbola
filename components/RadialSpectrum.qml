import QtQuick

// Round spectrum card. Everything is sized from the shorter side, so resizing the
// window scales the whole card.
Item {
    id: win

    width: 280
    height: 280
    readonly property real side: Math.min(width, height)

    Rectangle {
        objectName: "radial-spectrum-card"
        anchors.fill: parent
        radius: win.side * 0.093
        color: Theme.componentSurfaceFor("radial-spectrum")
        border.width: borderMenu.borderVisible ? 1 : 0
        border.color: borderMenu.borderColor
    }

    SpectrumBars {
        objectName: "radial-spectrum-rays"
        anchors.centerIn: parent
        width: win.side * 0.88
        height: width
        radial: true
        levels: win.visible ? backend.spectrum : []
        orientation: SpectrumBars.Inward
        // Like the edge strip: move only at peaks, quick rise and fall.
        peakFocus: true
        sensitivity: 1.8
        adaptiveSmoothing: true
        riseDuration: 30
        fallDuration: 70
        barColor: Theme.accent
        barOpacity: 0.9
    }

    CardBorderMenu {
        id: borderMenu
        componentKey: "radial-spectrum"
    }
}
