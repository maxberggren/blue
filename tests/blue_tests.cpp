#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QDateTime>
#include <QTemporaryDir>
#include <QtTest>

#include "avatar.h"
#include "backend.h"
#include "blueztransport.h"
#include "ipc.h"
#include "mcp.h"
#include "protocol.h"
#include "models.h"
#include "store.h"
#include "textfx.h"
#include "theme.h"
#include "translator.h"

namespace {

class FakeTransport : public blue::Transport {
    Q_OBJECT
public:
    explicit FakeTransport(QObject *parent = nullptr) : Transport(parent) {
        m_status.bluetoothAvailable = true;
        m_status.adapterPowered = true;
        m_status.obexAvailable = true;
        m_status.classicConnected = true;
        m_status.mapConnected = true;
        m_status.pbapConnected = true;
        m_status.ancsConnected = true;
        m_status.targetAddress = QStringLiteral("AA:BB:CC:DD:EE:FF");
        m_status.targetName = QStringLiteral("Test iPhone");
    }

    blue::TransportStatus status() const override { return m_status; }
    QVector<blue::BluetoothDeviceInfo> devices() const override { return m_devices; }

    void start() override {}
    void stop() override {}
    void setTargetDevice(const QString &address, const QString &name) override {
        m_status.targetAddress = address;
        m_status.targetName = name;
        emit statusChanged();
    }
    void clearTargetDevice() override {
        m_status.targetAddress.clear();
        m_status.targetName.clear();
        emit statusChanged();
    }
    void refreshDevices() override {}
    void setScanning(bool enabled) override { m_status.scanning = enabled; emit statusChanged(); }
    void connectDevice(const QString &) override {}
    void respondToPairing(bool) override {}
    void syncContacts() override {}
    void syncInbox() override {}
    void nudgeReconnect() override {}
    void sendMessage(const QString &requestId, const QStringList &recipients, const QString &body) override {
        lastRecipients = recipients;
        lastBody = body;
        lastRequestId = requestId;
        if (autoCompleteSend)
            emit sendFinished(requestId, QStringLiteral("sent"), {});
    }
    void markMessageRead(const QString &mapHandle) override { markedReadHandles.append(mapHandle); }
    void setAncsConnected(bool on) { m_status.ancsConnected = on; emit statusChanged(); }
    void showDesktopNotification(const QString &title, const QString &body, const QString &,
                                 const QString &iconPath = {}) override {
        lastNotifTitle = title;
        lastNotifBody = body;
        lastNotifIconPath = iconPath;
    }

    void injectIncoming(const blue::IncomingMessage &m) { emit messageReceived(m); }
    void injectAncs(const blue::AncsNotification &n) { emit ancsNotificationReceived(n); }
    void injectContacts(const QVector<blue::ContactRecord> &c) { emit contactsSynced(c); }

    blue::TransportStatus m_status;
    QVector<blue::BluetoothDeviceInfo> m_devices;
    QStringList lastRecipients;
    QString lastBody;
    QString lastRequestId;
    QStringList markedReadHandles;
    QString lastNotifTitle;
    QString lastNotifBody;
    QString lastNotifIconPath;
    bool autoCompleteSend = true;
};

} // namespace

class BlueTests : public QObject {
    Q_OBJECT

private slots:
    void addressNormalizationAndInjectionGuard() {
        QCOMPARE(blue::normalizeAddress("+46 (70) 555-0142"), QString("+46705550142"));
        QCOMPARE(blue::normalizeAddress("0046 70 555 0142"), QString("+46705550142"));
        // Bracketed trunk zero after a country code is not dialled.
        QCOMPARE(blue::normalizeAddress("+46 (0) 73-582 63 91"), QString("+46735826391"));
        QCOMPARE(blue::normalizeAddress("+46 (0)70 555 0142"), QString("+46705550142"));
        QCOMPARE(blue::normalizeAddress("  Alice@iCloud.COM "), QString("alice@icloud.com"));
        QVERIFY(blue::isEmailAddress("alice@icloud.com"));
        QVERIFY(blue::isValidRecipient("+1 415 555 0199"));
        QVERIFY(!blue::isValidRecipient("+15551234\r\nTEL:+19999999"));
        QVERIFY(!blue::isValidRecipient("alice@icloud.com;TYPE=HOME"));
        QVERIFY(!blue::isValidRecipient("foo:bar"));
        QVERIFY(!blue::isValidRecipient("12"));
    }

    void bMessageRoundTripAndByteStuffing() {
        QString err;
        const QString body = "Hello!\nEND:MSG\n/END:MSG\nUnicode: åäö 🚀";
        const QByteArray raw = blue::buildBMessage({"+46 70 555 0142", "nora@example.org"}, body, &err);
        QVERIFY2(!raw.isEmpty(), qPrintable(err));
        QVERIFY(raw.contains("TYPE:SMS_GSM\r\n"));
        QVERIFY(raw.contains("TEL:+46705550142\r\n"));
        QVERIFY(raw.contains("EMAIL:nora@example.org\r\n"));
        QVERIFY(raw.contains("/END:MSG\r\n"));

        const auto parsed = blue::parseBMessage(raw);
        QVERIFY(parsed.valid);
        QCOMPARE(parsed.recipients, QStringList({"+46705550142", "nora@example.org"}));
        QCOMPARE(parsed.body, body);

        // Reject invalid recipient before generating payload.
        QString badErr;
        QVERIFY(blue::buildBMessage({"bad\nTEL:+1999"}, "hi", &badErr).isEmpty());
        QVERIFY(!badErr.isEmpty());
    }

    void vCardParsingWithAppleLabelsAndFolding() {
        const QByteArray vcf =
            "BEGIN:VCARD\r\n"
            "VERSION:3.0\r\n"
            "FN:Maja Lind\r\n"
            "item1.TEL;TYPE=CELL:+46 70 555\r\n"
            " 0142\r\n"
            "item1.X-ABLabel:_$!<Mobile>!$_\r\n"
            "item2.EMAIL;TYPE=INTERNET:maja@example.com\r\n"
            "item2.X-ABLabel:Apple ID\r\n"
            "END:VCARD\r\n"
            "BEGIN:VCARD\r\n"
            "VERSION:3.0\r\n"
            "N:Rivera;Sam;;;\r\n"
            "TEL;TYPE=IPHONE:+1 415 555 0199\r\n"
            "END:VCARD\r\n";

        const auto contacts = blue::parseVCardStream(vcf);
        QCOMPARE(contacts.size(), 2);
        QCOMPARE(contacts[0].displayName, QString("Maja Lind"));
        QCOMPARE(contacts[0].endpoints.size(), 2);
        QCOMPARE(contacts[0].endpoints[0].normalized, QString("+46705550142"));
        QCOMPARE(contacts[0].endpoints[0].label, QString("Mobile"));
        QCOMPARE(contacts[0].endpoints[1].normalized, QString("maja@example.com"));
        QCOMPARE(contacts[0].endpoints[1].label, QString("Apple ID"));
        QCOMPARE(contacts[1].displayName, QString("Sam Rivera"));
        QCOMPARE(contacts[1].endpoints[0].label, QString("iPhone"));
    }

    void ancsBinaryDecodeAndGroupCorrelation() {
        QByteArray evBytes(8, '\0');
        evBytes[0] = 0x00; // Added
        evBytes[1] = 0x00; // Live (not PreExisting)
        evBytes[2] = 0x04; // Social
        evBytes[3] = 0x01;
        evBytes[4] = 0x2A; // uid = 42
        const auto ev = blue::parseAncsNotificationSource(evBytes);
        QVERIFY(ev.has_value());
        QCOMPARE(ev->uid, quint32(42));

        const QByteArray cmd = blue::buildAncsGetAttributesCommand(42);
        QCOMPARE(quint8(cmd[0]), quint8(0x00));
        QCOMPARE(quint8(cmd[1]), quint8(42));

        // Build a fragmented ANCS Data Source response.
        auto appendAttr = [](QByteArray &buf, quint8 id, const QByteArray &val) {
            buf.append(char(id));
            buf.append(char(val.size() & 0xFF));
            buf.append(char((val.size() >> 8) & 0xFF));
            buf.append(val);
        };
        QByteArray resp;
        resp.append(char(0x00));
        resp.append(char(42)); resp.append(char(0)); resp.append(char(0)); resp.append(char(0));
        appendAttr(resp, 0x00, "com.apple.MobileSMS");
        appendAttr(resp, 0x01, "Maja Lind");
        appendAttr(resp, 0x02, "Weekend Climb");
        appendAttr(resp, 0x03, "Bringing extra chalk!");
        appendAttr(resp, 0x05, "20261201T150000");

        blue::AncsDataParser parser;
        const auto part1 = parser.feed(resp.left(18), 10000);
        QVERIFY(part1.isEmpty());
        const auto part2 = parser.feed(resp.mid(18), 10050);
        QCOMPARE(part2.size(), 1);
        QCOMPARE(part2[0].appId, QString("com.apple.MobileSMS"));
        QCOMPARE(part2[0].subtitle, QString("Weekend Climb"));

        blue::GroupCorrelator corr;
        corr.recordNotification(part2[0]);
        const auto match = corr.matchIncoming("Bringing extra chalk!", 12000);
        QVERIFY(match.matched);
        QVERIFY(!match.isUnnamedGroup);
        QCOMPARE(match.displayTitle, QString("Weekend Climb"));
        QCOMPARE(match.groupKey, QString("group:named:Weekend Climb"));
    }

    void storeMergesPhoneAndEmailForSameContactAndDeduplicates() {
        QTemporaryDir dir;
        blue::Store store;
        QString err;
        QVERIFY2(store.open(dir.filePath("test.db"), &err), qPrintable(err));

        QVector<blue::ContactRecord> contacts;
        contacts.append({"Maja Lind", {}, {
            {"+46 70 555 0142", "+46705550142", "phone", "iPhone"},
            {"maja@example.com", "maja@example.com", "email", "Apple ID"},
        }});
        QVERIFY(store.replaceContacts(contacts));

        QString t1, t2;
        const QString k1 = store.resolveDirectThreadKey("+46705550142", &t1);
        const QString k2 = store.resolveDirectThreadKey("maja@example.com", &t2);
        QCOMPARE(k1, k2);
        QCOMPARE(t1, QString("Maja Lind"));

        bool inserted = false;
        QVERIFY(store.recordIncomingMessage(k1, t1, false, {"+46705550142"},
                                            "+46705550142", "Maja Lind", "Hi!", 100000, false, "h1", &inserted));
        QVERIFY(inserted);
        // Same message within 2s bucket from backfill should deduplicate.
        QVERIFY(store.recordIncomingMessage(k1, t1, false, {"+46705550142"},
                                            "+46705550142", "Maja Lind", "Hi!", 100500, false, "h1", &inserted));
        QVERIFY(!inserted);
        // A live MAP event fetch and a later inbox listing of the same handle can
        // disagree on timestamp and body truncation; the handle must still dedupe.
        QVERIFY(store.recordIncomingMessage(k1, t1, false, {"+46705550142"},
                                            "+46705550142", "Maja Lind", "Hi! (listing)", 900000, false, "h1", &inserted));
        QVERIFY(!inserted);
        const auto hits = store.searchMessages("Hi!", 10);
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.first().threadKey, k1);
        QCOMPARE(hits.first().threadTitle, QString("Maja Lind"));
        QCOMPARE(store.listMessages(k1).size(), 1);

        // Re-syncing contacts must keep the exact same canonical thread key and
        // merge any pre-sync email/phone threads without duplicating them.
        QVERIFY(store.recordIncomingMessage("addr:maja@example.com", "Maja Lind", false, {"maja@example.com"},
                                            "maja@example.com", "Maja Lind", "Second", 105000, false, "h2", &inserted));
        QVERIFY(inserted);
        QVERIFY(store.replaceContacts(contacts));
        QCOMPARE(store.listThreads().size(), 1);
        QCOMPARE(store.listMessages(k1).size(), 2);
        QCOMPARE(store.resolveDirectThreadKey("+46705550142"), k1);
    }

    void storeKeepsRemovedConversationsHiddenUntilSomethingNew() {
        QTemporaryDir dir;
        blue::Store store;
        QString err;
        QVERIFY2(store.open(dir.filePath("test.db"), &err), qPrintable(err));

        const QString k = store.resolveDirectThreadKey("+46705550142");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        bool inserted = false;
        QVERIFY(store.recordIncomingMessage(k, "Sam", false, {"+46705550142"}, "+46705550142", "Sam",
                                            "Old one", now - 60000, true, "h1", &inserted));
        QVERIFY(inserted);
        QVERIFY(store.deleteThread(k));
        QCOMPARE(store.listThreads().size(), 0);

        // The phone re-lists the old messages on the next poll/reconnect: stay removed.
        QVERIFY(store.recordIncomingMessage(k, "Sam", false, {"+46705550142"}, "+46705550142", "Sam",
                                            "Old one", now - 60000, true, "h1", &inserted));
        QVERIFY(!inserted);
        QVERIFY(store.recordIncomingMessage(k, "Sam", false, {"+46705550142"}, "+46705550142", "Sam",
                                            "Older", now - 3600000, true, "h0", &inserted));
        QVERIFY(!inserted);
        QCOMPARE(store.listThreads().size(), 0);

        // Survives a restart.
        store.close();
        QVERIFY(store.open(dir.filePath("test.db"), &err));
        QVERIFY(store.hiddenUptoMs(k) >= now);

        // Something new arrives: the conversation comes back with just that.
        QVERIFY(store.recordIncomingMessage(k, "Sam", false, {"+46705550142"}, "+46705550142", "Sam",
                                            "New!", QDateTime::currentMSecsSinceEpoch() + 5000, false, "h2", &inserted));
        QVERIFY(inserted);
        QCOMPARE(store.listThreads().size(), 1);
        QCOMPARE(store.listMessages(k).size(), 1);
        QCOMPARE(store.hiddenUptoMs(k), qint64(-1));

        // Starting a conversation with a removed contact also brings it back.
        QVERIFY(store.deleteThread(k));
        QString again;
        QVERIFY(store.ensureDirectThread("+46705550142", "Sam", &again));
        QCOMPARE(again, k);
        QCOMPARE(store.hiddenUptoMs(k), qint64(-1));
        QCOMPARE(store.listThreads().size(), 1);
    }

    void storeRecoversFromCorruptDbAndSyncBackups() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath("blue.db");

        // 1. Create a healthy DB with one message and close cleanly (flushes WAL).
        {
            blue::Store s;
            QVERIFY(s.open(dbPath));
            QVERIFY(s.recoveryNotice().isEmpty());
            const QString key = s.resolveDirectThreadKey("+46705550142");
            QVERIFY(s.recordIncomingMessage(key, "Maja", false, {"+46705550142"},
                                            "+46705550142", "Maja", "Saved before sync",
                                            1700000001000, true, "h1"));
        }

        // Copy healthy DB as a Syncthing conflict backup, then corrupt blue.db.
        const QString conflictPath = dir.filePath("blue.sync-conflict-20261202-190000-ABC1234.db");
        QVERIFY(QFile::copy(dbPath, conflictPath));
        {
            QFile corrupt(dbPath);
            QVERIFY(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate));
            corrupt.write("not a valid sqlite database at all");
        }

        // Opening recovers from the Syncthing conflict copy and sets a heads-up notice.
        {
            blue::Store s;
            QVERIFY(s.open(dbPath));
            QVERIFY(!s.recoveryNotice().isEmpty());
            QVERIFY(s.recoveryNotice().contains("sync-conflict"));
            const auto threads = s.listThreads();
            QCOMPARE(threads.size(), 1);
            const auto msgs = s.listMessages(threads.first().threadKey);
            QCOMPARE(msgs.size(), 1);
            QCOMPARE(msgs.first().body, QString("Saved before sync"));
        }

        // 2. Completely corrupt DB with no valid backup starts fresh and warns.
        QFile::remove(conflictPath);
        {
            QFile corrupt(dbPath);
            QVERIFY(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate));
            corrupt.write("totally broken bytes");
        }
        {
            blue::Store s;
            QVERIFY(s.open(dbPath));
            QVERIFY(!s.recoveryNotice().isEmpty());
            QVERIFY(s.recoveryNotice().contains("fresh"));
            QCOMPARE(s.listThreads().size(), 0);
        }
    }

    void storeRemembersLocalNamesOverPhoneNames() {
        QTemporaryDir dir;
        blue::Store store;
        QString err;
        QVERIFY2(store.open(dir.filePath("test.db"), &err), qPrintable(err));

        // Before contacts sync, iMessages from the Apple ID email are their own conversation.
        const QString addrKey = store.resolveDirectThreadKey("maja@example.com");
        bool inserted = false;
        QVERIFY(store.recordIncomingMessage(addrKey, "maja@example.com", false, {"maja@example.com"}, "maja@example.com", "",
                                            "Hej", 100000, true, "h1", &inserted));
        QVERIFY(store.setThreadCustomName(addrKey, "  Djuret  "));
        QCOMPARE(store.getThread(addrKey)->title, QString("Djuret"));
        QVERIFY(store.getThread(addrKey)->customTitle);

        // Contacts sync merges it into the contact's conversation; the name follows,
        // and the phone's name is kept underneath.
        QVector<blue::ContactRecord> contacts;
        contacts.append({"Maja Lind", {}, {{"+46 70 555 0142", "+46705550142", "phone", "iPhone"},
                                           {"maja@example.com", "maja@example.com", "email", "Apple ID"}}});
        QVERIFY(store.replaceContacts(contacts));
        const QString key = store.resolveDirectThreadKey("+46705550142");
        QCOMPARE(store.resolveDirectThreadKey("maja@example.com"), key);
        QVERIFY(key != addrKey); // the conversation really moved
        const auto t = store.getThread(key);
        QVERIFY(t.has_value());
        QCOMPARE(t->title, QString("Djuret"));
        QCOMPARE(t->phoneTitle, QString("Maja Lind"));
        QCOMPARE(store.listThreads().size(), 1);
        QCOMPARE(store.listThreads("djur").size(), 1);
        QCOMPARE(store.searchMessages("Hej").first().threadTitle, QString("Djuret"));

        // New messages and a restart keep it.
        QVERIFY(store.recordIncomingMessage(key, "Maja Lind", false, {"+46705550142"}, "+46705550142", "Maja Lind",
                                            "Igen", 200000, true, "h2", &inserted));
        store.close();
        QVERIFY(store.open(dir.filePath("test.db"), &err));
        QCOMPARE(store.getThread(key)->title, QString("Djuret"));

        // Clearing goes back to the phone's name.
        QVERIFY(store.setThreadCustomName(key, ""));
        QCOMPARE(store.getThread(key)->title, QString("Maja Lind"));
        QVERIFY(!store.getThread(key)->customTitle);
    }

    void symbolsShowAsEmojiLikeOnIphone() {
        const QString vs16(QChar(0xFE0F)), vs15(QChar(0xFE0E));
        const QString heart(QChar(0x2764));
        QCOMPARE(blue::withEmojiPresentation("Djuret " + heart), QString("Djuret " + heart + vs16));
        QCOMPARE(blue::withEmojiPresentation(heart + vs16), QString(heart + vs16));   // already emoji
        QCOMPARE(blue::withEmojiPresentation(heart + vs15), QString(heart + vs15));   // sender wants text
        QCOMPARE(blue::withEmojiPresentation(QString::fromUtf8("© 2026 → åäö 🚀")), QString::fromUtf8("© 2026 → åäö 🚀"));
    }

    void emojiOnlyMessagesRenderLarge() {
        // 1–3 emojis (with optional spaces, ZWJ chains, skin tones, flags, keycaps) → big.
        QVERIFY(blue::isEmojiOnlyMessage(QString::fromUtf8("😂")));
        QVERIFY(blue::isEmojiOnlyMessage(QString::fromUtf8("😂🫠")));
        QVERIFY(blue::isEmojiOnlyMessage(QString::fromUtf8("❤️ 🔥 🎉")));
        QVERIFY(blue::isEmojiOnlyMessage(QString::fromUtf8("👨‍👩‍👧‍👦")));
        QVERIFY(blue::isEmojiOnlyMessage(QString::fromUtf8("🇸🇪👍🏽1️⃣")));
        // 4+ emojis, empty/whitespace, or any non-emoji text → normal bubble.
        QVERIFY(!blue::isEmojiOnlyMessage(QString::fromUtf8("😂😂🤣🤣")));
        QVERIFY(!blue::isEmojiOnlyMessage(QString::fromUtf8("")));
        QVERIFY(!blue::isEmojiOnlyMessage(QString::fromUtf8("   ")));
        QVERIFY(!blue::isEmojiOnlyMessage(QString::fromUtf8("Ja mot 140")));
        QVERIFY(!blue::isEmojiOnlyMessage(QString::fromUtf8("Aha! Då vet jag 😊")));
        QVERIFY(!blue::isEmojiOnlyMessage(QString::fromUtf8("123")));
    }

    void linksBecomeShortClickableLabels() {
        QCOMPARE(blue::shortLinkLabel("https://www.kappahl.com/sv-se/barn/tomtedrakter--luciaklader/884965"),
                 QString("kappahl.com/sv-se/barn/tomtedrakter--luci\u2026"));
        QCOMPARE(blue::shortLinkLabel("https://maps.example.org/place/x/?utm_source=a#frag"),
                 QString("maps.example.org/place/x"));
        QCOMPARE(blue::shortLinkLabel("www.example.com"), QString("example.com"));

        QVERIFY(blue::linkifyMessage("No links here, just 3.5 apples.", "#00f", "i").isEmpty());

        const QString html = blue::linkifyMessage(
            "See <b>this</b>: https://example.com/a?q=1&r=2. And (www.foo.org/bar).", "#00f", "image://icon/link/00f");
        // Full URL (query kept) in the href, sentence punctuation left outside.
        QVERIFY(html.contains("href=\"https://example.com/a?q=1&amp;r=2\""));
        QVERIFY(html.contains("example.com/a</a>. And ("));
        QVERIFY(html.contains("href=\"https://www.foo.org/bar\""));
        QVERIFY(html.contains("foo.org/bar</a>)."));
        // Message text is escaped, not interpreted.
        QVERIFY(html.contains("See &lt;b&gt;this&lt;/b&gt;:"));
        QVERIFY(html.contains("image://icon/link/00f"));
        QVERIFY(blue::linkifyMessage("a\nhttps://x.se/y", "#00f", "i").startsWith("a<br><a "));

        // Copying part of a message with a link gives the real address back.
        const QString body = "Look: https://www.example.com/a/b?utm=1 now";
        QCOMPARE(blue::expandLinkLabels(QString("ok: ") + QChar(0xFFFC) + QChar(0x2009) + "example.com/a/b no", body),
                 QString("ok: https://www.example.com/a/b?utm=1 no"));
    }

    void selectedTextCopiesAsAReadableTranscript() {
        auto msg = [](qint64 id, const char *dir, const char *sender, const char *body, QDateTime when) {
            blue::StoredMessage m;
            m.id = id;
            m.direction = dir;
            m.senderName = sender;
            m.senderAddress = "+46705550142";
            m.body = body;
            m.timestampMs = when.toMSecsSinceEpoch();
            m.status = "sent";
            return m;
        };
        const QDateTime d1(QDate(2026, 11, 30), QTime(9, 0));
        const QDateTime d2(QDate(2026, 12, 1), QTime(18, 30));
        QVector<blue::StoredMessage> msgs{
            msg(1, "in", "Maja", "Hej!", d1),
            msg(2, "in", "Maja", "Kommer du?", d1.addSecs(60)),
            msg(3, "out", "", "Ja, om tio\nminuter", d1.addSecs(120)),
            msg(4, "in", "Maja", "Bra", d2),
        };

        blue::MessageListModel model;
        model.setMessages(msgs, false);
        // Row 0 is the newest message.
        QCOMPARE(model.messageAtRow(0).id, qint64(4));
        QCOMPARE(model.messageAtRow(3).id, qint64(1));
        QCOMPARE(model.messageAtRow(9).id, qint64(0));
        // Text dragged across messages 2..4 (oldest first).
        const QVector<blue::StoredMessage> sel{model.messageAtRow(2), model.messageAtRow(1), model.messageAtRow(0)};

        const QLocale loc;
        const auto t = blue::formatTranscript(sel, false, "Maja Lind", "Me");
        const QString expected =
            QStringLiteral("— %1 —\n\nMaja Lind, %2:\nKommer du?\n\nMe, %3:\nJa, om tio\nminuter\n\n— %4 —\n\nMaja Lind, %5:\nBra")
                .arg(loc.toString(d1.date(), QLocale::LongFormat), loc.toString(d1.addSecs(60).time(), QLocale::ShortFormat),
                     loc.toString(d1.addSecs(120).time(), QLocale::ShortFormat), loc.toString(d2.date(), QLocale::LongFormat),
                     loc.toString(d2.time(), QLocale::ShortFormat));
        QCOMPARE(t.plain, expected);
        QVERIFY(t.html.contains("<b>Maja Lind</b>"));
        QVERIFY(t.html.contains("Ja, om tio<br>minuter"));

        // Same person within a few minutes shares one name line.
        const auto both = blue::formatTranscript({msgs[0], msgs[1]}, false, "Maja Lind", "Me");
        QCOMPARE(both.plain.count("Maja Lind,"), 1);
    }

    void storeResolvesNumbersSharedBySeveralContacts() {
        QTemporaryDir dir;
        blue::Store store;
        QVERIFY(store.open(dir.filePath("test.db")));

        QVector<blue::ContactRecord> contacts;
        contacts.append({"Mamma", {}, {{"073-582 63 91", "0735826391", "phone", "mobile"}}});
        contacts.append({"ICE", {}, {{"+46 73-582 63 91", "+46735826391", "phone", "mobile"},
                                     {"+46708978985", "+46708978985", "phone", "mobile"}}});
        contacts.append({"Caroline", {}, {{"+46735826391", "+46735826391", "phone", "mobile"},
                                          {"caroline@example.com", "caroline@example.com", "email", "home"}}});
        contacts.append({"Djuret", {}, {{"+46 (0) 73-582 63 91", "+46735826391", "phone", "mobile"}}});
        QVERIFY(store.replaceContacts(contacts));

        // Ambiguous: a name is still shown (exact match, most complete card) instead of the number.
        QCOMPARE(store.contactCandidatesForAddress("+46735826391").size(), 4);
        QString title;
        store.resolveDirectThreadKey("+46735826391", &title);
        QVERIFY(title == "ICE" || title == "Caroline");

        // The iPhone's own label, learned from a tapback text, wins over the heuristic.
        QVERIFY(store.learnContactNameFromReaction("+46735826391", QString::fromUtf8("Djuret liked \u201cSee you\u201d")));
        store.resolveDirectThreadKey("+46735826391", &title);
        QCOMPARE(title, QString("Djuret"));
        // Names that are not one of the candidates are ignored.
        QVERIFY(!store.learnContactNameFromReaction("+46735826391", QString::fromUtf8("Someone liked \u201cx\u201d")));

        // An explicit user choice wins over everything.
        QVERIFY(store.setPreferredContactName("0735826391", "Mamma"));
        store.resolveDirectThreadKey("+46735826391", &title);
        QCOMPARE(title, QString("Mamma"));

        // Existing threads are retitled when reconciled.
        bool inserted = false;
        QVERIFY(store.recordIncomingMessage("addr:+46735826391", "+46735826391", false, {"+46735826391"},
                                            "+46735826391", "", "Hej", 1000, false, "x1", &inserted));
        store.reconcileDirectThreads();
        const auto threads = store.listThreads();
        QCOMPARE(threads.size(), 1);
        QCOMPARE(threads.first().title, QString("Mamma"));
    }

    void backendSendAndGroupConfirmationFlow() {
        QTemporaryDir dir;
        FakeTransport transport;
        blue::Backend backend(dir.filePath("blue.db"), &transport);
        backend.setWindowFocused(false);

        transport.injectContacts({
            {"Maja Lind", {}, {{"+46705550142", "+46705550142", "phone", "iPhone"}}},
            {"Nora Chen", {}, {{"nora@example.org", "nora@example.org", "email", "iCloud"}}},
        });

        const QString key = backend.startConversation("+46705550142");
        QVERIFY(!key.isEmpty());
        QCOMPARE(backend.activeThreadTitle(), QString("Maja Lind"));
        QVERIFY(backend.sendText("Hello Maja!"));
        QCOMPARE(transport.lastRecipients, QStringList({"+46705550142"}));
        QCOMPARE(transport.lastBody, QString("Hello Maja!"));

        // Inject an ANCS group notification + MAP message: group starts unconfirmed.
        blue::AncsNotification n;
        n.uid = 7;
        n.appId = "com.apple.MobileSMS";
        n.title = "Maja Lind";
        n.subtitle = "Climbing Crew";
        n.message = "See you at 10!";
        n.receivedMs = QDateTime::currentMSecsSinceEpoch();
        transport.injectAncs(n);

        blue::IncomingMessage inMsg;
        inMsg.mapHandle = "msg-99";
        inMsg.senderAddress = "+46705550142";
        inMsg.body = "See you at 10!";
        inMsg.timestampMs = n.receivedMs + 100;
        transport.injectIncoming(inMsg);

        backend.selectThread("group:named:Climbing Crew");
        QVERIFY(backend.activeThreadIsGroup());
        QVERIFY(!backend.activeThreadGroupConfirmed());
        QVERIFY(!backend.sendText("Blocked until confirmed"));
        QVERIFY(backend.confirmGroupRoster("+46705550142, nora@example.org"));
        QVERIFY(backend.activeThreadGroupConfirmed());
        QVERIFY(backend.sendText("On my way!"));
        QCOMPARE(transport.lastRecipients, QStringList({"+46705550142", "nora@example.org"}));
    }

    void textEffectsAreDeterministicAndKeepSwedishLetters() {
        using namespace blue::textfx;
        QCOMPARE(effects().size(), 10);
        QCOMPARE(apply(QStringLiteral("bold"), QStringLiteral("Hej")), QString::fromUcs4(U"\U0001D5DB\U0001D5F2\U0001D5F7"));
        // å ä ö: the styled letter plus its ring or dots, so the word keeps its weight.
        QCOMPARE(apply(QStringLiteral("bold"), QStringLiteral("på")), QString::fromUcs4(U"\U0001D5FD\U0001D5EE\u030A"));
        // Emoji survive every effect whole (no split surrogate pairs).
        for (const auto &e : effects())
            QVERIFY2(apply(e.id, QStringLiteral("hej 🎉")).contains(QStringLiteral("🎉")), qPrintable(e.id));
        // Vaporwave glues a word's letters together so the iPhone can't break inside it.
        QCOMPARE(apply(QStringLiteral("vapor"), QStringLiteral("ok")), QStringLiteral("ｏ\u2060ｋ"));
        // Upside down wraps first, so the lines still read bottom to top on the phone.
        QCOMPARE(apply(QStringLiteral("flip"), QStringLiteral("aaaa bbbb cccc dddd eeee ffff gggg")).count('\n'), 1);
        QCOMPARE(apply(QStringLiteral("leet"), QStringLiteral("leet")), QStringLiteral("l337"));
        QCOMPARE(apply(QStringLiteral("mocking"), QStringLiteral("hello")), QStringLiteral("hElLo"));
        QCOMPARE(apply(QStringLiteral("flip"), QStringLiteral("ab!")), QStringLiteral("¡qɐ"));
        QCOMPARE(apply(QStringLiteral("vapor"), QStringLiteral("a b")), QStringLiteral("ａ\u3000ｂ"));
        // Glitch must be the same every time, or the preview would lie.
        QCOMPARE(apply(QStringLiteral("glitch"), QStringLiteral("zalgo")), apply(QStringLiteral("glitch"), QStringLiteral("zalgo")));
        QVERIFY(apply(QStringLiteral("glitch"), QStringLiteral("zalgo")).size() > 10);
        QCOMPARE(apply(QStringLiteral("nope"), QStringLiteral("same")), QStringLiteral("same"));
    }

    void bannersFitAnIphoneBubble() {
        using namespace blue::textfx;
        for (const auto &style : bannerStyles()) {
            const QString b = banner(QStringLiteral("Grattis på dig!"), style.id);
            QVERIFY2(!b.isEmpty(), qPrintable(style.id));
            const QStringList rows = b.split('\n');
            const int width = int(rows.first().toUcs4().size());
            for (const QString &row : rows)
                QCOMPARE(int(row.toUcs4().size()), width); // a clean rectangle, every row as wide
            QVERIFY2(width <= (style.id == QLatin1String("dots") ? 20 : 11), qPrintable(style.id));
        }
        // Braille: blanks are U+2800 (as wide as the dots), never spaces.
        QVERIFY(!banner(QStringLiteral("I I"), QStringLiteral("dots")).contains(' '));
        QVERIFY(banner(QStringLiteral("   "), QStringLiteral("classic")).isEmpty());
        // An emoji first paints the letters with it.
        const QString painted = banner(QStringLiteral("🎉 OK"), QStringLiteral("classic"));
        QVERIFY(painted.contains(QStringLiteral("🎉")) && !painted.contains(QStringLiteral("⬛")));
        // Long words are cut evenly, never leaving one letter alone.
        const QStringList grattis = banner(QStringLiteral("GRATTIS"), QStringLiteral("classic")).split('\n');
        QCOMPARE(grattis.size(), 5 * 3 + 2);
    }

    void cutOffPreviewGetsItsFullText() {
        QTemporaryDir dir;
        blue::Store store;
        QVERIFY(store.open(dir.filePath("cut.db")));
        const QString cut = QStringLiteral("Ja halt i backen, annars helt ok. Såg helt lugnt ut, men tror ");
        const QString full = cut + QStringLiteral("att han saknar sina kompisar.");
        bool inserted = false;
        QVERIFY(store.recordIncomingMessage("addr:+46735826391", "Caroline", false, {"+46735826391"},
                                            "+46735826391", "", cut, 1000, true, "h-cut", &inserted));
        QVERIFY(inserted);
        // A different text is never written over a stored one, nor a shorter one.
        QVERIFY(!store.completeTruncatedBody("h-cut", QStringLiteral("Something else entirely, and longer than the cut text was")));
        QVERIFY(!store.completeTruncatedBody("h-cut", cut.left(10)));
        QVERIFY(store.completeTruncatedBody("h-cut", full));
        QCOMPARE(store.listMessages("addr:+46735826391").last().body, full);
        QVERIFY(!store.completeTruncatedBody("h-cut", full));
    }

    void lateNotificationStillFilesIntoGroup() {
        QTemporaryDir dir;
        FakeTransport transport;
        blue::Backend backend(dir.filePath("late.db"), &transport);
        backend.setWindowFocused(false);
        QCOMPARE(backend.groupChatsState(), QString("ok"));

        // The message comes first, its notification a moment later.
        blue::IncomingMessage inMsg;
        inMsg.mapHandle = "late-1";
        inMsg.senderAddress = "+46705550142";
        inMsg.body = "Dinner at 7?";
        inMsg.timestampMs = QDateTime::currentMSecsSinceEpoch();
        transport.injectIncoming(inMsg);

        blue::AncsNotification n;
        n.uid = 9;
        n.appId = "com.apple.MobileSMS";
        n.title = "Caroline";
        n.subtitle = "Family";
        n.message = "Dinner at 7?";
        n.receivedMs = QDateTime::currentMSecsSinceEpoch();
        QTest::qWait(300);
        transport.injectAncs(n);

        QTRY_VERIFY_WITH_TIMEOUT((backend.selectThread("group:named:Family"), backend.activeThreadIsGroup()), 5000);
        QCOMPARE(backend.activeThreadTitle(), QString("Family"));
    }

    void groupChatsStateExplainsWhatIsWrong() {
        QTemporaryDir dir;
        FakeTransport transport;
        blue::Backend backend(dir.filePath("state.db"), &transport);
        backend.setWindowFocused(false);

        // Three live messages in a row without any iPhone notification: silenced.
        for (int i = 0; i < 3; ++i) {
            blue::IncomingMessage m;
            m.mapHandle = QStringLiteral("quiet-%1").arg(i);
            m.senderAddress = "+46705550142";
            m.body = QStringLiteral("No notification %1").arg(i);
            m.timestampMs = QDateTime::currentMSecsSinceEpoch();
            transport.injectIncoming(m);
        }
        QTRY_COMPARE_WITH_TIMEOUT(backend.groupChatsState(), QString("silenced"), 6000);

        // Notifications without text (Show Previews: Never).
        blue::AncsNotification n;
        n.uid = 11;
        n.appId = "com.apple.MobileSMS";
        n.title = "Maja Lind";
        n.receivedMs = QDateTime::currentMSecsSinceEpoch();
        transport.injectAncs(n);
        QCOMPARE(backend.groupChatsState(), QString("noPreviews"));

        transport.setAncsConnected(false);
        QCOMPARE(backend.groupChatsState(), QString("off"));
    }

    void themeFallsBackAndReadsAccent() {
        QTemporaryDir dir;
        Theme fallback(dir.path());
        QCOMPARE(fallback.accent(), QString("#FFD60A"));
        QCOMPARE(fallback.accentForeground(), QString("#0d0d0d"));
        QCOMPARE(fallback.materialScale(), 0);

        QDir(dir.path()).mkpath("theme");
        writeFile(dir.path() + "/theme/colors.toml",
                  "mode = \"dark\"\naccent = \"#112233\"\nbackground = \"#121212\"\ndark_background = \"#0d0d0d\"\n");
        Theme loaded(dir.path());
        QCOMPARE(loaded.accent(), QString("#112233"));
        QCOMPARE(loaded.accentForeground(), QString("#ffffff"));
        QCOMPARE(loaded.background(), QString("#121212"));
        QCOMPARE(loaded.sidebar(), QString("#0d0d0d"));
        QVERIFY(!loaded.isLight());

        writeFile(dir.path() + "/theme/colors.toml", "mode = \"light\"\naccent = \"#0A84FF\"\nbackground = \"#f8f8fa\"\n");
        Theme lightTheme(dir.path());
        QVERIFY(lightTheme.isLight());
        QCOMPARE(lightTheme.background(), QString("#f8f8fa"));
    }

    void themeFollowsHyprlandRounding() {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json");
        const QString command = dir.filePath("hyprctl");
        writeFile(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n");
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        writeFile(response, "{\"int\":0}");

        Theme theme(dir.path(), nullptr, command);
        QCOMPARE(theme.radius(), 0);
        writeFile(response, "{\"int\":8}");
        QTRY_COMPARE(theme.radius(), 8);
    }

    void deviceModelUpdatesWithoutResetting() {
        blue::DeviceListModel model;
        QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);
        QSignalSpy insertSpy(&model, &QAbstractItemModel::rowsInserted);
        QSignalSpy changeSpy(&model, &QAbstractItemModel::dataChanged);

        QVector<blue::BluetoothDeviceInfo> batch1 = {
            {"AA:BB:CC:DD:EE:01", "Phone A", "/dev/1", true, false, false, false, true},
            {"AA:BB:CC:DD:EE:02", "Speaker B", "/dev/2", true, false, false, false, false},
        };
        model.setDevices(batch1, {});
        QCOMPARE(resetSpy.count(), 0);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(insertSpy.count(), 2);

        batch1[0].connected = true;
        model.setDevices(batch1, "AA:BB:CC:DD:EE:01");
        QCOMPARE(resetSpy.count(), 0);
        QVERIFY(changeSpy.count() >= 1);
    }

    void dbusReplyMetaTypesAreRegistered() {
        blue::BluezTransport transport;
        Q_UNUSED(transport);
        QVERIFY(QMetaType::fromType<blue::DBusInterfaceMap>().isValid());
        QVERIFY(QMetaType::fromType<blue::DBusManagedObjectMap>().isValid());
        QVERIFY(QMetaType::fromType<blue::DBusMessageListMap>().isValid());
        QVERIFY(QMetaType::fromType<blue::DBusManufacturerData>().isValid());
    }

    void frozenSmokeAvatarsAndCustomOverride() {
        QTemporaryDir dir;
        blue::AvatarManager mgr(dir.path());

        const QImage a1 = blue::AvatarManager::generateFrozenSmoke("addr:+46705550142", 72);
        const QImage a2 = blue::AvatarManager::generateFrozenSmoke("+46 70-555 01 42", 72);
        const QImage b1 = blue::AvatarManager::generateFrozenSmoke("addr:+14155550199", 72);
        QCOMPARE(a1.size(), QSize(72, 72));
        QCOMPARE(a1, a2);
        QVERIFY(a1 != b1);

        const QString notifPath = mgr.notificationIconPath("addr:+46705550142", "ML");
        QVERIFY(!notifPath.isEmpty());
        QVERIFY(QFileInfo::exists(notifPath));
        QCOMPARE(QImage(notifPath).size(), QSize(128, 128));

        // Upload custom photo with explicit crop rect (left half red, right half blue)
        // and verify cropping the right half produces a blue avatar, plus reset.
        QImage custom(200, 100, QImage::Format_ARGB32);
        custom.fill(QColor("#cc2222"));
        for (int y = 0; y < 100; ++y)
            for (int x = 100; x < 200; ++x)
                custom.setPixelColor(x, y, QColor("#2266dd"));
        const QString srcPath = dir.filePath("upload.png");
        QVERIFY(custom.save(srcPath, "PNG"));

        QString err;
        QVERIFY2(mgr.setCustomAvatar("addr:+46705550142", srcPath, &err, QRectF(0.5, 0.0, 0.5, 1.0)), qPrintable(err));
        QVERIFY(mgr.hasCustomAvatar("addr:+46705550142"));
        const QImage rendered = mgr.renderAvatar("addr:+46705550142", 64);
        const QColor center = rendered.pixelColor(32, 32);
        QVERIFY2(center.blue() > 180 && center.red() < 80,
                 qPrintable(QString("Expected cropped blue center, got rgb(%1,%2,%3)")
                                .arg(center.red()).arg(center.green()).arg(center.blue())));
        QVERIFY(mgr.clearCustomAvatar("addr:+46705550142"));
        QVERIFY(!mgr.hasCustomAvatar("addr:+46705550142"));
        QVERIFY(!mgr.hasCustomOverride("addr:+46705550142"));

        // Randomize frozen-smoke avatar and verify it persists, differs, and resets cleanly.
        const QImage defaultSmoke = mgr.renderAvatar("addr:+46705550142", 64);
        QVERIFY(mgr.randomizeSmokeAvatar("addr:+46705550142"));
        QVERIFY(!mgr.hasCustomAvatar("addr:+46705550142"));
        QVERIFY(mgr.hasCustomOverride("addr:+46705550142"));
        const QImage rolled = mgr.renderAvatar("addr:+46705550142", 64);
        QVERIFY(rolled != defaultSmoke);
        QVERIFY(mgr.clearCustomAvatar("addr:+46705550142"));
        QVERIFY(!mgr.hasCustomOverride("addr:+46705550142"));
        QCOMPARE(mgr.renderAvatar("addr:+46705550142", 64), defaultSmoke);

        // Regression test: percent-encoded '+' (%2B) in phone numbers must never
        // be corrupted by QString::arg() when building avatarUrl().
        blue::Backend backend(dir.filePath("avatar-url.db"));
        const QString url1 = backend.avatarUrl("addr:+46735826391");
        QVERIFY2(url1.contains("%2B46735826391?v=1"), qPrintable(url1));
        QVERIFY(backend.saveCroppedAvatar("addr:+46735826391", srcPath, 0.5, 0.0, 0.5, 1.0));
        const QString url2 = backend.avatarUrl("addr:+46735826391");
        QVERIFY2(url2.contains("%2B46735826391?v=2"), qPrintable(url2));
        blue::AvatarProvider provider(backend.avatars());
        const QString providerId = url2.mid(QStringLiteral("image://avatar/").size());
        QSize sz;
        const QImage loaded = provider.requestImage(providerId, &sz, QSize(64, 64));
        const QColor loadedCenter = loaded.pixelColor(32, 32);
        QVERIFY2(loadedCenter.blue() > 180 && loadedCenter.red() < 80,
                 qPrintable(QString("AvatarProvider failed to load custom photo for %1: rgb(%2,%3,%4)")
                                .arg(providerId)
                                .arg(loadedCenter.red())
                                .arg(loadedCenter.green())
                                .arg(loadedCenter.blue())));
    }

    void translatorFollowsLanguageAndPlurals() {
        QTemporaryDir dir;
        writeFile(dir.path() + "/language", "da\n");
        writeFile(dir.path() + "/en.json", R"({"%n contacts": {"one": "%n contact", "other": "%n contacts"}})");
        writeFile(dir.path() + "/da.json", R"({"Send": "Send", "Messages": "Beskeder", "%n contacts": {"one": "%n kontakt", "other": "%n kontakter"}})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("da"));
        QCOMPARE(translator.translate("Main", "Messages"), QString("Beskeder"));
        QCOMPARE(translator.translate("Main", "%n contacts", nullptr, 1), QString("%n kontakt"));
        QCOMPARE(translator.translate("Main", "%n contacts", nullptr, 5), QString("%n kontakter"));
    }

    void mcpServerReadOnlyAndAllowSend() {
        QTemporaryDir dir;
        const QString db = dir.filePath("mcp.db");
        {
            blue::Backend backend(db);
            backend.loadDemoData();
        }

        const QString fakeSock = dir.filePath("no-gui.sock");
        blue::McpServer ro(db, false, fakeSock);

        // Initialize handshake.
        const auto init = ro.handleMessage({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}});
        QVERIFY(init.has_value());
        QCOMPARE(init->value("result").toObject().value("protocolVersion").toString(), QString("2024-11-05"));

        // Read-only server must NOT expose blue_send_message.
        const auto toolsRo = ro.handleMessage({{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}});
        QVERIFY(toolsRo.has_value());
        const QJsonArray roArr = toolsRo->value("result").toObject().value("tools").toArray();
        bool hasSendRo = false;
        for (const auto &v : roArr)
            if (v.toObject().value("name").toString() == "blue_send_message")
                hasSendRo = true;
        QVERIFY(!hasSendRo);

        // Calling blue_send_message on read-only server returns an error.
        const auto denied = ro.handleMessage({
            {"jsonrpc", "2.0"},
            {"id", 3},
            {"method", "tools/call"},
            {"params", QJsonObject{
                {"name", "blue_send_message"},
                {"arguments", QJsonObject{{"target", "Maja"}, {"message", "hello"}}},
            }},
        });
        QVERIFY(denied.has_value());
        QVERIFY(denied->value("result").toObject().value("isError").toBool());

        // Search tool finds demo messages cleanly.
        const auto search = ro.handleMessage({
            {"jsonrpc", "2.0"},
            {"id", 4},
            {"method", "tools/call"},
            {"params", QJsonObject{
                {"name", "blue_search_messages"},
                {"arguments", QJsonObject{{"query", "coffee"}}},
            }},
        });
        QVERIFY(search.has_value());
        const QString searchText = search->value("result").toObject().value("content").toArray().first().toObject().value("text").toString();
        QVERIFY(searchText.contains("Maja Lind"));

        // With allowSend=true, blue_send_message IS listed.
        blue::McpServer rw(db, true, fakeSock);
        const auto toolsRw = rw.handleMessage({{"jsonrpc", "2.0"}, {"id", 5}, {"method", "tools/list"}});
        QVERIFY(toolsRw.has_value());
        const QJsonArray rwArr = toolsRw->value("result").toObject().value("tools").toArray();
        bool hasSendRw = false;
        for (const auto &v : rwArr)
            if (v.toObject().value("name").toString() == "blue_send_message")
                hasSendRw = true;
        QVERIFY(hasSendRw);
    }

private:
    static void writeFile(const QString &path, const QByteArray &contents) {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(f.write(contents), contents.size());
    }
};

QTEST_MAIN(BlueTests)
#include "blue_tests.moc"
