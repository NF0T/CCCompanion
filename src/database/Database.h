// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

#include <expected>

struct Migration
{
    int version = 0;
    // One SQL statement per entry: QSqlQuery runs only one at a time, and
    // trigger bodies contain semicolons, so a script cannot simply be split.
    QStringList statements;
};

// The application's migrations, in version order. Never alter a merged one.
const QList<Migration> &schemaMigrations();

// Owns the connection to one logbook file. Use it from the thread that opened it.
class Database
{
public:
    Database();
    ~Database();
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    // Creates the file if needed and brings its schema up to date. An existing
    // logbook is copied beside itself before each migration.
    [[nodiscard]] std::expected<void, QString> open(
        const QString &path, const QList<Migration> &migrations = schemaMigrations());
    void close();

    QSqlDatabase connection() const { return m_db; }
    [[nodiscard]] std::expected<int, QString> schemaVersion() const;

private:
    [[nodiscard]] std::expected<void, QString> prepare(const QList<Migration> &migrations);
    [[nodiscard]] std::expected<void, QString> backUp(int version) const;
    [[nodiscard]] std::expected<void, QString> apply(const Migration &migration);

    QString m_connectionName;
    QSqlDatabase m_db;
};
