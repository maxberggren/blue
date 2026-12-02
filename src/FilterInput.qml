import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property alias text: input.text
    property string placeholderText: ""
    property alias inputItem: input
    readonly property bool inputActiveFocus: input.activeFocus

    signal accepted()
    signal downPressed()
    signal upPressed()

    function forceInputFocus() {
        input.forceActiveFocus()
    }

    implicitHeight: 36

    Rectangle {
        anchors.fill: parent
        radius: theme.smallRadius
        color: theme.surface
        border.color: input.activeFocus ? theme.accent : theme.borderSubtle
        border.width: 1

        Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

        // The whole box (icon and padding too) is the text field: text cursor,
        // and a click anywhere puts the caret in it.
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.IBeamCursor
            onPressed: function(mouse) {
                input.forceActiveFocus()
                mouse.accepted = false
            }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 6
            spacing: 8

            Image {
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                fillMode: Image.PreserveAspectFit
                sourceSize.width: 28
                sourceSize.height: 28
                smooth: true
                source: "image://icon/search/" + theme.hex(input.activeFocus ? theme.accent : theme.textMuted)
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                MouseArea {
                    anchors.fill: parent
                    z: 10
                    acceptedButtons: Qt.NoButton
                    cursorShape: Qt.IBeamCursor
                }

                TextInput {
                    id: input
                    anchors.fill: parent
                    verticalAlignment: TextInput.AlignVCenter
                    color: theme.textPrimary
                    selectionColor: theme.accent
                    selectedTextColor: theme.accentForeground
                    font.family: theme.fontFamily
                    font.pixelSize: 13
                    clip: true
                    onAccepted: root.accepted()
                    Keys.onDownPressed: root.downPressed()
                    Keys.onUpPressed: root.upPressed()
                }

                Label {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: input.text.length === 0
                    text: root.placeholderText
                    elide: Text.ElideRight
                    color: theme.textMuted
                    font.family: theme.fontFamily
                    font.pixelSize: 13
                }
            }

            IconButton {
                visible: input.text.length > 0
                implicitWidth: 24
                implicitHeight: 24
                iconName: "close"
                iconSize: 13
                iconColor: theme.textMuted
                onClicked: {
                    input.text = ""
                    input.forceActiveFocus()
                }
            }
        }
    }
}
