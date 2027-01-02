// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <expected>

// The contents of one Paradox table, as used by ccLogger.
struct ParadoxTable
{
    QStringList fields;
    // One value per field. Blank values are null; the rest are QString (text
    // and memos), QDate, double, bool or QByteArray (binary memos).
    QList<QVariantList> rows;
};

// Reads a .DB file, and the .MB file beside it when the table has long memos.
// Never writes to either. Anything damaged, encrypted or not understood is an
// error: a partly read log must not pass for a whole one.
[[nodiscard]] std::expected<ParadoxTable, QString> readParadoxTable(const QString &path);
