# Ardu_ECU — ECU Manual V1 (Version 8.1)

ECU (Engine Control Unit) cho động cơ phản lực mô hình mini (Enjet E86), chạy trên vi điều khiển ESP32.
Phiên bản **Manual V1** tập trung vào điều khiển thủ công qua **Web Serial API**, cập nhật firmware qua USB hoặc **HTTP OTA**.

> [!WARNING]
> Bản cập nhật an toàn hiện tại (firmware, dashboard, server) **chưa được chạy trên động cơ thật hoặc board ECU thật** —
> chỉ được kiểm tra bằng mô phỏng trên máy tính. Trước lần chạy có nhiên liệu đầu tiên: làm hết
> [PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md](PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md) (không nhiên liệu).
> Tham chiếu đầy đủ (lệnh, mã lỗi, telemetry, thay đổi hành vi, giới hạn đã biết): [PROJECT_CURRENT/README.md](PROJECT_CURRENT/README.md).

---

## Cấu Trúc Project

```
Ardu_ECU/
│
├── PROJECT_CURRENT/           ← Dự án đang phát triển (bắt đầu từ đây)
│   ├── Firmware/              
│   │   └── ECU_ManualV1/
│   │       ├── ECU_ManualV1.ino   ← Code ESP32 (v8.0, mở bằng Arduino IDE / GitHub Actions)
│   │       ├── RpmV2.h / EgtGuard.h ← Module đo RPM / EGT (kiểm thử được trên máy tính)
│   │       └── firmware.bin       ← Bản biên dịch do CI tạo
│   ├── Tools/                 
│   │   └── index.html             ← Web Dashboard (v8.0, mở bằng Chrome/Edge)
│   ├── Hardware/                  ← Sơ đồ nguyên lý và Netlist PCB
│   └── Docs/                      ← Tài liệu kỹ thuật, checklist chạy thử, CHANGELOG
│
├── tests/host/                ← Kiểm thử firmware trên máy tính (xem tests/host/README.md)
├── server.js                  ← Server Node.js: dashboard, firmware.bin cho OTA, phân tích AI
├── .env.example               ← Mẫu cấu hình server (.env)
├── scripts/                   ← bump-version.js (CI)
├── LogFileFromSD/             ← Log SD đã ghi từ các lần chạy trước
├── TEST/                      ← Firmware test riêng lẻ
├── REFERENCES/                ← Tài liệu và mã nguồn tham khảo
└── README.md
```

---

## Hướng Dẫn Chạy Web Dashboard Trên Windows 11 (Không Cần Cài Thêm Gì)

Web Dashboard được thiết kế theo chuẩn **Standalone Native HTML5 / JS Vanilla & Web Serial API**.

> [!IMPORTANT]
> **Yêu cầu**: Máy tính **Windows 11** + Trình duyệt **Google Chrome** hoặc **Microsoft Edge**.  
> **KHÔNG CẦN CÀI THÊM PHẦN MỀM GÌ**: Không cần cài Node.js, Python, hay web server. Chạy hoàn toàn offline (Zero Dependencies).

1. **Thao tác khởi chạy (Chế độ mặc định - Không cần cài Node.js)**:
   - Mở thư mục `PROJECT_CURRENT/Tools/` trong File Explorer.
   - Click đúp chuột vào file `index.html` (hoặc nhấp chuột phải chọn *Open with -> Google Chrome / Microsoft Edge*).
   - Trình duyệt sẽ mở trực tiếp file `file:///C:/.../index.html`.

2. **Kết nối Serial qua USB**:
   - Cắm cáp USB nối ESP32 với máy tính.
   - Bấm nút **"🔌 Kết Nối USB COM"** ở góc phải Web Dashboard.
   - Chọn đúng cổng COM của ESP32 (ví dụ: `COM3`, `COM4` - chip `CP210x` hoặc `CH340`) và bấm **Connect**.
   - Console báo `System -> Đã mở cổng COM 115200. Chỉ đọc cấu hình (getcfg) — trang không tự gửi cấu hình xuống ECU.` và telemetry cập nhật mỗi 500 ms.
   - Lưu ý: trên board có mạch tự reset DTR/RTS, mở cổng có thể khởi động lại ECU (mọi đầu ra tắt) — xem checklist chạy thử.

3. **Khả năng sử dụng tính năng AI khi chạy Local**:
   - **Khi mở trực tiếp `index.html` (`file:///...`)**: Tất cả tính năng điều khiển Bơm/Đề/Van, Đồ thị Telemetry, Dừng khẩn cấp, Bảng Cài đặt Ngưỡng an toàn đều **hoạt động không cần mạng**. Tuy nhiên, nút **"🧠 Phân Tích Dữ Liệu Log & Telemetry AI"** sẽ báo lỗi do không có server backend trung gian để gọi Gemini API.
   - **Để bật đầy đủ tính năng Chẩn Đoán AI khi chạy ở máy local**:
     1. Cài đặt **Node.js** (Lựa chọn thêm nếu muốn dùng AI), chạy `npm ci` một lần tại thư mục dự án.
     2. Chép `.env.example` thành `.env` tại thư mục gốc và điền `GEMINI_API_KEY=mã_api_key_của_bạn` (lấy tại Google AI Studio) và `ADMIN_TOKEN=<token>` (tối thiểu 16 ký tự, không khoảng trắng; tạo bằng `openssl rand -hex 32`). Tùy chọn: `UPLOAD_DIR` (thư mục lưu firmware upload, mặc định `./uploads`, không được nằm trong `PROJECT_CURRENT`), `GEMINI_MODEL`, `GEMINI_FALLBACK_MODEL`, `HOST`, `PORT` — mô tả trong `.env.example`.
     3. Mở Terminal / CMD tại thư mục dự án và chạy lệnh: `npm start` (hoặc `node server.js`).
     4. Mở trình duyệt truy cập `http://localhost:3000`. Phân tích AI và upload firmware cần token quản trị: trang hỏi token trong hộp "🔑 Token quản trị máy chủ" và chỉ giữ nó trong tab đang mở (nút "🔑 Quên token" để xóa).

---

## Bắt Đầu Với Firmware ESP32

1. **Upload Firmware**:
   - Mở file `PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino` bằng Arduino IDE.
   - Chọn Board **ESP32 Dev Module**, Baudrate 115200.
   - Core ESP32 3.3.11 (bản CI dùng). Không cần thư viện ngoài: MAX31855 được đọc bit-bang trong `EgtGuard.h`, `SD` / `Preferences` / `WiFi` / `HTTPUpdate` đi kèm core; xung PWM ESC dùng bộ tạo xung LEDC phần cứng của ESP32 (không dùng `ESP32Servo`).
   - Sau khi nạp: ECU in `EV:BOOT|RST=...|VER=8.0|PROTO=2|BUILD=<8 hex>`; `BUILD` = 8 ký tự đầu MD5 của ảnh firmware.

---

## Tính Năng Nổi Bật (Version 8.0)

Chi tiết từng lệnh, mã lỗi và trường telemetry: [PROJECT_CURRENT/README.md](PROJECT_CURRENT/README.md).

- **Ghi Log Telemetry & Sự Kiện Lên Thẻ SD (`/ECUxxx.CSV`)**:
  - Ghi hàng DATA mỗi 500 ms và hàng sự kiện ra file CSV trên thẻ MicroSD (cột `sig`, `trip` cho trạng thái RPM và lỗi chốt); tự mount lại thẻ mỗi 10 s khi ghi lỗi.
  - Các lệnh quản lý log qua Serial: `sdstatus`, `sdtest`, `set sdlog on|off`.

- **Tùy Chỉnh Ngưỡng An Toàn Trên Web UI (Safety Thresholds)**:
  - Ngưỡng **PEGT 3s Max** (mặc định 740 °C), **EGT Max** (800 °C), **Max RPM** (160 000).
  - ECU là nguồn sự thật: cấu hình lúc khởi động lấy từ NVS của ECU. Dashboard chỉ gửi ngưỡng khi bấm "📤 Gửi ECU", không tự gửi khi kết nối. `/ECUCFG.TXT` trên thẻ SD chỉ là bản xuất / nhập bằng `savecfg` / `loadcfg`.

- **Cảnh Báo & Bảo Vệ An Toàn Tự Động** (lỗi tự động được chốt cho tới khi `ack`):
  - `ERR:E02` quá nhiệt, `ERR:E03` EGT không hợp lệ khi có nhiên liệu, `ERR:E04` mất heartbeat dashboard, `ERR:E05` vòng lặp treo (bộ giám sát), `ERR:E06` quá tốc, `ERR:E07` mất RPM.
  - Khóa liên động 2 chiều Bơm - Van (`ERR:E01`, `EV:A01`, `EV:A02`); không cho đánh lửa + nhiên liệu vào động cơ đứng yên (`NO_ROTATION`).
  - Dừng khẩn cấp có thổi khí làm mát khi máy có thể còn nóng (`estop` / `EV:A03`), tự dừng thổi (`EV:A06`); tắt toàn bộ không thổi (`alloff` / `EV:A05`).
  - Nút cứng vật lý `BTN1` (IO22), được bộ giám sát đọc trực tiếp: nhấn -> Dừng Khẩn Cấp; giữ 3 s -> Tắt Toàn Bộ (kể cả đề, không thổi).

- **Thuật Toán Gia Tốc Mượt Bơm & Đề (Smooth Ramps)**:
  - Pump Smoothstep S-Curve Ramp (1.5s): Đẩy ga nhiên liệu mượt chống dập lửa.
  - Starter Exponential Ramp (1.0s): Tăng ga đề theo đường cong mũ thắng ma sát nghỉ.
  - Công tắc Bật/Tắt ramp độc lập trên Web UI (`set pumpramp on|off`, `set starterramp on|off`).

- **Đo RPM `RpmV2.h` & Giao Thức Serial CRC-8**:
  - RPM chỉ là giá trị đo được (không còn giá trị mô hình / bảng học PWM, không còn lệnh `rpmlearn`); trạng thái `SIG=OK|STALE|LOST|NONE` và chất lượng `RNOISE`. Khuyến nghị `set ppr 1` trừ khi chắc chắn có hai xung cách đều mỗi vòng.
  - Dòng lệnh có CRC-8 tùy chọn; lệnh dừng luôn được chạy trước; đầu ra serial không bao giờ làm vòng lặp điều khiển phải chờ.

---

## Sơ Đồ Chân (Pinout) ESP32

| Thiết bị | Chân GPIO | Chú thích |
|---------|----------|----------|
| **Cảm biến nhiệt (MAX31855)** | CLK=18, CS=5, DO=19 | Đọc bit-bang bằng GPIO (không dùng VSPI) |
| **Cảm biến vòng tua (RPM)** | 33 | Cảm biến từ KMZ10A qua khuếch đại + comparator (xem `RPM_FRONTEND_REWORK.md`) |
| **Bơm nhiên liệu (Pump)** | 26 | Tín hiệu PWM 50 Hz điều khiển ESC (LEDC), 1000..2000 µs |
| **Mô-tơ Đề (Starter)** | 25 | Tín hiệu PWM 50 Hz điều khiển ESC (LEDC), 1000..2000 µs |
| **Van nhiên liệu 1 (Valve 1)** | 17 | Tín hiệu Digital (Relay/Mosfet) |
| **Van khởi động 2 (Valve 2)** | 16 | Tín hiệu Digital (Relay/Mosfet) |
| **Đánh lửa (Igniter)** | 32 | Tín hiệu Digital (Relay/Mosfet) |
| **Thẻ nhớ MicroSD** | CS=13, SCK=14, MOSI=23, MISO=27 | Giao tiếp SPI (HSPI) |
| **Nút nhấn vật lý (BTN1)** | 22 | Active LOW: nhấn = Dừng Khẩn Cấp, giữ 3 s = Tắt Toàn Bộ |
| **Đèn LED Trạng Thái** | 2 | Nháy Heartbeat 1Hz; nháy nhanh khi chờ xác nhận OTA |


---

## Khắc Phục Sự Cố (Troubleshooting)

1. **Lỗi không kết nối được Web Serial:**
   - Trình duyệt báo `The port is already open`: Đảm bảo bạn đã đóng Serial Monitor trong Arduino IDE. Sử dụng nút "❌ Ngắt Kết Nối" trên Web để nhả cổng COM trước khi upload code.
   - Trình duyệt không có nút kết nối: Hãy dùng Chrome hoặc Edge bản mới nhất.

2. **Log báo `[RX NOISE DROPPED]` liên tục:**
   - Dòng có CRC sai, hoặc dòng không có CRC gửi trong 5 s sau một dòng có CRC (dashboard luôn gửi CRC: gõ lệnh từ terminal khác cùng lúc sẽ bị bỏ). Lệnh dừng vẫn luôn được chạy.
   - Nếu do nhiễu: Tiếp đất (GND) chung, xoắn cặp dây UART, sử dụng lõi Ferrite chống nhiễu.

3. **Thông báo lỗi EGT `ERR(SHORT_VCC)`, `ERR(SHORT_GND)` hoặc `ERR(OPEN)`:**
   - Kiểm tra lại dây Thermocouple K (MAX31855). Dây bị đứt, lỏng, hoặc chạm vỏ máy. `SHORT_GND` lặp lại: kiểm nối đất theo `PROJECT_CURRENT/Docs/EGT_GLOWPLUG_GROUNDING.md`.
   - Khi EGT không hợp lệ ECU từ chối lệnh thêm nhiên liệu (`ERR:REFUSED|EGT_INVALID|...`).

4. **Lệnh debug RPM qua Serial** (`rpmlearn` đã bỏ):
   - `rpmdetail` (một dòng `RPM_DETAIL=`), `rpmdetail on|off` (in mỗi 250 ms), `rpmreset` — `rpmdetail on` và `rpmreset` bị từ chối khi động cơ hoạt động, hãy bật trước khi chạy đề.
   - `set ppr 1|2`, `set rpmedge rising|falling`, `set rpmfilter <20..250>` — chỉ khi động cơ dừng.

5. **ECU khởi động lại khi kết nối dashboard / bị `ERR:E04`:**
   - Mạch tự reset DTR/RTS của board có thể reset ECU khi mở cổng; mất heartbeat trong `linktimeout` (mặc định 3000 ms) khi có gì đang chạy gây dừng khẩn cấp E04. Xem checklist chạy thử.

---

## Liên Hệ & Đóng Góp

- Mọi đóng góp đều được chào đón. Xem thêm tại [GitHub Issues](https://github.com/phamthemy3089/Ardu_ECU/issues).
