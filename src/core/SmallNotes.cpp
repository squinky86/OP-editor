// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com

#include "SmallNotes.h"

#include <QRegularExpression>

namespace ope {
namespace {

QString parseRun(SmallRun &run, const QString &text)
{
    // The main parser tolerates unknown pitch spellings and drops some
    // malformed tokens. Check the narrower cue vocabulary before using it.
    static const QRegularExpression token(QStringLiteral(
        R"(^([a-g](?:is|es|isis|eses)?[',]*|r)(1|2|4|8|16)\.*[~()\[\]]*$)"));
    const QStringList words = text.simplified().split(u' ', Qt::SkipEmptyParts);
    for (const QString &word : words) {
        if (!token.match(word).hasMatch())
            return QStringLiteral("invalid `%1`: use single pitches or rests, durations 1, 2, 4, 8 "
                                  "or 16, dots, ties, solid slurs and beams").arg(word);
    }
    const auto stream = NoteStream::parse(text);
    if (stream.measureCount() != 1 || stream.measures().first().events.size() != words.size())
        return QStringLiteral("a run must contain notes in one bar");
    run.notes = stream.measures().first();
    bool slur = false, beam = false, pitched = false;
    std::optional<Pitch> tie;
    for (const Event &event : std::as_const(run.notes.events)) {
        if (event.playedTicks() % ticks::PerPhraseTick)
            return QStringLiteral("too many dots on `%1` for the phrase grid").arg(event.raw);
        if (event.isRest() && (event.slurStart || event.slurEnd || event.beamStart || event.beamEnd
                                  || event.raw.contains(u'~')))
            return QStringLiteral("a rest cannot carry a slur, beam or tie");
        if (tie && (event.isRest() || event.pitches.first() != *tie))
            return QStringLiteral("a tie must lead to the same pitch");
        tie = event.tie ? std::optional(event.pitches.first()) : std::nullopt;
        pitched |= event.isSounding();
        const auto balanced = [](bool &open, bool start, bool end) {
            if ((start && (open || end)) || (end && !open))
                return false;
            open = (open || start) && !end;
            return true;
        };
        if (!balanced(slur, event.slurStart, event.slurEnd))
            return QStringLiteral("unbalanced slur");
        if (!balanced(beam, event.beamStart, event.beamEnd))
            return QStringLiteral("unbalanced beam");
    }
    if (slur || beam || tie)
        return QStringLiteral("a slur, beam or tie is left open");
    if (!pitched)
        return QStringLiteral("a run needs at least one pitched note");
    return {};
}

QString resolve(SmallRun &run, const QString &text, const SongDocument &doc, const Part &part)
{
    const auto at = PhraseBreak::fromString(run.key);
    if (!at || at->measure < 1 || at->tick < 0 || at->tick > ticks::toPhraseTicks(ticks::MaxTimeline))
        return QStringLiteral("expected measure:tick (first measure = 1, quarter = 16 ticks)");
    run.measure = at->measure;
    run.startTick = ticks::fromPhraseTicks(at->tick);
    if (run.measure > part.stream.measureCount())
        return QStringLiteral("the part has no measure %1").arg(run.measure);
    if (const QString error = parseRun(run, text); !error.isEmpty())
        return error;

    const auto &bar = part.stream.measures().at(run.measure - 1);
    const qint64 end = qint64(run.startTick) + run.notes.playedTicks();
    const int length = bar.playedTicks();
    bool endsAtBoundary = end == length;
    for (const Event &event : bar.events) {
        const int tick = event.tickInMeasure;
        if (!event.tuplet || event.tuplet->isStart) {
            if (tick == run.startTick)
                run.anchorIndex = event.indexInMeasure;
            if (tick == end)
                endsAtBoundary = true;
        }
        if (tick < end && qint64(tick) + event.playedTicks() > run.startTick) {
            if (event.isSpacer())
                return QStringLiteral("a run cannot sit over a spacer");
            if (event.duration.base == 0)
                return QStringLiteral("a run cannot sit over a breve");
        }
    }
    if (run.anchorIndex < 0 || run.startTick == length)
        return QStringLiteral("start on a main note or rest, outside a tuplet's interior");
    if (end > length)
        return QStringLiteral("the run extends past the end of the bar at tick %1")
            .arg(ticks::toPhraseTicks(length));
    if (!endsAtBoundary)
        return QStringLiteral("the run must end on a main note boundary (currently tick %1)")
            .arg(end / ticks::PerPhraseTick);
    for (const Part &voice : doc.parts) {
        if (run.measure > voice.stream.measureCount())
            continue;
        for (const Event &event : voice.stream.measures().at(run.measure - 1).events) {
            if ((event.chorusStart || event.codaStart)
                && event.tickInMeasure > run.startTick && event.tickInMeasure < end)
                return QStringLiteral("the run crosses a chorus or coda start in %1").arg(voice.name);
        }
    }
    return {};
}

} // namespace

QList<SmallRun> smallNoteRuns(const SongDocument &doc, const Part &part)
{
    QList<SmallRun> runs;
    if (!part.smallNotes.present())
        return runs;
    for (auto it = part.smallNotes->cbegin(); it != part.smallNotes->cend(); ++it) {
        SmallRun run;
        run.key = it.key();
        run.error = resolve(run, it.value(), doc, part);
        runs.append(std::move(run));
    }
    std::sort(runs.begin(), runs.end(), [](const SmallRun &a, const SmallRun &b) {
        return a.measure != b.measure ? a.measure < b.measure : a.startTick < b.startTick;
    });
    int measure = 0, end = 0;
    for (auto &run : runs) {
        if (!run.error.isEmpty())
            continue;
        if (run.measure != measure)
            end = 0;
        if (run.startTick < end)
            run.error = QStringLiteral("the run overlaps another run in this part");
        measure = run.measure;
        end = std::max(end, run.startTick + run.notes.playedTicks());
    }
    return runs;
}

} // namespace ope
