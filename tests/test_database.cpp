// SPDX-License-Identifier: GPL-3.0-or-later

#include "database/Database.h"
#include "database/SqlHelpers.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {

const Migration kFirst{1, {QStringLiteral("CREATE TABLE a (x INTEGER)"),
                           QStringLiteral("INSERT INTO a VALUES (7)")}};
const Migration kSecond{2, {QStringLiteral("ALTER TABLE a ADD COLUMN y INTEGER")}};
const Migration kThird{3, {QStringLiteral("ALTER TABLE a ADD COLUMN z INTEGER")}};
const Migration kBroken{2, {QStringLiteral("CREATE TABLE b (x INTEGER)"),
                            QStringLiteral("THIS IS NOT SQL")}};

QStringList backups(const QTemporaryDir &dir)
{
    return QDir(dir.path()).entryList({QStringLiteral("*.backup.db")});
}

QByteArray hash(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

} // namespace

class TestDatabase : public QObject
{
    Q_OBJECT

private slots:
    void createsAndReopens()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("log.db"));
        for (int i = 0; i < 2; ++i) {
            Database db;
            const auto r = db.open(path);
            QVERIFY2(r, qPrintable(r.error_or(QString())));
            QCOMPARE(db.schemaVersion().value_or(-1), schemaMigrations().last().version);
        }
        QVERIFY(backups(dir).isEmpty());
    }

    void newLogbookNeedsNoBackup()
    {
        QTemporaryDir dir;
        Database db;
        QVERIFY(db.open(dir.filePath(QStringLiteral("log.db")), {kFirst, kSecond}));
        QCOMPARE(db.schemaVersion().value_or(-1), 2);
        QVERIFY(backups(dir).isEmpty());
    }

    void backsUpBeforeUpgrading()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("log.db"));
        {
            Database db;
            QVERIFY(db.open(path, {kFirst}));
        }
        {
            Database db;
            QVERIFY(db.open(path, {kFirst, kSecond, kThird}));
            QCOMPARE(db.schemaVersion().value_or(-1), 3);
        }
        QCOMPARE(backups(dir).size(), 1);

        Database old;
        QVERIFY(old.open(dir.filePath(backups(dir).first()), {kFirst}));
        QCOMPARE(old.schemaVersion().value_or(-1), 1);
        auto q = Sql::run(old.connection(), QStringLiteral("SELECT x FROM a"));
        QVERIFY(q && q->next());
        QCOMPARE(q->value(0).toInt(), 7);
    }

    void failedUpgradeChangesNothing()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("log.db"));
        {
            Database db;
            QVERIFY(db.open(path, {kFirst}));
        }
        {
            Database db;
            QVERIFY(!db.open(path, {kFirst, kBroken}));
        }
        Database db;
        QVERIFY(db.open(path, {kFirst}));
        QCOMPARE(db.schemaVersion().value_or(-1), 1);
        QCOMPARE(db.connection().tables().contains(QStringLiteral("b")), false);
    }

    void refusesNewerLogbook()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("log.db"));
        {
            Database db;
            QVERIFY(db.open(path, {kFirst, kSecond}));
        }
        Database db;
        QVERIFY(!db.open(path, {kFirst}));
    }

    void refusesOtherPrograms_data()
    {
        QTest::addColumn<QString>("sql");
        // Shaped like NF0T Logger's file, which also has schema_version.
        QTest::newRow("tables") << "CREATE TABLE schema_version (version INTEGER)";
        QTest::newRow("no tables yet") << "PRAGMA application_id = 1";
    }

    void refusesOtherPrograms()
    {
        QFETCH(QString, sql);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("other.db"));
        {
            auto other = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("other"));
            other.setDatabaseName(path);
            QVERIFY(other.open());
            QVERIFY(Sql::run(other, sql));
            other.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("other"));

        const QByteArray before = hash(path);
        {
            Database db;
            QVERIFY(!db.open(path));
        }
        QCOMPARE(hash(path), before);
    }
};

QTEST_MAIN(TestDatabase)
#include "test_database.moc"
