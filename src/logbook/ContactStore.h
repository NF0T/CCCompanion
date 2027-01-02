// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "logbook/Contact.h"

#include <QList>
#include <QSqlDatabase>

#include <expected>

// Reads and writes contacts, own calls and claims in an open logbook.
// Must not outlive the Database whose connection it uses.
class ContactStore
{
public:
    explicit ContactStore(const QSqlDatabase &db) : m_db(db) {}

    [[nodiscard]] std::expected<qint64, QString> addApplicant(const QString &name);
    [[nodiscard]] std::expected<qint64, QString> addOwnCall(const OwnCall &ownCall);
    [[nodiscard]] std::expected<QList<OwnCall>, QString> ownCalls() const;

    // Saves every record made from one exchange, or none of them. More than
    // one record is linked in a new group. Returns the ids in the given order.
    [[nodiscard]] std::expected<QList<qint64>, QString> addExchange(QList<Contact> contacts);

    [[nodiscard]] std::expected<Contact, QString> contact(qint64 id) const;
    [[nodiscard]] std::expected<QList<Contact>, QString> contactsInGroup(qint64 groupId) const;
    [[nodiscard]] std::expected<void, QString> updateContact(Contact contact);
    [[nodiscard]] std::expected<void, QString> removeContact(qint64 id);

    [[nodiscard]] std::expected<qint64, QString> addClaim(const Claim &claim);

private:
    QSqlDatabase m_db;
};
