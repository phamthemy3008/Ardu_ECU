# Nối đất cặp nhiệt EGT, glow plug một cực và MAX31855

Ngày: 2026-12-06. Ký hiệu linh kiện theo netlist `PROJECT_CURRENT/Hardware/ECU_JET_20260723.net` (sơ đồ V2 2026-12-04
giống hệt ở phần này).
Quy ước: **[ĐO]** số đo/log thực tế, **[TÍNH]** tính toán, **[CHƯA BIẾT]** chưa xác nhận.

## 1. Phần cứng hiện có

| Khối | Linh kiện / nối | Ghi chú |
|---|---|---|
| Đầu dò | cặp nhiệt loại K, 2 dây (T+, T−) vào module MAX31855 | chủ dự án cho là loại **mối nối nối vỏ** (grounded junction) — xác nhận bằng phép đo T1 |
| Module | U6 MAX31855 trên board nhiệt độ; C9 10 µF + C10 100 nF trên nguồn 3V3 | có tụ 10 nF giữa T+/T− trên module hay không: **[CHƯA BIẾT]** |
| Cáp | TMP_PIN_OUT1 ↔ TMP_PIN_IN1 (XH-6): 1 = 3V3, 2 = GND, 3 = DO, 4 = CS, 5 = CLK, 6 = SHIELD/NC | chân 6 không nối ở cả hai đầu |
| Phía ECU | CLK: GPIO18 → R11 100 Ω; CS: GPIO5 → R12 100 Ω, R14 10 kΩ kéo lên 3V3; DO: R13 100 Ω → GPIO19 | DO không có điện trở kéo |
| Glow plug | một cực; dòng về qua **thân động cơ** | được đóng/cắt bởi module relay 5 V |
| Relay glow | IGN_CTRL: 1 = GND, 2 = 5V, 3 = tín hiệu ← R26 220 Ω ← GPIO32; R28 10 kΩ kéo xuống | cuộn relay lấy nguồn từ ECU; chỉ TIẾP ĐIỂM relay nằm trong mạch glow |
| Pin glow | **[CHƯA BIẾT]**: chung cực âm với ESC/ECU hay pin riêng | quyết định toàn bộ mục 2 |

## 2. Vì sao phải quan tâm

- MAX31855 tự nối chân T− vào GND bên trong chip khi đo; datasheet ghi "T−: không nối GND". Với đầu dò grounded junction,
  mối nối nóng = vỏ đầu dò = **thân động cơ**, nên thân động cơ đã nối về GND của ECU qua dây T−.
- Nếu thân động cơ có **thêm một đường DC nữa** về GND ECU/ESC (ví dụ âm pin glow chung với âm pin ESC/ECU, giá đỡ kim loại
  nối âm pin, dây shield nối vào vỏ đầu dò, que mát máy hiện sóng kẹp vào thân máy, board cảm biến RPM bắt vào thân máy
  bằng vít/giá kim loại (GND board = GND ECU qua cáp)):
  - MAX31855 báo lỗi `SHORT_GND` liên tục → EGT không hợp lệ; hoặc
  - dòng chạy qua chân T− tạo sai số: 1 mV ≈ 24 °C với cặp nhiệt K [TÍNH]. Dòng glow vài ampe qua thân máy đủ gây sai
    số hàng trăm độ hoặc tràn thang.
- Log SD hiện có [ĐO]: 71 log của firmware mới hơn — 45 395 dòng DATA, 50 dòng EGT không hợp lệ (≈ 99,9 % hợp lệ), 0 dòng
  lỗi khi bơm chạy; phần lớn số dòng lỗi (44 dòng EGT trống) thuộc **một** đợt duy nhất (ECU222): một lần quay nguội
  chỉ có starter (starter 1260 µs, glow TẮT, bơm tắt, van đóng), kéo dài ~28 s với tổng thời gian lỗi ~21 s. 200 log cũ
  hơn có 66 dòng lỗi, trong đó 4 dòng lẻ khi bơm đang chạy (ECU045, ECU046 × 2, ECU048). Tương quan "starter gây lỗi EGT"
  không có ý nghĩa thống kê; nguyên nhân đợt ECU222 **[CHƯA BIẾT]** (firmware cũ không ghi các bit lỗi của MAX31855).
  Glow TẮT suốt đợt đó, nên dòng về của glow plug **không** giải thích được đợt lỗi này.
- Tỉ lệ hợp lệ cao như vậy cho thấy hiện tại một trong ba điều đúng: mối nối thực ra cách điện; nguồn glow đang thả nổi so
  với GND ECU; hoặc đầu dò nối vỏ nhưng vỏ đầu dò không tiếp xúc DC với thân động cơ (ống ép / gioăng cách điện, băng
  PTFE, lớp oxit ở ren). Phải xác nhận điều nào (T1, T1b, T2) trước khi tin vào bảo vệ EGT trong lúc đánh lửa. Trường hợp
  thứ ba có thể tự thay đổi khi tháo lắp lại đầu dò (ví dụ thay ống ép) — T1 và T2 không phát hiện được, chỉ T1b.
- MAX31856 không gỡ được ràng buộc này (dải đồng pha đầu vào hẹp); chỉ đầu dò cách điện hoặc mạch đo cách ly mới gỡ được.

## 3. Quy tắc nối dây

Nếu T1 cho thấy mối nối **nối vỏ** (grounded):
1. Pin glow phải là **pin riêng**, cực âm chỉ nối vào thân động cơ — KHÔNG nối với âm của pin ESC, UBEC hay GND ECU.
2. Tiếp điểm relay đóng/cắt dây **dương** của glow. Cuộn relay (IGN_CTRL) vẫn lấy 5 V từ ECU như hiện tại.
3. Thân động cơ không được có đường DC nào khác về GND ECU/ESC: giá đỡ cách điện hoặc không nối âm pin; không nối shield
   cáp vào vỏ đầu dò; không kẹp que mát máy hiện sóng vào thân máy khi ECU đang đo EGT.
4. Kiểm lại bằng T2 sau mỗi lần thay dây nguồn/giá đỡ.

Nếu T1 cho thấy mối nối **cách điện** (insulated): các ràng buộc 1–3 không bắt buộc cho EGT (vẫn nên giữ để giảm nhiễu).

Lựa chọn thay thế: thay bằng đầu dò cách điện (ungrounded) cùng cỡ vỏ. Đánh đổi: đáp ứng chậm hơn ~1,5 lần so với loại
nối vỏ cùng cỡ → chọn vỏ mỏng nhất dùng được (1,0–1,5 mm). Hoặc (bản mạch sau) mạch đo cặp nhiệt cách ly: bộ cách ly số
cho SCK/CS/DO + DC-DC cách ly cấp cho MAX31855.

Chung cho mọi trường hợp:
- Xoắn đôi dây nối dài cặp nhiệt, đi xa dây pha starter và dây glow.
- Không gắn tụ từ T+ hoặc T− xuống GND; tụ ~10 nF giữa T+ và T− (khuyến nghị của datasheet) — kiểm module đã có chưa.
- Nếu dùng cáp có shield: nối shield (chân 6 của cáp, hiện chưa nối) vào GND **chỉ ở đầu ECU**.
- Tùy chọn: điện trở 10 kΩ kéo DO (GPIO19) lên 3V3 trên board ECU — đứt dây DO sẽ cho khung toàn bit 1 (bị loại là lỗi)
  thay vì 0,0 °C. Đây chỉ là bổ sung; kiểm tra khung trong firmware mới là bảo vệ chính.
- Module relay glow phải là loại kích mức CAO: giữ ECU ở trạng thái reset (nhấn EN) khi module có nguồn → relay phải nhả.

## 4. Sơ đồ

Đúng (đầu dò nối vỏ, pin glow riêng):

```
  PIN GLOW RIÊNG                       ECU + ESC + UBEC (GND chung của ECU)
  (+) ──[tiếp điểm relay]──► glow plug (cực giữa)      cuộn relay ◄── IGN_CTRL (5 V, GPIO32)
                               │ dòng về qua thân
  (−) ───────────────────► THÂN ĐỘNG CƠ
                               │  (mối nối nóng hàn vào vỏ đầu dò)
                           vỏ đầu dò ── T+ ─┐
                                       T− ─┤
                                           ▼
                                   MAX31855 (U6) ── cáp 6 chân ── GND ECU
  Đường DC duy nhất giữa thân động cơ và GND ECU: dây T− của đầu dò.
```

Sai (pin chung — tạo vòng DC qua T−):

```
  PIN CHUNG (−) ──► ESC (−) ── dây servo GND ── GND ECU ── GND MAX31855
        │                                                  │ (T− nối GND bên trong chip)
        └──► dây âm glow ──► THÂN ĐỘNG CƠ ── vỏ đầu dò ── T−┘
  → lỗi SHORT_GND liên tục, hoặc dòng glow đi qua T− gây sai số hàng trăm °C.
```

## 5. Phép đo bằng đồng hồ vạn năng

**T1 — Loại mối nối.** Rút đầu dò khỏi module MAX31855. Thang Ω thấp, đo từ T+ tới vỏ đầu dò, rồi từ T− tới vỏ (cạo sạch
lớp oxit chỗ chạm que). Đo thêm T+ tới T− để tham chiếu.
- Vài Ω trở xuống (cùng cỡ điện trở vòng T+–T−) → **mối nối nối vỏ**: áp dụng quy tắc 1–4 ở mục 3.
- Hở mạch (OL) → **mối nối cách điện**.

**T1b — Vỏ đầu dò có tiếp xúc DC với thân động cơ không.** Đầu dò đã lắp vào động cơ như khi chạy, rút khỏi module. Đo Ω
từ vỏ đầu dò tới thân động cơ (cạo sạch chỗ chạm que). Ghi lại kết quả: vài Ω trở xuống = vỏ nối thân máy; hở mạch = vỏ
không tiếp xúc DC với thân máy (trường hợp thứ ba ở mục 2: khi đó T1 / T2 không phát hiện được đường DC qua thân máy).
Đo lại T1b sau **mỗi** lần tháo lắp đầu dò.

**T2 — Thân động cơ có cách ly với GND ECU không.** Mọi nguồn TẮT (relay/công tắc mở) nhưng mọi pin và dây cắm đúng như khi
chạy. Rút đầu dò khỏi module. Giữa thân động cơ và GND ECU (ví dụ chân 2 của RPM_PIN_IN1, hoặc cực GND của U10): **đo V DC
trước (phải ≈ 0 V) rồi mới đo Ω** — đo Ω trên mạch còn điện áp cho số sai.
- Đạt: hở mạch, > 1 MΩ. (Ví dụ: chênh 12 V qua 1 MΩ = 12 µA; qua ~3 Ω dây T− chỉ gây ~0,9 °C [TÍNH].)
- ~0 Ω: có đường DC thứ hai (thường gặp nhất: âm pin glow chung với âm pin ESC/ECU; hoặc board cảm biến RPM bắt vào thân
  máy bằng vít/giá kim loại — GND board = GND ECU qua cáp) → sửa trước khi chạy với đầu dò nối vỏ.

**T3 — Kiểm tra với glow thật** (động cơ nguội, không nhiên liệu, đầu dò cắm lại). Bật glow 3 s rồi tắt, theo dõi `EGT=`
trên dashboard: EGT phải luôn hợp lệ và không có bước nhảy tức thời đúng lúc bật/tắt (nhiệt thật thay đổi chậm). Có bước
nhảy hoặc `ERR(SHORT_GND)` → dòng glow đang đi qua dây T−: quay lại T2.

## 6. Firmware xử lý khung MAX31855 không hợp lệ

- Mỗi lần đọc là một khung 32 bit. Khung bị loại khi: toàn 0 hoặc toàn 1; bit dự trữ D17 hoặc D3 khác 0; bit lỗi D16 không
  khớp các bit lỗi D2..D0; nhiệt độ mối lạnh ngoài −40…125 °C hoặc nhiệt độ cặp nhiệt ngoài −50…1350 °C; nhiệt độ mối
  lạnh nhảy > 4 °C so với trung vị 3 khung trước (khung bị lệch bit). Khung có bit lỗi được báo theo loại `OPEN` /
  `SHORT_GND` / `SHORT_VCC`. Chu kỳ đọc giữ ≥ 100 ms (120 ms): đọc nhanh hơn làm MAX31855 bỏ dở lần chuyển đổi.
- Lọc gai: trung vị của 3 khung tốt gần nhất (gai đơn lẻ như 2047,75 °C hay 177 °C trong log bị loại; nhiệt tăng nhanh thật
  vẫn qua). Sau hơn 600 ms không có khung tốt, bộ lọc khởi động lại và cần 2 khung lệch nhau ≤ 100 °C mới báo hợp lệ.
- EGT hợp lệ = có giá trị đã lọc mới hơn 600 ms. Khi không hợp lệ, telemetry hiện `EGT=ERR(<loại lỗi>)`, log SD để trống
  cột nhiệt độ.
- Khi EGT không hợp lệ: lệnh `pump <us>` > 1000, `valve1 on`, `valve2 on` bị từ chối (`ERR:REFUSED|EGT_INVALID|<lệnh>`).
- Đang có nhiên liệu mà EGT không hợp lệ liên tục ≥ 1 s, hoặc hơn nửa số lần đọc (≥ 13 / 24, khoảng 2,9 s) kể từ khi có
  nhiên liệu là khung lỗi / bị loại, hoặc ≥ 1,8 s kể từ khi có nhiên liệu chưa có mẫu nào được xác nhận:
  `ERR:E03|EGT_INVALID|FAULT=<loại lỗi>` (`FAULT=UNCONFIRMED` cho quy tắc cuối) → dừng khẩn cấp (bơm và glow tắt ngay,
  đóng van), lỗi được chốt cho tới khi gửi `ack` (chỉ nhận khi nhiên liệu đã tắt).
- Thổi làm mát sau dừng khẩn cấp chạy khi EGT hợp lệ > 80 °C, hoặc khi EGT không hợp lệ mà không loại trừ được máy nóng
  (từ lúc khởi động đã cấp nhiên liệu / bật glow, đã thấy EGT ≥ 80 °C, hoặc lần khởi động không phải bật nguồn) — an toàn
  theo hướng thổi; với E03 luôn quyết theo lịch sử đó. Tự dừng khi EGT hợp lệ < 80 °C liên tục 5 s, giới hạn 120 s (60 s
  nếu EGT không hợp lệ suốt thời gian thổi).
- Quá nhiệt (E02): khi có nhiên liệu, mẫu hiện tại vượt và ít nhất 2 trong 3 mẫu gần nhất vượt ("vượt" = EGT > `egtmax`,
  hoặc EGT > 100 °C và dự báo 3 s > `pegtmax`). Mẫu tạm sau khi mất tín hiệu (2 khung tốt đầu tiên) được tính phiếu nhưng
  không tự hoàn tất E02; mẫu được xác nhận (khung thứ 3) mới hoàn tất.
- `ota confirm` bị từ chối khi EGT không hợp lệ hoặc > 100 °C (trừ `ota confirm force`).

Đọc loại lỗi khi chẩn đoán: `SHORT_GND` lặp lại → nghi đường DC thứ hai (T2); `OPEN` → đứt dây/giắc đầu dò; khung bị loại
không có bit lỗi → cáp 6 chân, giắc, tiếp xúc CS/DO hoặc nhiễu.

## 7. Còn chưa biết

- Pin nào cấp cho glow plug và cực âm của nó có chung với ESC/ECU không.
- Mối nối đầu dò có thật sự nối vỏ không (T1).
- Module MAX31855 đã có tụ 10 nF giữa T+/T− chưa.
- Nguyên nhân đợt lỗi EGT trong ECU222 (một lần quay nguội chỉ có starter 1260 µs, glow TẮT, bơm tắt; ~28 s, tổng thời
  gian lỗi ~21 s — không phải do dòng về của glow) và 1,5 s đọc 0,0 °C trong ECU220 (lúc mọi ngõ ra tắt) — firmware cũ
  không ghi các bit lỗi của MAX31855. Firmware mới hiện loại lỗi trên telemetry (`EGT=ERR(...)`) và ghi vào dòng sự kiện khi có trip E03; khi gặp lại
  một đợt lỗi, lưu console dashboard để biết loại lỗi.
