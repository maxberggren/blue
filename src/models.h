#pragma once

#include "store.h"
#include "transport.h"

#include <QAbstractListModel>
#include <QDate>
#include <QSet>

namespace blue {

class ThreadListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        ThreadKeyRole = Qt::UserRole + 1,
        TitleRole,
        SubtitleRole,
        PreviewRole,
        TimestampMsRole,
        UnreadCountRole,
        IsGroupRole,
        GroupConfirmedRole,
        PinnedRole,
        InitialsRole,
    };

    explicit ThreadListModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setThreads(QVector<StoredThread> threads);
    const QVector<StoredThread> &threads() const { return m_threads; }
    int indexOfKey(const QString &key) const;

private:
    QVector<StoredThread> m_threads;
};

// Selected messages as text for the clipboard: plain text for chats and
// terminals, HTML (bold names, muted times) for docs and email.
struct ClipboardTranscript {
    QString plain;
    QString html;
};
// messages in chronological order. directName names the other person in a
// direct conversation; meLabel names your own messages.
ClipboardTranscript formatTranscript(const QVector<StoredMessage> &messages, bool isGroup,
                                     const QString &directName, const QString &meLabel);

// Shows symbols that iPhone draws as colour emoji (❤ ☀ ☺ ✌ …) as emoji
// here too, by adding the emoji variation selector where the sender left
// it out. Explicit text-style symbols (U+FE0E) are left alone.
QString withEmojiPresentation(const QString &text);

// Turns web links in a message into short, clickable rich-text links
// (link icon + "host/path…", like Slack). Returns an empty string when the
// text has no links, so plain messages stay plain text.
QString linkifyMessage(const QString &text, const QString &linkColor, const QString &iconSource);
// Text copied out of a linkified message: link icons dropped and every
// complete short link label replaced by its full address from body.
QString expandLinkLabels(const QString &copiedText, const QString &body);
// "https://www.kappahl.com/sv-se/barn/x?utm=…" → "kappahl.com/sv-se/barn/x"
QString shortLinkLabel(const QString &url, int maxChars = 42);

class MessageListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        DirectionRole,
        SenderAddressRole,
        SenderNameRole,
        BodyRole,
        TimestampMsRole,
        ReadRole,
        StatusRole,
        ShowSenderRole,
        ShowDateSeparatorRole,
        DateLabelRole,
        GroupedWithPrevRole,
        GroupedWithNextRole,
        ShowTimestampRole,
        SelectedRole,
    };

    explicit MessageListModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setMessages(QVector<StoredMessage> messages, bool isGroup);

    // Multi-select for copying (cleared when another conversation is shown).
    void toggleSelected(qint64 id);
    void selectRange(qint64 anchorId, qint64 id);
    void selectAll();
    void clearSelection();
    int selectedCount() const { return int(m_selected.size()); }
    QVector<StoredMessage> selectedMessages() const; // chronological
    bool isGroup() const { return m_isGroup; }

signals:
    void selectionChanged();

private:
    int storageIndexOf(qint64 id) const;
    void emitSelectedChanged(int storageIndex);

    struct RowMeta {
        QDate date;
        bool withPrev = false;
        bool withNext = false;
        bool showDateSeparator = false;
    };
    void recomputeMeta(int fromRow = 0);

    QVector<StoredMessage> m_messages;
    QVector<RowMeta> m_meta;
    bool m_isGroup = false;
    QSet<qint64> m_selected;
};

class DeviceListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        AddressRole = Qt::UserRole + 1,
        NameRole,
        PairedRole,
        TrustedRole,
        ConnectedRole,
        IsAppleRole,
        IsSelectedRole,
    };

    explicit DeviceListModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setDevices(QVector<BluetoothDeviceInfo> devices, const QString &selectedAddress);

private:
    QVector<BluetoothDeviceInfo> m_devices;
    QString m_selectedAddress;
};

class ContactListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        DisplayNameRole = Qt::UserRole + 1,
        AddressRole,
        NormalizedRole,
        KindRole,
        LabelRole,
        InitialsRole,
    };

    struct ContactRow {
        QString displayName;
        QString address;
        QString normalized;
        QString kind;
        QString label;
    };

    explicit ContactListModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setContacts(const QVector<StoredContact> &contacts);

private:
    QVector<ContactRow> m_rows;
};

} // namespace blue
