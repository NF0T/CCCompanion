// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/MainWindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("NF0T"));
    QApplication::setApplicationName(QStringLiteral("CCCompanion"));
    QApplication::setApplicationDisplayName(QStringLiteral("CC Companion"));
    QApplication::setApplicationVersion(QStringLiteral(APP_VERSION));

    MainWindow window;
    window.show();
    return QApplication::exec();
}
