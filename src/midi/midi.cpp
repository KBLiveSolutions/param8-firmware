#include <Arduino.h>
#include <Adafruit_TinyUSB.h>
#include "pico/bootrom.h"
#include "midi.h"
#include "../core/controls.h"
#include "../core/actions.h"
#include "../core/version.h"
#include "../view/display.h"
#include "../view/leds.h"
#include "../core/jsonManager.h"
#include "../usb/serial_editor.h"

bool liveConnected = false;
bool isSysExContinued = false;
unsigned long liveConnectedTime = 0;
size_t sysExBufferSize = 0;
uint8_t sysExBuffer[SYSEX_BUFFER_SIZE];

void setupMIDI()
{
  USBDevice.setManufacturerDescriptor("KBD");
  USBDevice.setProductDescriptor("param8");
  usb_midi.setCableName(1, "DAW");
  usb_midi.setCableName(2, "User");
  usb_midi.begin();
  // Force re-enumeration so the host picks up the 2-cable MIDI descriptor.
  // TinyUSB_Device_Init() runs before setup(), so the device may already be
  // mounted when begin() is called here and the new interface won't show up
  // without a disconnect/reconnect cycle.
  if (TinyUSBDevice.mounted()) {
    TinyUSBDevice.detach();
    delay(100);
    TinyUSBDevice.attach();
  }
  // usb_midi.setHandleNoteOn([](uint8_t channel, uint8_t note, uint8_t velocity) {
  //   Serial.printf("Note On: Channel %d, Note %d, Velocity %d\n", channel, note, velocity);
  // });
  // usb_midi.setHandleNoteOff([](uint8_t channel, uint8_t note, uint8_t velocity) {
  //   Serial.printf("Note Off: Channel %d, Note %d, Velocity %d\n", channel, note, velocity);
  // });
  // USBMIDI.setHandleControlChange([](uint8_t channel, uint8_t control, uint8_t value) {
  //   Serial.printf("Control Change: Channel %d, Control %d, Value %d\n", channel, control, value);
  // });
  // usb_midi.setHandleProgramChange([](uint8_t channel, uint8_t program) {
  //   Serial.printf("Program Change: Channel %d, Program %d\n", channel, program);
  // });
}

// void sendMidiMessage(uint8_t type, uint8_t number, uint8_t value, uint8_t channel) {
//       switch (type) {
//         case MIDI_CC:
//             usb_midi.send(0xB0 | channel, number, value);
//             break;
//         case MIDI_NOTE:
//             usb_midi.sendNoteOn(number, value, channel);
//             delay(10);
//             usb_midi.send(0x80 | channel, number, value);
//             break;
//         case MIDI_PC:
//             usb_midi.send(0xC0 | channel, number);
//             break;
//     }
// }

void sendMidiMessage(uint8_t type, uint8_t number, uint8_t value, uint8_t channel, uint8_t forceCable)
{
  lastInputTime = millis();
  if (screenSaverActive)
  {
    screenSaverActive = false;
    showDisplay();
  }
  // cable 0 = DAW (global/device modes), cable 1 = User (user presets 0-23)
  uint8_t cable = (forceCable != 255) ? forceCable : ((controls.getPreset() >= 24) ? 0 : 1);
  uint8_t packet[4] = {0};
  switch (type)
  {
  case MIDI_NOTE:
    packet[0] = (cable << 4) | 0x09;
    packet[1] = (uint8_t)(0x90 | (channel & 0x0F));
    packet[2] = number;
    packet[3] = value;
    usb_midi.writePacket(packet);
    break;
  case MIDI_CC:
    packet[0] = (cable << 4) | 0x0B;
    packet[1] = (uint8_t)(0xB0 | (channel & 0x0F));
    packet[2] = number;
    packet[3] = value;
    usb_midi.writePacket(packet);
    break;
  case MIDI_PC:
    packet[0] = (cable << 4) | 0x0C;
    packet[1] = (uint8_t)(0xC0 | (channel & 0x0F));
    packet[2] = number & 0x7F;
    packet[3] = 0;
    usb_midi.writePacket(packet);
    break;
  case MIDI_AT:
    packet[0] = (cable << 4) | 0x0D;
    packet[1] = (uint8_t)(0xD0 | (channel & 0x0F));
    packet[2] = value & 0x7F;
    packet[3] = 0;
    usb_midi.writePacket(packet);
    break;
  case MIDI_PB:
    // number = LSB (7-bit), value = MSB (7-bit)
    packet[0] = (cable << 4) | 0x0E;
    packet[1] = (uint8_t)(0xE0 | (channel & 0x0F));
    packet[2] = number & 0x7F;
    packet[3] = value & 0x7F;
    usb_midi.writePacket(packet);
    break;
  }
}

void midiRead()
{
  int maxReads = 64;
  while (usb_midi.available() && --maxReads > 0)
  {
    uint8_t packet[MIDI_MAX_PACKET_SIZE];
    usb_midi.readPacket(packet);
    uint8_t cin = packet[0] & 0x0F;
    bool isSysExPacket = (cin >= 0x04 && cin <= 0x07);

    if (isSysExPacket)
    {
      if (cin == 0x04 && packet[1] == SYSEX_START_BYTE)
        handleSysExStart(packet);
      else if (isSysExContinued)
        handleSysExContinuation(packet);
      else
        clearSysExBuffer();
    }
    else
    {
      if (isSysExContinued)
        clearSysExBuffer();
      handleMIDIDAWMessage(packet);
    }
    lastInputTime = millis();
    if (screenSaverActive) {
      screenSaverActive = false;
      screenSaverJustWoke = true;
    }
  }
}

void handleMIDIDAWMessage(uint8_t *packet)
{
  uint8_t channel = (packet[1] & 0x0F);
  switch (packet[1] & 0xF0)
  {
  case 0x80: // Note off
  {
    uint8_t note = packet[2];
    onMidiValueChange(channel, note, 0);
    break;
  }
  case 0x90: // Note on
  {
    uint8_t note = packet[2];
    uint8_t velocity = packet[3];
    onMidiValueChange(channel, note, velocity);
    break;
  }
  case 0xB0: // Control change
  {
    uint8_t control = packet[2];
    uint8_t value = packet[3];
    onMidiValueChange(channel, control, value);
    break;
  }
  case 0xC0: // Program change
  {
    uint8_t program = packet[2] & 0x7F;
    if (program < 26) {
      controls.setPreset(program);
      json.save();
      updateFaderTitles();
      updateFaderValues();
      sendPresetSysEx(program);
      showDisplay();
      deviceLabelDirty = true;
      bankLabelDirty = true;
      drawDeviceBankLabels();
    }
    break;
  }
  case 0xE0: // Pitch Bend
  {
    uint16_t pitchBendValue = (packet[3] << 7) | packet[2];
    // Serial.print("Pitch Bend - Value: ");
    // Serial.print(pitchBendValue);
    break;
  }
  default:
    // Serial.print("Unknown MIDI message type ");
    break;
  }
}

void clearSysExBuffer()
{
  memset(sysExBuffer, 0, sizeof(sysExBuffer));
  sysExBufferSize = 0;
  isSysExContinued = false;
}

void handleSysExMessage(uint8_t *packet)
{
  for (size_t i = 1; i < MIDI_MAX_PACKET_SIZE; i++)
  {
    if (sysExBufferSize >= SYSEX_BUFFER_SIZE) {
      clearSysExBuffer();
      return;
    }
    sysExBuffer[sysExBufferSize++] = packet[i];
    if (packet[i] == SYSEX_END_BYTE)
    {
      onSysEx(sysExBuffer, sysExBufferSize);
      clearSysExBuffer();
      return;
    }
  }
}

void handleSysExStart(uint8_t *packet)
{
  clearSysExBuffer();
  handleSysExMessage(packet);
  if (sysExBufferSize > 0)
    isSysExContinued = true;
}

void handleSysExContinuation(uint8_t *packet)
{
  handleSysExMessage(packet);
}

void onMidiValueChange(uint8_t channel, uint8_t control, uint8_t value)
{
  if (value == 0 && channel != 7 && liveConnectedTime > 0 && millis() - liveConnectedTime < 500)
    return;
  if (isSelectingPreset()) {
    // During SHIFT_HOLD: silently capture function-button states on ch7 into
    // buttonState (no draw) so showDisplay() on shift release sees them.
    if (channel == 7) {
      for (int i = 0; i < 8; ++i) {
        MidiControl& btn = controls.getButtonShort(i);
        if (btn.isFunction && btn.fnId == control) {
          btn.value = value;
          faders[i]->buttonState = (value > 63);
        }
      }
    }
    return;
  }
  controls.onMidiValueChange(channel, control, value);
}

static unsigned long scriptWarningUntil = 0;
#define SCRIPT_REQUIRED_MAJOR 1
#define SCRIPT_REQUIRED_MINOR 1

void onSysEx(const uint8_t *sysex, size_t len, bool fromSerial)
{
  if (len < 4 || sysex[0] != 0xF0 || sysex[1] != 0x6F)
    return;

  uint8_t status_byte = sysex[2];

  if (status_byte == 0x2D) { reset_usb_boot(0, 0); return; }

  if (len < 5) return;
  uint8_t param_number = sysex[3];
  uint8_t staticOverlay = sysex[4];

  // Les caractères commencent maintenant à sysex[5], chaque caractère = 2 octets
  const uint8_t *char_data = sysex + 5;
  size_t char_data_len = len > 6 ? len - 6 : 0; // -6 pour F0, constructeur, status, param, staticOverlay, F7

  char ascii_string[32] = {0}; // 10 caractères max + \0
  decode_ascii_sysex(char_data, char_data_len, ascii_string, sizeof(ascii_string));

  // Gestion des différents status_byte
  switch (status_byte)
  {
  case 0:
    if (isSelectingPreset()) break;
    if (param_number < 8)
      {
        if (strlen(ascii_string) > 0)
        {
          faders[param_number]->setParamName(ascii_string);
        }
        else
        {
          faders[param_number]->setParamName("");
        }
      }
    else
    {        if (strlen(ascii_string) > 0)
        {
          faders[param_number-8]->setButtonName(ascii_string);
        }
        else
        {
          // String vide, passe une string vide
          faders[param_number-8]->setButtonName("");
        }

    }

    break;

  case 1:
    if (!isSelectingPreset())
      faders[param_number]->updateTitle(ascii_string);
    break;

  case 2:
    if (isSelectingPreset()) break;
    if (millis() < scriptWarningUntil) break;
    strncpy(bankLabel, ascii_string, sizeof(bankLabel));
    bankLabel[sizeof(bankLabel)-1] = '\0';
    bankLabelDirty = true;
    break;

  case 3:
    if (isSelectingPreset()) break;
    if (millis() < scriptWarningUntil) break;
    strncpy(deviceLabel, ascii_string, sizeof(deviceLabel));
    deviceLabel[sizeof(deviceLabel)-1] = '\0';
    deviceLabelDirty = true;
    break;

  case 5:
  {
    bool wasConnected = liveConnected;
    liveConnected = true;
    liveConnectedTime = millis();
    // Check script version: v1.1+ sends F0 6F 05 00 MAJOR MINOR F7 (len=7)
    bool scriptOk = (len >= 7) &&
                    ((sysex[4] > SCRIPT_REQUIRED_MAJOR) ||
                     (sysex[4] == SCRIPT_REQUIRED_MAJOR && sysex[5] >= SCRIPT_REQUIRED_MINOR));
    if (!scriptOk) {
      strncpy(deviceLabel, "Update script!", sizeof(deviceLabel));
      strncpy(bankLabel,   "",               sizeof(bankLabel));
      strncpy(trackLabel,  "v1.1 required",  sizeof(trackLabel));
      deviceLabelDirty = bankLabelDirty = trackLabelDirty = true;
      scriptWarningUntil = millis() + 8000;
      showDisplay();
    }
    uint8_t preset = controls.getPreset();
    sendPresetSysEx(preset);
    { uint8_t lockPkt[5] = {0xF0, 0x6F, 0x2A, (uint8_t)(deviceLocked ? 1 : 0), 0xF7};
      usb_midi.write(lockPkt, 5); }
    if (!wasConnected && scriptOk && !isSelectingPreset()) {
      if (preset == 25 || preset == 24) {
        updateFaderTitles();
      }
      showDisplay();
    }
    break;
  }
  case 6:
  {
    if (isSelectingPreset()) break;
    if (millis() < scriptWarningUntil) break;
    strncpy(trackLabel, ascii_string, sizeof(trackLabel));
    trackLabel[sizeof(trackLabel)-1] = '\0';
    trackLabelDirty = true;  // picked up by next timed updateDisplay()
    break;
  }
  case 7:
  {
    controls.getPresetControls(param_number);
    break;
  }
  case 13:
  {
    // Chaque contrôle utilise 3 octets: type, number, channel
    uint8_t preset = sysex[3];
    if (preset >= 24) break;
    param_number = sysex[4];
    // sysex[5]: editor type (0=CC, 1=CC14bit, 2=AT, 3=PB)
    uint8_t editorType = sysex[5];
    uint8_t number = sysex[6];
    uint8_t channel = sysex[7];
    uint8_t encMin = (len >= 11) ? sysex[9]  : 0;
    uint8_t encMax = (len >= 12) ? sysex[10] : 127;
    ControlMidiType encType;
    bool hiRes = false;
    switch (editorType) {
        case 1: encType = MIDI_CC; hiRes = true; break;
        case 2: encType = MIDI_AT; break;
        case 3: encType = MIDI_PB; break;
        default: encType = MIDI_CC; break;
    }
    bool isFunction = (len >= 13) ? sysex[11] != 0 : false;
    uint8_t fnId    = (len >= 14) ? sysex[12] : 0;
    controls.setEncoder(preset, param_number, encType, number, channel);
    controls.getEncoderAt(preset, param_number).hiRes = hiRes;
    controls.getEncoderAt(preset, param_number).minVal = encMin;
    controls.getEncoderAt(preset, param_number).maxVal = encMax;
    controls.getEncoderAt(preset, param_number).isFunction = isFunction;
    controls.getEncoderAt(preset, param_number).fnId = fnId;
    json.setEncoder(preset, param_number, (int)encType, (int)number, (int)channel, hiRes ? 1 : 0, encMin, encMax, isFunction ? 1 : 0, (int)fnId);
    break;
  }
  case 12:
  {
    // Structure : F0, constructeur, preset, status, type, control_number, channel, toggle, F7
    uint8_t preset = sysex[3];
    if (preset >= 24) break;
    param_number = sysex[4];
    ControlMidiType _type;
    switch (sysex[5]) {
      case 1:  _type = MIDI_NOTE; break;
      case 2:  _type = MIDI_PC;   break;
      default: _type = MIDI_CC;   break;
    }
    uint8_t control = sysex[6];
    uint8_t channel = sysex[7];
    uint8_t pressMode = sysex[8] < 3 ? sysex[8] : 0;
    uint8_t btnMin   = (len >= 11) ? sysex[9]  : 0;
    uint8_t btnMax   = (len >= 12) ? sysex[10] : 127;
    bool isFunction  = (len >= 13) ? sysex[11] != 0 : false;
    uint8_t fnId     = (len >= 14) ? sysex[12] : 0;
    controls.setButtonShort(preset, param_number, _type, control, channel, pressMode);
    controls.getButtonShortAt(preset, param_number).minVal = btnMin;
    controls.getButtonShortAt(preset, param_number).maxVal = btnMax;
    controls.getButtonShortAt(preset, param_number).isFunction = isFunction;
    controls.getButtonShortAt(preset, param_number).fnId = fnId;
    JsonArray arr = json.getDoc()[String(preset)]["buttons_short"][String(param_number)].to<JsonArray>();
    arr.add(static_cast<int>(_type));
    arr.add(static_cast<int>(control));
    arr.add(static_cast<int>(channel));
    arr.add((int)btnMin);
    arr.add((int)btnMax);
    arr.add(isFunction ? 1 : 0);
    arr.add((int)fnId);
    json.setButtonToggleMode(preset, param_number, (int)pressMode);
    break;
  }
  case 14:
  {
    uint8_t layout = sysex[3];
    if (layout <= 2) {
      faderLayout = static_cast<FaderLayout>(layout);
      json.setLayout(layout);
      json.save();
      uint8_t preset = controls.getPreset();
      if (preset < 24) {
        updateFaderTitles();
      }
      updateFaderValues();
      showDisplay();
      deviceLabelDirty = true;
      bankLabelDirty = true;
      drawDeviceBankLabels();
    }
    break;
  }
  case 15:
  {
    // Control name: F0 6F 0F <preset> <param> <isButton> <ascii chars...> F7
    uint8_t preset = sysex[3];
    uint8_t idx = sysex[4];
    uint8_t isButton = sysex[5];
    if (preset > 25 || idx >= 8) break;

    char name[20] = {0};
    size_t nameLen = 0;
    for (size_t j = 6; j < len - 1 && nameLen < 19; j++) {
      name[nameLen++] = (char)sysex[j];
    }
    name[nameLen] = '\0';

    MidiControl& ctrl = isButton
      ? controls.getButtonShortAt(preset, idx)
      : controls.getEncoderAt(preset, idx);
    strncpy(ctrl.controlName, name, sizeof(ctrl.controlName) - 1);

    if (preset == 24) {
      const char* jsonKey = isButton ? "btn_names" : "enc_names";
      json.getDoc()[String(preset)][jsonKey][String(idx)] = name;
      json.save();
    }

    if (preset == controls.getPreset() && !isSelectingPreset()) {
      updateFaderTitles();
      showDisplay();
    }
    break;
  }
  case 0x11:
  {
    uint8_t preset = sysex[3];
    if (preset >= 24) break;
    char name[20] = {0};
    size_t nameLen = 0;
    for (size_t j = 4; j < len - 1 && nameLen < 19; j++) {
      name[nameLen++] = (char)sysex[j];
    }
    name[nameLen] = '\0';
    controls.setPresetName(preset, name);
    json.getDoc()[String(preset)]["preset_name"] = name;
    break;
  }
  case 18:
  {
    // Set watcher flag: F0 6F 12 <preset> <idx> <on/off> F7
    uint8_t preset = sysex[3];
    uint8_t idx = sysex[4];
    uint8_t on = sysex[5];
    if (preset < 24 && idx < 8) {
      MidiControl& enc = controls.getEncoderAt(preset, idx);
      enc.hasWatcher = on != 0;
      if (!on) {
        enc.controlName[0] = '\0';
        if (preset == controls.getPreset() && !isSelectingPreset()) {
          updateFaderTitles();
          showDisplay();
        }
      }
    }
    break;
  }
  case 16:
  {
    // Screensaver timeout: F0 6F 10 <high7> <low7> F7
    uint16_t seconds = ((uint16_t)(sysex[3] & 0x7F) << 7) | (sysex[4] & 0x7F);
    screenSaverDelay = (unsigned long)seconds * 1000UL;
    json.getDoc()["screensaver"] = seconds;
    json.save();
    if (screenSaverDelay == 0 && screenSaverActive) {
      screenSaverActive = false;
      showDisplay();
    }
    onSmoothStateUpdatedFromEditor();  // redraws settings page if active
    break;
  }
  case 0x1B:
  {
    uint8_t val = sysex[3] & 0x7F;
    setBrightness(val);
    json.getDoc()["brightness"] = val;
    json.save();
    onSmoothStateUpdatedFromEditor();  // redraws settings page if active
    break;
  }
  case 0x13:
  {
    // Requête de version firmware depuis l'éditeur : F0 6F 13 .. F7
    uint8_t reply[7] = { 240, 111, 0x14, FW_VERSION_MAJOR, FW_VERSION_MINOR, FW_VERSION_PATCH, 247 };
    usb_midi.write(reply, 7);
    serialEditorSend(reply, 7);
    // Send current display settings so editor reflects device state on connect
    uint8_t brPkt[5] = {0xF0, 0x6F, 0x1B, brightnessLevel, 0xF7};
    serialEditorSend(brPkt, 5);
    uint16_t sec = (uint16_t)(screenSaverDelay / 1000UL);
    uint8_t ssPkt[6] = {0xF0, 0x6F, 0x10, (uint8_t)((sec >> 7) & 0x7F), (uint8_t)(sec & 0x7F), 0xF7};
    serialEditorSend(ssPkt, 6);
    uint8_t layoutPkt[5] = {0xF0, 0x6F, 0x0E, (uint8_t)faderLayout, 0xF7};
    serialEditorSend(layoutPkt, 5);
    uint8_t ledPkt[5] = {0xF0, 0x6F, 0x29, ledsDimOff ? 1u : 0u, 0xF7};
    serialEditorSend(ledPkt, 5);
    uint8_t dlPkt[5] = {0xF0, 0x6F, 0x2A, deviceLocked ? 1u : 0u, 0xF7};
    serialEditorSend(dlPkt, 5);
    uint8_t speedPkt[5] = {0xF0, 0x6F, 0x2E, encoderSpeedIndex, 0xF7};
    serialEditorSend(speedPkt, 5);
    break;
  }
  case 0x1C:
  {
    // Set global encoder fnId: F0 6F 1C <idx> <fnId> F7  (from editor via serial)
    uint8_t idx  = sysex[3];
    uint8_t fnId = sysex[4];
    if (idx >= 8) break;
    uint8_t oldFnId = controls.getEncoderAt(24, idx).fnId;
    // Swap: if another slot already has fnId, give it this slot's old fnId
    for (int j = 0; j < 8; ++j) {
      if (j != idx && controls.getEncoderAt(24, j).fnId == fnId) {
        controls.getEncoderAt(24, j).fnId = oldFnId;
        json.getDoc()["global"]["enc"][String(j)] = oldFnId;
        if (fromSerial) {
          uint8_t swapPkt[6] = { 0xF0, 0x6F, 0x1C, (uint8_t)j, oldFnId, 0xF7 };
          usb_midi.write(swapPkt, 6);
        }
        break;
      }
    }
    controls.getEncoderAt(24, idx).fnId = fnId;
    json.getDoc()["global"]["enc"][String(idx)] = fnId;
    if (fromSerial) {
      uint8_t fwdPkt[6] = { 0xF0, 0x6F, 0x1C, idx, fnId, 0xF7 };
      usb_midi.write(fwdPkt, 6);
      if (controls.getPreset() == 24) {
        updateFaderTitles();
        showDisplay();
      }
    }
    break;
  }
  case 0x1D:
  {
    // Set global button fnId: F0 6F 1D <idx> <fnId> F7  (from editor via serial)
    uint8_t idx  = sysex[3];
    uint8_t fnId = sysex[4];
    if (idx >= 8) break;
    controls.getButtonShortAt(24, idx).fnId = fnId;
    json.getDoc()["global"]["btn"][String(idx)] = fnId;
    if (fromSerial) {
      // Forward to Python script so Live can re-sync button LEDs
      uint8_t fwdPkt[6] = { 0xF0, 0x6F, 0x1D, idx, fnId, 0xF7 };
      usb_midi.write(fwdPkt, 6);
    }
    break;
  }
  case 0x1E:
  {
    if (len == 7) {
      // BPM from Live: F0 6F 1E <b2> <b1> <b0> F7  (BPM*100 as 21-bit, 7 bits each)
      uint32_t cents = ((uint32_t)(sysex[3] & 0x7F) << 14)
                     | ((uint32_t)(sysex[4] & 0x7F) << 7)
                     |  (uint32_t)(sysex[5] & 0x7F);
      if (cents > 0) liveBpmCents = cents;
    } else {
      // Request global fnIds from editor: F0 6F 1E 00 F7
      // Reply via serial only — never via USB MIDI to avoid triggering Live's song-position handler
      for (int i = 0; i < 8; i++) {
        uint8_t encPkt[6] = { 240, 111, 0x1C, (uint8_t)i, controls.getEncoderAt(24, i).fnId, 247 };
        serialEditorSend(encPkt, 6);
        delay(2);
        uint8_t btnPkt[6] = { 240, 111, 0x1D, (uint8_t)i, controls.getButtonShortAt(24, i).fnId, 247 };
        serialEditorSend(btnPkt, 6);
        delay(2);
      }
      {
        uint8_t labPkt[9] = { 240, 111, 0x28, 24,
          controls.getLabelConfig(24, 0), controls.getLabelConfig(24, 1),
          controls.getLabelConfig(24, 2), controls.getLabelConfig(24, 3), 247 };
        serialEditorSend(labPkt, 9);
      }
    }
    break;
  }
  case 0x1F:
  {
    // Quantized param: F0 6F 1F <fader_idx 0-7> <num_items> F7
    // num_items=0 or 1 clears quantized mode; ≥2 activates it
    if (param_number >= 8) break;
    faders[param_number]->setQuantized(staticOverlay);
    break;
  }
  case 0x20:
  {
    // Assign DAW function to all user presets: F0 6F 20 <isButton> <idx> <fnId> [name bytes] F7
    uint8_t isButton = sysex[3];
    uint8_t idx      = sysex[4];
    uint8_t fnId     = sysex[5];
    if (idx >= 8) break;
    char name[12] = {0};
    size_t nameLen = 0;
    for (size_t j = 6; j < len - 1 && nameLen < 11; j++)
      name[nameLen++] = (char)sysex[j];
    const char* jsonNameKey = isButton ? "btn_names" : "enc_names";
    for (uint8_t p = 0; p < 24; p++) {
      if (isButton) {
        MidiControl& btn = controls.getButtonShortAt(p, idx);
        btn.isFunction = true;
        btn.fnId = fnId;
        if (nameLen > 0) strncpy(btn.controlName, name, sizeof(btn.controlName) - 1);
        JsonArray arr = json.getDoc()[String(p)]["buttons_short"][String(idx)].to<JsonArray>();
        arr.add(static_cast<int>(btn.type));
        arr.add(static_cast<int>(btn.number));
        arr.add(static_cast<int>(btn.channel));
        arr.add((int)btn.minVal);
        arr.add((int)btn.maxVal);
        arr.add(1);
        arr.add((int)fnId);
        json.setButtonToggleMode(p, idx, (int)btn.pressMode);
      } else {
        MidiControl& enc = controls.getEncoderAt(p, idx);
        enc.isFunction = true;
        enc.fnId = fnId;
        if (nameLen > 0) strncpy(enc.controlName, name, sizeof(enc.controlName) - 1);
        json.setEncoder(p, idx, (int)enc.type, (int)enc.number, (int)enc.channel,
                        enc.hiRes ? 1 : 0, enc.minVal, enc.maxVal, 1, (int)fnId);
      }
      if (nameLen > 0) json.getDoc()[String(p)][jsonNameKey][String(idx)] = name;
    }
    json.save();
    uint8_t cur = controls.getPreset();
    if (cur < 24) { updateFaderTitles(); showDisplay(); }
    break;
  }
  case 0x23:
  {
    // BPM sync: F0 6F 23 <b2> <b1> <b0> F7  (BPM*100 as 21-bit, 7 bits each)
    if (len < 7) break;
    uint32_t cents = ((uint32_t)(sysex[3] & 0x7F) << 14)
                   | ((uint32_t)(sysex[4] & 0x7F) << 7)
                   |  (uint32_t)(sysex[5] & 0x7F);
    if (cents > 0) liveBpmCents = cents;
    break;
  }
  case 0x24:
  {
    // Set latch smooth: F0 6F 24 <level> <syncMode 0/1> <syncStep 0-7> F7
    if (len < 7) break;
    latchSmoothLevel    = sysex[3] & 0x7F;
    latchSmoothSync     = (sysex[4] & 0x7F) != 0;
    latchSmoothSyncStep = constrain((int)(sysex[5] & 0x7F), 0, 7);
    json.getDoc()["latchSmooth"]         = (int)latchSmoothLevel;
    json.getDoc()["latchSmoothSync"]     = (bool)latchSmoothSync;
    json.getDoc()["latchSmoothSyncStep"] = (int)latchSmoothSyncStep;
    json.save();
    onSmoothStateUpdatedFromEditor();
    break;
  }
  case 0x25:
  {
    // Set revert smooth: F0 6F 25 <level> <syncMode 0/1> <syncStep 0-7> F7
    if (len < 7) break;
    revertSmoothLevel    = sysex[3] & 0x7F;
    revertSmoothSync     = (sysex[4] & 0x7F) != 0;
    revertSmoothSyncStep = constrain((int)(sysex[5] & 0x7F), 0, 7);
    json.getDoc()["revertSmooth"]         = (int)revertSmoothLevel;
    json.getDoc()["revertSmoothSync"]     = (bool)revertSmoothSync;
    json.getDoc()["revertSmoothSyncStep"] = (int)revertSmoothSyncStep;
    json.save();
    onSmoothStateUpdatedFromEditor();
    break;
  }
  case 0x26:
  {
    // Request smooth state → reply with 0x24 and 0x25
    uint8_t lPkt[7] = {0xF0, 0x6F, 0x24, latchSmoothLevel, (uint8_t)(latchSmoothSync ? 1 : 0), latchSmoothSyncStep, 0xF7};
    usb_midi.write(lPkt, 7);
    serialEditorSend(lPkt, 7);
    uint8_t rPkt[7] = {0xF0, 0x6F, 0x25, revertSmoothLevel, (uint8_t)(revertSmoothSync ? 1 : 0), revertSmoothSyncStep, 0xF7};
    usb_midi.write(rPkt, 7);
    serialEditorSend(rPkt, 7);
    break;
  }
  case 0x27:
  {
    // Explicit save-to-flash from editor (sent after a full preset Send)
    json.save();
    if (!isSelectingPreset()) { updateFaderTitles(); showDisplay(); }
    if (fromSerial) {
      uint8_t pkt[5] = { 0xF0, 0x6F, 0x27, 0x00, 0xF7 };
      usb_midi.write(pkt, 5);
    }
    break;
  }
  case 0x29:
  {
    // LED dim-off: F0 6F 29 <0|1> F7
    ledsDimOff = sysex[3] != 0;
    json.getDoc()["ledsDimOff"] = (bool)ledsDimOff;
    json.save();
    applyLedDimOff();
    break;
  }
  case 0x28:
  {
    // Label config: F0 6F 28 <preset> <l0> <l1> <l2> <l3> F7
    if (len < 9) break;
    uint8_t lPreset = sysex[3];
    if (lPreset > 24) break;
    for (uint8_t slot = 0; slot < 4; slot++) {
      uint8_t val = sysex[4 + slot] & 0x07;
      controls.setLabelConfig(lPreset, slot, val);
      if (lPreset < 24)
        json.getDoc()[String(lPreset)]["labels"][slot] = (int)val;
      else
        json.getDoc()["global"]["labels"][slot] = (int)val;
    }
    if (lPreset == controls.getPreset()) {
      for (int i = 0; i < 4; i++)
        currentLabelConfig[i] = controls.getLabelConfig(lPreset, i);
      deviceLabelDirty = bankLabelDirty = trackLabelDirty = presetLabelDirty = true;
    }
    break;
  }
  case 0x2A:
  {
    // Device lock state: F0 6F 2A <0|1> F7
    if (len < 4) break;
    setDeviceLockState(sysex[3] != 0);
    if (fromSerial) {
      // Forward to Python script so Live follows the editor change
      uint8_t fwdPkt[5] = {0xF0, 0x6F, 0x2A, (uint8_t)(sysex[3] & 0x01), 0xF7};
      usb_midi.write(fwdPkt, 5);
    }
    break;
  }
  case 0x2B:
  {
    // Request device button config: F0 6F 2B 00 F7
    // Reply via serial with 0x2C for each configurable button (indices 2 and 3)
    for (uint8_t i = 2; i <= 3; i++) {
      uint8_t pkt[6] = { 0xF0, 0x6F, 0x2C, i, controls.getButtonShortAt(25, i).fnId, 0xF7 };
      serialEditorSend(pkt, 6);
      delay(2);
    }
    break;
  }
  case 0x2C:
  {
    // Set device button fnId: F0 6F 2C <idx> <fnId> F7
    uint8_t idx  = sysex[3];
    uint8_t fnId = sysex[4];
    if (idx != 2 && idx != 3) break;
    controls.getButtonShortAt(25, idx).fnId = fnId;
    json.getDoc()["device"]["btn"][String(idx)] = (int)fnId;
    json.save();
    break;
  }
  case 0x2D:
    // Reboot to UF2 bootloader (BOOTSEL): F0 6F 2D F7
    reset_usb_boot(0, 0);
    break;
  case 0x2E:
  {
    // Encoder speed index: F0 6F 2E <0-5> F7
    if (len < 4) break;
    encoderSpeedIndex = (uint8_t)constrain((int)sysex[3], 0, 5);
    json.getDoc()["encoderSpeed"] = (int)encoderSpeedIndex;
    json.save();
    break;
  }
  default:
    break;
  }
}

void decode_ascii_sysex(const uint8_t *data, size_t len, char *out, size_t out_len)
{
  size_t out_idx = 0;
  for (size_t i = 0; i + 1 < len && out_idx + 1 < out_len; i += 2)
  {
    uint8_t type = data[i];
    uint8_t val = data[i + 1];
    char c = '_'; // Par défaut

    if (type == 0 && val <= 94)
    {
      c = (char)(val + 32); // ASCII standard
    }
    else if (type == 1 && val <= 127)
    {
      c = (char)(val + 128); // ASCII étendu
    }
    out[out_idx++] = c;
  }
  out[out_idx] = '\0';
}