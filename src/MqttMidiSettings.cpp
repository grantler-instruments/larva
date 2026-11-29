#include "MqttMidiSettings.h"

#include <cstdlib>
#include <cstring>

#if defined(ESP32)
#include <Preferences.h>
#define MQTT_MIDI_SETTINGS_STORAGE 1
#elif defined(ESP8266)
#include <EEPROM.h>
#define MQTT_MIDI_SETTINGS_STORAGE 1
#else
#define MQTT_MIDI_SETTINGS_STORAGE 0
#endif

namespace {

#if defined(ESP32)
constexpr const char *kNamespace = "larva";
constexpr const char *kKey = "settings";
#endif

template <size_t N>
void copyValue(char (&dest)[N], const char *value) {
  strncpy(dest, value, N - 1);
  dest[N - 1] = '\0';
}

const char *orNull(const char *value) { return value[0] ? value : nullptr; }

void restart() {
  delay(100);
#if defined(ESP32) || defined(ESP8266)
  ESP.restart();
#endif
}

}  // namespace

MqttMidiSettings::Data MqttMidiSettings::defaults() {
  Data data{};
  data.magic = kMagic;
  data.brokerPort = 1883;
  copyValue(data.clientId, "mqtt-midi-arduino");
  return data;
}

bool MqttMidiSettings::load() {
#if defined(ESP32)
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) {
    return false;
  }
  Data stored{};
  const bool ok = prefs.getBytesLength(kKey) == sizeof(Data) &&
                  prefs.getBytes(kKey, &stored, sizeof(Data)) == sizeof(Data) && stored.magic == kMagic;
  prefs.end();
#elif defined(ESP8266)
  Data stored{};
  EEPROM.begin(sizeof(Data));
  EEPROM.get(0, stored);
  EEPROM.end();
  const bool ok = stored.magic == kMagic;
#else
  const bool ok = false;
  Data stored{};
#endif
  if (!ok) {
    return false;
  }
  // Guarantee termination even if flash content is corrupt.
  stored.ssid[sizeof(stored.ssid) - 1] = '\0';
  stored.wifiPassword[sizeof(stored.wifiPassword) - 1] = '\0';
  stored.brokerHost[sizeof(stored.brokerHost) - 1] = '\0';
  stored.topicPrefix[sizeof(stored.topicPrefix) - 1] = '\0';
  stored.clientId[sizeof(stored.clientId) - 1] = '\0';
  stored.mqttUsername[sizeof(stored.mqttUsername) - 1] = '\0';
  stored.mqttPassword[sizeof(stored.mqttPassword) - 1] = '\0';
  data_ = stored;
  return true;
}

bool MqttMidiSettings::save() {
  data_.magic = kMagic;
#if defined(ESP32)
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) {
    return false;
  }
  const bool ok = prefs.putBytes(kKey, &data_, sizeof(Data)) == sizeof(Data);
  prefs.end();
  return ok;
#elif defined(ESP8266)
  EEPROM.begin(sizeof(Data));
  EEPROM.put(0, data_);
  const bool ok = EEPROM.commit();
  EEPROM.end();
  return ok;
#else
  return false;
#endif
}

bool MqttMidiSettings::clear() {
  data_ = defaults();
#if defined(ESP32)
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) {
    return false;
  }
  const bool ok = prefs.clear();
  prefs.end();
  return ok;
#elif defined(ESP8266)
  EEPROM.begin(sizeof(Data));
  for (size_t index = 0; index < sizeof(Data); ++index) {
    EEPROM.write(index, 0xff);
  }
  const bool ok = EEPROM.commit();
  EEPROM.end();
  return ok;
#else
  return false;
#endif
}

bool MqttMidiSettings::complete() const { return data_.brokerHost[0] && data_.topicPrefix[0]; }

MqttMidiConfig MqttMidiSettings::config() const {
  MqttMidiConfig config;
  config.ssid = orNull(data_.ssid);
  config.wifiPassword = data_.wifiPassword;
  config.brokerHost = orNull(data_.brokerHost);
  config.brokerPort = data_.brokerPort;
  config.topicPrefix = orNull(data_.topicPrefix);
  if (data_.clientId[0]) {
    config.clientId = data_.clientId;
  }
  config.mqttUsername = orNull(data_.mqttUsername);
  config.mqttPassword = data_.mqttPassword;
  return config;
}

void MqttMidiSettings::handleSerial(Stream &stream) {
  while (stream.available() > 0) {
    const int c = stream.read();
    if (c < 0) {
      return;
    }
    if (c == '\r' || c == '\n') {
      if (lineLength_ > 0) {
        line_[lineLength_] = '\0';
        lineLength_ = 0;
        runCommand(line_, stream);
      }
      continue;
    }
    if (lineLength_ < kLineBufferSize - 1) {
      line_[lineLength_++] = static_cast<char>(c);
    }
  }
}

void MqttMidiSettings::runCommand(char *line, Print &out) {
  // Split "<command> <value...>"; value keeps inner spaces (SSIDs may have them).
  char *value = strchr(line, ' ');
  if (value) {
    *value++ = '\0';
    while (*value == ' ') {
      ++value;
    }
  } else {
    value = line + strlen(line);
  }
  const char *command = line;

  if (strcmp(command, "ssid") == 0) {
    copyValue(data_.ssid, value);
  } else if (strcmp(command, "pass") == 0) {
    copyValue(data_.wifiPassword, value);
  } else if (strcmp(command, "host") == 0) {
    copyValue(data_.brokerHost, value);
  } else if (strcmp(command, "port") == 0) {
    char *end = nullptr;
    const unsigned long port = strtoul(value, &end, 10);
    if (!value[0] || *end != '\0' || port == 0 || port > 65535) {
      out.println("error: port must be 1-65535");
      return;
    }
    data_.brokerPort = static_cast<uint16_t>(port);
  } else if (strcmp(command, "prefix") == 0) {
    copyValue(data_.topicPrefix, value);
  } else if (strcmp(command, "id") == 0) {
    copyValue(data_.clientId, value);
  } else if (strcmp(command, "user") == 0) {
    copyValue(data_.mqttUsername, value);
  } else if (strcmp(command, "mqttpass") == 0) {
    copyValue(data_.mqttPassword, value);
  } else if (strcmp(command, "show") == 0) {
    printSettings(out);
    return;
  } else if (strcmp(command, "save") == 0) {
    if (!complete()) {
      out.println("error: host and prefix are required");
      return;
    }
    out.println(save() ? "saved, restarting" : "error: save failed");
    restart();
    return;
  } else if (strcmp(command, "clear") == 0) {
    out.println(clear() ? "cleared, restarting" : "error: clear failed");
    restart();
    return;
  } else if (strcmp(command, "help") == 0) {
    printHelp(out);
    return;
  } else {
    out.print("unknown command: ");
    out.println(command);
    printHelp(out);
    return;
  }
  out.println("ok (send 'save' to store and restart)");
}

void MqttMidiSettings::printHelp(Print &out) const {
  out.println("commands: ssid, pass, host, port, prefix, id, user, mqttpass <value>");
  out.println("          show | save | clear | help");
#if !MQTT_MIDI_SETTINGS_STORAGE
  out.println("note: no flash storage on this board, settings are not persisted");
#endif
}

void MqttMidiSettings::printSettings(Print &out) const {
  auto line = [&out](const char *name, const char *value) {
    out.print(name);
    out.print(" = ");
    out.println(value);
  };
  line("ssid    ", data_.ssid);
  line("pass    ", data_.wifiPassword[0] ? "****" : "");
  line("host    ", data_.brokerHost);
  out.print("port     = ");
  out.println(data_.brokerPort);
  line("prefix  ", data_.topicPrefix);
  line("id      ", data_.clientId);
  line("user    ", data_.mqttUsername);
  line("mqttpass", data_.mqttPassword[0] ? "****" : "");
}
