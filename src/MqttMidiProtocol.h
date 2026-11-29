#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// Pure C++ MQTT MIDI topic/codec helpers — no Arduino dependencies.
// Mirrors the JS mqtt-midi package topic and codec conventions.

namespace mqtt_midi {

enum class EventType : uint8_t {
  NoteOn,
  NoteOff,
  ControlChange,
  ProgramChange,
  PitchBend,
  Clock,
  Start,
  Stop,
  Continue,
};

struct ParsedTopic {
  EventType type;
  uint8_t channel = 0;
  uint8_t first = 0;
};

inline bool validChannel(uint8_t channel) { return channel >= 1 && channel <= 16; }
inline bool validSevenBit(uint8_t value) { return value <= 127; }
inline bool validPitchBendRaw(uint16_t value) { return value <= 16383; }

inline int16_t clampPitchBendSigned(int16_t value) {
  if (value < -8192) {
    return -8192;
  }
  if (value > 8191) {
    return 8191;
  }
  return value;
}

inline uint16_t pitchBendSignedToRaw(int16_t value) {
  return static_cast<uint16_t>(clampPitchBendSigned(value) + 8192);
}

inline int16_t pitchBendRawToSigned(uint16_t raw) {
  return static_cast<int16_t>(raw) - 8192;
}

inline void encodePitchBendRaw(uint16_t value, uint8_t out[2]) {
  out[0] = static_cast<uint8_t>(value & 0x7f);
  out[1] = static_cast<uint8_t>((value >> 7) & 0x7f);
}

inline bool decodePitchBendRaw(const uint8_t *payload, size_t length, uint16_t &out) {
  if (!payload || length != 2 || payload[0] > 127 || payload[1] > 127) {
    return false;
  }
  out = static_cast<uint16_t>((payload[1] << 7) | payload[0]);
  return true;
}

inline bool decodeSevenBit(const uint8_t *payload, size_t length, uint8_t &out) {
  if (!payload || length != 1 || payload[0] > 127) {
    return false;
  }
  out = payload[0];
  return true;
}

// Directions the device listens on. "in" carries commands to the device
// (mqtt-midi send* default); "out" carries events from MIDI sources such as
// mqtt-midi bridges (mqtt-midi listener default). Listening on both lets the
// device be played by web controllers and follow bridges alike.
constexpr const char *kListenDirections[] = {"in", "out"};

// Topic suffixes subscribed under "{prefix}/{direction}/".
constexpr const char *kListenSuffixes[] = {
    "noteon/#", "noteoff/#", "cc/#", "program/#", "pitchbend/#",
    "clock",    "start",     "stop", "continue",
};

// Parse an inbound topic: "{prefix}/in/..." or "{prefix}/out/..."
inline bool parseInboundTopic(const char *prefix, const char *topic, ParsedTopic &event) {
  if (!prefix || !prefix[0] || !topic) {
    return false;
  }

  const size_t prefixLen = strlen(prefix);
  if (strncmp(topic, prefix, prefixLen) != 0 || topic[prefixLen] != '/') {
    return false;
  }

  const char *path = topic + prefixLen + 1;
  if (strncmp(path, "in/", 3) == 0) {
    path += 3;
  } else if (strncmp(path, "out/", 4) == 0) {
    path += 4;
  } else {
    return false;
  }
  int channel = 0;
  int first = 0;
  int consumed = 0;

  if (sscanf(path, "noteon/%d/%d%n", &channel, &first, &consumed) == 2 && path[consumed] == '\0' &&
      validChannel(static_cast<uint8_t>(channel)) && first >= 0 && first <= 127) {
    event = {EventType::NoteOn, static_cast<uint8_t>(channel), static_cast<uint8_t>(first)};
  } else if (sscanf(path, "noteoff/%d/%d%n", &channel, &first, &consumed) == 2 && path[consumed] == '\0' &&
             validChannel(static_cast<uint8_t>(channel)) && first >= 0 && first <= 127) {
    event = {EventType::NoteOff, static_cast<uint8_t>(channel), static_cast<uint8_t>(first)};
  } else if (sscanf(path, "cc/%d/%d%n", &channel, &first, &consumed) == 2 && path[consumed] == '\0' &&
             validChannel(static_cast<uint8_t>(channel)) && first >= 0 && first <= 127) {
    event = {EventType::ControlChange, static_cast<uint8_t>(channel), static_cast<uint8_t>(first)};
  } else if (sscanf(path, "program/%d%n", &channel, &consumed) == 1 && path[consumed] == '\0' &&
             validChannel(static_cast<uint8_t>(channel))) {
    event = {EventType::ProgramChange, static_cast<uint8_t>(channel), 0};
  } else if (sscanf(path, "pitchbend/%d%n", &channel, &consumed) == 1 && path[consumed] == '\0' &&
             validChannel(static_cast<uint8_t>(channel))) {
    event = {EventType::PitchBend, static_cast<uint8_t>(channel), 0};
  } else if (strcmp(path, "clock") == 0) {
    event = {EventType::Clock, 0, 0};
  } else if (strcmp(path, "start") == 0) {
    event = {EventType::Start, 0, 0};
  } else if (strcmp(path, "stop") == 0) {
    event = {EventType::Stop, 0, 0};
  } else if (strcmp(path, "continue") == 0) {
    event = {EventType::Continue, 0, 0};
  } else {
    return false;
  }
  return true;
}

// A fully decoded inbound message: topic fields plus decoded payload value.
// value holds the 7-bit data byte (note/cc/program) or signed pitch bend (-8192..8191).
struct InboundEvent {
  EventType type;
  uint8_t channel = 0;
  uint8_t first = 0;
  int value = 0;
};

// Parse topic and decode payload. Returns false if either is invalid.
inline bool decodeInbound(const char *prefix, const char *topic, const uint8_t *payload, size_t length,
                          InboundEvent &event) {
  ParsedTopic parsed{};
  if (!parseInboundTopic(prefix, topic, parsed)) {
    return false;
  }

  InboundEvent decoded{};
  decoded.type = parsed.type;
  decoded.channel = parsed.channel;
  decoded.first = parsed.first;

  switch (parsed.type) {
    case EventType::NoteOn:
    case EventType::NoteOff:
    case EventType::ControlChange:
    case EventType::ProgramChange: {
      uint8_t value = 0;
      if (!decodeSevenBit(payload, length, value)) {
        return false;
      }
      decoded.value = value;
      break;
    }
    case EventType::PitchBend: {
      uint16_t raw = 0;
      if (!decodePitchBendRaw(payload, length, raw)) {
        return false;
      }
      decoded.value = pitchBendRawToSigned(raw);
      break;
    }
    default:
      break;
  }

  event = decoded;
  return true;
}

// Build "{prefix}/out/{kind}/{channel}[/{first}]" or "{prefix}/out/{kind}".
// Returns bytes written (excluding NUL), or 0 on failure.
inline size_t buildOutboundTopic(char *buf, size_t buflen, const char *prefix, const char *kind,
                                 int channel = -1, int first = -1) {
  if (!buf || buflen == 0 || !prefix || !prefix[0] || !kind || !kind[0]) {
    return 0;
  }

  int written = 0;
  if (channel < 0) {
    written = snprintf(buf, buflen, "%s/out/%s", prefix, kind);
  } else if (first < 0) {
    written = snprintf(buf, buflen, "%s/out/%s/%d", prefix, kind, channel);
  } else {
    written = snprintf(buf, buflen, "%s/out/%s/%d/%d", prefix, kind, channel, first);
  }

  if (written < 0 || static_cast<size_t>(written) >= buflen) {
    return 0;
  }
  return static_cast<size_t>(written);
}

}  // namespace mqtt_midi
