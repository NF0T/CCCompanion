// SPDX-License-Identifier: GPL-3.0-or-later

#include "database/Database.h"

#include "database/SqlHelpers.h"

#include <QDateTime>
#include <QFileInfo>
#include <QUuid>

namespace {

// "CCCo". Tells our files from other SQLite files. NF0T Logger's database also
// has a schema_version table, so the table alone proves nothing.
constexpr int kApplicationId = 0x4343436F;

std::expected<int, QString> readInt(const QSqlDatabase &db, const QString &sql)
{
    auto query = Sql::run(db, sql);
    if (!query)
        return std::unexpected(query.error());
    if (!query->next())
        return std::unexpected(QStringLiteral("No result from: %1").arg(sql));
    return query->value(0).toInt();
}

} // namespace

Database::Database()
    : m_connectionName(QUuid::createUuid().toString())
{
}

Database::~Database()
{
    close();
}

void Database::close()
{
    if (!m_db.isValid())
        return;
    m_db.close();
    // removeDatabase() warns while any handle to the connection is alive.
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
}

std::expected<void, QString> Database::open(const QString &path, const QList<Migration> &migrations)
{
    close();
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(path);

    std::expected<void, QString> result;
    if (!m_db.open())
        result = std::unexpected(m_db.lastError().text());
    else
        result = prepare(migrations);

    if (!result)
        close();
    return result;
}

std::expected<void, QString> Database::prepare(const QList<Migration> &migrations)
{
    // Identify the file before changing anything in it, journal mode included.
    const auto objects = readInt(m_db, QStringLiteral("SELECT count(*) FROM sqlite_master"));
    if (!objects)
        return std::unexpected(objects.error());
    const auto applicationId = readInt(m_db, QStringLiteral("PRAGMA application_id"));
    if (!applicationId)
        return std::unexpected(applicationId.error());

    const bool isNew = *objects == 0;
    if (!isNew && *applicationId != kApplicationId)
        return std::unexpected(QStringLiteral("This file is not a CC Companion logbook."));

    int current = 0;
    if (!isNew) {
        const auto version = schemaVersion();
        if (!version)
            return std::unexpected(version.error());
        current = *version;
    }
    const int newest = migrations.isEmpty() ? 0 : migrations.last().version;
    if (current > newest) {
        return std::unexpected(
            QStringLiteral("This logbook was written by a newer version of CC Companion."));
    }

    for (const QString &pragma : {QStringLiteral("PRAGMA busy_timeout = 5000"),
                                  QStringLiteral("PRAGMA journal_mode = WAL"),
                                  QStringLiteral("PRAGMA foreign_keys = ON")}) {
        if (auto r = Sql::run(m_db, pragma); !r)
            return std::unexpected(r.error());
    }
    // SQLite ignores this pragma silently when built without foreign keys, and
    // the claim rules depend on them.
    const auto foreignKeys = readInt(m_db, QStringLiteral("PRAGMA foreign_keys"));
    if (!foreignKeys)
        return std::unexpected(foreignKeys.error());
    if (*foreignKeys != 1)
        return std::unexpected(QStringLiteral("This SQLite build does not enforce foreign keys."));

    for (const Migration &migration : migrations) {
        if (migration.version <= current)
            continue;
        if (current > 0) {
            if (auto r = backUp(current); !r)
                return r;
        }
        if (auto r = apply(migration); !r)
            return r;
        current = migration.version;
    }
    return {};
}

std::expected<int, QString> Database::schemaVersion() const
{
    return readInt(m_db, QStringLiteral("SELECT coalesce(max(version), 0) FROM schema_version"));
}

std::expected<void, QString> Database::backUp(int version) const
{
    const QFileInfo file(m_db.databaseName());
    const QString target = QStringLiteral("%1/%2.v%3-%4.backup.db")
                               .arg(file.absolutePath(), file.completeBaseName())
                               .arg(version)
                               .arg(QDateTime::currentDateTimeUtc().toString(
                                   QStringLiteral("yyyyMMdd'T'HHmmsszzz")));
    // Unlike a file copy, this includes changes still in the write-ahead log.
    if (auto r = Sql::run(m_db, QStringLiteral("VACUUM INTO ?"), {target}); !r)
        return std::unexpected(QStringLiteral("Could not back up the logbook: %1").arg(r.error()));
    return {};
}

std::expected<void, QString> Database::apply(const Migration &migration)
{
    const auto failed = [&](const QString &why) {
        return std::unexpected(QStringLiteral("Logbook update to version %1 failed: %2")
                                   .arg(migration.version)
                                   .arg(why));
    };

    Sql::Transaction transaction(m_db);
    if (auto r = transaction.begin(); !r)
        return failed(r.error());

    QStringList statements{
        QStringLiteral("PRAGMA application_id = %1").arg(kApplicationId),
        QStringLiteral("CREATE TABLE IF NOT EXISTS schema_version ("
                       " version INTEGER PRIMARY KEY,"
                       " applied_at TEXT NOT NULL DEFAULT (datetime('now'))) STRICT"),
    };
    statements += migration.statements;
    for (const QString &sql : statements) {
        if (auto r = Sql::run(m_db, sql); !r)
            return failed(r.error());
    }
    if (auto r = Sql::run(m_db, QStringLiteral("INSERT INTO schema_version (version) VALUES (?)"),
                          {migration.version});
        !r) {
        return failed(r.error());
    }
    if (auto r = transaction.commit(); !r)
        return failed(r.error());
    return {};
}
