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
  if (!validChannel(channel) || !validSevenBit(note) || !validSevenBit(velocity)) {
    return false;
  }
  return publish("noteon", channel, note, &velocity, 1);
}

bool MqttMidi::sendNoteOff(byte note, byte velocity, byte channel) {
  if (!validChannel(channel) || !validSevenBit(note) || !validSevenBit(velocity)) {
    return false;
  }
  return publish("noteoff", channel, note, &velocity, 1);
}

bool MqttMidi::sendControlChange(byte control, byte value, byte channel) {
  if (!validChannel(channel) || !validSevenBit(control) || !validSevenBit(value)) {
    return false;
  }
  return publish("cc", channel, control, &value, 1);
}

bool MqttMidi::sendProgramChange(byte program, byte channel) {
  if (!validChannel(channel) || !validSevenBit(program)) {
    return false;
  }
  return publish("program", channel, -1, &program, 1);
}

bool MqttMidi::sendPitchBend(int16_t value, byte channel) {
  if (value < -8192) {
    value = -8192;
  } else if (value > 8191) {
    value = 8191;
  }
  return sendPitchBendRaw(static_cast<uint16_t>(value + 8192), channel);
}

bool MqttMidi::sendPitchBendRaw(uint16_t value, byte channel) {
  if (!validChannel(channel) || value > 16383) {
    return false;
  }
  const uint8_t payload[] = {
      static_cast<uint8_t>(value & 0x7f),
      static_cast<uint8_t>((value >> 7) & 0x7f),
  };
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

  const String topic = String(config_.topicPrefix) + "/out/sysex";
  return mqtt_.publish(topic.c_str(), payload.c_str(), payload.length());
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
  String topic = String(config_.topicPrefix) + "/out/" + kind + "/" + String(channel);
  if (first >= 0) {
    topic += "/" + String(first);
  }
  return mqtt_.publish(topic.c_str(), reinterpret_cast<const char *>(payload), payloadLength);
}

bool MqttMidi::publishSystem(const char *kind) {
  if (!connected()) {
    return false;
  }
  const String topic = String(config_.topicPrefix) + "/out/" + kind;
  return mqtt_.publish(topic.c_str(), "", 0);
}

void MqttMidi::handleMqttMessage(char topic[], char bytes[], int length) {
  Event event{};
  if (!parseTopic(topic, event)) {
    return;
  }

  switch (event.type) {
    case EventType::NoteOn:
    case EventType::NoteOff:
    case EventType::ControlChange:
    case EventType::ProgramChange:
      if (length != 1 || static_cast<uint8_t>(bytes[0]) > 127) {
        return;
      }
      event.value = static_cast<uint8_t>(bytes[0]);
      break;
    case EventType::PitchBend:
      if (length != 2 || static_cast<uint8_t>(bytes[0]) > 127 ||
          static_cast<uint8_t>(bytes[1]) > 127) {
        return;
      }
      event.value = (static_cast<uint8_t>(bytes[1]) << 7) | static_cast<uint8_t>(bytes[0]);
      event.value -= 8192;
      break;
    default:
      break;
  }
  enqueue(event);
}

void MqttMidi::enqueue(Event event) {
  if (queueSize_ == kQueueCapacity) {
    return;
  }
  const size_t tail = (queueHead_ + queueSize_) % kQueueCapacity;
  queue_[tail] = event;
  ++queueSize_;
}

void MqttMidi::dispatchQueuedEvents() {
  while (queueSize_) {
    const Event event = queue_[queueHead_];
    queueHead_ = (queueHead_ + 1) % kQueueCapacity;
    --queueSize_;

    switch (event.type) {
      case EventType::NoteOn:
        if (onNoteOn_) onNoteOn_(event.channel, event.first, static_cast<byte>(event.value));
        break;
      case EventType::NoteOff:
        if (onNoteOff_) onNoteOff_(event.channel, event.first, static_cast<byte>(event.value));
        break;
      case EventType::ControlChange:
        if (onControlChange_) onControlChange_(event.channel, event.first, static_cast<byte>(event.value));
        break;
      case EventType::ProgramChange:
        if (onProgramChange_) onProgramChange_(event.channel, static_cast<byte>(event.value));
        break;
      case EventType::PitchBend:
        if (onPitchBend_) onPitchBend_(event.channel, event.value);
        break;
      case EventType::Clock:
        if (onClock_) onClock_();
        break;
      case EventType::Start:
        if (onStart_) onStart_();
        break;
      case EventType::Stop:
        if (onStop_) onStop_();
        break;
      case EventType::Continue:
        if (onContinue_) onContinue_();
        break;
    }
  }
}

bool MqttMidi::parseTopic(const char *topic, Event &event) const {
  const String base = String(config_.topicPrefix) + "/in/";
  if (strncmp(topic, base.c_str(), base.length()) != 0) {
    return false;
  }
  const char *path = topic + base.length();
  int channel = 0;
  int first = 0;

  if (sscanf(path, "noteon/%d/%d", &channel, &first) == 2 && channel >= 1 && channel <= 16 && first >= 0 && first <= 127) {
    event = {EventType::NoteOn, static_cast<byte>(channel), static_cast<byte>(first), 0};
  } else if (sscanf(path, "noteoff/%d/%d", &channel, &first) == 2 && channel >= 1 && channel <= 16 && first >= 0 && first <= 127) {
    event = {EventType::NoteOff, static_cast<byte>(channel), static_cast<byte>(first), 0};
  } else if (sscanf(path, "cc/%d/%d", &channel, &first) == 2 && channel >= 1 && channel <= 16 && first >= 0 && first <= 127) {
    event = {EventType::ControlChange, static_cast<byte>(channel), static_cast<byte>(first), 0};
  } else if (sscanf(path, "program/%d", &channel) == 1 && channel >= 1 && channel <= 16) {
    event = {EventType::ProgramChange, static_cast<byte>(channel), 0, 0};
  } else if (sscanf(path, "pitchbend/%d", &channel) == 1 && channel >= 1 && channel <= 16) {
    event = {EventType::PitchBend, static_cast<byte>(channel), 0, 0};
  } else if (strcmp(path, "clock") == 0) {
    event = {EventType::Clock, 0, 0, 0};
  } else if (strcmp(path, "start") == 0) {
    event = {EventType::Start, 0, 0, 0};
  } else if (strcmp(path, "stop") == 0) {
    event = {EventType::Stop, 0, 0, 0};
  } else if (strcmp(path, "continue") == 0) {
    event = {EventType::Continue, 0, 0, 0};
  } else {
    return false;
  }
  return true;
}

bool MqttMidi::validChannel(byte channel) { return channel >= 1 && channel <= 16; }
bool MqttMidi::validSevenBit(byte value) { return value <= 127; }
