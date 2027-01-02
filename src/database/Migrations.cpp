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
    CHECK ((kind = 'special_event') = (applicant_id IS NULL)),
    CHECK (valid_from IS NULL OR valid_to IS NULL OR valid_to >= valid_from)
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
    time_utc        TEXT NOT NULL CHECK (time_utc GLOB '????-??-??T??:??:??Z'),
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
        QStringLiteral("CREATE INDEX contact_by_own_call ON contact (own_call_id)"),
        QStringLiteral(R"(
CREATE TRIGGER contact_group_cleanup AFTER DELETE ON contact
WHEN OLD.group_id IS NOT NULL
BEGIN
    DELETE FROM contact_group
    WHERE id = OLD.group_id
      AND NOT EXISTS (SELECT 1 FROM contact WHERE group_id = OLD.group_id);
END)"),
        QStringLiteral(R"(
CREATE TRIGGER contact_group_cleanup_update AFTER UPDATE OF group_id ON contact
WHEN OLD.group_id IS NOT NULL AND NEW.group_id IS NOT OLD.group_id
BEGIN
    DELETE FROM contact_group
    WHERE id = OLD.group_id
      AND NOT EXISTS (SELECT 1 FROM contact WHERE group_id = OLD.group_id);
END)"),

        // call_key, band and mode repeat the contact's values so that the
        // no-reuse index can see them. The foreign key keeps them in step: an
        // edit that would make two claims collide is refused.
        // A claimed contact cannot be deleted until the claim is removed.
        // Awards that may not reuse each other's calls share a reuse_group: all
        // the Points levels are one group, Certificate Hunter is another. Empty
        // means the award may reuse calls.
        QStringLiteral(R"(
CREATE TABLE claim (
    id           INTEGER PRIMARY KEY,
    applicant_id INTEGER NOT NULL REFERENCES applicant (id) ON DELETE RESTRICT,
    contact_id   INTEGER NOT NULL,
    call_key     TEXT NOT NULL,
    band         TEXT NOT NULL,
    mode         TEXT NOT NULL,
    award        TEXT NOT NULL CHECK (award <> ''),
    reuse_group  TEXT NOT NULL DEFAULT '',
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
    ON claim (applicant_id, reuse_group, band, mode, call_key) WHERE reuse_group <> '')"),
        QStringLiteral("CREATE INDEX claim_by_contact ON claim (contact_id)"),

        // A claim must belong to whoever made the contact. An unknown own call
        // is allowed, because imported claims exist on such contacts, but then
        // all its claims must agree, or the call could never be filled in.
        QStringLiteral(R"(
CREATE TRIGGER claim_applicant_insert BEFORE INSERT ON claim
WHEN EXISTS (
    SELECT 1 FROM contact c JOIN own_call o ON o.id = c.own_call_id
    WHERE c.id = NEW.contact_id AND o.applicant_id IS NOT NEW.applicant_id)
  OR EXISTS (
    SELECT 1 FROM claim
    WHERE contact_id = NEW.contact_id AND applicant_id <> NEW.applicant_id)
BEGIN
    SELECT raise(ABORT, 'This contact was not made by the award applicant');
END)"),
        QStringLiteral(R"(
CREATE TRIGGER claim_applicant_update BEFORE UPDATE OF applicant_id, contact_id ON claim
WHEN EXISTS (
    SELECT 1 FROM contact c JOIN own_call o ON o.id = c.own_call_id
    WHERE c.id = NEW.contact_id AND o.applicant_id IS NOT NEW.applicant_id)
  OR EXISTS (
    SELECT 1 FROM claim
    WHERE contact_id = NEW.contact_id AND applicant_id <> NEW.applicant_id AND id <> OLD.id)
BEGIN
    SELECT raise(ABORT, 'This contact was not made by the award applicant');
END)"),
        QStringLiteral(R"(
CREATE TRIGGER contact_own_call_update BEFORE UPDATE OF own_call_id ON contact
WHEN NEW.own_call_id IS NOT OLD.own_call_id AND EXISTS (
    SELECT 1 FROM claim
    WHERE contact_id = OLD.id
      AND applicant_id IS NOT (SELECT applicant_id FROM own_call WHERE id = NEW.own_call_id))
BEGIN
    SELECT raise(ABORT, 'This contact is claimed on an award, so its own call must be one of the applicant''s');
END)"),
        // A planned claim follows its contact. One that has been sent in names
        // a band and mode that cannot change behind the club's back.
        QStringLiteral(R"(
CREATE TRIGGER contact_track_update BEFORE UPDATE OF band, mode ON contact
WHEN (NEW.band <> OLD.band OR NEW.mode <> OLD.mode) AND EXISTS (
    SELECT 1 FROM claim WHERE contact_id = OLD.id AND status <> 'planned')
BEGIN
    SELECT raise(ABORT, 'This contact is on a submitted award, so its band and mode cannot change');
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
    noted_on TEXT NOT NULL CHECK (noted_on GLOB '????-??-??'),
    UNIQUE (call, kind, value, source, noted_on)
) STRICT)"),
    }};
}

Migration v2()
{
    QStringList statements;
    for (const char *column : {
             // The operator's side of the contact. Copied into each record, so
             // that changing a station setup never rewrites past contacts.
             "own_location TEXT NOT NULL DEFAULT ''",
             "own_rig TEXT NOT NULL DEFAULT ''",
             "own_antenna TEXT NOT NULL DEFAULT ''",
             "own_power_w REAL",
             "qsl_message TEXT NOT NULL DEFAULT ''",
             "qsl_info TEXT NOT NULL DEFAULT ''",
             "award_notes TEXT NOT NULL DEFAULT ''",
             "tri_point INTEGER NOT NULL DEFAULT 0 CHECK (tri_point IN (0, 1))",
             "old_timer INTEGER NOT NULL DEFAULT 0 CHECK (old_timer IN (0, 1))",
             "relay INTEGER NOT NULL DEFAULT 0 CHECK (relay IN (0, 1))",
             "net_control INTEGER NOT NULL DEFAULT 0 CHECK (net_control IN (0, 1))",
         }) {
        statements << QStringLiteral("ALTER TABLE contact ADD COLUMN ") + QLatin1String(column);
    }
    statements << QStringList{
        // What another program's log said, whole, including what has no place
        // here yet. The row outlives its contact, so that importing again does
        // not bring back a contact the operator deleted.
        QStringLiteral(R"(
CREATE TABLE import_record (
    id          INTEGER PRIMARY KEY,
    source      TEXT NOT NULL CHECK (source <> ''),
    source_key  TEXT NOT NULL CHECK (source_key <> ''),
    contact_id  INTEGER REFERENCES contact (id) ON DELETE SET NULL,
    original    TEXT NOT NULL CHECK (json_valid(original)),
    imported_at TEXT NOT NULL DEFAULT (datetime('now')),
    UNIQUE (source, source_key)
) STRICT)"),
        QStringLiteral("CREATE INDEX import_record_by_contact ON import_record (contact_id)"),

        // What the operator should check after an import.
        QStringLiteral(R"(
CREATE TABLE review_item (
    id          INTEGER PRIMARY KEY,
    contact_id  INTEGER NOT NULL REFERENCES contact (id) ON DELETE CASCADE,
    issue       TEXT NOT NULL CHECK (issue <> ''),
    detail      TEXT NOT NULL DEFAULT '',
    resolved_at TEXT
) STRICT)"),
        QStringLiteral("CREATE INDEX review_item_by_contact ON review_item (contact_id)"),
    };
    return {2, statements};
}

} // namespace

const QList<Migration> &schemaMigrations()
{
    static const QList<Migration> migrations{v1(), v2()};
    return migrations;
}
