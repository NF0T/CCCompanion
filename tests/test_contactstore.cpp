// SPDX-License-Identifier: GPL-3.0-or-later

#include "database/Database.h"
#include "database/SqlHelpers.h"
#include "logbook/ContactStore.h"

#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <memory>

// Every callsign here is made up.
class TestContactStore : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Database> m_db;
    std::unique_ptr<ContactStore> m_store;
    qint64 m_person = 0, m_club = 0;
    qint64 m_personal = 0, m_former = 0, m_clubCall = 0, m_event = 0;

    Contact make(const QString &call, std::optional<qint64> ownCall) const
    {
        Contact c;
        c.time = QDateTime(QDate(2026, 3, 4), QTime(1, 2, 3), QTimeZone::utc());
        c.band = QStringLiteral("40M");
        c.mode = QStringLiteral("SSB");
        c.call = call;
        c.state = QStringLiteral("IA");
        c.ownCallId = ownCall;
        return c;
    }

    qint64 add(const Contact &c)
    {
        const auto ids = m_store->addExchange({c});
        return ids ? ids->first() : -1;
    }

    Claim points(qint64 applicant, qint64 contact) const
    {
        Claim k;
        k.applicantId = applicant;
        k.contactId = contact;
        k.award = QStringLiteral("points");
        k.reuseGroup = QStringLiteral("points");
        k.level = QStringLiteral("100");
        return k;
    }

    int count(const QString &table) const
    {
        auto q = Sql::run(m_db->connection(), QStringLiteral("SELECT count(*) FROM ") + table);
        return q && q->next() ? q->value(0).toInt() : -1;
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_db = std::make_unique<Database>();
        const auto r = m_db->open(m_dir->filePath(QStringLiteral("log.db")));
        QVERIFY2(r, qPrintable(r.error_or(QString())));
        m_store = std::make_unique<ContactStore>(m_db->connection());

        m_person = m_store->addApplicant(QStringLiteral("Operator")).value_or(-1);
        m_club = m_store->addApplicant(QStringLiteral("Club")).value_or(-1);
        m_personal = m_store->addOwnCall({0, QStringLiteral("q0aaa"), OwnCallKind::Personal, m_person, {}, {}}).value_or(-1);
        m_former = m_store->addOwnCall({0, QStringLiteral("Q0OLD"), OwnCallKind::Former, m_person, {}, {}}).value_or(-1);
        m_clubCall = m_store->addOwnCall({0, QStringLiteral("Q0CLB"), OwnCallKind::Club, m_club, {}, {}}).value_or(-1);
        m_event = m_store->addOwnCall({0, QStringLiteral("Q0E"), OwnCallKind::SpecialEvent, std::nullopt, QDate(2026, 3, 1), QDate(2026, 3, 14)}).value_or(-1);
        for (const qint64 id : {m_person, m_club, m_personal, m_former, m_clubCall, m_event})
            QVERIFY(id > 0);
    }

    void cleanup()
    {
        m_store.reset();
        m_db.reset();
        m_dir.reset();
    }

    void ownCallsRoundTrip()
    {
        const auto calls = m_store->ownCalls();
        QVERIFY(calls);
        QCOMPARE(calls->size(), 4);
        QCOMPARE(calls->at(0).call, QStringLiteral("Q0AAA"));
        QCOMPARE(calls->at(1).kind, OwnCallKind::Former);
        QCOMPARE(calls->at(3).applicantId, std::nullopt);
        QCOMPARE(calls->at(3).validTo, QDate(2026, 3, 14));
        // Only special event calls may lack an applicant, and they must.
        QVERIFY(!m_store->addOwnCall({0, QStringLiteral("Q0BAD"), OwnCallKind::Club, std::nullopt, {}, {}}));
        QVERIFY(!m_store->addOwnCall({0, QStringLiteral("Q0F"), OwnCallKind::SpecialEvent, m_person, {}, {}}));
    }

    void everyFieldRoundTrips()
    {
        Contact c = make(QStringLiteral("Q1ABC"), m_personal);
        c.freqMhz = 7.188;
        c.designator = Designator::Mobile;
        c.holder = 2;
        c.ownDesignator = Designator::Portable;
        c.ownState = QStringLiteral("WI");
        c.rstSent = QStringLiteral("59");
        c.rstRcvd = QStringLiteral("57");
        c.name = QStringLiteral("Zoë");
        c.city = QStringLiteral("City");
        c.county = QStringLiteral("County");
        c.country = QStringLiteral("Country");
        c.grid = QStringLiteral("EN42");
        c.netName = QStringLiteral("Net");
        c.ncsCall = QStringLiteral("Q2NCS");
        c.remarks = QStringLiteral("Remarks");
        c.qslRcvd = QslReceived::Received;
        c.qslSent = QslSent::DirectNotSent;
        c.qslRcvdDate = QDate(2026, 4, 5);
        c.qslSentDate = QDate(2026, 4, 6);
        c.qslRoute = QStringLiteral("Direct");
        c.id = add(c);
        QVERIFY(c.id > 0);
        QCOMPARE(m_store->contact(c.id).value_or(Contact{}), c);

        // One flag at a time, so that swapped columns cannot cancel out.
        for (bool Contact::*flag : {&Contact::stateCapital, &Contact::yl, &Contact::twoLetter,
                                    &Contact::dx, &Contact::combo, &Contact::officer,
                                    &Contact::masters}) {
            c.*flag = true;
            QVERIFY(m_store->updateContact(c));
            QCOMPARE(m_store->contact(c.id).value_or(Contact{}), c);
            c.*flag = false;
        }
    }

    void timesAreStoredAsUtc()
    {
        Contact c = make(QStringLiteral("Q1ABC"), m_personal);
        c.time = QDateTime(QDate(2026, 3, 3), QTime(20, 2, 3), QTimeZone::fromSecondsAheadOfUtc(-5 * 3600));
        const auto saved = m_store->contact(add(c));
        QVERIFY(saved);
        QCOMPARE(saved->time, c.time);
        QCOMPARE(saved->time.date(), QDate(2026, 3, 4));

        c.time = {};
        QVERIFY(!m_store->addExchange({c}));
    }

    void exchangeIsLinked()
    {
        const auto ids = m_store->addExchange({make(QStringLiteral("Q1ABC"), m_personal),
                                               make(QStringLiteral("Q1ABC"), m_clubCall),
                                               make(QStringLiteral("Q1ABC"), m_event)});
        QVERIFY(ids);
        const auto first = m_store->contact(ids->first());
        QVERIFY(first && first->groupId);
        const auto group = m_store->contactsInGroup(*first->groupId);
        QVERIFY(group);
        QCOMPARE(group->size(), 3);
        QCOMPARE(group->at(1).ownCallId, std::optional(m_clubCall));

        for (const qint64 id : *ids)
            QVERIFY(m_store->removeContact(id));
        QCOMPARE(count(QStringLiteral("contact_group")), 0);
    }

    void exchangeIsAllOrNothing()
    {
        QVERIFY(!m_store->addExchange({make(QStringLiteral("Q1ABC"), m_personal),
                                       make(QString(), m_clubCall)}));
        QCOMPARE(count(QStringLiteral("contact")), 0);
        QCOMPARE(count(QStringLiteral("contact_group")), 0);
    }

    void exchangeFitsInLargerTransaction()
    {
        const QList<Contact> pair{make(QStringLiteral("Q1ABC"), m_personal),
                                  make(QStringLiteral("Q1ABC"), m_clubCall)};
        {
            Sql::Transaction outer(m_db->connection());
            QVERIFY(outer.begin());
            QVERIFY(m_store->addExchange(pair));
        }
        QCOMPARE(count(QStringLiteral("contact")), 0);
        {
            Sql::Transaction outer(m_db->connection());
            QVERIFY(outer.begin());
            QVERIFY(m_store->addExchange(pair));
            // A failed exchange undoes only itself.
            QVERIFY(!m_store->addExchange({pair.first(), make(QString(), m_personal)}));
            QVERIFY(outer.commit());
        }
        QCOMPARE(count(QStringLiteral("contact")), 2);
        QCOMPARE(count(QStringLiteral("contact_group")), 1);
    }

    void unlinkingRemovesEmptyGroup()
    {
        const auto ids = m_store->addExchange({make(QStringLiteral("Q1ABC"), m_personal),
                                               make(QStringLiteral("Q1ABC"), m_clubCall)});
        QVERIFY(ids);
        for (const qint64 id : *ids) {
            // The group stays while any contact is still in it.
            QCOMPARE(count(QStringLiteral("contact_group")), 1);
            Contact c = m_store->contact(id).value_or(Contact{});
            c.groupId.reset();
            QVERIFY(m_store->updateContact(c));
        }
        QCOMPARE(count(QStringLiteral("contact_group")), 0);
    }

    void callKeys_data()
    {
        QTest::addColumn<QString>("call");
        QTest::addColumn<QString>("state");
        QTest::addColumn<QString>("country");
        QTest::addColumn<int>("holder");
        QTest::addColumn<QString>("key");
        QTest::newRow("fixed ignores state") << " q1abc " << "ia" << "" << 1 << "Q1ABC";
        QTest::newRow("mobile") << "Q1ABC/M" << "ia" << "Country" << 1 << "Q1ABC/M@IA";
        QTest::newRow("portable") << "q1abc/p" << "WI" << "" << 1 << "Q1ABC/P@WI";
        QTest::newRow("space before suffix") << "Q1ABC /M" << "IA" << "" << 1 << "Q1ABC/M@IA";
        QTest::newRow("mobile abroad") << "Q1ABC/M" << "" << "Country" << 1 << "Q1ABC/M@COUNTRY";
        QTest::newRow("reissued") << "Q1ABC" << "IA" << "" << 2 << "Q1ABC#2";
    }

    void callKeys()
    {
        QFETCH(QString, call);
        QFETCH(QString, state);
        QFETCH(QString, country);
        QFETCH(int, holder);
        Contact c;
        c.call = call;
        c.state = state;
        c.country = country;
        c.holder = holder;
        normalize(c);
        QTEST(callKey(c), "key");
    }

    void claimSpendsCallOncePerTrack()
    {
        const qint64 first = add(make(QStringLiteral("Q1ABC"), m_personal));
        QVERIFY(m_store->addClaim(points(m_person, first)));

        // The former call shares the history; another level does not help.
        const qint64 again = add(make(QStringLiteral("Q1ABC"), m_former));
        Claim k = points(m_person, again);
        k.level = QStringLiteral("500");
        QVERIFY(!m_store->addClaim(k));

        // Other awards may use the same call.
        k.reuseGroup.clear();
        k.award = QStringLiteral("was");
        QVERIFY(m_store->addClaim(k));

        // Certificate Hunter takes calls spent on Points, but only once itself.
        k.award = k.reuseGroup = QStringLiteral("cert_hunter");
        QVERIFY(m_store->addClaim(k));
        k.contactId = first;
        QVERIFY(!m_store->addClaim(k));

        // Another band, and the same call mobile, are both new.
        Contact band = make(QStringLiteral("Q1ABC"), m_personal);
        band.band = QStringLiteral("75M");
        QVERIFY(m_store->addClaim(points(m_person, add(band))));
        const qint64 mobile = add(make(QStringLiteral("Q1ABC/M"), m_personal));
        QVERIFY(m_store->addClaim(points(m_person, mobile)));

        // The club's history is its own.
        const qint64 club = add(make(QStringLiteral("Q1ABC"), m_clubCall));
        QVERIFY(m_store->addClaim(points(m_club, club)));
    }

    void claimMustBelongToApplicant()
    {
        const qint64 personal = add(make(QStringLiteral("Q1ABC"), m_personal));
        const qint64 event = add(make(QStringLiteral("Q1ABC"), m_event));
        const qint64 unknown = add(make(QStringLiteral("Q1DEF"), std::nullopt));
        QVERIFY(!m_store->addClaim(points(m_club, personal)));
        QVERIFY(!m_store->addClaim(points(m_person, event)));
        QVERIFY(m_store->addClaim(points(m_person, unknown)));

        // Filling in the unknown call later must respect the claim.
        Contact c = m_store->contact(unknown).value_or(Contact{});
        c.ownCallId = m_clubCall;
        QVERIFY(!m_store->updateContact(c));
        c.ownCallId = m_event;
        QVERIFY(!m_store->updateContact(c));
        c.ownCallId = m_former;
        QVERIFY(m_store->updateContact(c));
        // Once known, it cannot be cleared from under the claim.
        c.ownCallId.reset();
        QVERIFY(!m_store->updateContact(c));
    }

    void unknownOwnCallHasOneApplicant()
    {
        const qint64 id = add(make(QStringLiteral("Q1ABC"), std::nullopt));
        QVERIFY(m_store->addClaim(points(m_person, id)));
        Claim k = points(m_club, id);
        QVERIFY(!m_store->addClaim(k));
        k = points(m_person, id);
        k.award = QStringLiteral("was");
        k.reuseGroup.clear();
        const auto second = m_store->addClaim(k);
        QVERIFY(second);

        const auto move = [&] {
            return Sql::run(m_db->connection(),
                            QStringLiteral("UPDATE claim SET applicant_id = ? WHERE contact_id = ?"),
                            {m_club, id});
        };
        QVERIFY(!move());
        // A single claim may still be corrected.
        QVERIFY(Sql::run(m_db->connection(), QStringLiteral("DELETE FROM claim WHERE id = ?"), {*second}));
        QVERIFY(move());
    }

    void sentClaimsFixBandAndMode_data()
    {
        QTest::addColumn<ClaimStatus>("status");
        QTest::addColumn<bool>("allowed");
        QTest::newRow("planned") << ClaimStatus::Planned << true;
        QTest::newRow("submitted") << ClaimStatus::Submitted << false;
        QTest::newRow("granted") << ClaimStatus::Granted << false;
    }

    void sentClaimsFixBandAndMode()
    {
        QFETCH(ClaimStatus, status);
        const qint64 id = add(make(QStringLiteral("Q1ABC"), m_personal));
        Claim k = points(m_person, id);
        k.status = status;
        QVERIFY(m_store->addClaim(k));

        const Contact saved = m_store->contact(id).value_or(Contact{});
        Contact c = saved;
        c.band = QStringLiteral("20M");
        QTEST(m_store->updateContact(c).has_value(), "allowed");
        c = saved;
        c.mode = QStringLiteral("CW");
        QTEST(m_store->updateContact(c).has_value(), "allowed");
        // Other corrections stay possible.
        c = saved;
        c.name = QStringLiteral("Name");
        QVERIFY(m_store->updateContact(c));
    }

    void impossibleDatesAreRefused()
    {
        QVERIFY(!m_store->addOwnCall({0, QStringLiteral("Q0X"), OwnCallKind::Club, m_club,
                                      QDate(2026, 3, 2), QDate(2026, 3, 1)}));
        const qint64 id = add(make(QStringLiteral("Q1ABC"), m_personal));
        QVERIFY(!Sql::run(m_db->connection(),
                          QStringLiteral("UPDATE contact SET time_utc = '' WHERE id = ?"), {id}));
    }

    void editsCannotBreakClaims()
    {
        const qint64 first = add(make(QStringLiteral("Q1ABC"), m_personal));
        const qint64 second = add(make(QStringLiteral("Q1ABD"), m_personal));
        QVERIFY(m_store->addClaim(points(m_person, first)));
        QVERIFY(m_store->addClaim(points(m_person, second)));

        Contact c = m_store->contact(second).value_or(Contact{});
        c.call = QStringLiteral("Q1ABC");
        QVERIFY(!m_store->updateContact(c));
        c.call = QStringLiteral("Q1ABE");
        QVERIFY(m_store->updateContact(c));
        auto q = Sql::run(m_db->connection(),
                          QStringLiteral("SELECT call_key FROM claim WHERE contact_id = ?"), {second});
        QVERIFY(q && q->next());
        QCOMPARE(q->value(0).toString(), QStringLiteral("Q1ABE"));

        QVERIFY(!m_store->removeContact(first));
    }
};

QTEST_MAIN(TestContactStore)
#include "test_contactstore.moc"
