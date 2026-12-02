#include "models.h"

#include <QDateTime>
#include <QLocale>
#include <QSet>

namespace blue {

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
    case TitleRole: return t.title;
    case SubtitleRole: return t.subtitle;
    case PreviewRole: return t.lastPreview;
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
    for (int i = start; i < n; ++i)
        m_meta[i].date = QDateTime::fromMSecsSinceEpoch(m_messages[i].timestampMs).date();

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
    case SenderNameRole: return m.senderName.isEmpty() ? m.senderAddress : m.senderName;
    case BodyRole: return m.body;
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
