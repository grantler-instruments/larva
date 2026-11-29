#include "MqttMidi.h"

#include <cstdio>
#include <cstring>

#if MQTT_MIDI_HAS_WIFI_STATION
MqttMidi::MqttMidi() : network_(&ownedNetwork_), mqtt_(512) {}
#endif

MqttMidi::MqttMidi(Client &network) : network_(&network), mqtt_(512) {}

bool MqttMidi::begin(const MqttMidiConfig &config) {
  if (!config.brokerHost || !config.topicPrefix || !config.topicPrefix[0]) {
    return false;
  }

  config_ = config;
  hasConfig_ = true;
  mqtt_.begin(config_.brokerHost, config_.brokerPort, *network_);
  mqtt_.onMessageAdvanced([this](MQTTClient *, char topic[], char bytes[], int length) {
    handleMqttMessage(topic, bytes, length);
  });

#if MQTT_MIDI_HAS_WIFI_STATION
  if (config_.ssid && config_.ssid[0]) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(config_.ssid, config_.wifiPassword);
  }
#endif

  return true;
}

void MqttMidi::loop() {
  if (!hasConfig_) {
    return;
  }

  if (!mqtt_.connected() && networkReady()) {
    const uint32_t now = millis();
    if (now - lastConnectAttemptMs_ >= kReconnectIntervalMs || lastConnectAttemptMs_ == 0) {
      lastConnectAttemptMs_ = now;
      connectMqtt();
    }
  }

  if (mqtt_.connected()) {
    mqtt_.loop();
  }

  const bool nowConnected = mqtt_.connected();
  if (nowConnected && !previouslyConnected_) {
    previouslyConnected_ = true;
    if (onConnect_) {
      onConnect_();
    }
  } else if (!nowConnected && previouslyConnected_) {
    previouslyConnected_ = false;
    if (onDisconnect_) {
      onDisconnect_();
    }
  }

  dispatchQueuedEvents();
}

bool MqttMidi::connected() {
  return mqtt_.connected();
}

bool MqttMidi::sendNoteOn(byte note, byte velocity, byte channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validSevenBit(note) ||
      !mqtt_midi::validSevenBit(velocity)) {
    return false;
  }
  return publish("noteon", channel, note, &velocity, 1);
}

bool MqttMidi::sendNoteOff(byte note, byte velocity, byte channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validSevenBit(note) ||
      !mqtt_midi::validSevenBit(velocity)) {
    return false;
  }
  return publish("noteoff", channel, note, &velocity, 1);
}

bool MqttMidi::sendControlChange(byte control, byte value, byte channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validSevenBit(control) ||
      !mqtt_midi::validSevenBit(value)) {
    return false;
  }
  return publish("cc", channel, control, &value, 1);
}

bool MqttMidi::sendProgramChange(byte program, byte channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validSevenBit(program)) {
    return false;
  }
  return publish("program", channel, -1, &program, 1);
}

bool MqttMidi::sendPitchBend(int16_t value, byte channel) {
  return sendPitchBendRaw(mqtt_midi::pitchBendSignedToRaw(value), channel);
}

bool MqttMidi::sendPitchBendRaw(uint16_t value, byte channel) {
  if (!mqtt_midi::validChannel(channel) || !mqtt_midi::validPitchBendRaw(value)) {
    return false;
  }
  uint8_t payload[2];
  mqtt_midi::encodePitchBendRaw(value, payload);
  return publish("pitchbend", channel, -1, payload, sizeof(payload));
}

bool MqttMidi::sendClock() { return publishSystem("clock"); }
bool MqttMidi::sendStart() { return publishSystem("start"); }
bool MqttMidi::sendStop() { return publishSystem("stop"); }
bool MqttMidi::sendContinue() { return publishSystem("continue"); }

bool MqttMidi::sendSysex(const uint8_t *data, size_t length) {
  if (!connected() || !data) {
    return false;
  }

  String payload = "{\"data\":[";
  for (size_t index = 0; index < length; ++index) {
    if (index) {
      payload += ',';
    }
    payload += String(data[index]);
  }
  payload += "]}";

  char topic[kTopicBufferSize];
  if (!mqtt_midi::buildOutboundTopic(topic, sizeof(topic), config_.topicPrefix, "sysex")) {
    return false;
  }
  return mqtt_.publish(topic, payload.c_str(), payload.length());
}

void MqttMidi::setHandleNoteOn(void (*callback)(byte, byte, byte)) { onNoteOn_ = callback; }
void MqttMidi::setHandleNoteOff(void (*callback)(byte, byte, byte)) { onNoteOff_ = callback; }
void MqttMidi::setHandleControlChange(void (*callback)(byte, byte, byte)) { onControlChange_ = callback; }
void MqttMidi::setHandleProgramChange(void (*callback)(byte, byte)) { onProgramChange_ = callback; }
void MqttMidi::setHandlePitchBend(void (*callback)(byte, int)) { onPitchBend_ = callback; }
void MqttMidi::setHandleClock(void (*callback)()) { onClock_ = callback; }
void MqttMidi::setHandleStart(void (*callback)()) { onStart_ = callback; }
void MqttMidi::setHandleStop(void (*callback)()) { onStop_ = callback; }
void MqttMidi::setHandleContinue(void (*callback)()) { onContinue_ = callback; }
void MqttMidi::setHandleConnect(void (*callback)()) { onConnect_ = callback; }
void MqttMidi::setHandleDisconnect(void (*callback)()) { onDisconnect_ = callback; }

bool MqttMidi::networkReady() const {
#if MQTT_MIDI_HAS_WIFI_STATION
  if (config_.ssid && config_.ssid[0]) {
    return WiFi.status() == WL_CONNECTED;
  }
#endif
  return true;
}

void MqttMidi::connectMqtt() {
  const bool connected = config_.mqttUsername
      ? mqtt_.connect(config_.clientId, config_.mqttUsername, config_.mqttPassword)
      : mqtt_.connect(config_.clientId);
  if (connected) {
    subscribeToMidiTopics();
  }
}

void MqttMidi::subscribeToMidiTopics() {
  const String base = String(config_.topicPrefix) + "/in/";
  mqtt_.subscribe((base + "noteon/#").c_str());
  mqtt_.subscribe((base + "noteoff/#").c_str());
  mqtt_.subscribe((base + "cc/#").c_str());
  mqtt_.subscribe((base + "program/#").c_str());
  mqtt_.subscribe((base + "pitchbend/#").c_str());
  mqtt_.subscribe((base + "clock").c_str());
  mqtt_.subscribe((base + "start").c_str());
  mqtt_.subscribe((base + "stop").c_str());
  mqtt_.subscribe((base + "continue").c_str());
}

bool MqttMidi::publish(const char *kind, byte channel, int first, const uint8_t *payload,
                       size_t payloadLength) {
  if (!connected()) {
    return false;
  }
  char topic[kTopicBufferSize];
  if (!mqtt_midi::buildOutboundTopic(topic, sizeof(topic), config_.topicPrefix, kind, channel, first)) {
    return false;
  }
  return mqtt_.publish(topic, reinterpret_cast<const char *>(payload), payloadLength);
}

bool MqttMidi::publishSystem(const char *kind) {
  if (!connected()) {
    return false;
  }
  char topic[kTopicBufferSize];
  if (!mqtt_midi::buildOutboundTopic(topic, sizeof(topic), config_.topicPrefix, kind)) {
    return false;
  }
  return mqtt_.publish(topic, "", 0);
}

void MqttMidi::handleMqttMessage(char topic[], char bytes[], int length) {
  mqtt_midi::InboundEvent event{};
  if (length < 0 ||
      !mqtt_midi::decodeInbound(config_.topicPrefix, topic, reinterpret_cast<const uint8_t *>(bytes),
                                static_cast<size_t>(length), event)) {
    return;
  }
  enqueue(event);
}

void MqttMidi::enqueue(const mqtt_midi::InboundEvent &event) {
  if (queueSize_ == kQueueCapacity) {
    return;
  }
  const size_t tail = (queueHead_ + queueSize_) % kQueueCapacity;
  queue_[tail] = event;
  ++queueSize_;
}

void MqttMidi::dispatchQueuedEvents() {
  while (queueSize_) {
    const mqtt_midi::InboundEvent event = queue_[queueHead_];
    queueHead_ = (queueHead_ + 1) % kQueueCapacity;
    --queueSize_;

    switch (event.type) {
      case mqtt_midi::EventType::NoteOn:
        if (onNoteOn_) onNoteOn_(event.channel, event.first, static_cast<byte>(event.value));
        break;
      case mqtt_midi::EventType::NoteOff:
        if (onNoteOff_) onNoteOff_(event.channel, event.first, static_cast<byte>(event.value));
        break;
      case mqtt_midi::EventType::ControlChange:
        if (onControlChange_) onControlChange_(event.channel, event.first, static_cast<byte>(event.value));
        break;
      case mqtt_midi::EventType::ProgramChange:
        if (onProgramChange_) onProgramChange_(event.channel, static_cast<byte>(event.value));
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
}
