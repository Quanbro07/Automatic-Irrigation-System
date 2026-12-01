#ifndef PUMP_CONTROL_H
#define PUMP_CONTROL_H

#include <Arduino.h>

enum class PumpTriggerResult : uint8_t {
    STARTED,
    IGNORED_AUTO_ACTIVE,
    BLOCKED_DRY_RUN
};

struct PumpState {
    bool is_on;
    bool auto_mode;
    bool manual_active;
    bool dry_run_locked;
    int last_soil_moisture_pct;
};

// Khởi tạo chân GPIO Relay ở mức an toàn (OFF) ngay khi boot
void pump_control_init();

// Chuyển chế độ Auto (true) / Manual (false) từ MQTT (irrigation/pump/auto)
// Trả về true nếu trạng thái Relay thay đổi (cần publish MQTT ngay)
bool pump_control_set_auto(bool enable_auto);

// Kích hoạt tưới thủ công 5s (chỉ có hiệu lực khi auto_mode == false và không cạn nước)
// status_changed = true nếu Relay đổi trạng thái
PumpTriggerResult pump_control_trigger_manual(bool water_valid,
                                              bool water_is_low,
                                              bool* status_changed);

// Cập nhật máy trạng thái bơm (non-blocking, gọi định kỳ trong loop)
// Trả về true nếu trạng thái Relay thay đổi (cần publish irrigation/pump/status)
bool pump_control_update(int soil_moisture_pct,
                         bool water_valid,
                         bool water_is_low);

// Đọc nhanh trạng thái hiện tại
PumpState pump_control_get_state();
const char* pump_control_status_str();

#endif // PUMP_CONTROL_H