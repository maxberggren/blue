import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: overlay
    signal closed()

    Rectangle {
        anchors.fill: parent
        color: "#b8000000"

        MouseArea {
            anchors.fill: parent
            onClicked: overlay.closed()
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 460)
        implicitHeight: col.implicitHeight + 40
        radius: theme.radius
        color: "#15151a"
        border.color: "#2b2b36"
        border.width: 1

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: col
            anchors.fill: parent
            anchors.margins: 20
            spacing: 10

            RowLayout {
                Layout.fillWidth: true

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Keyboard Shortcuts")
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: "#f5f5f7"
                }

                ToolButton {
                    text: "×"
                    onClicked: overlay.closed()
                }
            }

            Repeater {
                model: [
                    { key: "Enter", desc: qsTr("Send message") },
                    { key: "Shift+Enter", desc: qsTr("Insert new line") },
                    { key: "Ctrl+N / N", desc: qsTr("New conversation") },
                    { key: "Ctrl+K / /", desc: qsTr("Search conversations") },
                    { key: "Ctrl+Up / K", desc: qsTr("Previous conversation") },
                    { key: "Ctrl+Down / J", desc: qsTr("Next conversation") },
                    { key: "Ctrl+S / S", desc: qsTr("iPhone & Bluetooth setup") },
                    { key: "Ctrl+R", desc: qsTr("Sync inbox & contacts") },
                    { key: "Ctrl+Shift+P", desc: qsTr("Pin or unpin conversation") },
                    { key: "? / F1", desc: qsTr("Show shortcuts") },
                    { key: "Esc", desc: qsTr("Close overlay") },
                    { key: "Ctrl+Q / Q", desc: qsTr("Quit") }
                ]

                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        implicitWidth: 112
                        implicitHeight: 24
                        radius: Math.min(4, theme.radius)
                        color: "#1f1f28"
                        border.color: "#323240"

                        Label {
                            anchors.centerIn: parent
                            text: modelData.key
                            font.pixelSize: 11
                            font.family: "monospace"
                            color: "#e6e6f0"
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: modelData.desc
                        font.pixelSize: 13
                        color: "#c8c8d4"
                    }
                }
            }
        }
    }
}
