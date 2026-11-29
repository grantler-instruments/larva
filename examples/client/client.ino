#include <MqttMidi.h>
#include <MqttMidiSettings.h>

// The library owns Wi-Fi and MQTT; the sketch only configures the device and
// works with MIDI messages.
MqttMidi MIDI;

MqttMidiSettings settings;

void onNoteOn(byte channel, byte note, byte velocity) {
  Serial.printf("Note on: channel=%u note=%u velocity=%u\n", channel, note, velocity);
  // render sounds, or turn on leds, or whatever

  // The device listens on {prefix}/in/... and {prefix}/out/... and sends on
  // {prefix}/out/.... Don't echo received notes back with sendNoteOn on the
  // same prefix: the device would hear its own message and loop.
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

  // Settings live in flash. Open the serial monitor (115200 baud) and press
  // Enter to start the setup wizard, or send "setup" to change them later.
  settings.load();
  if (settings.complete() && !MIDI.begin(settings.config())) {
    Serial.println("Invalid MQTT MIDI configuration");
  }
}

void loop() {
  settings.handleSerial(Serial);
  MIDI.loop();
}
