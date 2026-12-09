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
#include "../usb/serial_editor.h"

void onButtonShortPress(uint8_t idx)
{
}

void onButtonPressed(uint8_t idx)
{
    lastControlIdx = idx;
    lastControlIsButton = true;
    lastInputTime = millis();
    if (screenSaverActive) {
        screenSaverActive = false;
        showDisplay();
    }
    if (settingsModeActive) {
        if (idx == 0) {
            faderLayout = (faderLayout == LAYOUT_DYNAMIC) ? LAYOUT_COMPACT : LAYOUT_DYNAMIC;
            drawSettingsPage();
            { uint8_t pkt[5] = {0xF0, 0x6F, 0x0E, (uint8_t)faderLayout, 0xF7};
              serialEditorSend(pkt, 5); }
        } else if (idx == 2) {
            latchSmoothSync = !latchSmoothSync;
            faders[2]->setQuantized(latchSmoothSync ? SYNC_STEPS : 0);
            drawSettingsPage();
            json.getDoc()["latchSmoothSync"]     = (bool)latchSmoothSync;
            json.getDoc()["latchSmoothSyncStep"] = (int)latchSmoothSyncStep;
            markSettingsPendingSave();
            { uint8_t pkt[7] = {0xF0, 0x6F, 0x24, latchSmoothLevel, (uint8_t)(latchSmoothSync ? 1 : 0), latchSmoothSyncStep, 0xF7};
              serialEditorSend(pkt, 7); }
        } else if (idx == 3) {
            revertSmoothSync = !revertSmoothSync;
            faders[3]->setQuantized(revertSmoothSync ? SYNC_STEPS : 0);
            drawSettingsPage();
            json.getDoc()["revertSmoothSync"]     = (bool)revertSmoothSync;
            json.getDoc()["revertSmoothSyncStep"] = (int)revertSmoothSyncStep;
            markSettingsPendingSave();
            { uint8_t pkt[7] = {0xF0, 0x6F, 0x25, revertSmoothLevel, (uint8_t)(revertSmoothSync ? 1 : 0), revertSmoothSyncStep, 0xF7};
              serialEditorSend(pkt, 7); }
        } else if (idx == 4) {
            ledsDimOff = !ledsDimOff;
            applyLedDimOff();
            faders[4]->buttonState = !ledsDimOff;
            faders[4]->draw();
            flushDisplays();
            { uint8_t pkt[5] = {0xF0, 0x6F, 0x29, ledsDimOff ? (uint8_t)1 : (uint8_t)0, 0xF7};
              serialEditorSend(pkt, 5); }
            json.getDoc()["ledsDimOff"] = (bool)ledsDimOff;
            markSettingsPendingSave();
        } else if (idx == 5) {
            deviceLocked = !deviceLocked;
            faders[5]->buttonState = !deviceLocked;
            faders[5]->draw();
            flushDisplays();
            json.getDoc()["deviceLocked"] = (bool)deviceLocked;
            markSettingsPendingSave();
            sendMidiMessage(MIDI_CC, 36, 127, 7, 0);
        }
        return;
    }
    if (isSelectingPreset() && !presetJustSelected)
    {
        uint8_t newPreset;
        char l1[20], l2[20] = {0};
        if (idx == 6) {
            newPreset = 24;
            strcpy(l1, "Global"); strcpy(l2, "Mode");
        } else if (idx == 7) {
            newPreset = 25;
            strcpy(l1, "Device"); strcpy(l2, "Mode");
        } else {
            newPreset = presetTable * 6 + idx;
            snprintf(l1, sizeof(l1), "Preset %d", newPreset + 1);
            const char* pname = controls.getPresetName(newPreset);
            if (pname[0] != '\0') strncpy(l2, pname, sizeof(l2) - 1);
        }
        uint8_t oldPreset = controls.getPreset();
        int oldIdx = -1;
        if (oldPreset == 24) oldIdx = 6;
        else if (oldPreset == 25) oldIdx = 7;
        else { int rel = (int)oldPreset - (int)(presetTable * 6); if (rel >= 0 && rel < 6) oldIdx = rel; }
        if (oldIdx >= 0 && oldIdx != idx) {
            char ol1[20], ol2[20] = {0};
            if (oldIdx == 6)      { strcpy(ol1, "Global"); strcpy(ol2, "Mode"); }
            else if (oldIdx == 7) { strcpy(ol1, "Device"); strcpy(ol2, "Mode"); }
            else {
                uint8_t op = presetTable * 6 + oldIdx;
                snprintf(ol1, sizeof(ol1), "Preset %d", op + 1);
                const char* opn = controls.getPresetName(op);
                if (opn[0] != '\0') strncpy(ol2, opn, sizeof(ol2) - 1);
            }
            faders[oldIdx]->drawPresetButton(ol1, ol2, false);
        }
        faders[idx]->drawPresetButton(l1, l2, true);
        flushDisplays();
        if (newPreset < 24) navPresetCursor = newPreset;
        controls.setPreset(newPreset);
        json.save();
        updateFaderTitles();
        updateFaderValues();
        showDisplay();
        sendPresetSysEx(newPreset);
        presetJustSelected = true;
        return;
    }
    else
    {
        uint8_t channel = controls.getButtonShort(idx).channel;
        ControlMidiType type = controls.getButtonShort(idx).type;
        uint8_t number = controls.getButtonShort(idx).number;
        uint8_t _value;
        bool isFn = controls.getButtonShort(idx).isFunction;
        uint8_t pm = (controls.getPreset() < 24 && !isFn) ? controls.getButtonShort(idx).pressMode : 0;
        if (pm == 1) {
            bool newState = !faders[idx]->buttonState;
            faders[idx]->buttonState = newState;
            faders[idx]->updateButtonName(newState);
            _value = newState ? controls.getButtonShort(idx).maxVal : controls.getButtonShort(idx).minVal;
        } else {
            _value = (controls.getPreset() < 24 && !isFn) ? controls.getButtonShort(idx).maxVal : 127;
        }
        controls.getButtonShort(idx).value = _value;
        if (controls.getButtonShort(idx).isFunction) {
            uint8_t fnId = controls.getButtonShort(idx).fnId;
            if (fnId == 30 || fnId == 31) {
                uint8_t cur = controls.getPreset();
                uint8_t newPreset = (fnId == 31) ? min((int)cur + 1, 24) : max((int)cur - 1, 0);
                if (newPreset != cur) {
                    if (newPreset < 24) navPresetCursor = newPreset;
                    controls.setPreset(newPreset);
                    pendingPresetSave = true;
                    pendingFullRedraw = true;
                    lastPresetNavTime = millis();
                    if (newPreset == 24) {
                        strncpy(deviceLabel, "Track", sizeof(deviceLabel));
                        strncpy(bankLabel, "Global", sizeof(bankLabel));
                    } else {
                        snprintf(deviceLabel, sizeof(deviceLabel), "Preset %d", newPreset + 1);
                        const char* pName = controls.getPresetName(newPreset);
                        if (pName[0] != '\0')
                            strncpy(bankLabel, pName, sizeof(bankLabel));
                        else
                            snprintf(bankLabel, sizeof(bankLabel), "Preset %d", newPreset + 1);
                    }
                    deviceLabelDirty = true;
                    bankLabelDirty = true;
                    sendPresetSysEx(newPreset);
                }
            } else if (fnId >= 120 && fnId <= 145) {
                uint8_t targetPreset = (fnId == 144) ? 24 : (fnId == 145) ? 25 : fnId - 120;
                uint8_t cur = controls.getPreset();
                if (targetPreset != cur) {
                    if (targetPreset < 24) navPresetCursor = targetPreset;
                    controls.setPreset(targetPreset);
                    pendingPresetSave = true;
                    pendingFullRedraw = true;
                    lastPresetNavTime = millis();
                    if (targetPreset == 24) {
                        strncpy(deviceLabel, "Track", sizeof(deviceLabel));
                        strncpy(bankLabel, "Global", sizeof(bankLabel));
                    } else if (targetPreset == 25) {
                        strncpy(deviceLabel, "Device", sizeof(deviceLabel));
                        strncpy(bankLabel, "Device", sizeof(bankLabel));
                    } else {
                        snprintf(deviceLabel, sizeof(deviceLabel), "Preset %d", targetPreset + 1);
                        const char* pName = controls.getPresetName(targetPreset);
                        if (pName[0] != '\0')
                            strncpy(bankLabel, pName, sizeof(bankLabel));
                        else
                            snprintf(bankLabel, sizeof(bankLabel), "Preset %d", targetPreset + 1);
                    }
                    deviceLabelDirty = true;
                    bankLabelDirty = true;
                    sendPresetSysEx(targetPreset);
                }
            } else {
                sendMidiMessage(MIDI_CC, fnId, _value, 7, 0);
            }
        } else {
            sendMidiMessage(type, number, _value, channel);
        }
        if (controls.getPreset() >= 24 || isFn) {
            faders[idx]->buttonHeld = true;
            faders[idx]->updateButtonName(true);
            flushDisplays();
        }
    }
}

void onButtonReleased(uint8_t idx)
{
    if (isSelectingPreset()) return;
    if (settingsModeActive) return;
    uint8_t channel = controls.getButtonShort(idx).channel;
    ControlMidiType type = controls.getButtonShort(idx).type;
    uint8_t number = controls.getButtonShort(idx).number;
    bool isFn = controls.getButtonShort(idx).isFunction;
    uint8_t pm = (controls.getPreset() < 24 && !isFn) ? controls.getButtonShort(idx).pressMode : 0;
    if (pm == 0 && type != MIDI_PC) {
        uint8_t releaseVal = (controls.getPreset() < 24 && !isFn) ? controls.getButtonShort(idx).minVal : 0;
        if (controls.getButtonShort(idx).isFunction)
            sendMidiMessage(MIDI_CC, controls.getButtonShort(idx).fnId, releaseVal, 7, 0);
        else
            sendMidiMessage(type, number, releaseVal, channel);
        controls.getButtonShort(idx).value = releaseVal;
    }
    lastButtonReleaseTime[idx] = millis();
    if (controls.getPreset() >= 24 || isFn) {
        faders[idx]->buttonHeld = false;
        faders[idx]->updateButtonName(false);
        flushDisplays();
    }
}
