#include <MqttMidi.h>
#include "credentials.h"

// The library owns Wi-Fi and MQTT; the sketch only configures the device and
// works with MIDI messages.
MqttMidi MIDI;

const MqttMidiConfig config = {
    WIFI_SSID,
    WIFI_PASSWORD,
    MQTT_BROKER_HOST,
    MQTT_BROKER_PORT,
    MQTT_TOPIC_PREFIX,
    MQTT_CLIENT_ID,
};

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

  if (!MIDI.begin(config)) {
    Serial.println("Invalid MQTT MIDI configuration");
  }
}

void loop() {
  MIDI.loop();
}
