// SPDX-License-Identifier: GPL-3.0-or-later

#include "database/Database.h"

namespace {

Migration v1()
{
    return {1, {
        // Who an award is issued to: a person or a club. A person's present
        // and former calls share one applicant, and so one claim history.
        QStringLiteral(R"(
CREATE TABLE applicant (
    id   INTEGER PRIMARY KEY,
    name TEXT NOT NULL UNIQUE CHECK (name <> '')
) STRICT)"),

        // Special event calls earn no awards, so they have no applicant.
        QStringLiteral(R"(
CREATE TABLE own_call (
    id           INTEGER PRIMARY KEY,
    call         TEXT NOT NULL CHECK (call <> ''),
    kind         TEXT NOT NULL CHECK (kind IN ('personal', 'former', 'club', 'special_event')),
    applicant_id INTEGER REFERENCES applicant (id) ON DELETE RESTRICT,
    valid_from   TEXT,
    valid_to     TEXT,
    CHECK ((kind = 'special_event') = (applicant_id IS NULL))
) STRICT)"),
        // The same 1x1 call can be issued again for a later event.
        QStringLiteral(
            "CREATE UNIQUE INDEX own_call_once ON own_call (call, coalesce(valid_from, ''))"),

        // The records made from one exchange on the air.
        QStringLiteral(R"(
CREATE TABLE contact_group (
    id         INTEGER PRIMARY KEY,
    created_at TEXT NOT NULL DEFAULT (datetime('now'))
) STRICT)"),

        // Deliberately no unique key on call and time: state-line and
        // multiple-call exchanges legitimately repeat them.
        // own_call_id is empty when an imported record does not say.
        QStringLiteral(R"(
CREATE TABLE contact (
    id              INTEGER PRIMARY KEY,
    group_id        INTEGER REFERENCES contact_group (id) ON DELETE RESTRICT,
    time_utc        TEXT NOT NULL,
    band            TEXT NOT NULL CHECK (band <> ''),
    mode            TEXT NOT NULL CHECK (mode <> ''),
    freq_mhz        REAL,

    call            TEXT NOT NULL CHECK (call <> ''),
    designator      TEXT NOT NULL DEFAULT '' CHECK (designator IN ('', 'M', 'P')),
    state           TEXT NOT NULL DEFAULT '',
    holder          INTEGER NOT NULL DEFAULT 1 CHECK (holder >= 1),
    call_key        TEXT NOT NULL CHECK (call_key <> ''),

    own_call_id     INTEGER REFERENCES own_call (id) ON DELETE RESTRICT,
    own_designator  TEXT NOT NULL DEFAULT '' CHECK (own_designator IN ('', 'M', 'P')),
    own_state       TEXT NOT NULL DEFAULT '',

    rst_sent        TEXT NOT NULL DEFAULT '',
    rst_rcvd        TEXT NOT NULL DEFAULT '',
    name            TEXT NOT NULL DEFAULT '',
    city            TEXT NOT NULL DEFAULT '',
    county          TEXT NOT NULL DEFAULT '',
    country         TEXT NOT NULL DEFAULT '',
    grid            TEXT NOT NULL DEFAULT '',
    net_name        TEXT NOT NULL DEFAULT '',
    ncs_call        TEXT NOT NULL DEFAULT '',
    remarks         TEXT NOT NULL DEFAULT '',

    state_capital   INTEGER NOT NULL DEFAULT 0 CHECK (state_capital IN (0, 1)),
    yl              INTEGER NOT NULL DEFAULT 0 CHECK (yl IN (0, 1)),
    two_letter      INTEGER NOT NULL DEFAULT 0 CHECK (two_letter IN (0, 1)),
    dx              INTEGER NOT NULL DEFAULT 0 CHECK (dx IN (0, 1)),
    combo           INTEGER NOT NULL DEFAULT 0 CHECK (combo IN (0, 1)),
    officer         INTEGER NOT NULL DEFAULT 0 CHECK (officer IN (0, 1)),
    masters         INTEGER NOT NULL DEFAULT 0 CHECK (masters IN (0, 1)),

    qsl_rcvd        TEXT NOT NULL DEFAULT 'N' CHECK (qsl_rcvd IN ('R', 'N', 'X')),
    qsl_sent        TEXT NOT NULL DEFAULT 'N' CHECK (qsl_sent IN ('S', 'N', 'D', 'X')),
    qsl_rcvd_date   TEXT,
    qsl_sent_date   TEXT,
    qsl_route       TEXT NOT NULL DEFAULT '',

    UNIQUE (id, call_key, band, mode)
) STRICT)"),
        QStringLiteral("CREATE INDEX contact_by_call ON contact (call)"),
        QStringLiteral("CREATE INDEX contact_by_time ON contact (time_utc)"),
        QStringLiteral("CREATE INDEX contact_by_group ON contact (group_id)"),
        QStringLiteral(R"(
CREATE TRIGGER contact_group_cleanup AFTER DELETE ON contact
WHEN OLD.group_id IS NOT NULL
BEGIN
    DELETE FROM contact_group
    WHERE id = OLD.group_id
      AND NOT EXISTS (SELECT 1 FROM contact WHERE group_id = OLD.group_id);
END)"),

        // call_key, band and mode repeat the contact's values so that the
        // no-reuse index can see them. The foreign key keeps them in step: an
        // edit that would make two claims collide is refused.
        // A claimed contact cannot be deleted until the claim is removed.
        QStringLiteral(R"(
CREATE TABLE claim (
    id           INTEGER PRIMARY KEY,
    applicant_id INTEGER NOT NULL REFERENCES applicant (id) ON DELETE RESTRICT,
    contact_id   INTEGER NOT NULL,
    call_key     TEXT NOT NULL,
    band         TEXT NOT NULL,
    mode         TEXT NOT NULL,
    award        TEXT NOT NULL CHECK (award <> ''),
    progressive  INTEGER NOT NULL CHECK (progressive IN (0, 1)),
    level        TEXT NOT NULL DEFAULT '',
    section      TEXT NOT NULL DEFAULT '',
    rule_set     TEXT NOT NULL DEFAULT '',
    status       TEXT NOT NULL DEFAULT 'planned'
                 CHECK (status IN ('planned', 'submitted', 'granted')),
    FOREIGN KEY (contact_id, call_key, band, mode)
        REFERENCES contact (id, call_key, band, mode)
        ON UPDATE CASCADE ON DELETE RESTRICT,
    UNIQUE (applicant_id, contact_id, award, level)
) STRICT)"),
        QStringLiteral(R"(
CREATE UNIQUE INDEX claim_no_reuse
    ON claim (applicant_id, band, mode, call_key) WHERE progressive = 1)"),
        QStringLiteral("CREATE INDEX claim_by_contact ON claim (contact_id)"),

        // A claim must belong to whoever made the contact. An unknown own call
        // is allowed, because imported claims exist on such contacts.
        QStringLiteral(R"(
CREATE TRIGGER claim_applicant_insert BEFORE INSERT ON claim
WHEN EXISTS (
    SELECT 1 FROM contact c JOIN own_call o ON o.id = c.own_call_id
    WHERE c.id = NEW.contact_id AND o.applicant_id IS NOT NEW.applicant_id)
BEGIN
    SELECT raise(ABORT, 'This contact was not made by the award applicant');
END)"),
        QStringLiteral(R"(
CREATE TRIGGER claim_applicant_update BEFORE UPDATE OF applicant_id, contact_id ON claim
WHEN EXISTS (
    SELECT 1 FROM contact c JOIN own_call o ON o.id = c.own_call_id
    WHERE c.id = NEW.contact_id AND o.applicant_id IS NOT NEW.applicant_id)
BEGIN
    SELECT raise(ABORT, 'This contact was not made by the award applicant');
END)"),
        QStringLiteral(R"(
CREATE TRIGGER contact_own_call_update BEFORE UPDATE OF own_call_id ON contact
WHEN NEW.own_call_id IS NOT NULL AND EXISTS (
    SELECT 1 FROM claim
    WHERE contact_id = OLD.id
      AND applicant_id IS NOT (SELECT applicant_id FROM own_call WHERE id = NEW.own_call_id))
BEGIN
    SELECT raise(ABORT, 'This contact is claimed on an award by another applicant');
END)"),
        QStringLiteral(R"(
CREATE TRIGGER own_call_applicant_update BEFORE UPDATE OF applicant_id ON own_call
WHEN EXISTS (
    SELECT 1 FROM claim k JOIN contact c ON c.id = k.contact_id
    WHERE c.own_call_id = OLD.id AND k.applicant_id IS NOT NEW.applicant_id)
BEGIN
    SELECT raise(ABORT, 'Contacts under this call are claimed by another applicant');
END)"),

        QStringLiteral(R"(
CREATE TABLE qsl_image (
    id         INTEGER PRIMARY KEY,
    contact_id INTEGER NOT NULL REFERENCES contact (id) ON DELETE CASCADE,
    side       TEXT NOT NULL CHECK (side IN ('front', 'back')),
    path       TEXT NOT NULL CHECK (path <> ''),
    sha256     TEXT NOT NULL CHECK (length(sha256) = 64),
    UNIQUE (contact_id, side)
) STRICT)"),

        QStringLiteral(R"(
CREATE TABLE station_note (
    id       INTEGER PRIMARY KEY,
    call     TEXT NOT NULL CHECK (call <> ''),
    kind     TEXT NOT NULL CHECK (kind <> ''),
    value    TEXT NOT NULL DEFAULT '',
    source   TEXT NOT NULL CHECK (source IN ('manual', 'import', 'netlogger')),
    noted_on TEXT NOT NULL,
    UNIQUE (call, kind, value, source, noted_on)
) STRICT)"),

        QStringLiteral(R"(
CREATE TABLE station_setup (
    id         INTEGER PRIMARY KEY,
    name       TEXT NOT NULL UNIQUE CHECK (name <> ''),
    designator TEXT NOT NULL DEFAULT '' CHECK (designator IN ('', 'M', 'P')),
    location   TEXT NOT NULL DEFAULT '',
    grid       TEXT NOT NULL DEFAULT '',
    rig        TEXT NOT NULL DEFAULT '',
    antenna    TEXT NOT NULL DEFAULT '',
    power_w    REAL,
    archived   INTEGER NOT NULL DEFAULT 0 CHECK (archived IN (0, 1))
) STRICT)"),
        QStringLiteral(R"(
CREATE TABLE station_setup_state (
    setup_id INTEGER NOT NULL REFERENCES station_setup (id) ON DELETE CASCADE,
    state    TEXT NOT NULL CHECK (state <> ''),
    PRIMARY KEY (setup_id, state)
) STRICT)"),
        QStringLiteral(R"(
CREATE TABLE station_setup_call (
    setup_id    INTEGER NOT NULL REFERENCES station_setup (id) ON DELETE CASCADE,
    own_call_id INTEGER NOT NULL REFERENCES own_call (id) ON DELETE RESTRICT,
    PRIMARY KEY (setup_id, own_call_id)
) STRICT)"),
    }};
}

} // namespace

const QList<Migration> &schemaMigrations()
{
    static const QList<Migration> migrations{v1()};
    return migrations;
}
