#include <Arduino.h>
#include "soil_sensor.h"
#include "../../config.h"

void initSoilSensor() {
    pinMode(PIN_SOIL_MOISTURE, INPUT);

    analogReadResolution(12);
    analogSetPinAttenuation(PIN_SOIL_MOISTURE, ADC_11db);
}

int readSoilRaw(int samples) {
    long sum = 0;
    for (int i = 0; i < samples; i++) {
        sum += analogRead(PIN_SOIL_MOISTURE);
        delay(5);
    }
    return (int)(sum / samples);
}

int readSoilMoisturePercent() {
    int raw = readSoilRaw();

    // Đất khô -> điện trở lớn -> điện áp cao -> ADC gần SOIL_DRY_ADC (4095) -> 0%
    // Đất ướt -> điện trở nhỏ -> điện áp thấp -> ADC gần SOIL_WET_ADC (1500) -> 100%
    int percent = map(raw, SOIL_DRY_ADC, SOIL_WET_ADC, 0, 100);
    return constrain(percent, 0, 100);
}
