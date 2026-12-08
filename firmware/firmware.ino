#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>

#include "config.h"
#include "secrets.h"
#include "src/soil_sensor/soil_sensor.h"
#include "src/light_sensor/light_sensor.h"
#include "src/lcd/water_lcd.h"
#include "src/pump/pump_control.h"

WiFiClient espClient;
PubSubClient mqttClient(espClient);

unsigned long lastPublishTime = 0;
unsigned long lastReconnectAttempt = 0;
unsigned long lastWifiAttempt = 0;

// --- YCNC #1: Biến trạng thái cập nhật LCD & mực nước (Trần Ngọc Quân) ---
unsigned long lastLcdUpdateTime = 0;
WaterLevelData latestWaterLevel = { false, -1.0f, 0.0f, 0, true };

// --- YCCB #2: Biến trạng thái điều khiển máy bơm & độ ẩm gần nhất ---
unsigned long lastPumpUpdateTime = 0;
int latestSoilMoisture = -1;

void publishPumpStatus() {
    if (!mqttClient.connected()) return;
    const char* statusStr = pump_control_status_str();
    mqttClient.publish(TOPIC_PUMP_STATUS, statusStr, true);
    Serial.printf("[MQTT] Publish %s = %s\n", TOPIC_PUMP_STATUS, statusStr);
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
    String message;
    for (unsigned int i = 0; i < length; i++) {
        message += (char)payload[i];
    }
    message.trim();

    Serial.print("[MQTT] Nhan topic: ");
    Serial.print(topic);
    Serial.print(" | payload: ");
    Serial.println(message);

    // YCCB #2: Nhận lệnh bật/tắt chế độ Auto từ Node-RED
    if (strcmp(topic, TOPIC_PUMP_AUTO) == 0) {
        String lower = message;
        lower.toLowerCase();
        bool enableAuto = (lower == "true" || lower == "1" || lower == "on");
        if (pump_control_set_auto(enableAuto)) {
            publishPumpStatus();
        }
        return;
    }

    // YCCB #2: Nhận lệnh tưới thủ công 5s từ Node-RED
    if (strcmp(topic, TOPIC_PUMP_MANUAL) == 0) {
        String lower = message;
        lower.toLowerCase();
        if (lower == "1" || lower == "true" || lower == "on") {
            bool statusChanged = false;
            PumpTriggerResult res = pump_control_trigger_manual(
                latestWaterLevel.valid,
                latestWaterLevel.is_low,
                &statusChanged
            );
            if (statusChanged || res == PumpTriggerResult::BLOCKED_DRY_RUN) {
                publishPumpStatus();
            }
        }
        return;
    }
}

void connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) return;

    Serial.print("[WiFi] Dang ket noi toi ");
    Serial.println(WIFI_SSID);

    // Xóa trạng thái Wi-Fi cũ để tránh kẹt khi kết nối lại
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(true);
    delay(200);

    // Chống ngủ modem & giảm công suất phát nhẹ (15dBm) để tránh sụt áp USB lúc bắt tay Wi-Fi
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.setTxPower(WIFI_POWER_15dBm);

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    unsigned long startAttempt = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 15000) {
        delay(500);
        Serial.print(".");
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("\n[WiFi] Da ket noi! IP: " + WiFi.localIP().toString()
                       + " | RSSI: " + String(WiFi.RSSI()) + " dBm");
    } else {
        Serial.print("\n[WiFi] Ket noi that bai (status=");
        Serial.print(WiFi.status());
        Serial.println("), se thu lai sau 10s.");
    }
}

bool reconnectMQTT() {
  String clientId = "ESP32-Irrigation-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  Serial.print("[MQTT] Dang ket noi toi ");
  Serial.print(MQTT_SERVER);
  Serial.print(" ... ");

  bool connected = false;
  if (strlen(MQTT_USER) > 0) {
    connected = mqttClient.connect(clientId.c_str(), MQTT_USER, MQTT_PASS);
  } else {
    connected = mqttClient.connect(clientId.c_str());
  }

    if (connected) {
        Serial.println("Thanh cong!");
        mqttClient.subscribe(TOPIC_PUMP_AUTO);
        mqttClient.subscribe(TOPIC_PUMP_MANUAL);
        publishPumpStatus();
    } else {
        Serial.print("Loi, rc=");
        Serial.println(mqttClient.state());
    }
    return connected;
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== HE THONG TUOI CAY THONG MINH (ESP32) ===");

    // Khởi tạo Relay OFF an toàn ngay lúc boot (YCCB #2)
    pump_control_init();

    // Khởi tạo YCNC #1 (HY-SRF05 + LCD 2004 I2C) trước để LCD sáng ngay lúc boot
    water_lcd_init();
    
    initSoilSensor();
    initLightSensor();
    latestSoilMoisture = readSoilMoisturePercent();


  connectWiFi();
  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
}

void loop() {
    if (WiFi.status() != WL_CONNECTED) {
        unsigned long nowWifi = millis();
        if (nowWifi - lastWifiAttempt >= 10000) {
            lastWifiAttempt = nowWifi;
            connectWiFi();
        }
    }

  if (WiFi.status() == WL_CONNECTED && !mqttClient.connected()) {
    unsigned long now = millis();
    if (now - lastReconnectAttempt >= 5000) {
      lastReconnectAttempt = now;
      reconnectMQTT();
    }
  } else if (mqttClient.connected()) {
    mqttClient.loop();
  }

    unsigned long now = millis();

    // --- YCNC #1: Đọc cảm biến siêu âm & cập nhật LCD 2004 mỗi 500ms ---
    if (now - lastLcdUpdateTime >= LCD_REFRESH_INTERVAL_MS) {
        lastLcdUpdateTime = now;
        latestWaterLevel = water_level_read();
        water_lcd_render(latestWaterLevel);
    }

    // --- YCCB #2: Cập nhật máy trạng thái bơm (Auto / Manual 5s / Chống chạy khô) mỗi 200ms ---
    if (now - lastPumpUpdateTime >= PUMP_CONTROL_INTERVAL_MS) {
        lastPumpUpdateTime = now;
        if (pump_control_update(latestSoilMoisture,
                                latestWaterLevel.valid,
                                latestWaterLevel.is_low)) {
            publishPumpStatus();
        }
    }

    // --- Chu kỳ gửi dữ liệu cảm biến lên MQTT (mỗi 5s) ---
    if (now - lastPublishTime >= SENSOR_PUBLISH_INTERVAL_MS) {
        lastPublishTime = now;

        if (mqttClient.connected() && latestWaterLevel.valid) {
            char waterPayload[8];
            snprintf(waterPayload, sizeof(waterPayload), "%d", latestWaterLevel.percent);
            mqttClient.publish(TOPIC_WATER_LEVEL, waterPayload);

            Serial.printf("[MQTT] Publish %s = %s%% (D=%.1fcm, H=%.1fcm)\n",
                          TOPIC_WATER_LEVEL,
                          waterPayload,
                          latestWaterLevel.distance_cm,
                          latestWaterLevel.water_height_cm);
        }

        // YCCB 1: Đọc độ ẩm đất và gửi qua MQTT
        int moisturePercent = readSoilMoisturePercent();
        latestSoilMoisture = moisturePercent;

        Serial.print("[YCCB 1] Do am dat: ");
        Serial.print(moisturePercent);
        Serial.println("%");

        if (mqttClient.connected()) {
            char payload[8];
            snprintf(payload, sizeof(payload), "%d", moisturePercent);
            bool ok = mqttClient.publish(TOPIC_SOIL_MOISTURE, payload, true);
        }

        // YCNC 2: Đọc cường độ ánh sáng và gửi qua MQTT
        int lightIntensity = readLightIntensity();

        Serial.print("[YCNC 2] Cuong do anh sang: ");
        Serial.println(lightIntensity);

        if (mqttClient.connected()) {
            char lightPayload[8];
            snprintf(lightPayload, sizeof(lightPayload), "%d", lightIntensity);
            bool okLight = mqttClient.publish(TOPIC_LIGHT_INTENSITY, lightPayload, true);
        }
    }
}