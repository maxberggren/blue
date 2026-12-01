import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property string text: ""
    property string iconName: ""
    property bool primary: false
    property bool subtle: false
    property bool danger: false
    property bool spinning: false
    property int buttonHeight: 34

    signal clicked()

    implicitHeight: buttonHeight
    implicitWidth: row.implicitWidth + (iconName.length > 0 ? 24 : 28)

    readonly property bool hovered: enabled && area.containsMouse
    readonly property bool pressed: enabled && area.pressed

    readonly property color bgColor: {
        if (!enabled) return theme.surface
        if (primary) return pressed ? Qt.darker(theme.accent, 1.12) : (hovered ? Qt.lighter(theme.accent, 1.07) : theme.accent)
        if (danger) return hovered ? theme.danger : "transparent"
        if (subtle) return pressed ? theme.selection : (hovered ? theme.surfaceHover : "transparent")
        return pressed ? theme.selection : (hovered ? theme.surfaceHover : theme.surface)
    }

    readonly property color fgColor: {
        if (!enabled) return theme.textMuted
        if (primary) return theme.accentForeground
        if (danger) return hovered ? "#ffffff" : theme.danger
        return theme.textPrimary
    }

    readonly property color borderColor: {
        if (primary || subtle) return "transparent"
        if (danger) return hovered ? theme.danger : theme.border
        return hovered ? theme.border : theme.borderSubtle
    }

    Rectangle {
        anchors.fill: parent
        radius: theme.smallRadius
        color: root.bgColor
        border.color: root.borderColor
        border.width: (root.primary || root.subtle) ? 0 : 1
        scale: root.pressed ? 0.97 : 1.0

        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
        Behavior on border.color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: 100; easing.type: Easing.OutCubic } }

        RowLayout {
            id: row
            anchors.centerIn: parent
            spacing: 6

            Image {
                visible: root.iconName.length > 0
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                fillMode: Image.PreserveAspectFit
                sourceSize.width: 28
                sourceSize.height: 28
                smooth: true
                source: root.iconName.length > 0
                        ? "image://icon/" + root.iconName + "/" + theme.hex(root.fgColor)
                        : ""

                RotationAnimator on rotation {
                    running: root.spinning && root.visible
                    from: 0
                    to: 360
                    duration: 900
                    loops: Animation.Infinite
                }
            }

            Label {
                visible: root.text.length > 0
                text: root.text
                color: root.fgColor
                font.family: theme.fontFamily
                font.pixelSize: 12
                font.weight: root.primary ? Font.DemiBold : Font.Medium
            }
        }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        enabled: root.enabled
        hoverEnabled: true
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.clicked()
    }
}
