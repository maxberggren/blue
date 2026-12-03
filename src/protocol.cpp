#include "protocol.h"

#include <QRegularExpression>
#include <QTimeZone>
#include <algorithm>

namespace blue {

namespace {

bool hasForbiddenRecipientChars(const QString &s) {
    for (const QChar c : s) {
        const ushort u = c.unicode();
        if (u < 0x20 || u == 0x7F || c == ';' || c == ':' || c == ',')
            return true;
    }
    return false;
}

QString unescapeVCardText(const QString &in) {
    QString out;
    out.reserve(in.size());
    for (int i = 0; i < in.size(); ++i) {
        if (in[i] == '\\' && i + 1 < in.size()) {
            const QChar next = in[++i];
            if (next == 'n' || next == 'N')
                out.append('\n');
            else
                out.append(next);
        } else {
            out.append(in[i]);
        }
    }
    return out;
}

QString cleanAppleLabel(QString raw) {
    raw = raw.trimmed();
    if (raw.startsWith("_$!<") && raw.endsWith(">!$_"))
        raw = raw.mid(4, raw.size() - 8);
    return raw;
}

bool needsBMessageStuffing(const QString &line) {
    // MAP 1.4 §3.1.3 byte-stuffs lines that could terminate or spoof structural
    // bMessage tags. Stuffing leading '/' on already-stuffed tokens keeps the
    // transform invertible.
    QString stripped = line;
    while (stripped.startsWith('/'))
        stripped.remove(0, 1);
    const QString upper = stripped.toUpper();
    return upper.startsWith("END:MSG") || upper.startsWith("BEGIN:MSG") ||
           upper.startsWith("BEGIN:BMSG") || upper.startsWith("END:BMSG") ||
           upper.startsWith("BEGIN:BENV") || upper.startsWith("END:BENV") ||
           upper.startsWith("BEGIN:BBODY") || upper.startsWith("END:BBODY") ||
           upper.startsWith("BEGIN:VCARD") || upper.startsWith("END:VCARD");
}

QString stuffBMessageBody(const QString &body) {
    QString normalized = body;
    normalized.replace("\r\n", "\n");
    normalized.replace('\r', '\n');
    const QStringList lines = normalized.split('\n');
    QStringList out;
    out.reserve(lines.size());
    for (const QString &line : lines) {
        if (needsBMessageStuffing(line))
            out.append('/' + line);
        else
            out.append(line);
    }
    return out.join("\r\n");
}

QString unstuffBMessageBody(const QString &body) {
    QString normalized = body;
    normalized.replace("\r\n", "\n");
    normalized.replace('\r', '\n');
    const QStringList lines = normalized.split('\n');
    QStringList out;
    out.reserve(lines.size());
    for (const QString &line : lines) {
        if (line.startsWith('/') && needsBMessageStuffing(line.mid(1)))
            out.append(line.mid(1));
        else
            out.append(line);
    }
    return out.join('\n');
}

QString canonicalGroupText(const QString &s) {
    return s.normalized(QString::NormalizationForm_C).trimmed();
}

} // namespace

bool isEmailAddress(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || hasForbiddenRecipientChars(trimmed))
        return false;
    static const QRegularExpression re(R"(^[^\s@]+@[^\s@]+\.[^\s@]{2,}$)");
    return re.match(trimmed).hasMatch();
}

bool isValidRecipient(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || hasForbiddenRecipientChars(trimmed))
        return false;
    if (isEmailAddress(trimmed))
        return true;

    int digits = 0;
    for (const QChar c : trimmed) {
        if (c.isDigit()) {
            ++digits;
        } else if (c == '+' || c == '-' || c == ' ' || c == '(' || c == ')' || c == '.' ||
                   c == QChar(0x00A0) || c == QChar(0x200E) || c == QChar(0x200F)) {
            continue;
        } else {
            return false;
        }
    }
    return digits >= 3;
}

QString normalizeAddress(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return {};
    if (isEmailAddress(trimmed))
        return trimmed.toLower();

    // "+46 (0) 73-…" style: the bracketed trunk zero is not dialled after a
    // country code, so drop it before stripping punctuation.
    QString cleaned = trimmed;
    if (cleaned.startsWith('+') || cleaned.startsWith(QStringLiteral("00")))
        cleaned.remove(QRegularExpression(QStringLiteral("\\(\\s*0\\s*\\)")));

    QString out;
    out.reserve(cleaned.size());
    for (const QChar c : cleaned) {
        if (c.isDigit())
            out.append(c);
        else if (c == '+' && out.isEmpty())
            out.append('+');
    }
    if (out.startsWith("00") && out.size() > 4)
        out = '+' + out.mid(2);
    return out.isEmpty() ? trimmed.toLower() : out;
}

QString addressKind(const QString &raw) {
    return isEmailAddress(raw) ? QStringLiteral("email") : QStringLiteral("phone");
}

QString lastDigitsKey(const QString &normalized, int count) {
    QString digits;
    for (const QChar c : normalized)
        if (c.isDigit())
            digits.append(c);
    if (digits.size() <= count)
        return digits;
    return digits.right(count);
}

QByteArray buildBMessage(const QStringList &recipients, const QString &body, QString *errorOut) {
    if (recipients.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("No recipients specified.");
        return {};
    }

    QStringList cleanRecipients;
    cleanRecipients.reserve(recipients.size());
    for (const QString &r : recipients) {
        if (!isValidRecipient(r)) {
            if (errorOut) *errorOut = QStringLiteral("Invalid recipient address: %1").arg(r);
            return {};
        }
        const QString norm = normalizeAddress(r);
        if (!cleanRecipients.contains(norm))
            cleanRecipients.append(norm);
    }

    const QString stuffed = stuffBMessageBody(body);
    const QByteArray msgSection =
        QByteArrayLiteral("BEGIN:MSG\r\n") + stuffed.toUtf8() + QByteArrayLiteral("\r\nEND:MSG\r\n");

    QByteArray out;
    out.reserve(msgSection.size() + 256);
    out += "BEGIN:BMSG\r\n";
    out += "VERSION:1.0\r\n";
    out += "STATUS:READ\r\n";
    out += "TYPE:SMS_GSM\r\n";
    out += "FOLDER:telecom/msg/outbox\r\n";
    // Empty originator vCard outside BENV, matching iOS MAP 1.4 expectations.
    out += "BEGIN:VCARD\r\n";
    out += "VERSION:2.1\r\n";
    out += "N:;;;;\r\n";
    out += "TEL:\r\n";
    out += "END:VCARD\r\n";
    out += "BEGIN:BENV\r\n";
    for (const QString &addr : cleanRecipients) {
        out += "BEGIN:VCARD\r\n";
        out += "VERSION:2.1\r\n";
        out += "N:;;;;\r\n";
        if (isEmailAddress(addr))
            out += "EMAIL:" + addr.toUtf8() + "\r\n";
        else
            out += "TEL:" + addr.toUtf8() + "\r\n";
        out += "END:VCARD\r\n";
    }
    out += "BEGIN:BBODY\r\n";
    out += "CHARSET:UTF-8\r\n";
    out += "LENGTH:" + QByteArray::number(msgSection.size()) + "\r\n";
    out += msgSection;
    out += "END:BBODY\r\n";
    out += "END:BENV\r\n";
    out += "END:BMSG\r\n";
    return out;
}

ParsedBMessage parseBMessage(const QByteArray &raw) {
    ParsedBMessage result;
    const QString text = QString::fromUtf8(raw);
    if (!text.contains("BEGIN:BMSG"))
        return result;

    // Extract the MSG payload first so colons inside the text body cannot confuse
    // outer header parsing.
    const int msgStartTag = text.indexOf("BEGIN:MSG");
    const int msgEndTag = text.lastIndexOf("END:MSG");
    if (msgStartTag >= 0 && msgEndTag > msgStartTag) {
        int contentStart = text.indexOf('\n', msgStartTag);
        if (contentStart >= 0 && contentStart < msgEndTag) {
            ++contentStart;
            int contentEnd = msgEndTag;
            if (contentEnd > contentStart && text[contentEnd - 1] == '\n')
                --contentEnd;
            if (contentEnd > contentStart && text[contentEnd - 1] == '\r')
                --contentEnd;
            result.body = unstuffBMessageBody(text.mid(contentStart, contentEnd - contentStart));
        }
    }

    QString headerPart = msgStartTag >= 0 ? text.left(msgStartTag) : text;
    headerPart.replace("\r\n", "\n");
    headerPart.replace('\r', '\n');

    bool inBenv = false;
    bool inVCard = false;
    QString cardAddr;
    QString cardName;

    auto flushCard = [&]() {
        if (!inVCard)
            return;
        if (!inBenv) {
            if (!cardAddr.isEmpty() && result.senderAddress.isEmpty())
                result.senderAddress = normalizeAddress(cardAddr);
            if (!cardName.isEmpty() && result.senderName.isEmpty())
                result.senderName = cardName;
        } else if (!cardAddr.isEmpty()) {
            result.recipients.append(normalizeAddress(cardAddr));
        }
        cardAddr.clear();
        cardName.clear();
    };

    for (const QString &line : headerPart.split('\n')) {
        const QString trimmed = line.trimmed();
        const QString upper = trimmed.toUpper();
        if (upper == "BEGIN:BENV") {
            inBenv = true;
        } else if (upper == "END:BENV") {
            inBenv = false;
        } else if (upper == "BEGIN:VCARD") {
            inVCard = true;
            cardAddr.clear();
            cardName.clear();
        } else if (upper == "END:VCARD") {
            flushCard();
            inVCard = false;
        } else if (!inVCard) {
            if (upper.startsWith("TYPE:"))
                result.type = trimmed.mid(5).trimmed();
            else if (upper.startsWith("FOLDER:"))
                result.folder = trimmed.mid(7).trimmed();
        } else {
            const int colon = trimmed.indexOf(':');
            if (colon <= 0)
                continue;
            const QString key = trimmed.left(colon).section(';', 0, 0).toUpper();
            const QString val = trimmed.mid(colon + 1).trimmed();
            if (val.isEmpty())
                continue;
            if (key == "TEL" || key == "EMAIL") {
                if (cardAddr.isEmpty())
                    cardAddr = val;
            } else if (key == "FN") {
                cardName = unescapeVCardText(val);
            } else if (key == "N" && cardName.isEmpty()) {
                QStringList parts = val.split(';');
                QStringList nonEmpty;
                for (int i = 1; i < parts.size(); ++i)
                    if (!parts[i].trimmed().isEmpty())
                        nonEmpty.append(unescapeVCardText(parts[i].trimmed()));
                if (!parts.isEmpty() && !parts[0].trimmed().isEmpty())
                    nonEmpty.append(unescapeVCardText(parts[0].trimmed()));
                cardName = nonEmpty.join(' ');
            }
        }
    }

    result.valid = true;
    return result;
}

namespace {
// QTimeZone::UTC / LocalTime / fromSecondsAheadOfUtc arrived in Qt 6.5;
// Ubuntu 24.04 and other LTS distros ship Qt 6.4.
QDateTime makeDateTime(const QDate &d, const QTime &t, int offsetSeconds, bool local) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (local)
        return QDateTime(d, t, QTimeZone::LocalTime);
    return QDateTime(d, t, offsetSeconds == 0 ? QTimeZone(QTimeZone::UTC) : QTimeZone::fromSecondsAheadOfUtc(offsetSeconds));
#else
    if (local)
        return QDateTime(d, t, Qt::LocalTime);
    return QDateTime(d, t, Qt::OffsetFromUTC, offsetSeconds);
#endif
}
} // namespace

qint64 parseMapTimestamp(const QString &raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty())
        return QDateTime::currentMSecsSinceEpoch();

    // MAP format: YYYYMMDDTHHMMSS or YYYYMMDDTHHMMSSZ (or with offset)
    static const QRegularExpression mapRe(R"(^(\d{4})(\d{2})(\d{2})T(\d{2})(\d{2})(\d{2})(Z|[+-]\d{4})?$)");
    if (const auto m = mapRe.match(s); m.hasMatch()) {
        const QDate d(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt());
        const QTime t(m.captured(4).toInt(), m.captured(5).toInt(), m.captured(6).toInt());
        const QString tz = m.captured(7);
        if (tz == "Z")
            return makeDateTime(d, t, 0, false).toMSecsSinceEpoch();
        if (tz.size() == 5) {
            const int sign = tz[0] == '-' ? -1 : 1;
            const int offset = sign * (tz.mid(1, 2).toInt() * 3600 + tz.mid(3, 2).toInt() * 60);
            return makeDateTime(d, t, offset, false).toMSecsSinceEpoch();
        }
        return makeDateTime(d, t, 0, true).toMSecsSinceEpoch();
    }

    const QDateTime iso = QDateTime::fromString(s, Qt::ISODate);
    if (iso.isValid())
        return iso.toMSecsSinceEpoch();
    return QDateTime::currentMSecsSinceEpoch();
}

QString formatMapTimestamp(qint64 epochMs) {
    return QDateTime::fromMSecsSinceEpoch(epochMs).toLocalTime().toString("yyyyMMdd'T'HHmmss");
}

QVector<ContactRecord> parseVCardStream(const QByteArray &data) {
    QString text = QString::fromUtf8(data);
    text.replace("\r\n", "\n");
    text.replace('\r', '\n');

    // RFC 2426 line unfolding: newline followed by single space or horizontal tab.
    QStringList unfolded;
    for (const QString &line : text.split('\n')) {
        if (!unfolded.isEmpty() && (line.startsWith(' ') || line.startsWith('\t')))
            unfolded.last().append(line.mid(1));
        else
            unfolded.append(line);
    }

    QVector<ContactRecord> contacts;
    bool inCard = false;
    ContactRecord current;
    QString fallbackName;
    QHash<QString, QString> groupLabels;
    QVector<QPair<QString, ContactEndpoint>> pendingEndpoints;

    auto flushCard = [&]() {
        if (!inCard)
            return;
        if (current.displayName.isEmpty())
            current.displayName = fallbackName;
        if (current.displayName.isEmpty())
            current.displayName = current.organization;

        for (auto &[group, ep] : pendingEndpoints) {
            if (!group.isEmpty() && groupLabels.contains(group))
                ep.label = groupLabels.value(group);
            bool dup = false;
            for (const auto &existing : current.endpoints) {
                if (existing.normalized == ep.normalized) {
                    dup = true;
                    break;
                }
            }
            if (!dup)
                current.endpoints.append(ep);
        }

        if (!current.endpoints.isEmpty()) {
            if (current.displayName.isEmpty())
                current.displayName = current.endpoints.first().rawAddress;
            contacts.append(current);
        }

        current = {};
        fallbackName.clear();
        groupLabels.clear();
        pendingEndpoints.clear();
    };

    for (const QString &line : unfolded) {
        const QString trimmed = line.trimmed();
        if (trimmed.compare("BEGIN:VCARD", Qt::CaseInsensitive) == 0) {
            inCard = true;
            current = {};
            fallbackName.clear();
            groupLabels.clear();
            pendingEndpoints.clear();
            continue;
        }
        if (trimmed.compare("END:VCARD", Qt::CaseInsensitive) == 0) {
            flushCard();
            inCard = false;
            continue;
        }
        if (!inCard)
            continue;

        const int colon = trimmed.indexOf(':');
        if (colon <= 0)
            continue;
        const QString lhs = trimmed.left(colon);
        const QString val = trimmed.mid(colon + 1).trimmed();
        if (val.isEmpty())
            continue;

        const QStringList params = lhs.split(';');
        QString propFull = params.first();
        QString group;
        QString propName = propFull;
        if (const int dot = propFull.indexOf('.'); dot > 0) {
            group = propFull.left(dot).toLower();
            propName = propFull.mid(dot + 1);
        }
        const QString propUpper = propName.toUpper();

        if (propUpper == "FN") {
            current.displayName = unescapeVCardText(val).trimmed();
        } else if (propUpper == "N") {
            // N:Family;Given;Additional;Prefix;Suffix
            const QStringList parts = val.split(';');
            QStringList nameParts;
            if (parts.size() > 1 && !parts[1].trimmed().isEmpty())
                nameParts.append(unescapeVCardText(parts[1].trimmed()));
            if (parts.size() > 2 && !parts[2].trimmed().isEmpty())
                nameParts.append(unescapeVCardText(parts[2].trimmed()));
            if (!parts.isEmpty() && !parts[0].trimmed().isEmpty())
                nameParts.append(unescapeVCardText(parts[0].trimmed()));
            fallbackName = nameParts.join(' ').trimmed();
        } else if (propUpper == "ORG") {
            current.organization = unescapeVCardText(val.section(';', 0, 0)).trimmed();
        } else if (propUpper == "X-ABLABEL" && !group.isEmpty()) {
            groupLabels.insert(group, cleanAppleLabel(unescapeVCardText(val)));
        } else if (propUpper == "TEL" || propUpper == "EMAIL") {
            const QString rawVal = unescapeVCardText(val).trimmed();
            if (!isValidRecipient(rawVal))
                continue;

            QString typeLabel;
            for (int i = 1; i < params.size(); ++i) {
                QString p = params[i].trimmed();
                if (p.startsWith("TYPE=", Qt::CaseInsensitive))
                    p = p.mid(5);
                for (const QString &tok : p.split(',')) {
                    const QString t = tok.trimmed().toUpper();
                    if (t.isEmpty() || t == "VOICE" || t == "PREF" || t == "INTERNET")
                        continue;
                    if (t == "CELL") typeLabel = QStringLiteral("Mobile");
                    else if (t == "IPHONE") typeLabel = QStringLiteral("iPhone");
                    else if (t == "HOME") typeLabel = QStringLiteral("Home");
                    else if (t == "WORK") typeLabel = QStringLiteral("Work");
                    else if (typeLabel.isEmpty()) typeLabel = tok.trimmed();
                }
            }

            ContactEndpoint ep;
            ep.rawAddress = rawVal;
            ep.normalized = normalizeAddress(rawVal);
            ep.kind = (propUpper == "EMAIL") ? QStringLiteral("email") : QStringLiteral("phone");
            ep.label = typeLabel;
            pendingEndpoints.append({group, ep});
        }
    }

    return contacts;
}

std::optional<AncsEvent> parseAncsNotificationSource(const QByteArray &data) {
    if (data.size() < 8)
        return std::nullopt;
    const auto *b = reinterpret_cast<const quint8 *>(data.constData());
    AncsEvent ev;
    ev.eventId = b[0];
    ev.eventFlags = b[1];
    ev.categoryId = b[2];
    ev.categoryCount = b[3];
    ev.uid = quint32(b[4]) | (quint32(b[5]) << 8) | (quint32(b[6]) << 16) | (quint32(b[7]) << 24);
    return ev;
}

QByteArray buildAncsGetAttributesCommand(quint32 uid) {
    QByteArray cmd;
    cmd.reserve(16);
    cmd.append(char(0x00)); // CommandIDGetNotificationAttributes
    cmd.append(char(uid & 0xFF));
    cmd.append(char((uid >> 8) & 0xFF));
    cmd.append(char((uid >> 16) & 0xFF));
    cmd.append(char((uid >> 24) & 0xFF));
    // AppIdentifier (0x00, no max-length)
    cmd.append(char(0x00));
    // Title (0x01, max 128 bytes)
    cmd.append(char(0x01));
    cmd.append(char(128 & 0xFF));
    cmd.append(char((128 >> 8) & 0xFF));
    // Subtitle (0x02, max 128 bytes)
    cmd.append(char(0x02));
    cmd.append(char(128 & 0xFF));
    cmd.append(char((128 >> 8) & 0xFF));
    // Message (0x03, max 1024 bytes)
    cmd.append(char(0x03));
    cmd.append(char(1024 & 0xFF));
    cmd.append(char((1024 >> 8) & 0xFF));
    // Date (0x05, no max-length)
    cmd.append(char(0x05));
    return cmd;
}

void AncsDataParser::reset() {
    m_buffer.clear();
}

QVector<AncsNotification> AncsDataParser::feed(const QByteArray &chunk, qint64 nowMs) {
    QVector<AncsNotification> out;
    m_buffer.append(chunk);

    // Every GetNotificationAttributes response we request contains exactly 5
    // attributes in order: AppId (0), Title (1), Subtitle (2), Message (3), Date (5).
    static constexpr quint8 kExpectedAttrs[5] = {0x00, 0x01, 0x02, 0x03, 0x05};

    while (m_buffer.size() >= 5) {
        const auto *b = reinterpret_cast<const quint8 *>(m_buffer.constData());
        if (b[0] != 0x00) {
            // Unexpected command ID: drop the corrupted prefix.
            m_buffer.clear();
            break;
        }
        const quint32 uid = quint32(b[1]) | (quint32(b[2]) << 8) | (quint32(b[3]) << 16) | (quint32(b[4]) << 24);
        int pos = 5;
        AncsNotification notif;
        notif.uid = uid;
        notif.receivedMs = nowMs;

        bool complete = true;
        bool corrupt = false;
        for (quint8 expectedId : kExpectedAttrs) {
            if (pos + 3 > m_buffer.size()) {
                complete = false;
                break;
            }
            const quint8 attrId = b[pos];
            const quint16 len = quint16(b[pos + 1]) | (quint16(b[pos + 2]) << 8);
            if (attrId != expectedId || len > 4096) {
                corrupt = true;
                break;
            }
            if (pos + 3 + len > m_buffer.size()) {
                complete = false;
                break;
            }
            const QString val = QString::fromUtf8(m_buffer.constData() + pos + 3, len);
            pos += 3 + len;
            switch (attrId) {
            case 0x00: notif.appId = val; break;
            case 0x01: notif.title = val; break;
            case 0x02: notif.subtitle = val; break;
            case 0x03: notif.message = val; break;
            case 0x05: notif.dateRaw = val; break;
            default: break;
            }
        }

        if (corrupt) {
            m_buffer.clear();
            break;
        }
        if (!complete)
            break;

        m_buffer.remove(0, pos);
        out.append(notif);
    }
    return out;
}

bool GroupCorrelator::bodyMatchesAncsPrefix(const QString &mapBody, const QString &ancsBody) {
    const QString m = mapBody.trimmed();
    QString a = ancsBody.trimmed();
    if (m.isEmpty() || a.isEmpty())
        return false;
    if (m == a)
        return true;

    // iOS truncates ANCS message attributes at 1024 (or 256) UTF-8 bytes,
    // potentially leaving a trailing U+FFFD if cut mid-codepoint.
    if (a.endsWith(QChar(0xFFFD)))
        a.chop(1);
    const QByteArray mUtf8 = m.toUtf8();
    const QByteArray aUtf8 = a.toUtf8();
    if (aUtf8.isEmpty() || aUtf8.size() >= mUtf8.size())
        return false;
    const bool nearCap = (aUtf8.size() >= 1020 && aUtf8.size() <= 1024) ||
                         (aUtf8.size() >= 252 && aUtf8.size() <= 256);
    return nearCap && mUtf8.startsWith(aUtf8);
}

QStringList GroupCorrelator::parseUnnamedParticipants(const QString &subtitle) {
    QString s = canonicalGroupText(subtitle);
    // English iOS unnamed group format: "To you & Alice" or "To you, Alice & Bob"
    static const QRegularExpression prefixRe(R"(^To\s+you\s*[,&]\s*)", QRegularExpression::CaseInsensitiveOption);
    if (!prefixRe.match(s).hasMatch())
        return {};
    s.remove(prefixRe);
    static const QRegularExpression splitRe(R"(\s*(?:,|&|\band\b)\s*)", QRegularExpression::CaseInsensitiveOption);
    QStringList names;
    for (const QString &part : s.split(splitRe, Qt::SkipEmptyParts)) {
        const QString clean = part.trimmed();
        if (!clean.isEmpty() && !names.contains(clean))
            names.append(clean);
    }
    return names;
}

void GroupCorrelator::recordNotification(const AncsNotification &notif) {
    if (notif.appId != "com.apple.MobileSMS")
        return;
    prune(notif.receivedMs);
    if (m_pending.size() >= 64)
        m_pending.removeFirst();
    m_pending.append(notif);
}

void GroupCorrelator::prune(qint64 nowMs) {
    constexpr qint64 kWindowMs = 45000;
    m_pending.erase(std::remove_if(m_pending.begin(), m_pending.end(),
                                   [nowMs](const AncsNotification &n) {
                                       return nowMs - n.receivedMs > kWindowMs;
                                   }),
                    m_pending.end());
}

void GroupCorrelator::clear() {
    m_pending.clear();
}

GroupMatch GroupCorrelator::matchIncoming(const QString &body, qint64 nowMs) {
    prune(nowMs);
    int matchIdx = -1;
    int matchCount = 0;
    for (int i = 0; i < m_pending.size(); ++i) {
        if (bodyMatchesAncsPrefix(body, m_pending[i].message)) {
            matchIdx = i;
            ++matchCount;
        }
    }
    if (matchCount != 1)
        return {};

    const AncsNotification matched = m_pending.takeAt(matchIdx);
    const QString subtitle = canonicalGroupText(matched.subtitle);
    GroupMatch out;
    out.notificationSeen = true;
    if (subtitle.isEmpty())
        return out;

    out.matched = true;
    const QStringList unnamed = parseUnnamedParticipants(subtitle);
    if (!unnamed.isEmpty()) {
        out.isUnnamedGroup = true;
        out.participantNames = unnamed;
        if (!matched.title.trimmed().isEmpty() && !out.participantNames.contains(matched.title.trimmed()))
            out.participantNames.prepend(matched.title.trimmed());
        QStringList sorted = out.participantNames;
        sorted.sort();
        out.groupKey = QStringLiteral("group:unnamed:") + sorted.join('|');
        out.displayTitle = out.participantNames.join(", ");
    } else {
        out.isUnnamedGroup = false;
        out.groupKey = QStringLiteral("group:named:") + subtitle;
        out.displayTitle = subtitle;
    }
    return out;
}

} // namespace blue
