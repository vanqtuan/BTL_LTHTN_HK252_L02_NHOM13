import pandas as pd
import numpy as np
import matplotlib.pyplot as plt
from scipy import stats
from scipy.signal import savgol_filter

# ================================================================
# 1. LOAD DATA
# ================================================================
df = pd.read_csv('iaq_dataset.csv')
print("Shape ban đầu:", df.shape)
print(df.head())

# ================================================================
# 2. XÓA CỘT KHÔNG CẦN THIẾT
# ================================================================
df = df.drop(columns=['sample', 'label'], errors='ignore')

# ================================================================
# 3. LÀM LẠI TIMESTAMP - mỗi bước cách nhau 10 giây
# ================================================================
n_rows = len(df)
df['timestamp'] = pd.date_range(start='2026-01-01 00:00:00',
                                 periods=n_rows,
                                 freq='10s')
df = df.set_index('timestamp')

SENSORS = ['iaq', 'tvoc', 'eco2', 'etoh']
df_raw = df[SENSORS].copy()  # lưu bản gốc để vẽ đồ thị

print("\nData sau khi xử lý timestamp:")
print(df.head())
print("Shape:", df.shape)

# ================================================================
# 4. VẼ ĐỒ THỊ DỮ LIỆU GỐC
# ================================================================
fig, axes = plt.subplots(4, 1, figsize=(14, 10), sharex=True)
fig.suptitle('Dữ liệu GỐC (trước tiền xử lý)', fontsize=14, fontweight='bold')

colors = ['#e74c3c', '#3498db', '#2ecc71', '#f39c12']
units  = ['index', 'mg/m³', 'ppm', 'ppm']

for i, (sensor, color, unit) in enumerate(zip(SENSORS, colors, units)):
    axes[i].plot(df_raw.index, df_raw[sensor],
                 color=color, linewidth=0.8, alpha=0.8)
    axes[i].set_ylabel(f'{sensor.upper()}\n({unit})', fontsize=9)
    axes[i].grid(True, alpha=0.3)
    axes[i].set_facecolor('#f8f9fa')

axes[-1].set_xlabel('Thời gian', fontsize=10)
plt.tight_layout()
plt.savefig('01_raw_data.png', dpi=150, bbox_inches='tight')
plt.show()
print("✓ Đã lưu: 01_raw_data.png")

# ================================================================
# 5. TIỀN XỬ LÝ - LỌC NGOẠI LAI (IQR method)
# ================================================================
df_clean = df[SENSORS].copy()

outlier_report = {}

for sensor in SENSORS:
    Q1 = df_clean[sensor].quantile(0.25)
    Q3 = df_clean[sensor].quantile(0.75)
    IQR = Q3 - Q1
    lower = Q1 - 1.5 * IQR
    upper = Q3 + 1.5 * IQR

    n_outliers = ((df_clean[sensor] < lower) |
                  (df_clean[sensor] > upper)).sum()
    outlier_report[sensor] = {
        'lower': lower, 'upper': upper, 'n_outliers': n_outliers
    }

    # Thay outlier bằng NaN rồi interpolate
    df_clean[sensor] = df_clean[sensor].where(
        (df_clean[sensor] >= lower) & (df_clean[sensor] <= upper),
        other=np.nan
    )
    df_clean[sensor] = df_clean[sensor].interpolate(method='linear')

print("\n📊 Báo cáo ngoại lai (IQR method):")
for s, info in outlier_report.items():
    print(f"  {s:8s}: [{info['lower']:.4f}, {info['upper']:.4f}] "
          f"→ {info['n_outliers']} điểm bị loại")

# ================================================================
# 6. TIỀN XỬ LÝ - LỌC NHIỄU (Savitzky-Golay filter)
# ================================================================
df_filtered = df_clean.copy()

# window_length phải lẻ và > polyorder
WINDOW = 11   # chỉnh tùy độ mượt mong muốn (lớn hơn = mượt hơn)
POLY   = 2

for sensor in SENSORS:
    if len(df_filtered[sensor]) > WINDOW:
        df_filtered[sensor] = savgol_filter(
            df_filtered[sensor].values,
            window_length=WINDOW,
            polyorder=POLY
        )

print(f"\n✓ Đã lọc nhiễu Savitzky-Golay "
      f"(window={WINDOW}, polyorder={POLY})")

# ================================================================
# 7. VẼ ĐỒ THỊ SO SÁNH TRƯỚC/SAU
# ================================================================
fig, axes = plt.subplots(4, 2, figsize=(16, 12))
fig.suptitle('So sánh dữ liệu TRƯỚC và SAU tiền xử lý',
             fontsize=14, fontweight='bold')

for i, (sensor, color, unit) in enumerate(zip(SENSORS, colors, units)):
    # Cột trái: dữ liệu gốc
    axes[i, 0].plot(df_raw.index, df_raw[sensor],
                    color=color, linewidth=0.8, alpha=0.7, label='Gốc')
    axes[i, 0].set_ylabel(f'{sensor.upper()} ({unit})', fontsize=9)
    axes[i, 0].set_title(f'{sensor.upper()} - Gốc', fontsize=9)
    axes[i, 0].grid(True, alpha=0.3)

    # Cột phải: dữ liệu sau xử lý
    axes[i, 1].plot(df_filtered.index, df_filtered[sensor],
                    color=color, linewidth=1.0, label='Đã xử lý')
    axes[i, 1].set_title(f'{sensor.upper()} - Sau xử lý', fontsize=9)
    axes[i, 1].grid(True, alpha=0.3)

    for ax in axes[i]:
        ax.set_facecolor('#f8f9fa')
        ax.tick_params(axis='x', rotation=30, labelsize=7)

plt.tight_layout()
plt.savefig('02_before_after.png', dpi=150, bbox_inches='tight')
plt.show()
print("✓ Đã lưu: 02_before_after.png")

# ================================================================
# 8. VẼ DISTRIBUTION TRƯỚC/SAU
# ================================================================
fig, axes = plt.subplots(2, 4, figsize=(16, 6))
fig.suptitle('Phân phối dữ liệu TRƯỚC và SAU tiền xử lý',
             fontsize=13, fontweight='bold')

for i, (sensor, color) in enumerate(zip(SENSORS, colors)):
    # Trước
    axes[0, i].hist(df_raw[sensor].dropna(), bins=40,
                    color=color, alpha=0.7, edgecolor='white')
    axes[0, i].set_title(f'{sensor.upper()} (Gốc)', fontsize=9)
    axes[0, i].set_ylabel('Tần suất' if i == 0 else '')
    axes[0, i].grid(True, alpha=0.3)

    # Sau
    axes[1, i].hist(df_filtered[sensor].dropna(), bins=40,
                    color=color, alpha=0.7, edgecolor='white')
    axes[1, i].set_title(f'{sensor.upper()} (Sau XL)', fontsize=9)
    axes[1, i].set_ylabel('Tần suất' if i == 0 else '')
    axes[1, i].grid(True, alpha=0.3)

plt.tight_layout()
plt.savefig('03_distribution.png', dpi=150, bbox_inches='tight')
plt.show()
print("✓ Đã lưu: 03_distribution.png")

# ================================================================
# 9. TẠO TARGET LABELS (shift -1: dự đoán timestep kế tiếp)
# ================================================================
df_final = df_filtered.copy()

for sensor in SENSORS:
    df_final[f'{sensor}_target'] = df_final[sensor].shift(-1)

# Xóa hàng cuối (không có target)
df_final = df_final.dropna()

print(f"\n📋 DataFrame cuối cùng:")
print(f"  Shape: {df_final.shape}")
print(f"  Columns: {list(df_final.columns)}")
print(df_final.head())

# ================================================================
# 10. VẼ MỐI QUAN HỆ INPUT vs TARGET
# ================================================================
fig, axes = plt.subplots(2, 4, figsize=(16, 7))
fig.suptitle('Input vs Target (shift -1) sau tiền xử lý',
             fontsize=13, fontweight='bold')

for i, (sensor, color) in enumerate(zip(SENSORS, colors)):
    # Time series: input vs target
    axes[0, i].plot(df_final.index, df_final[sensor],
                    color=color, linewidth=0.8,
                    label='Input (t)', alpha=0.8)
    axes[0, i].plot(df_final.index, df_final[f'{sensor}_target'],
                    color='gray', linewidth=0.8,
                    linestyle='--', label='Target (t+1)', alpha=0.6)
    axes[0, i].set_title(f'{sensor.upper()}', fontsize=9)
    axes[0, i].legend(fontsize=7)
    axes[0, i].grid(True, alpha=0.3)
    axes[0, i].tick_params(axis='x', rotation=30, labelsize=7)

    # Scatter: input vs target (correlation)
    axes[1, i].scatter(df_final[sensor],
                       df_final[f'{sensor}_target'],
                       color=color, alpha=0.3, s=5)
    axes[1, i].set_xlabel(f'{sensor} (t)', fontsize=8)
    axes[1, i].set_ylabel(f'{sensor} (t+1)', fontsize=8)
    axes[1, i].grid(True, alpha=0.3)

    # Correlation value
    corr = df_final[sensor].corr(df_final[f'{sensor}_target'])
    axes[1, i].set_title(f'Correlation: {corr:.4f}', fontsize=9)

plt.tight_layout()
plt.savefig('04_input_vs_target.png', dpi=150, bbox_inches='tight')
plt.show()
print("✓ Đã lưu: 04_input_vs_target.png")

# ================================================================
# 11. EXPORT CSV CUỐI CÙNG
# ================================================================
df_final.to_csv('sensor_processed.csv')
print(f"\n✅ Đã lưu: sensor_processed.csv")
print(f"   Tổng {len(df_final)} mẫu")
print(f"   Columns: {list(df_final.columns)}")

# ================================================================
# 12. THỐNG KÊ TÓM TẮT
# ================================================================
print("\n📊 Thống kê dữ liệu sau xử lý:")
print(df_final.describe().round(4))