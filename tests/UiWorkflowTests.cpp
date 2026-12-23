// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com

#include "Fixtures.h"

#include "app/Session.h"
#include "core/CorpusSnapshot.h"
#include "ui/CorpusBackupDialog.h"
#include "ui/Dialogs.h"
#include "ui/LyricsPanel.h"
#include "ui/MainWindow.h"
#include "ui/Panels.h"
#include "ui/ScoreView.h"
#include "ui/SongBrowser.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFontDatabase>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSplitter>
#include <QSpinBox>
#include <QStatusBar>
#include <QStyleOptionSpinBox>
#include <QSettings>
#include <QSyntaxHighlighter>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTabWidget>
#include <QTreeWidget>
#include <QWheelEvent>
#include <QToolButton>
#include <QUndoStack>
#include <QtMath>

using namespace ope;
using namespace ope::fixtures;
using namespace ope::ui;

namespace {

void write(const QDir &dir, const QString &name, const QByteArray &contents)
{
    QFile file(dir.filePath(name));
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(file.errorString()));
    QCOMPARE(file.write(contents), contents.size());
}

QPlainTextEdit *editorWithText(QWidget &parent, const QString &text)
{
    for (QPlainTextEdit *editor : parent.findChildren<QPlainTextEdit *>()) {
        if (editor->toPlainText() == text)
            return editor;
    }
    return nullptr;
}

QLineEdit *lineEditWithText(QWidget &parent, const QString &text)
{
    for (QLineEdit *editor : parent.findChildren<QLineEdit *>()) {
        if (editor->text() == text)
            return editor;
    }
    return nullptr;
}

} // namespace

class UiWorkflowTests : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void addSmallRunToInheritedPart()
    {
        QTemporaryDir dir;
        const QByteArray base = "title = 'Cues'\n[parts.Solo]\nnotes = 'c2 d2'\n"
            "small_notes = { '1:0' = 'c4( d4)' }\n";
        write(QDir(dir.path()), "song.toml", base);
        write(QDir(dir.path()), "song_es.toml", "title = 'Spanish'\n");
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        session.setCurrentLanguage("es");
        InspectorPanel inspector(&session);
        session.setSelection({0, 0, 1});
        QTimer::singleShot(0, &inspector, [&] {
            auto *dialog = inspector.findChild<SmallNotesDialog *>();
            QVERIFY(dialog);
            QTimer::singleShot(2000, dialog, &QDialog::reject);
            dialog->findChild<QPushButton *>("addSmallRun")->click();
            auto *table = dialog->findChild<QTableWidget *>();
            QCOMPARE(table->rowCount(), 2);
            QCOMPARE(table->item(1, 0)->text(), "1:32");
            auto *editor = table->findChild<QLineEdit *>();
            QVERIFY(editor);
            QTest::keyClicks(editor, "e16[ f16 g8] a4");
            QTest::keyClick(editor, Qt::Key_Return);
            QCoreApplication::processEvents();
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        inspector.findChild<QPushButton *>("partSmallNotes")->click();
        const auto *part = session.document().part(u"Solo");
        QVERIFY(part && !part->notes.present() && part->smallNotes.present());
        QCOMPARE(part->smallNotes->value("1:0"), "c4( d4)");
        QCOMPARE(part->smallNotes->value("1:32"), "e16[ f16 g8] a4");
        QCOMPARE(session.currentBytes("en"), base);
        ScoreView view(&session);
        view.resize(420, 280);
        view.show();
        QCoreApplication::processEvents();
        view.viewport()->grab();
        QCOMPARE(view.eventBoxes().size(), 8);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), "title = 'Spanish'\n");
    }

    void smallNotesInScoreAndInspector()
    {
        QFile fixture(QFINDTESTDATA("fixtures/small-notes-1283.toml"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        const auto original = fixture.readAll();
        QTemporaryDir dir;
        write(QDir(dir.path()), "song.toml", original);
        write(QDir(dir.path()), "song_es.toml", "title = 'Spanish'\n");
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        ScoreView score(&session);
        InspectorPanel inspector(&session);
        connect(&score, &ScoreView::requestSmallNotesEdit, &inspector, &InspectorPanel::editSmallNotes);
        QSignalSpy lyrics(&score, &ScoreView::requestLyricEdit);
        score.resize(1100, 1200);
        score.show();
        QCoreApplication::processEvents();
        score.viewport()->grab();
        QList<EventBox> cues;
        for (const auto &box : score.eventBoxes()) {
            if (!box.smallNoteKey.isEmpty()) {
                QCOMPARE(box.smallNoteKey, "8:0");
                QCOMPARE(box.eventIndex, 0);
                QCOMPARE(box.measureIndex, 7);
                cues.append(box);
            }
        }
        QCOMPARE(cues.size(), 12);
        QCOMPARE(session.effectiveDocument().parts.at(cues.first().partIndex).name, "Soprano");
        QCOMPARE(session.effectiveDocument().parts.at(cues.last().partIndex).name, "Tenor");
        for (const auto &system : score.systems()) {
            for (const auto &bar : system.measures) {
                if (bar.index == 7) {
                    QVERIFY(bar.ticksMatch);
                    QCOMPARE(bar.grid.ticks.size(), 6);
                    QCOMPARE(bar.grid.mainTicks.size(), 3);
                    QVERIFY(!bar.grid.mainTicks.contains(ticks::Quarter));
                }
            }
        }

        QTimer::singleShot(0, &inspector, [&] {
            auto *dialog = inspector.findChild<SmallNotesDialog *>();
            QVERIFY(dialog);
            QTimer::singleShot(1000, dialog, &QDialog::reject);
            auto *table = dialog->findChild<QTableWidget *>();
            auto *ok = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
            QCOMPARE(table->currentRow(), 0);
            QCOMPARE(table->item(0, 0)->text(), "8:0");
            table->item(0, 1)->setText("a'4");
            ok->click();
            QVERIFY(dialog->isVisible());
            table->item(0, 1)->setText("a'2.( b'2.)");
            ok->click();
        });
        QTest::mouseDClick(score.viewport(), Qt::LeftButton, Qt::NoModifier, cues.at(2).head.toPoint());
        QCOMPARE(lyrics.count(), 0);
        QByteArray expected = original;
        expected.replace("e'4( fis'4 gis'4 a'4 b'4 d''4)", "a'2.( b'2.)");
        QCOMPARE(session.currentBytes(), expected);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), original);
        session.undoStack()->redo();
        QCOMPARE(session.currentBytes(), expected);

        session.setCurrentLanguage("es");
        session.setSelection({cues.first().partIndex, 7, 0});
        auto *button = inspector.findChild<QPushButton *>("partSmallNotes");
        QVERIFY(button && button->isEnabled());
        QTimer::singleShot(0, &inspector, [&] {
            auto *dialog = inspector.findChild<SmallNotesDialog *>();
            QVERIFY(dialog);
            QTimer::singleShot(1000, dialog, &QDialog::reject);
            auto *table = dialog->findChild<QTableWidget *>();
            QCOMPARE(table->item(0, 1)->text(), "a'2.( b'2.)");
            dialog->findChild<QPushButton *>("removeSmallRun")->click();
            QCOMPARE(table->rowCount(), 0);
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        button->click();
        QVERIFY(session.currentBytes().contains("small_notes = {}"));
        QVERIFY(!session.currentBytes().contains("\nnotes = "));
        QVERIFY(session.effectiveDocument().part(u"Soprano")->smallNotes->isEmpty());
        QCOMPARE(session.currentBytes("en"), expected);
        QVERIFY(session.save());
        QTimer::singleShot(0, &inspector, [&] {
            auto *dialog = inspector.findChild<SmallNotesDialog *>();
            QVERIFY(dialog);
            dialog->findChild<QPushButton *>("inheritSmallNotes")->click();
        });
        button->click();
        QVERIFY(!session.currentBytes().contains("small_notes"));
        QCOMPARE(session.effectiveDocument().part(u"Soprano")->smallNotes->value("8:0"), "a'2.( b'2.)");
    }

    void breveInspectorScoreAndLyricsPreserveSong839()
    {
        QFile fixture(QFINDTESTDATA("fixtures/breve-839.toml"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        const QByteArray original = fixture.readAll();
        QTemporaryDir dir;
        write(QDir(dir.path()), "song.toml", original);
        write(QDir(dir.path()), "song_es.toml", "title = 'Spanish'\n");
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        ScoreView score(&session);
        InspectorPanel inspector(&session);
        LyricsPanel lyrics(&session);
        const int soprano = static_cast<int>(std::find_if(session.effectiveDocument().parts.begin(),
            session.effectiveDocument().parts.end(), [](const Part &p) { return p.name == "Soprano"; })
            - session.effectiveDocument().parts.begin());
        session.setSelection({soprano, 0, 0});
        auto *duration = inspector.findChild<QComboBox *>("noteDuration");
        auto *numerator = inspector.findChild<QSpinBox *>("noteScaleNumerator");
        auto *denominator = inspector.findChild<QSpinBox *>("noteScaleDenominator");
        auto *count = inspector.findChild<QSpinBox *>("noteSyllableCount");
        QVERIFY(duration && numerator && denominator && count);
        QCOMPARE(duration->currentData().toInt(), 0);
        QCOMPARE(count->value(), 7);
        QVERIFY(count->isEnabled());
        QCOMPARE(session.currentBytes(), original);
        score.resize(1000, 800);
        score.show();
        QCoreApplication::processEvents();
        score.viewport()->grab();
        QVERIFY(!score.eventBoxes().isEmpty());
        for (const auto &box : score.eventBoxes()) {
            if (box.measureIndex == 0)
                QVERIFY(box.stem.isNull());
        }
        QCOMPARE(countBySeverity(session.findings(), Severity::Error), 0);
        QTest::keyClick(&score, Qt::Key_Right);
        QCOMPARE(session.selection().measureIndex, 2);
        QTest::keyClick(&score, Qt::Key_Left);
        QCOMPARE(session.selection().measureIndex, 0);
        QTest::keyClick(&score, Qt::Key_B, Qt::ControlModifier);
        QVERIFY(session.phraseBreakAt({2, 64}) == BreakKind::Required);
        QVERIFY(session.phraseBreakAt({3, 0}) == BreakKind::Required);
        QCOMPARE(countBySeverity(session.findings(), Severity::Error), 0);
        const auto system = score.systems().first();
        QCOMPARE(system.lastMeasure, 1);
        const auto &hold = system.measures.first();
        QTest::mouseClick(score.viewport(), Qt::LeftButton, Qt::NoModifier,
            QPoint(qRound(hold.x + 0.75 * hold.width), qRound(system.rulerTop)));
        QVERIFY(!session.phraseBreakAt({2, 64}));
        QCOMPARE(session.currentBytes(), original);
        QTest::keyClick(&score, Qt::Key_Up);
        QVERIFY(session.currentBytes().contains("c''0@7 | = | b'2 a'2"));
        QCOMPARE(session.selectedEvent()->lyricSyllableCount, 7);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), original);
        QTest::keyClick(&score, Qt::Key_4);
        QCOMPARE(session.selectedEvent()->duration.base, 4);
        QCOMPARE(session.selectedEvent()->lyricSyllableCount, 1);
        QVERIFY(!count->isEnabled());
        session.undoStack()->undo();
        QTest::keyClick(&score, Qt::Key_0);
        QCOMPARE(session.currentBytes(), original);
        session.setSelection({soprano, 12, 0});
        QCOMPARE(denominator->value(), 2);
        QCOMPARE(count->value(), 2);
        denominator->setValue(4);
        QCOMPARE(session.selectedEvent()->playedTicks(), 96);
        QVERIFY(session.currentBytes().contains("a'0*1/4@2"));
        session.undoStack()->undo();
        QCOMPARE(denominator->value(), 2);
        count->setValue(3);
        QCOMPARE(session.selectedEvent()->lyricSyllableCount, 3);
        QVERIFY(countBySeverity(session.findings(), Severity::Error) > 0);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), original);
        QTest::keyClick(&score, Qt::Key_R);
        QCOMPARE(session.selectedEvent()->lyricSyllableCount, 1);
        QVERIFY(!count->isEnabled());
        session.undoStack()->undo();

        lyrics.focusSlot("Soprano", 0);
        auto *grid = lyrics.findChild<QTableWidget *>();
        QVERIFY(grid);
        QCOMPARE(grid->columnCount(), 15);
        QCOMPARE(grid->item(0, 0)->data(Qt::UserRole).toInt(), 2);
        QCOMPARE(grid->item(0, 0)->data(Qt::UserRole + 1).toInt(), 64);
        QCOMPARE(grid->item(2, 0)->text(), QStringLiteral("For all the saints who from their"));
        grid->item(2, 0)->setText("For all Thy saints who from their");
        QVERIFY(session.currentBytes().contains("For all Thy saints who from their la -- bors rest,"));
        QCOMPARE(countBySeverity(session.findings(), Severity::Error), 0);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), original);
        // Shared recitation text must be edited on its own card.
        QSignalSpy status(&lyrics, &LyricsPanel::statusMessage);
        grid->item(2, 12)->setText("Glo -- ry");
        QCOMPARE(session.currentBytes(), original);
        QVERIFY(!status.isEmpty());

        session.setCurrentLanguage("es");
        session.setSelection({soprano, 12, 0});
        numerator->setValue(2);
        QVERIFY(session.currentBytes().contains("a'0*2/2@2"));
        QVERIFY(!session.currentBytes().contains("[parts.Alto]"));
        QVERIFY(session.save());
        QCOMPARE(session.selectedEvent()->duration, (Duration {0, 0, 1, 1}));
        session.setCurrentLanguage("en");
        QCOMPARE(session.currentBytes(), original);
    }

    void song839RendersAtCompactAndLargeSizes()
    {
        QFile fixture(QFINDTESTDATA("fixtures/breve-839.toml"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        QTemporaryDir dir;
        write(QDir(dir.path()), "song.toml", fixture.readAll());
        MainWindow window;
        window.openPath(dir.filePath("song.toml"));
        window.show();
        auto *score = window.findChild<ScoreView *>();
        QVERIFY(score);
        score->setShowAllVerses(true);
        const QString review = qEnvironmentVariable("OPE_REVIEW_DIR");
        for (const QSize &size : {QSize(1000, 760), QSize(1600, 1100)}) {
            window.resize(size);
            QCoreApplication::processEvents();
            const auto shot = window.grab();
            QVERIFY(!shot.isNull());
            QVERIFY(!score->eventBoxes().isEmpty());
            for (const auto &system : score->systems()) {
                for (const auto &measure : system.measures) {
                    QVERIFY(measure.ticksMatch);
                    if (measure.index < 12 && measure.index % 4 == 0)
                        QCOMPARE(measure.lastIndex, measure.index + 1);
                    else
                        QCOMPARE(measure.lastIndex, measure.index);
                }
            }
            if (!review.isEmpty())
                QVERIFY(shot.save(QDir(review).filePath(QStringLiteral("839-%1.png").arg(size.width()))));
            auto *details = window.findChild<QTabWidget *>("detailsTabs");
            QVERIFY(details);
            details->setCurrentIndex(1);
            const auto box = score->eventBoxes().first();
            QTest::mouseClick(score->viewport(), Qt::LeftButton, Qt::NoModifier,
                box.head.toPoint() - QPoint(score->horizontalScrollBar()->value(), score->verticalScrollBar()->value()));
            QCoreApplication::processEvents();
            QCOMPARE(window.size(), size);
            QTest::qWait(30); // settle nested form and scroll-area layout requests
            for (const QString &name : {QStringLiteral("noteDuration"), QStringLiteral("noteDots"),
                     QStringLiteral("noteScaleNumerator"), QStringLiteral("noteScaleDenominator"),
                     QStringLiteral("noteSyllableCount")}) {
                const auto *control = window.findChild<QWidget *>(name);
                QVERIFY(control);
                QVERIFY2(control->height() >= control->minimumSizeHint().height(), qPrintable(name));
            }
            if (!review.isEmpty())
                QVERIFY(window.grab().save(QDir(review).filePath(QStringLiteral("839-inspector-%1.png").arg(size.width()))));
            details->setCurrentIndex(0);
        }
    }

    void formatResetShortcutAndFourthRulerLaneAreIndependent()
    {
        QTemporaryDir dir;
        write(QDir(dir.path()), "song.toml", baseSong());
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        ScoreView score(&session);
        score.resize(1100, 800);
        score.show();
        session.setSelection({0, 0, 0});
        QCoreApplication::processEvents();
        QTest::keyClick(&score, Qt::Key_B, Qt::ControlModifier | Qt::AltModifier);
        const auto resets = session.effectiveDocument().nonBreakingFormatResets.valueOr({});
        QCOMPARE(resets.size(), 1);
        QVERIFY(!session.phraseBreakAt(resets.first()));
        QSignalSpy status(&score, &ScoreView::statusMessage);
        QTest::keyClick(&score, Qt::Key_B, Qt::ControlModifier);
        QCOMPARE(session.phraseBreakAt(resets.first()), BreakKind::Required);
        QCOMPARE(status.size(), 1);
        QCOMPARE(status.first().first().toString(),
            QStringLiteral("Phrase break 1:64 (after the Soprano note under the cursor)"));
        QTest::keyClick(&score, Qt::Key_B, Qt::ControlModifier | Qt::AltModifier);
        QVERIFY(!session.formatResetAt(resets.first()));
        QCOMPARE(session.phraseBreakAt(resets.first()), BreakKind::Required);
        QCoreApplication::processEvents();
        const auto system = score.systems().first();
        const auto measure = system.measures.first();
        // First tick, fourth lane; default staff-space size is 7.5 pixels.
        const QPoint point(qRound(measure.x + 1), qRound(system.rulerTop + 3 * 1.3 * 7.5));
        QVERIFY(score.viewport()->rect().contains(point));
        QTest::mouseClick(score.viewport(), Qt::LeftButton, Qt::NoModifier, point);
        QVERIFY(session.formatResetAt({1, 0}));
        QTest::mouseClick(score.viewport(), Qt::LeftButton, Qt::NoModifier, point);
        QVERIFY(!session.formatResetAt({1, 0}));
    }

    void editingHeadnotesInSongsAndTranslations()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, "song.toml", baseSong());
        write(root, "song_es.toml", "title = 'Spanish'\n");
        Session session;
        HeaderPanel panel(&session);
        auto *editor = panel.findChild<QPlainTextEdit *>("songHeadnote");
        auto *inherit = panel.findChild<QPushButton *>("inheritHeadnote");
        QVERIFY(editor && inherit);
        QVERIFY(session.openSong(root.filePath("song.toml")));
        QVERIFY(inherit->isHidden());
        const QString original = QStringLiteral("To my brother,\nCheyenne, Wyo.");
        editor->setPlainText(original);
        QVERIFY(panel.hasPendingEdits());
        panel.commitPendingEdits();
        QVERIFY(session.save());
        QVERIFY(session.currentBytes().contains("headnote = \"To my brother,\\nCheyenne, Wyo.\""));

        session.setCurrentLanguage("es");
        QCOMPARE(editor->toPlainText(), original);
        QVERIFY(!inherit->isHidden() && !inherit->isEnabled());
        auto *title = lineEditWithText(panel, "Spanish");
        QVERIFY(title);
        title->setText("Translation");
        panel.commitPendingEdits();
        QVERIFY(!session.document().headnote.present());
        editor->setPlainText("A mi hermano");
        panel.commitPendingEdits();
        QCOMPARE(session.effectiveDocument().headnote.valueOr({}), QStringLiteral("A mi hermano"));
        QVERIFY(inherit->isEnabled());
        editor->clear();
        panel.commitPendingEdits();
        QVERIFY(session.currentBytes().contains("headnote = \"\""));
        QVERIFY(session.save());
        QVERIFY(editor->toPlainText().isEmpty());
        inherit->click();
        QCOMPARE(editor->toPlainText(), original);
        QVERIFY(!session.document().headnote.present());
        session.undoStack()->undo();
        QVERIFY(editor->toPlainText().isEmpty());
        session.undoStack()->redo();
        QVERIFY(session.save());
        const auto overlay = io::load(root.filePath("song_es.toml"));
        QVERIFY(overlay && !overlay->headnote.present());
        session.setCurrentLanguage("en");
        editor->clear();
        panel.commitPendingEdits();
        QCOMPARE(session.currentBytes(), baseSong());
    }

    void interleavedVerseControlSavesOverridesAndUndo()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, "song.toml", baseSong());
        write(root, "song_es.toml", "title = 'Spanish'\n");
        Session session;
        HeaderPanel panel(&session);
        SourcePanel source(&session);
        auto *control = panel.findChild<QComboBox *>("interleaveVerseLyrics");
        QVERIFY(control);
        QVERIFY(!control->isEnabled());
        QVERIFY(session.openSong(root.filePath("song.toml")));
        QVERIFY(control->isEnabled());
        QCOMPARE(control->currentIndex(), 0);
        QCOMPARE(control->currentText(), QStringLiteral("Default (off)"));
        QCOMPARE(session.currentBytes(), baseSong());
        control->setCurrentIndex(1);
        QCOMPARE(session.document().interleaveVerseLyrics.opt(), std::optional<bool>(true));
        QVERIFY(source.findChild<QPlainTextEdit *>()->toPlainText().contains("interleave_verse_lyrics = true"));
        QCOMPARE(session.undoStack()->count(), 1);
        session.undoStack()->undo();
        QCOMPARE(control->currentIndex(), 0);
        QCOMPARE(session.currentBytes(), baseSong());
        session.undoStack()->redo();
        QCOMPARE(control->currentIndex(), 1);
        QVERIFY(session.save());
        QVERIFY(!session.isDirty());

        session.setCurrentLanguage("es");
        QCOMPARE(control->currentIndex(), 0);
        QCOMPARE(control->currentText(), QStringLiteral("Inherited (on)"));
        auto *title = lineEditWithText(panel, "Spanish");
        QVERIFY(title);
        title->setText("Edited translation");
        panel.commitPendingEdits();
        QVERIFY(!session.document().interleaveVerseLyrics.present());
        // Even an override matching the inherited value is an intentional edit.
        control->setCurrentIndex(1);
        QCOMPARE(session.document().interleaveVerseLyrics.opt(), std::optional<bool>(true));
        control->setCurrentIndex(2);
        QCOMPARE(session.effectiveDocument().interleaveVerseLyrics.opt(), std::optional<bool>(false));
        QCOMPARE(control->itemText(0), QStringLiteral("Inherited (on)"));
        QVERIFY(session.save());
        const auto disabled = io::load(root.filePath("song_es.toml"));
        QVERIFY(disabled);
        QCOMPARE(disabled->interleaveVerseLyrics.opt(), std::optional<bool>(false));
        control->setCurrentIndex(0);
        QVERIFY(!session.document().interleaveVerseLyrics.present());
        QVERIFY(session.effectiveDocument().interleaveVerseLyrics.valueOr(false));
        session.undoStack()->undo();
        QCOMPARE(control->currentIndex(), 2);
        session.undoStack()->redo();
        QCOMPARE(control->currentIndex(), 0);
        QVERIFY(session.save());
        QVERIFY(session.openSong(root.filePath("song_es.toml")));
        QVERIFY(!session.document().interleaveVerseLyrics.present());
        QCOMPARE(control->currentText(), QStringLiteral("Inherited (on)"));

        session.setCurrentLanguage("en");
        control->setCurrentIndex(2);
        QVERIFY(session.save());
        session.setCurrentLanguage("es");
        QCOMPARE(control->currentText(), QStringLiteral("Inherited (off)"));
        control->setCurrentIndex(1);
        QVERIFY(session.effectiveDocument().interleaveVerseLyrics.valueOr(false));
        QCOMPARE(control->itemText(0), QStringLiteral("Inherited (off)"));

        auto *editor = source.findChild<QPlainTextEdit *>();
        QVERIFY(editor);
        editor->setPlainText("title = 'From source'\ninterleave_verse_lyrics = false\n");
        QVERIFY(source.commitPendingEdits());
        QCOMPARE(control->currentIndex(), 2);
        const QByteArray valid = session.currentBytes();
        editor->setPlainText("interleave_verse_lyrics = 'true'\n");
        QVERIFY(!source.commitPendingEdits());
        QCOMPARE(session.currentBytes(), valid);
        QCOMPARE(control->currentIndex(), 2);
    }

    void scoreInterleavesVersesWithTheirOwnTimedVoices_data()
    {
        QTest::addColumn<bool>("ttbb");
        QTest::newRow("satb") << false;
        QTest::newRow("ttbb") << true;
    }

    void scoreInterleavesVersesWithTheirOwnTimedVoices()
    {
        QFETCH(bool, ttbb);
        QTemporaryDir dir;
        QByteArray original = interleavedSong();
        if (ttbb) {
            original.replace("choral_type = \"soprano\"", "choral_type = \"tenor1\"");
            original.replace("choral_type = \"alto\"", "choral_type = \"tenor2\"");
        }
        write(QDir(dir.path()), "song.toml", original);
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        ScoreView score(&session);
        score.resize(1280, 960);
        score.setShowAllVerses(true);
        score.show();
        QCoreApplication::processEvents();
        const auto rowNames = [&](const StaffBox &staff) {
            QStringList names;
            for (const LyricRow &row : staff.lyricRows) {
                const QString name = session.effectiveDocument().parts.at(row.partIndex).name;
                names.append(name + u':' + session.alignment(name).sections.at(row.sectionIndex).key);
            }
            return names;
        };
        QCOMPARE(score.systems().size(), 1);
        QCOMPARE(score.systems().first().staves.size(), 3);
        const QStringList upper { "Soprano:1", "Soprano:2", "Soprano:10", "Soprano:chorus" };
        const QStringList lower { "Bass:1", "Bass:2", "Bass:10", "Bass:chorus" };
        const QStringList descant { "Descant:1", "Descant:2", "Descant:10", "Descant:chorus" };
        QCOMPARE(rowNames(score.systems().first().staves.at(0)), upper);
        QCOMPARE(rowNames(score.systems().first().staves.at(1)), lower);
        QCOMPARE(rowNames(score.systems().first().staves.at(2)), descant);
        session.mutate("Interleave verses", [](SongDocument &doc) {
            doc.interleaveVerseLyrics.set(true);
        });
        const QStringList interleaved { "Soprano:1", "Bass:1", "Soprano:2", "Bass:2",
            "Soprano:10", "Bass:10", "Soprano:chorus", "Bass:chorus" };
        QCOMPARE(rowNames(score.systems().first().staves.at(0)), interleaved);
        QVERIFY(score.systems().first().staves.at(1).lyricRows.isEmpty());
        QCOMPARE(rowNames(score.systems().first().staves.at(2)), descant);
        const auto &lead = session.alignment("Soprano");
        const auto &response = session.alignment("Bass");
        QCOMPARE(lead.lyricSlots.first().tick, 0);
        QCOMPARE(response.lyricSlots.first().tick, ticks::Quarter);

        // Lower-staff words must actually paint in the shared block, after all
        // voices' note positions exist, at the response's delayed onset.
        const QImage image = score.viewport()->grab().toImage();
        const QString review = qEnvironmentVariable("OPE_REVIEW_DIR");
        if (!review.isEmpty()) {
            QVERIFY(QDir().mkpath(review));
            QVERIFY(image.save(QDir(review).filePath(
                QString("interleaved-score-%1.png").arg(QTest::currentDataTag()))));
        }
        const auto &firstStaff = score.systems().first().staves.first();
        const auto bassNote = std::find_if(score.eventBoxes().cbegin(), score.eventBoxes().cend(),
            [&](const EventBox &box) {
                return session.document().parts.at(box.partIndex).name == "Bass"
                    && box.measureIndex == 0 && box.eventIndex == 1;
            });
        QVERIFY(bassNote != score.eventBoxes().cend());
        const qreal ratio = image.devicePixelRatio();
        const qreal baseline = firstStaff.lyricTop + 2.2 * 7.5;
        int ink = 0;
        for (int y = qRound((baseline - 12) * ratio); y < qRound(baseline * ratio); ++y) {
            for (int x = qRound((bassNote->head.x() - 25) * ratio);
                 x < qRound((bassNote->head.x() + 25) * ratio); ++x) {
                if (image.pixelColor(x, y).red() < 180)
                    ++ink;
            }
        }
        QVERIFY(ink > 10);

        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), original);
        QCOMPARE(rowNames(score.systems().first().staves.at(0)), upper);
        QCOMPARE(rowNames(score.systems().first().staves.at(1)), lower);
        session.undoStack()->redo();
        score.setPhrasedLayout(false);
        QCOMPARE(rowNames(score.systems().first().staves.at(0)), interleaved);
        score.setActiveVerse(2);
        score.setShowAllVerses(false);
        QCOMPARE(rowNames(score.systems().first().staves.at(0)),
            QStringList({ "Soprano:2", "Bass:2", "Soprano:chorus", "Bass:chorus" }));
        QCOMPARE(rowNames(score.systems().first().staves.at(2)),
            QStringList({ "Descant:2", "Descant:chorus" }));
        session.mutate("Disable interleaving", [](SongDocument &doc) {
            doc.interleaveVerseLyrics.set(false);
        });
        score.setShowAllVerses(true);
        QCOMPARE(rowNames(score.systems().first().staves.at(0)), upper);
        QCOMPARE(rowNames(score.systems().first().staves.at(1)), lower);
        QCOMPARE(rowNames(score.systems().first().staves.at(2)), descant);
    }

    void editMenuFixesShortMelismas()
    {
        QTemporaryDir dir;
        const QByteArray original = baseSong().replace("f'1 | g'1", "c8( d8) e4 f2 | g1");
        write(QDir(dir.path()), "song.toml", original);
        MainWindow window;
        auto *action = window.findChild<QAction *>("fixShortMelismas");
        QVERIFY(action);
        QVERIFY(!action->isEnabled());
        bool inEditMenu = false;
        for (QMenu *menu : window.findChildren<QMenu *>()) {
            if (menu->title() == "&Edit")
                inEditMenu = menu->actions().contains(action);
        }
        QVERIFY(inEditMenu);
        window.openPath(dir.filePath("song.toml"));
        QVERIFY(action->isEnabled());
        auto *session = window.findChild<Session *>();
        auto *source = window.findChild<SourcePanel *>();
        QVERIFY(session && source);
        auto *editor = source->findChild<QPlainTextEdit *>();
        QVERIFY(editor);
        action->trigger();
        QVERIFY(session->currentBytes().contains("c8[ d8]"));
        QVERIFY(editor->toPlainText().contains("c8[ d8]"));
        QVERIFY(window.statusBar()->currentMessage().contains("Beamed 1"));
        QCOMPARE(session->undoStack()->count(), 1);
        action->trigger();
        QCOMPARE(session->undoStack()->count(), 1);
        QVERIFY(window.statusBar()->currentMessage().startsWith("No short melismas"));
        session->undoStack()->undo();
        QCOMPARE(session->currentBytes(), original);

        editor->setPlainText("title = 'unfinished");
        QVERIFY(!source->commitPendingEdits());
        QVERIFY(!action->isEnabled());
        QCOMPARE(session->currentBytes(), original);
        source->discardPendingEdits();
        QVERIFY(action->isEnabled());
    }

    void addingVerseCommitsPendingSongDetails_data()
    {
        QTest::addColumn<bool>("copyrights");
        QTest::addColumn<QSize>("size");
        QTest::newRow("commentary-compact") << false << QSize(760, 760);
        QTest::newRow("commentary-large") << false << QSize(1440, 1000);
        QTest::newRow("copyrights-compact") << true << QSize(760, 760);
        QTest::newRow("copyrights-large") << true << QSize(1440, 1000);
    }

    void addingVerseCommitsPendingSongDetails()
    {
        QFETCH(bool, copyrights);
        QFETCH(QSize, size);
        QTemporaryDir dir;
        const QByteArray source = "commentary = 'Original commentary'\n" + baseSong();
        write(QDir(dir.path()), "song.toml", source);
        QSettings().remove(QStringLiteral("workspace"));
        MainWindow window;
        window.openPath(dir.filePath("song.toml"));
        window.resize(size);
        window.show();
        window.selectTab(1);
        QCoreApplication::processEvents();
        auto *panel = window.findChild<LyricsPanel *>();
        auto *header = window.findChild<HeaderPanel *>();
        auto *session = window.findChild<Session *>();
        QVERIFY(panel && header && session);
        const auto detailText = [copyrights](const SongDocument &doc) {
            return copyrights ? doc.copyrights.valueOr({}).join(u'\n')
                              : doc.commentary.valueOr(QString());
        };
        const QString original = detailText(session->document());
        const QString edited = original + QStringLiteral("\nPending details");
        auto *editor = editorWithText(*header, original);
        QVERIFY(editor);
        editor->setFocus();
        QVERIFY(editor->hasFocus());
        editor->setPlainText(edited);
        QVERIFY(header->hasPendingEdits());
        auto *add = panel->findChild<QToolButton *>("addVerseButton");
        QVERIFY(add);
        // Tool buttons leave focus in the details editor. Previously, moving
        // focus to the new verse committed the old verse count and deleted the
        // new editor inside QWidget::setFocus().
        QTest::mouseClick(add, Qt::LeftButton);
        QCoreApplication::processEvents();
        QCOMPARE(session->document().verseCount.valueOr(0), 5);
        QVERIFY(session->document().lyrics.contains("5"));
        QCOMPARE(detailText(session->document()), edited);
        QVERIFY(!header->hasPendingEdits());
        auto *newVerse = qobject_cast<QPlainTextEdit *>(panel->focusWidget());
        QVERIFY(newVerse && newVerse->hasFocus());
        QVERIFY(newVerse->toPlainText().isEmpty());
        QCOMPARE(session->undoStack()->count(), 2);

        session->undoStack()->undo();
        QCOMPARE(session->document().verseCount.valueOr(0), 4);
        QVERIFY(!session->document().lyrics.contains("5"));
        QCOMPARE(detailText(session->document()), edited);
        session->undoStack()->undo();
        QCOMPARE(session->currentBytes(), source);
        session->undoStack()->redo();
        session->undoStack()->redo();
        QCOMPARE(session->document().verseCount.valueOr(0), 5);
        QCOMPARE(detailText(session->document()), edited);
        QVERIFY(session->save());
        const auto saved = io::load(dir.filePath("song.toml"));
        QVERIFY(saved);
        QCOMPARE(saved->verseCount.valueOr(0), 5);
        QVERIFY(saved->lyrics.contains("5"));
        QCOMPARE(detailText(*saved), edited);
    }

    void reducingVerseCountThenFocusingLyrics_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::newRow("compact") << QSize(760, 760);
        QTest::newRow("large") << QSize(1440, 1000);
    }

    void reducingVerseCountThenFocusingLyrics()
    {
        QFETCH(QSize, size);
        QTemporaryDir dir;
        write(QDir(dir.path()), "song.toml", baseSong());
        MainWindow window;
        window.openPath(dir.filePath("song.toml"));
        window.resize(size);
        window.show();
        window.selectTab(1);
        QCoreApplication::processEvents();
        auto *header = window.findChild<HeaderPanel *>();
        auto *lyrics = window.findChild<LyricsPanel *>();
        auto *session = window.findChild<Session *>();
        QVERIFY(header && lyrics && session);
        QSpinBox *verses = nullptr;
        for (QSpinBox *spin : header->findChildren<QSpinBox *>()) {
            if (spin->maximum() == 40)
                verses = spin;
        }
        QVERIFY(verses);
        verses->setFocus();
        QStyleOptionSpinBox option;
        option.initFrom(verses);
        option.subControls = QStyle::SC_All;
        option.buttonSymbols = verses->buttonSymbols();
        option.stepEnabled = QAbstractSpinBox::StepUpEnabled | QAbstractSpinBox::StepDownEnabled;
        const QPoint down = verses->style()->subControlRect(
            QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxDown, verses).center();
        QTest::mouseClick(verses, Qt::LeftButton, Qt::NoModifier, down);
        QTest::mouseClick(verses, Qt::LeftButton, Qt::NoModifier, down);
        QCOMPARE(verses->value(), 2);
        auto *editor = editorWithText(*lyrics, "one two");
        QVERIFY(editor);
        // Moving focus commits the spin box and rebuilds the lyric cards while
        // Qt is still delivering the focus/mouse event to this editor.
        QTest::mouseClick(editor->viewport(), Qt::LeftButton);
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(session->document().verseCount.valueOr(0), 2);
        QCOMPARE(session->document().lyrics.value("1").rawText, QStringLiteral("one two"));
        editor = editorWithText(*lyrics, "one two");
        QVERIFY(editor && editor->hasFocus());
        session->undoStack()->undo();
        QCOMPARE(session->document().verseCount.valueOr(0), 4);
        session->undoStack()->redo();
        QCOMPARE(session->document().verseCount.valueOr(0), 2);
    }

    void transportTickBreakTracksEditsOverridesAndLanguages()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, "song.toml", baseSong());
        write(root, "song_es.toml", "title = 'Spanish'\n");
        MainWindow window;
        auto *transportPanel = window.findChild<TransportBar *>();
        auto *headerPanel = window.findChild<HeaderPanel *>();
        auto *windowSession = window.findChild<Session *>();
        QVERIFY(transportPanel && headerPanel && windowSession);
        TransportBar &transport = *transportPanel;
        HeaderPanel &header = *headerPanel;
        Session &session = *windowSession;
        auto *label = transport.findChild<QLabel *>("tickBreakLabel");
        auto *threshold = header.findChild<QLineEdit *>("optionalBreakThresholdTicks");
        QVERIFY(label && threshold);
        QCOMPARE(label->text(), QStringLiteral("Tick break: — / —"));
        QVERIFY(session.openSong(root.filePath("song.toml")));
        QCOMPARE(label->text(), QStringLiteral("Tick break: 128 / ∞"));
        QVERIFY(label->styleSheet().isEmpty());
        session.setPhraseBreak({1, 32}, BreakKind::Optional);
        QCOMPARE(label->text(), QStringLiteral("Tick break: 128 / 96"));
        threshold->setText("64");
        header.commitPendingEdits();
        QCOMPARE(label->text(), QStringLiteral("Tick break: 64 / 96"));
        QVERIFY(label->styleSheet().contains("#d1242f"));
        QVERIFY(label->toolTip().contains("automatic: 128"));
        window.show();
        auto *scroll = window.findChild<QScrollArea *>("transportScroll");
        QVERIFY(scroll);
        for (const QSize &size : {QSize(760, 760), QSize(1440, 1000)}) {
            window.resize(size);
            QCoreApplication::processEvents();
            QCOMPARE(window.size(), size);
            scroll->ensureWidgetVisible(label);
            QVERIFY(label->width() >= label->sizeHint().width());
            QVERIFY(scroll->viewport()->rect().contains(
                QRect(label->mapTo(scroll->viewport(), QPoint()), label->size())));
            const QString review = qEnvironmentVariable("OPE_REVIEW_DIR");
            if (!review.isEmpty()) {
                QVERIFY(QDir().mkpath(review));
                QVERIFY(window.grab().save(QDir(review).filePath(
                    QString("tick-break-%1.png").arg(size.width()))));
            }
        }
        session.undoStack()->undo();
        QCOMPARE(label->text(), QStringLiteral("Tick break: 128 / 96"));
        QVERIFY(label->styleSheet().isEmpty());
        session.undoStack()->redo();
        session.setCurrentLanguage("es");
        // An inherited override is still active and must also be red.
        QCOMPARE(label->text(), QStringLiteral("Tick break: 64 / 96"));
        QVERIFY(label->styleSheet().contains("#d1242f"));
        threshold->setText("80");
        header.commitPendingEdits();
        QCOMPARE(label->text(), QStringLiteral("Tick break: 80 / 96"));
        session.setCurrentLanguage("en");
        QCOMPARE(label->text(), QStringLiteral("Tick break: 64 / 96"));
        threshold->clear();
        header.commitPendingEdits();
        QCOMPARE(label->text(), QStringLiteral("Tick break: 128 / 96"));
        QVERIFY(label->styleSheet().isEmpty());
        session.setPhraseBreak({1, 32}, std::nullopt);
        QCOMPARE(label->text(), QStringLiteral("Tick break: 128 / ∞"));
    }

    void optionalBreakThresholdEditingUndoAndTranslationReset()
    {
        QTemporaryDir temporary;
        const QDir root(temporary.path());
        write(root, "song.toml", baseSong());
        write(root, "song_es.toml", "title = 'Spanish'\n");
        Session session;
        QVERIFY(session.openSong(root.filePath("song.toml")));
        HeaderPanel panel(&session);
        auto *threshold = panel.findChild<QLineEdit *>("optionalBreakThresholdTicks");
        QVERIFY(threshold);
        QVERIFY(threshold->text().isEmpty());
        QCOMPARE(threshold->placeholderText(), QStringLiteral("Automatic"));
        threshold->setText("128");
        QVERIFY(panel.hasPendingEdits());
        panel.commitPendingEdits();
        QCOMPARE(session.document().optionalBreakThresholdTicks.valueOr(0), 128);
        session.undoStack()->undo();
        QVERIFY(threshold->text().isEmpty());
        session.undoStack()->redo();
        QCOMPARE(threshold->text(), QStringLiteral("128"));
        QVERIFY(session.save());

        session.setCurrentLanguage("es");
        QVERIFY(threshold->text().isEmpty());
        QCOMPARE(threshold->placeholderText(), QStringLiteral("Inherited: 128"));
        auto *title = lineEditWithText(panel, "Spanish");
        QVERIFY(title);
        title->setText("Edited translation");
        panel.commitPendingEdits();
        QVERIFY(!session.document().optionalBreakThresholdTicks.present());
        threshold->setText("96");
        panel.commitPendingEdits();
        QCOMPARE(session.effectiveDocument().optionalBreakThresholdTicks.valueOr(0), 96);
        QVERIFY(session.save());
        threshold->clear();
        panel.commitPendingEdits();
        QVERIFY(!session.document().optionalBreakThresholdTicks.present());
        QCOMPARE(session.effectiveDocument().optionalBreakThresholdTicks.valueOr(0), 128);
        session.undoStack()->undo();
        QCOMPARE(threshold->text(), QStringLiteral("96"));
        session.undoStack()->redo();
        QVERIFY(session.save());
        const auto reopened = io::load(root.filePath("song_es.toml"));
        QVERIFY(reopened);
        QVERIFY(!reopened->optionalBreakThresholdTicks.present());
    }

    void phrasedScoreUsesOptionalBreakThreshold()
    {
        QTemporaryDir temporary;
        const QDir root(temporary.path());
        write(root, "song.toml", R"TOML(title = "Layout"
optional_break_threshold_ticks = 64
optional_phrase_breaks = ["1:64", "2:64", "3:64"]
[parts.Soprano]
notes = "c1 | c1 | c1 | c1"
)TOML");
        Session session;
        QVERIFY(session.openSong(root.filePath("song.toml")));
        ScoreView score(&session);
        score.resize(1800, 1000);
        score.show();
        score.setPhrasedLayout(true);
        QCoreApplication::processEvents();
        QCOMPARE(score.systems().size(), 4);
        session.mutate("Change threshold", [](SongDocument &doc) {
            doc.optionalBreakThresholdTicks.set(128);
        });
        QCoreApplication::processEvents();
        QCOMPARE(score.systems().size(), 2);
        session.undoStack()->undo();
        QCoreApplication::processEvents();
        QCOMPARE(score.systems().size(), 4);
    }

    void localCatalogAcceptance()
    {
        const QString catalog = qEnvironmentVariable("OPE_ACCEPTANCE_SONGS_DIR");
        if (catalog.isEmpty())
            QSKIP("Set OPE_ACCEPTANCE_SONGS_DIR for the explicit local song-369 and SATB/translation gate");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QDir source(catalog);
        const QDir root(temporary.path());
        QMap<QString, QByteArray> originals;
        const QStringList files {"369/song.toml", "8/song.toml", "13/song.toml", "101/song.toml", "103/song.toml", "273/song.toml", "162/song.toml", "162/song_es.toml"};
        for (const auto &name : files) {
            QFile file(source.filePath(name));
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(name));
            const QByteArray bytes = file.readAll();
            originals.insert(name, bytes);
            QVERIFY(root.mkpath(QFileInfo(name).path()));
            write(root, name, bytes);
        }
        for (const auto &name : files) {
            Session session;
            QVERIFY(session.openSong(root.filePath(name)));
            QCOMPARE(session.currentBytes(), originals[name]);
            QVERIFY(session.save());
            const auto before = session.buildPlaybackPlan({});
            session.mutate("Metadata acceptance", [](SongDocument &doc) {
                doc.subtitle.set("Local metadata acceptance");
            });
            QCOMPARE(session.buildPlaybackPlan({}).notes.size(), before.notes.size());
            QVERIFY(session.save());
            QVERIFY(session.openSong(root.filePath(name)));
            const auto after = session.buildPlaybackPlan({});
            QCOMPARE(after.notes.size(), before.notes.size());
            for (int i = 0; i < before.notes.size(); ++i) {
                QCOMPARE(after.notes[i].midiNote, before.notes[i].midiNote);
                QCOMPARE(after.notes[i].startSeconds, before.notes[i].startSeconds);
                QCOMPARE(after.notes[i].endSeconds, before.notes[i].endSeconds);
            }
            write(root, name, originals[name]);
        }

        Session session;
        const QString path = root.filePath("369/song.toml");
        QVERIFY(session.openSong(path));
        const auto &doc = session.effectiveDocument();
        QCOMPARE(doc.measureCount(), 32);
        QCOMPARE(doc.timeSigNumerator.valueOr(0), 3);
        QCOMPARE(doc.timeSigDenominator.valueOr(0), 4);
        QCOMPARE(doc.tempoBpm.valueOr(0), 96);
        QCOMPARE(doc.keySignature.valueOr({}), QStringLiteral("Bb"));
        QCOMPARE(doc.verseCount.valueOr(0), 3);
        const auto breaks = doc.allPhraseBreaks();
        QCOMPARE(breaks.size(), 7);
        for (int i = 0; i < 7; ++i)
            QCOMPARE(breaks.at(i), (PhraseBreak{(i + 1) * 4, 48}));
        QCOMPARE(countBySeverity(session.findings(), Severity::Error), 0);
        QCOMPARE(countBySeverity(session.findings(), Severity::Warning), 0);
        const QStringList voices {"Tenor1", "Tenor2", "Baritone", "Bass"};
        const QList<int> openings {58, 53, 50, 46};
        const QList<int> endings {62, 58, 53, 46};
        const QList<int> low {58, 53, 50, 41};
        const QList<int> high {67, 62, 60, 58};
        const auto ensemble = session.buildPlaybackPlan({});
        for (int i = 0; i < 4; ++i) {
            const Part *part = doc.part(voices[i]);
            QVERIFY(part);
            QCOMPARE(part->stream.measures().first().events.first().pitches.first().midiNote(), openings[i]);
            const int ending = part->stream.measures().last().events.last().pitches.first().midiNote();
            int lowest = 127, highest = 0;
            for (const auto &measure : part->stream.measures()) {
                for (const auto &event : measure.events) {
                    for (const auto &pitch : event.pitches) {
                        lowest = std::min(lowest, pitch.midiNote());
                        highest = std::max(highest, pitch.midiNote());
                    }
                }
            }
            qInfo().noquote() << voices[i] << "opening" << openings[i] << "ending" << ending
                              << "range" << lowest << highest;
            if (ending != endings[i] || lowest != low[i] || highest != high[i])
                qWarning().noquote() << "Catalog differs from the planning snapshot for" << voices[i]
                    << "— preservation checked against the supplied source; no catalog repair applied.";
            QCOMPARE(session.alignment(voices[i]).sections.size(), 3);
        }
        for (int mask = 0; mask < 16; ++mask) {
            PlaybackOptions options;
            for (int i = 0; i < 4; ++i) {
                if (!(mask & (1 << i)))
                    options.mutedParts.append(voices[i]);
            }
            const auto plan = session.buildPlaybackPlan(options);
            for (const auto &note : plan.notes) {
                QVERIFY(!options.mutedParts.contains(doc.parts[note.partIndex].name));
                const auto original = std::find_if(ensemble.notes.cbegin(), ensemble.notes.cend(), [&](const auto &n) {
                    return n.partIndex == note.partIndex && n.startTick == note.startTick;
                });
                QVERIFY(original != ensemble.notes.cend());
                QCOMPARE(note.midiNote, original->midiNote);
                QCOMPARE(note.startSeconds, original->startSeconds);
            }
        }
        ScoreView score(&session);
        score.setShowAllVerses(true);
        score.resize(1280, 960);
        score.show();
        QCoreApplication::processEvents();
        score.viewport()->grab();
        const QString review = qEnvironmentVariable("OPE_REVIEW_DIR");
        if (!review.isEmpty()) {
            QVERIFY(QDir().mkpath(review));
            QVERIFY(score.grab().save(QDir(review).filePath("369-score-all-verses.png")));
        }
        QVERIFY(!score.eventBoxes().isEmpty());
        session.setSelection({0, 0, 0});
        QTest::keyClick(&score, Qt::Key_Up);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), originals["369/song.toml"]);
        score.viewport()->grab();
        const auto beforeZoom = score.eventBoxes().first().head;
        QWheelEvent wheel(QPointF(200, 100), score.mapToGlobal(QPoint(200, 100)),
            QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(score.viewport(), &wheel);
        score.viewport()->grab();
        QVERIFY(score.eventBoxes().first().head != beforeZoom);
        score.verticalScrollBar()->setValue(score.verticalScrollBar()->maximum());
        score.viewport()->grab();
        QVERIFY(std::any_of(score.eventBoxes().cbegin(), score.eventBoxes().cend(), [](const EventBox &b) {
            return b.measureIndex == 31;
        }));
        if (!review.isEmpty())
            QVERIFY(score.grab().save(QDir(review).filePath("369-score-final-zoomed.png")));

        MainWindow window;
        window.openPath(path);
        window.show();
        auto *inspector = window.findChild<InspectorPanel *>();
        auto *details = window.findChild<QTabWidget *>("detailsTabs");
        QVERIFY(inspector && details);
        details->setCurrentWidget(inspector);
        auto *selector = inspector->findChild<QComboBox *>("inspectorPart");
        QVERIFY(selector);
        selector->setCurrentIndex(0);
        for (const QSize &size : {QSize(760, 760), QSize(1440, 1000)}) {
            window.resize(size);
            QCoreApplication::processEvents();
            QCOMPARE(window.size(), size);
            if (!review.isEmpty())
                QVERIFY(window.grab().save(QDir(review).filePath(QStringLiteral("369-window-%1.png").arg(size.width()))));
        }
        // The acceptance run reads the live catalog but writes only disposable copies.
        for (const auto &name : files) {
            QFile file(source.filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), originals[name]);
        }
    }

    void inspectorTempoMarksSaveUndoAndSynchronizeSource()
    {
        QTemporaryDir dir;
        const QByteArray bytes = "title = 'Tempo editing'\ntempo_bpm = 100\n"
            "[parts.Solo]\nnotes = \"\"\"\n"
            "fis'8@c[%f\\\\pocorit\\\\< g'8] e'4 f'4\\\\! g'4 | c'1\n\"\"\"\n";
        write(QDir(dir.path()), "song.toml", bytes);
        Session session;
        InspectorPanel inspector(&session);
        SourcePanel source(&session);
        auto *mark = inspector.findChild<QComboBox *>("noteTempoMark");
        auto *end = inspector.findChild<QCheckBox *>("noteTempoEnd");
        auto *editor = source.findChild<QPlainTextEdit *>();
        QVERIFY(mark && end && editor);
        QVERIFY(!mark->isEnabled() && !end->isEnabled());
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        session.setSelection({0, 0, 0});
        QCOMPARE(mark->currentData().toString(), QStringLiteral("pocorit"));
        QCOMPARE(mark->currentText(), QStringLiteral("poco rit."));
        QCOMPARE(session.currentBytes(), bytes);
        for (const QString &name : {QStringLiteral("largo"), QStringLiteral("lento"),
                 QStringLiteral("adagio"), QStringLiteral("andante"), QStringLiteral("moderato"),
                 QStringLiteral("allegretto"), QStringLiteral("allegro"), QStringLiteral("vivace"),
                 QStringLiteral("presto"), QStringLiteral("dottedbeat"), QStringLiteral("pocorit")}) {
            const int index = mark->findData(name);
            QVERIFY(index > 0);
            mark->setCurrentIndex(index);
            QCOMPARE(session.selectedEvent()->tempoSpanner, name);
            QCOMPARE(session.selectedEvent()->dynamic, QStringLiteral("f"));
            QCOMPARE(session.selectedEvent()->hairpin, QStringLiteral("crescendo"));
            QVERIFY(session.selectedEvent()->chorusStart);
            QCOMPARE(editor->toPlainText().toUtf8(), session.currentBytes());
            const auto reloaded = io::loadBytes("song.toml", session.currentBytes());
            QVERIFY(reloaded);
            const auto &pickup = reloaded->parts.first().stream.measures().first().events.first();
            QCOMPARE(pickup.tempoSpanner, name);
            QVERIFY(pickup.beamStart && pickup.chorusStart);
            QCOMPARE(countBySeverity(validate(*reloaded), Severity::Error), 0);
        }
        session.setSelection({0, 0, 2});
        QCOMPARE(mark->currentIndex(), 0);
        mark->setCurrentIndex(mark->findData("dottedbeat"));
        QCOMPARE(mark->currentText(), QStringLiteral("♩ = ♩. (150%)"));
        end->setChecked(true);
        QVERIFY(session.selectedEvent()->spannerEnd);
        const QByteArray changed = session.currentBytes();
        session.undoStack()->undo();
        QVERIFY(!end->isChecked());
        session.undoStack()->redo();
        QVERIFY(end->isChecked());
        QCOMPARE(session.currentBytes(), changed);
        while (session.undoStack()->canUndo())
            session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), bytes);
        while (session.undoStack()->canRedo())
            session.undoStack()->redo();
        QCOMPARE(session.currentBytes(), changed);
        QVERIFY(session.save());
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        session.setSelection({0, 0, 2});
        QCOMPARE(mark->currentData().toString(), QStringLiteral("dottedbeat"));
        QVERIFY(end->isChecked());
        editor->setPlainText(QString::fromUtf8(changed).replace("dottedbeat", "pocorit"));
        QVERIFY(source.commitPendingEdits());
        QCOMPARE(mark->currentData().toString(), QStringLiteral("pocorit"));
        // Removing a start leaves the terminator in place, and can be undone.
        mark->setCurrentIndex(0);
        QVERIFY(session.selectedEvent()->tempoSpanner.isEmpty());
        QVERIFY(session.selectedEvent()->spannerEnd);
        session.undoStack()->undo();
        QCOMPARE(mark->currentData().toString(), QStringLiteral("pocorit"));
        session.setSelection({0, 0, -1});
        QVERIFY(!mark->isEnabled() && !end->isEnabled());
    }

    void inspectorTempoEditMaterializesOnlyTheInheritedVoice()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, "song.toml", ttbbTempo());
        const QByteArray overlay = "title = 'Translation'\n";
        write(root, "song_es.toml", overlay);
        Session session;
        QVERIFY(session.openSong(root.filePath("song_es.toml")));
        InspectorPanel inspector(&session);
        session.setSelection({1, 0, 0});
        auto *mark = inspector.findChild<QComboBox *>("noteTempoMark");
        QVERIFY(mark);
        QCOMPARE(mark->currentData().toString(), QStringLiteral("rit"));
        mark->setCurrentIndex(mark->findData("allegro"));
        QCOMPARE(session.selectedEvent()->tempoSpanner, QStringLiteral("allegro"));
        const QByteArray changed = session.currentBytes();
        QVERIFY(changed.contains("[parts.Lead]"));
        QVERIFY(changed.contains("allegro"));
        QVERIFY(!changed.contains("[parts.Second]"));
        QVERIFY(!changed.contains("choral_type"));
        QVERIFY(!changed.contains("tempo_bpm"));
        QCOMPARE(session.currentBytes(QStringLiteral("en")), ttbbTempo());
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), overlay);
        QCOMPARE(mark->currentData().toString(), QStringLiteral("rit"));
        session.undoStack()->redo();
        QCOMPARE(session.currentBytes(), changed);
        QVERIFY(session.save());
        QVERIFY(session.openSong(root.filePath("song_es.toml")));
        session.setSelection({1, 0, 0});
        QCOMPARE(session.selectedEvent()->tempoSpanner, QStringLiteral("allegro"));
    }

    void tempoControlsFitAndRespectInvalidSourceDrafts()
    {
        QTemporaryDir dir;
        write(QDir(dir.path()), "song.toml", R"TOML(title = 'Poco rit. ending from song 817'
tempo_bpm = 96
[parts.Solo]
notes = '''e''2.(\pocorit d''4) | c''2~ c''4\spanend s4'''
)TOML");
        QSettings().remove(QStringLiteral("workspace"));
        MainWindow window;
        window.openPath(dir.filePath("song.toml"));
        window.show();
        auto *session = window.findChild<Session *>();
        auto *inspector = window.findChild<InspectorPanel *>();
        auto *tabs = window.findChild<QTabWidget *>("detailsTabs");
        auto *source = window.findChild<SourcePanel *>();
        QVERIFY(session && inspector && tabs && source);
        tabs->setCurrentWidget(inspector);
        session->setSelection({0, 0, 0});
        auto *mark = inspector->findChild<QComboBox *>("noteTempoMark");
        auto *end = inspector->findChild<QCheckBox *>("noteTempoEnd");
        QVERIFY(mark && end);
        const QString review = qEnvironmentVariable("OPE_REVIEW_DIR");
        for (const QSize &size : {QSize(760, 760), QSize(1440, 1000)}) {
            window.resize(size);
            QCoreApplication::processEvents();
            QCOMPARE(window.size(), size);
            QVERIFY(mark->isVisibleTo(&window) && end->isVisibleTo(&window));
            QVERIFY(inspector->rect().contains(mark->mapTo(inspector, mark->rect().bottomRight())));
            QVERIFY(inspector->rect().contains(end->mapTo(inspector, end->rect().bottomRight())));
            if (!review.isEmpty()) {
                QVERIFY(QDir().mkpath(review));
                QVERIFY(window.grab().save(QDir(review).filePath(QString("tempo-%1.png").arg(size.width()))));
            }
        }
        auto *editor = source->findChild<QPlainTextEdit *>();
        editor->setPlainText("title = 'unfinished\n");
        QVERIFY(!source->commitPendingEdits());
        QVERIFY(!mark->isEnabled() && !end->isEnabled());
        source->discardPendingEdits();
        QVERIFY(mark->isEnabled() && end->isEnabled());
        QCOMPARE(mark->currentData().toString(), QStringLiteral("pocorit"));
    }

    void inspectorRetainsUnknownMetadataAndEditsOnlyTheChosenField()
    {
        QTemporaryDir dir;
        QByteArray bytes = ttbbSong();
        bytes.replace("choral_type = \"tenor1\"", "choral_type = \" CuStOm \"");
        const int start = bytes.indexOf("[parts.Tenor1]");
        bytes.replace(bytes.indexOf("clef = \"tenor\"", start), 14, "clef = \"C\"");
        bytes.insert(bytes.indexOf("notes =", start), "splice_lyrics_into = \" FutureRole \"\n");
        bytes.replace(bytes.indexOf("staff_number = 1", start), 16, "staff_number = -42");
        write(QDir(dir.path()), "song.toml", bytes);
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        InspectorPanel panel(&session);
        session.setSelection({3, 0, 0});
        auto *clef = panel.findChild<QComboBox *>("partClef");
        auto *role = panel.findChild<QComboBox *>("partRole");
        auto *splice = panel.findChild<QComboBox *>("partSplice");
        auto *staff = panel.findChild<QLineEdit *>("partStaff");
        QVERIFY(clef && role && splice && staff);
        QVERIFY(clef->currentText().contains("C"));
        QCOMPARE(clef->currentData().toString(), QStringLiteral("c"));
        QCOMPARE(role->currentData().toString(), QStringLiteral("custom"));
        QCOMPARE(splice->currentData().toString(), QStringLiteral("futurerole"));
        QCOMPARE(staff->text(), QStringLiteral("-42"));
        QCOMPARE(session.currentBytes(), bytes);
        staff->setText("42");
        QMetaObject::invokeMethod(staff, "editingFinished");
        QByteArray expected = bytes;
        expected.replace("staff_number = -42", "staff_number = 42");
        QCOMPARE(session.currentBytes(), expected);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), bytes);
        session.undoStack()->redo();
        QCOMPARE(session.currentBytes(), expected);
        session.setSelection({0, 0, 0});
        session.setSelection({3, 0, 0});
        QCOMPARE(clef->currentData().toString(), QStringLiteral("c"));
        QVERIFY(clef->currentText().contains("unrecognized"));
        QCOMPARE(session.currentBytes(), expected);
    }

    void inspectorChoicesPreserveOmissionNormalizationAndSoundingPitch()
    {
        QTemporaryDir dir;
        QByteArray bytes = ttbbSong();
        bytes.replace("\"tenor1\"", "\" TeNoR1 \"");
        bytes.replace("\"tenor\"", "\" TeNoR \"");
        write(QDir(dir.path()), "song.toml", bytes);
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        InspectorPanel panel(&session);
        session.setSelection({3, 0, 0});
        auto *clef = panel.findChild<QComboBox *>("partClef");
        auto *role = panel.findChild<QComboBox *>("partRole");
        QVERIFY(clef && role);
        QCOMPARE(clef->currentData().toString(), QStringLiteral("tenor"));
        QCOMPARE(role->currentText(), QStringLiteral("Tenor I"));
        panel.refresh();
        QCOMPARE(session.currentBytes(), bytes);
        QCOMPARE(session.undoStack()->count(), 0);
        for (const QString &value : validClefs()) {
            clef->setCurrentIndex(clef->findData(value));
            QCOMPARE(voicing::normalize(session.effectiveDocument().parts[3].clef.valueOr({})), value);
            QCOMPARE(session.effectiveDocument().parts[3].stream.measures()[0].events[0].pitches[0].midiNote(), 58);
            QCOMPARE(session.effectiveDocument().parts[3].choralType.valueOr({}), QStringLiteral(" TeNoR1 "));
        }
        for (const QString &value : validChoralTypes()) {
            role->setCurrentIndex(role->findData(value));
            QMetaObject::invokeMethod(role, "activated", Q_ARG(int, role->currentIndex()));
            QCOMPARE(voicing::normalize(session.effectiveDocument().parts[3].choralType.valueOr({})), value);
        }
        while (session.undoStack()->canUndo())
            session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), bytes);
        // Source drafts refresh the Inspector even for unsupported values.
        QByteArray draft = bytes;
        draft.replace("\" TeNoR \"", "\"unsupported\"");
        QVERIFY(session.replaceSource(session.currentLanguage(), draft));
        QVERIFY(clef->currentText().contains("unsupported"));
        QCOMPARE(session.currentBytes(), draft);
    }

    void inspectorCanClearAStaffAndKeepsOmittedFieldsAbsent()
    {
        QTemporaryDir dir;
        write(QDir(dir.path()), "song.toml", ttbbSong());
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        InspectorPanel panel(&session);
        panel.show();
        session.setSelection({3, 0, 0});
        auto *staff = panel.findChild<QLineEdit *>("partStaff");
        QVERIFY(staff);
        staff->setFocus();
        staff->selectAll();
        QTest::keyClick(staff, Qt::Key_Backspace);
        QTest::keyClick(staff, Qt::Key_Return);
        QVERIFY(!session.document().parts[3].staffNumber.present());
        QCOMPARE(voicing::staves(session.effectiveDocument()).size(), 3);
        const QByteArray cleared = session.currentBytes();
        panel.refresh();
        QCOMPARE(session.currentBytes(), cleared);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), ttbbSong());
    }

    void inspectorEditsAnInheritedClefWithoutCopyingTheTune()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, "song.toml", ttbbSong());
        const QByteArray overlay = "title = \"Traducción\"\n";
        write(root, "song_es.toml", overlay);
        Session session;
        QVERIFY(session.openSong(root.filePath("song_es.toml")));
        InspectorPanel panel(&session);
        session.setSelection({3, 0, 0});
        auto *clef = panel.findChild<QComboBox *>("partClef");
        QVERIFY(clef);
        QCOMPARE(session.currentBytes(), overlay);
        clef->setCurrentIndex(clef->findData("alto"));
        const QByteArray changed = session.currentBytes();
        QVERIFY(changed.contains("[parts.Tenor1]\nclef = \"alto\""));
        QVERIFY(!changed.contains("notes ="));
        QVERIFY(!changed.contains("choral_type"));
        QVERIFY(!changed.contains("staff_number"));
        QCOMPARE(session.effectiveDocument().parts[3].stream.measures()[0].events[0].pitches[0].midiNote(), 58);
        QVERIFY(session.effectiveDocument().parts[3].notesInherited);
        QCOMPARE(countBySeverity(session.findings(), Severity::Error), 1); // partner unchanged
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), overlay);
        session.undoStack()->redo();
        QVERIFY(session.save());
        QVERIFY(session.openSong(root.filePath("song_es.toml")));
        QCOMPARE(session.currentBytes(), changed);
        QCOMPARE(io::serialize(*session.baseDocument()), ttbbSong());
    }

    void inheritedPitchEditingMaterializesOnlyThatVoiceAndUndoes()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, "song.toml", ttbbSong());
        const QByteArray overlay = "title = \"Traducción\"\n";
        write(root, "song_es.toml", overlay);
        Session session;
        QVERIFY(session.openSong(root.filePath("song_es.toml")));
        ScoreView score(&session);
        session.setSelection({3, 0, 0});
        QTest::keyClick(&score, Qt::Key_Up, Qt::ControlModifier);
        QCOMPARE(session.selectedEvent()->pitches[0].midiNote(), 70);
        const QByteArray changed = session.currentBytes();
        QVERIFY(changed.contains("[parts.Tenor1]"));
        QVERIFY(changed.contains("notes ="));
        QVERIFY(!changed.contains("clef ="));
        QVERIFY(!changed.contains("choral_type"));
        QVERIFY(!changed.contains("[parts.Tenor2]"));
        QCOMPARE(session.effectiveDocument().parts[1].stream.measures()[0].events[0].pitches[0].midiNote(), 53);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), overlay);
        QCOMPARE(session.selectedEvent()->pitches[0].midiNote(), 58);
        session.undoStack()->redo();
        QCOMPARE(session.currentBytes(), changed);
    }

    void ttbbCreationAndTransportKeepAllVoiceIdentities()
    {
        QTemporaryDir dir;
        Library library;
        library.setRoot(dir.path());
        NewSongDialog dialog(&library);
        auto *preset = dialog.findChild<QComboBox *>("newSongArrangement");
        QVERIFY(preset);
        QCOMPARE(preset->currentData().toString(), QStringLiteral("satb"));
        QCOMPARE(dialog.buildDocument().parts[2].choralType.valueOr({}), QStringLiteral("tenor"));
        preset->setCurrentIndex(preset->findData("ttbb"));
        auto *numerator = dialog.findChild<QSpinBox *>("newSongNumerator");
        QVERIFY(numerator);
        numerator->setValue(3);
        const auto doc = dialog.buildDocument();
        const QStringList names {"Tenor1", "Tenor2", "Baritone", "Bass"};
        for (int i = 0; i < 4; ++i) {
            QCOMPARE(doc.parts[i].name, names.at(i));
            QCOMPARE(doc.parts[i].staffNumber.valueOr(0), i < 2 ? 1 : 2);
            QCOMPARE(doc.parts[i].clef.valueOr({}), i < 2 ? QStringLiteral("tenor") : QStringLiteral("bass"));
            for (const auto &measure : doc.parts[i].stream.measures())
                QCOMPARE(measure.playedTicks(), 144);
        }
        const QByteArray bytes = io::serialize(doc);
        QVERIFY(!bytes.contains("arrangement ="));
        write(QDir(dir.path()), "song.toml", ttbbSong());
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        TransportBar transport(&session);
        const auto checks = transport.findChildren<QCheckBox *>();
        QCOMPARE(checks.size(), 4);
        const QStringList labels {"T1", "T2", "Bar", "Bass"};
        for (int i = 0; i < 4; ++i) {
            QCOMPARE(checks.at(i)->text(), labels.at(i));
            QCOMPARE(checks.at(i)->property("partName").toString(), names.at(i));
            QVERIFY(checks.at(i)->accessibleName().contains(names.at(i)));
        }
        for (int mask = 0; mask < 16; ++mask) {
            int count = 0;
            for (int i = 0; i < 4; ++i) {
                const bool audible = mask & (1 << i);
                checks.at(i)->setChecked(audible);
                count += audible;
            }
            QCOMPARE(session.buildPlaybackPlan(transport.options()).notes.size(), 3 * count);
        }
        for (int i = 0; i < 4; ++i)
            checks[i]->setChecked(i == 0);
        transport.refresh();
        QCOMPARE(transport.options().mutedParts.size(), 3);
        QVERIFY(!transport.options().mutedParts.contains("Tenor1"));
        preset->setCurrentIndex(preset->findData("single"));
        QCOMPARE(dialog.buildDocument().parts.size(), 1);
        QCOMPARE(dialog.buildDocument().parts.first().name, QStringLiteral("Soprano"));
    }

    void scoreUsesSoundingClefGeometry_data()
    {
        QTest::addColumn<QString>("clef");
        QTest::addColumn<double>("spacesBelowTop");
        QTest::newRow("treble C4 below staff") << QStringLiteral("treble") << 5.0;
        QTest::newRow("bass C4 above staff") << QStringLiteral("bass") << -1.0;
        QTest::newRow("octave treble C4") << QStringLiteral("treble_8") << 1.5;
        QTest::newRow("alto middle C") << QStringLiteral("alto") << 2.0;
        QTest::newRow("tenor fourth line C") << QStringLiteral("tenor") << 1.0;
    }

    void scoreUsesSoundingClefGeometry()
    {
        QFETCH(QString, clef);
        QFETCH(double, spacesBelowTop);
        QTemporaryDir dir;
        const QByteArray bytes = "title = \"Geometry\"\n[parts.Solo]\nclef = \"" + clef.toUtf8() + "\"\nnotes = \"c'4 d'4 e'4 f'4\"\n";
        write(QDir(dir.path()), "song.toml", bytes);
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        ScoreView score(&session);
        score.resize(700, 400);
        score.show();
        QCoreApplication::processEvents();
        const QImage image = score.viewport()->grab().toImage();
        QVERIFY(!score.eventBoxes().isEmpty());
        const auto box = score.eventBoxes().first();
        const auto staff = score.systems().first().staves.first();
        QCOMPARE(box.head.y(), staff.top + spacesBelowTop * 7.5);
        QCOMPARE(box.stemUp, spacesBelowTop > 2.0); // free stems about the middle line
        QVERIFY(!box.stem.isNull());
        QCOMPARE(qAbs(box.stem.dy()), 24.75);
        QVERIFY(box.stem.p2().y() >= 0); // the staff reserves room for high notes
        if (clef == "treble" || clef == "bass") {
            // A half-pixel staff offset can put the antialiased stroke in the
            // neighboring row. Sample its width, beyond the notehead itself.
            const qreal ratio = image.devicePixelRatio();
            const int x = qRound((box.head.x() + 6.5) * ratio);
            int darkest = 255;
            for (int y = qFloor((box.head.y() - 0.5) * ratio);
                 y <= qCeil((box.head.y() + 0.5) * ratio); ++y)
                darkest = std::min(darkest, image.pixelColor(x, y).red());
            QVERIFY(darkest < 200); // the C4 ledger line is visible
        }
        QTest::mouseClick(score.viewport(), Qt::LeftButton, Qt::NoModifier, box.head.toPoint());
        QCOMPARE(session.selection().partIndex, 0);
        QCOMPARE(session.selectedEvent()->pitches[0].midiNote(), 60);
        QCOMPARE(session.currentBytes(), bytes);
    }

    void sharedUnisonsCrossingsAndVisibleNavigationEditTheIntendedVoice()
    {
        QTemporaryDir dir;
        QByteArray bytes = ttbbSong();
        bytes.replace("bes2 c'4 | d'2.", "c'4 bes4 a4 | d'2.");
        bytes.replace("f2 a4 | bes2.", "c'4 d'4 e'4 | bes2.");
        write(QDir(dir.path()), "song.toml", bytes);
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        ScoreView score(&session);
        score.resize(1000, 800);
        score.show();
        QCoreApplication::processEvents();
        score.viewport()->grab();
        const auto findBox = [&](int part, int event) {
            for (const auto &box : score.eventBoxes()) {
                if (box.partIndex == part && box.measureIndex == 0 && box.eventIndex == event)
                    return box;
            }
            return EventBox{};
        };
        const auto up = findBox(3, 0);
        const auto down = findBox(1, 0);
        QCOMPARE(up.head, down.head);
        QVERIFY(up.stemUp);
        QVERIFY(!down.stemUp);
        // Each stem remains a separate editing target at a shared unison.
        QTest::mouseClick(score.viewport(), Qt::LeftButton, Qt::NoModifier, up.stem.pointAt(0.8).toPoint());
        QCOMPARE(session.selection().partIndex, 3);
        QTest::mouseClick(score.viewport(), Qt::LeftButton, Qt::NoModifier, down.stem.pointAt(0.8).toPoint());
        QCOMPARE(session.selection().partIndex, 1);
        QTest::mouseClick(score.viewport(), Qt::LeftButton, Qt::NoModifier, up.head.toPoint());
        QCOMPARE(session.selection().partIndex, 3); // repeated heads cycle voices
        QTest::keyClick(&score, Qt::Key_Up);
        QCOMPARE(session.selectedEvent()->pitches[0].midiNote(), 62);
        QCOMPARE(session.effectiveDocument().parts[1].stream.measures()[0].events[0].pitches[0].midiNote(), 60);
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), bytes);
        for (int index : {1, 2, 0}) {
            QTest::keyClick(&score, Qt::Key_Down, Qt::AltModifier);
            QCOMPARE(session.selection().partIndex, index);
        }
        score.viewport()->grab();
        QVERIFY(findBox(3, 2).stemUp); // lower pitch still the upper voice
        QVERIFY(!findBox(1, 2).stemUp);
        QVERIFY(findBox(3, 2).head.y() > findBox(1, 2).head.y());
        score.setShowAllVerses(true);
        score.viewport()->grab();
        QVERIFY(score.systems().first().rulerTop > score.systems().first().staves.last().lyricTop);
    }

    void unsupportedAndConflictingClefsNeverRenderAsTreble()
    {
        QTemporaryDir dir;
        QByteArray bytes = ttbbSong();
        bytes.replace("clef = \"tenor\"", "clef = \"C\"");
        write(QDir(dir.path()), "song.toml", bytes);
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        ScoreView score(&session);
        InspectorPanel inspector(&session);
        score.resize(700, 500);
        score.show();
        QCoreApplication::processEvents();
        score.viewport()->grab();
        QVERIFY(!score.systems().first().staves.first().clef);
        QVERIFY(score.systems().first().staves.first().problem.contains("unsupported"));
        for (const auto &box : score.eventBoxes())
            QVERIFY(box.partIndex != 1 && box.partIndex != 3);
        auto *parts = inspector.findChild<QComboBox *>("inspectorPart");
        QVERIFY(parts);
        parts->setCurrentIndex(parts->findData(3));
        QCOMPARE(session.selection().partIndex, 3);
        QCOMPARE(session.currentBytes(), bytes);
    }

    void pendingLyricsSurviveRoleReorderingAndLabelRefresh()
    {
        QTemporaryDir dir;
        write(QDir(dir.path()), "song.toml", ttbbSong());
        Session session;
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        LyricsPanel lyrics(&session);
        auto *editor = editorWithText(lyrics, "one two three");
        QVERIFY(editor);
        editor->setPlainText("new words here");
        session.mutate("Change role", [](SongDocument &doc) {
            doc.part(u"Tenor1")->choralType.set("bass");
        });
        QVERIFY(editorWithText(lyrics, "new words here"));
        lyrics.commitPendingEdits();
        QCOMPARE(session.effectiveDocument().lyrics["1"].rawText, QStringLiteral("new words here"));
        QCOMPARE(session.effectiveDocument().parts[3].name, QStringLiteral("Tenor1"));
    }

    void lyricsTabAddsVerseAndPreservesTyping()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        Session session;
        LyricsPanel panel(&session);
        auto *add = panel.findChild<QToolButton *>(QStringLiteral("addVerseButton"));
        QVERIFY(add);
        QVERIFY(!add->isEnabled());
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        QVERIFY(add->isEnabled());
        panel.resize(420, 320);
        panel.show();

        auto *first = editorWithText(panel, QStringLiteral("one two"));
        QVERIFY(first);
        first->setPlainText(QStringLiteral("new words"));
        QVERIFY(panel.hasPendingEdits());
        auto *tabs = panel.findChild<QTabWidget *>();
        tabs->setCurrentIndex(1);
        QTest::mouseClick(add, Qt::LeftButton);
        QCoreApplication::processEvents();

        QCOMPARE(session.document().verseCount.valueOr(0), 5);
        QVERIFY(session.document().lyrics.contains(QStringLiteral("5")));
        QCOMPARE(session.document().lyrics.value(QStringLiteral("1")).rawText,
            QStringLiteral("new words"));
        QVERIFY(!panel.hasPendingEdits());
        QCOMPARE(tabs->currentIndex(), 0);
        auto *editor = qobject_cast<QPlainTextEdit *>(panel.focusWidget());
        QVERIFY(editor);
        QVERIFY(editor->toPlainText().isEmpty());
        auto *scroll = panel.findChild<QScrollArea *>();
        QVERIFY(scroll->viewport()->rect().intersects(
            QRect(editor->mapTo(scroll->viewport(), QPoint()), editor->size())));

        session.undoStack()->undo();
        QCOMPARE(session.document().verseCount.valueOr(0), 4);
        QVERIFY(!session.document().lyrics.contains(QStringLiteral("5")));
        QCOMPARE(session.document().lyrics.value(QStringLiteral("1")).rawText,
            QStringLiteral("new words"));
        session.undoStack()->redo();
        QVERIFY(session.document().lyrics.contains(QStringLiteral("5")));
        QVERIFY(session.currentBytes().contains("[lyrics.5]"));
    }

    void lyricsTabNumbersNewVerses_data()
    {
        QTest::addColumn<QByteArray>("source");
        QTest::addColumn<int>("expected");
        QTest::newRow("empty") << QByteArray("title = \"Empty\"\n") << 1;
        QTest::newRow("declared") << baseSong() << 5;
        QTest::newRow("existing")
            << baseSong() + "\n[lyrics.7]\ntext = \"existing words\"\n" << 8;
        QTest::newRow("voice-only")
            << baseSong() + "\n[parts.Alto.lyrics.8]\ntext = \"alto words\"\n" << 9;
    }

    void lyricsTabNumbersNewVerses()
    {
        QFETCH(QByteArray, source);
        QFETCH(int, expected);
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), source);
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        LyricsPanel panel(&session);
        panel.findChild<QToolButton *>(QStringLiteral("addVerseButton"))->click();
        QCOMPARE(session.document().verseCount.valueOr(0), expected);
        QVERIFY(session.document().lyrics.contains(QString::number(expected)));
    }

    void lyricsTabAddsVerseToTranslation()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        write(root, QStringLiteral("song_es.toml"), "title = \"Cara a cara\"\n");
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        session.setCurrentLanguage(QStringLiteral("es"));
        LyricsPanel panel(&session);
        panel.findChild<QToolButton *>(QStringLiteral("addVerseButton"))->click();
        QCOMPARE(session.effectiveDocument().verseCount.valueOr(0), 5);
        QCOMPARE(session.effectiveDocument().lyrics.value(QStringLiteral("1")).rawText,
            QStringLiteral("one two"));
        QVERIFY(session.document(QStringLiteral("es"))->lyrics.contains(QStringLiteral("5")));
        QCOMPARE(session.document(QStringLiteral("en"))->verseCount.valueOr(0), 4);
        QVERIFY(!session.document(QStringLiteral("en"))->lyrics.contains(QStringLiteral("5")));
    }

    void lyricsTabEditsDefaultVerses()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        LyricsPanel panel(&session);

        for (int verse = 1; verse <= 4; ++verse) {
            QCheckBox *box = panel.findChild<QCheckBox *>(
                QStringLiteral("defaultVerseCheckBox_%1").arg(verse));
            QVERIFY(box);
            QVERIFY(box->isChecked());
        }

        QCheckBox *four
            = panel.findChild<QCheckBox *>(QStringLiteral("defaultVerseCheckBox_4"));
        four->click();
        QCOMPARE(session.document().defaultVerses.valueOr({}), QList<int>({ 1, 2, 3 }));
        QVERIFY(session.currentBytes().contains("default_verses = [1, 2, 3]"));

        four = panel.findChild<QCheckBox *>(QStringLiteral("defaultVerseCheckBox_4"));
        QVERIFY(four);
        four->click();
        QVERIFY(!session.document().defaultVerses.present());
        QVERIFY(!session.currentBytes().contains("default_verses"));
    }

    void scoreSelectionHighlightsAndRevealsTheSourceToken()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        QByteArray source;
        for (int line = 0; line < 40; ++line)
            source += "# enough leading source to require scrolling\n";
        source += baseSong();
        write(root, QStringLiteral("song.toml"), source);
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        SourcePanel panel(&session);
        panel.resize(420, 160);
        panel.show();
        QCoreApplication::processEvents();

        QPlainTextEdit *editor = panel.findChild<QPlainTextEdit *>();
        QVERIFY(editor);
        editor->clearFocus();
        QCOMPARE(editor->verticalScrollBar()->value(), 0);

        session.setSelection(Selection { 0, 1, 0 });
        QCoreApplication::processEvents();

        const QList<QTextEdit::ExtraSelection> highlights = editor->extraSelections();
        QCOMPARE(highlights.size(), 1);
        QCOMPARE(highlights.first().cursor.selectedText(), QStringLiteral("g'1"));
        QVERIFY(editor->verticalScrollBar()->value() > 0);
    }

    void sourceValidationDoesNotRestoreTheScoreSelectionWhileTyping()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        SourcePanel panel(&session);
        panel.resize(420, 240);
        panel.show();
        QCoreApplication::processEvents();

        QPlainTextEdit *editor = panel.findChild<QPlainTextEdit *>();
        QVERIFY(editor);

        editor->clearFocus();
        session.setSelection(Selection { 0, 1, 0 });
        QCOMPARE(editor->extraSelections().size(), 1);

        editor->setFocus();
        QTRY_VERIFY(editor->hasFocus());
        QVERIFY(editor->extraSelections().isEmpty());

        QTextCursor cursor = editor->document()->find(QStringLiteral("Face to Face"));
        QVERIFY(!cursor.isNull());
        cursor.clearSelection();
        editor->setTextCursor(cursor);
        QTest::keyClicks(editor, QStringLiteral("!"));
        const int positionAfterFirstEdit = editor->textCursor().position();

        QVERIFY(panel.hasPendingEdits());
        QVERIFY(panel.commitPendingEdits());
        QCOMPARE(editor->textCursor().position(), positionAfterFirstEdit);
        QCOMPARE(editor->textCursor().anchor(), positionAfterFirstEdit);
        QVERIFY(editor->extraSelections().isEmpty());

        // Continuing after validation must append at the typing cursor, not
        // replace the note that remains selected in the score.
        QTest::keyClicks(editor, QStringLiteral("?"));
        QVERIFY(panel.commitPendingEdits());
        QCOMPARE(session.document().title.valueOr(QString()),
            QStringLiteral("Face to Face!?"));
        QCOMPARE(session.document().parts.at(0).stream.measures().at(1).events.at(0).raw,
            QStringLiteral("g'1"));
    }

    void narrowLyricsHeaderStaysOneLineTall()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        LyricsPanel panel(&session);
        panel.resize(300, 420);
        panel.show();
        QCoreApplication::processEvents();

        QLabel *legend = panel.findChild<QLabel *>(QStringLiteral("lyricsLegend"));
        QToolButton *add
            = panel.findChild<QToolButton *>(QStringLiteral("addLyricsSectionButton"));
        QTabWidget *tabs = panel.findChild<QTabWidget *>();
        QVERIFY(legend);
        QVERIFY(add);
        QVERIFY(tabs);
        QVERIFY(legend->height() <= add->height());
        QVERIFY(tabs->height() > add->height() * 5);
    }

    void selectedScoreNoteHasAVisibleHighlight()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        ScoreView score(&session);
        score.resize(600, 400);
        score.show();
        QCoreApplication::processEvents();

        const QImage before = score.viewport()->grab().toImage();
        session.setSelection(Selection { 0, 0, 0 });
        QCoreApplication::processEvents();
        const QImage selected = score.viewport()->grab().toImage();

        int changedPixels = 0;
        for (int y = 0; y < selected.height(); ++y) {
            for (int x = 0; x < selected.width(); ++x) {
                if (selected.pixelColor(x, y) != before.pixelColor(x, y))
                    ++changedPixels;
            }
        }
        // The filled selection halo changes a meaningful area around the
        // notehead, rather than relying on a few recoloured glyph pixels.
        QVERIFY(changedPixels > 200);
    }

    void scoreShortcutsToggleExclusiveAccentAndMarcatoFlags()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        ScoreView score(&session);
        session.setSelection(Selection { 0, 0, 0 });

        QTest::keyClick(&score, Qt::Key_A);
        QVERIFY(session.selectedEvent()->accent);
        QVERIFY(!session.selectedEvent()->marcato);
        QVERIFY(session.currentBytes().contains("f'1^"));

        QTest::keyClick(&score, Qt::Key_M);
        QVERIFY(!session.selectedEvent()->accent);
        QVERIFY(session.selectedEvent()->marcato);
        QVERIFY(session.currentBytes().contains("f'1^^"));

        QTest::keyClick(&score, Qt::Key_Return, Qt::ControlModifier);
        const Event &alto
            = session.document().parts.at(1).stream.measures().at(0).events.at(0);
        QVERIFY(alto.marcato);
        QVERIFY(!alto.accent);
        QVERIFY(session.currentBytes().contains("d'1^^"));

        QTest::keyClick(&score, Qt::Key_M);
        QVERIFY(!session.selectedEvent()->accent);
        QVERIFY(!session.selectedEvent()->marcato);
    }

    void editingASelectedNoteKeepsANarrowWindowWidth()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        const QString path = root.filePath(QStringLiteral("song.toml"));
        write(root, QStringLiteral("song.toml"), baseSong());
        MainWindow window;
        window.openPath(path);
        window.resize(760, 760);
        window.show();
        QCoreApplication::processEvents();

        ScoreView *score = window.findChild<ScoreView *>();
        QLabel *noteInfo
            = window.findChild<QLabel *>(QStringLiteral("selectedNoteInfo"));
        QScrollArea *transport
            = window.findChild<QScrollArea *>(QStringLiteral("transportScroll"));
        SourcePanel *sourcePanel = window.findChild<SourcePanel *>();
        QVERIFY(score);
        QVERIFY(noteInfo);
        QVERIFY(transport);
        QVERIFY(sourcePanel);
        QPlainTextEdit *sourceEditor = sourcePanel->findChild<QPlainTextEdit *>();
        QVERIFY(sourceEditor);
        QCOMPARE(window.width(), 760);
        QVERIFY(transport->horizontalScrollBar()->maximum() > 0);
        QTest::mouseClick(score->viewport(), Qt::LeftButton, Qt::NoModifier,
            score->eventBoxes().first().head.toPoint());
        QVERIFY(noteInfo->text().startsWith(QStringLiteral("token")));
        QCOMPARE(sourceEditor->extraSelections().size(), 1);
        QCOMPARE(sourceEditor->extraSelections().constFirst().cursor.selectedText(),
            QStringLiteral("f'1"));
        const int widthBeforeEdit = window.width();
        QTest::keyClick(score, Qt::Key_Up);
        QCoreApplication::processEvents();

        QCOMPARE(window.width(), widthBeforeEdit);
        QCOMPARE(sourceEditor->extraSelections().size(), 1);
        QCOMPARE(sourceEditor->extraSelections().constFirst().cursor.selectedText(),
            QStringLiteral("g'1"));
    }

    void mainWindowUsesThreeCollapsibleWorkspacePanesAndRightDetailsTabs()
    {
        QSettings().remove(QStringLiteral("workspace"));
        MainWindow window;
        window.resize(1200, 800);
        window.show();
        QCoreApplication::processEvents();

        QSplitter *workspace = window.findChild<QSplitter *>(QStringLiteral("workspaceSplitter"));
        QVERIFY(workspace);
        QCOMPARE(workspace->orientation(), Qt::Vertical);
        QCOMPARE(workspace->count(), 3);
        for (const QString &name : { QStringLiteral("score"), QStringLiteral("lyrics"),
                 QStringLiteral("source") }) {
            QToolButton *toggle
                = window.findChild<QToolButton *>(name + QStringLiteral("WorkspaceToggle"));
            QVERIFY(toggle);
            QVERIFY(toggle->isChecked());
        }

        QTabWidget *details = window.findChild<QTabWidget *>(QStringLiteral("detailsTabs"));
        QVERIFY(details);
        QCOMPARE(details->count(), 3);
        QCOMPARE(details->tabText(0), QStringLiteral("Song"));
        QCOMPARE(details->tabText(1), QStringLiteral("Inspector"));
        QVERIFY(details->tabText(2).startsWith(QStringLiteral("Problems")));
        QDockWidget *dock = window.findChild<QDockWidget *>(QStringLiteral("detailsDock"));
        QVERIFY(dock);
        QCOMPARE(window.dockWidgetArea(dock), Qt::RightDockWidgetArea);

        QToolButton *sourceToggle
            = window.findChild<QToolButton *>(QStringLiteral("sourceWorkspaceToggle"));
        sourceToggle->click();
        QVERIFY(!sourceToggle->isChecked());
        sourceToggle->click();
        QVERIFY(sourceToggle->isChecked());
    }

    void sourcePanelSynchronizesValidTomlAndRetainsInvalidDrafts()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        HeaderPanel header(&session);
        SourcePanel source(&session);
        ProblemsPanel problems(&session);
        connect(&source, &SourcePanel::sourceErrorChanged,
            &problems, &ProblemsPanel::setSourceError);
        QPlainTextEdit *editor = source.findChild<QPlainTextEdit *>();
        QVERIFY(editor);
        QCOMPARE(editor->lineWrapMode(), QPlainTextEdit::WidgetWidth);
        QVERIFY(!editor->document()->findChildren<QSyntaxHighlighter *>().isEmpty());

        QString valid = editor->toPlainText();
        valid.replace(QStringLiteral("Face to Face"), QStringLiteral("Edited in Source"));
        editor->setPlainText(valid);
        QVERIFY(source.hasPendingEdits());
        QVERIFY(source.commitPendingEdits());
        QCOMPARE(session.document().title.valueOr(QString()), QStringLiteral("Edited in Source"));
        QVERIFY(lineEditWithText(header, QStringLiteral("Edited in Source")));

        session.mutate(QStringLiteral("Structured edit"),
            [](SongDocument &doc) { doc.title.set(QStringLiteral("Edited in Song pane")); });
        QVERIFY(editor->toPlainText().contains(QStringLiteral("Edited in Song pane")));

        editor->setPlainText(QStringLiteral("title = \"unfinished\n"));
        QVERIFY(!source.commitPendingEdits());
        QVERIFY(source.hasPendingEdits());
        QVERIFY(source.hasParseError());
        QCOMPARE(session.document().title.valueOr(QString()), QStringLiteral("Edited in Song pane"));
        QTreeWidget *problemTree = problems.findChild<QTreeWidget *>();
        QVERIFY(problemTree);
        QVERIFY(problemTree->topLevelItemCount() > 0);
        QCOMPARE(problemTree->topLevelItem(0)->text(1), QStringLiteral("E-TOML"));

        source.discardPendingEdits();
        QVERIFY(!source.hasPendingEdits());
        QVERIFY(editor->toPlainText().contains(QStringLiteral("Edited in Song pane")));
    }

    void standardizeButtonUpdatesSourceAndSupportsUndo()
    {
        QTemporaryDir dir;
        const QByteArray original = baseSong()
            + "\n[parts.Alto.lyrics.s1]\ntext = 'alto special'\n"
              "\n[lyrics.s1]\ntext = 'default special'\n";
        write(QDir(dir.path()), "song.toml", original);
        Session session;
        SourcePanel source(&session);
        auto *button = source.findChild<QPushButton *>("standardizeToml");
        QVERIFY(button);
        QVERIFY(!button->isEnabled());
        QVERIFY(session.openSong(dir.filePath("song.toml")));
        QVERIFY(button->isEnabled());
        auto *editor = source.findChild<QPlainTextEdit *>();
        button->click();
        QVERIFY(!button->isEnabled());
        QCOMPARE(editor->toPlainText().toUtf8(), session.currentBytes());
        QVERIFY(session.currentBytes().indexOf("key_signature =") < session.currentBytes().indexOf("tempo_bpm ="));
        QVERIFY(session.currentBytes().contains("[lyrics.s1]\ntext = 'default special'\n\n"
            "[parts.Alto.lyrics.s1]\ntext = 'alto special'"));
        session.undoStack()->undo();
        QCOMPARE(session.currentBytes(), original);
        QVERIFY(button->isEnabled());
        editor->setPlainText("title = 'unfinished\n");
        QVERIFY(!button->isEnabled());
        QVERIFY(!source.commitPendingEdits());
        QVERIFY(!button->isEnabled());
        QCOMPARE(session.currentBytes(), original);
        source.discardPendingEdits();
        QVERIFY(button->isEnabled());
    }

    void keyConversionDialogTransposesAndCancelsWithoutChanges_data()
    {
        QTest::addColumn<QFont>("font");
        QTest::newRow("system-font") << QApplication::font();
        // Debian's minimal CI image uses DejaVu Sans. Its wider metrics exposed
        // a minimum-width regression hidden by the developer desktop font.
        if (QFontDatabase::families().contains(QStringLiteral("DejaVu Sans")))
            QTest::newRow("dejavu-sans") << QFont(QStringLiteral("DejaVu Sans"), 9);
    }

    void keyConversionDialogTransposesAndCancelsWithoutChanges()
    {
        QFETCH(QFont, font);
        QTemporaryDir dir;
        write(QDir(dir.path()), "song.toml", baseSong());
        QSettings().remove(QStringLiteral("workspace"));
        MainWindow window;
        window.setFont(font);
        window.openPath(dir.filePath("song.toml"));
        window.show();
        auto *session = window.findChild<Session *>();
        auto *button = window.findChild<QPushButton *>("transposeSong");
        auto *standardize = window.findChild<QPushButton *>("standardizeToml");
        auto *key = window.findChild<QComboBox *>("songKeySignature");
        auto *interleave = window.findChild<QComboBox *>("interleaveVerseLyrics");
        auto *header = window.findChild<HeaderPanel *>();
        QVERIFY(session && button && key && interleave && standardize && header);
        const QString review = qEnvironmentVariable("OPE_REVIEW_DIR");
        for (const QSize &size : { QSize(760, 760), QSize(1440, 1000) }) {
            window.resize(size);
            QCoreApplication::processEvents();
            QCOMPARE(window.size(), size);
            QVERIFY(button->isVisibleTo(&window));
            QVERIFY(standardize->isVisibleTo(&window));
            QVERIFY(button->rect().width() >= button->minimumSizeHint().width());
            QVERIFY(key->width() >= key->minimumSizeHint().width());
            QVERIFY(interleave->isVisibleTo(&window));
            QVERIFY(interleave->width() >= interleave->minimumSizeHint().width());
            QVERIFY(header->rect().contains(QRect(button->mapTo(header, QPoint()), button->size())));
            QVERIFY(header->rect().contains(QRect(key->mapTo(header, QPoint()), key->size())));
            QVERIFY(header->rect().contains(QRect(interleave->mapTo(header, QPoint()), interleave->size())));
            if (!review.isEmpty()) {
                QVERIFY(QDir().mkpath(review));
                QVERIFY(window.grab().save(QDir(review).filePath(
                    QString("key-order-%1-%2.png").arg(QTest::currentDataTag()).arg(size.width()))));
            }
        }
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = window.findChild<TransposeDialog *>();
            QVERIFY(dialog);
            dialog->reject();
        });
        button->click();
        QCOMPARE(session->currentBytes(), baseSong());

        QTimer::singleShot(0, &window, [&] {
            auto *dialog = window.findChild<TransposeDialog *>();
            QVERIFY(dialog);
            auto *target = dialog->findChild<QComboBox *>("transposeTargetKey");
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            QVERIFY(target && buttons);
            QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
            target->setCurrentText("C");
            QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
            if (!review.isEmpty())
                QVERIFY(dialog->grab().save(QDir(review).filePath("transpose-dialog.png")));
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        button->click();
        QCOMPARE(key->currentText(), QString("C"));
        QCOMPARE(session->document().part(u"Soprano")->stream.measures()[0].events[0].pitches[0].toToken(), QString("g'"));
        QVERIFY(window.findChild<SourcePanel *>()->findChild<QPlainTextEdit *>()->toPlainText().contains("g'1"));
        session->undoStack()->undo();
        QCOMPARE(key->currentText(), QString("Bb"));
        QCOMPARE(session->currentBytes(), baseSong());
    }

    void invalidMainWindowSourceDisablesSaveAndRaisesAProblemsError()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        const QString path = root.filePath(QStringLiteral("song.toml"));
        write(root, QStringLiteral("song.toml"), baseSong());
        MainWindow window;
        window.openPath(path);
        SourcePanel *source = window.findChild<SourcePanel *>();
        HeaderPanel *header = window.findChild<HeaderPanel *>();
        QTabWidget *details = window.findChild<QTabWidget *>(QStringLiteral("detailsTabs"));
        QVERIFY(source);
        QVERIFY(header);
        QVERIFY(details);

        QPlainTextEdit *editor = source->findChild<QPlainTextEdit *>();
        editor->setPlainText(QStringLiteral("title = \"unfinished\n"));
        QVERIFY(!source->commitPendingEdits());
        QVERIFY(!header->isEnabled());
        QVERIFY(source->isEnabled());
        QVERIFY(details->tabText(2).startsWith(QStringLiteral("Problems (")));
        QVERIFY(!details->tabToolTip(2).startsWith(QStringLiteral("0 error")));

        QAction *save = nullptr;
        for (QAction *action : window.findChildren<QAction *>()) {
            if (action->shortcut() == QKeySequence::Save) {
                save = action;
                break;
            }
        }
        QVERIFY(save);
        QVERIFY(!save->isEnabled());

        source->discardPendingEdits();
        QVERIFY(header->isEnabled());
        QVERIFY(save->isEnabled());
    }

    void songBrowserSortsNumericIdsDescendingByDefault()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        for (const int id : { 1, 2, 10 }) {
            QVERIFY(root.mkpath(QString::number(id)));
            write(QDir(root.filePath(QString::number(id))), QStringLiteral("song.toml"),
                QStringLiteral("title = \"Song %1\"\nlanguage = \"en\"\n").arg(id).toUtf8());
        }

        Library library;
        library.setRoot(dir.path());
        library.rescan();
        SongBrowser browser(&library);
        QTreeWidget *tree = browser.findChild<QTreeWidget *>();
        QVERIFY(tree);
        QVERIFY(tree->isSortingEnabled());
        QVERIFY(tree->header()->sectionsClickable());
        QCOMPARE(tree->header()->sortIndicatorSection(), 0);
        QCOMPARE(tree->header()->sortIndicatorOrder(), Qt::DescendingOrder);
        QCOMPARE(tree->topLevelItemCount(), 3);
        QCOMPARE(tree->topLevelItem(0)->text(0), QStringLiteral("10"));
        QCOMPARE(tree->topLevelItem(1)->text(0), QStringLiteral("2"));
        QCOMPARE(tree->topLevelItem(2)->text(0), QStringLiteral("1"));

        tree->sortItems(0, Qt::AscendingOrder);
        QCOMPARE(tree->topLevelItem(0)->text(0), QStringLiteral("1"));
        QCOMPARE(tree->topLevelItem(1)->text(0), QStringLiteral("2"));
        QCOMPARE(tree->topLevelItem(2)->text(0), QStringLiteral("10"));
    }

    void phraseBreakEditKeepsTheAlignmentScrollPosition()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"),
            "title = \"Long alignment\"\n"
            "time_sig_numerator = 4\n"
            "time_sig_denominator = 4\n\n"
            "[parts.Soprano]\n"
            "choral_type = \"soprano\"\n"
            "notes = \"\"\"\n"
            "c'4 d'4 e'4 f'4 | g'4 a'4 b'4 c''4 | c''4 b'4 a'4 g'4 |\n"
            "f'4 e'4 d'4 c'4 | c'4 d'4 e'4 f'4 | g'4 a'4 b'4 c''4\n"
            "\"\"\"\n\n"
            "[lyrics.1]\n"
            "text = \"one two three four five six seven eight nine ten eleven twelve "
            "thirteen fourteen fifteen sixteen seventeen eighteen nineteen twenty "
            "twentyone twentytwo twentythree twentyfour\"\n");
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        LyricsPanel panel(&session);
        panel.resize(360, 420);
        panel.show();

        QTabWidget *tabs = panel.findChild<QTabWidget *>();
        QTableWidget *grid = panel.findChild<QTableWidget *>();
        QVERIFY(tabs);
        QVERIFY(grid);
        tabs->setCurrentIndex(1);
        QCoreApplication::processEvents();

        QVERIFY(grid->columnCount() >= 20);
        grid->setCurrentCell(0, 18);
        grid->scrollToItem(grid->item(0, 18));
        QCoreApplication::processEvents();
        const int before = grid->horizontalScrollBar()->value();
        QVERIFY(before > 0);
        QSignalSpy scrollChanges(grid->horizontalScrollBar(), &QScrollBar::valueChanged);

        const QRect breakCell = grid->visualItemRect(grid->item(0, 18));
        QVERIFY(grid->viewport()->rect().contains(breakCell.center()));
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier,
            breakCell.center());
        QCoreApplication::processEvents();

        QVERIFY(session.phraseBreakAt(PhraseBreak { 5, 48 }).has_value());
        QCOMPARE(grid->horizontalScrollBar()->value(), before);
        QCOMPARE(grid->currentColumn(), 18);

        const QRect sameBreakCell = grid->visualItemRect(grid->item(0, 18));
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier,
            sameBreakCell.center());
        QCoreApplication::processEvents();

        QVERIFY(!session.phraseBreakAt(PhraseBreak { 5, 48 }).has_value());
        QCOMPARE(grid->horizontalScrollBar()->value(), before);
        QCOMPARE(grid->currentColumn(), 18);
        bool jumpedToStart = false;
        for (const QList<QVariant> &arguments : scrollChanges)
            jumpedToStart = jumpedToStart || arguments.constFirst().toInt() == 0;
        QVERIFY(!jumpedToStart);
    }

    void restsAppearInTheAlignmentGridAndTakePhraseBreaks()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"),
            "title = \"Rest boundaries\"\n"
            "time_sig_numerator = 4\n"
            "time_sig_denominator = 4\n\n"
            "[parts.Soprano]\n"
            "choral_type = \"soprano\"\n"
            "notes = \"c'2 r8 d'8 e'4\"\n\n"
            "[lyrics.1]\n"
            "text = \"one two three\"\n");
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        LyricsPanel panel(&session);

        QTableWidget *grid = panel.findChild<QTableWidget *>();
        QVERIFY(grid);
        QCOMPARE(grid->columnCount(), 4);
        QCOMPARE(grid->item(1, 0)->text(), QStringLiteral("C4/2"));
        QCOMPARE(grid->item(1, 1)->text(), QStringLiteral("rest/8"));
        QCOMPARE(grid->item(1, 2)->text(), QStringLiteral("D4/8"));
        QCOMPARE(grid->item(2, 0)->text(), QStringLiteral("one"));
        QVERIFY(grid->item(2, 1)->text().isEmpty());
        QCOMPARE(grid->item(2, 2)->text(), QStringLiteral("two"));

        // The note before the rest and the rest itself expose distinct break
        // boundaries, so the latter can place a break after the silent beat.
        const QModelIndex restBreak = grid->model()->index(0, 1);
        QVERIFY(QMetaObject::invokeMethod(grid, "cellClicked", Qt::DirectConnection,
            Q_ARG(int, restBreak.row()), Q_ARG(int, restBreak.column())));
        QVERIFY(session.phraseBreakAt(PhraseBreak { 1, 40 }).has_value());
        QVERIFY(!session.phraseBreakAt(PhraseBreak { 1, 32 }).has_value());

        const QModelIndex precedingNoteBreak = grid->model()->index(0, 0);
        QVERIFY(QMetaObject::invokeMethod(grid, "cellClicked", Qt::DirectConnection,
            Q_ARG(int, precedingNoteBreak.row()), Q_ARG(int, precedingNoteBreak.column())));
        QVERIFY(session.phraseBreakAt(PhraseBreak { 1, 32 }).has_value());
        QVERIFY(session.phraseBreakAt(PhraseBreak { 1, 40 }).has_value());

        // Score double-clicks still address lyric-slot numbers, not the newly
        // expanded visible-column numbers.
        panel.focusSlot(QStringLiteral("Soprano"), 1);
        QCOMPARE(grid->currentColumn(), 2);
    }

    void delayedLyricsCommitStaysWithItsOriginalLanguage()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        write(root, QStringLiteral("song_es.toml"), "title = \"Cara a cara\"\n");
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        LyricsPanel panel(&session);

        QPlainTextEdit *verse = editorWithText(panel, QStringLiteral("one two"));
        QVERIFY(verse);
        verse->setPlainText(QStringLiteral("draft stays in English"));
        QVERIFY(panel.hasPendingEdits());

        // Exercise the dangerous path directly: switch the session without the
        // main window's normal pre-switch flush, then let the timer fire.
        session.setCurrentLanguage(QStringLiteral("es"));
        QTest::qWait(700);

        QCOMPARE(session.document(QStringLiteral("en"))
                     ->lyrics.value(QStringLiteral("1")).rawText,
            QStringLiteral("draft stays in English"));
        QVERIFY(session.document(QStringLiteral("es"))->lyrics.isEmpty());
        QCOMPARE(session.currentLanguage(), QStringLiteral("es"));
    }

    void unrelatedDocumentRefreshDoesNotEraseHeaderTyping()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        Session session;
        QVERIFY(session.openSong(root.filePath(QStringLiteral("song.toml"))));
        HeaderPanel panel(&session);

        QLineEdit *title = lineEditWithText(panel, QStringLiteral("Face to Face"));
        QVERIFY(title);
        title->setText(QStringLiteral("Title still being typed"));
        QVERIFY(panel.hasPendingEdits());

        session.mutate(QStringLiteral("Unrelated change"),
            [](SongDocument &doc) { doc.tempoBpm.set(101); });
        QCOMPARE(title->text(), QStringLiteral("Title still being typed"));

        panel.commitPendingEdits();
        QCOMPARE(session.document().title.valueOr(QString()),
            QStringLiteral("Title still being typed"));
    }

    void translationLanguageCodeMustBeSafeAndUnique()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        write(root, QStringLiteral("song.toml"), baseSong());
        const auto loaded = io::load(root.filePath(QStringLiteral("song.toml")));
        QVERIFY(loaded);
        TranslationDialog dialog(*loaded,
            { QStringLiteral("en"), QStringLiteral("es") });
        QComboBox *language = dialog.findChild<QComboBox *>();
        QDialogButtonBox *buttons = dialog.findChild<QDialogButtonBox *>();
        QVERIFY(language);
        QVERIFY(buttons);

        language->setEditText(QStringLiteral("../escape"));
        QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
        language->setEditText(QStringLiteral("es"));
        QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
        language->setEditText(QStringLiteral("pt-br"));
        QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
        QCOMPARE(dialog.languageCode(), QStringLiteral("pt-BR"));
    }

    void newSongUsesAnAutomaticLocalDraftSlot()
    {
        QTemporaryDir dir;
        Library library;
        library.setRoot(dir.path());
        library.rescan();
        NewSongDialog dialog(&library);

        bool mentionsLocalDraft = false;
        for (const QLabel *label : dialog.findChildren<QLabel *>()) {
            QVERIFY(label->text() != QStringLiteral("Song number"));
            mentionsLocalDraft |= label->text().contains(QStringLiteral("local draft folder"));
        }
        QVERIFY(mentionsLocalDraft);

        const SongDocument draft = dialog.buildDocument();
        QCOMPARE(draft.workId, 1);
        QCOMPARE(draft.path, QDir(dir.path()).filePath(QStringLiteral("1/song.toml")));
        QVERIFY(!draft.headnote.present());
        auto *headnote = dialog.findChild<QPlainTextEdit *>("songHeadnote");
        QVERIFY(headnote);
        headnote->setPlainText("For my family\n1914");
        QCOMPARE(dialog.buildDocument().headnote.valueOr({}), headnote->toPlainText());
    }

    void corpusUpdateStateIsVisibleWithoutDependingOnColor()
    {
        QTemporaryDir dir;
        Library library;
        library.setRoot(dir.path());
        SongBrowser browser(&library);
        browser.show();
        browser.setManagedCorpusStatus(CorpusUpdateState::UpdateAvailable,
            QStringLiteral("Update available: abc → def • checked today"),
            QStringLiteral("Latest commit: def"), 2);

        QPushButton *update = nullptr;
        QPushButton *backups = nullptr;
        for (QPushButton *button : browser.findChildren<QPushButton *>()) {
            if (button->text() == QStringLiteral("Update OP-songs…"))
                update = button;
            if (button->text() == QStringLiteral("Backups (2)…"))
                backups = button;
        }
        QVERIFY(update);
        QVERIFY(backups);
        QVERIFY(update->isVisibleTo(&browser));
        QVERIFY(update->styleSheet().contains(QStringLiteral("#f0c84b")));
        QCOMPARE(update->toolTip(), QStringLiteral("Latest commit: def"));

        browser.setManagedCorpusStatus(CorpusUpdateState::Current,
            QStringLiteral("Installed def • current as of today"),
            QStringLiteral("Current as of: today"), 2);
        QCOMPARE(update->text(), QStringLiteral("OP-songs is current"));
        QVERIFY(update->styleSheet().isEmpty());
    }

    void backupManagerDisplaysCommitAndFreshness()
    {
        QTemporaryDir dir;
        const QString target = dir.filePath(QStringLiteral("OP-songs"));
        const QString backup = target + QStringLiteral(".backup-20260811-120000");
        corpus::SnapshotInfo snapshot;
        snapshot.commitSha = QString(40, u'a');
        snapshot.commitDate
            = QDateTime::fromString(QStringLiteral("2026-08-10T12:00:00Z"), Qt::ISODate);
        snapshot.currentAsOf
            = QDateTime::fromString(QStringLiteral("2026-08-11T12:00:00Z"), Qt::ISODate);
        QVERIFY(corpus::writeSnapshot(backup, snapshot));

        CorpusBackupDialog dialog(target);
        QTreeWidget *tree = dialog.findChild<QTreeWidget *>();
        QVERIFY(tree);
        QCOMPARE(tree->topLevelItemCount(), 1);
        QCOMPARE(tree->topLevelItem(0)->text(1), QString(10, u'a'));
        QVERIFY(tree->topLevelItem(0)->text(2) != QStringLiteral("Unknown"));
        QVERIFY(tree->topLevelItem(0)->text(3) != QStringLiteral("Unknown"));
    }
};

QTEST_MAIN(UiWorkflowTests)
#include "UiWorkflowTests.moc"
