#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>

namespace blue {

struct ContactEndpoint {
    QString rawAddress;
    QString normalized;
    QString kind;   // "phone" or "email"
    QString label;  // "Mobile", "iPhone", "Home", etc.
};

struct ContactRecord {
    QString displayName;
    QString organization;
    QVector<ContactEndpoint> endpoints;
};

struct ParsedBMessage {
    bool valid = false;
    QString senderAddress;
    QString senderName;
    QStringList recipients;
    QString body;
    QString folder;
    QString type;
};

struct AncsEvent {
    quint8 eventId = 0;       // 0=Added, 1=Modified, 2=Removed
    quint8 eventFlags = 0;    // bit 2 = PreExisting
    quint8 categoryId = 0;    // 4=Social (Messages)
    quint8 categoryCount = 0;
    quint32 uid = 0;
};

struct AncsNotification {
    quint32 uid = 0;
    QString appId;
    QString title;
    QString subtitle;
    QString message;
    QString dateRaw;
    qint64 receivedMs = 0;
};

struct GroupMatch {
    bool matched = false;
    bool notificationSeen = false; // the iPhone sent a notification for this message (group or not)
    bool isUnnamedGroup = false;
    QString groupKey;      // canonical key for storage
    QString displayTitle;  // group name or "Alice, Bob"
    QStringList participantNames;
};

// Address helpers: normalize phone numbers and emails, and strictly reject
// vCard/bMessage structural delimiters before interpolation.
bool isEmailAddress(const QString &raw);
bool isValidRecipient(const QString &raw);
QString normalizeAddress(const QString &raw);
QString addressKind(const QString &raw);
QString lastDigitsKey(const QString &normalized, int count = 9);

// MAP 1.4 bMessage encoding/decoding (with byte-stuffing & length framing).
QByteArray buildBMessage(const QStringList &recipients, const QString &body, QString *errorOut = nullptr);
ParsedBMessage parseBMessage(const QByteArray &raw);

// MAP timestamps (YYYYMMDDTHHMMSS[Z] or ISO-8601).
qint64 parseMapTimestamp(const QString &raw);
QString formatMapTimestamp(qint64 epochMs);

// PBAP vCard 3.0 stream parser (handles folded lines, escapes, Apple labels).
QVector<ContactRecord> parseVCardStream(const QByteArray &data);

// ANCS binary codec.
std::optional<AncsEvent> parseAncsNotificationSource(const QByteArray &data);
QByteArray buildAncsGetAttributesCommand(quint32 uid);

class AncsDataParser {
public:
    // Feeds a BLE Data Source notification chunk and returns any completed
    // GetNotificationAttributes responses.
    QVector<AncsNotification> feed(const QByteArray &chunk, qint64 nowMs);
    void reset();

private:
    QByteArray m_buffer;
};

// Correlates incoming MAP messages with recent ANCS com.apple.MobileSMS
// notifications to recover iOS group chat names and unnamed participant lists.
class GroupCorrelator {
public:
    void recordNotification(const AncsNotification &notif);
    GroupMatch matchIncoming(const QString &body, qint64 nowMs);
    void prune(qint64 nowMs);
    void clear();

    static bool bodyMatchesAncsPrefix(const QString &mapBody, const QString &ancsBody);
    static QStringList parseUnnamedParticipants(const QString &subtitle);

private:
    QVector<AncsNotification> m_pending;
};

} // namespace blue
