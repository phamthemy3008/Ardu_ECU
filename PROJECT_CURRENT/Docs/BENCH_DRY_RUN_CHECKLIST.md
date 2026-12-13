# Checklist chạy thử trên bàn (không nhiên liệu) — ECU Manual V1 v8.0

> [!WARNING]
> **Chưa có thay đổi nào của firmware này (cũng như dashboard và server đi kèm) được chạy trên động cơ thật hoặc trên
> board ECU thật.** Mọi kiểm tra trước đây chỉ là mô phỏng trên máy tính. Checklist này là bước đầu tiên trên phần cứng:
> làm hết, **không có nhiên liệu trong toàn bộ checklist**, trước lần chạy có nhiên liệu đầu tiên. Bước đánh dấu ⛔ không
> đạt = không chạy có nhiên liệu cho tới khi sửa xong và làm lại bước đó.

Tham chiếu lệnh, mã lỗi và telemetry: [../README.md](../README.md). Phần cứng: [RPM_FRONTEND_REWORK.md](RPM_FRONTEND_REWORK.md),
[EGT_GLOWPLUG_GROUNDING.md](EGT_GLOWPLUG_GROUNDING.md).

## 0. Cách ghi

- Mỗi bước có **Thao tác**, **Mong đợi** (dòng serial nguyên văn trong console của dashboard / terminal, hoặc dấu hiệu trên
  dashboard) và ô kết quả `☐ Đạt ☐ Không đạt`. `<...>` là giá trị thay đổi. Ghi lại giá trị thật đọc được vào ô ghi chú.
- Ghi một lần cho cả buổi: ngày ______ · PC / hệ điều hành / trình duyệt ______ · `BUILD=` ______ · `ppr` ____ ·
  `rpmfilter` (hiệu lực, `RPM_FILTER=`) ____ · `rpmedge` ____ · `maxrpm` ____ · `linktimeout` ____ · thẻ SD có / không.
- Lệnh gõ tay: ô **"⌨️ Lệnh nâng cao"** của dashboard (chỉ khi động cơ dừng; ô này không gửi lệnh bật bơm / van / bugi /
  đề — dùng nút của dashboard cho các lệnh đó). Nếu dùng terminal serial riêng (115200 baud, xuống dòng `\n`) thì phải
  ngắt dashboard trước: không mở hai chương trình trên cùng một cổng COM.

## 1. Điều kiện trước (làm xong mới bắt đầu)

| # | Điều kiện | Kết quả |
|---|---|---|
| P1 | **Không nhiên liệu**: ống hút ra khỏi bình (hoặc bình tháo), đường dầu khô. Rút dây motor bơm khỏi ESC bơm (ESC vẫn nhận tín hiệu, `PUMP=` vẫn hiện trong telemetry, bơm không quay). | ☐ Đạt ☐ Không đạt |
| P2 | Glow plug: rút pin glow, hoặc thay glow bằng tải giả (đèn) để thấy đầu ra bugi. | ☐ Đạt ☐ Không đạt |
| P3 | Động cơ trên giá, cửa hút có lưới và sạch vật lạ, không ai đứng trước cửa hút. **Nhiều bước làm starter quay** (thổi làm mát 1300 µs). Bước nào không cần starter quay có thể rút pin ESC đề và chỉ đọc `START=` trong telemetry. Giữ mỗi lần quay ngắn (ổ đỡ khô). | ☐ Đạt ☐ Không đạt |
| P4 | ESP32 có nguồn riêng (không chỉ cấp qua USB) — cần cho bước rút cáp USB. | ☐ Đạt ☐ Không đạt |
| P5 | Mạch cảm biến RPM đã sửa theo [RPM_FRONTEND_REWORK.md](RPM_FRONTEND_REWORK.md) (khuếch đại + comparator có trễ, các bước M0–M4) và nghiệm thu A1–A4 đạt. Chưa đạt: bước 11 chỉ để ghi số liệu, **không** tin vào bảo vệ E06 / E07. | ☐ Đạt ☐ Không đạt |
| P6 | Nối đất cặp nhiệt / glow theo [EGT_GLOWPLUG_GROUNDING.md](EGT_GLOWPLUG_GROUNDING.md): đo **T1** (loại mối nối), **T2** (thân động cơ – GND ECU; mọi nguồn tắt, **đo V DC trước (≈ 0 V) rồi mới đo Ω**), **T3** (glow thật, động cơ nguội, không nhiên liệu). Thêm **T1b**: đầu dò đã lắp, đo Ω từ vỏ đầu dò tới thân động cơ; ghi lại kết quả (hở mạch = vỏ đầu dò không tiếp xúc DC với thân máy, khi đó T1 / T2 không phát hiện được đường DC qua thân máy) và đo lại T1b sau mỗi lần tháo lắp đầu dò. T1 ____ · T1b ____ · T2 ____ V / ____ Ω · T3 ____ | ☐ Đạt ☐ Không đạt |
| P7 | Chống reset khi mở cổng serial: tụ ở chân EN của board, **hoặc** khi chạy máy dùng bộ chuyển USB-UART riêng chỉ nối TX / RX / GND (cổng USB của board chỉ để nạp). Kết quả xác nhận ở bước 3. | ☐ Đạt ☐ Không đạt |
| P8 | Nút dừng cứng: lọc RC ở đầu vào nút (GPIO22), dây nút ngắn, xoắn hoặc có vỏ chống nhiễu. | ☐ Đạt ☐ Không đạt |
| P9 | Thẻ SD cắm **trước** khi bật nguồn ECU (thẻ cắm sau chỉ được dùng sau `set sdlog on`). | ☐ Đạt ☐ Không đạt |
| P10 | ESC: đã hiệu chuẩn hành trình ga từ trước. **Không bao giờ** gửi `esccal start` khi ESC đã có điện và đã arm (2000 µs = ga tối đa ở cả bơm và đề); nếu cần hiệu chuẩn lại: pin ESC rút trước, tháo khớp đề, motor bơm rút khỏi ESC bơm. | ☐ Đạt ☐ Không đạt |
| P11 | Có máy đo vòng tua độc lập (quang / laser) cho bước 11. | ☐ Đạt ☐ Không đạt |

## 2. Các bước

### Bước 1 — Nạp firmware, `EV:BOOT`, khớp `BUILD`  ⛔
- **Thao tác**: nạp `firmware.bin` bằng nút **"⚡ Nạp & Tải Firmware"** của dashboard (hoặc Arduino IDE), rồi
  **"🔌 Kết Nối USB COM"**.
- **Mong đợi**:
  - dòng khởi động, theo thứ tự (các dòng `NVS: ...` / `SD LOG: ...` / `WIFI: ...` có thể xen giữa):
    `ECU Manual V1 booted (Serial-only, fully manual) - VERSION 8.0` → `Boot EGT=<°C>C | dEGT=<...>` →
    `EV:BOOT|RST=<POWERON|EXT>|VER=8.0|PROTO=2|BUILD=<8 hex>`;
  - nạp từ dashboard: console `✔ ECU đã khởi động bản vừa nạp (BUILD <8 hex>).` (nếu thấy `✖ ECU báo BUILD ... KHÁC bản
    vừa nạp ...` → ⛔). Nạp bằng Arduino IDE: `BUILD` phải bằng 8 ký tự đầu MD5 của file `.bin` đã nạp;
  - `getcfg` → `CONFIG_DATA|... | PROTO=2 | BUILD=<cùng 8 hex>`; `status` → `... | TRIP=NONE | LINK=ARMED | PURGE=0 | LIVE=0 | ...`
    (`LINK=ARMED` khi dashboard đang gửi `hb`).
- **Kết quả**: ☐ Đạt ☐ Không đạt · `BUILD=` ________ · `RST=` ______

### Bước 2 — Đầu ra tắt khi khởi động, sau reset và sau sụt áp  ⛔
- **Thao tác**:
  1. Tắt nguồn ECU, theo dõi van / tải giả glow / starter, bật nguồn lại.
  2. `starter 1100` (đề quay chậm), rồi nhấn nút reset (EN) của board.
  3. (Nếu có nguồn chỉnh được) hạ từ từ điện áp cấp cho ESP32 cho tới khi chip reset, rồi nâng lại.
- **Mong đợi**:
  - trong khoảng 4,4 s khởi động: van, glow không bật, starter / bơm không quay (ESC nhận 1000 µs từ đầu và arm bình
    thường); sau khởi động telemetry `PUMP=1000us | START=1000us | IGN=0 | V1=0 | V2=0`, `PURGE=0`;
  - (2): starter dừng ngay khi nhấn reset, không tự quay lại; `EV:BOOT|RST=POWERON|...` (reset qua chân EN báo
    POWERON); dashboard hiện băng khởi động lại (trạng thái cuối trước reset là đề đang quay); nút thổi làm mát trên
    băng chỉ hiện khi EGT sau khởi động > 100 °C hoặc không hợp lệ;
  - (3): đầu ra tắt trong và sau sụt áp; `EV:BOOT|RST=BROWNOUT|...`.
- **Kết quả**: ☐ Đạt ☐ Không đạt · (3) ☐ đã làm ☐ không có nguồn chỉnh

### Bước 3 — Kết nối / kết nối lại không reset ECU (DTR / RTS)  ⛔ — làm trên **từng** PC / hệ điều hành / trình duyệt
- Dấu hiệu reset: dòng `ECU Manual V1 booted ...` / `EV:BOOT|...` sau khi kết nối, băng
  `⏳ ECU ĐANG KHỞI ĐỘNG (khoảng 5 s)...` trên dashboard, LED GPIO2 tắt khoảng 4,4 s thay vì nháy đều 1 Hz (LED hoặc
  máy hiện sóng ở chân EN cho thấy xung reset trực tiếp).
- **Thao tác A (đề đứng yên)**: lần kết nối đầu; **"❌ Ngắt Kết Nối"** rồi kết nối lại; rút cáp USB, cắm lại, bấm
  **"🔌 Kết nối lại"** trên băng mất kết nối.
- **Thao tác B (đề quay)**: `set linktimeout 10000` (→ `linkTimeoutMs=10000`), `starter 1100`; ngắt kết nối (dashboard
  hỏi bấm lần hai) rồi kết nối lại trong vòng 10 s; nếu nút kết nối lại hỏi lần hai
  ("Kết nối lại có thể KHỞI ĐỘNG LẠI ECU ...") thì bấm lần hai. Xong: `starter off`, `set linktimeout 3000`.
- **Mong đợi**: không có dấu hiệu reset nào ở A và B; ở B starter quay liên tục, không có `ERR:E04`, sau khi kết nối lại
  telemetry vẫn `START=1100us`, không có băng đỏ khởi động lại.
- **Không đạt** → ⛔ không chạy có nhiên liệu từ máy / trình duyệt đó cho tới khi bỏ được đường tự reset (P7). Trang
  web đưa RTS / DTR về mức không reset sau khi mở cổng nhưng không kiểm soát được driver lúc mở cổng.
- **Kết quả**: PC/OS/trình duyệt ________ · A ☐ Đạt ☐ Không đạt · B ☐ Đạt ☐ Không đạt

### Bước 4 — Biên độ đầu ra serial
- **Thao tác**: kết nối dashboard, bấm mỗi nút cấu hình một lần (đọc cấu hình, Wi-Fi / OTA, ngưỡng — chỉ đọc, không đổi
  giá trị), rồi gửi `status`.
- **Mong đợi**: dòng `status` kết thúc bằng `| BUILD=<8 hex> | txmin=<n> | rxdrop=<n>`; `rxdrop=0`; không có
  `ERR:REFUSED|BUSY|...` hay `EV:RX_BUSY|DROPPED=...` trong console.
- **Kết quả**: ☐ Đạt ☐ Không đạt · `txmin=` ______ · `rxdrop=` ______

### Bước 5 — Nút dừng cứng (GPIO22)  ⛔
- **Thao tác / Mong đợi**:
  1. Đề đứng yên, máy nguội, EGT hợp lệ: nhấn ngắn nút → `EV:A04` rồi
     `-> [BUTTON]: EMERGENCY STOP (fuel/ign off, purge if hot). Hold 3 s = ALL OFF incl. starter, NO purge.` — đúng **một**
     lần cho mỗi lần nhấn. (Nếu EGT không hợp lệ và trước đó đã bật van / bugi hoặc lần khởi động không phải bật nguồn thì
     thay vì `EV:A04` là `EV:A03|EGT=ERR` và starter thổi 1300 µs — đúng thiết kế.)
  2. Giữ nút ≥ 3 s → thêm `EV:A05` sau khoảng 3 s.
  3. Bấm nút Van 1 trên dashboard (`VALVE1 ON`, `V1=1`), nhấn nút cứng → `V1=0`, một dòng `EV:A0..` + một dòng
     `-> [BUTTON]: ...`. Bấm Van 1 trong lúc vẫn giữ nút, sau hơn 1,5 s kể từ lần cắt trước → van bị cắt lại, thêm một
     lần báo E-STOP (trong 1,5 s đầu ECU trả `ERR:REFUSED|ESTOP_HOLD|valve1 on`; giữ đủ 3 s thì `EV:A05` cũng bắt đầu
     một khoảng giữ 1,5 s mới).
  4. Giữ nút trong lúc bật nguồn / reset ECU và giữ thêm ≥ 5 s sau `EV:BOOT` → **không** có `-> [BUTTON]` và không có
     `EV:A05` (nút LOW từ lúc khởi động bị bỏ qua); nhả ra, nhấn lại → có `-> [BUTTON]: ...`.
  5. (Tùy chọn, máy hiện sóng) van / đầu ra glow tắt trong khoảng 110 ms sau khi nhấn.
- **Quy tắc vận hành**: trước **mỗi** lần khởi động máy, nhấn nút dừng một lần và phải thấy dòng `-> [BUTTON]: ...`.
  Không thấy → kiểm tra nút và dây trước khi chạy.
- **Kết quả**: 1 ☐ 2 ☐ 3 ☐ 4 ☐ 5 ☐ · ☐ Đạt ☐ Không đạt

### Bước 6 — Dừng khẩn cấp từ bàn phím và thanh an toàn, thời gian  ⛔
- **Thao tác / Mong đợi** (máy nguội):
  1. `starter 1100`, rồi nhấn **Space** (con trỏ KHÔNG ở trong ô nhập chữ — ở đó Space chỉ gõ dấu cách) → console
     `TX -> estop (ưu tiên)`, ECU `EV:A03|START=1100`, rồi `✔ ECU đã nhận lệnh estop sau <n> ms (1 lần gửi).`; starter
     vẫn quay (dừng bởi người vận hành khi máy nguội: `PURGE=0`).
  2. **Shift+Space** → `TX -> alloff (ưu tiên)`, `EV:A05`, starter dừng; `✔ ECU đã nhận lệnh alloff sau <n> ms (1 lần gửi).`
  3. Lặp lại 1 và 2 bằng nút **"🛑 DỪNG KHẨN CẤP [Space]"** và **"⚡ TẮT TOÀN BỘ [Shift+Space]"** trên thanh an toàn
     cố định (cuộn trang xuống dưới cùng trước khi bấm).
  4. Nhấn Space trong vòng 2 s sau TẮT TOÀN BỘ → toast "Vừa TẮT TOÀN BỘ < 2 s: gửi lại TẮT TOÀN BỘ (không bật lại đề)."
  5. Ngay sau một lần dừng, bấm nút Van 1 → console `⛔ Bỏ lệnh "valve1 on": đang giữ 1,5 s sau DỪNG KHẨN CẤP.`
- **Kết quả**: thời gian estop ____ ms · alloff ____ ms · ☐ Đạt ☐ Không đạt (không được xuất hiện
  "🚨 KHÔNG NHẬN ĐƯỢC XÁC NHẬN DỪNG KHẨN CẤP")

### Bước 7 — Mất liên kết → `ERR:E04`  ⛔
- **Thao tác**: `linktimeout` = 3000 (`getcfg` → `LINK_TO=3000`), `status` → `LINK=ARMED`. `starter 1100`, rồi **rút
  cáp USB** (ECU vẫn có nguồn riêng). Đếm thời gian starter còn quay. Cắm lại, kết nối.
- **Mong đợi**:
  - starter còn quay khoảng 3 s (thời gian chờ) + khoảng 5 s (thổi tự kết thúc khi EGT hợp lệ < 80 °C trong 5 s) rồi dừng;
  - sau khi kết nối lại: `status` → `TRIP=E04`; dashboard băng lỗi
    "MẤT LIÊN KẾT VỚI DASHBOARD (không nhận heartbeat) — ECU đã dừng khẩn cấp.";
  - trong log SD (bước 17): `EV:A03|START=1100|CAUSE=E04|...`, `ERR:E04|LINK_LOST|MS=<≈3000>`, `EV:LINK|DISARMED`,
    `EV:A06|COOL_DONE|EGT=<°C>`;
  - **"✅ ACK (xóa chốt lỗi)"** (khi `LIVE=0`) → `EV:ACK|E04`, `TRIP=NONE`.
- **Thao tác phụ**: `starter 1100`, nhấn **F5** → toast "Máy đang chạy - không tải lại trang (tải lại / đóng trang thì ECU
  tự dừng E04)." và không có hộp thoại; rồi **đóng tab** → ECU dừng như trên (`TRIP=E04` khi mở lại). `ack`.
- **Kết quả**: thời gian starter còn quay ____ s · ☐ Đạt ☐ Không đạt

### Bước 8 — Bộ giám sát (E05)
- Firmware phát hành **không có lệnh nào** làm treo vòng lặp để thử `ERR:E05|SUPERVISOR|MS=<n>`; E05 chỉ được kiểm tra
  trong mô phỏng (`tests/host/sim`). Trên bàn chỉ ghi lại `LOOP=` lớn nhất thấy trong telemetry suốt buổi (E05 khi vòng
  lặp không chạy quá 800 ms lúc có nhiên liệu / bugi).
- **Kết quả**: `LOOP=` lớn nhất ______ ms · ☐ ghi xong

### Bước 9 — Rút cặp nhiệt: từ chối và hồi phục  ⛔
- **Thao tác / Mong đợi**:
  1. Máy nguội, không nhiên liệu. Rút cặp nhiệt khỏi MAX31855 → trong khoảng 0,6 s telemetry `EGT=ERR(OPEN)`, dashboard
     cảnh báo "LỖI EGT". `status` → `TRIP=NONE` (không có E03 khi nhiên liệu tắt).
  2. Bấm Van 1 → `ERR:REFUSED|EGT_INVALID|valve1 on`. (Tùy chọn) `ota check` → `ERR:REFUSED|EGT_INVALID|ota check`.
  3. Cắm lại → `EGT=<nhiệt độ phòng>C` hợp lệ trong vòng khoảng 0,5 s; Van 1 → `VALVE1 ON`; Van 1 tắt → `VALVE1 OFF`.
  4. Có "nhiên liệu" (khô): Van 1 → `VALVE1 ON`, rồi rút cặp nhiệt → sau ≥ 1 s: `EV:A03|EGT=ERR` rồi
     `ERR:E03|EGT_INVALID|FAULT=OPEN`; `V1=0`, starter thổi 1300 µs (`START=1300us`, `PURGE=1`).
  5. Cắm lại → thổi kết thúc `EV:A06|COOL_DONE|EGT=<°C>` sau khoảng 5 s (không cắm lại: `EV:A06|COOL_TIMEOUT` sau 60 s).
     `ack` khi `LIVE=0` → `EV:ACK|E03`.
- **Kết quả**: 1 ☐ 2 ☐ 3 ☐ 4 ☐ 5 ☐ · ☐ Đạt ☐ Không đạt

### Bước 10 — Lỗi quá nhiệt E02 bằng nguồn nhiệt  ⛔
- **Thao tác**: `set egtmax 300` (→ `egtMaxLimit=300.0`). Van 1 → `VALVE1 ON` (khô). Thổi máy khò vào đầu cặp nhiệt (không
  có nhiên liệu, không có ngọn lửa trần gần đường dầu) cho tới khi EGT > 300 °C, rồi bỏ nguồn nhiệt.
- **Mong đợi**:
  - `EV:A03|EGT=<°C>` rồi `ERR:E02|PEGT=<°C>|EGT=<°C>` (đốt nóng nhanh có thể làm PEGT > `pegtmax` cắt trước — vẫn là
    E02); dashboard "QUÁ NHIỆT: EGT/PEGT vượt ngưỡng — ECU đã cắt nhiên liệu và đánh lửa."; `V1=0`, `START=1300us`,
    `PURGE=1`, `TRIP=E02`;
  - bấm Van 1 khi đang chốt → `ERR:REFUSED|TRIP_LATCHED|valve1 on`;
  - EGT < 80 °C liên tục 5 s → `EV:A06|COOL_DONE|EGT=<°C>`, starter về 1000 µs (hoặc sau 120 s `EV:A06|COOL_TIMEOUT`);
  - **"✅ ACK"** khi `LIVE=0` → `EV:ACK|E02`; gửi `ack` lần nữa → `EV:ACK|NONE`.
- **Xong**: `set egtmax 800` (hoặc giá trị đang dùng) → `egtMaxLimit=800.0`; kiểm `EGT_MAX=` trong `CONFIG_DATA`.
- **Kết quả**: ☐ Đạt ☐ Không đạt

### Bước 11 — Tín hiệu RPM (`SIG`) so với máy đo vòng tua  ⛔ (chỉ có ý nghĩa khi P5 đạt)
- **Chuẩn bị** (động cơ dừng): `set ppr 1` (khuyến nghị; `ppr 2` chỉ khi dao động ký cho thấy hai xung gần bằng nhau, cách
  đều ±15 % mỗi vòng ở nhiều tốc độ), `set rpmedge` / `set rpmfilter` theo mục 9 của [RPM_FRONTEND_REWORK.md](RPM_FRONTEND_REWORK.md),
  rồi `rpmreset` (→ `RPM stats reset.`) và `rpmdetail on` (→ `RPM detail ON.`) — cả hai bị từ chối khi đề đang quay.
- **Thao tác / Mong đợi**:
  1. Đứng yên: `SIG=NONE`, `RNOISE=NO_SIGNAL`, `RPM=0`; không bao giờ `SIG=OK` khi trục đứng yên.
  2. Quay đề 1100 → 1200 → 1300 → 1400 µs, mỗi bước ≥ 10 s: `SIG=OK`, `RNOISE=CLEAN`, `RPM` lệch ≤ ±2 % so với máy đo
     độc lập (tỉ số firmware / máy đo = 1,00 ± 0,02; ≈ 2 hoặc ≈ 0,5 → sai `ppr` hoặc cảm biến), không có `EV:W08|...`.
     Ở tốc độ dưới khoảng 1 000 RPM (`ppr 1`) `SIG` có thể chưa `OK` dù tín hiệu sạch — ghi lại, không tính là lỗi.
     `RNOISE=AMBIG` / `NOISY` / `UNTRUSTED` lúc quay đề = sửa mạch cảm biến trước (bảo vệ quá tốc khi đó hoặc quá thận
     trọng hoặc mù).
  3. Tắt đề: `RPM` giảm đều theo máy đo tới khoảng 350–500 RPM rồi `SIG` chuyển `OK` → `NONE` (có thể không thấy `STALE`).
  4. Đề quay 1200 µs, **rút giắc cảm biến RPM**: `SIG` → `STALE` (ngắn) → `NONE` hoặc `LOST`, `RPM=0`; không bao giờ
     `SIG=OK` khi cảm biến đã rút (có `OK` = nhiễu đang tạo xung giả: ⛔). Ghi `REDGE=`. Tắt đề, cắm lại.
  5. `rpmdetail off` → `RPM detail OFF.`
  6. (Tùy chọn, chỉ khi tốc độ đề ổn định > 5 000 RPM theo máy đo) thử E06 khô: `set maxrpm 5000`, Van 1 (khô), quay
     đề → `EV:A03|START=<µs>` rồi `ERR:E06|RPM=<n>|LIMIT=5000`; tắt đề / chờ thổi kết thúc, `ack`, đặt lại `set maxrpm`
     về giá trị đang dùng.
- **Kết quả**: RPM / máy đo ở 1100 ____ / ____ · 1200 ____ / ____ · 1300 ____ / ____ · 1400 ____ / ____ · `RQ=` ____ ·
  ☐ Đạt ☐ Không đạt

### Bước 12 — Thổi làm mát khi nóng / nguội  ⛔
- **Thao tác / Mong đợi**:
  1. Nguội (EGT hợp lệ < 80 °C), đề tắt: `estop` → `EV:A04`, không có gì bật.
  2. Nguội, `starter 1100`: `estop` → `EV:A03|START=1100`, đề vẫn quay, `PURGE=0` (không tự tắt) → `starter off`.
  3. Nóng (khò cặp nhiệt > 80 °C, không nhiên liệu), đề tắt: `estop` → `EV:A03|EGT=<°C>`, đề 1300 µs, `PURGE=1`; bỏ nguồn
     nhiệt → `EV:A06|COOL_DONE|EGT=<°C>` sau khi EGT < 80 °C liên tục 5 s, đề về 1000 µs.
  4. Nóng, `starter 1100`: `estop` → `EV:A03|START=1300` (đề được nâng lên 1300 µs).
  5. Nóng: `alloff` → `EV:A05` và
     `-> WARNING: engine may be hot (EGT=<°C>) and nothing is cooling it - send estop to start the cooling purge.`;
     dashboard "🌡️ Máy còn nóng, chưa thổi nguội — ..." với nút **"🌀 Thổi làm mát (coolstop)"** → bấm → `EV:A03|EGT=<°C>`.
     **Quy tắc**: sau TẮT TOÀN BỘ / giữ nút 3 s / `stop` khi máy nóng, luôn dùng nút thổi làm mát đó.
  6. EGT không hợp lệ sau khi đã bật van từ lúc khởi động (rút cặp nhiệt): `estop` → `EV:A03|EGT=ERR`, đề 1300 µs; kết
     thúc `EV:A06|COOL_TIMEOUT` sau 60 s (hoặc `starter off` để tiếp quản).
- **Kết quả**: 1 ☐ 2 ☐ 3 ☐ 4 ☐ 5 ☐ 6 ☐ · ☐ Đạt ☐ Không đạt

### Bước 13 — Chốt lỗi + ACK
- **Thao tác / Mong đợi** (sau bước 7, 9 hoặc 10, khi `TRIP=E0n`):
  - Van 1 / bugi / tăng bơm → `ERR:REFUSED|TRIP_LATCHED|<lệnh>`; `starter <µs>` vẫn được (khí làm mát).
  - Khi `LIVE=1` (ví dụ đang thổi): nút ACK bị khóa (xám), di chuột lên nút thấy "Đợi thổi làm mát xong (PURGE=1) rồi
    mới xác nhận lỗi" hoặc "Chỉ ACK được khi động cơ đã dừng hẳn (LIVE=0)". (Lệnh `ack` gõ tay chỉ bị ECU từ chối
    `ERR:REFUSED|ENGINE_LIVE|ack` khi nhiên liệu còn bật.)
  - `LIVE=0`: ACK → `EV:ACK|E0n`, `TRIP=NONE`, lệnh bật lại được.
- **Kết quả**: ☐ Đạt ☐ Không đạt

### Bước 14 — Từ chối `NO_ROTATION` / `EGT_INVALID` / `ESTOP_HOLD`  ⛔
- **Thao tác / Mong đợi** (đề tắt, `SIG=NONE`, dùng nút dashboard):
  1. Van 1 → `VALVE1 ON`; bơm 1100 µs → `PUMP=1100` (motor bơm đã rút, P1); bugi → `ERR:REFUSED|NO_ROTATION|ign on`.
     Tắt bơm → `EV:A01`.
  2. Bugi → `IGN ON`; Van 1 → `VALVE1 ON`; bơm 1100 µs → `ERR:REFUSED|NO_ROTATION|pump`. Tắt bugi, Van 1.
  3. `EGT_INVALID`: bước 9.2.
  4. `ESTOP_HOLD`: nhấn nút dừng cứng rồi trong vòng 1,5 s bấm Van 1 trên dashboard → `ERR:REFUSED|ESTOP_HOLD|valve1 on`
     (hoặc với terminal serial riêng: dán hai dòng `estop` và `valve1 on` cùng lúc → `EV:A04` rồi
     `ERR:REFUSED|ESTOP_HOLD|valve1 on`).
- Lưu ý: `ign on` / bơm gửi chỉ vài ms sau `starter` có thể bị `NO_ROTATION` (liên động đọc đầu ra đề đã ramp) — chờ đề
  quay rồi gửi lại.
- **Kết quả**: 1 ☐ 2 ☐ 4 ☐ · ☐ Đạt ☐ Không đạt

### Bước 15 — Lưu / nạp cấu hình
- **Thao tác / Mong đợi**:
  1. `set pegtmax 700` → `pegtLimit=700.0`; **"💾 Lưu SD Card"** (`savecfg`) → `NVS: Saved safety & setup config to ESP32 Flash NVS.`
     và `SAVECFG: OK -> /ECUCFG.TXT`.
  2. `set pegtmax 740` → `pegtLimit=740.0`; **"📂 Tải Config SD"** (`loadcfg`, xác nhận lần hai) → `LOADCFG: applied <n> keys.`,
     `Config reloaded.`; `getcfg` → `PEGT_MAX=700.0`.
  3. Reset ECU → `NVS: Config loaded from ESP32 Flash NVS.`, `PEGT_MAX=700.0` vẫn còn.
  4. Đọc `/ECUCFG.TXT` trên PC: có `wifissid=`, **không** có dòng mật khẩu Wi-Fi.
  5. Đề quay 1100 µs (`LIVE=1`): nút **"📂 Tải Config SD"** bị khóa (xám) và ô "⌨️ Lệnh nâng cao" báo
     `Động cơ đang hoạt động (LIVE=1) — khóa.` — dashboard không gửi `loadcfg`. Tắt đề. (Chỉ với terminal serial riêng:
     `starter 1100`, `loadcfg` → `ERR:REFUSED|ENGINE_LIVE|loadcfg`, `starter off`.)
  6. Đặt lại `set pegtmax 740` (hoặc giá trị đang dùng) và `savecfg`.
- **Kết quả**: ☐ Đạt ☐ Không đạt

### Bước 16 — Cập nhật OTA khi động cơ tắt
- **Chuẩn bị**: bản firmware trên server đã được nạp và thử qua USB trước (OTA **không có rollback**). Đường dẫn firmware
  phải tải được không cần đăng nhập, không chuyển hướng, và gửi `x-MD5` (đường dẫn `/firmware.bin` của `server.js` làm
  đúng như vậy); server đứng sau proxy có đăng nhập thì đường dẫn đó phải được miễn đăng nhập.
- **Thao tác / Mong đợi**:
  1. Hộp Wi-Fi hoặc `set wifi <ssid> <mật khẩu>` → console echo che mật khẩu thành `****`; ECU
     `WIFI: Connecting to '<ssid>'...` rồi `WIFI: Connected! Local IP: <ip>` (không vào được sau 20 s: `WIFI: connect timeout`).
  2. `set ota url https://<server>/firmware.bin` → `HTTP OTA: Host URL set to -> <url>`.
  3. Đề quay (`LIVE=1`): nút **"🔎 Kiểm Tra Bản Mới"** bị khóa (xám), dashboard không gửi `ota check` (terminal serial
     riêng: `ota check` → `ERR:REFUSED|ENGINE_LIVE|ota check`). Đề tắt, cặp nhiệt khò > 100 °C: **"🔎 Kiểm Tra Bản Mới"** →
     `ERR:REFUSED|ENGINE_HOT|ota check`.
  4. Dừng, nguội: **"🔎 Kiểm Tra Bản Mới"** → `HTTP OTA: Manual check requested by user...`, `HTTP OTA: checking <url>`,
     rồi `EV:OTA_NO_NEW_VER` (đúng bản đang chạy) hoặc `EV:OTA_NEW_VER` (LED nháy nhanh, `OTA=PENDING_<n>S`).
  5. Có bản mới: **"✅ Cập Nhật Firmware Ngay"** trong 30 s → `HTTP OTA: User CONFIRMED! Starting update...`,
     `HTTP OTA: SUCCESS - new firmware written and verified (MD5 <md5>). Rebooting...`, rồi `EV:BOOT|RST=SW|VER=8.0|PROTO=2|BUILD=<mới>`;
     dashboard băng khởi động lại ghi "Nguyên nhân: khởi động lại theo yêu cầu (...)". Hoặc `ota cancel` →
     `HTTP OTA: CANCELED by user.` và `EV:OTA_CANCELED`.
  6. `EV:OTA_NEW_VER|UNVERIFIED` hoặc `EV:OTA_ERR|<lý do>`: không cập nhật; sửa server / URL trước.
- **Kết quả**: ☐ Đạt ☐ Không đạt ☐ Không làm (không dùng OTA)

### Bước 17 — Log SD và cột mới
- **Thao tác / Mong đợi**:
  1. Lúc khởi động: `SD LOG: OK (Async Core 0) file=/ECU<nnn>.CSV`; telemetry `SD=OK`; `sdstatus` →
     `state=OK | logging=ON | file=/ECU<nnn>.CSV | SD=OK`.
  2. `sdtest` → `SD test mark logged.`
  3. Cuối buổi, đọc file trên PC: dòng đầu `ms,type,egtC,dEgtCps,rpm,fRpm,rRpm,pumpUs,starterUs,ign,valve1,valve2,event,sig,trip`;
     hàng `DATA` mỗi 500 ms có cột `sig` (`OK` / `STALE` / `LOST` / `NONE`) và `trip` (`NONE` / `E0n`); hàng `EVENT` cho các
     bước trên (`ERR:E0n|...`, `EV:A03|...|CAUSE=...`, `REFUSED <lý do> <lệnh>`, `SD_TEST_MARK`).
  4. (Tùy chọn) rút thẻ khi đang ghi → `SD LOG: card write failed - logging paused, re-mount tried every 10 s.`; cắm lại →
     `SD LOG: card back - logging resumed in <file> (dropped rows: <n>).`
- **Kết quả**: ☐ Đạt ☐ Không đạt

## 3. Kết luận buổi thử

| Mục | Kết quả |
|---|---|
| Mọi điều kiện P1–P11 | ☐ Đạt ☐ Không đạt |
| Mọi bước ⛔ (1, 2, 3, 5, 6, 7, 9, 10, 11, 12, 14) | ☐ Đạt ☐ Không đạt |
| Các bước còn lại (4, 8, 13, 15, 16, 17) | ☐ Đạt ☐ Không đạt |
| Người thử / ngày | ________ |

Chỉ khi mọi bước ⛔ đạt trên đúng phần cứng, đúng `BUILD` và đúng PC / trình duyệt sẽ dùng khi chạy máy, mới chuyển sang
lần chạy có nhiên liệu đầu tiên. Đổi firmware, PC / trình duyệt, cảm biến hay dây nối → làm lại các bước liên quan.
