// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com

#include "core/Lyrics.h"
#include "core/Playback.h"
#include "core/Validator.h"

#include <QTest>

#include <algorithm>

using namespace ope;

namespace {

QByteArray song(const QByteArray &notes, const QByteArray &lyrics = {}, const QByteArray &extra = {})
{
    return "title = 'Recitation'\nkey_signature = 'C'\ntime_sig_numerator = 4\n"
           "time_sig_denominator = 2\ntempo_bpm = 120\n" + extra
        + "[parts.Solo]\nchoral_type = 'soprano'\nclef = 'treble'\nnotes = '''" + notes
        + "'''\n" + lyrics;
}

bool hasRule(const QList<Finding> &findings, const QString &rule)
{
    return std::any_of(findings.begin(), findings.end(), [&](const Finding &finding) {
        return finding.rule == rule;
    });
}

} // namespace

class BreveTests : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void exactDurations_data()
    {
        QTest::addColumn<QString>("suffix");
        QTest::addColumn<int>("length");
        QTest::newRow("breve") << QString() << 384;
        QTest::newRow("quarter scale") << QStringLiteral("*1/4") << 96;
        QTest::newRow("half scale") << QStringLiteral("*1/2") << 192;
        QTest::newRow("three quarters") << QStringLiteral("*3/4") << 288;
        QTest::newRow("seven eighths") << QStringLiteral("*7/8") << 336;
        QTest::newRow("three halves") << QStringLiteral("*3/2") << 576;
        QTest::newRow("dotted") << QStringLiteral(".") << 576;
        QTest::newRow("double dotted") << QStringLiteral("..") << 672;
        QTest::newRow("integer scale") << QStringLiteral("*2") << 768;
        QTest::newRow("dot before scale") << QStringLiteral(".*1/3") << 192;
        QTest::newRow("smallest") << QStringLiteral("*1/32") << 12;
        QTest::newRow("large cancelled ratio") << QStringLiteral("*2147483647/2147483647") << 384;
    }

    void exactDurations()
    {
        QFETCH(QString, suffix);
        QFETCH(int, length);
        for (const QString &pitch : {QStringLiteral("b'"), QStringLiteral("<b' d''>"),
                 QStringLiteral("r"), QStringLiteral("s")}) {
            const bool sounding = pitch != "r" && pitch != "s";
            const QString token = pitch + "0" + suffix + (sounding ? "@7" : "");
            QList<TokenIssue> issues;
            const auto stream = NoteStream::parse(token, &issues);
            QVERIFY2(issues.isEmpty(), qPrintable(token));
            const Event &event = stream.measures().first().events.first();
            QCOMPARE(event.duration.base, 0);
            QCOMPARE(event.duration.baseTicks(), 384);
            QCOMPARE(event.duration.notatedTicks(), length);
            QCOMPARE(event.playedTicks(), length);
            QCOMPARE(event.lyricSyllableCount, sounding ? 7 : 1);
            QCOMPARE(Duration::typeName(event.duration.base), QStringLiteral("breve"));
            const auto again = NoteStream::parse(event.toSource(), &issues);
            QVERIFY(issues.isEmpty());
            QCOMPARE(again.measures().first().events.first().duration, event.duration);
            QCOMPARE(again.measures().first().events.first().lyricSyllableCount, event.lyricSyllableCount);
        }
        // Duration zero is notation, never a time-signature denominator.
        QVERIFY(!ticks::isSupportedTimeSignatureDenominator(0));
    }

    void prefixPreservesFlagsAndDedupOffsets()
    {
        const QString token = QStringLiteral("b'0*2/4@7@c/+24!%p\\rit");
        QList<TokenIssue> issues;
        const auto stream = NoteStream::parse(token, &issues);
        QVERIFY(issues.isEmpty());
        Event event = stream.measures().first().events.first();
        QCOMPARE(event.duration, (Duration {0, 0, 1, 2}));
        QCOMPARE(event.lyricSyllableCount, 7);
        QCOMPARE(event.dedupOffset, 24);
        QVERIFY(event.chorusStart);
        QVERIFY(event.fermata);
        QCOMPARE(event.dynamic, QStringLiteral("p"));
        QCOMPARE(event.tempoSpanner, QStringLiteral("rit"));
        QCOMPARE(event.text(), token);
        event.pitches[0].step = u'C';
        event.dirty = true;
        const auto again = NoteStream::parse(event.text(), &issues);
        QVERIFY(issues.isEmpty());
        const auto &actual = again.measures().first().events.first();
        QCOMPARE(actual.pitches, event.pitches);
        QCOMPARE(actual.duration, event.duration);
        QCOMPARE(actual.lyricSyllableCount, 7);
        QCOMPARE(actual.dedupOffset, 24);
        QVERIFY(actual.chorusStart && actual.fermata);
        QCOMPARE(actual.dynamic, event.dynamic);
        QCOMPARE(actual.tempoSpanner, event.tempoSpanner);
        for (const QString &offset : {QStringLiteral("24"), QStringLiteral("+24"), QStringLiteral("-24")}) {
            const auto ordinary = NoteStream::parse("b'0/" + offset, &issues);
            QVERIFY(issues.isEmpty());
            QCOMPARE(ordinary.measures().first().events.first().dedupOffset, offset.toInt());
            QCOMPARE(ordinary.measures().first().playedTicks(), 384);
        }
    }

    void malformedBrevesAreErrors_data()
    {
        QTest::addColumn<QString>("token");
        for (const char *token : {"b'0*", "b'0*0", "b'0*-1", "b'0*1/0", "b'0*1/",
                 "b'0*1/3", "b'0*1/64", "b'0@0", "b'0@-2", "b'0@", "b'0*1/2*2",
                 "b'0@2@3", "b'0@2*1/2", "b'4*2", "b'4@7", "r0@1", "s0@2",
                 "b'0*2147483648", "b'0*2147483647", "b'0@2147483648", "b'00",
                 "b'0!@7", "b'0%f*1/2", "b'0%f@7", "b'*1/2@7", "b'@70"})
            QTest::newRow(token) << QString::fromLatin1(token);
    }

    void malformedBrevesAreErrors()
    {
        QFETCH(QString, token);
        const auto doc = io::loadBytes("song.toml", song(token.toUtf8()));
        QVERIFY(doc);
        QVERIFY2(hasRule(validate(*doc), "E-BREVE"), qPrintable(token));
        // Invalid input must remain available for repair, byte for byte.
        QCOMPARE(io::serialize(*doc), doc->originalBytes);
    }

    void recitationsRejectUnsupportedContexts()
    {
        for (const QByteArray &notes : {QByteArray("{3 c'0 d'0 e'0 }"), QByteArray("c'0@2~"),
                 QByteArray("c'0@2("), QByteArray("c'0@2-("), QByteArray("c'0@2["),
                 QByteArray("c'1~ c'0@2"), QByteArray("c'1( c'0@2)"),
                 QByteArray("c'1-( c'0@2-)"), QByteArray("c'8[ c'0@2]"), QByteArray("r0@2")}) {
            const auto doc = io::loadBytes("song.toml", song(notes));
            QVERIFY(doc);
            QVERIFY2(hasRule(validate(*doc), "E-BREVE"), notes.constData());
        }
        for (const QByteArray &field : {QByteArray("phrase_breaks"), QByteArray("optional_phrase_breaks"),
                 QByteArray("non_breaking_phrase_breaks"), QByteArray("non_breaking_format_resets")}) {
            for (const int tick : {0, 64, 128}) {
                const auto doc = io::loadBytes("song.toml", song("c'0@2", "[lyrics.1]\ntext = 'one two'\n",
                    field + " = ['1:" + QByteArray::number(tick) + "']\n"));
                QVERIFY(doc);
                QCOMPARE(hasRule(validate(*doc), "E-BREVE"), tick == 64);
            }
        }
    }

    void lyricsUseSourceCapacitiesAndKeepOneOnset()
    {
        const auto doc = io::loadBytes("song.toml", song("c'0@3 | d'1 e'1",
            "[lyrics.1]\ntext = 'Ho -- ly Lord we praise'\n"));
        QVERIFY(doc);
        QCOMPARE(countBySeverity(validate(*doc), Severity::Error), 0);
        const auto alignment = alignPart(*doc, doc->parts.first());
        QCOMPARE(alignment.lyricSlots.size(), 3);
        QCOMPARE(alignment.lyricSlots.first().capacity, 3);
        QCOMPARE(alignment.lyricSlots.at(1).tick, 384);
        const auto &section = alignment.sections.first();
        QCOMPARE(section.requiredSyllables, 5);
        QCOMPARE(section.sourceSyllableCount, 5);
        QCOMPARE(section.syllables, (QStringList {"Holy Lord", "we", "praise"}));
        QCOMPARE(section.sourceTexts.first(), QStringLiteral("Ho -- ly Lord"));
        QCOMPARE(section.sourceOffsets, (QList<int> {0, 3, 4}));
        QCOMPARE(section.sourceCounts, (QList<int> {3, 1, 1}));
        const auto plan = buildPlan(*doc);
        QCOMPARE(plan.notes.size(), 3);
        QCOMPARE(plan.notes.first().endSeconds, 4.0);
        QCOMPARE(plan.notes.at(1).startSeconds, 4.0);
        QCOMPARE(plan.totalSeconds, 8.0);

        for (const QByteArray &lyrics : {QByteArray("one two three four"), QByteArray("one two three four five six"),
                 QByteArray("one _ three four five")}) {
            const auto bad = io::loadBytes("song.toml", song("c'0@3 | d'1 e'1",
                "[lyrics.1]\ntext = '" + lyrics + "'\n"));
            QVERIFY(bad);
            QVERIFY(hasRule(validate(*bad), "E-BREVE-LYRICS"));
        }
        // A legal int count must never allocate one slot per source syllable.
        const auto huge = io::loadBytes("song.toml", song("c'0@2147483647",
            "[lyrics.1]\ntext = 'one'\n"));
        QVERIFY(huge);
        QCOMPARE(alignPart(*huge, huge->parts.first()).lyricSlots.size(), 1);
        QVERIFY(hasRule(validate(*huge), "E-BREVE-LYRICS"));
    }

    void chorusAndCodaUseCapacityBoundaries()
    {
        for (const QByteArray &notes : {QByteArray("c'0@2 | d'0@3@c | e'0@2@e"),
                 QByteArray("d'0@3@c | c'0@2 | e'0@2@e")}) {
            const auto doc = io::loadBytes("song.toml", song(notes,
                "[lyrics.1]\ntext = 'one two'\n[lyrics.chorus]\ntext = 'three four five'\n"
                "[lyrics.coda]\ntext = 'six seven'\n"));
            QVERIFY(doc);
            QCOMPARE(countBySeverity(validate(*doc), Severity::Error), 0);
            const auto alignment = alignPart(*doc, doc->parts.first());
            QCOMPARE(alignment.sections.at(0).syllables, (QStringList {"one two"}));
            QCOMPARE(alignment.sections.at(1).syllables, (QStringList {"three four five"}));
            QCOMPARE(alignment.sections.at(2).slotOffset, 2);
            QCOMPARE(alignment.sections.at(0).slotOffset, alignment.chorusFirst ? 1 : 0);
        }
        const auto split = io::loadBytes("song.toml", song("c'0@3@c | d'0@2",
            "[lyrics.chorus]\ntext = 'one two'\n[lyrics.1]\ntext = 'three four five'\n"));
        QVERIFY(split);
        QVERIFY(hasRule(validate(*split), "E-BREVE-LYRICS"));
    }

    void song839RoundTripsEditsAndPlays()
    {
        auto doc = io::load(QStringLiteral(OPE_SOURCE_DIR "/tests/fixtures/breve-839.toml"));
        QVERIFY(doc);
        QCOMPARE(io::serialize(*doc), doc->originalBytes);
        QCOMPARE(countBySeverity(validate(*doc), Severity::Error), 0);
        QCOMPARE(doc->parts.size(), 4);
        for (const Part &part : doc->parts) {
            QCOMPARE(part.stream.measureCount(), 9);
            for (int m = 0; m < 9; ++m)
                QCOMPARE(part.stream.measures().at(m).playedTicks(), m < 6 ? 384 : 192);
            const auto alignment = alignPart(*doc, part);
            QCOMPARE(alignment.lyricSlots.size(), 15);
            QCOMPARE(alignment.sections.size(), 6);
            QCOMPARE(alignment.sections.first().sourceSyllableCount, 34);
            QCOMPARE(alignment.sections.first().requiredSyllables, 34);
            QCOMPARE(alignment.sections.first().syllables.first(), QStringLiteral("For all the saints who from their"));
            QCOMPARE(alignment.sections.first().syllables.at(12), QStringLiteral("Halle"));
            QVERIFY(alignment.capacityErrors.isEmpty());
        }
        const auto plan = buildPlan(*doc);
        QCOMPARE(plan.notes.size(), 60);
        QVERIFY(qAbs(plan.totalSeconds - 60.0 * 60.0 / 92.0) < 0.0001);
        auto *soprano = doc->part(u"Soprano");
        QVERIFY(soprano);
        auto &event = soprano->stream.measures()[6].events[0];
        event.pitches[0].step = u'B';
        event.dirty = true;
        const auto bytes = io::serialize(*doc);
        QVERIFY(bytes.contains("b'0*1/2@2"));
        const auto again = io::loadBytes("song.toml", bytes);
        QVERIFY(again);
        QCOMPARE(countBySeverity(validate(*again), Severity::Error), 0);
        QCOMPARE(again->part(u"Soprano")->stream.measures()[6].events[0].duration, (Duration {0, 0, 1, 2}));
        QCOMPARE(again->part(u"Soprano")->stream.measures()[6].events[0].lyricSyllableCount, 2);
        QCOMPARE(io::serialize(*again), bytes);
    }

    void oversizedTimelinesRemainInspectableButCannotPlay()
    {
        const QByteArray notes = QByteArray("c'0*559240 ").repeated(12);
        const auto doc = io::loadBytes("song.toml", song(notes, "[lyrics.1]\ntext = 'one'\n"));
        QVERIFY(doc);
        QCOMPARE(io::serialize(*doc), doc->originalBytes);
        const auto &measure = doc->parts.first().stream.measures().first();
        QCOMPARE(measure.events.size(), 12);
        QVERIFY(measure.playedTicks() > ticks::MaxTimeline);
        QVERIFY(hasRule(validate(*doc), "E-BREVE"));
        QVERIFY(buildPlan(*doc).notes.isEmpty());
        QVERIFY(measure.events.last().tickInMeasure >= 0);
    }
};

QTEST_APPLESS_MAIN(BreveTests)
#include "BreveTests.moc"
