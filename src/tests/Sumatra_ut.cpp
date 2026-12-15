/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "base/Base.h"

#if IS_DEBUG

#include "base/WinDynCalls.h"
#include "base/DbgHelpDyn.h"
#include "base/File.h"
#include "base/Pixmap.h"
#include "base/GuessFileType.h"
#include "base/SettingsUtil.h"

#include "gui/UIModels.h"
#include "gui/Layout.h"
#include "gui/PlatformFont.h"
#include "gui/Gfx.h"
#include "gui/VirtCtrl.h"

#include "AppTools.h"
#include "Settings.h"
#include "DocController.h"
#include "DocProperties.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "AppSettings.h"
#include "Flags.h"
#include "Commands.h"
#include "DisplayMode.h"
#include "Annotation.h"
#include "WindowTab.h"
#include "AnnotEditToolbar.h"
#include "CommandAvailability.h"
#include "CommandPalette.h"
#include "CommandPaletteCommon.h"
#include "SvgIcons.h"
#include "AppUnitTests.h"
#include "PDFScript.h"
#include "AIChatModelLogic.h"

// must be last to over-write assert()
#include "base/tests/UtAssert.h"

// in src/shared/tests/SumatraCommon_ut.cpp
void BenchRangeTest();
void versioncheck_test();
void hexstrTest();
void colorTest();
void PngSizeTest();
void parseCommandsTest();
void DocPropertiesTest();
void ParseFileArgsTest();
void RestrictedUseConfigTest();
void ControlFrameActionTest();
void OpenDdeCmdTest();
void UpdateCheckDecisionTest();

// in src/base/tests/
void ArchiveTest();
void AppendStoreTest();
void BaseUtilTest();
void ByteOrderTests();
void ClipboardImageTest();
void CryptoUtilTest();
void CssParser_UnitTests();
void DictTest();
void DirRemoveAllTest();
void UncExistsTest();
void FileUtilTest();
void UpdateTempFileTests();
void GuessFileTypeTest();
void JsonTest();
void RefHoverTest();
void SettingsUtilTest();
void SquareTreeTest();
void StrFormatTest();
void StrTest();
void StrVecTest();
void VecTest();
void WinUtilTest();

// in src/tests/*_ut.cpp
void ChapterTable_UnitTests();
void LitDoc_UnitTests();
void MobiDoc_UnitTests();
void PagePosition_UnitTests();
void PdfSync_UnitTests();
void CachedObjects_UnitTests();
bool PdfDarkModeImageStats_UnitTest();
void SimpleLogTest();

void CommandPaletteModel_UnitTests();
void TextSelection_UnitTests();
void EngineDjvuDec_UnitTests();
void Layout_UnitTests();
void VirtCtrl_UnitTests();
bool TableOfContents_UnitTestSnapshotNamedDest();
bool Translations_UnitTestUnescape();
bool MarkdownModel_UnitTestBrowserNavigationUrl();
bool MarkdownToc_UnitTestHtmlLinks();
bool MarkdownToc_UnitTestHtmlHeadings();
bool MarkdownToc_UnitTestMermaid();
bool MarkdownToc_TestLineBreaks();
bool EbookDoc_UnitTestNormalizeURL();
bool EbookDoc_UnitTestLoading();
bool GumboHtmlParser_UnitTest();
bool DisplayMode_UnitTestZoom();
bool ExternalViewers_UnitTestPDFXChangePaths();
bool Canvas_UnitTestScrollLineAmount();
bool EngineMupdf_UnitTestEbookLineSpacingCss();
bool EngineMupdf_UnitTestEbookFontFamilyCss();
bool EngineMupdf_UnitTestEbookMarginCss();
bool EngineMupdf_UnitTestMergeEBookUI();
bool EngineMupdf_UnitTestPageLabels();
bool Accelerators_UnitTestFolderNavIsSafe();
bool Accelerators_UnitTestTreeTakesLetters();
bool Accelerators_UnitTestCreateAnnotEdit();
bool Accelerators_UnitTestCustomShortcutShown();
bool ShortcutParse_UnitTestShiftedPunct();
bool AnnotSearch_UnitTests();
void ReadAloudHighlight_UnitTests();
bool RenderCache_UnitTestCookieUnlocked();
bool RenderCache_UnitTestFullOfOneVisiblePage();
bool RenderCache_UnitTestFullOfOldZoom();

// a color setting's row gets a swatch of its value, or of the value being typed
static void PaletteRowColorTest() {
    Settings* prevSettings = gSettings;
    if (!gSettings) {
        gSettings = NewSettings({});
    }

    StrVecCP rows;
    CollectSettingRows(rows);
    // an unset (empty) color has no swatch
    int nSwatches = 0;
    Color col;
    for (int i = 0; i < len(rows); i++) {
        ItemDataCP* d = rows.AtData(i);
        if (!PaletteRowColor(d, rows[i], &col)) {
            continue;
        }
        utassert(d->settingType == SettingType::Color);
        nSwatches++;
    }
    utassert(nSwatches > 0);

    ItemDataCP typed;
    typed.settingType = SettingType::Color;
    typed.settingPath = StrL("FixedPageUI.TextColor");
    utassert(PaletteRowColor(&typed, StrL("#ff0000"), &col));
    utassert(col == kColRed);
    utassert(!PaletteRowColor(&typed, StrL("not a color"), &col));

    if (!prevSettings) {
        DeleteSettings(gSettings);
        gSettings = nullptr;
    }
}

static void ParseCommandLineTest() {
    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -bench foo.pdf", i);
        utassert(2 == len(i.pathsToBenchmark));
        utassert(str::Eq(StrL("foo.pdf"), i.pathsToBenchmark[0]));
        utassert(len(i.pathsToBenchmark[1]) == 0);
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -bench foo.pdf -fwdsearch-width 5", i);
        utassert(len(i.globalPrefArgs) == 2);
        Str s = i.globalPrefArgs[0];
        utassert(str::Eq(s, StrL("-fwdsearch-width")));
        s = i.globalPrefArgs[1];
        utassert(str::Eq(s, StrL("5")));
        utassert(2 == len(i.pathsToBenchmark));
        utassert(str::Eq(StrL("foo.pdf"), i.pathsToBenchmark[0]));
        utassert(len(i.pathsToBenchmark[1]) == 0);
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -bench bar.pdf loadonly", i);
        utassert(2 == len(i.pathsToBenchmark));
        utassert(str::Eq(StrL("bar.pdf"), i.pathsToBenchmark[0]));
        utassert(str::Eq(StrL("loadonly"), i.pathsToBenchmark[1]));
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -bench bar.pdf 1 -set-color-range 0x123456 #abCDef", i);
        utassert(len(i.globalPrefArgs) == 3);
        utassert(2 == len(i.pathsToBenchmark));
        utassert(str::Eq(StrL("bar.pdf"), i.pathsToBenchmark[0]));
        utassert(str::Eq(StrL("1"), i.pathsToBenchmark[1]));
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -bench bar.pdf 1-5,3   -bench some.pdf 1,3,8-34", i);
        utassert(4 == len(i.pathsToBenchmark));
        utassert(str::Eq(StrL("bar.pdf"), i.pathsToBenchmark[0]));
        utassert(str::Eq(StrL("1-5,3"), i.pathsToBenchmark[1]));
        utassert(str::Eq(StrL("some.pdf"), i.pathsToBenchmark[2]));
        utassert(str::Eq(StrL("1,3,8-34"), i.pathsToBenchmark[3]));
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -presentation -bgcolor 0xaa0c13 foo.pdf -invert-colors bar.pdf", i);
        utassert(true == i.enterPresentation);
        utassert(true == i.invertColors);
        utassert(2 == len(i.fileNames));
        utassert(0 == i.fileNames.Find(StrL("foo.pdf")));
        utassert(1 == i.fileNames.Find(StrL("bar.pdf")));
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -bg-color 0xaa0c13 -invertcolors rosanna.pdf", i);
        utassert(true == i.invertColors);
        utassert(1 == len(i.fileNames));
        utassert(0 == i.fileNames.Find(StrL("rosanna.pdf")));
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), LR"(SumatraPDF.exe "foo \" bar \\.pdf" un\"quoted.pdf)", i);
        utassert(2 == len(i.fileNames));
        utassert(0 == i.fileNames.Find(StrL(R"(foo " bar \\.pdf)")));
        utassert(1 == i.fileNames.Find(StrL(R"(un"quoted.pdf)")));
    }

    {
        Flags i;
        ParseFlags(
            GetPermArena(),
            L"SumatraPDF.exe -page 37 -view continuousfacing -zoom fitcontent -scroll 45,1234         -reuse-instance",
            i);
        utassert(0 == len(i.fileNames));
        utassert(i.pageNumber == 37);
        utassert(i.startView == DisplayMode::ContinuousFacing);
        utassert(i.startZoom == kZoomFitContent);
        utassert(i.startScroll.x == 45 && i.startScroll.y == 1234);
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), LR"(SumatraPDF.exe -view "single page" -zoom 237.45 -scroll -21,-1)", i);
        utassert(0 == len(i.fileNames));
        utassert(i.startView == DisplayMode::SinglePage);
        utassert(i.startZoom == 237.45f);
        utassert(i.startScroll.x == -21 && i.startScroll.y == -1);
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -zoom 35%", i);
        utassert(0 == len(i.fileNames));
        utassert(i.startZoom == 35.f);
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -zoom fit-content", i);
        utassert(i.startZoom == kZoomFitContent);
        utassert(0 == len(i.fileNames));
    }
}

static void ExpandPDFScriptTest() {
    StrVec none;
    utassert(str::Eq(ExpandPDFScript(StrL("print(1);\n"), none), StrL("print(1);\n")));

    StrVec inputOnly;
    inputOnly.Append(StrL("C:\\docs\\a \"b\".pdf"));
    utassert(str::Eq(ExpandPDFScript(StrL("print(1);\n"), inputOnly), StrL("print(1);\n")));
    utassert(str::Eq(ExpandPDFScript(StrL("\"<INPUT>\" \"<OUTPUT>\""), inputOnly),
                     StrL("\"C:\\\\docs\\\\a \\\"b\\\".pdf\" \"\"")));

    StrVec emptyOut;
    emptyOut.Append(StrL("in.pdf"));
    emptyOut.Append(Str());
    utassert(str::Eq(ExpandPDFScript(StrL("print(\"ok\");\n"), emptyOut), StrL("print(\"ok\");\n")));

    StrVec both;
    both.Append(StrL("in.pdf"));
    both.Append(StrL("out.pdf"));
    utassert(str::Eq(ExpandPDFScript(StrL("\"<INPUT>\" \"<OUTPUT>\""), both), StrL("\"in.pdf\" \"out.pdf\"")));
}

static void PDFScriptArgHintTest() {
    Str script = StrL(
        "// Arg: <DIR>/<BASE>-[page].png : Output filename template (folder must exist)\n"
        "// Arg: <DIR>/<BASE>-[page].png : Image filename template (.png or .jpg; folder must exist)\n"
        "// Arg: Page %page / %lastpage : Footer text (empty = none)\n"
        "// Arg: x : Keep (this) word\n");
    StrVec values;
    StrVec hints;
    GetPDFScriptArgs(script, StrL("C:\\docs\\a.pdf"), values, hints);
    utassert(len(hints) == 4);
    utassert(str::Eq(hints[0], StrL("Output filename template")));
    utassert(str::Eq(hints[1], StrL("Image filename template")));
    utassert(str::Eq(hints[2], StrL("Footer text")));
    utassert(str::Eq(hints[3], StrL("Keep (this) word")));
    utassert(str::EndsWith(values[0], StrL("a-[page].png")));
}

static void AIChatModelEffort_UnitTests() {
    AntiGravityResetDiscoveredEfforts();

    // Built-in rules before `agy models` runs
    {
        Str outModel, outEffort;
        AntiGravityResolveCmdModelAndEffort(StrL("gemini-4-neon"), StrL("max"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-4-neon")));
        utassert(str::Eq(outEffort, StrL("xhigh")));

        AntiGravityResolveCmdModelAndEffort(StrL("gemini-4-carbon"), StrL("xhigh"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-4-carbon")));
        utassert(str::Eq(outEffort, StrL("high")));

        AntiGravityResolveCmdModelAndEffort(StrL("gemini-pro-orchestrator"), StrL("high"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-pro-orchestrator")));
        utassert(len(outEffort) == 0);
    }

    // Real `agy models` output deduplication and per-model effort discovery
    Str sampleOutput = StrL(
        "Fetching available models...\n"
        "gemini-4-neon-high\tGemini 4 Neon (High)\n"
        "gemini-4-neon-xhigh\tGemini 4 Neon (XHigh)\n"
        "gemini-4-neon-medium\tGemini 4 Neon (Medium)\n"
        "gemini-4-neon-low\tGemini 4 Neon (Low)\n"
        "gemini-4-carbon-medium\tGemini 4 Carbon (Medium)\n"
        "gemini-4-carbon-high\tGemini 4 Carbon (High)\n"
        "gemini-4-carbon-low\tGemini 4 Carbon (Low)\n"
        "gemini-4-hydrogen-high\tGemini 4 Hydrogen (High)\n"
        "gemini-4-hydrogen-xhigh\tGemini 4 Hydrogen (XHigh)\n"
        "gemini-4-hydrogen-medium\tGemini 4 Hydrogen (Medium)\n"
        "gemini-4-hydrogen-low\tGemini 4 Hydrogen (Low)\n"
        "gemini-pro-orchestrator-neon\tOrchestrator (Neon)\n"
        "gemini-pro-orchestrator\tOrchestrator (Carbon)\n"
        "gemini-pro-orchestrator-argon\tOrchestrator (Argon)\n"
        "claude-opus-5-5-low\tClaude Opus 5.5 (Low)\n"
        "claude-opus-5-5-medium\tClaude Opus 5.5 (Medium)\n"
        "claude-opus-5-5-high\tClaude Opus 5.5 (High)\n"
        "claude-sonnet-5-5-low\tClaude Sonnet 5.5 (Low)\n"
        "claude-sonnet-5-5-medium\tClaude Sonnet 5.5 (Medium)\n"
        "claude-sonnet-5-5-high\tClaude Sonnet 5.5 (High)\n");
    StrVec models;
    utassert(AntiGravityParseModelsOutput(sampleOutput, models));
    utassert(len(models) == 8);
    utassert(str::Eq(models[0], StrL("gemini-4-neon")));
    utassert(str::Eq(models[1], StrL("gemini-4-carbon")));
    utassert(str::Eq(models[2], StrL("gemini-4-hydrogen")));
    utassert(str::Eq(models[3], StrL("gemini-pro-orchestrator-neon")));
    utassert(str::Eq(models[4], StrL("gemini-pro-orchestrator")));
    utassert(str::Eq(models[5], StrL("gemini-pro-orchestrator-argon")));
    utassert(str::Eq(models[6], StrL("claude-opus-5-5")));
    utassert(str::Eq(models[7], StrL("claude-sonnet-5-5")));
    for (int i = 0; i < len(models); i++) {
        utassert(!str::EndsWithI(models[i], StrL("-xhigh")));
    }

    // Suffixed model names must not emit conflicting --effort
    {
        Str outModel, outEffort;
        AntiGravityResolveCmdModelAndEffort(StrL("Gemini-4-neon-xhigh"), StrL("high"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-4-neon")));
        utassert(str::Eq(outEffort, StrL("xhigh")));

        AntiGravityResolveCmdModelAndEffort(StrL("Gemini-4-hydrogen-xhigh"), StrL("max"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-4-hydrogen")));
        utassert(str::Eq(outEffort, StrL("xhigh")));

        AntiGravityResolveCmdModelAndEffort(StrL("claude-opus-4-6-thinking"), StrL("high"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("claude-opus-4-6-thinking")));
        utassert(len(outEffort) == 0);

        AntiGravityResolveCmdModelAndEffort(StrL("gemini-4-neon-none"), StrL("high"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-4-neon")));
        utassert(len(outEffort) == 0);

        AntiGravityResolveCmdModelAndEffort(StrL("Gemini-4-carbon-xhigh"), StrL("low"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-4-carbon")));
        utassert(str::Eq(outEffort, StrL("high")));
    }

    // Restricted effort models clamp downward and never emit unsupported "max"
    {
        Str outModel, outEffort;
        AntiGravityResolveCmdModelAndEffort(StrL("gemini-4-neon"), StrL("max"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-4-neon")));
        utassert(str::Eq(outEffort, StrL("xhigh")));

        AntiGravityResolveCmdModelAndEffort(StrL("gemini-4-carbon"), StrL("xhigh"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-4-carbon")));
        utassert(str::Eq(outEffort, StrL("high")));

        AntiGravityResolveCmdModelAndEffort(StrL("claude-opus-5-5"), StrL("max"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("claude-opus-5-5")));
        utassert(str::Eq(outEffort, StrL("high")));

        AntiGravityResolveCmdModelAndEffort(StrL("claude-sonnet-5-5"), StrL("xhigh"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("claude-sonnet-5-5")));
        utassert(str::Eq(outEffort, StrL("high")));

        AntiGravityResolveCmdModelAndEffort(StrL("gemini-pro-orchestrator-neon"), StrL("low"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-pro-orchestrator-neon")));
        utassert(len(outEffort) == 0);

        AntiGravityResolveCmdModelAndEffort(StrL("gemini-pro-orchestrator-argon"), StrL("max"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gemini-pro-orchestrator-argon")));
        utassert(len(outEffort) == 0);
    }

    // UI option list & legacy canonical index (effort=3 -> XHigh on neon, High on carbon)
    {
        int count = 0, defIdx = -1;
        SeqStrings items = AntiGravityOptionItemsForModel(StrL("gemini-4-neon"), &count, &defIdx);
        utassert(count == 4 && defIdx == 1);
        utassert(str::Eq(SeqStrByIndex(items, 3), StrL("XHigh")));
        utassert(AntiGravityNormalizeOptionForModel(StrL("gemini-4-neon"), (int)AntiGravityEffort::Max) ==
                 (int)AntiGravityEffort::XHigh);
        utassert(AntiGravityNormalizeOptionForModel(StrL("gemini-4-neon"), 3) == (int)AntiGravityEffort::XHigh);

        items = AntiGravityOptionItemsForModel(StrL("gemini-4-carbon"), &count, &defIdx);
        utassert(count == 3 && defIdx == 1);
        utassert(str::Eq(SeqStrByIndex(items, 2), StrL("High")));
        utassert(AntiGravityNormalizeOptionForModel(StrL("gemini-4-carbon"), 3) == (int)AntiGravityEffort::High);
        utassert(AntiGravityNormalizeOptionForModel(StrL("gemini-4-carbon"), (int)AntiGravityEffort::Max) ==
                 (int)AntiGravityEffort::High);

        AntiGravityOptionItemsForModel(StrL("gemini-pro-orchestrator"), &count, &defIdx);
        utassert(count == 0);
        utassert(AntiGravityNormalizeOptionForModel(StrL("gemini-pro-orchestrator"), 2) == -1);

        items = AntiGravityOptionItemsForModel(StrL("Gemini-4-neon-xhigh"), &count, &defIdx);
        utassert(count == 1 && defIdx == 0);
        utassert(str::Eq(SeqStrByIndex(items, 0), StrL("XHigh")));
    }

    // Translate command lines
    {
        TempStr cmd =
            AntiGravityBuildTranslateCmdLineTemp(StrL("agy.exe"), StrL("gemini-pro-orchestrator-neon"), StrL("hello"));
        utassert(!str::Contains(cmd, StrL("--effort")));

        cmd = AntiGravityBuildTranslateCmdLineTemp(StrL("agy.exe"), StrL("Gemini-4-neon-xhigh"), StrL("hello"));
        utassert(str::Contains(cmd, StrL("--model \"gemini-4-neon\"")));
        utassert(str::Contains(cmd, StrL("--effort xhigh")));

        cmd = AntiGravityBuildTranslateCmdLineTemp(StrL("agy.exe"), StrL("gemini-3.8-flash-medium"), StrL("hello"));
        utassert(str::Contains(cmd, StrL("--model \"gemini-3.8-flash\"")));
        utassert(!str::Contains(cmd, StrL("--effort")));
    }

    // Unsuffixed `agy models` entry must not shadow built-in effort rules,
    // and unknown/custom suffixed models preserve their full name without --effort.
    {
        AntiGravityResetDiscoveredEfforts();
        StrVec unsuffixedModels;
        utassert(AntiGravityParseModelsOutput(StrL("gemini-4-neon\tGemini 4 Neon\n"), unsuffixedModels));
        u32 mask = AntiGravitySupportedEffortMask(StrL("gemini-4-neon"));
        utassert(mask == (kEffortLow | kEffortMedium | kEffortHigh | kEffortXHigh));

        Str outModel, outEffort;
        AntiGravityResolveCmdModelAndEffort(StrL("gpt-oss-120b-high"), StrL("high"), outModel, outEffort);
        utassert(str::Eq(outModel, StrL("gpt-oss-120b-high")));
        utassert(len(outEffort) == 0);
    }

    AntiGravityResetDiscoveredEfforts();
}

static void AIChatSessionAndAntiGravity_UnitTests() {
    // F2: Antigravity binds active paper directory (--add-dir) and file path
    {
        TempStr cmd = AntiGravityBuildCmdLineTemp(StrL("agy.exe"), StrL("gemini-4-neon"), StrL("max"), Str{},
                                                  StrL("C:\\Papers\\D'Agostino 等 - 2026.pdf"), StrL("C:\\Temp"),
                                                  StrL("总结全文"), false);
        utassert(str::Contains(cmd, StrL("--project sumatrapdf")));
        utassert(str::Contains(cmd, StrL("--add-dir")));
        utassert(str::Contains(cmd, StrL("C:\\Papers")));
        utassert(str::Contains(cmd, StrL("C:\\Papers\\D'Agostino 等 - 2026.pdf")));
        utassert(str::Contains(cmd, StrL("--effort xhigh")));
        utassert(!str::Contains(cmd, StrL("--effort max")));
        int pFlag = str::IndexOf(cmd, StrL(" -p "));
        int addDirFlag = str::IndexOf(cmd, StrL("--add-dir"));
        utassert(addDirFlag > 0 && pFlag > addDirFlag);

        TempStr orchCmd = AntiGravityBuildCmdLineTemp(StrL("agy.exe"), StrL("gemini-pro-orchestrator"), StrL("high"),
                                                      Str{}, StrL("C:\\Papers\\test.pdf"), Str{}, StrL("hi"), false);
        utassert(!str::Contains(orchCmd, StrL("--effort")));
    }

    // F1: Explicit + New Session blocks auto-select even when sessionId is empty,
    // and stale turn updates are discarded
    {
        const void* tab1 = (const void*)0x1001;
        AIChatClearTabTracking(tab1);
        AIChatSetExplicitNewSession(tab1, 3, true);
        utassert(AIChatIsExplicitNewSession(tab1, 3));
        utassert(!AIChatIsExplicitNewSession(tab1, 0));
        utassert(!AIChatShouldAutoSelectSession(tab1, 3, Str{}, false, 0));
        utassert(AIChatShouldAutoSelectSession(tab1, 0, Str{}, false, 0));

        u64 t1 = AIChatBumpTurnId(tab1, 3);
        utassert(!AIChatShouldDiscardTurnUpdate(tab1, 3, t1));
        u64 t2 = AIChatBumpTurnId(tab1, 3);
        utassert(AIChatShouldDiscardTurnUpdate(tab1, 3, t1));
        utassert(!AIChatShouldDiscardTurnUpdate(tab1, 3, t2));

        AIChatSetExplicitNewSession(tab1, 3, false);
        utassert(AIChatShouldAutoSelectSession(tab1, 3, Str{}, false, 0));
        utassert(!AIChatShouldAutoSelectSession(tab1, 3, Str{}, true, 0));
        utassert(!AIChatShouldAutoSelectSession(tab1, 3, Str{}, false, 16));
        AIChatClearTabTracking(tab1);
    }

    // F1: JS escaping and CLI stream error surfacing
    {
        TempStr esc = AIChatJsEscapeTemp(StrL("a'b\\c</script>\n\r\t\x07\xE2\x80\xA8\xE2\x80\xA9"));
        utassert(str::Contains(esc, StrL("\\'")));
        utassert(str::Contains(esc, StrL("\\\\")));
        utassert(str::Contains(esc, StrL("\\x3c/script>")));
        utassert(str::Contains(esc, StrL("\\x07")));
        utassert(str::Contains(esc, StrL("\\u2028")));
        utassert(str::Contains(esc, StrL("\\u2029")));

        AIChatParsedLine parsed;
        AntiGravityParseStreamLine(StrL("invalid model selection (--model \"gemini-4-neon\" --effort \"max\")"),
                                   parsed);
        utassert(str::Contains(parsed.error, StrL("invalid model selection")));

        AntiGravityParseStreamLine(StrL("{\"event\":\"result\",\"status\":\"ERROR\",\"error\":\"bad effort\"}"),
                                   parsed);
        utassert(str::Eq(parsed.error, StrL("bad effort")));
        utassert(parsed.flush && parsed.finish);

        AntiGravityParseStreamLine(StrL("{\"event\":\"init\",\"conversation_id\":\"conv-42\"}"), parsed);
        utassert(str::Eq(parsed.sessionId, StrL("conv-42")));

        ClaudeCodeParseStreamLine(StrL("Error: authentication failed"), parsed);
        utassert(str::Eq(parsed.error, StrL("Error: authentication failed")));

        ClaudeCodeParseStreamLine(
            StrL("{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":true,\"result\":\"rate limited\"}"),
            parsed);
        utassert(str::Eq(parsed.error, StrL("rate limited")));
        utassert(parsed.flush && parsed.finish);

        // Background-tab chatLog recording matches active-tab JS formatting
        str::Builder bgLog;
        AIChatRecordJsUpdate(bgLog, AIChatJsKind::Text, StrL("hello 'world'</script>"));
        AIChatRecordJsUpdate(bgLog, AIChatJsKind::Tool, StrL("Tool: read"));
        AIChatRecordJsUpdate(bgLog, AIChatJsKind::Error, StrL("err"));
        AIChatRecordJsUpdate(bgLog, AIChatJsKind::Flush, {});
        Str recorded = ToStr(bgLog);
        utassert(str::Contains(recorded, StrL("appendText('hello \\'world\\'\\x3c/script>')\n")));
        utassert(str::Contains(recorded, StrL("addTool('Tool: read')\n")));
        utassert(str::Contains(recorded, StrL("addError('err')\n")));
        utassert(str::Contains(recorded, StrL("flushBlock()\n")));
    }
}

static void AnnotationMultiSelect_UnitTests() {
    Annotation a;
    Annotation b;
    Annotation c;

    // Pure selection list invariants
    {
        Vec<Annotation*> sel;
        Annotation* anchor = nullptr;
        utassert(!AnnotationSelectionContains(sel, &a));
        utassert(AnnotationSelectionAdd(sel, anchor, &a));
        utassert(AnnotationSelectionAdd(sel, anchor, &b));
        utassert(!AnnotationSelectionAdd(sel, anchor, &b));
        utassert(len(sel) == 2 && anchor == &b);
        AnnotationSelectionToggle(sel, anchor, &b);
        utassert(len(sel) == 1 && anchor == &a);
        AnnotationSelectionSet(sel, anchor, nullptr);
        utassert(len(sel) == 0 && anchor == nullptr);
    }

    // WindowTab + AnnotEditToolbar selection helpers
    {
        WindowTab tab(nullptr);
        utassert(len(tab.selectedAnnotations) == 0 && tab.selectedAnnotation == nullptr);
        utassert(!IsAnnotationSelected(&tab, &a));

        SetSelectedAnnotation(&tab, &a);
        utassert(len(tab.selectedAnnotations) == 1 && tab.selectedAnnotation == &a);
        utassert(IsAnnotationSelected(&tab, &a));

        AddSelectedAnnotation(&tab, &b);
        utassert(len(tab.selectedAnnotations) == 2 && tab.selectedAnnotation == &b);
        utassert(IsAnnotationSelected(&tab, &a) && IsAnnotationSelected(&tab, &b));

        // Duplicate add updates anchor without duplicating
        AddSelectedAnnotation(&tab, &a);
        utassert(len(tab.selectedAnnotations) == 2 && tab.selectedAnnotation == &a);

        ToggleSelectedAnnotation(&tab, &c);
        utassert(len(tab.selectedAnnotations) == 3 && tab.selectedAnnotation == &c);
        ToggleSelectedAnnotation(&tab, &c);
        utassert(len(tab.selectedAnnotations) == 2 && !IsAnnotationSelected(&tab, &c));
        utassert(tab.selectedAnnotation == &b);

        // Collapse {a, b} -> {a} (must not early-return when anchor == &a)
        SetSelectedAnnotation(&tab, &a);
        utassert(len(tab.selectedAnnotations) == 1 && tab.selectedAnnotation == &a);
        utassert(IsAnnotationSelected(&tab, &a) && !IsAnnotationSelected(&tab, &b));

        AddSelectedAnnotation(&tab, &b);
        CloseAnnotationUiForTab(&tab);
        utassert(len(tab.selectedAnnotations) == 0 && tab.selectedAnnotation == nullptr);
    }
}

static void SumatraPDF_UnitTests() {
    AIChatModelEffort_UnitTests();
    AIChatSessionAndAntiGravity_UnitTests();
    AnnotationMultiSelect_UnitTests();
    RestrictedUseConfigTest();
    ControlFrameActionTest();
    OpenDdeCmdTest();
    UpdateCheckDecisionTest();
    CachedObjects_UnitTests();
    CommandPaletteModel_UnitTests();
    PaletteRowColorTest();
    DocPropertiesTest();
    parseCommandsTest();
    colorTest();
    PngSizeTest();
    BenchRangeTest();
    ParseCommandLineTest();
    ParseFileArgsTest();
    versioncheck_test();
    hexstrTest();
    ExpandPDFScriptTest();
    PDFScriptArgHintTest();
}

static void ParseTipExpectWordsLinks(Str input, int expWords, int expLinks) {
    VirtRichText* tip = ParseTip(input);
    utassert(TipWordCount(tip) == expWords);
    utassert(TipLinkCount(tip) == expLinks);
    delete tip;
}

static void ParseTipExpectPlainContains(Str input, Str needle) {
    VirtRichText* tip = ParseTip(input);
    TempStr plain = tip->PlainTextTemp();
    utassert(plain && str::Contains(plain, needle));
    delete tip;
}

static void ParseTipExpectLinkCmd(Str input, Str expCmd) {
    VirtRichText* tip = ParseTip(input);
    utassert(TipLinkCount(tip) == 1);
    utassert(str::Eq(tip->links.next->cmd, expCmd));
    delete tip;
}

static int CountPaintedPixels(Pixmap* px) {
    int n = 0;
    for (int y = 0; y < px->height; y++) {
        u8* d = px->data + ((size_t)px->stride * (size_t)y);
        for (int x = 0; x < px->width; x++) {
            if (d[3] != 0) {
                n++;
            }
            d += 4;
        }
    }
    return n;
}

// issue #6186: an icon whose only paint is a <text> needs a base14 font, which
// mupdf only has once the embedded font loader is installed
static void SvgTextIcon_UnitTests() {
    const char* svgFmt =
        R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><text x="-1" y="24" font-size="32" font-family="sans-serif" fill="currentColor">%s</text></svg>)";

    // "A" is in Helvetica; the reporter's glyph needs the fallback font
    Str glyphs[] = {StrL("A"), StrL("\xE2\x96\xA6")};
    for (Str glyph : glyphs) {
        TempStr svg = fmt(svgFmt, glyph);
        Pixmap* px = GetCachedPixmapForSvg(svg, 24, 24, kColBlack, kColWhite);
        utassert(px != nullptr);
        utassert(CountPaintedPixels(px) > 0);
    }
}

// a black triangle on white; its diagonal edge is anti-aliased on screen
static const char* kTrianglePdf =
    "%PDF-1.4\n"
    "1 0 obj <</Type/Catalog/Pages 2 0 R>> endobj\n"
    "2 0 obj <</Type/Pages/Kids[3 0 R]/Count 1>> endobj\n"
    "3 0 obj <</Type/Page/Parent 2 0 R/MediaBox[0 0 100 100]/Contents 4 0 R>> endobj\n"
    "4 0 obj <</Length 32>> stream\n"
    "0 g 10 10 m 90 10 l 50 87.3 l f\n"
    "endstream endobj\n"
    "trailer <</Root 1 0 R>>\n"
    "%%EOF\n";

static int CountGrayPixels(Pixmap* px) {
    int bpp = PixmapBytesPerPixel(px->format);
    int n = 0;
    for (int y = 0; y < px->height; y++) {
        u8* d = px->data + ((size_t)px->stride * (size_t)y);
        for (int x = 0; x < px->width; x++, d += bpp) {
            if (d[0] != 0 && d[0] != 255) {
                n++;
            }
        }
    }
    return n;
}

static int RenderGrayPixels(EngineBase* engine, RenderTarget target) {
    RenderPageArgs args(1, 2.f, 0, nullptr, target);
    Pixmap* rendered = engine->RenderPage(args);
    // a few-color page renders to a palette DIB, readable only through GDI
    Pixmap* px = rendered ? PixmapCopyAs32bppDIB(rendered) : nullptr;
    FreePixmap(rendered);
    utassert(px && px->data);
    int n = px ? CountGrayPixels(px) : -1;
    FreePixmap(px);
    return n;
}

// #6384: printers halftone anti-aliased edge grays into toothy edges
static void PrintNoAntiAlias_UnitTest() {
    EngineBase* engine = CreateEngineMupdfFromData(Str(kTrianglePdf), StrL("triangle.pdf"), nullptr);
    utassert(engine);
    if (!engine) {
        return;
    }
    utassert(RenderGrayPixels(engine, RenderTarget::View) > 0);
    utassert(RenderGrayPixels(engine, RenderTarget::Print) == 0);
    SafeEngineRelease(&engine);
}

static void ParseTip_UnitTests() {
    // issue #5752: brackets in filenames must not hang
    ParseTipExpectPlainContains(StrL("Loading Apocalypse Bringer Mynoghra_01 [CIW].pdf ..."), StrL("[CIW]"));

    // empty link text must not create a zero-word link (DrawTipWords crash)
    ParseTipExpectWordsLinks(StrL("[](CmdFoo)"), 1, 0);
    ParseTipExpectPlainContains(StrL("[](CmdFoo)"), StrL("[](CmdFoo)"));

    // URLs may contain balanced parentheses
    ParseTipExpectLinkCmd(StrL("[text](https://example.com/foo(bar))"), StrL("https://example.com/foo(bar)"));
    ParseTipExpectWordsLinks(StrL("[text](https://example.com/foo(bar))"), 1, 1);

    // Help/ link followed by trailing punctuation: the resolved URL must stop at
    // the link's ')' and not pull in the following ")." (the link cmd is a
    // non-NUL-terminated view into the tip line)
    ParseTipExpectLinkCmd(StrL("You can [extract text from PDF file](Help/Tool-x-extract-text-from-pdf)."),
                          StrL("https://www.sumatrapdfreader.org/docs/Tool-x-extract-text-from-pdf"));

    // nested brackets in link text
    ParseTipExpectWordsLinks(StrL("[foo [bar]](CmdFoo)"), 2, 1);
    ParseTipExpectPlainContains(StrL("[foo [bar]](CmdFoo)"), StrL("foo"));
    ParseTipExpectPlainContains(StrL("[foo [bar]](CmdFoo)"), StrL("[bar]"));

    // (Key/...) only expands for real commands
    ParseTipExpectPlainContains(StrL("file (Key/foo).pdf"), StrL("(Key/foo).pdf"));
    ParseTipExpectPlainContains(StrL("(Key/CmdCommandPalette)"), StrL("Ctrl"));
    ParseTipExpectPlainContains(StrL("(Key/CmdToggleKeyboardHelp)"), StrL("?"));

    // (Kbd/...) draws as a key-cap word; nests with (Key/...)
    {
        VirtRichText* tip = ParseTip(StrL("(Kbd/Cmd+Shift)"));
        utassert(TipWordCount(tip) == 1);
        utassert(tip->words.next->isKbd);
        utassert(str::Eq(tip->words.next->text, StrL("Cmd+Shift")));
        utassert(tip->HasRichContent());
        delete tip;
    }
    {
        VirtRichText* tip = ParseTip(StrL("(Kbd/(Key/CmdCommandPalette)): go"));
        utassert(TipWordCount(tip) >= 2);
        TipWord* w0 = tip->words.next;
        TipWord* w1 = w0->next;
        utassert(w0->isKbd);
        // expanded shortcut contains Ctrl (default binding)
        utassert(str::Contains(w0->text, StrL("Ctrl")));
        // ':' abuts the key-cap with no space
        utassert(w1->noSpaceBefore);
        utassert(str::Eq(w1->text, StrL(":")));
        delete tip;
    }

    // whitespace: tab and newline break words
    ParseTipExpectWordsLinks(StrL("line1\nline2"), 2, 0);
    ParseTipExpectWordsLinks(StrL("tab\there"), 2, 0);

    // ordinary tips still work
    ParseTipExpectWordsLinks(StrL("before [valid](CmdFoo)"), 2, 1);
    ParseTipExpectWordsLinks(StrL("[valid](CmdFoo) after"), 2, 1);

    // GHSA-2wv2-qm2f-vmxh: a file name can contain the markup, so text from
    // outside the app must never become a link. AddPlainText / AddPlainLink are
    // how such text gets in
    {
        Str evil = StrL("a[b](CmdExec calc.exe)c");
        VirtRichText* tip = new VirtRichText();
        tip->AddPlainText(evil);
        utassert(TipLinkCount(tip) == 0);
        utassert(str::Contains(tip->PlainTextTemp(), StrL("(CmdExec")));
        delete tip;

        // the same text as a link: exactly one link, and to our command
        tip = new VirtRichText();
        tip->AddPlainLink(evil, StrL("CmdOpenNextFileInFolder"));
        utassert(TipLinkCount(tip) == 1);
        utassert(str::Eq(tip->links.next->cmd, StrL("CmdOpenNextFileInFolder")));
        delete tip;

        // mixing our markup with outside text keeps them apart
        tip = new VirtRichText();
        ParseTipInto(tip, StrL("open"));
        tip->AddPlainLink(evil, StrL("CmdOpenNextFileInFolder"));
        ParseTipInto(tip, StrL("[browse](CmdNavigateFilesInFolder)"));
        utassert(TipLinkCount(tip) == 2);
        utassert(str::Eq(tip->links.next->cmd, StrL("CmdOpenNextFileInFolder")));
        utassert(str::Eq(tip->links.next->next->cmd, StrL("CmdNavigateFilesInFolder")));
        delete tip;
    }
}

static LONG WINAPI ForAiCrashHandler(EXCEPTION_POINTERS* ei) {
    printf("unit tests crash\n");
    str::Builder s;
    dbghelp::GetExceptionInfo(s, ei);
    Str info = ToStr(s);
    printf("%.*s", info.len, info.s);
    fflush(stdout);
    ExitProcess(7);
    return EXCEPTION_EXECUTE_HANDLER;
}

// -for-ai: print assertion and crash callstacks to stdout instead of breaking
// into a debugger, so a script can report the failure
static void SetupForAi() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    utassert_set_for_ai(true);
    dbghelp::Initialize(ToWStrTemp(GetSelfExeDirTemp()), true);
    SetUnhandledExceptionFilter(ForAiCrashHandler);
}

int RunAppUnitTests(bool forAi) {
    if (forAi) {
        SetupForAi();
    }
    printf("Running unit tests\n");

    ArchiveTest();
    AppendStoreTest();
    BaseUtilTest();
    ByteOrderTests();
    ClipboardImageTest();
    CryptoUtilTest();
    CssParser_UnitTests();
    DictTest();
    DirRemoveAllTest();
    UncExistsTest();
    FileUtilTest();
    UpdateTempFileTests();
    GuessFileTypeTest();
    JsonTest();
    RefHoverTest();
    SettingsUtilTest();
    SimpleLogTest();
    SquareTreeTest();
    StrFormatTest();
    StrTest();
    StrVecTest();
    VecTest();
    WinUtilTest();

    ChapterTable_UnitTests();
    LitDoc_UnitTests();
    MobiDoc_UnitTests();
    PagePosition_UnitTests();
    PdfSync_UnitTests();
    utassert(PdfDarkModeImageStats_UnitTest());
    SumatraPDF_UnitTests();

    ParseTip_UnitTests();
    SvgTextIcon_UnitTests();
    PrintNoAntiAlias_UnitTest();
#if IS_DEBUG
    TextSelection_UnitTests();
    EngineDjvuDec_UnitTests();
    Layout_UnitTests();
    LayoutWin_UnitTests();
    VirtCtrl_UnitTests();
    utassert(TableOfContents_UnitTestSnapshotNamedDest());
    utassert(Translations_UnitTestUnescape());
    utassert(MarkdownModel_UnitTestBrowserNavigationUrl());
    utassert(MarkdownToc_UnitTestHtmlLinks());
    utassert(MarkdownToc_UnitTestHtmlHeadings());
    utassert(MarkdownToc_UnitTestMermaid());
    utassert(MarkdownToc_TestLineBreaks());
    utassert(EbookDoc_UnitTestNormalizeURL());
    utassert(EbookDoc_UnitTestLoading());
    utassert(GumboHtmlParser_UnitTest());
    utassert(DisplayMode_UnitTestZoom());
    utassert(ExternalViewers_UnitTestPDFXChangePaths());
    utassert(Canvas_UnitTestScrollLineAmount());
    utassert(EngineMupdf_UnitTestEbookLineSpacingCss());
    utassert(EngineMupdf_UnitTestEbookFontFamilyCss());
    utassert(EngineMupdf_UnitTestEbookMarginCss());
    utassert(EngineMupdf_UnitTestMergeEBookUI());
    utassert(EngineMupdf_UnitTestPageLabels());
    utassert(Accelerators_UnitTestFolderNavIsSafe());
    utassert(Accelerators_UnitTestTreeTakesLetters());
    utassert(Accelerators_UnitTestCreateAnnotEdit());
    utassert(Accelerators_UnitTestCustomShortcutShown());
    utassert(ShortcutParse_UnitTestShiftedPunct());
    utassert(AnnotSearch_UnitTests());
    utassert(RenderCache_UnitTestCookieUnlocked());
    utassert(RenderCache_UnitTestFullOfOneVisiblePage());
    utassert(RenderCache_UnitTestFullOfOldZoom());
    ReadAloudHighlight_UnitTests();
#endif
    return utassert_print_results();
}

#endif
