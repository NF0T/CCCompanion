// SPDX-License-Identifier: GPL-3.0-or-later

#include "migrate/ParadoxTable.h"

#include <QByteArrayView>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QtEndian>

#include <array>
#include <bit>
#include <cmath>
#include <optional>

// Paradox has no published specification. The layout here was worked out from
// ccLogger's own files, and covers the versions and field types found in them.

namespace {

enum FieldType : quint8 { Alpha = 1, Date = 2, Number = 6, Logical = 9, Memo = 12, Blob = 13 };

struct Field
{
    QString name;
    quint8 type;
    int size;
};

using Error = std::unexpected<QString>;

Error damaged(const QString &what)
{
    return Error(QStringLiteral("The table is damaged: %1.").arg(what));
}

// Out-of-range reads give 0 and set a flag, so that callers can check once
// after a group of reads.
class Bytes
{
public:
    explicit Bytes(QByteArrayView data) : m_data(data) {}

    QByteArrayView slice(qint64 offset, qint64 length)
    {
        if (offset < 0 || length < 0 || offset > m_data.size() || length > m_data.size() - offset) {
            m_ok = false;
            return {};
        }
        return m_data.sliced(offset, length);
    }

    template <typename T>
    T le(qint64 offset)
    {
        const auto bytes = slice(offset, sizeof(T));
        return bytes.isEmpty() ? T{} : qFromLittleEndian<T>(bytes.data());
    }

    bool ok() const { return m_ok; }

private:
    QByteArrayView m_data;
    bool m_ok = true;
};

// Qt converts Windows-1252 only when built with ICU, which not every platform has.
QString fromWindows1252(QByteArrayView bytes)
{
    static constexpr std::array<char16_t, 32> high{
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
        0x2039, 0x0152, 0x008D, 0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
        0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};
    QString text = QString::fromLatin1(bytes);
    for (QChar &c : text) {
        if (c.unicode() >= 0x80 && c.unicode() < 0xA0)
            c = QChar(high[c.unicode() - 0x80]);
    }
    return text;
}

std::expected<QByteArray, QString> readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error(QStringLiteral("Could not open %1: %2").arg(path, file.errorString()));
    QByteArray data = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return Error(QStringLiteral("Could not read %1: %2").arg(path, file.errorString()));
    return data;
}

// Windows ignores case in file names, so a copied folder may mix it.
std::expected<QByteArray, QString> readMemoFile(const QString &tablePath)
{
    const QFileInfo table(tablePath);
    const QString wanted = table.completeBaseName() + QStringLiteral(".MB");
    if (table.dir().exists(wanted))
        return readFile(table.dir().filePath(wanted));
    for (const QString &name : table.dir().entryList(QDir::Files)) {
        if (name.compare(wanted, Qt::CaseInsensitive) == 0)
            return readFile(table.dir().filePath(name));
    }
    return Error(QStringLiteral("The memo file %1 is missing.").arg(wanted));
}

// The .MB file, read when the first memo needs it: short memos are complete in
// the table, so a table can have memo fields and no .MB file.
class MemoFile
{
public:
    explicit MemoFile(const QString &tablePath) : m_tablePath(tablePath) {}

    std::expected<QByteArrayView, QString> data()
    {
        if (!m_data) {
            auto data = readMemoFile(m_tablePath);
            if (!data)
                return Error(data.error());
            m_data = *std::move(data);
        }
        return QByteArrayView(*m_data);
    }

private:
    QString m_tablePath;
    std::optional<QByteArray> m_data;
};

// A memo field holds the start of the text, then where the whole of it is.
std::expected<QByteArray, QString> memo(QByteArrayView raw, MemoFile &memoFile)
{
    constexpr int kPointerSize = 10;
    const qsizetype leadSize = raw.size() - kPointerSize;
    Bytes pointer(raw.sliced(leadSize));
    const auto location = pointer.le<quint32>(0);
    const auto length = pointer.le<quint32>(4);
    const auto counter = pointer.le<quint16>(8);
    if (length <= leadSize)
        return raw.first(length).toByteArray();

    const auto data = memoFile.data();
    if (!data)
        return Error(data.error());
    Bytes file(*data);
    constexpr qint64 kUnit = 4096;
    const qint64 block = location & 0xFFFFFF00;
    qint64 start = 0;
    qint64 end = 0;
    quint32 storedLength = 0;
    quint16 storedCounter = 0;
    switch (file.le<quint8>(block)) {
    case 2: // one memo on its own
        start = block + 9;
        end = block + kUnit * file.le<quint16>(block + 1);
        storedLength = file.le<quint32>(block + 3);
        storedCounter = file.le<quint16>(block + 7);
        break;
    case 3: { // several small memos, in units of 16 bytes
        constexpr int kEntries = 64;
        const int index = location & 0xFF;
        const qint64 entry = block + 12 + 5 * index;
        const int offset = file.le<quint8>(entry);
        const int units = file.le<quint8>(entry + 1);
        const int lastUnit = file.le<quint8>(entry + 4);
        // The text comes after the list of entries.
        if (index >= kEntries || 16 * offset < 12 + 5 * kEntries || units < 1 || lastUnit > 16)
            return damaged(QStringLiteral("a memo is not where the table says"));
        start = block + 16 * offset;
        end = block + kUnit;
        storedLength = 16 * (units - 1) + lastUnit;
        storedCounter = file.le<quint16>(entry + 2);
        break;
    }
    default:
        return damaged(QStringLiteral("a memo is not where the table says"));
    }
    const QByteArrayView text = file.slice(start, length);
    if (!file.ok() || start + length > end || storedLength != length || storedCounter != counter
        || !text.startsWith(raw.first(leadSize))) {
        return damaged(QStringLiteral("a memo does not match the table"));
    }
    return text.toByteArray();
}

// Numbers are stored so that they sort as plain bytes: big-endian, with the
// sign bit flipped, and for negative doubles every other bit as well.
std::expected<QVariant, QString> value(const Field &field, QByteArrayView raw, MemoFile &memoFile)
{
    if (raw.count('\0') == raw.size())
        return QVariant();
    switch (field.type) {
    case Alpha: {
        const qsizetype end = raw.indexOf('\0');
        if (end == 0) // cleared, with old text left behind it
            return QVariant();
        return fromWindows1252(end < 0 ? raw : raw.first(end));
    }
    case Date: {
        const qint64 days = qint64(qFromBigEndian<quint32>(raw.data())) - 0x80000000LL;
        // Day 1 is 1 January of the year 1.
        const QDate date = QDate(1, 1, 1).addDays(days - 1);
        if (days < 1 || !date.isValid())
            return damaged(QStringLiteral("%1 holds an impossible date").arg(field.name));
        return date;
    }
    case Number: {
        const auto bits = qFromBigEndian<quint64>(raw.data());
        constexpr quint64 kSign = 1ULL << 63;
        const auto number = std::bit_cast<double>(bits & kSign ? bits ^ kSign : ~bits);
        if (!std::isfinite(number))
            return damaged(QStringLiteral("%1 holds an impossible number").arg(field.name));
        return number;
    }
    case Logical: {
        const auto byte = quint8(raw.front());
        if (byte != 0x80 && byte != 0x81)
            return damaged(QStringLiteral("%1 is neither yes nor no").arg(field.name));
        return byte == 0x81;
    }
    case Memo:
        return memo(raw, memoFile).transform([](const QByteArray &m) {
            return QVariant(fromWindows1252(m));
        });
    default: // Blob; readFields() lets no other type through
        return memo(raw, memoFile).transform([](const QByteArray &m) { return QVariant(m); });
    }
}

bool sizeFits(quint8 type, int size)
{
    switch (type) {
    case Alpha: return size > 0;
    case Date: return size == 4;
    case Number: return size == 8;
    case Logical: return size == 1;
    default: return size >= 10;
    }
}

std::expected<QList<Field>, QString> readFields(Bytes &file, int version, int recordSize)
{
    constexpr qint64 kFieldInfo = 0x78;
    const int count = file.le<quint16>(0x21);
    // After the types: a pointer, one pointer per field, and the table's name.
    qint64 name = kFieldInfo + 2 * count + 4 + 4 * count + (version >= 12 ? 261 : 79);
    QList<Field> fields;
    QSet<QString> names;
    int total = 0;
    for (int i = 0; i < count; ++i) {
        const auto type = file.le<quint8>(kFieldInfo + 2 * i);
        const int size = file.le<quint8>(kFieldInfo + 2 * i + 1);
        QByteArray text;
        while (const char c = file.le<char>(name++))
            text.append(c);
        if (!file.ok())
            return damaged(QStringLiteral("its field list is cut short"));
        fields.append({fromWindows1252(text), type, size});
        if (type != Alpha && type != Date && type != Number && type != Logical && type != Memo
            && type != Blob) {
            return Error(QStringLiteral("Field %1 has type %2, which is not supported.")
                             .arg(fields.last().name)
                             .arg(type));
        }
        if (!sizeFits(type, size))
            return damaged(QStringLiteral("field %1 has the wrong size").arg(fields.last().name));
        if (text.isEmpty() || names.contains(fields.last().name.toUpper()))
            return damaged(QStringLiteral("a field name is blank or repeated"));
        names.insert(fields.last().name.toUpper());
        total += size;
    }
    if (fields.isEmpty() || total != recordSize)
        return damaged(QStringLiteral("its field list does not match its records"));
    return fields;
}

} // namespace

std::expected<ParadoxTable, QString> readParadoxTable(const QString &path)
{
    const auto data = readFile(path);
    if (!data)
        return Error(data.error());

    Bytes file(*data);
    const int recordSize = file.le<quint16>(0x00);
    const int headerSize = file.le<quint16>(0x02);
    const int fileType = file.le<quint8>(0x04);
    const int blockSize = 1024 * file.le<quint8>(0x05);
    const auto recordCount = file.le<quint32>(0x06);
    const int firstBlock = file.le<quint16>(0x0E);
    const int version = file.le<quint8>(0x39);
    auto encryption = file.le<quint32>(0x25);
    if (encryption == 0xFF00FF00) // the real value is elsewhere in newer files
        encryption = file.le<quint32>(0x5C);
    const int codePage = file.le<quint16>(0x6A);

    // Types 0 and 2 are tables with and without a key; others are index files.
    if (!file.ok() || (fileType != 0 && fileType != 2) || version < 5 || version > 12)
        return Error(QStringLiteral("%1 is not a Paradox table this program can read.").arg(path));
    if (encryption != 0)
        return Error(QStringLiteral("%1 is protected by a password.").arg(path));
    if (codePage != 1252)
        return Error(QStringLiteral("%1 uses code page %2, not 1252.").arg(path).arg(codePage));

    Bytes header(file.slice(0, headerSize));
    const auto fields = readFields(header, version, recordSize);
    if (!fields)
        return Error(fields.error());

    ParadoxTable table;
    for (const Field &field : *fields)
        table.fields.append(field.name);

    MemoFile memoFile(path);
    constexpr int kBlockHeader = 6;
    QSet<int> seen;
    for (int block = firstBlock; block != 0;) {
        if (seen.contains(block))
            return damaged(QStringLiteral("its blocks form a loop"));
        seen.insert(block);
        const qint64 start = headerSize + qint64(block - 1) * blockSize;
        Bytes content(file.slice(start, blockSize));
        const int next = content.le<quint16>(0);
        // Where the last record starts; negative when the block is empty.
        const int lastRecord = content.le<qint16>(4);
        if (lastRecord >= 0 && lastRecord % recordSize != 0)
            return damaged(QStringLiteral("a block does not hold whole records"));
        for (int at = 0; at <= lastRecord; at += recordSize) {
            const QByteArrayView record = content.slice(kBlockHeader + at, recordSize);
            if (!content.ok())
                break;
            QVariantList row;
            row.reserve(fields->size());
            qsizetype offset = 0;
            for (const Field &field : *fields) {
                auto v = value(field, record.sliced(offset, field.size), memoFile);
                if (!v)
                    return Error(v.error());
                row.append(*std::move(v));
                offset += field.size;
            }
            table.rows.append(std::move(row));
        }
        if (!file.ok() || !content.ok())
            return damaged(QStringLiteral("it is cut short"));
        block = next;
    }
    if (table.rows.size() != qsizetype(recordCount)) {
        return damaged(QStringLiteral("it should hold %1 records, but %2 were found")
                           .arg(recordCount)
                           .arg(table.rows.size()));
    }
    return table;
}
