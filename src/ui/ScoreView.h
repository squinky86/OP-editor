// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com
//
// The score: staves, lyrics, the phrase-break ruler, and the editing surface.
//
// This is an editing view, not an engraving. It shows exactly what the data
// says — including a measure that does not add up, a spacer used as padding, and
// which notes carry a syllable — and it never rearranges anything behind the
// author's back.

#pragma once

#include "app/Session.h"
#include "core/Voicing.h"
#include "core/SmallNotes.h"
#include <QLineF>

#include <QAbstractScrollArea>
#include <QHash>
#include <QList>

namespace ope::ui {

/// Where one event ended up on the page.
struct EventBox {
    int partIndex = 0;
    int measureIndex = 0;
    int eventIndex = 0;
    QRectF rect;      ///< hit-test area
    QPointF head;     ///< notehead centre
    bool stemUp = true;
    QString smallNoteKey; ///< cue hit targets point at their main-line anchor
    QLineF stem;      ///< also selectable when independent voices share a head
};

/// How wide each rhythmic position in a measure has to be.
///
/// Notes are *not* spaced in proportion to their ticks. Every part's note starts
/// are merged into one grid of tick positions, and each position is given the
/// larger of the room its duration wants and the room its syllable needs. That
/// is what stops "Each day I'll do" from printing as "Eachday I'lldo" under a
/// run of eighth notes, and it keeps the voices vertically aligned while it does
/// it, because they all read the same grid.
struct MeasureGrid {
    QList<int> ticks;      ///< ascending note-start ticks, always starting at 0
    QList<int> mainTicks; ///< only the main line can anchor a phrase break
    QMap<QPair<int, int>, qreal> cueShifts; ///< (part, tick) to horizontal offset
    QList<qreal> offsets;  ///< natural x of each tick, from the measure's content start
    qreal total = 1.0;     ///< natural width of the whole measure
    qreal leftPadding = 1.1; ///< staff spaces, allowing for wide breve heads
    bool hasRecitation = false; ///< retain readable phrase widths in narrow panes

    [[nodiscard]] qreal offsetAt(int tick) const;
};

/// One measure in one system.
struct MeasureBox {
    int index = 0;
    int lastIndex = 0; ///< inclusive, includes any whole bars covered by this breve
    qreal x = 0;
    qreal width = 0;
    bool ticksMatch = true;
    int actualTicks = 0;
    int expectedTicks = 0;
    MeasureGrid grid;
};

/// An authored lyric section, still attached to its own part's timed slots.
struct LyricRow {
    int partIndex = 0;
    int sectionIndex = 0;
};

/// A staff group: every part sharing one staff_number.
struct StaffBox : voicing::Staff {
    qreal top = 0;  ///< y of the top staff line
    qreal lyricTop = 0;
    QList<LyricRow> lyricRows; ///< display order, after identical streams share rows
};

/// One horizontal band of music.
struct SystemBox {
    int firstMeasure = 0;
    int lastMeasure = 0;
    qreal top = 0;
    qreal height = 0;
    qreal rulerTop = 0;   ///< first phrase-ruler lane
    QList<MeasureBox> measures;
    QList<StaffBox> staves;
};

class ScoreView : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit ScoreView(Session *session, QWidget *parent = nullptr);

    void setPhrasedLayout(bool phrased);
    [[nodiscard]] bool phrasedLayout() const noexcept { return m_phrased; }
    void setActiveVerse(int verse);
    [[nodiscard]] int activeVerse() const noexcept { return m_verse; }
    /// Stack every verse under the staff, or only the one being worked on.
    void setShowAllVerses(bool all);
    [[nodiscard]] bool showAllVerses() const noexcept { return m_allVerses; }
    void setPlaybackTick(int tick);
    void clearPlaybackTick();
    void relayout();
    /// Content coordinates from the current layout/paint, also used for hit testing.
    [[nodiscard]] const QList<EventBox> &eventBoxes() const { return m_boxes; }
    [[nodiscard]] const QList<SystemBox> &systems() const { return m_systems; }

Q_SIGNALS:
    void statusMessage(const QString &message);
    void requestSmallNotesEdit();
    void requestLyricEdit(const QString &partName, int slot);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void paintSystem(QPainter &painter, const SystemBox &system);
    void paintStaff(QPainter &painter, const SystemBox &system, const StaffBox &staff);
    void paintPart(QPainter &painter, const SystemBox &system, const StaffBox &staff,
        int partIndex, bool forceStemUp, bool forceStemDown, const SmallRun *cue = nullptr);
    void paintLyrics(QPainter &painter, const SystemBox &system, const StaffBox &staff);
    void paintPhraseRuler(QPainter &painter, const SystemBox &system);
    void paintMeasureProblems(QPainter &painter, const SystemBox &system);

    [[nodiscard]] qreal staffPositionFor(const Pitch &pitch, const clefs::Clef &clef) const;
    /// True when this verse row is drawn under the staff at the moment.
    [[nodiscard]] bool showsSection(const AttachedSection &section) const;
    /// The font syllables are set in; layout needs its metrics as much as
    /// painting does, because syllable widths decide how wide a measure is.
    [[nodiscard]] QFont lyricFont() const;
    /// Build one measure's spacing grid from every part's rhythm and syllables.
    [[nodiscard]] MeasureGrid buildGrid(int measureIndex) const;
    /// Where a note starting at `tick` inside `box` is drawn.
    [[nodiscard]] qreal xForTick(const MeasureBox &box, int tick) const;
    [[nodiscard]] const EventBox *hitTest(QPointF point, bool cycle = false) const;
    [[nodiscard]] int measureAtX(const SystemBox &system, qreal x) const;
    /// Which phrase-ruler lane `y` falls in (0 required, 1 optional, 2
    /// non-breaking, 3 lyric row reset), or -1 for none.
    [[nodiscard]] int rulerLaneAt(const SystemBox &system, qreal y) const;
    /// Resolve a point in a ruler lane to the break it would place: the lane,
    /// the measure, and the nearest note boundary in internal ticks. Returns
    /// false when the point is not in a lane at all.
    bool rulerTargetAt(QPointF point, int &lane, int &measureIndex, int &tick) const;
    /// Handle a click in a ruler lane: toggle a break at the nearest note
    /// boundary. Returns true when the click belonged to the ruler.
    bool clickRuler(QPointF point);

    // -- editing operations, each pushed as one undo step
    void moveSelection(int deltaEvents);
    void moveSelectionToPart(int deltaParts);
    void transposeSelection(int diatonicSteps, int alterDelta, int octaves);
    void setSelectionDuration(int base);
    void toggleSelectionDot();
    void toggleFlag(const QString &description, bool Event::*flag);
    void toggleExclusiveFlag(
        const QString &description, bool Event::*flag, bool Event::*otherFlag);
    void convertSelection(EventKind kind);
    void insertAfterSelection();
    void deleteSelection();
    void togglePhraseBreakAtCursor(BreakKind kind);
    void applyMarkingToAllVoices();

    [[nodiscard]] Event *mutableSelectedEvent(SongDocument &doc) const;

    Session *m_session = nullptr;
    QList<SystemBox> m_systems;
    QList<EventBox> m_boxes;
    QMap<int, QList<SmallRun>> m_smallNotes; ///< valid runs by part index
    QHash<int, int> m_measureToSystem;
    qreal m_staffSpace = 7.5;   ///< pixels per staff space; the zoom control
    qreal m_leftMargin = 0;
    QList<int> m_visibleParts;
    qreal m_contentHeight = 0;
    qreal m_contentWidth = 0;
    bool m_phrased = true;
    bool m_allVerses = false;
    int m_verse = 1;
    int m_playbackTick = -1;
    /// Where a click in the phrase ruler would land, so the snap is visible
    /// before it happens rather than after.
    int m_hoverLane = -1;
    int m_hoverMeasure = -1;
    int m_hoverTick = 0;
};

} // namespace ope::ui
