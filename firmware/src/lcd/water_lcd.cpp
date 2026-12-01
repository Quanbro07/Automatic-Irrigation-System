#include "water_lcd.h"
#include "../../config.h"
#include "../srf05/srf05.h"

#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// Khởi tạo đối tượng LCD 2004 qua I2C
static LiquidCrystal_I2C lcd(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS);

// Ký tự tự tạo (Custom char) cho thanh tiến trình mực nước đẹp mắt hơn
static uint8_t CHAR_BLOCK_FULL[8] = {
    0b11111, 0b11111, 0b11111, 0b11111,
    0b11111, 0b11111, 0b11111, 0b11111
};
static uint8_t CHAR_BLOCK_EMPTY[8] = {
    0b11111, 0b10001, 0b10001, 0b10001,
    0b10001, 0b10001, 0b10001, 0b11111
};

// Hàm phụ: in đúng 20 ký tự trên 1 dòng LCD (tự điền khoảng trắng phần dư)
// Giúp ghi đè sạch chữ cũ mà KHÔNG cần gọi lcd.clear() -> hết nhấp nháy màn hình
static void lcd_print_line(uint8_t row, const char *text) {
    char buf[LCD_COLS + 1];
    snprintf(buf, sizeof(buf), "%-20.20s", text);
    lcd.setCursor(0, row);
    lcd.print(buf);
}

// Hàm phụ: sắp xếp nổi bọt cho mảng nhỏ để lấy giá trị trung vị (median)
static void sort_floats(float *arr, int n) {
    for (int i = 0; i < n - 1; i++) {
        for (int j = 0; j < n - 1 - i; j++) {
            if (arr[j] > arr[j + 1]) {
                float tmp = arr[j];
                arr[j] = arr[j + 1];
                arr[j + 1] = tmp;
            }
        }
    }
}

void water_lcd_init(void) {
    // 1. Khởi tạo cảm biến siêu âm HY-SRF05 (dùng driver srf05.c có sẵn)
    srf05_init(PIN_ULTRASONIC_TRIG, PIN_ULTRASONIC_ECHO);

    // 2. Khởi tạo bus I2C với đúng chân SDA/SCL của ESP32 trong config.h
    Wire.begin(PIN_LCD_SDA, PIN_LCD_SCL);

    // 3. Khởi tạo LCD 2004 và bật đèn nền
    lcd.init();
    lcd.backlight();
    lcd.createChar(0, CHAR_BLOCK_FULL);
    lcd.createChar(1, CHAR_BLOCK_EMPTY);

    // Màn hình chào lúc khởi động
    lcd_print_line(0, "=== SMART GARDEN ===");
    lcd_print_line(1, "Khoi dong he thong..");
    lcd_print_line(2, "Cam bien: HY-SRF05");
    lcd_print_line(3, "Man hinh: LCD 2004");
}

WaterLevelData water_level_read(void) {
    WaterLevelData result = {false, -1.0f, 0.0f, 0, true};

    float samples[ULTRASONIC_SAMPLES];
    int valid_count = 0;

    // Đo nhiều mẫu liên tiếp để loại bỏ xung nhiễu đột biến
    for (int i = 0; i < ULTRASONIC_SAMPLES; i++) {
        float d = srf05_read_cm(PIN_ULTRASONIC_TRIG, PIN_ULTRASONIC_ECHO);
        // HY-SRF05 đo tin cậy trong khoảng 2cm .. 400cm
        if (d >= 2.0f && d <= 400.0f) {
            samples[valid_count++] = d;
        }
        // Chờ 30ms giữa các lần phát xung để tránh dội âm (echo) từ xung trước
        delay(30);
    }

    if (valid_count == 0) {
        return result; // Cảm biến timeout hoặc chưa cắm dây
    }

    // Lấy giá trị trung vị (median) -> kháng nhiễu tốt hơn trung bình cộng
    sort_floats(samples, valid_count);
    float dist = samples[valid_count / 2];

    // Quy đổi khoảng cách -> chiều cao cột nước & phần trăm (0..100%)
    // Khi nước càng đầy -> khoảng cách dist càng NHỎ (tiến về TANK_FULL_CM)
    // Khi nước càng cạn -> khoảng cách dist càng LỚN (tiến về TANK_EMPTY_CM)
    float usable_height = TANK_EMPTY_CM - TANK_FULL_CM;
    float water_h = TANK_EMPTY_CM - dist;
    if (water_h < 0.0f) water_h = 0.0f;
    if (water_h > usable_height) water_h = usable_height;

    float pct_f = (usable_height > 0.0f) ? (water_h / usable_height) * 100.0f : 0.0f;
    int pct = (int)(pct_f + 0.5f); // Làm tròn số nguyên gần nhất
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    result.valid           = true;
    result.distance_cm     = dist;
    result.water_height_cm = water_h;
    result.percent         = pct;
    result.is_low          = (pct <= WATER_LOW_THRESHOLD_PCT);

    return result;
}

void water_lcd_render(const WaterLevelData &data) {
    char line[LCD_COLS + 1];

    // Dòng 0: Tiêu đề
    lcd_print_line(0, "  MUC NUOC BINH TUOI");

    if (!data.valid) {
        lcd_print_line(1, "Loi cam bien SRF05!");
        lcd_print_line(2, "Kiem tra day/chia ap");
        lcd_print_line(3, "Trang thai: ERROR");
        return;
    }

    // Dòng 1: Phần trăm mực nước + trạng thái ngắn gọn
    const char *status_str = "BINH THUONG";
    if (data.percent == 0) {
        status_str = "CAN NUOC!";
    } else if (data.is_low) {
        status_str = "SAP HET!";
    } else if (data.percent >= 95) {
        status_str = "DAY BINH";
    }
    snprintf(line, sizeof(line), "Muc:%3d%% [%s]", data.percent, status_str);
    lcd_print_line(1, line);

    // Dòng 2: Thanh tiến trình trực quan 18 ô trong ngoặc [..................]
    const int bar_width = 18;
    int filled = (data.percent * bar_width + 50) / 100;
    lcd.setCursor(0, 2);
    lcd.print('[');
    for (int i = 0; i < bar_width; i++) {
        lcd.write((uint8_t)(i < filled ? 0 : 1));
    }
    lcd.print(']');

    // Dòng 3: Thông số khoảng cách đo (D) & chiều cao cột nước (H) để dễ kiểm chứng
    snprintf(line, sizeof(line), "D:%4.1fcm  H:%4.1fcm", data.distance_cm, data.water_height_cm);
    lcd_print_line(3, line);
}