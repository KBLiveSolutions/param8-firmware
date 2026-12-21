#pragma once
#include <Arduino.h>

extern uint8_t  latchSmoothLevel;
extern uint8_t  revertSmoothLevel;
extern bool     latchSmoothSync;
extern bool     revertSmoothSync;
extern uint8_t  latchSmoothSyncStep;
extern uint8_t  revertSmoothSyncStep;
extern uint32_t liveBpmCents;

#define SYNC_STEPS 8
extern const char* const syncStepLabels[];
extern const float       syncStepQuarters[];

struct RelSmoothOp {
    bool active = false;
    int  target[8] = {0};
    int  sent[8]   = {0};
    unsigned long startTime = 0;
    unsigned long totalMs   = 0;
};
extern RelSmoothOp relSmooth;
extern RelSmoothOp revertRelSmooth;

int  smoothLevelToMs(uint8_t level);
int  syncSmoothToMs(uint8_t step);
void formatSmoothLabel(uint8_t level, bool syncMode, uint8_t syncStep, char* buf, size_t len);
void startAbsoluteSmooth(uint8_t idx, int fromVal, int toVal, int smoothMs);
void checkSmoothProgress();
void onSmoothStateUpdatedFromEditor();
