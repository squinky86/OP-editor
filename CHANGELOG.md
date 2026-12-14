# Changelog

## Unreleased

- Added multiline headnotes to New Song and the Song tab. Translations can
  inherit, replace, or hide the original headnote.
- Fixed TOML string saving for Unicode characters such as the treble clef (𝄞).
- Added `\dottedbeat` (♩ = ♩.) to the Inspector and score. Playback switches to
  150% of the song tempo on the marked note, keeping the pulse through the
  chorus pickup in song 961.
- Supported whole-bar breve continuations (`=`) in songs 839 and 894. The score
  keeps each hold on one system, playback sustains one attack, and phrase
  breaks use the numbered bar where the breve ends.
- Added breve (`0`) support, including song 839: exact duration scaling, recitation
  syllable counts, grouped lyric editing, Aiken breve heads and rests, Inspector
  controls and the **0** shortcut, playback timing, and upstream validation rules.
- Added `\pocorit` from the updated song TOML format, including song 817:
  lossless parsing and editing, the **poco rit.** Inspector choice and score
  label, and playback slowing to 80% of the active tempo before restoring the
  song tempo after the note marked `\spanend`.

## 0.2.0 — 2026-11-11

- Added editing, validation, translation inheritance, and lossless saving for
  `optional_break_threshold_ticks`. Clear the field to restore automatic or
  inherited behavior. Phrased score layout now selects optional breaks using
  the threshold, including pickup padding and metre changes.
- Supported Largo, Lento, Adagio, Andante, Moderato, Allegretto, Allegro, Vivace,
  and Presto in note parsing, Inspector editing, score labels, and playback.
  Step tempos hold their documented ratios and hand off to gradual changes.
- Preserved combined dynamics, tempo marks, hairpins, and slur endings when
  regenerating edited notes by writing suffixes in the documented order.
- Added whole-song key conversion with nearest, upward, and downward intervals,
  correctly spelled pitches, translation overrides, and Undo.
- Inserted generated TOML fields and sections in consistent order, keeping all
  phrase-break fields together. Added Source's undoable Standardize TOML button
  to reorder existing files while retaining comments and unfamiliar fields.
- Escaped backslash notation markers correctly when rewriting multiline notes.
- Added interleaved verse lyrics to the score and Song controls, including
  translation inheritance and lossless round-tripping.
- Added `non_breaking_format_resets` to restart phrase formatting without a
  forced line break, with score and Lyrics editing, validation, and Undo.
- Added an undoable Edit action to beam all eligible short melismas in the
  current song or translation.
- Added verse creation in Lyrics and fixed crashes when adding verses or
  changing verse counts with pending edits.
- Fixed a use-after-free in the phrase-break shortcut's status message, found
  by the release sanitizer check.
- Improved tick-break diagnostics and corrected echo splice analysis and
  non-breaking phrase validation.
- Kept the source cursor stable during validation, corrected adjacent lyric
  override reverts, and improved compact Song form sizing with Debian fonts.
- Kept standardized lyric overrides beside their defaults and omitted empty
  subtitles when standardizing TOML.
- Added alto and tenor C clefs, corrected the sounding-pitch anchor for treble
  8vb, and supported Tenor I, Tenor II and Baritone roles throughout the editor.
  All clef edits preserve absolute sounding pitch; song 369 needs no further
  octave adjustment.
- Shared role ordering, labels, staff grouping, stem directions and tempo-lead
  policies across core and UI. Invalid clefs, nonpositive staves and conflicting
  shared clefs now block contribution/download validation.
- Added TTBB and single-voice New Song presets alongside the existing SATB default.
- Made Inspector preserve unknown, normalized and omitted values, edit only
  changed fields, and select parts even when their clefs cannot be displayed.
  Translation edits materialize only the needed metadata, notes or lyric map.
- Added distinct voice controls, visible-order keyboard navigation, selectable
  stems/cycling at unisons, separate lyric rows for differing streams, and
  preservation of pending lyric edits during role changes.
- Matched tempo ramp boundaries, MIDI-step rounding and restoration to the
  website; a muted authored lead retains global tempo ownership.
- Added standalone TTBB core, widget, playback, audio, CLI, contribution and
  download tests, plus an explicitly enabled local catalog acceptance check.

Known catalog limitations in 0.2.0: `\pocorit` in song 817 was unsupported. The
existing note regeneration mismatches in songs 238 (Tenor) and 251 (Alto) also
remain. Unchanged saves preserve the original bytes in all 859 checked files.

## 0.1.0 — first beta

- Added a managed OP-songs HEAD download that stages the archive, rejects unsafe
  paths and sizes, runs the complete corpus checker, retains the old directory
  as a timestamped backup, and switches the library only after success.
- Resolved HEAD to an immutable commit archive; recorded and displayed the full
  SHA, commit date, and last-confirmed “current as of” time. Added automatic
  six-hour update checks, an accessible yellow update indicator, cancellable
  validation progress, and validated restore/permanent-delete backup management.
- Added deterministic offline, TLS/proxy, cancellation, hostile/truncated ZIP,
  validation-failure, replacement, and rollback coverage. Fixed snapshot
  provenance metadata being omitted when the validated tree was installed.
- Exposed whole-corpus checking as structured data shared by the GUI and CLI.
- Added a prefilled GitHub song-problem action for the current song.
- Added exact-byte contribution preflight and ZIP bundles containing proposed
  TOML, a unified patch, report, optional copyright evidence, and hashes. The
  session-opened baseline survives saves, and GitHub handoff stores no token.
- Made new-song submissions identity-free: attach the generated `song.toml`
  directly or paste its copied TOML code block, and let corpus maintainers
  assign the upstream ID.
- Scoped automated upstream-baseline comparison, stale-baseline rejection, and
  an in-app diff viewer out of 0.1. Contribution bundles still include generated
  patches for automated issue and maintainer workflows, and the exact proposed
  source remains subject to the shared parser and validation preflight.
- Replaced the Score/Lyrics/Source tab switcher with independently resizable and
  collapsible vertical panes, and moved Problems beside Song and Inspector in a
  right-column tab whose count and color reflect the highest current severity.
- Made Source an editable, syntax-highlighted, word-wrapped TOML editor with
  two-way structured-view synchronization, session undo, exact-byte saves, and
  safe recovery from invalid drafts.
- Added structured editing for a song's default verse selection and kept its
  all-verses shorthand compact in generated TOML.
- Made phrase breaks align with rests as well as lyric-bearing notes.
- Added score editing, rendering, validation, and lossless TOML round-tripping
  for accents (`^`) and marcatos (`^^`).
- Added the 0.1 contribution, documentation, integrity, and release plan.

## 0.0.1 — first alpha

- Added byte-minimal editing and atomic saves for OpenPsalm song TOML.
- Added score, lyrics/alignment, metadata, part inspector, problems, source
  preview, song browser, translation, and new-song workflows.
- Added deterministic built-in playback with pause/resume and per-part mute.
- Added per-language undo and dirty state, Save Current, and Save All.
- Added pre-save detection of external edits, deletions, and newly occupied
  paths so corpus files are never silently overwritten.
- Kept new songs and translations in memory until an explicit save, with safe
  language-code and duplicate validation.
- Protected delayed lyric and header edits across tab, song, undo, reload, and
  window transitions.
- Added time-signature, tempo, verse, notation, lyric, and overlay validation.
- Made Aiken seven-shape noteheads the default score view, including la-based
  minor-key assignments and duration-appropriate filled and hollow heads.
- Preserved the alignment grid's horizontal position when phrase-break edits
  rebuild the Lyrics view.
- Added `ope-check`, full-corpus compatibility checks, deterministic audio/CLI
  tests, and focused widget workflow tests.
- Added reproducible Debian amd64 and self-contained static Windows x64 package
  builds with runtime and architecture verification in GitHub Actions.
