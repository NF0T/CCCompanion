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

    // Local, not Roaming: some Windows networks copy the latter at every sign-in.
    const QString dataPath = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QDir dataDir(dataPath);
    const QString logbook = dataDir.filePath(QStringLiteral("logbook.db"));
    Database database;
    std::expected<void, QString> opened;
    // QDir treats an empty path as the current folder.
    if (dataPath.isEmpty() || !dataDir.mkpath(QStringLiteral(".")))
        opened = std::unexpected(
            QApplication::translate("main", "The data folder could not be created."));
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
