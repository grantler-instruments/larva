# larva

> **Status:** Untested and still very much a work in progress.

An Arduino MIDI-first client for [mqtt-midi](https://github.com/grantler-instruments/mqtt-midi).
It publishes on `{prefix}/out/...` and listens on both:

- `{prefix}/in/...`: commands, e.g. from a web controller using mqtt-midi's `send*`
- `{prefix}/out/...`: events from MIDI sources such as bridges (what mqtt-midi
  listeners receive by default)

Because the device also hears `out`, don't re-send a received message on the
same prefix from inside a handler, or it will loop.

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

### Configure over serial

Instead of hard-coding credentials, use `MqttMidiSettings`. It stores them in
flash (NVS on ESP32, EEPROM on ESP8266) and comes with a setup wizard on the
serial monitor:

```cpp
#include <MqttMidi.h>
#include <MqttMidiSettings.h>

MqttMidi MIDI;
MqttMidiSettings settings;

void setup() {
  Serial.begin(115200);
  settings.load();
  if (settings.complete()) {
    MIDI.begin(settings.config());
  }
}

void loop() {
  settings.handleSerial(Serial);
  MIDI.loop();
}
```

Open the serial monitor at 115200 baud with a newline line ending. An
unconfigured device prints `Press Enter to start setup` every few seconds;
press Enter and answer the questions:

```
Wi-Fi SSID [none]: studio-wifi
Wi-Fi password [none]: ****
MQTT broker host: 192.168.1.10
MQTT broker port [1883]:
Topic prefix: remote
MQTT client id [mqtt-midi-arduino]:
MQTT username [none]:
Save and restart? [y/n]: y
```

Enter keeps the value in brackets, `-` clears an optional one. Send `setup` to
run the wizard again, `show` to print the settings (passwords masked), `clear`
to erase them. Values are stored unencrypted in flash.

## ESP-IDF (native, no Arduino core)

The repository root is also an ESP-IDF component (IDF 5.0+) with a backend
built on `esp-mqtt`. Add it to your project's `main/idf_component.yml`:

```yaml
dependencies:
  larva:
    git: https://github.com/grantler-instruments/larva.git
```

Or clone it into your project's `components/` directory. Then:

```cpp
#include "MqttMidiIdf.h"

static MqttMidi midi;

extern "C" void app_main() {
  // Start Wi-Fi/Ethernet yourself first (esp_netif, example_connect(), ...).
  MqttMidiConfig config;
  config.brokerHost = "192.168.1.10";
  config.topicPrefix = "remote";
  midi.setHandleNoteOn([](uint8_t ch, uint8_t note, uint8_t vel) { /* ... */ });
  midi.begin(config);

  while (true) {
    midi.loop();  // dispatches callbacks on this task
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
```

The API matches the Arduino class, using `uint8_t` in place of `byte`. Differences:

- `MqttMidiConfig` has no Wi-Fi fields. Your app brings up the network.
- esp-mqtt reconnects to the broker on its own.
- Incoming messages arrive on the esp-mqtt task and are queued. Callbacks run
  on whichever task calls `loop()`.

See `examples_idf/client` (`idf.py menuconfig` to set Wi-Fi and broker, then
`idf.py build flash monitor`).

## Examples

- `examples/client` — subscribe to incoming MIDI and log note-ons.
- `examples_idf/client` — pure ESP-IDF port (no Arduino): log inbound notes,
  toggle a note every second.
- `examples/sensor` — read a potentiometer (CC) and a button (note on/off),
  publish on `{prefix}/out/...`.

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
