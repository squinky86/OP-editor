// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com
#pragma once

#include "Song.h"

namespace ope {

/// A cue run is separate from the part's rhythmic and lyric stream.
/// All ticks here are internal. Event times are relative to startTick.
struct SmallRun {
    QString key;
    int measure = -1; // 1-based
    int startTick = 0;
    int anchorIndex = -1;
    Measure notes;
    QString error;
};

/// Resolve against the effective score, including section starts in other voices.
/// Invalid entries remain available for diagnostics and repair.
[[nodiscard]] QList<SmallRun> smallNoteRuns(const SongDocument &doc, const Part &part);

} // namespace ope
