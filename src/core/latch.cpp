#include "../midi/midi.h"
#include "latch.h"
#include "smooth.h"
#include "actions.h"
#include "controls.h"
#include "../view/display.h"
#include "../view/leds.h"

void sendRelativeCC(uint8_t type, uint8_t number, int delta, uint8_t channel, uint8_t cable = 255);

bool latchPressed = false;
bool latchHeld = false;
bool revertMode = false;
bool latchPendingActivation = false;
unsigned long lastLatchPressTime = 0;

uint8_t latchEncoderEvents[8][MAX_LATCH_EVENTS] = {{0}};
uint8_t latchEncoderEventCount[8] = {0};
uint8_t latchAbsoluteValue[8] = {0};
bool    latchAbsoluteChanged[8] = {false};

int     latchRelAccum[8] = {0};
uint8_t latchOriginalValue[8] = {0};

uint8_t revertAbsoluteOriginal[8] = {0};
bool    revertAbsoluteChanged[8] = {false};

bool         namingPendingConfirm = false;
unsigned long namingConfirmTime   = 0;

void setRevertModeLed(bool on) {
    setLedBlink(0, on);
}

void checkLatchPending() {
    if (!latchPendingActivation)
        return;
    if (millis() - lastLatchPressTime < 300)
        return;
    latchPendingActivation = false;
    if (latchHeld) {
        latchPressed = true;
        setLed(0, true);
    }
}

void onLatchPress() {
    unsigned long now = millis();
    latchHeld = true;
    if (latchPendingActivation && now - lastLatchPressTime < 300) {
        latchPendingActivation = false;
        namingPendingConfirm = true;
        namingConfirmTime = now;
        lastLatchPressTime = 0;
        return;
    }
    lastLatchPressTime = now;
    latchPendingActivation = true;
    for (int i = 0; i < 8; ++i) {
        latchEncoderEventCount[i] = 0;
        latchRelAccum[i] = 0;
        latchAbsoluteChanged[i] = false;
        latchOriginalValue[i] = controls.getEncoder(i).value;
    }

    if (revertMode && !shiftPressed) {
        latchPendingActivation = false;
        if (controls.getPreset() > 23) {
            int smoothMs = revertSmoothSync ? syncSmoothToMs(revertSmoothSyncStep) : smoothLevelToMs(revertSmoothLevel);
            if (smoothMs > 0) {
                sendRevertEvents();
                uint8_t pkt[5] = {240, 111, 0x1A, 2, 247};
                usb_midi.write(pkt, 5);
            } else {
                uint8_t pkt[5] = {240, 111, 0x1A, 0, 247};
                usb_midi.write(pkt, 5);
            }
        } else {
            sendRevertEvents();
        }
        revertMode = false;
        setRevertModeLed(false);
        return;
    }

    if (shiftPressed) {
        if (!revertMode) {
            revertMode = true;
            for (int i = 0; i < 8; ++i) {
                revertAbsoluteOriginal[i] = controls.getEncoder(i).value;
                revertAbsoluteChanged[i] = false;
            }
            if (controls.getPreset() > 23) {
                uint8_t pkt[5] = {240, 111, 0x1A, 1, 247};
                usb_midi.write(pkt, 5);
            }
            setRevertModeLed(true);
        }
    }
}

void onLatchRelease() {
    latchHeld = false;
    if (namingPendingConfirm) {
        namingPendingConfirm = false;
        sendNameRequest(lastControlIdx, lastControlIsButton ? 1 : 0);
        return;
    }
    if (latchPendingActivation)
        return;
    if (!latchPressed)
        return;
    latchPressed = false;
    setLed(0, false);
    releaseLatchAndSend();
}

void releaseLatchAndSend() {
    int smoothMs = latchSmoothSync ? syncSmoothToMs(latchSmoothSyncStep) : smoothLevelToMs(latchSmoothLevel);

    for (int i = 0; i < 8; ++i) {
        if (latchAbsoluteChanged[i]) {
            ControlMidiType type = controls.getEncoder(i).type;
            if (smoothMs > 0 && !controls.getEncoder(i).hiRes && type != MIDI_PB) {
                startAbsoluteSmooth(i, latchOriginalValue[i], latchAbsoluteValue[i], smoothMs);
            } else {
                uint8_t channel = controls.getEncoder(i).channel;
                uint8_t number  = controls.getEncoder(i).number;
                sendMidiMessage(type, number, latchAbsoluteValue[i], channel);
            }
            latchAbsoluteChanged[i] = false;
        }
    }

    if (smoothMs > 0) {
        int maxAcc = 0;
        for (int i = 0; i < 8; ++i)
            if (abs(latchRelAccum[i]) > maxAcc) maxAcc = abs(latchRelAccum[i]);
        if (maxAcc > 0) {
            relSmooth.active    = true;
            relSmooth.startTime = millis();
            relSmooth.totalMs   = (unsigned long)smoothMs;
            for (int i = 0; i < 8; ++i) { relSmooth.target[i] = latchRelAccum[i]; relSmooth.sent[i] = 0; }
        }
    } else {
        uint8_t maxEvents = 0;
        for (int i = 0; i < 8; ++i)
            if (latchEncoderEventCount[i] > maxEvents) maxEvents = latchEncoderEventCount[i];
        for (uint8_t eventIndex = 0; eventIndex < maxEvents; ++eventIndex) {
            for (int i = 0; i < 8; ++i) {
                if (eventIndex < latchEncoderEventCount[i]) {
                    uint8_t channel = controls.getEncoder(i).channel;
                    ControlMidiType type = controls.getEncoder(i).type;
                    uint8_t number = controls.getEncoder(i).number;
                    sendMidiMessage(type, number, latchEncoderEvents[i][eventIndex], channel);
                    delay(1);
                }
            }
        }
    }

    for (int i = 0; i < 8; ++i) {
        latchEncoderEventCount[i] = 0;
        latchRelAccum[i] = 0;
    }
}

void sendRevertEvents() {
    int smoothMs = revertSmoothSync ? syncSmoothToMs(revertSmoothSyncStep) : smoothLevelToMs(revertSmoothLevel);
    revertRelSmooth = {false, {0}, {0}, 0, 0};
    for (int i = 0; i < 8; ++i) {
        if (!revertAbsoluteChanged[i])
            continue;
        ControlMidiType type = controls.getEncoder(i).type;
        uint8_t channel = controls.getEncoder(i).channel;
        uint8_t number  = controls.getEncoder(i).number;
        bool encIsRelative = controls.getPreset() > 23 || controls.getEncoder(i).isFunction;

        if (encIsRelative) {
            int delta = (int)revertAbsoluteOriginal[i] - (int)controls.getEncoder(i).value;
            controls.getEncoder(i).value = revertAbsoluteOriginal[i];
            updateFader(i, revertAbsoluteOriginal[i]);
            if (smoothMs > 0 && delta != 0) {
                revertRelSmooth.target[i] = delta;
            } else if (delta != 0) {
                if (controls.getEncoder(i).isFunction)
                    sendRelativeCC(MIDI_CC, controls.getEncoder(i).fnId, delta, 7, 0);
                else
                    sendRelativeCC(type, number, delta, channel);
            }
        } else if (smoothMs > 0 && !controls.getEncoder(i).hiRes && type != MIDI_PB) {
            startAbsoluteSmooth(i, controls.getEncoder(i).value, revertAbsoluteOriginal[i], smoothMs);
        } else {
            sendMidiMessage(type, number, revertAbsoluteOriginal[i], channel);
            controls.getEncoder(i).value = revertAbsoluteOriginal[i];
            updateFader(i, revertAbsoluteOriginal[i]);
        }
        revertAbsoluteChanged[i] = false;
    }
    bool hasRelTargets = false;
    for (int i = 0; i < 8; ++i) if (revertRelSmooth.target[i] != 0) { hasRelTargets = true; break; }
    if (hasRelTargets) {
        revertRelSmooth.active = true;
        revertRelSmooth.startTime = millis();
        revertRelSmooth.totalMs = (unsigned long)smoothMs;
    }
}
