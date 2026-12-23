# OpenPsalm Editor

A desktop editor for OpenPsalm `song.toml` files — fixing hymns, writing singing
translations, and creating new ones, without hand-editing TOML and waiting for
the seeder to tell you what broke.

Copyright © 2026 Jon Hood, OpenPsalm.com. Licensed under the
[GNU Affero General Public License v3.0 or later](LICENSE).

The design and the reasoning behind it are in [OPE.md](OPE.md).
For task-oriented instructions, start with
[Getting started](docs/getting-started.md) and
[Reporting and contributing songs](docs/contributing.md).

---

## What it does

- **Shows the song as music.** Staves, lyrics under the notes, phrase-break
  lanes, and a red overlay on any measure whose ticks do not add up.
- **Catches what the seeder does not.** A verse with one syllable too many is
  silently truncated on import; a typo'd duration silently becomes a quarter
  note. Both are errors here, before the file is written.
- **Aligns lyrics visibly.** The alignment grid puts one column per lyric slot
  with the note above it, so a translator can see which notes take a syllable
  and which are melisma continuations that do not.
- **Says who sings what.** Lyrics are edited one section at a time: the song's
  own text on top, and under it a box per voice that overrides it, each labelled
  with the voice and the TOML table it writes, each counted against *that*
  voice's slots, and each revertible in one click.
- **Supports SATB, TTBB and solo voices.** Treble, bass, octave treble, alto
  and tenor C clefs place absolute sounding pitches without transposing them.
  New Song offers SATB, TTBB and single-voice presets; song 369 is the TTBB example.
- **Plays the hymn.** Per-part mute, distinct T1/T2/Bar/Bass controls, and a tempo
  override help check each voice. Inspector edits gradual tempo changes, the
  tempo words from Largo through Presto, and the ♩ = ♩. mark (`\dottedbeat`)
  that keeps the pulse when moving into compound time. Tempo marks follow the
  authored arrangement lead even when muted. See the [monitoring limits](docs/getting-started.md#playback-monitoring)
  for differences from the site's MIDI export.
- **Keeps diffs honest.** Saving a song rewrites only the bytes you changed.
  Opening and saving any of the 200-plus songs in OP-songs without editing
  produces a byte-identical file; this is enforced by a test.
- **Refuses silent overwrites.** If a file changed on disk after it was opened,
  OPE stops before saving and requires an explicit decision. Each translation
  has its own dirty marker and undo history, with separate Save Current and Save
  All actions.

It does not export anything. MusicXML, LilyPond, PDF, MIDI files, and slides
stay with the website; this program edits the source of truth.

Every TOML field used by the current corpus is available through the Song and
Inspector tabs, the Score or Lyrics panes, and the translation workflow. Help ▸
TOML Field Reference maps exact TOML names to those controls. Score, Lyrics, and
Source remain visible as independently resizable and collapsible vertical panes.
Source edits the exact bytes directly with TOML highlighting and word wrapping;
valid edits immediately update every structured pane, while invalid TOML pauses
Save and structured editing until it is fixed or reverted.

Use **Song ▸ Key ▸ Convert…** (or **Edit ▸ Convert to another key…**) to transpose
all voices and the key signature together. Choose the nearest interval, up, or
down; rhythm, lyrics, and major/minor mode are preserved. The ordinary Key
selector edits only the key signature.

**Edit ▸ Fix all short melismas** replaces eligible short-note slurs with beams
across every voice in the current song or translation (the R1.1 warning).
The batch is one Undo step and is written to disk when you Save.

New TOML fields follow a consistent order, including adjacent required,
optional, and non-breaking phrase-break fields, plus `non_breaking_format_resets`. **Source ▸ Standardize TOML**
reorders an existing file's fields, parts, and lyric sections while preserving
comments, unfamiliar fields, and value formatting. Both actions support Undo
and take effect on disk when you Save.

The documented roles are `soprano`, `alto`, `tenor`, `bass`, `tenor1`, `tenor2`
and `baritone`. Part table names remain stable identifiers. Clefs are `treble`,
`bass`, `treble_8` (8vb), `alto` (C4 on line 3) and `tenor` (C4 on line 4).
Notes always mean sounding pitches: `c` = C3/MIDI 48 and `c'` = C4/MIDI 60.
Opening song 369 or changing its clef does not repeat its earlier octave repair.

Tempo markers belong to the first part in ordinary role order:
Soprano, Tenor I, Alto, Tenor II, Tenor, Baritone, Bass, then custom roles.
Numbered siblings sort numerically. Shared numbered staves must agree on clef;
omitting a staff keeps that part separate. Unsupported clefs and staff conflicts
appear as errors in the score and in contribution/download checks. Inspector
preserves current unknown values and edits only the field you change.

## Building

Needs Qt 6.5+, CMake 3.25+, and a C++23 compiler (GCC 13+, Clang 17+, or
MSVC 19.35+).

```sh
cmake -S . -B build
cmake --build build -j
```

Two binaries land in `build/src`:

| Binary | Purpose |
|---|---|
| `ope` | the editor |
| `ope-check` | the same format checks with no GUI, for a terminal or CI |

Tagged and `main` builds also produce two installable workflow artifacts:

- `openpsalm-editor_VERSION-1_amd64.deb`, built and tested on Debian 13.
- `OpenPsalmEditor-VERSION-Windows-x64.zip`, containing self-contained 64-bit
  Windows executables. Qt and the MSVC runtime are rebuilt and linked statically;
  no Qt DLL installation is required. The supported baseline is Windows 10
  version 1809 or newer (including Windows 11); normal Windows system DLLs such
  as the operating system's ICU library are still used.

The exact open-source Qt build inputs are pinned in `vcpkg.json` and
`packaging/vcpkg-triplets/`. See `THIRD_PARTY_NOTICES.md` for licensing and
corresponding-source details.

## Running

```sh
build/src/ope                      # opens with the song list
build/src/ope path/to/song.toml    # opens one song
```

On first run, use one of these two corpus modes:

- Choose *File ▸ Download Latest OP-songs…* to download the head of OP-songs'
  public `main` branch into OPE's managed application-data directory. OPE first
  resolves the exact commit SHA, then downloads that immutable archive. It shows
  the exact destination, extracts into temporary storage, rejects unsafe archive
  entries, and runs the complete `ope-check` suite before changing anything. If
  a managed corpus already exists, it is moved to a timestamped backup rather
  than deleted.
- Press *Folder…* under the song list (or *File ▸ Preferences*) to use an
  existing OP-songs checkout — the folder holding the numbered song
  directories. OPE does not run `git pull`; you retain complete control of that
  checkout.

The editor never silently updates or merges either corpus. A managed download
replaces only OPE's managed directory after a warning; an external checkout is
never overwritten by the download command. Editing itself needs no Rust
toolchain, OpenPsalm checkout, LilyPond, or soundfont. Network access is needed
only while checking or downloading a managed snapshot, or opening GitHub in a
browser.

For a managed corpus, the Songs dock displays its commit and “current as of”
time. OPE compares it with OP-songs HEAD at startup and every six hours. A newer
HEAD turns the textual **Update OP-songs…** button yellow; installation still
requires an explicit click and confirmation. **Backups…** lists retained
snapshots and can validate/restore one or permanently delete a selected backup.

The song list stays on screen: click a hymn to open it, and press *Refresh*
(or `F5`) after a `git pull` or an edit made outside the editor.

### Reporting a corpus problem

Open the affected song and choose *Help ▸ Report a Song Problem…*. OPE opens the
OP-songs repository's maintained GitHub issue form and prefills the song number,
title, language, filename, and editor version. You will need a GitHub account to
submit the issue. Describe both what is wrong and what it should be; a lawful
photo or citation for the source is especially helpful.

To submit an edited correction or new song, choose *File ▸ Prepare
Contribution…* before closing the editing session. OPE preserves the bytes
originally opened even across saves, checks the exact proposed TOML in an
isolated directory, and blocks syntax, round-trip, notation, or validation
errors. For a correction or translation, a successful preflight creates a ZIP
containing the proposed file, a unified patch, a Markdown report, any sibling
`copyright.txt`, and SHA-256 hashes. For a brand-new song, OPE instead puts an
identity-free `song.toml` at the top of the review folder: attach that file
directly to the issue, or paste the TOML code block OPE copies. The corpus
maintainer assigns the upstream song ID. No GitHub credential is stored.

Prefer a freshly downloaded or pulled corpus, and review every warning and the
generated submission artifacts. Automated upstream comparison and
stale-baseline rejection are intentionally outside the 0.1 scope. See [the 0.1
release plan](ROADMAP_0.1.md) for the remaining corpus-integrity checks.

### Checking a corpus from the terminal

```sh
build/src/ope-check --check /path/to/songs
build/src/ope-check --check /path/to/songs --errors-only
build/src/ope-check --check /path/to/songs/42/song.toml
```

It reports three things per file: whether it parses, whether saving it unchanged
would alter a single byte, whether every note token survives being regenerated —
and then runs the rule engine. The exit code is non-zero if anything failed.

## Keyboard

In the score view:

| Key | Action |
|---|---|
| `←` `→` | previous / next note |
| `↑` `↓` | pitch up / down one step |
| `Shift+↑↓` / `Ctrl+↑↓` | by a semitone / by an octave |
| `Alt+↑↓` | move to the part above / below |
| `0 1 2 4 8 6 3` | breve, whole, half, quarter, eighth, 16th, 32nd |
| `.` | add a dot |
| `R` / `P` / `N` | rest / spacer / note |
| `T` | tie |
| `S` / `Shift+S` | slur start / end |
| `B` / `Shift+B` | beam start / end |
| `D` / `Shift+D` | dashed slur start / end |
| `F` / `K` | fermata / staccato |
| `A` / `M` | accent / marcato |
| `C` / `E` | `@c` chorus marker / `@e` coda marker |
| `Ins` / `Del` | insert / delete a note |
| `Ctrl+B` | phrase break at the cursor (OPE computes the `"M:T"` value) |
| `Ctrl+Shift+B` / `Alt+B` | optional / non-breaking phrase break |
| `Ctrl+Alt+B` | lyric row reset at the cursor (no line break) |
| `Ctrl+Enter` | copy this marking to every voice sounding on the beat |
| `Ctrl+wheel` | zoom |

Use **Inspector ▸ Small notes** to add optional cue runs to a part. Double-click
a teal cue in the score to edit its run. [Small notes](docs/getting-started.md#small-notes)
transpose with the music and leave lyrics and playback unchanged.

Breves use duration `0` (two whole notes), including rests and chords. Inspector
edits the duration, dots, breve scale (`*N/D`), and recitation syllable count
(`@count`). For example, song 839 uses `b'0@7` for seven syllables at one onset
and `a'0*1/2@2` for two syllables on a breve scaled to a whole note. The score
shows hollow Aiken heads with paired side bars; lyric groups stay together in
the score and alignment grid. Dots apply before scaling, and playback uses the
resulting duration.

To hold a breve across whole bars, enter it alone on the downbeat and put
`=` alone in each covered bar in every part. In song 894, `g'0@12 | = | fis'2 g'2`
holds twelve syllables on one note through bars 1 and 2. The cadence starts in
bar 3. See [breve editing](docs/getting-started.md#breves-and-recitation).

**Details ▸ Song ▸ Break threshold** sets `optional_break_threshold_ticks`.
Enter a positive integer (quarter note = 16 ticks; 4/4 bar = 64). An optional
break is taken when the time since the last taken break reaches that value.
Leave it blank for the calculated threshold; translations inherit the base
song's value until overridden, and clearing an override restores inheritance.
Beside the transport's tempo slider, **Tick break** shows the active threshold
and the largest gap between required or optional breaks (including the final
tail, excluding pickup spacers). The gap is **∞** without optional breaks.
An override, including one inherited by a translation, turns the display red;
the tooltip also gives the automatic threshold.
The phrased score preview uses this selection for breaks at barlines; it still
wraps to the window width and does not split measures at mid-measure breaks.
Lyric analysis continues to use every phrase boundary.

Phrase breaks can also be placed with the mouse, and OPE works out the `"M:T"`
value either way:

- **Score ▸ the four ruler lanes** under each system — click a lane to toggle a
  required, optional, dedup-only break, or lyric row reset there. The click snaps to the nearest note boundary, and a dotted ghost
  shows where it will land before you commit to it.
- **Lyrics ▸ Alignment ▸ the `break` row** — click to break the line after that
  syllable or rest, right-click for optional, non-breaking, and an independent
  lyric row reset. A diamond marks resets. This is
  the view that answers "which word does this break follow?", and it hatches a
  break that falls between the displayed voice's notes instead of between two
  of its syllables.

A lyric row reset may share a position with a phrase break. Removing the last
inherited reset writes `[]`, so a translation can disable this behavior. The
first reset enables row reuse in OpenPsalm's PDF/SVG/LilyPond score engraver;
subsequent resets allow new voice assignments while retaining whole words and
held syllables. OPE's score remains a per-voice editing view; use the local
OpenPsalm preview to inspect the final shared rows.

Anywhere:

| Key | Action |
|---|---|
| `Space` | play / pause |
| `F5` | re-read the songs folder |
| `Ctrl+O` / `Ctrl+L` | jump to the song list |
| `Ctrl+1` `Ctrl+2` `Ctrl+3` | expand and focus score / lyrics / source |

## Tests

```sh
cd build && ctest --output-on-failure
```

For the release sanitizer gate:

```sh
cmake -S . -B build-sanitize -DCMAKE_BUILD_TYPE=Debug -DOPE_ENABLE_SANITIZERS=ON
cmake --build build-sanitize -j
ASAN_OPTIONS=detect_leaks=0 ctest --test-dir build-sanitize --output-on-failure
```

The optional local acceptance check copies song 369, representative SATB songs,
and 162/es into temporary storage before editing them. It requires those catalog
files explicitly and leaves the originals untouched:

```sh
OPE_ACCEPTANCE_SONGS_DIR=/path/to/OP-songs QT_QPA_PLATFORM=offscreen \
  XDG_CONFIG_HOME="$(mktemp -d)" XDG_DATA_HOME="$(mktemp -d)" \
  build/tests/UiWorkflowTests localCatalogAcceptance
```

Set `OPE_REVIEW_DIR` to a scratch directory to capture the compact/large windows
and score screenshots. [The clef validation record](docs/clef-support-validation.md)
records the implementation checks and known baseline differences.

`FormatTests` and `DocumentTests` are ports of the unit tests in OpenPsalm's
`src/seed/` — where they disagree with the Rust seeder, the seeder is right and
this program has a bug. `CorpusTests` runs the whole round-trip and validation
suite against a real songs directory; set `OPE_SONGS_DIR` to point it somewhere,
or let it find `../OpenPsalm/songs` beside this repo. Without one it skips.

## Layout

```
src/core/     the format: TOML spans, note tokens, lyric slots, rules, playback
src/cli/      the headless checker
src/app/      the open document, its undo stack, and its findings
src/audio/    the built-in synth and the transport
src/ui/       score, lyrics, panels, dialogs
tests/        unit tests plus the corpus gate
```

`src/core` depends only on QtCore, so the whole format layer runs headless.
