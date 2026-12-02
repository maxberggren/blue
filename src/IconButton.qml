import QtQuick
import QtQuick.Controls

Item {
    id: root
    property string iconName: ""
    property string iconColor: theme.textSecondary
    property string hoverIconColor: theme.textPrimary
    property string tooltip: ""
    property int iconSize: 16
    property bool active: false
    property bool spinning: false

    signal clicked()

    implicitWidth: 32
    implicitHeight: 32

    readonly property bool hovered: area.containsMouse
    readonly property bool pressed: area.pressed

    Rectangle {
        anchors.fill: parent
        radius: theme.smallRadius
        color: root.active ? theme.accentSubtle
             : root.pressed ? theme.selection
             : root.hovered ? theme.surfaceHover
             : "transparent"

        // Fade only for the pointer; state changes (e.g. switching to an
        // unpinned conversation) show their final look straight away.
        Behavior on color { enabled: root.hovered || root.pressed; ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
    }

    Image {
        id: glyph
        anchors.centerIn: parent
        width: root.iconSize
        height: root.iconSize
        sourceSize.width: root.iconSize * 2
        sourceSize.height: root.iconSize * 2
        smooth: true
        source: root.iconName.length > 0
                ? "image://icon/" + root.iconName + "/" + theme.hex(root.active ? theme.accent : (root.hovered ? root.hoverIconColor : root.iconColor))
                : ""
        scale: root.pressed ? 0.90 : 1.0

        Behavior on scale { NumberAnimation { duration: 100; easing.type: Easing.OutCubic } }

        RotationAnimator on rotation {
            running: root.spinning && root.visible
            from: 0
            to: 360
            duration: 900
            loops: Animation.Infinite
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
