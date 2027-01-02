// SPDX-License-Identifier: GPL-3.0-or-later

#include "logbook/Contact.h"

void normalize(Contact &contact)
{
    contact.call = contact.call.trimmed().toUpper();
    contact.state = contact.state.trimmed().toUpper();
    contact.ownState = contact.ownState.trimmed().toUpper();
    contact.ncsCall = contact.ncsCall.trimmed().toUpper();
    contact.band = contact.band.trimmed().toUpper();
    contact.mode = contact.mode.trimmed().toUpper();

    for (const auto &[suffix, designator] :
         {std::pair{QStringLiteral("/M"), Designator::Mobile},
          std::pair{QStringLiteral("/P"), Designator::Portable}}) {
        if (contact.call.endsWith(suffix)) {
            contact.call.chop(suffix.size());
            contact.call = contact.call.trimmed();
            contact.designator = designator;
            break;
        }
    }
}

bool isTwoLetterCall(const QString &call)
{
    // A portable prefix or suffix is short too, so judge the longest part.
    QString base;
    for (const QString &part : call.split(QLatin1Char('/'))) {
        if (part.size() > base.size())
            base = part;
    }
    qsizetype letters = 0;
    while (letters < base.size() && base.at(base.size() - 1 - letters).isLetter())
        ++letters;
    return letters > 0 && letters <= 2 && letters < base.size();
}

QString callKey(const Contact &contact)
{
    QString key = contact.call;
    if (contact.designator != Designator::Fixed) {
        key += contact.designator == Designator::Mobile ? QStringLiteral("/M") : QStringLiteral("/P");
        key += QLatin1Char('@')
            + (contact.state.isEmpty() ? contact.country.trimmed().toUpper() : contact.state);
    }
    if (contact.holder > 1)
        key += QLatin1Char('#') + QString::number(contact.holder);
    return key;
}
