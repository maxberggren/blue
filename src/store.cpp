#include "store.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <algorithm>
#include <sqlite3.h>

namespace blue {

namespace {

QString serializeList(const QStringList &list) {
    QJsonArray arr;
    for (const QString &s : list)
        arr.append(s);
    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

QStringList deserializeList(const QString &json) {
    QStringList out;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray())
        return out;
    for (const QJsonValue &v : doc.array()) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty())
            out.append(s);
    }
    return out;
}

QString colText(sqlite3_stmt *stmt, int col) {
    const unsigned char *p = sqlite3_column_text(stmt, col);
    return p ? QString::fromUtf8(reinterpret_cast<const char *>(p)) : QString();
}

void bindText(sqlite3_stmt *stmt, int idx, const QString &s) {
    const QByteArray utf8 = s.toUtf8();
    sqlite3_bind_text(stmt, idx, utf8.constData(), utf8.size(), SQLITE_TRANSIENT);
}

bool passesQuickCheck(sqlite3 *db) {
    if (!db)
        return false;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, "PRAGMA quick_check;", -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    bool ok = false;
    if (sqlite3_step(stmt) == SQLITE_ROW)
        ok = (colText(stmt, 0).compare(QStringLiteral("ok"), Qt::CaseInsensitive) == 0);
    sqlite3_finalize(stmt);
    return ok;
}

bool isHealthyBlueDbFile(const QString &candidatePath) {
    const QFileInfo fi(candidatePath);
    if (!fi.exists() || !fi.isFile() || fi.size() < 4096)
        return false;
    sqlite3 *probe = nullptr;
    const QByteArray bytes = candidatePath.toUtf8();
    if (sqlite3_open_v2(bytes.constData(), &probe, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        if (probe)
            sqlite3_close(probe);
        return false;
    }
    bool healthy = passesQuickCheck(probe);
    if (healthy) {
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(probe,
                               "SELECT 1 FROM sqlite_master WHERE type='table' AND name='messages' LIMIT 1;",
                               -1, &stmt, nullptr) == SQLITE_OK) {
            healthy = (sqlite3_step(stmt) == SQLITE_ROW);
            sqlite3_finalize(stmt);
        } else {
            healthy = false;
        }
    }
    sqlite3_close(probe);
    return healthy;
}

QList<QFileInfo> findRecoveryCandidates(const QFileInfo &dbInfo) {
    QList<QFileInfo> candidates;
    const QString fileName = dbInfo.fileName();       // e.g. blue.db
    const QString baseName = dbInfo.completeBaseName(); // e.g. blue
    const QString suffix = dbInfo.suffix();           // e.g. db

    // 1. Syncthing conflict copies in the same directory:
    //    blue.sync-conflict-YYYYMMDD-HHMMSS-XXXXXXX.db or blue.db.sync-conflict-...
    QStringList conflictFilters;
    conflictFilters << (baseName + QStringLiteral(".sync-conflict-*.") + suffix)
                    << (fileName + QStringLiteral(".sync-conflict-*"));
    candidates.append(dbInfo.dir().entryInfoList(conflictFilters, QDir::Files));

    // 2. Syncthing Simple File Versioning backups in .stversions/:
    //    blue~YYYYMMDD-HHMMSS.db or blue.db~YYYYMMDD-HHMMSS
    const QDir stVersions(dbInfo.dir().filePath(QStringLiteral(".stversions")));
    if (stVersions.exists()) {
        QStringList versionFilters;
        versionFilters << (baseName + QStringLiteral("~*.") + suffix)
                       << (fileName + QStringLiteral("~*"));
        candidates.append(stVersions.entryInfoList(versionFilters, QDir::Files));
    }

    // Newest modified first; if equal, prefer the larger file.
    std::sort(candidates.begin(), candidates.end(), [](const QFileInfo &a, const QFileInfo &b) {
        if (a.lastModified() != b.lastModified())
            return a.lastModified() > b.lastModified();
        return a.size() > b.size();
    });
    return candidates;
}

} // namespace

Store::~Store() {
    close();
}

bool Store::openAndInit(const QString &dbPath, QString *errorOut) {
    close();
    const QFileInfo fi(dbPath);
    if (dbPath != QStringLiteral(":memory:")) {
        if (!fi.dir().exists())
            fi.dir().mkpath(".");
        QFile::setPermissions(fi.dir().absolutePath(),
                              QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }

    const bool existedNonEmpty = (dbPath != QStringLiteral(":memory:")) && fi.exists() && fi.size() > 0;
    const QByteArray pathBytes = dbPath.toUtf8();
    if (sqlite3_open(pathBytes.constData(), &m_db) != SQLITE_OK) {
        if (errorOut)
            *errorOut = m_db ? QString::fromUtf8(sqlite3_errmsg(m_db)) : QStringLiteral("Failed to open SQLite database.");
        close();
        return false;
    }

    if (dbPath != QStringLiteral(":memory:"))
        QFile::setPermissions(dbPath, QFile::ReadOwner | QFile::WriteOwner);
    sqlite3_busy_timeout(m_db, 5000);

    if (existedNonEmpty && !passesQuickCheck(m_db)) {
        if (errorOut)
            *errorOut = QStringLiteral("SQLite integrity check failed.");
        close();
        return false;
    }

    const char *schema = R"SQL(
        PRAGMA journal_mode = WAL;
        PRAGMA synchronous = NORMAL;
        PRAGMA temp_store = MEMORY;
        PRAGMA cache_size = -8000;
        PRAGMA mmap_size = 67108864;
        PRAGMA foreign_keys = ON;

        CREATE TABLE IF NOT EXISTS meta (
            key TEXT PRIMARY KEY,
            value TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS contacts (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            display_name TEXT NOT NULL,
            organization TEXT NOT NULL DEFAULT ''
        );

        CREATE TABLE IF NOT EXISTS contact_endpoints (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            contact_id INTEGER NOT NULL REFERENCES contacts(id) ON DELETE CASCADE,
            raw_address TEXT NOT NULL,
            normalized TEXT NOT NULL,
            last_digits TEXT NOT NULL DEFAULT '',
            kind TEXT NOT NULL,
            label TEXT NOT NULL DEFAULT ''
        );
        CREATE INDEX IF NOT EXISTS idx_endpoints_contact ON contact_endpoints(contact_id);
        CREATE INDEX IF NOT EXISTS idx_endpoints_norm ON contact_endpoints(normalized);
        CREATE INDEX IF NOT EXISTS idx_endpoints_digits ON contact_endpoints(last_digits);

        CREATE TABLE IF NOT EXISTS threads (
            thread_key TEXT PRIMARY KEY,
            title TEXT NOT NULL,
            is_group INTEGER NOT NULL DEFAULT 0,
            reply_addresses TEXT NOT NULL DEFAULT '[]',
            group_confirmed INTEGER NOT NULL DEFAULT 0,
            pinned INTEGER NOT NULL DEFAULT 0,
            last_message_ms INTEGER NOT NULL DEFAULT 0,
            last_preview TEXT NOT NULL DEFAULT '',
            unread_count INTEGER NOT NULL DEFAULT 0
        );

        CREATE TABLE IF NOT EXISTS messages (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            dedupe_key TEXT UNIQUE,
            thread_key TEXT NOT NULL REFERENCES threads(thread_key) ON DELETE CASCADE,
            direction TEXT NOT NULL,
            sender_address TEXT NOT NULL DEFAULT '',
            sender_name TEXT NOT NULL DEFAULT '',
            body TEXT NOT NULL,
            timestamp_ms INTEGER NOT NULL,
            read INTEGER NOT NULL DEFAULT 1,
            status TEXT NOT NULL DEFAULT 'received',
            map_handle TEXT NOT NULL DEFAULT ''
        );
        -- Conversations the user removed. Messages from the phone at or before
        -- hidden_upto_ms are ignored, so a re-sync doesn't bring them back; a
        -- newer message (or the user writing to them) lifts the hide.
        -- Names the user gave conversations in Blue (kept if the conversation is removed).
        CREATE TABLE IF NOT EXISTS thread_names (
            thread_key TEXT PRIMARY KEY,
            name TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS hidden_threads (
            thread_key TEXT PRIMARY KEY,
            hidden_upto_ms INTEGER NOT NULL
        );
        CREATE INDEX IF NOT EXISTS idx_threads_order ON threads(pinned DESC, last_message_ms DESC);
        CREATE INDEX IF NOT EXISTS idx_messages_thread ON messages(thread_key, timestamp_ms, id);
        CREATE INDEX IF NOT EXISTS idx_messages_handle ON messages(map_handle);
        CREATE INDEX IF NOT EXISTS idx_messages_unread ON messages(thread_key) WHERE read = 0;
    )SQL";

    if (!exec(schema, errorOut)) {
        close();
        return false;
    }
    if (meta(QStringLiteral("threads_merged_v1")) != QStringLiteral("1")) {
        mergeDuplicateDirectThreads();
        setMeta(QStringLiteral("threads_merged_v1"), QStringLiteral("1"));
    }
    return true;
}

bool Store::open(const QString &dbPath, QString *errorOut) {
    m_recoveryNotice.clear();
    QString firstErr;
    if (openAndInit(dbPath, &firstErr))
        return true;

    if (dbPath == QStringLiteral(":memory:")) {
        if (errorOut)
            *errorOut = firstErr;
        return false;
    }

    // Something went wrong opening or verifying the database (e.g. a mid-write
    // Syncthing conflict or mismatched WAL). Save the damaged files aside first
    // so nothing is ever silently lost.
    const QFileInfo dbInfo(dbPath);
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    QString corruptBase = dbPath + QStringLiteral(".corrupt-") + stamp;
    for (int n = 1; QFile::exists(corruptBase); ++n)
        corruptBase = dbPath + QStringLiteral(".corrupt-") + stamp + QStringLiteral("-%1").arg(n);
    const QString corruptName = QFileInfo(corruptBase).fileName();
    const bool hadWal = QFile::exists(dbPath + QStringLiteral("-wal"));

    if (QFile::exists(dbPath) && !QFile::rename(dbPath, corruptBase))
        QFile::remove(dbPath);
    if (hadWal && !QFile::rename(dbPath + QStringLiteral("-wal"), corruptBase + QStringLiteral("-wal")))
        QFile::remove(dbPath + QStringLiteral("-wal"));
    if (QFile::exists(dbPath + QStringLiteral("-shm")) &&
        !QFile::rename(dbPath + QStringLiteral("-shm"), corruptBase + QStringLiteral("-shm"))) {
        QFile::remove(dbPath + QStringLiteral("-shm"));
    }

    // 1. Try the main DB without its mismatched WAL/SHM sidecars.
    if (hadWal && QFile::exists(corruptBase) && QFile::copy(corruptBase, dbPath)) {
        if (openAndInit(dbPath, nullptr)) {
            m_recoveryNotice = QStringLiteral(
                "Had a problem with the database sync journal and recovered cleanly (original saved as %1).")
                .arg(corruptName);
            return true;
        }
        QFile::remove(dbPath);
        QFile::remove(dbPath + QStringLiteral("-wal"));
        QFile::remove(dbPath + QStringLiteral("-shm"));
    }

    // 2. Otherwise pick the newest healthy Syncthing conflict copy or versioned backup.
    const QList<QFileInfo> candidates = findRecoveryCandidates(dbInfo);
    for (const QFileInfo &cand : candidates) {
        if (!isHealthyBlueDbFile(cand.absoluteFilePath()))
            continue;
        if (QFile::copy(cand.absoluteFilePath(), dbPath) && openAndInit(dbPath, nullptr)) {
            m_recoveryNotice = QStringLiteral(
                "Database was damaged — recovered from %1 (damaged copy saved as %2).")
                .arg(cand.fileName(), corruptName);
            return true;
        }
        QFile::remove(dbPath);
        QFile::remove(dbPath + QStringLiteral("-wal"));
        QFile::remove(dbPath + QStringLiteral("-shm"));
    }

    // 3. Last resort: start a clean database so the app still opens.
    if (openAndInit(dbPath, errorOut)) {
        m_recoveryNotice = QStringLiteral(
            "Database was damaged and could not be repaired — started a fresh one (damaged copy saved as %1).")
            .arg(corruptName);
        return true;
    }
    return false;
}

void Store::close() {
    if (m_db) {
        // Flush WAL into the main DB on clean exit so file-sync tools (Syncthing)
        // see a single self-contained blue.db.
        sqlite3_wal_checkpoint_v2(m_db, nullptr, SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr);
        sqlite3_close(m_db);
        m_db = nullptr;
    }
}

bool Store::exec(const char *sql, QString *errorOut) {
    char *err = nullptr;
    const int rc = sqlite3_exec(m_db, sql, nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        if (errorOut && err)
            *errorOut = QString::fromUtf8(err);
        if (err)
            sqlite3_free(err);
        return false;
    }
    return true;
}

QString Store::meta(const QString &key, const QString &defaultValue) const {
    if (!m_db)
        return defaultValue;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT value FROM meta WHERE key = ?1", -1, &stmt, nullptr) != SQLITE_OK)
        return defaultValue;
    bindText(stmt, 1, key);
    QString val = defaultValue;
    if (sqlite3_step(stmt) == SQLITE_ROW)
        val = colText(stmt, 0);
    sqlite3_finalize(stmt);
    return val;
}

bool Store::setMeta(const QString &key, const QString &value) {
    if (!m_db)
        return false;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "INSERT OR REPLACE INTO meta(key, value) VALUES (?1, ?2)", -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    bindText(stmt, 1, key);
    bindText(stmt, 2, value);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Store::replaceContacts(const QVector<ContactRecord> &contacts) {
    if (!m_db)
        return false;
    if (!exec("BEGIN IMMEDIATE;"))
        return false;

    if (!exec("DELETE FROM contact_endpoints; DELETE FROM contacts;")) {
        exec("ROLLBACK;");
        return false;
    }

    sqlite3_stmt *insContact = nullptr;
    sqlite3_stmt *insEp = nullptr;
    sqlite3_prepare_v2(m_db, "INSERT INTO contacts(display_name, organization) VALUES (?1, ?2)", -1, &insContact, nullptr);
    sqlite3_prepare_v2(m_db,
                       "INSERT INTO contact_endpoints(contact_id, raw_address, normalized, last_digits, kind, label) "
                       "VALUES (?1, ?2, ?3, ?4, ?5, ?6)",
                       -1, &insEp, nullptr);

    for (const ContactRecord &c : contacts) {
        sqlite3_reset(insContact);
        bindText(insContact, 1, c.displayName);
        bindText(insContact, 2, c.organization);
        if (sqlite3_step(insContact) != SQLITE_DONE)
            continue;
        const qint64 cid = sqlite3_last_insert_rowid(m_db);
        for (const ContactEndpoint &ep : c.endpoints) {
            sqlite3_reset(insEp);
            sqlite3_bind_int64(insEp, 1, cid);
            bindText(insEp, 2, ep.rawAddress);
            bindText(insEp, 3, ep.normalized);
            bindText(insEp, 4, ep.kind == "phone" ? lastDigitsKey(ep.normalized) : QString());
            bindText(insEp, 5, ep.kind);
            bindText(insEp, 6, ep.label);
            sqlite3_step(insEp);
        }
    }

    sqlite3_finalize(insContact);
    sqlite3_finalize(insEp);

    if (!exec("COMMIT;")) {
        exec("ROLLBACK;");
        return false;
    }

    // Reconcile and merge any pre-sync addr: or stale contact: direct threads
    // into each contact's deterministic canonical thread key.
    learnContactNamesFromStoredReactions();
    mergeDuplicateDirectThreads();
    return true;
}

QString Store::canonicalKeyForContact(const StoredContact &contact) const {
    QStringList phones;
    QStringList emails;
    for (const ContactEndpoint &ep : contact.endpoints) {
        if (ep.normalized.isEmpty())
            continue;
        if (ep.kind == "phone")
            phones.append(ep.normalized);
        else
            emails.append(ep.normalized);
    }
    phones.sort();
    emails.sort();
    if (!phones.isEmpty())
        return QStringLiteral("addr:") + phones.first();
    if (!emails.isEmpty())
        return QStringLiteral("addr:") + emails.first();
    return QStringLiteral("contact:%1").arg(contact.id);
}

void Store::mergeDuplicateDirectThreads() {
    if (!m_db)
        return;

    const auto allThreads = listThreads();
    struct GroupBucket {
        QString canonicalKey;
        QString bestTitle;
        QStringList bestReplyAddresses;
        qint64 bestReplyMs = -1;
        bool anyPinned = false;
        QVector<StoredThread> members;
    };

    QHash<QString, GroupBucket> buckets;
    for (const StoredThread &t : allThreads) {
        if (t.isGroup)
            continue;

        QString seedAddr;
        if (!t.replyAddresses.isEmpty())
            seedAddr = normalizeAddress(t.replyAddresses.first());
        else if (t.threadKey.startsWith("addr:"))
            seedAddr = normalizeAddress(t.threadKey.mid(5));

        QString canonical = t.threadKey;
        QString title = t.phoneTitle;
        if (!seedAddr.isEmpty()) {
            if (const auto c = findContactForAddress(seedAddr)) {
                canonical = canonicalKeyForContact(*c);
                title = c->displayName;
            } else {
                canonical = QStringLiteral("addr:") + seedAddr;
            }
        }

        auto &b = buckets[canonical];
        b.canonicalKey = canonical;
        if (b.bestTitle.isEmpty() || title != seedAddr)
            b.bestTitle = title;
        if (t.pinned)
            b.anyPinned = true;
        if (!t.replyAddresses.isEmpty() && t.lastMessageMs >= b.bestReplyMs) {
            b.bestReplyMs = t.lastMessageMs;
            b.bestReplyAddresses = t.replyAddresses;
        }
        b.members.append(t);
    }

    for (auto it = buckets.begin(); it != buckets.end(); ++it) {
        const GroupBucket &b = it.value();
        const bool needsWork = b.members.size() > 1 ||
                               b.members.first().threadKey != b.canonicalKey ||
                               b.members.first().phoneTitle != b.bestTitle;
        if (!needsWork)
            continue;

        if (!exec("BEGIN IMMEDIATE;"))
            continue;

        // Ensure canonical thread row exists with the latest title, reply route, and pin state.
        sqlite3_stmt *ensureStmt = nullptr;
        if (sqlite3_prepare_v2(m_db,
                               "INSERT OR IGNORE INTO threads(thread_key, title, is_group, reply_addresses, group_confirmed, pinned, last_message_ms) "
                               "VALUES (?1, ?2, 0, ?3, 1, ?4, ?5)",
                               -1, &ensureStmt, nullptr) == SQLITE_OK) {
            bindText(ensureStmt, 1, b.canonicalKey);
            bindText(ensureStmt, 2, b.bestTitle);
            bindText(ensureStmt, 3, serializeList(b.bestReplyAddresses));
            sqlite3_bind_int(ensureStmt, 4, b.anyPinned ? 1 : 0);
            sqlite3_bind_int64(ensureStmt, 5, qMax<qint64>(0, b.bestReplyMs));
            sqlite3_step(ensureStmt);
            sqlite3_finalize(ensureStmt);
        }

        sqlite3_stmt *updMeta = nullptr;
        if (sqlite3_prepare_v2(m_db,
                               "UPDATE threads SET title = ?1, reply_addresses = ?2, pinned = ?3 WHERE thread_key = ?4",
                               -1, &updMeta, nullptr) == SQLITE_OK) {
            bindText(updMeta, 1, b.bestTitle);
            bindText(updMeta, 2, serializeList(b.bestReplyAddresses));
            sqlite3_bind_int(updMeta, 3, b.anyPinned ? 1 : 0);
            bindText(updMeta, 4, b.canonicalKey);
            sqlite3_step(updMeta);
            sqlite3_finalize(updMeta);
        }

        for (const StoredThread &m : b.members) {
            if (m.threadKey == b.canonicalKey)
                continue;
            sqlite3_stmt *moveMsg = nullptr;
            if (sqlite3_prepare_v2(m_db,
                                   "UPDATE OR IGNORE messages SET thread_key = ?1 WHERE thread_key = ?2",
                                   -1, &moveMsg, nullptr) == SQLITE_OK) {
                bindText(moveMsg, 1, b.canonicalKey);
                bindText(moveMsg, 2, m.threadKey);
                sqlite3_step(moveMsg);
                sqlite3_finalize(moveMsg);
            }
            // Keep a name the user gave the conversation.
            sqlite3_stmt *moveName = nullptr;
            if (sqlite3_prepare_v2(m_db,
                                   "INSERT OR IGNORE INTO thread_names(thread_key, name) "
                                   "SELECT ?1, name FROM thread_names WHERE thread_key = ?2",
                                   -1, &moveName, nullptr) == SQLITE_OK) {
                bindText(moveName, 1, b.canonicalKey);
                bindText(moveName, 2, m.threadKey);
                sqlite3_step(moveName);
                sqlite3_finalize(moveName);
            }
            sqlite3_stmt *delThread = nullptr;
            if (sqlite3_prepare_v2(m_db, "DELETE FROM threads WHERE thread_key = ?1", -1, &delThread, nullptr) == SQLITE_OK) {
                bindText(delThread, 1, m.threadKey);
                sqlite3_step(delThread);
                sqlite3_finalize(delThread);
            }
        }

        refreshThreadStats(b.canonicalKey);
        if (!exec("COMMIT;"))
            exec("ROLLBACK;");
    }
}

QVector<StoredContact> Store::listContacts(const QString &query) const {
    QVector<StoredContact> out;
    if (!m_db)
        return out;

    sqlite3_stmt *stmt = nullptr;
    const QString sql = query.trimmed().isEmpty()
                            ? QStringLiteral("SELECT id, display_name, organization FROM contacts ORDER BY display_name COLLATE NOCASE")
                            : QStringLiteral("SELECT DISTINCT c.id, c.display_name, c.organization FROM contacts c "
                                             "LEFT JOIN contact_endpoints e ON e.contact_id = c.id "
                                             "WHERE c.display_name LIKE ?1 OR e.raw_address LIKE ?1 OR e.normalized LIKE ?1 "
                                             "ORDER BY c.display_name COLLATE NOCASE LIMIT 100");
    if (sqlite3_prepare_v2(m_db, sql.toUtf8().constData(), -1, &stmt, nullptr) != SQLITE_OK)
        return out;
    if (!query.trimmed().isEmpty())
        bindText(stmt, 1, "%" + query.trimmed() + "%");

    QHash<qint64, int> idxById;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        StoredContact c;
        c.id = sqlite3_column_int64(stmt, 0);
        c.displayName = colText(stmt, 1);
        c.organization = colText(stmt, 2);
        idxById.insert(c.id, out.size());
        out.append(c);
    }
    sqlite3_finalize(stmt);

    if (out.isEmpty())
        return out;

    QStringList idStrs;
    idStrs.reserve(out.size());
    for (const StoredContact &c : out)
        idStrs.append(QString::number(c.id));

    const QString epSql = QStringLiteral(
        "SELECT contact_id, raw_address, normalized, kind, label "
        "FROM contact_endpoints WHERE contact_id IN (%1) ORDER BY id")
        .arg(idStrs.join(QLatin1Char(',')));

    sqlite3_stmt *epStmt = nullptr;
    if (sqlite3_prepare_v2(m_db, epSql.toUtf8().constData(), -1, &epStmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(epStmt) == SQLITE_ROW) {
            const qint64 cid = sqlite3_column_int64(epStmt, 0);
            auto it = idxById.constFind(cid);
            if (it == idxById.constEnd())
                continue;
            ContactEndpoint ep;
            ep.rawAddress = colText(epStmt, 1);
            ep.normalized = colText(epStmt, 2);
            ep.kind = colText(epStmt, 3);
            ep.label = colText(epStmt, 4);
            out[it.value()].endpoints.append(ep);
        }
        sqlite3_finalize(epStmt);
    }
    return out;
}

namespace {
QString contactPrefKey(const QString &norm) {
    if (isEmailAddress(norm))
        return norm;
    const QString digits = lastDigitsKey(norm);
    return digits.size() >= 7 ? digits : norm;
}
} // namespace

QVector<StoredContact> Store::contactCandidatesForAddress(const QString &address) const {
    QVector<StoredContact> out;
    if (!m_db)
        return out;
    const QString norm = normalizeAddress(address);
    if (norm.isEmpty())
        return out;

    const bool email = isEmailAddress(norm);
    const QString digits = email ? QString() : lastDigitsKey(norm);
    const char *sql = (!email && digits.size() >= 7)
        ? "SELECT DISTINCT c.id, c.display_name, c.organization FROM contacts c "
          "JOIN contact_endpoints e ON e.contact_id = c.id "
          "WHERE e.normalized = ?1 OR (e.kind = 'phone' AND e.last_digits = ?2) ORDER BY c.id"
        : "SELECT DISTINCT c.id, c.display_name, c.organization FROM contacts c "
          "JOIN contact_endpoints e ON e.contact_id = c.id WHERE e.normalized = ?1 ORDER BY c.id";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return out;
    bindText(stmt, 1, norm);
    if (!email && digits.size() >= 7)
        bindText(stmt, 2, digits);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        StoredContact c;
        c.id = sqlite3_column_int64(stmt, 0);
        c.displayName = colText(stmt, 1);
        c.organization = colText(stmt, 2);
        out.append(c);
    }
    sqlite3_finalize(stmt);

    sqlite3_stmt *ep = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT raw_address, normalized, kind, label FROM contact_endpoints WHERE contact_id = ?1",
                           -1, &ep, nullptr) == SQLITE_OK) {
        for (StoredContact &c : out) {
            sqlite3_reset(ep);
            sqlite3_bind_int64(ep, 1, c.id);
            while (sqlite3_step(ep) == SQLITE_ROW) {
                ContactEndpoint e;
                e.rawAddress = colText(ep, 0);
                e.normalized = colText(ep, 1);
                e.kind = colText(ep, 2);
                e.label = colText(ep, 3);
                c.endpoints.append(e);
            }
        }
        sqlite3_finalize(ep);
    }
    return out;
}

std::optional<StoredContact> Store::findContactForAddress(const QString &address) const {
    const QString norm = normalizeAddress(address);
    const QVector<StoredContact> candidates = contactCandidatesForAddress(norm);
    if (candidates.isEmpty())
        return std::nullopt;
    if (candidates.size() == 1)
        return candidates.first();

    // 1) The user's explicit choice, 2) the name the iPhone was seen using.
    const QString prefKey = contactPrefKey(norm);
    for (const QString &metaKey : {QStringLiteral("contact_pref:") + prefKey,
                                   QStringLiteral("contact_pref_learned:") + prefKey}) {
        const QString wanted = meta(metaKey);
        if (wanted.isEmpty())
            continue;
        for (const StoredContact &c : candidates)
            if (c.displayName == wanted)
                return c;
    }

    // 3) Prefer contacts holding the exact address, then the most complete card
    //    (a real person's card usually has more numbers/emails than an "ICE" alias).
    auto exactMatch = [&](const StoredContact &c) {
        for (const ContactEndpoint &e : c.endpoints)
            if (e.normalized == norm)
                return true;
        return false;
    };
    const StoredContact *best = nullptr;
    for (const StoredContact &c : candidates) {
        if (!best) {
            best = &c;
            continue;
        }
        const bool ce = exactMatch(c), be = exactMatch(*best);
        if (ce != be) {
            if (ce)
                best = &c;
            continue;
        }
        if (c.endpoints.size() > best->endpoints.size())
            best = &c;
    }
    return *best;
}

bool Store::setPreferredContactName(const QString &address, const QString &name) {
    const QString norm = normalizeAddress(address);
    if (norm.isEmpty())
        return false;
    return setMeta(QStringLiteral("contact_pref:") + contactPrefKey(norm), name.trimmed());
}

bool Store::learnContactNameFromReaction(const QString &senderAddress, const QString &body) {
    // iOS renders tapbacks for SMS/RCS as "<Name> liked “…”" using its own
    // contact label for the sender.
    static const QRegularExpression re(
        QStringLiteral("^(.+?) (?:liked|loved|laughed at|emphasized|disliked|questioned|reacted .{1,16} to) [“\"]"));
    const QRegularExpressionMatch m = re.match(body);
    if (!m.hasMatch())
        return false;
    const QString name = m.captured(1).trimmed();
    const QString norm = normalizeAddress(senderAddress);
    const QVector<StoredContact> candidates = contactCandidatesForAddress(norm);
    if (candidates.size() < 2)
        return false;
    bool known = false;
    for (const StoredContact &c : candidates)
        known = known || c.displayName == name;
    if (!known)
        return false;
    const QString key = QStringLiteral("contact_pref_learned:") + contactPrefKey(norm);
    if (meta(key) == name)
        return false;
    return setMeta(key, name);
}

int Store::learnContactNamesFromStoredReactions() {
    if (!m_db)
        return 0;
    QVector<QPair<QString, QString>> rows;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "SELECT sender_address, body FROM messages WHERE direction = 'in' AND sender_address != '' "
                           "AND (body LIKE '% “%' OR body LIKE '% \"%') ORDER BY timestamp_ms",
                           -1, &stmt, nullptr) != SQLITE_OK)
        return 0;
    while (sqlite3_step(stmt) == SQLITE_ROW)
        rows.append({colText(stmt, 0), colText(stmt, 1)});
    sqlite3_finalize(stmt);
    int learned = 0;
    for (const auto &r : rows)
        if (learnContactNameFromReaction(r.first, r.second))
            ++learned;
    return learned;
}

QString Store::resolveSingleAddressForName(const QString &name) const {
    if (!m_db || name.trimmed().isEmpty())
        return {};
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "SELECT e.normalized FROM contacts c "
                           "JOIN contact_endpoints e ON e.contact_id = c.id "
                           "WHERE lower(c.display_name) = lower(?1)",
                           -1, &stmt, nullptr) != SQLITE_OK)
        return {};
    bindText(stmt, 1, name.trimmed());
    QStringList addrs;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const QString a = colText(stmt, 0);
        if (!addrs.contains(a))
            addrs.append(a);
    }
    sqlite3_finalize(stmt);
    return addrs.size() == 1 ? addrs.first() : QString();
}

int Store::contactCount() const {
    if (!m_db)
        return 0;
    sqlite3_stmt *stmt = nullptr;
    int count = 0;
    if (sqlite3_prepare_v2(m_db, "SELECT COUNT(*) FROM contacts", -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW)
            count = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
    }
    return count;
}

QString Store::resolveDirectThreadKey(const QString &address, QString *displayTitleOut) const {
    const QString norm = normalizeAddress(address);
    if (const auto contact = findContactForAddress(norm)) {
        if (displayTitleOut)
            *displayTitleOut = contact->displayName;
        return canonicalKeyForContact(*contact);
    }
    if (displayTitleOut)
        *displayTitleOut = address.trimmed().isEmpty() ? norm : address.trimmed();
    return QStringLiteral("addr:%1").arg(norm);
}

QString Store::makeDedupeKey(const QString &senderNormalized, qint64 timestampMs, const QString &body) {
    // Round timestamp to 2-second buckets so MNS live events and inbox backfill
    // listings for the same message collapse cleanly without relying on MAP handles.
    const qint64 bucket = timestampMs / 2000;
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(senderNormalized.toUtf8());
    h.addData("|");
    h.addData(QByteArray::number(bucket));
    h.addData("|");
    h.addData(body.trimmed().toUtf8());
    return QString::fromLatin1(h.result().toHex().left(32));
}

bool Store::ensureDirectThread(const QString &address, const QString &displayName, QString *threadKeyOut) {
    if (!m_db)
        return false;
    const QString norm = normalizeAddress(address);
    if (norm.isEmpty())
        return false;
    QString resolvedTitle;
    const QString key = resolveDirectThreadKey(norm, &resolvedTitle);
    const QString title = !displayName.trimmed().isEmpty() ? displayName.trimmed() : resolvedTitle;
    if (threadKeyOut)
        *threadKeyOut = key;
    unhideThread(key);

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "INSERT OR IGNORE INTO threads(thread_key, title, is_group, reply_addresses, group_confirmed, last_message_ms) "
                           "VALUES (?1, ?2, 0, ?3, 1, ?4)",
                           -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    bindText(stmt, 1, key);
    bindText(stmt, 2, title);
    bindText(stmt, 3, serializeList({norm}));
    sqlite3_bind_int64(stmt, 4, QDateTime::currentMSecsSinceEpoch());
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Store::ensureGroupThread(const QString &title, const QStringList &recipients, QString *threadKeyOut) {
    if (!m_db || recipients.size() < 2)
        return false;
    QStringList norm;
    for (const QString &r : recipients) {
        const QString n = normalizeAddress(r);
        if (!n.isEmpty() && !norm.contains(n))
            norm.append(n);
    }
    if (norm.size() < 2)
        return false;

    const QString cleanTitle = title.normalized(QString::NormalizationForm_C).trimmed();
    QString key;
    QString displayTitle;
    if (!cleanTitle.isEmpty()) {
        key = QStringLiteral("group:named:") + cleanTitle;
        displayTitle = cleanTitle;
    } else {
        QStringList sorted = norm;
        sorted.sort();
        key = QStringLiteral("group:roster:") + sorted.join('|');
        QStringList labels;
        for (const QString &a : norm) {
            if (const auto c = findContactForAddress(a))
                labels.append(c->displayName);
            else
                labels.append(a);
        }
        displayTitle = labels.join(", ");
    }
    if (threadKeyOut)
        *threadKeyOut = key;
    unhideThread(key);

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "INSERT OR IGNORE INTO threads(thread_key, title, is_group, reply_addresses, group_confirmed, last_message_ms) "
                           "VALUES (?1, ?2, 1, ?3, 1, ?4)",
                           -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    bindText(stmt, 1, key);
    bindText(stmt, 2, displayTitle);
    bindText(stmt, 3, serializeList(norm));
    sqlite3_bind_int64(stmt, 4, QDateTime::currentMSecsSinceEpoch());
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    if (ok)
        setThreadGroupRoster(key, norm, true);
    return ok;
}

bool Store::completeTruncatedBody(const QString &mapHandle, const QString &fullBody) {
    if (!m_db || mapHandle.isEmpty() || fullBody.isEmpty())
        return false;
    sqlite3_stmt *st = nullptr;
    // Only ever lengthen, and only when the stored text is a prefix of the new one.
    if (sqlite3_prepare_v2(m_db,
                           "UPDATE messages SET body = ?2 WHERE map_handle = ?1 AND direction = 'in' "
                           "AND length(body) < length(?2) AND substr(?2, 1, length(body)) = body",
                           -1, &st, nullptr) != SQLITE_OK)
        return false;
    bindText(st, 1, mapHandle);
    bindText(st, 2, fullBody);
    const bool ok = sqlite3_step(st) == SQLITE_DONE && sqlite3_changes(m_db) > 0;
    sqlite3_finalize(st);
    return ok;
}

bool Store::recordIncomingMessage(const QString &threadKey,
                                  const QString &threadTitle,
                                  bool isGroup,
                                  const QStringList &replyAddresses,
                                  const QString &senderAddress,
                                  const QString &senderName,
                                  const QString &body,
                                  qint64 timestampMs,
                                  bool read,
                                  const QString &mapHandle,
                                  bool *insertedOut) {
    if (insertedOut)
        *insertedOut = false;
    if (!m_db || threadKey.isEmpty() || body.isEmpty())
        return false;

    // The same MAP message can reach us via a live event fetch and a later inbox
    // listing with different timestamps/body truncation; its handle is stable.
    if (!mapHandle.isEmpty()) {
        sqlite3_stmt *sel = nullptr;
        bool seen = false;
        if (sqlite3_prepare_v2(m_db, "SELECT 1 FROM messages WHERE map_handle = ?1 AND direction = 'in' LIMIT 1",
                               -1, &sel, nullptr) == SQLITE_OK) {
            bindText(sel, 1, mapHandle);
            seen = sqlite3_step(sel) == SQLITE_ROW;
            sqlite3_finalize(sel);
        }
        if (seen)
            return true;
    }

    // A conversation the user removed stays removed until something new arrives.
    const qint64 hiddenUpto = hiddenUptoMs(threadKey);
    if (hiddenUpto >= 0) {
        if (timestampMs <= hiddenUpto)
            return true;
        unhideThread(threadKey);
    }

    const QString senderNorm = normalizeAddress(senderAddress);
    const QString dedupe = makeDedupeKey(senderNorm, timestampMs, body);

    // Ensure thread row exists.
    sqlite3_stmt *insThread = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "INSERT OR IGNORE INTO threads(thread_key, title, is_group, reply_addresses, group_confirmed, last_message_ms) "
                           "VALUES (?1, ?2, ?3, ?4, ?5, ?6)",
                           -1, &insThread, nullptr) != SQLITE_OK)
        return false;
    bindText(insThread, 1, threadKey);
    bindText(insThread, 2, threadTitle);
    sqlite3_bind_int(insThread, 3, isGroup ? 1 : 0);
    bindText(insThread, 4, serializeList(replyAddresses));
    sqlite3_bind_int(insThread, 5, isGroup ? 0 : 1);
    sqlite3_bind_int64(insThread, 6, timestampMs);
    sqlite3_step(insThread);
    sqlite3_finalize(insThread);

    // For direct conversations, update the reply address to the most recent
    // incoming address (e.g. phone vs Apple ID email) so replies land on the
    // active route.
    if (!isGroup && !senderNorm.isEmpty()) {
        sqlite3_stmt *updReply = nullptr;
        if (sqlite3_prepare_v2(m_db,
                               "UPDATE threads SET reply_addresses = ?1, title = CASE WHEN title = '' THEN ?2 ELSE title END "
                               "WHERE thread_key = ?3",
                               -1, &updReply, nullptr) == SQLITE_OK) {
            bindText(updReply, 1, serializeList({senderNorm}));
            bindText(updReply, 2, threadTitle);
            bindText(updReply, 3, threadKey);
            sqlite3_step(updReply);
            sqlite3_finalize(updReply);
        }
    }

    // If a named/unnamed group gets a sender not in the confirmed roster,
    // invalidate confirmation so we never accidentally reply to a stale group list.
    if (isGroup && !senderNorm.isEmpty()) {
        if (const auto existing = getThread(threadKey)) {
            if (existing->groupConfirmed && !existing->replyAddresses.contains(senderNorm)) {
                QStringList updated = existing->replyAddresses;
                updated.append(senderNorm);
                setThreadGroupRoster(threadKey, updated, false);
            }
        }
    }

    sqlite3_stmt *insMsg = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "INSERT OR IGNORE INTO messages(dedupe_key, thread_key, direction, sender_address, sender_name, body, timestamp_ms, read, status, map_handle) "
                           "VALUES (?1, ?2, 'in', ?3, ?4, ?5, ?6, ?7, 'received', ?8)",
                           -1, &insMsg, nullptr) != SQLITE_OK)
        return false;
    bindText(insMsg, 1, dedupe);
    bindText(insMsg, 2, threadKey);
    bindText(insMsg, 3, senderNorm);
    bindText(insMsg, 4, senderName);
    bindText(insMsg, 5, body);
    sqlite3_bind_int64(insMsg, 6, timestampMs);
    sqlite3_bind_int(insMsg, 7, read ? 1 : 0);
    bindText(insMsg, 8, mapHandle);
    const bool ok = sqlite3_step(insMsg) == SQLITE_DONE;
    const bool inserted = ok && sqlite3_changes(m_db) > 0;
    sqlite3_finalize(insMsg);

    if (inserted) {
        refreshThreadStats(threadKey);
        if (insertedOut)
            *insertedOut = true;
    }
    return ok;
}

qint64 Store::recordOutgoingMessage(const QString &threadKey,
                                    const QString &threadTitle,
                                    bool isGroup,
                                    const QStringList &recipients,
                                    const QString &body,
                                    qint64 timestampMs,
                                    const QString &status) {
    if (!m_db || threadKey.isEmpty() || body.isEmpty())
        return -1;
    unhideThread(threadKey);

    sqlite3_stmt *insThread = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "INSERT OR IGNORE INTO threads(thread_key, title, is_group, reply_addresses, group_confirmed, last_message_ms) "
                           "VALUES (?1, ?2, ?3, ?4, 1, ?5)",
                           -1, &insThread, nullptr) == SQLITE_OK) {
        bindText(insThread, 1, threadKey);
        bindText(insThread, 2, threadTitle);
        sqlite3_bind_int(insThread, 3, isGroup ? 1 : 0);
        bindText(insThread, 4, serializeList(recipients));
        sqlite3_bind_int64(insThread, 5, timestampMs);
        sqlite3_step(insThread);
        sqlite3_finalize(insThread);
    }

    sqlite3_stmt *insMsg = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "INSERT INTO messages(dedupe_key, thread_key, direction, sender_address, sender_name, body, timestamp_ms, read, status, map_handle) "
                           "VALUES (NULL, ?1, 'out', '', '', ?2, ?3, 1, ?4, '')",
                           -1, &insMsg, nullptr) != SQLITE_OK)
        return -1;
    bindText(insMsg, 1, threadKey);
    bindText(insMsg, 2, body);
    sqlite3_bind_int64(insMsg, 3, timestampMs);
    bindText(insMsg, 4, status);
    qint64 rowId = -1;
    if (sqlite3_step(insMsg) == SQLITE_DONE)
        rowId = sqlite3_last_insert_rowid(m_db);
    sqlite3_finalize(insMsg);

    if (rowId > 0)
        refreshThreadStats(threadKey);
    return rowId;
}

bool Store::updateMessageStatus(qint64 messageId, const QString &status) {
    if (!m_db || messageId <= 0)
        return false;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE messages SET status = ?1 WHERE id = ?2", -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    bindText(stmt, 1, status);
    sqlite3_bind_int64(stmt, 2, messageId);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

QStringList Store::markThreadRead(const QString &threadKey) {
    QStringList handles;
    if (!m_db || threadKey.isEmpty())
        return handles;

    sqlite3_stmt *sel = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "SELECT map_handle FROM messages WHERE thread_key = ?1 AND read = 0 AND map_handle != ''",
                           -1, &sel, nullptr) == SQLITE_OK) {
        bindText(sel, 1, threadKey);
        while (sqlite3_step(sel) == SQLITE_ROW)
            handles.append(colText(sel, 0));
        sqlite3_finalize(sel);
    }

    sqlite3_stmt *upd = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE messages SET read = 1 WHERE thread_key = ?1 AND read = 0", -1, &upd, nullptr) == SQLITE_OK) {
        bindText(upd, 1, threadKey);
        sqlite3_step(upd);
        sqlite3_finalize(upd);
    }
    refreshThreadStats(threadKey);
    return handles;
}

bool Store::markMapHandleRead(const QString &mapHandle) {
    if (!m_db || mapHandle.isEmpty())
        return false;
    QString threadKey;
    sqlite3_stmt *sel = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT thread_key FROM messages WHERE map_handle = ?1 LIMIT 1", -1, &sel, nullptr) == SQLITE_OK) {
        bindText(sel, 1, mapHandle);
        if (sqlite3_step(sel) == SQLITE_ROW)
            threadKey = colText(sel, 0);
        sqlite3_finalize(sel);
    }
    if (threadKey.isEmpty())
        return false;

    sqlite3_stmt *upd = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE messages SET read = 1 WHERE map_handle = ?1", -1, &upd, nullptr) == SQLITE_OK) {
        bindText(upd, 1, mapHandle);
        sqlite3_step(upd);
        sqlite3_finalize(upd);
    }
    refreshThreadStats(threadKey);
    return true;
}

bool Store::setThreadGroupRoster(const QString &threadKey, const QStringList &recipients, bool confirmed) {
    if (!m_db || threadKey.isEmpty())
        return false;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "UPDATE threads SET reply_addresses = ?1, group_confirmed = ?2 WHERE thread_key = ?3",
                           -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    bindText(stmt, 1, serializeList(recipients));
    sqlite3_bind_int(stmt, 2, confirmed ? 1 : 0);
    bindText(stmt, 3, threadKey);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Store::toggleThreadPinned(const QString &threadKey) {
    if (!m_db || threadKey.isEmpty())
        return false;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "UPDATE threads SET pinned = 1 - pinned WHERE thread_key = ?1", -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    bindText(stmt, 1, threadKey);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Store::deleteThread(const QString &threadKey) {
    if (!m_db || threadKey.isEmpty())
        return false;

    // Remember the removal: everything up to now (or the newest stored
    // message, if the phone's clock runs ahead) stays hidden on re-sync.
    qint64 upto = QDateTime::currentMSecsSinceEpoch();
    sqlite3_stmt *last = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT MAX(timestamp_ms) FROM messages WHERE thread_key = ?1", -1, &last, nullptr) == SQLITE_OK) {
        bindText(last, 1, threadKey);
        if (sqlite3_step(last) == SQLITE_ROW && sqlite3_column_type(last, 0) != SQLITE_NULL)
            upto = qMax(upto, sqlite3_column_int64(last, 0));
        sqlite3_finalize(last);
    }
    sqlite3_stmt *hide = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "INSERT INTO hidden_threads(thread_key, hidden_upto_ms) VALUES (?1, ?2) "
                           "ON CONFLICT(thread_key) DO UPDATE SET hidden_upto_ms = MAX(hidden_upto_ms, excluded.hidden_upto_ms)",
                           -1, &hide, nullptr) == SQLITE_OK) {
        bindText(hide, 1, threadKey);
        sqlite3_bind_int64(hide, 2, upto);
        sqlite3_step(hide);
        sqlite3_finalize(hide);
    }

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM threads WHERE thread_key = ?1", -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    bindText(stmt, 1, threadKey);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

bool Store::setThreadCustomName(const QString &threadKey, const QString &name) {
    if (!m_db || threadKey.isEmpty())
        return false;
    const QString clean = name.simplified();
    sqlite3_stmt *stmt = nullptr;
    const char *sql = clean.isEmpty()
                          ? "DELETE FROM thread_names WHERE thread_key = ?1"
                          : "INSERT INTO thread_names(thread_key, name) VALUES (?1, ?2) "
                            "ON CONFLICT(thread_key) DO UPDATE SET name = excluded.name";
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return false;
    bindText(stmt, 1, threadKey);
    if (!clean.isEmpty())
        bindText(stmt, 2, clean);
    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

qint64 Store::hiddenUptoMs(const QString &threadKey) const {
    if (!m_db || threadKey.isEmpty())
        return -1;
    qint64 upto = -1;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT hidden_upto_ms FROM hidden_threads WHERE thread_key = ?1", -1, &stmt, nullptr) == SQLITE_OK) {
        bindText(stmt, 1, threadKey);
        if (sqlite3_step(stmt) == SQLITE_ROW)
            upto = sqlite3_column_int64(stmt, 0);
        sqlite3_finalize(stmt);
    }
    return upto;
}

void Store::unhideThread(const QString &threadKey) {
    if (!m_db || threadKey.isEmpty())
        return;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "DELETE FROM hidden_threads WHERE thread_key = ?1", -1, &stmt, nullptr) == SQLITE_OK) {
        bindText(stmt, 1, threadKey);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

void Store::refreshThreadStats(const QString &threadKey) {
    if (!m_db || threadKey.isEmpty())
        return;

    qint64 lastMs = 0;
    QString preview;
    sqlite3_stmt *lastStmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "SELECT timestamp_ms, body, direction FROM messages "
                           "WHERE thread_key = ?1 ORDER BY timestamp_ms DESC, id DESC LIMIT 1",
                           -1, &lastStmt, nullptr) == SQLITE_OK) {
        bindText(lastStmt, 1, threadKey);
        if (sqlite3_step(lastStmt) == SQLITE_ROW) {
            lastMs = sqlite3_column_int64(lastStmt, 0);
            const QString body = colText(lastStmt, 1).simplified();
            const QString dir = colText(lastStmt, 2);
            preview = (dir == "out" ? QStringLiteral("You: ") : QString()) + body;
        }
        sqlite3_finalize(lastStmt);
    }

    int unread = 0;
    sqlite3_stmt *cntStmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "SELECT COUNT(*) FROM messages WHERE thread_key = ?1 AND direction = 'in' AND read = 0",
                           -1, &cntStmt, nullptr) == SQLITE_OK) {
        bindText(cntStmt, 1, threadKey);
        if (sqlite3_step(cntStmt) == SQLITE_ROW)
            unread = sqlite3_column_int(cntStmt, 0);
        sqlite3_finalize(cntStmt);
    }

    sqlite3_stmt *upd = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "UPDATE threads SET last_message_ms = CASE WHEN ?1 > 0 THEN ?1 ELSE last_message_ms END, "
                           "last_preview = ?2, unread_count = ?3 WHERE thread_key = ?4",
                           -1, &upd, nullptr) == SQLITE_OK) {
        sqlite3_bind_int64(upd, 1, lastMs);
        bindText(upd, 2, preview);
        sqlite3_bind_int(upd, 3, unread);
        bindText(upd, 4, threadKey);
        sqlite3_step(upd);
        sqlite3_finalize(upd);
    }
}

QVector<StoredThread> Store::listThreads(const QString &filter) const {
    QVector<StoredThread> out;
    if (!m_db)
        return out;

    const QString f = filter.trimmed();
    const char *sql = f.isEmpty()
                          ? "SELECT t.thread_key, t.title, t.is_group, t.reply_addresses, t.group_confirmed, t.pinned, "
                            "t.last_message_ms, t.last_preview, t.unread_count, n.name "
                            "FROM threads t LEFT JOIN thread_names n ON n.thread_key = t.thread_key "
                            "ORDER BY t.pinned DESC, t.last_message_ms DESC"
                          : "SELECT t.thread_key, t.title, t.is_group, t.reply_addresses, t.group_confirmed, t.pinned, "
                            "t.last_message_ms, t.last_preview, t.unread_count, n.name "
                            "FROM threads t LEFT JOIN thread_names n ON n.thread_key = t.thread_key "
                            "WHERE t.title LIKE ?1 OR n.name LIKE ?1 OR t.last_preview LIKE ?1 OR t.reply_addresses LIKE ?1 "
                            "ORDER BY t.pinned DESC, t.last_message_ms DESC";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return out;
    if (!f.isEmpty())
        bindText(stmt, 1, "%" + f + "%");

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        StoredThread t;
        t.threadKey = colText(stmt, 0);
        t.title = colText(stmt, 1);
        t.isGroup = sqlite3_column_int(stmt, 2) != 0;
        t.replyAddresses = deserializeList(colText(stmt, 3));
        t.groupConfirmed = sqlite3_column_int(stmt, 4) != 0;
        t.pinned = sqlite3_column_int(stmt, 5) != 0;
        t.lastMessageMs = sqlite3_column_int64(stmt, 6);
        t.lastPreview = colText(stmt, 7);
        t.unreadCount = sqlite3_column_int(stmt, 8);
        t.phoneTitle = t.title;
        if (const QString custom = colText(stmt, 9); !custom.isEmpty()) {
            t.title = custom;
            t.customTitle = true;
        }
        t.subtitle = t.replyAddresses.join(", ");
        out.append(t);
    }
    sqlite3_finalize(stmt);
    return out;
}

std::optional<StoredThread> Store::getThread(const QString &threadKey) const {
    if (!m_db || threadKey.isEmpty())
        return std::nullopt;
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "SELECT t.thread_key, t.title, t.is_group, t.reply_addresses, t.group_confirmed, t.pinned, "
                           "t.last_message_ms, t.last_preview, t.unread_count, n.name "
                           "FROM threads t LEFT JOIN thread_names n ON n.thread_key = t.thread_key WHERE t.thread_key = ?1",
                           -1, &stmt, nullptr) != SQLITE_OK)
        return std::nullopt;
    bindText(stmt, 1, threadKey);
    std::optional<StoredThread> res;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        StoredThread t;
        t.threadKey = colText(stmt, 0);
        t.title = colText(stmt, 1);
        t.isGroup = sqlite3_column_int(stmt, 2) != 0;
        t.replyAddresses = deserializeList(colText(stmt, 3));
        t.groupConfirmed = sqlite3_column_int(stmt, 4) != 0;
        t.pinned = sqlite3_column_int(stmt, 5) != 0;
        t.lastMessageMs = sqlite3_column_int64(stmt, 6);
        t.lastPreview = colText(stmt, 7);
        t.unreadCount = sqlite3_column_int(stmt, 8);
        t.phoneTitle = t.title;
        if (const QString custom = colText(stmt, 9); !custom.isEmpty()) {
            t.title = custom;
            t.customTitle = true;
        }
        t.subtitle = t.replyAddresses.join(", ");
        res = t;
    }
    sqlite3_finalize(stmt);
    return res;
}

QVector<StoredMessage> Store::listMessages(const QString &threadKey, int limit) const {
    QVector<StoredMessage> out;
    if (!m_db || threadKey.isEmpty())
        return out;

    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(m_db,
                           "SELECT id, dedupe_key, thread_key, direction, sender_address, sender_name, "
                           "body, timestamp_ms, read, status, map_handle "
                           "FROM (SELECT * FROM messages WHERE thread_key = ?1 ORDER BY timestamp_ms DESC, id DESC LIMIT ?2) "
                           "ORDER BY timestamp_ms ASC, id ASC",
                           -1, &stmt, nullptr) != SQLITE_OK)
        return out;
    bindText(stmt, 1, threadKey);
    sqlite3_bind_int(stmt, 2, limit);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        StoredMessage m;
        m.id = sqlite3_column_int64(stmt, 0);
        m.dedupeKey = colText(stmt, 1);
        m.threadKey = colText(stmt, 2);
        m.direction = colText(stmt, 3);
        m.senderAddress = colText(stmt, 4);
        m.senderName = colText(stmt, 5);
        m.body = colText(stmt, 6);
        m.timestampMs = sqlite3_column_int64(stmt, 7);
        m.read = sqlite3_column_int(stmt, 8) != 0;
        m.status = colText(stmt, 9);
        m.mapHandle = colText(stmt, 10);
        out.append(m);
    }
    sqlite3_finalize(stmt);
    return out;
}

QVector<SearchMatch> Store::searchMessages(const QString &query, int limit) const {
    QVector<SearchMatch> out;
    const QString q = query.trimmed();
    if (!m_db || q.isEmpty())
        return out;
    sqlite3_stmt *stmt = nullptr;
    const char *sql =
        "SELECT m.id, m.thread_key, COALESCE(n.name, t.title, m.thread_key), m.direction, "
        "       m.sender_address, m.sender_name, m.body, m.timestamp_ms, m.read, m.status, m.map_handle "
        "FROM messages m "
        "LEFT JOIN threads t ON t.thread_key = m.thread_key "
        "LEFT JOIN thread_names n ON n.thread_key = m.thread_key "
        "WHERE m.body LIKE ?1 "
        "ORDER BY m.timestamp_ms DESC, m.id DESC LIMIT ?2";
    if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        return out;
    bindText(stmt, 1, "%" + q + "%");
    sqlite3_bind_int(stmt, 2, qBound(1, limit, 500));
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        SearchMatch hit;
        hit.message.id = sqlite3_column_int64(stmt, 0);
        hit.threadKey = colText(stmt, 1);
        hit.message.threadKey = hit.threadKey;
        hit.threadTitle = colText(stmt, 2);
        hit.message.direction = colText(stmt, 3);
        hit.message.senderAddress = colText(stmt, 4);
        hit.message.senderName = colText(stmt, 5);
        hit.message.body = colText(stmt, 6);
        hit.message.timestampMs = sqlite3_column_int64(stmt, 7);
        hit.message.read = sqlite3_column_int(stmt, 8) != 0;
        hit.message.status = colText(stmt, 9);
        hit.message.mapHandle = colText(stmt, 10);
        out.append(hit);
    }
    sqlite3_finalize(stmt);
    return out;
}

int Store::totalUnreadCount() const {
    if (!m_db)
        return 0;
    sqlite3_stmt *stmt = nullptr;
    int total = 0;
    if (sqlite3_prepare_v2(m_db, "SELECT COALESCE(SUM(unread_count), 0) FROM threads", -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW)
            total = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
    }
    return total;
}

} // namespace blue
