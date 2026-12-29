#include "../midi/midi.h"
#include "actions.h"
#include "smooth.h"
#include "settings_mode.h"
#include "latch.h"
#include "controls.h"
#include "jsonManager.h"
#include "../view/display.h"
#include "../view/leds.h"
#include "../usb/serial_editor.h"

bool shiftPressed     = false;
bool settingsModeActive = false;
bool deviceLocked     = false;
uint8_t encoderSpeedIndex = 2; // 0=0.5x 1=0.75x 2=1.0x 3=1.25x 4=1.5x 5=2.0x

static const float kSpeedFactors[6] = { 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };

float getEncoderSpeedFactor() {
    return kSpeedFactors[encoderSpeedIndex < 6 ? encoderSpeedIndex : 2];
}
unsigned long lastInputTime = 0;
unsigned long lastButtonReleaseTime[8] = {0};
uint8_t lastControlIdx    = 0;
bool    lastControlIsButton = false;
bool    pendingPresetSave  = false;
bool    pendingFullRedraw  = false;
unsigned long lastPresetNavTime = 0;
uint8_t navPresetCursor = 0;

void initActionSettings() {
    initSettingsMode();
    int savedLS = json.getDoc()["latchSmooth"]  | 0;
    int savedRS = json.getDoc()["revertSmooth"] | 0;
    latchSmoothLevel  = (uint8_t)constrain(savedLS, 0, 127);
    revertSmoothLevel = (uint8_t)constrain(savedRS, 0, 127);
    latchSmoothSync      = json.getDoc()["latchSmoothSync"]  | false;
    revertSmoothSync     = json.getDoc()["revertSmoothSync"] | false;
    latchSmoothSyncStep  = (uint8_t)constrain((int)(json.getDoc()["latchSmoothSyncStep"]  | 2), 0, SYNC_STEPS - 1);
    revertSmoothSyncStep = (uint8_t)constrain((int)(json.getDoc()["revertSmoothSyncStep"] | 2), 0, SYNC_STEPS - 1);
    deviceLocked = (bool)(json.getDoc()["deviceLocked"] | false);
    encoderSpeedIndex = (uint8_t)constrain((int)(json.getDoc()["encoderSpeed"] | 2), 0, 5);
    uint8_t p = controls.getPreset();
    navPresetCursor = (p < 24) ? p : 0;
}

void sendNameRequest(uint8_t idx, uint8_t isButton)
{
    MidiControl& ctrl = isButton
        ? controls.getButtonShort(idx)
        : controls.getEncoder(idx);
    uint8_t packet[9] = {240, 111, 17, idx, isButton, (uint8_t)ctrl.type, ctrl.number, ctrl.channel, 247};
    usb_midi.write(packet, 9);
}

void sendClearNaming(uint8_t idx, uint8_t isButton)
{
    uint8_t preset = controls.getPreset();
    if (preset >= 24) return;

    MidiControl& ctrl = isButton
        ? controls.getButtonShort(idx)
        : controls.getEncoder(idx);
    ctrl.controlName[0] = '\0';
    if (!isButton)
        ctrl.hasWatcher = false;

    updateFaderTitles();
    showDisplay();

    uint8_t packet[7] = {240, 111, 0x19, preset, idx, isButton, 247};
    usb_midi.write(packet, 7);
}

void checkNamingPending()
{
    if (!namingPendingConfirm) return;
    if (millis() - namingConfirmTime >= 1000) {
        namingPendingConfirm = false;
        sendClearNaming(lastControlIdx, lastControlIsButton ? 1 : 0);
    }
}

void checkPendingPresetSave()
{
    if (!pendingPresetSave && !pendingFullRedraw) return;
    unsigned long elapsed = millis() - lastPresetNavTime;
    if (pendingFullRedraw && elapsed >= 80) {
        pendingFullRedraw = false;
        updateFaderTitles();
        updateFaderValues();
        drawAllWidgets();
    }
    if (pendingPresetSave && elapsed >= 500) {
        pendingPresetSave = false;
        json.save();
    }
}

void updateFaderTitles()
{
    uint8_t preset = controls.getPreset();
    for (int i = 0; i < 8; ++i)
    {
        char buf[24];
        MidiControl& enc = controls.getEncoder(i);
        faders[i]->buttonState = false;
        faders[i]->buttonHeld = false;
        {
            bool isValueOnly = false;
            if (preset == 24) {
                uint8_t fnId = enc.fnId;
                isValueOnly = fnId == 42 || fnId == 43 || fnId == 46 ||
                              fnId == 59 || fnId == 60 || fnId == 62 ||
                              fnId == 76;
            }
            faders[i]->valueOnly = isValueOnly;
        }
        bool isPresetSelector = enc.isFunction && enc.fnId == 58;
        faders[i]->isQuantized = isPresetSelector;
        faders[i]->numQuantizedItems = isPresetSelector ? 24 : 0;
        if (isPresetSelector)
            controls.getEncoder(i).value = (uint8_t)constrain((int)navPresetCursor * 127 / 23, 0, 127);
        if (faders[i]->valueOnly) {
            faders[i]->showingValue = true;
            faders[i]->updateTitle("---");
        } else {
            faders[i]->showingValue = false;
        }
        if (isPresetSelector) {
            faders[i]->setParamName("Sel. Preset");
        } else if (enc.controlName[0] != '\0') {
            faders[i]->setParamName(enc.controlName);
        } else if (preset == 25 || enc.isFunction) {
            faders[i]->setParamName(enc.isFunction ? "" : "---");
        } else {
            if (enc.type == MIDI_AT)
                snprintf(buf, sizeof(buf), "AT/%d", enc.channel + 1);
            else if (enc.type == MIDI_PB)
                snprintf(buf, sizeof(buf), "PB/%d", enc.channel + 1);
            else
                snprintf(buf, sizeof(buf), "CC%d/%d", enc.number, enc.channel + 1);
            faders[i]->setParamName(buf);
        }
        if (controls.getPreset() == 25) {
            static const char* buttonNames[] = {
                "Track -", "Track +", "Device On", "Capture",
                "Device -", "Device +", "Bank -", "Bank +"
            };
            if ((i == 2 || i == 3) && controls.getButtonShort(i).controlName[0] != '\0')
                snprintf(buf, sizeof(buf), "%s", controls.getButtonShort(i).controlName);
            else
                snprintf(buf, sizeof(buf), "%s", buttonNames[i]);
        } else if (controls.getPreset() == 24) {
            MidiControl& btn = controls.getButtonShort(i);
            snprintf(buf, sizeof(buf), "%s", btn.controlName[0] != '\0' ? btn.controlName : "");
        } else {
            MidiControl& btn = controls.getButtonShort(i);
            if (btn.controlName[0] != '\0') {
                snprintf(buf, sizeof(buf), "%s", btn.controlName);
            } else if (btn.isFunction) {
                snprintf(buf, sizeof(buf), "---");
            } else if (btn.type == MIDI_CC) {
                snprintf(buf, sizeof(buf), "CC%d/%d", btn.number, btn.channel + 1);
            } else if (btn.type == MIDI_PC) {
                snprintf(buf, sizeof(buf), "PC%d/%d", btn.number, btn.channel + 1);
            } else {
                static const char* noteNames[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
                int octave = (btn.number / 12) - 2;
                snprintf(buf, sizeof(buf), "%s%d/%d", noteNames[btn.number % 12], octave, btn.channel + 1);
            }
        }
        faders[i]->setButtonName(buf);
    }
    if (preset == 25) {
        strncpy(trackLabel, "Track", sizeof(trackLabel));
        strncpy(deviceLabel, "Device", sizeof(deviceLabel));
        strncpy(bankLabel, "Bank", sizeof(bankLabel));
        strncpy(presetLabel, "Device", sizeof(presetLabel) - 1);
        presetLabel[sizeof(presetLabel) - 1] = '\0';
        trackLabelDirty = true;
        deviceLabelDirty = true;
        bankLabelDirty = true;
        presetLabelDirty = true;
    } else if (preset == 24) {
        strncpy(deviceLabel, "Track", sizeof(deviceLabel));
        strncpy(bankLabel, "Global", sizeof(bankLabel));
        strncpy(presetLabel, "Global", sizeof(presetLabel) - 1);
        presetLabel[sizeof(presetLabel) - 1] = '\0';
        deviceLabelDirty = true;
        bankLabelDirty = true;
        presetLabelDirty = true;
    } else {
        strncpy(trackLabel, "Track", sizeof(trackLabel));
        trackLabelDirty = true;
        strncpy(deviceLabel, "Device", sizeof(deviceLabel));
        deviceLabelDirty = true;
        strncpy(bankLabel, "Bank", sizeof(bankLabel));
        bankLabelDirty = true;
        const char* pName = controls.getPresetName(preset);
        if (pName && pName[0] != '\0')
            strncpy(presetLabel, pName, sizeof(presetLabel) - 1);
        else
            snprintf(presetLabel, sizeof(presetLabel), "Preset %d", preset + 1);
        presetLabel[sizeof(presetLabel) - 1] = '\0';
        presetLabelDirty = true;
    }
    for (int i = 0; i < 4; i++)
        currentLabelConfig[i] = controls.getLabelConfig(preset, i);
    for (int i = 0; i < 8; ++i) {
        if (controls.getButtonShort(i).isFunction && controls.getButtonShort(i).fnId == 36)
            faders[i]->buttonState = deviceLocked;
    }
}

void updateFaderValues()
{
    for (int i = 0; i < 8; i++) {
        uint8_t val = controls.getEncoder(i).value;
        faders[i]->setValue(val);
        if (faderLayout != LAYOUT_DYNAMIC && !controls.getEncoder(i).hasWatcher) {
            if (controls.getPreset() < 24) {
                char buf[16];
                snprintf(buf, sizeof(buf), "%d", val);
                faders[i]->updateTitle(buf);
            }
        }
    }
}

void sendPresetSysEx(uint8_t preset)
{
    liveConnectedTime = millis();
    uint8_t packet[5] = {240, 111, 4, preset, 247};
    usb_midi.write(packet, 5);
    serialEditorSend(packet, 5);
}

void setDeviceLockState(bool locked)
{
    deviceLocked = locked;
    if (settingsModeActive) {
        faders[5]->buttonState = locked;
        drawSettingsPage();
        return;
    }
    for (int i = 0; i < 8; ++i) {
        if (controls.getButtonShort(i).isFunction && controls.getButtonShort(i).fnId == 36) {
            faders[i]->buttonState = locked;
            faders[i]->updateButtonName(locked);
            faders[i]->_dirty = true;
        }
    }
    flushDisplays();
}
