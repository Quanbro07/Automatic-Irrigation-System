#include <Arduino.h>
#include "light_sensor.h"
#include "../../config.h"

void initLightSensor() {
    pinMode(PIN_LIGHT_SENSOR, INPUT);

    // Cấu hình ADC 12-bit (0..4095) và dải đo ~0..3.3V cho chân cảm biến ánh sáng
    analogReadResolution(12);
    analogSetPinAttenuation(PIN_LIGHT_SENSOR, ADC_11db);
}

int readLightRaw(int samples) {
    long sum = 0;
    for (int i = 0; i < samples; i++) {
        sum += analogRead(PIN_LIGHT_SENSOR);
        delay(5);
    }
    return (int)(sum / samples);
}

int readLightIntensity(int* rawOut) {
    int raw = readLightRaw();
    if (rawOut != nullptr) {
        *rawOut = raw;
    }

    // Module quang trở LM393 hoạt động theo chiều ngược:
    // - Trời tối  -> điện trở quang trở lớn -> điện áp AO cao -> ADC gần LIGHT_DARK_ADC   -> 0
    // - Trời sáng -> điện trở quang trở nhỏ -> điện áp AO thấp -> ADC gần LIGHT_BRIGHT_ADC -> 1000
    int intensity = map(raw, LIGHT_DARK_ADC, LIGHT_BRIGHT_ADC, 0, 1000);
    return constrain(intensity, 0, 1000);
}
