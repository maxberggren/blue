import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: overlay
    property bool open: false
    signal closed()

    opacity: open ? 1.0 : 0.0
    visible: opacity > 0.01
    Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

    Rectangle {
        anchors.fill: parent
        color: theme.isLight ? "#66000000" : "#b0000000"

        MouseArea {
            anchors.fill: parent
            onClicked: overlay.closed()
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 24, 460)
        implicitHeight: Math.min(parent.height - 24, col.implicitHeight + 40)
        clip: true
        radius: theme.radius
        color: theme.elevated
        border.color: theme.border
        border.width: 1
        scale: overlay.open ? 1.0 : 0.96

        Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: col
            anchors.fill: parent
            anchors.margins: 20
            spacing: 14

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Keyboard Shortcuts")
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: theme.textPrimary
                }

                IconButton {
                    iconName: "close"
                    onClicked: overlay.closed()
                }
            }

            Repeater {
                model: [
                    {
                        heading: qsTr("Messaging"),
                        items: [
                            { key: "Enter", desc: qsTr("Send message") },
                            { key: "Shift+Enter", desc: qsTr("Insert new line") },
                            { key: "Ctrl+E", desc: qsTr("Remix text: styles and big letters") },
                            { key: "I", desc: qsTr("Focus message input") },
                            { key: "Ctrl+N / N", desc: qsTr("New conversation") },
                            { key: "Ctrl+Shift+P", desc: qsTr("Pin or unpin conversation") },
                            { key: "Drag", desc: qsTr("Select text, across messages too") },
                            { key: "Ctrl+A", desc: qsTr("Select the whole conversation") },
                            { key: "Ctrl+C", desc: qsTr("Copy (with names and times)") }
                        ]
                    },
                    {
                        heading: qsTr("Navigation"),
                        items: [
                            { key: "Ctrl+K / /", desc: qsTr("Search conversations") },
                            { key: "Ctrl+Up / K", desc: qsTr("Previous conversation") },
                            { key: "Ctrl+Down / J", desc: qsTr("Next conversation") },
                            { key: "Esc", desc: qsTr("Close overlay") }
                        ]
                    },
                    {
                        heading: qsTr("App"),
                        items: [
                            { key: "Ctrl+S / S", desc: qsTr("iPhone & Bluetooth setup") },
                            { key: "Ctrl+B", desc: qsTr("Toggle compact sidebar") },
                            { key: "Ctrl++ / Ctrl+- / Ctrl+0", desc: qsTr("Zoom UI in, out, or reset") },
                            { key: "Ctrl+R", desc: qsTr("Sync inbox & contacts") },
                            { key: "? / F1", desc: qsTr("Show shortcuts") },
                            { key: "Ctrl+Q / Q", desc: qsTr("Quit") }
                        ]
                    }
                ]

                delegate: ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 6

                    Label {
                        text: modelData.heading.toUpperCase()
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.8
                        color: theme.textMuted
                    }

                    Repeater {
                        model: modelData.items

                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 12

                            Label {
                                Layout.fillWidth: true
                                text: modelData.desc
                                font.pixelSize: 13
                                color: theme.textPrimary
                            }

                            Rectangle {
                                implicitWidth: keyLbl.implicitWidth + 16
                                implicitHeight: 23
                                radius: theme.smallRadius
                                color: theme.surface
                                border.color: theme.border
                                border.width: 1

                                Label {
                                    id: keyLbl
                                    anchors.centerIn: parent
                                    text: modelData.key
                                    font.pixelSize: 11
                                    font.family: theme.monoFontFamily
                                    color: theme.textSecondary
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
