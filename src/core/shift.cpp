#include "../midi/midi.h"
#include "shift.h"
#include "actions.h"
#include "settings_mode.h"
#include "latch.h"
#include "smooth.h"
#include "controls.h"
#include "jsonManager.h"
#include "../view/display.h"
#include "../view/leds.h"

#define SHIFT_HOLD_MS    300
#define SHIFT_DTAP_MS    400
#define SHIFT_DTHOLD_MS  500

uint8_t presetTable = 0;
bool    presetJustSelected = false;

enum ShiftState : uint8_t { SHIFT_IDLE, SHIFT_DOWN1, SHIFT_HOLD, SHIFT_UP1, SHIFT_DOWN2 };
static ShiftState    shiftState     = SHIFT_IDLE;
static unsigned long shiftStateTime = 0;

void drawPresetPage()
{
    display1.fillScreen(0);
    display2.fillScreen(0);
    for (int i = 0; i < 8; ++i) {
        char l1[20], l2[20] = {0};
        if (i == 6)      { strcpy(l1, "Global"); strcpy(l2, "Mode"); }
        else if (i == 7) { strcpy(l1, "Device"); strcpy(l2, "Mode"); }
        else {
            uint8_t presetIdx = presetTable * 6 + i;
            snprintf(l1, sizeof(l1), "Preset %d", presetIdx + 1);
            const char* pname = controls.getPresetName(presetIdx);
            if (pname[0] != '\0') strncpy(l2, pname, sizeof(l2) - 1);
        }
        bool isActive;
        if (i == 6) isActive = (controls.getPreset() == 24);
        else if (i == 7) isActive = (controls.getPreset() == 25);
        else isActive = ((presetTable * 6 + i) == controls.getPreset());
        faders[i]->drawPresetButton(l1, l2, isActive);
    }
    flushDisplays();
}

static void startFirstPress(unsigned long now) {
    shiftState = SHIFT_DOWN1;
    shiftStateTime = now;
    shiftPressed = true;
    setLed(1, true);
    sendMidiMessage(0, 110, 127, 7);
    if (revertMode) {
        if (controls.getPreset() > 23) {
            uint8_t pkt[5] = {240, 111, 0x1A, 2, 247};
            usb_midi.write(pkt, 5);
        }
        revertMode = false;
        setRevertModeLed(false);
        for (int i = 0; i < 8; ++i)
            revertAbsoluteChanged[i] = false;
    }
    if (controls.getPreset() < 24) presetTable = controls.getPreset() / 6;
}

void onShiftPress()
{
    unsigned long now = millis();
    lastInputTime = now;

    if (latchPressed) {
        bool isUserPreset = (controls.getPreset() < 24);
        latchPressed = false;
        latchPendingActivation = false;
        latchHeld = false;
        setLed(0, false);
        for (int i = 0; i < 8; ++i) {
            latchEncoderEventCount[i] = 0;
            latchRelAccum[i] = 0;
            latchAbsoluteChanged[i] = false;
        }
        if (isUserPreset) {
            for (int i = 0; i < 8; ++i)
                controls.getEncoder(i).value = latchOriginalValue[i];
            updateFaderValues();
            showDisplay();
            for (int i = 0; i < 8; ++i)
                faders[i]->updateButtonName(faders[i]->buttonState);
            flushDisplays();
        } else {
            sendPresetSysEx(controls.getPreset());
        }
        return;
    }

    if (settingsModeActive) {
        settingsModeActive = false;
        setLed(1, false);
        restoreSettingsFaders();
        json.getDoc()["screensaver"]          = (int)ssStepsSec[screensaverLevel];
        json.getDoc()["brightness"]           = (int)brightnessLevel;
        json.getDoc()["layout"]               = (int)faderLayout;
        json.getDoc()["latchSmooth"]          = (int)latchSmoothLevel;
        json.getDoc()["revertSmooth"]         = (int)revertSmoothLevel;
        json.getDoc()["latchSmoothSync"]      = (bool)latchSmoothSync;
        json.getDoc()["revertSmoothSync"]     = (bool)revertSmoothSync;
        json.getDoc()["latchSmoothSyncStep"]  = (int)latchSmoothSyncStep;
        json.getDoc()["revertSmoothSyncStep"] = (int)revertSmoothSyncStep;
        json.getDoc()["ledsDimOff"]           = (bool)ledsDimOff;
        markSettingsPendingSave();
        showDisplay();
        shiftState = SHIFT_IDLE;
        shiftPressed = true;
        return;
    }

    switch (shiftState) {
    case SHIFT_IDLE:
        startFirstPress(now);
        break;
    case SHIFT_UP1:
        if (now - shiftStateTime < SHIFT_DTAP_MS) {
            shiftState = SHIFT_DOWN2;
            shiftStateTime = now;
            shiftPressed = true;
        } else {
            startFirstPress(now);
        }
        break;
    case SHIFT_DOWN1:
        if (now - shiftStateTime < SHIFT_HOLD_MS) {
            shiftPressed = false;
            setLed(1, false);
            sendMidiMessage(0, 110, 0, 7);
            shiftState = SHIFT_DOWN2;
            shiftStateTime = now;
        }
        break;
    case SHIFT_HOLD:
    case SHIFT_DOWN2:
        break;
    }
}

void onShiftRelease()
{
    unsigned long now = millis();

    if (settingsModeActive) {
        shiftState = SHIFT_IDLE;
        return;
    }

    switch (shiftState) {
    case SHIFT_DOWN1:
        shiftPressed = false;
        setLed(1, false);
        sendMidiMessage(0, 110, 0, 7);
        shiftState = SHIFT_UP1;
        shiftStateTime = now;
        break;
    case SHIFT_HOLD:
        presetJustSelected = false;
        shiftState = SHIFT_IDLE;
        shiftPressed = false;
        setLed(1, false);
        sendMidiMessage(0, 110, 0, 7);
        showDisplay();
        for (int i = 0; i < 8; ++i)
            faders[i]->updateButtonName(faders[i]->buttonState);
        flushDisplays();
        sendPresetSysEx(controls.getPreset());
        break;
    case SHIFT_DOWN2:
        shiftPressed = false;
        if (now - shiftStateTime < SHIFT_DTHOLD_MS) {
            enterSettingsMode();
            drawSettingsPage();
        }
        shiftState = SHIFT_IDLE;
        break;
    default:
        shiftPressed = false;
        shiftState = SHIFT_IDLE;
        break;
    }
}

void checkShiftPending()
{
    checkSettingsPending();
    unsigned long now = millis();
    switch (shiftState) {
    case SHIFT_DOWN1:
        if (now - shiftStateTime >= SHIFT_HOLD_MS) {
            shiftState = SHIFT_HOLD;
            drawPresetPage();
        }
        break;
    case SHIFT_UP1:
        if (now - shiftStateTime >= SHIFT_DTAP_MS) {
            shiftState = SHIFT_IDLE;
            showDisplay();
            for (int i = 0; i < 8; ++i)
                faders[i]->updateButtonName(faders[i]->buttonState);
            flushDisplays();
        }
        break;
    case SHIFT_DOWN2:
        if (now - shiftStateTime >= SHIFT_DTHOLD_MS) {
            shiftPressed = false;
            shiftState = SHIFT_IDLE;
        }
        break;
    default:
        break;
    }
}

bool isSelectingPreset() {
    return shiftState == SHIFT_HOLD;
}
