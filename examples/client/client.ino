#include <MqttMidi.h>
#include <MqttMidiSettings.h>

// The library owns Wi-Fi and MQTT; the sketch only configures the device and
// works with MIDI messages.
MqttMidi MIDI;

MqttMidiSettings settings;

void onNoteOn(byte channel, byte note, byte velocity) {
  Serial.printf("Note on: channel=%u note=%u velocity=%u\n", channel, note, velocity);
  // render sounds, or turn on leds, or whatever

  // Events received from remote/in/... are emitted on remote/out/....
  // MIDI.sendNoteOn(note, velocity, channel);
}

void onMqttConnect() {
  Serial.println("Connected to MQTT broker");
}

void onMqttDisconnect() {
  Serial.println("Disconnected from MQTT broker");
}

void setup() {
  Serial.begin(115200);

  MIDI.setHandleNoteOn(onNoteOn);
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

void loop() {
  settings.handleSerial(Serial);
  MIDI.loop();
}
