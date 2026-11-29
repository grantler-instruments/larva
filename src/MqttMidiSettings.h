#pragma once

// Persistent device settings for MqttMidi with an interactive serial setup wizard.
//
// Open the serial monitor (newline or CR+LF line ending). An unconfigured
// device keeps printing a hint; press Enter to start the wizard. It asks for
// each setting in turn, then saves to flash and restarts.
//
// Commands outside the wizard:
//   setup   run the wizard (Enter keeps a value, '-' clears optional values)
//   show    print settings (passwords masked)
//   clear   erase stored settings and restart
//   help    list commands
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

  // Non-blocking: reads available characters and drives the wizard/commands.
  // Call every loop().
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

  enum class Step : uint8_t {
    Idle,
    Ssid,
    WifiPassword,
    Host,
    Port,
    Prefix,
    ClientId,
    Username,
    MqttPassword,
    Confirm,
  };

  static constexpr uint32_t kMagic = 0x4c525631;  // "LRV1"
  static constexpr size_t kLineBufferSize = 96;
  static constexpr uint32_t kHintIntervalMs = 5000;

  Data data_ = defaults();
  Data draft_ = defaults();
  Step step_ = Step::Idle;
  char line_[kLineBufferSize] = {};
  size_t lineLength_ = 0;
  bool lineOverflow_ = false;
  bool lastWasCr_ = false;
  uint32_t lastHintMs_ = 0;
  bool hintShown_ = false;

  static Data defaults();
  static void printData(const Data &data, Print &out);
  void handleLine(char *line, Print &out);
  void runCommand(const char *line, Print &out);
  void startWizard(Print &out);
  void prompt(Print &out) const;
  void answer(char *line, Print &out);
  void advance(Print &out);
};
