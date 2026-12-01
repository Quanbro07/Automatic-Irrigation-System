"""
Chức năng #11 (2.0đ): Dự đoán cường độ ánh sáng (thang 0-1000) bằng SARIMA / ARIMA
Luồng hoạt động:
  Open-Meteo (lịch sử TP.HCM) + ESP32/Node-RED (realtime) -> Firebase (/light_logs)
  -> Python (Resample 1h + SARIMA s=24) -> Firebase (/light_predictions) -> Node-RED Chart

Cài thư viện trước khi chạy:
  pip install requests pandas numpy statsmodels

Cách chạy:
  - Chạy 1 lần + in độ chính xác MAE/RMSE:  python predict_light_sarima.py --once --eval
  - Chạy ngầm tự động mỗi 60 giây:          python predict_light_sarima.py --loop 60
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
# CẤU HÌNH HỆ THỐNG
# ============================================================================
FIREBASE_DB_URL = "https://automatic-irrigation-sys-863af-default-rtdb.asia-southeast1.firebasedatabase.app"
FIREBASE_AUTH = ""  # Để trống nếu đang mở quyền Rules; điền Secret nếu có bật auth

FETCH_LIMIT = 1000         # Số bản ghi mới nhất kéo từ Firebase
DEFAULT_INTERVAL_SEC = 3600  # 3600s = 1 giờ/bước -> khớp chu kỳ mùa vụ s=24 (1 ngày)
FORECAST_STEPS = 12        # Dự đoán 12 giờ tiếp theo
HISTORY_TAIL = 48          # Hiển thị 48 giờ thực tế gần nhất (2 chu kỳ ngày) lên biểu đồ
MIN_POINTS_ARIMA = 8       # Tối thiểu số điểm để chạy ARIMA
SEASONAL_PERIOD = 24       # Chu kỳ mùa vụ 24 giờ (sáng - trưa - chiều - tối)
LIGHT_MIN = 0.0
LIGHT_MAX = 1000.0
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
            val = float(item["light"])
            val = min(LIGHT_MAX, max(LIGHT_MIN, val))  # Kẹp chuẩn thang 0..1000
            rows.append({
                "timestamp": int(item["timestamp"]),
                "light": val,
                "interval_sec": int(item.get("interval_sec", DEFAULT_INTERVAL_SEC)),
            })

    if not rows:
        return pd.DataFrame()

    df = pd.DataFrame(rows).sort_values("timestamp").drop_duplicates(subset=["timestamp"])
    df["dt"] = pd.to_datetime(df["timestamp"], unit="ms", utc=True).dt.tz_convert(VN_TZ)
    df = df.set_index("dt")
    return df


def build_regular_series(df: pd.DataFrame, interval_sec: int = DEFAULT_INTERVAL_SEC) -> tuple[pd.Series, int, int]:
    """
    Gom và chuẩn hóa dữ liệu thành chuỗi thời gian đều bước (mặc định 3600s = 1 giờ).
    Trả về: (series_đã_nội_suy, interval_sec, số_bước_có_dữ_liệu_thật)
    """
    interval_sec = max(5, interval_sec)
    rule = f"{interval_sec}s"
    resampled = df["light"].resample(rule).mean()
    real_non_null = int(resampled.notna().sum())

    # Nội suy các khe trống nhỏ (nếu ESP32 rớt Wi-Fi tạm thời)
    series = resampled.interpolate(method="time").ffill().bfill()
    return series, interval_sec, real_non_null


def fit_sarima_model(series: pd.Series, seasonal_s: int, real_points: int):
    """
    Chỉ bật SARIMA khi số điểm THẬT (chưa nội suy) đạt tối thiểu 2 * s (ví dụ >= 48 giờ).
    Nếu chưa đủ 2 chu kỳ, tự động hạ về ARIMA để tránh lỗi.
    """
    if len(series) < MIN_POINTS_ARIMA:
        raise ValueError(f"Cần tối thiểu {MIN_POINTS_ARIMA} điểm để dự đoán (hiện có {len(series)}).")

    use_sarima = (seasonal_s >= 4) and (real_points >= 2 * seasonal_s) and (len(series) >= 2 * seasonal_s + 2)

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
    return model_name, fitted


def evaluate_backtest(series: pd.Series, seasonal_s: int, real_points: int, test_horizon: int = 24) -> dict | None:
    """Đánh giá sai số MAE và RMSE bằng cách tách 24 giờ cuối ra kiểm thử."""
    if len(series) < test_horizon + 2 * seasonal_s + 2:
        return None

    train = series.iloc[:-test_horizon]
    actual = series.iloc[-test_horizon:].values
    _, fitted = fit_sarima_model(train, seasonal_s=seasonal_s, real_points=real_points - test_horizon)
    pred = np.clip(fitted.get_forecast(steps=test_horizon).predicted_mean.values, LIGHT_MIN, LIGHT_MAX)

    mae = float(np.mean(np.abs(actual - pred)))
    rmse = float(np.sqrt(np.mean((actual - pred) ** 2)))
    return {"horizon": test_horizon, "mae": round(mae, 2), "rmse": round(rmse, 2)}


def push_predictions(
    model_name: str,
    series: pd.Series,
    interval_sec: int,
    forecast_vals: np.ndarray,
    metrics: dict | None = None,
    history_tail: int = HISTORY_TAIL,
) -> dict:
    """Đẩy dữ liệu thực tế gần nhất + chuỗi dự đoán (0-1000) lên Firebase /light_predictions.json."""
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
        "scale": "0-1000",
        "interval_sec": interval_sec,
        "total_points_used": int(len(series)),
        "updated_at": datetime.now(VN_TZ).isoformat(),
        "metrics": metrics,
        "history": history_list,
        "forecast": forecast_list,
    }

    url = f"{FIREBASE_DB_URL}/light_predictions.json{auth_query()}"
    resp = requests.put(url, json=payload, timeout=15)
    resp.raise_for_status()
    return payload


def run_once(interval_sec: int, seasonal_s: int, steps: int, do_eval: bool):
    print(f"[{datetime.now(VN_TZ).strftime('%H:%M:%S')}] Đang kéo dữ liệu từ Firebase...")
    df = fetch_light_logs()
    if df.empty:
        print("  -> Chưa có dữ liệu trong /light_logs. Hãy chạy seed_openmeteo_hcm.py hoặc Node-RED trước.")
        return

    series, used_interval, real_points = build_regular_series(df, interval_sec=interval_sec)
    print(f"  -> Đọc {len(df)} bản ghi gốc -> {len(series)} bước đều ({real_points} bước thật, interval={used_interval}s).")

    if len(series) < MIN_POINTS_ARIMA:
        print(f"  -> Chưa đủ {MIN_POINTS_ARIMA} điểm để chạy mô hình.")
        return

    model_name, fitted = fit_sarima_model(series, seasonal_s=seasonal_s, real_points=real_points)
    pred = fitted.get_forecast(steps=steps)
    forecast_vals = np.clip(pred.predicted_mean.values, LIGHT_MIN, LIGHT_MAX)

    metrics = evaluate_backtest(series, seasonal_s=seasonal_s, real_points=real_points) if do_eval else None
    result = push_predictions(model_name, series, used_interval, forecast_vals, metrics=metrics)

    print(f"  -> Thành công! Mô hình: {result['model']} (Thang 0-1000)")
    if metrics:
        print(f"  -> Kiểm thử {metrics['horizon']}h cuối: MAE = {metrics['mae']}, RMSE = {metrics['rmse']}")
    print(f"  -> Dự đoán {steps} bước tiếp theo (từ sau {result['history'][-1]['iso_time'][:16]}):")
    for item in result["forecast"]:
        print(f"     {item['iso_time'][:16]} : {item['light']}")


def main():
    parser = argparse.ArgumentParser(description="Dự đoán cường độ ánh sáng (0-1000) bằng SARIMA/ARIMA từ Firebase.")
    parser.add_argument("--once", action="store_true", help="Chạy 1 lần rồi thoát.")
    parser.add_argument("--loop", type=int, default=60, help="Chu kỳ tự chạy lại (giây), mặc định 60s.")
    parser.add_argument("--interval", type=int, default=DEFAULT_INTERVAL_SEC, help="Bước thời gian resample (giây), mặc định 3600 (1 giờ).")
    parser.add_argument("--seasonal", type=int, default=SEASONAL_PERIOD, help="Chu kỳ mùa vụ s cho SARIMA (mặc định 24 giờ).")
    parser.add_argument("--steps", type=int, default=FORECAST_STEPS, help="Số bước tương lai cần dự đoán (mặc định 12 giờ).")
    parser.add_argument("--eval", action="store_true", help="Chạy thêm đánh giá MAE/RMSE trên 24 giờ gần nhất.")
    args = parser.parse_args()

    if args.once:
        run_once(args.interval, args.seasonal, args.steps, args.eval)
        return

    print(f"Bắt đầu dịch vụ dự đoán SARIMA (lặp mỗi {args.loop}s, interval={args.interval}s, s={args.seasonal}).")
    while True:
        try:
            run_once(args.interval, args.seasonal, args.steps, args.eval)
        except Exception as exc:
            print(f"  [LỖI] {exc}")
        time.sleep(args.loop)


if __name__ == "__main__":
    main()