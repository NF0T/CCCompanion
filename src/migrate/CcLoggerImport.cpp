// SPDX-License-Identifier: GPL-3.0-or-later

#include "migrate/CcLoggerImport.h"

#include "database/SqlHelpers.h"
#include "logbook/CardImages.h"
#include "logbook/ContactStore.h"
#include "migrate/ParadoxTable.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>

#include <algorithm>
#include <utility>

namespace {

using Error = std::unexpected<QString>;

const QString kSource = QStringLiteral("cclogger");

// Contacts with one station this close to the one before are one exchange, logged
// once for each state. Three states can take longer than this in all.
constexpr int kExchangeSeconds = 180;

struct Issue
{
    QString issue;
    QString detail;
    qsizetype contact = 0; // which of the entry's contacts it is about
};

// One ccLogger record on its way into the logbook.
struct Entry
{
    QString key;
    QByteArray original;
    QList<Contact> contacts; // the operator's own, then any under a club call
    QList<Claim> claims;     // on the first contact
    QList<Issue> issues;
    QMap<QString, QString> notes;
};

// Access by field name. Older ccLogger versions lack some fields; those read as blank.
class Row
{
public:
    Row(const QHash<QString, int> &columns, const QVariantList &values)
        : m_columns(columns), m_values(values)
    {
    }

    QVariant value(const char *field) const
    {
        const auto it = m_columns.constFind(QLatin1String(field));
        return it == m_columns.cend() ? QVariant() : m_values.at(*it);
    }
    QString text(const char *field) const { return value(field).toString().trimmed(); }
    QString upper(const char *field) const { return text(field).toUpper(); }
    bool flag(const char *field) const { return value(field).toBool(); }
    QStringList awardFlags() const
    {
        QStringList flags;
        for (const auto &[field, i] : m_columns.asKeyValueRange()) {
            const QVariant &v = m_values.at(i);
            if (field.startsWith(QLatin1String("Awd")) && v.typeId() == QMetaType::Bool && v.toBool())
                flags.append(field);
        }
        flags.sort();
        return flags;
    }

private:
    const QHash<QString, int> &m_columns;
    const QVariantList &m_values;
};

// The fields ccLogger itself uses to tell records apart.
QString sourceKey(const Row &row)
{
    return QStringList{row.upper("Callsign"), row.upper("Mobile"), row.upper("State"),
                       row.value("Date").toDate().toString(Qt::ISODate), row.text("Time"),
                       row.text("Frequency"), row.upper("Band"), row.upper("OpState")}
        .join(QLatin1Char('|'));
}

QString modeName(const QString &ccLoggerMode)
{
    const QString mode = ccLoggerMode.trimmed().toUpper();
    return mode == QLatin1String("PSK31") ? QStringLiteral("PSK") : mode;
}

QByteArray original(const QStringList &fields, const QVariantList &values, const Row &row)
{
    // ccLogger keeps this message twice: formatted, and as plain text.
    const bool hasPlainMessage = !row.text("QslMsgPlain").isEmpty();
    QJsonObject object;
    for (qsizetype i = 0; i < fields.size(); ++i) {
        const QVariant &v = values.at(i);
        if (v.isNull() || (hasPlainMessage && fields.at(i) == QLatin1String("QSLMessage")))
            continue;
        switch (v.typeId()) {
        case QMetaType::QDate: object.insert(fields.at(i), v.toDate().toString(Qt::ISODate)); break;
        case QMetaType::QByteArray:
            object.insert(fields.at(i), fromWindows1252(v.toByteArray()));
            break;
        default: object.insert(fields.at(i), QJsonValue::fromVariant(v));
        }
    }
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

struct OwnCallIds
{
    qint64 id = 0;
    qint64 applicant = 0;
};

class Mapper
{
public:
    Mapper(const CcLoggerImportOptions &options, QHash<QString, OwnCallIds> ownCalls, qint64 applicant)
        : m_options(options), m_ownCalls(std::move(ownCalls)), m_applicant(applicant)
    {
    }

    std::expected<Entry, QString> map(const Row &row) const
    {
        Entry entry;
        entry.key = sourceKey(row);
        Contact c;
        const QDate date = row.value("Date").toDate();
        QTime time = QTime::fromString(row.text("Time"), QStringLiteral("H:mm:ss"));
        if (!time.isValid())
            time = QTime::fromString(row.text("Time"), QStringLiteral("H:mm"));
        if (!date.isValid() || !time.isValid() || row.text("Callsign").isEmpty())
            return Error(QStringLiteral("A record has no call, date or time: %1").arg(entry.key));
        c.time = QDateTime(date, time, QTimeZone::utc());
        c.band = row.upper("Band");
        c.mode = modeName(row.text("Mode"));

        const auto unknown = [&](const char *field) {
            entry.issues.append({QStringLiteral("unknown_value"),
                                 QStringLiteral("%1 = %2").arg(QLatin1String(field), row.text(field)),
                                 entry.contacts.size()});
        };
        const auto designator = [&](const char *field) {
            const QString v = row.upper(field);
            if (v == QLatin1String("MOBILE"))
                return Designator::Mobile;
            if (v == QLatin1String("PORTABLE"))
                return Designator::Portable;
            if (!v.isEmpty() && v != QLatin1String("FIXED"))
                unknown(field);
            return Designator::Fixed;
        };
        const auto sent = [&](const char *field) {
            const QString v = row.upper(field);
            for (const auto code : {QslSent::Sent, QslSent::DirectNotSent, QslSent::NotNeeded}) {
                if (v == QLatin1Char(static_cast<char>(code)))
                    return code;
            }
            if (!v.isEmpty() && v != QLatin1String("N"))
                unknown(field);
            return QslSent::NotSent;
        };
        const auto received = [&](const char *field) {
            const QString v = row.upper(field);
            for (const auto code : {QslReceived::Received, QslReceived::NotNeeded}) {
                if (v == QLatin1Char(static_cast<char>(code)))
                    return code;
            }
            if (!v.isEmpty() && v != QLatin1String("N"))
                unknown(field);
            return QslReceived::NotReceived;
        };

        mapFrequency(row, c, entry);
        c.call = row.text("Callsign");
        c.designator = designator("Mobile");
        c.state = row.text("State");
        c.ownDesignator = designator("OpMode");
        c.ownState = row.text("OpState");
        c.ownLocation = row.text("OpLocation");
        c.ownRig = row.text("Rig");
        c.ownAntenna = row.text("Antenna");
        if (const QVariant power = row.value("Power"); !power.isNull())
            c.ownPowerW = power.toDouble();
        c.rstSent = row.text("His_RST");
        c.rstRcvd = row.text("My_RST");
        c.name = row.text("Name").isEmpty() ? row.text("FirstName") : row.text("Name");
        c.city = row.text("City");
        c.county = row.text("County");
        c.country = row.text("Country");
        c.grid = row.text("Grid");
        c.netName = row.text("NetName");
        c.ncsCall = row.text("NCSCall");
        c.remarks = row.text("Remarks");
        c.stateCapital = row.flag("StateCap");
        c.yl = row.flag("YL");
        c.dx = row.flag("DXStation");
        c.combo = row.flag("Combo");
        c.officer = row.flag("Officer");
        c.masters = row.flag("MasterHolder");
        c.triPoint = row.flag("TriPoint");
        c.oldTimer = row.flag("Oldtimer");
        c.relay = row.flag("Relay");
        c.netControl = row.flag("NCS");
        c.qslRcvd = received("QSL_Rec");
        c.qslSent = sent("QSL_Sent");
        c.qslRcvdDate = row.value("DateQSLRec").toDate();
        c.qslSentDate = row.value("DateQSLSent").toDate();
        c.qslRoute = row.text("QSLInfo");
        c.qslMessage = row.text("QslMsgPlain");
        c.qslInfo = row.text("QRZQSLInfo");
        c.awardNotes = row.text("MyAwards");
        normalize(c);
        // Not ccLogger's Call2x: that also marks calls such as W1ABC, which the
        // club does not count as 2-letter calls.
        c.twoLetter = isTwoLetterCall(c.call);

        const auto applicant = mapOwnCall(row, c, entry);
        if (!applicant)
            return Error(applicant.error());
        entry.contacts.append(c);
        mapClaims(row, c, *applicant, entry);

        if (const QString clubCall = row.upper("MyAltCall");
            !clubCall.isEmpty() && clubCall != row.upper("Mycall")) {
            Contact club = c;
            const auto id = ownCall(clubCall);
            if (!id)
                return Error(id.error());
            club.ownCallId = id->id;
            club.ownDesignator = designator("MyAltCallMobile");
            club.qslRcvd = received("AltQSLRec");
            club.qslSent = sent("AltQSLSent");
            club.qslRcvdDate = row.value("DateAltQSLRec").toDate();
            club.qslSentDate = {};
            // About the operator's own awards, not the club's.
            club.awardNotes.clear();
            entry.contacts.append(club);
        }

        for (const auto &[field, kind] :
             {std::pair{"MemberNumber", "cclogger_member_number"},
              std::pair{"Base100pt", "cclogger_base_100_point"}}) {
            if (const QString v = row.text(field); !v.isEmpty())
                entry.notes.insert(QLatin1String(kind), v);
        }
        return entry;
    }

private:
    std::expected<OwnCallIds, QString> ownCall(const QString &call) const
    {
        const auto it = m_ownCalls.constFind(call);
        if (it == m_ownCalls.cend()) {
            return Error(QStringLiteral("The log has contacts made as %1. Say whether that is a "
                                        "former call or a club call.")
                             .arg(call));
        }
        return *it;
    }

    // Returns whose awards the contact counts for.
    std::expected<qint64, QString> mapOwnCall(const Row &row, Contact &c, Entry &entry) const
    {
        const QString own = row.upper("Mycall");
        const QString control = row.upper("Operator");
        if (own.isEmpty() && control.isEmpty()) {
            entry.issues.append({QStringLiteral("own_call_missing"), {}});
            return m_applicant;
        }
        const auto id = ownCall(own.isEmpty() ? control : own);
        if (!id)
            return Error(id.error());
        c.ownCallId = id->id;
        if (!own.isEmpty() && !control.isEmpty() && own != control) {
            entry.issues.append({QStringLiteral("own_call_unclear"),
                                 QStringLiteral("My call %1, operator %2").arg(own, control)});
        }
        return id->applicant;
    }

    static void mapFrequency(const Row &row, Contact &c, Entry &entry)
    {
        const QString text = row.text("Frequency");
        if (text.isEmpty())
            return;
        // Some are written like 14.332.0, in MHz, kHz and tenths.
        static const QRegularExpression pattern(QStringLiteral(R"(^(\d+\.\d+)(?:\.(\d))?$)"));
        const auto match = pattern.match(text);
        const double mhz = (match.captured(1) + match.captured(2)).toDouble();
        if (mhz > 0)
            c.freqMhz = mhz;
        if (!c.freqMhz || !match.captured(2).isEmpty())
            entry.issues.append({QStringLiteral("frequency_unclear"), text});
    }

    void mapClaims(const Row &row, const Contact &c, qint64 applicant, Entry &entry) const
    {
        const auto add = [&](const QString &award, const QString &reuseGroup, const QString &level,
                             const QString &section) {
            Claim claim;
            claim.applicantId = applicant;
            claim.award = award;
            claim.reuseGroup = reuseGroup;
            claim.level = level;
            claim.section = section;
            if (applicant == m_applicant
                && m_options.granted.contains({award, level, c.band, c.mode}))
                claim.status = ClaimStatus::Granted;
            entry.claims.append(claim);
        };
        if (const QString level = row.text("PointAward"); !level.isEmpty()) {
            const QString section = row.text("PointAwardCat");
            add(QStringLiteral("points"), QStringLiteral("points"), level, section);
            if (section.isEmpty())
                entry.issues.append({QStringLiteral("claim_without_section"), level});
        }
        if (row.flag("AwdCertHunt")) {
            add(QStringLiteral("cert_hunter"), QStringLiteral("cert_hunter"),
                row.text("AwdCertHuntEnd"), {});
        }
        if (row.flag("AwdAlphabet"))
            add(QStringLiteral("alphabet"), {}, {}, {});
        if (row.flag("AwdBenFranklin"))
            add(QStringLiteral("ben_franklin"), {}, {}, row.text("AwdBfState"));
        for (const QString &flag : row.awardFlags()) {
            if (flag != QLatin1String("AwdCertHunt") && flag != QLatin1String("AwdAlphabet")
                && flag != QLatin1String("AwdBenFranklin"))
                entry.issues.append({QStringLiteral("award_not_imported"), flag});
        }
        if (c.qslRcvd != QslReceived::Received) {
            for (const Claim &claim : std::as_const(entry.claims))
                entry.issues.append({QStringLiteral("claim_without_card"), claim.award});
        }
    }

    const CcLoggerImportOptions &m_options;
    QHash<QString, OwnCallIds> m_ownCalls;
    qint64 m_applicant;
};

// Finds the operator's calls in the logbook, adding those that are missing.
std::expected<QHash<QString, OwnCallIds>, QString> prepareOwnCalls(
    const QSqlDatabase &db, ContactStore &store, const CcLoggerImportOptions &options, qint64 &applicant)
{
    const auto existing = store.ownCalls();
    if (!existing)
        return Error(existing.error());
    QHash<QString, OwnCallIds> ids;

    const auto prepare = [&](const QString &name, OwnCallKind kind, std::optional<qint64> owner)
        -> std::expected<qint64, QString> {
        const QString call = name.trimmed().toUpper();
        if (call.isEmpty())
            return Error(QStringLiteral("One of your calls is blank."));
        if (ids.contains(call))
            return Error(QStringLiteral("%1 is listed twice.").arg(call));
        for (const OwnCall &own : *existing) {
            if (own.call != call)
                continue;
            if (own.kind != kind || !own.applicantId || (owner && own.applicantId != owner))
                return Error(QStringLiteral("The logbook already has %1 as another kind of call.").arg(call));
            ids.insert(call, {own.id, *own.applicantId});
            return *own.applicantId;
        }
        if (!owner) {
            auto named = Sql::run(db, QStringLiteral("SELECT id FROM applicant WHERE name = ?"), {call});
            if (!named)
                return Error(named.error());
            if (named->next())
                owner = named->value(0).toLongLong();
        }
        if (!owner) {
            const auto added = store.addApplicant(call);
            if (!added)
                return Error(added.error());
            owner = *added;
        }
        const auto id = store.addOwnCall({0, call, kind, owner, {}, {}});
        if (!id)
            return Error(id.error());
        ids.insert(call, {*id, *owner});
        return *owner;
    };

    const auto person = prepare(options.personalCall, OwnCallKind::Personal, std::nullopt);
    if (!person)
        return Error(person.error());
    applicant = *person;
    for (const QString &call : options.formerCalls) {
        if (auto r = prepare(call, OwnCallKind::Former, applicant); !r)
            return Error(r.error());
    }
    for (const QString &call : options.clubCalls) {
        if (auto r = prepare(call, OwnCallKind::Club, std::nullopt); !r)
            return Error(r.error());
    }
    return ids;
}

std::expected<QSet<QString>, QString> importedKeys(const QSqlDatabase &db)
{
    auto query = Sql::run(db, QStringLiteral("SELECT source_key FROM import_record WHERE source = ?"),
                          {kSource});
    if (!query)
        return Error(query.error());
    QSet<QString> keys;
    while (query->next())
        keys.insert(query->value(0).toString());
    return keys;
}

bool sameExchange(const Contact &a, const Contact &b)
{
    return a.call == b.call && a.band == b.band && a.mode == b.mode
        && a.time.secsTo(b.time) <= kExchangeSeconds;
}

QHash<QString, int> columnsOf(const ParadoxTable &log)
{
    QHash<QString, int> columns;
    for (qsizetype i = 0; i < log.fields.size(); ++i)
        columns.insert(log.fields.at(i), int(i));
    return columns;
}

void normalizePicks(CcLoggerImportOptions &options)
{
    for (auto &pick : options.only)
        pick.call = pick.call.trimmed().toUpper();
}

CcLoggerImportOptions::Pick pickOf(const Row &row)
{
    return {row.upper("Callsign"), row.value("Date").toDate()};
}

// Saves the entries of one exchange.
std::expected<void, QString> save(const QSqlDatabase &db, ContactStore &store,
                                  const QList<Entry> &entries, CcLoggerImportReport &report)
{
    QList<Contact> contacts;
    for (const Entry &entry : entries)
        contacts += entry.contacts;
    const auto ids = store.addExchange(contacts);
    if (!ids)
        return Error(QStringLiteral("%1 (%2)").arg(ids.error(), entries.first().key));
    report.contactsAdded += int(ids->size());

    qsizetype next = 0;
    for (const Entry &entry : entries) {
        const qsizetype first = next;
        const qint64 id = ids->at(first);
        next += entry.contacts.size();
        for (Claim claim : entry.claims) {
            claim.contactId = id;
            if (auto r = store.addClaim(claim); !r)
                return Error(QStringLiteral("%1 (%2, %3)").arg(r.error(), claim.award, entry.key));
            ++report.claimsAdded;
        }
        for (const Issue &issue : entry.issues) {
            if (auto r = Sql::run(db,
                                  QStringLiteral("INSERT INTO review_item (contact_id, issue, detail) "
                                                 "VALUES (?, ?, coalesce(?, ''))"),
                                  {ids->at(first + issue.contact), issue.issue, issue.detail});
                !r)
                return Error(r.error());
            ++report.reviewItems[issue.issue];
        }
        if (auto r = Sql::run(db,
                              QStringLiteral("INSERT INTO import_record (source, source_key, contact_id, "
                                             "original) VALUES (?, ?, ?, ?)"),
                              {kSource, entry.key, id, QString::fromUtf8(entry.original)});
            !r)
            return Error(QStringLiteral("%1 (%2)").arg(r.error(), entry.key));
        const Contact &contact = entry.contacts.first();
        for (const auto &[kind, value] : entry.notes.asKeyValueRange()) {
            // One note per fact, dated by the first contact that showed it.
            const QString day = contact.time.date().toString(Qt::ISODate);
            if (auto r = Sql::run(db,
                                  QStringLiteral("UPDATE station_note SET noted_on = ? WHERE call = ? AND "
                                                 "kind = ? AND value = ? AND source = 'import' AND "
                                                 "noted_on > ?"),
                                  {day, contact.call, kind, value, day});
                !r)
                return Error(r.error());
            if (auto r = Sql::run(
                    db,
                    QStringLiteral("INSERT INTO station_note (call, kind, value, source, noted_on) "
                                   "SELECT n.call, n.kind, n.value, 'import', n.day FROM (SELECT ? AS "
                                   "call, ? AS kind, ? AS value, ? AS day) n WHERE NOT EXISTS (SELECT "
                                   "1 FROM station_note s WHERE s.call = n.call AND s.kind = n.kind "
                                   "AND s.value = n.value)"),
                    {contact.call, kind, value, day});
                !r)
                return Error(r.error());
        }
    }
    return {};
}

} // namespace

std::expected<CcLoggerImportReport, QString> importCcLogger(const QSqlDatabase &db,
                                                            const ParadoxTable &log,
                                                            const CcLoggerImportOptions &requested)
{
    CcLoggerImportOptions options = requested;
    for (auto &track : options.granted) {
        track = {track.award.trimmed().toLower(), track.level.trimmed(), track.band.trimmed().toUpper(),
                 modeName(track.mode)};
        if (track.award != QLatin1String("points") && track.award != QLatin1String("cert_hunter")
            && track.award != QLatin1String("alphabet") && track.award != QLatin1String("ben_franklin"))
            return Error(QStringLiteral("There is no award called %1.").arg(track.award));
    }
    normalizePicks(options);
    if (options.personalCall.trimmed().isEmpty())
        return Error(QStringLiteral("Your own call is needed."));

    const QHash<QString, int> columns = columnsOf(log);
    for (const char *needed : {"Callsign", "Mobile", "State", "Date", "Time", "Frequency", "Band", "Mode",
                               "OpState", "Mycall", "Operator", "MyAltCall", "QSL_Rec", "QSL_Sent",
                               "PointAward", "PointAwardCat"}) {
        if (!columns.contains(QLatin1String(needed)))
            return Error(QStringLiteral("The log has no %1 field.").arg(QLatin1String(needed)));
    }

    Sql::Transaction transaction(db);
    if (auto r = transaction.begin(); !r)
        return Error(r.error());

    ContactStore store(db);
    qint64 applicant = 0;
    auto ownCalls = prepareOwnCalls(db, store, options, applicant);
    if (!ownCalls)
        return Error(ownCalls.error());
    const auto known = importedKeys(db);
    if (!known)
        return Error(known.error());

    CcLoggerImportReport report;
    report.grantedUnused = options.granted;
    QSet<QString> seen;
    const Mapper mapper(options, *std::move(ownCalls), applicant);
    QList<Entry> entries;
    QList<CcLoggerImportOptions::Pick> missing = options.only;
    for (const QVariantList &values : log.rows) {
        const Row row(columns, values);
        if (!options.only.isEmpty()) {
            const auto pick = pickOf(row);
            if (!options.only.contains(pick))
                continue;
            missing.removeAll(pick);
        }
        ++report.read;
        const QString key = sourceKey(row);
        if (seen.contains(key))
            return Error(QStringLiteral("The log has the same contact twice: %1").arg(key));
        seen.insert(key);
        if (known->contains(key)) {
            ++report.alreadyImported;
            continue;
        }
        auto entry = mapper.map(row);
        if (!entry)
            return Error(entry.error());
        for (const Claim &claim : std::as_const(entry->claims)) {
            const Contact &c = entry->contacts.first();
            if (claim.status == ClaimStatus::Granted)
                report.grantedUnused.removeAll({claim.award, claim.level, c.band, c.mode});
        }
        entry->original = original(log.fields, values, row);
        entries.append(*std::move(entry));
    }
    if (!missing.isEmpty()) {
        return Error(QStringLiteral("The log has no contact with %1 on %2.")
                         .arg(missing.first().call, missing.first().date.toString(Qt::ISODate)));
    }

    std::ranges::stable_sort(entries, {}, [](const Entry &e) {
        const Contact &c = e.contacts.first();
        return std::tuple(c.call, c.band, c.mode, c.time);
    });
    for (qsizetype i = 0; i < entries.size();) {
        QList<Entry> exchange{entries.at(i++)};
        while (i < entries.size()
               && sameExchange(exchange.last().contacts.first(), entries.at(i).contacts.first()))
            exchange.append(entries.at(i++));
        if (auto r = save(db, store, exchange, report); !r)
            return Error(r.error());
    }

    if (auto r = transaction.commit(); !r)
        return Error(r.error());
    return report;
}

std::expected<CcLoggerCardsReport, QString> importCcLoggerCards(const QSqlDatabase &db,
                                                                const ParadoxTable &log,
                                                                const QString &ccLoggerFolder,
                                                                const CcLoggerImportOptions &requested)
{
    CcLoggerImportOptions options = requested;
    normalizePicks(options);

    // ccLogger ran on Windows, which ignores case in file names.
    QHash<QString, QString> files;
    for (const QFileInfo &entry : QDir(ccLoggerFolder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (entry.fileName().compare(QLatin1String("QSLcards"), Qt::CaseInsensitive) != 0)
            continue;
        for (const QFileInfo &file : QDir(entry.filePath()).entryInfoList(QDir::Files))
            files.insert(file.fileName().toLower(), file.filePath());
    }

    QHash<QString, qint64> contacts;
    auto imported = Sql::run(db,
                             QStringLiteral("SELECT source_key, contact_id FROM import_record "
                                            "WHERE source = ? AND contact_id IS NOT NULL"),
                             {kSource});
    if (!imported)
        return Error(imported.error());
    while (imported->next())
        contacts.insert(imported->value(0).toString(), imported->value(1).toLongLong());
    QSet<std::pair<qint64, QString>> present;
    auto images = Sql::run(db, QStringLiteral("SELECT contact_id, side FROM qsl_image"));
    if (!images)
        return Error(images.error());
    while (images->next())
        present.insert({images->value(0).toLongLong(), images->value(1).toString()});
    // An open query would keep the transaction below from finishing.
    imported->finish();
    images->finish();

    QStringList written;
    const auto add = [&]() -> std::expected<CcLoggerCardsReport, QString> {
        Sql::Transaction transaction(db);
        if (auto r = transaction.begin(); !r)
            return Error(r.error());
        CcLoggerCardsReport report;
        const QHash<QString, int> columns = columnsOf(log);
        for (const QVariantList &values : log.rows) {
            const Row row(columns, values);
            const auto contact = contacts.constFind(sourceKey(row));
            if (contact == contacts.cend()
                || (!options.only.isEmpty() && !options.only.contains(pickOf(row))))
                continue;
            for (const auto &[field, side, name] :
                 {std::tuple{"QSLFrontImage", CardSide::Front, QStringLiteral("front")},
                  std::tuple{"QSLBackImage", CardSide::Back, QStringLiteral("back")}}) {
                const QString link = row.text(field);
                if (link.isEmpty())
                    continue;
                if (present.contains({*contact, name})) {
                    ++report.alreadyImported;
                    continue;
                }
                const QString file = files.value(
                    link.section(QRegularExpression(QStringLiteral(R"([\\/])")), -1).toLower());
                if (file.isEmpty()) {
                    ++report.missing;
                    if (auto r = Sql::run(db,
                                          QStringLiteral("INSERT INTO review_item (contact_id, issue, detail) "
                                                         "SELECT n.id, n.issue, n.detail FROM (SELECT ? AS id, "
                                                         "'card_image_missing' AS issue, ? AS detail) n "
                                                         "WHERE NOT EXISTS (SELECT 1 FROM review_item r WHERE "
                                                         "r.contact_id = n.id AND r.issue = n.issue AND "
                                                         "r.detail = n.detail)"),
                                          {*contact, link});
                        !r)
                        return Error(r.error());
                    continue;
                }
                const auto copied = addCardImage(db, *contact, side, file);
                if (!copied)
                    return Error(copied.error());
                if (!copied->isEmpty())
                    written.append(*copied);
                ++report.added;
            }
        }
        if (auto r = transaction.commit(); !r)
            return Error(r.error());
        return report;
    };
    auto report = add();
    if (!report) {
        for (const QString &file : std::as_const(written))
            QFile::remove(file);
    }
    return report;
}
