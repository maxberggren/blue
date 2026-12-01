import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: sheet
    signal closed()

    Rectangle {
        anchors.fill: parent
        color: "#b8000000"

        MouseArea {
            anchors.fill: parent
            onClicked: sheet.closed()
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 600)
        height: Math.min(parent.height - 48, 560)
        radius: theme.radius
        color: "#15151a"
        border.color: "#2b2b36"
        border.width: 1

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 14

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("iPhone & Bluetooth Setup")
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    color: "#f5f5f7"
                }

                ToolButton {
                    text: "×"
                    onClicked: sheet.closed()
                }
            }

            // Live link status pills
            Flow {
                Layout.fillWidth: true
                spacing: 8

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
                        implicitWidth: pillRow.implicitWidth + 16
                        implicitHeight: 26
                        radius: Math.min(4, theme.radius)
                        color: modelData.ok ? "#142a1d" : "#22222b"
                        border.color: modelData.ok ? "#2e6f44" : "#323240"
                        border.width: 1

                        RowLayout {
                            id: pillRow
                            anchors.centerIn: parent
                            spacing: 6

                            Rectangle {
                                width: 7
                                height: 7
                                radius: 3.5
                                color: modelData.ok ? "#30D158" : "#6e6e7a"
                            }

                            Label {
                                text: modelData.label
                                font.pixelSize: 11
                                color: modelData.ok ? "#b8f5cb" : "#a0a0ae"
                            }
                        }
                    }
                }
            }

            // Live passkey confirmation prompt when pairing an iPhone
            Rectangle {
                Layout.fillWidth: true
                visible: backend.pairingPasskey.length > 0
                implicitHeight: pairRow.implicitHeight + 20
                radius: Math.min(4, theme.radius)
                color: "#1b2433"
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
                            color: "#f5f5f7"
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Verify code %1 matches your iPhone").arg(backend.pairingPasskey)
                            font.pixelSize: 14
                            font.family: "monospace"
                            font.weight: Font.Bold
                            color: theme.accent
                        }
                    }

                    Button {
                        text: qsTr("Cancel")
                        flat: true
                        onClicked: backend.confirmPairing(false)
                    }

                    Button {
                        text: qsTr("Confirm")
                        implicitHeight: 34
                        leftPadding: 14
                        rightPadding: 14
                        contentItem: Label {
                            text: parent.text
                            color: theme.accentForeground
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: Math.min(4, theme.radius)
                            color: theme.accent
                        }
                        onClicked: backend.confirmPairing(true)
                    }
                }
            }

            // iPhone settings checklist
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: guideCol.implicitHeight + 18
                radius: Math.min(4, theme.radius)
                color: "#1b1b23"
                border.color: "#2b2b36"

                ColumnLayout {
                    id: guideCol
                    anchors.fill: parent
                    anchors.margins: 9
                    spacing: 4

                    Label {
                        text: qsTr("On your iPhone")
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: "#f5f5f7"
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("1. Pair or connect your iPhone below (click Connect to initiate pairing from Linux).\n2. On iPhone open Settings → Bluetooth → (i) next to this computer.\n3. Turn on Show Notifications and Sync Contacts.")
                        font.pixelSize: 12
                        color: "#a8a8b6"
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
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: "#dcdce6"
                }

                Button {
                    text: backend.scanning ? qsTr("Stop scan") : qsTr("Scan")
                    flat: true
                    Material.roundedScale: Math.min(4, theme.radius)
                    onClicked: backend.toggleScanning()
                }

                Button {
                    text: qsTr("Refresh")
                    flat: true
                    Material.roundedScale: Math.min(4, theme.radius)
                    onClicked: backend.refreshDevices()
                }
            }

            // Filter discovered Bluetooth devices
            Item {
                Layout.fillWidth: true
                implicitHeight: 34

                Rectangle {
                    anchors.fill: parent
                    radius: Math.min(4, theme.radius)
                    color: "#1c1c22"
                    border.color: deviceFilter.activeFocus ? theme.accent : "#292933"
                    border.width: 1
                }

                TextInput {
                    id: deviceFilter
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    color: "#f5f5f7"
                    selectionColor: theme.accent
                    selectedTextColor: theme.accentForeground
                    font.pixelSize: 13
                    clip: true
                    text: backend.deviceSearchQuery
                    onTextChanged: backend.deviceSearchQuery = text

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: deviceFilter.text.length === 0
                        text: qsTr("Filter devices (e.g. iPhone)…")
                        color: "#72727e"
                        font.pixelSize: 12
                    }
                }
            }

            // Bluetooth devices list
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Math.min(4, theme.radius)
                color: "#101014"
                border.color: "#252530"

                ListView {
                    id: devList
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    model: backend.devices
                    spacing: 4

                    delegate: Rectangle {
                        required property string address
                        required property string name
                        required property bool paired
                        required property bool connected
                        required property bool isSelected

                        width: devList.width
                        height: 54
                        radius: Math.min(4, theme.radius)
                        color: isSelected ? "#202330" : "#16161c"
                        border.color: isSelected ? theme.accent : "#23232e"
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 10
                            spacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: name
                                    elide: Text.ElideRight
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    color: "#f5f5f7"
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("%1 · %2").arg(address).arg(
                                              connected ? qsTr("Connected")
                                            : paired ? qsTr("Paired")
                                            : qsTr("Not paired"))
                                    elide: Text.ElideRight
                                    font.pixelSize: 11
                                    color: "#888896"
                                }
                            }

                            Button {
                                Layout.fillWidth: false
                                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                                implicitHeight: 34
                                leftPadding: 14
                                rightPadding: 14
                                text: isSelected ? qsTr("Reconnect") : qsTr("Use iPhone")
                                contentItem: Label {
                                    text: parent.text
                                    color: isSelected ? "#e6e6f0" : theme.accentForeground
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                                background: Rectangle {
                                    radius: Math.min(4, theme.radius)
                                    color: isSelected ? "#262632" : theme.accent
                                    border.color: isSelected ? "#3a3a4a" : "transparent"
                                }
                                onClicked: backend.chooseDevice(address, name)
                            }
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: devList.count === 0
                        text: qsTr("No Bluetooth devices found. Click Scan to discover your iPhone.")
                        color: "#7f7f8c"
                        font.pixelSize: 12
                    }
                }
            }

            // Bottom controls
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                CheckBox {
                    text: qsTr("Desktop notifications")
                    checked: backend.notificationsEnabled
                    onToggled: backend.notificationsEnabled = checked
                }

                Item { Layout.fillWidth: true }

                Button {
                    text: qsTr("Sync contacts")
                    enabled: backend.pbapConnected
                    Material.roundedScale: Math.min(4, theme.radius)
                    onClicked: backend.syncContacts()
                }

                Button {
                    text: qsTr("Forget phone")
                    visible: backend.targetAddress.length > 0
                    flat: true
                    Material.roundedScale: Math.min(4, theme.radius)
                    onClicked: backend.forgetDevice()
                }

                Button {
                    text: qsTr("Done")
                    implicitHeight: 34
                    leftPadding: 16
                    rightPadding: 16
                    contentItem: Label {
                        text: parent.text
                        color: theme.accentForeground
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: Math.min(4, theme.radius)
                        color: theme.accent
                    }
                    onClicked: sheet.closed()
                }
            }
        }
    }
}
