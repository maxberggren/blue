import QtQuick
import QtQuick.Shapes

// An iMessage bubble as an iPhone draws it: 17 pt system font, at most ~70% of
// a 393 pt wide screen, blue when sent, grey when received, with the tail.
// Units are iPhone points, so put it inside something scaled to taste.
Item {
    id: bubble
    property string text: ""
    property bool sent: true
    property bool dark: false
    property bool tail: true
    property real maxWidth: 264

    // Closest match to SF Pro on Linux: Inter (Adwaita Sans is built on it).
    readonly property string iosFamily: {
        const have = Qt.fontFamilies()
        const wanted = ["SF Pro Text", "SF Pro", "Inter", "Adwaita Sans", "Noto Sans", "Liberation Sans"]
        for (let i = 0; i < wanted.length; ++i)
            if (have.indexOf(wanted[i]) >= 0)
                return wanted[i]
        return ""
    }
    // Counts emoji in the text, or -1 when there is anything else in it.
    // (Written out by hand: Qt's JavaScript lacks \p{Extended_Pictographic}.)
    function emojiCount(t) {
        let n = 0
        for (const ch of t) {
            const cp = ch.codePointAt(0)
            if (cp >= 0x1F000 || (cp >= 0x2600 && cp <= 0x27BF) || (cp >= 0x2B00 && cp <= 0x2BFF) || cp === 0x2764)
                ++n
            else if (!(cp === 0x20 || cp === 0x0A || cp === 0xFE0F || cp === 0x200D || (cp >= 0x1F3FB && cp <= 0x1F3FF)
                       || (cp >= 0xE0020 && cp <= 0xE007F) || cp === 0x20E3))
                return -1
        }
        return n
    }
    readonly property int emojiTotal: emojiCount(text)
    // iOS shows a message of only one to three emoji big, without a bubble.
    readonly property bool jumbo: emojiTotal > 0 && emojiTotal <= 3 && text.indexOf("\n") < 0
    // Only emoji (an emoji picture): Apple's emoji are about 1.25 em wide, wider
    // than Linux emoji fonts, so draw them bigger to wrap like iOS.
    readonly property bool emojiOnly: emojiTotal > 3 || (emojiTotal > 0 && text.indexOf("\n") >= 0)
    readonly property color fill: sent ? "#0B84FE" : (dark ? "#262628" : "#E9E9EB")
    readonly property color ink: sent ? "#FFFFFF" : (dark ? "#FFFFFF" : "#000000")

    implicitWidth: label.width + (jumbo ? 0 : 24)
    implicitHeight: label.height + (jumbo ? 0 : emojiOnly ? 16 : 14)
    width: implicitWidth
    height: implicitHeight

    Shape {
        id: tailShape
        visible: bubble.tail && !bubble.jumbo
        width: 20
        height: 20
        anchors.bottom: parent.bottom
        x: bubble.sent ? parent.width - 13 : -7
        preferredRendererType: Shape.CurveRenderer
        transform: Scale { origin.x: 10; xScale: bubble.sent ? 1 : -1 }
        ShapePath {
            strokeWidth: -1
            fillColor: bubble.fill
            startX: 0; startY: 0
            PathLine { x: 6; y: 0 }
            PathQuad { x: 20; y: 20; controlX: 6; controlY: 16 }
            PathQuad { x: 4; y: 16; controlX: 10; controlY: 20 }
            PathLine { x: 0; y: 16 }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: !bubble.jumbo
        radius: Math.min(18, height / 2)
        color: bubble.fill
    }

    // Unwrapped copy: its width is the widest line, so short messages hug their text.
    Text {
        id: natural
        visible: false
        text: bubble.text
        textFormat: Text.PlainText
        font: label.font
    }

    Text {
        id: label
        visible: !bubble.emojiOnly
        x: bubble.jumbo ? 0 : 12
        y: bubble.jumbo ? 0 : 7
        width: Math.min(natural.implicitWidth + 1, bubble.maxWidth - (bubble.jumbo ? 0 : 24))
        height: bubble.emojiOnly ? rows.height : implicitHeight
        text: bubble.emojiOnly ? "" : bubble.text
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: bubble.ink
        font.family: bubble.iosFamily
        font.pixelSize: bubble.jumbo ? 48 : bubble.emojiOnly ? 21.25 : 17
        renderType: Text.QtRendering
    }

    // Emoji pictures, one row per line at an even pitch (as iOS lays them out).
    Column {
        id: rows
        visible: bubble.emojiOnly
        x: 12
        y: 8
        Repeater {
            model: bubble.emojiOnly ? bubble.text.split("\n") : []
            Text {
                required property string modelData
                width: label.width
                height: Math.max(25, implicitHeight - 1)
                text: modelData
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font: label.font
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
