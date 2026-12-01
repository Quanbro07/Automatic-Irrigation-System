#include "srf05.h"
#include <Arduino.h>

#define SRF05_TIMEOUT_US 30000UL // Timeout 30ms (tương đương ~5m)

// Khai báo prototype chuẩn C (đủ 3 tham số) cho hàm pulseIn trong ESP32 Core
extern unsigned long pulseIn(uint8_t pin, uint8_t state, unsigned long timeout);

void srf05_init(uint8_t trig_pin, uint8_t echo_pin) {
    pinMode(trig_pin, OUTPUT);
    pinMode(echo_pin, INPUT);
    digitalWrite(trig_pin, LOW);
}

float srf05_read_cm(uint8_t trig_pin, uint8_t echo_pin) {
    // Phát xung kích 10us trên chân Trig
    digitalWrite(trig_pin, LOW);
    delayMicroseconds(2);
    digitalWrite(trig_pin, HIGH);
    delayMicroseconds(10);
    digitalWrite(trig_pin, LOW);

    // Đọc thời gian xung HIGH (trả về 0 nếu vượt quá timeout)
    unsigned long t = pulseIn(echo_pin, HIGH, SRF05_TIMEOUT_US);
    
    if (t == 0) {
        return -1.0f;
    }

    return (0.0343f * t) / 2.0f;
}