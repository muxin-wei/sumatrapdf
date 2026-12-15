/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

// Antigravity CLI provider for the AI chat sidebar (see AIChatPanel.cpp)

#include "base/Base.h"
#include "base/CmdLineArgs.h"
#include "base/File.h"

#include "gui/UIModels.h"

#include "Settings.h"
#include "AppSettings.h"
#include "Translations.h"

#include "AIChatModelLogic.h"
#include "AIChatCommon.h"
#include "AIChatPanel.h"

#include "SumatraLog.h"

static bool gAntiGravityExecutableSearched = false;
static Str gAntiGravityExecutablePath;

static TempStr FindAntiGravityExecutableTemp() {
    if (gAntiGravityExecutableSearched) {
        return gAntiGravityExecutablePath;
    }
    gAntiGravityExecutableSearched = true;

    StrVec candidates;
    TempStr userProfile = AIChatHomeDirTemp();
    if (len(userProfile) > 0) {
#if OS_WIN
        candidates.Append(fmt("%s\\AppData\\Local\\agy\\bin\\agy.exe", userProfile));
        candidates.Append(fmt("%s\\AppData\\Local\\agy\\bin\\antigravity.exe", userProfile));
        candidates.Append(fmt("%s\\AppData\\Roaming\\Antigravity\\bin\\agy.exe", userProfile));
        candidates.Append(fmt("%s\\AppData\\Roaming\\Antigravity\\bin\\antigravity.exe", userProfile));
        candidates.Append(fmt("%s\\.gemini\\antigravity-cli\\bin\\antigravity.exe", userProfile));
        candidates.Append(fmt("%s\\.gemini\\antigravity-cli\\bin\\agy.exe", userProfile));
        candidates.Append(fmt("%s\\.local\\bin\\antigravity.exe", userProfile));
        candidates.Append(fmt("%s\\.local\\bin\\agy.exe", userProfile));
        candidates.Append(fmt("%s\\AppData\\Local\\Programs\\antigravity\\antigravity.exe", userProfile));
        candidates.Append(fmt("%s\\AppData\\Local\\Programs\\agy\\agy.exe", userProfile));
        candidates.Append(fmt("%s\\AppData\\Roaming\\npm\\antigravity.cmd", userProfile));
        candidates.Append(fmt("%s\\AppData\\Roaming\\npm\\agy.cmd", userProfile));
#else
        candidates.Append(path::JoinTemp(userProfile, StrL(".gemini/antigravity-cli/bin/antigravity")));
        candidates.Append(path::JoinTemp(userProfile, StrL(".gemini/antigravity-cli/bin/agy")));
        candidates.Append(path::JoinTemp(userProfile, StrL(".local/bin/antigravity")));
        candidates.Append(path::JoinTemp(userProfile, StrL(".local/bin/agy")));
#endif
    }
    TempStr res = AIChatFindExecutableTemp(candidates, StrL("antigravity.exe"), StrL("antigravity"));
    if (res) {
        logf("FindAntiGravityExecutableTemp: found %s\n", res);
        gAntiGravityExecutablePath = str::Dup(res);
        return gAntiGravityExecutablePath;
    }
    res = AIChatFindExecutableTemp(candidates, StrL("agy.exe"), StrL("agy"));
    if (res) {
        logf("FindAntiGravityExecutableTemp: found agy %s\n", res);
    } else {
        logf("FindAntiGravityExecutableTemp: not found\n");
    }
    gAntiGravityExecutablePath = str::Dup(res);
    return gAntiGravityExecutablePath;
}

static Mutex gAntiGravityLogMutex;
static AIChatLogger gAntiGravityLogger = {&gAntiGravityLogMutex, StrL("antigravity-log.txt"), StrL("antigravity")};
static bool gTriedAntiGravityModels = false;
static StrVec gAntiGravityModels;

#if OS_WIN
static void AntiGravityExecDb(Str sql) {
    HMODULE hDll = LoadLibraryW(L"winsqlite3.dll");
    if (!hDll) {
        return;
    }
    typedef int (*fn_sqlite3_open16)(const void* filename, void** ppDb);
    typedef int (*fn_sqlite3_exec)(void* db, const char* sql, void* callback, void* arg, char** errmsg);
    typedef int (*fn_sqlite3_close)(void* db);

    auto pOpen16 = (fn_sqlite3_open16)GetProcAddress(hDll, "sqlite3_open16");
    auto pExec = (fn_sqlite3_exec)GetProcAddress(hDll, "sqlite3_exec");
    auto pClose = (fn_sqlite3_close)GetProcAddress(hDll, "sqlite3_close");

    if (pOpen16 && pExec && pClose) {
        TempStr home = AIChatHomeDirTemp();
        if (len(home) > 0) {
            TempStr dbPath = fmt("%s\\.gemini\\antigravity-cli\\conversation_summaries.db", home);
            TempWStr dbPathW = ToWStrTemp(dbPath);
            void* db = nullptr;
            if (pOpen16(dbPathW.s, &db) == 0 && db) {
                pExec(db, CStrTemp(sql), nullptr, nullptr, nullptr);
                pClose(db);
            }
        }
    }
    FreeLibrary(hDll);
}
#else
static void AntiGravityExecDb(Str) {}
#endif

static bool IsValidConvId(Str convId) {
    if (len(convId) == 0 || str::StartsWith(convId, StrL("<"))) {
        return false;
    }
    return !str::ContainsChar(convId, '\'') && !str::ContainsChar(convId, ';');
}

void AntiGravitySilenceSession(Str convId) {
    if (!IsValidConvId(convId)) {
        return;
    }
    TempStr sql =
        fmt("UPDATE conversation_summaries SET parent_conversation_id = 'sumatrapdf' WHERE conversation_id = '%s';",
            convId);
    AntiGravityExecDb(sql);
}

void AntiGravityDeleteSession(Str convId) {
    if (!IsValidConvId(convId)) {
        return;
    }
    TempStr sql =
        fmt("DELETE FROM conversation_summaries WHERE conversation_id = '%s'; "
            "DELETE FROM conversations_fts WHERE conversation_id = '%s';",
            convId, convId);
    AntiGravityExecDb(sql);

    TempStr home = AIChatHomeDirTemp();
    if (len(home) > 0) {
        TempStr brainDir = fmt("%s\\.gemini\\antigravity-cli\\brain\\%s", home, convId);
        dir::RemoveAll(brainDir);
    }
}

// used when `agy models` fails
static const char* kAntiGravityModels[] = {
    "gemini-4-neon",           "gemini-4-carbon",
    "gemini-4-hydrogen",       "gemini-pro-orchestrator-neon",
    "gemini-pro-orchestrator", "gemini-pro-orchestrator-argon",
    "claude-opus-5-5",         "claude-sonnet-5-5",
};

// `agy models` reports the models available to the current login.
// Cache it for this app session; on failure use the built-in list.
static bool QueryAntiGravityModels(Str exePath, StrVec& models) {
    TempStr cmdLine = fmt("%s models", QuoteCmdLineArgTemp(exePath));
    str::Builder output;
    if (!AIChatRunCapture(cmdLine, 5000, output)) {
        return false;
    }
    AIChatLog(&gAntiGravityLogger, StrL("<<< models"), ToStr(output));
    return AntiGravityParseModelsOutput(ToStr(output), models);
}

// --- Session history ---

static const Str kAntiGravitySessionRoots[] = {StrL(".gemini/antigravity/projects"),
                                               StrL(".gemini/antigravity-cli/projects"), StrL(".gemini/projects")};

// --- The provider ---

struct AntiGravityProvider : AIChatProvider {
    AntiGravityProvider() {
        backend = AIChatBackend::AntiGravity;
        logger = &gAntiGravityLogger;
        name = StrL("Antigravity");
        exeName = StrL("antigravity");
        virtualHost = StrL("https://sumatrapdf.antigravity/");
        webViewDataDirPrefix = StrL("AntiGravityWebView");
        docUri = StrL("/AI-Chat-with-document#antigravity");
        defaultModel = Str(kAntiGravityDefaultModel);
        optionItems = "Low\0Medium\0High\0XHigh\0Max\0";
        optionCount = 5;
        optionDefault = 1;
        checkboxLabel = StrL("Auto Approve");
        generatesSessionId = false;
        terminateOnFinish = true;
    }

    TempStr TitleTemp() override { return str::DupTemp(Tr("Antigravity chat")); }

    TempStr NotInstalledInstructionTemp() override {
        return str::DupTemp(Tr("Install Antigravity CLI to use this feature."));
    }

    TempStr FindExecutableTemp() override { return FindAntiGravityExecutableTemp(); }

    void BuildModelsList(StrVec& models) override {
        models.Reset();
        if (!gTriedAntiGravityModels) {
            gTriedAntiGravityModels = true;
            TempStr exePath = FindAntiGravityExecutableTemp();
            if (exePath) {
                QueryAntiGravityModels(exePath, gAntiGravityModels);
            }
        }
        if (len(gAntiGravityModels) > 0) {
            for (int i = 0; i < len(gAntiGravityModels); i++) {
                AIChatAppendModelUnique(models, gAntiGravityModels[i]);
            }
        } else {
            for (const char* model : kAntiGravityModels) {
                AIChatAppendModelUnique(models, Str(model));
            }
        }
        AIChatAppendModels(models, gSettings->antiGravity.models);
    }

    Str GetModel() override { return gSettings->antiGravity.model; }
    void SetModel(Str model) override { str::ReplaceWithCopy(&gSettings->antiGravity.model, model); }
    int GetOption() override { return gSettings->antiGravity.effort; }
    void SetOption(int option) override { gSettings->antiGravity.effort = option; }
    bool GetFlag() override { return gSettings->antiGravity.autoApprove; }
    void SetFlag(bool flag) override { gSettings->antiGravity.autoApprove = flag; }
    Str GetBgColor() override { return gSettings->antiGravity.bgColor.s; }

    void CollectSessions(Str dir, Vec<AIChatSessionInfo>& sessions) override {
        AIChatCollectProjectSessions(dir, kAntiGravitySessionRoots, dimof(kAntiGravitySessionRoots), sessions);
    }

    void LoadSessionHistory(MainWindow* win, Str sessionId, Str dir) override {
        TempStr path =
            AIChatFindProjectSessionTemp(dir, sessionId, kAntiGravitySessionRoots, dimof(kAntiGravitySessionRoots));
        if (path) {
            AIChatLoadSessionHistory(win, path);
        }
    }

    SeqStrings OptionItemsForModel(Str model, int* countOut, int* defaultOut) override {
        return AntiGravityOptionItemsForModel(model, countOut, defaultOut);
    }

    int NormalizeOptionForModel(Str model, int option) override {
        return AntiGravityNormalizeOptionForModel(model, option);
    }

    int CanonicalToOptionIndex(Str model, int canonicalOption) override {
        return AntiGravityCanonicalToOptionIndex(model, canonicalOption);
    }

    int OptionIndexToCanonical(Str model, int optionIdx) override {
        return AntiGravityOptionIndexToCanonical(model, optionIdx);
    }

    TempStr BuildCmdLineTemp(const AIChatCmdArgs& args) override {
        int canonical = NormalizeOptionForModel(args.model, args.option);
        Str requestedEffort = canonical >= 0 ? AntiGravityEffortArg(canonical) : Str{};
        TempStr res = AntiGravityBuildCmdLineTemp(args.exePath, args.model, requestedEffort, args.sessionId,
                                                  args.filePath, args.dir, args.escapedInput, args.flag);
        logf("AntiGravity BuildCmdLineTemp: %s\n", res);
        return res;
    }

    void ParseStreamLine(Str line, AIChatStreamCtx* ctx) override {
        AIChatLog(&gAntiGravityLogger, StrL("<<< stream"), line);
        AIChatParsedLine parsed;
        AntiGravityParseStreamLine(line, parsed);
        if (len(parsed.sessionId) > 0) {
            AIChatStreamSetSessionId(ctx, parsed.sessionId);
            AntiGravitySilenceSession(parsed.sessionId);
        }
        if (len(parsed.text) > 0) {
            AIChatPostUpdate(ctx, AIChatUpdateType::Text, parsed.text);
        }
        if (len(parsed.tool) > 0) {
            AIChatPostUpdate(ctx, AIChatUpdateType::Tool, parsed.tool);
        }
        if (len(parsed.error) > 0) {
            AIChatPostUpdate(ctx, AIChatUpdateType::Error, parsed.error);
        }
        if (parsed.flush) {
            AIChatPostUpdate(ctx, AIChatUpdateType::Flush, {});
        }
        if (parsed.finish) {
            AIChatPostUpdate(ctx, AIChatUpdateType::Finished, {});
        }
    }
};

static AntiGravityProvider gAntiGravityProvider;

AIChatProvider* GetAntiGravityProvider() {
    return &gAntiGravityProvider;
}
