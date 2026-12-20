# PROJECT_CURRENT — ECU Manual V1 (Version 8.0)

**Trạng thái**: Phiên bản v8.0 (bản cập nhật an toàn — chưa chạy trên động cơ thật, xem cảnh báo bên dưới)  
**Cập nhật**: 2026-08-24  

> [!WARNING]
> **Chưa có thay đổi nào của bản cập nhật này (firmware, dashboard, server) được chạy trên động cơ thật hoặc trên board ECU
> thật.** Mọi con số kiểm thử trong tài liệu này đến từ mô phỏng trên máy tính (host simulation của firmware, chuỗi xung
> RPM tổng hợp, trình duyệt headless) — không phải từ cảm biến, ESC hay động cơ thật. Trước lần chạy có nhiên liệu đầu
> tiên: làm hết [Docs/BENCH_DRY_RUN_CHECKLIST.md](Docs/BENCH_DRY_RUN_CHECKLIST.md) (không nhiên liệu) và các điều kiện
> phần cứng trong đó.

---

## Cấu Trúc Thư Mục

```
PROJECT_CURRENT/
│
├── Firmware/ECU_ManualV1/
│   ├── ECU_ManualV1.ino           ← Firmware ESP32 (Arduino IDE / GitHub Actions, v8.0)
│   ├── RpmV2.h                    ← Đo RPM + bảo vệ quá tốc (E06) / mất RPM (E07), kiểm thử được trên máy tính
│   ├── EgtGuard.h                 ← Đọc MAX31855 + bảo vệ EGT (E02 / E03), kiểm thử được trên máy tính
│   └── firmware.bin               ← Bản biên dịch do CI tạo (nhánh mặc định)
│
├── Tools/
│   ├── index.html                 ← Web Dashboard & Web Serial ESP32 Flasher (Chrome/Edge, v8.0)
│   └── vendor/                    ← Thư viện đi kèm (esptool-js, Chart.js) — chạy offline
│
├── Hardware/
│   ├── 3D Printable Files/        ← File in 3D (Bendix Sleeve, Giá đỡ Motor Đề)
│   │   ├── Bendix Sleeve_10mm_NoSpring_Reinforced.stl   ← Ống áo Bendix cốt 10mm (Tự văng không lò xo)
│   │   ├── Bendix Sleeve_10.4mm_NoSpring_Reinforced.stl ← Ống áo Bendix cốt 10.4mm (Tự văng không lò xo)
│   │   ├── Bendix Sleeve_Reinforced.stl                ← Ống áo Bendix cốt 9mm (Bản gia cường)
│   │   ├── Bendix Sleeve.stl                           ← Ống áo Bendix cốt 9mm (Bản gốc)
│   │   ├── Brushless motor mount.stl                   ← Giá đỡ motor không chổi than
│   │   └── Brushed motor mount.stl                     ← Giá đỡ motor chổi than
│   ├── ECU_JET_20260723.net       ← Netlist PCB (PADS)
│   └── SCH_MinijetengineECU_20260723.json ← Sơ đồ mạch ECU (EasyEDA JSON)
│
├── Docs/
│   ├── BENCH_DRY_RUN_CHECKLIST.md ← Checklist chạy thử trên bàn (không nhiên liệu) — BẮT BUỘC trước khi chạy máy
│   ├── RPM_FRONTEND_REWORK.md     ← Sửa mạch cảm biến RPM (KMZ10A, khuếch đại, comparator) + nghiệm thu
│   ├── EGT_GLOWPLUG_GROUNDING.md  ← Nối đất cặp nhiệt / glow plug, phép đo T1 / T2
│   ├── JETENGINE_ECU_DESIGN_REFERENCE.md  ← Tài liệu thiết kế ECU
│   ├── STARTER_MOTOR_IMPLEMENTATION_GUIDE.md  ← Hướng dẫn triển khai Starter
│   ├── CHANGELOG.md               ← Nhãn lịch sử các phiên bản
│   └── BringUp_Logs/              ← Dữ liệu đo RPM thực tế (DSO152, Serial)
│
└── README.md                      ← File hướng dẫn này
```

Ngoài `PROJECT_CURRENT/`: `server.js` (server Node.js: phục vụ dashboard, firmware, phân tích AI), `tests/host/` (kiểm
thử firmware trên máy tính, xem [tests/host/README.md](../tests/host/README.md)), `.github/workflows/` (CI).

---

## Hướng Dẫn Chạy Web Dashboard Trên Windows 11 (Không Cần Cài Thêm Gì)

Ứng dụng Web Dashboard được thiết kế theo tiêu chuẩn **Standalone Native HTML5 & Web Serial API**.

> [!IMPORTANT]
> **Yêu cầu hệ thống**: Máy tính chạy **Windows 11** + Trình duyệt **Google Chrome** hoặc **Microsoft Edge** (đã tích hợp sẵn Web Serial API từ phiên bản 89 trở lên).  
> **TUYỆT ĐỐI KHÔNG CẦN CÀI THÊM GÌ**: Không cần Node.js, không cần Python, không cần cài server web, không cần cài thêm thư viện phụ trợ (Zero Dependencies / Offline Ready).

### Các bước khởi chạy Web Dashboard:

1. **Khởi chạy giao diện (Chế độ mặc định - Offline 100% không cần Node.js)**:
   - Mở thư mục `PROJECT_CURRENT/Tools/` trên máy tính.
   - **Click đúp chuột** vào file `index.html` (hoặc chuột phải chọn *Open with -> Google Chrome / Microsoft Edge*).
   - Trình duyệt sẽ mở trực tiếp file dạng `file:///C:/.../PROJECT_CURRENT/Tools/index.html`.

2. **Kết nối USB COM với ESP32**:
   - Cắm cáp USB (MicroUSB / Type-C) nối board ESP32 vào máy tính Windows 11.
   - Trên giao diện Web Dashboard, bấm nút **"🔌 Kết Nối USB COM"** ở góc trên bên phải.
   - Trong cửa sổ popup của trình duyệt, chọn đúng cổng COM tương ứng của ESP32 (ví dụ: `COM3`, `COM4` - thường ghi tên chip USB `CP210x` hoặc `CH340`).
   - Bấm **Connect**. Console báo `System -> Đã mở cổng COM 115200. Chỉ đọc cấu hình (getcfg) — trang không tự gửi cấu hình xuống ECU.`
     và telemetry `WEB_DATA` cập nhật mỗi 500 ms. Trang gửi `hb` (heartbeat) mỗi 500 ms; lệnh `hb` đầu tiên bật bộ giám sát
     liên kết của ECU (`EV:LINK|ARMED`).
   - Khi mở cổng, trang đưa RTS rồi DTR về mức không reset (200 ms sau khi mở cổng), nhưng **không điều khiển được những gì
     driver làm trong lúc mở cổng**: trên board có mạch tự reset DTR/RTS, kết nối / kết nối lại có thể khởi động lại ECU
     (mọi đầu ra tắt). Khi trạng thái cuối chưa phải "đã dừng và nguội", nút kết nối lại cần bấm lần hai. Kiểm tra trên
     từng máy tính / hệ điều hành / trình duyệt theo checklist (bước 2).

3. **Tính Năng Nạp Firmware Trực Tiếp Trên Browser (Web Serial ESP32 Flasher)**:
   - Web Dashboard tích hợp thư viện `esptool-js` giúp người dùng nạp file `firmware.bin` trực tiếp vào ESP32 thông qua trình duyệt mà không cần cài đặt Python hay Arduino IDE.
   - Bấm nút **"⚡ Nạp & Tải Firmware"**, chọn file `firmware.bin`, đưa ESP32 về chế độ Flash (nếu cần) và nạp.
   - Sau khi nạp, kết nối lại: ECU phải báo `BUILD=` bằng 8 ký tự đầu MD5 của file vừa nạp; console báo
     `✔ ECU đã khởi động bản vừa nạp (BUILD <8 ký tự>).`, nếu khác thì có cảnh báo `✖ ECU báo BUILD ... KHÁC bản vừa nạp ...`.

4. **Khả năng sử dụng tính năng Chẩn Đoán AI khi chạy ở máy Local**:
   - **Chạy trực tiếp HTML (`file:///...`)**: Tất cả các tính năng cốt lõi (điều khiển Bơm/Đề/Van, Đồ thị Telemetry, Dừng khẩn cấp, Bảng Cài đặt Ngưỡng an toàn, Cấu hình Wi-Fi/OTA) **hoạt động không cần mạng**. Riêng nút **"🧠 Phân Tích Dữ Liệu Log & Telemetry AI"** cần backend server để gọi API Gemini.
   - **Để bật tính năng Chẩn Đoán AI Gemini trên máy Local**:
     1. Cài đặt **Node.js** trên Windows 11 (nếu chưa có), chạy `npm ci` một lần trong thư mục gốc project.
     2. Chép `.env.example` thành `.env` ở thư mục gốc project và điền: `GEMINI_API_KEY=mã_key_của_bạn` (lấy tại Google AI
        Studio) và `ADMIN_TOKEN=<token>` — tối thiểu 16 ký tự, không có khoảng trắng; tạo bằng `openssl rand -hex 32` hoặc
        `node -e "console.log(require('crypto').randomBytes(32).toString('hex'))"`. Thiếu `ADMIN_TOKEN` trong `.env` (hoặc
        ngắn hơn 16 ký tự / có khoảng trắng) thì upload firmware và phân tích AI trả lỗi 503; token nhập trên trang không
        khớp thì trả 401, sai nhiều lần liên tiếp thì tạm bị chặn (429).
     3. Chạy lệnh `npm start` (hoặc `node server.js`) trong Terminal.
     4. Mở trình duyệt tại địa chỉ `http://localhost:3000`. Lần đầu dùng phân tích AI (hoặc upload firmware), trang hỏi token
        trong hộp **"🔑 Token quản trị máy chủ"**; token chỉ được giữ trong `sessionStorage` của tab đó và gửi dạng
        `Authorization: Bearer`; nút **"🔑 Quên token"** xóa nó. Trước khi gửi, trang che tên mạng Wi-Fi, mật khẩu, địa chỉ IP
        và URL trong dữ liệu log.

5. **Lưu ý trên Windows 11 & Khắc phục sự cố**:
   - **Driver USB**: Windows 11 đa số tự động nhận diện chip CH340 / CP2102. Nếu không thấy xuất hiện cổng COM trong danh sách, hãy cài driver `CP210x Universal Windows Driver` hoặc `CH340 Windows Driver`.
   - **Lỗi Cổng COM bị chiếm dụng (`The port is already open`)**: Hãy chắc chắn rằng bạn đã tắt **Serial Monitor** hoặc **Serial Plotter** trong phần mềm Arduino IDE (hoặc các phần mềm terminal như PuTTY) trước khi bấm kết nối trên Web.

---

## Hướng Dẫn Upload Firmware ESP32

### Cách 1: Tự động Biên Dịch & Nạp Qua CI/CD GitHub Actions (Khuyên dùng)
- Mỗi lần push lên nhánh `main` / `master` (hoặc chạy tay), GitHub Actions (`.github/workflows/compile-firmware.yml`) chạy
  kiểm thử trên máy tính (`bash tests/host/run.sh`), tăng số phiên bản (`node scripts/bump-version.js`), cài
  `arduino-cli` 1.6.0 + core `esp32:esp32@3.3.11`, biên dịch với `--warnings all`, kiểm tra ảnh firmware (byte đầu ESP
  image, app descriptor, kích thước ≤ 1,310,720 B; cảnh báo khi trên 1,290,000 B) rồi commit
  `PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin` cùng các file phiên bản. Workflow không push nếu mã nguồn trên
  nhánh đã thay đổi trong lúc chạy. `firmware.bin` công khai chỉ được tạo lại từ nhánh mặc định.
- Bạn chỉ cần tải file `firmware.bin` về và dùng nút **"⚡ Nạp & Tải Firmware"** trên Web Dashboard để nạp.

### Cách 2: Upload Bằng Arduino IDE Thủ Công
1. Mở file `Firmware/ECU_ManualV1/ECU_ManualV1.ino` bằng **Arduino IDE** (cả thư mục: `RpmV2.h`, `EgtGuard.h` nằm cạnh).
2. Chọn Board: **ESP32 Dev Module** (FQBN `esp32:esp32:esp32`, bảng phân vùng mặc định). CI dùng core ESP32 **3.3.11**;
   firmware vẫn có nhánh cho core < 3 nhưng chỉ core 3.3.11 được biên dịch và kiểm tra.
3. **Không cần thư viện ngoài**: chỉ dùng thư viện đi kèm core (`SD`, `SPI`, `Preferences`, `WiFi`, `HTTPClient`,
   `HTTPUpdate`). MAX31855 được đọc bằng bit-bang trong `EgtGuard.h` (không dùng `Adafruit_MAX31855`); ESC Bơm & Đề dùng
   LEDC phần cứng (50 Hz, 16 bit) — **không** dùng `ESP32Servo`.
4. Tùy chọn khi biên dịch:
   - `ECU_ENABLE_ARDUINO_OTA=1` + `ECU_OTA_PASSWORD="<ít nhất 8 ký tự>"`: bản bench có ArduinoOTA (lệnh `set ota on|off`).
     Mặc định 0: không có cổng ArduinoOTA, không mDNS; cập nhật qua mạng chỉ bằng HTTP OTA (`ota check` / `ota confirm`).
   - `ECU_DISABLE_BROWNOUT=1`: tắt bộ phát hiện sụt áp (mặc định 0 = bật: sụt áp làm chip reset sạch, `RST=BROWNOUT`).
5. Upload Firmware → Baudrate Serial mặc định **115200 baud**.

---

## Tính Năng Chính & Cải Tiến (v8.0)

- **Phân chia nhiệm vụ**:
  - `loop()` (Core 1) làm toàn bộ điều khiển: đọc cạnh RPM từ ISR và đánh giá RPM (`RpmV2.h`), đọc EGT (`EgtGuard.h`),
    lệnh serial, đầu ra ESC / van / bugi. Ghi thẻ SD chạy ở task riêng trên Core 0 (hàng đợi, không chặn vòng lặp).
  - **Bộ giám sát** (timer `esp_timer`, mỗi 50 ms): nếu vòng lặp không chạy quá 800 ms trong lúc có nhiên liệu / bugi thì
    tự cắt van, bugi, ESC bơm và báo `ERR:E05`; đồng thời tự đọc nút dừng cứng. Task WDT 8 s chỉ trên task vòng lặp.
  - Wi-Fi kết nối không chặn; các lệnh mạng chặn lâu (kiểm tra / tải OTA) chỉ chạy khi động cơ không hoạt động.

- **Đo RPM (`RpmV2.h`)** — thay bộ lọc cũ và bảng tự học PWM: RPM chỉ là giá trị đo được, **không bao giờ** là giá trị
  mô hình, giá trị trần hay giá trị cũ. Trạng thái tín hiệu `SIG=OK|STALE|LOST|NONE`, chất lượng `RNOISE=...`, bảo vệ
  `E06` / `E07`, cảnh báo `EV:W07` / `EV:W08`. Chi tiết và lựa chọn `ppr`: mục "Cảm biến RPM" bên dưới.

- **EGT (`EgtGuard.h`)** — mỗi 120 ms một khung MAX31855; kiểm tra khung (bit lỗi, bit dành riêng, nhiệt độ mối nối lạnh
  nhảy), lọc trung vị 3 khung bỏ một khung sai; EGT hợp lệ khi khung tốt mới nhất < 600 ms tuổi. `E02` khi có nhiên liệu,
  mẫu hiện tại vượt ngưỡng và ít nhất 2 trong 3 mẫu cuối vượt ("vượt" = EGT > `egtmax`, hoặc EGT > 100 °C và PEGT 3 s >
  `pegtmax`). `E03` khi có nhiên liệu và: EGT không hợp lệ ≥ 1000 ms liên tục, hoặc hơn nửa (≥ 13) trong 24 lần đọc gần
  nhất (2,9 s) từ lúc bật nhiên liệu là khung lỗi, hoặc ≥ 1800 ms từ lúc bật nhiên liệu không có mẫu được xác nhận
  (`FAULT=UNCONFIRMED`).

- **Tùy Chỉnh Ngưỡng An Toàn (Safety Thresholds Configuration)**:
  - **PEGT 3s Max (°C)**: mặc định 740 °C, tùy chỉnh 300 - 1200 °C (`set pegtmax`).
  - **EGT Max (°C)**: mặc định 800 °C, tùy chỉnh 300 - 1200 °C (`set egtmax`).
  - **Max RPM**: mặc định 160.000 RPM, tùy chỉnh 5.000 - 250.000 RPM (`set maxrpm`).
  - ECU là nguồn sự thật: cấu hình lúc khởi động chỉ lấy từ NVS. Dashboard chỉ gửi ngưỡng khi bấm **"📤 Gửi ECU"**, không
    bao giờ tự gửi cấu hình khi kết nối. `/ECUCFG.TXT` trên thẻ SD chỉ là bản xuất / nhập bằng `savecfg` / `loadcfg`.

- **Dừng khẩn cấp có thổi làm mát (fail-closed)**, chốt lỗi + `ack`, giữ 1,5 s sau mỗi lần dừng, khóa liên động khởi
  động, giám sát liên kết với dashboard: xem "Thay đổi hành vi trong bản cập nhật này".

- **Thuật Toán Gia Tốc Mượt Bơm (Pump S-Curve Smoothstep Ramp 1.5s)**: Gia tốc ga nhiên liệu theo đa thức bậc 3 ($3x^2 - 2x^3$), chống sặc dầu & dập lửa. Mặc định bật (`set pumpramp on|off`). `pump off` và mọi lệnh dừng cắt ngay, không ramp.

- **Thuật Toán Gia Tốc Đề (Starter Exponential Ramp Up 1.0s)**: Gia tốc mô-tơ Đề theo đường cong mũ, thắng lực ma sát nghỉ ban đầu mà không làm xóc nhông Bendix. Mặc định bật (`set starterramp on|off`).

- **Khóa An Toàn 2 Chiều (Pump-Valve Interlock)**:
  - Không cho bật Bơm khi cả 2 van nhiên liệu đang ĐÓNG (`ERR:E01`).
  - Tự động ngắt Bơm khi van cuối cùng bị đóng (`EV:A02`).
  - Tự động đóng cả 2 van khi tắt Bơm (`EV:A01`).

- **Giao thức serial có CRC-8 và không chặn**: lệnh dừng luôn chạy trước; đầu ra serial không bao giờ làm vòng lặp chờ
  (bộ đệm TX 4096 B, RX 1024 B); dòng `ERR:` / `EV:` không bao giờ bị bỏ.

- **Ghi Log SD (`/ECU000.CSV` .. `/ECU999.CSV`)**: hàng DATA mỗi 500 ms + hàng sự kiện; tự mount lại thẻ mỗi 10 s khi ghi
  lỗi. Cột mới `sig`, `trip`.

- **Wi-Fi + cập nhật qua mạng (HTTP OTA)**: kiểm tra MD5, xác nhận trong 30 s, chỉ khi động cơ dừng và nguội.

---

## Thay đổi hành vi trong bản cập nhật này

> Mọi mục dưới đây đã được kiểm tra bằng mô phỏng firmware trên máy tính và bằng trình duyệt headless — **không mục nào
> được chạy trên động cơ thật hoặc board ECU thật.**

1. **Chốt lỗi + ACK.** Lỗi tự động đầu tiên (`E02`..`E07`) dừng khẩn cấp và được chốt: `TRIP=E0n` trong telemetry, mọi
   lệnh thêm nhiên liệu / đánh lửa (`pump` > 1000, `valve1|valve2 on`, `ign on`, `esccal start`) bị từ chối
   `ERR:REFUSED|TRIP_LATCHED|<lệnh>`. Lỗi khác xuất hiện khi đang chốt chỉ báo một dòng `EV:TRIP2|E0n` (một lần mỗi mã),
   `TRIP=` không đổi. Xóa chốt bằng `ack` (nút **"✅ ACK (xóa chốt lỗi)"**, chỉ bấm được khi `LIVE=0`): ECU trả
   `EV:ACK|E0n` (hoặc `EV:ACK|NONE`), từ chối `ERR:REFUSED|ENGINE_LIVE|ack` khi nhiên liệu còn bật. Khởi động lại ECU cũng
   xóa chốt.
2. **Giữ sau dừng (ESTOP_HOLD).** Sau mọi lần dừng khẩn cấp, ALL-OFF hay lỗi, ECU từ chối lệnh thêm nhiên liệu / đánh lửa
   trong 1,5 s (`ERR:REFUSED|ESTOP_HOLD|<lệnh>`); dashboard cũng tự giữ lệnh tăng nhiên liệu 1,5 s sau khi gửi lệnh dừng.
   Lệnh `starter` (khí làm mát) không bao giờ bị từ chối vì chốt hay giữ.
3. **Dừng khẩn cấp (`estop` / `coolstop`, phím Space, nút 🛑 DỪNG KHẨN CẤP, nhấn ngắn nút cứng, mọi lỗi E0x).** Cắt bơm,
   van, bugi ngay (không ramp), in đúng một dòng `EV:A03|...` hoặc `EV:A04`:

   | Khi dừng | Starter | Dòng báo | Hẹn giờ thổi (`PURGE`) |
   |---|---|---|---|
   | Starter đang chạy, có lý do nhiệt | nâng lên 1300 µs nếu đang thấp hơn | `EV:A03\|START=<µs>` | 1 |
   | Starter đang chạy, không lý do nhiệt, nguyên nhân tự động (lỗi E0x, mất liên kết) | giữ nguyên | `EV:A03\|START=<µs>` | 1 |
   | Starter đang chạy, không lý do nhiệt, người vận hành (lệnh, phím, nút) | giữ nguyên, không tự tắt | `EV:A03\|START=<µs>` | 0 |
   | Starter tắt, có lý do nhiệt | bật 1300 µs | `EV:A03\|EGT=<°C>` hoặc `EV:A03\|EGT=ERR` | 1 |
   | Starter tắt, không lý do nhiệt | tắt | `EV:A04` | 0 |

   "Lý do nhiệt": EGT hợp lệ > 80 °C; khi EGT không hợp lệ: lịch sử không loại trừ được máy nóng (bơm/van/bugi đã bật kể
   từ lúc khởi động, đã thấy EGT hợp lệ ≥ 80 °C, hoặc lần khởi động không phải bật nguồn). `E03` luôn quyết theo lịch sử.
   Thổi tự kết thúc: `EV:A06|COOL_DONE|EGT=<°C>` khi EGT hợp lệ < 80 °C liên tục 5 s, hoặc `EV:A06|COOL_TIMEOUT` sau 120 s
   (60 s nếu trong lần thổi chưa thấy EGT hợp lệ); starter về 1000 µs. Một lệnh `starter` bất kỳ tiếp quản việc thổi; bật
   nhiên liệu lại thì `PURGE: handed over to operator (fuel on).`
4. **ALL-OFF không thổi.** `alloff` / `stop` / `off` / `shutdown`, Shift+Space, nút ⚡ TẮT TOÀN BỘ, giữ nút cứng 3 s: mọi
   đầu ra tắt ngay kể cả starter, hủy thổi, in `EV:A05`; nếu máy có thể còn nóng thêm dòng
   `-> WARNING: engine may be hot (EGT=<°C|ERR>) and nothing is cooling it - send estop to start the cooling purge.` và
   dashboard hiện "🌡️ Máy còn nóng, chưa thổi nguội — ..." với nút **"🌀 Thổi làm mát (coolstop)"** — hãy dùng nút đó.
   Bấm DỪNG KHẨN CẤP trong vòng 2 s sau TẮT TOÀN BỘ thì dashboard gửi lại `alloff` (không bật lại đề).
5. **Nút dừng cứng (GPIO22).** Bộ giám sát lấy mẫu nút mỗi 50 ms (4 lần đọc ở ~0 / 60 / 99 / 177 µs, chỉ tính LOW khi cả
   4 đều LOW); 2 mẫu LOW liên tiếp khi có nhiên liệu / bugi → cắt van, bugi, ESC bơm dù vòng lặp đang làm gì (starter để
   nguyên). Độ trễ khoảng 100 ms + rung tiếp điểm (cận đo trong mô phỏng: 106,8 ms). Mỗi lần nhấn báo đúng một lần
   `-> [BUTTON]: EMERGENCY STOP (fuel/ign off, purge if hot). Hold 3 s = ALL OFF incl. starter, NO purge.` kèm
   `EV:A03|...` / `EV:A04`; giữ 3 s → `EV:A05`. Nút đã ở mức LOW ngay từ lúc ECU khởi động (bật nguồn hay khởi động lại)
   **không** được coi là nhấn: nút không có tác dụng cho tới khi ECU thấy nút nhả ra một lần.
6. **Heartbeat / giám sát liên kết.** Dashboard gửi `hb` mỗi 500 ms (Web Worker, chạy cả khi tab ở nền). `hb` đầu tiên →
   `EV:LINK|ARMED` (`LINK=ARMED`); mọi dòng có CRC hợp lệ cũng tính là liên lạc. Không có liên lạc trong `linktimeout`
   (mặc định 3000 ms) mà bơm/van, bugi hoặc starter (> 1000 µs) đang bật → dừng khẩn cấp + `ERR:E04|LINK_LOST|MS=<n>`;
   sau đó luôn `EV:LINK|DISARMED` (`LINK=IDLE`) cho tới `hb` kế tiếp. `set linktimeout 0` tắt giám sát (`LINK=OFF`, không
   có E04) — không khuyên dùng. Phía dashboard: rút cáp / ECU im lặng 2 s → băng "⚠️ MẤT KẾT NỐI VỚI ECU — ..."; lệnh dừng
   được gửi lại mỗi 300 ms tới 5 lần, không có xác nhận thì báo động đỏ "🚨 KHÔNG NHẬN ĐƯỢC XÁC NHẬN DỪNG KHẨN CẤP".
   Khi động cơ hoạt động, F5 / Ctrl+R / Alt+←/→ bị chặn (không hộp thoại); đóng tab hoặc trang thật sự rời đi → ECU tự
   dừng E04 sau thời gian chờ.
7. **Thổi làm mát fail-closed và tự dừng.** EGT không hợp lệ không còn có nghĩa là "nguội": quyết định theo lịch sử (mục 3).
   Thổi luôn có giới hạn thời gian (COOL_DONE / COOL_TIMEOUT) khi do ECU tự bật.
8. **Khóa liên động khởi động.** `ign on` khi nhiên liệu đang chảy (bơm > 1000 µs và có van mở), hoặc bật bơm khi bugi đang
   bật, cần bằng chứng trục quay: đầu ra starter > 1000 µs hoặc RPM `SIG=OK` đáng tin > 1000. Thiếu thì
   `ERR:REFUSED|NO_ROTATION|ign on` / `ERR:REFUSED|NO_ROTATION|pump`.
9. **EGT không hợp lệ.** Lệnh thêm nhiên liệu (`valve1|valve2 on`, tăng `pump`) bị từ chối `ERR:REFUSED|EGT_INVALID|...`;
   giảm bơm vẫn được. Đang có nhiên liệu thì `E03` theo 3 quy tắc ở trên. `ota check` / `ota confirm` cũng bị từ chối
   (`EGT_INVALID`) trừ khi thêm `force`.
10. **Trạng thái tín hiệu RPM thay cho giá trị mô hình.** `SIG=OK` (đo hợp lệ), `STALE` (đang OK thì mất xung > 3 chu kỳ:
    giá trị giảm theo thời gian từ xung cuối, tối đa ~300 ms), `LOST` (có cạnh nhưng không thành chuỗi xung nhất quán,
    `RPM=0`), `NONE` (< 40 cạnh/s). Không còn `rpmlearn`, bảng học PWM hay giá trị suy ra từ PWM starter; `ALEARN=0/0` chỉ
    giữ cho tương thích; `set rpmcal on|off` trả `RPM CAL: no-op (RPM v2)`.
11. **loadcfg / savecfg.** Lúc khởi động chỉ đọc NVS. `savecfg` = ghi NVS + xuất `/ECUCFG.TXT` (không có mật khẩu Wi-Fi):
    `SAVECFG: OK -> /ECUCFG.TXT` hoặc `SAVECFG: saved to NVS, but no SD card.` `loadcfg` = nhập `/ECUCFG.TXT` vào RAM +
    NVS (giá trị sai → mặc định, báo `CFG(SD): ...`); khóa `pump=` / `start=` bị bỏ qua (file cấu hình không bao giờ bật
    đầu ra); file không có `otaurl=` thì giữ URL hiện tại → `Config reloaded.` / `Config reload failed!`. Cả hai bị từ
    chối khi động cơ hoạt động. Các lệnh `set ...` đổi RAM ngay; ghi NVS được hoãn tới khi động cơ không hoạt động.
12. **OTA qua HTTP.** URL mặc định để trống. `ota check` (hoặc nút **"🔎 Kiểm Tra Bản Mới"**) chỉ khi động cơ không hoạt
    động, EGT hợp lệ ≤ 100 °C. Kết quả `EV:OTA_NO_NEW_VER` / `EV:OTA_NEW_VER` / `EV:OTA_NEW_VER|UNVERIFIED` (server không gửi
    `x-MD5`: có thể là bản CŨ hơn) hoặc `EV:OTA_ERR|<lý do>`. Có bản khác thì 30 s để `ota confirm` (nút
    **"✅ Cập Nhật Firmware Ngay"**; máy còn nóng thì bấm lần hai); thành công:
    `HTTP OTA: SUCCESS - new firmware written and verified (MD5 ...). Rebooting...` rồi `EV:BOOT|RST=SW|...`. Tự kiểm tra
    một lần sau khi Wi-Fi kết nối, chỉ khi nguội và lần khởi động là bật nguồn / khởi động lại bằng phần mềm. **Không có
    rollback tự động**: nạp và thử mọi bản qua USB trước khi đưa lên cho OTA.
13. **Token quản trị cho upload và AI.** Upload firmware (`/api/firmware/upload-bin`) và phân tích log
    (`/api/analyze-logs`) cần `ADMIN_TOKEN` (header `Authorization: Bearer`); file phục vụ giới hạn trong các thư mục dự
    định. Cấu hình trong `.env` (xem `.env.example`): `ADMIN_TOKEN` (≥ 16 ký tự, không khoảng trắng), `UPLOAD_DIR` (mặc
    định `./uploads`, không được nằm trong `PROJECT_CURRENT`), `GEMINI_API_KEY`, tùy chọn `GEMINI_MODEL`,
    `GEMINI_FALLBACK_MODEL`, `HOST`, `PORT`. `/firmware.bin` vẫn công khai (cho OTA), gửi `x-MD5` và trả 304 khi
    `x-ESP32-sketch-md5` trùng. File upload phải là ảnh ứng dụng ESP32 (`application/octet-stream`, 64 KiB..1 310 720 B,
    byte đầu `0xE9`, app descriptor `0xABCD5432` ở offset 32); sai thì server trả 400 / 413 / 415 và không lưu. Giới hạn
    tần suất theo máy khách: `/api/*` và `/firmware.bin` 120 yêu cầu mỗi phút, API quản trị 10 mỗi phút, 5 lần xác thực sai
    trong một phút thì tạm chặn (429 kèm `Retry-After`).
14. **CI.** Xem "Hướng Dẫn Upload Firmware" cách 1: kiểm thử trên máy tính trước khi biên dịch, core được ghim, cảnh báo
    trình biên dịch được bật, ảnh firmware được kiểm tra trước khi commit. Workflow triển khai chỉ chạy trong repository
    này (không chạy trên fork), sau khi biên dịch thành công trên nhánh mặc định hoặc khi được chạy tay trên nhánh đó.
15. **Dashboard.** Kết nối không bao giờ tự gửi lệnh; băng "⏳ ECU ĐANG KHỞI ĐỘNG (khoảng 5 s)..." tối đa 7 s sau khi thấy
    dòng khởi động của ECU (nút DỪNG vẫn gửi lệnh); băng khởi động lại ghi "Nguyên nhân: khởi động lại theo yêu cầu (...)"
    khi ECU khởi động lại trong 3 phút sau nạp USB (`RST=POWERON` / `EXT`) hoặc OTA (`RST=SW`); console che mật khẩu
    trong `set wifi ...` thành `****` ở mọi dạng firmware chấp nhận; ô **"⌨️ Lệnh nâng cao"** chặn lệnh bật bơm / van /
    bugi / đề và `coolstop`, và cần gửi lại cùng dòng trong 5 s cho `loadcfg`, `ota confirm force` (và `ota confirm` khi
    cảnh báo máy nóng đang hiện). Bước khởi động tăng Đề + Bơm cùng lúc khi đề chưa quay (bugi bật, bơm chưa chạy): chỉ
    tăng Đề, toast "⚡ ĐỒNG BỘ:
    chỉ tăng Đề (...). Bơm chưa tăng: đề chưa chạy - bấm lần nữa khi đề đã quay." hiện 0,7 s sau phím; nếu cổng serial
    ECU đang bận thì thay bằng "⚡ ĐỒNG BỘ: cổng serial ECU đang bận - lệnh Đề có thể CHƯA được thực hiện. Xem giá trị
    trên telemetry rồi bấm lại."; ECU từ chối hoặc chưa mở cổng thì chỉ hiện thông báo từ chối / "Chưa kết nối ECU".
    Nút **"🌐 Dùng máy chủ này"** (hộp Wi-Fi & OTA) vẫn gửi URL nhưng cảnh báo khi trang mở từ chính máy tính
    (`localhost`, `localhost.`, `127.x.x.x`, `::1`, `0.0.0.0`): ECU không truy cập được địa chỉ đó.

---

## Tham chiếu lệnh Serial (115200 baud)

### Khung dòng lệnh
- Mỗi lệnh một dòng kết thúc bằng `\n` (`\r` bỏ qua), chỉ ký tự ASCII in được, tối đa 255 ký tự (dài hơn:
  `-> [RX OVERFLOW DROPPED]`). Dòng dở dang không có byte mới trong 250 ms bị bỏ. Lệnh không phân biệt hoa thường (trừ
  tham số của `set wifi` / `set ota url`).
- Hậu tố tùy chọn `#HH`: CRC-8 (đa thức 0x07) của phần trước `#`. Sau một dòng CRC hợp lệ là 5 s "chế độ checksum": dòng
  không CRC (trừ lệnh dừng) bị bỏ `-> [RX NOISE DROPPED]: ...`. Dashboard luôn gửi CRC.
- Dòng đến trong lúc vòng lặp bị chặn > 300 ms là "cũ": chỉ lệnh dừng được chạy, còn lại `-> [RX STALE DROPPED]: ...`.
- Echo: `-> [RX OK]: <lệnh>` (CRC đúng) hoặc `-> [RX Received]: <lệnh>`. `hb` không echo. `set wifi <ssid> <pw>` được echo
  với mật khẩu thay bằng `****`. Khi TX bận, các dòng báo bỏ (cũ / nhiễu) không in từng dòng mà gộp thành
  `-> [RX DROPPED] <n> stale/noise lines not shown (serial output busy)`.
- **Lệnh dừng** (`estop`, `coolstop`, `alloff`, `stop`, `off`, `shutdown`, `pump off`, `ign off`, `valve1 off`,
  `valve2 off`, `starter off`, `esccal cancel`, `esccal off`): luôn chạy, kể cả CRC sai / thiếu hay dòng cũ; đầu ra được
  cắt trước, echo sau. Mọi lệnh dừng hủy `esccal` (`ESC CAL cancelled.`). Tối đa 8 dòng mỗi vòng lặp; lệnh dừng giống
  nhau trong một vòng được gộp.
- **TX không chặn**: dòng không phải lệnh dừng chỉ chạy khi còn đủ chỗ trong bộ đệm TX; không đủ → không chạy,
  `ERR:REFUSED|BUSY|<từ đầu>` (dòng đầu của một đợt), khi có chỗ lại → `EV:RX_BUSY|DROPPED=<n>`. Lệnh giảm `pump <µs>`
  vẫn chạy khi bận. `status` báo `txmin=` (chỗ trống TX thấp nhất đã thấy) và `rxdrop=` (tổng số dòng không chạy vì bận).

### Lệnh
"Từ chối khi hoạt động" = `ERR:REFUSED|ENGINE_LIVE|<lệnh>` khi `LIVE=1` (bơm/van, bugi, starter > 1000 µs hoặc
`esccal` đang chạy). Tham số sai / ngoài khoảng = `ERR:REFUSED|RANGE|<lệnh>`.

| Lệnh | Khoảng / dạng | Trả lời | Từ chối |
|---|---|---|---|
| `help` | | bảng lệnh, hoặc `help: serial output busy - send help again.` | |
| `status` | | một dòng `EGT=.. \| dEGT=.. \| RPM .. \| TRIP=.. \| LINK=.. \| PURGE=.. \| LIVE=.. \| WIFI=.. \| BUILD=.. \| txmin=.. \| rxdrop=..` | |
| `showcfg` / `cfg` | | khối `===== SETUP ...` | |
| `getcfg` | | dòng `CONFIG_DATA\|...` | |
| `rpmdetail` | | một dòng `RPM_DETAIL= ...` | |
| `rpmdetail on` / `rpmdetail off` | | `RPM detail ON.` (in mỗi 250 ms) / `RPM detail OFF.` | `on`: khi hoạt động |
| `rpmreset` | | `RPM stats reset.` | khi hoạt động |
| `set rpmfilter <n>` | 20..250 µs (tự kẹp theo maxrpm/ppr) | `rpmFilterUs=<n>` + `CONFIG_DATA` | khi hoạt động, RANGE |
| `set rpmedge rising\|falling` | mặc định rising | `rpmEdge=..` + `CONFIG_DATA`; từ khác: `ERROR: set rpmedge rising\|falling` | khi hoạt động |
| `set ppr 1\|2` | mặc định 1 | `OK` + `CONFIG_DATA` | khi hoạt động, RANGE |
| `set startset\|pumpset <µs>` | 1000..2000 | `startSetUs=` / `pumpSetUs=` + `CONFIG_DATA` | RANGE |
| `set startstep\|pumpstep <µs>` | 1..100 (mặc định 10) | `startStepUs=` / `pumpStepUs=` + `CONFIG_DATA` | RANGE |
| `set linktimeout <ms>` | 0 hoặc 1000..10000 (mặc định 3000) | `linkTimeoutMs=` + `CONFIG_DATA` | RANGE |
| `set pegtmax\|egtmax <°C>` | 300..1200 | `pegtLimit=` / `egtMaxLimit=` + `CONFIG_DATA` | RANGE |
| `set maxrpm <rpm>` | 5000..250000 | `maxRpmLimit=` + `CONFIG_DATA` | RANGE |
| `set rpmcal on\|off` | | `RPM CAL: no-op (RPM v2)` | |
| `set pumpramp\|starterramp on\|off` | mặc định on | `PUMP RAMP ON/OFF`, `STARTER RAMP ON/OFF` | trong `esccal` (ENGINE_LIVE) |
| `sdstatus` | | khối `===== SD LOG STATUS =====` | |
| `sdtest` | | `SD test mark logged.` / `SD test: not logged (SD log off, not running or queue full).` | |
| `set sdlog on\|off` | | `SD log ON` / `SD log OFF` (`on` khởi động logger nếu thẻ cắm sau khi bật nguồn) | khi hoạt động |
| `set wifi <ssid> <mật khẩu>` / `set wifi "<ssid có dấu cách>" <mật khẩu>` | SSID 1..32, mật khẩu ≤ 63 (phần còn lại của dòng) | `WIFI: Connecting to '<ssid>'...`; sau 20 s không vào được: `WIFI: connect timeout` | khi hoạt động; RANGE (SSID rỗng / quá dài, mật khẩu quá dài, thiếu dấu `"` đóng) |
| `set wifi off\|disconnect` | | `WIFI: Disconnected & saved.` | khi hoạt động |
| `wifi status` | | `WIFI: CONNECTED \| IP=.. \| RSSI=.. dBm` / `CONNECTING...` / `DISCONNECTED` | |
| `wifi scan` / `scan wifi` | | `WIFI: Starting async scan...` rồi `WIFISCAN: <ssid>,<rssi>,<OPEN\|SEC>\|...` (ký tự đặc biệt dạng `%XX`) hoặc `WIFISCAN: NONE` | khi hoạt động |
| `ota check [force]` (cũng `set ota check`, `check ota`) | | `HTTP OTA: Manual check requested by user...` rồi `EV:OTA_...` | khi hoạt động; không `force`: `EGT_INVALID`, `ENGINE_HOT` (> 100 °C) |
| `ota confirm [force]` (cũng `set ota confirm`) | trong 30 s sau đề nghị | `HTTP OTA: User CONFIRMED! Starting update...` / `HTTP OTA: No update pending to confirm.` / `EV:OTA_ERR\|NO_URL` | như `ota check` |
| `ota cancel` / `set ota cancel` | | `HTTP OTA: CANCELED by user.` + `EV:OTA_CANCELED` / `HTTP OTA: No update pending.` | |
| `set ota url\|host <url>` | < 192 ký tự | `HTTP OTA: Host URL set to -> <url>` | khi hoạt động, RANGE |
| `set ota on\|off` | chỉ bản bench | bản mặc định: `ERR:REFUSED\|DISABLED\|set ota` | |
| `starter <µs>\|off` | 1000..2000 | `STARTER=<µs>` / `STARTER OFF`; hủy thổi tự động | RANGE; trong `esccal`; bản bench: `OTA_BUSY` |
| `pump <µs>\|off` | 1000..2000 | `PUMP=<µs>` (về 1000 khi có van mở: `EV:A01` trước, hai van đóng); `pump off`: `EV:A01` nếu có van mở, không thì `PUMP OFF` | theo thứ tự: RANGE → `esccal` (ENGINE_LIVE) → `TRIP_LATCHED` / `ESTOP_HOLD` → `EGT_INVALID` (khi tăng) → `ERR:E01` (không van nào mở) → `NO_ROTATION` (bật bơm khi bugi bật) |
| `ign on` / `ign off` | | `IGN ON` / `IGN OFF` | `on`: `esccal`, `TRIP_LATCHED`, `ESTOP_HOLD`, `NO_ROTATION` (khi nhiên liệu đang chảy) |
| `valve1\|valve2 on` / `off` | | `VALVE1 ON` ...; `off`: `VALVE1 OFF` hoặc `EV:A02` (van cuối đóng khi bơm chạy) | `on`: `esccal`, `TRIP_LATCHED`, `ESTOP_HOLD`, `EGT_INVALID` |
| `esccal start` | hai ESC 2000 µs tối đa 5 s rồi 1000 µs, van đóng, bugi tắt | `WARNING: ESC CAL drives BOTH ESCs ...` | `TRIP_LATCHED`, `ESTOP_HOLD`, khi hoạt động |
| `esccal cancel\|off` | | `ESC CAL cancelled.` / `ESC CAL: not active.` | |
| `estop` / `coolstop` | | đúng một dòng `EV:A03\|...` hoặc `EV:A04` | không bao giờ |
| `alloff` / `stop` / `off` / `shutdown` | | `EV:A05` (+ dòng `-> WARNING: engine may be hot ...` nếu có thể còn nóng) | không bao giờ |
| `ack` | | `EV:ACK\|E0n` / `EV:ACK\|NONE` | `ENGINE_LIVE` khi nhiên liệu còn bật |
| `savecfg` / `loadcfg` | | xem mục 11 ở trên | khi hoạt động |
| `hb` | | (không trả lời; `hb` đầu tiên → `EV:LINK\|ARMED`) | |
| khác | | `Unknown command. Type help` | |

Lý do từ chối (`ERR:REFUSED|<lý do>|<lệnh>`): `TRIP_LATCHED`, `ESTOP_HOLD`, `EGT_INVALID`, `ENGINE_LIVE`, `ENGINE_HOT`,
`NO_ROTATION`, `RANGE`, `DISABLED`, `BUSY`, `OTA_BUSY` (chỉ bản bench). Mỗi lần từ chối được ghi SD dạng
`REFUSED <lý do> <lệnh>` (giới hạn tần suất, kèm hàng `REPEAT=`).

### Bảng mã `ERR:` / `EV:` (Event & Error Code Dictionary)

| Dòng | Ý nghĩa | Việc người vận hành làm |
|---|---|---|
| `ERR:E01` | bật bơm khi cả 2 van đóng — lệnh không chạy | mở van trước |
| `ERR:E02\|PEGT=..\|EGT=..` | quá nhiệt khi có nhiên liệu (2 trong 3 mẫu), dừng khẩn cấp + chốt | chờ thổi nguội, tìm nguyên nhân, `ack` |
| `ERR:E03\|EGT_INVALID\|FAULT=<OPEN\|SHORT_GND\|SHORT_VCC\|SPI/WIRING\|UNCONFIRMED>` | EGT không hợp lệ khi có nhiên liệu; luôn thổi theo lịch sử (`EV:A03\|EGT=ERR`, hoặc `EV:A03\|START=<µs>` khi đề đang quay) | kiểm cặp nhiệt / dây / nối đất ([EGT_GLOWPLUG_GROUNDING.md](Docs/EGT_GLOWPLUG_GROUNDING.md)), `ack` |
| `ERR:E04\|LINK_LOST\|MS=<n>` | mất heartbeat dashboard khi có gì đang chạy | kiểm cáp / PC / tab, kết nối lại, `ack` |
| `ERR:E05\|SUPERVISOR\|MS=<n>` | vòng lặp treo > 800 ms; bộ giám sát đã ép đầu ra an toàn | ghi log, báo lỗi phần mềm, `ack` |
| `ERR:E06\|RPM=<n>\|LIMIT=<n>` | quá tốc khi có nhiên liệu (SD thêm `\|RNOISE=`) | kèm `SIG` ≠ OK hoặc `RNOISE` AMBIG/NOISY/UNTRUSTED: có thể do tín hiệu RPM — kiểm mạch RPM; không nâng `maxrpm`, không đổi `ppr` chỉ để tránh E06 |
| `ERR:E07\|RPM_LOST\|LAST=<n>` | mất RPM khi đang chạy có nhiên liệu (sau khi đạt chuẩn) | coi là dừng thật; kiểm mạch RPM trước khi chạy lại |
| `ERR:REFUSED\|<lý do>\|<lệnh>` | lệnh bị từ chối (bảng trên) | đọc lý do |
| `EV:A01` | tắt bơm → tự đóng 2 van | — |
| `EV:A02` | đóng van cuối khi bơm chạy → tự tắt bơm | — |
| `EV:A03\|START=<µs>` / `EV:A03\|EGT=<°C\|ERR>` | dừng khẩn cấp, starter thổi (bảng mục 3) | không lại gần cửa hút |
| `EV:A04` | dừng khẩn cấp, không lý do nhiệt, không bật gì | — |
| `EV:A05` | tắt toàn bộ, không thổi | máy nóng: dùng nút "🌀 Thổi làm mát" |
| `EV:A06\|COOL_DONE\|EGT=<°C>` / `EV:A06\|COOL_TIMEOUT` | kết thúc thổi tự động | TIMEOUT: kiểm EGT trước khi rời máy |
| `EV:W07\|RPM_UNVERIFIED` | có nhiên liệu > 3 s mà chưa có RPM hợp lệ đáng tin (lặp tối đa mỗi 5 s) | kiểm cảm biến RPM; E06/E07 chưa đáng tin |
| `EV:W08\|RPM_UNTRUSTED\|RPM=<n>` | RPM hợp lệ nhưng chưa đáng tin (bắt được ở > 25 000 RPM, bước nhảy không hợp lý về vật lý, hoặc không giảm khi nhiên liệu và đề đều tắt); lặp tối đa mỗi 5 s khi có nhiên liệu, 30 s khi không | kiểm cảm biến / nhiễu; không phải bằng chứng trục quay |
| `EV:TRIP2\|E0n` | lỗi khác khi đã chốt (một lần mỗi mã) | xem cả hai nguyên nhân |
| `EV:ACK\|E0n` / `EV:ACK\|NONE` | đã xóa chốt / không có gì để xóa | — |
| `EV:LINK\|ARMED` / `EV:LINK\|DISARMED` | giám sát liên kết bật / tắt | — |
| `EV:RX_BUSY\|DROPPED=<n>` | số dòng không chạy vì TX bận | gửi lại nếu cần |
| `EV:BOOT\|RST=<lý do>\|VER=8.0\|PROTO=2\|BUILD=<8 hex>` | ECU vừa khởi động; RST = POWERON, EXT, SW, PANIC, INT_WDT, TASK_WDT, WDT, DEEPSLEEP, BROWNOUT, SDIO, OTHER | lỗi chốt / thổi bị mất, mọi đầu ra tắt; máy nóng → thổi làm mát; BROWNOUT = sụt áp; PANIC/…WDT = lỗi phần mềm; reset qua chân EN báo POWERON |
| `EV:OTA_NO_NEW_VER` / `EV:OTA_NEW_VER` / `EV:OTA_NEW_VER\|UNVERIFIED` | kết quả `ota check` | UNVERIFIED: có thể là bản cũ hơn |
| `EV:OTA_CANCELED` | đã hủy đề nghị cập nhật | — |
| `EV:OTA_ERR\|<lý do>` | NO_URL, NO_WIFI, BAD_URL, REDIRECT, NOT_FIRMWARE, BAD_MD5, NO_MD5, NO_SIZE, TOO_BIG, NETWORK, CHANGED, MD5_MISMATCH, HTTP_404, HTTP_403, HTTP_CODE, HTTP_<mã>, FLASH | firmware đang chạy không đổi; sửa URL / server / mạng |

Dòng khởi động (khoảng 4,4 s: 400 ms + 4000 ms cho ESC arm): `ECU Manual V1 booted (Serial-only, fully manual) - VERSION 8.0`,
`Boot EGT=... | dEGT=...`, (Wi-Fi nếu đã cấu hình), rồi `EV:BOOT|...`.

### Telemetry
- `WEB_DATA|...` mỗi 500 ms, các trường theo thứ tự: `EGT=<°C>C` hoặc `EGT=ERR(<lỗi>)`, `dEGT`, `PEGT` (`-` khi không có),
  `RPM`, `FRPM`, `RRPM`, `SIG=OK|STALE|LOST|NONE`, `RNOISE=CLEAN|WARN|NOISY|NO_SIGNAL|AMBIG|UNTRUSTED`, `PUMP=<µs>us`,
  `START=<µs>us`, `IGN`, `V1`, `V2`, `SD=OK|-|OFF`, `ALEARN=0/0`, `PRAMP`, `SRAMP`, `OTA=OFF|PENDING_<n>S` (bản bench còn
  `READY|BUSY`), `WIFI=<ip>|CONNECTING|OFF`, `VER=8.0`, và các trường mới `PROTO=2`, `TRIP=NONE|E0n`,
  `LINK=OFF|IDLE|ARMED`, `PURGE=0|1`, `LIVE=0|1`, `RQ=<%>` (chất lượng chuỗi xung RPM), `REDGE=<cạnh/s>`,
  `LOOP=<ms>` (chu kỳ vòng lặp dài nhất từ khung trước).
- `RRPM` = ước lượng thô từ tốc độ cạnh, chưa kiểm tra (chẩn đoán). `RNOISE`: `CLEAN` = sạch; `WARN` = hợp lệ nhưng có
  xung lạ / chất lượng < 95 %; `NOISY` = `LOST` (có cạnh xung nhưng không thành chuỗi nhất quán: `RPM=0`, và có thể không
  có giá trị nào để xét E06 — xem mục `ppr 1` bên dưới); `NO_SIGNAL` = `NONE`; `AMBIG` = chuỗi xung mập mờ (thêm một xung mỗi chu
  kỳ, hai xung không cách đều mỗi vòng, giá trị nhảy về ~1/2 hoặc lên ~2 lần không hợp lý) — báo `SIG=LOST`, `RPM=0`
  nhưng E06 vẫn tính trên giá trị ứng viên; `UNTRUSTED` = `SIG=OK` nhưng chưa đáng tin (không là bằng chứng trục quay,
  không làm động cơ "đạt chuẩn" cho E07, E06 vẫn tính).
- `CONFIG_DATA|START_SET= | PUMP_SET= | START_STEP= | PUMP_STEP= | PEGT_MAX= | EGT_MAX= | MAX_RPM= | WIFI_SSID= | OTA_URL= | PPR= | RPM_FILTER=<giá trị hiệu lực> | RPM_EDGE= | LINK_TO= | PROTO=2 | BUILD=<8 hex>`
  (trả lời `getcfg` và mọi lệnh `set`). `BUILD` = 8 ký tự đầu MD5 của ảnh firmware đang chạy (`00000000` = không rõ).
- `RPM_DETAIL= state=.. SIG=.. RNOISE=.. shape=<NONE|SAME|SPORADIC|CHATTER|DUTY|AMBIG|STEP|STORM|PAIR> RPM=.. ... Q=..% edges/s=.. pulses/s=.. ... filter=..us (req ..us) ppr=.. edge=.. | edges=.. pulses=.. short=.. ...`
- Log SD: header `ms,type,egtC,dEgtCps,rpm,fRpm,rRpm,pumpUs,starterUs,ign,valve1,valve2,event,sig,trip` (cột mới `sig`,
  `trip`).

---

## Cảm biến RPM: chọn `ppr` và giới hạn đã biết

> Mọi con số trong mục này đến từ **mô phỏng trên máy tính với chuỗi xung tổng hợp** (`tests/host/rpm`), không phải từ
> cảm biến thật. Đối chiếu RPM với máy đo vòng tua độc lập khi nghiệm thu ([RPM_FRONTEND_REWORK.md](Docs/RPM_FRONTEND_REWORK.md)).

**Khuyến nghị: `set ppr 1`**, trừ khi chắc chắn có **hai xung cách đều nhau mỗi vòng** (xung thứ hai sạch, khoảng cách
đều trong ±15 %, đã xem trên dao động ký ở nhiều tốc độ). `ppr 1` sai về phía đọc cao (hai xung mỗi vòng đọc gấp đôi →
E06 sớm = an toàn); `ppr 2` sai về phía đọc thấp (khi không thấy một trong hai xung, đọc một nửa tốc độ thật và E06
chỉ cắt ở khoảng gấp đôi giới hạn).

- **`ppr 1`**:
  - *Nhiễu ở tốc độ không tải* (0,20..0,28 × giới hạn) kết thúc bằng một xung thừa đều đặn ở 35 % hoặc 50 % chu kỳ: E07
    trong 0 / 960 lần chạy mỗi loại (trước đây 627 và 601 / 960), không E06, không đọc sai thành hợp lệ, hợp lệ trở lại
    trong 0,8 s. Cái giá của quy tắc đó ("giá trị gần gấp đôi số đọc hợp lệ gần nhất là xung thừa"): một bước tăng tốc
    thật 1,8..2,2 lần ngay sau một khoảng mất xung / đợt nhiễu, hoặc sau một cặp xung đã xác lập, không được tin ngay —
    số đọc không hợp lệ cho tới khi bước tăng đó hợp lý ở 20 000 RPM/s so với tuổi của tham chiếu (với chuỗi xung sạch ở
    tốc độ mới: khoảng 0,9–1,1 s sau lần đọc hợp lệ cuối ở 15 000 RPM, 1,3 s ở 25 000 RPM, 2 s từ 40 000 RPM), và tới
    khi tham chiếu hết hạn (2 s) nếu chuỗi xung ở tốc độ mới vẫn còn nhiễu; E07 khi đã đạt chuẩn (tăng tốc thật gấp đôi
    nằm trọn trong một đợt nhiễu: E07 ở 499 thay vì 492 / 720 lần chạy; thí nghiệm khác: 122 thay vì 114 / 180). So với
    bản không có quy tắc đó, E06 đến trễ hơn ở 18 / 5760 lần chạy của một thí nghiệm (10 lần trễ hơn 100 ms, tệ nhất từ
    35 ms thành 1,04 s) và ở 61 trên 12 064 lần vượt giới hạn của một thí nghiệm khác (6 lần sớm hơn); không mất lần E06
    nào.
  - *Sau một cặp xung đã xác lập* (một xung thừa đều đặn ở giữa chu kỳ kéo dài từ 0,8 s): chuỗi xung đơn còn lại vẫn bị
    coi là mập mờ — `SIG=LOST`, `RPM=0`, `RNOISE=AMBIG`, E06 xét trên giá trị gấp đôi tốc độ thật — chừng nào mỗi giá
    trị đo còn nằm trong 0,8..1,25 lần giá trị trước: ở tốc độ không đổi thì **không có điểm dừng**; chỉ một lần tăng
    tốc nhanh hơn khoảng 25 % mỗi 100 ms mới kết thúc nó. Với +50k RPM/s: từ 16 000 RPM trở xuống thì thoát; ở 17 500
    RPM còn ở lại trong 9 / 48 lần chạy, ở 20 000 RPM trong 38 / 48, từ khoảng 22 500 RPM trở lên trong mọi lần (hàng
    test `P18av`, xung thứ hai ở 68 % chu kỳ; một phép đo rộng hơn: với xung thứ hai ở 80 % chu kỳ và giới hạn 152k thì
    không lần nào ở lại); +100k RPM/s từ 35 000–40 000 RPM vẫn ở lại trong 58 / 96 lần. Ở lại thì E06 cắt ở khoảng nửa
    giới hạn (0,50..0,58 ×; dừng nhầm, an toàn). Động cơ đã đạt chuẩn: E07 sau 1,5 s không có số đọc hợp lệ (tính từ lúc
    cặp xung bắt đầu). **Nếu trong trạng thái đó tín hiệu còn mất xung ngẫu nhiên thì E06 có thể trễ nhiều giây hoặc
    không đến** (lần xét nào không có ứng viên thì giá trị xét E06 bằng 0, và bắt lại tín hiệu cần 8 chu kỳ liền nhau
    không mất xung). Đo với một cặp xung 1 s ở 0,20 / 0,25 × giới hạn, 1 s sau tăng tốc 50k RPM/s lên 1,1 × giới hạn, 32
    lần chạy mỗi mức, theo dõi 2 s sau khi vượt: mất 10 % số xung — E06 trễ nhiều nhất 0,27 s; 20 % — tới 1,3 s, không
    có E06 trong 2 s ở 1 lần (lần đó: sau 2,2 s); 30 % — không có trong 2 s ở 8 lần (theo dõi tiếp: cả 8 lần cắt sau
    2,8–4,3 s); 40 % — không có trong 2 s ở 23 lần (theo dõi tới 10 s: 18 lần cắt sau 3,2–10,1 s, 5 lần không cắt);
    không mất xung — E06 sau tối đa 40 ms (14 / 32 lần đã cắt sớm ở khoảng nửa giới hạn; tăng tốc nhanh hơn thì trễ hơn:
    tới 63 ms ở +100k RPM/s, 90 ms ở +150k RPM/s — hàng test `P18av`; một phép đo rộng hơn: 66 / 95 ms). Trên lưới rộng
    hơn (hàng test `P18ar`: 768 lần chạy mỗi mức, theo dõi 6 s): 20 % — tới 3,7 s (4,2 s trong một phép đo rộng hơn
    nữa), trễ hơn 2 s ở 11 lần, không lần nào mất; 30 % — tới 6,2 s, trễ hơn 2 s ở 145 lần, không có E06 ở 10 lần; 40 %
    — không có ở 238 lần. (Hàng test `P18aj` cùng kịch bản, 48 lần chạy ở 10..30 %, theo dõi 2 s: trễ hơn 100 ms ở 21
    lần, hơn 1 s ở 7 lần, không có E06 ở 3 lần; không có quy tắc gần gấp đôi: 19 / 6 / 3.)
  - *Chỉ mất xung ngẫu nhiên* (không có cặp xung xác lập; 96 lần chạy mỗi mức): E06 trễ nhiều nhất 0,04 / 0,10 / 0,18 /
    0,69 s ở mức mất 10 / 20 / 30 / 40 %; không mất lần E06 nào (lưới rộng hơn, 1152 lần chạy ở 40 %: cũng vậy). Xung
    thừa ở pha ngẫu nhiên kéo dài 1 s rồi **kết thúc** trước khi mất xung thì **thường** cũng gần như vậy (tới 0,37 s ở
    mức mất 30 %, 0,69 s ở 40 %; tăng tốc ngay trong 0,1 s sau đợt nhiễu với mức mất 40 %: một lần trễ 1,5 s và không có
    E06 ở 2 / 192 lần chạy), **nhưng không luôn luôn**: trên lưới rộng hơn (3456 lần chạy mỗi mức, theo dõi 6 s) mức mất
    40 % cho 17 lần trễ hơn 1 s (tệ nhất 5,7 s) và 4 lần không có E06; mức 30 % tệ nhất 2,8 s (hàng test `P18as` chạy
    nửa lưới đó, 1728 lần mỗi mức: 40 % — 8 lần trễ hơn 1 s, 2 lần không có E06, tệ nhất 5,7 s; 30 % — 1 lần trễ hơn 1
    s, tệ nhất 2,8 s; cùng lưới chỉ mất xung: tệ nhất 0,69 s và 0,26 s; một phép đo khác, 1200 lần chạy mỗi kiểu nhiễu ở
    mức mất 40 %: 0,8–2,1 % số lần trễ hơn 1 s hoặc không có E06). Lý do: một xung thừa mỗi chu kỳ ở pha ngẫu nhiên tự
    nó có thể thành cặp xung đã xác lập (mục trên), hoặc để lại một tham chiếu cao gấp 1,8 lần.
  - ***Nhiễu kéo dài khi động cơ chưa đạt chuẩn: E06 mù.*** Một xung thừa ở pha ngẫu nhiên trong một phần số chu kỳ, kéo
    dài suốt lúc tăng tốc (nhiễu bắt đầu 2 s trước khi tăng tốc; từ 0,20 / 0,25 × giới hạn, +50k RPM/s lên 1,1 × giới
    hạn, không mất xung, 32 lần chạy mỗi mức, theo dõi 2 s sau khi vượt): xung thừa ở 10 % số chu kỳ — E06 trễ nhiều
    nhất 0,4 s; 20 % — tới 1,3 s; **30 % — không có E06 trong 2 s ở 21 lần** (theo dõi tới 10 s: 16 lần cắt sau 2,4–8,1
    s, 5 lần không cắt); **50 % — ở cả 32 lần, và không cắt trong 10 s; 100 % — ở 20 lần** (5 lần khác có E06 sai trước
    khi vượt; hàng test `P18al`). Nhiễu dày hơn (3 xung thừa mỗi chu kỳ, rộng 60–100 µs; hàng test `P18au`, giới hạn
    60k–140k, +20k / +50k RPM/s): không có E06 ở 15–16 / 16 lần. Khi đó `SIG=LOST`, `RPM=0` (`RNOISE=NOISY`): không có
    chuỗi xung nhất quán và không có ứng viên cặp xung nên giá trị xét E06 bằng 0, còn E07 chỉ hoạt động khi động cơ đã
    đạt chuẩn — chỉ còn cảnh báo `EV:W07`. Nếu nhiễu bắt đầu **cùng lúc** mở ga thì cảnh báo đến rất sát: ở +50k RPM/s,
    `SIG` khác `OK` hiện 0,7–1,5 s và `EV:W07` 0,8–1,6 s trước khi tốc độ thật vượt giới hạn (ở +20k RPM/s: 2,0–3,9 s và
    2,1–4,0 s; hàng test `P18at`, xung thừa ở 50 % số chu kỳ, 32 lần chạy mỗi tốc độ tăng — không có E06 trong 10 s ở 32
    và 31 lần; với xung thừa hẹp hơn — 100 µs, ở 30 % số chu kỳ — một phép đo rộng hơn cho thấy cảnh báo có thể chỉ đến
    trước 0,5 s ở +50k RPM/s và 1,8 s ở +20k RPM/s; ở +100k RPM/s chỉ 0,25–1,2 s). Động cơ **đã đạt chuẩn**, cùng loại
    nhiễu: nhiên liệu bị cắt bởi E07 hoặc E06 ở mọi lần chạy, **muộn nhất khoảng 1,9 s** sau khi tốc độ thật vượt giới
    hạn. Theo từng lưới đo: nhiễu có từ trước khi tăng tốc, giới hạn 80k / 100k, đang chạy 31 000–45 000 RPM, tăng tốc
    50k và 150k RPM/s, 256 lần chạy mỗi mức (hàng test `P18am`): muộn nhất 1,48 s, trễ hơn 1 s ở 16 / 1280 lần; cùng
    kiểu nhưng giới hạn 60k, đang chạy 31 000 / 35 000 RPM, tăng tốc 100k–200k RPM/s (hàng test `P18aw`, 1728 lần chạy):
    muộn nhất 1,77 s, trễ hơn 1,5 s ở 32 / 39 / 62 trên 576 lần với +100k / +150k / +200k RPM/s; nhiễu bắt đầu giữa lúc
    tăng tốc (hàng test `P18ap`, 1440 lần chạy — đang chạy 31 000 RPM, giới hạn 60k / 80k / 100k, nhiễu bắt đầu khi tốc
    độ thật qua 0,60–0,95 × giới hạn): muộn nhất 1,86 s, trễ hơn 1,5 s ở 3 / 29 / 89 trên 480 lần với +50k / +100k /
    +150k RPM/s; hai phép đo rộng hơn (185 792 và 228 480 lần chạy): muộn nhất 1,86 s và 1,87 s, không lần nào không bị
    cắt. Các lần cắt muộn nhất xảy ra khi số đọc hợp lệ cuối cùng chậm hơn tốc độ thật nên còn dưới 85 % giới hạn, các
    lần đánh giá `STALE` không được tính vào 1,5 s, và một lần đọc hợp lệ lẻ tẻ làm khoảng chờ tính lại. Hàng kiểm
    `P18aq` bắt buộc mọi lần chạy của `P18am`, `P18ap` và `P18aw` bị cắt trong 2,0 s. Với xung thừa ở từ 30 % số chu kỳ
    trở lên thì đa số lần E07 (đôi khi E06) cắt **trước** khi vượt (181 / 250 / 256 trên 256 lần ở 30 / 50 / 100 %) —
    tức là dừng nhầm do nhiễu.
  - **Quy tắc vận hành: đang có nhiên liệu mà `SIG` khác `OK` hoặc có `EV:W07` thì bảo vệ quá tốc không được bảo đảm —
    đang tăng ga thì trả ga hoặc dừng ngay (`estop`), không chờ; đang giữ tốc độ thì không tăng ga, kéo dài quá 1–2 s
    thì dừng.** Kiểm tra mạch RPM trước khi chạy lại.
  - Hiếm (3 / 96 lần chạy, có hay không có quy tắc gần gấp đôi): một bước tăng tốc thật khoảng 2,1 lần dưới nhiễu hẹp
    kéo dài hơn 2 s, rồi ngay sau đó một xung thừa cách đều ở giữa chu kỳ — chuỗi 2× đó được đọc là hợp lệ ở gấp đôi tốc
    độ thật trong khoảng 0,2 s; sau đó số đọc không hợp lệ và E06 vẫn xét trên giá trị 2× (E06 ở khoảng nửa giới hạn,
    E07 khi đã đạt chuẩn: dừng nhầm, không che quá tốc).
  - Trên nửa giới hạn, một xung thừa pha ngẫu nhiên tạo thành chuỗi 2× đều sẽ cắt E06 ở khoảng nửa giới hạn (an toàn, có
    chủ ý).
- **`ppr 2`**: giá trị cặp xung được tính cho E06 ngay từ lần xuất hiện đầu; hai giá trị cặp xung vượt giới hạn trong
  1,5 s cũng cắt E06. Lợi: xung thứ hai lúc thấy lúc không không che được quá tốc thật. Giá: trên tín hiệu sạch, đều, ở
  trên nửa giới hạn, một đợt nhiễu chèn thêm một xung mỗi chu kỳ (dài hơn khoảng 20 ms) có thể dừng máy bằng E06 —
  **một đợt 10..80 ms mỗi 5 s: khoảng 1–3 lần E06 sai mỗi phút; một đợt mỗi giây: 10–28 lần mỗi phút**; ở 0,30 × giới
  hạn: 0; ngay dưới nửa giới hạn (0,35..0,49 ×) với đợt nhiễu dày (≥ 1 đợt mỗi giây): khoảng 0,3 lần mỗi phút (đã có ở
  mọi phiên bản trước). Nhóm xung nhiễu lẻ (1 / 3 / 5 xung 30 µs, 3..10 lần mỗi giây): 0 lần cắt ở cả hai `ppr`. Bốn
  giới hạn đã biết của `ppr 2`:
  1. đọc nửa tốc độ (không thấy xung thứ hai) mà xung thứ hai chỉ hiện < 0,8 s rồi mất: số đọc trở lại nửa tốc độ, không
     có E06 từ đợt đó (khi đọc nửa tốc độ, E06 mù);
  2. một cặp xung rồi sau đó chuỗi cách đều mãi mãi: không bao giờ hợp lệ, E07 sau 1,5 s, E06 vẫn hoạt động;
  3. hiếm khi đọc cao dưới nhiễu dày đặc ở dưới nửa giới hạn (khoảng +0,01 lần mỗi phút);
  4. nhiễu dẫn đầu ở tốc độ không tải (0,20..0,25 × giới hạn) có thể kết thúc bằng E07 (khoảng 88 % các đợt như vậy).
- **Cả hai `ppr`**: hai đợt nhiễu ngắn trong 700 ms lúc động cơ tăng tốc ≥ 30 000 RPM/s có thể cắt E06 ở khoảng nửa giới
  hạn (5 / 10 lần ở 30k RPM/s). Nhiễu một xung thừa mỗi chu kỳ đến 80 ms được bỏ qua với `ppr 1` (và với `ppr 2` dưới
  nửa giới hạn; trên nửa giới hạn xem số E06 sai mỗi phút ở trên); đợt dài hơn hoặc lặp lại có thể kết thúc bằng E06 /
  E07 (an toàn). Một đợt nhiễu rồi xung thừa giữa chu kỳ kéo dài tổng ≥ 800 ms được coi là thật → `LOST`
  / E07. Tín hiệu đã bắt ở nửa tốc độ ngay từ đầu (mất mọi xung thứ hai) không nhận ra được từ khoảng thời gian — so với
  máy đo độc lập khi nghiệm thu. Rung cạnh lên đều ở 15–30 % chu kỳ với `ppr 2` đọc 2× (không bao giờ hợp lệ, W07, cắt ở
  khoảng 0,53 × giới hạn).
- **`rpmfilter`** (độ rộng xung tối thiểu, mặc định 40 µs, nhận 20..250 µs) bị kẹp về 30 % chu kỳ ở 1,15 × `maxrpm`
  (97 µs ở 160 000 RPM / `ppr 1`). Phải chọn dưới độ rộng xung thật ở giới hạn: với `ppr 2`, xung rộng 5 % vòng chỉ dài
  18,6 µs ở 161 000 RPM — dưới mức 20 µs, nên chuỗi xung biến mất ở gần giới hạn.
- Starter tăng tốc rất dốc (40k RPM/s): giá trị hiển thị trễ sau tốc độ thật (chỉ hiển thị: E06 xét trên ứng viên cao
  hơn, E07 chưa đạt chuẩn dưới 30 000 RPM). Nói chung khi tăng tốc nhanh, số đọc hợp lệ chậm hơn tốc độ thật: khoảng
  0,85 lần khi tăng 50k RPM/s, 0,65 lần ở 0,13 s sau khi bắt đầu tăng 150k RPM/s — đừng điều khiển ga sát giới hạn theo
  con số hiển thị.
- Trạng thái và ngưỡng: E06 = vượt giới hạn trên 2 lần đánh giá 100 ms liên tiếp, hoặc đường nhanh khi đã ≥ 85 % giới hạn;
  E07 = đã đạt chuẩn (RPM hợp lệ, đáng tin ≥ 30 000 trong 2 s khi có nhiên liệu) rồi `LOST` / `NONE` liên tục > 1,5 s —
  tính từ lần đánh giá `LOST` / `NONE` đầu tiên: các lần `STALE` trước đó (tối đa 0,3 s sau lần hợp lệ cuối) không được
  tính, và một lần hợp lệ lẻ tẻ làm tính lại từ đầu (đứt dây: E07 khoảng 1,8–2,0 s sau xung cuối) — hoặc ngay ở lần đánh giá
  không hợp lệ thứ 2 liên tiếp (khoảng 0,2 s) khi RPM hợp lệ cuối ≥ 85 % giới hạn mà xung vẫn còn (hai hàng kiểm `P07c` /
  `P07d` của `policy_tests` ghim hai quy tắc này, kể cả ngưỡng 85 %). Một đoạn hợp lệ chỉ đáng tin khi bắt được ở ≤ 25 000 RPM. Ngưỡng
  bắt tín hiệu sạch: khoảng 900–1 000 RPM với `ppr 1` tùy độ rộng xung (mô phỏng; xem tài liệu RPM).

---

## Giới hạn đã biết

Những điều sau là hành vi hiện tại, đã biết và được chấp nhận; người vận hành cần biết chúng (ngoài các giới hạn RPM ở mục
trên):

- **Chưa chạy trên phần cứng thật.** Thời gian ISR / vòng lặp chỉ được đo trong mô phỏng.
- **RPM**: tín hiệu `AMBIG` hai xung với `ppr 1` cắt E06 ở khoảng nửa giới hạn; sau khi ECU khởi động lại lúc đang quay
  nhanh, đoạn đó không bao giờ đáng tin (E07 không được kích hoạt) — nếu xung cũng mất gần giới hạn thì chuỗi RPM không tự
  cắt nhiên liệu; nhiễu kéo dài có thể gây E06 hoặc **che quá tốc thật** — không cần lấn át tín hiệu: một xung thừa ở pha ngẫu nhiên trong
  khoảng 30 % số chu kỳ trở lên, khi động cơ chưa đạt chuẩn, làm E06 không có giá trị để xét (mục `ppr 1` ở trên; cần sửa
  mạch RPM: [RPM_FRONTEND_REWORK.md](Docs/RPM_FRONTEND_REWORK.md));
  xung mất ngay dưới 0,85 × giới hạn chỉ được cắt bởi quy tắc E07 chậm (khoảng 1,8–2,0 s sau xung cuối); chuỗi chỉ còn đều 1
  trong 3 (hoặc 1 trong 4) xung đọc 1/3 (1/4) tốc độ với `SIG=OK`; chuỗi mất đều 1 trong 3 xung không bao giờ hợp lệ và
  E06 chỉ cắt ở 1,5 × giới hạn; rotor quay theo gió trở thành không đáng tin; một đoạn mất xung ngắn rồi tốc độ thấp hơn nhiều
  không được bắt lại cho tới khi tín hiệu sạch trở lại.
- **Khóa liên động**: lệnh `starter` chỉ hơi trên 1000 µs đã tính là "đang quay"; `ign on` / lệnh nhiên liệu gửi trong vài
  ms sau `starter` có thể bị `NO_ROTATION` vì liên động đọc đầu ra starter đã ramp.
- **Dừng**: `stop` / `off` / `shutdown` / ALL-OFF / giữ nút 3 s không bao giờ thổi làm mát.
- **Nút dừng cứng**: nhiễu giữ đầu vào ở LOW lâu hơn ~0,2 ms tại hai mẫu liên tiếp sẽ dừng máy (một lần báo E-STOP, không
  ALL-OFF) — nên có lọc RC ở đầu vào nút và dây nút ngắn, xoắn hoặc có vỏ chống nhiễu; nút đã LOW từ lúc khởi động bị bỏ
  qua hoàn toàn cho tới khi thấy HIGH một lần; nút kẹt LOW sau đó thì mọi lần cấp điện lại đều bị cắt và báo E-STOP; xung
  HIGH nhiễu lúc đang giữ nút được tính là nhả (có thể thêm một lần báo và ALL-OFF muộn); tiếp điểm rung lúc nhả, sau một
  lần nhấn được báo trong lúc vòng lặp treo, có thể cho thêm một lần báo E-STOP cho cùng lần nhấn đó (không đầu ra nào
  được cấp điện lại); chống rung của vòng lặp (30 ms,
  một lần đọc mỗi vòng) có thể trùng nhịp với nhiễu tuần hoàn khi vòng lặp chậm; nhả nút trong lúc vòng lặp treo lâu có
  thể không cho ALL-OFF, nhả rồi nhấn lại trong một lần treo trông như một lần nhấn; một lần cắt khi đang giữ nút có thể
  không được báo nếu lệnh tắt của chính người vận hành được xử lý cùng vòng; khi lệnh ghi đầu ra của vòng lặp và lần cắt
  của bộ giám sát chồng nhau, đầu ra bị cắt có thể có xung khoảng 1 µs và ESC bơm có thể còn một khung 50 Hz với độ rộng
  cũ (giá trị an toàn luôn là cuối cùng); `ERR:E05` có thể xuất hiện hai lần cho một lần treo, hoặc sau một lần báo nút khi
  treo > 0,8 s (vô hại: mọi thứ đã tắt).
- **Serial**: bộ đệm TX 4096 B; giá trị `rpmfilter` 450 đã lưu từ bản cũ được đổi thành 250 rồi kẹp theo cấu hình (97 µs
  ở 160k / `ppr 1`) kèm thông báo `CFG(NVS): ...`.
- **Kết nối lại có thể khởi động lại ECU** trên board có mạch tự reset DTR/RTS (reset qua chân EN báo `RST=POWERON`).
- **SD**: thẻ cắm sau khi bật nguồn chỉ được dùng sau `set sdlog on`; khi đã dùng hết 1000 tên log, hàng mới được nối vào
  `/ECU999.CSV` sau một dòng `# ---- next log (all 1000 log names used) ----` và header.
- **OTA**: không có rollback của bootloader; firmware cũ không còn điền ô cấu hình trên dashboard; `firmware.bin` công khai
  chỉ được CI tạo lại trên nhánh mặc định; server đứng sau proxy cần đăng nhập thì đường dẫn firmware phải được miễn đăng
  nhập, nếu không ECU không cập nhật được.
- **Wi-Fi**: tên / mật khẩu do firmware CŨ lưu vẫn còn trong vùng lưu riêng của Wi-Fi cho tới khi xóa flash; mạng mở tên
  `off` hoặc `disconnect` không vào được từ hộp Wi-Fi (lệnh nghĩa là tắt Wi-Fi).
- **Dashboard**: băng khởi động có thể làm băng mất kết nối hiện muộn tới 7 s khi đã thấy dòng khởi động mà telemetry không
  bao giờ đến; chặn F5 / điều hướng cần kiểm tra một lần trên trình duyệt thật; `http://[::]:port` không được coi là máy
  cục bộ; câu cảnh báo máy cục bộ của nút "Dùng máy chủ này" không ghi `0.0.0.0` (dù cảnh báo vẫn hiện).
- **Server**: upload quá cỡ trả 413 và đóng kết nối (trình duyệt có thể thấy lỗi reset thay vì 413).

---

## Kiểm thử (chạy trên máy tính, không cần phần cứng)

Xem [tests/host/README.md](../tests/host/README.md). Kết quả ở commit hiện tại (chạy trong clone sạch):

| Mục | Kết quả |
|---|---|
| `bash tests/host/run.sh` | 3 bộ (egt, rpm, sim) đạt |
| `rpm_tests` | 49 PASS / 0 FAIL / 1 INFO |
| `policy_tests` | 105 PASS / 0 FAIL / 20 INFO |
| Mô phỏng firmware (`tests/host/sim`) | 118/118 kịch bản ở cả hai bản build (mặc định, bench ArduinoOTA) |
| Kích thước firmware, bản mặc định | 1,229,200 B |
| Kích thước firmware, bản bench có ArduinoOTA | 1,282,416 B |
| Giới hạn phân vùng app | 1,310,720 B |
| Cảnh báo trình biên dịch (core 3.3.11, `--warnings all`) | 0 |
| Harness dashboard (trình duyệt headless) | 1009 kiểm tra / 0 lỗi trong 37 kịch bản |
| Kiểm tra server | 469 đạt / 0 lỗi (1 bỏ qua khi máy không có IPv6) |
| `tests/host/rpm/mutate.sh` | 200 mutant |

---

## Pinout ESP32

| Chức năng | GPIO | Ghép nối / Chú thích |
|-----------|------|----------------------|
| MAX31855 CLK/CS/DO | 18 / 5 / 19 | Đọc bit-bang bằng GPIO (không dùng VSPI) |
| RPM Sensor | **33** | Cảm biến từ (KMZ10A) qua khuếch đại + comparator; ngắt CHANGE |
| Pump ESC | 26 (LEDC) | PWM 50 Hz, 1000..2000 µs, an toàn = 1000 µs |
| Starter ESC | 25 (LEDC) | PWM 50 Hz, 1000..2000 µs, an toàn = 1000 µs |
| Valve 1 / Valve 2 | 17 / 16 | Tín hiệu Digital điều khiển van (mức cao = mở) |
| Ignition/Glow | 32 | Tín hiệu Digital điều khiển đánh lửa (mức cao = bật) |
| SD CS/SCK/MOSI/MISO | 13 / 14 / 23 / 27 | Thẻ nhớ MicroSD (HSPI) |
| User Button (BTN1) | 22 | Nút dừng cứng (Active LOW, pull-up trong): nhấn = dừng khẩn cấp, giữ 3 s = tắt toàn bộ |
| Status LED | 2 | Nháy 1 Hz; nháy nhanh (100 ms) khi đang chờ xác nhận OTA |

---

## Cảnh Báo An Toàn

- ESP32 chỉ chịu **3.3V** — dùng level converter cho tín hiệu 5V
- Chỉ dùng **thermocouple loại K**; nối đất cặp nhiệt / glow theo [EGT_GLOWPLUG_GROUNDING.md](Docs/EGT_GLOWPLUG_GROUNDING.md)
- Cảm biến RPM KMZ10A cần sửa mạch và hiệu chỉnh trimpot **RP1/RP2/RP3** theo [RPM_FRONTEND_REWORK.md](Docs/RPM_FRONTEND_REWORK.md) trước khi tin vào bảo vệ E06 / E07
- ESP32 cần nguồn điện riêng (không cấp qua USB khi motor chạy)
- Không bao giờ chạy `esccal start` khi ESC đã có điện và đã arm (2000 µs = ga tối đa ở cả bơm và đề)
- Trước lần chạy có nhiên liệu đầu tiên với firmware này: [Docs/BENCH_DRY_RUN_CHECKLIST.md](Docs/BENCH_DRY_RUN_CHECKLIST.md)
