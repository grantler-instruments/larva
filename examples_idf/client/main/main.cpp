#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"

#include "MqttMidiIdf.h"

static const char *TAG = "larva-example";
static MqttMidi midi;

static void onNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) {
  ESP_LOGI(TAG, "note on  ch=%u note=%u vel=%u", channel, note, velocity);
}

static void onNoteOff(uint8_t channel, uint8_t note, uint8_t velocity) {
  ESP_LOGI(TAG, "note off ch=%u note=%u vel=%u", channel, note, velocity);
}

static void onConnect() { ESP_LOGI(TAG, "MQTT connected"); }
static void onDisconnect() { ESP_LOGW(TAG, "MQTT disconnected"); }

extern "C" void app_main(void) {
  ESP_ERROR_CHECK(nvs_flash_init());
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  ESP_ERROR_CHECK(example_connect());  // Wi-Fi from menuconfig

  midi.setHandleNoteOn(onNoteOn);
  midi.setHandleNoteOff(onNoteOff);
  midi.setHandleConnect(onConnect);
  midi.setHandleDisconnect(onDisconnect);

  MqttMidiConfig config;
  config.brokerHost = CONFIG_LARVA_BROKER_HOST;
  config.brokerPort = CONFIG_LARVA_BROKER_PORT;
  config.topicPrefix = CONFIG_LARVA_TOPIC_PREFIX;
  config.clientId = "larva-idf-example";
  if (!midi.begin(config)) {
    ESP_LOGE(TAG, "MqttMidi begin failed");
    return;
  }

  TickType_t lastNote = xTaskGetTickCount();
  bool noteActive = false;
  while (true) {
    midi.loop();

    if (midi.connected() && xTaskGetTickCount() - lastNote >= pdMS_TO_TICKS(1000)) {
      lastNote = xTaskGetTickCount();
      noteActive ? midi.sendNoteOff(60, 0, 1) : midi.sendNoteOn(60, 100, 1);
      noteActive = !noteActive;
    }

    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
