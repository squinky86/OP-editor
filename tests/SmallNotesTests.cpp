// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com

#include "core/Playback.h"
#include "core/SmallNotes.h"
#include "core/Transpose.h"
#include "core/Validator.h"

#include <QTest>

using namespace ope;

class SmallNotesTests : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void liftedKeepsTheMainLine()
    {
        auto song = io::load(QFINDTESTDATA("fixtures/small-notes-1283.toml"));
        QVERIFY(song);
        QVERIFY(song->unknownKeys.isEmpty());
        QVERIFY(!song->isDirty());
        QCOMPARE(io::serialize(*song), song->originalBytes);
        QCOMPARE(countBySeverity(validate(*song), Severity::Error), 0);
        const auto fresh = io::loadBytes("song.toml", io::serializeFresh(*song));
        QVERIFY(fresh);
        const auto plan = buildPlan(*song);
        for (auto &part : song->parts) {
            const auto runs = smallNoteRuns(*song, part);
            QCOMPARE(part.smallNotes.opt(), fresh->part(part.name)->smallNotes.opt());
            if (part.name == "Alto" || part.name == "Bass") {
                QVERIFY(runs.isEmpty());
                continue;
            }
            QCOMPARE(runs.size(), 1);
            const auto &run = runs.first();
            QVERIFY(run.error.isEmpty());
            QCOMPARE(run.measure, 8);
            QCOMPARE(run.startTick, 0);
            QCOMPARE(run.notes.events.size(), 6);
            QVERIFY(run.notes.events.first().slurStart);
            QVERIFY(run.notes.events.last().slurEnd);
            QCOMPARE(run.notes.playedTicks(), 6 * ticks::Quarter);
            QCOMPARE(part.stream.measures().at(7).events.size(), 3);
            const auto alignment = alignPart(*song, part);
            part.smallNotes.clear();
            QCOMPARE(alignPart(*song, part).lyricSlots.size(), alignment.lyricSlots.size());
        }
        const auto plain = buildPlan(*song);
        QCOMPARE(plain.totalTicks, plan.totalTicks);
        QCOMPARE(plain.notes.size(), plan.notes.size());
        for (int i = 0; i < plain.notes.size(); ++i) {
            QCOMPARE(plain.notes.at(i).midiNote, plan.notes.at(i).midiNote);
            QCOMPARE(plain.notes.at(i).startTick, plan.notes.at(i).startTick);
            QCOMPARE(plain.notes.at(i).endTick, plan.notes.at(i).endTick);
        }
    }

    void spliceAndTranspose()
    {
        const QByteArray base = "title = 'Small'\nkey_signature = 'C'\n[parts.Solo]\n"
            "notes = \"c'2 d'2\" # main\n";
        auto song = io::loadBytes("song.toml", base);
        QVERIFY(song);
        const SmallNotes runs {{"1:0", "r8 e'8~ e'4"}, {"1:32", "f'8.[ g'16] a'4"}};
        song->parts.first().smallNotes.set(runs);
        QVERIFY(song->isDirty());
        const auto bytes = io::serialize(*song);
        QVERIFY(bytes.startsWith(base + "small_notes = { "));
        song = io::loadBytes("song.toml", bytes + "extra = 'kept'\n");
        QVERIFY(song);
        QCOMPARE(*song->parts.first().smallNotes, runs);
        const auto parsed = smallNoteRuns(*song, song->parts.first());
        QCOMPARE(parsed.size(), 2);
        QCOMPARE(parsed.last().anchorIndex, 1);
        QCOMPARE(parsed.last().startTick, 2 * ticks::Quarter);
        auto overlay = io::loadBytes("song_es.toml", "title = 'Voz'\n[parts.Solo]\nclef = 'treble'\n");
        QVERIFY(overlay);
        const auto merged = mergeOverlay(*song, *overlay);
        QCOMPARE(*merged.parts.first().smallNotes, runs);
        const auto moved = transposeSong(*overlay, merged, "D");
        QVERIFY(moved);
        const auto again = io::loadBytes("song_es.toml", io::serialize(*moved));
        QVERIFY(again);
        const auto &part = again->parts.first();
        QCOMPARE(*part.notes, "d'2 e'2\n");
        QCOMPARE(part.smallNotes->value("1:0"), "r8 fis'8~ fis'4");
        QCOMPARE(part.smallNotes->value("1:32"), "g'8.[ a'16] b'4");
        QVERIFY(!overlay->isDirty());
        QCOMPARE(io::serialize(*song), bytes + "extra = 'kept'\n");

        auto &field = overlay->parts.first().smallNotes;
        field.set({{"1:32", "a'2"}});
        QCOMPARE(mergeOverlay(*song, *overlay).parts.first().smallNotes.opt(), field.opt());
        field.set({});
        QVERIFY(io::serialize(*overlay).contains("small_notes = {}"));
        QVERIFY(mergeOverlay(*song, *overlay).parts.first().smallNotes->isEmpty());
        field.clear();
        QCOMPARE(io::serialize(*overlay), overlay->originalBytes);
        song->parts.first().smallNotes.clear();
        QCOMPARE(io::serialize(*song), base + "extra = 'kept'\n");
    }

    void malformedTables()
    {
        for (QByteArray value : {"[]", "1", "{'1:0' = 12}", "{'1:0' = 'c1', '1:0' = 'd1'}"}) {
            auto song = io::loadBytes("song.toml", "[parts.Solo]\nsmall_notes = " + value);
            QVERIFY(!song);
            QVERIFY(song.error().formatted().contains("small_notes"));
        }
    }

    void invalidRuns()
    {
        auto doc = io::loadBytes("song.toml", "title = 'Small'\n[parts.Solo]\n"
            "notes = 'c2. r4 | s2 c2 | c0*1/2 | c1 | {3:2 c4 d4 e4 } f2'\n"
            "[parts.Other]\nnotes = 'c1 | c1 | c1 | c2 d2@e | c1'\n");
        QVERIFY(doc);
        const auto reject = [&](const SmallNotes &runs) {
            doc->parts.first().smallNotes.set(runs);
            const auto findings = validate(*doc);
            QVERIFY2(std::any_of(findings.cbegin(), findings.cend(), [&](const Finding &finding) {
                return finding.rule == "E-SMALL-NOTES" && finding.severity == Severity::Error
                    && finding.partName == "Solo" && finding.message.contains(runs.lastKey());
            }), qPrintable(io::serialize(*doc)));
            QVERIFY(!transposeSong(*doc, *doc, "D"));
        };
        for (const QString notes : {"", "r2.", "s2.", "h2.", "<c e>2.", "{3 c4 d4 e4 } c4",
                 "c0", "c32", "c16...", "c2.%f", "c2.@c", "c2.!", "c2.-(", "c2.\\rit",
                 "c2. | d4", "c2~ d4", "c2.~", "c2( d4", "c2 d4]", "c2 r4(", "c2", "c1 d4"})
            reject({{"1:0", notes}});
        for (const QString key : {"1", "0:0", "1:-1", "1:2147483647", "1:8", "2:0", "3:0", "6:0"})
            reject({{key, "c2"}});
        reject({{"4:0", "c1"}}); // coda marked in the other part
        reject({{"1:0", "c1"}, {"1:48", "d4"}});
        reject({{"5:0", "c4"}}); // inside the triplet
    }
};

QTEST_APPLESS_MAIN(SmallNotesTests)
#include "SmallNotesTests.moc"
