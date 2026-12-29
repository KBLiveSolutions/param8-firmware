#include "../midi/midi.h"
#include "shift.h"
#include "actions.h"
#include "settings_mode.h"
#include "latch.h"
#include "controls.h"
#include "../view/display.h"

void sendRelativeCC(uint8_t type, uint8_t number, int delta, uint8_t channel, uint8_t cable = 255)
{
    const int MAX_STEP = 63;
    int remaining = delta;
    while (remaining != 0) {
        int step = constrain(remaining, -MAX_STEP, MAX_STEP);
        uint8_t relValue = (uint8_t)(step & 0x7F);
        sendMidiMessage(type, number, relValue, channel, cable);
        remaining -= step;
    }
}

static void navigatePresetByEncoder(uint8_t idx, int delta) {
    int newCursor = (int)navPresetCursor + (delta > 0 ? 1 : -1);
    newCursor = constrain(newCursor, 0, 23);
    if ((uint8_t)newCursor == navPresetCursor) return;
    navPresetCursor = (uint8_t)newCursor;
    controls.setPreset(navPresetCursor);
    pendingPresetSave = true;
    pendingFullRedraw = true;
    lastPresetNavTime = millis();
    snprintf(deviceLabel, sizeof(deviceLabel), "Preset %d", navPresetCursor + 1);
    const char* pName = controls.getPresetName(navPresetCursor);
    if (pName[0] != '\0')
        strncpy(bankLabel, pName, sizeof(bankLabel));
    else
        snprintf(bankLabel, sizeof(bankLabel), "Preset %d", navPresetCursor + 1);
    deviceLabelDirty = true;
    bankLabelDirty = true;
    sendPresetSysEx(navPresetCursor);
    faders[idx]->setValue((uint8_t)constrain((int)navPresetCursor * 127 / 23, 0, 127));
}

void onRelativeEncoderChange(uint8_t idx, int delta)
{
    if (settingsModeActive) {
        if      (idx == 0) handleSettingsBrightness(delta);
        else if (idx == 1) handleSettingsScreensaver(delta);
        else if (idx == 2) handleSettingsLatchSmooth(delta);
        else if (idx == 3) handleSettingsRevertSmooth(delta);
        else if (idx == 6) handleSettingsEncoderSpeed(delta);
        return;
    }
    if (isSelectingPreset()) {
        if (delta > 0 && presetTable < 3) presetTable++;
        else if (delta < 0 && presetTable > 0) presetTable--;
        drawPresetPage();
        return;
    }

    if (controls.getEncoder(idx).isFunction && controls.getEncoder(idx).fnId == 58) {
        navigatePresetByEncoder(idx, delta);
        return;
    }

    lastControlIdx = idx;
    lastControlIsButton = false;

    uint8_t channel = controls.getEncoder(idx).channel;
    ControlMidiType type = controls.getEncoder(idx).type;
    uint8_t number = controls.getEncoder(idx).number;

    controls.getEncoder(idx).lastActivity = millis();
    faders[idx]->showingValue = true;

    int estimated_display = controls.getEncoder(idx).value + delta;
    if (estimated_display < 0) estimated_display = 0;
    if (estimated_display > 127) estimated_display = 127;
    controls.getEncoder(idx).value = estimated_display;

    bool encIsFunction = controls.getEncoder(idx).isFunction;
    if (revertMode) {
        revertAbsoluteChanged[idx] = true;
        if (encIsFunction)
            sendRelativeCC(MIDI_CC, controls.getEncoder(idx).fnId, delta, 7, 0);
        else
            sendRelativeCC(type, number, delta, channel);
    } else if (latchPressed || latchPendingActivation) {
        latchRelAccum[idx] += delta;
        uint8_t relValue = (uint8_t)(delta & 0x7F);
        if (latchEncoderEventCount[idx] < MAX_LATCH_EVENTS)
            latchEncoderEvents[idx][latchEncoderEventCount[idx]++] = relValue;
    } else {
        if (encIsFunction)
            sendRelativeCC(MIDI_CC, controls.getEncoder(idx).fnId, delta, 7, 0);
        else
            sendRelativeCC(type, number, delta, channel);
    }

    if (latchPressed || latchPendingActivation || controls.getPreset() < 24) {
        updateFader(idx, (uint8_t)estimated_display);
        char buffer[16];
        sprintf(buffer, "%d", estimated_display);
        if (!controls.getEncoder(idx).hasWatcher && !encIsFunction)
            faders[idx]->updateTitle(buffer);
    }
}

void onAbsoluteEncoderChange(uint8_t idx, int delta)
{
    if (settingsModeActive) {
        if      (idx == 0) handleSettingsBrightness(delta);
        else if (idx == 1) handleSettingsScreensaver(delta);
        else if (idx == 2) handleSettingsLatchSmooth(delta);
        else if (idx == 3) handleSettingsRevertSmooth(delta);
        else if (idx == 6) handleSettingsEncoderSpeed(delta);
        return;
    }
    if (isSelectingPreset()) {
        if (delta > 0 && presetTable < 3) presetTable++;
        else if (delta < 0 && presetTable > 0) presetTable--;
        drawPresetPage();
        return;
    }

    if (controls.getEncoder(idx).isFunction && controls.getEncoder(idx).fnId == 58) {
        navigatePresetByEncoder(idx, delta);
        return;
    }

    lastControlIdx = idx;
    lastControlIsButton = false;

    uint8_t channel = controls.getEncoder(idx).channel;
    ControlMidiType type = controls.getEncoder(idx).type;
    uint8_t number = controls.getEncoder(idx).number;
    controls.getEncoder(idx).lastActivity = millis();
    faders[idx]->showingValue = true;

    if ((type == MIDI_CC && controls.getEncoder(idx).hiRes) || type == MIDI_PB) {
        int newHv = (int)controls.getHiResValue(controls.getPreset(), idx) + delta;
        int minHv = (int)controls.getEncoder(idx).minVal << 7;
        int maxHv = ((int)controls.getEncoder(idx).maxVal << 7) | 0x7F;
        if (minHv >= maxHv) { minHv = 0; maxHv = 16383; }
        if (newHv < minHv) newHv = minHv;
        if (newHv > maxHv) newHv = maxHv;
        controls.setHiResValue(controls.getPreset(), idx, (uint16_t)newHv);
        uint8_t msb = (uint8_t)(newHv >> 7);
        uint8_t lsb = (uint8_t)(newHv & 0x7F);
        controls.getEncoder(idx).value = msb;
        if (revertMode) {
            revertAbsoluteChanged[idx] = true;
            if (type == MIDI_PB) sendMidiMessage(MIDI_PB, lsb, msb, channel);
            else { sendMidiMessage(MIDI_CC, number, msb, channel); sendMidiMessage(MIDI_CC, number + 32, lsb, channel); }
        } else if (latchPressed || latchPendingActivation) {
            latchAbsoluteValue[idx] = msb;
            latchAbsoluteChanged[idx] = true;
        } else {
            if (type == MIDI_PB) sendMidiMessage(MIDI_PB, lsb, msb, channel);
            else { sendMidiMessage(MIDI_CC, number, msb, channel); sendMidiMessage(MIDI_CC, number + 32, lsb, channel); }
        }
        updateFader(idx, msb);
        char buffer[16];
        sprintf(buffer, "%d", newHv);
        if (!controls.getEncoder(idx).hasWatcher)
            faders[idx]->updateTitle(buffer);
        return;
    }

    int newValue = controls.getEncoder(idx).value + delta;
    int minV = controls.getEncoder(idx).minVal;
    int maxV = controls.getEncoder(idx).maxVal;
    if (minV >= maxV) { minV = 0; maxV = 127; }
    if (newValue < minV) newValue = minV;
    if (newValue > maxV) newValue = maxV;
    controls.getEncoder(idx).value = newValue;

    if (revertMode) {
        revertAbsoluteChanged[idx] = true;
        sendMidiMessage(type, number, (uint8_t)newValue, channel);
    } else if (latchPressed || latchPendingActivation) {
        latchAbsoluteValue[idx] = (uint8_t)newValue;
        latchAbsoluteChanged[idx] = true;
    } else {
        sendMidiMessage(type, number, (uint8_t)newValue, channel);
    }
    updateFader(idx, (uint8_t)newValue);
    char buffer[16];
    sprintf(buffer, "%d", newValue);
    if (!controls.getEncoder(idx).hasWatcher)
        faders[idx]->updateTitle(buffer);
}
