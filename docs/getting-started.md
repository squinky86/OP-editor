# Getting started with OpenPsalm Editor

This guide takes a new user from an empty installation to a safely saved song.
OpenPsalm Editor (OPE) edits the TOML source files used by OpenPsalm; it does not
keep a separate song database. The editable Source pane is the source of truth.

## 1. Choose where the songs come from

OPE supports a managed snapshot or a directory you manage yourself. Both look
the same in the song browser, but updating them is intentionally different.

### Managed snapshot: simplest first setup

Choose **File ▸ Download Latest OP-songs…**. The confirmation dialog shows the
exact application-data directory that will be used. Read that path before
continuing.

OPE then performs these steps:

1. Resolves the exact commit at the head of the public OP-songs `main` branch,
   including its full SHA and commit date.
2. Downloads the ZIP for that immutable commit—not a moving branch URL—and
   keeps it in a temporary staging directory. The current corpus has
   not changed yet.
3. Rejects paths that could escape the staging directory, links and special
   files, more than 10,000 entries, individual files over 32 MiB, a download
   over 32 MiB, or more than 256 MiB of expanded data.
4. Parses every discovered base song and translation.
5. Confirms that saving each untouched TOML would produce identical bytes.
6. Regenerates every notation token and confirms that it means the same thing
   after parsing again.
7. Runs all error, warning, and informational validation rules. Translation
   overlays are checked after merging them with their base song, as the
   OpenPsalm seeder sees them.
8. Installs only if there are no parse failures, round-trip changes, notation
   mismatches, or validation errors.

The installed `.openpsalm-snapshot.json` records the source branch, full commit
SHA, commit date, “current as of” time, requested and final download URLs, UTC
download time, HTTP ETag, archive SHA-256, archive root, and OPE version. The
commit date says when upstream changed; “current as of” says when OPE last
successfully confirmed that this exact commit was still OP-songs HEAD.

When the managed corpus is selected, OPE checks HEAD automatically at startup
and every six hours while it remains open. If the installed SHA still matches,
the Songs dock displays the abbreviated SHA and refreshed “current as of” time.
If HEAD changed, the update button becomes yellow and says **Update OP-songs…**;
the text and tooltip show both SHAs and the check time, so color is never the
only indication. A failed network check leaves the installed corpus untouched
and continues to show its last known freshness. OPE never installs an update
automatically—you must choose the update command and confirm the destination.

If this is an update, OPE moves the old directory to a sibling path ending in
`.backup-YYYYMMDD-HHMMSS`. It does not merge the download with local edits. If
activation of the new directory fails, OPE attempts to restore the old one.

Warnings do not block a snapshot because the current corpus intentionally has
style findings that are not seed failures. The completion message states the
number of warnings; errors always block installation.

### Existing checkout: best for Git users

Press **Folder…** in the Songs dock, or choose **File ▸ Preferences…**, and pick
the OP-songs repository root. Pick the directory containing `1/`, `2/`, and the
other numbered directories—not a particular numbered directory and not a
`song.toml` file.

OPE never runs Git commands on this directory. Pull, branch, diff, commit, and
restore operations remain under your control. Press **F5** after pulling or
making changes outside OPE.

The managed-download command always targets OPE's application-data directory.
It does not overwrite the external directory selected in Preferences.

## 2. Open and inspect a song

Use the search box in the Songs dock. Search by title, subtitle, or exact song
number, then click the result.

- **Score** shows notation and red measure-total errors. Click a note to select
  it; the Inspector edits the selected part.
- **Lyrics** edits global and per-part text and shows lyric slots aligned with
  notes. The alignment grid is the safest place to diagnose a missing or extra
  syllable.
- **Source** edits the exact bytes OPE will write, with TOML syntax highlighting
  and word wrapping. Valid source edits immediately update Score, Lyrics, Song,
  and Inspector. Invalid TOML stays visible to repair, but Save and structured
  editing pause until it is fixed or reverted.
- **Problems** is the third right-column tab beside Song and Inspector. It lists
  rule IDs, severity, location, and explanation. Its tab turns yellow for
  information, amber for warnings, and red for errors. Clicking a
  navigable finding moves to its note or lyric slot.

### Small notes

Select a main note or rest and open **Inspector ▸ Small notes**. Choose **Add**
to start a run at the selection, then type the notes in the second column.
Double-click a small teal note in the score to edit its run. A single click
selects the main note where the run begins.

In song 1283, *Lifted*, the soprano and tenor each have a run at the start of
measure 8. The soprano part contains this line after its `notes` block.

```toml
small_notes = { "8:0" = "e'4( fis'4 gis'4 a'4 b'4 d''4)" }
```

The first measure is 1 and the first tick is 0. A quarter note lasts 16 ticks.
Use single pitches and rests with durations `1`, `2`, `4`, `8`, or `16`, dots,
ties, solid slurs, and beams. Each run must end on a main note boundary in
the same bar. Avoid spacers, breves, overlapping runs in one voice, and runs
that cross a chorus or coda start.

Small notes transpose with the part. The main line determines lyrics, playback,
and phrase break positions. A translation inherits each part's runs until you
edit them. Remove all rows to hide the runs in that translation (`small_notes = {}`).
Choose **Inherit from base** to follow the base song again.

### Breves and recitation

Select a note and press **0**, or choose **breve** under **Inspector ▸ Duration**.
A breve uses `0` in the source and lasts two whole notes. Inspector also edits
dots, the breve scale, and the number of source syllables sung on that onset.
Notes, chords, rests, and spacers support breve durations; only sounding notes
and chords can have a syllable count.

Song 839, *For All the Saints*, uses `b'0@7` for seven recited syllables and
`a'0*1/2@2` for two syllables over a whole note's duration. The suffix order is
dots, `*N/D` (or `*N`), `@count`, then ordinary markings. The score preserves
the Aiken shape with paired breve side bars, including on scaled breves.
Playback holds one note for the scaled duration; the count changes lyric
consumption, not note timing.

For a whole-bar hold, enter the breve as the only onset in its bar in **Source**.
Write `=` alone in each bar it covers after that, in every part. Song 894 opens
with `g'0@12 | = | fis'2 g'2` in 4/4. The twelve syllables share one attack
across bars 1 and 2, and the first half note starts bar 3. The score hides the
interior barline and keeps the entire hold on one system. Inspector shows the
range when you select the breve.

A pitched note or chord can span bars in meters with denominator 1, 2, 4, 8
or 16. Its duration, including dots and scale, must fill the marked bars
exactly. The meter may change on the onset or after the release. In the
example, `2:64` and `3:0` both mark the release, while `1:64` and `2:0`
fall inside the note.
The break shortcut, score ruler and lyric grid use the authored bar numbers.

The alignment grid puts a recitation in one cell. Edit its text while retaining
the syllable count and any internal ` -- ` separators. To change the count,
edit the verse text and Inspector's **Syllables** value together. Shared text
such as `@s1` remains editable on its own lyric card. Translation edits preserve
the base song and inherit unedited voices.

Parts containing breves require lyrics to match each section's exact syllable
capacity. Scaling applies after dots and must produce a positive whole number
of sixteenth notes. Problems reports invalid scales, recitations consuming `_`,
section boundaries inside recitations, and unsupported ties, slurs, beams,
internal phrase breaks or row resets. Breves cannot appear in explicit tuplets.
Changing a breve to an ordinary duration clears its scale and recitation count;
Undo restores them.

## 3. Make and validate an edit

Edit through Score, Lyrics, Source, Song, or Inspector. The window title
and language tab gain a dot when that language has unsaved work. Translations
have independent dirty state and undo history.

Use **Song → Headnote** for a dedication, inscription, source line, or epigraph
printed with the title. Copy the plain text exactly, including spelling and
punctuation. Press Enter for a line break. The editor saves it as `\n` in TOML.
Use **Commentary** for editorial notes in HTML.

Translations inherit the base headnote. Edit it to supply a translation, clear
the text to hide it in that language, or click **Inherit** to restore the base
text. Clearing the headnote on the base song removes the field.

To move a song into another key, press **Convert…** beside Key in the Song
tab, or choose **Edit ▸ Convert to another key…**. Select a target key and
direction, then press **Transpose**. Every voice moves by the same interval,
including chords and accidentals. Major/minor mode, rhythms, lyrics, and phrase
breaks are preserved. The Key selector itself remains a metadata edit.
Transposing a translation copies its inherited notes into that translation;
transposing the base song also affects translations that inherit its notes and
key. Undo restores the entire conversion in one step.

Use **Song → Interleave verses** for call-and-response lyrics. **On — by verse**
writes `interleave_verse_lyrics = true`, grouping each verse's lead and response
rows together in the score. **Off — by voice** writes `false`. **Default (off)**
omits the field; in translations this choice shows **Inherited (on/off)** and
follows the base song. An explicit On or Off overrides the base setting.
Choose **View → Show all verses under the staff** to compare the row order.
Interleaved rows from the first two staves share the space between them;
additional staves retain their own lyric blocks. Each row follows its own
voice's notes. The editor still shows authored lyric sections, including
separate chorus/coda rows; OpenPsalm's sheet-score exporter handles final
convergence and echo splicing. Lyric text and playback are unchanged.

To arrange an older file consistently, press **Standardize TOML** in Source.
The order is identity and copyright, key/metre/tempo, verse settings, the three
phrase-break fields, commentary, convergence and interleaving, metre changes,
parts in voice order with their lyric overrides, then global lyrics. Numbered lyrics and shared
sections sort numerically. Comments, unknown fields, and authored values are
retained. The button is disabled when the file is already standardized or Source
has an uncommitted draft. Standardization is one Undo step and requires Save to
write it to disk.

Watch the Problems tab while editing. An **Error** means the song may not seed
or may seed incorrectly. OPE allows an explicit “Save anyway” for recovery and
expert work, but such a file is not ready to contribute. A **Warning** identifies
a likely style or consistency problem that needs judgment. **Info** documents
preserved or unusual structure.

For a terminal or CI check, run:

```sh
ope-check --check /path/to/OP-songs --errors-only
```

A contribution-ready corpus has zero parse failures, round-trip changes,
re-emission mismatches, and errors. Warnings should be reviewed, not blindly
suppressed.

### Clefs, voice roles and new songs

**File ▸ New Song** offers SATB (the default), TTBB and Single voice. TTBB
creates Tenor1/Tenor2 on staff 1 with tenor clef and Baritone/Bass on staff 2
with bass clef. The preset writes ordinary part fields; there is no arrangement
flag and it does not convert existing songs. Song 369, “Hide Me, Lord, in Thy
Pavilion!”, is an existing TTBB example.

Select a note or choose its part directly in **Inspector**. The part selector
also works when invalid clef metadata prevents score placement. Clef choices are:

| Clef | Reference | Sounding bottom line |
|---|---|---|
| Treble (`treble`) | G on line 2 | E4 |
| Bass (`bass`) | F on line 4 | G2 |
| Treble 8vb (`treble_8`) | G on line 2, octave 8 below | E3 |
| Alto (`alto`) | C4 on line 3 | F3 |
| Tenor (`tenor`) | C4 on line 4 | D3 |

Lines are counted from the bottom. Notes encode **absolute sounding pitch**:
`c` = C3/MIDI 48, `c'` = C4/MIDI 60. A clef edit moves notes on the screen;
their stored and played pitches stay the same. Song 369 has already had its
octave repair. Baritone is a role using bass clef, not a supported clef name;
bare `C` is also unsupported.

Roles are `soprano`, `alto`, `tenor`, `bass`, `tenor1`, `tenor2`, `baritone`.
Roles identify voices independently of table names, clefs and pitch crossings.
Tenor I and II are distinct; `tenor` still names the SATB tenor. Suppression and
splice targets use those exact normalized role names. Missing targets produce
findings and retain the authored lyrics. Custom roles remain editable with a
warning. Recognized role/clef values are interpreted without regard to case or
surrounding spaces, while unchanged source bytes are retained.

Parts explicitly sharing a positive staff number must have the same effective
clef. An omitted clef means treble; an omitted staff means a separate staff.
An invalid or conflicting staff shows a diagnostic instead of guessed notation.
Clef changes affect only the chosen part, including in a translation. Change its
partner deliberately if they should continue sharing a staff.

**Alt+Up/Down** follows visible staff/voice order and keeps the musical beat
when rhythms differ. At a shared unison, click either stem or click the common
notehead again to select the other voice. Lyrics with different words or timing
have separate score rows; identical rows on the same staff share space. Lyrics
editors keep their exact TOML table identities and pending text during role edits.

### Playback monitoring

The transport labels TTBB voices **T1**, **T2**, **Bar**, **Bass**. Uncheck a voice
to mute it; repeated roles retain their individual part names and mute state.
Unchecking every part produces silence. Clefs never transpose audio.

Tempo marks belong to one authored lead: the first part in the order
Soprano, Tenor I, Alto, Tenor II, Tenor, Baritone, Bass, then custom roles.
Within a role, numeric suffixes sort numerically (Bass, Bass2, Bass10). This is
normally Soprano for SATB and Tenor I for TTBB. Muting the lead preserves its
tempo map. Markers on another part are reported and do not take over playback.
Ramps use the website's eight MIDI tempo steps, reach the target on the final
note's onset, and restore the song tempo after that note.

The gradual mark **poco rit.** (`\pocorit`), used in song 817, slows to 80% of
the active tempo. Ordinary `\rit`, `\ritard`, and `\rall` slow to 60%;
`\accel` and `\string` speed up to 140%. These marks appear in italics above
the staff. A preceding step mark supplies the active tempo for the slowdown.

Select a note, rest, or spacer and use **Inspector → Tempo mark** to add a
gradual change, **a tempo**, or a step mark. Step marks appear in bold above
the staff. Playback switches to the indicated percentage of the song's base
tempo at the start of the marked note.

| Mark | Base tempo |
|---|---|
| Largo | 60% |
| Lento | 70% |
| Adagio | 75% |
| Andante | 85% |
| Moderato | 100% |
| Allegretto | 115% |
| Allegro | 130% |
| Vivace | 145% |
| Presto | 160% |
| ♩ = ♩. (`\dottedbeat`) | 150% |

Choose **♩ = ♩. (150%)** on the lead note where the dotted-quarter pulse begins.
Song 961 marks the beamed pickup to its 12/8 chorus with `fis'8@c[\\dottedbeat`
in its TOML basic string. The quarter-note tempo changes from 96 to 144 BPM, so
each new dotted quarter lasts as long as the old quarter.

**End tempo mark** writes `\spanend` and restores the base tempo after that
note. A new mark on the same terminating note takes over at its onset; the
existing combined `\spanend\atempo` restores after the note. Without an end,
a step mark continues to the next mark or the end of the song. A following
`\rit` slows down from that held tempo. The transport's tempo override scales
the whole performance. Changes support Undo and are written to disk on Save.

In Source, write a dynamic after ordinary note flags, followed by any starting
tempo mark and then a hairpin: `c'4@c%f\allegro\<`. Double each backslash inside
TOML basic strings (`"…"` or `"""…"""`); literal strings (`'''…'''`) use single
backslashes. Inspector and Score edits handle this escaping automatically.

OPE plays the authored stream once for monitoring; verse selection chooses the
displayed lyrics. Existing differences from website playback remain: hairpins
use a simple per-event velocity ramp, staccato retains the full note duration,
and fine tuplets round to the editor's 48 ticks per quarter. The playback cursor
interpolates within each measure. MIDI/MP3 export and its full performance
rendering remain website features. Tempo tests compare a synthetic TTBB span
with the current website exporter, including a muted lead and differing rhythms.

## 4. Save without losing external work

Choose **Save Current** for the selected language or **Save All** for every dirty
language. OPE compares the file on disk with the exact bytes originally opened
immediately before saving. If another program changed or deleted that file, OPE
stops and asks before overwriting. Cancel and compare/reload unless you are sure
the external version is no longer needed.

Writes use an atomic replacement file on the destination filesystem. New songs
and translations remain only in memory until the first explicit save; cancelling
their dialogs creates no directories.

## 5. Recover or remove a managed corpus backup

Choose **File ▸ Manage OP-songs Backups…** or the **Backups…** button in the
Songs dock. The list shows each backup's full path, abbreviated commit SHA,
commit date, and “current as of” time when its metadata is available.

To restore, select a backup and choose **Restore selected…**. OPE reruns the
complete parser, byte-round-trip, note re-emission, and validation suite with
visible progress. You may cancel between files; cancellation changes nothing.
Only a passing backup can become active. The corpus it replaces is retained as
another timestamped backup, so restore is itself reversible.

**Delete selected permanently…** removes only the explicitly selected sibling
backup after a second confirmation. It cannot be undone. Prefer restoring or
keeping a backup until you are certain it is no longer needed.

## Where to learn the song format

The authoritative references live in OP-songs:

- [Song TOML format](https://github.com/squinky86/OP-songs/blob/main/docs/song-toml-format.md)
- [Song style guide](https://github.com/squinky86/OP-songs/blob/main/docs/song-style-guide.md)

The format guide explains syntax. The style guide explains which valid
construct to choose for melismas, ties, lyric slots, phrase breaks, dynamics,
translations, and other musical decisions.
