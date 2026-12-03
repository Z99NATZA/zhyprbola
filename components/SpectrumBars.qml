import QtQuick

Item {
    id: visualizer

    enum Orientation {
        Bottom,
        Top,
        Center,
        Mirror,
        Inward
    }

    property var levels: backend.spectrum
    property int orientation: SpectrumBars.Bottom
    property int barCount: Math.max(24, Math.round(width / 10))
    property int gap: 4
    property real minimumBarHeight: 5
    property real sensitivity: 1.25
    property real barOpacity: 0.82
    property bool flatBaseline: false
    property color barColor: Theme.accent
    property int smoothingDuration: 130
    property bool adaptiveSmoothing: false
    property int riseDuration: 45
    property int fallDuration: 100
    // Peak focus: only bins that stand above the recent average move, so a
    // wide strip bounces at a few points instead of along its whole length.
    // The floor is a running average (peakFollow per frame, ~200 ms at 60 fps)
    // times peakFloor, so a beat that lifts every bin still pops out; what is
    // left is raised to peakCurve (above 1 keeps small rises small).
    property bool peakFocus: false
    property real peakFloor: 1.0
    property real peakCurve: 1.2
    property real peakFollow: 0.08
    property real recentAverage: -1
    property var focusedLevels: []
    // Wave (Inward only): one filled shape with no gaps. Neighbouring bars are
    // merged about every waveSpacing px (their tallest wins) and joined with
    // smooth curves, so peaks rise as broad hills; rise/fall timing matches bars.
    property bool wave: false
    property real waveSpacing: 48
    property var waveHeights: []
    readonly property bool showWave: wave && !radial && orientation === SpectrumBars.Inward
    // Line (Inward only): straight strokes joining the bar tips, one point per
    // bar column; shares the wave's eased heights.
    property bool line: false
    // lineFill makes it one solid shape down to the edge, like the wave but with
    // sharp teeth instead of curves.
    property bool lineFill: false
    readonly property int lineWidth: 4
    readonly property bool showLine: line && !radial && !showWave
        && orientation === SpectrumBars.Inward
    // Radial: sparse round-capped rays around a ring. The two halves mirror each
    // other like the bars and meet at the top (bass) and bottom. Rays stand
    // square on the ring with a round tip. The ring and ray reach follow the side; ray
    // and ring strokes keep a fixed px width, and the owner sets how many rays
    // fit (an even count, so the halves mirror).
    property bool radial: false
    property int radialCount: 40
    property real radialRayWidth: 6.4
    readonly property real radialRingRadius: Math.min(width, height) * 0.29
    property var radialLevels: []
    // Blocks (Inward only): the bars cut into rounded blocks that fade toward the
    // tips. Columns, gap, timing and baseline match the bars, so switching style
    // keeps everything in place. Every column keeps its base block lit.
    property bool blocks: false
    // dots draws the blocks as circles centered on the same columns.
    property bool dots: false
    readonly property int blockHeight: dots ? 8 : 9
    readonly property int blockGap: dots ? 6 : gap
    readonly property real blockFade: 0.44
    readonly property bool showBlocks: blocks && !radial && !showWave && !showLine
        && orientation === SpectrumBars.Inward
    readonly property int blockRows: Math.max(1,
        Math.floor((height + blockGap) / (blockHeight + blockGap)))
    property var blockHeights: []
    property var litBlocks: []
    readonly property int inwardBarCount: Math.max(2, barCount - barCount % 2)
    readonly property real inwardBarWidth: Math.max(2,
        (width - (inwardBarCount - 1) * gap) / inwardBarCount)

    function focusPeaks(source) {
        if (!source || source.length === 0)
            return []
        let sum = 0
        for (let index = 0; index < source.length; index++)
            sum += Math.max(0, source[index])
        const average = sum / source.length
        recentAverage = recentAverage < 0 ? average
            : recentAverage + (average - recentAverage) * peakFollow
        const floor = Math.min(0.9, recentAverage * peakFloor)
        const shaped = []
        for (let index = 0; index < source.length; index++)
            shaped.push(Math.pow(Math.max(0, source[index] - floor) / (1 - floor), peakCurve))
        return shaped
    }

    function easeFactor(duration) {
        return 1 - Math.exp(-3 * (1000 / 60) / Math.max(1, duration))
    }

    function updateBlocks() {
        const rise = easeFactor(riseDuration)
        const fall = easeFactor(fallDuration)
        const previous = blockHeights.length === inwardBarCount ? blockHeights : []
        const next = []
        const lit = []
        let changed = litBlocks.length !== inwardBarCount
        for (let column = 0; column < inwardBarCount; column++) {
            const target = levelAt(column, inwardBarCount)
            const current = column < previous.length ? previous[column] : target
            const level = current + (target - current) * (target > current ? rise : fall)
            next.push(level)
            lit.push(1 + Math.round(level * (blockRows - 1)))
            changed = changed || lit[column] !== litBlocks[column]
        }
        blockHeights = next
        // Most frames move a column by less than a block: nothing to repaint.
        if (!changed)
            return
        litBlocks = lit
        blocksCanvas.requestPaint()
    }

    function updateRadial() {
        const rise = easeFactor(riseDuration)
        const fall = easeFactor(fallDuration)
        const previous = radialLevels.length === radialCount ? radialLevels : []
        const next = []
        let changed = previous.length === 0
        for (let ray = 0; ray < radialCount; ray++) {
            // Few rays: the tallest of three neighbouring columns wins.
            let target = 0
            for (let part = 0; part < 3; part++)
                target = Math.max(target, levelAt(ray * 3 + part, radialCount * 3))
            const current = ray < previous.length ? previous[ray] : target
            const level = current + (target - current) * (target > current ? rise : fall)
            // Snap the tail so a quiet spectrum settles and stops repainting.
            next.push(Math.abs(target - level) < 0.002 ? target : level)
            changed = changed || next[ray] !== previous[ray]
        }
        if (!changed)
            return
        radialLevels = next
        radialCanvas.requestPaint()
    }

    function updateWave() {
        const step = inwardBarWidth + gap
        const group = showLine ? 1 : Math.max(1, Math.round(waveSpacing / step))
        const count = Math.ceil(inwardBarCount / group)
        const rise = easeFactor(riseDuration)
        const fall = easeFactor(fallDuration)
        const previous = waveHeights.length === count ? waveHeights : []
        const next = []
        for (let point = 0; point < count; point++) {
            let target = minimumBarHeight
            const end = Math.min(inwardBarCount, (point + 1) * group)
            for (let index = point * group; index < end; index++)
                target = Math.max(target, inwardHeight(index))
            const current = point < previous.length ? previous[point] : target
            next.push(current + (target - current) * (target > current ? rise : fall))
        }
        waveHeights = next
        if (showLine)
            lineCanvas.requestPaint()
        else
            waveCanvas.requestPaint()
    }

    // Level (0 to 1) of one of count columns, mirrored around the middle.
    function levelAt(index, count) {
        const source = (peakFocus ? focusedLevels : levels) || []
        if (source.length === 0)
            return 0

        const half = count / 2
        const mirroredIndex = Math.min(index, count - 1 - index)
        const sourceT = half === 1 ? 0 : 1 - mirroredIndex / (half - 1)
        const sample = Math.min(source.length - 1,
            Math.floor(sourceT * (source.length - 1)))
        const value = Math.max(0, source[sample])
        return Math.min(1, (peakFocus ? value : Math.sqrt(value)) * sensitivity)
    }

    function inwardHeight(index) {
        return minimumBarHeight
            + (height - minimumBarHeight) * levelAt(index, inwardBarCount)
    }

    readonly property string orientationLabel: {
        if (orientation === SpectrumBars.Top)
            return "Top"
        if (orientation === SpectrumBars.Center)
            return "Center"
        if (orientation === SpectrumBars.Mirror)
            return "Mirror"
        if (orientation === SpectrumBars.Inward)
            return "Inward"
        return "Bottom"
    }

    function cycleOrientation() {
        orientation = (orientation + 1) % 5
        bars.requestPaint()
    }

    onLevelsChanged: {
        if (peakFocus)
            focusedLevels = focusPeaks(levels)
        if (showWave || showLine)
            updateWave()
        if (showBlocks)
            updateBlocks()
        if (radial)
            updateRadial()
        if (orientation !== SpectrumBars.Inward)
            bars.requestPaint()
    }
    onOrientationChanged: bars.requestPaint()
    onBarCountChanged: bars.requestPaint()
    onGapChanged: bars.requestPaint()
    onMinimumBarHeightChanged: bars.requestPaint()
    onSensitivityChanged: bars.requestPaint()
    onBarColorChanged: bars.requestPaint()
    onBarOpacityChanged: bars.requestPaint()
    onWidthChanged: bars.requestPaint()
    onHeightChanged: bars.requestPaint()

    Canvas {
        id: bars
        anchors.fill: parent
        visible: visualizer.orientation !== SpectrumBars.Inward

        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)

            const count = Math.max(1, visualizer.barCount)
            const totalGap = visualizer.gap * (count - 1)
            const barWidth = Math.max(2, (width - totalGap) / count)
            const source = visualizer.levels || []

            ctx.globalAlpha = visualizer.barOpacity
            ctx.fillStyle = visualizer.barColor

            for (let index = 0; index < count; index++) {
                const t = count === 1 ? 0 : index / (count - 1)
                let sourceT = t

                if (visualizer.orientation === SpectrumBars.Top)
                    sourceT = 1 - t
                else if (visualizer.orientation === SpectrumBars.Mirror)
                    sourceT = Math.abs(t - 0.5) * 2

                let level = 0
                if (source.length > 0) {
                    const sample = Math.min(source.length - 1,
                        Math.floor(sourceT * source.length))
                    level = Math.sqrt(Math.max(0, source[sample])) * visualizer.sensitivity
                }

                const boundedLevel = Math.min(1, Math.max(0, level))
                const barHeight = visualizer.minimumBarHeight
                    + (height - visualizer.minimumBarHeight) * boundedLevel
                const x = index * (barWidth + visualizer.gap)
                let y = height - barHeight

                if (visualizer.orientation === SpectrumBars.Top)
                    y = 0
                else if (visualizer.orientation === SpectrumBars.Center
                    || visualizer.orientation === SpectrumBars.Mirror)
                    y = (height - barHeight) / 2

                ctx.fillRect(x, y, barWidth, barHeight)
            }
        }
    }

    onShowWaveChanged: if (showWave) updateWave()

    Canvas {
        id: waveCanvas
        objectName: "spectrum-wave"
        anchors.fill: parent
        visible: visualizer.showWave

        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            const heights = visualizer.waveHeights
            if (heights.length === 0)
                return
            const span = width / heights.length
            const pointX = index => (index + 0.5) * span
            const pointY = index => height - heights[index]

            ctx.globalAlpha = visualizer.barOpacity
            ctx.fillStyle = visualizer.barColor
            ctx.beginPath()
            ctx.moveTo(0, height)
            ctx.lineTo(0, pointY(0))
            ctx.lineTo(pointX(0), pointY(0))
            // Curves pass through midpoints with the samples as control
            // points, so the surface never dips below the baseline.
            for (let index = 1; index < heights.length - 1; index++) {
                ctx.quadraticCurveTo(pointX(index), pointY(index),
                    (pointX(index) + pointX(index + 1)) / 2,
                    (pointY(index) + pointY(index + 1)) / 2)
            }
            const last = heights.length - 1
            ctx.lineTo(pointX(last), pointY(last))
            ctx.lineTo(width, pointY(last))
            ctx.lineTo(width, height)
            ctx.closePath()
            ctx.fill()
        }
    }

    onShowLineChanged: if (showLine) updateWave()

    Canvas {
        id: lineCanvas
        objectName: "spectrum-line"
        anchors.fill: parent
        visible: visualizer.showLine

        Connections {
            target: visualizer
            function onLineFillChanged() { lineCanvas.requestPaint() }
        }

        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            const heights = visualizer.waveHeights
            if (heights.length === 0)
                return
            const step = visualizer.inwardBarWidth + visualizer.gap
            // A stroke needs half its width kept inside; a solid shape does not.
            const inset = visualizer.lineFill ? 0 : visualizer.lineWidth / 2
            const pointY = index => Math.max(inset,
                height - Math.max(inset, heights[index]))

            ctx.globalAlpha = visualizer.barOpacity
            ctx.fillStyle = visualizer.barColor
            ctx.strokeStyle = visualizer.barColor
            ctx.lineWidth = visualizer.lineWidth
            ctx.lineJoin = "round"
            // Start and end level past the sides so the line spans the edge.
            ctx.beginPath()
            ctx.moveTo(-inset, pointY(0))
            // The mirrored middle columns are equal: one point keeps the peak sharp.
            const middle = heights.length / 2
            for (let index = 0; index < heights.length; index++) {
                if (index === middle)
                    continue
                ctx.lineTo(index === middle - 1 ? width / 2
                    : index * step + visualizer.inwardBarWidth / 2, pointY(index))
            }
            ctx.lineTo(width + inset, pointY(heights.length - 1))
            if (!visualizer.lineFill) {
                ctx.stroke()
                return
            }
            ctx.lineTo(width, height)
            ctx.lineTo(0, height)
            ctx.closePath()
            ctx.fill()
        }
    }

    onRadialChanged: if (radial) updateRadial()
    onRadialCountChanged: if (radial) updateRadial()
    onRadialRayWidthChanged: radialCanvas.requestPaint()

    Canvas {
        id: radialCanvas
        objectName: "spectrum-radial"
        anchors.fill: parent
        visible: visualizer.radial
        // Hidden while its card is a resize draft: draw at the new size on return.
        onVisibleChanged: if (visible) requestPaint()

        Connections {
            target: visualizer
            function onBarColorChanged() { radialCanvas.requestPaint() }
            function onBarOpacityChanged() { radialCanvas.requestPaint() }
        }

        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            const levels = visualizer.radialLevels
            const side = Math.min(width, height)
            if (levels.length === 0 || side <= 0)
                return
            const rayWidth = visualizer.radialRayWidth
            const base = visualizer.radialRingRadius
            const half = rayWidth / 2
            const reach = side * 0.5 - half - base

            ctx.translate(width / 2, height / 2)
            ctx.globalAlpha = visualizer.barOpacity
            ctx.fillStyle = visualizer.barColor
            ctx.beginPath()
            for (let ray = 0; ray < levels.length; ray++) {
                // Half a step off the axis, starting at the bottom, clockwise.
                const angle = Math.PI / 2 + (ray + 0.5) * 2 * Math.PI / levels.length
                const tip = base + Math.max(0.01, reach * levels[ray])
                const cos = Math.cos(angle)
                const sin = Math.sin(angle)
                // One filled shape per ray, so nothing overlaps: square on the
                // ring, a round cap past the tip.
                ctx.moveTo(cos * base + sin * half, sin * base - cos * half)
                ctx.lineTo(cos * tip + sin * half, sin * tip - cos * half)
                ctx.arc(cos * tip, sin * tip, half, angle - Math.PI / 2, angle + Math.PI / 2)
                ctx.lineTo(cos * base - sin * half, sin * base + cos * half)
                ctx.closePath()
            }
            ctx.fill()

            ctx.globalAlpha = visualizer.barOpacity * 0.55
            ctx.strokeStyle = visualizer.barColor
            ctx.lineWidth = 3
            ctx.beginPath()
            ctx.arc(0, 0, side * 0.26, 0, 2 * Math.PI)
            ctx.stroke()
        }
    }

    onShowBlocksChanged: if (showBlocks) updateBlocks()
    onBlockRowsChanged: if (showBlocks) updateBlocks()
    onInwardBarCountChanged: if (showBlocks) updateBlocks()

    Canvas {
        id: blocksCanvas
        objectName: "spectrum-blocks"
        anchors.fill: parent
        visible: visualizer.showBlocks

        Connections {
            target: visualizer
            function onBarColorChanged() { blocksCanvas.requestPaint() }
            function onBarOpacityChanged() { blocksCanvas.requestPaint() }
            function onDotsChanged() { blocksCanvas.requestPaint() }
        }

        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            const lit = visualizer.litBlocks
            const stepX = visualizer.inwardBarWidth + visualizer.gap
            const stepY = visualizer.blockHeight + visualizer.blockGap
            // Whole pixels keep the block edges crisp.
            const left = column => Math.round(column * stepX)
            const blockWidth = Math.max(1,
                Math.floor(visualizer.inwardBarWidth))

            ctx.fillStyle = visualizer.barColor
            ctx.fillRule = Qt.WindingFill
            // One path per row: every block in a row shares its opacity.
            for (let row = 0; row < visualizer.blockRows; row++) {
                ctx.globalAlpha = visualizer.barOpacity
                    * (1 - visualizer.blockFade * row / Math.max(1, visualizer.blockRows - 1))
                const y = height - row * stepY - visualizer.blockHeight
                ctx.beginPath()
                for (let column = 0; column < lit.length; column++) {
                    if (row >= lit[column])
                        continue
                    if (visualizer.dots) {
                        const size = visualizer.blockHeight
                        ctx.ellipse(left(column) + Math.round((blockWidth - size) / 2), y,
                            size, size)
                        continue
                    }
                    ctx.roundedRect(left(column), y, blockWidth, visualizer.blockHeight, 3, 3)
                    if (row === 0 && visualizer.flatBaseline)
                        ctx.rect(left(column), height - 3, blockWidth, 3)
                }
                ctx.fill()
            }
        }
    }

    Item {
        id: inwardBars
        anchors.fill: parent
        visible: visualizer.orientation === SpectrumBars.Inward
            && !visualizer.radial && !visualizer.showWave && !visualizer.showLine
            && !visualizer.showBlocks
        opacity: visualizer.barOpacity

        Repeater {
            // No bar delegates (and their per-frame bindings) while a canvas style shows.
            model: visualizer.radial || visualizer.showWave || visualizer.showLine
                || visualizer.showBlocks ? 0 : visualizer.inwardBarCount

            delegate: Item {
                id: bar
                required property int index
                readonly property real targetHeight: visualizer.inwardHeight(index)
                property real displayedHeight: visualizer.minimumBarHeight
                property int transitionDuration: visualizer.smoothingDuration

                onTargetHeightChanged: {
                    if (!visualizer.adaptiveSmoothing)
                        return
                    transitionDuration = targetHeight > displayedHeight
                        ? visualizer.riseDuration : visualizer.fallDuration
                    displayedHeight = targetHeight
                }

                Behavior on displayedHeight {
                    enabled: visualizer.adaptiveSmoothing
                    NumberAnimation {
                        duration: bar.transitionDuration
                        easing.type: Easing.OutCubic
                    }
                }

                x: index * (visualizer.inwardBarWidth + visualizer.gap)
                width: visualizer.inwardBarWidth
                height: inwardBars.height

                Rectangle {
                    id: roundedBar
                    anchors.bottom: parent.bottom
                    width: bar.width
                    height: visualizer.adaptiveSmoothing
                        ? bar.displayedHeight : bar.targetHeight
                    // One shape per bar: a separate square patch at the base
                    // would overlap it and show through the group opacity.
                    radius: width / 2
                    bottomLeftRadius: visualizer.flatBaseline ? 0 : radius
                    bottomRightRadius: visualizer.flatBaseline ? 0 : radius
                    color: visualizer.barColor

                    Behavior on height {
                        enabled: !visualizer.adaptiveSmoothing
                        NumberAnimation {
                            duration: visualizer.smoothingDuration
                            easing.type: Easing.OutCubic
                        }
                    }
                }
            }
        }
    }

    Behavior on opacity {
        NumberAnimation {
            duration: 180
            easing.type: Easing.OutCubic
        }
    }
}
