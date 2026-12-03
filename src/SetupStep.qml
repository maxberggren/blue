import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One step of the guided setup: a numbered badge that turns into a check when the
// iPhone has done its part, a one-line status, and details shown only while it's
// the step to work on.
Item {
    id: step
    property int number: 1
    property string title: ""
    property string summary: ""
    property bool done: false
    property bool current: false
    property bool optional: false
    property bool attention: false   // something here needs fixing
    property bool waiting: false     // waiting for the iPhone: show a soft pulse
    default property alias details: detailCol.data

    Layout.fillWidth: true
    implicitHeight: row.implicitHeight

    RowLayout {
        id: row
        width: parent.width
        spacing: 12

        Rectangle {
            id: badge
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            radius: 12
            color: step.done ? theme.success
                 : step.current ? (step.attention ? theme.warning : theme.accent)
                 : "transparent"
            border.width: step.done || step.current ? 0 : 1
            border.color: theme.border
            Behavior on color { ColorAnimation { duration: 220; easing.type: Easing.OutCubic } }

            Label {
                anchors.centerIn: parent
                text: step.done ? "✓" : step.attention && step.current ? "!" : step.number
                font.pixelSize: 12
                font.weight: Font.Bold
                color: step.done ? "#ffffff" : step.current ? theme.accentForeground : theme.textMuted
            }

            SequentialAnimation on opacity {
                running: step.current && step.waiting && !step.attention
                loops: Animation.Infinite
                NumberAnimation { to: 0.45; duration: 800; easing.type: Easing.InOutSine }
                NumberAnimation { to: 1.0; duration: 800; easing.type: Easing.InOutSine }
                onRunningChanged: if (!running) badge.opacity = 1.0
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: step.title
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    color: step.done || step.current ? theme.textPrimary : theme.textMuted
                }

                Label {
                    visible: step.optional && !step.done
                    text: qsTr("Optional")
                    font.pixelSize: 10
                    color: theme.textMuted
                }

                Item { Layout.fillWidth: true }
            }

            Label {
                Layout.fillWidth: true
                // Steps not reached yet stay quiet: one thing to read at a time.
                visible: text.length > 0 && (step.done || step.current)
                text: step.summary
                wrapMode: Text.WordWrap
                textFormat: Text.StyledText
                font.pixelSize: 12
                lineHeight: 1.15
                color: step.attention && step.current ? theme.textPrimary : theme.textSecondary
            }

            ColumnLayout {
                id: detailCol
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 8
                visible: step.current && children.length > 0
            }
        }
    }
}
