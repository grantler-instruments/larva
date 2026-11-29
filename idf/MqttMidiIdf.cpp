#include "MqttMidiIdf.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "esp_log.h"

namespace {
constexpr const char *kTag = "larva";
}

MqttMidi::~MqttMidi() {
  if (client_) {
    esp_mqtt_client_stop(client_);
    esp_mqtt_client_destroy(client_);
  }
  if (queue_) {
    vQueueDelete(queue_);
  }
}

bool MqttMidi::begin(const MqttMidiConfig &config) {
  if (client_ || !config.brokerHost || !config.topicPrefix || !config.topicPrefix[0]) {
    return false;
  }
  config_ = config;

  queue_ = xQueueCreate(kQueueCapacity, sizeof(mqtt_midi::InboundEvent));
  if (!queue_) {
    return false;
  }

  esp_mqtt_client_config_t mqttConfig = {};
  mqttConfig.broker.address.hostname = config_.brokerHost;
  mqttConfig.broker.address.port = config_.brokerPort;
  mqttConfig.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
  mqttConfig.credentials.client_id = config_.clientId;
  mqttConfig.credentials.username = config_.mqttUsername;
  mqttConfig.credentials.authentication.password = config_.mqttPassword;

  client_ = esp_mqtt_client_init(&mqttConfig);
  if (!client_) {
    vQueueDelete(queue_);
    queue_ = nullptr;
    return false;
  }

  esp_mqtt_client_register_event(client_, MQTT_EVENT_ANY, &MqttMidi::eventHandler, this);
  if (esp_mqtt_client_start(client_) != ESP_OK) {
    esp_mqtt_client_destroy(client_);
    client_ = nullptr;
    vQueueDelete(queue_);
    queue_ = nullptr;
    return false;
  }
  return true;
}

void MqttMidi::loop() {
  if (!client_) {
    return;
  }

  const bool nowConnected = connected_;
  if (nowConnected && !previouslyConnected_) {
    previouslyConnected_ = true;
    if (onConnect_) onConnect_();
  } else if (!nowConnected && previouslyConnected_) {
    previouslyConnected_ = false;
    if (onDisconnect_) onDisconnect_();
  }

  mqtt_midi::InboundEvent event{};
  while (xQueueReceive(queue_, &event, 0) == pdTRUE) {
    dispatch(event);
  }
}

bool MqttMidi::connected() const { return client_ && connected_; }

bool MqttMidi::sendNoteOn(uint8_t note, uint8_t velocity, uint8_t channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validSevenBit(note) ||
      !mqtt_midi::validSevenBit(velocity)) {
    return false;
  }
  return publish("noteon", channel, note, &velocity, 1);
}

bool MqttMidi::sendNoteOff(uint8_t note, uint8_t velocity, uint8_t channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validSevenBit(note) ||
      !mqtt_midi::validSevenBit(velocity)) {
    return false;
  }
  return publish("noteoff", channel, note, &velocity, 1);
}

bool MqttMidi::sendControlChange(uint8_t control, uint8_t value, uint8_t channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validSevenBit(control) ||
      !mqtt_midi::validSevenBit(value)) {
    return false;
  }
  return publish("cc", channel, control, &value, 1);
}

bool MqttMidi::sendProgramChange(uint8_t program, uint8_t channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validSevenBit(program)) {
    return false;
  }
  return publish("program", channel, -1, &program, 1);
}

bool MqttMidi::sendPitchBend(int16_t value, uint8_t channel) {
  return sendPitchBendRaw(mqtt_midi::pitchBendSignedToRaw(value), channel);
}

bool MqttMidi::sendPitchBendRaw(uint16_t value, uint8_t channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validPitchBendRaw(value)) {
    return false;
  }
  uint8_t payload[2];
  mqtt_midi::encodePitchBendRaw(value, payload);
  return publish("pitchbend", channel, -1, payload, sizeof(payload));
}

bool MqttMidi::sendClock() { return publish("clock", -1, -1, nullptr, 0); }
bool MqttMidi::sendStart() { return publish("start", -1, -1, nullptr, 0); }
bool MqttMidi::sendStop() { return publish("stop", -1, -1, nullptr, 0); }
bool MqttMidi::sendContinue() { return publish("continue", -1, -1, nullptr, 0); }

bool MqttMidi::sendSysex(const uint8_t *data, size_t length) {
  if (!data) {
    return false;
  }
  std::string json = "{\"data\":[";
  json.reserve(json.size() + length * 4 + 2);
  for (size_t index = 0; index < length; ++index) {
    if (index) {
      json += ',';
    }
    json += std::to_string(data[index]);
  }
  json += "]}";
  return publish("sysex", -1, -1, reinterpret_cast<const uint8_t *>(json.data()), json.size());
}

void MqttMidi::setHandleNoteOn(void (*callback)(uint8_t, uint8_t, uint8_t)) { onNoteOn_ = callback; }
void MqttMidi::setHandleNoteOff(void (*callback)(uint8_t, uint8_t, uint8_t)) { onNoteOff_ = callback; }
void MqttMidi::setHandleControlChange(void (*callback)(uint8_t, uint8_t, uint8_t)) { onControlChange_ = callback; }
void MqttMidi::setHandleProgramChange(void (*callback)(uint8_t, uint8_t)) { onProgramChange_ = callback; }
void MqttMidi::setHandlePitchBend(void (*callback)(uint8_t, int)) { onPitchBend_ = callback; }
void MqttMidi::setHandleClock(void (*callback)()) { onClock_ = callback; }
void MqttMidi::setHandleStart(void (*callback)()) { onStart_ = callback; }
void MqttMidi::setHandleStop(void (*callback)()) { onStop_ = callback; }
void MqttMidi::setHandleContinue(void (*callback)()) { onContinue_ = callback; }
void MqttMidi::setHandleConnect(void (*callback)()) { onConnect_ = callback; }
void MqttMidi::setHandleDisconnect(void (*callback)()) { onDisconnect_ = callback; }

void MqttMidi::eventHandler(void *arg, esp_event_base_t, int32_t, void *eventData) {
  static_cast<MqttMidi *>(arg)->handleEvent(static_cast<esp_mqtt_event_handle_t>(eventData));
}

// Runs on the esp-mqtt task. Only touches the queue and the connected flag.
void MqttMidi::handleEvent(esp_mqtt_event_handle_t event) {
  switch (event->event_id) {
    case MQTT_EVENT_CONNECTED:
      subscribeToMidiTopics();
      connected_ = true;
      break;
    case MQTT_EVENT_DISCONNECTED:
      connected_ = false;
      break;
    case MQTT_EVENT_DATA: {
      // MIDI payloads are tiny; ignore anything esp-mqtt had to fragment.
      if (event->current_data_offset != 0 || event->data_len != event->total_data_len ||
          event->topic_len <= 0 || static_cast<size_t>(event->topic_len) >= kTopicBufferSize) {
        return;
      }
      char topic[kTopicBufferSize];
      memcpy(topic, event->topic, event->topic_len);
      topic[event->topic_len] = '\0';

      mqtt_midi::InboundEvent decoded{};
      if (mqtt_midi::decodeInbound(config_.topicPrefix, topic,
                                   reinterpret_cast<const uint8_t *>(event->data),
                                   static_cast<size_t>(event->data_len), decoded)) {
        if (xQueueSend(queue_, &decoded, 0) != pdTRUE) {
          ESP_LOGW(kTag, "event queue full, dropping message");
        }
      }
      break;
    }
    default:
      break;
  }
}

void MqttMidi::subscribeToMidiTopics() {
  static constexpr const char *kTopics[] = {
      "noteon/#", "noteoff/#", "cc/#", "program/#", "pitchbend/#",
      "clock",    "start",     "stop", "continue",
  };
  char topic[kTopicBufferSize];
  for (const char *suffix : kTopics) {
    const int written = snprintf(topic, sizeof(topic), "%s/in/%s", config_.topicPrefix, suffix);
    if (written > 0 && static_cast<size_t>(written) < sizeof(topic)) {
      esp_mqtt_client_subscribe(client_, topic, 0);
    }
  }
}

bool MqttMidi::publish(const char *kind, int channel, int first, const uint8_t *payload,
                       size_t payloadLength) {
  if (!connected()) {
    return false;
  }
  char topic[kTopicBufferSize];
  if (!mqtt_midi::buildOutboundTopic(topic, sizeof(topic), config_.topicPrefix, kind, channel, first)) {
    return false;
  }
  // Zero-length payload: pass non-null pointer with len 0 (esp-mqtt treats len 0 + NULL as strlen).
  const char *data = payload ? reinterpret_cast<const char *>(payload) : "";
  return esp_mqtt_client_publish(client_, topic, data, static_cast<int>(payloadLength), 0, 0) >= 0;
}

void MqttMidi::dispatch(const mqtt_midi::InboundEvent &event) {
  const auto value = static_cast<uint8_t>(event.value);
  switch (event.type) {
    case mqtt_midi::EventType::NoteOn:
      if (onNoteOn_) onNoteOn_(event.channel, event.first, value);
      break;
    case mqtt_midi::EventType::NoteOff:
      if (onNoteOff_) onNoteOff_(event.channel, event.first, value);
      break;
    case mqtt_midi::EventType::ControlChange:
      if (onControlChange_) onControlChange_(event.channel, event.first, value);
      break;
    case mqtt_midi::EventType::ProgramChange:
      if (onProgramChange_) onProgramChange_(event.channel, value);
      break;
    case mqtt_midi::EventType::PitchBend:
      if (onPitchBend_) onPitchBend_(event.channel, event.value);
      break;
    case mqtt_midi::EventType::Clock:
      if (onClock_) onClock_();
      break;
    case mqtt_midi::EventType::Start:
      if (onStart_) onStart_();
      break;
    case mqtt_midi::EventType::Stop:
      if (onStop_) onStop_();
      break;
    case mqtt_midi::EventType::Continue:
      if (onContinue_) onContinue_();
      break;
  }
}
