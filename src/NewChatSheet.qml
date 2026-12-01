import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: sheet
    signal closed()
    signal conversationOpened()

    onVisibleChanged: {
        if (visible) {
            recipientInput.text = ""
            backend.contactSearchQuery = ""
            recipientInput.forceActiveFocus()
        }
    }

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
        width: Math.min(parent.width - 48, 480)
        height: Math.min(parent.height - 48, 460)
        radius: theme.radius
        color: "#15151a"
        border.color: "#2b2b36"
        border.width: 1

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("New Conversation")
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    color: "#f5f5f7"
                }

                ToolButton {
                    text: "×"
                    onClicked: sheet.closed()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                TextField {
                    id: recipientInput
                    Layout.fillWidth: true
                    placeholderText: qsTr("Phone, Apple ID, or comma-separated group")
                    Material.roundedScale: Math.min(4, theme.radius)
                    onTextChanged: {
                        const parts = text.split(",")
                        backend.contactSearchQuery = parts[parts.length - 1].trim()
                    }
                    onAccepted: {
                        if (backend.startConversation(recipientInput.text).length > 0)
                            sheet.conversationOpened()
                    }
                }

                Button {
                    text: qsTr("Start")
                    highlighted: true
                    enabled: recipientInput.text.trim().length > 0
                    Material.roundedScale: Math.min(4, theme.radius)
                    onClicked: {
                        if (backend.startConversation(recipientInput.text).length > 0)
                            sheet.conversationOpened()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Math.min(4, theme.radius)
                color: "#101014"
                border.color: "#252530"

                ListView {
                    id: contactList
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    model: backend.contacts
                    spacing: 3

                    delegate: Rectangle {
                        required property string displayName
                        required property string address
                        required property string normalized
                        required property string label
                        required property string initials

                        width: contactList.width
                        height: 50
                        radius: Math.min(4, theme.radius)
                        color: cMouse.containsMouse ? "#1e1e28" : "#15151b"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            Rectangle {
                                width: 32
                                height: 32
                                radius: 16
                                color: "#262632"
                                Label {
                                    anchors.centerIn: parent
                                    text: initials
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    color: "#d6d6e0"
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1

                                Label {
                                    text: displayName
                                    elide: Text.ElideRight
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    color: "#f5f5f7"
                                }

                                Label {
                                    text: label.length > 0 ? qsTr("%1 · %2").arg(address).arg(label) : address
                                    elide: Text.ElideRight
                                    font.pixelSize: 11
                                    color: "#888896"
                                }
                            }
                        }

                        MouseArea {
                            id: cMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                if (recipientInput.text.indexOf(",") >= 0) {
                                    const parts = recipientInput.text.split(",")
                                    parts[parts.length - 1] = " " + normalized
                                    recipientInput.text = parts.join(",").replace(/^\s+/, "") + ", "
                                    recipientInput.forceActiveFocus()
                                } else if (backend.startConversation(normalized, displayName).length > 0) {
                                    sheet.conversationOpened()
                                }
                            }
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        visible: contactList.count === 0
                        text: qsTr("No synced contacts match. Enter a phone number or Apple ID email above and press Enter.")
                        color: "#7f7f8c"
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
