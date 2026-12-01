#ifndef LIGHT_SENSOR_H
#define LIGHT_SENSOR_H

// Khởi tạo chân đọc cảm biến ánh sáng LM393 (YCNC 2)
void initLightSensor();

// Đọc giá trị ADC thô (lấy trung bình nhiều mẫu để chống nhiễu)
int readLightRaw(int samples = 10);

// Quy đổi ADC thô sang cường độ ánh sáng trong khoảng 0 .. 1000
// (0 = tối hoàn toàn, 1000 = sáng tối đa)
int readLightIntensity(int* rawOut = nullptr);

#endif // LIGHT_SENSOR_H
