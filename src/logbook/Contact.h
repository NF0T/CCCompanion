// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDate>
#include <QDateTime>
#include <QString>

#include <optional>

enum class Designator { Fixed, Mobile, Portable };

// Values are ccLogger's own codes, so imported logs read the same.
enum class QslReceived : char { Received = 'R', NotReceived = 'N', NotNeeded = 'X' };
enum class QslSent : char { Sent = 'S', NotSent = 'N', DirectNotSent = 'D', NotNeeded = 'X' };

enum class OwnCallKind { Personal, Former, Club, SpecialEvent };

struct OwnCall
{
    qint64 id = 0;
    QString call;
    OwnCallKind kind = OwnCallKind::Personal;
    std::optional<qint64> applicantId; // empty only for special event calls
    QDate validFrom;
    QDate validTo;

    bool operator==(const OwnCall &) const = default;
};

// One log record: one own call and state working one call in one state.
struct Contact
{
    qint64 id = 0;
    std::optional<qint64> groupId;
    QDateTime time;
    QString band;
    QString mode;
    std::optional<double> freqMhz;

    QString call;
    Designator designator = Designator::Fixed;
    QString state;
    int holder = 1; // raised by hand when a call was reissued to someone else

    std::optional<qint64> ownCallId; // empty when an imported record does not say
    Designator ownDesignator = Designator::Fixed;
    QString ownState;
    QString ownLocation;
    QString ownRig;
    QString ownAntenna;
    std::optional<double> ownPowerW;

    QString rstSent;
    QString rstRcvd;
    QString name;
    QString city;
    QString county;
    QString country;
    QString grid;
    QString netName;
    QString ncsCall;
    QString remarks;

    // Snapshots of what was true at the time of the contact.
    bool stateCapital = false;
    bool yl = false;
    bool twoLetter = false;
    bool dx = false;
    bool combo = false;
    bool officer = false;
    bool masters = false;
    bool triPoint = false;
    bool oldTimer = false;
    bool relay = false;
    bool netControl = false;

    QslReceived qslRcvd = QslReceived::NotReceived;
    QslSent qslSent = QslSent::NotSent;
    QDate qslRcvdDate;
    QDate qslSentDate;
    QString qslRoute;
    QString qslMessage; // what the operator's own card says
    QString qslInfo;    // how the other station wants cards, as they put it
    QString awardNotes;

    bool operator==(const Contact &) const = default;
};

enum class ClaimStatus { Planned, Submitted, Granted };

struct Claim
{
    qint64 id = 0;
    qint64 applicantId = 0;
    qint64 contactId = 0;
    QString award;
    // Awards in one group never reuse a call on the same band and mode, such as
    // all the Points levels. Empty when the award may reuse calls.
    QString reuseGroup;
    QString level;
    QString section;
    QString ruleSet;
    ClaimStatus status = ClaimStatus::Planned;
};

// Whether the club counts this as a 2-letter call: two letters or fewer after the
// number. Expects a normalized call.
bool isTwoLetterCall(const QString &call);

// Trims and upper-cases, and moves a trailing /M or /P into the designator.
void normalize(Contact &contact);

// Identifies a station the way the award rules count "a new call": the call,
// plus the state (or country) for /M and /P, plus the holder when a call was reissued.
// Expects a normalized contact.
QString callKey(const Contact &contact);
