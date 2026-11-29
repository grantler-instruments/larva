#include <MqttMidi.h>
#include <MqttMidiSettings.h>

// Potentiometer on an ADC pin → MIDI CC 1 (mod wheel).
// Button on a digital pin (active low, internal pull-up) → note 60 (C4).
// On many ESP32 boards GPIO 0 is the BOOT button.
constexpr int POT_PIN = 10;
constexpr int BUTTON_PIN = 16;

constexpr byte MIDI_CHANNEL = 1;
constexpr byte CC_NUMBER = 1;
constexpr byte NOTE_NUMBER = 60;
constexpr byte NOTE_VELOCITY = 100;
constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;

#if defined(ESP32)
constexpr int ANALOG_MAX = 4095;
#else
constexpr int ANALOG_MAX = 1023;
#endif

MqttMidi MIDI;

MqttMidiSettings settings;

int lastCcValue = -1;
bool lastButtonPressed = false;
bool stableButtonPressed = false;
uint32_t lastButtonChangeMs = 0;

void onMqttConnect() {
  Serial.println("Connected to MQTT broker");
}

void onMqttDisconnect() {
  Serial.println("Disconnected from MQTT broker");
}

void setup() {
  Serial.begin(115200);

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(POT_PIN, INPUT);

  MIDI.setHandleConnect(onMqttConnect);
  MIDI.setHandleDisconnect(onMqttDisconnect);

  // Settings come from flash; set them over serial (115200 baud), e.g.:
  //   ssid studio-wifi / pass secret / host 192.168.1.10 / prefix remote / save
  if (!settings.load() || !settings.complete()) {
    Serial.println("Not configured. Send settings over serial:");
    settings.printHelp(Serial);
  } else if (!MIDI.begin(settings.config())) {
    Serial.println("Invalid MQTT MIDI configuration");
  }
}

void pollPotentiometer() {
  const int raw = analogRead(POT_PIN);
  const int ccValue = map(raw, 0, ANALOG_MAX, 0, 127);
  if (ccValue == lastCcValue) {
    return;
  }

  lastCcValue = ccValue;
  Serial.printf("CC: control=%u value=%u\n", CC_NUMBER, ccValue);
  MIDI.sendControlChange(CC_NUMBER, ccValue, MIDI_CHANNEL);
}

void pollButton() {
  const bool pressed = digitalRead(BUTTON_PIN) == LOW;
  const uint32_t now = millis();

  if (pressed != lastButtonPressed) {
    lastButtonChangeMs = now;
    lastButtonPressed = pressed;
  }

  if ((now - lastButtonChangeMs) < BUTTON_DEBOUNCE_MS) {
    return;
  }

  if (pressed == stableButtonPressed) {
    return;
  }

  stableButtonPressed = pressed;
  if (pressed) {
    Serial.printf("Note on: note=%u velocity=%u\n", NOTE_NUMBER, NOTE_VELOCITY);
    MIDI.sendNoteOn(NOTE_NUMBER, NOTE_VELOCITY, MIDI_CHANNEL);
  } else {
    Serial.printf("Note off: note=%u\n", NOTE_NUMBER);
    MIDI.sendNoteOff(NOTE_NUMBER, 0, MIDI_CHANNEL);
  }
}

void loop() {
  settings.handleSerial(Serial);
  MIDI.loop();
  pollPotentiometer();
  pollButton();
}
