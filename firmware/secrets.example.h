#ifndef SECRETS_H
#define SECRETS_H

// Sao chép file này thành "secrets.h" trong cùng thư mục firmware/
// rồi điền thông tin Wi-Fi và MQTT Broker thật của bạn.
// (File secrets.h đã được .gitignore bỏ qua để không bị lộ lên Git)

#define WIFI_SSID     "TEN_WIFI_CUA_BAN"
#define WIFI_PASSWORD "MAT_KHAU_WIFI_CUA_BAN"

// MQTT Broker mặc định dùng EMQX công khai để test nhanh
// Khi chạy thực tế có thể đổi sang HiveMQ Cloud hoặc Mosquitto nội bộ
#define MQTT_SERVER   "broker.emqx.io"
#define MQTT_USER     ""   // Để trống nếu broker không yêu cầu đăng nhập
#define MQTT_PASS     ""

#endif // SECRETS_H
