/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "base/Base.h"
#include "base/File.h"
#include "base/GuessFileType.h"

#include "gui/UIModels.h"

#include "base/SettingsUtil.h"
#include "Settings.h"
#include "AppSettings.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "Annotation.h"

// must be last to over-write assert()
#include "base/tests/UtAssert.h"

TempStr TestDocPathTemp(Str relPath);

// moving a bordered annotation must not grow its /Rect: the bounds include
// the border, so setting them as /Rect grew it on every move or nudge
static void SetRectMoveKeepsSize() {
    // creating an annotation reads the default author
    Settings* prevSettings = gSettings;
    if (!gSettings) {
        gSettings = NewSettings({});
    }
    TempStr path = TestDocPathTemp(StrL("docs/test/zlib.3.pdf"));
    EngineBase* engine = CreateEngineFromFile(path, nullptr, true);
    utassert(engine);
    if (!engine) {
        return;
    }
    AnnotCreateArgs args;
    args.annotType = AnnotationType::Square;
    args.borderWidth = 6;
    args.hasRect = true;
    args.rect = RectF(100, 100, 120, 60);
    Annotation* annot = EngineMupdfCreateAnnotation(engine, 1, PointF(100, 100), &args);
    utassert(annot);
    if (annot) {
        RectF rect = GetRect(annot);
        RectF bounds = GetBounds(annot);
        for (int i = 0; i < 10; i++) {
            RectF moved = GetBounds(annot);
            moved.x += 3;
            moved.y += 2;
            SetRect(annot, moved);
        }
        RectF rect2 = GetRect(annot);
        RectF bounds2 = GetBounds(annot);
        utassert(fabsf(rect2.dx - rect.dx) < 0.01f);
        utassert(fabsf(rect2.dy - rect.dy) < 0.01f);
        utassert(fabsf(bounds2.dx - bounds.dx) < 0.01f);
        utassert(fabsf(bounds2.dy - bounds.dy) < 0.01f);
        utassert(fabsf(rect2.x - rect.x - 30) < 0.01f);
        utassert(fabsf(rect2.y - rect.y - 20) < 0.01f);
    }
    SafeEngineRelease(&engine);
    if (!prevSettings) {
        DeleteSettings(gSettings);
        gSettings = nullptr;
    }
}

static void AnnotationSelectionInvariants() {
    Settings* prevSettings = gSettings;
    if (!gSettings) {
        gSettings = NewSettings({});
    }
    TempStr path = TestDocPathTemp(StrL("docs/test/zlib.3.pdf"));
    EngineBase* engine = CreateEngineFromFile(path, nullptr, true);
    utassert(engine);
    if (!engine) {
        if (!prevSettings) {
            DeleteSettings(gSettings);
            gSettings = nullptr;
        }
        return;
    }

    AnnotCreateArgs aArgs;
    aArgs.annotType = AnnotationType::Square;
    aArgs.hasRect = true;
    aArgs.rect = RectF(40, 40, 60, 40);
    Annotation* a = EngineMupdfCreateAnnotation(engine, 1, PointF(40, 40), &aArgs);

    AnnotCreateArgs bArgs;
    bArgs.annotType = AnnotationType::Text;
    Annotation* b = EngineMupdfCreateAnnotation(engine, 1, PointF(120, 40), &bArgs);

    AnnotCreateArgs cArgs;
    cArgs.annotType = AnnotationType::Circle;
    cArgs.hasRect = true;
    cArgs.rect = RectF(200, 40, 60, 40);
    Annotation* c = EngineMupdfCreateAnnotation(engine, 1, PointF(200, 40), &cArgs);

    utassert(a && b && c);
    if (a && b && c) {
        Vec<Annotation*> sel;
        Annotation* anchor = nullptr;

        utassert(!AnnotationSelectionContains(sel, a));
        utassert(AnnotationSelectionAdd(sel, anchor, a));
        utassert(!AnnotationSelectionAdd(sel, anchor, a));
        utassert(len(sel) == 1 && anchor == a);

        utassert(AnnotationSelectionAdd(sel, anchor, b));
        utassert(AnnotationSelectionAdd(sel, anchor, c));
        utassert(len(sel) == 3 && anchor == c);
        utassert(AnnotationSelectionContains(sel, a));
        utassert(AnnotationSelectionContains(sel, b));
        utassert(AnnotationSelectionContains(sel, c));

        // Adding an already-selected annotation preserves uniqueness and updates anchor.
        utassert(AnnotationSelectionAdd(sel, anchor, a));
        utassert(len(sel) == 3 && anchor == a);

        // Null operations are no-ops.
        utassert(!AnnotationSelectionAdd(sel, anchor, nullptr));
        utassert(!AnnotationSelectionRemove(sel, anchor, nullptr));
        AnnotationSelectionToggle(sel, anchor, nullptr);
        utassert(len(sel) == 3 && anchor == a);

        // Toggle removes present item and re-anchors when anchor is removed.
        AnnotationSelectionToggle(sel, anchor, b);
        utassert(len(sel) == 2 && !AnnotationSelectionContains(sel, b) && anchor == a);
        AnnotationSelectionToggle(sel, anchor, a);
        utassert(len(sel) == 1 && !AnnotationSelectionContains(sel, a) && anchor == c);
        AnnotationSelectionToggle(sel, anchor, b);
        utassert(len(sel) == 2 && AnnotationSelectionContains(sel, b) && anchor == b);

        // Set collapses multi-selection to single item.
        AnnotationSelectionSet(sel, anchor, a);
        utassert(len(sel) == 1 && anchor == a && AnnotationSelectionContains(sel, a));
        utassert(!AnnotationSelectionContains(sel, b) && !AnnotationSelectionContains(sel, c));

        utassert(!AnnotationSelectionRemove(sel, anchor, b));
        utassert(AnnotationSelectionRemove(sel, anchor, a));
        utassert(len(sel) == 0 && anchor == nullptr);

        // Bulk delete in one undo step restores all deleted annotations on undo.
        Vec<Annotation*> before;
        EngineMupdfGetLoadedAnnotations(engine, before);
        int countBefore = len(before);
        EngineMupdfBeginOperation(engine, "Delete annotations");
        DeleteAnnotation(a);
        DeleteAnnotation(b);
        EngineMupdfEndOperation(engine);
        Vec<Annotation*> afterDelete;
        EngineMupdfGetLoadedAnnotations(engine, afterDelete);
        utassert(len(afterDelete) == countBefore - 2);
        utassert(EngineMupdfCanUndo(engine));
        Vec<Annotation*> removedOut;
        utassert(EngineMupdfUndo(engine, removedOut));
        Vec<Annotation*> afterUndo;
        EngineMupdfGetLoadedAnnotations(engine, afterUndo);
        utassert(len(afterUndo) == countBefore);
    }

    SafeEngineRelease(&engine);
    if (!prevSettings) {
        DeleteSettings(gSettings);
        gSettings = nullptr;
    }
}

void Annotation_UnitTests() {
    SetRectMoveKeepsSize();
    AnnotationSelectionInvariants();
}
