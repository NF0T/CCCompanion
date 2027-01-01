// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/MainWindow.h"

#include <QKeySequence>
#include <QMenuBar>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("CC Companion"));
    resize(1100, 700);

    auto *fileMenu = menuBar()->addMenu(tr("&File"));
    auto *quitAction = fileMenu->addAction(tr("&Quit"), this, &QWidget::close);
    quitAction->setShortcut(QKeySequence::Quit);
}
