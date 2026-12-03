import QtQuick

// Round spectrum card. The ring and the rays' reach follow the shorter side, but
// rays keep their px width: a bigger card fits more rays, not fatter ones. While
// the host is being resized (drafting) only an outline shows; the rays are laid
// out once it settles.
Item {
    id: win

    width: 280
    height: 280
    property bool drafting: false
    readonly property real side: Math.min(width, height)
    // Width 1 (default) is a 6.4 px ray with a 4.8 px gap at the ring: 40 rays
    // on the default 280 px card. 2-5 make each ray that many times wider with
    // the same gap, so fewer fit.
    readonly property real rayWidth: 6.4 * backend.radialSpectrumRayWidth
    readonly property real rayGap: 4.8
    property int rayCount: 40

    function layoutRays() {
        if (drafting || rays.radialRingRadius <= 0) return
        // Round to an even count so the mirrored halves match.
        const fit = 2 * Math.PI * rays.radialRingRadius / (rayWidth + rayGap)
        rayCount = Math.max(2, 2 * Math.round(fit / 2))
    }

    // Wait for the host: during a drag it raises drafting right after resizing.
    onSideChanged: Qt.callLater(layoutRays)
    onRayWidthChanged: layoutRays()
    onDraftingChanged: layoutRays()
    Component.onCompleted: layoutRays()

    Rectangle {
        objectName: "radial-spectrum-card"
        anchors.fill: parent
        radius: win.side * 0.093
        color: Theme.componentSurfaceFor("radial-spectrum")
        border.width: win.drafting ? 2 : borderMenu.borderVisible ? 1 : 0
        border.color: win.drafting ? Theme.accent : borderMenu.borderColor
    }

    Text {
        objectName: "radial-spectrum-draft"
        anchors.centerIn: parent
        visible: win.drafting
        text: Math.round(win.width) + " × " + Math.round(win.height)
        color: Theme.accent
        font.pixelSize: 14
        font.weight: Font.DemiBold
    }

    SpectrumBars {
        id: rays
        objectName: "radial-spectrum-rays"
        anchors.centerIn: parent
        width: win.side * 0.88
        height: width
        visible: !win.drafting
        radial: true
        radialCount: win.rayCount
        radialRayWidth: win.rayWidth
        levels: win.visible && !win.drafting ? backend.spectrum : []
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
        choiceLabel: "Width"
        choices: [1, 2, 3, 4, 5]
        choice: backend.radialSpectrumRayWidth
        onChosen: value => backend.setRadialSpectrumRayWidth(value)
    }
}
