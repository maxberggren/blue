import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: sheet
    property bool open: false
    property string threadKey: ""
    property string imageUrl: ""
    property string sourcePath: ""

    property real zoom: 1.0
    property real offsetX: 0.0
    property real offsetY: 0.0

    readonly property int stageSize: Math.max(148, Math.min(284, Math.min(sheet.width - 72, sheet.height - 210)))
    readonly property int cropDiameter: Math.round(stageSize * 0.82)

    readonly property real imgW: Math.max(1, photo.implicitWidth)
    readonly property real imgH: Math.max(1, photo.implicitHeight)
    readonly property real baseScale: cropDiameter / Math.min(imgW, imgH)
    readonly property real renderedW: imgW * baseScale * zoom
    readonly property real renderedH: imgH * baseScale * zoom
    readonly property real maxOffsetX: Math.max(0, (renderedW - cropDiameter) / 2)
    readonly property real maxOffsetY: Math.max(0, (renderedH - cropDiameter) / 2)

    signal closed()
    signal chooseDifferent(string threadKey)

    opacity: open ? 1.0 : 0.0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

    function openFor(key, url, path) {
        threadKey = key
        sourcePath = path
        imageUrl = ""
        zoom = 1.0
        offsetX = 0.0
        offsetY = 0.0
        imageUrl = url
        open = true
        sheet.forceActiveFocus()
    }

    function clampOffsets() {
        offsetX = Math.max(-maxOffsetX, Math.min(maxOffsetX, offsetX))
        offsetY = Math.max(-maxOffsetY, Math.min(maxOffsetY, offsetY))
    }

    function setZoom(nextZoom) {
        const clamped = Math.max(1.0, Math.min(4.0, nextZoom))
        if (Math.abs(clamped - zoom) < 0.0001)
            return
        const ratio = clamped / zoom
        zoom = clamped
        offsetX = offsetX * ratio
        offsetY = offsetY * ratio
        clampOffsets()
    }

    function resetCrop() {
        zoom = 1.0
        offsetX = 0.0
        offsetY = 0.0
    }

    function commitCrop() {
        if (photo.status !== Image.Ready || renderedW <= 0 || renderedH <= 0)
            return
        const rx = (renderedW - cropDiameter) / 2 - offsetX
        const ry = (renderedH - cropDiameter) / 2 - offsetY
        const nx = rx / renderedW
        const ny = ry / renderedH
        const nw = cropDiameter / renderedW
        const nh = cropDiameter / renderedH
        if (backend.saveCroppedAvatar(threadKey, sourcePath, nx, ny, nw, nh))
            sheet.closed()
    }

    Keys.onEscapePressed: sheet.closed()
    Keys.onReturnPressed: commitCrop()
    Keys.onEnterPressed: commitCrop()

    Rectangle {
        anchors.fill: parent
        color: theme.isLight ? "#66000000" : "#b0000000"

        MouseArea {
            anchors.fill: parent
            onClicked: sheet.closed()
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 24, 360)
        implicitHeight: Math.min(parent.height - 24, contentCol.implicitHeight + 40)
        radius: theme.radius
        color: theme.elevated
        border.color: theme.border
        border.width: 1
        scale: sheet.open ? 1.0 : 0.96
        Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: contentCol
            anchors.fill: parent
            anchors.margins: 20
            spacing: 14

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Crop Profile Picture")
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: theme.textPrimary
                }

                IconButton {
                    iconName: "close"
                    onClicked: sheet.closed()
                }
            }

            // Circular crop viewport
            Rectangle {
                id: stage
                Layout.alignment: Qt.AlignHCenter
                width: sheet.stageSize
                height: sheet.stageSize
                radius: theme.smallRadius
                color: theme.isLight ? "#e8e8ec" : "#0a0a0c"
                border.color: theme.border
                border.width: 1
                clip: true

                Image {
                    id: photo
                    source: sheet.imageUrl
                    sourceSize.width: 1024
                    sourceSize.height: 1024
                    autoTransform: true
                    asynchronous: true
                    cache: false
                    smooth: true
                    mipmap: true
                    width: sheet.renderedW
                    height: sheet.renderedH
                    x: (stage.width - width) / 2 + sheet.offsetX
                    y: (stage.height - height) / 2 + sheet.offsetY
                    onStatusChanged: {
                        if (status === Image.Ready)
                            sheet.clampOffsets()
                    }
                }

                // Translucent dark scrim with circular spotlight cutout
                Canvas {
                    id: scrimCanvas
                    anchors.fill: parent
                    z: 2
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.fillStyle = "rgba(0, 0, 0, 0.58)"
                        ctx.fillRect(0, 0, width, height)

                        const cx = width / 2
                        const cy = height / 2
                        const r = sheet.cropDiameter / 2

                        ctx.save()
                        ctx.globalCompositeOperation = "destination-out"
                        ctx.beginPath()
                        ctx.arc(cx, cy, r, 0, Math.PI * 2)
                        ctx.fill()
                        ctx.restore()

                        ctx.strokeStyle = "rgba(255, 255, 255, 0.52)"
                        ctx.lineWidth = 1.5
                        ctx.beginPath()
                        ctx.arc(cx, cy, r, 0, Math.PI * 2)
                        ctx.stroke()
                    }
                    Component.onCompleted: requestPaint()
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                }

                // Drag to pan + double-click to reset
                MouseArea {
                    id: dragArea
                    anchors.fill: parent
                    z: 3
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    property real lastX: 0
                    property real lastY: 0

                    onPressed: function(mouse) {
                        lastX = mouse.x
                        lastY = mouse.y
                    }
                    onPositionChanged: function(mouse) {
                        if (!pressed)
                            return
                        sheet.offsetX += (mouse.x - lastX)
                        sheet.offsetY += (mouse.y - lastY)
                        sheet.clampOffsets()
                        lastX = mouse.x
                        lastY = mouse.y
                    }
                    onDoubleClicked: sheet.resetCrop()
                }

                // Scroll wheel to zoom
                WheelHandler {
                    onWheel: function(event) {
                        const step = event.angleDelta.y > 0 ? 1.1 : (1.0 / 1.1)
                        sheet.setZoom(sheet.zoom * step)
                    }
                }
            }

            // Zoom slider row
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Label {
                    text: "−"
                    font.pixelSize: 15
                    font.weight: Font.Medium
                    color: theme.textSecondary
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: sheet.setZoom(sheet.zoom - 0.25)
                    }
                }

                Slider {
                    id: zoomSlider
                    Layout.fillWidth: true
                    from: 1.0
                    to: 4.0
                    stepSize: 0.01
                    value: sheet.zoom
                    onMoved: sheet.setZoom(value)

                    background: Rectangle {
                        x: zoomSlider.leftPadding
                        y: zoomSlider.topPadding + zoomSlider.availableHeight / 2 - height / 2
                        width: zoomSlider.availableWidth
                        height: 4
                        radius: 2
                        color: theme.surfaceHover

                        Rectangle {
                            width: zoomSlider.visualPosition * parent.width
                            height: parent.height
                            radius: 2
                            color: theme.accent
                        }
                    }

                    handle: Rectangle {
                        x: zoomSlider.leftPadding + zoomSlider.visualPosition * (zoomSlider.availableWidth - width)
                        y: zoomSlider.topPadding + zoomSlider.availableHeight / 2 - height / 2
                        width: 14
                        height: 14
                        radius: 7
                        color: theme.textPrimary
                        border.color: theme.accent
                        border.width: zoomSlider.pressed ? 2 : 1

                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.NoButton
                            cursorShape: Qt.PointingHandCursor
                        }
                    }
                }

                Label {
                    text: "+"
                    font.pixelSize: 15
                    font.weight: Font.Medium
                    color: theme.textSecondary
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: sheet.setZoom(sheet.zoom + 0.25)
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Drag to reposition · Scroll to zoom · Double-click to reset")
                font.pixelSize: 11
                color: theme.textMuted
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ActionButton {
                    text: qsTr("Change…")
                    onClicked: {
                        const k = sheet.threadKey
                        sheet.closed()
                        sheet.chooseDifferent(k)
                    }
                }

                Item { Layout.fillWidth: true }

                ActionButton {
                    text: qsTr("Cancel")
                    onClicked: sheet.closed()
                }

                ActionButton {
                    text: qsTr("Save")
                    primary: true
                    enabled: photo.status === Image.Ready
                    onClicked: sheet.commitCrop()
                }
            }
        }
    }
}
