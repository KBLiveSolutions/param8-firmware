#include "../midi/midi.h"
#include "settings_mode.h"
#include "smooth.h"
#include "actions.h"
#include "controls.h"
#include "../view/display.h"
#include "../view/leds.h"
#include "../usb/serial_editor.h"
#include "jsonManager.h"

const unsigned long ssStepsSec[]  = {0, 60, 120, 300, 600, 1800, 3600, 7200};
const char* const   ssStepLabels[] = {"Off", "1 min", "2 min", "5 min", "10 min", "30 min", "1 h", "2 h"};

static const char* const speedLabels[6] = {"0.5x", "0.75x", "1x", "1.25x", "1.5x", "2x"};

uint8_t screensaverLevel = 3;

struct FaderSaveState {
    char paramName[20], title[20], buttonName[20], buttonText[20];
    int  value;
    bool disabled, dimmed, showingValue, valueOnly;
    bool isQuantized;
    uint8_t numQuantizedItems;
    bool buttonState;
};
static FaderSaveState settingsSaved[7];

static bool settingsPendingSave = false;
static bool pendingSmoothSave = false;
static unsigned long pendingSmoothSaveTime = 0;

void initSettingsMode() {
    unsigned long sec = screenSaverDelay / 1000UL;
    screensaverLevel = 0;
    for (int i = SS_STEPS - 1; i > 0; --i)
        if (sec >= ssStepsSec[i]) { screensaverLevel = i; break; }
}

void enterSettingsMode() {
    for (int i = 0; i < 7; ++i) {
        strncpy(settingsSaved[i].paramName,  faders[i]->paramName,  20);
        strncpy(settingsSaved[i].title,      faders[i]->title,      20);
        strncpy(settingsSaved[i].buttonName, faders[i]->buttonName, 20);
        strncpy(settingsSaved[i].buttonText, faders[i]->buttonText, 20);
        settingsSaved[i].value             = faders[i]->value;
        settingsSaved[i].buttonState       = faders[i]->buttonState;
        settingsSaved[i].disabled          = faders[i]->disabled;
        settingsSaved[i].dimmed            = faders[i]->dimmed;
        settingsSaved[i].showingValue      = faders[i]->showingValue;
        settingsSaved[i].valueOnly         = faders[i]->valueOnly;
        settingsSaved[i].isQuantized       = faders[i]->isQuantized;
        settingsSaved[i].numQuantizedItems = faders[i]->numQuantizedItems;
    }
    unsigned long sec = screenSaverDelay / 1000UL;
    screensaverLevel = 0;
    for (int i = SS_STEPS - 1; i > 0; --i) {
        if (sec >= ssStepsSec[i]) { screensaverLevel = i; break; }
    }
    settingsModeActive = true;
    setLed(1, true);
}

void drawSettingsPage() {
    display1.fillScreen(0);
    display2.fillScreen(0);
    const char* layoutName = (faderLayout == LAYOUT_DYNAMIC) ? "Dynamic" : "Compact";
    faders[0]->disabled   = false;
    faders[0]->dimmed     = false;
    faders[0]->valueOnly  = false;
    faders[0]->showingValue = false;
    faders[0]->setQuantized(3);
    faders[0]->setParamName("Brightness");
    faders[0]->value = brightnessLevel * 63;
    faders[0]->setButtonName(layoutName);
    faders[0]->draw();
    faders[1]->disabled   = false;
    faders[1]->dimmed     = false;
    faders[1]->valueOnly  = false;
    faders[1]->showingValue = false;
    faders[1]->setQuantized(SS_STEPS);
    faders[1]->setParamName("Screensaver");
    faders[1]->value = screensaverLevel * 18;
    faders[1]->setButtonName(ssStepLabels[screensaverLevel]);
    faders[1]->draw();
    faders[2]->disabled   = false;
    faders[2]->dimmed     = false;
    faders[2]->valueOnly  = false;
    faders[2]->showingValue = false;
    faders[2]->setParamName("Latch Smooth");
    faders[2]->setQuantized(latchSmoothSync ? SYNC_STEPS : 0);
    if (latchSmoothSync) {
        faders[2]->value = latchSmoothSyncStep * 127 / (SYNC_STEPS - 1);
        strncpy(faders[2]->title, syncStepLabels[latchSmoothSyncStep], 20);
        strncpy(faders[2]->buttonName, "Sync", 20);
        strncpy(faders[2]->buttonText, "Sync", 20);
    } else {
        faders[2]->value = latchSmoothLevel;
        formatSmoothLabel(latchSmoothLevel, false, 0, faders[2]->title, 20);
        strncpy(faders[2]->buttonName, "Time", 20);
        strncpy(faders[2]->buttonText, "Time", 20);
    }
    faders[2]->buttonState = latchSmoothSync;
    faders[2]->draw();
    faders[3]->disabled   = false;
    faders[3]->dimmed     = false;
    faders[3]->valueOnly  = false;
    faders[3]->showingValue = false;
    faders[3]->setParamName("Revert Smooth");
    faders[3]->setQuantized(revertSmoothSync ? SYNC_STEPS : 0);
    if (revertSmoothSync) {
        faders[3]->value = revertSmoothSyncStep * 127 / (SYNC_STEPS - 1);
        strncpy(faders[3]->title, syncStepLabels[revertSmoothSyncStep], 20);
        strncpy(faders[3]->buttonName, "Sync", 20);
        strncpy(faders[3]->buttonText, "Sync", 20);
    } else {
        faders[3]->value = revertSmoothLevel;
        formatSmoothLabel(revertSmoothLevel, false, 0, faders[3]->title, 20);
        strncpy(faders[3]->buttonName, "Time", 20);
        strncpy(faders[3]->buttonText, "Time", 20);
    }
    faders[3]->buttonState = revertSmoothSync;
    faders[3]->draw();
    faders[4]->disabled    = true;
    faders[4]->dimmed      = false;
    faders[4]->valueOnly   = false;
    faders[4]->showingValue = false;
    faders[4]->isQuantized = false;
    faders[4]->buttonState = !ledsDimOff;
    strncpy(faders[4]->buttonText, "LEDs", 20);
    strncpy(faders[4]->buttonName, "LEDs", 20);
    faders[4]->draw();
    faders[5]->disabled    = true;
    faders[5]->dimmed      = false;
    faders[5]->valueOnly   = false;
    faders[5]->showingValue = false;
    faders[5]->isQuantized = false;
    faders[5]->buttonState = deviceLocked;
    strncpy(faders[5]->buttonText, "Dev.Lock", 20);
    strncpy(faders[5]->buttonName, "Dev.Lock", 20);
    faders[5]->draw();
    faders[6]->disabled   = false;
    faders[6]->dimmed     = false;
    faders[6]->valueOnly  = false;
    faders[6]->showingValue = false;
    faders[6]->setQuantized(6);
    faders[6]->setParamName("Knob Speed");
    faders[6]->value = encoderSpeedIndex * 127 / 5;
    strncpy(faders[6]->buttonName, speedLabels[encoderSpeedIndex], 20);
    faders[6]->draw();
    flushDisplays();
}

void handleSettingsBrightness(int delta) {
    int newLevel = (int)brightnessLevel + (delta > 0 ? 1 : -1);
    brightnessLevel = (uint8_t)constrain(newLevel, 0, 2);
    setBrightness(brightnessLevel);
    faders[0]->value = brightnessLevel * 63;
    faders[0]->draw();
    flushDisplays();
    uint8_t pkt[5] = {0xF0, 0x6F, 0x1B, brightnessLevel, 0xF7};
    serialEditorSend(pkt, 5);
}

void handleSettingsScreensaver(int delta) {
    int newLevel = (int)screensaverLevel + (delta > 0 ? 1 : -1);
    screensaverLevel = (uint8_t)constrain(newLevel, 0, SS_STEPS - 1);
    screenSaverDelay = ssStepsSec[screensaverLevel] * 1000UL;
    faders[1]->value = screensaverLevel * 18;
    strncpy(faders[1]->buttonName, ssStepLabels[screensaverLevel], 20);
    strncpy(faders[1]->buttonText, ssStepLabels[screensaverLevel], 20);
    faders[1]->draw();
    flushDisplays();
    uint16_t sec = (uint16_t)ssStepsSec[screensaverLevel];
    uint8_t pkt[6] = {0xF0, 0x6F, 0x10, (uint8_t)((sec >> 7) & 0x7F), (uint8_t)(sec & 0x7F), 0xF7};
    serialEditorSend(pkt, 6);
}

void handleSettingsLatchSmooth(int delta) {
    if (latchSmoothSync) {
        int s = (int)latchSmoothSyncStep + (delta > 0 ? 1 : -1);
        latchSmoothSyncStep = (uint8_t)constrain(s, 0, SYNC_STEPS - 1);
        faders[2]->value = latchSmoothSyncStep * 127 / (SYNC_STEPS - 1);
        strncpy(faders[2]->title, syncStepLabels[latchSmoothSyncStep], 20);
    } else {
        latchSmoothLevel = (uint8_t)constrain((int)latchSmoothLevel + delta, 0, 127);
        faders[2]->value = latchSmoothLevel;
        formatSmoothLabel(latchSmoothLevel, false, 0, faders[2]->title, 20);
    }
    faders[2]->showingValue = true;
    controls.getEncoder(2).lastActivity = millis();
    faders[2]->draw();
    flushDisplays();
    json.getDoc()["latchSmooth"]         = (int)latchSmoothLevel;
    json.getDoc()["latchSmoothSync"]     = (bool)latchSmoothSync;
    json.getDoc()["latchSmoothSyncStep"] = (int)latchSmoothSyncStep;
    pendingSmoothSave = true;
    pendingSmoothSaveTime = millis();
    uint8_t pkt[7] = {0xF0, 0x6F, 0x24, latchSmoothLevel, (uint8_t)(latchSmoothSync ? 1 : 0), latchSmoothSyncStep, 0xF7};
    serialEditorSend(pkt, 7);
}

void handleSettingsRevertSmooth(int delta) {
    if (revertSmoothSync) {
        int s = (int)revertSmoothSyncStep + (delta > 0 ? 1 : -1);
        revertSmoothSyncStep = (uint8_t)constrain(s, 0, SYNC_STEPS - 1);
        faders[3]->value = revertSmoothSyncStep * 127 / (SYNC_STEPS - 1);
        strncpy(faders[3]->title, syncStepLabels[revertSmoothSyncStep], 20);
    } else {
        revertSmoothLevel = (uint8_t)constrain((int)revertSmoothLevel + delta, 0, 127);
        faders[3]->value = revertSmoothLevel;
        formatSmoothLabel(revertSmoothLevel, false, 0, faders[3]->title, 20);
    }
    faders[3]->showingValue = true;
    controls.getEncoder(3).lastActivity = millis();
    faders[3]->draw();
    flushDisplays();
    json.getDoc()["revertSmooth"]         = (int)revertSmoothLevel;
    json.getDoc()["revertSmoothSync"]     = (bool)revertSmoothSync;
    json.getDoc()["revertSmoothSyncStep"] = (int)revertSmoothSyncStep;
    pendingSmoothSave = true;
    pendingSmoothSaveTime = millis();
    uint8_t pkt[7] = {0xF0, 0x6F, 0x25, revertSmoothLevel, (uint8_t)(revertSmoothSync ? 1 : 0), revertSmoothSyncStep, 0xF7};
    serialEditorSend(pkt, 7);
}

void handleSettingsEncoderSpeed(int delta) {
    int newIdx = (int)encoderSpeedIndex + (delta > 0 ? 1 : -1);
    encoderSpeedIndex = (uint8_t)constrain(newIdx, 0, 5);
    faders[6]->value = encoderSpeedIndex * 127 / 5;
    strncpy(faders[6]->buttonName, speedLabels[encoderSpeedIndex], 20);
    strncpy(faders[6]->buttonText, speedLabels[encoderSpeedIndex], 20);
    faders[6]->draw();
    flushDisplays();
    json.getDoc()["encoderSpeed"] = (int)encoderSpeedIndex;
    settingsPendingSave = true;
    uint8_t pkt[5] = {0xF0, 0x6F, 0x2E, encoderSpeedIndex, 0xF7};
    serialEditorSend(pkt, 5);
}

void checkSettingsPending() {
    if (pendingSmoothSave && millis() - pendingSmoothSaveTime >= 500) {
        pendingSmoothSave = false;
        json.save();
    }
    if (settingsPendingSave) {
        settingsPendingSave = false;
        json.save();
    }
}

void markSettingsPendingSave() {
    settingsPendingSave = true;
}

void restoreSettingsFaders() {
    for (int i = 0; i < 7; ++i) {
        strncpy(faders[i]->paramName,  settingsSaved[i].paramName,  20);
        strncpy(faders[i]->title,      settingsSaved[i].title,      20);
        strncpy(faders[i]->buttonName, settingsSaved[i].buttonName, 20);
        strncpy(faders[i]->buttonText, settingsSaved[i].buttonText, 20);
        faders[i]->value             = settingsSaved[i].value;
        faders[i]->buttonState       = settingsSaved[i].buttonState;
        faders[i]->disabled          = settingsSaved[i].disabled;
        faders[i]->dimmed            = settingsSaved[i].dimmed;
        faders[i]->showingValue      = settingsSaved[i].showingValue;
        faders[i]->valueOnly         = settingsSaved[i].valueOnly;
        faders[i]->isQuantized       = settingsSaved[i].isQuantized;
        faders[i]->numQuantizedItems = settingsSaved[i].numQuantizedItems;
    }
}
