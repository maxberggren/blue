#include "textfx.h"

#include <QHash>
#include <QTextBoundaryFinder>

namespace blue::textfx {

namespace {

// ---- helpers ---------------------------------------------------------------

QString fromUcs4(char32_t cp) { return QString::fromUcs4(&cp, 1); }

// Maps ASCII letters/digits onto a Unicode alphabet. Text is decomposed first
// (å -> a + ring), so å ä ö become the styled letter with its ring or dots and
// keep the weight of the word around them.
QString mapAlphabet(const QString &text, char32_t upperA, char32_t lowerA, char32_t zero) {
    const QString nfd = text.normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(nfd.size() * 2);
    for (const QChar ch : nfd) {
        const ushort c = ch.unicode();
        if (c >= 'A' && c <= 'Z' && upperA)
            out += fromUcs4(upperA + (c - 'A'));
        else if (c >= 'a' && c <= 'z' && lowerA)
            out += fromUcs4(lowerA + (c - 'a'));
        else if (c >= '0' && c <= '9' && zero)
            out += fromUcs4(zero + (c - '0'));
        else
            out += ch;
    }
    return out;
}

QString circled(const QString &text) {
    const QString nfd = text.normalized(QString::NormalizationForm_D);
    QString out;
    for (const QChar ch : nfd) {
        const ushort c = ch.unicode();
        if (c >= 'A' && c <= 'Z')
            out += fromUcs4(0x24B6 + (c - 'A'));
        else if (c >= 'a' && c <= 'z')
            out += fromUcs4(0x24D0 + (c - 'a'));
        else if (c == '0')
            out += fromUcs4(0x24EA);
        else if (c >= '1' && c <= '9')
            out += fromUcs4(0x2460 + (c - '1'));
        else
            out += ch;
    }
    return out;
}

// Fullwidth letters count as ideographs, which may break anywhere: a word
// joiner between letters keeps a word on one line.
QString fullwidth(const QString &text) {
    const QString nfd = text.normalized(QString::NormalizationForm_D);
    QString out;
    bool inWord = false;
    for (const QChar ch : nfd) {
        const ushort c = ch.unicode();
        if (ch.category() == QChar::Mark_NonSpacing) {
            out += ch;
            continue;
        }
        if (c == ' ' || c == '\n') {
            out += c == ' ' ? QChar(0x3000) : ch;
            inWord = false;
            continue;
        }
        const bool ascii = c > 0x20 && c < 0x7F;
        if (inWord && ascii)
            out += QChar(0x2060);
        out += ascii ? QChar(ushort(c + 0xFEE0)) : ch;
        inWord = ascii; // emoji and other characters stay whole
    }
    return out;
}

QString leet(const QString &text) {
    static const QHash<QChar, QChar> map{
        // Light enough to still read: "Grattis" -> "Gr4771s", not "9r47715".
        {'a', '4'}, {'A', '4'}, {'e', '3'}, {'E', '3'}, {'i', '1'}, {'I', '1'},
        {'o', '0'}, {'O', '0'}, {'t', '7'}, {'T', '7'},
    };
    QString out;
    for (const QChar ch : text)
        out += map.value(ch, ch);
    return out;
}

QString mocking(const QString &text) {
    QString out;
    bool upper = false;
    for (const QChar ch : text) {
        if (ch.isLetter()) {
            out += upper ? ch.toUpper() : ch.toLower();
            upper = !upper;
        } else {
            out += ch;
        }
    }
    return out;
}

// Deterministic pseudo-random stream so previews equal the inserted text.
struct Lcg {
    quint32 s;
    quint32 next() { s = s * 1664525u + 1013904223u; return s >> 8; }
    int below(int n) { return int(next() % quint32(n)); }
};

QString glitch(const QString &text) {
    // Marks that iPhone fonts (and Inter/Noto here) stack properly; the more
    // exotic ones (medieval superscript letters) end up floating loose.
    static const char16_t up[] = {0x0300, 0x0301, 0x0302, 0x0303, 0x0304, 0x0305, 0x0306, 0x0307, 0x0308,
                                  0x0309, 0x030A, 0x030B, 0x030C, 0x030D, 0x030E, 0x030F, 0x0310, 0x0311,
                                  0x0312, 0x0313, 0x0314, 0x033D, 0x033E, 0x033F, 0x0346, 0x034A, 0x034B,
                                  0x034C, 0x0350, 0x0351, 0x0352, 0x0357, 0x035B};
    static const char16_t down[] = {0x0316, 0x0317, 0x0318, 0x0319, 0x031C, 0x031D, 0x031E, 0x031F, 0x0320,
                                    0x0323, 0x0324, 0x0325, 0x0326, 0x0327, 0x0328, 0x0329, 0x032A, 0x032B,
                                    0x032C, 0x032D, 0x032E, 0x032F, 0x0330, 0x0331, 0x0332, 0x0339, 0x033A,
                                    0x033B, 0x033C, 0x0347, 0x0348, 0x0349, 0x034D, 0x034E, 0x0353};
    Lcg rng{qHash(text) | 1u};
    QString out;
    for (const QChar ch : text) {
        out += ch;
        if (!ch.isLetterOrNumber())
            continue;
        // Enough to look corrupted, little enough to stay readable on a phone.
        const int ups = 1 + rng.below(2);
        const int downs = 1; // more below runs into the next line
        for (int i = 0; i < ups; ++i)
            out += QChar(up[rng.below(int(std::size(up)))]);
        for (int i = 0; i < downs; ++i)
            out += QChar(down[rng.below(int(std::size(down)))]);
    }
    return out;
}

QString upsideDown(const QString &text) {
    static const QHash<QChar, QString> flip{
        {'a', u"ɐ"_qs}, {'b', u"q"_qs}, {'c', u"ɔ"_qs}, {'d', u"p"_qs}, {'e', u"ǝ"_qs}, {'f', u"ɟ"_qs},
        {'g', u"ƃ"_qs}, {'h', u"ɥ"_qs}, {'i', u"ᴉ"_qs}, {'j', u"ɾ"_qs}, {'k', u"ʞ"_qs}, {'l', u"l"_qs},
        {'m', u"ɯ"_qs}, {'n', u"u"_qs}, {'o', u"o"_qs}, {'p', u"d"_qs}, {'q', u"b"_qs}, {'r', u"ɹ"_qs},
        {'s', u"s"_qs}, {'t', u"ʇ"_qs}, {'u', u"n"_qs}, {'v', u"ʌ"_qs}, {'w', u"ʍ"_qs}, {'x', u"x"_qs},
        {'y', u"ʎ"_qs}, {'z', u"z"_qs}, {'1', u"Ɩ"_qs}, {'2', u"ᘔ"_qs}, {'3', u"Ɛ"_qs}, {'4', u"ㄣ"_qs},
        {'5', u"ϛ"_qs}, {'6', u"9"_qs}, {'7', u"ㄥ"_qs}, {'8', u"8"_qs}, {'9', u"6"_qs}, {'0', u"0"_qs},
        {'.', u"˙"_qs}, {',', u"'"_qs}, {'\'', u","_qs}, {'"', u"„"_qs}, {'?', u"¿"_qs}, {'!', u"¡"_qs},
        {'(', u")"_qs}, {')', u"("_qs}, {'[', u"]"_qs}, {']', u"["_qs}, {'{', u"}"_qs}, {'}', u"{"_qs},
        {'<', u">"_qs}, {'>', u"<"_qs}, {'&', u"⅋"_qs}, {'_', u"‾"_qs},
    };
    // Marks above a letter end up below it.
    static const QHash<QChar, QChar> marks{
        {QChar(0x0308), QChar(0x0324)}, {QChar(0x030A), QChar(0x0325)}, {QChar(0x0301), QChar(0x0317)},
        {QChar(0x0300), QChar(0x0316)}, {QChar(0x0302), QChar(0x032D)}, {QChar(0x0303), QChar(0x0330)},
    };
    // Wrap to the bubble first (about 30 characters at 17 pt), then flip each
    // line and reverse their order; otherwise the iPhone wraps the flipped
    // text and the first word ends up alone at the bottom.
    QStringList lines;
    for (const QString &para : text.split('\n')) {
        QString cur;
        for (const QString &w : para.split(' ')) {
            if (!cur.isEmpty() && cur.size() + 1 + w.size() > 28) {
                lines << cur;
                cur.clear();
            }
            cur += (cur.isEmpty() ? QString() : QStringLiteral(" ")) + w;
        }
        lines << cur;
    }
    QStringList outLines;
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        const QString nfd = it->toLower().normalized(QString::NormalizationForm_D);
        // Reverse whole clusters (a letter with its marks, an emoji with its
        // modifiers), flipping the letter and moving marks below.
        QStringList clusters;
        QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, nfd);
        for (int start = 0, end; (end = int(graphemes.toNextBoundary())) > 0; start = end) {
            const QString cluster = nfd.mid(start, end - start);
            if (cluster.at(0).isSurrogate()) {
                clusters.append(cluster);
                continue;
            }
            QString c = flip.value(cluster.at(0), QString(cluster.at(0)));
            for (int i = 1; i < cluster.size(); ++i)
                c += marks.value(cluster.at(i), cluster.at(i));
            clusters.append(c);
        }
        QString line;
        for (auto c = clusters.crbegin(); c != clusters.crend(); ++c)
            line += *c;
        outLines.append(line);
    }
    return outLines.join('\n');
}

// ---- big letters -----------------------------------------------------------

struct Glyph {
    QStringList rows; // '#' = ink
    int accent = 0;   // 0 none, 1 ring (å), 2 dots (ä ö ü)
    QString ink;      // an emoji in the text: drawn as a block of itself
    int width() const { return rows.isEmpty() ? 0 : int(rows.first().size()); }
};

using Font = QHash<QChar, Glyph>;

// 3x5 pixel font (wider M, N, W): big emoji pixels need few columns.
const Font &smallFont() {
    static const Font f = [] {
        Font m;
        auto g = [&m](char c, QStringList rows) { m.insert(QChar(c), Glyph{rows}); };
        g('A', {".#.", "#.#", "###", "#.#", "#.#"});
        g('B', {"##.", "#.#", "##.", "#.#", "##."});
        g('C', {".##", "#..", "#..", "#..", ".##"});
        g('D', {"##.", "#.#", "#.#", "#.#", "##."});
        g('E', {"###", "#..", "##.", "#..", "###"});
        g('F', {"###", "#..", "##.", "#..", "#.."});
        g('G', {".##", "#..", "#.#", "#.#", ".##"});
        g('H', {"#.#", "#.#", "###", "#.#", "#.#"});
        g('I', {"###", ".#.", ".#.", ".#.", "###"});
        g('J', {"..#", "..#", "..#", "#.#", ".#."});
        g('K', {"#.#", "#.#", "##.", "#.#", "#.#"});
        g('L', {"#..", "#..", "#..", "#..", "###"});
        g('M', {"#...#", "##.##", "#.#.#", "#...#", "#...#"});
        g('N', {"#..#", "##.#", "#.##", "#..#", "#..#"});
        g('O', {".#.", "#.#", "#.#", "#.#", ".#."});
        g('P', {"##.", "#.#", "##.", "#..", "#.."});
        g('Q', {".#.", "#.#", "#.#", "##.", ".##"});
        g('R', {"##.", "#.#", "##.", "#.#", "#.#"});
        g('S', {"###", "#..", "###", "..#", "###"});
        g('T', {"###", ".#.", ".#.", ".#.", ".#."});
        g('U', {"#.#", "#.#", "#.#", "#.#", "###"});
        g('V', {"#.#", "#.#", "#.#", "#.#", ".#."});
        g('W', {"#...#", "#...#", "#.#.#", "##.##", "#...#"});
        g('X', {"#.#", "#.#", ".#.", "#.#", "#.#"});
        g('Y', {"#.#", "#.#", ".#.", ".#.", ".#."});
        g('Z', {"###", "..#", ".#.", "#..", "###"});
        g('0', {"###", "#.#", "#.#", "#.#", "###"});
        g('1', {".#.", "##.", ".#.", ".#.", "###"});
        g('2', {"##.", "..#", ".#.", "#..", "###"});
        g('3', {"##.", "..#", ".#.", "..#", "##."});
        g('4', {"#.#", "#.#", "###", "..#", "..#"});
        g('5', {"###", "#..", "##.", "..#", "##."}); // rounder than S, so they differ
        g('6', {".##", "#..", "###", "#.#", "###"});
        g('7', {"###", "..#", ".#.", ".#.", ".#."});
        g('8', {"###", "#.#", "###", "#.#", "###"});
        g('9', {"###", "#.#", "###", "..#", "##."});
        g('!', {"#", "#", "#", ".", "#"});
        g('?', {"##.", "..#", ".#.", "...", ".#."});
        g('.', {".", ".", ".", ".", "#"});
        g(',', {"..", "..", "..", ".#", "#."});
        g('-', {"...", "...", "###", "...", "..."});
        g(':', {".", "#", ".", "#", "."});
        g('\'', {"#", "#", ".", ".", "."});
        g('"', {"#.#", "#.#", "...", "...", "..."});
        g(';', {".", "#", ".", "#", "#"});
        g('+', {"...", ".#.", "###", ".#.", "..."});
        g('=', {"...", "###", "...", "###", "..."});
        g('#', {".#.#.", "#####", ".#.#.", "#####", ".#.#."});
        g('@', {".##.", "#..#", "#.##", "#...", ".##."});
        g('&', {".#..", "#.#.", ".#..", "#.##", ".##."});
        g('(', {".#", "#.", "#.", "#.", ".#"});
        g(')', {"#.", ".#", ".#", ".#", "#."});
        g('/', {"..#", "..#", ".#.", "#..", "#.."});
        g('*', {"...", "#.#", ".#.", "#.#", "..."});
        g('%', {"#.#", "..#", ".#.", "#..", "#.#"});
        g('<', {"..#", ".#.", "#..", ".#.", "..#"});
        g('>', {"#..", ".#.", "..#", ".#.", "#.."});
        g('_', {"...", "...", "...", "...", "###"});
        m.insert(QChar(0x2665), Glyph{{".#.#.", "#####", "#####", ".###.", "..#.."}}); // ♥
        return m;
    }();
    return f;
}

// Classic 5x7 font for Braille: each cell holds 2x4 dots, so this stays dense.
const Font &largeFont() {
    static const Font f = [] {
        Font m;
        auto g = [&m](char c, QStringList rows) { m.insert(QChar(c), Glyph{rows}); };
        g('A', {".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"});
        g('B', {"####.", "#...#", "#...#", "####.", "#...#", "#...#", "####."});
        g('C', {".###.", "#...#", "#....", "#....", "#....", "#...#", ".###."});
        g('D', {"####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."});
        g('E', {"#####", "#....", "#....", "####.", "#....", "#....", "#####"});
        g('F', {"#####", "#....", "#....", "####.", "#....", "#....", "#...."});
        g('G', {".###.", "#...#", "#....", "#.###", "#...#", "#...#", ".####"});
        g('H', {"#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"});
        g('I', {"###", ".#.", ".#.", ".#.", ".#.", ".#.", "###"});
        g('J', {"..###", "...#.", "...#.", "...#.", "...#.", "#..#.", ".##.."});
        g('K', {"#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"});
        g('L', {"#....", "#....", "#....", "#....", "#....", "#....", "#####"});
        g('M', {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"});
        g('N', {"#...#", "#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#"});
        g('O', {".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."});
        g('P', {"####.", "#...#", "#...#", "####.", "#....", "#....", "#...."});
        g('Q', {".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"});
        g('R', {"####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"});
        g('S', {".####", "#....", "#....", ".###.", "....#", "....#", "####."});
        g('T', {"#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."});
        g('U', {"#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."});
        g('V', {"#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."});
        g('W', {"#...#", "#...#", "#...#", "#.#.#", "#.#.#", "#.#.#", ".#.#."});
        g('X', {"#...#", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "#...#"});
        g('Y', {"#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."});
        g('Z', {"#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"});
        g('0', {".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###."});
        g('1', {"..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."});
        g('2', {".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"});
        g('3', {"####.", "....#", "....#", ".###.", "....#", "....#", "####."});
        g('4', {"...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."});
        g('5', {"#####", "#....", "####.", "....#", "....#", "#...#", ".###."});
        g('6', {"..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###."});
        g('7', {"#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."});
        g('8', {".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."});
        g('9', {".###.", "#...#", "#...#", ".####", "....#", "...#.", ".##.."});
        g('!', {"#", "#", "#", "#", "#", ".", "#"});
        g('?', {".###.", "#...#", "....#", "...#.", "..#..", ".....", "..#.."});
        g('.', {".", ".", ".", ".", ".", ".", "#"});
        g(',', {"..", "..", "..", "..", "..", ".#", "#."});
        g('-', {"....", "....", "....", "####", "....", "....", "...."});
        g(':', {".", "#", ".", ".", ".", "#", "."});
        g('\'', {"#", "#", ".", ".", ".", ".", "."});
        g('"', {"#.#", "#.#", "...", "...", "...", "...", "..."});
        g(';', {".", "#", ".", ".", ".", "#", "#"});
        g('+', {".....", "..#..", "..#..", "#####", "..#..", "..#..", "....."});
        g('=', {".....", ".....", "#####", ".....", "#####", ".....", "....."});
        g('#', {".#.#.", ".#.#.", "#####", ".#.#.", "#####", ".#.#.", ".#.#."});
        g('@', {".###.", "#...#", "#.###", "#.#.#", "#.###", "#....", ".###."});
        g('&', {".##..", "#..#.", "#.#..", ".#...", "#.#.#", "#..#.", ".##.#"});
        g('(', {"..#", ".#.", "#..", "#..", "#..", ".#.", "..#"});
        g(')', {"#..", ".#.", "..#", "..#", "..#", ".#.", "#.."});
        g('/', {"....#", "....#", "...#.", "..#..", ".#...", "#....", "#...."});
        g('*', {".....", "#.#.#", ".###.", "#####", ".###.", "#.#.#", "....."});
        g('%', {"##..#", "##..#", "...#.", "..#..", ".#...", "#..##", "#..##"});
        g('_', {".....", ".....", ".....", ".....", ".....", ".....", "#####"});
        m.insert(QChar(0x2665), Glyph{{".....", ".#.#.", "#####", "#####", ".###.", "..#..", "....."}});
        return m;
    }();
    return f;
}

bool isEmojiCluster(const QString &cluster) {
    const auto ucs = cluster.toUcs4();
    for (const char32_t cp : ucs)
        if (cp >= 0x1F000 || (cp >= 0x2600 && cp <= 0x27BF) || cp == 0x2B50 || cp == 0x2B55)
            return true;
    return false;
}

// Looks a character up, folding case, Swedish/German vowels and hearts.
Glyph glyphFor(const Font &font, QChar ch);

Glyph glyphForCluster(const Font &font, const QString &cluster) {
    const QChar first = cluster.at(0);
    if (first == QChar(0x2764) || first == QChar(0x2665) || first == QChar(0x2661))
        return font.value(QChar(0x2665));
    if (isEmojiCluster(cluster)) {
        // A 3x3 block of the emoji itself, centred on the letters' height.
        const int h = font.value('A').rows.size();
        QStringList rows;
        for (int r = 0; r < h; ++r)
            rows << ((r >= (h - 3) / 2 && r < (h - 3) / 2 + 3) ? QStringLiteral("###") : QStringLiteral("..."));
        Glyph g{rows};
        g.ink = cluster;
        return g;
    }
    const QString nfc = cluster.normalized(QString::NormalizationForm_C);
    return glyphFor(font, nfc.at(0));
}

Glyph glyphFor(const Font &font, QChar ch) {
    if (ch == QChar(0x2764) || ch == QChar(0x2665) || ch == QChar(0x2661))
        return font.value(QChar(0x2665));
    const QChar up = ch.toUpper();
    if (font.contains(up))
        return font.value(up);
    const QString nfd = QString(up).normalized(QString::NormalizationForm_D);
    if (nfd.size() == 2 && font.contains(nfd[0])) {
        Glyph g = font.value(nfd[0]);
        if (nfd[1] == QChar(0x030A))
            g.accent = 1;
        else if (nfd[1] == QChar(0x0308))
            g.accent = 2;
        return g;
    }
    return font.value('?');
}

QString accentRow(const Glyph &g) {
    const int w = g.width();
    QString row(w, '.');
    if (g.accent == 1) {
        row[w / 2] = '#';
    } else if (g.accent == 2) {
        if (w >= 5) { row[1] = '#'; row[w - 2] = '#'; }
        else { row[0] = '#'; row[w - 1] = '#'; }
    }
    return row;
}

struct Placed {
    Glyph glyph;
    int x = 0;
    int color = 0; // index for multi-colour styles
    QString ink;   // overrides the style's ink (emoji in the text)
};

struct Line {
    QVector<Placed> glyphs;
    int width = 0;
    bool accents = false;
};

// Packs text into lines no wider than maxCols, breaking between words when it
// can and inside a word only when it must.
QVector<Line> layout(const QString &text, const Font &font, int gap, int spaceWidth, int maxCols) {
    QVector<Line> lines;
    int colorIndex = 0;
    const QStringList paragraphs = text.split('\n');
    for (const QString &para : paragraphs) {
        Line line;
        const QStringList words = para.split(' ', Qt::SkipEmptyParts);
        for (const QString &word : words) {
            QVector<Glyph> gs;
            int letters = 0; // glyphs before any trailing punctuation
            QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, word);
            for (int start = 0, end; (end = int(graphemes.toNextBoundary())) > 0; start = end) {
                const QString cluster = word.mid(start, end - start);
                if (!cluster.trimmed().isEmpty() && cluster != QStringLiteral("\uFE0F")) {
                    gs.append(glyphForCluster(font, cluster));
                    if (!cluster.at(0).isPunct())
                        letters = int(gs.size());
                }
            }
            int wordWidth = 0;
            for (int i = 0; i < gs.size(); ++i)
                wordWidth += gs[i].width() + (i ? gap : 0);
            const int needed = line.glyphs.isEmpty() ? wordWidth : line.width + spaceWidth + wordWidth;
            if (!line.glyphs.isEmpty() && needed > maxCols) {
                lines.append(line);
                line = Line{};
            }
            // A word too long for one line is cut into even pieces
            // (GRATTIS -> GRA / TT / IS, not GRA / TTI / S).
            QVector<int> breaks; // glyph indexes that start a new line
            int lettersWidth = 0;
            for (int i = 0; i < letters; ++i)
                lettersWidth += gs[i].width() + (i ? gap : 0);
            if (wordWidth > maxCols && letters > 0 && letters < gs.size() && lettersWidth <= maxCols) {
                // "HEJ!" too wide: drop the "!" rather than split the word or
                // spend a whole line of big letters on one stroke.
                gs.resize(letters);
                wordWidth = lettersWidth;
            } else if (wordWidth > maxCols && !gs.isEmpty()) {
                int fit = 0, used = 0;
                for (const Glyph &g : gs) {
                    if (used + g.width() + (fit ? gap : 0) > maxCols && fit > 0)
                        break;
                    used += g.width() + (fit ? gap : 0);
                    ++fit;
                }
                const int n = int(gs.size());
                const int k = (n + fit - 1) / fit;
                int at = 0;
                for (int part = 0; part < k - 1; ++part) {
                    at += n / k + (part < n % k ? 1 : 0);
                    breaks << at;
                }
            }
            int x = line.glyphs.isEmpty() ? 0 : line.width + spaceWidth;
            for (int i = 0; i < gs.size(); ++i) {
                const int w = gs[i].width();
                if (!line.glyphs.isEmpty() && x > 0 && (x + w > maxCols || breaks.contains(i))) {
                    lines.append(line);
                    line = Line{};
                    x = 0;
                }
                line.glyphs.append(Placed{gs[i], x, colorIndex++, gs[i].ink});
                line.accents = line.accents || gs[i].accent;
                line.width = x + w;
                x += w + gap;
            }
        }
        if (!line.glyphs.isEmpty())
            lines.append(line);
    }
    return lines;
}

// Renders a line as a bitmap of rows (true = ink), with colour indices.
// Cells hold the glyph's colour index, or 1000 + glyph number for an emoji
// painted with itself (see Placed::ink).
QVector<QVector<int>> rasterize(const Line &line, int height, bool withAccentRow) {
    const int rows = height + (withAccentRow ? 1 : 0);
    QVector<QVector<int>> grid(rows, QVector<int>(line.width, -1));
    for (int gi = 0; gi < line.glyphs.size(); ++gi) {
        const Placed &p = line.glyphs[gi];
        QStringList glyphRows = p.glyph.rows;
        if (withAccentRow)
            glyphRows.prepend(accentRow(p.glyph));
        for (int r = 0; r < rows && r < glyphRows.size(); ++r)
            for (int c = 0; c < glyphRows[r].size(); ++c)
                if (glyphRows[r][c] == '#')
                    grid[r][p.x + c] = p.ink.isEmpty() ? p.color : 1000 + gi;
    }
    return grid;
}

QString emojiBanner(const QString &text, const QStringList &inks, const QString &bg, bool gapless, int maxCols) {
    // Short text ("OK", "LOL") that fits on one line gets the taller 5x7
    // letters, which read far better than the 3x5 ones.
    int height = 7;
    auto lines = layout(text, largeFont(), gapless ? 0 : 1, 2, maxCols);
    if (lines.size() != 1) {
        height = 5;
        lines = layout(text, smallFont(), gapless ? 0 : 1, 2, maxCols);
    }
    if (lines.isEmpty())
        return {};
    int width = 0;
    for (const Line &l : lines)
        width = qMax(width, l.width);
    QStringList out;
    for (int i = 0; i < lines.size(); ++i) {
        if (i > 0)
            out.append(bg.repeated(width)); // breathing room between lines
        const auto grid = rasterize(lines[i], height, lines[i].accents);
        for (const auto &row : grid) {
            QString s;
            for (int c = 0; c < width; ++c) {
                const int v = c < row.size() ? row[c] : -1;
                s += v < 0 ? bg : v >= 1000 ? lines[i].glyphs[v - 1000].ink : inks[v % inks.size()];
            }
            out.append(s);
        }
    }
    return out.join('\n');
}

QString brailleBanner(const QString &text, int maxCells) {
    auto lines = layout(text, largeFont(), 1, 3, maxCells * 2);
    int widest = 0;
    for (const Line &line : lines)
        widest = qMax(widest, (line.width + 1) / 2);
    QStringList out;
    for (const Line &line : lines) {
        // Always 8 rows (accent row + 7): exactly two rows of Braille cells.
        const auto grid = rasterize(line, 7, true);
        const int cells = widest; // every row as wide: a clean block
        for (int band = 0; band < 2; ++band) {
            QString s;
            for (int cell = 0; cell < cells; ++cell) {
                static const int bit[4][2] = {{0x01, 0x08}, {0x02, 0x10}, {0x04, 0x20}, {0x40, 0x80}};
                int bits = 0;
                for (int dy = 0; dy < 4; ++dy)
                    for (int dx = 0; dx < 2; ++dx) {
                        const int r = band * 4 + dy, c = cell * 2 + dx;
                        if (c < line.width && grid[r][c] >= 0)
                            bits |= bit[dy][dx];
                    }
                s += QChar(ushort(0x2800 + bits)); // U+2800 (blank) keeps the width, unlike a space
            }
            out.append(s);
        }
    }
    return out.join('\n');
}

} // namespace

QVector<Effect> effects() {
    return {
        {QStringLiteral("bold"), QStringLiteral("Bold")},
        {QStringLiteral("script"), QStringLiteral("Script")},
        {QStringLiteral("gothic"), QStringLiteral("Gothic")},
        {QStringLiteral("terminal"), QStringLiteral("Terminal")},
        {QStringLiteral("leet"), QStringLiteral("1337")},
        {QStringLiteral("glitch"), QStringLiteral("Glitch")},
        {QStringLiteral("flip"), QStringLiteral("Upside down")},
        {QStringLiteral("vapor"), QStringLiteral("Vaporwave")},
        {QStringLiteral("bubbles"), QStringLiteral("Bubbles")},
        {QStringLiteral("mocking"), QStringLiteral("Mocking")},
    };
}

QString apply(const QString &id, const QString &text) {
    if (id == QLatin1String("bold")) return mapAlphabet(text, 0x1D5D4, 0x1D5EE, 0x1D7EC);
    if (id == QLatin1String("script")) return mapAlphabet(text, 0x1D4D0, 0x1D4EA, 0x1D7CE);
    if (id == QLatin1String("gothic")) return mapAlphabet(text, 0x1D56C, 0x1D586, 0x1D7D8);
    if (id == QLatin1String("terminal")) return mapAlphabet(text, 0x1D670, 0x1D68A, 0x1D7F6);
    if (id == QLatin1String("leet")) return leet(text);
    if (id == QLatin1String("glitch")) return glitch(text);
    if (id == QLatin1String("flip")) return upsideDown(text);
    if (id == QLatin1String("vapor")) return fullwidth(text);
    if (id == QLatin1String("bubbles")) return circled(text);
    if (id == QLatin1String("mocking")) return mocking(text);
    return text;
}

QVector<BannerStyle> bannerStyles() {
    return {
        {QStringLiteral("classic"), QStringLiteral("Classic"), QStringLiteral("⬛")},
        {QStringLiteral("matrix"), QStringLiteral("Matrix"), QStringLiteral("🟩")},
        {QStringLiteral("fire"), QStringLiteral("Fire"), QStringLiteral("🔥")},
        {QStringLiteral("love"), QStringLiteral("Love"), QStringLiteral("💖")},
        {QStringLiteral("rainbow"), QStringLiteral("Rainbow"), QStringLiteral("🌈")},
        {QStringLiteral("sweden"), QStringLiteral("Sweden"), QStringLiteral("🟨")},
        {QStringLiteral("dots"), QStringLiteral("Dots"), QStringLiteral("⣿")},
    };
}

QString banner(const QString &text, const QString &style, int maxColumns) {
    QString t = text.trimmed();
    if (t.isEmpty())
        return {};
    if (style == QLatin1String("dots")) {
        // Braille has no colour: emoji in the text are left out.
        QString plain;
        QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, t);
        for (int start = 0, end; (end = int(graphemes.toNextBoundary())) > 0; start = end) {
            const QString c = t.mid(start, end - start);
            if (!isEmojiCluster(c))
                plain += c;
        }
        plain = plain.simplified();
        QString emoji;
        QTextBoundaryFinder again(QTextBoundaryFinder::Grapheme, t);
        for (int start = 0, end; (end = int(again.toNextBoundary())) > 0; start = end)
            if (isEmojiCluster(t.mid(start, end - start)))
                emoji += t.mid(start, end - start);
        if (plain.isEmpty())
            return emoji;
        // Braille can't draw emoji: they follow the big letters instead.
        const QString dots = brailleBanner(plain, maxColumns > 0 ? maxColumns : 20);
        return emoji.isEmpty() ? dots : dots + QLatin1Char('\n') + emoji;
    }
    const int cols = maxColumns > 0 ? maxColumns : 11;

    // "🎉 GRATTIS": an emoji first, then text, paints the letters with it.
    QString paint;
    {
        QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, t);
        const int end = int(graphemes.toNextBoundary());
        const QString first = t.left(end);
        const QString rest = t.mid(end).trimmed();
        if (isEmojiCluster(first) && !rest.isEmpty()) {
            paint = first;
            t = rest;
        }
    }
    auto ink = [&paint](const char *fallback) { return paint.isEmpty() ? QString::fromUtf8(fallback) : paint; };

    if (style == QLatin1String("matrix"))
        return emojiBanner(t, {ink("🟩")}, QStringLiteral("⬛"), false, cols);
    if (style == QLatin1String("fire"))
        return emojiBanner(t, {ink("🔥")}, QStringLiteral("⬛"), false, cols);
    if (style == QLatin1String("love"))
        return emojiBanner(t, {ink("💖")}, QStringLiteral("⬜"), false, cols);
    if (style == QLatin1String("sweden"))
        // Blue letters on yellow: a blue background would melt into the iMessage bubble.
        return emojiBanner(t, {ink("🟦")}, QStringLiteral("🟨"), false, cols);
    if (style == QLatin1String("rainbow")) {
        // One colour per letter; no blue (it would vanish into the iMessage bubble).
        // Rainbow is its own paint: a leading emoji is just left out.
        return emojiBanner(t, {QStringLiteral("🟥"), QStringLiteral("🟧"), QStringLiteral("🟨"),
                               QStringLiteral("🟩"), QStringLiteral("🟪"), QStringLiteral("🟫")},
                           QStringLiteral("⬜"), false, cols);
    }
    return emojiBanner(t, {ink("⬛")}, QStringLiteral("⬜"), false, cols);
}

} // namespace blue::textfx
