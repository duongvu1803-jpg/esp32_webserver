#include <DHT20.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <Wire.h>

#include "global.h"
#include "mainserver.h"
#include "sensor_avg.h"

// Cau hinh CoreIOT MQTT (ThingsBoard API)
static constexpr char COREIOT_HOST[] = "app.coreiot.io";
static constexpr uint16_t COREIOT_PORT = 1883;
static constexpr char COREIOT_CLIENT_ID[] = "YoloUNO_TEAM_01";
static constexpr char COREIOT_TOKEN[] = "YoloUNO_TEAM";
static constexpr char COREIOT_TELEMETRY_TOPIC[] = "v1/devices/me/telemetry";

static constexpr unsigned long TELEMETRY_INTERVAL_MS = 10000;
static constexpr unsigned long MQTT_BACKOFF_MIN_MS = 1000;
static constexpr unsigned long MQTT_BACKOFF_MAX_MS = 30000;

// Nguong nhiet do tu Bai 2
static constexpr float T_CAUTION = 30.0f;
static constexpr float T_WARNING = 35.0f;
static constexpr float T_DANGER = 40.0f;

static const char *tempLevel(float t) {
  if (t >= T_DANGER) {
    return "danger";
  }
  if (t >= T_WARNING) {
    return "warning";
  }
  if (t >= T_CAUTION) {
    return "caution";
  }
  return "ok";
}

static void publishDangerAlert(PubSubClient &mqtt, bool tempEntered,
                               bool humEntered, float t, float h) {
  const char *source = (tempEntered && humEntered)
                           ? "temperature,humidity"
                           : (tempEntered ? "temperature" : "humidity");
  char alertPayload[192];
  snprintf(alertPayload, sizeof(alertPayload),
           "{\"alert\":\"DANGER\",\"alert_source\":\"%s\","
           "\"temp_danger\":%s,\"hum_danger\":%s,"
           "\"alert_temp\":%.2f,\"alert_hum\":%.2f}",
           source, tempEntered ? "true" : "false",
           humEntered ? "true" : "false", t, h);

  if (mqtt.publish(COREIOT_TELEMETRY_TOPIC, alertPayload)) {
    Serial.printf("[ALERT] Sent danger alert: %s\n", alertPayload);
  } else {
    Serial.println("[ALERT] Failed to publish danger alert");
  }
}

void internet_task(void *pvParameters) {
  // MQTT client thuoc so huu doc quyen cua internet_task
  WiFiClient espClient;
  espClient.setTimeout(3);
  PubSubClient mqtt(espClient);
  mqtt.setServer(COREIOT_HOST, COREIOT_PORT);
  mqtt.setBufferSize(512);

  while (1) {
    if (xSemaphoreTake(xBinarySemaphoreInternet, portMAX_DELAY) == pdTRUE) {
      if (!isWifiConnected) {
        continue;
      }

      Serial.println("[NET] Internet ready");

      unsigned long backoff_ms = MQTT_BACKOFF_MIN_MS;
      unsigned long last_retry_ms = 0;
      unsigned long last_pub_ms = 0;
      bool first_retry = true;
      bool first_pub = true;
      bool prev_temp_danger = false;
      bool prev_hum_danger = false;

      while (isWifiConnected && WiFi.status() == WL_CONNECTED) {
        if (!mqtt.connected()) {
          if (first_retry || (millis() - last_retry_ms >= backoff_ms)) {
            first_retry = false;
            last_retry_ms = millis();

            Serial.printf("[MQTT] Connecting to %s:%u...\n", COREIOT_HOST,
                          COREIOT_PORT);
            if (mqtt.connect(COREIOT_CLIENT_ID, COREIOT_TOKEN, NULL)) {
              Serial.println("[MQTT] Connected to CoreIOT");
              backoff_ms = MQTT_BACKOFF_MIN_MS;
              first_pub = true;
            } else {
              Serial.printf("[MQTT] Connect failed (rc=%d), retry in %lu ms\n",
                            mqtt.state(), backoff_ms);
              backoff_ms = backoff_ms * 2;
              if (backoff_ms > MQTT_BACKOFF_MAX_MS) {
                backoff_ms = MQTT_BACKOFF_MAX_MS;
              }
            }
          }
        } else {
          mqtt.loop();

          if (first_pub || (millis() - last_pub_ms >= TELEMETRY_INTERVAL_MS)) {
            first_pub = false;
            last_pub_ms = millis();

            float t = 0.0f;
            float h = 0.0f;
            const char *h_level = nullptr;

            if (getAverage(&t, &h, &h_level)) {
              const char *t_level = tempLevel(t);
              const char *h_str = (h_level != nullptr) ? h_level : "ok";

              char payload[160];
              snprintf(payload, sizeof(payload),
                       "{\"temperature\":%.2f,\"humidity\":%.2f,"
                       "\"temp_level\":\"%s\",\"hum_level\":\"%s\"}",
                       t, h, t_level, h_str);

              if (mqtt.publish(COREIOT_TELEMETRY_TOPIC, payload)) {
                Serial.printf("[MQTT] Telemetry sent: %s\n", payload);
              } else {
                Serial.println("[MQTT] Telemetry publish failed");
              }

              bool cur_temp_danger = (strcmp(t_level, "danger") == 0);
              bool cur_hum_danger = (strcmp(h_str, "danger") == 0);
              bool temp_entered = (!prev_temp_danger && cur_temp_danger);
              bool hum_entered = (!prev_hum_danger && cur_hum_danger);

              if (temp_entered || hum_entered) {
                publishDangerAlert(mqtt, temp_entered, hum_entered, t, h);
              }

              prev_temp_danger = cur_temp_danger;
              prev_hum_danger = cur_hum_danger;
            }
          }
        }

        // Ngu ngan de phan ung ngay khi nhan BOOT (isWifiConnected = false)
        vTaskDelay(pdMS_TO_TICKS(100));
      }

      if (mqtt.connected()) {
        mqtt.disconnect();
      }
      espClient.stop();
      Serial.println("[MQTT] Stopped (WiFi disconnected / BOOT)");
    }
  }
}

void sensor_task(void *pvParameters) {
  // YoloUNO I2C connector.
  constexpr int sdaPin = 11;
  constexpr int sclPin = 12;
  if (!Wire.begin(sdaPin, sclPin)) {
    Serial.println("[DHT20] Could not initialize I2C");
    vTaskDelete(nullptr);
    return;
  }

  DHT20 sensor(&Wire);
  bool sensorReady = false;
  TickType_t lastWake = xTaskGetTickCount();
  while (1) {
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(2000));

    if (!sensorReady) {
      sensorReady = sensor.begin();
      if (!sensorReady) {
        Serial.println("[DHT20] Sensor not detected at I2C address 0x38");
        continue;
      }
    }

    const int status = sensor.read();
    if (status != DHT20_OK) {
      Serial.printf("[DHT20] Read failed (%d)\n", status);
      sensorReady = false;
      continue;
    }

    glob_temperature = sensor.getTemperature();
    glob_humidity = sensor.getHumidity();

    // Bai 1: Them mau vao bo dem vong
    addSample(glob_temperature, glob_humidity);

    float t_avg;
    float h_avg;

    // Tinh va in gia tri trung binh
    if (getAverage(&t_avg, &h_avg)) {
      Serial.printf("[SENSOR] Raw: T=%.2f C, H=%.2f %% | "
                    "AVG: T=%.2f C, H=%.2f %%\n",
                    glob_temperature, glob_humidity, t_avg, h_avg);
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("[BOOT] YoloUNO starting...");

  // Khoi tao binary semaphore cua bai 0
  xBinarySemaphoreInternet = xSemaphoreCreateBinary();

  // Bai 1: Khoi tao mutex
  xSensorMutex = xSemaphoreCreateMutex();

  // Kiem tra khoi tao thanh cong
  if (xBinarySemaphoreInternet == NULL || xSensorMutex == NULL) {
    Serial.println("[ERROR] Semaphore/Mutex creation failed");
    return;
  }

  // Khoi tao cac task
  xTaskCreate(main_server_task, "server", 8192, NULL, 2, NULL);

  xTaskCreate(internet_task, "internet", 8192, NULL, 1, NULL);

  // Formatting floating-point sensor readings and DHT20 I2C use additional stack.
  xTaskCreate(sensor_task, "sensor", 4096, NULL, 1, NULL);
}

void loop() { vTaskDelay(pdMS_TO_TICKS(1000)); }
