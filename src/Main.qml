import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1040
    height: 680
    minimumWidth: 320
    minimumHeight: 300
    visible: true
    title: backend.totalUnread > 0 ? qsTr("Blue (%1)").arg(backend.totalUnread) : qsTr("Blue")
    color: theme.background
    font.family: theme.fontFamily

    Material.theme: theme.isLight ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.materialScale

    property bool setupVisible: false

    // How long group chats have been waiting to (re)connect since Messages connected.
    // The iPhone reconnects them on its own but slowly, so Setup shows a clock.
    property double groupsOffSince: 0
    property int groupsWaitSeconds: 0
    function trackGroupsWait() {
        if (backend.groupChatsState === "off") {
            if (groupsOffSince === 0)
                groupsOffSince = Date.now()
        } else {
            groupsOffSince = 0
            groupsWaitSeconds = 0
        }
    }
    Connections {
        target: backend
        function onGroupChatsStateChanged() { win.trackGroupsWait() }
    }
    Timer {
        interval: 1000
        repeat: true
        running: win.groupsOffSince > 0
        onTriggered: win.groupsWaitSeconds = Math.floor((Date.now() - win.groupsOffSince) / 1000)
    }
    property bool newChatVisible: false
    property bool helpVisible: false
    property string confirmDeleteKey: ""
    property string lastThreadKey: ""
    property bool syncingSpin: false
    property bool atBottom: true

    readonly property bool typingFocused: searchField.inputActiveFocus || composer.activeFocus ||
                                          rosterField.activeFocus || titleEdit.activeFocus || sidebarRenameKey.length > 0 ||
                                          setupVisible || newChatVisible
    readonly property bool narrow: rootFocus.width < 760
    property bool zoomBadgeVisible: false
    // Conversation being renamed in place in the sidebar ("" = none).
    property string sidebarRenameKey: ""
    property Item sidebarRenameEditor: null

    Timer {
        id: zoomBadgeTimer
        interval: 1100
        onTriggered: win.zoomBadgeVisible = false
    }

    function showZoomBadge() {
        win.zoomBadgeVisible = true
        zoomBadgeTimer.restart()
    }

    Timer {
        id: syncSpinTimer
        interval: 900
        onTriggered: win.syncingSpin = false
    }

    // Opens Remix for the composer's selection, or all of its text.
    function openRemix() {
        if (backend.activeThreadKey.length === 0 || composer.length === 0)
            return
        let s = composer.selectionStart
        let e = composer.selectionEnd
        if (e <= s) {
            s = 0
            e = composer.length
        }
        const p = composerBar.mapToItem(rootFocus, 16, 0)
        remixPanel.contact = backend.activeThreadTitle
        remixPanel.openFor(composer, s, e, p.x, p.y)
    }

    function triggerSync() {
        win.syncingSpin = true
        syncSpinTimer.restart()
        backend.syncInbox()
        backend.syncContacts()
    }

    // Start ready to type: focus the message box once the window is up
    // (not when the setup sheet is showing or there's no conversation yet).
    Component.onCompleted: Qt.callLater(function() {
        win.trackGroupsWait()
        // First run: nothing to show until a phone is paired, so start there.
        if (!backend.demoMode && backend.targetAddress.length === 0)
            win.setupVisible = true
        if (backend.activeThreadKey.length > 0 && !win.setupVisible && !win.newChatVisible)
            composer.forceActiveFocus()
    })

    function applyDraft(threadKey, body) {
        if (threadKey && threadKey.length > 0)
            backend.selectThread(threadKey)
        composer.text = body || ""
        composer.forceActiveFocus()
        win.raise()
        win.requestActivate()
    }

    // Save & restore per-thread unsent drafts when switching conversations.
    Connections {
        target: backend
        function onActiveThreadChanged() {
            if (backend.activeThreadKey === win.lastThreadKey)
                return
            if (win.lastThreadKey.length > 0)
                backend.setDraftForThread(win.lastThreadKey, composer.text)
            win.lastThreadKey = backend.activeThreadKey
            composer.text = backend.draftForThread(win.lastThreadKey)
            win.atBottom = true
            messageList.positionViewAtBeginning()
        }
    }

    Connections {
        target: Qt.application
        function onStateChanged() {
            backend.setWindowFocused(Qt.application.state === Qt.ApplicationActive)
        }
    }

    // Keyboard shortcuts
    Shortcut { sequence: "F1"; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "?"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Q"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+Q"; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+N"; context: Qt.ApplicationShortcut; onActivated: { win.setupVisible = false; win.helpVisible = false; win.newChatVisible = true } }
    Shortcut { sequence: "N"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: { win.setupVisible = false; win.helpVisible = false; win.newChatVisible = true } }
    Shortcut { sequence: "Ctrl+S"; context: Qt.ApplicationShortcut; onActivated: { win.newChatVisible = false; win.helpVisible = false; win.setupVisible = !win.setupVisible } }
    Shortcut { sequence: "S"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: { win.newChatVisible = false; win.helpVisible = false; win.setupVisible = !win.setupVisible } }
    Shortcut { sequence: "Ctrl+K"; context: Qt.ApplicationShortcut; onActivated: searchField.forceInputFocus() }
    Shortcut { sequence: "/"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: searchField.forceInputFocus() }
    Shortcut { sequence: "I"; enabled: !win.typingFocused && backend.activeThreadKey.length > 0; context: Qt.ApplicationShortcut; onActivated: composer.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+R"; context: Qt.ApplicationShortcut; onActivated: win.triggerSync() }
    Shortcut { sequence: "Ctrl+E"; context: Qt.ApplicationShortcut; onActivated: win.openRemix() }
    Shortcut { sequence: "Ctrl+Down"; context: Qt.ApplicationShortcut; onActivated: backend.selectNextThread() }
    Shortcut { sequence: "Ctrl+Up"; context: Qt.ApplicationShortcut; onActivated: backend.selectPrevThread() }
    Shortcut { sequence: "J"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: backend.selectNextThread() }
    Shortcut { sequence: "K"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: backend.selectPrevThread() }
    Shortcut { sequence: "Ctrl+Shift+P"; context: Qt.ApplicationShortcut; onActivated: backend.togglePinActive() }
    Shortcut { sequence: "Ctrl+B"; context: Qt.ApplicationShortcut; onActivated: backend.sidebarCollapsed = !backend.sidebarCollapsed }
    Shortcut { sequence: "Ctrl++"; context: Qt.ApplicationShortcut; onActivated: { backend.zoomIn(); win.showZoomBadge() } }
    Shortcut { sequence: "Ctrl+="; context: Qt.ApplicationShortcut; onActivated: { backend.zoomIn(); win.showZoomBadge() } }
    Shortcut { sequence: "Ctrl+-"; context: Qt.ApplicationShortcut; onActivated: { backend.zoomOut(); win.showZoomBadge() } }
    Shortcut { sequence: "Ctrl+0"; context: Qt.ApplicationShortcut; onActivated: { backend.resetZoom(); win.showZoomBadge() } }
    // Text in the conversation is selected by dragging, across messages too.
    // Ctrl+C copies it (as a transcript with names and times when it spans
    // several messages); Ctrl+A selects the whole conversation's text.

    // Text selected across several bubbles by dragging: rows a and b with a
    // character position in each (row 0 is the newest message, at the bottom).
    property var textSel: null
    function setTextSelection(a, aPos, b, bPos) {
        if (textSel && textSel.a === a && textSel.aPos === aPos && textSel.b === b && textSel.bPos === bPos)
            return
        textSel = { a: a, aPos: aPos, b: b, bPos: bPos }
    }
    function clearTextSelection() { textSel = null }
    // The part of row i that is selected, as [start, end], or null.
    function textSelRange(i, len) {
        const t = textSel
        if (!t || t.a === t.b && t.aPos === t.bPos)
            return null
        const top = Math.max(t.a, t.b), bottom = Math.min(t.a, t.b)
        if (i > top || i < bottom)
            return null
        if (top === bottom)
            return [Math.min(t.aPos, t.bPos), Math.max(t.aPos, t.bPos)]
        const topPos = top === t.a ? t.aPos : t.bPos
        const bottomPos = bottom === t.a ? t.aPos : t.bPos
        if (i === top) return [Math.min(topPos, len), len]
        if (i === bottom) return [0, Math.min(bottomPos, len)]
        return [0, len]
    }
    function selectAllText() {
        const n = messageList.count
        if (n === 0)
            return
        rootFocus.forceActiveFocus()
        // Past the end of the newest message (clamped per bubble).
        textSel = { a: n - 1, aPos: 0, b: 0, bPos: 1e9 }
    }
    // Copy the selection, oldest first. Fully selected messages copy their
    // original text (full link addresses).
    function copyTextSelection() {
        const t = textSel
        if (!t)
            return
        const rows = [], parts = []
        for (let i = Math.max(t.a, t.b); i >= Math.min(t.a, t.b); --i) {
            const item = messageList.itemAtIndex(i)
            const part = item ? item.selectedPart() : backend.messageBodyAt(i)
            if (part.trim().length > 0) {
                rows.push(i)
                parts.push(part.trim())
            }
        }
        if (parts.length === 1)
            backend.copyText(parts[0])          // within one message: just the text
        else if (parts.length > 1)
            backend.copyMessageParts(rows, parts) // names, times, one block per message
    }
    Shortcut {
        sequences: [StandardKey.Copy]
        context: Qt.ApplicationShortcut
        enabled: win.textSel !== null && !win.typingFocused
        onActivated: win.copyTextSelection()
    }
    Connections {
        target: backend
        function onActiveThreadChanged() { win.clearTextSelection() }
    }
    Shortcut {
        sequences: [StandardKey.SelectAll]
        context: Qt.ApplicationShortcut
        enabled: !win.typingFocused && backend.activeThreadKey.length > 0
        onActivated: win.selectAllText()
    }
    Shortcut {
        sequence: "Escape"
        context: Qt.ApplicationShortcut
        onActivated: {
            if (win.sidebarRenameKey.length > 0) win.sidebarRenameKey = ""
            else if (titleEdit.editing) titleEdit.cancel()
            else if (avatarCropLoader.item && avatarCropLoader.item.open) avatarCropLoader.item.open = false
            else if (win.confirmDeleteKey.length > 0) win.confirmDeleteKey = ""
            else if (win.helpVisible) win.helpVisible = false
            else if (win.newChatVisible) win.newChatVisible = false
            else if (win.setupVisible) win.setupVisible = false
            else if (win.textSel !== null) win.clearTextSelection()
            else if (searchField.inputActiveFocus) { backend.searchQuery = ""; rootFocus.forceActiveFocus() }
            else if (composer.activeFocus) rootFocus.forceActiveFocus()
        }
    }

    // Shared avatar action popover (used by both header avatar and sidebar avatars)
    Popup {
        id: avatarMenu
        parent: rootFocus
        property string targetKey: ""

        function openFor(anchorItem, key) {
            if (opened && targetKey === key) {
                close()
                return
            }
            targetKey = key
            const pt = anchorItem.mapToItem(rootFocus, 0, anchorItem.height + 6)
            x = Math.max(8, Math.min(pt.x, rootFocus.width - width - 8))
            y = Math.max(8, Math.min(pt.y, rootFocus.height - 120))
            open()
        }

        // Popups live in the window overlay, outside the zoomed content, so
        // they apply the zoom themselves (x/y are already mapped through it).
        scale: backend.uiZoom
        transformOrigin: Popup.TopLeft
        padding: 4
        width: 196
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 70; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 0.96 * backend.uiZoom; to: backend.uiZoom; duration: 70; easing.type: Easing.OutCubic }
            }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 60; easing.type: Easing.InCubic }
        }

        background: Rectangle {
            radius: theme.radius
            color: theme.elevated
            border.color: theme.border
            border.width: 1
        }

        contentItem: ColumnLayout {
            // No gaps between rows, so the highlight never drops out while moving.
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                color: avSetPhotoArea.containsMouse ? theme.surfaceHover : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/camera/" + theme.hex(theme.textSecondary)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Set photo…")
                        font.pixelSize: 12
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    id: avSetPhotoArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const k = avatarMenu.targetKey
                        avatarMenu.close()
                        backend.pickAvatarForThread(k)
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                color: avRandArea.containsMouse ? theme.surfaceHover : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/refresh/" + theme.hex(theme.textSecondary)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Randomize avatar")
                        font.pixelSize: 12
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    id: avRandArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: backend.randomizeAvatarForThread(avatarMenu.targetKey)
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                visible: {
                    const _v = backend.avatarVersion
                    return avatarMenu.targetKey.length > 0 && backend.hasCustomAvatarOverride(avatarMenu.targetKey)
                }
                color: avResetArea.containsMouse ? theme.surfaceHover : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/close/" + theme.hex(theme.textSecondary)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Reset avatar")
                        font.pixelSize: 12
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    id: avResetArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const k = avatarMenu.targetKey
                        avatarMenu.close()
                        backend.resetAvatarForThread(k)
                    }
                }
            }
        }
    }

    // Right-click Cut/Copy/Paste menu for the composer and message bubbles.
    TextContextMenu {
        id: textMenu
        objectName: "textMenu"
        parent: rootFocus
        crossSelectionActive: win.textSel !== null
        onCopyCrossSelection: win.copyTextSelection()
        onSelectWholeConversation: win.selectAllText()
        onRemixRequested: function(start, end) {
            composer.forceActiveFocus()
            composer.select(start, end)
            win.openRemix()
        }
    }

    TextRemixPanel {
        id: remixPanel
        objectName: "remixPanel"
        parent: rootFocus
        onSendRequested: {
            if (backend.sendText(composer.text)) {
                composer.text = ""
                backend.setDraftForThread(backend.activeThreadKey, "")
            }
        }
    }

    // Sidebar thread right-click context menu (styled to match Omarchy theme)
    Popup {
        id: threadMenu
        objectName: "threadMenu"
        parent: rootFocus
        // Rename… starts after the menu has closed: closing hands keyboard focus
        // back, which would otherwise end the edit straight away.
        property string pendingRenameKey: ""
        onClosed: {
            const k = pendingRenameKey
            pendingRenameKey = ""
            if (k.length === 0)
                return
            if (!sidebar.effectiveCollapsed) {
                win.sidebarRenameKey = k
            } else {
                backend.selectThread(k)
                Qt.callLater(titleEdit.begin)
            }
        }
        property string targetKey: ""
        property string targetTitle: ""
        property var nameChoices: []
        property bool targetPinned: false
        property int targetUnread: 0

        // Popups live in the window overlay, outside the zoomed content, so
        // they apply the zoom themselves (x/y are already mapped through it).
        scale: backend.uiZoom
        transformOrigin: Popup.TopLeft
        padding: 4
        width: 220
        // Keep the menu inside the window however many rows it has.
        margins: 8
        onOpened: y = Math.max(8, Math.min(y, parent.height - height - 8))
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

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

        contentItem: ColumnLayout {
            // No gaps between rows, so the highlight never drops out while moving.
            spacing: 0

            // Pin / Unpin
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                color: pinArea.containsMouse ? theme.surfaceHover : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/" + (threadMenu.targetPinned ? "star-filled" : "star") + "/" +
                                theme.hex(threadMenu.targetPinned ? theme.accent : theme.textSecondary)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: threadMenu.targetPinned ? qsTr("Unpin conversation") : qsTr("Pin conversation")
                        font.pixelSize: 12
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    id: pinArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const k = threadMenu.targetKey
                        threadMenu.close()
                        backend.togglePinThread(k)
                    }
                }
            }

            // Rename
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                color: renameArea.containsMouse ? theme.surfaceHover : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/pencil/" + theme.hex(theme.textSecondary)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Rename…")
                        font.pixelSize: 12
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    id: renameArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        threadMenu.pendingRenameKey = threadMenu.targetKey
                        threadMenu.close()
                    }
                }
            }

            // Mark as read
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                visible: threadMenu.targetUnread > 0
                color: readArea.containsMouse ? theme.surfaceHover : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/refresh/" + theme.hex(theme.textSecondary)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Mark as read")
                        font.pixelSize: 12
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    id: readArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const k = threadMenu.targetKey
                        threadMenu.close()
                        backend.markThreadRead(k)
                    }
                }
            }

            // Set custom photo
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                color: photoArea.containsMouse ? theme.surfaceHover : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/camera/" + theme.hex(theme.textSecondary)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Set photo…")
                        font.pixelSize: 12
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    id: photoArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const k = threadMenu.targetKey
                        threadMenu.close()
                        backend.pickAvatarForThread(k)
                    }
                }
            }

            // Randomize frozen-smoke avatar (keeps menu open for quick rerolls)
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                color: randPhotoArea.containsMouse ? theme.surfaceHover : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/refresh/" + theme.hex(theme.textSecondary)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Randomize avatar")
                        font.pixelSize: 12
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    id: randPhotoArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: backend.randomizeAvatarForThread(threadMenu.targetKey)
                }
            }

            // Reset custom photo or randomized smoke
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                visible: {
                    const _v = backend.avatarVersion
                    return threadMenu.targetKey.length > 0 && backend.hasCustomAvatarOverride(threadMenu.targetKey)
                }
                color: resetPhotoArea.containsMouse ? theme.surfaceHover : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/close/" + theme.hex(theme.textSecondary)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Reset avatar")
                        font.pixelSize: 12
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    id: resetPhotoArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const k = threadMenu.targetKey
                        threadMenu.close()
                        backend.resetAvatarForThread(k)
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 6
                Layout.rightMargin: 6
                Layout.topMargin: 2
                Layout.bottomMargin: 2
                height: 1
                color: theme.borderSubtle
            }

            // Delete conversation
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 32
                radius: theme.smallRadius
                color: delArea.containsMouse ? theme.danger : "transparent"
                
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 9

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 28
                        sourceSize.height: 28
                        smooth: true
                        source: "image://icon/trash/" + theme.hex(delArea.containsMouse ? "#ffffff" : theme.danger)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Delete conversation")
                        font.pixelSize: 12
                        color: delArea.containsMouse ? "#ffffff" : theme.danger
                    }
                }

                MouseArea {
                    id: delArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        const k = threadMenu.targetKey
                        threadMenu.close()
                        win.confirmDeleteKey = k
                    }
                }
            }

            // "Show as": several synced contacts share this number; pick the name.
            Rectangle {
                visible: threadMenu.nameChoices.length > 0
                Layout.fillWidth: true
                Layout.topMargin: 2
                Layout.bottomMargin: 2
                implicitHeight: 1
                color: theme.borderSubtle
            }

            Label {
                visible: threadMenu.nameChoices.length > 0
                Layout.fillWidth: true
                leftPadding: 10
                topPadding: 4
                bottomPadding: 2
                text: qsTr("Show as")
                font.pixelSize: 11
                font.weight: Font.Medium
                color: theme.textMuted
            }

            Repeater {
                model: threadMenu.nameChoices

                Rectangle {
                    id: nameRow
                    required property string modelData
                    readonly property bool current: modelData === threadMenu.targetTitle
                    Layout.fillWidth: true
                    implicitHeight: 32
                    radius: theme.smallRadius
                    color: nameArea.containsMouse ? theme.surfaceHover : "transparent"
                    
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 9

                        Rectangle {
                            Layout.preferredWidth: 14
                            Layout.preferredHeight: 14
                            radius: 7
                            color: "transparent"
                            border.width: 1.5
                            border.color: nameRow.current ? theme.accent : theme.border

                            Rectangle {
                                anchors.centerIn: parent
                                width: 6
                                height: 6
                                radius: 3
                                visible: nameRow.current
                                color: theme.accent
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: nameRow.modelData
                            elide: Text.ElideRight
                            font.pixelSize: 12
                            color: theme.textPrimary
                        }
                    }

                    MouseArea {
                        id: nameArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            const k = threadMenu.targetKey
                            const n = nameRow.modelData
                            threadMenu.close()
                            backend.chooseContactName(k, n)
                        }
                    }
                }
            }
        }
    }

    Item {
        id: rootFocus
        width: Math.max(1, win.width / backend.uiZoom)
        height: Math.max(1, win.height / backend.uiZoom)
        scale: backend.uiZoom
        transformOrigin: Item.TopLeft
        focus: true
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Top diagnostic banner (smooth reveal)
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: backend.diagnostic.length > 0 ? diagnosticRow.implicitHeight + 16 : 0
                visible: Layout.preferredHeight > 0
                clip: true
                color: theme.elevated

                Behavior on Layout.preferredHeight { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: theme.border
                }

                RowLayout {
                    id: diagnosticRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 10

                    Image {
                        Layout.preferredWidth: 15
                        Layout.preferredHeight: 15
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 30
                        sourceSize.height: 30
                        smooth: true
                        source: "image://icon/alert/" + theme.hex(theme.warning)
                    }

                    Label {
                        Layout.fillWidth: true
                        text: backend.diagnostic
                        color: theme.textPrimary
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }

                    ActionButton {
                        text: qsTr("Setup")
                        buttonHeight: 28
                        onClicked: win.setupVisible = true
                    }
                }
            }


            // Main split view
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Left sidebar — single collapseProgress drives all geometry & opacity in lockstep
                Rectangle {
                    id: sidebar
                    property real dragWidth: backend.sidebarWidth
                    readonly property bool autoCollapsed: rootFocus.width < 560
                    readonly property bool effectiveCollapsed: backend.sidebarCollapsed || autoCollapsed
                    readonly property real maxSidebarWidth: Math.max(190, Math.min(480, rootFocus.width - 260))
                    readonly property real expandedWidth: Math.max(190, Math.min(maxSidebarWidth, sidebarResizer.pressed ? dragWidth : backend.sidebarWidth))
                    readonly property real collapsedWidth: 68
                    property real collapseProgress: effectiveCollapsed ? 1.0 : 0.0

                    Behavior on collapseProgress {
                        NumberAnimation {
                            duration: 210
                            easing.type: Easing.OutQuart
                        }
                    }

                    // Asymmetric non-overlapping fades: expanded content clears in first 40%,
                    // rail-only elements appear in last 45% (and vice versa on expand).
                    readonly property real expandedOpacity: Math.max(0.0, Math.min(1.0, 1.0 - collapseProgress * 2.5))
                    readonly property real collapsedOpacity: Math.max(0.0, Math.min(1.0, (collapseProgress - 0.55) / 0.45))

                    Layout.preferredWidth: Math.round(expandedWidth - (expandedWidth - collapsedWidth) * collapseProgress)
                    Layout.fillHeight: true
                    color: theme.sidebar
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        // Sidebar header: single 60px row (Search + Plus + Sidebar toggle), aligned with conversation header
                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 60
                            clip: true

                            FilterInput {
                                id: searchField
                                x: 10
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.max(0, sidebar.expandedWidth - 10 - 80)
                                height: 34
                                opacity: sidebar.expandedOpacity
                                visible: opacity > 0.01
                                enabled: !sidebar.effectiveCollapsed
                                placeholderText: qsTr("Search…")
                                text: backend.searchQuery
                                onTextChanged: backend.searchQuery = text
                            }

                            IconButton {
                                anchors.right: sidebarToggleBtn.left
                                anchors.rightMargin: 2
                                anchors.verticalCenter: parent.verticalCenter
                                opacity: sidebar.expandedOpacity
                                visible: opacity > 0.01
                                enabled: !sidebar.effectiveCollapsed
                                iconName: "plus"
                                onClicked: win.newChatVisible = true
                            }

                            IconButton {
                                id: sidebarToggleBtn
                                anchors.right: parent.right
                                anchors.rightMargin: Math.round(10 + 8 * sidebar.collapseProgress)
                                anchors.verticalCenter: parent.verticalCenter
                                iconName: "sidebar"
                                active: sidebar.effectiveCollapsed
                                onClicked: backend.sidebarCollapsed = !backend.sidebarCollapsed
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: theme.borderSubtle
                        }

                        // Conversation list
                        ListView {
                            id: threadList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: backend.threads
                            // Rows touch (the 2px gap is drawn inside each row) so hovering
                            // never drops out between conversations.
                            spacing: 0
                            topMargin: 6
                            bottomMargin: 6
                            ScrollBar.vertical: ThinScrollBar {}

                            remove: Transition {
                                ParallelAnimation {
                                    NumberAnimation { property: "opacity"; to: 0.0; duration: 160; easing.type: Easing.OutCubic }
                                    NumberAnimation { property: "scale"; to: 0.94; duration: 160; easing.type: Easing.OutCubic }
                                }
                            }
                            removeDisplaced: Transition {
                                NumberAnimation { properties: "x,y"; duration: 200; easing.type: Easing.OutQuart }
                            }
                            move: Transition {
                                NumberAnimation { properties: "x,y"; duration: 200; easing.type: Easing.OutQuart }
                            }
                            moveDisplaced: Transition {
                                NumberAnimation { properties: "x,y"; duration: 200; easing.type: Easing.OutQuart }
                            }

                            delegate: Item {
                                id: threadRow
                                required property string threadKey
                                required property string title
                                required property string preview
                                required property double timestampMs
                                required property int unreadCount
                                required property bool isGroup
                                required property bool pinned
                                required property string initials

                                readonly property bool selected: backend.activeThreadKey === threadKey
                                readonly property bool renaming: win.sidebarRenameKey === threadKey
                                width: threadList.width
                                height: 64

                                HoverHandler { id: rowHover }

                                Rectangle {
                                    anchors.fill: parent
                                    anchors.topMargin: 1
                                    anchors.bottomMargin: 1
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 6
                                    radius: theme.radius
                                    clip: true
                                    color: selected ? theme.selection
                                         : (rowHover.hovered || rowMouse.containsMouse ? theme.surface : "transparent")

                                    // Subtle left accent indicator on selected row
                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 3
                                        height: selected ? 26 : 0
                                        radius: 1.5
                                        color: theme.accent
                                        opacity: selected ? 1.0 : 0.0
                                    }

                                    // Frozen-smoke / custom avatar circle glides smoothly 12px -> 9px (exact center of 56px inner rect)
                                    AvatarCircle {
                                        id: rowAvatar
                                        z: 2
                                        x: Math.round(12 - 3 * sidebar.collapseProgress)
                                        anchors.verticalCenter: parent.verticalCenter
                                        avatarKey: threadRow.threadKey
                                        initials: threadRow.initials
                                        size: 38
                                        editable: !sidebar.effectiveCollapsed
                                        onClicked: avatarMenu.openFor(rowAvatar, threadRow.threadKey)
                                    }

                                    // Compact unread badge anchored to avatar when collapsed
                                    Rectangle {
                                        z: 3
                                        anchors.top: rowAvatar.top
                                        anchors.right: rowAvatar.right
                                        anchors.topMargin: -2
                                        anchors.rightMargin: -4
                                        width: Math.max(16, railUnreadLbl.implicitWidth + 8)
                                        height: 16
                                        radius: 8
                                        color: theme.accent
                                        border.color: theme.sidebar
                                        border.width: 1.5
                                        opacity: sidebar.collapsedOpacity
                                        scale: 0.7 + 0.3 * sidebar.collapsedOpacity
                                        visible: unreadCount > 0 && opacity > 0.01

                                        TextMetrics {
                                            id: railUnreadMetrics
                                            font: railUnreadLbl.font
                                            text: railUnreadLbl.text
                                        }

                                        Text {
                                            id: railUnreadLbl
                                            anchors.centerIn: parent
                                            anchors.horizontalCenterOffset: (railUnreadMetrics.boundingRect.x + railUnreadMetrics.boundingRect.width / 2)
                                                                          - (railUnreadMetrics.tightBoundingRect.x + railUnreadMetrics.tightBoundingRect.width / 2)
                                            anchors.verticalCenterOffset: (railUnreadMetrics.boundingRect.y + railUnreadMetrics.boundingRect.height / 2)
                                                                        - (railUnreadMetrics.tightBoundingRect.y + railUnreadMetrics.tightBoundingRect.height / 2)
                                            text: unreadCount > 9 ? "9+" : unreadCount.toLocaleString(Qt.locale(), 'f', 0)
                                            color: theme.accentForeground
                                            font.family: theme.fontFamily
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                    }

                                    // Fixed-width text column prevents per-frame elide jitter while sliding
                                    ColumnLayout {
                                        x: 60
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: Math.max(0, sidebar.expandedWidth - 12 - 60 - 10)
                                        spacing: 3
                                        opacity: sidebar.expandedOpacity
                                        visible: opacity > 0.01

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 5

                                            Image {
                                                visible: pinned
                                                Layout.preferredWidth: 11
                                                Layout.preferredHeight: 11
                                                fillMode: Image.PreserveAspectFit
                                                sourceSize.width: 22
                                                sourceSize.height: 22
                                                smooth: true
                                                source: "image://icon/star-filled/" + theme.hex(theme.accent)
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                visible: !threadRow.renaming
                                                text: title
                                                elide: Text.ElideRight
                                                font.pixelSize: 13
                                                font.weight: unreadCount > 0 ? Font.Bold : Font.Medium
                                                color: theme.textPrimary
                                            }

                                            // In-place rename (right-click > Rename…)
                                            Loader {
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 22
                                                visible: threadRow.renaming
                                                active: threadRow.renaming
                                                sourceComponent: Rectangle {
                                                    radius: theme.smallRadius
                                                    color: theme.surface
                                                    border.color: theme.accent
                                                    border.width: 1

                                                    // Text cursor over the whole box, padding included (no clicks taken).

                                                    MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.IBeamCursor }

                                                    Label {
                                                        anchors.fill: rowEdit
                                                        verticalAlignment: Text.AlignVCenter
                                                        visible: rowEdit.text.length === 0
                                                        text: rowEdit.phoneName
                                                        font: rowEdit.font
                                                        elide: Text.ElideRight
                                                        color: theme.textMuted
                                                    }

                                                    TextInput {
                                                        id: rowEdit
                                                        property string phoneName: backend.phoneNameForThread(threadRow.threadKey)
                                                        property bool done: false
                                                        function finish(save) {
                                                            if (done)
                                                                return
                                                            done = true
                                                            // Esc clears the rename first; the focus loss that
                                                            // follows must not save.
                                                            if (win.sidebarRenameKey !== threadRow.threadKey)
                                                                save = false
                                                            const key = threadRow.threadKey
                                                            const name = text
                                                            win.sidebarRenameKey = ""
                                                            if (win.sidebarRenameEditor === rowEdit)
                                                                win.sidebarRenameEditor = null
                                                            if (save)
                                                                backend.renameThread(key, name)
                                                            rootFocus.forceActiveFocus()
                                                        }
                                                        anchors.fill: parent
                                                        anchors.leftMargin: 5
                                                        anchors.rightMargin: 5
                                                        verticalAlignment: TextInput.AlignVCenter
                                                        clip: true
                                                        font.family: theme.fontFamily
                                                        font.pixelSize: 13
                                                        font.weight: Font.Medium
                                                        color: theme.textPrimary
                                                        selectionColor: theme.accent
                                                        selectedTextColor: theme.accentForeground
                                                        selectByMouse: true
                                                        Component.onCompleted: {
                                                            win.sidebarRenameEditor = rowEdit
                                                            text = threadRow.title
                                                            selectAll()
                                                            forceActiveFocus()
                                                        }
                                                        onAccepted: finish(true)
                                                        onActiveFocusChanged: if (!activeFocus) finish(true)
                                                        Keys.onEscapePressed: finish(false)
                                                    }
                                                }
                                            }

                                            Label {
                                                text: {
                                                    const _lang = translator.language
                                                    return backend.formatThreadTime(timestampMs)
                                                }
                                                font.pixelSize: 11
                                                font.features: ({ "tnum": 1 })
                                                color: theme.textMuted
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6

                                            Label {
                                                Layout.fillWidth: true
                                                text: preview.length > 0 ? preview : (isGroup ? qsTr("Group conversation") : qsTr("No messages yet"))
                                                elide: Text.ElideRight
                                                font.pixelSize: 12
                                                color: unreadCount > 0 ? theme.textPrimary : theme.textSecondary
                                            }

                                            Rectangle {
                                                visible: unreadCount > 0
                                                implicitWidth: Math.max(18, unreadLbl.implicitWidth + 10)
                                                implicitHeight: 18
                                                radius: 9
                                                color: theme.accent

                                                TextMetrics {
                                                    id: unreadMetrics
                                                    font: unreadLbl.font
                                                    text: unreadLbl.text
                                                }

                                                Text {
                                                    id: unreadLbl
                                                    anchors.centerIn: parent
                                                    anchors.horizontalCenterOffset: (unreadMetrics.boundingRect.x + unreadMetrics.boundingRect.width / 2)
                                                                                  - (unreadMetrics.tightBoundingRect.x + unreadMetrics.tightBoundingRect.width / 2)
                                                    anchors.verticalCenterOffset: (unreadMetrics.boundingRect.y + unreadMetrics.boundingRect.height / 2)
                                                                                - (unreadMetrics.tightBoundingRect.y + unreadMetrics.tightBoundingRect.height / 2)
                                                    text: unreadCount.toLocaleString(Qt.locale(), 'f', 0)
                                                    color: theme.accentForeground
                                                    font.family: theme.fontFamily
                                                    font.pixelSize: 10
                                                    font.weight: Font.Bold
                                                    font.features: ({ "tnum": 1 })
                                                }
                                            }
                                        }
                                    }

                                    MouseArea {
                                        id: rowMouse
                                        // Hidden, not just disabled, while renaming: a disabled MouseArea still
                                        // sets the mouse cursor (a hand over the name editor).
                                        visible: !threadRow.renaming
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            if (mouse.button === Qt.RightButton) {
                                                threadMenu.targetKey = threadKey
                                                threadMenu.targetTitle = title
                                                threadMenu.nameChoices = isGroup ? [] : backend.contactNameChoices(threadKey)
                                                threadMenu.targetPinned = pinned
                                                threadMenu.targetUnread = unreadCount
                                                const pt = rowMouse.mapToItem(rootFocus, mouse.x, mouse.y)
                                                threadMenu.x = Math.min(pt.x, rootFocus.width - threadMenu.width - 8)
                                                threadMenu.y = Math.min(pt.y, rootFocus.height - 132)
                                                threadMenu.open()
                                            } else {
                                                backend.selectThread(threadKey)
                                                composer.forceActiveFocus()
                                            }
                                        }
                                    }
                                }
                            }

                            ColumnLayout {
                                anchors.centerIn: parent
                                width: Math.max(0, sidebar.expandedWidth - 36)
                                opacity: sidebar.expandedOpacity
                                visible: threadList.count === 0 && opacity > 0.01
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("No conversations yet")
                                    color: theme.textSecondary
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                }

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.WordWrap
                                    text: qsTr("Pair your iPhone in Setup or press Ctrl+N to start a conversation.")
                                    color: theme.textMuted
                                    font.pixelSize: 12
                                }
                            }
                        }

                        // Sidebar footer
                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: theme.borderSubtle
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 40
                            clip: true

                            RowLayout {
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.max(0, sidebar.expandedWidth - 12 - 76)
                                spacing: 6
                                opacity: sidebar.expandedOpacity
                                visible: opacity > 0.01

                                Rectangle {
                                    id: statusDot
                                    Layout.preferredWidth: 7
                                    Layout.preferredHeight: 7
                                    radius: 3.5
                                    color: backend.mapConnected ? theme.success
                                         : backend.classicConnected ? theme.warning
                                         : theme.textMuted

                                    SequentialAnimation on opacity {
                                        running: sidebar.expandedOpacity > 0.01 && ((backend.classicConnected && !backend.mapConnected) || backend.scanning)
                                        loops: Animation.Infinite
                                        NumberAnimation { to: 0.35; duration: 700; easing.type: Easing.InOutSine }
                                        NumberAnimation { to: 1.0; duration: 700; easing.type: Easing.InOutSine }
                                        onRunningChanged: if (!running) statusDot.opacity = 1.0
                                    }
                                }

                                Label {
                                    // Without the iPhone's notifications (ANCS) Blue can't tell group
                                    // messages apart, so they'd land in the sender's direct chat.
                                    readonly property bool groupsOff: backend.groupChatsState.length > 0
                                                                      && backend.groupChatsState !== "ok"
                                                                      && !backend.syncingContacts
                                    Layout.fillWidth: true
                                    text: backend.syncingContacts ? qsTr("Syncing contacts…")
                                        : groupsOff ? (backend.groupChatsState !== "off" ? qsTr("Group chats need attention – fix")
                                                     : backend.groupChatsPairedBefore ? qsTr("Reconnecting group chats…")
                                                     : qsTr("Group chats off – fix"))
                                        : backend.statusSummary
                                    elide: Text.ElideRight
                                    font.pixelSize: 11
                                    font.underline: groupsOff && groupsFix.containsMouse
                                    color: backend.syncingContacts ? theme.accent
                                         : groupsOff && backend.groupChatsState === "off" && backend.groupChatsPairedBefore ? theme.textSecondary
                                         : groupsOff ? theme.warning
                                         : theme.textSecondary

                                    MouseArea {
                                        id: groupsFix
                                        anchors.fill: parent
                                        visible: parent.groupsOff
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: win.setupVisible = true
                                    }
                                    ToolTip.visible: groupsOff && groupsFix.containsMouse
                                    ToolTip.delay: 400
                                    ToolTip.text: backend.groupChatsState === "off" && backend.groupChatsPairedBefore
                                        ? qsTr("The iPhone reconnects group chats on its own, but it's slow: it can take a few minutes. Until then, group messages land in the sender's own chat.")
                                        : backend.groupChatsState === "off"
                                        ? qsTr("Blue can't tell group messages apart yet, so they land in the sender's own chat. Click to finish setting up group chats.")
                                        : qsTr("The iPhone isn't sending the notifications Blue uses to tell group messages apart. Click to see what to change.")
                                }
                            }

                            // 28 + 4 + 28 = 60px: rightMargin 8px (expanded) -> 4px (dead-center in 68px rail)
                            Row {
                                anchors.right: parent.right
                                anchors.rightMargin: Math.round(8 - 4 * sidebar.collapseProgress)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4

                                IconButton {
                                    implicitWidth: 28
                                    implicitHeight: 28
                                    iconName: "settings"
                                    iconSize: 15
                                    active: win.setupVisible
                                    onClicked: win.setupVisible = true
                                }

                                IconButton {
                                    implicitWidth: 28
                                    implicitHeight: 28
                                    iconName: "help"
                                    iconSize: 15
                                    active: win.helpVisible
                                    onClicked: win.helpVisible = true
                                }
                            }
                        }
                    }
                }

                // Vertical hairline & draggable sidebar resize handle
                Rectangle {
                    Layout.fillHeight: true
                    Layout.preferredWidth: 1
                    z: 10
                    color: sidebarResizer.pressed ? theme.accent
                         : (sidebarResizer.containsMouse ? theme.border : theme.borderSubtle)
                    Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                    MouseArea {
                        id: sidebarResizer
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 9
                        hoverEnabled: true
                        cursorShape: Qt.SizeHorCursor

                        property real pressStartX: 0
                        property real startWidth: 300

                        onPressed: function(mouse) {
                            pressStartX = mapToItem(rootFocus, mouse.x, 0).x
                            startWidth = backend.sidebarCollapsed ? sidebar.collapsedWidth : sidebar.expandedWidth
                            sidebar.dragWidth = Math.max(210, startWidth)
                        }

                        onPositionChanged: function(mouse) {
                            if (!pressed)
                                return
                            const curX = mapToItem(rootFocus, mouse.x, 0).x
                            const targetW = startWidth + (curX - pressStartX)
                            if (targetW < 135) {
                                backend.sidebarCollapsed = true
                            } else {
                                if (backend.sidebarCollapsed && targetW >= 165)
                                    backend.sidebarCollapsed = false
                                if (!backend.sidebarCollapsed)
                                    sidebar.dragWidth = Math.max(210, Math.min(sidebar.maxSidebarWidth, targetW))
                            }
                        }

                        onReleased: {
                            if (!backend.sidebarCollapsed)
                                backend.sidebarWidth = Math.round(sidebar.dragWidth)
                        }

                        onDoubleClicked: {
                            backend.sidebarCollapsed = false
                            sidebar.dragWidth = 300
                            backend.sidebarWidth = 300
                        }
                    }
                }

                // Right conversation pane
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // Empty state
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 64, 420)
                        visible: backend.activeThreadKey.length === 0
                        spacing: 14

                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: qsTr("Blue")
                            font.pixelSize: 28
                            font.weight: Font.DemiBold
                            color: theme.textPrimary
                        }

                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: qsTr("Read and send iMessage, SMS, and RCS through your paired iPhone over Bluetooth.")
                            color: theme.textSecondary
                            font.pixelSize: 14
                        }

                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 10

                            ActionButton {
                                text: qsTr("Set up iPhone")
                                iconName: "bluetooth"
                                primary: true
                                onClicked: win.setupVisible = true
                            }

                            ActionButton {
                                text: qsTr("New message")
                                iconName: "plus"
                                onClicked: win.newChatVisible = true
                            }
                        }
                    }

                    // Active thread view
                    ColumnLayout {
                        anchors.fill: parent
                        visible: backend.activeThreadKey.length > 0
                        spacing: 0

                        // Conversation header
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 60
                            color: theme.elevated

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 12
                                spacing: 12

                                AvatarCircle {
                                    id: headerAvatar
                                    avatarKey: backend.activeThreadKey
                                    loadAsync: false
                                    initials: backend.activeThreadInitials
                                    size: 36
                                    editable: true
                                    onClicked: avatarMenu.openFor(headerAvatar, backend.activeThreadKey)
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1

                                    // Name: click it (or Rename… in the conversation menu) to give
                                    // this conversation your own name. Blue remembers it; clearing it
                                    // goes back to the name from the iPhone.
                                    Item {
                                        Layout.fillWidth: true
                                        implicitHeight: 22

                                        // Plain Row with direct width bindings, so a new name is laid
                                        // out in the same frame (no one-frame elided title).
                                        Row {
                                            id: titleRow
                                            visible: !titleEdit.editing
                                            anchors.left: parent.left
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: 6

                                            Label {
                                                anchors.verticalCenter: parent.verticalCenter
                                                width: Math.min(implicitWidth, titleRow.parent.width - 18)
                                                text: backend.activeThreadTitle
                                                elide: Text.ElideRight
                                                font.pixelSize: 15
                                                font.weight: Font.DemiBold
                                                color: theme.textPrimary
                                            }
                                            Image {
                                                id: titlePen
                                                anchors.verticalCenter: parent.verticalCenter
                                                width: 12
                                                height: 12
                                                opacity: titleHover.containsMouse ? 0.9 : 0.0
                                                Behavior on opacity { NumberAnimation { duration: 100 } }
                                                sourceSize.width: 24
                                                sourceSize.height: 24
                                                source: "image://icon/pencil/" + theme.hex(theme.textSecondary)
                                            }
                                        }

                                        // Covers the name and the pen (not the empty space after them):
                                        // a text cursor over the name, a hand over the pen.
                                        MouseArea {
                                            id: titleHover
                                            objectName: "titleHover"
                                            visible: !titleEdit.editing
                                            anchors.left: parent.left
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            width: titleRow.width + 6
                                            hoverEnabled: true
                                            cursorShape: mouseX >= titlePen.x - 3 ? Qt.PointingHandCursor : Qt.IBeamCursor
                                            onClicked: titleEdit.begin()
                                        }

                                        Rectangle {
                                            visible: titleEdit.editing
                                            x: -7
                                            // Text cursor over the whole box, padding included (no clicks taken).
                                            MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.IBeamCursor }
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: Math.min(parent.width + 7,
                                                            Math.max(220, Math.max(titleEdit.contentWidth, titleHint.implicitWidth) + 24))
                                            height: 28
                                            radius: theme.smallRadius
                                            color: theme.surface
                                            border.color: theme.accent
                                            border.width: 1

                                            Label {
                                                id: titleHint
                                                anchors.fill: titleEdit
                                                verticalAlignment: Text.AlignVCenter
                                                visible: titleEdit.text.length === 0
                                                text: titleEdit.phoneName
                                                font: titleEdit.font
                                                color: theme.textMuted
                                            }

                                            TextInput {
                                                id: titleEdit
                                                objectName: "titleEdit"
                                                property bool editing: false
                                                property string editKey: ""
                                                property string phoneName: ""
                                                function begin() {
                                                    editKey = backend.activeThreadKey
                                                    phoneName = backend.phoneNameForThread(editKey)
                                                    text = backend.activeThreadTitle
                                                    editing = true
                                                    forceActiveFocus()
                                                    selectAll()
                                                }
                                                function commit() {
                                                    if (!editing)
                                                        return
                                                    editing = false
                                                    backend.renameThread(editKey, text)
                                                    rootFocus.forceActiveFocus()
                                                }
                                                function cancel() {
                                                    editing = false
                                                    rootFocus.forceActiveFocus()
                                                }

                                                anchors.fill: parent
                                                anchors.leftMargin: 7
                                                anchors.rightMargin: 7
                                                verticalAlignment: TextInput.AlignVCenter
                                                clip: true
                                                font.family: theme.fontFamily
                                                font.pixelSize: 15
                                                font.weight: Font.DemiBold
                                                color: theme.textPrimary
                                                selectionColor: theme.accent
                                                selectedTextColor: theme.accentForeground
                                                selectByMouse: true
                                                onAccepted: commit()
                                                onActiveFocusChanged: if (!activeFocus && editing) commit()
                                                Connections {
                                                    target: backend
                                                    // Switching conversation while editing saves the edit
                                                    // to the conversation it was made in.
                                                    function onActiveThreadChanged() {
                                                        if (titleEdit.editing && backend.activeThreadKey !== titleEdit.editKey)
                                                            titleEdit.commit()
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: titleEdit.editing
                                              ? (titleEdit.phoneName.length > 0
                                                 ? qsTr("Enter to save · leave empty to use “%1” from your iPhone").arg(titleEdit.phoneName)
                                                 : qsTr("Enter to save · Esc to cancel"))
                                              : backend.activeThreadSubtitle
                                        elide: Text.ElideRight
                                        font.pixelSize: 11
                                        color: theme.textSecondary
                                    }
                                }

                                IconButton {
                                    iconName: backend.activeThreadPinned ? "star-filled" : "star"
                                    active: backend.activeThreadPinned
                                    onClicked: backend.togglePinActive()
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: theme.borderSubtle
                            }
                        }

                        // Group roster confirmation bar
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: rosterCol.implicitHeight + 20
                            visible: backend.activeThreadIsGroup && !backend.activeThreadGroupConfirmed
                            color: theme.accentSubtle

                            ColumnLayout {
                                id: rosterCol
                                anchors.fill: parent
                                anchors.margins: 10
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    text: qsTr("Confirm every recipient (phone or Apple ID, comma-separated) before sending a group reply:")
                                    font.pixelSize: 12
                                    color: theme.textPrimary
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: 34
                                        radius: theme.smallRadius
                                        color: theme.surface
                                        border.color: rosterField.activeFocus ? theme.accent : theme.border
                                        border.width: 1

                                        // Text cursor over the whole box, padding included (no clicks taken).

                                        MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.IBeamCursor }

                                        TextInput {
                                            id: rosterField
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 10
                                            verticalAlignment: TextInput.AlignVCenter
                                            color: theme.textPrimary
                                            selectionColor: theme.accent
                                            selectedTextColor: theme.accentForeground
                                            font.pixelSize: 12
                                            clip: true
                                            text: backend.activeThreadReplyCsv
                                            onAccepted: backend.confirmGroupRoster(text)
                                        }
                                    }

                                    ActionButton {
                                        text: qsTr("Confirm roster")
                                        primary: true
                                        onClicked: backend.confirmGroupRoster(rosterField.text)
                                    }
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: theme.border
                            }
                        }

                        // Transcript container (with floating Jump-to-latest pill)
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ListView {
                                id: messageList
                                objectName: "messageList"
                                anchors.fill: parent
                                clip: true
                                model: backend.messages
                                // Row 0 is the newest message and sits at the bottom, so a
                                // conversation opens at its latest message in the first frame,
                                // and bubbles settling their size grow upwards instead of
                                // pushing the view around.
                                verticalLayoutDirection: ListView.BottomToTop
                                spacing: 0
                                topMargin: 14
                                bottomMargin: 14
                                ScrollBar.vertical: ThinScrollBar {}
                                // Mouse drags select text and messages; the wheel, touchpad
                                // and touch still scroll.
                                acceptedButtons: Qt.NoButton
                                // (see messageInput below for wheel scrolling and selecting text)
                                function scrollBy(dy) {
                                    if (contentHeight + topMargin + bottomMargin <= height)
                                        return // everything fits: nothing to scroll
                                    const lo = originY - topMargin
                                    const hi = Math.max(lo, originY + contentHeight + bottomMargin - height)
                                    contentY = Math.max(lo, Math.min(hi, contentY + dy))
                                }
                                // A short conversation would hug the composer; keep it at
                                // the top like before.
                                readonly property real emptySpace:
                                    Math.max(0, height - contentHeight - topMargin - bottomMargin)
                                Component.onCompleted: contentItem.transform = [shortListShift]
                                Translate { id: shortListShift; y: -messageList.emptySpace }

                                function updateAtBottom() {
                                    win.atBottom = emptySpace > 0 ||
                                        (originY + contentHeight + bottomMargin) - (contentY + height) <= 40
                                }
                                onContentYChanged: updateAtBottom()
                                onContentHeightChanged: updateAtBottom()

                                onCountChanged: {
                                    if (win.atBottom)
                                        positionViewAtBeginning()
                                }

                                add: Transition {
                                    ParallelAnimation {
                                        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
                                        NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
                                    }
                                }

                                delegate: Item {
                                    id: msgRow
                                    required property double messageId
                                    required property string direction
                                    required property string senderName
                                    required property string body
                                    required property double timestampMs
                                    required property string status
                                    required property bool showSender
                                    required property bool showDateSeparator
                                    required property string dateLabel
                                    required property bool groupedWithPrev
                                    required property bool groupedWithNext
                                    required property bool showTimestamp
                                    required property bool emojiOnly

                                    readonly property bool outgoing: direction === "out"
                                    readonly property bool canRetry: outgoing && (status === "failed" || status === "uncertain")
                                    required property int index
                                    function textLength() { return msgText.length }
                                    function textPosAtScene(sx, sy) {
                                        const p = msgText.mapFromItem(null, sx, sy)
                                        return msgText.positionAt(Math.max(0, Math.min(msgText.width - 1, p.x)),
                                                                  Math.max(0, Math.min(msgText.height - 1, p.y)))
                                    }
                                    // Part of this message in a cross-message selection, for copying.
                                    function selectedPart() {
                                        const r = crossRange
                                        if (!r)
                                            return ""
                                        if (r[0] <= 0 && r[1] >= msgText.length)
                                            return body
                                        if (!msgText.hasLinks)
                                            return msgText.getText(r[0], r[1])
                                        return backend.linkLabelsToUrls(msgText.getText(r[0], r[1]), body)
                                    }
                                    readonly property var crossRange: win.textSelRange(index, msgText.length)
                                    property bool crossSelected: false
                                    function applyCross() {
                                        if (crossRange) {
                                            msgText.select(crossRange[0], crossRange[1])
                                            crossSelected = true
                                        } else if (crossSelected) {
                                            msgText.deselect()
                                            crossSelected = false
                                        }
                                    }
                                    // After the bubble's own mouse handling, which may still be
                                    // extending a selection in the bubble the drag began in.
                                    onCrossRangeChanged: Qt.callLater(applyCross)
                                    Component.onCompleted: if (crossRange) Qt.callLater(applyCross)
                                    width: messageList.width
                                    height: msgCol.implicitHeight + (groupedWithPrev ? 2 : 8)

                                    ColumnLayout {
                                        id: msgCol
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.topMargin: groupedWithPrev ? 2 : 8
                                        spacing: 4

                                        // Date separator pill
                                        Item {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 26
                                            visible: showDateSeparator

                                            Rectangle {
                                                anchors.centerIn: parent
                                                implicitWidth: dateLbl.implicitWidth + 18
                                                implicitHeight: 20
                                                radius: theme.radius > 0 ? 10 : 0
                                                color: theme.surface
                                                border.color: theme.borderSubtle
                                                border.width: 1

                                                Label {
                                                    id: dateLbl
                                                    anchors.centerIn: parent
                                                    text: {
                                                        const _lang = translator.language
                                                        return dateLabel
                                                    }
                                                    font.pixelSize: 10
                                                    font.weight: Font.Medium
                                                    color: theme.textSecondary
                                                }
                                            }
                                        }

                                        // Bubble block (use settled pane width so sidebar animation never causes per-frame text re-wrap)
                                        ColumnLayout {
                                            id: bubbleBlock
                                            readonly property real settledPaneWidth: Math.max(200, rootFocus.width - (sidebar.effectiveCollapsed ? sidebar.collapsedWidth : sidebar.expandedWidth) - 1)
                                            Layout.alignment: outgoing ? Qt.AlignRight : Qt.AlignLeft
                                            Layout.leftMargin: 18
                                            Layout.rightMargin: 18
                                            Layout.maximumWidth: Math.max(160, settledPaneWidth - 36)
                                            spacing: 3

                                            Label {
                                                visible: showSender
                                                text: senderName
                                                font.pixelSize: 11
                                                font.weight: Font.Medium
                                                color: theme.textSecondary
                                                leftPadding: 4
                                            }

                                            RowLayout {
                                                Layout.alignment: outgoing ? Qt.AlignRight : Qt.AlignLeft
                                                spacing: 6

                                                // Lazy hover timestamp + copy action (left of outgoing bubble)
                                                Loader {
                                                    Layout.alignment: Qt.AlignBottom
                                                    visible: outgoing
                                                    active: outgoing && bubbleHover.hovered
                                                    sourceComponent: Row {
                                                        spacing: 6
                                                        Label {
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            opacity: 0.85
                                                            font.pixelSize: 10
                                                            font.features: ({ "tnum": 1 })
                                                            color: theme.textMuted
                                                            text: {
                                                                const _lang = translator.language
                                                                return backend.formatTimestamp(timestampMs)
                                                            }
                                                        }
                                                        IconButton {
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            opacity: 0.85
                                                            implicitWidth: 26
                                                            implicitHeight: 26
                                                            iconName: "copy"
                                                            iconSize: 13
                                                            onClicked: backend.copyText(body)
                                                        }
                                                    }
                                                }

                                                Rectangle {
                                                    id: bubbleRect
                                                    readonly property bool bigEmoji: emojiOnly
                                                    readonly property real maxBubbleW: Math.max(110, Math.min(Math.min(bubbleBlock.settledPaneWidth * 0.70, 520), bubbleBlock.settledPaneWidth - 36 - (outgoing ? 92 : 0)))
                                                    implicitWidth: Math.min(maxBubbleW, msgText.implicitWidth + (bigEmoji ? 12 : 24))
                                                    implicitHeight: msgText.implicitHeight + (bigEmoji ? 14 : 16)
                                                    radius: bigEmoji ? 0 : theme.radius
                                                    color: bigEmoji ? "transparent" : (outgoing ? theme.accent : theme.surface)
                                                    border.color: (bigEmoji || outgoing) ? "transparent" : theme.borderSubtle
                                                    border.width: (bigEmoji || outgoing) ? 0 : 1

                                                    TextEdit {
                                                        id: msgText
                                                        anchors.fill: parent
                                                        anchors.leftMargin: bubbleRect.bigEmoji ? 6 : 12
                                                        anchors.rightMargin: bubbleRect.bigEmoji ? 6 : 12
                                                        anchors.topMargin: bubbleRect.bigEmoji ? 8 : 8
                                                        anchors.bottomMargin: bubbleRect.bigEmoji ? 6 : 8
                                                        readOnly: true
                                                        selectByMouse: true
                                                        wrapMode: TextEdit.Wrap
                                                        // Links show as short blue "🔗 host/path" labels (full URL on hover).
                                                        readonly property string fullText: body
                                                        readonly property string linkColor: outgoing
                                                            ? (Qt.color(theme.accentForeground).hslLightness < 0.5 ? "#0b47a3" : "#cfe2ff")
                                                            : (theme.isLight ? "#0a62d4" : "#5aaeff")
                                                        readonly property string richBody: backend.linkify(body, linkColor)
                                                        readonly property bool hasLinks: richBody.length > 0
                                                        textFormat: hasLinks ? TextEdit.RichText : TextEdit.PlainText
                                                        text: hasLinks ? richBody : body
                                                        color: (!bubbleRect.bigEmoji && outgoing) ? theme.accentForeground : theme.textPrimary
                                                        selectionColor: (!bubbleRect.bigEmoji && outgoing) ? "#33000000" : theme.accent
                                                        selectedTextColor: theme.accentForeground
                                                        // Losing focus drops a selection; keep a cross-message one.
                                                        onActiveFocusChanged: if (!activeFocus && msgRow.crossRange) Qt.callLater(msgRow.applyCross)
                                                        font.family: theme.fontFamily
                                                        font.pixelSize: bubbleRect.bigEmoji ? 40 : 14
                                                    }

                                                    MouseArea {
                                                        id: bubbleArea
                                                        property string hoverLink: ""
                                                        anchors.fill: parent
                                                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                                                        hoverEnabled: msgText.hasLinks
                                                        cursorShape: hoverLink.length > 0 ? Qt.PointingHandCursor : Qt.IBeamCursor
                                                        onPositionChanged: function(mouse) { hoverLink = linkUnder(mouse) }
                                                        onExited: hoverLink = ""
                                                        // Full address under the bubble while hovering a link.
                                                        Loader {
                                                            active: bubbleArea.hoverLink.length > 0
                                                            sourceComponent: ToolTip {
                                                                parent: bubbleArea
                                                                visible: true
                                                                delay: 350
                                                                x: 0
                                                                y: bubbleArea.height + 4
                                                                scale: backend.uiZoom
                                                                transformOrigin: Popup.TopLeft
                                                                padding: 0
                                                                margins: 8
                                                                width: Math.min(implicitContentWidth, 440)
                                                                enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 80 } }
                                                                exit: null
                                                                background: Rectangle {
                                                                    radius: theme.smallRadius
                                                                    color: theme.elevated
                                                                    border.color: theme.border
                                                                    border.width: 1
                                                                }
                                                                contentItem: Label {
                                                                    leftPadding: 8; rightPadding: 8; topPadding: 5; bottomPadding: 5
                                                                    text: bubbleArea.hoverLink
                                                                    wrapMode: Text.WrapAnywhere
                                                                    maximumLineCount: 3
                                                                    elide: Text.ElideRight
                                                                    font.pixelSize: 11
                                                                    color: theme.textSecondary
                                                                }
                                                            }
                                                        }
                                                        onPressed: function(mouse) {
                                                            if (mouse.button === Qt.RightButton) {
                                                                const p = mapToItem(msgText, mouse.x, mouse.y)
                                                                textMenu.openFor(msgText, p.x, p.y, true)
                                                            } else if (linkUnder(mouse).length > 0) {
                                                                pressedLink = linkUnder(mouse) // opened on release
                                                            } else {
                                                                mouse.accepted = false // plain click: select text as usual
                                                            }
                                                        }
                                                        property string pressedLink: ""
                                                        function linkUnder(mouse) {
                                                            if (!msgText.hasLinks)
                                                                return ""
                                                            const p = mapToItem(msgText, mouse.x, mouse.y)
                                                            return msgText.linkAt(p.x, p.y)
                                                        }
                                                        onReleased: function(mouse) {
                                                            const l = pressedLink
                                                            pressedLink = ""
                                                            if (l.length > 0 && linkUnder(mouse) === l)
                                                                Qt.openUrlExternally(l)
                                                        }
                                                        onCanceled: pressedLink = ""
                                                    }
                                                }

                                                // Lazy hover copy action + timestamp (right of incoming bubble)
                                                Loader {
                                                    Layout.alignment: Qt.AlignBottom
                                                    visible: !outgoing
                                                    active: !outgoing && bubbleHover.hovered
                                                    sourceComponent: Row {
                                                        spacing: 6
                                                        IconButton {
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            opacity: 0.85
                                                            implicitWidth: 26
                                                            implicitHeight: 26
                                                            iconName: "copy"
                                                            iconSize: 13
                                                            onClicked: backend.copyText(body)
                                                        }
                                                        Label {
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            opacity: 0.85
                                                            font.pixelSize: 10
                                                            font.features: ({ "tnum": 1 })
                                                            color: theme.textMuted
                                                            text: {
                                                                const _lang = translator.language
                                                                return backend.formatTimestamp(timestampMs)
                                                            }
                                                        }
                                                    }
                                                }

                                                HoverHandler { id: bubbleHover }
                                            }

                                            // Timestamp + retry row
                                            RowLayout {
                                                visible: showTimestamp
                                                Layout.alignment: outgoing ? Qt.AlignRight : Qt.AlignLeft
                                                spacing: 8

                                                Label {
                                                    font.pixelSize: 10
                                                    font.features: ({ "tnum": 1 })
                                                    color: status === "failed" ? theme.danger
                                                         : status === "uncertain" ? theme.warning
                                                         : theme.textMuted
                                                    text: {
                                                        const _lang = translator.language
                                                        const t = backend.formatTimestamp(timestampMs)
                                                        if (!outgoing) return t
                                                        if (status === "sending") return qsTr("%1 · Sending…").arg(t)
                                                        if (status === "failed") return qsTr("%1 · Failed").arg(t)
                                                        if (status === "uncertain") return qsTr("%1 · Check iPhone").arg(t)
                                                        return t
                                                    }
                                                }

                                                Label {
                                                    visible: canRetry
                                                    text: qsTr("Retry")
                                                    font.pixelSize: 10
                                                    font.weight: Font.DemiBold
                                                    color: theme.accent

                                                    MouseArea {
                                                        anchors.fill: parent
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: backend.retryMessage(messageId, body)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Above the list, input-only: wheel/touchpad scrolling and drag-
                            // selecting text across messages. Its handlers are passive for presses, so
                            // bubbles underneath still get clicks and text selection.
                            Item {
                                id: messageInput
                                anchors.fill: messageList

                                WheelHandler {
                                    target: null
                                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                    onWheel: function(event) {
                                        const d = event.pixelDelta.y !== 0 ? event.pixelDelta.y
                                                                          : event.angleDelta.y / 120 * 3 * 20
                                        messageList.scrollBy(-d)
                                    }
                                }

                                // Drag-select text across bubbles, like on a web page: from where
                                // the press was, through every message in between, to the pointer.
                                // Inside a single bubble the bubble selects its own text. Passive:
                                // the press still reaches the bubble underneath.
                                PointHandler {
                                    id: dragSelect
                                    acceptedButtons: Qt.LeftButton
                                    acceptedModifiers: Qt.NoModifier
                                    property real lastX: 0
                                    property real lastY: 0
                                    property real startY: 0
                                    property int startIndex: -1
                                    property int startPos: 0
                                    property Item startItem: null

                                    function rowAt(y) {
                                        const p = messageList.contentItem.mapFromItem(messageList, messageList.width / 2, y)
                                        const i = messageList.indexAt(p.x, p.y)
                                        return i < 0 ? null : messageList.itemAtIndex(i)
                                    }
                                    function track(x, y) {
                                        lastX = x
                                        lastY = y
                                        const cy = Math.max(1, Math.min(messageList.height - 1, y))
                                        const row = rowAt(cy)
                                        if (row) {
                                            const p = messageInput.mapToItem(null, x, cy)
                                            if (startIndex < 0) {
                                                // Started beside/between messages: begin at the near edge.
                                                startIndex = row.index
                                                startPos = y > startY ? 0 : row.textLength()
                                            }
                                            if (row.index !== startIndex || win.textSel !== null)
                                                win.setTextSelection(startIndex, startPos, row.index, row.textPosAtScene(p.x, p.y))
                                        }
                                        const edge = 36
                                        dragScroll.step = y < edge ? -Math.min(24, (edge - y) / 2 + 2)
                                                        : y > messageList.height - edge ? Math.min(24, (y - messageList.height + edge) / 2 + 2) : 0
                                        if (dragScroll.step !== 0) dragScroll.start(); else dragScroll.stop()
                                    }
                                    onActiveChanged: {
                                        if (active) {
                                            win.clearTextSelection()
                                            startY = point.position.y
                                            startItem = rowAt(startY)
                                            startIndex = startItem ? startItem.index : -1
                                            const p = messageInput.mapToItem(null, point.position.x, point.position.y)
                                            startPos = startItem ? startItem.textPosAtScene(p.x, p.y) : 0
                                        } else {
                                            dragScroll.stop()
                                            startItem = null
                                            // Keyboard focus off the bubble the drag began in, so
                                            // Ctrl+C copies the whole cross-message selection.
                                            if (win.textSel !== null)
                                                rootFocus.forceActiveFocus()
                                        }
                                    }
                                    onPointChanged: if (active) track(point.position.x, point.position.y)
                                }
                                Timer {
                                    id: dragScroll
                                    property real step: 0
                                    interval: 16
                                    repeat: true
                                    onTriggered: {
                                        messageList.scrollBy(step)
                                        dragSelect.track(dragSelect.lastX, dragSelect.lastY)
                                    }
                                }
                            }

                            // Floating Jump-to-latest pill when scrolled up
                            ActionButton {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 12
                                text: qsTr("Jump to latest")
                                iconName: "chevron-down"
                                buttonHeight: 30
                                opacity: win.atBottom ? 0.0 : 0.96
                                visible: opacity > 0.02
                                onClicked: {
                                    win.atBottom = true
                                    messageList.positionViewAtBeginning()
                                }

                                Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                            }
                        }

                        // Composer hairline
                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: theme.borderSubtle
                        }

                        // Message composer
                        Rectangle {
                            id: composerBar
                            // Grow with the text so every typed line is visible; only past
                            // ~half the window does the composer start to scroll.
                            // 34 = row margins (20) + scroll margins (12) + border (2).
                            readonly property real chromeHeight: 34
                            readonly property real maxHeight: Math.max(136, Math.round(win.height * 0.5))
                            readonly property bool overflowing: composer.contentHeight + chromeHeight > maxHeight
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(maxHeight, Math.max(60, Math.ceil(composer.contentHeight) + chromeHeight))
                            color: theme.elevated

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 14
                                anchors.topMargin: 10
                                anchors.bottomMargin: 10
                                spacing: 10

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    radius: theme.radius
                                    color: theme.surface
                                    border.color: composer.activeFocus ? theme.accent : theme.border
                                    border.width: 1

                                    Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

                                    MouseArea {
                                        anchors.fill: parent
                                        z: 10
                                        // Left clicks fall through to the TextEdit; right click opens the menu.
                                        acceptedButtons: Qt.RightButton
                                        cursorShape: Qt.IBeamCursor
                                        onPressed: function(mouse) {
                                            const p = mapToItem(composer, mouse.x, mouse.y)
                                            textMenu.openFor(composer, p.x, p.y)
                                        }
                                    }

                                    // Floating Remix chip over a selection in the composer.
                                    Rectangle {
                                        id: remixChip
                                        objectName: "remixChip"
                                        readonly property bool wanted: composer.activeFocus && composer.selectionEnd > composer.selectionStart
                                                                      && !remixPanel.visible && backend.activeThreadKey.length > 0
                                        readonly property rect selRect: composer.positionToRectangle(composer.selectionStart)
                                        z: 20
                                        x: Math.max(4, Math.min(parent.width - width - 4,
                                                    composer.mapToItem(parent, selRect.x, 0).x - 6))
                                        y: -height - 8
                                        width: chipContent.implicitWidth + 20
                                        height: 30
                                        radius: 15
                                        color: theme.accent
                                        opacity: wanted ? 1 : 0
                                        visible: opacity > 0.01
                                        scale: wanted ? 1 : 0.85
                                        Behavior on opacity { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                        Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutBack } }

                                        Row {
                                            id: chipContent
                                            anchors.centerIn: parent
                                            spacing: 6
                                            Image {
                                                anchors.verticalCenter: parent.verticalCenter
                                                width: 14; height: 14
                                                sourceSize.width: 28; sourceSize.height: 28
                                                source: "image://icon/sparkles/" + theme.hex(theme.accentForeground)
                                            }
                                            Label {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: qsTr("Remix")
                                                font.pixelSize: 12
                                                font.weight: Font.DemiBold
                                                color: theme.accentForeground
                                            }
                                            Label {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: "Ctrl+E"
                                                font.pixelSize: 10
                                                color: theme.accentForeground
                                                opacity: 0.7
                                            }
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: win.openRemix()
                                        }
                                    }

                                    ScrollView {
                                        id: composerScroll
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        anchors.topMargin: 6
                                        anchors.bottomMargin: 6
                                        clip: true
                                        // Text wraps, so never scroll sideways (the unwrapped width
                                        // would otherwise let arrow keys shift the text out of view).
                                        contentWidth: availableWidth
                                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                        ScrollBar.vertical: ThinScrollBar {
                                            policy: composerBar.overflowing ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                                        }

                                        TextEdit {
                                            id: composer
                                            objectName: "composer"
                                            width: composerScroll.availableWidth
                                            height: Math.max(composerScroll.availableHeight, contentHeight)
                                            verticalAlignment: TextEdit.AlignVCenter
                                            wrapMode: TextEdit.Wrap
                                            selectByMouse: true
                                            color: theme.textPrimary
                                            selectionColor: theme.accent
                                            selectedTextColor: theme.accentForeground
                                            font.family: theme.fontFamily
                                            font.pixelSize: 14

                                            // Keep the caret in view once the composer has to scroll.
                                            onCursorRectangleChanged: {
                                                const flick = composerScroll.contentItem
                                                if (!flick || !composerBar.overflowing)
                                                    return
                                                const r = cursorRectangle
                                                if (r.y < flick.contentY)
                                                    flick.contentY = r.y
                                                else if (r.y + r.height > flick.contentY + flick.height)
                                                    flick.contentY = r.y + r.height - flick.height
                                            }

                                            Label {
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.verticalCenter: parent.verticalCenter
                                                visible: composer.text.length === 0
                                                elide: Text.ElideRight
                                                text: backend.canSendInActiveThread
                                                      ? qsTr("Message %1…").arg(backend.activeThreadTitle)
                                                      : qsTr("Connect your iPhone to reply…")
                                                color: theme.textMuted
                                                font.family: theme.fontFamily
                                                font.pixelSize: 14
                                            }

                                            Keys.onPressed: function(event) {
                                                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) &&
                                                    !(event.modifiers & Qt.ShiftModifier)) {
                                                    event.accepted = true
                                                    if (backend.sendText(composer.text)) {
                                                        composer.text = ""
                                                        backend.setDraftForThread(backend.activeThreadKey, "")
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }

                                ActionButton {
                                    Layout.alignment: Qt.AlignBottom
                                    text: rootFocus.width < 460 ? "" : qsTr("Send")
                                    iconName: "send"
                                    primary: true
                                    buttonHeight: 40
                                    enabled: backend.canSendInActiveThread && composer.text.trim().length > 0
                                    onClicked: {
                                        if (backend.sendText(composer.text)) {
                                            composer.text = ""
                                            backend.setDraftForThread(backend.activeThreadKey, "")
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Lazy-loaded overlays: zero startup RAM/Canvas overhead until opened,
        // unloaded cleanly after their 160ms fade-out completes (no Loader binding loop).
        Loader {
            id: setupLoader
            anchors.fill: parent
            property bool closing: false
            active: win.setupVisible || closing
            Timer { id: setupUnload; interval: 190; onTriggered: setupLoader.closing = false }
            Connections {
                target: win
                function onSetupVisibleChanged() {
                    if (win.setupVisible) { setupUnload.stop(); setupLoader.closing = false }
                    else if (setupLoader.item) { setupLoader.closing = true; setupUnload.restart() }
                }
            }
            sourceComponent: SetupSheet {
                open: win.setupVisible
                groupsWaitSeconds: win.groupsWaitSeconds
                onClosed: win.setupVisible = false
            }
        }

        Loader {
            id: newChatLoader
            anchors.fill: parent
            property bool closing: false
            active: win.newChatVisible || closing
            Timer { id: newChatUnload; interval: 190; onTriggered: newChatLoader.closing = false }
            Connections {
                target: win
                function onNewChatVisibleChanged() {
                    if (win.newChatVisible) { newChatUnload.stop(); newChatLoader.closing = false }
                    else if (newChatLoader.item) { newChatLoader.closing = true; newChatUnload.restart() }
                }
            }
            sourceComponent: NewChatSheet {
                open: win.newChatVisible
                onClosed: win.newChatVisible = false
                onConversationOpened: {
                    win.newChatVisible = false
                    composer.forceActiveFocus()
                }
            }
        }

        Loader {
            id: avatarCropLoader
            anchors.fill: parent
            active: false
            sourceComponent: AvatarCropSheet {
                onClosed: {
                    open = false
                    avatarCropLoader.active = false
                }
                onChooseDifferent: function(k) { backend.pickAvatarForThread(k) }
            }
        }

        Connections {
            target: backend
            function onAvatarCropRequested(threadKey, imageUrl, sourcePath) {
                avatarCropLoader.active = true
                if (avatarCropLoader.item)
                    avatarCropLoader.item.openFor(threadKey, imageUrl, sourcePath)
            }
            function onNotificationActivated(threadKey) {
                win.raise()
                win.requestActivate()
                composer.forceActiveFocus()
            }
        }

        Loader {
            id: helpLoader
            anchors.fill: parent
            property bool closing: false
            active: win.helpVisible || closing
            Timer { id: helpUnload; interval: 190; onTriggered: helpLoader.closing = false }
            Connections {
                target: win
                function onHelpVisibleChanged() {
                    if (win.helpVisible) { helpUnload.stop(); helpLoader.closing = false }
                    else if (helpLoader.item) { helpLoader.closing = true; helpUnload.restart() }
                }
            }
            sourceComponent: HelpOverlay {
                open: win.helpVisible
                onClosed: win.helpVisible = false
            }
        }

        // Lightweight delete confirmation overlay
        Item {
            anchors.fill: parent
            opacity: win.confirmDeleteKey.length > 0 ? 1.0 : 0.0
            visible: opacity > 0.01
            Behavior on opacity { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }

            Rectangle {
                anchors.fill: parent
                color: theme.isLight ? "#66000000" : "#b0000000"
                MouseArea { anchors.fill: parent; onClicked: win.confirmDeleteKey = "" }
            }

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 360)
                implicitHeight: delCol.implicitHeight + 36
                radius: theme.radius
                color: theme.elevated
                border.color: theme.border
                border.width: 1
                scale: win.confirmDeleteKey.length > 0 ? 1.0 : 0.96
                Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                MouseArea { anchors.fill: parent }

                ColumnLayout {
                    id: delCol
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 12

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Delete conversation?")
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: theme.textPrimary
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("This removes the local message history from this computer. Messages on your iPhone are not affected.")
                        font.pixelSize: 12
                        color: theme.textSecondary
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }

                        ActionButton {
                            text: qsTr("Cancel")
                            subtle: true
                            onClicked: win.confirmDeleteKey = ""
                        }

                        ActionButton {
                            text: qsTr("Delete")
                            danger: true
                            onClicked: {
                                const k = win.confirmDeleteKey
                                win.confirmDeleteKey = ""
                                backend.deleteThread(k)
                            }
                        }
                    }
                }
            }
        }

        // Subtle floating zoom indicator pill (Ctrl++ / Ctrl+- / Ctrl+0)
        Rectangle {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 16
            anchors.bottomMargin: 68
            z: 60
            radius: theme.smallRadius
            color: theme.elevated
            border.color: theme.border
            border.width: 1
            implicitWidth: zoomPillLbl.implicitWidth + 18
            implicitHeight: 26
            opacity: win.zoomBadgeVisible ? 0.94 : 0.0
            visible: opacity > 0.01
            Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

            Label {
                id: zoomPillLbl
                anchors.centerIn: parent
                text: Math.round(backend.uiZoom * 100) + "%"
                font.pixelSize: 11
                font.weight: Font.Medium
                font.features: ({ "tnum": 1 })
                color: theme.textPrimary
            }
        }
    
        // Notices ("Copied to clipboard", errors …) float over the window instead
        // of taking space in the layout, so nothing moves when one appears.
        Rectangle {
            id: noticeToast
            readonly property bool shown: backend.noticeText.length > 0
            property string lastText: backend.noticeText
            Connections {
                target: backend
                function onNoticeTextChanged() { if (backend.noticeText.length > 0) noticeToast.lastText = backend.noticeText }
            }
            anchors.horizontalCenter: parent.horizontalCenter
            y: shown ? 68 : 56
            z: 50
            width: Math.min(noticeRow.implicitWidth + 26, parent.width - 32)
            height: noticeRow.implicitHeight + 12
            radius: theme.radius
            color: theme.elevated
            border.color: theme.border
            border.width: 1
            opacity: shown ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
            Behavior on y { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

            RowLayout {
                id: noticeRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 14
                anchors.rightMargin: 6
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 520
                    text: noticeToast.lastText
                    color: theme.textPrimary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                IconButton {
                    implicitWidth: 26
                    implicitHeight: 26
                    iconName: "close"
                    iconSize: 14
                    onClicked: backend.dismissNotice()
                }
            }
        }

        // A press anywhere outside an open name editor ends the edit (saving it),
        // even on things that don't take keyboard focus. A passive handler: it
        // sees every press without taking it or changing the mouse cursor.
        PointHandler {
            enabled: titleEdit.editing || win.sidebarRenameEditor !== null
            acceptedButtons: Qt.AllButtons
            onActiveChanged: {
                if (!active)
                    return
                const ed = win.sidebarRenameEditor !== null ? win.sidebarRenameEditor
                                                            : (titleEdit.editing ? titleEdit : null)
                if (!ed)
                    return
                const p = ed.mapFromItem(null, point.scenePosition.x, point.scenePosition.y)
                if (p.x >= 0 && p.y >= 0 && p.x < ed.width && p.y < ed.height)
                    return
                // After this press has been delivered, so it still reaches its target.
                Qt.callLater(function() {
                    if (ed === titleEdit)
                        titleEdit.commit()
                    else if (win.sidebarRenameEditor === ed)
                        ed.finish(true)
                })
            }
        }
    }
}
