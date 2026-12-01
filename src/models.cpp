#include "models.h"

#include <QDateTime>
#include <QLocale>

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
    beginResetModel();
    m_threads = std::move(threads);
    endResetModel();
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

QVariant MessageListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_messages.size())
        return {};
    const int row = index.row();
    const StoredMessage &m = m_messages[row];

    auto sameCluster = [](const StoredMessage &a, const StoredMessage &b) {
        if (a.direction != b.direction)
            return false;
        if (a.direction == "in" && a.senderAddress != b.senderAddress)
            return false;
        const QDateTime da = QDateTime::fromMSecsSinceEpoch(a.timestampMs);
        const QDateTime db = QDateTime::fromMSecsSinceEpoch(b.timestampMs);
        return da.date() == db.date() && qAbs(b.timestampMs - a.timestampMs) <= 180000;
    };

    const bool withPrev = row > 0 && sameCluster(m_messages[row - 1], m);
    const bool withNext = row + 1 < m_messages.size() && sameCluster(m, m_messages[row + 1]);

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
        return m_isGroup && m.direction == "in" && !withPrev;
    case ShowDateSeparatorRole: {
        if (row == 0)
            return true;
        const QDate prevDate = QDateTime::fromMSecsSinceEpoch(m_messages[row - 1].timestampMs).date();
        const QDate curDate = QDateTime::fromMSecsSinceEpoch(m.timestampMs).date();
        return prevDate != curDate;
    }
    case DateLabelRole: {
        const QDate curDate = QDateTime::fromMSecsSinceEpoch(m.timestampMs).date();
        const QDate today = QDate::currentDate();
        if (curDate == today)
            return tr("Today");
        if (curDate == today.addDays(-1))
            return tr("Yesterday");
        return QLocale().toString(curDate, QLocale::LongFormat);
    }
    case GroupedWithPrevRole: return withPrev;
    case GroupedWithNextRole: return withNext;
    case ShowTimestampRole:
        return !withNext || (m.direction == "out" && m.status != "sent");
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
    beginResetModel();
    m_messages = std::move(messages);
    m_isGroup = isGroup;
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
