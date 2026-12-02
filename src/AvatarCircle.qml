import QtQuick
import QtQuick.Controls

Item {
    id: root
    property string avatarKey: ""
    property string initials: ""
    property int size: 36
    property bool editable: false
    // Lists load avatars in the background; a single avatar that changes with
    // the selection (the header) loads in place so it never shows up empty.
    property bool loadAsync: true

    signal clicked()

    implicitWidth: size
    implicitHeight: size
    width: size
    height: size

    readonly property bool hasCustom: {
        const _v = backend.avatarVersion
        return avatarKey.length > 0 && backend.hasCustomAvatar(avatarKey)
    }

    Image {
        anchors.fill: parent
        source: {
            const _v = backend.avatarVersion
            return root.avatarKey.length > 0 ? backend.avatarUrl(root.avatarKey) : ""
        }
        sourceSize.width: root.size * 2
        sourceSize.height: root.size * 2
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: root.loadAsync
        cache: true
    }

    // Crisp white initials with soft shadow on generated frozen-smoke avatars
    // (hidden when the user has uploaded a custom photo).
    Label {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 1
        visible: !root.hasCustom && root.initials.length > 0
        text: root.initials
        color: "#66000000"
        font.family: theme.fontFamily
        font.pixelSize: Math.max(10, Math.round(root.size * 0.36))
        font.weight: Font.DemiBold
    }

    Label {
        anchors.centerIn: parent
        visible: !root.hasCustom && root.initials.length > 0
        text: root.initials
        color: "#f7f7fa"
        font.family: theme.fontFamily
        font.pixelSize: Math.max(10, Math.round(root.size * 0.36))
        font.weight: Font.DemiBold
    }

    // Subtle edit scrim on hover — lazily instantiated only when editable
    Loader {
        anchors.fill: parent
        active: root.editable
        sourceComponent: Item {
            Rectangle {
                anchors.fill: parent
                radius: root.size / 2
                color: "#88000000"
                opacity: editArea.containsMouse ? 1.0 : 0.0
                Behavior on opacity { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

                Image {
                    anchors.centerIn: parent
                    width: Math.round(root.size * 0.44)
                    height: Math.round(root.size * 0.44)
                    sourceSize.width: 32
                    sourceSize.height: 32
                    smooth: true
                    source: "image://icon/camera/ffffff"
                }
            }

            MouseArea {
                id: editArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.clicked()
            }
        }
    }
}
