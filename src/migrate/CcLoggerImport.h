// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDate>
#include <QList>
#include <QMap>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

#include <expected>

struct ParadoxTable;

struct CcLoggerImportOptions
{
    // The operator's own calls. A call in the log that is not listed here stops
    // the import, because who made a contact decides whose awards it counts for.
    QString personalCall;
    QStringList formerCalls;
    QStringList clubCalls;

    // Claims on certificates the operator holds. Others are imported as planned.
    struct Track
    {
        QString award, level, band, mode;
        bool operator==(const Track &) const = default;
    };
    QList<Track> granted; // award is points, cert_hunter, alphabet or ben_franklin

    // When not empty, only these contacts are imported.
    struct Pick
    {
        QString call;
        QDate date;
        bool operator==(const Pick &) const = default;
    };
    QList<Pick> only;
};

struct CcLoggerImportReport
{
    int read = 0;
    int alreadyImported = 0;
    int contactsAdded = 0; // more than one for a contact made under two calls
    int claimsAdded = 0;
    QMap<QString, int> reviewItems; // by issue
    QList<CcLoggerImportOptions::Track> grantedUnused; // matched no claim added now
};

// Adds the contacts of a ccLogger log (its Contacts.DB) that were not imported before, or nothing
// at all when anything goes wrong. Contacts already in the logbook are not
// changed, so the operator's corrections are safe.
[[nodiscard]] std::expected<CcLoggerImportReport, QString> importCcLogger(
    const QSqlDatabase &db, const ParadoxTable &log, const CcLoggerImportOptions &options);

struct CcLoggerCardsReport
{
    int added = 0;
    int alreadyImported = 0;
    int missing = 0; // linked in ccLogger, but there is no such file; listed for review
};

// Adds the card images in the ccLogger folder to contacts imported from that log,
// now or earlier, or none of them when anything goes wrong. A contact that
// already has an image for that side keeps it. Only options.only is used.
[[nodiscard]] std::expected<CcLoggerCardsReport, QString> importCcLoggerCards(
    const QSqlDatabase &db, const ParadoxTable &log, const QString &ccLoggerFolder,
    const CcLoggerImportOptions &options);
