import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Remix: restyles the selected composer text with Unicode tricks that an
// iPhone shows as-is, with a live preview of how the message will look there.
// 1–0 apply an effect straight away; arrows + Enter, or a click, work too.
Popup {
    id: panel

    property Item target: null      // the composer TextEdit
    property int selStart: 0
    property int selEnd: 0
    property string source: ""      // the selected text
    property string contact: ""
    property string incoming: ""
    property int current: 0         // highlighted row: 0–9 effects, 10+ banners
    property real bottomAnchor: 0   // the panel's bottom edge sits just above this
    y: Math.max(8, bottomAnchor - height - 8)

    property var effects: []
    property var banners: []
    property var bannerTexts: []    // each banner style rendered, made once per opening
    property var bannerSamples: []  // the first letter in each style, for the chips
    readonly property int count: effects.length + banners.length
    readonly property bool compact: parent ? parent.height < 720 : false
    readonly property int rowHeight: compact ? 27 : 32
    readonly property string currentText: panel.visible ? panel.messageFor(panel.current) : ""

    signal applied(string text)
    signal sendRequested()

    // Lives in the window overlay, outside the zoomed content.
    scale: backend.uiZoom
    transformOrigin: Popup.BottomLeft
    padding: 0
    margins: 8
    modal: false
    // Dims the chat behind, so the panel never reads as cutting a bubble in half.
    dim: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    // Leaves the Send button uncovered.
    width: Math.min(740, parent ? parent.width - x - 130 : 740)
    height: Math.min(menuCol.implicitHeight + 24, parent ? parent.height - 16 : 520)

    function openFor(item, start, end, anchorX, anchorY) {
        target = item
        selStart = start
        selEnd = end
        source = item.getText(start, end)
        effects = backend.textEffects(source)
        incoming = backend.lastIncomingText()
        banners = backend.bannerStyles()
        const texts = [], samples = []
        const firstLetter = (source.match(/\p{L}|\p{N}/u) || ["A"])[0]
        for (const b of banners) {
            texts.push(backend.makeBanner(source, b.id))
            samples.push(b.id === "dots" ? b.swatch : backend.makeBanner(firstLetter, b.id))
        }
        bannerTexts = texts
        bannerSamples = samples
        if (current >= count)
            current = 0
        x = Math.max(8, Math.min(anchorX, parent.width - 140 - 380))
        bottomAnchor = anchorY
        open()
        keys.forceActiveFocus()
    }

    function resultFor(index) {
        if (index < effects.length)
            return effects[index].preview
        const t = bannerTexts[index - effects.length]
        return t !== undefined && t.length > 0 ? t : source
    }

    // The whole message as it would be sent with row `index` applied.
    function messageFor(index) {
        if (!target)
            return ""
        const all = target.text
        // TextEdit positions are in UTF-16 units, the same as JS strings.
        const before = all.substring(0, selStart)
        const after = all.substring(selEnd)
        let r = resultFor(index)
        if (index >= effects.length) {
            // Big letters get lines of their own.
            if (before.length > 0 && !before.endsWith("\n")) r = "\n" + r
            if (after.length > 0 && !after.startsWith("\n")) r = r + "\n"
        }
        return before + r + after
    }

    function apply(index, andSend) {
        if (!target || index < 0 || index >= count)
            return
        const t = target
        const s = selStart
        const e = selEnd
        let r = resultFor(index)
        const all = t.text
        if (index >= effects.length) {
            if (s > 0 && all[s - 1] !== "\n") r = "\n" + r
            if (e < all.length && all[e] !== "\n") r = r + "\n"
        }
        close()
        t.forceActiveFocus()
        t.remove(s, e)
        t.insert(s, r)
        // Keep it selected: another remix stacks on top (Bold, then Glitch…).
        t.select(s, s + r.length)
        applied(r)
        if (andSend === true)
            sendRequested()
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 110; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.97 * backend.uiZoom; to: backend.uiZoom; duration: 130; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 80; easing.type: Easing.OutCubic }
    }

    Overlay.modeless: Rectangle {
        color: theme.isLight ? "#33000000" : "#66000000"
        Behavior on opacity { NumberAnimation { duration: 110 } }
    }

    background: Rectangle {
        radius: theme.radius + 4
        color: theme.elevated
        border.color: theme.border
        border.width: 1
    }

    contentItem: Item {
        id: keys
        focus: true

        Keys.onPressed: function(event) {
            const k = event.key
            if (k >= Qt.Key_1 && k <= Qt.Key_9 && !(event.modifiers & Qt.ControlModifier)) {
                panel.apply(k - Qt.Key_1); event.accepted = true
            } else if (k === Qt.Key_0) {
                panel.apply(9); event.accepted = true
            } else if (k === Qt.Key_Down || k === Qt.Key_Tab) {
                panel.current = (panel.current + 1) % panel.count; event.accepted = true
            } else if (k === Qt.Key_Up || k === Qt.Key_Backtab) {
                panel.current = (panel.current + panel.count - 1) % panel.count; event.accepted = true
            } else if (k === Qt.Key_Right && panel.current >= panel.effects.length) {
                panel.current = Math.min(panel.count - 1, panel.current + 1); event.accepted = true
            } else if (k === Qt.Key_Left && panel.current > panel.effects.length) {
                panel.current = panel.current - 1; event.accepted = true
            } else if (k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Space) {
                // Shift+Enter: apply and send in one go.
                panel.apply(panel.current, k !== Qt.Key_Space && (event.modifiers & Qt.ShiftModifier)); event.accepted = true
            } else if (k === Qt.Key_B) {
                // B jumps to the big letters.
                panel.current = panel.current >= panel.effects.length
                        ? panel.effects.length + (panel.current - panel.effects.length + 1) % panel.banners.length
                        : panel.effects.length
                event.accepted = true
            }
        }

        RowLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 14

            // ---- the menu ---------------------------------------------------
            ColumnLayout {
                id: menuCol
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 1

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 4
                    Layout.bottomMargin: 4
                    Label {
                        text: qsTr("Remix")
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        color: theme.textPrimary
                    }
                    Item { Layout.fillWidth: true }
                    Label {
                        text: qsTr("1–0 or ↵ apply · ⇧↵ apply and send · B big letters")
                        font.pixelSize: 10
                        color: theme.textMuted
                    }
                }

                Repeater {
                    model: panel.effects
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property bool hot: panel.current === index
                        Layout.fillWidth: true
                        implicitHeight: panel.rowHeight
                        radius: theme.smallRadius
                        color: hot ? theme.selection : "transparent"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 8
                            spacing: 9

                            Rectangle {
                                Layout.preferredWidth: 18
                                Layout.preferredHeight: 18
                                radius: 5
                                color: row.hot ? theme.accent : "transparent"
                                border.width: row.hot ? 0 : 1
                                border.color: theme.border
                                Label {
                                    anchors.centerIn: parent
                                    text: (row.index + 1) % 10
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    color: row.hot ? theme.accentForeground : theme.textMuted
                                }
                            }
                            Label {
                                Layout.preferredWidth: 74
                                text: row.modelData.name
                                font.pixelSize: 11
                                color: row.hot ? theme.textPrimary : theme.textSecondary
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: row.modelData.preview.replace(/\n/g, " ⏎ ")
                                textFormat: Text.PlainText
                                font.pixelSize: 15
                                color: theme.textPrimary
                                elide: Text.ElideRight
                                maximumLineCount: 1
                                // Room for Glitch marks above and below.
                                clip: false
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onEntered: panel.current = row.index
                            onClicked: panel.apply(row.index)
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    Layout.bottomMargin: 6
                    implicitHeight: 1
                    color: theme.borderSubtle
                }

                Label {
                    Layout.leftMargin: 4
                    text: qsTr("Big letters")
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    color: theme.textSecondary
                }

                Flow {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 5
                    Repeater {
                        model: panel.banners
                        delegate: Rectangle {
                            id: chip
                            required property var modelData
                            required property int index
                            readonly property int row: panel.effects.length + index
                            readonly property bool hot: panel.current === row
                            implicitWidth: chipRow.implicitWidth + 14
                            implicitHeight: 34
                            radius: theme.smallRadius + 2
                            color: hot ? theme.selection : theme.surface
                            border.width: 1
                            border.color: hot ? theme.accent : theme.border
                            Behavior on border.color { ColorAnimation { duration: 120 } }

                            Row {
                                id: chipRow
                                anchors.centerIn: parent
                                spacing: 5
                                // The first letter, drawn in this style.
                                Text {
                                    readonly property string sample: panel.bannerSamples[chip.index] || chip.modelData.swatch
                                    readonly property bool tiny: sample.indexOf("\n") >= 0
                                    text: sample
                                    textFormat: Text.PlainText
                                    font.pixelSize: tiny ? 4.4 : 14
                                    lineHeight: tiny ? 1.0 : 1.0
                                    color: theme.textPrimary
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onEntered: panel.current = chip.row
                                onClicked: panel.apply(chip.row)
                            }
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 4
                    Layout.topMargin: 6
                    // Always two lines high, whatever it says, so hovering the
                    // styles never resizes (and moves) the panel.
                    Layout.preferredHeight: Math.ceil(fontMetrics.height * 2) + 2
                    verticalAlignment: Text.AlignTop
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    readonly property bool onBanner: panel.current >= panel.effects.length
                    readonly property int rows: onBanner ? panel.resultFor(panel.current).split("\n").length : 0
                    readonly property string styleName: onBanner && panel.banners[panel.current - panel.effects.length]
                                                        ? panel.banners[panel.current - panel.effects.length].name + " · " : ""
                    text: rows > 14
                          ? styleName + qsTr("%1 lines tall: it scrolls on the phone. Fewer letters read better.").arg(rows)
                          : styleName + qsTr("Tip: start with an emoji to paint with it, like “🎉 GRATTIS”.")
                    wrapMode: Text.WordWrap
                    FontMetrics { id: fontMetrics; font.pixelSize: 10 }
                    font.pixelSize: 10
                    color: rows > 14 ? theme.warning : theme.textMuted
                }

                Item { Layout.fillHeight: true }
            }

            // ---- iPhone preview -----------------------------------------------
            ColumnLayout {
                Layout.preferredWidth: 280
                Layout.fillHeight: true
                spacing: 6

                Rectangle {
                    id: phone
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 30
                    color: "#1C1C1E"
                    // The phone's bezel.
                    Rectangle {
                        id: glass
                        anchors.fill: parent
                        anchors.margins: 5
                        radius: 26
                        color: screen.color
                        clip: true

                        // Messages sticks to the bottom, like the real thing.
                        // Scroll (wheel or drag) to see the top of a tall message; it
                        // starts at the bottom, like Messages.
                        Flickable {
                            id: phoneScroll
                            anchors.fill: parent
                            contentWidth: width
                            contentHeight: Math.max(height, screen.height * screen.s)
                            boundsBehavior: Flickable.StopAtBounds
                            clip: true
                            onContentHeightChanged: contentY = Math.max(0, contentHeight - height)

                            IphoneScreen {
                                id: screen
                                readonly property real s: glass.width / width
                                transformOrigin: Item.TopLeft
                                scale: s
                                height: Math.max(implicitHeight, glass.height / s)
                                dark: !theme.isLight
                                contact: panel.contact.length > 0 ? panel.contact : "iPhone"
                                incoming: panel.incoming
                                text: panel.currentText
                            }
                        }

                        // Dynamic Island
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 7
                            width: 62; height: 18; radius: 9
                            color: "#000000"
                        }
                    }
                }

                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: phoneScroll.contentHeight > phoneScroll.height + 4
                          ? qsTr("How it looks in iPhone Messages · scroll to see it all")
                          : qsTr("How it looks in iPhone Messages")
                    font.pixelSize: 10
                    color: theme.textMuted
                }
            }
        }
    }
}
