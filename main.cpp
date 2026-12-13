#include <cstdio>
#include <mod/amlmod.h>
#include <mod/logger.h>
#include <isautils.h>
#include "renderer_config.h"
#include "gsr_config.h"

void InstallEGLCreateContextHook();
void BeginDiagnosticSession();

BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.gtasa.utils, 1.6)
END_DEPLIST()

MYMOD(
    net.drezz.amlgsr,
    GSR1 Setting,
    0.2.0,
    Drezz
)

static ISAUtils* g_saUtils = NULL;
static const char* AUTHOR_OPTIONS[] = { "Drezz" };
static const char* ENABLE_OPTIONS[] = { "Disabled", "Enabled" };
static const char* PRESET_OPTIONS[] = {
    "Ultra Quality - 85%", "Quality - 75%", "Balanced - 67%", "Performance - 50%"
};
static const int SHARPNESS_VALUES[] = {100, 125, 150, 175, 200};
static const char* SHARPNESS_OPTIONS[] = {
    "1.00 (Soft)", "1.25", "1.50", "1.75", "2.00 (Default)"
};
static const int THRESHOLD_VALUES[] = {2, 4, 6, 8, 12, 16};
static const char* THRESHOLD_OPTIONS[] = {
    "2/255", "4/255", "6/255", "8/255 (Default)", "12/255", "16/255"
};

static void SaveSetting(const char* name) {
    if (SaveGSRConfig()) logger->Info("[AML GSR] %s saved", name);
    else logger->Error("[AML GSR] Failed to save %s", name);
}
static void OnEnabledChanged(int, int value, void*) {
    SetGSREnabled(value != 0); SaveSetting("GSR enabled");
}
static void OnPresetChanged(int, int value, void*) {
    if (SetGSRPreset(value)) SaveSetting("GSR preset");
}
static void OnSharpnessChanged(int, int value, void*) {
    if (value >= 0 && value < 5 && SetGSREdgeSharpness(SHARPNESS_VALUES[value]))
        SaveSetting("GSR edge sharpness");
}
static void OnThresholdChanged(int, int value, void*) {
    if (value >= 0 && value < 6 && SetGSREdgeThreshold(THRESHOLD_VALUES[value]))
        SaveSetting("GSR edge threshold");
}
static int FindIndex(const int* values, int count, int current) {
    int best = 0, distance = 9999;
    for (int i=0; i<count; ++i) {
        int d = current - values[i]; if (d < 0) d = -d;
        if (d < distance) { distance = d; best = i; }
    }
    return best;
}
static void RegisterSettings() {
    g_saUtils = (ISAUtils*)GetInterface("SAUtils");
    if (!g_saUtils) {
        logger->Error("[AML GSR] SAUtils unavailable; GSR Setting tab not registered");
        return;
    }
    eTypeOfSettings tab = g_saUtils->AddSettingsTab("GSR Setting");
    g_saUtils->AddClickableItem(tab, "Author", 0, 0, 0, AUTHOR_OPTIONS, NULL);
    g_saUtils->AddClickableItem(tab, "GSR Enabled", IsGSREnabled() ? 1 : 0,
        0, 1, ENABLE_OPTIONS, OnEnabledChanged);
    g_saUtils->AddClickableItem(tab, "GSR Preset", GetGSRPreset(),
        0, GSR_PRESET_COUNT-1, PRESET_OPTIONS, OnPresetChanged);
    g_saUtils->AddClickableItem(tab, "Edge Sharpness",
        FindIndex(SHARPNESS_VALUES, 5, GetGSREdgeSharpness()), 0, 4,
        SHARPNESS_OPTIONS, OnSharpnessChanged);
    g_saUtils->AddClickableItem(tab, "Edge Threshold",
        FindIndex(THRESHOLD_VALUES, 6, GetGSREdgeThreshold()), 0, 5,
        THRESHOLD_OPTIONS, OnThresholdChanged);
    logger->Info("[AML GSR] GSR Setting tab registered; settings auto-save");
}
ON_MOD_LOAD() {
    logger->SetTag("AML GSR");
    logger->Info("[AML GSR] Plugin loaded; GSR Setting tab is separate from GTA Display settings.");
    InitializeRendererConfig();
    InitializeGSRConfig();
    BeginDiagnosticSession();
    WriteRendererDiagnostic("MOD_LOAD", NULL, NULL, NULL, false, false);
    RegisterSettings();
    InstallEGLCreateContextHook();
}
