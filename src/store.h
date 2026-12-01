#pragma once

#include "protocol.h"

#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>

struct sqlite3;

namespace blue {

struct StoredContact {
    qint64 id = 0;
    QString displayName;
    QString organization;
    QVector<ContactEndpoint> endpoints;
};

struct StoredThread {
    QString threadKey;
    QString title;
    QString subtitle;
    bool isGroup = false;
    QStringList replyAddresses;
    bool groupConfirmed = false;
    bool pinned = false;
    qint64 lastMessageMs = 0;
    QString lastPreview;
    int unreadCount = 0;
};

struct StoredMessage {
    qint64 id = 0;
    QString dedupeKey;
    QString threadKey;
    QString direction;     // "in" or "out"
    QString senderAddress;
    QString senderName;
    QString body;
    qint64 timestampMs = 0;
    bool read = true;
    QString status;        // "received", "sending", "sent", "uncertain", "failed"
    QString mapHandle;
};

struct SearchMatch {
    QString threadKey;
    QString threadTitle;
    StoredMessage message;
};

class Store {
public:
    Store() = default;
    ~Store();

    Store(const Store &) = delete;
    Store &operator=(const Store &) = delete;

    bool open(const QString &dbPath, QString *errorOut = nullptr);
    void close();
    bool isOpen() const { return m_db != nullptr; }

    QString meta(const QString &key, const QString &defaultValue = {}) const;
    bool setMeta(const QString &key, const QString &value);

    bool replaceContacts(const QVector<ContactRecord> &contacts);
    QVector<StoredContact> listContacts(const QString &query = {}) const;
    std::optional<StoredContact> findUniqueContactForAddress(const QString &address) const;
    QString resolveSingleAddressForName(const QString &name) const;
    int contactCount() const;

    // Resolves or creates the conversation key for an incoming or outgoing
    // direct address, combining phone & email when they belong unambiguously
    // to one synced contact.
    QString resolveDirectThreadKey(const QString &address, QString *displayTitleOut = nullptr) const;

    // Inserts an incoming message if its dedupe key isn't already stored.
    // Returns true if a new message was inserted.
    bool recordIncomingMessage(const QString &threadKey,
                               const QString &threadTitle,
                               bool isGroup,
                               const QStringList &replyAddresses,
                               const QString &senderAddress,
                               const QString &senderName,
                               const QString &body,
                               qint64 timestampMs,
                               bool read,
                               const QString &mapHandle,
                               bool *insertedOut = nullptr);

    qint64 recordOutgoingMessage(const QString &threadKey,
                                 const QString &threadTitle,
                                 bool isGroup,
                                 const QStringList &recipients,
                                 const QString &body,
                                 qint64 timestampMs,
                                 const QString &status = QStringLiteral("sending"));

    bool updateMessageStatus(qint64 messageId, const QString &status);
    QStringList markThreadRead(const QString &threadKey);
    bool markMapHandleRead(const QString &mapHandle);
    bool setThreadGroupRoster(const QString &threadKey, const QStringList &recipients, bool confirmed);
    bool toggleThreadPinned(const QString &threadKey);
    bool deleteThread(const QString &threadKey);
    bool ensureDirectThread(const QString &address, const QString &displayName, QString *threadKeyOut);
    bool ensureGroupThread(const QString &title, const QStringList &recipients, QString *threadKeyOut);

    QVector<StoredThread> listThreads(const QString &filter = {}) const;
    std::optional<StoredThread> getThread(const QString &threadKey) const;
    QVector<StoredMessage> listMessages(const QString &threadKey, int limit = 400) const;
    QVector<SearchMatch> searchMessages(const QString &query, int limit = 50) const;
    int totalUnreadCount() const;

private:
    bool exec(const char *sql, QString *errorOut = nullptr);
    void mergeDuplicateDirectThreads();
    QString canonicalKeyForContact(const StoredContact &contact) const;
    void refreshThreadStats(const QString &threadKey);
    static QString makeDedupeKey(const QString &senderNormalized, qint64 timestampMs, const QString &body);

    sqlite3 *m_db = nullptr;
};

} // namespace blue
