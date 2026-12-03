import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: sheet
    property bool open: false
    signal closed()

    // Host setup problems (BlueZ, OBEX, main.conf), refreshed whenever the sheet opens.
    property var problems: []
    function refreshProblems() {
        problems = backend.systemChecks().filter(function(c) { return !c.ok })
    }
    property int groupsWaitSeconds: 0
    function clock(seconds) {
        const m = Math.floor(seconds / 60), s = seconds % 60
        return m + ":" + (s < 10 ? "0" : "") + s
    }

    readonly property bool paired: backend.targetAddress.length > 0 && backend.classicConnected
    readonly property bool allDone: backend.mapConnected && backend.pbapConnected && backend.groupChatsState === "ok"

    // Looking for a phone is the only thing to do until one is paired, so start
    // scanning right away, and stop when the sheet closes.
    property bool scanStartedHere: false
    onOpenChanged: {
        if (open) {
            refreshProblems()
            if (!paired && !backend.pairingStale && !backend.scanning) {
                backend.toggleScanning()
                scanStartedHere = true
            }
        } else if (scanStartedHere) {
            scanStartedHere = false
            if (backend.scanning)
                backend.toggleScanning()
        }
    }

    opacity: open ? 1.0 : 0.0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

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
        width: Math.min(parent.width - 24, 600)
        height: Math.min(parent.height - 24, sheetCol.implicitHeight + 40)
        radius: theme.radius
        color: theme.elevated
        border.color: theme.border
        border.width: 1
        scale: sheet.open ? 1.0 : 0.96

        Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: sheetCol
            anchors.fill: parent
            anchors.margins: 20
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Image {
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                    fillMode: Image.PreserveAspectFit
                    sourceSize.width: 36
                    sourceSize.height: 36
                    smooth: true
                    source: "image://icon/bluetooth/" + theme.hex(theme.accent)
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Set up your iPhone")
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: theme.textPrimary
                }

                IconButton {
                    iconName: "close"
                    onClicked: sheet.closed()
                }
            }

            // "This computer" fixes: each failing check with its copy-paste command
            Rectangle {
                Layout.fillWidth: true
                visible: sheet.problems.length > 0
                implicitHeight: problemsCol.implicitHeight + 18
                radius: theme.smallRadius
                color: theme.surface
                border.color: theme.warning
                border.width: 1

                ColumnLayout {
                    id: problemsCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Finish setting up this computer")
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: theme.textPrimary
                        }

                        ActionButton {
                            text: qsTr("Check again")
                            iconName: "refresh"
                            buttonHeight: 26
                            onClicked: sheet.refreshProblems()
                        }
                    }

                    Repeater {
                        model: sheet.problems

                        delegate: ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 4

                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: modelData.title + " — " + modelData.detail
                                font.pixelSize: 12
                                color: modelData.warning ? theme.textSecondary : theme.textPrimary
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                visible: modelData.fix.length > 0
                                spacing: 6

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: fixText.implicitHeight + 12
                                    radius: theme.smallRadius
                                    color: theme.sidebar
                                    border.color: theme.borderSubtle
                                    border.width: 1

                                    TextEdit {
                                        id: fixText
                                        anchors.fill: parent
                                        anchors.margins: 6
                                        readOnly: true
                                        selectByMouse: true
                                        wrapMode: TextEdit.WrapAnywhere
                                        text: modelData.fix
                                        font.family: theme.monoFontFamily
                                        font.pixelSize: 11
                                        color: theme.textPrimary
                                        selectionColor: theme.accent
                                        selectedTextColor: theme.accentForeground
                                    }
                                }

                                IconButton {
                                    Layout.alignment: Qt.AlignTop
                                    iconName: "copy"
                                    iconSize: 13
                                    implicitWidth: 28
                                    implicitHeight: 28
                                    onClicked: backend.copyText(modelData.fix)
                                }
                            }
                        }
                    }
                }
            }

            // Live 6-digit passkey confirmation banner
            Rectangle {
                Layout.fillWidth: true
                visible: backend.pairingPasskey.length > 0
                implicitHeight: pairRow.implicitHeight + 20
                radius: theme.smallRadius
                color: theme.accentSubtle
                border.color: theme.accent
                border.width: 1

                RowLayout {
                    id: pairRow
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 12

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Confirm Bluetooth pairing with %1").arg(backend.pairingDeviceName)
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: theme.textPrimary
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Verify code %1 matches your iPhone").arg(backend.pairingPasskey)
                            font.pixelSize: 14
                            font.family: theme.monoFontFamily
                            font.weight: Font.Bold
                            color: theme.accent
                        }
                    }

                    ActionButton {
                        text: qsTr("Cancel")
                        subtle: true
                        onClicked: backend.confirmPairing(false)
                    }

                    ActionButton {
                        text: qsTr("Confirm")
                        primary: true
                        onClicked: backend.confirmPairing(true)
                    }
                }
            }

            // Guided setup: four steps that follow what the iPhone has actually done.
            ScrollView {
                id: stepsScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true
                ScrollBar.vertical: ThinScrollBar {}

                ColumnLayout {
                    width: stepsScroll.availableWidth
                    spacing: 18

                    SetupStep {
                        number: 1
                        title: qsTr("Pair your iPhone")
                        done: sheet.paired
                        current: !sheet.paired
                        attention: backend.pairingStale
                        waiting: backend.targetAddress.length > 0
                        summary: sheet.paired ? qsTr("Connected to %1").arg(backend.targetName)
                               : backend.pairingStale ? qsTr("Your iPhone has forgotten this computer. Click Pair again below; it takes a few seconds.")
                               : backend.targetAddress.length > 0 ? backend.diagnostic
                               : qsTr("On the iPhone, open <b>Settings › Bluetooth</b> and keep it open. Then pick your iPhone here.")

                        ActionButton {
                            visible: backend.pairingStale
                            text: qsTr("Pair again")
                            iconName: "bluetooth"
                            primary: true
                            onClicked: backend.chooseDevice(backend.targetAddress, backend.targetName)
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            visible: !backend.pairingStale
                            spacing: 8

                            FilterInput {
                                Layout.fillWidth: true
                                placeholderText: qsTr("Filter devices…")
                                text: backend.deviceSearchQuery
                                onTextChanged: backend.deviceSearchQuery = text
                            }

                            ActionButton {
                                text: backend.scanning ? qsTr("Stop") : qsTr("Scan")
                                iconName: "bluetooth"
                                buttonHeight: 32
                                onClicked: backend.toggleScanning()
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 200
                            visible: !backend.pairingStale
                            radius: theme.smallRadius
                            color: theme.sidebar
                            border.color: theme.borderSubtle
                            border.width: 1

                            ListView {
                                id: devList
                                anchors.fill: parent
                                anchors.margins: 4
                                clip: true
                                model: backend.devices
                                spacing: 4
                                ScrollBar.vertical: ThinScrollBar {}

                                delegate: Rectangle {
                                    required property string address
                                    required property string name
                                    required property bool paired
                                    required property bool connected
                                    required property bool isApple
                                    required property bool isSelected

                                    width: devList.width
                                    height: 50
                                    radius: theme.smallRadius
                                    color: isSelected ? theme.selection : theme.surface
                                    border.color: isSelected ? theme.accent : theme.borderSubtle
                                    border.width: 1

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 8
                                        spacing: 10

                                        Image {
                                            Layout.preferredWidth: 16
                                            Layout.preferredHeight: 16
                                            fillMode: Image.PreserveAspectFit
                                            sourceSize.width: 32
                                            sourceSize.height: 32
                                            smooth: true
                                            source: "image://icon/" + (isApple ? "phone" : "bluetooth") + "/" +
                                                    theme.hex(isSelected ? theme.accent : theme.textSecondary)
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 1

                                            Label {
                                                Layout.fillWidth: true
                                                text: name
                                                elide: Text.ElideRight
                                                font.pixelSize: 13
                                                font.weight: Font.Medium
                                                color: theme.textPrimary
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: connected ? qsTr("Connected") : paired ? qsTr("Paired") : qsTr("Not paired")
                                                elide: Text.ElideRight
                                                font.pixelSize: 11
                                                color: theme.textMuted
                                            }
                                        }

                                        ActionButton {
                                            text: isSelected ? qsTr("Reconnect") : qsTr("Connect")
                                            primary: !isSelected
                                            buttonHeight: 30
                                            onClicked: backend.chooseDevice(address, name)
                                        }
                                    }
                                }

                                Label {
                                    anchors.centerIn: parent
                                    width: parent.width - 32
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.WordWrap
                                    visible: devList.count === 0
                                    text: backend.scanning ? qsTr("Looking for phones… Keep Settings › Bluetooth open on the iPhone.")
                                                           : qsTr("No phones found. Click Scan with Settings › Bluetooth open on the iPhone.")
                                    color: theme.textMuted
                                    font.pixelSize: 12
                                }
                            }
                        }

                        CheckBox {
                            visible: !backend.pairingStale
                            text: qsTr("Show all Bluetooth devices")
                            checked: backend.showAllDevices
                            font.pixelSize: 11
                            padding: 0
                            onToggled: backend.showAllDevices = checked
                            MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.PointingHandCursor }
                        }
                    }

                    SetupStep {
                        number: 2
                        title: qsTr("Messages")
                        done: backend.mapConnected
                        current: sheet.paired && !backend.mapConnected
                        attention: backend.mapRefusedBusy
                        waiting: true
                        summary: backend.mapConnected ? qsTr("Your messages come through.")
                               : backend.mapRefusedBusy ? backend.diagnostic
                               : qsTr("On the iPhone: <b>Settings › Bluetooth</b> › tap <b>(i)</b> next to “%1” › turn on <b>Show Notifications</b>.").arg(backend.computerName)
                    }

                    SetupStep {
                        number: 3
                        title: qsTr("Contacts")
                        done: backend.pbapConnected
                        current: backend.mapConnected && !backend.pbapConnected
                        waiting: true
                        summary: backend.pbapConnected ? (backend.contactCount > 0 ? qsTr("%n contacts", "", backend.contactCount)
                                                                                   : qsTr("Names instead of phone numbers."))
                               : qsTr("Same screen on the iPhone: turn on <b>Sync Contacts</b>, so Blue shows names instead of numbers.")
                    }

                    SetupStep {
                        number: 4
                        title: qsTr("Group chats")
                        optional: true
                        done: backend.groupChatsState === "ok"
                        current: backend.mapConnected && backend.groupChatsState !== "ok"
                        attention: backend.groupChatsState === "silenced" || backend.groupChatsState === "noPreviews"
                        waiting: backend.groupChatsState === "off"
                        summary: backend.groupChatsState === "ok" ? qsTr("Group messages land in their group.")
                               : backend.groupChatsState === "silenced"
                                 ? qsTr("The iPhone hasn't sent notifications for the last few messages, so Blue can't tell which group they're from. Check that <b>Focus</b> or Do Not Disturb is off and that <b>Settings › Notifications › Messages</b> is on.")
                               : backend.groupChatsState === "noPreviews"
                                 ? qsTr("The iPhone's notifications arrive without the message text, so Blue can't match them. On the iPhone: <b>Settings › Notifications › Show Previews › Always</b>.")
                               : backend.groupChatsPairedBefore
                                 ? (sheet.groupsWaitSeconds < 300
                                    ? qsTr("Reconnecting… The iPhone does this on its own, but it's slow: it can take a few minutes after Messages connects. Nothing to tap.")
                                    : qsTr("Still not back. On the iPhone, turn Bluetooth off and on; that usually brings it back right away."))
                                   + (sheet.groupsWaitSeconds > 0 ? "<br>" + qsTr("Waiting %1").arg(sheet.clock(sheet.groupsWaitSeconds)) : "")
                               : qsTr("The iPhone only says which group a message is in through its notifications. Go back to <b>Settings › Bluetooth</b> on the iPhone and scroll to the bottom: a <b>second “%1”</b> shows up under <b>Other Devices</b>. Tap it, tap <b>Pair</b>, then <b>Allow</b> notifications. Without this, group messages land in the sender's own chat.").arg(backend.computerName)
                                   + "<br>" + (sheet.groupsWaitSeconds < 120
                                        ? qsTr("Be patient: it can take a minute or two to show up.")
                                        : qsTr("Still not there? Close and reopen Settings › Bluetooth on the iPhone."))
                                   + (sheet.groupsWaitSeconds > 0 ? " " + qsTr("Waiting %1").arg(sheet.clock(sheet.groupsWaitSeconds)) : "")
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        visible: sheet.allDone
                        implicitHeight: doneLabel.implicitHeight + 18
                        radius: theme.smallRadius
                        color: theme.surface
                        border.color: theme.success
                        border.width: 1

                        Label {
                            id: doneLabel
                            anchors.fill: parent
                            anchors.margins: 9
                            wrapMode: Text.WordWrap
                            text: qsTr("All set. Blue keeps the connection going on its own from now on.")
                            font.pixelSize: 12
                            color: theme.textPrimary
                        }
                    }
                }
            }

            // Contact sync status line (shown inside Setup sheet during/after sync)
            Label {
                Layout.fillWidth: true
                visible: backend.syncingContacts || backend.contactsSyncStatus.length > 0
                text: backend.syncingContacts ? qsTr("Syncing contacts from iPhone…") : backend.contactsSyncStatus
                elide: Text.ElideRight
                font.pixelSize: 11
                color: backend.syncingContacts ? theme.accent : theme.textSecondary
            }

            // Bottom bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ColumnLayout {
                    spacing: 0

                    CheckBox {
                        text: qsTr("Desktop notifications")
                        checked: backend.notificationsEnabled
                        font.pixelSize: 12
                        topPadding: 2
                        bottomPadding: 2
                        onToggled: backend.notificationsEnabled = checked
                        // Clickable like every other control: hand over box and label.
                        MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.PointingHandCursor }
                    }

                    CheckBox {
                        text: qsTr("Play iPhone audio on this computer")
                        checked: backend.phoneAudioHere
                        font.pixelSize: 12
                        topPadding: 2
                        bottomPadding: 2
                        onToggled: backend.phoneAudioHere = checked
                        MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.PointingHandCursor }
                    }
                }

                Item { Layout.fillWidth: true }

                ActionButton {
                    text: backend.syncingContacts ? qsTr("Syncing…") : qsTr("Sync contacts")
                    iconName: "refresh"
                    spinning: backend.syncingContacts
                    enabled: backend.pbapConnected && !backend.syncingContacts
                    onClicked: backend.syncContacts()
                }

                ActionButton {
                    text: qsTr("Forget phone")
                    visible: backend.targetAddress.length > 0
                    danger: true
                    onClicked: backend.forgetDevice()
                }

                ActionButton {
                    text: qsTr("Done")
                    primary: true
                    onClicked: sheet.closed()
                }
            }
        }
    }
}
