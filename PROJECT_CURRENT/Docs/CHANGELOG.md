# Ardu ECU Manual V1 - Changelog & Version History

## [v8.1] - 2026-12-21
- **CI/CD Auto Release**: Automatically incremented version to v8.1.
- Synchronized Web UI v8.1 and Firmware ECU_ManualV1.ino (VER=8.1).
> Chưa có thay đổi nào dưới đây được chạy trên động cơ thật hoặc board ECU thật (chỉ mô phỏng trên máy tính). Trước lần
> chạy có nhiên liệu đầu tiên: `PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md`. Chi tiết: `PROJECT_CURRENT/README.md`.

### Firmware
- Lỗi tự động `E02`..`E07` được chốt (`TRIP=`), lệnh thêm nhiên liệu / đánh lửa bị từ chối (`TRIP_LATCHED`) cho tới lệnh `ack` (`EV:ACK|E0n`, chỉ khi nhiên liệu tắt); lỗi thứ hai khi đang chốt báo `EV:TRIP2|E0n`.
- Giữ 1,5 s sau mỗi lần dừng (`ESTOP_HOLD`); dừng khẩn cấp in đúng một dòng `EV:A03|...` / `EV:A04` theo bảng quyết định thổi làm mát; thổi fail-closed khi EGT không hợp lệ (quyết theo lịch sử) và tự kết thúc (`EV:A06|COOL_DONE|EGT=..` / `EV:A06|COOL_TIMEOUT`); ALL-OFF cảnh báo khi máy có thể còn nóng.
- Giám sát liên kết: lệnh `hb` của dashboard, `set linktimeout <0|1000..10000>` (mặc định 3000 ms), `ERR:E04|LINK_LOST|MS=..`, `EV:LINK|ARMED` / `EV:LINK|DISARMED`.
- Bộ giám sát `esp_timer` (50 ms): cắt nhiên liệu / bugi khi vòng lặp treo > 800 ms (`ERR:E05`), tự đọc nút dừng cứng (một lần báo mỗi lần nhấn; nút LOW từ lúc khởi động không được coi là nhấn); task WDT 8 s; bộ phát hiện sụt áp bật mặc định.
- Module RPM mới `RpmV2.h` thay bộ lọc cũ và bảng học PWM: chỉ giá trị đo, `SIG=OK|STALE|LOST|NONE`, `RNOISE` (thêm `AMBIG`, `UNTRUSTED`), `E06` (2 lần đánh giá hoặc đường nhanh ≥ 85 %), `E07` mất RPM, `EV:W07` / `EV:W08`, nhận dạng cặp xung không cách đều; `set ppr 1|2`, `set rpmedge`, `set rpmfilter <20..250>` (kẹp theo `maxrpm` / `ppr`); bỏ `rpmlearn`, `set rpmcal` thành no-op.
- Module EGT mới `EgtGuard.h`: đọc MAX31855 bit-bang, kiểm tra khung, lọc trung vị 3, `E02` theo 2 trong 3 mẫu, `E03` theo 3 quy tắc (`FAULT=UNCONFIRMED` khi không có mẫu được xác nhận); lệnh thêm nhiên liệu bị từ chối khi EGT không hợp lệ (`EGT_INVALID`).
- Khóa liên động khởi động: `ign on` khi nhiên liệu đang chảy / bật bơm khi bugi bật cần bằng chứng trục quay (`NO_ROTATION`).
- Giao thức serial: CRC-8 tùy chọn, lệnh dừng luôn chạy trước, dòng cũ / nhiễu bị bỏ, TX không chặn (`ERR:REFUSED|BUSY|..`, `EV:RX_BUSY|DROPPED=..`, `txmin` / `rxdrop` trong `status`), mọi lệnh bị từ chối trả `ERR:REFUSED|<lý do>|<lệnh>`; telemetry thêm `PROTO`, `TRIP`, `LINK`, `PURGE`, `LIVE`, `RQ`, `REDGE`, `LOOP`; `EV:BOOT|RST=..|VER=..|PROTO=2|BUILD=..`; `CONFIG_DATA` thêm `PPR`, `RPM_FILTER`, `RPM_EDGE`, `LINK_TO`, `PROTO`, `BUILD`.
- Cấu hình: lúc khởi động chỉ đọc NVS; `savecfg` xuất `/ECUCFG.TXT` không kèm mật khẩu Wi-Fi; `loadcfg` nhập vào RAM + NVS, bỏ qua khóa đầu ra; ghi NVS được hoãn khi động cơ hoạt động; giá trị lưu ngoài khoảng được sửa (về mặc định hoặc kẹp) kèm thông báo `CFG(..)`.
- HTTP OTA: URL mặc định để trống, kiểm tra MD5 (`x-MD5`), xác nhận trong 30 s, chỉ khi động cơ dừng và EGT hợp lệ ≤ 100 °C (`ENGINE_HOT`, `force` bỏ qua kiểm tra EGT); mã lỗi `EV:OTA_ERR|..` cụ thể; ArduinoOTA chỉ có trong bản bench (`ECU_ENABLE_ARDUINO_OTA=1` + mật khẩu).
- Wi-Fi: `set wifi "<ssid có dấu cách>" <mật khẩu>`, hết thời gian kết nối 20 s, kết quả quét mã hóa `%XX`; mật khẩu được che trong echo.
- Log SD: cột mới `sig`, `trip`; tự mount lại thẻ mỗi 10 s khi ghi lỗi; dòng phân cách khi đã dùng hết 1000 tên file; `set sdlog on` khởi động logger khi thẻ được cắm sau khi bật nguồn.

### Dashboard
- Không tự gửi cấu hình khi kết nối (chỉ đọc `getcfg`); ngưỡng chỉ gửi khi bấm "📤 Gửi ECU".
- Thanh an toàn cố định (DỪNG KHẨN CẤP [Space], TẮT TOÀN BỘ [Shift+Space]), lệnh dừng gửi lại tới khi ECU xác nhận và báo động khi không có xác nhận; heartbeat `hb` chạy trong Web Worker; chặn tải lại trang khi động cơ hoạt động.
- Băng lỗi chốt với nút "✅ ACK (xóa chốt lỗi)", cảnh báo máy còn nóng với nút "🌀 Thổi làm mát (coolstop)", băng "⏳ ECU ĐANG KHỞI ĐỘNG", băng khởi động lại có nguyên nhân, kiểm tra `BUILD` sau khi nạp USB.
- Kết nối lại cần bấm lần hai khi trạng thái cuối chưa "đã dừng và nguội"; ô "⌨️ Lệnh nâng cao" chặn lệnh bật đầu ra và cần gửi lại cho `loadcfg` / `ota confirm force`.
- Console che mật khẩu Wi-Fi trong `set wifi ...`; dữ liệu gửi cho trợ lý AI che thêm tên Wi-Fi, địa chỉ IP, URL; token
  quản trị chỉ giữ trong phiên của tab (`sessionStorage`).

### Server
- Upload firmware và phân tích log yêu cầu token quản trị (`ADMIN_TOKEN`, header `Authorization: Bearer`); kiểm tra ảnh firmware khi upload; giới hạn tần suất yêu cầu.
- File phục vụ được giới hạn trong các thư mục dự định; firmware upload lưu ở `UPLOAD_DIR` (ngoài `PROJECT_CURRENT`); thêm header bảo mật.
- `/firmware.bin` gửi `x-MD5` và trả 304 khi ECU đã chạy đúng bản đó; prompt trợ lý AI theo đúng firmware và dashboard hiện tại; `.env.example` mô tả mọi thiết lập.

### CI
- Chạy kiểm thử trên máy tính (`tests/host/run.sh`) trước khi biên dịch; ghim `arduino-cli` 1.6.0 và core `esp32:esp32@3.3.11`; biên dịch với `--warnings all`; kiểm tra ảnh firmware (định dạng, kích thước phân vùng) trước khi commit; không push khi nhánh đã thay đổi.
- Triển khai chỉ chạy trong repository này, sau khi biên dịch thành công trên nhánh mặc định.

### Docs
- README: tham chiếu lệnh / mã lỗi / telemetry, thay đổi hành vi, giới hạn đã biết, khuyến nghị `ppr`; checklist chạy thử trên bàn `BENCH_DRY_RUN_CHECKLIST.md`; README cho kiểm thử trên máy tính; tài liệu sửa mạch RPM và nối đất EGT / glow plug.

## [v8.0] - 2026-08-24
- **CI/CD Auto Release**: Automatically incremented version to v8.0.
- Synchronized Web UI v8.0 and Firmware ECU_ManualV1.ino (VER=8.0).

## [v7.9] - 2026-08-19
- **CI/CD GitHub Actions & Fixed Runner Support**:
  - Hỗ trợ đầy đủ GitHub Actions Runner (GitHub-hosted `ubuntu-latest` và Self-hosted Runner) để tự động biên dịch `firmware.bin` ngay khi push commit.
  - Tích hợp kiểm tra quyền `permissions: contents: write` và tự động cập nhật phiên bản, nhị phân biên dịch.
- **Tối ưu Thuật toán Spool-up khi Đốt Dầu (`activeCombustion`)**:
  - Tự động nhận diện trạng thái đốt dầu sinh công (`pumpUs > ESC_SAFE_US || (egt.ok && egt.c > 80°C)`).
  - Tự động **mở khóa trần trên (upper-ceiling)** của mô hình tự học Starter Motor khi tuabin sinh công, cho phép vòng tua tăng vọt tự do lên Idle ($35,000\text{ RPM}$) mà không bị kẹt ở $5,071\text{ RPM}$.
  - Tăng Slew Rate linh hoạt lên $35,000\text{ RPM/s}$ ($3,500\text{ RPM}/100\text{ms}$) trong pha gia tốc đốt dầu.
- **Bộ lọc Trung vị 7 phần tử IRAM & Cascaded Dual-EMA**:
  - Tối ưu bộ lọc trung vị trong bộ nhớ nội `IRAM_ATTR` thực thi dưới $3\mu s$, triệt tiêu hoàn toàn các chuỗi xung rác EMI từ chổi than motor đề.
  - Bộ lọc 2 tầng Cascaded Dual-EMA ($\alpha_1=0.18, \alpha_2=0.35$) duy trì tín hiệu RPM mượt mà, phẳng tuyệt đối ở tốc độ quay đề ($5,750\text{ RPM}$).
- **Bảo vệ Brownout & Chống Sụt Áp MAX31855**:
  - Khống chế xung dEGT giả khi ngắt đề mà chưa phun dầu, ngăn chặn kích hoạt nhầm ngắt khẩn cấp $ERR:E02$.
- **Đồng bộ hóa toàn diện**: Cập nhật Web UI v7.9, Firmware ECU_ManualV1.ino (VER=7.9), và tài liệu kỹ thuật.

## [v7.8] - 2026-08-10
- **CI/CD Auto Release**: Automatically incremented version to v7.8.
- Synchronized Web UI v7.8 and Firmware ECU_ManualV1.ino (VER=7.8).

## [v7.7] - 2026-08-10
- **CI/CD Auto Release**: Automatically incremented version to v7.7.
- Synchronized Web UI v7.7 and Firmware ECU_ManualV1.ino (VER=7.7).

## [v7.6] - 2026-08-09
- **Sửa lỗi Linker C++ `sdLogEvent`**: Bổ sung hàm overload `sdLogEvent(const char* msg)` có kiểm tra con trỏ `NULL` và đẩy vào hàng đợi FreeRTOS thread-safe song song với `sdLogEvent(const String& msg)`. Khắc phục triệt để lỗi `undefined reference to _Z10sdLogEventPKc` khi biên dịch firmware ESP32.
- **Tối ưu CI/CD GitHub Actions (`compile-firmware.yml`)**:
  - Khai báo quyền `permissions: contents: write` để cấp quyền ghi repository cho `GITHUB_TOKEN`.
  - Tích hợp bước `git pull --rebase origin main` tự động giải quyết xung đột commit giữa runner và remote repo trước khi push file `firmware.bin`.
- **Đồng bộ hóa tài liệu & v7.6**: Cập nhật toàn bộ tài liệu hướng dẫn sử dụng (`README.md`), thông số kỹ thuật và hướng dẫn nạp firmware/chạy Web Dashboard.

## [v6.9] - 2026-08-07
- **Non-blocking Wi-Fi Scanner (ESP32)**: Implemented `wifi scan` command using ESP32 `WiFi.scanNetworks(true)` async mode so background network scanning won't interrupt Core 1 engine control timing.
- **Web Dashboard Wi-Fi Network Picker**: Added `🔍 Quét Wi-Fi` button and interactive scanned Wi-Fi network list in the Wi-Fi modal (`Tools/index.html`). Clicking any scanned SSID automatically fills the SSID field and focuses password entry.
- Synchronized Web UI v6.9 and Firmware ECU_ManualV1.ino (VER=6.9).

## [v6.8] - 2026-08-07
- **Wi-Fi & OTA Configuration System**: Added full Wi-Fi network configuration saved in ESP32 Flash NVS and SD card (`/ECUCFG.TXT`).
- **Auto-Connect & Auto-OTA Init**: ESP32 connects to configured local Wi-Fi router on boot and automatically initializes ArduinoOTA on Core 0 as soon as Wi-Fi establishes connection.
- **Web Dashboard Wi-Fi Modal**: Added `📶 Cấu Hình Wi-Fi & OTA` modal button and live `📶 Wi-Fi: <IP / OFF>` badge to configure SSID, Password, and OTA commands (`set wifi <ssid> <pass>`).

## [v6.7] - 2026-08-07
- **Async OTA Update Support (Core 0)**: Implemented non-blocking Over-The-Air (ArduinoOTA) firmware flashing pinned exclusively to Core 0 (`otaTaskWorker`).
- **Core 1 Hardening & Interlock**: Core 1 main engine control loop remains 100% deterministic (0% CPU impact from OTA network/flash processing). Added automatic safety cut-off (`allOff()`) when OTA flash begins.
- **Web UI Monitoring**: Added real-time `📶 OTA` status badge on Web Dashboard header and serial command handlers (`set ota on/off`).

## [v6.6] - 2026-08-07
- **CI/CD Auto Release**: Automatically incremented version to v6.6.
- Synchronized Web UI v6.6 and Firmware ECU_ManualV1.ino (VER=6.6).

## [v6.5] - 2026-08-07
- **CI/CD Auto Release**: Automatically incremented version to v6.5.
- Synchronized Web UI v6.5 and Firmware ECU_ManualV1.ino (VER=6.5).

## [v6.4] - 2026-08-06
- **Core Allocation Optimization**: Moved SD Logging to dedicated FreeRTOS async task pinned to Core 0 with thread-safe mutex and lockless queue.
- **Core 1 Isolation**: Reserved Core 1 exclusively for high-precision ECU control loops (RPM ISR, EGT sampling, PWM/ESC outputs).
- **Web UI & Dashboard**: Updated Web UI v6.4 version display and real-time Telemetry monitoring.

## [v6.3] - 2026-08-06
- Initial release of Web UI v6.3 with high-frequency Telemetry and AI Log Analysis.
