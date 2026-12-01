#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>

#include "config.h"
#include "secrets.h"
#include "src/soil_sensor/soil_sensor.h"
#include "src/light_sensor/light_sensor.h"

WiFiClient espClient;
PubSubClient mqttClient(espClient);

unsigned long lastPublishTime = 0;
unsigned long lastReconnectAttempt = 0;

// --- YCNC #1: Biến trạng thái cập nhật LCD & mực nước (Trần Ngọc Quân) ---
unsigned long lastLcdUpdateTime = 0;
WaterLevelData latestWaterLevel = {false, -1.0f, 0.0f, 0, true};

void mqttCallback(char* topic, byte* payload, unsigned int length) {
    String message;
    for (unsigned int i = 0; i < length; i++) {
        message += (char)payload[i];
    }

    Serial.print("[MQTT] Nhan topic: ");
    Serial.print(topic);
    Serial.print(" | payload: ");
    Serial.println(message);
}

void connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) return;

    Serial.print("[WiFi] Dang ket noi toi ");
    Serial.println(WIFI_SSID);

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    unsigned long startAttempt = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 15000) {
        delay(500);
        Serial.print(".");
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("\n[WiFi] Da ket noi! IP: " + WiFi.localIP().toString());
    } else {
        Serial.println("\n[WiFi] Ket noi that bai, se thu lai sau.");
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

    // Khởi tạo YCNC #1 (HY-SRF05 + LCD 2004 I2C) trước để LCD sáng ngay lúc boot
    water_lcd_init();
    
    initSoilSensor();
    initLightSensor();

    connectWiFi();
    mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
    mqttClient.setCallback(mqttCallback);
}

void loop() {
    if (WiFi.status() != WL_CONNECTED) {
        connectWiFi();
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
        // YCCB 1: Đọc độ ẩm đất và gửi qua MQTT
        int rawSoil = 0;
        int moisturePercent = readSoilMoisturePercent(&rawSoil);

        Serial.print("[YCCB 1] ADC tho: ");
        Serial.print(rawSoil);
        Serial.print(" -> Do am dat: ");
        Serial.print(moisturePercent);
        Serial.println("%");

        if (mqttClient.connected()) {
            char payload[8];
            snprintf(payload, sizeof(payload), "%d", moisturePercent);
            bool ok = mqttClient.publish(TOPIC_SOIL_MOISTURE, payload, true);
            Serial.println(ok ? "[MQTT] Da gui do am dat." : "[MQTT] Gui that bai!");
        }

        // YCNC 2: Đọc cường độ ánh sáng (0..1000) và gửi qua MQTT
        int rawLight = 0;
        int lightIntensity = readLightIntensity(&rawLight);

        Serial.print("[YCNC 2] ADC tho: ");
        Serial.print(rawLight);
        Serial.print(" -> Cuong do anh sang: ");
        Serial.println(lightIntensity);

        if (mqttClient.connected()) {
            char lightPayload[8];
            snprintf(lightPayload, sizeof(lightPayload), "%d", lightIntensity);
            bool okLight = mqttClient.publish(TOPIC_LIGHT_INTENSITY, lightPayload, true);
            Serial.println(okLight ? "[MQTT] Da gui cuong do anh sang." : "[MQTT] Gui anh sang that bai!");
        }
    }
}