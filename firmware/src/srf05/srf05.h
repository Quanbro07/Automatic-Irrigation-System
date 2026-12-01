#ifndef SRF05_H
#define SRF05_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Khởi tạo chân Trig và Echo
void srf05_init(uint8_t trig_pin, uint8_t echo_pin);

// Đọc khoảng cách (đơn vị cm). Trả về -1.0f nếu quá thời gian chờ
float srf05_read_cm(uint8_t trig_pin, uint8_t echo_pin);

#ifdef __cplusplus
}
#endif

#endif