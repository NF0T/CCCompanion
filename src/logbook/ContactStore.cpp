// SPDX-License-Identifier: GPL-3.0-or-later

#include "logbook/ContactStore.h"

#include "database/SqlHelpers.h"

#include <QStringList>
#include <QTimeZone>
#include <QVariantList>

namespace {

const QString kTimeFormat = QStringLiteral("yyyy-MM-dd'T'HH:mm:ss'Z'");

const QStringList kColumns{
    QStringLiteral("group_id"),      QStringLiteral("time_utc"),       QStringLiteral("band"),
    QStringLiteral("mode"),          QStringLiteral("freq_mhz"),       QStringLiteral("call"),
    QStringLiteral("designator"),    QStringLiteral("state"),          QStringLiteral("holder"),
    QStringLiteral("own_call_id"),   QStringLiteral("own_designator"), QStringLiteral("own_state"),
    QStringLiteral("rst_sent"),      QStringLiteral("rst_rcvd"),       QStringLiteral("name"),
    QStringLiteral("city"),          QStringLiteral("county"),         QStringLiteral("country"),
    QStringLiteral("grid"),          QStringLiteral("net_name"),       QStringLiteral("ncs_call"),
    QStringLiteral("remarks"),       QStringLiteral("state_capital"),  QStringLiteral("yl"),
    QStringLiteral("two_letter"),    QStringLiteral("dx"),             QStringLiteral("combo"),
    QStringLiteral("officer"),       QStringLiteral("masters"),        QStringLiteral("qsl_rcvd"),
    QStringLiteral("qsl_sent"),      QStringLiteral("qsl_rcvd_date"),  QStringLiteral("qsl_sent_date"),
    QStringLiteral("qsl_route"),     QStringLiteral("call_key"),       QStringLiteral("own_location"),
    QStringLiteral("own_rig"),       QStringLiteral("own_antenna"),    QStringLiteral("own_power_w"),
    QStringLiteral("qsl_message"),   QStringLiteral("qsl_info"),       QStringLiteral("award_notes"),
    QStringLiteral("tri_point"),     QStringLiteral("old_timer"),      QStringLiteral("relay"),
    QStringLiteral("net_control"),
};

// A null QString binds as SQL NULL, which the NOT NULL text columns refuse.
QVariant text(const QString &s)
{
    return s.isNull() ? QStringLiteral("") : s;
}

QVariant date(const QDate &d)
{
    return d.isValid() ? QVariant(d.toString(Qt::ISODate)) : QVariant();
}

QDate toDate(const QVariant &v)
{
    return QDate::fromString(v.toString(), Qt::ISODate);
}

template <typename T>
QVariant optional(const std::optional<T> &v)
{
    return v ? QVariant(*v) : QVariant();
}

std::optional<qint64> toOptionalId(const QVariant &v)
{
    return v.isNull() ? std::nullopt : std::optional(v.toLongLong());
}

QString toText(Designator d)
{
    switch (d) {
    case Designator::Mobile: return QStringLiteral("M");
    case Designator::Portable: return QStringLiteral("P");
    case Designator::Fixed: break;
    }
    return QStringLiteral("");
}

Designator toDesignator(const QVariant &v)
{
    const QString s = v.toString();
    if (s == QLatin1String("M"))
        return Designator::Mobile;
    return s == QLatin1String("P") ? Designator::Portable : Designator::Fixed;
}

QString toText(OwnCallKind k)
{
    switch (k) {
    case OwnCallKind::Former: return QStringLiteral("former");
    case OwnCallKind::Club: return QStringLiteral("club");
    case OwnCallKind::SpecialEvent: return QStringLiteral("special_event");
    case OwnCallKind::Personal: break;
    }
    return QStringLiteral("personal");
}

OwnCallKind toOwnCallKind(const QVariant &v)
{
    for (const auto kind : {OwnCallKind::Former, OwnCallKind::Club, OwnCallKind::SpecialEvent}) {
        if (v.toString() == toText(kind))
            return kind;
    }
    return OwnCallKind::Personal;
}

QString toText(ClaimStatus s)
{
    switch (s) {
    case ClaimStatus::Submitted: return QStringLiteral("submitted");
    case ClaimStatus::Granted: return QStringLiteral("granted");
    case ClaimStatus::Planned: break;
    }
    return QStringLiteral("planned");
}

template <typename Code>
QVariant code(Code c)
{
    return QString(QLatin1Char(static_cast<char>(c)));
}

template <typename Code>
Code toCode(const QVariant &v)
{
    return static_cast<Code>(v.toString().at(0).toLatin1());
}

// Same order as kColumns.
QVariantList values(const Contact &c)
{
    return {
        optional(c.groupId), c.time.toUTC().toString(kTimeFormat), text(c.band),
        text(c.mode), optional(c.freqMhz), text(c.call),
        toText(c.designator), text(c.state), c.holder,
        optional(c.ownCallId), toText(c.ownDesignator), text(c.ownState),
        text(c.rstSent), text(c.rstRcvd), text(c.name),
        text(c.city), text(c.county), text(c.country),
        text(c.grid), text(c.netName), text(c.ncsCall),
        text(c.remarks), int(c.stateCapital), int(c.yl),
        int(c.twoLetter), int(c.dx), int(c.combo),
        int(c.officer), int(c.masters), code(c.qslRcvd),
        code(c.qslSent), date(c.qslRcvdDate), date(c.qslSentDate),
        text(c.qslRoute), callKey(c), text(c.ownLocation),
        text(c.ownRig), text(c.ownAntenna), optional(c.ownPowerW),
        text(c.qslMessage), text(c.qslInfo), text(c.awardNotes),
        int(c.triPoint), int(c.oldTimer), int(c.relay),
        int(c.netControl),
    };
}

Contact toContact(const QSqlQuery &q)
{
    const auto v = [&q](const char *column) { return q.value(QLatin1String(column)); };
    Contact c;
    c.id = v("id").toLongLong();
    c.groupId = toOptionalId(v("group_id"));
    c.time = QDateTime::fromString(v("time_utc").toString(), kTimeFormat);
    c.time.setTimeZone(QTimeZone::utc());
    c.band = v("band").toString();
    c.mode = v("mode").toString();
    if (!v("freq_mhz").isNull())
        c.freqMhz = v("freq_mhz").toDouble();
    c.call = v("call").toString();
    c.designator = toDesignator(v("designator"));
    c.state = v("state").toString();
    c.holder = v("holder").toInt();
    c.ownCallId = toOptionalId(v("own_call_id"));
    c.ownDesignator = toDesignator(v("own_designator"));
    c.ownState = v("own_state").toString();
    c.rstSent = v("rst_sent").toString();
    c.rstRcvd = v("rst_rcvd").toString();
    c.name = v("name").toString();
    c.city = v("city").toString();
    c.county = v("county").toString();
    c.country = v("country").toString();
    c.grid = v("grid").toString();
    c.netName = v("net_name").toString();
    c.ncsCall = v("ncs_call").toString();
    c.remarks = v("remarks").toString();
    c.stateCapital = v("state_capital").toBool();
    c.yl = v("yl").toBool();
    c.twoLetter = v("two_letter").toBool();
    c.dx = v("dx").toBool();
    c.combo = v("combo").toBool();
    c.officer = v("officer").toBool();
    c.masters = v("masters").toBool();
    c.qslRcvd = toCode<QslReceived>(v("qsl_rcvd"));
    c.qslSent = toCode<QslSent>(v("qsl_sent"));
    c.qslRcvdDate = toDate(v("qsl_rcvd_date"));
    c.qslSentDate = toDate(v("qsl_sent_date"));
    c.qslRoute = v("qsl_route").toString();
    c.ownLocation = v("own_location").toString();
    c.ownRig = v("own_rig").toString();
    c.ownAntenna = v("own_antenna").toString();
    if (!v("own_power_w").isNull())
        c.ownPowerW = v("own_power_w").toDouble();
    c.qslMessage = v("qsl_message").toString();
    c.qslInfo = v("qsl_info").toString();
    c.awardNotes = v("award_notes").toString();
    c.triPoint = v("tri_point").toBool();
    c.oldTimer = v("old_timer").toBool();
    c.relay = v("relay").toBool();
    c.netControl = v("net_control").toBool();
    return c;
}

std::expected<void, QString> check(const Contact &c)
{
    if (!c.time.isValid())
        return std::unexpected(QStringLiteral("The contact has no valid time."));
    return {};
}

} // namespace

std::expected<qint64, QString> ContactStore::addApplicant(const QString &name)
{
    return Sql::run(m_db, QStringLiteral("INSERT INTO applicant (name) VALUES (?)"),
                    {text(name.trimmed())})
        .transform([](const QSqlQuery &q) { return q.lastInsertId().toLongLong(); });
}

std::expected<qint64, QString> ContactStore::addOwnCall(const OwnCall &ownCall)
{
    return Sql::run(m_db,
                    QStringLiteral("INSERT INTO own_call (call, kind, applicant_id, valid_from, "
                                   "valid_to) VALUES (?, ?, ?, ?, ?)"),
                    {text(ownCall.call.trimmed().toUpper()), toText(ownCall.kind),
                     optional(ownCall.applicantId), date(ownCall.validFrom), date(ownCall.validTo)})
        .transform([](const QSqlQuery &q) { return q.lastInsertId().toLongLong(); });
}

std::expected<QList<OwnCall>, QString> ContactStore::ownCalls() const
{
    auto query = Sql::run(m_db, QStringLiteral("SELECT id, call, kind, applicant_id, valid_from, "
                                               "valid_to FROM own_call ORDER BY id"));
    if (!query)
        return std::unexpected(query.error());
    QList<OwnCall> calls;
    while (query->next()) {
        calls.append({query->value(0).toLongLong(), query->value(1).toString(),
                      toOwnCallKind(query->value(2)), toOptionalId(query->value(3)),
                      toDate(query->value(4)), toDate(query->value(5))});
    }
    return calls;
}

std::expected<QList<qint64>, QString> ContactStore::addExchange(QList<Contact> contacts)
{
    Sql::Transaction transaction(m_db);
    if (auto r = transaction.begin(); !r)
        return std::unexpected(r.error());

    std::optional<qint64> groupId;
    if (contacts.size() > 1) {
        auto group = Sql::run(m_db, QStringLiteral("INSERT INTO contact_group DEFAULT VALUES"));
        if (!group)
            return std::unexpected(group.error());
        groupId = group->lastInsertId().toLongLong();
    }

    const QString sql = QStringLiteral("INSERT INTO contact (%1) VALUES (%2)")
                            .arg(kColumns.join(QStringLiteral(", ")),
                                 QStringList(kColumns.size(), QStringLiteral("?"))
                                     .join(QStringLiteral(", ")));
    QList<qint64> ids;
    for (Contact &contact : contacts) {
        contact.groupId = groupId;
        normalize(contact);
        if (auto r = check(contact); !r)
            return std::unexpected(r.error());
        auto inserted = Sql::run(m_db, sql, values(contact));
        if (!inserted)
            return std::unexpected(inserted.error());
        ids.append(inserted->lastInsertId().toLongLong());
    }
    if (auto r = transaction.commit(); !r)
        return std::unexpected(r.error());
    return ids;
}

std::expected<Contact, QString> ContactStore::contact(qint64 id) const
{
    auto query = Sql::run(m_db, QStringLiteral("SELECT * FROM contact WHERE id = ?"), {id});
    if (!query)
        return std::unexpected(query.error());
    if (!query->next())
        return std::unexpected(QStringLiteral("Contact %1 does not exist.").arg(id));
    return toContact(*query);
}

std::expected<QList<Contact>, QString> ContactStore::contactsInGroup(qint64 groupId) const
{
    auto query = Sql::run(
        m_db, QStringLiteral("SELECT * FROM contact WHERE group_id = ? ORDER BY id"), {groupId});
    if (!query)
        return std::unexpected(query.error());
    QList<Contact> contacts;
    while (query->next())
        contacts.append(toContact(*query));
    return contacts;
}

std::expected<void, QString> ContactStore::updateContact(Contact contact)
{
    normalize(contact);
    if (auto r = check(contact); !r)
        return r;
    const QString sql = QStringLiteral("UPDATE contact SET %1 = ? WHERE id = ?")
                            .arg(kColumns.join(QStringLiteral(" = ?, ")));
    auto query = Sql::run(m_db, sql, values(contact) << contact.id);
    if (!query)
        return std::unexpected(query.error());
    if (query->numRowsAffected() != 1)
        return std::unexpected(QStringLiteral("Contact %1 does not exist.").arg(contact.id));
    return {};
}

std::expected<void, QString> ContactStore::removeContact(qint64 id)
{
    auto query = Sql::run(m_db, QStringLiteral("DELETE FROM contact WHERE id = ?"), {id});
    if (!query)
        return std::unexpected(query.error());
    if (query->numRowsAffected() != 1)
        return std::unexpected(QStringLiteral("Contact %1 does not exist.").arg(id));
    return {};
}

std::expected<qint64, QString> ContactStore::addClaim(const Claim &claim)
{
    auto query = Sql::run(
        m_db,
        QStringLiteral("INSERT INTO claim (applicant_id, contact_id, call_key, band, mode, award, "
                       "reuse_group, level, section, rule_set, status) "
                       "SELECT ?, id, call_key, band, mode, ?, ?, ?, ?, ?, ? "
                       "FROM contact WHERE id = ?"),
        {claim.applicantId, text(claim.award.trimmed()), text(claim.reuseGroup.trimmed()),
         text(claim.level.trimmed()), text(claim.section.trimmed()), text(claim.ruleSet.trimmed()),
         toText(claim.status), claim.contactId});
    if (!query)
        return std::unexpected(query.error());
    if (query->numRowsAffected() != 1)
        return std::unexpected(QStringLiteral("Contact %1 does not exist.").arg(claim.contactId));
    return query->lastInsertId().toLongLong();
}
