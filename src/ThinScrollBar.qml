import QtQuick
import QtQuick.Controls

ScrollBar {
    id: control
    policy: ScrollBar.AsNeeded
    hoverEnabled: true

    contentItem: Rectangle {
        implicitWidth: control.hovered || control.pressed ? 6 : 4
        implicitHeight: 32
        radius: implicitWidth / 2
        color: control.pressed ? theme.accent
             : control.hovered ? theme.textSecondary
             : theme.border
        opacity: control.active || control.hovered ? 0.85 : 0.0

        Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
        Behavior on implicitWidth { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
    }

    background: Item {}
}
