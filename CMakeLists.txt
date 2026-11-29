# ESP-IDF component registration. Ignored by the Arduino IDE and PlatformIO (arduino framework).
idf_component_register(
  SRCS "idf/MqttMidiIdf.cpp"
  INCLUDE_DIRS "idf" "src"
  REQUIRES mqtt freertos log
)
