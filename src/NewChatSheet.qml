import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: sheet
    property bool open: false
    signal closed()
    signal conversationOpened()

    opacity: open ? 1.0 : 0.0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

    onOpenChanged: {
        if (open) {
            recipientInput.text = ""
            backend.contactSearchQuery = ""
            contactList.currentIndex = 0
            recipientInput.forceInputFocus()
        }
    }

    function activateSelectedOrInput() {
        if (recipientInput.text.indexOf(",") < 0 && contactList.count > 0 && contactList.currentIndex >= 0 &&
            contactList.currentItem) {
            const item = contactList.currentItem
            if (backend.startConversation(item.normalized, item.displayName).length > 0) {
                sheet.conversationOpened()
                return
            }
        }
        if (backend.startConversation(recipientInput.text).length > 0)
            sheet.conversationOpened()
    }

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
        width: Math.min(parent.width - 48, 480)
        height: Math.min(parent.height - 48, 470)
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
            spacing: 12

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("New Conversation")
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: theme.textPrimary
                }

                IconButton {
                    iconName: "close"
                    onClicked: sheet.closed()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                FilterInput {
                    id: recipientInput
                    Layout.fillWidth: true
                    placeholderText: qsTr("Phone, Apple ID, or comma-separated group")
                    onTextChanged: {
                        const parts = text.split(",")
                        backend.contactSearchQuery = parts[parts.length - 1].trim()
                        contactList.currentIndex = 0
                    }
                    onAccepted: sheet.activateSelectedOrInput()
                    onDownPressed: {
                        if (contactList.count > 0)
                            contactList.currentIndex = Math.min(contactList.count - 1, contactList.currentIndex + 1)
                    }
                    onUpPressed: {
                        if (contactList.count > 0)
                            contactList.currentIndex = Math.max(0, contactList.currentIndex - 1)
                    }
                }

                ActionButton {
                    text: qsTr("Start")
                    primary: true
                    buttonHeight: 36
                    enabled: recipientInput.text.trim().length > 0
                    onClicked: {
                        if (backend.startConversation(recipientInput.text).length > 0)
                            sheet.conversationOpened()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: theme.smallRadius
                color: theme.sidebar
                border.color: theme.borderSubtle
                border.width: 1

                ListView {
                    id: contactList
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    model: backend.contacts
                    spacing: 3
                    highlightFollowsCurrentItem: true
                    ScrollBar.vertical: ThinScrollBar {}

                    delegate: Rectangle {
                        required property int index
                        required property string displayName
                        required property string address
                        required property string normalized
                        required property string label
                        required property string initials

                        readonly property bool highlighted: ListView.isCurrentItem || cMouse.containsMouse
                        width: contactList.width
                        height: 50
                        radius: theme.smallRadius
                        color: highlighted ? theme.selection : theme.surface

                        Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            Rectangle {
                                width: 32
                                height: 32
                                radius: 16
                                color: ListView.isCurrentItem ? theme.accent : theme.elevated

                                Label {
                                    anchors.centerIn: parent
                                    text: initials
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    color: ListView.isCurrentItem ? theme.accentForeground : theme.textPrimary
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1

                                Label {
                                    Layout.fillWidth: true
                                    text: displayName
                                    elide: Text.ElideRight
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    color: theme.textPrimary
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: label.length > 0 ? qsTr("%1 · %2").arg(address).arg(label) : address
                                    elide: Text.ElideRight
                                    font.pixelSize: 11
                                    color: theme.textSecondary
                                }
                            }
                        }

                        MouseArea {
                            id: cMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onEntered: contactList.currentIndex = index
                            onClicked: {
                                if (recipientInput.text.indexOf(",") >= 0) {
                                    const parts = recipientInput.text.split(",")
                                    parts[parts.length - 1] = " " + normalized
                                    recipientInput.text = parts.join(",").replace(/^\s+/, "") + ", "
                                    recipientInput.forceInputFocus()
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
                        color: theme.textMuted
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
