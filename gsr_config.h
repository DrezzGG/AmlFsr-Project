#pragma once

enum GSRPreset {
    GSR_PRESET_ULTRA_QUALITY = 0,
    GSR_PRESET_QUALITY = 1,
    GSR_PRESET_BALANCED = 2,
    GSR_PRESET_PERFORMANCE = 3,
    GSR_PRESET_COUNT = 4
};

void InitializeGSRConfig();
bool SaveGSRConfig();
bool IsGSREnabled();
bool SetGSREnabled(bool enabled);
int GetGSRPreset();
bool SetGSRPreset(int preset);
int GetGSRScalePercent();
int GetGSREdgeSharpness();
bool SetGSREdgeSharpness(int percent);
int GetGSREdgeThreshold();
bool SetGSREdgeThreshold(int value);
