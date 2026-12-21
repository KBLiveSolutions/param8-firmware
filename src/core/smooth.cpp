#include "../midi/midi.h"
#include "smooth.h"
#include "controls.h"
#include "../view/display.h"
#include "actions.h"

void sendRelativeCC(uint8_t type, uint8_t number, int delta, uint8_t channel, uint8_t cable = 255);
void drawSettingsPage();

uint8_t latchSmoothLevel  = 0;
uint8_t revertSmoothLevel = 0;
bool    latchSmoothSync   = false;
bool    revertSmoothSync  = false;
uint8_t latchSmoothSyncStep  = 2;
uint8_t revertSmoothSyncStep = 2;
uint32_t liveBpmCents = 12000;

const char* const syncStepLabels[]  = {"1/16","1/8","1/4","1/2","1 bar","2 bar","4 bar","8 bar"};
const float       syncStepQuarters[] = {0.25f,0.5f,1.0f,2.0f,4.0f,8.0f,16.0f,32.0f};

struct SmoothOp {
    bool     active   = false;
    int      fromVal  = 0;
    int      toVal    = 0;
    int      lastSent = 0;
    unsigned long startTime = 0;
    unsigned long totalMs   = 0;
    ControlMidiType type;
    uint8_t  number  = 0;
    uint8_t  channel = 0;
};
static SmoothOp smoothOps[8];

RelSmoothOp relSmooth;
RelSmoothOp revertRelSmooth;

int smoothLevelToMs(uint8_t level) {
    if (level == 0) return 0;
    return (int)roundf(100.0f * powf(590.0f, (level - 1) / 126.0f));
}

int syncSmoothToMs(uint8_t step) {
    if (liveBpmCents == 0) return 0;
    float msPerQuarter = 60000.0f / (liveBpmCents / 100.0f);
    return (int)(msPerQuarter * syncStepQuarters[step]);
}

void formatSmoothLabel(uint8_t level, bool syncMode, uint8_t syncStep, char* buf, size_t len) {
    if (syncMode) { strncpy(buf, syncStepLabels[syncStep], len); return; }
    if (level == 0) { strncpy(buf, "Off", len); return; }
    int ms = smoothLevelToMs(level);
    if (ms < 1000) snprintf(buf, len, "%dms", ms);
    else           snprintf(buf, len, "%.1fs", ms / 1000.0f);
}

void startAbsoluteSmooth(uint8_t idx, int fromVal, int toVal, int smoothMs) {
    uint8_t channel = controls.getEncoder(idx).channel;
    ControlMidiType type = controls.getEncoder(idx).type;
    uint8_t number  = controls.getEncoder(idx).number;
    if (fromVal == toVal || smoothMs == 0) { sendMidiMessage(type, number, (uint8_t)toVal, channel); return; }
    smoothOps[idx].active    = true;
    smoothOps[idx].fromVal   = fromVal;
    smoothOps[idx].toVal     = toVal;
    smoothOps[idx].lastSent  = fromVal;
    smoothOps[idx].startTime = millis();
    smoothOps[idx].totalMs   = (unsigned long)smoothMs;
    smoothOps[idx].type      = type;
    smoothOps[idx].number    = number;
    smoothOps[idx].channel   = channel;
}

void checkSmoothProgress() {
    unsigned long now = millis();

    for (int i = 0; i < 8; ++i) {
        if (!smoothOps[i].active) continue;
        unsigned long elapsed = now - smoothOps[i].startTime;
        bool done = elapsed >= smoothOps[i].totalMs;
        int newVal = done
            ? smoothOps[i].toVal
            : smoothOps[i].fromVal + (int)((long)(smoothOps[i].toVal - smoothOps[i].fromVal) * (long)elapsed / (long)smoothOps[i].totalMs);
        newVal = constrain(newVal, 0, 127);
        if (newVal != smoothOps[i].lastSent) {
            sendMidiMessage(smoothOps[i].type, smoothOps[i].number, (uint8_t)newVal, smoothOps[i].channel);
            controls.getEncoder(i).value = (uint8_t)newVal;
            updateFader(i, newVal);
            smoothOps[i].lastSent = newVal;
        }
        if (done) smoothOps[i].active = false;
    }

    if (relSmooth.active) {
        unsigned long elapsed = now - relSmooth.startTime;
        bool done = elapsed >= relSmooth.totalMs;
        for (int i = 0; i < 8; ++i) {
            if (relSmooth.target[i] == 0) continue;
            int shouldHaveSent = done
                ? relSmooth.target[i]
                : (int)((long)relSmooth.target[i] * (long)elapsed / (long)relSmooth.totalMs);
            int delta = shouldHaveSent - relSmooth.sent[i];
            if (delta != 0) {
                if (controls.getEncoder(i).isFunction)
                    sendRelativeCC(MIDI_CC, controls.getEncoder(i).fnId, delta, 7, 0);
                else {
                    uint8_t ch  = controls.getEncoder(i).channel;
                    ControlMidiType t = controls.getEncoder(i).type;
                    uint8_t num = controls.getEncoder(i).number;
                    sendRelativeCC(t, num, delta, ch);
                }
                relSmooth.sent[i] = shouldHaveSent;
            }
        }
        if (done) relSmooth.active = false;
    }

    if (revertRelSmooth.active) {
        unsigned long elapsed = now - revertRelSmooth.startTime;
        bool done = elapsed >= revertRelSmooth.totalMs;
        for (int i = 0; i < 8; ++i) {
            if (revertRelSmooth.target[i] == 0) continue;
            int shouldHaveSent = done
                ? revertRelSmooth.target[i]
                : (int)((long)revertRelSmooth.target[i] * (long)elapsed / (long)revertRelSmooth.totalMs);
            int delta = shouldHaveSent - revertRelSmooth.sent[i];
            if (delta != 0) {
                if (controls.getEncoder(i).isFunction)
                    sendRelativeCC(MIDI_CC, controls.getEncoder(i).fnId, delta, 7, 0);
                else {
                    uint8_t ch  = controls.getEncoder(i).channel;
                    ControlMidiType t = controls.getEncoder(i).type;
                    uint8_t num = controls.getEncoder(i).number;
                    sendRelativeCC(t, num, delta, ch);
                }
                revertRelSmooth.sent[i] = shouldHaveSent;
            }
        }
        if (done) revertRelSmooth.active = false;
    }
}

void onSmoothStateUpdatedFromEditor() {
    if (settingsModeActive) drawSettingsPage();
}
