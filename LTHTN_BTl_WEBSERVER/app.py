from flask import Flask, jsonify, render_template, request

app = Flask(__name__, template_folder='.')

# Rổ chứa data
latest_data = {
    "curr_iaq": 0, "curr_tvoc": 0, "curr_eco2": 0, "curr_etoh": 0,
    "pred_iaq": 0, "pred_tvoc": 0, "pred_eco2": 0, "pred_etoh": 0
}

# ESP32 sẽ gọi API này để ném data lên
@app.route('/api/update', methods=['POST'])
def update_data():
    global latest_data
    try:
        payload = request.get_json()
        if payload:
            latest_data.update(payload)
            print(f"[NHẬN DATA TỪ ESP32] {payload}")
        return jsonify({"status": "success"}), 200
    except Exception as e:
        print("[LỖI] Không thể đọc data:", e)
        return jsonify({"status": "error"}), 400

# Trình duyệt web sẽ gọi API này để lấy data vẽ biểu đồ
@app.route('/api/data', methods=['GET'])
def get_data():
    return jsonify(latest_data)

# Trình duyệt web vào trang chủ sẽ thấy cái này
@app.route('/')
def index():
    return render_template('index.html')

if __name__ == '__main__':
    print("=========================================================")
    print(" SERVER LOCAL ĐANG CHẠY! ĐỢI DATA TỪ ESP32...")
    print(" Mở web tại: http://localhost:5000")
    print("=========================================================")
    app.run(host='0.0.0.0', port=5000, debug=False)