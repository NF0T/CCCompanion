// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QVariantList>

#include <expected>

namespace Sql {

[[nodiscard]] inline std::expected<QSqlQuery, QString> run(
    const QSqlDatabase &db, const QString &sql, const QVariantList &values = {})
{
    QSqlQuery query(db);
    if (!query.prepare(sql))
        return std::unexpected(query.lastError().text());
    for (const QVariant &value : values)
        query.addBindValue(value);
    if (!query.exec())
        return std::unexpected(query.lastError().text());
    return query;
}

// Rolls back unless commit() succeeds.
class Transaction
{
public:
    explicit Transaction(const QSqlDatabase &db) : m_db(db) {}
    ~Transaction()
    {
        if (m_active)
            m_db.rollback();
    }
    Transaction(const Transaction &) = delete;
    Transaction &operator=(const Transaction &) = delete;

    [[nodiscard]] std::expected<void, QString> begin()
    {
        if (!m_db.transaction())
            return std::unexpected(m_db.lastError().text());
        m_active = true;
        return {};
    }

    [[nodiscard]] std::expected<void, QString> commit()
    {
        if (!m_db.commit())
            return std::unexpected(m_db.lastError().text());
        m_active = false;
        return {};
    }

private:
    QSqlDatabase m_db;
    bool m_active = false;
};

} // namespace Sql
