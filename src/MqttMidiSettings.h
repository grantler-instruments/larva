#pragma once

// Persistent device settings for MqttMidi, configured over a serial line.
//
// Commands (one per line, value is the rest of the line):
//   ssid <name>        Wi-Fi network
//   pass <password>    Wi-Fi password
//   host <host>        MQTT broker host
//   port <number>      MQTT broker port (default 1883)
//   prefix <prefix>    topic prefix
//   id <client-id>     MQTT client id
//   user <name>        MQTT username (empty to clear)
//   mqttpass <pass>    MQTT password (empty to clear)
//   show               print settings (passwords masked)
//   save               store settings in flash and restart
//   clear              erase stored settings and restart
//   help               list commands
//
// Settings are stored unencrypted in flash (NVS on ESP32, EEPROM on ESP8266).

#include <Arduino.h>

#include "MqttMidi.h"

class MqttMidiSettings {
 public:
  // Loads stored settings. Returns true if a stored configuration was found.
  bool load();
  bool save();
  bool clear();

  // True when the minimum required fields (broker host, topic prefix) are set.
  bool complete() const;

  // Config pointing into this object's buffers; valid while this object lives.
  MqttMidiConfig config() const;

  // Non-blocking: reads available characters, runs complete lines.
  // Call every loop(). `save` and `clear` restart the device.
  void handleSerial(Stream &stream);

  void printHelp(Print &out) const;
  void printSettings(Print &out) const;

 private:
  struct Data {
    uint32_t magic;
    char ssid[33];
    char wifiPassword[65];
    char brokerHost[65];
    uint16_t brokerPort;
    char topicPrefix[65];
    char clientId[33];
    char mqttUsername[65];
    char mqttPassword[65];
  };

  static constexpr uint32_t kMagic = 0x4c525631;  // "LRV1"
  static constexpr size_t kLineBufferSize = 96;

  Data data_ = defaults();
  char line_[kLineBufferSize] = {};
  size_t lineLength_ = 0;

  static Data defaults();
  void runCommand(char *line, Print &out);
};
