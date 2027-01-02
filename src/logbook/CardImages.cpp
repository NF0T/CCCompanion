// SPDX-License-Identifier: GPL-3.0-or-later

#include "logbook/CardImages.h"

#include "database/SqlHelpers.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace {

using Error = std::unexpected<QString>;

std::expected<QByteArray, QString> readImage(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error(QStringLiteral("Could not open %1: %2").arg(path, file.errorString()));
    QByteArray data = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return Error(QStringLiteral("Could not read %1: %2").arg(path, file.errorString()));
    if (data.isEmpty())
        return Error(QStringLiteral("%1 is empty.").arg(path));
    return data;
}

} // namespace

std::expected<QString, QString> addCardImage(const QSqlDatabase &db, qint64 contactId, CardSide side,
                                             const QString &imagePath)
{
    const auto data = readImage(imagePath);
    if (!data)
        return Error(data.error());
    const QString hash =
        QString::fromLatin1(QCryptographicHash::hash(*data, QCryptographicHash::Sha256).toHex());

    const QDir folder = QFileInfo(db.databaseName()).absoluteDir();
    if (!folder.mkpath(QStringLiteral("cards")))
        return Error(QStringLiteral("Could not create the cards folder in %1").arg(folder.path()));

    // Relative, so that the logbook folder can be moved or restored elsewhere.
    const QFileInfo source(imagePath);
    QString path = QStringLiteral("cards/") + source.fileName();
    bool present = folder.exists(path);
    if (present) {
        auto existing = readImage(folder.filePath(path));
        if (!existing || *existing != *data) {
            path = QStringLiteral("cards/%1-%2.%3")
                       .arg(source.completeBaseName(), hash.first(16), source.suffix());
            present = folder.exists(path);
            if (present) {
                existing = readImage(folder.filePath(path));
                if (!existing || *existing != *data)
                    return Error(QStringLiteral("%1 is damaged.").arg(folder.filePath(path)));
            }
        }
    }
    const QString target = folder.filePath(path);
    if (!present) {
        QSaveFile file(target);
        if (!file.open(QIODevice::WriteOnly) || file.write(*data) != data->size() || !file.commit())
            return Error(QStringLiteral("Could not write %1: %2").arg(target, file.errorString()));
    }

    if (auto r = Sql::run(db,
                          QStringLiteral("INSERT INTO qsl_image (contact_id, side, path, sha256) "
                                         "VALUES (?, ?, ?, ?)"),
                          {contactId,
                           side == CardSide::Front ? QStringLiteral("front") : QStringLiteral("back"),
                           path, hash});
        !r) {
        if (!present)
            QFile::remove(target);
        return Error(r.error());
    }
    return present ? QString() : target;
}
