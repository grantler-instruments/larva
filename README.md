# larva

> **Status:** Untested and still very much a work in progress.

An Arduino MIDI-first client for MQTT MIDI. It subscribes to `{prefix}/in/...`
and publishes device events on `{prefix}/out/...`.

## ESP32 / ESP8266

Install the `MQTT` library by 256dpi, then configure the device with its
existing Wi-Fi network and broker:

```cpp
#include <MqttMidi.h>

MqttMidi MIDI;

const MqttMidiConfig config = {
  "studio-wifi",
  "wifi-password",
  "192.168.1.10",
  1883,
  "remote",
};

void onNoteOn(byte channel, byte note, byte velocity) {
  MIDI.sendNoteOn(note, velocity, channel);
}

void setup() {
  MIDI.setHandleNoteOn(onNoteOn);
  MIDI.begin(config);
}

void loop() {
  MIDI.loop();
}
```

`loop()` joins or restores the Wi-Fi connection, reconnects to the MQTT broker,
and dispatches incoming MIDI callbacks. User callbacks are invoked after the
MQTT client loop so calling `send*` inside a callback is safe.

## Supported messages

- Note on/off, control change, program change
- Pitch bend (`sendPitchBend` and `setHandlePitchBend` use `-8192..8191`, with
  `0` as centre)
- MIDI clock, start, stop, and continue
- Outbound SysEx

The current MQTT protocol has no topics for aftertouch, song position/select,
time code, active sensing, or system reset, so those ESP-NOW MIDI methods are
not exposed here.

## Other Arduino-compatible boards

The core accepts any Arduino `Client`, so an Ethernet-capable board can manage
its own network transport:

```cpp
EthernetClient network;
MqttMidi MIDI(network);

// Call MIDI.begin() after bringing the Ethernet network up.
```

No access-point mode is implemented. The device joins an existing network and
connects to the broker configured in `MqttMidiConfig`.
