// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com

#include "ScoreView.h"

#include "Glyphs.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace ope::ui {
namespace {

constexpr qreal CueScale = 0.72;
constexpr qreal StaffGapSpaces = 8.0;      ///< vertical gap between staves
constexpr qreal SystemGapSpaces = 5.0;
constexpr qreal LyricRowSpaces = 2.2;
constexpr qreal RulerSpaces = 5.5;
constexpr qreal RightMarginSpaces = 2.0;
constexpr qreal TopMarginSpaces = 3.0;

QColor colorText() { return QColor(0x1a, 0x1a, 0x1a); }
QColor colorStaff() { return QColor(0x44, 0x44, 0x44); }
QColor colorSpacer() { return QColor(0x99, 0x99, 0x99); }
QColor colorSelection() { return QColor(0x1f, 0x6f, 0xeb); }
QColor colorSelectionFill() { return QColor(0x1f, 0x6f, 0xeb, 42); }
QColor colorPlayback() { return QColor(0x18, 0x94, 0x4e); }
QColor colorProblem() { return QColor(0xd1, 0x24, 0x2f); }
QColor colorInherited() { return QColor(0x88, 0x88, 0x88); }

QFont tempoFont(QFont font, qreal space, const TempoMark *mark)
{
    const bool step = mark && mark->kind == TempoMark::Kind::Step;
    font.setItalic(!step);
    font.setBold(step);
    font.setPointSizeF(space * 1.3);
    return font;
}

qreal tempoHeight(const Event &event)
{
    return event.fermata ? 3.6 : 1.6;
}

qreal sectionHeight(const Event &event)
{
    return event.tempoSpanner.isEmpty() ? 2.6 : tempoHeight(event) + 2.2;
}

int flagCountFor(int base)
{
    switch (base) {
    case 8: return 1;
    case 16: return 2;
    case 32: return 3;
    case 64: return 4;
    default: return 0;
    }
}

} // namespace

ScoreView::ScoreView(Session *session, QWidget *parent)
    : QAbstractScrollArea(parent), m_session(session)
{
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    viewport()->setAutoFillBackground(true);
    QPalette palette = viewport()->palette();
    palette.setColor(QPalette::Window, Qt::white);
    viewport()->setPalette(palette);

    connect(session, &Session::documentChanged, this, &ScoreView::relayout);
    connect(session, &Session::selectionChanged, this, [this] { viewport()->update(); });
}

void ScoreView::setPhrasedLayout(bool phrased)
{
    m_phrased = phrased;
    relayout();
}

void ScoreView::setActiveVerse(int verse)
{
    const int wanted = std::max(1, verse);
    if (wanted == m_verse)
        return;
    m_verse = wanted;
    // Which verse is showing changes both the row count and how wide the
    // measures have to be to fit its syllables, so this is a relayout.
    relayout();
}

void ScoreView::setShowAllVerses(bool all)
{
    if (all == m_allVerses)
        return;
    m_allVerses = all;
    relayout();
}

bool ScoreView::showsSection(const AttachedSection &section) const
{
    return m_allVerses || section.isChorus || section.isCoda || section.verseNumber == m_verse;
}

QFont ScoreView::lyricFont() const
{
    QFont f = font();
    f.setPointSizeF(m_staffSpace * 1.45);
    f.setItalic(false);
    f.setBold(false);
    return f;
}

MeasureGrid ScoreView::buildGrid(int measureIndex) const
{
    const SongDocument &doc = m_session->effectiveDocument();
    const qreal space = m_staffSpace;
    const QFontMetricsF metrics(lyricFont());
    const qreal syllableGap = 0.8 * space;

    // 1. Every tick at which any voice starts a note, plus the barline.
    QSet<int> tickSet { 0 };
    QHash<int, qreal> tempoWidth;
    QSet<int> recitationTicks;
    int measureTicks = 0;
    bool hasBreve = false;
    for (const Part &part : doc.parts) {
        if (measureIndex >= part.stream.measureCount())
            continue;
        const Measure &measure = part.stream.measures().at(measureIndex);
        int tick = 0;
        for (const Event &event : measure.events) {
            hasBreve |= event.duration.base == 0;
            if (event.lyricSyllableCount > 1)
                recitationTicks.insert(tick);
            tickSet.insert(tick);
            if (!event.tempoSpanner.isEmpty()) {
                const TempoMark *mark = tempoMark(event.tempoSpanner);
                const QFontMetricsF tempoMetrics(tempoFont(font(), space, mark));
                const qreal width = tempoMetrics.horizontalAdvance(mark ? mark->label : event.tempoSpanner);
                tempoWidth[tick] = std::max(tempoWidth.value(tick), width);
            }
            tick = ticks::addClamped(tick, event.playedTicks());
        }
        measureTicks = std::max(measureTicks, tick);
    }
    if (measureTicks <= 0)
        measureTicks = std::max(1, doc.expectedTicksForMeasure(measureIndex + 1));

    // 2. The widest syllable landing on each of those ticks, over shown verses.
    QHash<int, qreal> syllableWidth;
    for (const Part &part : doc.parts) {
        const PartAlignment &alignment = m_session->alignment(part.name);
        for (int slot = 0; slot < alignment.lyricSlots.size(); ++slot) {
            const Slot &position = alignment.lyricSlots.at(slot);
            if (position.measureIndex != measureIndex)
                continue;
            qreal widest = 0;
            for (const AttachedSection &section : alignment.sections) {
                if (!showsSection(section))
                    continue;
                const QString syllable = alignment.syllableAt(section, slot);
                if (!syllable.isEmpty())
                    widest = std::max(widest, metrics.horizontalAdvance(syllable));
            }
            if (widest > 0) {
                qreal &stored = syllableWidth[position.tickInMeasure];
                stored = std::max(stored, widest);
            }
        }
    }

    MeasureGrid grid;
    grid.hasRecitation = !recitationTicks.isEmpty();
    if (hasBreve)
        grid.leftPadding = 1.5;
    // A cue shares the rhythmic grid, but cannot create a new ruler target.
    // Reserve a separate notehead column when voices coincide on one staff.
    const auto mainTicks = tickSet;
    QMap<QPair<int, int>, int> voicesAtTick;
    QHash<int, qreal> extraWidth;
    for (auto it = m_smallNotes.cbegin(); it != m_smallNotes.cend(); ++it) {
        const int partIndex = it.key();
        const auto staff = doc.parts.at(partIndex).staffNumber.opt();
        for (const auto &run : it.value()) {
            if (run.measure != measureIndex + 1)
                continue;
            for (const auto &event : run.notes.events) {
                const int tick = run.startTick + event.tickInMeasure;
                qreal shift = tickSet.contains(tick) ? 2.5 * space : 0;
                if (staff)
                    shift += 2.2 * space * voicesAtTick[{*staff, tick}]++;
                grid.cueShifts.insert({partIndex, tick}, shift);
                extraWidth[tick] = std::max(extraWidth.value(tick), shift);
            }
        }
    }
    for (auto it = extraWidth.cbegin(); it != extraWidth.cend(); ++it)
        tickSet.insert(it.key());
    grid.ticks = QList<int>(tickSet.constBegin(), tickSet.constEnd());
    std::sort(grid.ticks.begin(), grid.ticks.end());
    while (!grid.ticks.isEmpty() && grid.ticks.last() >= measureTicks)
        grid.ticks.removeLast();
    if (grid.ticks.isEmpty())
        grid.ticks.append(0);

    grid.mainTicks = grid.ticks;
    if (!grid.cueShifts.isEmpty())
        grid.mainTicks.removeIf([&](int tick) { return !mainTicks.contains(tick); });

    qreal offset = 0;
    for (qsizetype i = 0; i < grid.ticks.size(); ++i) {
        grid.offsets.append(offset);
        const int next = i + 1 < grid.ticks.size() ? grid.ticks.at(i + 1) : measureTicks;
        const int duration = std::max(1, next - grid.ticks.at(i));
        // Longer notes get more room, but sublinearly — the engraver's rule, and
        // the reason a whole note is not sixteen times the width of a sixteenth.
        const qreal quarters = duration / static_cast<qreal>(ticks::Quarter);
        const qreal natural = space * (2.0 + 2.6 * std::pow(quarters, 0.55));
        const qreal words = syllableWidth.value(grid.ticks.at(i), 0.0) + syllableGap
            + (recitationTicks.contains(grid.ticks.at(i)) ? syllableWidth.value(next, 0.0) / 2 : 0);
        const qreal tempo = tempoWidth.value(grid.ticks.at(i), 0.0) + syllableGap;
        offset += std::max({natural + extraWidth.value(grid.ticks.at(i)), words, tempo});
    }
    grid.total = std::max<qreal>(offset, space);
    return grid;
}

qreal MeasureGrid::offsetAt(int tick) const
{
    if (ticks.isEmpty())
        return 0;
    for (qsizetype i = ticks.size() - 1; i >= 0; --i) {
        if (ticks.at(i) <= tick)
            return offsets.at(i);
    }
    return offsets.first();
}

qreal ScoreView::xForTick(const MeasureBox &box, int tick) const
{
    const qreal usable = std::max<qreal>(1.0, box.width - (box.grid.leftPadding + 0.5) * m_staffSpace);
    return box.x + box.grid.leftPadding * m_staffSpace + box.grid.offsetAt(tick) * usable / box.grid.total;
}

void ScoreView::setPlaybackTick(int tick)
{
    m_playbackTick = tick;
    viewport()->update();
}

void ScoreView::clearPlaybackTick()
{
    m_playbackTick = -1;
    viewport()->update();
}

void ScoreView::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    relayout();
}

void ScoreView::relayout()
{
    m_systems.clear();
    m_boxes.clear();
    m_measureToSystem.clear();
    m_smallNotes.clear();

    if (!m_session->isOpen()) {
        viewport()->update();
        return;
    }

    const SongDocument &doc = m_session->effectiveDocument();
    const qreal space = m_staffSpace;
    QFont labelFont = font();
    labelFont.setPointSizeF(space * 1.05);
    const QFontMetricsF labels(labelFont);
    qreal labelWidth = 0;
    for (const Part &part : doc.parts)
        labelWidth = std::max(labelWidth, labels.horizontalAdvance(voicing::label(part)));
    m_leftMargin = std::clamp(labelWidth + 7 * space, 12 * space, 26 * space);
    const qreal available = std::max<qreal>(180.0,
        viewport()->width() - m_leftMargin - RightMarginSpaces * space);

    QList<StaffBox> staffTemplate;
    m_visibleParts.clear();
    for (const auto &group : voicing::staves(doc)) {
        StaffBox staff;
        static_cast<voicing::Staff &>(staff) = group;
        m_visibleParts.append(group.partIndices);
        staffTemplate.append(staff);
    }

    for (int i = 0; i < doc.parts.size(); ++i) {
        for (const auto &run : smallNoteRuns(doc, doc.parts.at(i))) {
            if (run.error.isEmpty())
                m_smallNotes[i].append(run);
        }
    }
    const int measureCount = doc.measureCount();
    if (measureCount == 0) {
        viewport()->update();
        return;
    }

    // Measure widths follow their tick content, so a 4/4 bar of sixteenths gets
    // the room it needs and a whole-note bar does not waste any.
    QList<MeasureBox> blocks;
    for (int m = 0; m < measureCount;) {
        MeasureBox box;
        const int bars = doc.sharedBreveBars(m);
        box.index = m;
        box.lastIndex = m + bars - 1;
        box.grid = buildGrid(m);
        const qreal natural = box.grid.total + (box.grid.leftPadding + 0.5) * space;
        box.width = box.grid.hasRecitation || !box.grid.cueShifts.isEmpty()
            ? natural : std::min(available, natural);
        box.expectedTicks = doc.expectedTicksForMeasure(m + 1) * bars;
        box.actualTicks = box.expectedTicks;
        for (const Part &part : doc.parts) {
            if (m < part.stream.measureCount()) {
                const int actual = part.stream.measures().at(m).playedTicks();
                if (actual != box.expectedTicks) {
                    box.ticksMatch = false;
                    box.actualTicks = actual;
                }
            }
        }
        blocks.append(box);
        m += bars;
    }

    // Break systems at phrase breaks when asked, otherwise fill the width.
    QList<int> breakAfterMeasure;
    if (m_phrased) {
        for (const PhraseBreak &brk : doc.layoutPhraseBreaks()) {
            const int expected = doc.expectedTicksForMeasure(brk.measure);
            if (static_cast<qint64>(brk.tick) * ticks::PerPhraseTick >= expected)
                breakAfterMeasure.append(brk.measure - 1);
        }
        std::sort(breakAfterMeasure.begin(), breakAfterMeasure.end());
    }

    qreal y = TopMarginSpaces * space;
    int nextBlock = 0;
    while (nextBlock < blocks.size()) {
        SystemBox system;
        const int firstBlock = nextBlock;
        const int first = blocks.at(firstBlock).index;
        system.firstMeasure = first;
        system.top = y;

        qreal used = 0;
        while (nextBlock < blocks.size()) {
            const MeasureBox &box = blocks.at(nextBlock);
            if (nextBlock > firstBlock && used + box.width > available)
                break;
            used += box.width;
            ++nextBlock;
            if (breakAfterMeasure.contains(box.lastIndex))
                break;
        }
        const int last = blocks.at(nextBlock - 1).lastIndex;
        system.lastMeasure = last;

        // Stretch the system to the full width unless it is the last one.
        const bool stretch = last + 1 < measureCount;
        const qreal scale = (stretch && used > 0) ? std::max<qreal>(1.0, available / used) : 1.0;
        qreal x = m_leftMargin;
        for (int b = firstBlock; b < nextBlock; ++b) {
            MeasureBox box = blocks.at(b);
            box.x = x;
            box.width *= scale;
            x += box.width;
            system.measures.append(box);
            for (int m = box.index; m <= box.lastIndex; ++m)
                m_measureToSystem.insert(m, static_cast<int>(m_systems.size()));
        }

        // Interleaved lyrics share a block between the first two staves, as in
        // the sheet score. Additional staves retain their own lyric blocks.
        // The ordinary editing layout keeps each staff's lyrics below it.
        const bool interleave = doc.interleaveVerseLyrics.valueOr(false);
        qreal staffY = y;
        for (int staffIndex = 0; staffIndex < staffTemplate.size(); ++staffIndex) {
            StaffBox staff = staffTemplate.at(staffIndex);
            qreal bottom = 4 * space;
            qreal above = 0;
            if (staff.clef) {
                const auto directions = voicing::stems(doc, staff.partIndices);
                for (int voice = 0; voice < staff.partIndices.size(); ++voice) {
                    const int index = staff.partIndices.at(voice);
                    const Part &part = doc.parts.at(index);
                    for (const auto &run : m_smallNotes.value(index)) {
                        if (run.measure - 1 < first || run.measure - 1 > last)
                            continue;
                        for (const auto &note : run.notes.events) {
                            if (note.isRest())
                                continue;
                            const qreal position = staffPositionFor(note.pitches.first(), *staff.clef);
                            above = std::max(above, (position - 4 + 5 * CueScale) * space);
                            bottom = std::max(bottom, (4 - position + 5 * CueScale) * space);
                        }
                    }
                    for (int m = first; m <= last && m < part.stream.measureCount(); ++m) {
                        for (const Event &event : part.stream.measures().at(m).events) {
                            if (!event.tempoSpanner.isEmpty()) {
                                const qreal height = event.chorusStart || event.codaStart
                                    ? sectionHeight(event) : tempoHeight(event);
                                above = std::max(above, (height + 2.0) * space);
                            }
                            for (const Pitch &pitch : event.pitches) {
                                const qreal position = staffPositionFor(pitch, *staff.clef);
                                const bool up = directions.at(voice) == voicing::Stem::Up
                                    || (directions.at(voice) == voicing::Stem::Free && position < 2);
                                above = std::max(above,
                                    (position - 4 + (up && event.duration.base >= 2 ? 3.8 : 0.8)) * space);
                                bottom = std::max(bottom,
                                    (4 - position + 3.5) * space);
                            }
                        }
                    }
                }
            }
            // The usual top/system margins cover three spaces above a staff.
            // Reserve more for high notes and stacked tempo/section markings.
            staff.top = staffY + std::max<qreal>(0, above - TopMarginSpaces * space);
            staff.lyricTop = staff.top + bottom + 2 * space;
            QList<QList<int>> lyricGroups { staff.partIndices };
            if (interleave && staffTemplate.size() > 1) {
                if (staffIndex == 0) {
                    lyricGroups.append(staffTemplate.at(1).partIndices);
                } else if (staffIndex == 1) {
                    lyricGroups.clear();
                }
            }
            for (const QList<int> &lyricParts : lyricGroups) {
                // Preserve the editing view's existing stream deduplication
                // within each staff before changing the surviving rows' order.
                QList<QStringList> seen;
                for (int index : lyricParts) {
                    const PartAlignment &alignment = m_session->alignment(doc.parts.at(index).name);
                    QStringList signature;
                    QList<LyricRow> partRows;
                    for (int sectionIndex = 0; sectionIndex < alignment.sections.size(); ++sectionIndex) {
                        const AttachedSection &section = alignment.sections.at(sectionIndex);
                        if (!showsSection(section))
                            continue;
                        partRows.append({ index, sectionIndex });
                        signature.append(section.key);
                        for (int slot = section.slotOffset;
                             slot < section.slotOffset + section.syllables.size()
                             && slot < alignment.lyricSlots.size(); ++slot) {
                            const Slot &position = alignment.lyricSlots.at(slot);
                            if (position.measureIndex >= first && position.measureIndex <= last)
                                signature.append(QStringLiteral("%1:%2").arg(position.tick)
                                    .arg(alignment.syllableAt(section, slot)));
                        }
                    }
                    if (!partRows.isEmpty() && !seen.contains(signature)) {
                        seen.append(signature);
                        staff.lyricRows.append(partRows);
                    }
                }
            }
            if (interleave) {
                const auto rank = [&](const LyricRow &row) {
                    const auto &section = m_session->alignment(doc.parts.at(row.partIndex).name)
                                              .sections.at(row.sectionIndex);
                    return std::pair(section.isChorus || section.isCoda, section.verseNumber);
                };
                std::stable_sort(staff.lyricRows.begin(), staff.lyricRows.end(),
                    [&](const LyricRow &a, const LyricRow &b) {
                        if (rank(a) != rank(b))
                            return rank(a) < rank(b);
                        return voicing::less(doc.parts.at(a.partIndex), doc.parts.at(b.partIndex));
                    });
            }
            const qsizetype rows = staff.lyricRows.size();
            system.staves.append(staff);
            staffY = rows > 0 ? staff.lyricTop + rows * LyricRowSpaces * space + 3 * space
                             : staff.top + std::max(StaffGapSpaces * space, bottom + 3 * space);
        }
        system.rulerTop = staffY;
        staffY += RulerSpaces * space;

        system.height = staffY - y;
        y = staffY + SystemGapSpaces * space;
        m_systems.append(system);
    }

    m_contentHeight = y;
    m_contentWidth = viewport()->width();
    for (const SystemBox &system : m_systems) {
        if (!system.measures.isEmpty()) {
            const auto &last = system.measures.last();
            m_contentWidth = std::max(m_contentWidth, last.x + last.width + RightMarginSpaces * space);
        }
    }
    horizontalScrollBar()->setRange(0, std::max(0, qCeil(m_contentWidth) - viewport()->width()));
    horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setSingleStep(static_cast<int>(space * 4));
    verticalScrollBar()->setRange(0, std::max<int>(0,
        static_cast<int>(m_contentHeight) - viewport()->height()));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(static_cast<int>(space * 4));
    viewport()->update();
}

qreal ScoreView::staffPositionFor(const Pitch &pitch, const clefs::Clef &clef) const
{
    // Half a staff space per diatonic step, measured up from the bottom line.
    return (pitch.diatonic() - clef.bottomLineDiatonic) * 0.5;
}

void ScoreView::paintEvent(QPaintEvent *)
{
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(viewport()->rect(), Qt::white);

    if (!m_session->isOpen()) {
        painter.setPen(QColor(0x88, 0x88, 0x88));
        painter.drawText(viewport()->rect(), Qt::AlignCenter,
            tr("No song open.\nPick one from the Songs list on the left."));
        return;
    }

    painter.translate(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
    m_boxes.clear();

    for (const SystemBox &system : m_systems) {
        const qreal viewTop = verticalScrollBar()->value();
        if (system.top + system.height < viewTop
            || system.top > viewTop + viewport()->height())
            continue;
        paintSystem(painter, system);
    }
}

void ScoreView::paintSystem(QPainter &painter, const SystemBox &system)
{
    paintMeasureProblems(painter, system);
    for (const StaffBox &staff : system.staves) {
        painter.save();
        paintStaff(painter, system, staff);
        painter.restore();
    }
    // All note positions must exist before lyrics anchored above another
    // staff can follow that staff's own voice and rhythm.
    for (const StaffBox &staff : system.staves)
        paintLyrics(painter, system, staff);
    paintPhraseRuler(painter, system);
}

void ScoreView::paintStaff(QPainter &painter, const SystemBox &system, const StaffBox &staff)
{
    const SongDocument &doc = m_session->effectiveDocument();
    const qreal space = m_staffSpace;
    const qreal left = system.measures.isEmpty() ? 0 : system.measures.first().x;
    const qreal right = system.measures.isEmpty()
        ? 0
        : system.measures.last().x + system.measures.last().width;

    painter.setPen(QPen(colorStaff(), 1.0));
    for (int line = 0; line < 5; ++line) {
        const qreal y = staff.top + line * space;
        painter.drawLine(QPointF(left, y), QPointF(right, y));
    }

    // Barlines.
    for (const MeasureBox &measure : system.measures) {
        painter.drawLine(QPointF(measure.x, staff.top),
            QPointF(measure.x, staff.top + 4 * space));
    }
    painter.drawLine(QPointF(right, staff.top), QPointF(right, staff.top + 4 * space));

    // Unsupported/conflicting metadata has no plausible treble fallback.
    if (!staff.clef) {
        painter.setPen(colorProblem());
        painter.fillRect(QRectF(left, staff.top, right - left, 4 * space), QColor(255, 240, 240));
        painter.drawText(QRectF(left + space, staff.top, right - left - 2 * space, 4 * space),
            Qt::AlignVCenter | Qt::TextWordWrap, tr("Cannot place notes: %1. Edit the part in Inspector or Source.").arg(staff.problem));
    } else {
        painter.save();
        painter.setBrush(colorText());
        painter.setPen(Qt::NoPen);
        painter.translate(left - 4 * space, staff.top + (5 - staff.clef->line) * space);
        painter.scale(space, space);
        switch (staff.clef->sign) {
        case clefs::Sign::G: painter.drawPath(glyphs::trebleClef()); break;
        case clefs::Sign::F: painter.drawPath(glyphs::bassClef()); break;
        case clefs::Sign::C: painter.drawPath(glyphs::cClef()); break;
        }
        painter.restore();
        if (staff.clef->octaveChange == -1) {
            QFont octaveFont = painter.font();
            octaveFont.setPointSizeF(space * 1.2);
            painter.setFont(octaveFont);
            painter.setPen(colorText());
            painter.drawText(QPointF(left - 3.8 * space, staff.top + 6.2 * space), QStringLiteral("8"));
        }
    }

    QFont labelFont = painter.font();
    labelFont.setPointSizeF(space * 1.05);
    painter.setFont(labelFont);
    const QFontMetricsF metrics(labelFont);
    painter.setPen(QColor(0x77, 0x77, 0x77));
    for (int i = 0; i < staff.partIndices.size(); ++i) {
        const QString label = voicing::label(doc.parts.at(staff.partIndices.at(i)));
        painter.drawText(QPointF(2, staff.top + (1.2 + i * 1.5) * space),
            metrics.elidedText(label, Qt::ElideRight, left - 6 * space));
    }

    if (staff.clef) {
        const auto directions = voicing::stems(doc, staff.partIndices);
        for (int i = 0; i < staff.partIndices.size(); ++i)
            paintPart(painter, system, staff, staff.partIndices.at(i),
                directions.at(i) == voicing::Stem::Up, directions.at(i) == voicing::Stem::Down);
        for (int index : staff.partIndices) {
            const auto *role = voicing::role(doc.parts.at(index).choralType.valueOr({}));
            const bool down = role && role->stem == voicing::Stem::Down;
            for (const auto &run : m_smallNotes.value(index)) {
                if (run.measure - 1 >= system.firstMeasure && run.measure - 1 <= system.lastMeasure)
                    paintPart(painter, system, staff, index, !down, down, &run);
            }
        }
    }
}

void ScoreView::paintPart(QPainter &painter, const SystemBox &system, const StaffBox &staff,
    int partIndex, bool forceStemUp, bool forceStemDown, const SmallRun *cue)
{
    const SongDocument &doc = m_session->effectiveDocument();
    const Part &part = doc.parts.at(partIndex);
    // Shrink the glyphs and stems only. Pitch still uses the full staff spacing.
    const qreal space = cue ? CueScale * m_staffSpace : m_staffSpace;
    const qreal middle = staff.top + 2 * m_staffSpace;
    const auto pitchY = [&](qreal position) { return staff.top + (4 - position) * m_staffSpace; };
    const Selection selection = m_session->selection();
    const bool ghosted = part.inheritedFromBase && part.notesInherited && doc.isOverlay;

    const QColor normalInk = cue ? QColor(0x00, 0x72, 0x70)
                                 : ghosted ? colorInherited() : colorText();

    struct Placed {
        const Event *event = nullptr;
        QPointF head;
        bool stemUp = true;
        int measureIndex = 0;
        int eventIndex = 0;
    };
    QList<Placed> placed;

    for (const MeasureBox &measureBox : system.measures) {
        if ((cue && measureBox.index != cue->measure - 1)
            || measureBox.index >= part.stream.measureCount())
            continue;
        const Measure &measure = cue ? cue->notes : part.stream.measures().at(measureBox.index);
        if (measure.events.isEmpty())
            continue;

        // Events sit on the measure's shared spacing grid, so voices line up
        // vertically and every syllable has room.
        int tick = cue ? cue->startTick : 0;
        bool inBeam = false;
        for (int e = 0; e < measure.events.size(); ++e) {
            const Event &event = measure.events.at(e);
            const qreal x = xForTick(measureBox, tick)
                + (cue ? measureBox.grid.cueShifts.value({partIndex, tick}) : 0);
            tick = ticks::addClamped(tick, event.playedTicks());

            const bool selected = !cue && selection.partIndex == partIndex
                && selection.measureIndex == measureBox.index && selection.eventIndex == e;

            QColor ink = normalInk;
            if (selected)
                ink = colorSelection();
            if (m_playbackTick >= 0) {
                // Highlight what is sounding right now.
                const int absolute = event.tickInMeasure;
                Q_UNUSED(absolute);
            }

            if (!event.tempoSpanner.isEmpty()) {
                const TempoMark *mark = tempoMark(event.tempoSpanner);
                painter.save();
                painter.setFont(tempoFont(font(), space, mark));
                painter.setPen(ink);
                painter.drawText(QPointF(x - 0.5 * space, staff.top - tempoHeight(event) * space),
                    mark ? mark->label : event.tempoSpanner);
                painter.restore();
            }

            if (event.isRest() || event.isSpacer()) {
                if (selected) {
                    painter.save();
                    painter.setPen(QPen(colorSelection(), 1.5));
                    painter.setBrush(colorSelectionFill());
                    painter.drawEllipse(QPointF(x, middle),
                        1.35 * space, 1.35 * space);
                    painter.restore();
                }
                painter.save();
                painter.setPen(Qt::NoPen);
                painter.setBrush(event.isSpacer() ? colorSpacer() : ink);
                painter.translate(x, middle);
                painter.scale(space, space);
                if (event.isSpacer()) {
                    // Spacers are invisible in print; here they are drawn faintly
                    // so pickup padding is not a mystery.
                    QPainterPath outline = glyphs::rest(event.duration.base);
                    painter.setBrush(Qt::NoBrush);
                    painter.setPen(QPen(colorSpacer(), 0.09, Qt::DotLine));
                    painter.drawPath(outline);
                } else {
                    painter.drawPath(glyphs::rest(event.duration.base));
                }
                painter.restore();
                if (event.duration.dots > 0) {
                    painter.setBrush(ink);
                    painter.setPen(Qt::NoPen);
                    for (int d = 0; d < event.duration.dots; ++d)
                        painter.drawEllipse(
                            QPointF(x + (0.9 + d * 0.4) * space, middle - 0.5 * space),
                            0.13 * space, 0.13 * space);
                }
                EventBox box;
                box.partIndex = partIndex;
                box.measureIndex = measureBox.index;
                box.eventIndex = cue ? cue->anchorIndex : e;
                if (cue)
                    box.smallNoteKey = cue->key;
                box.rect = QRectF(x - space, middle - 2 * space, 2 * space, 4 * space);
                box.head = QPointF(x, middle);
                m_boxes.append(box);
                continue;
            }

            // Pitched: draw every notehead of the chord, stem from the primary.
            // Invalid empty chords are reported by the validator but must
            // remain safe to display while the author fixes the source.
            const qreal primaryPosition = event.pitches.isEmpty()
                ? 0.0
                : staffPositionFor(event.pitches.first(), *staff.clef);
            const bool stemUp = forceStemUp ? true
                : forceStemDown              ? false
                                             : primaryPosition < 2.0;
            const QString keySignature = doc.keySignature.valueOr(QStringLiteral("C"));
            for (int p = 0; p < event.pitches.size(); ++p) {
                const Pitch &pitch = event.pitches.at(p);
                const qreal position = staffPositionFor(pitch, *staff.clef);
                const qreal y = pitchY(position);

                if (selected) {
                    painter.save();
                    painter.setPen(QPen(colorSelection(), 1.5));
                    painter.setBrush(colorSelectionFill());
                    painter.drawEllipse(QPointF(x, y), 1.35 * space, 1.35 * space);
                    painter.restore();
                }

                // Ledger lines.
                painter.setPen(QPen(colorStaff(), 1.0));
                for (qreal ledger = 5; ledger <= position; ledger += 1.0)
                    painter.drawLine(QPointF(x - 0.95 * space, pitchY(ledger)),
                        QPointF(x + 0.95 * space, pitchY(ledger)));
                for (qreal ledger = -1; ledger >= position; ledger -= 1.0)
                    painter.drawLine(QPointF(x - 0.95 * space, pitchY(ledger)),
                        QPointF(x + 0.95 * space, pitchY(ledger)));

                if (pitch.alter != 0) {
                    painter.save();
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(ink);
                    painter.translate(x - (event.duration.base == 0 ? 2.0 : 1.5) * space, y);
                    painter.scale(space, space);
                    painter.drawPath(pitch.alter == 1 ? glyphs::sharp()
                            : pitch.alter == -1      ? glyphs::flat()
                            : pitch.alter == 2       ? glyphs::doubleSharp()
                                                     : glyphs::doubleFlat());
                    painter.restore();
                }

                painter.save();
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink);
                painter.translate(x, y);
                painter.scale(space, space);
                const glyphs::AikenShape shape
                    = glyphs::aikenShapeForPitch(pitch.step, keySignature);
                painter.drawPath(event.duration.base == 0
                    ? glyphs::aikenBreveNotehead(shape, stemUp)
                    : glyphs::aikenNotehead(shape, event.duration.base >= 4, stemUp));
                painter.restore();

                for (int d = 0; d < event.duration.dots; ++d) {
                    painter.setBrush(ink);
                    painter.setPen(Qt::NoPen);
                    painter.drawEllipse(QPointF(x + ((event.duration.base == 0 ? 1.5 : 0.95) + d * 0.4) * space, y - 0.1 * space),
                        0.13 * space, 0.13 * space);
                }
            }

            const qreal headY = pitchY(primaryPosition);
            if (event.duration.base >= 2) {
                const qreal stemX = x + (stemUp ? 0.62 : -0.62) * space;
                const qreal stemEnd = headY + (stemUp ? -3.3 : 3.3) * space;
                painter.setPen(QPen(ink, std::max(1.0, space * 0.13)));
                painter.drawLine(QPointF(stemX, headY), QPointF(stemX, stemEnd));

                // Flags, but only where no beam covers this note: the exporter
                // runs \autoBeamOff, so a beam exists only where [ ] says so.
                const int flags = flagCountFor(event.duration.base);
                const bool beamed = event.beamStart || event.beamEnd || (cue && inBeam);
                inBeam = (inBeam || event.beamStart) && !event.beamEnd;
                if (flags > 0 && !beamed) {
                    painter.save();
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(ink);
                    painter.translate(stemX, stemEnd);
                    painter.scale(space, space);
                    painter.drawPath(glyphs::flag(flags, stemUp));
                    painter.restore();
                }
            }

            if (event.fermata) {
                painter.save();
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink);
                painter.translate(x, staff.top - 1.2 * space);
                painter.scale(space, space);
                painter.drawPath(glyphs::fermata(true));
                painter.restore();
            }
            if (event.staccato) {
                painter.setBrush(ink);
                painter.setPen(Qt::NoPen);
                painter.drawEllipse(QPointF(x, headY + (stemUp ? 1.1 : -1.1) * space),
                    0.14 * space, 0.14 * space);
            }
            if (event.accent || event.marcato) {
                const qreal direction = stemUp ? 1.0 : -1.0;
                const qreal articulationY
                    = headY + direction * (event.staccato ? 1.85 : 1.35) * space;
                QPainterPath articulation;
                if (event.marcato) {
                    articulation.moveTo(x - 0.42 * space,
                        articulationY + direction * 0.28 * space);
                    articulation.lineTo(x, articulationY - direction * 0.28 * space);
                    articulation.lineTo(x + 0.42 * space,
                        articulationY + direction * 0.28 * space);
                } else {
                    articulation.moveTo(x - 0.48 * space,
                        articulationY - direction * 0.25 * space);
                    articulation.lineTo(x + 0.48 * space, articulationY);
                    articulation.lineTo(x - 0.48 * space,
                        articulationY + direction * 0.25 * space);
                }
                painter.setBrush(Qt::NoBrush);
                painter.setPen(QPen(ink, std::max(1.0, space * 0.16), Qt::SolidLine,
                    Qt::RoundCap, Qt::RoundJoin));
                painter.drawPath(articulation);
            }
            if (!event.dynamic.isEmpty()) {
                QFont font = painter.font();
                font.setItalic(true);
                font.setBold(true);
                font.setPointSizeF(space * 1.4);
                painter.setFont(font);
                painter.setPen(ink);
                painter.drawText(QPointF(x - 0.5 * space, staff.top + 6.6 * space),
                    event.dynamic);
            }
            if (event.chorusStart || event.codaStart) {
                QFont font = painter.font();
                font.setBold(true);
                font.setPointSizeF(space * 1.1);
                painter.setFont(font);
                painter.setPen(colorPlayback());
                painter.drawText(QPointF(x - 0.4 * space, staff.top - sectionHeight(event) * space),
                    event.chorusStart ? QStringLiteral("@c") : QStringLiteral("@e"));
            }

            placed.append(Placed { &event, QPointF(x, headY), stemUp, measureBox.index, e });

            EventBox box;
            box.partIndex = partIndex;
            box.measureIndex = measureBox.index;
            box.eventIndex = cue ? cue->anchorIndex : e;
            if (cue)
                box.smallNoteKey = cue->key;
            const qreal headWidth = event.duration.base == 0 ? 1.3 * space : space;
            box.rect = QRectF(x - headWidth, headY - space, 2 * headWidth, 2 * space);
            box.head = QPointF(x, headY);
            box.stemUp = stemUp;
            if (event.duration.base >= 2) {
                box.stem = QLineF(QPointF(x + (stemUp ? 0.62 : -0.62) * space, headY),
                    QPointF(x + (stemUp ? 0.62 : -0.62) * space,
                        headY + (stemUp ? -3.3 : 3.3) * space));
                box.rect = box.rect.united(QRectF(box.stem.p1(), box.stem.p2()).normalized());
            }
            m_boxes.append(box);

        }
    }

    // Beams, ties, and slurs drawn over the placed notes of this system.
    painter.setPen(Qt::NoPen);
    const QColor ink = normalInk;
    for (int i = 0; i < placed.size(); ++i) {
        const Placed &from = placed.at(i);
        const bool beamAsSlur = cue && from.event->beamStart && from.event->duration.base < 8;
        if (from.event->beamStart && !beamAsSlur) {
            for (int j = i + 1; j < placed.size(); ++j) {
                const Placed &to = placed.at(j);
                const Placed &left = cue ? placed.at(j - 1) : from;
                const auto stemTip = [space](const Placed &note) {
                    return note.head + QPointF(0.62, -3.3) * (note.stemUp ? space : -space);
                };
                const QLineF beam(stemTip(left), stemTip(to));
                const auto drawBeam = [&](QPointF start, QPointF end) {
                    const QPointF thickness(0, (left.stemUp ? 0.45 : -0.45) * space);
                    QPainterPath path;
                    path.moveTo(start);
                    path.lineTo(end);
                    path.lineTo(end + thickness);
                    path.lineTo(start + thickness);
                    path.closeSubpath();
                    painter.fillPath(path, ink);
                };
                drawBeam(beam.p1(), beam.p2());
                if (cue) {
                    // A sixteenth needs a second beam, or a short hook if
                    // neither neighbour is another sixteenth.
                    const bool a = left.event->duration.base == 16;
                    const bool b = to.event->duration.base == 16;
                    const bool hookRight = a && !b
                        && (j == i + 1 || placed.at(j - 2).event->duration.base != 16);
                    const bool hookLeft = b && !a && to.event->beamEnd;
                    if ((a && b) || hookRight || hookLeft) {
                        const QPointF offset(0, (left.stemUp ? 0.8 : -0.8) * space);
                        drawBeam(beam.pointAt(hookLeft ? 0.7 : 0) + offset,
                            beam.pointAt(hookRight ? 0.3 : 1) + offset);
                    }
                }
                if (to.event->beamEnd)
                    break;
            }
        }
        const bool slurLike = beamAsSlur || from.event->slurStart || from.event->dashedSlurStart;
        if (slurLike) {
            for (int j = i + 1; j < placed.size(); ++j) {
                const Placed &to = placed.at(j);
                const bool ends = beamAsSlur ? to.event->beamEnd
                    : from.event->slurStart ? to.event->slurEnd : to.event->dashedSlurEnd;
                if (!ends && j + 1 < placed.size())
                    continue;
                QPainterPath curve;
                if (cue) {
                    // Keep the slur outside the run even when a middle note
                    // rises higher (or falls lower) than both ends.
                    const qreal sign = from.stemUp ? -1.0 : 1.0;
                    qreal outer = sign * from.head.y();
                    for (int k = i + 1; k <= j; ++k)
                        outer = std::max(outer, sign * placed.at(k).head.y());
                    const auto endpoint = [&](const QPointF &head) {
                        return sign * (std::max(sign * head.y(), outer - 2 * space) + 3.8 * space);
                    };
                    const qreal edge = sign * (outer + 5.6 * space);
                    const qreal inset = (to.head.x() - from.head.x()) / 5;
                    curve.moveTo(from.head.x(), endpoint(from.head));
                    curve.cubicTo(from.head.x() + inset, edge, to.head.x() - inset, edge,
                        to.head.x(), endpoint(to.head));
                } else {
                    curve.moveTo(from.head.x(), from.head.y() - space);
                    curve.quadTo((from.head.x() + to.head.x()) / 2,
                        std::min(from.head.y(), to.head.y()) - 2 * space,
                        to.head.x(), to.head.y() - space);
                }
                QPen pen(ink, std::max(1.0, space * 0.11));
                if (from.event->dashedSlurStart)
                    pen.setStyle(Qt::DashLine);
                painter.setPen(pen);
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(curve);
                break;
            }
        }
        if (from.event->tie && i + 1 < placed.size()) {
            const Placed &to = placed.at(i + 1);
            QPainterPath curve;
            curve.moveTo(from.head.x() + 0.6 * space, from.head.y() + 0.9 * space);
            curve.quadTo((from.head.x() + to.head.x()) / 2, from.head.y() + 1.8 * space,
                to.head.x() - 0.6 * space, to.head.y() + 0.9 * space);
            painter.setPen(QPen(ink, std::max(1.0, space * 0.11)));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(curve);
        }
    }
}

void ScoreView::paintLyrics(
    QPainter &painter, const SystemBox &system, const StaffBox &staff)
{
    const SongDocument &doc = m_session->effectiveDocument();

    const qreal space = m_staffSpace;
    const QFont font = lyricFont();
    painter.setFont(font);
    const QFontMetricsF metrics(font);

    // Which slots fall inside this system? Slots carry their measure, so the
    // question is just which measures the system covers.
    for (int row = 0; row < staff.lyricRows.size(); ++row) {
        const LyricRow &lyric = staff.lyricRows.at(row);
        const int partIndex = lyric.partIndex;
        const Part &part = doc.parts.at(partIndex);
        const PartAlignment &alignment = m_session->alignment(part.name);
        const AttachedSection &section = alignment.sections.at(lyric.sectionIndex);
        const bool active = section.isChorus || section.isCoda
            || section.verseNumber == m_verse;
        painter.setPen(active ? colorText() : QColor(0x8a, 0x8a, 0x8a));
        const qreal y = staff.lyricTop + row * LyricRowSpaces * space;

        for (int slot = section.slotOffset;
            slot < section.slotOffset + section.syllables.size(); ++slot) {
            if (slot < 0 || slot >= alignment.lyricSlots.size())
                continue;
            const Slot &position = alignment.lyricSlots.at(slot);
            if (position.measureIndex < system.firstMeasure
                || position.measureIndex > system.lastMeasure)
                continue;

            // Find where that event was drawn.
            const auto box = std::find_if(m_boxes.begin(), m_boxes.end(), [&](const EventBox &b) {
                return b.smallNoteKey.isEmpty() && b.partIndex == partIndex && b.measureIndex == position.measureIndex
                    && b.eventIndex == position.eventIndex;
            });
            if (box == m_boxes.end())
                continue;
            const QString syllable = alignment.syllableAt(section, slot);
            if (syllable.isEmpty())
                continue;
            const qreal left = position.capacity > 1 ? box->head.x() - 0.7 * space
                : box->head.x() - metrics.horizontalAdvance(syllable) / 2;
            painter.drawText(QPointF(left, y), syllable);
        }

        // Row label at the left margin.
        painter.setPen(QColor(0x99, 0x99, 0x99));
        painter.drawText(QPointF(2, y),
            voicing::shortLabel(doc, part) + u' ' + (section.isChorus ? QStringLiteral("ch.")
                : section.isCoda ? QStringLiteral("coda")
                                 : QString::number(section.verseNumber) + u'.'));
    }
}

void ScoreView::paintPhraseRuler(QPainter &painter, const SystemBox &system)
{
    const SongDocument &doc = m_session->effectiveDocument();
    const qreal space = m_staffSpace;
    const qreal baseY = system.rulerTop;

    struct Lane {
        const Field<QList<PhraseBreak>> *field;
        QColor color;
        QString label;
    };
    const Lane lanes[4] = {
        { &doc.phraseBreaks, QColor(0x1f, 0x6f, 0xeb), tr("required") },
        { &doc.optionalPhraseBreaks, QColor(0x99, 0x77, 0x11), tr("optional") },
        { &doc.nonBreakingPhraseBreaks, QColor(0x88, 0x88, 0x88), tr("dedup only") },
        { &doc.nonBreakingFormatResets, QColor(0x89, 0x40, 0xa8), tr("row reset") },
    };

    QFont font = painter.font();
    font.setPointSizeF(space * 0.95);
    painter.setFont(font);

    const auto boundaryX = [&](int measureIndex, qint64 tick) -> std::optional<qreal> {
        if (measureIndex < system.firstMeasure || measureIndex > system.lastMeasure)
            return std::nullopt;
        for (const MeasureBox &box : system.measures) {
            if (measureIndex < box.index || measureIndex > box.lastIndex)
                continue;
            const int barTicks = std::max(1, doc.expectedTicksForMeasure(measureIndex + 1));
            if (box.index == box.lastIndex)
                return tick >= barTicks ? box.x + box.width
                                        : xForTick(box, static_cast<int>(std::max<qint64>(0, tick)));
            const qreal start = xForTick(box, 0);
            const qint64 elapsed = qint64(measureIndex - box.index) * barTicks + tick;
            return start + (box.x + box.width - start)
                * std::clamp(elapsed / qreal(box.expectedTicks), 0.0, 1.0);
        }
        return std::nullopt;
    };

    for (int lane = 0; lane < 4; ++lane) {
        const qreal y = baseY + lane * 1.3 * space;
        const bool hovered = lane == m_hoverLane;
        painter.setPen(hovered ? QColor(0xbb, 0xbb, 0xbb) : QColor(0xdd, 0xdd, 0xdd));
        if (!system.measures.isEmpty()) {
            painter.drawLine(QPointF(system.measures.first().x, y),
                QPointF(system.measures.last().x + system.measures.last().width, y));
        }
        painter.setPen(hovered ? lanes[lane].color : QColor(0xaa, 0xaa, 0xaa));
        painter.drawText(QPointF(2, y + 0.35 * space), lanes[lane].label);

        // Show where a click would land, snapped, before it lands there.
        if (hovered && m_hoverMeasure >= 0) {
            if (const auto x = boundaryX(m_hoverMeasure, m_hoverTick)) {
                QColor ghost = lanes[lane].color;
                ghost.setAlpha(110);
                painter.setPen(QPen(ghost, 2.0, Qt::DotLine));
                painter.drawLine(QPointF(*x, y - 0.55 * space), QPointF(*x, y + 0.55 * space));
            }
        }

        if (!lanes[lane].field->present())
            continue;
        for (const PhraseBreak &entry : **lanes[lane].field) {
            const auto brk = doc.phraseBreakCoordinate(entry);
            const auto x = boundaryX(brk.measure - 1, qint64(brk.tick) * ticks::PerPhraseTick);
            if (!x)
                continue;
            painter.setPen(QPen(lanes[lane].color, 2.0));
            painter.drawLine(QPointF(*x, y - 0.45 * space), QPointF(*x, y + 0.45 * space));
        }
    }
}

void ScoreView::paintMeasureProblems(QPainter &painter, const SystemBox &system)
{
    const qreal space = m_staffSpace;
    for (const MeasureBox &measure : system.measures) {
        if (measure.ticksMatch)
            continue;
        painter.fillRect(QRectF(measure.x, system.top - 1.0 * space, measure.width,
                             system.height - RulerSpaces * space),
            QColor(0xd1, 0x24, 0x2f, 18));
        QFont font = painter.font();
        font.setPointSizeF(space * 1.1);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(colorProblem());
        const int delta = measure.actualTicks - measure.expectedTicks;
        painter.drawText(QPointF(measure.x + 0.4 * space, system.top - 1.4 * space),
            QStringLiteral("%1%2 ticks")
                .arg(delta > 0 ? QStringLiteral("+") : QString())
                .arg(ticks::toPhraseTicks(delta)));
    }
}

const EventBox *ScoreView::hitTest(QPointF point, bool cycle) const
{
    QList<const EventBox *> nearest;
    qreal bestDistance = std::numeric_limits<qreal>::max();
    for (const EventBox &box : m_boxes) {
        if (!box.rect.adjusted(-3, -3, 3, 3).contains(point))
            continue;
        qreal distance = QLineF(point, box.head).length();
        if (!box.stem.isNull()
            && point.y() >= std::min(box.stem.y1(), box.stem.y2())
            && point.y() <= std::max(box.stem.y1(), box.stem.y2()))
            distance = std::min(distance, std::abs(point.x() - box.stem.x1()));
        if (distance < bestDistance - 0.25) {
            nearest.clear();
            bestDistance = distance;
        }
        if (distance <= bestDistance + 0.25)
            nearest.append(&box);
    }
    if (nearest.isEmpty())
        return nullptr;
    if (cycle && nearest.size() > 1) {
        const Selection selected = m_session->selection();
        for (int i = 0; i < nearest.size(); ++i) {
            const EventBox &box = *nearest.at(i);
            if (box.partIndex == selected.partIndex && box.measureIndex == selected.measureIndex
                && box.eventIndex == selected.eventIndex)
                return nearest.at((i + 1) % nearest.size());
        }
    }
    return nearest.first();
}

int ScoreView::measureAtX(const SystemBox &system, qreal x) const
{
    for (const MeasureBox &measure : system.measures) {
        if (x >= measure.x && x < measure.x + measure.width)
            return measure.index;
    }
    return -1;
}

void ScoreView::mousePressEvent(QMouseEvent *event)
{
    setFocus();
    const QPointF point = event->position() + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
    if (clickRuler(point))
        return;
    if (const EventBox *box = hitTest(point, true)) {
        m_session->setSelection(Selection { box->partIndex, box->measureIndex, box->eventIndex });
        viewport()->update();
    }
}

void ScoreView::mouseDoubleClickEvent(QMouseEvent *event)
{
    const QPointF point = event->position() + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
    if (const EventBox *box = hitTest(point)) {
        if (!box->smallNoteKey.isEmpty()) {
            m_session->setSelection({box->partIndex, box->measureIndex, box->eventIndex});
            Q_EMIT requestSmallNotesEdit();
            return;
        }
        const SongDocument &doc = m_session->effectiveDocument();
        if (box->partIndex < doc.parts.size()) {
            const Part &part = doc.parts.at(box->partIndex);
            const PartAlignment &alignment = m_session->alignment(part.name);
            for (int slot = 0; slot < alignment.lyricSlots.size(); ++slot) {
                const Slot &position = alignment.lyricSlots.at(slot);
                if (position.measureIndex == box->measureIndex
                    && position.eventIndex == box->eventIndex) {
                    Q_EMIT requestLyricEdit(part.name, slot);
                    return;
                }
            }
        }
    }
}

void ScoreView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const qreal factor = event->angleDelta().y() > 0 ? 1.1 : 1.0 / 1.1;
        m_staffSpace = std::clamp<qreal>(m_staffSpace * factor, 4.0, 20.0);
        relayout();
        event->accept();
        return;
    }
    QAbstractScrollArea::wheelEvent(event);
}

// ---------------------------------------------------------------- editing ---

Event *ScoreView::mutableSelectedEvent(SongDocument &doc) const
{
    const Selection selection = m_session->selection();
    if (!selection.hasEvent())
        return nullptr;
    // The selection indexes the effective document; find the same part by name
    // so an overlay edits its own copy rather than the base's.
    const SongDocument &effective = m_session->effectiveDocument();
    if (selection.partIndex >= effective.parts.size())
        return nullptr;
    const QString partName = effective.parts.at(selection.partIndex).name;
    materialiseOverlayNotes(doc, effective, partName);
    Part *part = doc.part(partName);
    if (!part || selection.measureIndex >= part->stream.measureCount())
        return nullptr;
    Measure &measure = part->stream.measures()[selection.measureIndex];
    if (selection.eventIndex >= measure.events.size())
        return nullptr;
    return &measure.events[selection.eventIndex];
}

void ScoreView::moveSelection(int deltaEvents)
{
    const SongDocument &doc = m_session->effectiveDocument();
    Selection selection = m_session->selection();
    if (!selection.isValid()) {
        if (!doc.parts.isEmpty() && doc.parts.first().stream.measureCount() > 0)
            m_session->setSelection(Selection { 0, 0, 0 });
        return;
    }
    const Part &part = doc.parts.at(selection.partIndex);
    int measure = selection.measureIndex;
    int index = selection.eventIndex + deltaEvents;
    while (index < 0) {
        if (--measure < 0)
            return;
        index += static_cast<int>(part.stream.measures().at(measure).events.size());
    }
    while (measure < part.stream.measureCount()
        && index >= part.stream.measures().at(measure).events.size()) {
        index -= static_cast<int>(part.stream.measures().at(measure).events.size());
        if (++measure >= part.stream.measureCount())
            return;
    }
    m_session->setSelection(Selection { selection.partIndex, measure, index });
}

void ScoreView::moveSelectionToPart(int deltaParts)
{
    const SongDocument &doc = m_session->effectiveDocument();
    Selection selection = m_session->selection();
    if (!selection.isValid())
        return;
    const int position = static_cast<int>(m_visibleParts.indexOf(selection.partIndex));
    if (position < 0 || m_visibleParts.isEmpty())
        return;
    const int target = m_visibleParts.at(std::clamp(position + deltaParts, 0,
        static_cast<int>(m_visibleParts.size()) - 1));
    const Part &part = doc.parts.at(target);
    if (selection.measureIndex >= part.stream.measureCount())
        return;
    const auto &events = part.stream.measures().at(selection.measureIndex).events;
    if (events.isEmpty())
        return;
    const Event *selected = m_session->selectedEvent();
    const int tick = selected ? selected->tickInMeasure : 0;
    int eventIndex = 0;
    for (int i = 0; i < events.size() && events.at(i).tickInMeasure <= tick; ++i)
        eventIndex = i;
    m_session->setSelection(Selection { target, selection.measureIndex, eventIndex });
}

void ScoreView::transposeSelection(int diatonicSteps, int alterDelta, int octaves)
{
    m_session->mutate(tr("Change pitch"), [&](SongDocument &doc) {
        Event *event = mutableSelectedEvent(doc);
        if (!event || event->pitches.isEmpty())
            return;
        for (Pitch &pitch : event->pitches) {
            if (octaves != 0) {
                pitch.octave += octaves;
            } else if (diatonicSteps != 0) {
                pitch = Pitch::fromDiatonic(pitch.diatonic() + diatonicSteps, pitch.alter);
            } else if (alterDelta != 0) {
                pitch.alter = std::clamp(pitch.alter + alterDelta, -2, 2);
            }
        }
        event->dirty = true;
    });
}

void ScoreView::setSelectionDuration(int base)
{
    if (const Event *selected = m_session->selectedEvent(); !selected || selected->duration.base == base)
        return;
    m_session->mutate(tr("Change duration"), [&](SongDocument &doc) {
        if (Event *event = mutableSelectedEvent(doc)) {
            event->duration.base = base;
            if (base != 0) {
                event->duration.scaleNumerator = 1;
                event->duration.scaleDenominator = 1;
                event->lyricSyllableCount = 1;
            }
            event->dirty = true;
        }
    });
}

void ScoreView::toggleSelectionDot()
{
    m_session->mutate(tr("Change dots"), [&](SongDocument &doc) {
        if (Event *event = mutableSelectedEvent(doc)) {
            event->duration.dots = (event->duration.dots + 1) % 3;
            event->dirty = true;
        }
    });
}

void ScoreView::toggleFlag(const QString &description, bool Event::*flag)
{
    m_session->mutate(description, [&](SongDocument &doc) {
        if (Event *event = mutableSelectedEvent(doc)) {
            event->*flag = !(event->*flag);
            event->dirty = true;
        }
    });
}

void ScoreView::toggleExclusiveFlag(
    const QString &description, bool Event::*flag, bool Event::*otherFlag)
{
    m_session->mutate(description, [&](SongDocument &doc) {
        if (Event *event = mutableSelectedEvent(doc)) {
            const bool enabled = !(event->*flag);
            event->*flag = enabled;
            if (enabled)
                event->*otherFlag = false;
            event->dirty = true;
        }
    });
}

void ScoreView::convertSelection(EventKind kind)
{
    m_session->mutate(tr("Change note type"), [&](SongDocument &doc) {
        Event *event = mutableSelectedEvent(doc);
        if (!event)
            return;
        if (kind == EventKind::Rest || kind == EventKind::Spacer) {
            event->pitches.clear();
            event->lyricSyllableCount = 1;
        } else if (event->pitches.isEmpty()) {
            Pitch pitch;
            pitch.step = u'C';
            pitch.octave = 4;
            event->pitches.append(pitch);
        }
        event->kind = kind;
        event->dirty = true;
    });
}

void ScoreView::insertAfterSelection()
{
    const Selection selection = m_session->selection();
    if (!selection.hasEvent())
        return;
    m_session->mutate(tr("Insert note"), [&](SongDocument &doc) {
        const SongDocument &effective = m_session->effectiveDocument();
        const QString partName = effective.parts.at(selection.partIndex).name;
        materialiseOverlayNotes(doc, effective, partName);
        Part *part = doc.part(partName);
        if (!part || selection.measureIndex >= part->stream.measureCount())
            return;
        Measure &measure = part->stream.measures()[selection.measureIndex];
        if (selection.eventIndex >= measure.events.size())
            return;
        Event copy = measure.events.at(selection.eventIndex);
        copy.dirty = true;
        copy.raw.clear();
        copy.chorusStart = false;
        copy.codaStart = false;
        copy.slurStart = copy.slurEnd = copy.beamStart = copy.beamEnd = false;
        copy.dashedSlurStart = copy.dashedSlurEnd = false;
        copy.tie = false;
        measure.events.insert(selection.eventIndex + 1, copy);
        part->notes.set(part->stream.toSource());
    });
}

void ScoreView::deleteSelection()
{
    const Selection selection = m_session->selection();
    if (!selection.hasEvent())
        return;
    m_session->mutate(tr("Delete note"), [&](SongDocument &doc) {
        const SongDocument &effective = m_session->effectiveDocument();
        const QString partName = effective.parts.at(selection.partIndex).name;
        materialiseOverlayNotes(doc, effective, partName);
        Part *part = doc.part(partName);
        if (!part || selection.measureIndex >= part->stream.measureCount())
            return;
        Measure &measure = part->stream.measures()[selection.measureIndex];
        if (selection.eventIndex >= measure.events.size() || measure.events.size() <= 1)
            return;
        measure.events.removeAt(selection.eventIndex);
        part->notes.set(part->stream.toSource());
    });
}

void ScoreView::togglePhraseBreakAtCursor(BreakKind kind)
{
    const Selection selection = m_session->selection();
    const Event *event = m_session->selectedEvent();
    if (!event)
        return;
    const SongDocument &effective = m_session->effectiveDocument();
    const Part &part = effective.parts.at(selection.partIndex);
    const PhraseBreak brk = effective.noteBoundary(part, selection.measureIndex,
        ticks::addClamped(event->tickInMeasure, event->playedTicks()));
    // Toggling rebuilds the effective document and invalidates part references.
    const QString partName = part.name;
    m_session->togglePhraseBreak(brk, kind);
    if (kind == BreakKind::FormatReset) {
        Q_EMIT statusMessage(m_session->formatResetAt(brk)
                ? tr("Lyric row reset %1 (no line break)").arg(brk.toString())
                : tr("Lyric row reset %1 removed").arg(brk.toString()));
    } else {
        Q_EMIT statusMessage(m_session->phraseBreakAt(brk)
                ? tr("Phrase break %1 (after the %2 note under the cursor)")
                      .arg(brk.toString(), partName)
                : tr("Phrase break %1 removed").arg(brk.toString()));
    }
}

int ScoreView::rulerLaneAt(const SystemBox &system, qreal y) const
{
    const qreal space = m_staffSpace;
    for (int lane = 0; lane < 4; ++lane) {
        const qreal centre = system.rulerTop + lane * 1.3 * space;
        if (y >= centre - 0.65 * space && y <= centre + 0.65 * space)
            return lane;
    }
    return -1;
}

bool ScoreView::rulerTargetAt(QPointF point, int &lane, int &measureIndex, int &tick) const
{
    for (const SystemBox &system : m_systems) {
        lane = rulerLaneAt(system, point.y());
        if (lane < 0)
            continue;
        measureIndex = -1;
        for (const MeasureBox &measure : system.measures) {
            if (point.x() < measure.x || point.x() >= measure.x + measure.width)
                continue;
            // Snap to the nearest note boundary: a break between notes is the
            // only kind the format can express, and the only kind that passes
            // R9.5. The measure's grid already holds every voice's note starts.
            const int measureTicks = std::max(1, measure.expectedTicks);
            QList<int> candidates = measure.grid.mainTicks;
            candidates.append(measureTicks);
            qreal bestDistance = std::numeric_limits<qreal>::max();
            for (const int candidate : candidates) {
                const qreal x = candidate >= measureTicks ? measure.x + measure.width
                                                          : xForTick(measure, candidate);
                const qreal distance = std::abs(x - point.x());
                if (distance < bestDistance) {
                    bestDistance = distance;
                    const bool atEnd = candidate == measureTicks;
                    measureIndex = atEnd ? measure.lastIndex : measure.index;
                    tick = atEnd ? m_session->effectiveDocument().expectedTicksForMeasure(measureIndex + 1)
                                 : candidate;
                }
            }
            return true;
        }
        return true;  // in a lane but past the last measure
    }
    lane = -1;
    return false;
}

bool ScoreView::clickRuler(QPointF point)
{
    int lane = -1;
    int measureIndex = -1;
    int tick = 0;
    if (!rulerTargetAt(point, lane, measureIndex, tick))
        return false;
    if (measureIndex < 0)
        return true;

    const PhraseBreak brk { measureIndex + 1, ticks::toPhraseTicks(tick) };
    const BreakKind kind = lane == 0 ? BreakKind::Required
        : lane == 1                  ? BreakKind::Optional
        : lane == 2                  ? BreakKind::NonBreaking
                                     : BreakKind::FormatReset;
    m_session->togglePhraseBreak(brk, kind);
    if (kind == BreakKind::FormatReset) {
        Q_EMIT statusMessage(m_session->formatResetAt(brk)
                ? tr("Lyric row reset %1 (no line break)").arg(brk.toString())
                : tr("Lyric row reset %1 removed").arg(brk.toString()));
    } else {
        Q_EMIT statusMessage(m_session->phraseBreakAt(brk)
                ? tr("Phrase break %1").arg(brk.toString())
                : tr("Phrase break %1 removed").arg(brk.toString()));
    }
    return true;
}

void ScoreView::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF point = event->position() + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
    QString tooltip;
    if (point.x() < m_leftMargin) {
        for (const SystemBox &system : m_systems) {
            for (const StaffBox &staff : system.staves) {
                if (point.y() < staff.top || point.y() > staff.top + 5 * m_staffSpace)
                    continue;
                QStringList names;
                for (int index : staff.partIndices) {
                    const Part &part = m_session->effectiveDocument().parts.at(index);
                    names.append(QStringLiteral("%1 — [parts.%2]").arg(voicing::label(part), part.name));
                }
                tooltip = names.join(u'\n');
                if (!staff.problem.isEmpty())
                    tooltip += u'\n' + staff.problem;
            }
        }
    }
    if (const auto *box = hitTest(point); box && !box->smallNoteKey.isEmpty()) {
        const auto &part = m_session->effectiveDocument().parts.at(box->partIndex);
        tooltip = tr("%1 small notes at %2 — double-click to edit\n%3")
            .arg(part.name, box->smallNoteKey, part.smallNotes->value(box->smallNoteKey));
    }
    viewport()->setToolTip(tooltip);
    int lane = -1;
    int measureIndex = -1;
    int tick = 0;
    rulerTargetAt(point, lane, measureIndex, tick);
    if (lane != m_hoverLane || measureIndex != m_hoverMeasure || tick != m_hoverTick) {
        m_hoverLane = lane;
        m_hoverMeasure = measureIndex;
        m_hoverTick = tick;
        viewport()->setCursor(lane >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        viewport()->update();
    }
    QAbstractScrollArea::mouseMoveEvent(event);
}

void ScoreView::applyMarkingToAllVoices()
{
    const Selection selection = m_session->selection();
    const Event *selected = m_session->selectedEvent();
    if (!selected)
        return;
    const Event &source = *selected;
    const int targetTick = source.tickInMeasure;

    // Dynamics and articulation markings are required on every sounding voice;
    // this is that rule as a single command.
    m_session->mutate(tr("Apply marking to all voices"), [&](SongDocument &doc) {
        for (Part &part : doc.parts) {
            if (selection.measureIndex >= part.stream.measureCount())
                continue;
            Measure &target = part.stream.measures()[selection.measureIndex];
            int tick = 0;
            for (Event &event : target.events) {
                if (tick == targetTick && event.isSounding()) {
                    event.dynamic = source.dynamic;
                    event.hairpin = source.hairpin;
                    event.fermata = source.fermata;
                    event.staccato = source.staccato;
                    event.accent = source.accent;
                    event.marcato = source.marcato;
                    event.dirty = true;
                }
                tick = ticks::addClamped(tick, event.playedTicks());
            }
        }
    });
}

void ScoreView::keyPressEvent(QKeyEvent *event)
{
    const int key = event->key();
    const Qt::KeyboardModifiers modifiers = event->modifiers();

    switch (key) {
    case Qt::Key_Left: moveSelection(-1); return;
    case Qt::Key_Right: moveSelection(1); return;
    case Qt::Key_Up:
        if (modifiers & Qt::AltModifier)
            moveSelectionToPart(-1);
        else if (modifiers & Qt::ControlModifier)
            transposeSelection(0, 0, 1);
        else if (modifiers & Qt::ShiftModifier)
            transposeSelection(0, 1, 0);
        else
            transposeSelection(1, 0, 0);
        return;
    case Qt::Key_Down:
        if (modifiers & Qt::AltModifier)
            moveSelectionToPart(1);
        else if (modifiers & Qt::ControlModifier)
            transposeSelection(0, 0, -1);
        else if (modifiers & Qt::ShiftModifier)
            transposeSelection(0, -1, 0);
        else
            transposeSelection(-1, 0, 0);
        return;
    case Qt::Key_0: setSelectionDuration(0); return;
    case Qt::Key_1: setSelectionDuration(1); return;
    case Qt::Key_2: setSelectionDuration(2); return;
    case Qt::Key_4: setSelectionDuration(4); return;
    case Qt::Key_8: setSelectionDuration(8); return;
    case Qt::Key_6: setSelectionDuration(16); return;
    case Qt::Key_3: setSelectionDuration(32); return;
    case Qt::Key_Period: toggleSelectionDot(); return;
    case Qt::Key_R: convertSelection(EventKind::Rest); return;
    case Qt::Key_P: convertSelection(EventKind::Spacer); return;
    case Qt::Key_N: convertSelection(EventKind::Note); return;
    case Qt::Key_T: toggleFlag(tr("Toggle tie"), &Event::tie); return;
    case Qt::Key_F: toggleFlag(tr("Toggle fermata"), &Event::fermata); return;
    case Qt::Key_K: toggleFlag(tr("Toggle staccato"), &Event::staccato); return;
    case Qt::Key_A:
        toggleExclusiveFlag(tr("Toggle accent"), &Event::accent, &Event::marcato);
        return;
    case Qt::Key_M:
        toggleExclusiveFlag(tr("Toggle marcato"), &Event::marcato, &Event::accent);
        return;
    case Qt::Key_C: toggleFlag(tr("Toggle chorus marker"), &Event::chorusStart); return;
    case Qt::Key_E: toggleFlag(tr("Toggle coda marker"), &Event::codaStart); return;
    case Qt::Key_S:
        toggleFlag(modifiers & Qt::ShiftModifier ? tr("Toggle slur end") : tr("Toggle slur start"),
            modifiers & Qt::ShiftModifier ? &Event::slurEnd : &Event::slurStart);
        return;
    case Qt::Key_B:
        if ((modifiers & Qt::ControlModifier) && (modifiers & Qt::AltModifier)) {
            togglePhraseBreakAtCursor(BreakKind::FormatReset);
            return;
        }
        if (modifiers & Qt::ControlModifier) {
            togglePhraseBreakAtCursor(modifiers & Qt::ShiftModifier ? BreakKind::Optional
                                                                    : BreakKind::Required);
            return;
        }
        if (modifiers & Qt::AltModifier) {
            togglePhraseBreakAtCursor(BreakKind::NonBreaking);
            return;
        }
        toggleFlag(modifiers & Qt::ShiftModifier ? tr("Toggle beam end") : tr("Toggle beam start"),
            modifiers & Qt::ShiftModifier ? &Event::beamEnd : &Event::beamStart);
        return;
    case Qt::Key_D:
        toggleFlag(modifiers & Qt::ShiftModifier ? tr("Toggle dashed slur end")
                                                 : tr("Toggle dashed slur start"),
            modifiers & Qt::ShiftModifier ? &Event::dashedSlurEnd : &Event::dashedSlurStart);
        return;
    case Qt::Key_Insert: insertAfterSelection(); return;
    case Qt::Key_Delete: deleteSelection(); return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (modifiers & Qt::ControlModifier) {
            applyMarkingToAllVoices();
            return;
        }
        break;
    default: break;
    }
    QAbstractScrollArea::keyPressEvent(event);
}

} // namespace ope::ui
