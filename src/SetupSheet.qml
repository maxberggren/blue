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
    onOpenChanged: if (open) refreshProblems()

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
        height: Math.min(parent.height - 24, sheet.problems.length > 0 ? 760 : 590)
        radius: theme.radius
        color: theme.elevated
        border.color: theme.border
        border.width: 1
        scale: sheet.open ? 1.0 : 0.96

        Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent }

        ColumnLayout {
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
                    text: qsTr("iPhone & Bluetooth Setup")
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: theme.textPrimary
                }

                IconButton {
                    iconName: "close"
                    onClicked: sheet.closed()
                }
            }

            // Crisp 3x2 grid of Bluetooth/iOS profile pills (zero orphan rows)
            GridLayout {
                Layout.fillWidth: true
                columns: 3
                columnSpacing: 8
                rowSpacing: 8

                Repeater {
                    model: [
                        { label: qsTr("Bluetooth"), ok: backend.bluetoothAvailable && backend.adapterPowered },
                        { label: qsTr("OBEX"), ok: backend.obexAvailable },
                        { label: qsTr("Classic"), ok: backend.classicConnected },
                        { label: qsTr("Messages (MAP)"), ok: backend.mapConnected },
                        { label: qsTr("Contacts (PBAP)"), ok: backend.pbapConnected },
                        { label: qsTr("Groups (ANCS)"), ok: backend.ancsConnected }
                    ]

                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: 28
                        radius: theme.smallRadius
                        color: theme.surface
                        border.color: modelData.ok ? theme.border : theme.borderSubtle
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 7

                            Rectangle {
                                width: 7
                                height: 7
                                radius: 3.5
                                color: modelData.ok ? theme.success : theme.textMuted
                            }

                            Label {
                                Layout.fillWidth: true
                                text: modelData.label
                                elide: Text.ElideRight
                                font.pixelSize: 11
                                font.weight: modelData.ok ? Font.Medium : Font.Normal
                                color: modelData.ok ? theme.textPrimary : theme.textSecondary
                            }
                        }
                    }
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

            // iPhone checklist
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: guideCol.implicitHeight + 18
                radius: theme.smallRadius
                color: theme.surface
                border.color: theme.borderSubtle
                border.width: 1

                ColumnLayout {
                    id: guideCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4

                    Label {
                        text: qsTr("On your iPhone")
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: theme.textPrimary
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("1. Open Settings → Bluetooth on your iPhone, then click Connect below.\n2. Tap (i) next to this computer under My Devices.\n3. Enable Show Notifications and Sync Contacts (All Contacts).")
                        font.pixelSize: 12
                        color: theme.textSecondary
                    }
                }
            }

            // Device list header
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Bluetooth Devices")
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.4
                    color: theme.textSecondary
                }

                ActionButton {
                    text: backend.scanning ? qsTr("Stop scan") : qsTr("Scan")
                    iconName: "bluetooth"
                    buttonHeight: 28
                    onClicked: backend.toggleScanning()
                }

                ActionButton {
                    text: qsTr("Refresh")
                    iconName: "refresh"
                    buttonHeight: 28
                    onClicked: backend.refreshDevices()
                }
            }

            FilterInput {
                Layout.fillWidth: true
                placeholderText: qsTr("Filter devices (e.g. iPhone)…")
                text: backend.deviceSearchQuery
                onTextChanged: backend.deviceSearchQuery = text
            }

            // Bluetooth devices list
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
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
                        height: 54
                        radius: theme.smallRadius
                        color: isSelected ? theme.selection : theme.surface
                        border.color: isSelected ? theme.accent : theme.borderSubtle
                        border.width: 1

                        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 10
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
                                spacing: 2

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
                                    text: qsTr("%1 · %2").arg(address).arg(
                                              connected ? qsTr("Connected")
                                            : paired ? qsTr("Paired")
                                            : qsTr("Not paired"))
                                    elide: Text.ElideRight
                                    font.pixelSize: 11
                                    font.family: theme.monoFontFamily
                                    color: theme.textMuted
                                }
                            }

                            ActionButton {
                                text: isSelected ? qsTr("Reconnect") : qsTr("Connect")
                                primary: !isSelected && isApple
                                buttonHeight: 32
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
                        text: qsTr("No Bluetooth devices found. Click Scan to discover your iPhone.")
                        color: theme.textMuted
                        font.pixelSize: 12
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

                CheckBox {
                    text: qsTr("Desktop notifications")
                    checked: backend.notificationsEnabled
                    font.pixelSize: 12
                    onToggled: backend.notificationsEnabled = checked
                    // Clickable like every other control: hand over box and label.
                    MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.PointingHandCursor }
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
