// SPDX-License-Identifier: GPL-3.0-or-later

#include "database/Database.h"
#include "ui/MainWindow.h"

#include <QApplication>
#include <QDir>
#include <QMessageBox>
#include <QStandardPaths>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("NF0T"));
    QApplication::setApplicationName(QStringLiteral("CCCompanion"));
    QApplication::setApplicationDisplayName(QStringLiteral("CC Companion"));
    QApplication::setApplicationVersion(QStringLiteral(APP_VERSION));

    const QDir dataDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    const QString logbook = dataDir.filePath(QStringLiteral("logbook.db"));
    Database database;
    std::expected<void, QString> opened;
    if (!dataDir.mkpath(QStringLiteral(".")))
        opened = std::unexpected(QStringLiteral("The data folder could not be created."));
    else
        opened = database.open(logbook);
    if (!opened) {
        QMessageBox::critical(nullptr, QApplication::applicationDisplayName(),
                              QApplication::translate("main", "The logbook could not be opened.\n\n%1\n\n%2")
                                  .arg(QDir::toNativeSeparators(logbook), opened.error()));
        return 1;
    }

    MainWindow window;
    window.show();
    return QApplication::exec();
}
