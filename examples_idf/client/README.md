# larva client — pure ESP-IDF example

ESP-IDF port of [`examples/client`](../../examples/client), built on
esp-mqtt with no Arduino core. It logs incoming notes and sends note 60
on/off every second.

## Build

```bash
cd examples_idf/client
. $IDF_PATH/export.sh
idf.py set-target esp32s3   # or esp32
idf.py menuconfig           # Example Connection Configuration: Wi-Fi
                            # larva example: broker host/port, topic prefix
idf.py build
idf.py -p PORT flash monitor
```

## Layout

- `main/` — `app_main`: brings up Wi-Fi via `protocol_examples_common`,
  starts `MqttMidi`, polls `loop()`
- `CMakeLists.txt` — adds the repository root as a component (`larva`) and
  IDF's `protocol_examples_common`
