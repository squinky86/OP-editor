// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com

#include "Song.h"
#include "Voicing.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <limits>

namespace ope {
namespace {

/// Canonical order for top-level keys in a freshly written file, and the order
/// used to choose an insertion point when a key is added to an existing file.
const QStringList &canonicalHeaderOrder()
{
    static const QStringList order {
        QStringLiteral("title"),
        QStringLiteral("subtitle"),
        QStringLiteral("headnote"),
        QStringLiteral("language"),
        QStringLiteral("active"),
        QStringLiteral("copyrights"),
        QStringLiteral("key_signature"),
        QStringLiteral("time_sig_numerator"),
        QStringLiteral("time_sig_denominator"),
        QStringLiteral("tempo_bpm"),
        QStringLiteral("verse_count"),
        QStringLiteral("default_verses"),
        QStringLiteral("phrase_breaks"),
        QStringLiteral("optional_phrase_breaks"),
        QStringLiteral("non_breaking_phrase_breaks"),
        QStringLiteral("non_breaking_format_resets"),
        QStringLiteral("optional_break_threshold_ticks"),
        QStringLiteral("commentary"),
        QStringLiteral("converge_verses"),
        QStringLiteral("interleave_verse_lyrics"),
    };
    return order;
}

const QStringList &canonicalPartOrder()
{
    static const QStringList order {
        QStringLiteral("choral_type"),
        QStringLiteral("clef"),
        QStringLiteral("staff_number"),
        QStringLiteral("splice_lyrics_into"),
        QStringLiteral("suppress_verses"),
        QStringLiteral("suppress_verses_when"),
        QStringLiteral("notes"),
        QStringLiteral("small_notes"),
    };
    return order;
}

const QStringList &knownPartKeys() { return canonicalPartOrder(); }

int fieldRank(const QStringList &order, const QString &key)
{
    const qsizetype rank = order.indexOf(key);
    return rank < 0 ? order.size() : rank;
}

qsizetype lineStartAfterBom(const toml::Document &source, qsizetype offset)
{
    const qsizetype start = source.lineStart(offset);
    return start == 0 && source.bytes().startsWith("\xEF\xBB\xBF") ? qsizetype(3) : start;
}

/// Sort familiar table families, keeping unfamiliar subtrees and every array
/// element with its descendants. Sorting table headers alone would reassign
/// nested tables to a different element of an array of tables.
QList<const toml::Table *> orderedTables(const SongDocument &doc,
    const QList<const toml::Table *> &tables, const QStringList &prefix = {})
{
    for (const auto *table : tables) {
        if (table->path == prefix && table->isArrayElement)
            return tables;
    }
    QStringList preferred;
    if (prefix.isEmpty()) {
        preferred = { QStringLiteral("time_sig_changes"), QStringLiteral("parts"),
            QStringLiteral("lyrics") };
    } else if (prefix == QStringList { QStringLiteral("parts") }) {
        for (const Part *part : doc.partsInDisplayOrder())
            preferred.append(part->name);
    } else if (prefix == QStringList { QStringLiteral("lyrics") }
        || (prefix.size() == 3 && prefix.first() == QLatin1String("parts")
            && prefix.last() == QLatin1String("lyrics"))) {
        for (const auto *table : tables) {
            if (table->path.size() > prefix.size())
                preferred.append(table->path.at(prefix.size()));
        }
        preferred.removeDuplicates();
        preferred = SongDocument::orderedLyricKeys(preferred);
    } else if (prefix.size() == 2 && prefix.first() == QLatin1String("parts")) {
        preferred = { QStringLiteral("lyrics") };
    } else {
        return tables;
    }

    QList<const toml::Table *> result;
    QStringList children;
    for (const auto *table : tables) {
        if (table->path == prefix)
            result.append(table);
        else if (!children.contains(table->path.at(prefix.size())))
            children.append(table->path.at(prefix.size()));
    }
    std::stable_sort(children.begin(), children.end(), [&](const QString &a, const QString &b) {
        return fieldRank(preferred, a) < fieldRank(preferred, b);
    });
    for (const QString &child : children) {
        QStringList path = prefix;
        path.append(child);
        QList<const toml::Table *> group;
        for (const auto *table : tables) {
            if (table->path.size() >= path.size() && table->path.first(path.size()) == path)
                group.append(table);
        }
        result.append(orderedTables(doc, group, path));
    }
    return result;
}

/// Present each section's default text followed by its voice overrides, while
/// retaining complete subtrees (including array elements) and voice order.
QList<const toml::Table *> standardizedTables(const SongDocument &doc,
    const QList<const toml::Table *> &tables)
{
    QMap<QString, QList<const toml::Table *>> defaults;
    QMap<QString, QList<const toml::Table *>> overrides;
    QList<const toml::Table *> result;
    qsizetype lyricPosition = 0;
    QStringList keys;
    for (const auto *table : orderedTables(doc, tables)) {
        const auto &path = table->path;
        const bool global = path.first() == QLatin1String("lyrics");
        const bool part = path.size() >= 3 && path.first() == QLatin1String("parts")
            && path.at(2) == QLatin1String("lyrics");
        const qsizetype sectionDepth = global ? 2 : 4;
        bool section = (global || part) && path.size() >= sectionDepth;
        // Moving a section out of an array ancestor would change its owner.
        if (section) {
            for (const auto *ancestor : tables) {
                if (ancestor->isArrayElement && ancestor->path.size() < sectionDepth
                    && path.first(ancestor->path.size()) == ancestor->path) {
                    section = false;
                    break;
                }
            }
        }
        if (section) {
            const QString key = path.at(sectionDepth - 1);
            (global ? defaults : overrides)[key].append(table);
            if (!keys.contains(key))
                keys.append(key);
        } else {
            result.append(table);
            if (path.first() == QLatin1String("time_sig_changes")
                || path.first() == QLatin1String("parts") || global)
                lyricPosition = result.size();
        }
    }
    QList<const toml::Table *> lyrics;
    for (const QString &key : SongDocument::orderedLyricKeys(keys)) {
        lyrics.append(defaults.value(key));
        lyrics.append(overrides.value(key));
    }
    for (const auto *table : lyrics)
        result.insert(lyricPosition++, table);
    return result;
}

/// Insert beside the closest existing canonical predecessor. In a previously
/// shuffled file this still keeps related new fields together; the explicit
/// Standardize action handles moving already-authored fields.
qsizetype fieldAnchor(const toml::Document &source, const QList<toml::KeyValue> &pairs,
    const QStringList &order, const QString &key, qsizetype fallback)
{
    const int rank = fieldRank(order, key);
    for (int i = rank - 1; i >= 0; --i) {
        for (const auto &pair : pairs) {
            if (pair.key == QStringList { order.at(i) })
                return source.lineEnd(pair.span.end);
        }
    }
    for (int i = rank + 1; i < order.size(); ++i) {
        for (const auto &pair : pairs) {
            if (pair.key == QStringList { order.at(i) })
                return lineStartAfterBom(source, pair.span.begin);
        }
    }
    return fallback;
}

QByteArray insertionText(const SongDocument &doc, qsizetype at, QByteArray text)
{
    // Files without a final newline still need a separator before a new key.
    if (at > 0 && doc.originalBytes.at(at - 1) != '\n' && !text.startsWith('\n')
        && !(at == 3 && doc.originalBytes.startsWith("\xEF\xBB\xBF")))
        text.prepend('\n');
    return text;
}

qsizetype tableAnchor(const SongDocument &doc, const QStringList &path, bool array = false)
{
    toml::Table added;
    added.path = path;
    added.isArrayElement = array;
    QList<const toml::Table *> tables;
    for (const auto &table : doc.source.tables())
        tables.append(&table);
    tables.append(&added);
    const auto ordered = orderedTables(doc, tables);
    const qsizetype index = ordered.indexOf(&added);
    if (index > 0)
        return doc.source.lineEnd(ordered.at(index - 1)->span.end);
    if (!doc.source.tables().isEmpty())
        return lineStartAfterBom(doc.source, doc.source.tables().first().span.begin);
    return doc.originalBytes.size();
}

QStringList breaksToStrings(const QList<PhraseBreak> &breaks)
{
    QStringList out;
    out.reserve(breaks.size());
    for (const PhraseBreak &item : breaks)
        out.append(item.toString());
    return out;
}

/// Re-emit an array in the style it was originally written in, so a file that
/// used a one-per-line block keeps its block and one that used a single line
/// keeps its single line.
QByteArray emitStringArrayLike(const toml::Value &original, const QStringList &items)
{
    if (original.kind == toml::ValueKind::Array && original.multilineLayout)
        return toml::emitStringArrayBlock(items);
    return toml::emitStringArrayInline(items);
}

void bindString(Field<QString> &field, const toml::KeyValue *pair)
{
    if (pair && pair->value.kind == toml::ValueKind::String)
        field.bind(pair->value.string, pair->value.span);
}

void bindInt(Field<int> &field, const toml::KeyValue *pair)
{
    if (pair && pair->value.kind == toml::ValueKind::Integer)
        field.bind(static_cast<int>(pair->value.integer), pair->value.span);
}

void bindBool(Field<bool> &field, const toml::KeyValue *pair)
{
    if (pair && pair->value.kind == toml::ValueKind::Boolean)
        field.bind(pair->value.boolean, pair->value.span);
}

void bindStringList(Field<QStringList> &field, const toml::KeyValue *pair)
{
    if (pair && pair->value.kind == toml::ValueKind::Array)
        field.bind(pair->value.toStringList(), pair->value.span);
}

void bindBreaks(PhraseBreakField &field, const toml::KeyValue *pair)
{
    if (!pair)
        return;
    if (pair->value.kind != toml::ValueKind::Array) {
        field.parseError = QStringLiteral("expected an array of M:T strings");
        field.bind({}, pair->value.span);
        return;
    }
    QList<PhraseBreak> parsed;
    for (const auto &value : pair->value.items) {
        if (value.kind != toml::ValueKind::String)
            field.parseError = QStringLiteral("expected an M:T string");
        else if (auto brk = PhraseBreak::fromString(value.string))
            parsed.append(*brk);
        else
            field.parseError = QStringLiteral("invalid coordinate \"%1\"").arg(value.string);
    }
    field.bind(parsed, pair->value.span);
}

void bindIntList(Field<QList<int>> &field, const toml::KeyValue *pair)
{
    if (!pair || pair->value.kind != toml::ValueKind::Array)
        return;
    QList<int> values;
    for (const toml::Value &item : pair->value.items) {
        if (item.kind == toml::ValueKind::Integer)
            values.append(static_cast<int>(item.integer));
    }
    field.bind(values, pair->value.span);
}

} // namespace

QString PhraseBreak::toString() const
{
    return QStringLiteral("%1:%2").arg(measure).arg(tick);
}

std::optional<PhraseBreak> PhraseBreak::fromString(QStringView text)
{
    const qsizetype colon = text.indexOf(u':');
    if (colon < 0)
        return std::nullopt;
    bool okMeasure = false;
    bool okTick = false;
    const int measure = text.first(colon).toInt(&okMeasure);
    const int tick = text.sliced(colon + 1).toInt(&okTick);
    if (!okMeasure || !okTick)
        return std::nullopt;
    return PhraseBreak { measure, tick };
}

QStringList LyricSection::syllables() const
{
    QStringList out;
    const QStringList tokens = rawText.split(QRegularExpression(QStringLiteral("\\s+")),
        Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
        if (token == QLatin1String("--"))
            continue;
        out.append(token);
    }
    return out;
}

QStringList LyricSection::syllableTypes() const
{
    // Mirrors parse_lyrics: a syllable followed by `--` begins or continues a
    // word; otherwise it ends one or stands alone.
    QStringList types;
    const QStringList tokens = rawText.split(QRegularExpression(QStringLiteral("\\s+")),
        Qt::SkipEmptyParts);
    bool inWord = false;
    for (qsizetype i = 0; i < tokens.size(); ++i) {
        if (tokens.at(i) == QLatin1String("--"))
            continue;
        const bool hasNextHyphen
            = i + 1 < tokens.size() && tokens.at(i + 1) == QLatin1String("--");
        if (hasNextHyphen)
            types.append(inWord ? QStringLiteral("middle") : QStringLiteral("begin"));
        else
            types.append(inWord ? QStringLiteral("end") : QStringLiteral("single"));
        inWord = hasNextHyphen;
    }
    return types;
}

void Part::reparse()
{
    tokenIssues.clear();
    const QList<int> layout = stream.lineLayout();
    stream = NoteStream::parse(notes.valueOr(QString()), &tokenIssues);
    if (!layout.isEmpty() && stream.lineLayout().isEmpty())
        stream.setLineLayout(layout);
}

const Part *SongDocument::part(QStringView name) const
{
    for (const Part &item : parts) {
        if (item.name == name)
            return &item;
    }
    return nullptr;
}

Part *SongDocument::part(QStringView name)
{
    for (Part &item : parts) {
        if (item.name == name)
            return &item;
    }
    return nullptr;
}

Part &SongDocument::ensurePart(const QString &name)
{
    if (Part *existing = part(name))
        return *existing;
    Part added;
    added.name = name;
    added.tablePath = { QStringLiteral("parts"), name };
    added.isNew = true;
    parts.append(added);
    return parts.last();
}

QList<const Part *> SongDocument::partsInDisplayOrder() const
{
    QList<const Part *> out;
    out.reserve(parts.size());
    for (const Part &item : parts)
        out.append(&item);
    std::stable_sort(out.begin(), out.end(), [](const Part *a, const Part *b) {
        return voicing::less(*a, *b);
    });
    return out;
}

std::pair<int, int> SongDocument::timeSigForMeasure(int measureNumber) const
{
    const std::pair<int, int> fallback { timeSigNumerator.valueOr(4),
        timeSigDenominator.valueOr(4) };
    if (!timeSigChanges.present())
        return fallback;
    for (const TimeSigChange &change : *timeSigChanges) {
        const int begin = change.measure;
        const int end = change.measure + change.duration;
        if (measureNumber >= begin && measureNumber < end)
            return { change.numerator, change.denominator };
    }
    return fallback;
}

int SongDocument::expectedTicksForMeasure(int measureNumber) const
{
    const auto [num, den] = timeSigForMeasure(measureNumber);
    return ticks::forTimeSignature(num, den);
}

int SongDocument::measureCount() const
{
    int count = 0;
    for (const Part &item : parts)
        count = std::max<int>(count, static_cast<int>(item.stream.measureCount()));
    return count;
}

BreveSpan SongDocument::breveSpan(const Part &part, int measureIndex) const
{
    const auto &measures = part.stream.measures();
    const Measure &start = measures.at(measureIndex);
    const int bar = measureIndex + 1;
    if (start.isContinuation())
        return {1, bar, QStringLiteral("orphan continuation (=) requires a preceding pitched breve")};

    int bars = 1;
    while (measureIndex + bars < measures.size() && measures.at(measureIndex + bars).isContinuation())
        ++bars;
    if (bars == 1)
        return {};

    if (start.events.size() != 1)
        return {bars, bar, QStringLiteral("a spanning breve must be the only onset in its starting bar")};
    const Event &event = start.events.first();
    // Pitch normalizes the letter to uppercase. The importer checks each
    // written pitch starts with a lowercase a–g, including every chord member.
    const QString token = event.text();
    const QStringList pitches = event.kind == EventKind::Chord
        ? token.section(u'>', 0, 0).mid(1).simplified().split(u' ', Qt::SkipEmptyParts)
        : QStringList{token};
    if (event.duration.base != 0 || !event.isSounding() || event.pitches.isEmpty()
        || !std::all_of(pitches.cbegin(), pitches.cend(), [](const QString &p) {
            return !p.isEmpty() && p.front() >= u'a' && p.front() <= u'g';
        }))
        return {bars, bar, QStringLiteral("a continuation (=) requires a pitched breve or breve chord")};
    if (event.tuplet)
        return {bars, bar, QStringLiteral("a spanning breve cannot belong to an explicit tuplet")};

    const auto meter = timeSigForMeasure(bar);
    if (meter.second > 16 || !ticks::isSupportedTimeSignatureDenominator(meter.second))
        return {bars, bar, QStringLiteral("a spanning breve requires a meter denominator of 1, 2, 4, 8 or 16")};
    const int barTicks = ticks::forTimeSignature(meter.first, meter.second);
    if (barTicks <= 0 || qint64(bars) * barTicks != event.playedTicks())
        return {bars, bar, QStringLiteral("the breve and its %1 continuation bar(s) must fill %2 whole bars exactly")
                               .arg(bars - 1).arg(bars)};
    for (int m = bar + 1; m < bar + bars; ++m) {
        if (timeSigForMeasure(m) != meter || (timeSigChanges.present()
            && std::any_of(timeSigChanges->begin(), timeSigChanges->end(),
                [m](const TimeSigChange &change) { return change.measure == m; })))
            return {bars, m, QStringLiteral("a meter change cannot start or take effect on a continuation (=)")};
    }
    return {bars, 0, {}};
}

int SongDocument::sharedBreveBars(int measureIndex) const
{
    int bars = 0;
    for (const Part &item : parts) {
        if (measureIndex >= item.stream.measureCount())
            return 1;
        const BreveSpan span = breveSpan(item, measureIndex);
        if (span.bars == 1 || span.errorMeasure || (bars && bars != span.bars))
            return 1;
        bars = span.bars;
    }
    return std::max(1, bars);
}

PhraseBreak SongDocument::noteBoundary(const Part &item, int measureIndex, int tickInMeasure) const
{
    const BreveSpan span = breveSpan(item, measureIndex);
    if (span.bars > 1 && !span.errorMeasure
        && tickInMeasure == item.stream.measures().at(measureIndex).playedTicks())
        return {measureIndex + span.bars, ticks::toPhraseTicks(expectedTicksForMeasure(measureIndex + 1))};
    return {measureIndex + 1, ticks::toPhraseTicks(tickInMeasure)};
}

bool SongDocument::hasBreveContinuations() const
{
    return std::any_of(parts.cbegin(), parts.cend(), [](const Part &item) {
        return !item.stream.continuationBars().isEmpty();
    });
}

PhraseBreak SongDocument::phraseBreakCoordinate(PhraseBreak position) const
{
    if (position.tick == 0 && position.measure > 1 && position.measure <= measureCount()
        && hasBreveContinuations())
        return {position.measure - 1, ticks::toPhraseTicks(expectedTicksForMeasure(position.measure - 1))};
    return position;
}

QList<PhraseBreak> SongDocument::allPhraseBreaks() const
{
    QList<PhraseBreak> out = phraseBreaks.valueOr({});
    out.append(optionalPhraseBreaks.valueOr({}));
    out.append(nonBreakingPhraseBreaks.valueOr({}));
    std::sort(out.begin(), out.end());
    return out;
}

PhraseBreakLayout SongDocument::phraseBreakLayout() const
{
    // Keep this independent of allPhraseBreaks(): lyric analysis includes every
    // candidate and non-breaking boundary, regardless of the engraving threshold.
    QList<qint64> starts {0};
    for (int measure = 1; measure <= measureCount(); ++measure)
        starts.append(starts.last() + ticks::toPhraseTicks(expectedTicksForMeasure(measure)));
    const auto cumulative = [&](const PhraseBreak &brk) -> qint64 {
        const int index = std::max(0, brk.measure - 1);
        return (index < starts.size() ? starts.at(index) : starts.last()) + brk.tick;
    };

    // Discount pickup padding only while every voice is still in leading spacers.
    std::optional<qint64> leading;
    for (const Part &item : parts) {
        if (item.stream.measures().isEmpty())
            continue;
        qint64 count = 0;
        for (const Event &event : item.stream.measures().first().events) {
            if (!event.isSpacer())
                break;
            count += ticks::toPhraseTicks(event.duration.notatedTicks());
        }
        leading = leading ? std::min(*leading, count) : count;
    }
    const qint64 offset = leading.value_or(0);
    auto required = phraseBreaks.valueOr({});
    for (auto &brk : required)
        brk = phraseBreakCoordinate(brk);
    std::sort(required.begin(), required.end());
    qint64 capacity = starts.size() < 2 ? 256 : starts.at(std::min<qsizetype>(4, starts.size() - 1));
    if (!required.isEmpty()) {
        QList<qint64> lengths;
        qint64 previous = offset;
        for (const auto &brk : required) {
            const qint64 current = cumulative(brk);
            if (current > previous)
                lengths.append(current - previous);
            previous = current;
        }
        if (starts.last() > previous)
            lengths.append(starts.last() - previous);
        if (!lengths.isEmpty()) {
            std::sort(lengths.begin(), lengths.end());
            capacity = lengths.at(lengths.size() / 2);
        }
    }
    PhraseBreakLayout result;
    result.automaticThresholdTicks = capacity;
    if (optionalBreakThresholdTicks.present() && *optionalBreakThresholdTicks > 0)
        capacity = *optionalBreakThresholdTicks;
    result.thresholdTicks = capacity;
    auto candidates = required;
    for (const auto &brk : optionalPhraseBreaks.valueOr({}))
        candidates.append(phraseBreakCoordinate(brk));
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    qint64 lastTaken = offset;
    qint64 previousCandidate = offset;
    qint64 maximumGap = 0;
    for (const auto &brk : candidates) {
        const qint64 current = cumulative(brk);
        maximumGap = std::max(maximumGap, current - previousCandidate);
        previousCandidate = std::max(previousCandidate, current);
        if (required.contains(brk) || current - lastTaken >= capacity) {
            result.breaks.append(brk);
            lastTaken = current;
        }
    }
    if (!optionalPhraseBreaks.valueOr({}).isEmpty())
        result.maximumOptionalGapTicks = std::max(maximumGap, starts.last() - previousCandidate);
    return result;
}

QList<PhraseBreak> SongDocument::layoutPhraseBreaks() const
{
    return phraseBreakLayout().breaks;
}

QStringList SongDocument::verseKeys() const
{
    QStringList keys;
    for (auto it = lyrics.constBegin(); it != lyrics.constEnd(); ++it) {
        if (isVerseKey(it.key()))
            keys.append(it.key());
    }
    std::sort(keys.begin(), keys.end(),
        [](const QString &a, const QString &b) { return a.toInt() < b.toInt(); });
    return keys;
}

QList<int> SongDocument::effectiveDefaultVerses() const
{
    QList<int> all;
    const int count = std::max(0, verseCount.valueOr(0));
    all.reserve(count);
    for (int verse = 1; verse <= count; ++verse)
        all.append(verse);

    if (!defaultVerses.present())
        return all;

    QList<int> selected;
    for (const int verse : *defaultVerses) {
        if (verse >= 1 && verse <= count && !selected.contains(verse))
            selected.append(verse);
    }
    std::sort(selected.begin(), selected.end());
    return selected.isEmpty() ? all : selected;
}

bool SongDocument::isDefaultVerse(int verse) const
{
    // Absence means every verse even when verse_count and the lyric tables are
    // temporarily inconsistent in an in-progress edit.
    if (!defaultVerses.present())
        return true;
    return effectiveDefaultVerses().contains(verse);
}

QStringList SongDocument::sharedKeys() const
{
    QStringList keys;
    for (auto it = lyrics.constBegin(); it != lyrics.constEnd(); ++it) {
        if (isSharedKey(it.key()))
            keys.append(it.key());
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

bool SongDocument::usesSharedLyrics() const
{
    for (auto it = lyrics.constBegin(); it != lyrics.constEnd(); ++it) {
        if (isSharedKey(it.key()))
            return true;
    }
    for (const Part &item : parts) {
        for (auto it = item.lyrics.constBegin(); it != item.lyrics.constEnd(); ++it) {
            if (isSharedKey(it.key()))
                return true;
        }
    }
    return false;
}

bool SongDocument::effectiveConvergeVerses() const
{
    // Authoring with shared sections declares the print-once intent, so it
    // defaults the flag on; an explicit value still wins.
    return convergeVerses.present() ? *convergeVerses : usesSharedLyrics();
}

bool SongDocument::isDirty() const
{
    if (!removedTables.isEmpty())
        return true;
    const auto anyDirty = [](auto &&...fields) { return (fields.dirty() || ...); };
    if (anyDirty(title, subtitle, headnote, active, declaredLanguage, keySignature, timeSigNumerator,
            timeSigDenominator, tempoBpm, verseCount, defaultVerses, copyrights, commentary,
            convergeVerses, interleaveVerseLyrics, phraseBreaks, optionalPhraseBreaks, nonBreakingPhraseBreaks, nonBreakingFormatResets,
            optionalBreakThresholdTicks, timeSigChanges))
        return true;
    for (auto it = lyrics.constBegin(); it != lyrics.constEnd(); ++it) {
        if (it->dirty)
            return true;
    }
    for (const Part &item : parts) {
        if (item.isNew)
            return true;
        if (anyDirty(item.choralType, item.clef, item.staffNumber, item.notes, item.smallNotes,
                item.suppressVerses, item.suppressVersesWhen, item.spliceLyricsInto))
            return true;
        if (item.stream.anyDirty())
            return true;
        for (auto it = item.lyrics.constBegin(); it != item.lyrics.constEnd(); ++it) {
            if (it->dirty)
                return true;
        }
    }
    return false;
}

void SongDocument::markClean()
{
    removedTables.clear();
    const auto clean = [](auto &...fields) { (fields.markClean(), ...); };
    clean(title, subtitle, headnote, active, declaredLanguage, keySignature, timeSigNumerator,
        timeSigDenominator, tempoBpm, verseCount, defaultVerses, copyrights, commentary,
        convergeVerses, interleaveVerseLyrics, phraseBreaks, optionalPhraseBreaks, nonBreakingPhraseBreaks, nonBreakingFormatResets,
        optionalBreakThresholdTicks, timeSigChanges);
    for (auto it = lyrics.begin(); it != lyrics.end(); ++it)
        it->dirty = false;
    for (Part &item : parts) {
        clean(item.choralType, item.clef, item.staffNumber, item.notes, item.smallNotes, item.suppressVerses,
            item.suppressVersesWhen, item.spliceLyricsInto);
        item.isNew = false;
        for (auto it = item.lyrics.begin(); it != item.lyrics.end(); ++it)
            it->dirty = false;
        for (Measure &measure : item.stream.measures()) {
            for (Event &event : measure.events)
                event.dirty = false;
        }
    }
}

void SongDocument::removePartLyric(Part &part, const QString &key)
{
    const auto it = part.lyrics.constFind(key);
    if (it == part.lyrics.constEnd())
        return;
    if (it->tableSpan.isValid())
        removedTables.append(it->tableSpan);
    part.lyrics.remove(key);
}

void SongDocument::removeGlobalLyric(const QString &key)
{
    const auto it = lyrics.constFind(key);
    if (it == lyrics.constEnd())
        return;
    if (it->tableSpan.isValid())
        removedTables.append(it->tableSpan);
    lyrics.remove(key);
}

void SongDocument::setLyric(
    QMap<QString, LyricSection> &map, const QString &key, const QString &text)
{
    if (const auto existing = map.constFind(key);
        existing != map.constEnd() && existing->rawText == text)
        return;
    LyricSection &section = map[key];
    section.rawText = text;
    section.dirty = true;
}

QStringList SongDocument::orderedLyricKeys(const QStringList &keys)
{
    const auto rank = [](const QString &key) {
        if (isVerseKey(key))
            return 0;
        if (isChorusKey(key))
            return 1;
        if (isCodaKey(key))
            return 2;
        if (isSharedKey(key))
            return 3;
        return 4;
    };
    QStringList sorted = keys;
    std::stable_sort(sorted.begin(), sorted.end(), [&rank](const QString &a, const QString &b) {
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        if (isVerseKey(a) && isVerseKey(b))
            return a.toInt() < b.toInt();
        if (isSharedKey(a) && isSharedKey(b))
            return QStringView(a).sliced(1).toInt() < QStringView(b).sliced(1).toInt();
        return a < b;
    });
    return sorted;
}

bool SongDocument::isChorusKey(QStringView key)
{
    return key.compare(QLatin1String("chorus"), Qt::CaseInsensitive) == 0;
}

bool SongDocument::isCodaKey(QStringView key)
{
    return key.compare(QLatin1String("coda"), Qt::CaseInsensitive) == 0;
}

bool SongDocument::isSharedKey(QStringView key)
{
    if (key.size() < 2 || key.front() != u's')
        return false;
    for (qsizetype i = 1; i < key.size(); ++i) {
        if (!key.at(i).isDigit())
            return false;
    }
    return true;
}

bool SongDocument::isVerseKey(QStringView key)
{
    if (key.isEmpty())
        return false;
    for (const QChar c : key) {
        if (!c.isDigit())
            return false;
    }
    return true;
}

QString LoadError::formatted() const
{
    if (!message.isEmpty())
        return QStringLiteral("%1: %2").arg(path, message);
    return QStringLiteral("%1: %2").arg(path, parse.formatted());
}

namespace io {
namespace {

void loadLyricMap(QMap<QString, LyricSection> &target, const toml::Document &doc,
    const QStringList &prefix)
{
    for (const toml::Table *table : doc.tablesUnder(prefix)) {
        if (table->path.size() != prefix.size() + 1)
            continue;
        const QString key = table->path.last();
        if (const toml::KeyValue *text = table->find(QStringLiteral("text"));
            text && text->value.kind == toml::ValueKind::String) {
            LyricSection section;
            section.rawText = text->value.string;
            section.span = text->value.span;
            section.tableSpan = table->span;
            target.insert(key, section);
        }
    }
}

} // namespace

std::expected<SongDocument, LoadError> loadBytes(const QString &path, QByteArray bytes)
{
    auto parsed = toml::parse(bytes);
    if (!parsed) {
        LoadError err;
        err.path = path;
        err.parse = parsed.error();
        return std::unexpected(err);
    }

    SongDocument doc;
    doc.path = path;
    doc.originalBytes = bytes;
    doc.source = std::move(*parsed);

    const QFileInfo info(path);
    doc.workId = info.dir().dirName().toInt();
    const QString base = info.fileName();
    if (base.startsWith(QLatin1String("song_")) && base.endsWith(QLatin1String(".toml"))) {
        doc.isOverlay = true;
        doc.language = base.sliced(5, base.size() - 5 - 5);
    }

    const toml::Document &src = doc.source;
    bindString(doc.title, src.rootPair(QStringLiteral("title")));
    bindString(doc.subtitle, src.rootPair(QStringLiteral("subtitle")));
    if (const auto *headnote = src.rootPair(QStringLiteral("headnote"))) {
        if (headnote->value.kind != toml::ValueKind::String) {
            LoadError error;
            error.path = path;
            error.message = QStringLiteral("headnote must be a plain text string");
            return std::unexpected(error);
        }
        bindString(doc.headnote, headnote);
    }
    bindBool(doc.active, src.rootPair(QStringLiteral("active")));
    bindString(doc.declaredLanguage, src.rootPair(QStringLiteral("language")));
    bindString(doc.keySignature, src.rootPair(QStringLiteral("key_signature")));
    bindInt(doc.timeSigNumerator, src.rootPair(QStringLiteral("time_sig_numerator")));
    bindInt(doc.timeSigDenominator, src.rootPair(QStringLiteral("time_sig_denominator")));
    if (const auto *threshold = src.rootPair(QStringLiteral("optional_break_threshold_ticks"))) {
        if (threshold->value.kind != toml::ValueKind::Integer
            || threshold->value.integer < std::numeric_limits<int>::min()
            || threshold->value.integer > std::numeric_limits<int>::max()) {
            LoadError error;
            error.path = path;
            error.message = QStringLiteral("optional_break_threshold_ticks must be a positive "
                                           "32-bit integer (quarter note = 16 ticks)");
            return std::unexpected(error);
        }
        bindInt(doc.optionalBreakThresholdTicks, threshold);
    }
    bindInt(doc.tempoBpm, src.rootPair(QStringLiteral("tempo_bpm")));
    bindInt(doc.verseCount, src.rootPair(QStringLiteral("verse_count")));
    bindIntList(doc.defaultVerses, src.rootPair(QStringLiteral("default_verses")));
    bindStringList(doc.copyrights, src.rootPair(QStringLiteral("copyrights")));
    bindString(doc.commentary, src.rootPair(QStringLiteral("commentary")));
    bindBool(doc.convergeVerses, src.rootPair(QStringLiteral("converge_verses")));
    if (const auto *interleave = src.rootPair(QStringLiteral("interleave_verse_lyrics"))) {
        if (interleave->value.kind != toml::ValueKind::Boolean) {
            LoadError error;
            error.path = path;
            error.message = QStringLiteral("interleave_verse_lyrics must be a boolean (true or false)");
            return std::unexpected(error);
        }
        bindBool(doc.interleaveVerseLyrics, interleave);
    }
    bindBreaks(doc.phraseBreaks, src.rootPair(QStringLiteral("phrase_breaks")));
    bindBreaks(doc.optionalPhraseBreaks, src.rootPair(QStringLiteral("optional_phrase_breaks")));
    bindBreaks(
        doc.nonBreakingPhraseBreaks, src.rootPair(QStringLiteral("non_breaking_phrase_breaks")));

    if (const auto *resets = src.rootPair(QStringLiteral("non_breaking_format_resets"))) {
        QList<PhraseBreak> parsedResets;
        bool valid = resets->value.kind == toml::ValueKind::Array;
        for (const auto &value : resets->value.items) {
            const auto coordinate = value.kind == toml::ValueKind::String
                ? PhraseBreak::fromString(value.string) : std::nullopt;
            if (!coordinate || coordinate->measure < 1 || coordinate->tick < 0) {
                valid = false;
                break;
            }
            parsedResets.append(*coordinate);
        }
        if (!valid) {
            LoadError error;
            error.path = path;
            error.message = QStringLiteral("non_breaking_format_resets must be an array of M:T "
                                           "strings (measure >= 1, tick >= 0; quarter = 16)");
            return std::unexpected(error);
        }
        doc.nonBreakingFormatResets.bind(parsedResets, resets->value.span);
    }

    if (!doc.isOverlay)
        doc.language = doc.declaredLanguage.valueOr(QStringLiteral("en"));

    // time_sig_changes: an array of tables, edited as a block.
    const QList<const toml::Table *> changes
        = src.arrayTables({ QStringLiteral("time_sig_changes") });
    if (!changes.isEmpty()) {
        QList<TimeSigChange> parsedChanges;
        toml::Span span { changes.first()->span.begin, changes.last()->span.end };
        for (const toml::Table *table : changes) {
            TimeSigChange change;
            if (const auto *pair = table->find(QStringLiteral("measure")))
                change.measure = static_cast<int>(pair->value.integer);
            if (const auto *pair = table->find(QStringLiteral("numerator")))
                change.numerator = static_cast<int>(pair->value.integer);
            if (const auto *pair = table->find(QStringLiteral("denominator")))
                change.denominator = static_cast<int>(pair->value.integer);
            if (const auto *pair = table->find(QStringLiteral("duration")))
                change.duration = static_cast<int>(pair->value.integer);
            parsedChanges.append(change);
        }
        doc.timeSigChanges.bind(parsedChanges, span);
    }

    // Unknown root keys are preserved by span-splicing; record them for the
    // Problems panel so a format addition is visible rather than invisible.
    for (const toml::KeyValue &pair : src.rootPairs()) {
        const QString key = pair.joinedKey();
        if (!canonicalHeaderOrder().contains(key))
            doc.unknownKeys.append(key);
    }

    // Parts.
    for (const toml::Table *table : src.tablesUnder({ QStringLiteral("parts") })) {
        if (table->path.size() != 2)
            continue;
        Part part;
        part.name = table->path.at(1);
        part.tableSpan = table->span;
        part.tablePath = table->path;
        bindString(part.choralType, table->find(QStringLiteral("choral_type")));
        bindString(part.clef, table->find(QStringLiteral("clef")));
        bindInt(part.staffNumber, table->find(QStringLiteral("staff_number")));
        bindString(part.notes, table->find(QStringLiteral("notes")));
        if (const auto *pair = table->find(QStringLiteral("small_notes"))) {
            const auto &value = pair->value;
            SmallNotes runs;
            if (value.kind == toml::ValueKind::InlineTable) {
                for (qsizetype i = 0; i < value.items.size(); ++i) {
                    if (value.items.at(i).kind != toml::ValueKind::String)
                        break;
                    runs.insert(value.itemKeys.at(i), value.items.at(i).string);
                }
            }
            if (value.kind != toml::ValueKind::InlineTable || runs.size() != value.items.size())
                return std::unexpected(LoadError { path, {},
                    QStringLiteral("parts.%1.small_notes must be an inline table of unique "
                                   "measure:tick keys and note strings").arg(part.name) });
            part.smallNotes.bind(runs, value.span);
        }
        bindIntList(part.suppressVerses, table->find(QStringLiteral("suppress_verses")));
        bindStringList(
            part.suppressVersesWhen, table->find(QStringLiteral("suppress_verses_when")));
        bindString(part.spliceLyricsInto, table->find(QStringLiteral("splice_lyrics_into")));
        for (const toml::KeyValue &pair : table->pairs) {
            if (!knownPartKeys().contains(pair.joinedKey()))
                doc.unknownKeys.append(QStringLiteral("parts.%1.%2").arg(part.name,
                    pair.joinedKey()));
        }
        loadLyricMap(part.lyrics, src, { QStringLiteral("parts"), part.name,
                                           QStringLiteral("lyrics") });
        part.reparse();
        doc.parts.append(part);
    }

    loadLyricMap(doc.lyrics, src, { QStringLiteral("lyrics") });
    return doc;
}

std::expected<SongDocument, LoadError> load(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        LoadError err;
        err.path = path;
        err.message = file.errorString();
        return std::unexpected(err);
    }
    return loadBytes(path, file.readAll());
}

namespace {

/// Replace, insert, or delete one top-level key.
void spliceRootField(toml::Edit &edit, const SongDocument &doc, const QString &key,
    bool present, bool dirty, toml::Span span, const QByteArray &emitted)
{
    if (!dirty)
        return;
    if (present && span.isValid()) {
        edit.replace(span, emitted);
        return;
    }
    if (present) {
        const qsizetype anchor = doc.source.rootPairsEnd();
        const qsizetype at = fieldAnchor(doc.source, doc.source.rootPairs(),
            canonicalHeaderOrder(), key, anchor > 0 ? doc.source.lineEnd(anchor)
                : lineStartAfterBom(doc.source, 0));
        edit.insert(at, insertionText(doc, at, toml::emitKeySegment(key) + " = " + emitted + "\n"));
        return;
    }
    if (span.isValid()) {
        // Removing a key takes its whole line with it.
        const qsizetype from = doc.source.lineStart(span.begin);
        const qsizetype to = doc.source.lineEnd(span.end);
        edit.erase({ from, to });
    }
}

void splicePartField(toml::Edit &edit, const SongDocument &doc, const Part &part,
    const QString &key, bool present, bool dirty, toml::Span span, const QByteArray &emitted)
{
    if (!dirty)
        return;
    if (present && span.isValid()) {
        edit.replace(span, emitted);
        return;
    }
    if (present) {
        const toml::Table *table = doc.source.table(part.tablePath);
        const qsizetype at = table ? fieldAnchor(doc.source, table->pairs,
            canonicalPartOrder(), key, doc.source.lineEnd(table->span.end)) : doc.originalBytes.size();
        edit.insert(at, insertionText(doc, at, toml::emitKeySegment(key) + " = " + emitted + "\n"));
        return;
    }
    if (span.isValid()) {
        edit.erase({ doc.source.lineStart(span.begin), doc.source.lineEnd(span.end) });
    }
}

QByteArray emitSmallNotes(const SmallNotes &runs)
{
    if (runs.isEmpty())
        return "{}";
    QByteArrayList entries;
    for (auto it = runs.cbegin(); it != runs.cend(); ++it)
        entries.append(toml::emitBasicString(it.key()) + " = " + toml::emitBasicString(it.value()));
    return "{ " + entries.join(", ") + " }";
}

QByteArray emitPartTable(const Part &part)
{
    QByteArray out = "[parts." + toml::emitKeySegment(part.name) + "]\n";
    if (part.choralType.present())
        out += "choral_type = " + toml::emitBasicString(*part.choralType) + "\n";
    if (part.clef.present())
        out += "clef = " + toml::emitBasicString(*part.clef) + "\n";
    if (part.staffNumber.present())
        out += "staff_number = " + QByteArray::number(*part.staffNumber) + "\n";
    if (part.spliceLyricsInto.present())
        out += "splice_lyrics_into = " + toml::emitBasicString(*part.spliceLyricsInto) + "\n";
    if (part.suppressVerses.present())
        out += "suppress_verses = " + toml::emitIntArray(*part.suppressVerses) + "\n";
    if (part.suppressVersesWhen.present())
        out += "suppress_verses_when = " + toml::emitStringArrayInline(*part.suppressVersesWhen)
            + "\n";
    if (part.notes.present() || !part.stream.measures().isEmpty())
        out += "notes = " + toml::emitMultilineString(part.stream.toSource()) + "\n";
    if (part.smallNotes.present())
        out += "small_notes = " + emitSmallNotes(*part.smallNotes) + "\n";
    return out;
}

QByteArray emitLyricTable(const QStringList &path, const LyricSection &section)
{
    QByteArray header = "[";
    for (qsizetype i = 0; i < path.size(); ++i) {
        if (i > 0)
            header += ".";
        header += toml::emitKeySegment(path.at(i));
    }
    header += "]\n";
    return header + "text = " + toml::emitBasicString(section.rawText) + "\n";
}

/// New lyric tables belong with their siblings in numeric section order.
qsizetype lyricTableAnchor(const SongDocument &doc, const QStringList &path)
{
    return tableAnchor(doc, path);
}

QByteArray emitTimeSigChanges(const QList<TimeSigChange> &changes)
{
    QByteArray out;
    for (const TimeSigChange &change : changes) {
        out += "[[time_sig_changes]]\n";
        out += "measure = " + QByteArray::number(change.measure) + "\n";
        out += "numerator = " + QByteArray::number(change.numerator) + "\n";
        out += "denominator = " + QByteArray::number(change.denominator) + "\n";
        out += "duration = " + QByteArray::number(change.duration) + "\n";
    }
    if (out.endsWith("\n"))
        out.chop(1);
    return out;
}

} // namespace

QByteArray serialize(const SongDocument &doc)
{
    // A merged view mixes spans from two files; writing it would splice the
    // overlay's bytes at the base file's offsets. Refuse identically in Debug
    // and Release; an assertion here used to abort the Debug regression suite.
    if (doc.isMergedView)
        return doc.originalBytes;

    toml::Edit edit;

    const auto stringField = [&](const QString &key, const Field<QString> &field) {
        spliceRootField(edit, doc, key, field.present(), field.dirty(), field.span(),
            field.present() ? toml::emitBasicString(*field) : QByteArray());
    };
    const auto intField = [&](const QString &key, const Field<int> &field) {
        spliceRootField(edit, doc, key, field.present(), field.dirty(), field.span(),
            field.present() ? QByteArray::number(*field) : QByteArray());
    };
    const auto boolField = [&](const QString &key, const Field<bool> &field) {
        spliceRootField(edit, doc, key, field.present(), field.dirty(), field.span(),
            field.present() ? (*field ? QByteArray("true") : QByteArray("false")) : QByteArray());
    };
    const auto breaksField = [&](const QString &key, const Field<QList<PhraseBreak>> &field) {
        QByteArray emitted;
        if (field.present()) {
            const toml::KeyValue *original = doc.source.rootPair(key);
            const QStringList items = breaksToStrings(*field);
            emitted = original ? emitStringArrayLike(original->value, items)
                               : toml::emitStringArrayInline(items);
        }
        spliceRootField(edit, doc, key, field.present(), field.dirty(), field.span(), emitted);
    };

    stringField(QStringLiteral("title"), doc.title);
    stringField(QStringLiteral("subtitle"), doc.subtitle);
    stringField(QStringLiteral("headnote"), doc.headnote);
    stringField(QStringLiteral("language"), doc.declaredLanguage);
    boolField(QStringLiteral("active"), doc.active);
    if (doc.copyrights.dirty()) {
        const toml::KeyValue *original = doc.source.rootPair(QStringLiteral("copyrights"));
        const QByteArray emitted = !doc.copyrights.present() ? QByteArray()
            : original ? emitStringArrayLike(original->value, *doc.copyrights)
                       : toml::emitStringArrayBlock(*doc.copyrights);
        spliceRootField(edit, doc, QStringLiteral("copyrights"), doc.copyrights.present(),
            true, doc.copyrights.span(), emitted);
    }
    stringField(QStringLiteral("key_signature"), doc.keySignature);
    intField(QStringLiteral("time_sig_numerator"), doc.timeSigNumerator);
    intField(QStringLiteral("time_sig_denominator"), doc.timeSigDenominator);
    intField(QStringLiteral("tempo_bpm"), doc.tempoBpm);
    intField(QStringLiteral("verse_count"), doc.verseCount);
    if (doc.defaultVerses.dirty()) {
        spliceRootField(edit, doc, QStringLiteral("default_verses"),
            doc.defaultVerses.present(), true, doc.defaultVerses.span(),
            doc.defaultVerses.present() ? toml::emitIntArray(*doc.defaultVerses)
                                        : QByteArray());
    }
    breaksField(QStringLiteral("phrase_breaks"), doc.phraseBreaks);
    breaksField(QStringLiteral("optional_phrase_breaks"), doc.optionalPhraseBreaks);
    breaksField(QStringLiteral("non_breaking_phrase_breaks"), doc.nonBreakingPhraseBreaks);
    breaksField(QStringLiteral("non_breaking_format_resets"), doc.nonBreakingFormatResets);
    intField(QStringLiteral("optional_break_threshold_ticks"), doc.optionalBreakThresholdTicks);
    stringField(QStringLiteral("commentary"), doc.commentary);
    boolField(QStringLiteral("converge_verses"), doc.convergeVerses);
    boolField(QStringLiteral("interleave_verse_lyrics"), doc.interleaveVerseLyrics);

    if (doc.timeSigChanges.dirty()) {
        if (doc.timeSigChanges.present()) {
            if (doc.timeSigChanges.span().isValid()) {
                edit.replace(doc.timeSigChanges.span(), emitTimeSigChanges(*doc.timeSigChanges));
            } else {
                edit.insert(tableAnchor(doc, { QStringLiteral("time_sig_changes") }, true),
                    "\n" + emitTimeSigChanges(*doc.timeSigChanges) + "\n");
            }
        } else if (doc.timeSigChanges.span().isValid()) {
            qsizetype from = doc.source.lineStart(doc.timeSigChanges.span().begin);
            qsizetype to = doc.source.lineEnd(doc.timeSigChanges.span().end);
            if (to < doc.originalBytes.size() && doc.originalBytes.at(to) == '\n')
                ++to;
            else if (from >= 2 && doc.originalBytes.at(from - 1) == '\n'
                && doc.originalBytes.at(from - 2) == '\n')
                --from;
            edit.erase({ from, to });
        }
    }

    // Parts.
    for (const Part *orderedPart : doc.partsInDisplayOrder()) {
        const Part &part = *orderedPart;
        if (part.isNew) {
            QByteArray block = "\n" + emitPartTable(part);
            for (const QString &key : SongDocument::orderedLyricKeys(part.lyrics.keys()))
                block += "\n" + emitLyricTable(
                    { QStringLiteral("parts"), part.name, QStringLiteral("lyrics"), key },
                    part.lyrics.value(key));
            edit.insert(tableAnchor(doc, { QStringLiteral("parts"), part.name }), block);
            continue;
        }
        splicePartField(edit, doc, part, QStringLiteral("choral_type"), part.choralType.present(),
            part.choralType.dirty(), part.choralType.span(),
            part.choralType.present() ? toml::emitBasicString(*part.choralType) : QByteArray());
        splicePartField(edit, doc, part, QStringLiteral("clef"), part.clef.present(),
            part.clef.dirty(), part.clef.span(),
            part.clef.present() ? toml::emitBasicString(*part.clef) : QByteArray());
        splicePartField(edit, doc, part, QStringLiteral("staff_number"), part.staffNumber.present(),
            part.staffNumber.dirty(), part.staffNumber.span(),
            part.staffNumber.present() ? QByteArray::number(*part.staffNumber) : QByteArray());
        splicePartField(edit, doc, part, QStringLiteral("splice_lyrics_into"),
            part.spliceLyricsInto.present(), part.spliceLyricsInto.dirty(),
            part.spliceLyricsInto.span(),
            part.spliceLyricsInto.present() ? toml::emitBasicString(*part.spliceLyricsInto)
                                            : QByteArray());
        splicePartField(edit, doc, part, QStringLiteral("suppress_verses"),
            part.suppressVerses.present(), part.suppressVerses.dirty(),
            part.suppressVerses.span(),
            part.suppressVerses.present() ? toml::emitIntArray(*part.suppressVerses)
                                          : QByteArray());
        splicePartField(edit, doc, part, QStringLiteral("suppress_verses_when"),
            part.suppressVersesWhen.present(), part.suppressVersesWhen.dirty(),
            part.suppressVersesWhen.span(),
            part.suppressVersesWhen.present()
                ? toml::emitStringArrayInline(*part.suppressVersesWhen)
                : QByteArray());

        // Notation: rewrite the string body only when a token actually changed,
        // so an untouched part keeps its exact line layout and spacing.
        if (part.notes.dirty() || part.stream.anyDirty()) {
            const toml::Table *table = doc.source.table(part.tablePath);
            const toml::KeyValue *pair = table ? table->find(QStringLiteral("notes")) : nullptr;
            const QByteArray emitted = toml::emitMultilineString(part.stream.toSource());
            if (pair)
                edit.replace(pair->value.span, emitted);
            else if (table)
                splicePartField(edit, doc, part, QStringLiteral("notes"), true, true, {}, emitted);
        }

        if (part.smallNotes.dirty())
            splicePartField(edit, doc, part, QStringLiteral("small_notes"),
                part.smallNotes.present(), true, part.smallNotes.span(),
                part.smallNotes.present() ? emitSmallNotes(*part.smallNotes) : QByteArray());

        for (const QString &key : SongDocument::orderedLyricKeys(part.lyrics.keys())) {
            const auto it = part.lyrics.constFind(key);
            if (!it->dirty)
                continue;
            const QStringList path { QStringLiteral("parts"), part.name,
                QStringLiteral("lyrics"), it.key() };
            if (it->span.isValid())
                edit.replace(it->span, toml::emitBasicString(it->rawText));
            else
                edit.insert(lyricTableAnchor(doc, path), "\n" + emitLyricTable(path, *it));
        }
    }

    // Global lyrics.
    for (const QString &key : SongDocument::orderedLyricKeys(doc.lyrics.keys())) {
        const auto it = doc.lyrics.constFind(key);
        if (!it->dirty)
            continue;
        const QStringList path { QStringLiteral("lyrics"), it.key() };
        if (it->span.isValid())
            edit.replace(it->span, toml::emitBasicString(it->rawText));
        else {
            const qsizetype at = lyricTableAnchor(doc, path);
            edit.insert(at, insertionText(doc, at, emitLyricTable(path, *it) + "\n"));
        }
    }

    // Adjacent deleted tables share their separator. Merge them before taking
    // ownership of blank lines, or the final table's leading blank line can
    // overlap the preceding deletion and cause Edit::apply to skip it entirely.
    QList<toml::Span> removed;
    for (const toml::Span &span : doc.removedTables) {
        if (!span.isValid())
            continue;
        removed.append(span);
    }
    std::sort(removed.begin(), removed.end(), [](const toml::Span &a, const toml::Span &b) {
        return a.begin < b.begin;
    });
    QList<toml::Span> blocks;
    for (const toml::Span &span : removed) {
        if (!blocks.isEmpty()
            && (span.begin <= blocks.last().end
                || doc.source.textOf({ blocks.last().end, span.begin }).trimmed().isEmpty())) {
            blocks.last().end = std::max(blocks.last().end, span.end);
        } else {
            blocks.append(span);
        }
    }

    // Deleted tables go last (Edit sorts by position; ordering here decides ties).
    for (const toml::Span &span : blocks) {
        qsizetype from = doc.source.lineStart(span.begin);
        qsizetype to = doc.source.lineEnd(span.end);
        // A block owns one of the blank lines around it: the one after it, or —
        // when it is the last thing in the file and there is no "after" — the one
        // before. Without this, deleting a section leaves a widening gap where
        // it used to be, and adding a section then deleting it again would not
        // restore the file.
        if (to < doc.originalBytes.size() && doc.originalBytes.at(to) == '\n') {
            ++to;
        } else if (from >= 2 && doc.originalBytes.at(from - 1) == '\n'
            && doc.originalBytes.at(from - 2) == '\n') {
            --from;
        }
        edit.erase({ from, to });
    }

    return edit.apply(doc.originalBytes);
}

QByteArray serializeFresh(const SongDocument &doc)
{
    QByteArray out;
    const auto line = [&out](const QByteArray &text) { out += text + "\n"; };

    if (doc.title.present())
        line("title = " + toml::emitBasicString(*doc.title));
    if (doc.subtitle.present())
        line("subtitle = " + toml::emitBasicString(*doc.subtitle));
    if (doc.headnote.present())
        line("headnote = " + toml::emitBasicString(*doc.headnote));
    if (doc.declaredLanguage.present())
        line("language = " + toml::emitBasicString(*doc.declaredLanguage));
    if (doc.active.present())
        line(QByteArray("active = ") + (*doc.active ? "true" : "false"));
    if (doc.copyrights.present())
        line("copyrights = " + toml::emitStringArrayBlock(*doc.copyrights));
    if (doc.keySignature.present())
        line("key_signature = " + toml::emitBasicString(*doc.keySignature));
    if (doc.timeSigNumerator.present())
        line("time_sig_numerator = " + QByteArray::number(*doc.timeSigNumerator));
    if (doc.timeSigDenominator.present())
        line("time_sig_denominator = " + QByteArray::number(*doc.timeSigDenominator));
    if (doc.tempoBpm.present())
        line("tempo_bpm = " + QByteArray::number(*doc.tempoBpm));
    if (doc.verseCount.present())
        line("verse_count = " + QByteArray::number(*doc.verseCount));
    if (doc.defaultVerses.present())
        line("default_verses = " + toml::emitIntArray(*doc.defaultVerses));
    if (doc.phraseBreaks.present())
        line("phrase_breaks = "
            + toml::emitStringArrayInline(breaksToStrings(*doc.phraseBreaks)));
    if (doc.optionalPhraseBreaks.present())
        line("optional_phrase_breaks = "
            + toml::emitStringArrayInline(breaksToStrings(*doc.optionalPhraseBreaks)));
    if (doc.nonBreakingPhraseBreaks.present())
        line("non_breaking_phrase_breaks = "
            + toml::emitStringArrayInline(breaksToStrings(*doc.nonBreakingPhraseBreaks)));
    if (doc.nonBreakingFormatResets.present())
        line("non_breaking_format_resets = "
            + toml::emitStringArrayInline(breaksToStrings(*doc.nonBreakingFormatResets)));
    if (doc.optionalBreakThresholdTicks.present())
        line("optional_break_threshold_ticks = " + QByteArray::number(*doc.optionalBreakThresholdTicks));
    if (doc.commentary.present())
        line("commentary = " + toml::emitBasicString(*doc.commentary));
    if (doc.convergeVerses.present())
        line(QByteArray("converge_verses = ") + (*doc.convergeVerses ? "true" : "false"));
    if (doc.interleaveVerseLyrics.present())
        line(QByteArray("interleave_verse_lyrics = ") + (*doc.interleaveVerseLyrics ? "true" : "false"));

    if (doc.timeSigChanges.present() && !doc.timeSigChanges->isEmpty()) {
        out += "\n";
        out += emitTimeSigChanges(*doc.timeSigChanges) + "\n";
    }

    for (const Part *part : doc.partsInDisplayOrder()) {
        out += "\n";
        out += emitPartTable(*part);
        for (const QString &key : SongDocument::orderedLyricKeys(part->lyrics.keys())) {
            out += "\n";
            out += emitLyricTable(
                { QStringLiteral("parts"), part->name, QStringLiteral("lyrics"), key },
                part->lyrics.value(key));
        }
    }

    const auto emitLyric = [&](const QString &key) {
        const auto it = doc.lyrics.constFind(key);
        if (it == doc.lyrics.constEnd())
            return;
        out += "\n";
        out += emitLyricTable({ QStringLiteral("lyrics"), key }, *it);
    };
    for (const QString &key : SongDocument::orderedLyricKeys(doc.lyrics.keys()))
        emitLyric(key);

    return out;
}

std::expected<QByteArray, LoadError> standardize(const SongDocument &doc)
{
    QByteArray bytes = serialize(doc);
    if (doc.isMergedView)
        return bytes;
    auto current = loadBytes(doc.path, bytes);
    if (!current)
        return std::unexpected(current.error());
    toml::Edit removeEmpty;
    const auto omit = [&](const toml::KeyValue *pair) {
        const qsizetype begin = lineStartAfterBom(current->source, pair->span.begin);
        const qsizetype end = current->source.lineEnd(pair->value.span.end);
        // Keep an inline comment as a standalone comment when removing the field.
        const QByteArray comment = bytes.sliced(pair->value.span.end,
            end - pair->value.span.end).trimmed();
        removeEmpty.replace({ begin, end }, comment.isEmpty() ? QByteArray()
            : comment + (bytes.contains("\r\n") ? "\r\n" : "\n"));
    };
    if (current->subtitle.present() && current->subtitle->isEmpty())
        omit(current->source.rootPair(QStringLiteral("subtitle")));
    if (!current->isOverlay && current->headnote.present() && current->headnote->trimmed().isEmpty())
        omit(current->source.rootPair(QStringLiteral("headnote")));
    if (!removeEmpty.isEmpty()) {
        bytes = removeEmpty.apply(bytes);
        current = loadBytes(doc.path, bytes);
        if (!current)
            return std::unexpected(current.error());
    }
    const auto &source = current->source;
    if (source.rootPairs().isEmpty() && source.tables().isEmpty())
        return bytes;
    const QByteArray newline = bytes.contains("\r\n") ? QByteArray("\r\n") : QByteArray("\n");
    const auto withoutLeadingBlanks = [](QByteArray text) {
        while (!text.isEmpty()) {
            const qsizetype end = text.indexOf('\n');
            if (end < 0)
                return text.trimmed().isEmpty() ? QByteArray() : text;
            if (!text.first(end).trimmed().isEmpty())
                break;
            text.remove(0, end + 1);
        }
        return text;
    };
    qsizetype cursor = lineStartAfterBom(source, source.rootPairs().isEmpty()
        ? source.tables().first().headerSpan.begin : source.rootPairs().first().span.begin);
    QByteArray out = bytes.first(cursor); // File preamble, including a possible BOM.
    const auto take = [&](toml::Span span) {
        const qsizetype begin = lineStartAfterBom(source, span.begin);
        const qsizetype end = source.lineEnd(span.end);
        QByteArray block = withoutLeadingBlanks(bytes.sliced(cursor, begin - cursor))
            + bytes.sliced(begin, end - begin);
        cursor = end;
        if (!block.endsWith('\n'))
            block += newline;
        return block;
    };
    const auto pairs = [&](const QList<toml::KeyValue> &entries, const QStringList &order) {
        struct Block { QString key; QByteArray text; };
        QList<Block> blocks;
        for (const auto &pair : entries)
            blocks.append({ pair.key.size() == 1 ? pair.key.front() : QString(), take(pair.span) });
        std::stable_sort(blocks.begin(), blocks.end(), [&](const Block &a, const Block &b) {
            return fieldRank(order, a.key) < fieldRank(order, b.key);
        });
        QByteArray text;
        for (const auto &block : blocks)
            text += block.text;
        return text;
    };
    out += pairs(source.rootPairs(), canonicalHeaderOrder());
    QMap<const toml::Table *, QByteArray> blocks;
    QList<const toml::Table *> tables;
    for (const auto &table : source.tables()) {
        QByteArray block = take(table.headerSpan);
        QStringList order;
        if (!table.isArrayElement && table.path.size() == 2
            && table.path.first() == QLatin1String("parts"))
            order = canonicalPartOrder();
        else if (table.isArrayElement && table.path == QStringList { QStringLiteral("time_sig_changes") })
            order = { QStringLiteral("measure"), QStringLiteral("numerator"),
                QStringLiteral("denominator"), QStringLiteral("duration") };
        else if (table.path.first() == QLatin1String("lyrics")
            || (table.path.size() >= 3 && table.path.first() == QLatin1String("parts")
                && table.path.at(2) == QLatin1String("lyrics")))
            order = { QStringLiteral("text") };
        block += pairs(table.pairs, order);
        blocks.insert(&table, block);
        tables.append(&table);
    }
    for (const auto *table : standardizedTables(*current, tables)) {
        if (!out.isEmpty() && !out.endsWith(newline + newline) && out != QByteArray("\xEF\xBB\xBF"))
            out += newline;
        out += blocks.value(table);
    }
    const QByteArray footer = withoutLeadingBlanks(bytes.sliced(cursor));
    if (!footer.isEmpty()) {
        out += newline + footer;
        if (!out.endsWith('\n'))
            out += newline;
    }
    return out;
}

std::expected<void, QString> writeAtomically(const QString &path, const QByteArray &bytes)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return std::unexpected(file.errorString());
    if (file.write(bytes) != bytes.size())
        return std::unexpected(file.errorString());
    if (!file.commit())
        return std::unexpected(file.errorString());
    return {};
}

} // namespace io

void materialiseOverlayLyrics(
    SongDocument &overlay, const SongDocument &merged, const QString &partName)
{
    if (!overlay.isOverlay)
        return;
    const QMap<QString, LyricSection> *inherited = nullptr;
    QMap<QString, LyricSection> *target = nullptr;
    if (partName.isEmpty()) {
        inherited = &merged.lyrics;
        target = &overlay.lyrics;
    } else {
        const Part *from = merged.part(partName);
        if (!from)
            return;
        Part *to = &overlay.ensurePart(partName);
        inherited = &from->lyrics;
        target = &to->lyrics;
    }
    if (!target->isEmpty())
        return;
    for (auto it = inherited->constBegin(); it != inherited->constEnd(); ++it)
        SongDocument::setLyric(*target, it.key(), it->rawText);
}

void materialiseOverlayNotes(
    SongDocument &overlay, const SongDocument &merged, const QString &partName)
{
    const Part *from = merged.part(partName);
    if (!overlay.isOverlay || !from)
        return;
    Part &to = overlay.ensurePart(partName);
    if (to.notes.present() && !to.notes->trimmed().isEmpty())
        return;
    // The following structured edit dirties the stream. Bind, rather than set,
    // so Session doesn't reparse the old text over that edited stream.
    to.notes.bind(from->stream.toSource(), to.notes.span());
    to.stream = from->stream;
}

SongDocument mergeOverlay(const SongDocument &base, const SongDocument &overlay)
{
    SongDocument merged = overlay;
    merged.isMergedView = true;
    merged.parts.clear();

    const auto inheritString = [](Field<QString> &target, const Field<QString> &from) {
        if (!target.present() && from.present())
            target.bind(*from, {});
    };
    const auto inheritInt = [](Field<int> &target, const Field<int> &from) {
        if (!target.present() && from.present())
            target.bind(*from, {});
    };
    const auto inheritBool = [](Field<bool> &target, const Field<bool> &from) {
        if (!target.present() && from.present())
            target.bind(*from, {});
    };

    // An empty overlay title inherits rather than blanking the song.
    if (!merged.title.present() || merged.title->trimmed().isEmpty())
        merged.title = base.title;
    inheritString(merged.subtitle, base.subtitle);
    inheritString(merged.headnote, base.headnote);
    inheritString(merged.keySignature, base.keySignature);
    inheritString(merged.commentary, base.commentary);
    inheritInt(merged.timeSigNumerator, base.timeSigNumerator);
    inheritInt(merged.timeSigDenominator, base.timeSigDenominator);
    inheritInt(merged.tempoBpm, base.tempoBpm);
    inheritInt(merged.optionalBreakThresholdTicks, base.optionalBreakThresholdTicks);
    inheritInt(merged.verseCount, base.verseCount);
    if (!merged.defaultVerses.present() && base.defaultVerses.present())
        merged.defaultVerses.bind(*base.defaultVerses, {});
    inheritBool(merged.active, base.active);
    inheritBool(merged.convergeVerses, base.convergeVerses);
    inheritBool(merged.interleaveVerseLyrics, base.interleaveVerseLyrics);
    if (!merged.copyrights.present() && base.copyrights.present())
        merged.copyrights.bind(*base.copyrights, {});
    const auto inheritBreaks = [](PhraseBreakField &target, const PhraseBreakField &from) {
        if (!target.present()) {
            target.parseError = from.dirty() ? QString() : from.parseError;
            if (from.present())
                target.bind(*from, {});
        }
    };
    inheritBreaks(merged.phraseBreaks, base.phraseBreaks);
    inheritBreaks(merged.optionalPhraseBreaks, base.optionalPhraseBreaks);
    inheritBreaks(merged.nonBreakingPhraseBreaks, base.nonBreakingPhraseBreaks);
    inheritBreaks(merged.nonBreakingFormatResets, base.nonBreakingFormatResets);
    if (!merged.timeSigChanges.present() && base.timeSigChanges.present())
        merged.timeSigChanges.bind(*base.timeSigChanges, {});

    // Parts merge field-wise; a part the overlay never mentions is inherited whole.
    for (const Part &basePart : base.parts) {
        const Part *overlayPart = overlay.part(basePart.name);
        if (!overlayPart) {
            Part inherited = basePart;
            inherited.inheritedFromBase = true;
            inherited.notesInherited = true;
            merged.parts.append(inherited);
            continue;
        }
        Part result = *overlayPart;
        const auto takeString = [](Field<QString> &target, const Field<QString> &fallback) {
            if (!target.present() && fallback.present())
                target.bind(*fallback, {});
        };
        takeString(result.choralType, basePart.choralType);
        takeString(result.clef, basePart.clef);
        takeString(result.spliceLyricsInto, basePart.spliceLyricsInto);
        if (!result.staffNumber.present() && basePart.staffNumber.present())
            result.staffNumber.bind(*basePart.staffNumber, {});
        if (!result.suppressVerses.present() && basePart.suppressVerses.present())
            result.suppressVerses.bind(*basePart.suppressVerses, {});
        if (!result.suppressVersesWhen.present() && basePart.suppressVersesWhen.present())
            result.suppressVersesWhen.bind(*basePart.suppressVersesWhen, {});
        if (!result.smallNotes.present() && basePart.smallNotes.present())
            result.smallNotes.bind(*basePart.smallNotes, {});
        // A blank or absent `notes` inherits the base notation.
        if (!result.notes.present() || result.notes->trimmed().isEmpty()) {
            result.notes = basePart.notes;
            result.stream = basePart.stream;
            result.tokenIssues = basePart.tokenIssues;
            result.notesInherited = true;
        }
        // Defining any per-part lyric entry replaces that part's whole map.
        if (result.lyrics.isEmpty())
            result.lyrics = basePart.lyrics;
        result.inheritedFromBase = true;
        merged.parts.append(result);
    }
    for (const Part &overlayPart : overlay.parts) {
        if (!base.part(overlayPart.name))
            merged.parts.append(overlayPart);
    }

    // Lyric maps replace wholesale on purpose: a per-verse merge would let a
    // translation supply verses 1-2 and silently inherit the base's 3-4.
    if (merged.lyrics.isEmpty())
        merged.lyrics = base.lyrics;

    return merged;
}

} // namespace ope
