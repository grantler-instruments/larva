#pragma once

#include <Arduino.h>
#include <Client.h>
#include <MQTT.h>

#if defined(ESP32)
#include <WiFi.h>
#define MQTT_MIDI_HAS_WIFI_STATION 1
#elif defined(ESP8266)
#include <ESP8266WiFi.h>
#define MQTT_MIDI_HAS_WIFI_STATION 1
#else
#define MQTT_MIDI_HAS_WIFI_STATION 0
#endif

struct MqttMidiConfig {
  const char *ssid = nullptr;
  const char *wifiPassword = nullptr;
  const char *brokerHost = nullptr;
  uint16_t brokerPort = 1883;
  const char *topicPrefix = nullptr;
  const char *clientId = "mqtt-midi-arduino";
  const char *mqttUsername = nullptr;
  const char *mqttPassword = nullptr;
};

class MqttMidi {
 public:
#if MQTT_MIDI_HAS_WIFI_STATION
  MqttMidi();
#endif
  explicit MqttMidi(Client &network);

  bool begin(const MqttMidiConfig &config);
  void loop();
  bool connected();

  bool sendNoteOn(byte note, byte velocity, byte channel);
  bool sendNoteOff(byte note, byte velocity, byte channel);
  bool sendControlChange(byte control, byte value, byte channel);
  bool sendProgramChange(byte program, byte channel);
  bool sendPitchBend(int16_t value, byte channel);
  bool sendPitchBendRaw(uint16_t value, byte channel);
  bool sendClock();
  bool sendStart();
  bool sendStop();
  bool sendContinue();
  bool sendSysex(const uint8_t *data, size_t length);

  void setHandleNoteOn(void (*callback)(byte channel, byte note, byte velocity));
  void setHandleNoteOff(void (*callback)(byte channel, byte note, byte velocity));
  void setHandleControlChange(void (*callback)(byte channel, byte control, byte value));
  void setHandleProgramChange(void (*callback)(byte channel, byte program));
  void setHandlePitchBend(void (*callback)(byte channel, int value));
  void setHandleClock(void (*callback)());
  void setHandleStart(void (*callback)());
  void setHandleStop(void (*callback)());
  void setHandleContinue(void (*callback)());
  void setHandleConnect(void (*callback)());
  void setHandleDisconnect(void (*callback)());

 private:
  enum class EventType : uint8_t { NoteOn, NoteOff, ControlChange, ProgramChange, PitchBend, Clock, Start, Stop, Continue };
  struct Event {
    EventType type;
    byte channel;
    byte first;
    int value;
  };

  static constexpr size_t kQueueCapacity = 16;
  static constexpr uint32_t kReconnectIntervalMs = 5000;

#if MQTT_MIDI_HAS_WIFI_STATION
  WiFiClient ownedNetwork_;
#endif
  Client *network_;
  MQTTClient mqtt_;
  MqttMidiConfig config_;
  bool hasConfig_ = false;
  bool previouslyConnected_ = false;
  uint32_t lastConnectAttemptMs_ = 0;
  Event queue_[kQueueCapacity];
  size_t queueHead_ = 0;
  size_t queueSize_ = 0;

  void (*onNoteOn_)(byte channel, byte note, byte velocity) = nullptr;
  void (*onNoteOff_)(byte channel, byte note, byte velocity) = nullptr;
  void (*onControlChange_)(byte channel, byte control, byte value) = nullptr;
  void (*onProgramChange_)(byte channel, byte program) = nullptr;
  void (*onPitchBend_)(byte channel, int value) = nullptr;
  void (*onClock_)() = nullptr;
  void (*onStart_)() = nullptr;
  void (*onStop_)() = nullptr;
  void (*onContinue_)() = nullptr;
  void (*onConnect_)() = nullptr;
  void (*onDisconnect_)() = nullptr;

  bool networkReady() const;
  void connectMqtt();
  void subscribeToMidiTopics();
  bool publish(const char *kind, byte channel, int first, const uint8_t *payload, size_t payloadLength);
  bool publishSystem(const char *kind);
  void handleMqttMessage(char topic[], char bytes[], int length);
  void enqueue(Event event);
  void dispatchQueuedEvents();
  bool parseTopic(const char *topic, Event &event) const;
  static bool validChannel(byte channel);
  static bool validSevenBit(byte value);
};
