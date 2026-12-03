import QtQuick

// Spectrum card that resizes to any shape. Bars keep their width and gap: a
// wider card gets more bars, a taller one taller bars. While the host is being
// resized (drafting) only an outline shows; the bars are laid out once it settles.
Item {
    id: win

    width: 440
    height: 172
    focus: true
    property bool drafting: false
    // Width 1 (default) fits 48 bars across the default 388 px; 2-5 draw each
    // bar that many times wider. Bars are never drawn wider than this.
    readonly property real barWidth: 25 / 6 * backend.audioSpectrumBarWidth
    readonly property int barGap: 4
    property int barCount: 48

    function layoutBars() {
        const span = width - bars.anchors.leftMargin - bars.anchors.rightMargin
        if (drafting || span <= 0) return
        // Round up to an even count so the mirrored halves match and no bar widens.
        const fit = (span + barGap) / (barWidth + barGap)
        barCount = Math.max(2, 2 * Math.ceil(fit / 2 - 0.001))
    }

    // Wait for the host: during a drag it raises drafting right after resizing.
    onWidthChanged: Qt.callLater(layoutBars)
    onBarWidthChanged: layoutBars()
    onDraftingChanged: layoutBars()
    Component.onCompleted: layoutBars()

    Keys.onPressed: event => {
        if (event.key === Qt.Key_O) {
            bars.cycleOrientation()
            event.accepted = true
        }
    }

    Rectangle {
        objectName: "audio-spectrum-card"
        anchors.fill: parent
        radius: 26
        color: Theme.componentSurfaceFor("audio-spectrum")
        border.width: win.drafting ? 2 : borderMenu.borderVisible ? 1 : 0
        border.color: win.drafting ? Theme.accent : borderMenu.borderColor
    }

    Text {
        objectName: "audio-spectrum-draft"
        anchors.centerIn: parent
        visible: win.drafting
        text: Math.round(win.width) + " \u00d7 " + Math.round(win.height)
        color: Theme.accent
        font.pixelSize: 14
        font.weight: Font.DemiBold
    }

    CardBorderMenu {
        id: borderMenu
        componentKey: "audio-spectrum"
        choiceLabel: "Width"
        choices: [1, 2, 3, 4, 5]
        choice: backend.audioSpectrumBarWidth
        onChosen: value => backend.setAudioSpectrumBarWidth(value)
    }

    SpectrumBars {
        id: bars
        objectName: "audio-spectrum-bars"
        anchors.fill: parent
        anchors.leftMargin: 26
        anchors.rightMargin: 26
        anchors.topMargin: 24
        anchors.bottomMargin: 24
        visible: !win.drafting

        barCount: win.barCount
        levels: win.visible && !win.drafting ? backend.spectrum : []
        orientation: SpectrumBars.Inward
        gap: win.barGap
        minimumBarHeight: 4
        // Square base on the card edge; only the tips are rounded.
        flatBaseline: true
        // Like the edge strip: move only at peaks, quick rise and fall.
        peakFocus: true
        sensitivity: 1.8
        adaptiveSmoothing: true
        riseDuration: 30
        fallDuration: 70
        barColor: Theme.accent
        barOpacity: 0.9
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        onClicked: win.forceActiveFocus()
    }
}
