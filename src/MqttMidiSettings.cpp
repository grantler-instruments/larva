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

// Copies value if it fits; returns false (and leaves dest alone) otherwise.
template <size_t N>
bool setValue(char (&dest)[N], const char *value, Print &out) {
  if (strlen(value) > N - 1) {
    out.print("  too long, at most ");
    out.print(N - 1);
    out.println(" characters");
    return false;
  }
  copyValue(dest, value);
  return true;
}

const char *orNull(const char *value) { return value[0] ? value : nullptr; }

void restart() {
  delay(200);
#if defined(ESP32) || defined(ESP8266)
  ESP.restart();
#endif
}

void trim(char *&line) {
  while (*line == ' ' || *line == '\t') {
    ++line;
  }
  size_t length = strlen(line);
  while (length && (line[length - 1] == ' ' || line[length - 1] == '\t')) {
    line[--length] = '\0';
  }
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
  // USB serial drops output printed before the monitor opens, so an
  // unconfigured device keeps repeating the hint until setup starts.
  if (step_ == Step::Idle && !complete()) {
    const uint32_t now = millis();
    if (!hintShown_ || now - lastHintMs_ >= kHintIntervalMs) {
      hintShown_ = true;
      lastHintMs_ = now;
      stream.println("larva: not configured. Press Enter to start setup.");
    }
  }

  while (stream.available() > 0) {
    const int c = stream.read();
    if (c < 0) {
      return;
    }
    // Treat CR, LF and CR+LF as one line ending; an empty line is meaningful
    // in the wizard ("keep current value").
    if (c == '\n' && lastWasCr_) {
      lastWasCr_ = false;
      continue;
    }
    lastWasCr_ = c == '\r';
    if (c == '\r' || c == '\n') {
      line_[lineLength_] = '\0';
      const bool overflow = lineOverflow_;
      lineLength_ = 0;
      lineOverflow_ = false;
      if (overflow) {
        stream.println("  line too long");
        if (step_ != Step::Idle) {
          prompt(stream);
        }
        continue;
      }
      handleLine(line_, stream);
      continue;
    }
    if (lineLength_ < kLineBufferSize - 1) {
      line_[lineLength_++] = static_cast<char>(c);
    } else {
      lineOverflow_ = true;
    }
  }
}

void MqttMidiSettings::handleLine(char *line, Print &out) {
  if (step_ == Step::Idle) {
    trim(line);
    runCommand(line, out);
  } else {
    answer(line, out);
  }
}

void MqttMidiSettings::runCommand(const char *command, Print &out) {
  if (strcmp(command, "setup") == 0 || (command[0] == '\0' && !complete())) {
    startWizard(out);
  } else if (command[0] == '\0') {
    // Ignore stray empty lines once configured.
  } else if (strcmp(command, "show") == 0) {
    printSettings(out);
  } else if (strcmp(command, "clear") == 0) {
    out.println(clear() ? "cleared, restarting" : "error: clear failed");
    restart();
  } else if (strcmp(command, "help") == 0) {
    printHelp(out);
  } else {
    out.print("unknown command: ");
    out.println(command);
    printHelp(out);
  }
}

void MqttMidiSettings::startWizard(Print &out) {
  draft_ = data_;
  step_ = Step::Ssid;
  out.println();
  out.println("larva setup. Enter keeps the value in [brackets], '-' clears optional values.");
  prompt(out);
}

void MqttMidiSettings::prompt(Print &out) const {
  auto text = [&out](const char *label, const char *current, bool optional) {
    out.print(label);
    if (current[0]) {
      out.print(" [");
      out.print(current);
      out.print("]");
    } else if (optional) {
      out.print(" [none]");
    }
    out.print(": ");
  };
  auto secret = [&out](const char *label, const char *current) {
    out.print(label);
    out.print(current[0] ? " [stored, Enter keeps, '-' clears]: " : " [none]: ");
  };

  switch (step_) {
    case Step::Ssid:
      text("Wi-Fi SSID", draft_.ssid, true);
      break;
    case Step::WifiPassword:
      secret("Wi-Fi password", draft_.wifiPassword);
      break;
    case Step::Host:
      text("MQTT broker host", draft_.brokerHost, false);
      break;
    case Step::Port:
      out.print("MQTT broker port [");
      out.print(draft_.brokerPort);
      out.print("]: ");
      break;
    case Step::Prefix:
      text("Topic prefix", draft_.topicPrefix, false);
      break;
    case Step::ClientId:
      text("MQTT client id", draft_.clientId, true);
      break;
    case Step::Username:
      text("MQTT username", draft_.mqttUsername, true);
      break;
    case Step::MqttPassword:
      secret("MQTT password", draft_.mqttPassword);
      break;
    case Step::Confirm:
      out.println();
      out.println("New settings:");
      printData(draft_, out);
      out.print("Save and restart? [y/n]: ");
      break;
    case Step::Idle:
      break;
  }
}

void MqttMidiSettings::answer(char *line, Print &out) {
  const bool isSecret = step_ == Step::WifiPassword || step_ == Step::MqttPassword;
  if (!isSecret) {
    trim(line);
    out.println(line);  // echo, most serial monitors don't
  } else {
    out.println(line[0] && strcmp(line, "-") != 0 ? "****" : line);
  }
  const bool keep = line[0] == '\0';
  const bool clearValue = strcmp(line, "-") == 0;

  switch (step_) {
    case Step::Ssid:
      if (clearValue) {
        draft_.ssid[0] = '\0';
      } else if (!keep && !setValue(draft_.ssid, line, out)) {
        return prompt(out);
      }
      break;
    case Step::WifiPassword:
      if (clearValue) {
        draft_.wifiPassword[0] = '\0';
      } else if (!keep && !setValue(draft_.wifiPassword, line, out)) {
        return prompt(out);
      }
      break;
    case Step::Host:
    case Step::Prefix: {
      char(&field)[65] = step_ == Step::Host ? draft_.brokerHost : draft_.topicPrefix;
      if (clearValue || (keep && !field[0])) {
        out.println("  required");
        return prompt(out);
      }
      if (!keep && !setValue(field, line, out)) {
        return prompt(out);
      }
      break;
    }
    case Step::Port:
      if (!keep) {
        char *end = nullptr;
        const unsigned long port = strtoul(line, &end, 10);
        if (*end != '\0' || port == 0 || port > 65535) {
          out.println("  must be a number 1-65535");
          return prompt(out);
        }
        draft_.brokerPort = static_cast<uint16_t>(port);
      }
      break;
    case Step::ClientId:
      if (clearValue) {
        draft_.clientId[0] = '\0';
      } else if (!keep && !setValue(draft_.clientId, line, out)) {
        return prompt(out);
      }
      break;
    case Step::Username:
      if (clearValue) {
        draft_.mqttUsername[0] = '\0';
        draft_.mqttPassword[0] = '\0';
      } else if (!keep && !setValue(draft_.mqttUsername, line, out)) {
        return prompt(out);
      }
      break;
    case Step::MqttPassword:
      if (clearValue) {
        draft_.mqttPassword[0] = '\0';
      } else if (!keep && !setValue(draft_.mqttPassword, line, out)) {
        return prompt(out);
      }
      break;
    case Step::Confirm:
      if (strcmp(line, "y") == 0 || strcmp(line, "Y") == 0 || strcmp(line, "yes") == 0) {
        data_ = draft_;
        if (save()) {
          out.println("saved, restarting");
          restart();
        } else {
          out.println("error: save failed (settings applied until restart)");
        }
        step_ = Step::Idle;
        return;
      }
      if (strcmp(line, "n") == 0 || strcmp(line, "N") == 0 || strcmp(line, "no") == 0) {
        out.println("discarded");
        step_ = Step::Idle;
        hintShown_ = false;
        return;
      }
      out.print("Save and restart? [y/n]: ");
      return;
    case Step::Idle:
      return;
  }
  advance(out);
}

void MqttMidiSettings::advance(Print &out) {
  switch (step_) {
    case Step::Ssid:
      step_ = Step::WifiPassword;
      break;
    case Step::WifiPassword:
      step_ = Step::Host;
      break;
    case Step::Host:
      step_ = Step::Port;
      break;
    case Step::Port:
      step_ = Step::Prefix;
      break;
    case Step::Prefix:
      step_ = Step::ClientId;
      break;
    case Step::ClientId:
      step_ = Step::Username;
      break;
    case Step::Username:
      // Only ask for an MQTT password when there is a username.
      step_ = draft_.mqttUsername[0] ? Step::MqttPassword : Step::Confirm;
      break;
    case Step::MqttPassword:
      step_ = Step::Confirm;
      break;
    default:
      step_ = Step::Idle;
      return;
  }
  prompt(out);
}

void MqttMidiSettings::printHelp(Print &out) const {
  out.println("commands: setup | show | clear | help");
#if !MQTT_MIDI_SETTINGS_STORAGE
  out.println("note: no flash storage on this board, settings are not persisted");
#endif
}

void MqttMidiSettings::printSettings(Print &out) const { printData(data_, out); }

void MqttMidiSettings::printData(const Data &data, Print &out) {
  auto line = [&out](const char *name, const char *value) {
    out.print(name);
    out.print(" = ");
    out.println(value);
  };
  line("ssid    ", data.ssid);
  line("pass    ", data.wifiPassword[0] ? "****" : "");
  line("host    ", data.brokerHost);
  out.print("port     = ");
  out.println(data.brokerPort);
  line("prefix  ", data.topicPrefix);
  line("id      ", data.clientId);
  line("user    ", data.mqttUsername);
  line("mqttpass", data.mqttPassword[0] ? "****" : "");
}
