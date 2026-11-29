#include <catch2/catch_test_macros.hpp>

#include <string>

#include "MqttMidiProtocol.h"

using mqtt_midi::EventType;
using mqtt_midi::ParsedTopic;

namespace {

constexpr const char *kPrefix = "remote";

ParsedTopic mustParse(const char *topic) {
  ParsedTopic event{};
  REQUIRE(mqtt_midi::parseInboundTopic(kPrefix, topic, event));
  return event;
}

}  // namespace

TEST_CASE("validation helpers", "[midi][protocol]") {
  SECTION("channel") {
    REQUIRE_FALSE(mqtt_midi::validChannel(0));
    REQUIRE(mqtt_midi::validChannel(1));
    REQUIRE(mqtt_midi::validChannel(16));
    REQUIRE_FALSE(mqtt_midi::validChannel(17));
  }

  SECTION("seven-bit") {
    REQUIRE(mqtt_midi::validSevenBit(0));
    REQUIRE(mqtt_midi::validSevenBit(127));
    REQUIRE_FALSE(mqtt_midi::validSevenBit(128));
  }

  SECTION("pitch bend raw") {
    REQUIRE(mqtt_midi::validPitchBendRaw(0));
    REQUIRE(mqtt_midi::validPitchBendRaw(16383));
    REQUIRE_FALSE(mqtt_midi::validPitchBendRaw(16384));
  }
}

TEST_CASE("builds outbound topics", "[midi][topics]") {
  char topic[192];

  SECTION("note on") {
    REQUIRE(mqtt_midi::buildOutboundTopic(topic, sizeof(topic), kPrefix, "noteon", 2, 60) > 0);
    REQUIRE(std::string(topic) == "remote/out/noteon/2/60");
  }

  SECTION("control change") {
    REQUIRE(mqtt_midi::buildOutboundTopic(topic, sizeof(topic), kPrefix, "cc", 1, 7) > 0);
    REQUIRE(std::string(topic) == "remote/out/cc/1/7");
  }

  SECTION("program change") {
    REQUIRE(mqtt_midi::buildOutboundTopic(topic, sizeof(topic), kPrefix, "program", 5) > 0);
    REQUIRE(std::string(topic) == "remote/out/program/5");
  }

  SECTION("pitch bend") {
    REQUIRE(mqtt_midi::buildOutboundTopic(topic, sizeof(topic), kPrefix, "pitchbend", 1) > 0);
    REQUIRE(std::string(topic) == "remote/out/pitchbend/1");
  }

  SECTION("system clock") {
    REQUIRE(mqtt_midi::buildOutboundTopic(topic, sizeof(topic), kPrefix, "clock") > 0);
    REQUIRE(std::string(topic) == "remote/out/clock");
  }

  SECTION("sysex") {
    REQUIRE(mqtt_midi::buildOutboundTopic(topic, sizeof(topic), kPrefix, "sysex") > 0);
    REQUIRE(std::string(topic) == "remote/out/sysex");
  }

  SECTION("rejects undersized buffer") {
    char tiny[8];
    REQUIRE(mqtt_midi::buildOutboundTopic(tiny, sizeof(tiny), kPrefix, "noteon", 1, 60) == 0);
  }
}

TEST_CASE("parses inbound channel voice topics", "[midi][topics]") {
  SECTION("note on") {
    auto event = mustParse("remote/in/noteon/1/60");
    REQUIRE(event.type == EventType::NoteOn);
    REQUIRE(event.channel == 1);
    REQUIRE(event.first == 60);
  }

  SECTION("note off channel 16") {
    auto event = mustParse("remote/in/noteoff/16/0");
    REQUIRE(event.type == EventType::NoteOff);
    REQUIRE(event.channel == 16);
    REQUIRE(event.first == 0);
  }

  SECTION("control change") {
    auto event = mustParse("remote/in/cc/1/7");
    REQUIRE(event.type == EventType::ControlChange);
    REQUIRE(event.channel == 1);
    REQUIRE(event.first == 7);
  }

  SECTION("program change") {
    auto event = mustParse("remote/in/program/3");
    REQUIRE(event.type == EventType::ProgramChange);
    REQUIRE(event.channel == 3);
  }

  SECTION("pitch bend") {
    auto event = mustParse("remote/in/pitchbend/2");
    REQUIRE(event.type == EventType::PitchBend);
    REQUIRE(event.channel == 2);
  }
}

TEST_CASE("parses inbound system topics", "[midi][topics]") {
  REQUIRE(mustParse("remote/in/clock").type == EventType::Clock);
  REQUIRE(mustParse("remote/in/start").type == EventType::Start);
  REQUIRE(mustParse("remote/in/stop").type == EventType::Stop);
  REQUIRE(mustParse("remote/in/continue").type == EventType::Continue);
}

TEST_CASE("rejects invalid inbound topics", "[midi][topics]") {
  ParsedTopic event{};

  SECTION("wrong prefix") {
    REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "other/in/cc/1/7", event));
  }

  SECTION("unknown direction") {
    REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/up/cc/1/7", event));
  }

  SECTION("invalid channel") {
    REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/in/noteon/0/60", event));
    REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/in/noteon/17/60", event));
  }

  SECTION("trailing segments") {
    REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/in/noteon/1/60/extra", event));
    REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/in/program/1/2", event));
    REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/in/pitchbend/1/0", event));
  }

  SECTION("unknown kind") {
    REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/in/aftertouch/1", event));
  }
}

TEST_CASE("seven-bit codec", "[midi][codec]") {
  uint8_t value = 0;
  const uint8_t payload[] = {100};
  REQUIRE(mqtt_midi::decodeSevenBit(payload, 1, value));
  REQUIRE(value == 100);

  const uint8_t invalid[] = {128};
  REQUIRE_FALSE(mqtt_midi::decodeSevenBit(invalid, 1, value));
  REQUIRE_FALSE(mqtt_midi::decodeSevenBit(payload, 2, value));
}

TEST_CASE("pitch bend codec round trip", "[midi][codec]") {
  SECTION("signed API: center is 0") {
    for (int16_t signedValue : {int16_t{-8192}, int16_t{0}, int16_t{8191}}) {
      const uint16_t raw = mqtt_midi::pitchBendSignedToRaw(signedValue);
      uint8_t payload[2];
      mqtt_midi::encodePitchBendRaw(raw, payload);

      uint16_t decodedRaw = 0;
      REQUIRE(mqtt_midi::decodePitchBendRaw(payload, 2, decodedRaw));
      REQUIRE(mqtt_midi::pitchBendRawToSigned(decodedRaw) == signedValue);
    }
  }

  SECTION("raw wire: center is 8192") {
    for (uint16_t raw : {uint16_t{0}, uint16_t{8192}, uint16_t{16383}}) {
      uint8_t payload[2];
      mqtt_midi::encodePitchBendRaw(raw, payload);

      REQUIRE(payload[0] == (raw & 0x7f));
      REQUIRE(payload[1] == ((raw >> 7) & 0x7f));

      uint16_t decoded = 0;
      REQUIRE(mqtt_midi::decodePitchBendRaw(payload, 2, decoded));
      REQUIRE(decoded == raw);
    }
  }

  SECTION("clamps signed extremes") {
    REQUIRE(mqtt_midi::pitchBendSignedToRaw(-9000) == 0);
    REQUIRE(mqtt_midi::pitchBendSignedToRaw(9000) == 16383);
  }

  SECTION("rejects malformed payload") {
    uint16_t decoded = 0;
    const uint8_t shortPayload[] = {0};
    const uint8_t invalid[] = {128, 0};
    REQUIRE_FALSE(mqtt_midi::decodePitchBendRaw(shortPayload, 1, decoded));
    REQUIRE_FALSE(mqtt_midi::decodePitchBendRaw(invalid, 2, decoded));
  }
}

TEST_CASE("decodes inbound messages", "[midi][inbound]") {
  mqtt_midi::InboundEvent event{};

  SECTION("note on with velocity") {
    const uint8_t payload[] = {100};
    REQUIRE(mqtt_midi::decodeInbound(kPrefix, "remote/in/noteon/3/60", payload, 1, event));
    REQUIRE(event.type == EventType::NoteOn);
    REQUIRE(event.channel == 3);
    REQUIRE(event.first == 60);
    REQUIRE(event.value == 100);
  }

  SECTION("program change") {
    const uint8_t payload[] = {12};
    REQUIRE(mqtt_midi::decodeInbound(kPrefix, "remote/in/program/2", payload, 1, event));
    REQUIRE(event.type == EventType::ProgramChange);
    REQUIRE(event.channel == 2);
    REQUIRE(event.value == 12);
  }

  SECTION("pitch bend decodes to signed") {
    uint8_t payload[2];
    mqtt_midi::encodePitchBendRaw(mqtt_midi::pitchBendSignedToRaw(-100), payload);
    REQUIRE(mqtt_midi::decodeInbound(kPrefix, "remote/in/pitchbend/1", payload, 2, event));
    REQUIRE(event.type == EventType::PitchBend);
    REQUIRE(event.value == -100);
  }

  SECTION("system message ignores payload") {
    REQUIRE(mqtt_midi::decodeInbound(kPrefix, "remote/in/clock", nullptr, 0, event));
    REQUIRE(event.type == EventType::Clock);
  }

  SECTION("rejects bad payload or topic") {
    const uint8_t invalid[] = {200};
    REQUIRE_FALSE(mqtt_midi::decodeInbound(kPrefix, "remote/in/cc/1/7", invalid, 1, event));
    REQUIRE_FALSE(mqtt_midi::decodeInbound(kPrefix, "remote/in/cc/1/7", nullptr, 0, event));
    const uint8_t valid[] = {1};
    REQUIRE_FALSE(mqtt_midi::decodeInbound(kPrefix, "other/in/cc/1/7", valid, 1, event));
  }
}

TEST_CASE("accepts both in and out directions", "[midi][topics]") {
  auto fromOut = mustParse("remote/out/noteon/1/60");
  REQUIRE(fromOut.type == EventType::NoteOn);
  REQUIRE(fromOut.channel == 1);
  REQUIRE(fromOut.first == 60);
  REQUIRE(mustParse("remote/out/clock").type == EventType::Clock);

  ParsedTopic event{};
  REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/sideways/noteon/1/60", event));
  REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/outx/noteon/1/60", event));
  REQUIRE_FALSE(mqtt_midi::parseInboundTopic(kPrefix, "remote/noteon/1/60", event));
}
