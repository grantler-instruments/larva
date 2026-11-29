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

### Configure over serial

Instead of hard-coding credentials, use `MqttMidiSettings` to store them in
flash (NVS on ESP32, EEPROM on ESP8266) and set them from the serial monitor:

```cpp
#include <MqttMidi.h>
#include <MqttMidiSettings.h>

MqttMidi MIDI;
MqttMidiSettings settings;

void setup() {
  Serial.begin(115200);
  if (settings.load() && settings.complete()) {
    MIDI.begin(settings.config());
  } else {
    settings.printHelp(Serial);
  }
}

void loop() {
  settings.handleSerial(Serial);
  MIDI.loop();
}
```

Send one command per line (newline line ending), then `save`, which stores the settings and restarts:

```
ssid studio-wifi
pass wifi-password
host 192.168.1.10
port 1883
prefix remote
save
```

Other commands: `id`, `user`, `mqttpass`, `show` (passwords masked), `clear`, `help`.
Values are stored unencrypted in flash.

Or use the script, which prompts for passwords so they stay out of shell history
and auto-detects the port when one USB serial device is attached:

```sh
uv run extras/configure.py --ssid studio-wifi --host 192.168.1.10 --prefix remote
# options: --port, --broker-port, --client-id, --user, --clear, --no-save, -v
```

Without `uv`: `pip install pyserial && python3 extras/configure.py ...`.
Settings you don't pass keep their stored values.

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

See `examples/esp-idf` (`idf.py menuconfig` to set Wi-Fi and broker, then
`idf.py build flash monitor`).

## Examples

- `examples/esp-idf` — native ESP-IDF project: log inbound notes, toggle a note every second.
- `examples/client` — subscribe to incoming MIDI and log note-ons.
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
