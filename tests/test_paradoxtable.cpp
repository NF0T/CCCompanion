// SPDX-License-Identifier: GPL-3.0-or-later

#include "migrate/ParadoxTable.h"

#include <QDate>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {

QByteArray le(quint64 v, int size)
{
    QByteArray b;
    for (int i = 0; i < size; ++i)
        b.append(char(v >> (8 * i)));
    return b;
}

void put(QByteArray &file, qsizetype at, const QByteArray &bytes)
{
    file.replace(at, bytes.size(), bytes);
}

QByteArray pad(QByteArray b, int size)
{
    return b.leftJustified(size, '\0', true);
}

// What the memo field of a record holds: the start of the text, then a pointer.
QByteArray memoField(const QByteArray &text, quint32 location)
{
    return pad(text, 4) + le(location, 4) + le(text.size(), 4) + le(7, 2);
}

const QByteArray kShort("Hi");
const QByteArray kSmall("A memo \x93in quotes\x94");
const QByteArray kLarge(5000, 'x');
constexpr int kHeaderSize = 2048;
constexpr int kRecordSize = 8 + 4 + 8 + 1 + 14 + 14;

// Made-up data: three records in two blocks, the later block first in the file.
QByteArray table()
{
    QByteArray b(kHeaderSize + 2 * 1024, '\0');
    put(b, 0x00, le(kRecordSize, 2) + le(kHeaderSize, 2) + le(0, 1) + le(1, 1) + le(3, 4));
    put(b, 0x0E, le(2, 2));
    put(b, 0x21, le(6, 2));
    put(b, 0x25, le(0xFF00FF00, 4));
    put(b, 0x39, le(12, 1));
    put(b, 0x6A, le(1252, 2));
    put(b, 0x78, QByteArray::fromHex("01080204060809010c0e0d0e"));
    put(b, 0x78 + 12 + 4 + 24 + 261, QByteArray("Call\0Day\0Power\0Flag\0Note\0Raw", 28));

    const auto record = [](const char *call, const char *day, const char *power, const char *flag,
                           const QByteArray &note, const QByteArray &raw) {
        return pad(call, 8) + QByteArray::fromHex(day) + QByteArray::fromHex(power)
            + QByteArray::fromHex(flag) + pad(note, 14) + pad(raw, 14);
    };
    const int second = kHeaderSize, first = kHeaderSize + 1024;
    put(b, first, le(1, 2) + le(0, 2) + le(kRecordSize, 2)
            // 2026-03-04, 100.0, true
            + record("Q1ABC", "800b495f", "c059000000000000", "81", memoField(kShort, 0),
                     memoField(kSmall, 0x1001))
            + record("", "00000000", "0000000000000000", "00", {}, {}));
    put(b, second, le(0, 2) + le(2, 2) + le(0, 2)
            // 0001-01-01, -1.5, false
            + record("Zo\xEB\x80", "80000001", "4007ffffffffffff", "80",
                     memoField(kSmall, 0x1001), memoField(kLarge, 0x2000)));
    return b;
}

QByteArray memos()
{
    QByteArray b(0x4000, '\0');
    // Entry 1 of a shared block, at 0x50 units of 16 bytes.
    put(b, 0x1000, le(3, 1));
    put(b, 0x1000 + 12 + 5, le(0x50, 1) + le(2, 1) + le(7, 2) + le(kSmall.size() - 16, 1));
    put(b, 0x1500, kSmall);
    put(b, 0x2000, le(2, 1) + le(2, 2) + le(kLarge.size(), 4) + le(7, 2) + kLarge);
    return b;
}

} // namespace

class TestParadoxTable : public QObject
{
    Q_OBJECT

private:
    std::expected<ParadoxTable, QString> read(const QByteArray &db, const QByteArray &mb)
    {
        QTemporaryDir dir;
        for (const auto &[name, bytes] : {std::pair{"Log.DB", db}, std::pair{"log.mb", mb}}) {
            QFile file(dir.filePath(QString::fromLatin1(name)));
            if (bytes.isEmpty())
                continue;
            if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
                return std::unexpected(QStringLiteral("Could not write the test file"));
        }
        return readParadoxTable(dir.filePath(QStringLiteral("Log.DB")));
    }

private slots:
    void readsEveryKindOfValue()
    {
        const auto t = read(table(), memos());
        QVERIFY2(t, qPrintable(t.error_or(QString())));
        QCOMPARE(t->fields.join(u' '), QStringLiteral("Call Day Power Flag Note Raw"));
        const QString small = QStringLiteral("A memo \u201Cin quotes\u201D");
        const QList<QVariantList> expected{
            {QStringLiteral("Q1ABC"), QDate(2026, 3, 4), 100.0, true, QStringLiteral("Hi"), kSmall},
            QVariantList(6),
            {QStringLiteral("Zo\u00EB\u20AC"), QDate(1, 1, 1), -1.5, false, small, kLarge},
        };
        QCOMPARE(t->rows, expected);
    }

    void refusesDamage()
    {
        const QByteArray db = table(), mb = memos();
        QVERIFY(!read(db, {}));
        QVERIFY(!read(db.chopped(1024), mb));
        QVERIFY(!read(db, mb.first(0x1800)));

        const auto broken = [](QByteArray b, qsizetype at, int value) {
            put(b, at, le(value, 1));
            return b;
        };
        QVERIFY(!read(broken(db, 0x06, 4), mb));                   // a record is missing
        QVERIFY(!read(broken(db, 0x5C, 1), mb));                   // password
        QVERIFY(!read(broken(db, 0x6A, 0xB5), mb));                // another code page
        QVERIFY(!read(broken(db, kHeaderSize, 2), mb));            // blocks form a loop
        QVERIFY(!read(db, broken(mb, 0x1000 + 12 + 5 + 2, 8)));    // memo from another version
    }
};

QTEST_MAIN(TestParadoxTable)
#include "test_paradoxtable.moc"
