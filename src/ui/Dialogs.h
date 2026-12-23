// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com
//
// Starting a new song, adding a translation, editing the time-signature map,
// preferences, and the dialog that refuses to open a file whose TOML does not
// parse. The song list is not here: it is a panel, in SongBrowser.h.

#pragma once

#include "core/Library.h"
#include "core/Song.h"
#include "core/Transpose.h"

#include <QDialog>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QTableWidget;
QT_END_NAMESPACE

namespace ope::ui {

QPlainTextEdit *makeHeadnoteEditor(QWidget *parent);

class TransposeDialog : public QDialog {
    Q_OBJECT
public:
    explicit TransposeDialog(const SongDocument &song, QWidget *parent = nullptr);
    [[nodiscard]] QString targetKey() const;
    [[nodiscard]] TransposeDirection direction() const;

private:
    QComboBox *m_target = nullptr;
    QComboBox *m_direction = nullptr;
};

/// Collects what a new song needs to be seedable, and nothing more.
class NewSongDialog : public QDialog {
    Q_OBJECT
public:
    explicit NewSongDialog(Library *library, QWidget *parent = nullptr);

    [[nodiscard]] SongDocument buildDocument() const;
    [[nodiscard]] QString targetPath() const;

private:
    Library *m_library = nullptr;
    int m_localDraftId = 0;
    QLineEdit *m_title = nullptr;
    QLineEdit *m_subtitle = nullptr;
    QPlainTextEdit *m_headnote = nullptr;
    QComboBox *m_key = nullptr;
    QSpinBox *m_numerator = nullptr;
    QComboBox *m_denominator = nullptr;
    QSpinBox *m_tempo = nullptr;
    QSpinBox *m_verses = nullptr;
    QSpinBox *m_measures = nullptr;
    QComboBox *m_arrangement = nullptr;
    QLineEdit *m_wordsBy = nullptr;
    QLineEdit *m_musicBy = nullptr;
};

/// Picks a language for a new `song_{lang}.toml`, and says plainly that the
/// code must also be registered in OpenPsalm's src/i18n.rs.
class TranslationDialog : public QDialog {
    Q_OBJECT
public:
    TranslationDialog(const SongDocument &base, const QStringList &existing,
        QWidget *parent = nullptr);

    [[nodiscard]] QString languageCode() const;
    [[nodiscard]] bool copyBaseVerses() const;
    [[nodiscard]] SongDocument buildOverlay() const;

private:
    void updateWarning();

    const SongDocument &m_base;
    QStringList m_existing;
    QComboBox *m_language = nullptr;
    QLineEdit *m_title = nullptr;
    QCheckBox *m_copyVerses = nullptr;
    QCheckBox *m_templateCopyrights = nullptr;
    QLabel *m_warning = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
};

class SmallNotesDialog : public QDialog {
    Q_OBJECT
public:
    SmallNotesDialog(const SongDocument &song, const Part &part, PhraseBreak selected,
        bool inherited, QWidget *parent = nullptr);
    /// After acceptance, nullopt restores inheritance, an empty map hides the runs.
    [[nodiscard]] std::optional<SmallNotes> runs() const { return m_runs; }

private:
    void apply();
    SongDocument m_song;
    QString m_partName;
    QTableWidget *m_table = nullptr;
    QLabel *m_error = nullptr;
    std::optional<SmallNotes> m_runs;
};

/// Edits `[[time_sig_changes]]`: the measure a metre change starts at, the new
/// metre, and how many measures it lasts. Five songs in the corpus use it, and
/// a wrong entry makes every measure in its range fail tick validation.
class TimeSigChangesDialog : public QDialog {
    Q_OBJECT
public:
    TimeSigChangesDialog(QList<TimeSigChange> changes, int measureCount,
        QWidget *parent = nullptr);

    [[nodiscard]] QList<TimeSigChange> changes() const;

private:
    void addRow(const TimeSigChange &change);

    QTableWidget *m_table = nullptr;
    int m_measureCount = 1;
};

class PreferencesDialog : public QDialog {
    Q_OBJECT
public:
    explicit PreferencesDialog(QString songsRoot, QWidget *parent = nullptr);
    [[nodiscard]] QString songsRoot() const;

private:
    QLineEdit *m_root = nullptr;
};

/// Shows a TOML syntax error with the offending line and a caret. A file that
/// does not parse is not opened at all.
void showParseError(QWidget *parent, const LoadError &error);

void showAbout(QWidget *parent);

} // namespace ope::ui
