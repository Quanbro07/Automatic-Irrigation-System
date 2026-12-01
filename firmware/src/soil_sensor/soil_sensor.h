#ifndef SOIL_SENSOR_H
#define SOIL_SENSOR_H

// Khởi tạo chân đọc cảm biến độ ẩm đất (YCCB 1)
void initSoilSensor();

// Đọc giá trị ADC thô (lấy trung bình nhiều mẫu để chống nhiễu)
int readSoilRaw(int samples = 10);

// Chuyển đổi ADC thô sang phần trăm độ ẩm đất (0% .. 100%)
// Nếu truyền con trỏ rawOut, hàm sẽ trả thêm giá trị ADC thô ra biến đó
int readSoilMoisturePercent(int* rawOut = nullptr);

#endif // SOIL_SENSOR_H
