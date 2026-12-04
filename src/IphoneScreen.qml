import QtQuick

// A slice of iPhone Messages (393 pt wide, like an iPhone 15/16): the
// conversation header, an incoming message for context, and what you are
// about to send, drawn the way the iPhone would draw it. Given more height
// than it needs, the messages sit at the bottom like in Messages.
Rectangle {
    id: screen
    property string text: ""
    property string contact: "Caroline"
    property string incoming: ""
    property bool dark: false
    property bool showChrome: true

    width: 393
    implicitHeight: header.height + messages.implicitHeight + 14
    height: implicitHeight
    color: dark ? "#000000" : "#FFFFFF"

    readonly property color headerInk: dark ? "#FFFFFF" : "#000000"
    readonly property color subtle: "#8E8E93"
    readonly property string family: probe.iosFamily

    IphoneBubble { id: probe; visible: false }

    // Status bar + conversation header
    Item {
        id: header
        visible: screen.showChrome
        width: parent.width
        height: visible ? 118 : 0
        z: 1

        Rectangle { anchors.fill: parent; color: screen.dark ? "#161618" : "#F9F9F9" }

        Text {
            x: 46; y: 16
            text: "9:41"
            font.family: screen.family
            font.pixelSize: 17
            font.weight: Font.DemiBold
            color: screen.headerInk
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 34
            y: 21
            spacing: 5
            Row {
                spacing: 2
                anchors.bottom: parent.bottom
                Repeater {
                    model: 4
                    Rectangle {
                        required property int index
                        width: 3; height: 4 + index * 2.5; radius: 1
                        anchors.bottom: parent.bottom
                        color: screen.headerInk
                    }
                }
            }
            Rectangle {
                width: 25; height: 12; radius: 3.5
                color: "transparent"; border.width: 1; border.color: screen.subtle
                Rectangle { x: 2; y: 2; width: 19; height: 8; radius: 2; color: screen.headerInk }
            }
        }

        Text {
            x: 14; y: 54
            text: "‹"
            font.pixelSize: 40
            color: "#0B84FE"
        }

        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 52
            spacing: 3
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 44; height: 44; radius: 22
                gradient: Gradient {
                    GradientStop { position: 0; color: "#A5ABB8" }
                    GradientStop { position: 1; color: "#858994" }
                }
                Text {
                    anchors.centerIn: parent
                    text: {
                        const parts = screen.contact.trim().split(/\s+/)
                        let s = ""
                        for (let i = 0; i < parts.length && s.length < 2; ++i)
                            if (parts[i].length > 0) s += parts[i][0].toUpperCase()
                        return s
                    }
                    font.family: screen.family
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    color: "#FFFFFF"
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: screen.contact + " ›"
                font.family: screen.family
                font.pixelSize: 11
                color: screen.headerInk
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width; height: 0.5
            color: screen.dark ? "#2C2C2E" : "#D1D1D6"
        }
    }

    Column {
        id: messages
        width: parent.width
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        spacing: 0

        Text {
            visible: screen.showChrome
            anchors.horizontalCenter: parent.horizontalCenter
            text: "iMessage\nToday 9:41"
            horizontalAlignment: Text.AlignHCenter
            font.family: screen.family
            font.pixelSize: 11
            color: screen.subtle
            topPadding: 12
            bottomPadding: 10
        }

        Item {
            visible: screen.incoming.length > 0
            width: parent.width
            height: visible ? incomingBubble.height + 8 : 0
            IphoneBubble {
                id: incomingBubble
                x: 20
                text: screen.incoming
                sent: false
                dark: screen.dark
            }
        }

        Item {
            width: parent.width
            height: sentBubble.height
            IphoneBubble {
                id: sentBubble
                anchors.right: parent.right
                anchors.rightMargin: 20
                text: screen.text
                sent: true
                dark: screen.dark
            }
        }

        Text {
            visible: screen.showChrome
            anchors.right: parent.right
            anchors.rightMargin: 22
            text: "Delivered"
            font.family: screen.family
            font.pixelSize: 11
            font.weight: Font.Medium
            color: screen.subtle
            topPadding: 3
        }
    }
}
