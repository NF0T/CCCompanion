// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArrayView>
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

// The text encoding of ccLogger's files.
QString fromWindows1252(QByteArrayView bytes);

// Reads a .DB file, and the .MB file beside it when a memo is stored there.
// Never writes to either. Anything damaged, encrypted or not understood is an
// error: a partly read log must not pass for a whole one.
[[nodiscard]] std::expected<ParadoxTable, QString> readParadoxTable(const QString &path);
