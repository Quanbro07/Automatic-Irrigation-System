"""
Script nạp dữ liệu bức xạ mặt trời thực tế tại TP.HCM (Open-Meteo API) vào Firebase /light_logs
Mục đích: Tạo tập lịch sử nền 7 ngày (~168 giờ, chuẩn thang 0-1000) để mô hình SARIMA(1,1,1)x(1,1,1,24)
học đúng chu kỳ ngày/đêm 24h trước khi nối tiếp dữ liệu realtime từ ESP32.

Nguồn dữ liệu: https://open-meteo.com/en/docs (Miễn phí, không cần API key)
Cài thư viện:  pip install requests

Cách chạy:
  - Xóa mẫu test cũ và nạp 7 ngày TP.HCM (khuyên dùng):
      python seed_openmeteo_hcm.py --days 7 --clear
  - Nạp thêm không xóa dữ liệu cũ:
      python seed_openmeteo_hcm.py --days 7
"""

import argparse
from datetime import datetime, timezone, timedelta

import requests

# ============================================================================
# CẤU HÌNH FIREBASE & TỌA ĐỘ TP. HỒ CHÍ MINH
# ============================================================================
FIREBASE_DB_URL = "https://automatic-irrigation-sys-863af-default-rtdb.asia-southeast1.firebasedatabase.app"
FIREBASE_AUTH = ""  # Để trống nếu đang mở quyền Rules

HCM_LAT = 10.8231
HCM_LON = 106.6297
VN_TZ = timezone(timedelta(hours=7))

OPEN_METEO_FORECAST_URL = "https://api.open-meteo.com/v1/forecast"


def auth_query() -> str:
    return f"?auth={FIREBASE_AUTH}" if FIREBASE_AUTH else ""


def fetch_openmeteo_hcm(past_days: int = 7) -> list[dict]:
    """
    Kéo dữ liệu bức xạ sóng ngắn theo giờ (shortwave_radiation, W/m^2) tại TP.HCM
    từ Open-Meteo Forecast API (past_days: 1..92), chỉ giữ các mốc <= thời điểm hiện tại.
    """
    params = {
        "latitude": HCM_LAT,
        "longitude": HCM_LON,
        "hourly": "shortwave_radiation",
        "past_days": max(2, min(past_days, 92)),
        "forecast_days": 1,
        "timezone": "Asia/Ho_Chi_Minh",
    }

    resp = requests.get(OPEN_METEO_FORECAST_URL, params=params, timeout=20)
    resp.raise_for_status()
    data = resp.json()

    hourly = data.get("hourly", {})
    times = hourly.get("time", [])
    rads = hourly.get("shortwave_radiation", [])

    now_vn = datetime.now(VN_TZ)
    records = []

    for t_str, rad in zip(times, rads):
        if rad is None:
            continue
        # Open-Meteo trả về dạng "2026-12-01T11:00" theo timezone Asia/Ho_Chi_Minh
        dt_vn = datetime.fromisoformat(t_str).replace(tzinfo=VN_TZ)
        if dt_vn > now_vn:
            # Tuyệt đối không lấy dữ liệu dự báo tương lai của Open-Meteo
            continue

        # Chuẩn hóa thang 0..1000 (bức xạ TP.HCM tự nhiên 0..~1000 W/m^2)
        light_val = round(min(1000.0, max(0.0, float(rad))), 2)

        records.append({
            "key": f"om_{dt_vn.strftime('%Y%m%d_%H%M')}",
            "value": {
                "light": light_val,
                "samples": 1,
                "interval_sec": 3600,
                "source": "open-meteo-hcm",
                "timestamp": int(dt_vn.timestamp() * 1000),
                "iso_time": dt_vn.isoformat(),
            },
        })

    return records


def upload_to_firebase(records: list[dict], clear_old: bool = False):
    if not records:
        print("Không có bản ghi nào để đẩy lên Firebase.")
        return

    payload_map = {item["key"]: item["value"] for item in records}
    logs_url = f"{FIREBASE_DB_URL}/light_logs.json{auth_query()}"

    if clear_old:
        # PUT sẽ thay thế toàn bộ /light_logs cũ bằng dữ liệu TP.HCM sạch
        resp = requests.put(logs_url, json=payload_map, timeout=20)
    else:
        # PATCH chỉ thêm/cập nhật các key om_... mà giữ nguyên dữ liệu ESP32 đã có
        resp = requests.patch(logs_url, json=payload_map, timeout=20)
    resp.raise_for_status()

    # Cập nhật luôn /light_latest bằng bản ghi mới nhất
    latest_url = f"{FIREBASE_DB_URL}/light_latest.json{auth_query()}"
    requests.put(latest_url, json=records[-1]["value"], timeout=15).raise_for_status()


def main():
    parser = argparse.ArgumentParser(description="Nạp dữ liệu ánh sáng TP.HCM từ Open-Meteo lên Firebase.")
    parser.add_argument("--days", type=int, default=7, help="Số ngày lịch sử muốn kéo (mặc định 7 ngày = ~168 giờ).")
    parser.add_argument("--clear", action="store_true", help="Xóa dữ liệu test cũ trong /light_logs trước khi nạp.")
    args = parser.parse_args()

    print(f"Đang kéo dữ liệu bức xạ mặt trời TP.HCM ({args.days} ngày gần nhất) từ Open-Meteo...")
    records = fetch_openmeteo_hcm(past_days=args.days)
    print(f"  -> Lấy được {len(records)} điểm theo giờ (từ {records[0]['value']['iso_time']} đến {records[-1]['value']['iso_time']}).")

    vals = [r["value"]["light"] for r in records]
    print(f"  -> Thang đo (0-1000): Min = {min(vals)}, Max = {max(vals)}, Mới nhất = {vals[-1]}")

    mode_str = "PUT (xóa cũ, ghi mới)" if args.clear else "PATCH (giữ dữ liệu cũ)"
    print(f"Đang đẩy lên Firebase /light_logs bằng {mode_str}...")
    upload_to_firebase(records, clear_old=args.clear)
    print("Hoàn tất! Giờ bạn có thể chạy: python predict_light_sarima.py --once --eval")


if __name__ == "__main__":
    main()