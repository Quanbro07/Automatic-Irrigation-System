"""
Chức năng #11 (2.0đ): Dự đoán cường độ ánh sáng bằng mô hình SARIMA / ARIMA
Luồng hoạt động:
  Firebase (/light_logs) -> Python (Resample + SARIMA/ARIMA) -> Firebase (/light_predictions) -> Node-RED Chart

Cài thư viện trước khi chạy:
  pip install requests pandas numpy statsmodels

Cách chạy:
  - Chạy 1 lần để test:        python predict_light_sarima.py --once
  - Chạy tự động mỗi 60 giây:  python predict_light_sarima.py --loop 60
"""

import argparse
import time
import warnings
from datetime import datetime, timezone, timedelta

import numpy as np
import pandas as pd
import requests
from statsmodels.tsa.statespace.sarimax import SARIMAX

warnings.filterwarnings("ignore")

# ============================================================================
# CẤU HÌNH HỆ THỐNG (ĐÃ ĐIỀN SẴN URL FIREBASE CỦA BẠN)
# ============================================================================
FIREBASE_DB_URL = "https://automatic-irrigation-sys-863af-default-rtdb.asia-southeast1.firebasedatabase.app"
FIREBASE_AUTH = ""  # Để trống nếu đang mở quyền Rules; điền Secret nếu có bật auth

FETCH_LIMIT = 500          # Số bản ghi mới nhất kéo từ Firebase
FORECAST_STEPS = 6         # Số bước tương lai muốn dự đoán (ví dụ: 6 bước tới)
MIN_POINTS_ARIMA = 8       # Tối thiểu số điểm để chạy ARIMA
SEASONAL_PERIOD = 24       # Chu kỳ mùa vụ s (24 nếu resample '1h', hoặc 96 nếu '15min')
VN_TZ = timezone(timedelta(hours=7))


def auth_suffix() -> str:
    return f"&auth={FIREBASE_AUTH}" if FIREBASE_AUTH else ""


def auth_query() -> str:
    return f"?auth={FIREBASE_AUTH}" if FIREBASE_AUTH else ""


def fetch_light_logs(limit: int = FETCH_LIMIT) -> pd.DataFrame:
    """Kéo chuỗi thời gian ánh sáng từ Firebase /light_logs."""
    url = f'{FIREBASE_DB_URL}/light_logs.json?orderBy="timestamp"&limitToLast={limit}{auth_suffix()}'
    resp = requests.get(url, timeout=15)
    resp.raise_for_status()
    raw = resp.json()

    if not raw or not isinstance(raw, dict):
        return pd.DataFrame()

    rows = []
    for _, item in raw.items():
        if isinstance(item, dict) and "light" in item and "timestamp" in item:
            rows.append({
                "timestamp": int(item["timestamp"]),
                "light": float(item["light"]),
                "interval_sec": int(item.get("interval_sec", 60)),
            })

    if not rows:
        return pd.DataFrame()

    df = pd.DataFrame(rows).sort_values("timestamp").drop_duplicates(subset=["timestamp"])
    df["dt"] = pd.to_datetime(df["timestamp"], unit="ms", utc=True).dt.tz_convert(VN_TZ)
    df = df.set_index("dt")
    return df


def build_regular_series(df: pd.DataFrame, force_interval_sec: int | None = None) -> tuple[pd.Series, int]:
    """
    Chuẩn hóa dữ liệu thành chuỗi thời gian đều bước (equidistant) cho ARIMA/SARIMA.
    Nếu có khoảng trống do mất Wi-Fi, tự động nội suy tuyến tính.
    """
    interval_sec = force_interval_sec or int(df["interval_sec"].mode().iloc[0])
    interval_sec = max(5, interval_sec)

    rule = f"{interval_sec}s"
    series = df["light"].resample(rule).mean()
    # Nội suy các điểm bị thiếu (nếu ESP32 rớt mạng tạm thời)
    series = series.interpolate(method="time").ffill().bfill()
    return series, interval_sec


def fit_and_forecast(series: pd.Series, steps: int = FORECAST_STEPS, seasonal_s: int = SEASONAL_PERIOD):
    """
    Tự động chọn mô hình phù hợp theo độ dài dữ liệu thực tế:
    - Đủ >= 2 chu kỳ mùa vụ (2 * s + 5 điểm) -> Dùng SARIMA để bắt quy luật ngày/đêm.
    - Chưa đủ 2 chu kỳ (lúc mới thu thập / demo) -> Hạ về ARIMA để dự đoán mượt, không lỗi.
    """
    n = len(series)
    if n < MIN_POINTS_ARIMA:
        raise ValueError(f"Cần tối thiểu {MIN_POINTS_ARIMA} điểm dữ liệu để dự đoán (hiện có {n}).")

    use_sarima = (seasonal_s >= 4) and (n >= 2 * seasonal_s + 5)

    if use_sarima:
        model_name = f"SARIMA(1,1,1)x(1,1,1,{seasonal_s})"
        model = SARIMAX(
            series,
            order=(1, 1, 1),
            seasonal_order=(1, 1, 1, seasonal_s),
            enforce_stationarity=False,
            enforce_invertibility=False,
        )
    else:
        model_name = "ARIMA(1,1,1)"
        model = SARIMAX(
            series,
            order=(1, 1, 1),
            seasonal_order=(0, 0, 0, 0),
            enforce_stationarity=False,
            enforce_invertibility=False,
        )

    fitted = model.fit(disp=False)
    pred = fitted.get_forecast(steps=steps)
    mean_vals = np.clip(pred.predicted_mean.values, 0.0, None)  # Cường độ sáng không âm
    conf_int = pred.conf_int()

    return model_name, mean_vals, conf_int


def push_predictions(
    model_name: str,
    series: pd.Series,
    interval_sec: int,
    forecast_vals: np.ndarray,
    history_tail: int = 30,
) -> dict:
    """Đẩy dữ liệu thực tế gần nhất + chuỗi dự đoán lên Firebase /light_predictions.json."""
    recent = series.tail(history_tail)
    last_dt = recent.index[-1]

    history_list = [
        {
            "timestamp": int(ts.timestamp() * 1000),
            "iso_time": ts.isoformat(),
            "light": round(float(val), 2),
        }
        for ts, val in recent.items()
    ]

    forecast_list = []
    for step_idx, val in enumerate(forecast_vals, start=1):
        fut_dt = last_dt + timedelta(seconds=interval_sec * step_idx)
        forecast_list.append({
            "timestamp": int(fut_dt.timestamp() * 1000),
            "iso_time": fut_dt.isoformat(),
            "light": round(float(val), 2),
        })

    payload = {
        "model": model_name,
        "interval_sec": interval_sec,
        "total_points_used": int(len(series)),
        "updated_at": datetime.now(VN_TZ).isoformat(),
        "history": history_list,
        "forecast": forecast_list,
    }

    url = f"{FIREBASE_DB_URL}/light_predictions.json{auth_query()}"
    resp = requests.put(url, json=payload, timeout=15)
    resp.raise_for_status()
    return payload


def run_once(force_interval_sec: int | None, seasonal_s: int, steps: int):
    print(f"[{datetime.now(VN_TZ).strftime('%H:%M:%S')}] Đang kéo dữ liệu từ Firebase...")
    df = fetch_light_logs()
    if df.empty:
        print("  -> Chưa có dữ liệu trong /light_logs. Hãy chạy Node-RED ghi mẫu trước.")
        return

    series, interval_sec = build_regular_series(df, force_interval_sec=force_interval_sec)
    print(f"  -> Đã đọc {len(df)} bản ghi gốc, chuẩn hóa thành {len(series)} bước đều (interval={interval_sec}s).")

    if len(series) < MIN_POINTS_ARIMA:
        print(f"  -> Chưa đủ {MIN_POINTS_ARIMA} điểm để chạy mô hình (hiện có {len(series)}). Đợi thêm mẫu...")
        return

    model_name, forecast_vals, _ = fit_and_forecast(series, steps=steps, seasonal_s=seasonal_s)
    result = push_predictions(model_name, series, interval_sec, forecast_vals)

    print(f"  -> Thành công! Mô hình: {result['model']}")
    print("  -> Dự đoán các bước tiếp theo:")
    for item in result["forecast"]:
        print(f"     {item['iso_time'][11:19]} : {item['light']}")


def main():
    parser = argparse.ArgumentParser(description="Dự đoán cường độ ánh sáng bằng SARIMA/ARIMA từ Firebase.")
    parser.add_argument("--once", action="store_true", help="Chạy 1 lần rồi thoát.")
    parser.add_argument("--loop", type=int, default=60, help="Chu kỳ tự chạy lại (giây), mặc định 60s.")
    parser.add_argument("--interval", type=int, default=None, help="Ép bước thời gian resample (giây), ví dụ 60 hoặc 3600.")
    parser.add_argument("--seasonal", type=int, default=SEASONAL_PERIOD, help="Chu kỳ mùa vụ s cho SARIMA (mặc định 24).")
    parser.add_argument("--steps", type=int, default=FORECAST_STEPS, help="Số bước tương lai cần dự đoán (mặc định 6).")
    args = parser.parse_args()

    if args.once:
        run_once(args.interval, args.seasonal, args.steps)
        return

    print(f"Bắt đầu dịch vụ dự đoán ánh sáng (lặp mỗi {args.loop}s). Nhấn Ctrl+C để dừng.")
    while True:
        try:
            run_once(args.interval, args.seasonal, args.steps)
        except Exception as exc:
            print(f"  [LỖI] {exc}")
        time.sleep(args.loop)


if __name__ == "__main__":
    main()