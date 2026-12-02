#include "models.h"

#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

namespace blue {

namespace {
const QRegularExpression &linkPattern() {
    static const QRegularExpression re(
        QStringLiteral(R"((?:https?://|www\.)[^\s<>"]+)"),
        QRegularExpression::CaseInsensitiveOption);
    return re;
}

// Sentence punctuation right after a link isn't part of it; a closing
// bracket only is when the link has the matching opening one.
QString trimLinkEnd(QString url) {
    while (!url.isEmpty()) {
        const QChar c = url.back();
        if (QStringLiteral(".,;:!?'\u2019\u201d*").contains(c)) {
            url.chop(1);
        } else if (c == QLatin1Char(')') && url.count(QLatin1Char('(')) < url.count(QLatin1Char(')'))) {
            url.chop(1);
        } else if (c == QLatin1Char(']') && url.count(QLatin1Char('[')) < url.count(QLatin1Char(']'))) {
            url.chop(1);
        } else {
            break;
        }
    }
    return url;
}

QString escapeText(const QString &text) {
    return text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
}
} // namespace

QString withEmojiPresentation(const QString &text) {
    // Symbols whose default is text style but that iOS shows as emoji.
    static const QString symbols = QStringLiteral(
        "\u2764\u2763\u2665\u2660\u2663\u2666\u2600\u2601\u2602\u2603\u263A\u2639\u270C\u261D\u270D"
        "\u2714\u2716\u2744\u2708\u260E\u2709\u270F\u267B\u26A0\u2618\u2622\u2623\u262E\u262F"
        "\u2620\u2640\u2642\u26A7\u2728");
    QString out;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (out.isNull() && symbols.contains(c))
            out = text.left(i);
        if (!out.isNull())
            out += c;
        if (symbols.contains(c)) {
            const QChar next = i + 1 < text.size() ? text.at(i + 1) : QChar();
            if (next != QChar(0xFE0F) && next != QChar(0xFE0E))
                out += QChar(0xFE0F);
        }
    }
    return out.isNull() ? text : out;
}

namespace {
bool isEmojiCodepoint(char32_t cp) {
    if ((cp >= 0x1F000 && cp <= 0x1FAFF) ||
        (cp >= 0x2600 && cp <= 0x27BF) ||
        (cp >= 0x231A && cp <= 0x23FF) ||
        (cp >= 0x2B05 && cp <= 0x2B55) ||
        (cp >= 0x25AA && cp <= 0x25FE) ||
        (cp >= 0x2194 && cp <= 0x21AA)) {
        return true;
    }
    switch (cp) {
    case 0x00A9:
    case 0x00AE:
    case 0x203C:
    case 0x2049:
    case 0x2122:
    case 0x2139:
    case 0x24C2:
    case 0x3030:
    case 0x303D:
    case 0x3297:
    case 0x3299:
        return true;
    default:
        return false;
    }
}

bool isRegionalIndicator(char32_t cp) {
    return cp >= 0x1F1E6 && cp <= 0x1F1FF;
}

bool isSkinToneModifier(char32_t cp) {
    return cp >= 0x1F3FB && cp <= 0x1F3FF;
}

bool isKeycapBase(char32_t cp) {
    return (cp >= U'0' && cp <= U'9') || cp == U'#' || cp == U'*';
}
} // namespace

bool isEmojiOnlyMessage(const QString &text) {
    const QList<uint> cps = text.toUcs4();
    int emojiCount = 0;
    const qsizetype n = cps.size();
    qsizetype i = 0;

    while (i < n) {
        const char32_t cp = cps[i];
        if (QChar::isSpace(cp)) {
            ++i;
            continue;
        }
        // Keycap sequence: [0-9#*] + optional FE0F + 20E3.
        if (isKeycapBase(cp)) {
            qsizetype j = i + 1;
            if (j < n && cps[j] == 0xFE0F)
                ++j;
            if (j < n && cps[j] == 0x20E3) {
                ++emojiCount;
                if (emojiCount > 3)
                    return false;
                i = j + 1;
                continue;
            }
            return false;
        }
        // Regional indicator flag pair (e.g. 🇸🇪).
        if (isRegionalIndicator(cp)) {
            if (i + 1 >= n || !isRegionalIndicator(cps[i + 1]))
                return false;
            ++emojiCount;
            if (emojiCount > 3)
                return false;
            i += 2;
            continue;
        }
        if (!isEmojiCodepoint(cp))
            return false;

        // Consume one emoji cluster (base + variation selector / skin tone / tags / ZWJ chains).
        ++emojiCount;
        if (emojiCount > 3)
            return false;
        ++i;
        while (i < n) {
            const char32_t mod = cps[i];
            if (mod == 0xFE0F || isSkinToneModifier(mod) || (mod >= 0xE0020 && mod <= 0xE007F)) {
                ++i;
                continue;
            }
            if (mod == 0x200D) {
                // ZWJ joins the following emoji into this same cluster.
                if (i + 1 >= n || !isEmojiCodepoint(cps[i + 1]))
                    return false;
                i += 2;
                continue;
            }
            break;
        }
    }
    return emojiCount >= 1 && emojiCount <= 3;
}

QString shortLinkLabel(const QString &url, int maxChars) {
    const QUrl u = QUrl::fromUserInput(url);
    QString host = u.host();
    if (host.startsWith(QStringLiteral("www."), Qt::CaseInsensitive))
        host = host.mid(4);
    if (host.isEmpty())
        return url.left(maxChars);
    QString path = u.path(QUrl::FullyDecoded);
    while (path.endsWith(QLatin1Char('/')))
        path.chop(1);
    QString label = host + path;
    if (label.size() > maxChars)
        label = label.left(maxChars - 1).trimmed() + QChar(0x2026);
    return label;
}

QString expandLinkLabels(const QString &copiedText, const QString &body) {
    QString out = copiedText;
    // The icon is an object replacement character, followed by a thin space.
    static const QRegularExpression icon(QStringLiteral("\\x{FFFC}[\\x{2009} ]?"));
    out.remove(icon);
    auto it = linkPattern().globalMatch(body);
    while (it.hasNext()) {
        const QString url = trimLinkEnd(it.next().captured(0));
        if (url.size() < 8)
            continue;
        const QString label = shortLinkLabel(url);
        const qsizetype at = out.indexOf(label);
        if (at >= 0)
            out.replace(at, label.size(), url);
    }
    return out;
}

QString linkifyMessage(const QString &text, const QString &linkColor, const QString &iconSource) {
    QString out;
    qsizetype last = 0;
    bool any = false;
    auto it = linkPattern().globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString url = trimLinkEnd(m.captured(0));
        if (url.size() < 8)
            continue;
        any = true;
        out += escapeText(text.mid(last, m.capturedStart() - last));
        QString href = url;
        if (!href.contains(QStringLiteral("://")))
            href.prepend(QStringLiteral("https://"));
        out += QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:none\">"
                              "<img src=\"%3\" width=\"13\" height=\"13\" style=\"vertical-align:middle\">"
                              "&#8201;%4</a>")
                   .arg(href.toHtmlEscaped(), linkColor, iconSource, shortLinkLabel(url).toHtmlEscaped());
        last = m.capturedStart() + url.size();
    }
    if (!any)
        return {};
    out += escapeText(text.mid(last));
    return out;
}


namespace {

QString initialsFor(const QString &title) {
    const QString trimmed = title.trimmed();
    if (trimmed.isEmpty())
        return QStringLiteral("?");
    const QStringList parts = trimmed.split(' ', Qt::SkipEmptyParts);
    if (parts.size() >= 2 && parts[0][0].isLetter() && parts[1][0].isLetter())
        return (QString(parts[0][0]) + QString(parts[1][0])).toUpper();
    if (trimmed[0].isLetterOrNumber())
        return trimmed.left(2).toUpper();
    return QStringLiteral("#");
}

} // namespace

int ThreadListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_threads.size();
}

QVariant ThreadListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_threads.size())
        return {};
    const StoredThread &t = m_threads[index.row()];
    switch (role) {
    case ThreadKeyRole: return t.threadKey;
    case TitleRole: return withEmojiPresentation(t.title);
    case SubtitleRole: return t.subtitle;
    case PreviewRole: return withEmojiPresentation(t.lastPreview);
    case TimestampMsRole: return t.lastMessageMs;
    case UnreadCountRole: return t.unreadCount;
    case IsGroupRole: return t.isGroup;
    case GroupConfirmedRole: return t.groupConfirmed;
    case PinnedRole: return t.pinned;
    case InitialsRole: return initialsFor(t.title);
    default: return {};
    }
}

QHash<int, QByteArray> ThreadListModel::roleNames() const {
    return {
        {ThreadKeyRole, "threadKey"},
        {TitleRole, "title"},
        {SubtitleRole, "subtitle"},
        {PreviewRole, "preview"},
        {TimestampMsRole, "timestampMs"},
        {UnreadCountRole, "unreadCount"},
        {IsGroupRole, "isGroup"},
        {GroupConfirmedRole, "groupConfirmed"},
        {PinnedRole, "pinned"},
        {InitialsRole, "initials"},
    };
}

void ThreadListModel::setThreads(QVector<StoredThread> threads) {
    if (m_threads.isEmpty()) {
        if (threads.isEmpty())
            return;
        beginInsertRows(QModelIndex(), 0, threads.size() - 1);
        m_threads = std::move(threads);
        endInsertRows();
        return;
    }

    QSet<QString> incomingKeys;
    incomingKeys.reserve(threads.size());
    for (const auto &t : threads)
        incomingKeys.insert(t.threadKey);

    // 1. Remove rows no longer present.
    for (int i = m_threads.size() - 1; i >= 0; --i) {
        if (!incomingKeys.contains(m_threads[i].threadKey)) {
            beginRemoveRows(QModelIndex(), i, i);
            m_threads.removeAt(i);
            endRemoveRows();
        }
    }

    // 2. Reconcile order, inserts, and in-place field updates.
    for (int target = 0; target < threads.size(); ++target) {
        const StoredThread &inc = threads[target];
        int cur = -1;
        for (int j = target; j < m_threads.size(); ++j) {
            if (m_threads[j].threadKey == inc.threadKey) {
                cur = j;
                break;
            }
        }
        if (cur < 0) {
            beginInsertRows(QModelIndex(), target, target);
            m_threads.insert(target, inc);
            endInsertRows();
        } else {
            if (cur != target) {
                beginMoveRows(QModelIndex(), cur, cur, QModelIndex(), target);
                m_threads.move(cur, target);
                endMoveRows();
            }
            const StoredThread &old = m_threads[target];
            const bool changed = old.title != inc.title ||
                                 old.subtitle != inc.subtitle ||
                                 old.lastPreview != inc.lastPreview ||
                                 old.lastMessageMs != inc.lastMessageMs ||
                                 old.unreadCount != inc.unreadCount ||
                                 old.isGroup != inc.isGroup ||
                                 old.groupConfirmed != inc.groupConfirmed ||
                                 old.pinned != inc.pinned;
            if (changed) {
                m_threads[target] = inc;
                const QModelIndex idx = index(target);
                emit dataChanged(idx, idx);
            }
        }
    }
}

int ThreadListModel::indexOfKey(const QString &key) const {
    for (int i = 0; i < m_threads.size(); ++i)
        if (m_threads[i].threadKey == key)
            return i;
    return -1;
}

int MessageListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_messages.size();
}

void MessageListModel::recomputeMeta(int fromRow) {
    const int n = m_messages.size();
    m_meta.resize(n);
    const int start = qMax(0, fromRow);
    for (int i = start; i < n; ++i) {
        m_meta[i].date = QDateTime::fromMSecsSinceEpoch(m_messages[i].timestampMs).date();
        m_meta[i].emojiOnly = isEmojiOnlyMessage(m_messages[i].body);
    }

    auto sameCluster = [&](int a, int b) {
        const StoredMessage &ma = m_messages[a];
        const StoredMessage &mb = m_messages[b];
        if (ma.direction != mb.direction)
            return false;
        if (ma.direction == "in" && ma.senderAddress != mb.senderAddress)
            return false;
        return m_meta[a].date == m_meta[b].date && qAbs(mb.timestampMs - ma.timestampMs) <= 180000;
    };

    const int relStart = qMax(0, start - 1);
    for (int i = relStart; i < n; ++i) {
        m_meta[i].withPrev = i > 0 && sameCluster(i - 1, i);
        m_meta[i].withNext = i + 1 < n && sameCluster(i, i + 1);
        m_meta[i].showDateSeparator = (i == 0) || (m_meta[i - 1].date != m_meta[i].date);
    }
}

QVariant MessageListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_messages.size())
        return {};
    // Row 0 is the newest message: the chat view lays out bottom-to-top so it
    // opens at the latest message without scrolling.
    const int row = m_messages.size() - 1 - index.row();
    const StoredMessage &m = m_messages[row];
    const RowMeta &meta = m_meta[row];

    switch (role) {
    case IdRole: return m.id;
    case DirectionRole: return m.direction;
    case SenderAddressRole: return m.senderAddress;
    case SenderNameRole: return withEmojiPresentation(m.senderName.isEmpty() ? m.senderAddress : m.senderName);
    case BodyRole: return withEmojiPresentation(m.body);
    case TimestampMsRole: return m.timestampMs;
    case ReadRole: return m.read;
    case StatusRole: return m.status;
    case ShowSenderRole:
        return m_isGroup && m.direction == "in" && !meta.withPrev;
    case ShowDateSeparatorRole:
        return meta.showDateSeparator;
    case DateLabelRole: {
        const QDate today = QDate::currentDate();
        if (meta.date == today)
            return tr("Today");
        if (meta.date == today.addDays(-1))
            return tr("Yesterday");
        return QLocale().toString(meta.date, QLocale::LongFormat);
    }
    case GroupedWithPrevRole: return meta.withPrev;
    case GroupedWithNextRole: return meta.withNext;
    case ShowTimestampRole:
        return !meta.withNext || (m.direction == "out" && m.status != "sent");
    case EmojiOnlyRole: return meta.emojiOnly;
    default: return {};
    }
}

QHash<int, QByteArray> MessageListModel::roleNames() const {
    return {
        {IdRole, "messageId"},
        {DirectionRole, "direction"},
        {SenderAddressRole, "senderAddress"},
        {SenderNameRole, "senderName"},
        {BodyRole, "body"},
        {TimestampMsRole, "timestampMs"},
        {ReadRole, "read"},
        {StatusRole, "status"},
        {ShowSenderRole, "showSender"},
        {ShowDateSeparatorRole, "showDateSeparator"},
        {DateLabelRole, "dateLabel"},
        {GroupedWithPrevRole, "groupedWithPrev"},
        {GroupedWithNextRole, "groupedWithNext"},
        {ShowTimestampRole, "showTimestamp"},
        {EmojiOnlyRole, "emojiOnly"},
    };
}

void MessageListModel::setMessages(QVector<StoredMessage> messages, bool isGroup) {
    // Fast path: same thread with in-place status/read updates and/or appended tail.
    if (m_isGroup == isGroup && !m_messages.isEmpty() && messages.size() >= m_messages.size()) {
        bool prefixMatch = true;
        for (int i = 0; i < m_messages.size(); ++i) {
            if (m_messages[i].id != messages[i].id) {
                prefixMatch = false;
                break;
            }
        }
        if (prefixMatch) {
            const int oldCount = m_messages.size();
            for (int i = 0; i < oldCount; ++i) {
                if (m_messages[i].status != messages[i].status ||
                    m_messages[i].read != messages[i].read ||
                    m_messages[i].body != messages[i].body ||
                    m_messages[i].senderName != messages[i].senderName) {
                    m_messages[i] = messages[i];
                    m_meta[i].emojiOnly = isEmojiOnlyMessage(m_messages[i].body);
                    const QModelIndex idx = index(oldCount - 1 - i);
                    emit dataChanged(idx, idx);
                }
            }
            if (messages.size() > oldCount) {
                // New messages are newest, so they go in at row 0.
                beginInsertRows(QModelIndex(), 0, messages.size() - oldCount - 1);
                for (int i = oldCount; i < messages.size(); ++i)
                    m_messages.append(messages[i]);
                recomputeMeta(oldCount);
                endInsertRows();
                if (oldCount > 0) {
                    const QModelIndex prev = index(messages.size() - oldCount); // the previous newest
                    emit dataChanged(prev, prev, {GroupedWithNextRole, ShowTimestampRole});
                }
            }
            return;
        }
    }

    beginResetModel();
    m_messages = std::move(messages);
    m_isGroup = isGroup;
    recomputeMeta(0);
    endResetModel();
}

StoredMessage MessageListModel::messageAtRow(int row) const {
    if (row < 0 || row >= m_messages.size())
        return {};
    return m_messages[m_messages.size() - 1 - row];
}

ClipboardTranscript formatTranscript(const QVector<StoredMessage> &messages, bool isGroup,
                                     const QString &directName, const QString &meLabel) {
    ClipboardTranscript out;
    const QLocale loc;
    QDate lastDate;
    QString lastSender;
    qint64 lastMs = 0;
    QStringList plain;
    QString html;
    const bool spansDays = !messages.isEmpty() &&
        QDateTime::fromMSecsSinceEpoch(messages.first().timestampMs).date() !=
        QDateTime::fromMSecsSinceEpoch(messages.last().timestampMs).date();

    for (const StoredMessage &m : messages) {
        const QDateTime dt = QDateTime::fromMSecsSinceEpoch(m.timestampMs);
        QString sender;
        if (m.direction == QStringLiteral("out"))
            sender = meLabel;
        else if (isGroup)
            sender = m.senderName.isEmpty() ? m.senderAddress : m.senderName;
        else
            sender = directName.isEmpty() ? m.senderAddress : directName;

        // A date line whenever the day changes (and once at the top when the
        // selection covers several days or isn't from today).
        const bool newDay = dt.date() != lastDate;
        if (newDay && (spansDays || dt.date() != QDate::currentDate() || !lastDate.isNull())) {
            const QString day = loc.toString(dt.date(), QLocale::LongFormat);
            if (!plain.isEmpty())
                plain.append(QString());
            plain.append(QStringLiteral("— %1 —").arg(day));
            html += QStringLiteral("<p style=\"color:#888888;margin:12px 0 4px 0\"><i>%1</i></p>").arg(day.toHtmlEscaped());
        }
        // Consecutive messages from the same person within a few minutes share a name line.
        const bool newBlock = newDay || sender != lastSender || m.timestampMs - lastMs > 5 * 60 * 1000;
        const QString time = loc.toString(dt.time(), QLocale::ShortFormat);
        if (newBlock) {
            if (!plain.isEmpty())
                plain.append(QString());
            plain.append(QStringLiteral("%1, %2:").arg(sender, time));
            html += QStringLiteral("<p style=\"margin:8px 0 0 0\"><b>%1</b> <span style=\"color:#888888\">%2</span></p>")
                        .arg(sender.toHtmlEscaped(), time.toHtmlEscaped());
        }
        plain.append(m.body);
        html += QStringLiteral("<p style=\"margin:2px 0 0 0\">%1</p>")
                    .arg(m.body.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
        lastDate = dt.date();
        lastSender = sender;
        lastMs = m.timestampMs;
    }
    out.plain = plain.join(QLatin1Char('\n'));
    out.html = html;
    return out;
}

int DeviceListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_devices.size();
}

QVariant DeviceListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_devices.size())
        return {};
    const BluetoothDeviceInfo &d = m_devices[index.row()];
    switch (role) {
    case AddressRole: return d.address;
    case NameRole: return d.name;
    case PairedRole: return d.paired;
    case TrustedRole: return d.trusted;
    case ConnectedRole: return d.connected;
    case IsAppleRole: return d.isAppleLikely;
    case IsSelectedRole: return !m_selectedAddress.isEmpty() && d.address.compare(m_selectedAddress, Qt::CaseInsensitive) == 0;
    default: return {};
    }
}

QHash<int, QByteArray> DeviceListModel::roleNames() const {
    return {
        {AddressRole, "address"},
        {NameRole, "name"},
        {PairedRole, "paired"},
        {TrustedRole, "trusted"},
        {ConnectedRole, "connected"},
        {IsAppleRole, "isApple"},
        {IsSelectedRole, "isSelected"},
    };
}

void DeviceListModel::setDevices(QVector<BluetoothDeviceInfo> devices, const QString &selectedAddress) {
    const bool selectionChanged = (m_selectedAddress != selectedAddress);
    m_selectedAddress = selectedAddress;

    // Remove rows whose address is no longer present.
    QHash<QString, BluetoothDeviceInfo> incomingByAddr;
    incomingByAddr.reserve(devices.size());
    for (const auto &d : devices)
        incomingByAddr.insert(d.address, d);

    for (int i = m_devices.size() - 1; i >= 0; --i) {
        if (!incomingByAddr.contains(m_devices[i].address)) {
            beginRemoveRows(QModelIndex(), i, i);
            m_devices.removeAt(i);
            endRemoveRows();
        }
    }

    // Update existing rows in place without disturbing ListView scroll position.
    QHash<QString, int> existingIndex;
    existingIndex.reserve(m_devices.size());
    for (int i = 0; i < m_devices.size(); ++i) {
        const QString &addr = m_devices[i].address;
        existingIndex.insert(addr, i);
        const BluetoothDeviceInfo &fresh = incomingByAddr.value(addr);
        const BluetoothDeviceInfo &cur = m_devices[i];
        const bool rowChanged = selectionChanged ||
                                cur.name != fresh.name ||
                                cur.paired != fresh.paired ||
                                cur.trusted != fresh.trusted ||
                                cur.connected != fresh.connected ||
                                cur.isAppleLikely != fresh.isAppleLikely;
        if (rowChanged) {
            m_devices[i] = fresh;
            const QModelIndex idx = index(i, 0);
            emit dataChanged(idx, idx);
        }
    }

    // Insert newly discovered devices in sorted order (Apple/paired at top, others appended).
    for (int targetPos = 0; targetPos < devices.size(); ++targetPos) {
        const BluetoothDeviceInfo &d = devices[targetPos];
        if (existingIndex.contains(d.address))
            continue;
        const int insertAt = (d.isAppleLikely || d.paired || d.address == m_selectedAddress)
                                 ? qMin(targetPos, m_devices.size())
                                 : m_devices.size();
        beginInsertRows(QModelIndex(), insertAt, insertAt);
        m_devices.insert(insertAt, d);
        endInsertRows();
        existingIndex.insert(d.address, insertAt);
    }
}

int ContactListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_rows.size();
}

QVariant ContactListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const ContactRow &r = m_rows[index.row()];
    switch (role) {
    case DisplayNameRole: return r.displayName;
    case AddressRole: return r.address;
    case NormalizedRole: return r.normalized;
    case KindRole: return r.kind;
    case LabelRole: return r.label;
    case InitialsRole: return initialsFor(r.displayName);
    default: return {};
    }
}

QHash<int, QByteArray> ContactListModel::roleNames() const {
    return {
        {DisplayNameRole, "displayName"},
        {AddressRole, "address"},
        {NormalizedRole, "normalized"},
        {KindRole, "kind"},
        {LabelRole, "label"},
        {InitialsRole, "initials"},
    };
}

void ContactListModel::setContacts(const QVector<StoredContact> &contacts) {
    beginResetModel();
    m_rows.clear();
    for (const StoredContact &c : contacts) {
        for (const ContactEndpoint &ep : c.endpoints) {
            ContactRow r;
            r.displayName = c.displayName;
            r.address = ep.rawAddress;
            r.normalized = ep.normalized;
            r.kind = ep.kind;
            r.label = ep.label;
            m_rows.append(r);
        }
    }
    endResetModel();
}

} // namespace blue
