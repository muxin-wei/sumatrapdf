/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

enum class AntiGravityEffort {
    Low = 0,
    Medium = 1,
    High = 2,
    XHigh = 3,
    Max = 4,
};

constexpr int kAntiGravityEffortCount = 5;

constexpr u32 kEffortLow = 1u << 0;
constexpr u32 kEffortMedium = 1u << 1;
constexpr u32 kEffortHigh = 1u << 2;
constexpr u32 kEffortXHigh = 1u << 3;
constexpr u32 kEffortMax = 1u << 4;

struct AIChatParsedLine {
    Str sessionId;
    Str text;
    Str tool;
    Str error;
    bool flush = false;
    bool finish = false;
};

enum class AIChatJsKind {
    Text,
    Tool,
    Error,
    Flush,
};

TempStr AIChatJsEscapeTemp(Str s);
TempStr AIChatFormatJsUpdateTemp(AIChatJsKind kind, Str text);
void AIChatRecordJsUpdate(str::Builder& chatLog, AIChatJsKind kind, Str text);
TempStr AIChatJsonStrTemp(Str json, Str key);

Str StripModelEffortSuffix(Str model, Str* suffixOut = nullptr);
void AntiGravityResetDiscoveredEfforts();
bool AntiGravityParseModelsOutput(Str output, StrVec& models);
u32 AntiGravitySupportedEffortMask(Str model);
void AntiGravityResolveCmdModelAndEffort(Str rawModel, Str requestedEffort, Str& outModel, Str& outEffort);
SeqStrings AntiGravityOptionItemsForModel(Str model, int* countOut, int* defaultOut);
int AntiGravityNormalizeOptionForModel(Str model, int canonicalOption);
int AntiGravityCanonicalToOptionIndex(Str model, int canonicalOption);
int AntiGravityOptionIndexToCanonical(Str model, int optionIdx);
Str AntiGravityEffortArg(int canonicalOption);
TempStr AntiGravityBuildCmdLineTemp(Str exePath, Str rawModel, Str requestedEffort, Str sessionId, Str filePath,
                                    Str dir, Str userPrompt, bool autoApprove);
TempStr AntiGravityBuildTranslateCmdLineTemp(Str exePath, Str rawModel, Str prompt);

void AntiGravityParseStreamLine(Str line, AIChatParsedLine& out);
void ClaudeCodeParseStreamLine(Str line, AIChatParsedLine& out);

void AIChatSetExplicitNewSession(const void* tab, int providerId, bool isExplicit);
bool AIChatIsExplicitNewSession(const void* tab, int providerId);
u64 AIChatBumpTurnId(const void* tab, int providerId);
u64 AIChatCurrentTurnId(const void* tab, int providerId);
void AIChatClearTabTracking(const void* tab);
bool AIChatShouldAutoSelectSession(const void* tab, int providerId, Str sessionId, bool hasProcess, int chatLogLen);
bool AIChatShouldDiscardTurnUpdate(const void* tab, int providerId, u64 updateTurnId);
