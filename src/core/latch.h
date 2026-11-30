#pragma once
#include <Arduino.h>

#define MAX_LATCH_EVENTS 256

extern bool latchPressed;
extern bool latchHeld;
extern bool revertMode;
extern bool latchPendingActivation;
extern unsigned long lastLatchPressTime;
extern uint8_t latchEncoderEvents[8][MAX_LATCH_EVENTS];
extern uint8_t latchEncoderEventCount[8];
extern uint8_t latchAbsoluteValue[8];
extern bool    latchAbsoluteChanged[8];
extern uint8_t revertAbsoluteOriginal[8];
extern bool    revertAbsoluteChanged[8];
extern bool    namingPendingConfirm;
extern unsigned long namingConfirmTime;
extern int     latchRelAccum[8];
extern uint8_t latchOriginalValue[8];

void onLatchPress();
void onLatchRelease();
void checkLatchPending();
void releaseLatchAndSend();
void sendRevertEvents();
void setRevertModeLed(bool on);
