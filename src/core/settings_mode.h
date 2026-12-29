#pragma once
#include <Arduino.h>

#define SS_STEPS 8
extern const unsigned long ssStepsSec[];
extern const char* const   ssStepLabels[];
extern uint8_t screensaverLevel;

void initSettingsMode();
void enterSettingsMode();
void drawSettingsPage();
void handleSettingsBrightness(int delta);
void handleSettingsScreensaver(int delta);
void handleSettingsLatchSmooth(int delta);
void handleSettingsRevertSmooth(int delta);
void handleSettingsEncoderSpeed(int delta);
void checkSettingsPending();
void markSettingsPendingSave();
void restoreSettingsFaders();
