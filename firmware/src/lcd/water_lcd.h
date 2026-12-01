#ifndef WATER_LCD_H
#define WATER_LCD_H

#include <stdint.h>
#include <stdbool.h>

// Kết quả đo mực nước sau khi lọc nhiễu và quy đổi
typedef struct {
    bool  valid;          // true nếu đọc cảm biến thành công, false nếu timeout/lỗi
    float distance_cm;    // Khoảng cách đo được từ cảm biến đến mặt nước (cm)
    float water_height_cm;// Chiều cao cột nước thực tế trong bình (cm)
    int   percent;        // Mực nước quy đổi ra phần trăm (0..100%)
    bool  is_low;         // true nếu mực nước <= WATER_LOW_THRESHOLD_PCT
} WaterLevelData;

// Khởi tạo HY-SRF05 và màn hình LCD 2004 I2C (gọi 1 lần trong setup())
void water_lcd_init(void);

// Đọc nhiều mẫu từ HY-SRF05, lọc trung vị (median) và tính % mực nước
WaterLevelData water_level_read(void);

// Hiển thị dữ liệu mực nước lên LCD 2004 (không gây nhấp nháy màn hình)
void water_lcd_render(const WaterLevelData &data);

#endif // WATER_LCD_H