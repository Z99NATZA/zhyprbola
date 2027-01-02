import QtQuick
import QtQuick.Controls
import QtQuick.Window
import "components" as Components

Window {
    id: host
    visible: screenshots.opened
    width: 600
    height: 564
    minimumWidth: 360
    minimumHeight: 300
    flags: Qt.FramelessWindowHint | Qt.Tool
    modality: Qt.NonModal
    color: "transparent"
    title: "Zhyprbola Screenshots"
    property Item renameEditor: null
    property string renameError: ""

    function cancelRename() {
        const editor = renameEditor
        renameEditor = null
        renameError = ""
        if (editor) editor.focus = false
    }

    function commitRename(path, name) {
        renameError = screenshots.renameScreenshot(path, name)
        if (renameError === "") cancelRename()
    }

    function openPreview(index) {
        const row = images.itemAtIndex(index)
        if (!row) return
        const preview = previewComponent.createObject(host, {imageUrl: row.imageUrl})
        if (!preview) return
        screenshots.dismiss()
    }

    Shortcut { sequence: "Ctrl+C"; enabled: !host.renameEditor; onActivated: screenshots.copyPaths() }
    Shortcut { sequence: "Ctrl+A"; enabled: !host.renameEditor; onActivated: screenshots.selectAll() }
    Shortcut { sequence: "Delete"; enabled: !host.renameEditor; onActivated: screenshots.deleteSelected() }
    Shortcut { sequence: "Ctrl+Z"; enabled: !host.renameEditor; onActivated: screenshots.undo() }
    Shortcut { sequence: "Escape"; enabled: !host.renameEditor && !browserMenu.menuVisible; onActivated: screenshots.dismiss() }
    onActiveChanged: {
        if (active) screenshots.refresh()
        else cancelRename()
    }
    onVisibleChanged: if (!visible) cancelRename()
    onClosing: function(close) {
        close.accepted = false
        screenshots.dismiss()
    }

    Rectangle {
        objectName: "screenshotSurface"
        anchors.fill: parent
        radius: 18
        topLeftRadius: screenshots.edgeSide === "left" ? 0 : 18
        bottomLeftRadius: screenshots.edgeSide === "left" ? 0 : 18
        topRightRadius: screenshots.edgeSide === "right" ? 0 : 18
        bottomRightRadius: screenshots.edgeSide === "right" ? 0 : 18
        color: Components.Theme.componentSurfaceFor("screenshots")
        border.width: browserMenu.borderVisible ? 1 : 0
        border.color: browserMenu.borderColor

        Text {
            x: 18; y: 16
            text: "Screenshots"
            color: Components.Theme.text
            font.pixelSize: 20
            font.weight: Font.DemiBold
        }
        Text {
            anchors.right: parent.right
            anchors.rightMargin: 18
            y: 20
            text: screenshots.selectedPaths.length + " selected"
            color: Components.Theme.mutedText
            font.pixelSize: 12
        }
        ListView {
            id: images
            objectName: "screenshotList"
            property int hoveredIndex: -1
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: footer.top
                leftMargin: 12; rightMargin: 12; topMargin: 54; bottomMargin: 10 }
            clip: true
            spacing: 6
            boundsBehavior: Flickable.DragAndOvershootBounds
            flickableDirection: Flickable.VerticalFlick
            model: screenshots
            header: Item { width: images.width; height: 12 }
            footer: Item { width: images.width; height: 20 }
            ScrollBar.vertical: ScrollBar {
                id: scrollBar
                objectName: "screenshotScrollBar"
                policy: ScrollBar.AsNeeded
                visible: images.contentHeight > images.height
                contentItem: Rectangle {
                    implicitWidth: 4
                    implicitHeight: 30
                    radius: 2
                    color: Components.Theme.accent
                    opacity: scrollBar.active ? 0.8 : 0.4
                }
                background: Item { }
            }
            delegate: Item {
                id: row
                required property int index
                required property string fileName
                required property string filePath
                required property url imageUrl
                required property string modified
                readonly property bool selected: screenshots.selectedPaths.indexOf(filePath) >= 0
                readonly property Item selectionCard: card
                readonly property Item nameLabel: fileNameLabel
                readonly property bool renaming: host.renameEditor === renameInput
                width: images.width - 12
                height: 88

                function beginRename() {
                    renameInput.text = fileName
                    host.renameEditor = renameInput
                    renameInput.forceActiveFocus()
                    renameInput.select(0, fileName.lastIndexOf("."))
                }

                Rectangle {
                    id: card
                    x: 24
                    width: parent.width - 24
                    height: parent.height
                    radius: 9
                    color: row.selected ? Components.Theme.selected
                        : images.hoveredIndex === row.index
                            ? Components.Theme.controlHover : Components.Theme.control
                    Image {
                        x: 8; y: 8
                        width: 104; height: 72
                        source: row.imageUrl
                        asynchronous: true
                        sourceSize: Qt.size(208, 144)
                        fillMode: Image.PreserveAspectFit
                    }
                    Column {
                        x: 124; y: 18
                        width: parent.width - x - 12
                        spacing: 8
                        Item {
                            width: parent.width
                            height: fileNameLabel.implicitHeight
                            Text {
                                id: fileNameLabel
                                anchors.fill: parent
                                visible: !row.renaming
                                text: row.fileName
                                color: Components.Theme.text
                                elide: Text.ElideMiddle
                                font.pixelSize: 13
                            }
                            TextInput {
                                id: renameInput
                                objectName: "screenshotRenameInput"
                                anchors.fill: parent
                                visible: row.renaming
                                clip: true
                                color: Components.Theme.text
                                selectionColor: Components.Theme.accent
                                selectedTextColor: Components.Theme.accentText
                                font: fileNameLabel.font
                                selectByMouse: true
                                Accessible.name: "Screenshot file name"
                                Keys.onEscapePressed: host.cancelRename()
                                onActiveFocusChanged: if (!activeFocus && row.renaming) host.cancelRename()
                                onTextEdited: host.renameError = ""
                                onAccepted: host.commitRename(row.filePath, text)
                            }
                            Rectangle {
                                y: parent.height + 2
                                width: parent.width
                                height: 1
                                visible: row.renaming
                                color: Components.Theme.accent
                            }
                        }
                        Text { text: row.modified; color: Components.Theme.mutedText; font.pixelSize: 11 }
                    }
                }
            }
            Text {
                anchors.centerIn: parent
                visible: images.count === 0
                text: "No screenshots"
                color: Components.Theme.mutedText
            }
        }
        MouseArea {
            id: selectionArea
            objectName: "screenshotSelectionArea"
            anchors.fill: images
            anchors.rightMargin: 12
            clip: true
            hoverEnabled: true
            preventStealing: true
            acceptedButtons: Qt.LeftButton
            cursorShape: overRenameInput(mouseX, mouseY) ? Qt.IBeamCursor : Qt.ArrowCursor
            property real startX: 0
            property real startY: 0
            property real endX: 0
            property real endY: 0
            property bool dragging: false
            property bool skipClick: false

            function overRenameInput(x, y) {
                const editor = host.renameEditor
                return editor !== null && editor.contains(mapToItem(editor, x, y))
            }

            function overName(row, x, y) {
                const label = row.nameLabel
                const point = mapToItem(label, x, y)
                return label.contains(point) && point.x < label.contentWidth
            }

            function indexAtCard(x, y) {
                const index = images.indexAt(x, y + images.contentY)
                if (index < 0) return -1
                const item = images.itemAtIndex(index)
                if (!item) return -1
                const card = item.selectionCard
                const point = card.mapToItem(selectionArea, 0, 0)
                return x >= point.x && x < point.x + card.width
                    && y >= point.y && y < point.y + card.height ? index : -1
            }

            function updateSelection() {
                const left = Math.min(startX, endX)
                const right = Math.max(startX, endX) + 1
                const top = Math.min(startY, endY)
                const bottom = Math.max(startY, endY) + 1
                const indices = []
                for (let i = 0; i < images.count; ++i) {
                    const item = images.itemAtIndex(i)
                    if (!item) continue
                    const card = item.selectionCard
                    const point = card.mapToItem(selectionArea, 0, 0)
                    if (point.x < right && point.x + card.width > left
                        && point.y < bottom && point.y + card.height > top)
                        indices.push(i)
                }
                screenshots.selectIndices(indices)
            }

            onPressed: function(mouse) {
                if (overRenameInput(mouse.x, mouse.y)) {
                    mouse.accepted = false
                    return
                }
                host.cancelRename()
                startX = endX = mouse.x
                startY = endY = mouse.y
                dragging = false
                skipClick = false
            }
            onPositionChanged: function(mouse) {
                if (!pressed) {
                    images.hoveredIndex = indexAtCard(mouse.x, mouse.y)
                    return
                }
                endX = mouse.x
                endY = mouse.y
                if (!dragging && Math.hypot(endX - startX, endY - startY) >= 6) {
                    dragging = true
                    skipClick = true
                    images.hoveredIndex = -1
                }
                if (dragging) updateSelection()
            }
            onReleased: function(mouse) {
                if (dragging) {
                    endX = mouse.x
                    endY = mouse.y
                    updateSelection()
                }
                dragging = false
            }
            onCanceled: dragging = false
            onClicked: function(mouse) {
                if (skipClick) return
                const index = indexAtCard(mouse.x, mouse.y)
                const control = !!(mouse.modifiers & Qt.ControlModifier)
                const shift = !!(mouse.modifiers & Qt.ShiftModifier)
                if (index >= 0) {
                    const row = images.itemAtIndex(index)
                    if (!control && !shift && row.selected && screenshots.selectedPaths.length === 1
                        && overName(row, mouse.x, mouse.y))
                        row.beginRename()
                    else
                        screenshots.select(index, control, shift)
                } else if (!control) {
                    screenshots.selectIndices([])
                }
            }
            onDoubleClicked: function(mouse) {
                if (skipClick) return
                const index = indexAtCard(mouse.x, mouse.y)
                if (index >= 0) {
                    const row = images.itemAtIndex(index)
                    const onName = overName(row, mouse.x, mouse.y)
                    const selectionModifier = mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)
                    if (overRenameInput(mouse.x, mouse.y) || (onName && selectionModifier)) {
                        mouse.accepted = false
                        return
                    }
                    screenshots.select(index, false, false)
                    if (onName) row.beginRename()
                    else host.openPreview(index)
                }
            }
            onExited: images.hoveredIndex = -1
            onWheel: function(wheel) {
                wheel.accepted = false
            }

            Rectangle {
                x: Math.min(selectionArea.startX, selectionArea.endX)
                y: Math.min(selectionArea.startY, selectionArea.endY)
                width: Math.abs(selectionArea.endX - selectionArea.startX)
                height: Math.abs(selectionArea.endY - selectionArea.startY)
                visible: selectionArea.dragging
                color: Qt.rgba(Components.Theme.accent.r, Components.Theme.accent.g,
                    Components.Theme.accent.b, 0.16)
                border.color: Components.Theme.accent
                border.width: 1
            }
        }
        Column {
            id: footer
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 16 }
            spacing: 6
            Text {
                width: parent.width
                text: host.renameError || screenshots.error
                visible: text.length > 0
                color: Components.Theme.accent
                wrapMode: Text.Wrap
                font.pixelSize: 12
            }
            Item {
                width: parent.width
                height: 34
                Button {
                    id: selectAllButton
                    objectName: "screenshotSelectAllButton"
                    readonly property bool allSelected: images.count > 0
                        && screenshots.selectedPaths.length === images.count
                    anchors.right: deleteButton.left
                    anchors.rightMargin: 8
                    width: 104
                    height: parent.height
                    text: allSelected ? "Deselect all" : "Select all"
                    enabled: images.count > 0
                    opacity: enabled ? 1 : 0.4
                    onClicked: {
                        host.cancelRename()
                        if (allSelected) screenshots.selectIndices([])
                        else screenshots.selectAll()
                    }
                    background: Rectangle {
                        radius: 8
                        color: selectAllButton.hovered ? Components.Theme.controlHover
                            : selectAllButton.allSelected ? Components.Theme.selected
                                : Components.Theme.control
                    }
                    contentItem: Text {
                        text: selectAllButton.text
                        color: Components.Theme.text
                        font.pixelSize: 13
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Button {
                    id: deleteButton
                    objectName: "screenshotDeleteButton"
                    anchors.right: parent.right
                    width: 88
                    height: parent.height
                    text: "Delete"
                    enabled: screenshots.selectedPaths.length > 0
                    opacity: enabled ? 1 : 0.4
                    onClicked: {
                        host.cancelRename()
                        screenshots.deleteSelected()
                    }
                    background: Rectangle {
                        radius: 8
                        color: deleteButton.down ? Qt.darker(Components.Theme.accent, 1.15)
                            : deleteButton.hovered ? Qt.lighter(Components.Theme.accent, 1.1)
                            : Components.Theme.accent
                    }
                    contentItem: Text {
                        text: deleteButton.text
                        color: Components.Theme.accentText
                        font.pixelSize: 13
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
        Components.CardBorderMenu {
            id: browserMenu
            componentKey: "screenshots"
        }
    }

    Component {
        id: previewComponent
        Window {
            id: preview
            objectName: "screenshotPreviewWindow"
            property url imageUrl
            property bool controlsVisible: false
            property bool initialized: false
            property real imageAspect: 1
            visible: false
            transientParent: null
            modality: Qt.NonModal
            flags: Qt.FramelessWindowHint | Qt.Dialog
            color: "transparent"
            width: 660
            height: 510
            minimumWidth: 240
            minimumHeight: 180
            title: "Zhyprbola Screenshot Preview"

            function showImage() {
                if (initialized || fullImage.status !== Image.Ready) return
                initialized = true
                const imageWidth = fullImage.sourceSize.width
                const imageHeight = fullImage.sourceSize.height
                imageAspect = imageWidth / imageHeight
                const scale = Math.min(1, 660 / imageWidth, 510 / imageHeight,
                    Screen.width * 0.85 / imageWidth, Screen.height * 0.85 / imageHeight)
                minimumWidth = Math.max(1, Math.round(Math.min(imageWidth, 240, 180 * imageAspect)))
                minimumHeight = Math.max(1, Math.round(Math.min(imageHeight, 180, 240 / imageAspect)))
                resizeTo(imageWidth * scale)
                x = Math.round(Screen.virtualX + (Screen.width - width) / 2)
                y = Math.round(Screen.virtualY + (Screen.height - height) / 2)
                visible = true
                requestActivate()
            }

            function resizeTo(imageWidth) {
                const nextWidth = Math.max(minimumWidth, imageWidth, minimumHeight * imageAspect)
                width = Math.round(nextWidth)
                height = Math.max(minimumHeight, Math.round(nextWidth / imageAspect))
            }

            function dismiss() {
                visible = false
                imageUrl = ""
                destroy()
            }

            onClosing: function(close) {
                close.accepted = false
                dismiss()
            }

            Shortcut { sequence: "Escape"; enabled: !previewMenu.menuVisible; onActivated: preview.dismiss() }

            HoverHandler {
                parent: preview.contentItem
                onHoveredChanged: {
                    if (hovered) {
                        hideControls.stop()
                        preview.controlsVisible = true
                    } else {
                        hideControls.restart()
                    }
                }
            }

            Timer {
                id: hideControls
                interval: 100
                onTriggered: preview.controlsVisible = false
            }

            Image {
                id: fullImage
                objectName: "screenshotPreviewImage"
                anchors.fill: parent
                source: preview.imageUrl
                opacity: Components.Theme.componentOpacityPercentFor("screenshots") / 100
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                onStatusChanged: preview.showImage()
            }

            Rectangle {
                objectName: "screenshotPreviewBorder"
                anchors.fill: parent
                color: "transparent"
                border.width: previewMenu.borderVisible ? 1 : 0
                border.color: previewMenu.borderColor
            }

            MouseArea {
                objectName: "screenshotPreviewMoveArea"
                anchors.fill: parent
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                onPressed: preview.startSystemMove()
            }

            Components.CardBorderMenu {
                id: previewMenu
                componentKey: "screenshots"
                // A preview of a small screenshot can be smaller than the menu.
                separateWindow: preview.width < 240 || preview.height < 100
            }

            Item {
                id: previewClose
                objectName: "screenshotPreviewCloseButton"
                visible: preview.controlsVisible
                width: 32
                height: 32
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 20

                Text {
                    anchors.centerIn: parent
                    text: "×"
                    color: "white"
                    style: Text.Outline
                    styleColor: "#88000000"
                    font.pixelSize: 30
                    font.weight: Font.Bold
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: preview.dismiss()
                }
            }

            Item {
                objectName: "screenshotPreviewResizeHandle"
                visible: preview.controlsVisible
                width: 28
                height: 28
                anchors.right: parent.right
                anchors.bottom: parent.bottom

                Canvas {
                    anchors.centerIn: parent
                    width: 16
                    height: 16
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.reset()
                        ctx.lineCap = "round"
                        for (const stroke of [{color: "#88000000", width: 3},
                                {color: "white", width: 1.5}]) {
                            ctx.strokeStyle = stroke.color
                            ctx.lineWidth = stroke.width
                            ctx.beginPath()
                            ctx.moveTo(3, 14)
                            ctx.lineTo(14, 3)
                            ctx.moveTo(9, 14)
                            ctx.lineTo(14, 9)
                            ctx.stroke()
                        }
                    }
                }

                MouseArea {
                    id: resizeArea
                    objectName: "screenshotPreviewResizeArea"
                    anchors.fill: parent
                    cursorShape: Qt.SizeFDiagCursor
                    preventStealing: true
                    property point startPointer
                    property real startWidth: 0
                    onPressed: function(mouse) {
                        startPointer = mapToGlobal(mouse.x, mouse.y)
                        startWidth = preview.width
                    }
                    onPositionChanged: function(mouse) {
                        if (!pressed) return
                        const point = mapToGlobal(mouse.x, mouse.y)
                        const ratio = preview.imageAspect
                        const deltaWidth = ((point.x - startPointer.x) * ratio * ratio
                            + (point.y - startPointer.y) * ratio) / (ratio * ratio + 1)
                        preview.resizeTo(startWidth + deltaWidth)
                    }
                }
            }
        }
    }
}
