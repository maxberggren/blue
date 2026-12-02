import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Right-click Cut / Copy / Paste / Select all menu for TextEdit and TextInput,
// styled like the sidebar thread menu. Call openFor(textItem, x, y) with a
// point in textItem's coordinates.
Popup {
    id: menu

    property Item target: null
    property int selStart: 0
    property int selEnd: 0
    readonly property bool editable: target !== null && !target.readOnly
    readonly property bool hasSelection: selEnd > selStart
    readonly property bool hasText: target !== null && target.length > 0

    property real anchorY: 0

    // Popups live in the window overlay, outside the zoomed content, so
    // they apply the zoom themselves (x/y are already mapped through it).
    scale: backend.uiZoom
    transformOrigin: Popup.TopLeft
    padding: 4
    width: 196
    // Qt keeps the popup at least this far inside the window on every side.
    margins: 8
    modal: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    // Set when opened on a message bubble: adds Select message / Copy selected.
    property real messageId: -1
    property bool messageSelected: false
    // Text selected across several messages (Main.qml owns it): Copy copies all of it.
    property bool crossSelectionActive: false
    signal copyCrossSelection()

    // The link under the click, when it was on one.
    property string link: ""
    readonly property bool onMessage: messageId >= 0

    function openFor(item, px, py, msgId, msgSelected) {
        target = item
        messageId = msgId === undefined ? -1 : msgId
        messageSelected = msgSelected === true
        // Opening the popup takes focus, which clears the visible selection;
        // remember it so the chosen action applies to what was selected.
        selStart = item.selectionStart
        selEnd = item.selectionEnd
        link = item.linkAt ? item.linkAt(px, py) : ""
        const p = item.mapToItem(parent, px, py)
        // implicitHeight is not laid out until first shown, so compute it:
        // editable = 5 rows + separator, read-only = 2 rows (32px rows, no spacing).
        const msgRows = messageId < 0 ? 0 : (5 + 32 + (backend.selectedMessageCount > 0 ? 32 : 0))
        const linkRows = link.length > 0 ? (2 * 32 + 5) : 0
        const h = !item.readOnly ? (5 * 32 + 5 + 8) : (2 * 32 + 8 + msgRows + linkRows)
        anchorY = p.y
        x = Math.max(8, Math.min(p.x, parent.width - width - 8))
        y = placeY(h)
        open()
    }

    // Open below the click if it fits, otherwise above it, never past the window edge.
    function placeY(h) {
        if (anchorY + h <= parent.height - 8)
            return anchorY
        return Math.max(8, Math.min(anchorY - h, parent.height - h - 8))
    }

    // Re-place with the real laid-out height in case the estimate was off.
    onHeightChanged: if (visible && height > 0) y = placeY(height)
    onOpened: y = placeY(height)

    function run(action) {
        const t = target
        const s = selStart
        const e = selEnd
        close()
        if (!t)
            return
        t.forceActiveFocus()
        t.select(s, e)
        action(t)
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 70; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96 * backend.uiZoom; to: backend.uiZoom; duration: 70; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 60; easing.type: Easing.OutCubic }
    }

    background: Rectangle {
        radius: theme.radius
        color: theme.elevated
        border.color: theme.border
        border.width: 1
    }

    component MenuRow: Rectangle {
        id: row
        property string label
        property string shortcut
        property string iconName
        property bool active: true
        signal triggered()

        Layout.fillWidth: true
        implicitHeight: 32
        radius: theme.smallRadius
        opacity: active ? 1.0 : 0.4
        color: active && rowArea.containsMouse ? theme.surfaceHover : "transparent"
        
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 9

            Item {
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                Image {
                    anchors.fill: parent
                    visible: row.iconName.length > 0
                    fillMode: Image.PreserveAspectFit
                    sourceSize.width: 28
                    sourceSize.height: 28
                    smooth: true
                    source: row.iconName.length > 0 ? "image://icon/" + row.iconName + "/" + theme.hex(theme.textSecondary) : ""
                }
            }

            Label {
                Layout.fillWidth: true
                text: row.label
                font.pixelSize: 12
                color: theme.textPrimary
            }

            Label {
                text: row.shortcut
                font.pixelSize: 11
                color: theme.textMuted
            }
        }

        MouseArea {
            id: rowArea
            anchors.fill: parent
            hoverEnabled: true
            enabled: row.active
            // Greyed-out items aren't clickable: plain arrow.
            cursorShape: row.active ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: row.triggered()
        }
    }

    contentItem: ColumnLayout {
        // No gaps between rows, so the highlight never drops out while moving.
        spacing: 0

        MenuRow {
            visible: menu.link.length > 0
            label: qsTr("Open link")
            iconName: "link"
            onTriggered: {
                const l = menu.link
                menu.close()
                Qt.openUrlExternally(l)
            }
        }

        MenuRow {
            visible: menu.link.length > 0
            label: qsTr("Copy link")
            iconName: "copy"
            onTriggered: {
                const l = menu.link
                menu.close()
                backend.copyText(l)
            }
        }

        Rectangle {
            visible: menu.link.length > 0
            Layout.fillWidth: true
            Layout.topMargin: 2
            Layout.bottomMargin: 2
            implicitHeight: 1
            color: theme.borderSubtle
        }

        MenuRow {
            visible: menu.editable
            label: qsTr("Undo")
            shortcut: "Ctrl+Z"
            active: menu.target !== null && menu.target.canUndo
            onTriggered: menu.run(function(t) { t.undo() })
        }

        Rectangle {
            visible: menu.editable
            Layout.fillWidth: true
            Layout.topMargin: 2
            Layout.bottomMargin: 2
            implicitHeight: 1
            color: theme.borderSubtle
        }

        MenuRow {
            visible: menu.editable
            label: qsTr("Cut")
            shortcut: "Ctrl+X"
            active: menu.hasSelection
            onTriggered: menu.run(function(t) { t.cut() })
        }

        MenuRow {
            // In a read-only message bubble with nothing selected, copy the whole message.
            label: (!menu.editable && !menu.hasSelection) ? qsTr("Copy message") : qsTr("Copy")
            shortcut: "Ctrl+C"
            iconName: "copy"
            active: menu.hasSelection || (!menu.editable && menu.hasText)
            onTriggered: {
                if (menu.onMessage && menu.crossSelectionActive) {
                    menu.close()
                    menu.copyCrossSelection()
                    return
                }
                menu.run(function(t) {
                if (t.selectionEnd > t.selectionStart) {
                    t.copy()
                } else if (t.fullText !== undefined) {
                    // Bubbles with links show short labels; copy the real text.
                    backend.copyText(t.fullText)
                } else {
                    t.selectAll()
                    t.copy()
                    t.deselect()
                }
                })
            }
        }

        MenuRow {
            visible: menu.editable
            label: qsTr("Paste")
            shortcut: "Ctrl+V"
            active: menu.target !== null && menu.target.canPaste
            onTriggered: menu.run(function(t) { t.paste() })
        }

        MenuRow {
            label: qsTr("Select all")
            shortcut: "Ctrl+A"
            active: menu.hasText
            onTriggered: menu.run(function(t) { t.selectAll() })
        }

        Rectangle {
            visible: menu.onMessage
            Layout.fillWidth: true
            Layout.topMargin: 2
            Layout.bottomMargin: 2
            implicitHeight: 1
            color: theme.borderSubtle
        }

        MenuRow {
            visible: menu.onMessage
            label: menu.messageSelected ? qsTr("Deselect message") : qsTr("Select message")
            shortcut: "Ctrl+Click"
            onTriggered: {
                const id = menu.messageId
                menu.close()
                backend.toggleMessageSelected(id)
            }
        }

        MenuRow {
            visible: menu.onMessage && backend.selectedMessageCount > 0
            label: qsTr("Copy %n selected", "", backend.selectedMessageCount)
            iconName: "copy"
            onTriggered: {
                menu.close()
                backend.copySelectedMessages()
            }
        }
    }
}
