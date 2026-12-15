/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// ng: settings round-trip. The settings file format is part of the port's
// contract (agents.md), so the golden file in docs/test is orig's default
// serialization and must survive a load + save unchanged.

#include "base/Base.h"
#include "base/File.h"
#include "base/SettingsUtil.h"

#include "Settings.h"
#include "AppSettings.h"

// must be last due to assert() over-write
#include "base/tests/UtAssert.h"

// in src/tools/test_util.cpp
TempStr TestDocPathTemp(Str relPath);

void AppSettingsTest() {
    TempStr path = TestDocPathTemp(StrL("docs/test/SumatraPDF-settings.txt"));
    Str golden = file::ReadFile(path);
    utassert(len(golden) > 0);
    AutoCall freeGolden((void (*)(Str))str::Free, golden);

    // ng has no Windows scrollbars, so that orig default becomes smart
    TempStr expect = str::ReplaceTemp(golden, StrL("Scrollbars = windows"), StrL("Scrollbars = smart"));

    // the defaults serialize to the golden file, with that one substitution
    Settings* def = NewSettings({});
    utassert(def != nullptr);
    Str serialized = SerializeSettings(def, {});
    utassert(str::Eq(serialized, expect));
    str::Free(serialized);
    DeleteSettings(def);

    // and a load + save of it changes nothing, apart from that scrollbar value
    Settings* loaded = NewSettings(golden);
    utassert(loaded != nullptr);
    Str out = SerializeSettings(loaded, golden);
    utassert(str::Eq(out, expect));
    str::Free(out);
    DeleteSettings(loaded);

    // PopupOpacity defaults to 100, clamps to [kAnnotPopupOpacityMin, 100], and round-trips
    Settings* prevSettings = gSettings;
    bool prevDontSave = gDontSaveSettings;
    gDontSaveSettings = true;

    Settings* popupDef = NewSettings({});
    utassert(popupDef != nullptr);
    utassert(popupDef->annotations.popupOpacity == 100);
    gSettings = popupDef;
    utassert(GetAnnotPopupOpacity() == 100);

    SetAnnotPopupOpacity(0);
    utassert(popupDef->annotations.popupOpacity == kAnnotPopupOpacityMin);
    utassert(GetAnnotPopupOpacity() == kAnnotPopupOpacityMin);

    SetAnnotPopupOpacity(150);
    utassert(popupDef->annotations.popupOpacity == 100);
    utassert(GetAnnotPopupOpacity() == 100);

    SetAnnotPopupOpacity(45);
    utassert(popupDef->annotations.popupOpacity == 45);
    utassert(GetAnnotPopupOpacity() == 45);

    Str saved = SerializeSettings(popupDef, {});
    Settings* reloaded = NewSettings(saved);
    utassert(reloaded != nullptr);
    utassert(reloaded->annotations.popupOpacity == 45);
    gSettings = reloaded;
    utassert(GetAnnotPopupOpacity() == 45);
    str::Free(saved);
    DeleteSettings(reloaded);
    DeleteSettings(popupDef);

    Settings* lowLoaded = NewSettings(StrL("Annotations [\n\tPopupOpacity = 3\n]\n"));
    utassert(lowLoaded != nullptr);
    gSettings = lowLoaded;
    utassert(GetAnnotPopupOpacity() == kAnnotPopupOpacityMin);
    DeleteSettings(lowLoaded);

    Settings* highLoaded = NewSettings(StrL("Annotations [\n\tPopupOpacity = 200\n]\n"));
    utassert(highLoaded != nullptr);
    gSettings = highLoaded;
    utassert(GetAnnotPopupOpacity() == 100);
    DeleteSettings(highLoaded);

    gSettings = prevSettings;
    gDontSaveSettings = prevDontSave;
}
