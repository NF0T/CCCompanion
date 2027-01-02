// SPDX-License-Identifier: GPL-3.0-or-later

#include "database/Database.h"
#include "migrate/CcLoggerImport.h"
#include "migrate/ParadoxTable.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QTextStream>

#include <cstdio>

namespace {

int fail(const QString &why)
{
    QTextStream(stderr) << why << '\n';
    return 1;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("cccompanion-import"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Imports a ccLogger log into a CC Companion logbook.\n"
                       "The ccLogger folder is only read. Running it again adds only new contacts."));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("folder"), QStringLiteral("The ccLogger folder."));
    // Required, so that no one writes to their real logbook by accident.
    const QCommandLineOption into(QStringLiteral("into"),
                                  QStringLiteral("Folder of the logbook to import into (required)."),
                                  QStringLiteral("folder"));
    const QCommandLineOption call(QStringLiteral("call"), QStringLiteral("Your call (required)."),
                                  QStringLiteral("call"));
    const QCommandLineOption former(QStringLiteral("former-call"),
                                    QStringLiteral("A call you held before. Repeatable."),
                                    QStringLiteral("call"));
    const QCommandLineOption club(QStringLiteral("club-call"),
                                  QStringLiteral("A club call you operate with. Repeatable."),
                                  QStringLiteral("call"));
    const QCommandLineOption granted(
        QStringLiteral("granted"),
        QStringLiteral("A certificate you hold, such as points:100:40M:SSB. Repeatable."),
        QStringLiteral("award:level:band:mode"));
    const QCommandLineOption only(
        QStringLiteral("only"),
        QStringLiteral("Import only contacts with this station on this day. Repeatable."),
        QStringLiteral("call:yyyy-mm-dd"));
    parser.addOptions({into, call, former, club, granted, only});
    parser.process(app);

    if (parser.positionalArguments().size() != 1 || parser.value(into).trimmed().isEmpty()
        || parser.value(call).trimmed().isEmpty())
        parser.showHelp(1);

    CcLoggerImportOptions options;
    options.personalCall = parser.value(call);
    options.formerCalls = parser.values(former);
    options.clubCalls = parser.values(club);
    for (const QString &text : parser.values(granted)) {
        const QStringList p = text.split(QLatin1Char(':'));
        if (p.size() != 4)
            return fail(QStringLiteral("Not a certificate: %1").arg(text));
        options.granted.append({p[0], p[1], p[2], p[3]});
    }
    for (const QString &text : parser.values(only)) {
        const QStringList p = text.split(QLatin1Char(':'));
        const QDate date = p.size() == 2 ? QDate::fromString(p[1], Qt::ISODate) : QDate();
        if (!date.isValid() || p[0].trimmed().isEmpty())
            return fail(QStringLiteral("Not a call and date: %1").arg(text));
        options.only.append({p[0], date});
    }

    const QDir source(parser.positionalArguments().first());
    const auto log = readParadoxTable(source.filePath(QStringLiteral("Contacts.DB")));
    if (!log)
        return fail(log.error());
    const QDir target(parser.value(into));
    if (!target.mkpath(QStringLiteral(".")))
        return fail(QStringLiteral("Could not create %1").arg(target.path()));
    Database database;
    if (auto r = database.open(target.filePath(QStringLiteral("logbook.db"))); !r)
        return fail(r.error());
    const auto report = importCcLogger(database.connection(), *log, options);
    if (!report)
        return fail(QStringLiteral("Nothing was imported. %1").arg(report.error()));

    QTextStream out(stdout);
    out << "Contacts read:       " << report->read << '\n'
        << "Already imported:    " << report->alreadyImported << '\n'
        << "Records added:       " << report->contactsAdded << '\n'
        << "Award claims added:  " << report->claimsAdded << '\n';
    if (!report->reviewItems.isEmpty())
        out << "To review:\n";
    for (const auto &[issue, count] : report->reviewItems.asKeyValueRange())
        out << "  " << issue << ": " << count << '\n';
    for (const auto &track : report->grantedUnused) {
        out << "No claim added for the certificate " << track.award << ':' << track.level << ':'
            << track.band << ':' << track.mode << '\n';
    }
    out.flush();

    const auto cards = importCcLoggerCards(database.connection(), *log, source.path(), options);
    if (!cards) {
        return fail(QStringLiteral("The contacts are in the logbook, but no card images were imported. %1\n"
                                   "Run the import again to add them.")
                        .arg(cards.error()));
    }
    out << "Card images added:   " << cards->added << '\n'
        << "Images already there:" << ' ' << cards->alreadyImported << '\n';
    if (cards->missing > 0)
        out << "Image files missing: " << cards->missing << " (listed for review)\n";
    return 0;
}
