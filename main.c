#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "mqtt_client.h"
#include "esp_log.h"

/* ---------------- WIFI + MQTT ---------------- */

#define WIFI_SSID "PLC4"
#define WIFI_PASS "password"

#define MQTT_URI "mqtt://biometric.mqtt.vithsutra.com:1883"
#define MQTT_USERNAME "VithsutraBiometric"
#define MQTT_PASSWORD "VithBioI0123GH"

/* ---------------- GPIO ---------------- */

#define INPUT1_GPIO 41
#define INPUT2_GPIO 42

#define LAMP1_GPIO 39
#define LAMP2_GPIO 40

/* ---------------- GLOBAL ---------------- */

esp_mqtt_client_handle_t client;

uint8_t lamp1_state = 0;
uint8_t lamp2_state = 0;

static const char *TAG = "DIO_PANEL";

/* ---------------- MQTT ---------------- */

static void mqtt_event_handler(void *handler_args,
                               esp_event_base_t base,
                               int32_t event_id,
                               void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;

    switch (event->event_id)
    {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT CONNECTED");

        esp_mqtt_client_subscribe(client, "lamp1", 0);
        esp_mqtt_client_subscribe(client, "lamp2", 0);
        break;

    case MQTT_EVENT_DATA:
    {
        char topic[32] = {0};
        char data[10] = {0};

        memcpy(topic, event->topic, event->topic_len);
        memcpy(data, event->data, event->data_len);

        int val = atoi(data);

        if (strcmp(topic, "lamp1") == 0)
        {
            lamp1_state = val;
            gpio_set_level(LAMP1_GPIO, lamp1_state);
        }
        else if (strcmp(topic, "lamp2") == 0)
        {
            lamp2_state = val;
            gpio_set_level(LAMP2_GPIO, lamp2_state);
        }

        break;
    }

    default:
        break;
    }
}

/* ---------------- WIFI ---------------- */

static void wifi_event_handler(void *arg,
                              esp_event_base_t event_base,
                              int32_t event_id,
                              void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START)
        esp_wifi_connect();

    else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED)
        esp_wifi_connect();

    else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP)
    {
        ESP_LOGI(TAG, "WIFI CONNECTED");

        esp_mqtt_client_config_t cfg = {
            .broker.address.uri = MQTT_URI,
            .credentials.username = MQTT_USERNAME,
            .credentials.authentication.password = MQTT_PASSWORD,
        };

        client = esp_mqtt_client_init(&cfg);
        esp_mqtt_client_register_event(client,
                                       ESP_EVENT_ANY_ID,
                                       mqtt_event_handler,
                                       NULL);
        esp_mqtt_client_start(client);
    }
}

void wifi_init()
{
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);

    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                        wifi_event_handler, NULL, NULL);

    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                        wifi_event_handler, NULL, NULL);

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
        },
    };

    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();
}

/* ---------------- MAIN ---------------- */

void app_main(void)
{
    nvs_flash_init();

    // INPUT CONFIG (pull-up)
    gpio_set_direction(INPUT1_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(INPUT1_GPIO, GPIO_PULLUP_ONLY);

    gpio_set_direction(INPUT2_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(INPUT2_GPIO, GPIO_PULLUP_ONLY);

    // OUTPUT CONFIG
    gpio_set_direction(LAMP1_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_direction(LAMP2_GPIO, GPIO_MODE_OUTPUT);

    wifi_init();

    uint8_t last_in1 = 1, last_in2 = 1;

    while (1)
    {
        uint8_t in1 = gpio_get_level(INPUT1_GPIO);
        uint8_t in2 = gpio_get_level(INPUT2_GPIO);

        // INPUT1 → LAMP1 + MQTT
        if (in1 != last_in1)
        {
            lamp1_state = !in1;  // active low
            gpio_set_level(LAMP1_GPIO, lamp1_state);

            if (client)
                esp_mqtt_client_publish(client, "input1", lamp1_state ? "1" : "0", 0, 1, 0);

            last_in1 = in1;
        }

        // INPUT2 → LAMP2 + MQTT
        if (in2 != last_in2)
        {
            lamp2_state = !in2;
            gpio_set_level(LAMP2_GPIO, lamp2_state);

            if (client)
                esp_mqtt_client_publish(client, "input2", lamp2_state ? "1" : "0", 0, 1, 0);

            last_in2 = in2;
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
