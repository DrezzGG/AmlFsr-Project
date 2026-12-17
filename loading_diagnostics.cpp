#include "loading_diagnostics.h"
#include "renderer_config.h"
#include <mod/amlmod.h>
#include <mod/logger.h>
#include <aml-psdk/game_sa/Events.h>
#include <stdint.h>
#include <time.h>
#include <stdio.h>
static volatile int g_gameLoadingComplete = 0;
static bool g_profileActive = false;
static uint64_t g_loadStartNs = 0, g_stageStartNs = 0, g_streamStartNs = 0;
static uint64_t g_stageMs[3] = {}, g_streamTotalNs = 0, g_streamMaxNs = 0;
static unsigned int g_streamCalls = 0;
static uint64_t LoadingNowNs() { struct timespec ts = {}; if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0; return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec; }
static uint64_t LoadingToMs(uint64_t ns) { return ns / 1000000ULL; }
bool IsGameLoadingComplete() { return __atomic_load_n(&g_gameLoadingComplete, __ATOMIC_ACQUIRE) != 0; }
static void ResetLoadingProfile(const char* mode) { __atomic_store_n(&g_gameLoadingComplete, 0, __ATOMIC_RELEASE); g_profileActive = true; g_loadStartNs = LoadingNowNs(); g_stageStartNs = g_loadStartNs; g_streamStartNs = 0; g_stageMs[0] = g_stageMs[1] = g_stageMs[2] = 0; g_streamTotalNs = g_streamMaxNs = 0; g_streamCalls = 0; if (logger) logger->Info("[AML FSR LOAD] %s started", mode); }
static void AppendLoadingResult(const char* mode, bool wrongVersion) { const uint64_t totalMs = LoadingToMs(LoadingNowNs() - g_loadStartNs); char path[1200] = {}; if (GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path))) { FILE* file = fopen(path, "a"); if (file) { fprintf(file, "\n[Native GTA Loading Profiler - FastLoading32 event pattern]\n"); fprintf(file, "Mode: %s\n", mode); fprintf(file, "Total loading callback duration: %llu ms\n", (unsigned long long)totalMs); fprintf(file, "Init stage 1: %llu ms\n", (unsigned long long)g_stageMs[0]); fprintf(file, "Init stage 2: %llu ms\n", (unsigned long long)g_stageMs[1]); fprintf(file, "Init stage 3: %llu ms\n", (unsigned long long)g_stageMs[2]); fprintf(file, "Streaming calls: %u\n", g_streamCalls); fprintf(file, "Streaming total: %llu ms\n", (unsigned long long)LoadingToMs(g_streamTotalNs)); fprintf(file, "Streaming max: %llu ms\n", (unsigned long long)LoadingToMs(g_streamMaxNs)); fprintf(file, "Wrong version: %s\n", wrongVersion ? "YES" : "NO"); fprintf(file, "FSR shader initialization allowed after this event: YES\n"); fflush(file); fclose(file); } } if (logger) logger->Info("[AML FSR LOAD] %s complete: %llu ms; stage1=%llu stage2=%llu stage3=%llu streaming=%llu ms/%u calls", mode, (unsigned long long)totalMs, (unsigned long long)g_stageMs[0], (unsigned long long)g_stageMs[1], (unsigned long long)g_stageMs[2], (unsigned long long)LoadingToMs(g_streamTotalNs), g_streamCalls); g_profileActive = false; __atomic_store_n(&g_gameLoadingComplete, 1, __ATOMIC_RELEASE); }
static void Stage1Before() { ResetLoadingProfile("NEW GAME"); g_stageStartNs = LoadingNowNs(); }
static void Stage1After() { g_stageMs[0] = LoadingToMs(LoadingNowNs() - g_stageStartNs); }
static void Stage2Before() { g_stageStartNs = LoadingNowNs(); }
static void Stage2After() { g_stageMs[1] = LoadingToMs(LoadingNowNs() - g_stageStartNs); }
static void Stage3Before() { g_stageStartNs = LoadingNowNs(); }
static void Stage3After() { g_stageMs[2] = LoadingToMs(LoadingNowNs() - g_stageStartNs); AppendLoadingResult("NEW GAME", false); }
static void LoadBefore(bool& wrongVersion) { (void)wrongVersion; ResetLoadingProfile("LOAD GAME"); }
static void LoadAfter(bool& wrongVersion) { AppendLoadingResult("LOAD GAME", wrongVersion); }
static void StreamingBefore() { if (g_profileActive) g_streamStartNs = LoadingNowNs(); }
static void StreamingAfter() { if (!g_profileActive || !g_streamStartNs) return; const uint64_t elapsed = LoadingNowNs() - g_streamStartNs; g_streamTotalNs += elapsed; if (elapsed > g_streamMaxNs) g_streamMaxNs = elapsed; ++g_streamCalls; g_streamStartNs = 0; }
void InstallLoadingDiagnostics() { __atomic_store_n(&g_gameLoadingComplete, 0, __ATOMIC_RELEASE); Events::initGameStage1Event.before += Stage1Before; Events::initGameStage1Event.after += Stage1After; Events::initGameStage2Event.before += Stage2Before; Events::initGameStage2Event.after += Stage2After; Events::initGameStage3Event.before += Stage3Before; Events::initGameStage3Event.after += Stage3After; Events::loadGameEvent.before += LoadBefore; Events::loadGameEvent.after += LoadAfter; Events::streamingUpdateEvent.before += StreamingBefore; Events::streamingUpdateEvent.after += StreamingAfter; if (logger) logger->Info("[AML FSR LOAD] Stage profiler installed; FSR waits for New Game/Load Game completion"); }
