import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1040
    height: 680
    minimumWidth: 680
    minimumHeight: 460
    visible: true
    title: backend.totalUnread > 0 ? qsTr("Blue (%1)").arg(backend.totalUnread) : qsTr("Blue")
    color: "#0e0e10"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    property bool setupVisible: false
    property bool newChatVisible: false
    property bool helpVisible: false

    readonly property bool typingFocused: searchField.activeFocus || composer.activeFocus ||
                                          rosterField.activeFocus || setupVisible || newChatVisible
    readonly property bool narrow: width < 760
    readonly property int smallRadius: Math.min(4, theme.radius)

    Connections {
        target: Qt.application
        function onStateChanged() {
            backend.setWindowFocused(Qt.application.state === Qt.ApplicationActive)
        }
    }

    // Keyboard shortcuts: Ctrl shortcuts work everywhere; single-key shortcuts
    // stay out of the way while typing in a text field.
    Shortcut { sequence: "F1"; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "?"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Q"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+Q"; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+N"; context: Qt.ApplicationShortcut; onActivated: { win.setupVisible = false; win.helpVisible = false; win.newChatVisible = true } }
    Shortcut { sequence: "N"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: { win.setupVisible = false; win.helpVisible = false; win.newChatVisible = true } }
    Shortcut { sequence: "Ctrl+S"; context: Qt.ApplicationShortcut; onActivated: { win.newChatVisible = false; win.helpVisible = false; win.setupVisible = !win.setupVisible } }
    Shortcut { sequence: "S"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: { win.newChatVisible = false; win.helpVisible = false; win.setupVisible = !win.setupVisible } }
    Shortcut { sequence: "Ctrl+K"; context: Qt.ApplicationShortcut; onActivated: searchField.forceActiveFocus() }
    Shortcut { sequence: "/"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: searchField.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+R"; context: Qt.ApplicationShortcut; onActivated: { backend.syncInbox(); backend.syncContacts() } }
    Shortcut { sequence: "Ctrl+Down"; context: Qt.ApplicationShortcut; onActivated: backend.selectNextThread() }
    Shortcut { sequence: "Ctrl+Up"; context: Qt.ApplicationShortcut; onActivated: backend.selectPrevThread() }
    Shortcut { sequence: "J"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: backend.selectNextThread() }
    Shortcut { sequence: "K"; enabled: !win.typingFocused; context: Qt.ApplicationShortcut; onActivated: backend.selectPrevThread() }
    Shortcut { sequence: "Ctrl+Shift+P"; context: Qt.ApplicationShortcut; onActivated: backend.togglePinActive() }
    Shortcut {
        sequence: "Escape"
        context: Qt.ApplicationShortcut
        onActivated: {
            if (win.helpVisible) win.helpVisible = false
            else if (win.newChatVisible) win.newChatVisible = false
            else if (win.setupVisible) win.setupVisible = false
            else if (searchField.activeFocus) { backend.searchQuery = ""; rootFocus.forceActiveFocus() }
            else if (composer.activeFocus) rootFocus.forceActiveFocus()
        }
    }

    Item {
        id: rootFocus
        anchors.fill: parent
        focus: true
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Top diagnostic banner when BlueZ/OBEX/iPhone needs attention.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: diagnosticRow.implicitHeight + 16
                visible: backend.diagnostic.length > 0
                color: "#221a12"

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: "#3d2d1d"
                }

                RowLayout {
                    id: diagnosticRow
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 12

                    Rectangle {
                        width: 8
                        height: 8
                        radius: 4
                        color: "#FFB020"
                    }

                    Label {
                        Layout.fillWidth: true
                        text: backend.diagnostic
                        color: "#f7dfb8"
                        font.pixelSize: 13
                        wrapMode: Text.WordWrap
                    }

                    Button {
                        text: qsTr("Setup")
                        flat: true
                        Material.roundedScale: win.smallRadius
                        onClicked: win.setupVisible = true
                    }
                }
            }

            // Ephemeral toast/notice bar.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: noticeRow.implicitHeight + 12
                visible: backend.noticeText.length > 0
                color: "#181d26"

                RowLayout {
                    id: noticeRow
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        text: backend.noticeText
                        color: "#d6e4ff"
                        font.pixelSize: 13
                        wrapMode: Text.WordWrap
                    }

                    ToolButton {
                        text: "×"
                        onClicked: backend.dismissNotice()
                    }
                }
            }

            // Main split view: thread list on the left, active conversation on the right.
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Left sidebar
                Rectangle {
                    Layout.preferredWidth: win.narrow ? 240 : 308
                    Layout.fillHeight: true
                    color: "#131317"

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        // Sidebar header
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.margins: 12
                            spacing: 6

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Label {
                                    text: qsTr("Messages")
                                    font.pixelSize: 17
                                    font.weight: Font.DemiBold
                                    color: "#f5f5f7"
                                }

                                RowLayout {
                                    spacing: 6
                                    Rectangle {
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: backend.mapConnected ? "#30D158"
                                             : backend.classicConnected ? "#FFB020"
                                             : "#6e6e78"
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.statusSummary
                                        elide: Text.ElideRight
                                        font.pixelSize: 11
                                        color: "#9a9aa6"
                                    }
                                }
                            }

                            ToolButton {
                                text: "+"
                                font.pixelSize: 18
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("New conversation (Ctrl+N)")
                                onClicked: win.newChatVisible = true
                            }

                            ToolButton {
                                text: "⚙"
                                font.pixelSize: 15
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("iPhone & Bluetooth setup (Ctrl+S)")
                                onClicked: win.setupVisible = true
                            }
                        }

                        // Search box
                        Item {
                            Layout.fillWidth: true
                            Layout.leftMargin: 12
                            Layout.rightMargin: 12
                            Layout.bottomMargin: 10
                            implicitHeight: 36

                            Rectangle {
                                anchors.fill: parent
                                radius: win.smallRadius
                                color: "#1c1c22"
                                border.color: searchField.activeFocus ? theme.accent : "#292933"
                                border.width: 1
                            }

                            TextInput {
                                id: searchField
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                verticalAlignment: TextInput.AlignVCenter
                                color: "#f5f5f7"
                                selectionColor: theme.accent
                                selectedTextColor: theme.accentForeground
                                font.pixelSize: 13
                                clip: true
                                text: backend.searchQuery
                                onTextChanged: backend.searchQuery = text

                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: searchField.text.length === 0
                                    text: qsTr("Search conversations…")
                                    color: "#72727e"
                                    font.pixelSize: 13
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: "#22222a"
                        }

                        // Conversation list
                        ListView {
                            id: threadList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: backend.threads
                            spacing: 2
                            topMargin: 6
                            bottomMargin: 6

                            delegate: Item {
                                required property string threadKey
                                required property string title
                                required property string preview
                                required property double timestampMs
                                required property int unreadCount
                                required property bool isGroup
                                required property bool pinned
                                required property string initials

                                readonly property bool selected: backend.activeThreadKey === threadKey
                                width: threadList.width
                                height: 68

                                Rectangle {
                                    anchors.fill: parent
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 6
                                    radius: theme.radius
                                    color: selected ? "#23232d" : (rowMouse.containsMouse ? "#1a1a21" : "transparent")
                                    border.color: selected ? theme.accent : "transparent"
                                    border.width: selected ? 1 : 0

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        spacing: 10

                                        // Avatar circle (true circle keeps fixed radius)
                                        Rectangle {
                                            width: 38
                                            height: 38
                                            radius: 19
                                            color: selected ? theme.accent : "#262632"

                                            Label {
                                                anchors.centerIn: parent
                                                text: initials
                                                color: selected ? theme.accentForeground : "#d6d6e0"
                                                font.pixelSize: 13
                                                font.weight: Font.DemiBold
                                            }
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 3

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 6

                                                Label {
                                                    Layout.fillWidth: true
                                                    text: (pinned ? "★ " : "") + title
                                                    elide: Text.ElideRight
                                                    font.pixelSize: 14
                                                    font.weight: unreadCount > 0 ? Font.Bold : Font.Medium
                                                    color: "#f5f5f7"
                                                }

                                                Label {
                                                    text: {
                                                        const _lang = translator.language
                                                        return backend.formatThreadTime(timestampMs)
                                                    }
                                                    font.pixelSize: 11
                                                    color: "#7f7f8c"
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
                                                    color: unreadCount > 0 ? "#dcdce6" : "#8b8b98"
                                                }

                                                Rectangle {
                                                    visible: unreadCount > 0
                                                    implicitWidth: Math.max(18, unreadLbl.implicitWidth + 10)
                                                    implicitHeight: 18
                                                    radius: 9
                                                    color: theme.accent

                                                    Label {
                                                        id: unreadLbl
                                                        anchors.centerIn: parent
                                                        text: unreadCount.toLocaleString(Qt.locale(), 'f', 0)
                                                        color: theme.accentForeground
                                                        font.pixelSize: 11
                                                        font.weight: Font.Bold
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    MouseArea {
                                        id: rowMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: {
                                            backend.selectThread(threadKey)
                                            composer.forceActiveFocus()
                                        }
                                    }
                                }
                            }

                            // Empty sidebar state
                            ColumnLayout {
                                anchors.centerIn: parent
                                width: parent.width - 36
                                visible: threadList.count === 0
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("No conversations yet")
                                    color: "#9a9aa6"
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                }

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.WordWrap
                                    text: qsTr("Pair your iPhone in Setup or press Ctrl+N to start a conversation.")
                                    color: "#6e6e7a"
                                    font.pixelSize: 12
                                }
                            }
                        }

                        // Sidebar footer
                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: "#22222a"
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.margins: 8
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                text: {
                                    const _lang = translator.language
                                    return qsTr("%n contacts", "", backend.contactCount)
                                }
                                font.pixelSize: 11
                                color: "#7f7f8c"
                                leftPadding: 4
                            }

                            ToolButton {
                                text: "?"
                                font.pixelSize: 13
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Keyboard shortcuts (?)")
                                onClicked: win.helpVisible = true
                            }
                        }
                    }
                }

                // Vertical hairline
                Rectangle {
                    Layout.fillHeight: true
                    width: 1
                    color: "#22222a"
                }

                // Right conversation pane
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // Empty state when no conversation is selected
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 64, 420)
                        visible: backend.activeThreadKey.length === 0
                        spacing: 12

                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: qsTr("Blue")
                            font.pixelSize: 28
                            font.weight: Font.DemiBold
                            color: "#f5f5f7"
                        }

                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: qsTr("Read and send iMessage, SMS, and RCS through your paired iPhone over Bluetooth.")
                            color: "#9a9aa6"
                            font.pixelSize: 14
                        }

                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 10

                            Button {
                                text: qsTr("Set up iPhone")
                                highlighted: true
                                Material.roundedScale: theme.radius
                                onClicked: win.setupVisible = true
                            }

                            Button {
                                text: qsTr("New message")
                                Material.roundedScale: theme.radius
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
                            Layout.preferredHeight: 62
                            color: "#111115"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 18
                                anchors.rightMargin: 12
                                spacing: 10

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.activeThreadTitle
                                        elide: Text.ElideRight
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                        color: "#f5f5f7"
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: backend.activeThreadSubtitle
                                        elide: Text.ElideRight
                                        font.pixelSize: 12
                                        color: "#8e8e9b"
                                    }
                                }

                                ToolButton {
                                    text: backend.activeThreadPinned ? "★" : "☆"
                                    font.pixelSize: 15
                                    ToolTip.visible: hovered
                                    ToolTip.text: backend.activeThreadPinned ? qsTr("Unpin conversation") : qsTr("Pin conversation")
                                    onClicked: backend.togglePinActive()
                                }

                                ToolButton {
                                    text: "↻"
                                    font.pixelSize: 16
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Sync inbox & contacts (Ctrl+R)")
                                    onClicked: {
                                        backend.syncInbox()
                                        backend.syncContacts()
                                    }
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: "#22222a"
                            }
                        }

                        // Group roster confirmation bar (required once before replying to groups)
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: rosterCol.implicitHeight + 20
                            visible: backend.activeThreadIsGroup && !backend.activeThreadGroupConfirmed
                            color: "#1b1a24"

                            ColumnLayout {
                                id: rosterCol
                                anchors.fill: parent
                                anchors.margins: 10
                                anchors.leftMargin: 18
                                anchors.rightMargin: 18
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    text: qsTr("Confirm every recipient (phone or Apple ID, comma-separated) before sending a group reply:")
                                    font.pixelSize: 12
                                    color: "#d4d4e4"
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    TextField {
                                        id: rosterField
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("+46705550142, friend@icloud.com")
                                        text: backend.activeThreadReplyCsv
                                        Material.roundedScale: win.smallRadius
                                    }

                                    Button {
                                        text: qsTr("Confirm roster")
                                        highlighted: true
                                        Material.roundedScale: win.smallRadius
                                        onClicked: backend.confirmGroupRoster(rosterField.text)
                                    }
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: "#2d2a3d"
                            }
                        }

                        // Message transcript
                        ListView {
                            id: messageList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: backend.messages
                            spacing: 6
                            topMargin: 14
                            bottomMargin: 14

                            onCountChanged: Qt.callLater(positionViewAtEnd)

                            delegate: Item {
                                required property string direction
                                required property string senderName
                                required property string body
                                required property double timestampMs
                                required property string status
                                required property bool showSender

                                readonly property bool outgoing: direction === "out"
                                width: messageList.width
                                height: bubbleCol.implicitHeight + 4

                                ColumnLayout {
                                    id: bubbleCol
                                    anchors.left: outgoing ? undefined : parent.left
                                    anchors.right: outgoing ? parent.right : undefined
                                    anchors.leftMargin: 18
                                    anchors.rightMargin: 18
                                    width: Math.min(parent.width * 0.72, 540)
                                    spacing: 3

                                    Label {
                                        visible: showSender
                                        text: senderName
                                        font.pixelSize: 11
                                        font.weight: Font.Medium
                                        color: "#8e8e9b"
                                        leftPadding: 4
                                    }

                                    Rectangle {
                                        Layout.alignment: outgoing ? Qt.AlignRight : Qt.AlignLeft
                                        implicitWidth: Math.min(bubbleCol.width, msgText.implicitWidth + 24)
                                        implicitHeight: msgText.implicitHeight + 16
                                        radius: theme.radius
                                        color: outgoing ? theme.accent : "#1d1d24"

                                        TextEdit {
                                            id: msgText
                                            anchors.fill: parent
                                            anchors.leftMargin: 12
                                            anchors.rightMargin: 12
                                            anchors.topMargin: 8
                                            anchors.bottomMargin: 8
                                            readOnly: true
                                            selectByMouse: true
                                            wrapMode: TextEdit.Wrap
                                            text: body
                                            color: outgoing ? theme.accentForeground : "#f2f2f7"
                                            selectionColor: outgoing ? "#33000000" : theme.accent
                                            font.pixelSize: 14
                                        }
                                    }

                                    Label {
                                        Layout.alignment: outgoing ? Qt.AlignRight : Qt.AlignLeft
                                        font.pixelSize: 10
                                        color: status === "failed" ? "#FF6B6B"
                                             : status === "uncertain" ? "#FFB020"
                                             : "#6e6e7a"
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
                                }
                            }
                        }

                        // Composer hairline
                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: "#22222a"
                        }

                        // Message composer
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(140, Math.max(58, composer.implicitHeight + 24))
                            color: "#111115"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 12
                                anchors.topMargin: 10
                                anchors.bottomMargin: 10
                                spacing: 10

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    radius: theme.radius
                                    color: "#1a1a21"
                                    border.color: composer.activeFocus ? theme.accent : "#2a2a35"
                                    border.width: 1

                                    ScrollView {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        anchors.topMargin: 6
                                        anchors.bottomMargin: 6
                                        clip: true

                                        TextArea {
                                            id: composer
                                            width: parent.width
                                            background: null
                                            padding: 4
                                            wrapMode: TextArea.Wrap
                                            color: "#f5f5f7"
                                            font.pixelSize: 14

                                            Label {
                                                anchors.left: parent.left
                                                anchors.leftMargin: 4
                                                anchors.verticalCenter: parent.verticalCenter
                                                visible: composer.text.length === 0
                                                text: backend.canSendInActiveThread
                                                      ? qsTr("Write a message… (Enter to send, Shift+Enter for new line)")
                                                      : qsTr("Connect your iPhone to reply…")
                                                color: "#72727e"
                                                font.pixelSize: 13
                                            }

                                            Keys.onPressed: function(event) {
                                                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) &&
                                                    !(event.modifiers & Qt.ShiftModifier)) {
                                                    event.accepted = true
                                                    if (backend.sendText(composer.text))
                                                        composer.text = ""
                                                }
                                            }
                                        }
                                    }
                                }

                                Button {
                                    text: qsTr("Send")
                                    highlighted: true
                                    enabled: backend.canSendInActiveThread && composer.text.trim().length > 0
                                    Material.roundedScale: theme.radius
                                    Material.background: enabled ? theme.accent : "#23232c"
                                    Material.foreground: enabled ? theme.accentForeground : "#6e6e7a"
                                    onClicked: {
                                        if (backend.sendText(composer.text))
                                            composer.text = ""
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        SetupSheet {
            anchors.fill: parent
            visible: win.setupVisible
            onClosed: win.setupVisible = false
        }

        NewChatSheet {
            anchors.fill: parent
            visible: win.newChatVisible
            onClosed: win.newChatVisible = false
            onConversationOpened: {
                win.newChatVisible = false
                composer.forceActiveFocus()
            }
        }

        HelpOverlay {
            anchors.fill: parent
            visible: win.helpVisible
            onClosed: win.helpVisible = false
        }
    }
}
