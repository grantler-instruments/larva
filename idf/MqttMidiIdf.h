#pragma once

// Native ESP-IDF backend for larva (no Arduino core required).
// Mirrors the Arduino MqttMidi API. The application is responsible for
// bringing up the network (esp_netif / Wi-Fi / Ethernet) before begin().

#include <cstddef>
#include <cstdint>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "mqtt_client.h"

#include "MqttMidiProtocol.h"

struct MqttMidiConfig {
  const char *brokerHost = nullptr;
  uint16_t brokerPort = 1883;
  const char *topicPrefix = nullptr;
  const char *clientId = "mqtt-midi-idf";
  const char *mqttUsername = nullptr;
  const char *mqttPassword = nullptr;
};

class MqttMidi {
 public:
  MqttMidi() = default;
  ~MqttMidi();
  MqttMidi(const MqttMidi &) = delete;
  MqttMidi &operator=(const MqttMidi &) = delete;

  // Starts the MQTT client. esp-mqtt reconnects automatically.
  bool begin(const MqttMidiConfig &config);
  // Call regularly from your own task: dispatches callbacks on the calling task.
  void loop();
  bool connected() const;

  bool sendNoteOn(uint8_t note, uint8_t velocity, uint8_t channel);
  bool sendNoteOff(uint8_t note, uint8_t velocity, uint8_t channel);
  bool sendControlChange(uint8_t control, uint8_t value, uint8_t channel);
  bool sendProgramChange(uint8_t program, uint8_t channel);
  bool sendPitchBend(int16_t value, uint8_t channel);
  bool sendPitchBendRaw(uint16_t value, uint8_t channel);
  bool sendClock();
  bool sendStart();
  bool sendStop();
  bool sendContinue();
  bool sendSysex(const uint8_t *data, size_t length);

  void setHandleNoteOn(void (*callback)(uint8_t channel, uint8_t note, uint8_t velocity));
  void setHandleNoteOff(void (*callback)(uint8_t channel, uint8_t note, uint8_t velocity));
  void setHandleControlChange(void (*callback)(uint8_t channel, uint8_t control, uint8_t value));
  void setHandleProgramChange(void (*callback)(uint8_t channel, uint8_t program));
  void setHandlePitchBend(void (*callback)(uint8_t channel, int value));
  void setHandleClock(void (*callback)());
  void setHandleStart(void (*callback)());
  void setHandleStop(void (*callback)());
  void setHandleContinue(void (*callback)());
  void setHandleConnect(void (*callback)());
  void setHandleDisconnect(void (*callback)());

 private:
  static constexpr size_t kQueueCapacity = 16;
  static constexpr size_t kTopicBufferSize = 192;

  esp_mqtt_client_handle_t client_ = nullptr;
  QueueHandle_t queue_ = nullptr;
  MqttMidiConfig config_;
  volatile bool connected_ = false;
  bool previouslyConnected_ = false;

  void (*onNoteOn_)(uint8_t, uint8_t, uint8_t) = nullptr;
  void (*onNoteOff_)(uint8_t, uint8_t, uint8_t) = nullptr;
  void (*onControlChange_)(uint8_t, uint8_t, uint8_t) = nullptr;
  void (*onProgramChange_)(uint8_t, uint8_t) = nullptr;
  void (*onPitchBend_)(uint8_t, int) = nullptr;
  void (*onClock_)() = nullptr;
  void (*onStart_)() = nullptr;
  void (*onStop_)() = nullptr;
  void (*onContinue_)() = nullptr;
  void (*onConnect_)() = nullptr;
  void (*onDisconnect_)() = nullptr;

  static void eventHandler(void *arg, esp_event_base_t base, int32_t eventId, void *eventData);
  void handleEvent(esp_mqtt_event_handle_t event);
  void subscribeToMidiTopics();
  bool publish(const char *kind, int channel, int first, const uint8_t *payload, size_t payloadLength);
  void dispatch(const mqtt_midi::InboundEvent &event);
};
