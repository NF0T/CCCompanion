// SPDX-License-Identifier: GPL-3.0-or-later

#include "database/Database.h"
#include "database/SqlHelpers.h"
#include "logbook/ContactStore.h"
#include "migrate/CcLoggerImport.h"
#include "migrate/ParadoxTable.h"

#include <QTemporaryDir>
#include <QtTest>

#include <memory>

// Every callsign and contact here is made up.
class TestCcLoggerImport : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Database> m_db;
    CcLoggerImportOptions m_options;

    static ParadoxTable log(const QList<QVariantMap> &records)
    {
        ParadoxTable t;
        t.fields = QStringLiteral("Callsign Mobile State Date Time Frequency Band Mode OpState Mycall "
                                  "Operator MyAltCall QSL_Rec QSL_Sent AltQSLSent PointAward "
                                  "PointAwardCat AwdCertHunt AwdCertHuntEnd AwdWAS Address QSLFrontImage QSLBackImage")
                       .split(u' ');
        for (const QVariantMap &record : records) {
            QVariantMap all{{"Callsign", "Q1ABC"}, {"State", "IA"}, {"Date", QDate(2026, 3, 4)},
                            {"Time", "1:02:03"}, {"Band", "40M"}, {"Mode", "SSB"}, {"OpState", "MO"},
                            {"Mycall", "Q0AAA"}, {"QSL_Rec", "R"}, {"QSL_Sent", "S"}};
            all.insert(record);
            QVariantList row;
            for (const QString &field : std::as_const(t.fields))
                row.append(all.value(field));
            t.rows.append(row);
        }
        return t;
    }

    QString rows(const QString &sql) const
    {
        auto q = Sql::run(m_db->connection(), sql);
        if (!q)
            return q.error();
        QStringList out;
        while (q->next())
            out.append(q->value(0).toString());
        return out.join(u' ');
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_db = std::make_unique<Database>();
        QVERIFY(m_db->open(m_dir->filePath(QStringLiteral("log.db"))));
        m_options = {};
        m_options.personalCall = QStringLiteral("Q0AAA");
        m_options.formerCalls = {QStringLiteral("Q0OLD")};
        m_options.clubCalls = {QStringLiteral("Q0CLB")};
        m_options.granted = {{QStringLiteral("points"), QStringLiteral("100"), QStringLiteral("40M"),
                              QStringLiteral("SSB")},
                             {QStringLiteral("points"), QStringLiteral("500"), QStringLiteral("20M"),
                              QStringLiteral("PSK31")}};
    }

    void importsContactsAndClaims()
    {
        const ParadoxTable t = log({
            // One exchange on a state line, the first record also under the club call.
            {{"MyAltCall", "Q0CLB"}, {"AltQSLSent", "D"}, {"PointAward", "100"}, {"PointAwardCat", "Calls"},
             {"Address", "1 Main St"}},
            {{"OpState", "KS"}, {"Time", "1:02:40"}},
            // A later contact with the same station is another exchange.
            {{"Time", "2:02:40"}},
            {{"Callsign", "Q2ABC"}, {"Band", "20M"}, {"Mode", "PSK31"}, {"PointAward", "100"},
             {"PointAwardCat", "Calls"}},
            {{"Callsign", "Q3ABC"}, {"Mycall", {}}, {"Operator", "Q0OLD"}, {"AwdCertHunt", true},
             {"AwdCertHuntEnd", "100"}},
            {{"Callsign", "Q4ABC"}, {"Mycall", {}}},
            {{"Callsign", "Q5ABC"}, {"Mode", "PSK31"}, {"Band", "20M"}, {"PointAward", "500"},
             {"PointAwardCat", "Calls"}},
            // Claimed by the club, and an award the import does not know.
            {{"Callsign", "Q6ABC"}, {"Mycall", "Q0CLB"}, {"PointAward", "100"}, {"PointAwardCat", "Calls"},
             {"AwdWAS", true}},
        });
        const auto r = importCcLogger(m_db->connection(), t, m_options);
        QVERIFY2(r, qPrintable(r ? QString() : r.error()));
        QCOMPARE(rows(QStringLiteral(
                     "SELECT c.call || ',' || substr(time_utc, 12) || ',' || mode || ',' || own_state || ',' "
                     "|| coalesce(o.call, '?') || ',' || qsl_sent || ',' || (group_id IS NOT NULL) "
                     "FROM contact c LEFT JOIN own_call o ON o.id = own_call_id "
                     "ORDER BY c.call, time_utc, o.call")),
                 QStringLiteral("Q1ABC,01:02:03Z,SSB,MO,Q0AAA,S,1 Q1ABC,01:02:03Z,SSB,MO,Q0CLB,D,1 "
                                "Q1ABC,01:02:40Z,SSB,KS,Q0AAA,S,1 Q1ABC,02:02:40Z,SSB,MO,Q0AAA,S,0 "
                                "Q2ABC,01:02:03Z,PSK,MO,Q0AAA,S,0 Q3ABC,01:02:03Z,SSB,MO,Q0OLD,S,0 "
                                "Q4ABC,01:02:03Z,SSB,MO,?,S,0 Q5ABC,01:02:03Z,PSK,MO,Q0AAA,S,0 "
                                "Q6ABC,01:02:03Z,SSB,MO,Q0CLB,S,0"));
        // Only the certificates in the options are granted.
        QCOMPARE(rows(QStringLiteral(
                     "SELECT call_key || ',' || award || ',' || level || ',' || reuse_group || ',' || status "
                     "|| ',' || a.name FROM claim JOIN applicant a ON a.id = applicant_id ORDER BY 1")),
                 QStringLiteral("Q1ABC,points,100,points,granted,Q0AAA Q2ABC,points,100,points,planned,Q0AAA "
                                "Q3ABC,cert_hunter,100,cert_hunter,planned,Q0AAA "
                                "Q5ABC,points,500,points,granted,Q0AAA Q6ABC,points,100,points,planned,Q0CLB"));
        QCOMPARE(rows(QStringLiteral("SELECT original ->> 'Address' FROM import_record "
                                     "WHERE original ->> 'Address' <> ''")),
                 QStringLiteral("1 Main St"));
        QCOMPARE(rows(QStringLiteral("SELECT issue || ',' || call FROM review_item "
                                     "JOIN contact c ON c.id = contact_id ORDER BY call")),
                 QStringLiteral("own_call_missing,Q4ABC award_not_imported,Q6ABC"));
    }

    void importingAgainKeepsEdits()
    {
        QVERIFY(importCcLogger(m_db->connection(), log({{}, {{"Callsign", "Q2ABC"}}}), m_options));
        QVERIFY(Sql::run(m_db->connection(),
                         QStringLiteral("UPDATE contact SET name = 'Corrected' WHERE call = 'Q1ABC'")));
        QVERIFY(ContactStore(m_db->connection()).removeContact(
            rows(QStringLiteral("SELECT id FROM contact WHERE call = 'Q2ABC'")).toLongLong()));

        const auto r = importCcLogger(
            m_db->connection(), log({{}, {{"Callsign", "Q2ABC"}}, {{"Callsign", "Q3ABC"}}}), m_options);
        QVERIFY(r);
        QCOMPARE(r->contactsAdded, 1);
        QCOMPARE(rows(QStringLiteral("SELECT call || name FROM contact ORDER BY call")),
                 QStringLiteral("Q1ABCCorrected Q3ABC"));
    }

    void importsCardImages()
    {
        const auto write = [&](const QString &path, const QByteArray &bytes) {
            QFile file(m_dir->filePath(path));
            return QFileInfo(file).dir().mkpath(QStringLiteral(".")) && file.open(QIODevice::WriteOnly)
                && file.write(bytes) == bytes.size();
        };
        const auto read = [&](const QString &path) {
            QFile file(m_dir->filePath(path));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        QVERIFY(write(QStringLiteral("old/QSLCards/FRONT.JPG"), "front"));
        QVERIFY(write(QStringLiteral("old/QSLCards/back.jpg"), "back"));
        QVERIFY(write(QStringLiteral("cards/back.jpg"), "another card"));
        const ParadoxTable t = log({
            {{"MyAltCall", "Q0CLB"}, {"QSLFrontImage", "front.jpg"}, {"QSLBackImage", "back.jpg"}},
            {{"Callsign", "Q2ABC"}, {"QSLFrontImage", "gone.jpg"}},
        });
        QVERIFY(importCcLogger(m_db->connection(), t, m_options));
        for (const int added : {2, 0}) {
            const auto r = importCcLoggerCards(m_db->connection(), t, m_dir->filePath(QStringLiteral("old")),
                                               m_options);
            QVERIFY2(r, qPrintable(r ? QString() : r.error()));
            QCOMPARE(r->added, added);
            QCOMPARE(r->missing, 1);
        }
        QCOMPARE(rows(QStringLiteral("SELECT c.call || o.call || side FROM qsl_image JOIN contact c ON "
                                     "c.id = contact_id JOIN own_call o ON o.id = own_call_id ORDER BY side")),
                 QStringLiteral("Q1ABCQ0AAAback Q1ABCQ0AAAfront"));
        QCOMPARE(read(rows(QStringLiteral("SELECT path FROM qsl_image WHERE side = 'front'"))), "front");
        QCOMPARE(read(rows(QStringLiteral("SELECT path FROM qsl_image WHERE side = 'back'"))), "back");
        QCOMPARE(read(QStringLiteral("cards/back.jpg")), "another card");
        QCOMPARE(rows(QStringLiteral("SELECT issue || detail FROM review_item")),
                 QStringLiteral("card_image_missinggone.jpg"));
    }

    void importsAllOrNothing()
    {
        // The second claim uses a call again on the same band and mode.
        const QVariantMap claimed{{"PointAward", "100"}, {"PointAwardCat", "Calls"}};
        QVariantMap again = claimed;
        again.insert(QStringLiteral("Time"), QStringLiteral("5:00:00"));
        QVERIFY(!importCcLogger(m_db->connection(), log({claimed, again}), m_options));
        // Nobody said whose call this is.
        QVERIFY(!importCcLogger(m_db->connection(), log({{}, {{"Callsign", "Q2ABC"}, {"Mycall", "Q9ZZZ"}}}), m_options));
        QCOMPARE(rows(QStringLiteral("SELECT (SELECT count(*) FROM contact) + (SELECT count(*) FROM "
                                     "own_call) + (SELECT count(*) FROM import_record)")),
                 QStringLiteral("0"));
    }
};

QTEST_MAIN(TestCcLoggerImport)
#include "test_ccloggerimport.moc"
