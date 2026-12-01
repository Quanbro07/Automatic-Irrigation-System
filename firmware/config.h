#ifndef CONFIG_H
#define CONFIG_H

// ============================================================================
// PHÂN CHIA CHÂN CẮM ESP32 NodeMCU LuaNode32 (38 chân)
// Lưu ý:
// - Cảm biến analog BẮT BUỘC dùng chân ADC1 (32, 33, 34, 35, 36, 39) vì ADC2
//   không hoạt động khi bật Wi-Fi.
// - Không dùng GPIO 6..11 (Flash nội) và tránh GPIO 0, 2, 12, 15 (Strapping).
// ============================================================================

// --- Phần của Giáp Đăng Khoa (24127186) ---
#define PIN_SOIL_MOISTURE   34   // YCCB 1: Cảm biến độ ẩm đất (AO - ADC1, Input-only)
#define PIN_LIGHT_SENSOR    35   // YCNC 2: Cảm biến ánh sáng LM393 (AO - ADC1, Input-only)

// --- Phần của Trần Ngọc Quân (24127518) ---
#define PIN_RELAY_PUMP      26   // YCCB 2: Module Relay 5V điều khiển máy bơm (Digital OUT)
#define PIN_ULTRASONIC_TRIG 18   // YCNC 1: Cảm biến siêu âm HY-SRF05 - TRIG (Digital OUT)
#define PIN_ULTRASONIC_ECHO 19   // YCNC 1: Cảm biến siêu âm HY-SRF05 - ECHO (Digital IN, qua cầu chia áp 1kOhm)
#define PIN_LCD_SDA         21   // YCNC 1: Màn hình LCD 2004 I2C - SDA
#define PIN_LCD_SCL         22   // YCNC 1: Màn hình LCD 2004 I2C - SCL

// ============================================================================
// CẤU HÌNH YCNC #1: CẢM BIẾN SIÊU ÂM HY-SRF05 + MÀN HÌNH LCD 2004 I2C
// ============================================================================
// Địa chỉ I2C của mạch chuyển đổi PCF8574 (thường là 0x27, một số mạch là 0x3F)
#define LCD_I2C_ADDR              0x27
#define LCD_COLS                  20
#define LCD_ROWS                  4

// Thông số hiệu chỉnh bình chứa nước (ĐO THỰC TẾ bằng thước rồi điền lại!)
// - TANK_EMPTY_CM: khoảng cách từ mặt cảm biến xuống ĐÁY BÌNH (khi cạn nước, 0%)
// - TANK_FULL_CM : khoảng cách từ mặt cảm biến xuống MỰC NƯỚC ĐẦY (100%)
//   Lưu ý: HY-SRF05 có vùng mù ~2cm, nên đặt cảm biến cao hơn mực đầy >= 3-4cm.
#define TANK_EMPTY_CM             25.0f
#define TANK_FULL_CM              5.0f

// Ngưỡng cảnh báo mực nước thấp (%) -> dùng để cảnh báo LCD & bảo vệ bơm chạy khô
#define WATER_LOW_THRESHOLD_PCT   20

// Lọc nhiễu siêu âm (lấy trung vị N mẫu mỗi lần đo) & chu kỳ cập nhật LCD (ms)
#define ULTRASONIC_SAMPLES        5
#define LCD_REFRESH_INTERVAL_MS   500

// ============================================================================
// CẤU HÌNH YCCB #2: ĐIỀU KHIỂN MÁY BƠM RELAY 5V (Trần Ngọc Quân)
// ============================================================================
// Module Relay 5V có Opto kích mức CAO (HIGH = bật bơm, LOW = tắt bơm).
// Nếu đổi sang module kích mức thấp, chỉ cần đảo 2 hằng số này.
#define RELAY_ACTIVE_LEVEL        HIGH
#define RELAY_INACTIVE_LEVEL      LOW

// Ngưỡng độ ẩm đất (%) cho chế độ Auto (có trễ hysteresis chống bật/tắt liên tục)
// - Dưới SOIL_AUTO_START_PCT : tự động bật bơm
// - Từ SOIL_AUTO_STOP_PCT trở lên : tự động tắt bơm
#define SOIL_AUTO_START_PCT       30
#define SOIL_AUTO_STOP_PCT        50

// Lọc nhiễu ADC độ ẩm đất & chu kỳ cập nhật logic bơm (ms)
#define SOIL_ADC_SAMPLES          5
#define PUMP_CONTROL_INTERVAL_MS  200

// ============================================================================
// CẤU HÌNH MQTT CHUNG (ESP32 <-> Node-RED)
// Lưu ý: Wi-Fi SSID/Password và MQTT user/pass đặt riêng trong file secrets.h
// ============================================================================
#define MQTT_PORT                 1883

// ESP32 -> Node-RED (Publish)
#define TOPIC_SOIL_MOISTURE       "irrigation/sensor/moisture"     // Payload: số % (0..100)  [Khoa - YCCB 1]
#define TOPIC_LIGHT_INTENSITY     "irrigation/sensor/light"        // Payload: giá trị sáng   [Khoa - YCNC 2]
#define TOPIC_WATER_LEVEL         "irrigation/sensor/water_level"  // Payload: lượng nước (%) [Quân - YCNC 1]
#define TOPIC_PUMP_STATUS         "irrigation/pump/status"         // Payload: "ON" / "OFF"   [Quân - YCCB 2]

// Node-RED -> ESP32 (Subscribe)
#define TOPIC_PUMP_AUTO           "irrigation/pump/auto"           // Payload: "true" / "false" [Quân - YCCB 2]
#define TOPIC_PUMP_MANUAL         "irrigation/pump/manual"         // Payload: "1" (tưới 5s)    [Quân - YCCB 2]
    
// ============================================================================
// THAM SỐ HIỆU CHỈNH & THỜI GIAN (có thể chỉnh lại khi đo thực tế)
// ============================================================================
#define SOIL_DRY_ADC              4095  // Giá trị ADC khi đất khô hoàn toàn (hiệu chỉnh thực tế)
#define SOIL_WET_ADC              1500  // Giá trị ADC khi đất ướt hoàn toàn (hiệu chỉnh thực tế)

#define LIGHT_DARK_ADC            4095  // Giá trị ADC khi che tối hoàn toàn (-> 0)
#define LIGHT_BRIGHT_ADC          3300  // Giá trị ADC khi sáng mạnh / rọi flash (-> 1000)

#define SENSOR_PUBLISH_INTERVAL_MS 5000 // Chu kỳ gửi dữ liệu cảm biến lên MQTT (ms)
#define PUMP_MANUAL_DURATION_MS    5000 // Thời gian tưới thủ công mỗi lần bấm (5 giây)

#endif // CONFIG_H
