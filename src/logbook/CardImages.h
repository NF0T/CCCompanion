// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QSqlDatabase>
#include <QString>

#include <expected>

enum class CardSide { Front, Back };

// Copies an image into the cards folder beside the logbook and links it to a
// contact. Returns the path of the new file, or an empty string when the same
// image was already in the folder. Never replaces a file.
[[nodiscard]] std::expected<QString, QString> addCardImage(const QSqlDatabase &db, qint64 contactId,
                                                           CardSide side, const QString &imagePath);
