#include "gsr_config.h"
#include "renderer_config.h"
#include <mod/amlmod.h>
#include <mod/logger.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

static bool g_enabled = false;
static int g_preset = GSR_PRESET_QUALITY;
static int g_sharpness = 200;
static int g_threshold = 8;
static bool g_initialized = false;
static const int kScales[GSR_PRESET_COUNT] = {85, 75, 67, 50};

static bool ConfigPath(char* path, unsigned int size) {
    return GetRendererFilePath("Configs/net.drezzamlgsr.ini", path, size);
}
void InitializeGSRConfig() {
    if (g_initialized) return;
    g_initialized = true;
    char path[1200] = {};
    if (!ConfigPath(path, sizeof(path))) {
        if (logger) logger->Error("[AML GSR] Cannot resolve GSR config path");
        return;
    }
    FILE* f = fopen(path, "r");
    if (!f) {
        f = fopen(path, "w");
        if (!f) {
            if (logger) logger->Error("[AML GSR] Cannot create config: %s", path);
            return;
        }
        fprintf(f, "; Author: Drezz\n; Engine: Qualcomm Snapdragon Game Super Resolution 1\n"
                   "[GSR]\nEnabled=0\nPreset=1\nEdgeSharpness=200\nEdgeThreshold=8\n");
        fclose(f);
        return;
    }
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char key[64] = {}, value[64] = {};
        if (sscanf(line, " %63[^=]=%63s", key, value) != 2) continue;
        if (!strcmp(key, "Enabled")) g_enabled = atoi(value) != 0;
        else if (!strcmp(key, "Preset")) {
            int v = atoi(value); if (v >= 0 && v < GSR_PRESET_COUNT) g_preset = v;
        } else if (!strcmp(key, "EdgeSharpness")) {
            int v = atoi(value); if (v >= 100 && v <= 200) g_sharpness = v;
        } else if (!strcmp(key, "EdgeThreshold")) {
            int v = atoi(value); if (v >= 2 && v <= 16) g_threshold = v;
        }
    }
    fclose(f);
    if (logger) logger->Info("[AML GSR] Config loaded: enabled=%d preset=%d scale=%d sharpness=%d threshold=%d",
        g_enabled, g_preset, GetGSRScalePercent(), g_sharpness, g_threshold);
}
bool SaveGSRConfig() {
    char path[1200] = {}, temp[1240] = {};
    if (!ConfigPath(path, sizeof(path))) return false;
    if (snprintf(temp, sizeof(temp), "%s.tmp", path) <= 0) return false;
    FILE* f = fopen(temp, "w");
    if (!f) return false;
    fprintf(f, "; Author: Drezz\n; Engine: Qualcomm Snapdragon Game Super Resolution 1\n"
               "[GSR]\nEnabled=%d\nPreset=%d\nEdgeSharpness=%d\nEdgeThreshold=%d\n",
        g_enabled ? 1 : 0, g_preset, g_sharpness, g_threshold);
    bool ok = fflush(f) == 0;
    if (fclose(f) != 0) ok = false;
    if (!ok || rename(temp, path) != 0) { unlink(temp); return false; }
    if (logger) logger->Info("[AML GSR] Settings saved");
    return true;
}
bool IsGSREnabled() { return g_enabled; }
bool SetGSREnabled(bool v) { g_enabled = v; return true; }
int GetGSRPreset() { return g_preset; }
bool SetGSRPreset(int v) { if (v < 0 || v >= GSR_PRESET_COUNT) return false; g_preset = v; return true; }
int GetGSRScalePercent() { return kScales[g_preset]; }
int GetGSREdgeSharpness() { return g_sharpness; }
bool SetGSREdgeSharpness(int v) { if (v < 100 || v > 200) return false; g_sharpness = v; return true; }
int GetGSREdgeThreshold() { return g_threshold; }
bool SetGSREdgeThreshold(int v) { if (v < 2 || v > 16) return false; g_threshold = v; return true; }
