// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jon Hood, OpenPsalm.com

#include "ui/Glyphs.h"

#include <QTest>

#include <array>

using namespace ope::ui::glyphs;

class GlyphTests : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void brevesKeepEveryAikenShapeWithPairedSideBars()
    {
        for (const AikenShape shape : {AikenShape::Do, AikenShape::Re, AikenShape::Mi,
                 AikenShape::Fa, AikenShape::Sol, AikenShape::La, AikenShape::Ti}) {
            for (const bool up : {false, true}) {
                const auto hollow = aikenNotehead(shape, false, up);
                const auto breve = aikenBreveNotehead(shape, up);
                const auto bounds = hollow.boundingRect();
                QCOMPARE(breve.intersected(hollow), hollow);
                QVERIFY(breve.boundingRect().width() > bounds.width() + 0.8);
                QCOMPARE(breve.boundingRect().height(), 1.6);
                for (const qreal x : {bounds.left() - 0.43, bounds.left() - 0.18,
                         bounds.right() + 0.18, bounds.right() + 0.43}) {
                    QVERIFY(breve.contains(QPointF(x, -0.7)));
                    QVERIFY(breve.contains(QPointF(x, 0.7)));
                    QVERIFY(!breve.contains(QPointF(x, -1.0)));
                }
            }
        }
        QCOMPARE(rest(0).boundingRect().height(), 1.0);
        QVERIFY(rest(0) != rest(1));
        QVERIFY(rest(0) != rest(2));
        QVERIFY(rest(0) != rest(4));
    }

    void cClefHasMirroredLobesAndATallReferenceBar()
    {
        const auto glyph = cClef();
        QVERIFY(!glyph.isEmpty());
        const auto bounds = glyph.boundingRect();
        QVERIFY(bounds.width() > 1.7 && bounds.width() < 2.5);
        QVERIFY(bounds.height() >= 4.0 && bounds.height() < 5.0);
        QVERIFY(qAbs(bounds.center().y()) < 0.001);
        QVERIFY(glyph.contains(QPointF(-0.5, 0)));
        QVERIFY(glyph.contains(QPointF(-0.5, -1.8)));
        QVERIFY(glyph.contains(QPointF(-0.5, 1.8)));
        QVERIFY(!glyph.contains(QPointF(1.5, 0)));
        QVERIFY(glyph != trebleClef());
        QVERIFY(glyph != bassClef());
    }

    void mapsMajorScaleDegreesToAikenShapes()
    {
        static constexpr std::array steps { u'C', u'D', u'E', u'F', u'G', u'A', u'B' };
        static constexpr std::array shapes { AikenShape::Do, AikenShape::Re, AikenShape::Mi,
            AikenShape::Fa, AikenShape::Sol, AikenShape::La, AikenShape::Ti };

        for (std::size_t i = 0; i < steps.size(); ++i)
            QCOMPARE(aikenShapeForPitch(steps.at(i), u"C"), shapes.at(i));

        QCOMPARE(aikenShapeForPitch(u'F', u"F#"), AikenShape::Do);
        QCOMPARE(aikenShapeForPitch(u'C', u"F#"), AikenShape::Sol);
        QCOMPARE(aikenShapeForPitch(u'B', u"Bb"), AikenShape::Do);
    }

    void minorKeysUseTheRelativeMajorShapeAssignment()
    {
        // A minor is la-based: C remains do and A is la.
        QCOMPARE(aikenShapeForPitch(u'C', u"Am"), AikenShape::Do);
        QCOMPARE(aikenShapeForPitch(u'A', u"Am"), AikenShape::La);
        QCOMPARE(aikenShapeForPitch(u'B', u"Am"), AikenShape::Ti);

        // F-sharp minor uses A major's assignment; accidentals do not alter a
        // pitch letter's shape.
        QCOMPARE(aikenShapeForPitch(u'A', u"F#m"), AikenShape::Do);
        QCOMPARE(aikenShapeForPitch(u'F', u"F#m"), AikenShape::La);
    }

    void providesSevenDistinctFilledAndHollowGlyphs()
    {
        static constexpr std::array shapes { AikenShape::Do, AikenShape::Re, AikenShape::Mi,
            AikenShape::Fa, AikenShape::Sol, AikenShape::La, AikenShape::Ti };

        for (const AikenShape shape : shapes) {
            const QPainterPath filled = aikenNotehead(shape, true);
            const QPainterPath hollow = aikenNotehead(shape, false);
            QVERIFY(!filled.isEmpty());
            QVERIFY(!hollow.isEmpty());
            QVERIFY(filled != hollow);
            QVERIFY(filled.boundingRect().width() >= 1.3);
            QVERIFY(filled.boundingRect().height() >= 0.9);
        }

        for (std::size_t i = 0; i < shapes.size(); ++i) {
            for (std::size_t j = i + 1; j < shapes.size(); ++j)
                QVERIFY(aikenNotehead(shapes.at(i), true) != aikenNotehead(shapes.at(j), true));
        }

        QVERIFY(aikenNotehead(AikenShape::Fa, true, true)
            != aikenNotehead(AikenShape::Fa, true, false));
    }
};

QTEST_APPLESS_MAIN(GlyphTests)
#include "GlyphTests.moc"
