#include "pump_control.h"
#include "../../config.h"

namespace {

PumpState g_state = {false, false, false, true, -1};
unsigned long g_manual_start_ms = 0;

bool apply_relay_output(bool turn_on) {
    if (g_state.is_on == turn_on) {
        return false;
    }

    g_state.is_on = turn_on;
    digitalWrite(PIN_RELAY_PUMP, turn_on ? RELAY_ACTIVE_LEVEL : RELAY_INACTIVE_LEVEL);

    Serial.printf("[PUMP] Relay -> %s (auto=%s, manual=%s, dry_lock=%s, soil=%d%%)\n",
                  turn_on ? "ON" : "OFF",
                  g_state.auto_mode ? "true" : "false",
                  g_state.manual_active ? "true" : "false",
                  g_state.dry_run_locked ? "true" : "false",
                  g_state.last_soil_moisture_pct);
    return true;
}

}  // namespace

void pump_control_init() {
    // Ghi mức tắt trước khi đặt OUTPUT để tránh nháy kích relay lúc ESP32 boot
    digitalWrite(PIN_RELAY_PUMP, RELAY_INACTIVE_LEVEL);
    pinMode(PIN_RELAY_PUMP, OUTPUT);
    digitalWrite(PIN_RELAY_PUMP, RELAY_INACTIVE_LEVEL);

    g_state.is_on = false;
    g_state.auto_mode = false;
    g_state.manual_active = false;
    g_state.dry_run_locked = true;
    g_state.last_soil_moisture_pct = -1;
    g_manual_start_ms = 0;

    Serial.printf("[PUMP] Da khoi tao Relay GPIO %d (Active=%s, mac dinh OFF)\n",
                  PIN_RELAY_PUMP,
                  (RELAY_ACTIVE_LEVEL == HIGH) ? "HIGH" : "LOW");
}

bool pump_control_set_auto(bool enable_auto) {
    if (g_state.auto_mode == enable_auto) {
        return false;
    }

    g_state.auto_mode = enable_auto;
    g_state.manual_active = false;

    Serial.printf("[PUMP] Chuyen che do: %s\n", enable_auto ? "AUTO" : "MANUAL");

    // Khi chuyển chế độ (Auto -> Manual hoặc ngược lại), đưa relay về OFF an toàn;
    // nếu bật Auto và đất đang khô, vòng lặp pump_control_update() sẽ tự bật ngay chu kỳ kế tiếp.
    return apply_relay_output(false);
}

PumpTriggerResult pump_control_trigger_manual(bool water_valid,
                                              bool water_is_low,
                                              bool* status_changed) {
    if (status_changed != nullptr) {
        *status_changed = false;
    }

    // Ưu tiên Manual CHỈ khi người dùng đang tắt Auto
    if (g_state.auto_mode) {
        Serial.println("[PUMP] Bo qua lenh Manual vi dang bat che do Auto.");
        return PumpTriggerResult::IGNORED_AUTO_ACTIVE;
    }

    // Khóa chống chạy khô từ YCNC #1
    g_state.dry_run_locked = (!water_valid || water_is_low);
    if (g_state.dry_run_locked) {
        g_state.manual_active = false;
        bool changed = apply_relay_output(false);
        if (status_changed != nullptr) {
            *status_changed = changed;
        }
        Serial.println("[PUMP] CHAN TUOI MANUAL: Muc nuoc thap <= 20% hoac cam bien chua hop le!");
        return PumpTriggerResult::BLOCKED_DRY_RUN;
    }

    // Bắt đầu hoặc reset lại bộ đếm 5 giây tưới thủ công
    g_state.manual_active = true;
    g_manual_start_ms = millis();
    bool changed = apply_relay_output(true);
    if (status_changed != nullptr) {
        *status_changed = changed;
    }

    Serial.printf("[PUMP] Bat tuoi thu cong trong %lu ms.\n",
                  static_cast<unsigned long>(PUMP_MANUAL_DURATION_MS));
    return PumpTriggerResult::STARTED;
}

bool pump_control_update(int soil_moisture_pct,
                         bool water_valid,
                         bool water_is_low) {
    g_state.last_soil_moisture_pct = soil_moisture_pct;
    g_state.dry_run_locked = (!water_valid || water_is_low);

    // 1. Ưu tiên cao nhất: Khóa bảo vệ chống chạy khô
    if (g_state.dry_run_locked) {
        if (g_state.is_on || g_state.manual_active) {
            Serial.println("[PUMP] NGAT KHAN CAP: Muc nuoc thap <= 20% (chong chay kho)!");
        }
        g_state.manual_active = false;
        return apply_relay_output(false);
    }

    // 2. Chế độ Auto: Tự động bật/tắt theo độ ẩm đất (có hysteresis)
    if (g_state.auto_mode) {
        g_state.manual_active = false;
        if (soil_moisture_pct < 0) {
            // Chưa có dữ liệu độ ẩm hợp lệ -> giữ tắt an toàn
            return apply_relay_output(false);
        }

        if (!g_state.is_on && soil_moisture_pct < SOIL_AUTO_START_PCT) {
            Serial.printf("[PUMP][AUTO] Do am dat %d%% < %d%% -> BAT BOM\n",
                          soil_moisture_pct, SOIL_AUTO_START_PCT);
            return apply_relay_output(true);
        }

        if (g_state.is_on && soil_moisture_pct >= SOIL_AUTO_STOP_PCT) {
            Serial.printf("[PUMP][AUTO] Do am dat %d%% >= %d%% -> TAT BOM\n",
                          soil_moisture_pct, SOIL_AUTO_STOP_PCT);
            return apply_relay_output(false);
        }

        return false;
    }

    // 3. Chế độ Manual: Tự ngắt sau đúng PUMP_MANUAL_DURATION_MS (5000 ms)
    if (g_state.manual_active) {
        if (millis() - g_manual_start_ms >= PUMP_MANUAL_DURATION_MS) {
            g_state.manual_active = false;
            Serial.println("[PUMP][MANUAL] Het 5 giay -> Tu dong tat bom.");
            return apply_relay_output(false);
        }
        return false;
    }

    // Không ở Auto và không có lệnh Manual đang chạy -> đảm bảo tắt
    return apply_relay_output(false);
}

PumpState pump_control_get_state() {
    return g_state;
}

const char* pump_control_status_str() {
    return g_state.is_on ? "ON" : "OFF";
}