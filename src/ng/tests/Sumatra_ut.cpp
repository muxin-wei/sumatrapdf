/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// ng: orig's src/tests/Sumatra_ut.cpp is also the unit test driver
// (RunAppUnitTests). src/tools/test_util.cpp is the driver here, so this file
// keeps only the test bodies. ParseTip_UnitTests and SvgTextIcon_UnitTests are
// left out: they need VirtCtrl / SvgIcons (step 12).

#include "base/Base.h"
#include "base/CmdLineArgs.h"
#include "base/File.h"

#include "gui/UIModels.h"

#include "Settings.h"
#include "DocController.h"
#include "DocProperties.h"
#include "EngineBase.h"
#include "AppSettings.h"
#include "DisplayMode.h"
#include "Flags.h"
#include "Commands.h"
#include "AIChatCommon.h"
#include "AIChatModelLogic.h"
#include "SystemFonts.h"

#if OS_LINUX || OS_DARWIN
extern "C" {
#include <mupdf/fitz.h>
#if OS_LINUX
void install_load_linux_font_funcs(fz_context* ctx);
#else
void install_load_mac_font_funcs(fz_context* ctx);
#endif
}
#endif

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

void CachedObjects_UnitTests();
void CommandPaletteModel_UnitTests();
void ImageReader_UnitTests();
bool RenderCache_UnitTestCookieUnlocked();
bool RenderCache_UnitTestFullOfOneVisiblePage();
bool RenderCache_UnitTestFullOfOldZoom();

#if OS_POSIX && !OS_WASM
static void AIChatProcessTest() {
    u8 rnd1[16];
    u8 rnd2[16];
    memset(rnd1, 0xff, sizeof(rnd1));
    memset(rnd2, 0, sizeof(rnd2));
    TempStr id1 = AIChatFormatSessionIdTemp(rnd1);
    TempStr id2 = AIChatFormatSessionIdTemp(rnd2);
    utassert(len(id1) == 36);
    utassert(id1.s[8] == '-' && id1.s[13] == '-' && id1.s[18] == '-' && id1.s[23] == '-');
    utassert(id1.s[14] == '4');
    utassert(str::Contains(StrL("89ab"), Str(id1.s + 19, 1)));
    utassert(!str::Eq(id1, id2));

    StrVec candidates;
    TempStr shell = AIChatFindExecutableTemp(candidates, StrL("sh"), StrL("sh"));
    utassert(len(shell) > 0);

    TempStr payload = StrL("portable process: \\\"ok\\\"");
    TempStr shellCmd = fmt("printf '%%s' %s", QuoteCmdLineArgTemp(payload));
    TempStr cmdLine = fmt("%s -c %s", QuoteCmdLineArgTemp(shell), QuoteCmdLineArgTemp(shellCmd));
    AIChatProcessLaunchResult launch;
    utassert(AIChatLaunchProcessWithStdoutPipe(cmdLine, {}, &launch));
    utassert(launch.ok);
    utassert(launch.processId > 0);

    str::Builder output;
    AIChatReadPipeToEnd(launch.hReadPipe, output);
    launch.hReadPipe = nullptr;
    utassert(AIChatWaitForProcess(launch.hProcess, 1000));
    AIChatCloseProcess(&launch.hProcess, false);
    utassert(str::Eq(ToStr(output), payload));

    cmdLine = fmt("%s -c %s", QuoteCmdLineArgTemp(shell), QuoteCmdLineArgTemp(StrL("sleep 1")));
    utassert(AIChatLaunchProcessWithStdoutPipe(cmdLine, {}, &launch));
    utassert(!AIChatWaitForProcess(launch.hProcess, 0));
    AIChatTerminateProcess(launch.hProcess);
    AIChatCloseProcess(&launch.hProcess, false);
}
#endif

#if OS_DARWIN
// Body text in a markdown file is CSS sans-serif, which loads a system face.
static void OpenMarkdownWithSystemFonts(fz_context* ctx) {
    TempStr bare = GetTempFilePathTemp(StrL("sumd"));
    utassert(bare.s);
    TempStr mdPath = fmt("%s.md", bare);
    utassert(file::WriteFile(mdPath, StrL("# Hello\n\nplain **bold** and `code`.\n")));

    fz_document* doc = nullptr;
    int nPages = 0;
    int failed = 0;
    fz_var(doc);
    fz_var(nPages);
    fz_var(failed);
    fz_try(ctx) {
        fz_register_document_handlers(ctx);
        doc = fz_open_document(ctx, CStrTemp(mdPath));
        fz_layout_document(ctx, doc, 450, 600, 12);
        nPages = fz_count_pages(ctx, doc);
    }
    fz_always(ctx) {
        fz_drop_document(ctx, doc);
    }
    fz_catch(ctx) {
        failed = 1;
    }
    file::Delete(mdPath);
    file::Delete(bare);
    utassert(!failed);
    utassert(nPages > 0);
}
#endif

#if OS_LINUX || OS_DARWIN
static void PlatformSystemFontTest() {
    fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
    utassert(ctx);
#if OS_LINUX
    install_load_linux_font_funcs(ctx);
    fz_font* font = fz_load_system_font(ctx, "sans-serif", 0, 0, 0);
    utassert(font);
    fz_drop_font(ctx, font);
#else
    install_load_mac_font_funcs(ctx);
    fz_font* font = fz_load_system_font(ctx, "Helvetica", 0, 0, 0);
    utassert(font);
    utassert(fz_encode_character(ctx, font, 'A') > 0);
    fz_drop_font(ctx, font);
    font = fz_load_system_font(ctx, "sans-serif", 1, 1, 0);
    utassert(font);
    fz_drop_font(ctx, font);
    font = fz_load_system_font(ctx, "serif", 0, 1, 0);
    utassert(font);
    fz_drop_font(ctx, font);
    font = fz_load_system_font(ctx, "monospace", 1, 0, 0);
    utassert(font);
    fz_drop_font(ctx, font);
    OpenMarkdownWithSystemFonts(ctx);
#endif
    font = fz_load_system_font(ctx, "SumatraMissingFont-7FA26D", 0, 0, 1);
    utassert(!font);
    fz_drop_context(ctx);
}
#endif

#if OS_WIN || OS_LINUX || defined(__APPLE__)
static void SystemFontNamesTest() {
    StrVec names;
    GetInstalledFontNames(names);
    utassert(len(names) > 0);
    for (int i = 1; i < len(names); i++) {
        utassert(!StrLessNoCase(names[i], names[i - 1]));
        utassert(!str::EqI(names[i], names[i - 1]));
    }
}
#endif

#if OS_WIN
static void ParseCommandLineTest() {
    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -install -no-desktop-shortcut", i);
        utassert(i.install);
        utassert(i.noDesktopShortcut);
        utassert(0 == len(i.fileNames));
    }

    {
        Flags i;
        ParseFlags(GetPermArena(), L"SumatraPDF.exe -start-perf-log -log-perf-file c:\\tmp\\perf.txt foo.pdf", i);
        utassert(i.startPerfLog);
        utassert(str::Eq(i.perfLogFile, StrL("c:\\tmp\\perf.txt")));
        utassert(1 == len(i.fileNames));
    }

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

#endif

static void PageAspectViewTest() {
    DisplayMode mode = DisplayMode::Automatic;
    float zoom = kInvalidZoom;
    utassert(GetPageAspectView(RectF(0, 0, 800, 600), &mode, &zoom));
    utassert(mode == DisplayMode::SinglePage);
    utassert(zoom == kZoomFitPage);
    utassert(GetPageAspectView(RectF(0, 0, 600, 800), &mode, &zoom));
    utassert(mode == DisplayMode::Continuous);
    utassert(zoom == kZoomFitWidth);
    utassert(!GetPageAspectView(RectF(), &mode, &zoom));
}

static void AIChatModelEffort_UnitTests() {
    AntiGravityResetDiscoveredEfforts();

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
    for (int i = 0; i < len(models); i++) {
        utassert(!str::EndsWithI(models[i], StrL("-xhigh")));
    }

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
    }

    {
        int count = 0, defIdx = -1;
        SeqStrings items = AntiGravityOptionItemsForModel(StrL("gemini-4-neon"), &count, &defIdx);
        utassert(count == 4 && defIdx == 1);
        utassert(str::Eq(SeqStrByIndex(items, 3), StrL("XHigh")));
        utassert(AntiGravityNormalizeOptionForModel(StrL("gemini-4-neon"), (int)AntiGravityEffort::Max) ==
                 (int)AntiGravityEffort::XHigh);
        utassert(AntiGravityNormalizeOptionForModel(StrL("gemini-4-neon"), 3) == (int)AntiGravityEffort::XHigh);

        AntiGravityOptionItemsForModel(StrL("gemini-4-carbon"), &count, &defIdx);
        utassert(count == 3);
        utassert(AntiGravityNormalizeOptionForModel(StrL("gemini-4-carbon"), 3) == (int)AntiGravityEffort::High);

        AntiGravityOptionItemsForModel(StrL("gemini-pro-orchestrator"), &count, &defIdx);
        utassert(count == 0);
    }

    {
        TempStr cmd =
            AntiGravityBuildTranslateCmdLineTemp(StrL("agy"), StrL("gemini-pro-orchestrator-neon"), StrL("hello"));
        utassert(!str::Contains(cmd, StrL("--effort")));

        cmd = AntiGravityBuildTranslateCmdLineTemp(StrL("agy"), StrL("Gemini-4-neon-xhigh"), StrL("hello"));
        utassert(str::Contains(cmd, StrL("--model \"gemini-4-neon\"")));
        utassert(str::Contains(cmd, StrL("--effort xhigh")));

        cmd = AntiGravityBuildTranslateCmdLineTemp(StrL("agy"), StrL("gemini-3.8-flash-medium"), StrL("hello"));
        utassert(str::Contains(cmd, StrL("--model \"gemini-3.8-flash\"")));
        utassert(!str::Contains(cmd, StrL("--effort")));
    }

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

    {
        const void* tab1 = (const void*)0x1001;
        AIChatClearTabTracking(tab1);
        AIChatSetExplicitNewSession(tab1, 3, true);
        utassert(AIChatIsExplicitNewSession(tab1, 3));
        utassert(!AIChatShouldAutoSelectSession(tab1, 3, Str{}, false, 0));
        utassert(AIChatShouldAutoSelectSession(tab1, 0, Str{}, false, 0));

        u64 t1 = AIChatBumpTurnId(tab1, 3);
        utassert(!AIChatShouldDiscardTurnUpdate(tab1, 3, t1));
        u64 t2 = AIChatBumpTurnId(tab1, 3);
        utassert(AIChatShouldDiscardTurnUpdate(tab1, 3, t1));
        utassert(!AIChatShouldDiscardTurnUpdate(tab1, 3, t2));

        AIChatSetExplicitNewSession(tab1, 3, false);
        utassert(AIChatShouldAutoSelectSession(tab1, 3, Str{}, false, 0));
        AIChatClearTabTracking(tab1);
    }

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

        ClaudeCodeParseStreamLine(StrL("Error: authentication failed"), parsed);
        utassert(str::Eq(parsed.error, StrL("Error: authentication failed")));

        ClaudeCodeParseStreamLine(
            StrL("{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":true,\"result\":\"rate limited\"}"),
            parsed);
        utassert(str::Eq(parsed.error, StrL("rate limited")));
        utassert(parsed.flush && parsed.finish);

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

void SumatraPDF_UnitTests() {
    AIChatModelEffort_UnitTests();
    AIChatSessionAndAntiGravity_UnitTests();
    RestrictedUseConfigTest();
    ControlFrameActionTest();
    OpenDdeCmdTest();
    UpdateCheckDecisionTest();
    CachedObjects_UnitTests();
    CommandPaletteModel_UnitTests();
    ImageReader_UnitTests();
    utassert(RenderCache_UnitTestCookieUnlocked());
    utassert(RenderCache_UnitTestFullOfOneVisiblePage());
    utassert(RenderCache_UnitTestFullOfOldZoom());
#if OS_POSIX && !OS_WASM
    AIChatProcessTest();
#endif
#if OS_LINUX || OS_DARWIN
    PlatformSystemFontTest();
#endif
#if OS_WIN || OS_LINUX || defined(__APPLE__)
    SystemFontNamesTest();
#endif
    DocPropertiesTest();
    PageAspectViewTest();
    parseCommandsTest();
    colorTest();
    PngSizeTest();
    BenchRangeTest();
#if OS_WIN
    ParseCommandLineTest();
    ParseFileArgsTest();
#endif
    versioncheck_test();
    hexstrTest();
}
