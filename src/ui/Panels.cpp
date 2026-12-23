// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com

#include "Panels.h"

#include "Dialogs.h"
#include "core/Clefs.h"
#include "core/Voicing.h"
#include <QIntValidator>
#include <limits>

#include <QCheckBox>
#include <QEvent>
#include <QComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextOption>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace ope::ui {
namespace {

// A blank optional staff field must be committable on focus loss as well as
// with Enter. QIntValidator alone treats blank text as an unfinished number.
class OptionalIntValidator : public QIntValidator {
public:
    explicit OptionalIntValidator(QObject *parent)
        : QIntValidator(std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), parent) {}
    State validate(QString &text, int &position) const override
    {
        return text.trimmed().isEmpty() ? Acceptable : QIntValidator::validate(text, position);
    }
};

QString formatSeconds(double seconds)
{
    const int total = static_cast<int>(seconds);
    return QStringLiteral("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QChar(u'0'));
}

QColor severityColor(Severity severity)
{
    switch (severity) {
    case Severity::Error: return QColor(0xd1, 0x24, 0x2f);
    case Severity::Warning: return QColor(0x9a, 0x67, 0x00);
    case Severity::Info: return QColor(0x57, 0x60, 0x6a);
    }
    return {};
}

QString severityLabel(Severity severity)
{
    switch (severity) {
    case Severity::Error: return QObject::tr("Error");
    case Severity::Warning: return QObject::tr("Warning");
    case Severity::Info: return QObject::tr("Info");
    }
    return {};
}

class TomlHighlighter final : public QSyntaxHighlighter {
public:
    explicit TomlHighlighter(QTextDocument *document) : QSyntaxHighlighter(document) {}

protected:
    void highlightBlock(const QString &text) override
    {
        QTextCharFormat comment;
        comment.setForeground(QColor(0x6a, 0x73, 0x7d));
        comment.setFontItalic(true);
        apply(QStringLiteral("#[^\\n]*$"), text, comment);

        QTextCharFormat table;
        table.setForeground(QColor(0x82, 0x5a, 0xc2));
        table.setFontWeight(QFont::Bold);
        apply(QStringLiteral("^\\s*\\[\\[?[^]\\n]+\\]\\]?\\s*$"), text, table);

        QTextCharFormat key;
        key.setForeground(QColor(0x05, 0x5f, 0xa3));
        key.setFontWeight(QFont::DemiBold);
        apply(QStringLiteral("^\\s*[A-Za-z0-9_.\\\"'-]+(?=\\s*=)"), text, key);

        QTextCharFormat literal;
        literal.setForeground(QColor(0x95, 0x3d, 0x00));
        apply(QStringLiteral("\\b(?:true|false|[-+]?(?:\\d+(?:\\.\\d*)?|\\.\\d+))\\b"),
            text, literal);

        QTextCharFormat string;
        string.setForeground(QColor(0x1a, 0x7f, 0x37));
        apply(QStringLiteral("\"(?:\\\\.|[^\"\\\\])*\"|'[^']*'"), text, string);

        // TOML multiline strings need block state so wrapped note and lyric
        // bodies remain highlighted between their delimiters.
        const QString delimiter = QStringLiteral("\"\"\"");
        int start = previousBlockState() == 1 ? 0 : text.indexOf(delimiter);
        if (start < 0) {
            setCurrentBlockState(0);
            return;
        }
        const int searchFrom = previousBlockState() == 1 ? 0 : start + delimiter.size();
        const int end = text.indexOf(delimiter, searchFrom);
        if (end < 0) {
            setFormat(start, text.size() - start, string);
            setCurrentBlockState(1);
        } else {
            setFormat(start, end + delimiter.size() - start, string);
            setCurrentBlockState(0);
        }
    }

private:
    void apply(const QString &pattern, const QString &text, const QTextCharFormat &format)
    {
        QRegularExpression expression(pattern);
        auto matches = expression.globalMatch(text);
        while (matches.hasNext()) {
            const QRegularExpressionMatch match = matches.next();
            setFormat(match.capturedStart(), match.capturedLength(), format);
        }
    }
};

void addTimeSignatureDenominators(QComboBox *box)
{
    for (const int denominator : ticks::TimeSignatureDenominators)
        box->addItem(QString::number(denominator), denominator);
}

void selectTimeSignatureDenominator(QComboBox *box, int denominator)
{
    for (int i = box->count() - 1; i >= 0; --i) {
        if (!ticks::isSupportedTimeSignatureDenominator(box->itemData(i).toInt()))
            box->removeItem(i);
    }
    int index = box->findData(denominator);
    if (index < 0) {
        box->addItem(QObject::tr("%1 (unsupported)").arg(denominator), denominator);
        index = box->count() - 1;
    }
    box->setCurrentIndex(index);
}

} // namespace

// ------------------------------------------------------------- HeaderPanel ---

HeaderPanel::HeaderPanel(Session *session, QWidget *parent) : QWidget(parent), m_session(session)
{
    auto *layout = new QFormLayout(this);
    layout->setLabelAlignment(Qt::AlignRight);
    // Allow wide fields (notably Key + Convert) below their labels when the
    // Details dock is narrow, rather than increasing the whole window's minimum width.
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_title = new QLineEdit(this);
    m_subtitle = new QLineEdit(this);
    m_headnote = makeHeadnoteEditor(this);
    m_inheritHeadnote = new QPushButton(tr("Inherit"), this);
    m_inheritHeadnote->setObjectName(QStringLiteral("inheritHeadnote"));
    m_inheritHeadnote->setToolTip(tr("Remove the translation's override and use the headnote from song.toml."));
    m_inheritHeadnote->hide();
    connect(m_inheritHeadnote, &QPushButton::clicked, this, [this] {
        m_session->mutate(tr("Inherit headnote"), [](SongDocument &doc) { doc.headnote.clear(); });
    });
    m_key = new QComboBox(this);
    m_key->setObjectName(QStringLiteral("songKeySignature"));
    m_key->setToolTip(tr("Key signature metadata. Use Convert to transpose all notes as well."));
    m_key->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_key->setMinimumContentsLength(1);
    for (const QString &key : validKeySignatures()) {
        m_key->addItem(key);
        m_key->addItem(key + u'm');
    }
    m_key->setEditable(true);
    m_timeNumerator = new QSpinBox(this);
    m_timeNumerator->setRange(1, 32);
    m_timeDenominator = new QComboBox(this);
    addTimeSignatureDenominators(m_timeDenominator);
    m_tempo = new QSpinBox(this);
    m_tempo->setRange(20, 300);
    m_tempo->setSuffix(tr(" bpm"));
    m_verseCount = new QSpinBox(this);
    m_verseCount->setRange(0, 40);
    m_active = new QCheckBox(tr("Published (active)"), this);
    m_converge = new QComboBox(this);
    m_converge->addItem(tr("automatic"), QVariant());
    m_converge->addItem(tr("always"), true);
    m_converge->addItem(tr("never"), false);
    m_converge->setToolTip(tr("converge_verses: print shared lines once instead of repeating "
                              "them under every verse. Automatic turns it on when the song "
                              "uses [lyrics.sN] sections."));
    m_interleave = new QComboBox(this);
    m_interleave->setObjectName(QStringLiteral("interleaveVerseLyrics"));
    m_interleave->addItem(tr("Default (off)"), QVariant());
    m_interleave->addItem(tr("On — by verse"), true);
    m_interleave->addItem(tr("Off — by voice"), false);
    m_interleave->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_interleave->setMinimumContentsLength(12);
    m_interleave->setToolTip(tr(
        "interleave_verse_lyrics: group score lyric rows by verse, with each verse's "
        "lead followed by its responses. Off groups rows by voice. Default omits "
        "the field; translations inherit song.toml unless On or Off is selected. "
        "This controls score layout, not playback or lyric text."));
    m_optionalBreakThreshold = new QLineEdit(this);
    m_optionalBreakThreshold->setObjectName(QStringLiteral("optionalBreakThresholdTicks"));
    auto *thresholdValidator = new OptionalIntValidator(m_optionalBreakThreshold);
    thresholdValidator->setRange(1, std::numeric_limits<int>::max());
    m_optionalBreakThreshold->setValidator(thresholdValidator);
    m_optionalBreakThreshold->setToolTip(tr(
        "optional_break_threshold_ticks: take an optional break once this many ticks "
        "have passed since the last taken break (quarter = 16, 4/4 bar = 64). "
        "Leave blank for automatic calculation, or to inherit song.toml in a translation."));
    m_timeSigChanges = new QPushButton(this);
    m_timeSigChanges->setToolTip(tr("Measures whose metre differs from the song's"));
    m_copyrights = new QPlainTextEdit(this);
    m_copyrights->setPlaceholderText(tr("One copyright line per row; the OpenPsalm arrangement "
                                        "line goes last"));
    m_copyrights->setMaximumHeight(96);
    m_commentary = new QPlainTextEdit(this);
    m_commentary->setPlaceholderText(tr("HTML shown under the score on the song page"));
    m_commentary->setMaximumHeight(72);
    m_inherited = new QLabel(this);
    m_inherited->setWordWrap(true);
    m_inherited->setStyleSheet(QStringLiteral("color: #57606a; font-style: italic;"));

    auto *metre = new QWidget(this);
    metre->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *metreLayout = new QHBoxLayout(metre);
    metreLayout->setContentsMargins(0, 0, 0, 0);
    metreLayout->addWidget(m_timeNumerator);
    metreLayout->addWidget(new QLabel(QStringLiteral("/"), metre));
    metreLayout->addWidget(m_timeDenominator);
    metreLayout->addStretch();

    layout->addRow(tr("Title"), m_title);
    layout->addRow(tr("Subtitle"), m_subtitle);
    auto *headnoteRow = new QHBoxLayout;
    headnoteRow->addWidget(m_headnote, 1);
    headnoteRow->addWidget(m_inheritHeadnote);
    layout->addRow(tr("Headnote"), headnoteRow);
    auto *keyField = new QWidget(this);
    keyField->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    auto *keyRow = new QHBoxLayout(keyField);
    keyRow->setContentsMargins(0, 0, 0, 0);
    // Keep both controls readable when the form has to wrap this field.
    keyRow->setSizeConstraint(QLayout::SetMinimumSize);
    keyRow->addWidget(m_key, 1);
    auto *transpose = new QPushButton(tr("Convert…"), this);
    transpose->setObjectName(QStringLiteral("transposeSong"));
    transpose->setToolTip(tr("Transpose every voice and change the key signature"));
    connect(transpose, &QPushButton::clicked, this, &HeaderPanel::transposeRequested);
    keyRow->addWidget(transpose);
    layout->addRow(tr("Key"), keyField);
    layout->addRow(tr("Metre"), metre);
    layout->addRow(tr("Tempo"), m_tempo);
    layout->addRow(tr("Verses"), m_verseCount);
    layout->addRow(tr("Metre changes"), m_timeSigChanges);
    layout->addRow(tr("Converge verses"), m_converge);
    layout->addRow(tr("Interleave verses"), m_interleave);
    layout->addRow(tr("Break threshold"), m_optionalBreakThreshold);
    layout->addRow(QString(), m_active);
    layout->addRow(tr("Copyrights"), m_copyrights);
    layout->addRow(tr("Commentary"), m_commentary);
    layout->addRow(QString(), m_inherited);

    const auto onEdit = [this] { commit(); };
    const auto pending = [this] {
        if (m_loading || m_pending)
            return;
        m_pending = true;
        Q_EMIT pendingEditsChanged(true);
    };
    connect(m_optionalBreakThreshold, &QLineEdit::textChanged, this, pending);
    connect(m_optionalBreakThreshold, &QLineEdit::editingFinished, this, onEdit);
    connect(m_title, &QLineEdit::textChanged, this, pending);
    connect(m_subtitle, &QLineEdit::textChanged, this, pending);
    connect(m_headnote, &QPlainTextEdit::textChanged, this, pending);
    connect(m_timeNumerator, &QSpinBox::valueChanged, this, pending);
    connect(m_tempo, &QSpinBox::valueChanged, this, pending);
    connect(m_verseCount, &QSpinBox::valueChanged, this, pending);
    connect(m_copyrights, &QPlainTextEdit::textChanged, this, pending);
    connect(m_commentary, &QPlainTextEdit::textChanged, this, pending);
    connect(m_title, &QLineEdit::editingFinished, this, onEdit);
    connect(m_subtitle, &QLineEdit::editingFinished, this, onEdit);
    connect(m_key, &QComboBox::currentTextChanged, this, onEdit);
    connect(m_timeNumerator, &QSpinBox::editingFinished, this, onEdit);
    connect(m_timeDenominator, &QComboBox::currentIndexChanged, this, onEdit);
    connect(m_tempo, &QSpinBox::editingFinished, this, onEdit);
    connect(m_verseCount, &QSpinBox::editingFinished, this, onEdit);
    connect(m_active, &QCheckBox::toggled, this, onEdit);
    connect(m_converge, &QComboBox::currentIndexChanged, this, onEdit);
    connect(m_interleave, &QComboBox::currentIndexChanged, this, onEdit);
    connect(m_timeSigChanges, &QPushButton::clicked, this, &HeaderPanel::editTimeSigChanges);
    // A multi-line box has no editingFinished, and polling textChanged would put
    // one undo step on the stack per keystroke. Commit when focus leaves it.
    m_headnote->installEventFilter(this);
    m_copyrights->installEventFilter(this);
    m_commentary->installEventFilter(this);

    connect(session, &Session::documentChanged, this, &HeaderPanel::refresh);
    connect(session, &Session::languageChanged, this, &HeaderPanel::refresh);
    refresh();
}

bool HeaderPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::FocusOut
        && (watched == m_headnote || watched == m_copyrights || watched == m_commentary))
        commit();
    return QWidget::eventFilter(watched, event);
}

void HeaderPanel::editTimeSigChanges()
{
    if (!m_session->isOpen())
        return;
    const SongDocument &effective = m_session->effectiveDocument();
    TimeSigChangesDialog dialog(
        effective.timeSigChanges.valueOr({}), effective.measureCount(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QList<TimeSigChange> changes = dialog.changes();
    m_session->mutate(tr("Edit metre changes"), [&changes](SongDocument &doc) {
        if (changes.isEmpty())
            doc.timeSigChanges.clear();
        else
            doc.timeSigChanges.set(changes);
    });
}

void HeaderPanel::refresh()
{
    // A score or lyric edit also emits documentChanged. Do not let that
    // unrelated refresh replace title/commentary text that is still being
    // edited and has not reached the session yet.
    if (m_pending && m_session->isOpen())
        return;
    m_loading = true;
    const bool open = m_session->isOpen();
    setEnabled(open);
    if (!open) {
        m_loading = false;
        return;
    }
    const SongDocument &doc = m_session->document();
    const SongDocument &effective = m_session->effectiveDocument();

    m_title->setText(doc.title.valueOr(effective.title.valueOr(QString())));
    m_subtitle->setText(doc.subtitle.valueOr(effective.subtitle.valueOr(QString())));
    m_headnote->setPlainText(effective.headnote.valueOr(QString()));
    // Qt normalizes line endings. Compare against the displayed text so that
    // editing another field never rewrites a headnote or creates an override.
    m_displayedHeadnote = m_headnote->toPlainText();
    m_inheritHeadnote->setVisible(doc.isOverlay);
    m_inheritHeadnote->setEnabled(doc.headnote.present());
    m_key->setCurrentText(effective.keySignature.valueOr(QStringLiteral("C")));
    m_timeNumerator->setValue(effective.timeSigNumerator.valueOr(4));
    selectTimeSignatureDenominator(m_timeDenominator, effective.timeSigDenominator.valueOr(4));
    m_tempo->setValue(effective.tempoBpm.valueOr(100));
    m_optionalBreakThreshold->setText(doc.optionalBreakThresholdTicks.present()
            ? QString::number(*doc.optionalBreakThresholdTicks) : QString());
    m_optionalBreakThreshold->setPlaceholderText(doc.isOverlay
            && effective.optionalBreakThresholdTicks.present()
        ? tr("Inherited: %1").arg(*effective.optionalBreakThresholdTicks)
        : tr("Automatic"));
    m_verseCount->setValue(effective.verseCount.valueOr(0));
    m_active->setChecked(effective.active.valueOr(true));
    m_converge->setCurrentIndex(!effective.convergeVerses.present() ? 0
            : *effective.convergeVerses                             ? 1
                                                                    : 2);
    const SongDocument *base = m_session->baseDocument();
    m_interleave->setItemText(0, doc.isOverlay
            ? (base && base->interleaveVerseLyrics.valueOr(false) ? tr("Inherited (on)") : tr("Inherited (off)"))
            : tr("Default (off)"));
    m_interleave->setCurrentIndex(!doc.interleaveVerseLyrics.present() ? 0
            : *doc.interleaveVerseLyrics ? 1 : 2);
    m_copyrights->setPlainText(effective.copyrights.valueOr({}).join(u'\n'));
    m_commentary->setPlainText(effective.commentary.valueOr(QString()));

    const int changes = static_cast<int>(effective.timeSigChanges.valueOr({}).size());
    m_timeSigChanges->setText(changes == 0 ? tr("none — edit…")
                                           : tr("%n change(s) — edit…", nullptr, changes));

    if (doc.isOverlay) {
        QStringList inherited;
        const auto note = [&inherited](const QString &name, bool present) {
            if (!present)
                inherited.append(name);
        };
        note(tr("headnote"), doc.headnote.present());
        note(tr("key"), doc.keySignature.present());
        note(tr("metre"), doc.timeSigNumerator.present());
        note(tr("tempo"), doc.tempoBpm.present());
        note(tr("verse count"), doc.verseCount.present());
        note(tr("verse interleaving"), doc.interleaveVerseLyrics.present());
        note(tr("phrase breaks"), doc.phraseBreaks.present());
        note(tr("optional break ticks"), doc.optionalBreakThresholdTicks.present());
        m_inherited->setText(inherited.isEmpty()
                ? tr("This translation overrides every header field.")
                : tr("Inherited from song.toml: %1. Editing one here creates an override.")
                      .arg(inherited.join(QStringLiteral(", "))));
        m_inherited->show();
    } else {
        m_inherited->hide();
    }
    m_loading = false;
}

void HeaderPanel::commit()
{
    if (m_loading || !m_session->isOpen())
        return;

    const bool hadPending = m_pending;
    m_pending = false;
    if (hadPending)
        Q_EMIT pendingEditsChanged(false);

    const QStringList copyrights = m_copyrights->toPlainText().split(u'\n', Qt::SkipEmptyParts);
    const QString commentary = m_commentary->toPlainText();
    const QString title = m_title->text();
    const QString subtitle = m_subtitle->text();
    const QString headnote = m_headnote->toPlainText();
    const QString key = m_key->currentText();
    const int numerator = m_timeNumerator->value();
    const int denominator = m_timeDenominator->currentData().toInt();
    const int tempo = m_tempo->value();
    const int verses = m_verseCount->value();
    const bool active = m_active->isChecked();
    const QVariant converge = m_converge->currentData();
    const QVariant interleave = m_interleave->currentData();
    const auto threshold = m_optionalBreakThreshold->text().trimmed().isEmpty()
        ? std::optional<int>() : std::optional<int>(m_optionalBreakThreshold->text().toInt());

    // Compare against the *effective* value, but write only the fields that
    // actually moved. On a translation every untouched field must stay absent:
    // materialising the inherited tempo and metre into song_es.toml the moment
    // someone fixes a typo in the title is exactly the silent divergence the
    // overlay format exists to prevent.
    const SongDocument &effective = m_session->effectiveDocument();
    QStringList changed;
    const auto differs = [&changed](bool condition, const char *name) {
        if (condition)
            changed.append(QString::fromLatin1(name));
        return condition;
    };
    const bool titleChanged = differs(effective.title.valueOr(QString()) != title, "title");
    const bool subtitleChanged
        = differs(effective.subtitle.valueOr(QString()) != subtitle, "subtitle");
    const bool headnoteChanged = differs(m_displayedHeadnote != headnote, "headnote");
    const bool keyChanged = differs(effective.keySignature.valueOr(QString()) != key, "key");
    const bool metreChanged = differs(effective.timeSigNumerator.valueOr(4) != numerator
            || effective.timeSigDenominator.valueOr(4) != denominator,
        "metre");
    const bool tempoChanged = differs(effective.tempoBpm.valueOr(100) != tempo, "tempo");
    const bool versesChanged = differs(effective.verseCount.valueOr(0) != verses, "verses");
    const bool activeChanged = differs(effective.active.valueOr(true) != active, "active");
    const bool copyrightsChanged
        = differs(effective.copyrights.valueOr({}) != copyrights, "copyrights");
    const bool commentaryChanged
        = differs(effective.commentary.valueOr(QString()) != commentary, "commentary");
    const bool convergeChanged
        = differs(effective.convergeVerses.opt() != (converge.isValid()
                          ? std::optional<bool>(converge.toBool())
                          : std::nullopt),
            "converge_verses");
    const bool interleaveChanged
        = differs(m_session->document().interleaveVerseLyrics.opt() != (interleave.isValid()
                          ? std::optional<bool>(interleave.toBool()) : std::nullopt),
            "interleave_verse_lyrics");
    const bool thresholdChanged = differs(m_optionalBreakThreshold->hasAcceptableInput()
            && m_session->document().optionalBreakThresholdTicks.opt() != threshold,
        "optional_break_threshold_ticks");
    if (changed.isEmpty())
        return;

    m_session->mutate(tr("Edit song details"), [&](SongDocument &doc) {
        if (thresholdChanged) {
            if (threshold)
                doc.optionalBreakThresholdTicks.set(*threshold);
            else
                doc.optionalBreakThresholdTicks.clear();
        }
        if (titleChanged)
            doc.title.set(title);
        if (subtitleChanged) {
            if (subtitle.isEmpty())
                doc.subtitle.clear();
            else
                doc.subtitle.set(subtitle);
        }
        if (headnoteChanged) {
            // An explicit empty translation suppresses the base headnote.
            if (!doc.isOverlay && headnote.trimmed().isEmpty())
                doc.headnote.clear();
            else
                doc.headnote.set(headnote);
        }
        if (keyChanged)
            doc.keySignature.set(key);
        if (metreChanged) {
            doc.timeSigNumerator.set(numerator);
            doc.timeSigDenominator.set(denominator);
        }
        if (tempoChanged)
            doc.tempoBpm.set(tempo);
        if (versesChanged && verses > 0)
            doc.verseCount.set(verses);
        if (activeChanged) {
            // `active` is only written when it is false: absent means true, and
            // a gratuitous `active = true` would show up in every diff.
            if (active)
                doc.active.clear();
            else
                doc.active.set(false);
        }
        if (copyrightsChanged) {
            if (copyrights.isEmpty())
                doc.copyrights.clear();
            else
                doc.copyrights.set(copyrights);
        }
        if (commentaryChanged) {
            if (commentary.trimmed().isEmpty())
                doc.commentary.clear();
            else
                doc.commentary.set(commentary);
        }
        if (convergeChanged) {
            if (converge.isValid())
                doc.convergeVerses.set(converge.toBool());
            else
                doc.convergeVerses.clear();
        }
        if (interleaveChanged) {
            if (interleave.isValid())
                doc.interleaveVerseLyrics.set(interleave.toBool());
            else
                doc.interleaveVerseLyrics.clear();
        }
    });
}

// ----------------------------------------------------------- ProblemsPanel ---

ProblemsPanel::ProblemsPanel(Session *session, QWidget *parent)
    : QWidget(parent), m_session(session)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    auto *controls = new QHBoxLayout;
    m_summary = new QLabel(this);
    m_summary->setWordWrap(true);
    m_summary->setMinimumWidth(1);
    m_summary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_showWarnings = new QCheckBox(tr("Warnings"), this);
    m_showWarnings->setChecked(true);
    m_showInfo = new QCheckBox(tr("Info"), this);
    m_showInfo->setChecked(true);
    controls->addWidget(m_summary, 1);
    controls->addWidget(m_showWarnings);
    controls->addWidget(m_showInfo);
    layout->addLayout(controls);

    m_tree = new QTreeWidget(this);
    // Finding text and resized columns must scroll inside the dock, not raise
    // the dock's minimum width and push a snapped main window off-screen.
    m_tree->setMinimumWidth(1);
    m_tree->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    m_tree->setColumnCount(4);
    m_tree->setHeaderLabels({ tr("Severity"), tr("Rule"), tr("Where"), tr("Problem") });
    m_tree->setRootIsDecorated(false);
    m_tree->setAlternatingRowColors(true);
    m_tree->header()->setSectionResizeMode(3, QHeaderView::Stretch);
    layout->addWidget(m_tree);

    connect(m_showWarnings, &QCheckBox::toggled, this, &ProblemsPanel::refresh);
    connect(m_showInfo, &QCheckBox::toggled, this, &ProblemsPanel::refresh);
    connect(session, &Session::documentChanged, this, &ProblemsPanel::refresh);
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item, int) {
        const int index = item->data(0, Qt::UserRole).toInt();
        if (index >= 0 && index < m_session->findings().size())
            Q_EMIT navigate(m_session->findings().at(index));
    });
    refresh();
}

void ProblemsPanel::refresh()
{
    m_tree->clear();
    const QList<Finding> &findings = m_session->findings();

    if (!m_sourceError.isEmpty()) {
        auto *source = new QTreeWidgetItem(m_tree);
        source->setText(0, severityLabel(Severity::Error));
        source->setForeground(0, severityColor(Severity::Error));
        source->setText(1, QStringLiteral("E-TOML"));
        source->setText(2, tr("Source pane"));
        source->setText(3, m_sourceError);
        source->setData(0, Qt::UserRole, -1);
    }

    QList<int> order;
    for (int i = 0; i < findings.size(); ++i)
        order.append(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return static_cast<int>(findings.at(a).severity) < static_cast<int>(findings.at(b).severity);
    });

    for (const int index : order) {
        const Finding &finding = findings.at(index);
        if (finding.severity == Severity::Warning && !m_showWarnings->isChecked())
            continue;
        if (finding.severity == Severity::Info && !m_showInfo->isChecked())
            continue;
        auto *item = new QTreeWidgetItem(m_tree);
        item->setText(0, severityLabel(finding.severity));
        item->setForeground(0, severityColor(finding.severity));
        item->setText(1, finding.rule);
        item->setText(2, finding.location());
        item->setText(3, finding.fixHint.isEmpty()
                ? finding.message
                : QStringLiteral("%1  —  %2").arg(finding.message, finding.fixHint));
        item->setData(0, Qt::UserRole, index);
    }
    for (int column = 0; column < 3; ++column)
        m_tree->resizeColumnToContents(column);
    m_summary->setText(summary());
}

void ProblemsPanel::setSourceError(const QString &message)
{
    if (m_sourceError == message)
        return;
    m_sourceError = message;
    refresh();
}

QString ProblemsPanel::summary() const
{
    const QList<Finding> &findings = m_session->findings();
    const int errors = countBySeverity(findings, Severity::Error)
        + (m_sourceError.isEmpty() ? 0 : 1);
    const int warnings = countBySeverity(findings, Severity::Warning);
    const int infos = countBySeverity(findings, Severity::Info);
    if (errors == 0 && warnings == 0 && infos == 0)
        return tr("No problems found.");
    return tr("%n error(s), ", nullptr, errors)
        + tr("%n warning(s), ", nullptr, warnings)
        + tr("%n information item(s)", nullptr, infos);
}

// ---------------------------------------------------------- InspectorPanel ---

InspectorPanel::InspectorPanel(Session *session, QWidget *parent)
    : QWidget(parent), m_session(session)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *body = new QWidget(scroll);
    auto *layout = new QVBoxLayout(body);
    layout->setSizeConstraint(QLayout::SetMinimumSize);
    scroll->setWidget(body);
    outer->addWidget(scroll);

    m_partSelector = new QComboBox(this);
    m_partSelector->setObjectName(QStringLiteral("inspectorPart"));
    m_partSelector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_partSelector->setMinimumContentsLength(12);
    m_partSelector->setToolTip(tr("Choose a part to edit, including parts with invalid clef metadata"));
    layout->addWidget(m_partSelector);
    connect(m_partSelector, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (!m_loading && index >= 0)
            m_session->setSelection({ m_partSelector->itemData(index).toInt(), 0, 0 });
    });

    m_smallNotes = new QPushButton(this);
    m_smallNotes->setObjectName(QStringLiteral("partSmallNotes"));
    m_smallNotes->setToolTip(tr("small_notes — edit optional cue runs for this part. "
                                "Add starts at the selected main note or rest."));
    layout->addWidget(m_smallNotes);
    connect(m_smallNotes, &QPushButton::clicked, this, &InspectorPanel::editSmallNotes);

    auto *noteBox = new QGroupBox(tr("Selected note"), this);
    auto *noteLayout = new QVBoxLayout(noteBox);
    m_noteInfo = new QLabel(tr("Nothing selected"), noteBox);
    m_noteInfo->setObjectName(QStringLiteral("selectedNoteInfo"));
    m_noteInfo->setWordWrap(true);
    // A changed notation token can be wider than a narrow Details dock.  Let
    // QLabel wrap it instead of feeding its content width back into QDockWidget.
    m_noteInfo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    m_noteInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_noteInfo->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    noteLayout->addWidget(m_noteInfo);
    auto *rhythmLayout = new QFormLayout;
    rhythmLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_noteDuration = new QComboBox(noteBox);
    m_noteDuration->setObjectName(QStringLiteral("noteDuration"));
    for (const int base : {0, 1, 2, 4, 8, 16, 32, 64})
        m_noteDuration->addItem(Duration::typeName(base), base);
    m_noteDots = new QSpinBox(noteBox);
    m_noteDots->setObjectName(QStringLiteral("noteDots"));
    m_noteDots->setRange(0, 35);
    m_scaleNumerator = new QSpinBox(noteBox);
    m_scaleNumerator->setObjectName(QStringLiteral("noteScaleNumerator"));
    m_scaleDenominator = new QSpinBox(noteBox);
    m_scaleDenominator->setObjectName(QStringLiteral("noteScaleDenominator"));
    m_syllableCount = new QSpinBox(noteBox);
    m_syllableCount->setObjectName(QStringLiteral("noteSyllableCount"));
    for (QSpinBox *spin : {m_scaleNumerator, m_scaleDenominator, m_syllableCount}) {
        spin->setRange(1, std::numeric_limits<int>::max());
        // The format permits ten-digit operands; that range must not force
        // every Details tab to reserve two ten-digit editors side by side.
        spin->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        spin->setMinimumWidth(48);
    }
    for (QSpinBox *spin : {m_noteDots, m_scaleNumerator, m_scaleDenominator, m_syllableCount}) {
        spin->setKeyboardTracking(false);
        connect(spin, &QSpinBox::valueChanged, this, [this, spin] { commitRhythm(spin); });
    }
    m_scaleNumerator->setToolTip(tr("Breve multiplier numerator (*N/D). Dots apply before scaling; the result must be a whole number of sixteenth notes."));
    m_scaleDenominator->setToolTip(m_scaleNumerator->toolTip());
    m_syllableCount->setToolTip(tr("Source syllables sung on this breve (@count). A recitation is one onset and cannot carry ties, slurs, beams, or internal phrase breaks."));
    auto *scaleRow = new QHBoxLayout;
    scaleRow->addWidget(m_scaleNumerator);
    scaleRow->addWidget(new QLabel(QStringLiteral("/"), noteBox));
    scaleRow->addWidget(m_scaleDenominator);
    rhythmLayout->addRow(tr("Duration"), m_noteDuration);
    rhythmLayout->addRow(tr("Dots"), m_noteDots);
    rhythmLayout->addRow(tr("Breve scale"), scaleRow);
    rhythmLayout->addRow(tr("Syllables"), m_syllableCount);
    noteLayout->addLayout(rhythmLayout);
    connect(m_noteDuration, &QComboBox::currentIndexChanged, this,
        [this] { commitRhythm(m_noteDuration); });
    auto *tempoLayout = new QFormLayout;
    tempoLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_tempoMark = new QComboBox(noteBox);
    m_tempoMark->setObjectName(QStringLiteral("noteTempoMark"));
    m_tempoMark->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_tempoMark->setMinimumContentsLength(12);
    m_tempoMark->addItem(tr("(none)"), QString());
    for (const TempoMark &mark : tempoMarks()) {
        const QString label = mark.kind == TempoMark::Kind::Step
            ? tr("%1 (%2%)").arg(mark.label).arg(qRound(mark.ratio * 100)) : mark.label;
        m_tempoMark->addItem(label, mark.name);
        m_tempoMark->setItemData(m_tempoMark->count() - 1, u'\\' + mark.name, Qt::ToolTipRole);
    }
    m_tempoEnd = new QCheckBox(tr("End tempo mark"), noteBox);
    m_tempoEnd->setObjectName(QStringLiteral("noteTempoEnd"));
    m_tempoEnd->setToolTip(tr("\\spanend — return to the song tempo after this note, or start a new mark on this note."));
    tempoLayout->addRow(tr("Tempo mark"), m_tempoMark);
    tempoLayout->addRow(QString(), m_tempoEnd);
    noteLayout->addLayout(tempoLayout);
    connect(m_tempoMark, &QComboBox::currentIndexChanged, this, &InspectorPanel::commitTempo);
    connect(m_tempoEnd, &QCheckBox::toggled, this, &InspectorPanel::commitTempo);
    layout->addWidget(noteBox);

    auto *partBox = new QGroupBox(tr("Part"), this);
    auto *partLayout = new QFormLayout(partBox);
    partLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_choralType = new QComboBox(partBox);
    m_choralType->setObjectName(QStringLiteral("partRole"));
    m_choralType->setEditable(true);
    m_choralType->setInsertPolicy(QComboBox::NoInsert);
    m_choralType->setToolTip(tr("choral_type — voice identity, independent of name, clef and pitch"));
    m_clef = new QComboBox(partBox);
    m_clef->setObjectName(QStringLiteral("partClef"));
    m_clef->setToolTip(tr("clef — display placement only; sounding notes never change"));
    m_staffNumber = new QLineEdit(partBox);
    m_staffNumber->setObjectName(QStringLiteral("partStaff"));
    m_staffNumber->setValidator(new OptionalIntValidator(m_staffNumber));
    m_staffNumber->setPlaceholderText(tr("Separate staff (omitted)"));
    m_staffNumber->setToolTip(tr("staff_number — a positive number shares a staff; all parts on it must agree on clef. Blank inherits in a translation."));
    m_splice = new QComboBox(partBox);
    m_splice->setObjectName(QStringLiteral("partSplice"));
    for (QComboBox *combo : { m_choralType, m_clef, m_splice }) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(12);
    }
    m_suppressVerses = new QLineEdit(partBox);
    m_suppressVerses->setObjectName(QStringLiteral("partSuppressVerses"));
    m_suppressVerses->setPlaceholderText(QStringLiteral("2, 3, 4"));
    m_suppressWhen = new QLineEdit(partBox);
    m_suppressWhen->setObjectName(QStringLiteral("partSuppressWhen"));
    m_suppressWhen->setToolTip(tr("Exact role names: %1").arg(validChoralTypes().join(QStringLiteral(", "))));
    m_suppressWhen->setPlaceholderText(QStringLiteral("soprano, alto"));
    m_spliceReport = new QLabel(partBox);
    m_spliceReport->setWordWrap(true);
    m_spliceReport->setStyleSheet(QStringLiteral("color: #57606a;"));

    partLayout->addRow(tr("Choral type"), m_choralType);
    partLayout->addRow(tr("Clef"), m_clef);
    partLayout->addRow(tr("Staff"), m_staffNumber);
    partLayout->addRow(tr("Splice lyrics into"), m_splice);
    partLayout->addRow(tr("Suppress verses"), m_suppressVerses);
    partLayout->addRow(tr("…when present"), m_suppressWhen);
    partLayout->addRow(QString(), m_spliceReport);
    layout->addWidget(partBox);
    layout->addStretch();

    // Nested forms otherwise squeeze these rows below the text height while
    // the selected-note summary grows. Let the Inspector scroll instead.
    for (QWidget *control : QList<QWidget *> {m_partSelector, m_noteDuration, m_noteDots,
             m_scaleNumerator, m_scaleDenominator, m_syllableCount, m_tempoMark, m_tempoEnd,
             m_choralType, m_clef, m_staffNumber, m_splice, m_suppressVerses, m_suppressWhen})
        control->setMinimumHeight(control->sizeHint().height());

    connect(m_choralType, &QComboBox::activated, this, [this] { commitPart(m_choralType); });
    connect(m_choralType->lineEdit(), &QLineEdit::editingFinished, this,
        [this] { commitPart(m_choralType); });
    connect(m_clef, &QComboBox::currentIndexChanged, this, [this] { commitPart(m_clef); });
    connect(m_splice, &QComboBox::currentIndexChanged, this, [this] { commitPart(m_splice); });
    for (QLineEdit *edit : { m_staffNumber, m_suppressVerses, m_suppressWhen })
        connect(edit, &QLineEdit::editingFinished, this, [this, edit] { commitPart(edit); });

    connect(session, &Session::selectionChanged, this, &InspectorPanel::refresh);
    connect(session, &Session::documentChanged, this, &InspectorPanel::refresh);
    refresh();
}

void InspectorPanel::refresh()
{
    m_loading = true;
    const Selection selection = m_session->selection();
    const SongDocument &doc = m_session->effectiveDocument();

    m_partSelector->clear();
    for (int index : voicing::orderedIndices(doc))
        m_partSelector->addItem(voicing::label(doc.parts.at(index)), index);
    m_partSelector->setCurrentIndex(m_partSelector->findData(selection.partIndex));
    const bool hasPart = selection.isValid() && selection.partIndex < doc.parts.size();
    m_smallNotes->setEnabled(hasPart);
    const auto count = hasPart ? doc.parts.at(selection.partIndex).smallNotes.valueOr({}).size() : 0;
    m_smallNotes->setText(count ? tr("Small notes (%1)…").arg(count) : tr("Small notes…"));
    const Event *selectedEvent = m_session->selectedEvent();
    const bool breve = selectedEvent && selectedEvent->duration.base == 0;
    m_noteDuration->setEnabled(selectedEvent != nullptr);
    m_noteDots->setEnabled(selectedEvent != nullptr);
    m_noteDuration->setCurrentIndex(selectedEvent ? m_noteDuration->findData(selectedEvent->duration.base) : -1);
    m_noteDots->setValue(selectedEvent ? selectedEvent->duration.dots : 0);
    m_scaleNumerator->setEnabled(breve);
    m_scaleDenominator->setEnabled(breve);
    m_syllableCount->setEnabled(breve && selectedEvent->isSounding());
    m_scaleNumerator->setValue(selectedEvent ? selectedEvent->duration.scaleNumerator : 1);
    m_scaleDenominator->setValue(selectedEvent ? selectedEvent->duration.scaleDenominator : 1);
    m_syllableCount->setValue(selectedEvent ? selectedEvent->lyricSyllableCount : 1);
    m_tempoMark->setEnabled(selectedEvent != nullptr);
    m_tempoEnd->setEnabled(selectedEvent != nullptr);
    m_tempoMark->setCurrentIndex(selectedEvent
        ? m_tempoMark->findData(selectedEvent->tempoSpanner) : 0);
    m_tempoEnd->setChecked(selectedEvent && selectedEvent->spannerEnd);
    const Part *lead = voicing::lead(doc);
    m_tempoMark->setToolTip(tr("Tempo marks belong on %1 and affect every voice, even when that part is muted. Percentages are relative to the song tempo.")
        .arg(lead ? voicing::label(*lead) : tr("the arrangement lead")));
    for (QWidget *control : QList<QWidget *> { m_choralType, m_clef, m_staffNumber,
             m_splice, m_suppressVerses, m_suppressWhen })
        control->setEnabled(hasPart);

    if (!selection.isValid() || selection.partIndex >= doc.parts.size()) {
        m_noteInfo->setText(tr("Nothing selected"));
        m_partName.clear();
        m_loading = false;
        return;
    }

    const Part &part = doc.parts.at(selection.partIndex);
    m_partName = part.name;

    if (const Event *event = m_session->selectedEvent()) {
        QStringList lines;
        lines.append(tr("token      %1").arg(event->text()));
        QStringList pitches;
        for (const Pitch &pitch : event->pitches)
            pitches.append(QStringLiteral("%1%2 (MIDI %3)")
                               .arg(pitch.step)
                               .arg(pitch.octave)
                               .arg(pitch.midiNote()));
        lines.append(tr("pitch      %1")
                         .arg(pitches.isEmpty() ? tr("(rest or spacer)")
                                                : pitches.join(QStringLiteral(", "))));
        lines.append(tr("duration   %1%2 = %3 ticks")
                         .arg(Duration::typeName(event->duration.base))
                         .arg(QString(event->duration.dots, u'.'))
                         .arg(event->playedTicks()));
        if (event->duration.base == 0)
            lines.append(tr("breve      ×%1/%2, %3 syllable(s)")
                .arg(event->duration.scaleNumerator).arg(event->duration.scaleDenominator)
                .arg(event->lyricSyllableCount));
        const auto span = doc.breveSpan(part, selection.measureIndex);
        if (span.bars > 1 && !span.errorMeasure)
            lines.append(tr("measures   %1–%2").arg(selection.measureIndex + 1)
                             .arg(selection.measureIndex + span.bars));
        else
            lines.append(tr("measure    %1, tick %2")
                             .arg(selection.measureIndex + 1)
                             .arg(ticks::toPhraseTicks(event->tickInMeasure)));
        lines.append(event->slotIndex >= 0 ? tr("lyric slot %1").arg(event->slotIndex)
                                           : tr("lyric slot (none — melisma or rest)"));
        m_noteInfo->setText(lines.join(u'\n'));
    } else {
        m_noteInfo->setText(tr("Part selected; no note under the cursor"));
    }

    m_partSelector->setToolTip(QStringLiteral("[parts.%1]").arg(part.name));
    m_choralType->clear();
    m_choralType->addItem(tr("(unspecified)"), QString());
    m_splice->clear();
    m_splice->addItem(tr("(none)"), QString());
    for (const auto &role : voicing::roles()) {
        m_choralType->addItem(role.label, role.name);
        m_splice->addItem(role.label, role.name);
    }
    m_clef->clear();
    for (const auto &clef : clefs::all())
        m_clef->addItem(clef.label, clef.name);
    const auto showValue = [](QComboBox *combo, const QString &raw) {
        const QString normalized = voicing::normalize(raw);
        int index = combo->findData(normalized);
        if (index < 0) {
            combo->addItem(QObject::tr("Current: “%1” (unrecognized)").arg(raw), normalized);
            index = combo->count() - 1;
        }
        combo->setCurrentIndex(index);
    };
    showValue(m_choralType, part.choralType.valueOr({}));
    showValue(m_clef, part.clef.valueOr(QStringLiteral("treble")));
    showValue(m_splice, part.spliceLyricsInto.valueOr({}));
    m_staffNumber->setText(part.staffNumber.present() ? QString::number(*part.staffNumber) : QString());
    QStringList verses;
    for (const int verse : part.suppressVerses.valueOr({}))
        verses.append(QString::number(verse));
    m_suppressVerses->setText(verses.join(QStringLiteral(", ")));
    m_suppressWhen->setText(part.suppressVersesWhen.valueOr({}).join(QStringLiteral(", ")));

    const SpliceReport report = analyseSplice(doc, part);
    if (!report.configured) {
        m_spliceReport->clear();
    } else {
        QStringList lines;
        for (const SpliceReport::VerseResult &verse : report.verses) {
            lines.append(verse.splices
                    ? tr("verse %1 → splices into %2").arg(verse.key, report.targetPartName)
                    : tr("verse %1 → own row (%2)").arg(verse.key, verse.reason));
        }
        m_spliceReport->setText(lines.join(u'\n'));
    }
    m_loading = false;
}

void InspectorPanel::editSmallNotes()
{
    const auto &song = m_session->effectiveDocument();
    const Part *part = song.part(m_partName);
    if (!part || !isEnabled())
        return;
    const QString name = part->name;
    const Part *authored = m_session->document().part(name);
    const bool inherited = song.isOverlay && (!authored || !authored->smallNotes.present());
    const auto original = part->smallNotes.valueOr({});
    const auto *event = m_session->selectedEvent();
    const PhraseBreak selected { m_session->selection().measureIndex + 1,
        event ? ticks::toPhraseTicks(event->tickInMeasure) : 0 };
    SmallNotesDialog dialog(song, *part, selected, inherited, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const auto runs = dialog.runs();
    if (runs && *runs == original)
        return;
    m_session->mutate(tr("Edit small notes in %1").arg(name), [&](SongDocument &doc) {
        auto &field = doc.ensurePart(name).smallNotes;
        if (!runs || (runs->isEmpty() && !doc.isOverlay))
            field.clear();
        else
            field.set(*runs);
    });
}

void InspectorPanel::commitRhythm(QObject *control)
{
    if (m_loading || !m_session->selectedEvent())
        return;
    const Selection selection = m_session->selection();
    const SongDocument &effective = m_session->effectiveDocument();
    const QString name = effective.parts.at(selection.partIndex).name;
    const int value = control == m_noteDuration ? m_noteDuration->currentData().toInt()
        : qobject_cast<QSpinBox *>(control)->value();
    m_session->mutate(tr("Edit note duration or recitation"), [&](SongDocument &doc) {
        materialiseOverlayNotes(doc, effective, name);
        Part *part = doc.part(name);
        if (!part || selection.measureIndex >= part->stream.measureCount())
            return;
        auto &events = part->stream.measures()[selection.measureIndex].events;
        if (selection.eventIndex >= events.size())
            return;
        Event &event = events[selection.eventIndex];
        if (control == m_noteDuration) {
            event.duration.base = value;
            if (value != 0) {
                event.duration.scaleNumerator = 1;
                event.duration.scaleDenominator = 1;
                event.lyricSyllableCount = 1;
            }
        } else if (control == m_noteDots) {
            event.duration.dots = value;
        } else if (control == m_scaleNumerator) {
            event.duration.scaleNumerator = value;
        } else if (control == m_scaleDenominator) {
            event.duration.scaleDenominator = value;
        } else if (control == m_syllableCount) {
            event.lyricSyllableCount = value;
        }
        event.dirty = true;
    });
}

void InspectorPanel::commitTempo()
{
    if (m_loading || !m_session->selectedEvent())
        return;
    const Selection selection = m_session->selection();
    const QString mark = m_tempoMark->currentData().toString();
    const bool end = m_tempoEnd->isChecked();
    const Event &selected = *m_session->selectedEvent();
    if (selected.tempoSpanner == mark && selected.spannerEnd == end)
        return;
    const SongDocument &effective = m_session->effectiveDocument();
    const QString name = effective.parts.at(selection.partIndex).name;
    m_session->mutate(tr("Edit tempo mark"), [&](SongDocument &doc) {
        materialiseOverlayNotes(doc, effective, name);
        Part *part = doc.part(name);
        if (!part || selection.measureIndex >= part->stream.measureCount())
            return;
        auto &events = part->stream.measures()[selection.measureIndex].events;
        if (selection.eventIndex >= events.size())
            return;
        Event &event = events[selection.eventIndex];
        event.tempoSpanner = mark;
        event.spannerEnd = end;
        event.dirty = true;
    });
}

void InspectorPanel::commitPart(QObject *control)
{
    if (m_loading || m_partName.isEmpty() || !m_session->isOpen())
        return;

    const auto comboValue = [](const QComboBox *combo) {
        return voicing::normalize(combo->currentIndex() >= 0
                && combo->currentText() == combo->itemText(combo->currentIndex())
            ? combo->currentData().toString() : combo->currentText());
    };
    const QString choralType = comboValue(m_choralType);
    const QString clef = comboValue(m_clef);
    std::optional<int> staff;
    if (!m_staffNumber->text().trimmed().isEmpty()) {
        bool ok = false;
        staff = m_staffNumber->text().toInt(&ok);
        if (control == m_staffNumber && !ok)
            return;
    }
    const QString splice = comboValue(m_splice);
    QList<int> suppress;
    for (const QString &piece : m_suppressVerses->text().split(u',', Qt::SkipEmptyParts)) {
        bool ok = false;
        const int value = piece.trimmed().toInt(&ok);
        if (ok)
            suppress.append(value);
    }
    QStringList when;
    for (const QString &piece : m_suppressWhen->text().split(u',', Qt::SkipEmptyParts))
        when.append(piece.trimmed().toLower());

    const QString name = m_partName;
    const Part *effective = m_session->effectiveDocument().part(name);
    if (!effective)
        return;

    // Only what moved, for the same reason as the song header: on a translation
    // every field written here is a field that stops tracking song.toml.
    const bool choralChanged = control == m_choralType
        && voicing::normalize(effective->choralType.valueOr({})) != choralType;
    const bool clefChanged = control == m_clef
        && voicing::normalize(effective->clef.valueOr(QStringLiteral("treble"))) != clef;
    const bool staffChanged = control == m_staffNumber && effective->staffNumber.opt() != staff;
    const bool spliceChanged = control == m_splice
        && voicing::normalize(effective->spliceLyricsInto.valueOr({})) != splice;
    const bool suppressChanged = control == m_suppressVerses && effective->suppressVerses.valueOr({}) != suppress;
    QStringList normalizedWhen;
    for (const QString &role : effective->suppressVersesWhen.valueOr({}))
        normalizedWhen.append(voicing::normalize(role));
    const bool whenChanged = control == m_suppressWhen && normalizedWhen != when;
    if (!choralChanged && !clefChanged && !staffChanged && !spliceChanged && !suppressChanged
        && !whenChanged)
        return;

    m_session->mutate(tr("Edit part"), [&](SongDocument &doc) {
        Part *part = &doc.ensurePart(name);
        if (choralChanged)
            part->choralType.set(choralType);
        if (clefChanged)
            part->clef.set(clef);
        if (staffChanged) {
            if (staff)
                part->staffNumber.set(*staff);
            else
                part->staffNumber.clear();
        }
        if (spliceChanged) {
            if (splice.isEmpty() && !doc.isOverlay)
                part->spliceLyricsInto.clear();
            else
                part->spliceLyricsInto.set(splice);
        }
        if (suppressChanged) {
            if (suppress.isEmpty() && !doc.isOverlay)
                part->suppressVerses.clear();
            else
                part->suppressVerses.set(suppress);
        }
        if (whenChanged) {
            if (when.isEmpty() && !doc.isOverlay)
                part->suppressVersesWhen.clear();
            else
                part->suppressVersesWhen.set(when);
        }
    });
}

// ------------------------------------------------------------- SourcePanel ---

SourcePanel::SourcePanel(Session *session, QWidget *parent) : QWidget(parent), m_session(session)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setMinimumWidth(1);
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_revert = new QPushButton(tr("Revert source draft"), this);
    m_revert->setToolTip(tr("Discard uncommitted Source text and return to the last valid model"));
    m_revert->hide();
    m_standardize = new QPushButton(tr("Standardize TOML"), this);
    m_standardize->setObjectName(QStringLiteral("standardizeToml"));
    m_standardize->setToolTip(tr("Put fields, parts, and lyrics in standard order, preserving comments and values. Can be undone."));
    auto *statusRow = new QHBoxLayout;
    statusRow->addWidget(m_status, 1);
    statusRow->addWidget(m_standardize);
    statusRow->addWidget(m_revert);
    m_text = new QPlainTextEdit(this);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_text->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_text->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_text->setPlaceholderText(tr("Open a song to edit its TOML source."));
    m_text->installEventFilter(this);
    new TomlHighlighter(m_text->document());
    layout->addLayout(statusRow);
    layout->addWidget(m_text);

    m_commitTimer.setSingleShot(true);
    m_commitTimer.setInterval(450);
    connect(&m_commitTimer, &QTimer::timeout, this, [this] { (void)commitPendingEdits(); });
    connect(m_revert, &QPushButton::clicked, this, &SourcePanel::discardPendingEdits);
    connect(m_standardize, &QPushButton::clicked, this, [this] {
        Q_EMIT editingActivated();
        if (!commitPendingEdits())
            return;
        if (const auto result = m_session->standardizeToml(); !result)
            showParseError(result.error());
    });
    connect(m_text, &QPlainTextEdit::textChanged, this, [this] {
        if (m_loading)
            return;
        m_editLanguage = m_session->currentLanguage();
        const bool changed = m_text->toPlainText().toUtf8() != m_session->currentBytes();
        setPending(changed);
        if (m_parseError)
            Q_EMIT sourceErrorChanged({});
        m_parseError = false;
        m_text->setExtraSelections({});
        if (changed) {
            m_status->setText(tr("Checking TOML… Structured editing and Save are paused."));
            m_status->setStyleSheet(QStringLiteral("color: #9a6700;"));
            m_commitTimer.start();
        } else {
            m_commitTimer.stop();
            refresh();
        }
    });

    connect(session, &Session::documentChanged, this, &SourcePanel::refresh);
    connect(session, &Session::languageChanged, this, &SourcePanel::refresh);
    connect(session, &Session::selectionChanged, this, &SourcePanel::highlightSelection);
    refresh();
}

void SourcePanel::refresh()
{
    if (m_pending)
        return;
    if (!m_session->isOpen()) {
        m_loading = true;
        m_text->clear();
        m_loading = false;
        m_status->clear();
        m_text->setEnabled(false);
        m_standardize->setEnabled(false);
        return;
    }
    m_text->setEnabled(true);
    const auto standardized = io::standardize(m_session->document());
    m_standardize->setEnabled(standardized && *standardized != m_session->currentBytes());
    const QString wanted = QString::fromUtf8(m_session->currentBytes());
    if (m_text->toPlainText() != wanted) {
        const QTextCursor cursor = m_text->textCursor();
        const int position = cursor.position();
        const int anchor = cursor.anchor();
        const int scroll = m_text->verticalScrollBar()->value();
        m_loading = true;
        m_text->setPlainText(wanted);
        m_loading = false;
        QTextCursor restored = m_text->textCursor();
        const int lastPosition = static_cast<int>(wanted.size());
        restored.setPosition(std::min(anchor, lastPosition));
        restored.setPosition(std::min(position, lastPosition), QTextCursor::KeepAnchor);
        m_text->setTextCursor(restored);
        m_text->verticalScrollBar()->setValue(scroll);
    }
    m_editLanguage = m_session->currentLanguage();
    m_parseError = false;
    Q_EMIT sourceErrorChanged({});
    highlightSelection();
    m_status->setText(tr("TOML is valid. Score, lyrics, and details are synchronized."));
    m_status->setStyleSheet(QStringLiteral("color: #1a7f37;"));
}

void SourcePanel::highlightSelection()
{
    // An unparsed source draft owns the editor until it is committed or
    // reverted. Keep its parse-error highlight and never map model offsets into
    // text that may no longer represent the model.
    if (m_pending || m_parseError)
        return;

    m_text->setExtraSelections({});
    // Score selections are navigation hints, not edits. Once Source owns the
    // keyboard, keep its cursor and scroll position under the typist's control.
    // In particular, a successful debounced commit calls refresh(); moving the
    // cursor back to the score's selection there would make the next keystroke
    // overwrite that notation token.
    if (m_text->hasFocus())
        return;

    const Selection selection = m_session->selection();
    if (!m_session->isOpen() || !selection.hasEvent())
        return;

    const SongDocument &effective = m_session->effectiveDocument();
    if (selection.partIndex >= effective.parts.size())
        return;
    const QString partName = effective.parts.at(selection.partIndex).name;

    // Parse the exact bytes displayed in the Source pane. A structured edit can
    // change the length of an earlier field, so spans from the originally read
    // document are not necessarily positions in this serialized text.
    const QByteArray bytes = m_session->currentBytes();
    auto current = io::loadBytes(m_session->currentPath(), bytes);
    if (!current)
        return;
    const Part *part = current->part(partName);
    const toml::Table *table
        = current->source.table({ QStringLiteral("parts"), partName });
    const toml::KeyValue *notes = table ? table->find(QStringLiteral("notes")) : nullptr;
    if (!part || !notes || notes->value.kind != toml::ValueKind::String
        || selection.measureIndex >= part->stream.measureCount())
        return;
    const Measure &selectedMeasure = part->stream.measures().at(selection.measureIndex);
    if (selection.eventIndex >= selectedMeasure.events.size())
        return;

    const bool basic = notes->value.stringStyle == toml::StringStyle::Basic
        || notes->value.stringStyle == toml::StringStyle::MultilineBasic;
    const auto editorText = [](QByteArrayView source) {
        QString text = QString::fromUtf8(source);
        // QTextDocument represents every source line ending as one paragraph
        // separator, including files authored with CRLF.
        text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        text.replace(u'\r', u'\n');
        return text;
    };
    const QString valueText = editorText(QByteArrayView(bytes).sliced(
        notes->value.span.begin, notes->value.span.length()));
    int searchFrom = 0;
    int tokenBegin = -1;
    int tokenLength = 0;
    for (int measureIndex = 0; measureIndex < part->stream.measureCount(); ++measureIndex) {
        const Measure &measure = part->stream.measures().at(measureIndex);
        for (int eventIndex = 0; eventIndex < measure.events.size(); ++eventIndex) {
            QString token = measure.events.at(eventIndex).raw;
            if (basic) {
                token.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
                token.replace(QStringLiteral("\""), QStringLiteral("\\\""));
            }
            const int found = valueText.indexOf(token, searchFrom);
            if (found < 0)
                return;
            if (measureIndex == selection.measureIndex
                && eventIndex == selection.eventIndex) {
                tokenBegin = found;
                tokenLength = token.size();
                break;
            }
            searchFrom = found + token.size();
        }
        if (tokenBegin >= 0)
            break;
    }
    if (tokenBegin < 0)
        return;

    const int valueStart
        = editorText(QByteArrayView(bytes).first(notes->value.span.begin)).size();
    QTextCursor highlight(m_text->document());
    highlight.setPosition(valueStart + tokenBegin);
    highlight.setPosition(valueStart + tokenBegin + tokenLength, QTextCursor::KeepAnchor);

    QTextEdit::ExtraSelection extra;
    extra.cursor = highlight;
    extra.format.setBackground(QColor(0x1f, 0x6f, 0xeb, 70));
    m_text->setExtraSelections({ extra });

    // Make the notation token the source cursor as well as an extra selection.
    // This scrolls it into view without taking keyboard focus from the score;
    // clicking in Source naturally moves the cursor before editing.
    m_text->setTextCursor(highlight);
    m_text->ensureCursorVisible();
}

bool SourcePanel::commitPendingEdits()
{
    m_commitTimer.stop();
    if (!m_pending)
        return true;
    if (m_editLanguage != m_session->currentLanguage())
        return false;
    const auto replaced
        = m_session->replaceSource(m_editLanguage, m_text->toPlainText().toUtf8());
    if (!replaced) {
        showParseError(replaced.error());
        return false;
    }
    setPending(false);
    m_parseError = false;
    Q_EMIT sourceErrorChanged({});
    refresh();
    return true;
}

void SourcePanel::discardPendingEdits()
{
    m_commitTimer.stop();
    setPending(false);
    m_parseError = false;
    Q_EMIT sourceErrorChanged({});
    refresh();
}

void SourcePanel::focusEditor()
{
    m_text->setFocus();
}

void SourcePanel::undoPendingEdit()
{
    m_text->undo();
}

void SourcePanel::redoPendingEdit()
{
    m_text->redo();
}

bool SourcePanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_text && event->type() == QEvent::FocusIn) {
        // The score's navigation highlight is useful while inspecting Source,
        // but should disappear as soon as Source becomes the active editor.
        // Preserve parse-error highlighting until the user changes the text.
        if (!m_parseError)
            m_text->setExtraSelections({});
        Q_EMIT editingActivated();
    }
    return QWidget::eventFilter(watched, event);
}

void SourcePanel::setPending(bool pending)
{
    if (m_pending == pending)
        return;
    m_pending = pending;
    m_standardize->setEnabled(!pending && m_session->isOpen());
    m_revert->setVisible(pending);
    Q_EMIT pendingEditsChanged(pending);
    Q_EMIT structuredEditingBlocked(pending);
}

void SourcePanel::showParseError(const LoadError &error)
{
    m_parseError = true;
    const QString detail = error.message.isEmpty() ? error.parse.formatted() : error.message;
    Q_EMIT sourceErrorChanged(detail);
    m_status->setText(tr("Source is not valid TOML: %1 Save and structured editing remain "
                         "paused.")
                          .arg(detail));
    m_status->setStyleSheet(QStringLiteral("color: #d1242f; font-weight: 600;"));
    m_text->setExtraSelections({});
    if (error.parse.line <= 0)
        return;
    QTextEdit::ExtraSelection selection;
    selection.format.setBackground(QColor(0xd1, 0x24, 0x2f, 55));
    selection.format.setProperty(QTextFormat::FullWidthSelection, true);
    QTextCursor cursor(m_text->document()->findBlockByLineNumber(error.parse.line - 1));
    selection.cursor = cursor;
    m_text->setExtraSelections({ selection });
}

// ------------------------------------------------------------ TransportBar ---

TransportBar::TransportBar(Session *session, QWidget *parent) : QWidget(parent), m_session(session)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(6, 3, 6, 3);

    m_play = new QPushButton(tr("▶ Play"), this);
    m_stop = new QPushButton(tr("■ Stop"), this);
    m_verse = new QComboBox(this);
    m_partBox = new QWidget(this);
    auto *partLayout = new QHBoxLayout(m_partBox);
    partLayout->setContentsMargins(0, 0, 0, 0);
    m_tempo = new QSlider(Qt::Horizontal, this);
    m_tempo->setRange(40, 200);
    m_tempo->setValue(100);
    m_tempo->setFixedWidth(110);
    m_tempoLabel = new QLabel(QStringLiteral("100%"), this);
    m_tickBreakLabel = new QLabel(this);
    m_tickBreakLabel->setObjectName(QStringLiteral("tickBreakLabel"));
    m_positionLabel = new QLabel(QStringLiteral("0:00 / 0:00"), this);

    m_play->setToolTip(tr("Play the song through the built-in synth (Space)"));
    m_stop->setToolTip(tr("Stop and rewind to the start"));
    m_verse->setToolTip(tr("The verse whose words the score highlights"));

    layout->addWidget(m_play);
    layout->addWidget(m_stop);
    layout->addSpacing(12);
    layout->addWidget(new QLabel(tr("Verse"), this));
    layout->addWidget(m_verse);
    layout->addSpacing(12);
    layout->addWidget(m_partBox);
    layout->addStretch();
    layout->addWidget(new QLabel(tr("Tempo"), this));
    layout->addWidget(m_tempo);
    layout->addWidget(m_tempoLabel);
    layout->addSpacing(12);
    layout->addWidget(m_tickBreakLabel);
    layout->addSpacing(12);
    layout->addWidget(m_positionLabel);

    connect(m_play, &QPushButton::clicked, this, [this] {
        if (m_playing)
            Q_EMIT pauseRequested();
        else
            Q_EMIT playRequested();
    });
    connect(m_stop, &QPushButton::clicked, this, &TransportBar::stopRequested);
    connect(m_verse, &QComboBox::currentIndexChanged, this, [this] {
        Q_EMIT verseChanged(verse());
        Q_EMIT optionsChanged();
    });
    connect(m_tempo, &QSlider::valueChanged, this, [this](int value) {
        m_tempoLabel->setText(QStringLiteral("%1%").arg(value));
        Q_EMIT optionsChanged();
    });
    connect(session, &Session::documentChanged, this, &TransportBar::refresh);
    refresh();
}

void TransportBar::refresh()
{
    const SongDocument &doc = m_session->effectiveDocument();

    const PhraseBreakLayout breaks = doc.phraseBreakLayout();
    const bool overridden = doc.optionalBreakThresholdTicks.valueOr(0) > 0;
    m_tickBreakLabel->setText(m_session->isOpen()
        ? tr("Tick break: %1 / %2").arg(breaks.thresholdTicks)
              .arg(breaks.maximumOptionalGapTicks
                      ? QString::number(*breaks.maximumOptionalGapTicks) : QStringLiteral("∞"))
        : tr("Tick break: — / —"));
    m_tickBreakLabel->setStyleSheet(overridden ? QStringLiteral("color: #d1242f;") : QString());
    m_tickBreakLabel->setToolTip(tr(
        "Break threshold / largest gap between required or optional breaks, including "
        "the final tail. Pickup spacers are excluded. Quarter note = 16 ticks. "
        "∞ means there are no optional breaks.")
        + (overridden
            ? tr("\nOverride active: %1 ticks (automatic: %2).")
                  .arg(breaks.thresholdTicks).arg(breaks.automaticThresholdTicks)
            : tr("\nAutomatically calculated threshold: %1 ticks.")
                  .arg(breaks.automaticThresholdTicks)));

    const int current = m_verse->currentIndex();
    m_verse->blockSignals(true);
    m_verse->clear();
    const int verses = std::max(1, doc.verseCount.valueOr(
        static_cast<int>(doc.verseKeys().size())));
    for (int i = 1; i <= verses; ++i)
        m_verse->addItem(QString::number(i), i);
    m_verse->setCurrentIndex(std::clamp(current, 0, m_verse->count() - 1));
    m_verse->blockSignals(false);

    qDeleteAll(m_partChecks);
    m_partChecks.clear();
    auto *layout = qobject_cast<QHBoxLayout *>(m_partBox->layout());
    for (const Part *part : doc.partsInDisplayOrder()) {
        auto *check = new QCheckBox(voicing::shortLabel(doc, *part), m_partBox);
        check->setToolTip(tr("Play %1 — [parts.%2]; uncheck to mute")
            .arg(voicing::label(*part), part->name));
        check->setAccessibleName(tr("Play %1, part %2").arg(voicing::label(*part), part->name));
        check->setChecked(!m_mutedParts.contains(part->name));
        check->setProperty("partName", part->name);
        connect(check, &QCheckBox::toggled, this, [this, check](bool audible) {
            const QString partName = check->property("partName").toString();
            if (audible)
                m_mutedParts.remove(partName);
            else
                m_mutedParts.insert(partName);
            Q_EMIT optionsChanged();
        });
        layout->addWidget(check);
        m_partChecks.append(check);
    }
}

void TransportBar::setPlaying(bool playing)
{
    m_playing = playing;
    m_play->setText(playing ? tr("❚❚ Pause") : tr("▶ Play"));
}

void TransportBar::setPosition(double seconds, double duration)
{
    m_position = seconds;
    m_duration = duration;
    updatePositionLabel();
}

void TransportBar::setDuration(double seconds)
{
    m_duration = seconds;
    if (!m_playing)
        m_position = 0.0;
    updatePositionLabel();
}

void TransportBar::updatePositionLabel()
{
    m_positionLabel->setText(
        QStringLiteral("%1 / %2").arg(formatSeconds(m_position), formatSeconds(m_duration)));
}

void TransportBar::setUnavailable(const QString &reason)
{
    m_play->setEnabled(false);
    m_stop->setEnabled(false);
    m_positionLabel->setText(tr("audio unavailable — %1").arg(reason));
    m_positionLabel->setToolTip(reason);
}

int TransportBar::verse() const { return std::max(1, m_verse->currentData().toInt()); }

PlaybackOptions TransportBar::options() const
{
    PlaybackOptions options;
    options.verse = verse();
    options.tempoScale = m_tempo->value() / 100.0;
    for (const QCheckBox *check : m_partChecks) {
        if (!check->isChecked())
            options.mutedParts.append(check->property("partName").toString());
    }
    return options;
}

} // namespace ope::ui
