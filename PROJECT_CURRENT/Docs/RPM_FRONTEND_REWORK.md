# Sửa mạch đầu vào cảm biến RPM (KMZ10A → GPIO33) — đo trước, sửa sau

Ngày: 2026-12-06. Phạm vi: board cảm biến RPM (sheet `RPM_Sensor`) và phần đầu vào RPM trên board ECU.
Ký hiệu linh kiện theo netlist `PROJECT_CURRENT/Hardware/ECU_JET_20260723.net` + BOM; sơ đồ V2 (2026-12-04) chỉ khác
ở cổng RC, phần RPM giống hệt.

Quy ước trong tài liệu:
- **[ĐO]** — số đo thực tế đã có trong repo (`BringUp_Logs/`, log SD).
- **[TÍNH]** — tính từ giá trị linh kiện trong netlist/BOM.
- **[CHƯA BIẾT]** — chưa có số đo; phải đo ở bước M0 trước khi sửa.
- Số liệu datasheet LM358 / LMV393 / ESP32 ghi "(datasheet)" — đối chiếu lại datasheet của đúng linh kiện đang lắp.

An toàn cho MỌI bước đo trong tài liệu này: không nhiên liệu (rút dây motor bơm khỏi ESC bơm, hoặc nhấc ống hút ra khỏi
bình và dẫn ống ra vào bình hứng; không tháo ống dầu ở phía động cơ), rút pin glow plug, nút E-stop trong tầm tay. Khi quay có starter, che chắn cánh nén.
- Trước khi rút/cắm KMZ10A hoặc cầu giả, cắt dây và hàn (M0.5, M1–M4, W1, W2): **tắt nguồn ECU và rút pin ESC**.
- Quay bằng khí nén: mỗi lần ngắn nhất có thể (đủ để đọc số — ổ bi không được bôi trơn khi không chạy nhiên liệu), rút pin
  ESC starter, dọn vật lạ quanh cửa hút trước khi thổi.

---

## 1. Tóm tắt

1. Chuỗi khuếch đại hiện tại có độ lợi 419…7439 lần [TÍNH] nên tầng LM358 luôn bị xén thành sóng vuông
   (U1 = 0,08–3,82 V [ĐO]); comparator chỉ còn trễ ~70 mV [TÍNH]. Kết quả: mạch là bộ dò điểm qua 0 rất nhạy — nhiễu
   nào đủ dốc cũng thành cạnh xung.
2. D1 (zener 3,3 V) kéo mức cao GPIO33 xuống 1,84–2,06 V [ĐO], dưới VIH 2,475 V của ESP32. Không lắp lại zener/TVS 3,3 V.
3. Chẩn đoán cũ "RPM ghim 1500 = nhiễu EMI" không được số liệu ủng hộ: các giá trị ổn định trong log (1500/750/…) ứng
   với chu kỳ là bội số nguyên của 40,0 ms (giới hạn đếm của bản test cũ) [TÍNH từ log]. Riêng 5 dòng khi ESC đang chạy
   có thêm một cạnh cách cạnh trước < 1 ms (mục 11): rung cạnh hoặc nhiễu khi ESC chạy — nguồn gốc chưa xác định.
4. Biên độ tín hiệu nam châm thật (A_nut) và số chu kỳ mỗi vòng **[CHƯA BIẾT]**: các số đo INA_OUT ngày 2026-07-19 chưa
   đủ tin cậy (mục 11). Vì vậy giá trị R37 phải chọn SAU khi đo lại (bước M0).
5. Thứ tự làm: **M0 → M1 → M2 → W2 → M3 → M4 → (W1) → nghiệm thu (mục 8)**. Chỉ dùng RPM cho bảo vệ (E06/E07) khi
   nghiệm thu đạt.

## 2. Chuỗi tín hiệu thực tế (theo netlist)

Board cảm biến (GND = net `GND`, nguồn = net `+5V` lấy từ board ECU qua cáp):

| Tầng | Linh kiện | Nối / chức năng | Số liệu [TÍNH] |
|---|---|---|---|
| Cảm biến | U17 (header KMZ10A) | chân 1 = +Vo → SENSOR_P (TP U13); 3 = −Vo → SENSOR_N (TP U12); 4 = VCC (+5V, không lọc); 2 = GND | cầu điện trở, tỉ lệ với +5V |
| Lọc vào | R42, R41 100 Ω nối tiếp; C19 1 nF giữa hai ngõ vào INA | | góc vi sai ~114 kHz (tính cả trở cầu ~1,2 kΩ) → gần như không lọc |
| INA826 | U20, RG = R43 2,7 kΩ (chân 2–3), REF chân 6 = VREF, +VS chân 8 = +5V, −VS chân 5 = GND | ra INA_OUT (TP U3) | G = 1 + 49,4k/2,7k = **19,3** |
| Ghép AC | C15 10 µF nối tiếp, R35 1 MΩ về VREF, R37 4,7 kΩ vào U18 chân 2 | | lọc **thông cao** 3,4 Hz |
| Tầng A | U18A (chân 1–3), IN+ = VREF; hồi tiếp R38 51 kΩ + RP1 (0–100 kΩ) | RP1 chỉnh **độ lợi**, không phải offset | −(51k + RP1)/4,7k = −10,9…−32,1 |
| Tầng B | U18B (chân 5–7), ghép **DC** từ tầng A qua R34 10 kΩ; hồi tiếp R33 20 kΩ + RP2 (0–100 kΩ) | ra U1 (TP_LMV358_OUT) | −2…−12 |
| Lọc | R32 10 kΩ + C2 4,7 nF → U19 chân 3 | nằm SAU hai tầng đã xén | thông thấp 3,4 kHz |
| Comparator | U19A LMV393: chân 2 = VTH_RPM (TP U21) = con chạy RP3 10 kΩ giữa +5V và GND, C16 100 nF; R36 470 kΩ từ chân 1 về chân 3 | ngõ ra open-drain RPM_OUT (TP U2) | trễ ~70 mV quy về U1 |
| Nửa không dùng | U19B: chân 5 qua R1 10 kΩ lên +5V, chân 6 qua R3 10 kΩ xuống GND | đúng cách | |
| VREF | R40 4,7 kΩ (+5V) / R39 4,7 kΩ (GND), C1 10 µF + C23 100 nF, không có buffer | cấp REF INA, IN+ của U18A/B, R35 | 2,5 V, trở nguồn 2,35 kΩ |
| Tụ nguồn | C24 47 µF, C17/C20/C21/C25 100 nF trên +5V | không có điện trở/cuộn nối tiếp → không thành bộ lọc | |
| Cáp | J_RPM_OUT1 ↔ RPM_PIN_IN1 (XH-4): 1 = 5V, 2 = GND, 3 = RPM_OUT, 4 = GND | GND board cảm biến chỉ nối về ECU qua cáp | |

Board ECU:

| Linh kiện | Nối | Ghi chú |
|---|---|---|
| R10 10 kΩ | từ RPM_PIN_IN1 chân 3 lên 3V3 | **pull-up duy nhất** của ngõ ra open-drain |
| R2 1 kΩ | RPM_PIN_IN1 chân 3 → GPIO33 (U5 chân 8) | |
| D1 ("TVS/Zener 3.3V optional", footprint zener) | GPIO33 (phía sau R2) → GND | xem quy tắc D1, mục 7 |

Nguồn +5V của board cảm biến dùng chung với module SD (U7), module relay glow (IGN_CTRL), cổng RC và đầu vào U10.

Độ lợi tổng từ cầu đến U1: 419…7439 lần; sau INA: 21,7…386 lần [TÍNH].
U18 trong BOM ghi giá trị `LM358`, mã `LMV358`; trần ra 3,82 V [ĐO] khớp với LM358 (không rail-to-rail).

## 3. Vấn đề và lý do

| # | Vấn đề | Bằng chứng | Hệ quả |
|---|---|---|---|
| P1 | Độ lợi quá lớn, LM358 luôn xén; trễ comparator chỉ ~70 mV (≈ 0,02–0,4 % tín hiệu) | [TÍNH] độ lợi; [ĐO] U1 vuông 0,08–3,82 V khi quay | mọi nhiễu dốc hơn tín hiệu ở điểm qua 0 đều thành cạnh |
| P2 | Lọc R32/C2 đặt sau tầng xén | [TÍNH] | không chặn được nhiễu đã bị khuếch đại tới bão hòa |
| P3 | Ngưỡng VTH lấy từ +5V qua RP3, không bám theo VREF; quy trình cũ "vặn RP3 tới khi mất xung rồi lùi 1/4 vòng" đặt VTH sát trần LM358 | [TÍNH]; giá trị VTH đang đặt **[CHƯA BIẾT]** (chưa từng đo U21) | nếu làm theo quy trình cũ: mất xung ở ~130–150k RPM hoặc khi +5V sụt |
| P4 | Tín hiệu "tone" 2,5–3,3 kHz khi đứng yên/quay | [ĐO] 15/71 phiên log SD; nguồn gốc **[CHƯA BIẾT]** (tự dao động hay theo nguồn) | che mất tín hiệu thật |
| P5 | Tầng B ghép DC: mức nghỉ của U1 trôi theo RP2, offset và nhiệt của LM358 | [TÍNH] điển hình +76 mV, xấu nhất ~0,67 V; [ĐO] tâm nghỉ U1 ~2,57–2,6 V so với VREF 2,47–2,53 V | khoảng cách ngưỡng–mức nghỉ thay đổi giữa các lần chạy |
| P6 | +5V cấp cầu, VREF, VTH không lọc và dùng chung | [TÍNH] cầu tỉ lệ với nguồn; biên độ bước nhảy nguồn **[CHƯA BIẾT]** | bật/tắt relay, ghi SD có thể sinh cạnh |
| P7 | D1 zener 3,3 V kẹp mức cao GPIO33 | [ĐO] 1,84–2,06 V khi có D1, 3,36 V khi tháo | ESP32 không đọc được cạnh |
| P8 | Ngõ ra open-drain, pull-up 10 kΩ ở đầu xa của cáp, không có tụ lọc tại GPIO33 | netlist | đường tín hiệu trở kháng cao chạy cạnh dây motor; TP U2 không có mức logic khi rút board ECU |
| P9 | Từ trường starter BLDC (3 dây, cách cảm biến ~4–5 cm) | biên độ **[CHƯA BIẾT]**; khóa RPM ở N× tốc độ là trường hợp xấu nhất, không phải dự kiến | có thể cộng nhiễu đồng bộ với trục — không lọc được bằng điện tử |
| P10 | Số chu kỳ mỗi vòng | dự kiến 1 (nam châm từ hóa ngang, KMZ10A làm việc tuyến tính); **[CHƯA BIẾT]** — log firmware cũ có trạng thái lệch 2:1 | sai `ppr` → RPM sai đúng 2 lần |

Firmware cũ còn che lỗi: bộ lọc 450 µs kiểu retrigger loại luôn cạnh thật khi có tone, rồi thay RPM bằng giá trị suy ra
từ PWM starter (log ECU257: "30 000 RPM" là số suy ra, không phải số đo). Firmware hiện tại không thay số đo bằng mô hình:
RPM chỉ có giá trị khi `SIG=OK` (khi `STALE` là giá trị giảm dần theo thời gian từ xung cuối, mục 4).

## 4. Dùng firmware để đánh giá mạch

Telemetry `WEB_DATA` (mỗi 500 ms):

| Trường | Ý nghĩa |
|---|---|
| `RPM=` | RPM đã kiểm tra. Bằng 0 khi `SIG=LOST`/`NONE`. Khi `STALE`: = min(giá trị cũ, 60 000 000 / (thời gian từ xung cuối [µs] × ppr)) → ngay lập tức ≤ 1/3 giá trị cũ và giảm tiếp (ví dụ 3000 → 504 / 274 / 188), không phải giá trị cũ được giữ nguyên |
| `FRPM=` | RPM đã kiểm tra, làm mượt |
| `RRPM=` | ước lượng thô từ tốc độ cạnh (= `REDGE` × 30 / ppr), CHƯA kiểm tra — chỉ để chẩn đoán |
| `SIG=` | `OK` = đo hợp lệ; `STALE` = đang `OK` thì mất xung lâu hơn 3 chu kỳ — kéo dài ~0,3 s (3 lần đánh giá 100 ms) rồi `NONE`/`LOST`; `LOST` = ≥ 40 cạnh/s nhưng không thành chuỗi xung nhất quán (nhiễu, **và** cả tín hiệu sạch ngay dưới ngưỡng bắt ~900–1 000 RPM với ppr 1, xem dưới); `NONE` = ít hơn 40 cạnh/s và không có chuỗi xung hợp lệ |
| `RNOISE=` | `CLEAN` / `WARN` / `NOISY` / `NO_SIGNAL` / `AMBIG` (chuỗi xung mập mờ, ví dụ thêm một xung giữa chu kỳ hoặc hai xung không cách đều mỗi vòng: báo `SIG=LOST`, `RPM=0`, E06 vẫn xét trên giá trị ứng viên) / `UNTRUSTED` (`SIG=OK` nhưng chưa đáng tin: bắt được ở > 25 000 RPM hoặc không giảm khi đề và nhiên liệu đều tắt — không là bằng chứng trục quay) |
| `RQ=` | chất lượng 0–100: % khoảng cách giữa các xung khớp với chu kỳ đo được |
| `REDGE=` | số cạnh thô mỗi giây mà ngắt nhận được (đếm cả cạnh lên và cạnh xuống), trước khi lọc |

Lệnh:
- `rpmdetail` — in một lần: cạnh thô/s, xung hợp lệ/s, số đoạn bị loại vì ngắn hơn độ rộng tối thiểu, chu kỳ trung vị,
  chất lượng, trạng thái. `rpmdetail on` / `rpmdetail off` — in liên tục.
- `rpmreset` — xóa thống kê giữa các bước đo.
- `set ppr 1|2`, `set rpmedge rising|falling`, `set rpmfilter <20..250>` — xem mục 9.
- `getcfg` — in `CONFIG_DATA|...| PPR= | RPM_FILTER= | RPM_EDGE= |...` để xác nhận cấu hình.

`rpmdetail on`, `set ppr`, `set rpmfilter`, `set rpmedge`, `rpmreset` bị từ chối (`ERR:REFUSED|ENGINE_LIVE|...`) khi
starter, bơm, van hoặc glow đang bật. Đặt cấu hình, `rpmreset` và bật `rpmdetail on` TRƯỚC khi chạy starter. Khi starter
đang chạy, `rpmdetail` (in một lần) vẫn dùng được: muốn số đếm cho từng bước thì đọc tổng đếm bằng `rpmdetail` ở đầu và
cuối mỗi bước rồi lấy hiệu.

Cách đọc:

| Quan sát | Ý nghĩa | Xử lý |
|---|---|---|
| Đứng yên, mọi ngõ ra tắt: `REDGE` > 0 (`SIG=LOST` nếu ≥ 40 cạnh/s, ít hơn vẫn là `NONE`) | mạch tự sinh cạnh (nhiễu/tone) | M2–M4, W1/W2 |
| Đứng yên: `SIG=OK` | nhiễu tuần hoàn bị coi là tốc độ quay | KHÔNG chạy động cơ; làm M0.5 |
| Quay: `SIG=OK`, `RQ` ≥ 90, số đoạn bị loại ≈ 0 | tín hiệu sạch | — |
| Quay ổn định ≥ ~1 400 RPM: `SIG` nhảy `OK`↔`LOST`, `RQ` 50–80 | thừa/thiếu cạnh (dưới ~1 250 RPM có thể chỉ là ngưỡng bắt, xem dưới) | xem U2 bằng DSO; M3/M4 |
| Khi starter chạy: số đoạn bị loại tăng, `RQ` giảm so với quay tay/khí | nhiễu từ starter/ESC | M0.4, M4, đi dây |
| `RPM` = 2× hoặc 0,5× máy đo độc lập | sai `ppr` hoặc 2 cạnh/vòng | M0.3, `set ppr` |

Với tín hiệu sạch mỗi xung có đúng một cạnh lên và một cạnh xuống: tổng số cạnh / tổng số xung hợp lệ đếm từ `rpmreset`
(trong `rpmdetail`) ≈ 2,0 và `RRPM` ≈ `RPM`. Tỉ số > 2 nghĩa là có cạnh thừa (rung cạnh, nhiễu). Tốc độ cạnh/xung mỗi
giây được tính trên cửa sổ 100 ms nên dao động mạnh ở tốc độ thấp — so sánh bằng tổng đếm, không bằng giá trị /s.

Dải đo của firmware [TÍNH theo `RpmV2.h` + mô phỏng với chính file đó]: để vào `SIG=OK` cần 8 chu kỳ mới nhất lệch nhau
≤ 15 % và cả 8 đều kết thúc trong 500 ms gần nhất; một xung chỉ được ghi khi nửa chu kỳ tích cực của nó kết thúc →
bắt được từ **~900–1 000 RPM** (ppr 1, tùy độ rộng xung: ~880 RPM ở 10 %, ~900 RPM ở 50 %, ~1 000 RPM ở 90 % chu kỳ;
~450–500 RPM với ppr 2) [TÍNH: mô phỏng xung sạch với chính `RpmV2.h`]. Ngay dưới ngưỡng này tín hiệu sạch vẫn cho `NONE`
và ở một số khung `LOST` (khi một cửa sổ 100 ms có ≥ 4 cạnh) — không phải nhiễu. Từ ngưỡng tới ~1 250 RPM có thể thỉnh thoảng
rơi khỏi `OK`; mọi phép kiểm firmware bằng khí nén làm ở tốc độ ổn định **≥ ~1 400 RPM**. Đã `OK` thì bám tiếp khi giảm tốc
tới khoảng **350–500 RPM** (ppr 1), rồi chuyển thẳng `OK` → `NONE` (khi trôi dừng đều không có `STALE`: `STALE` chỉ xuất hiện
khi xung mất đột ngột). Quay tay chậm (vài vòng/s) cho `SIG=NONE` là đúng — kiểm dạng sóng bằng DSO, kiểm firmware bằng khí
nén hoặc starter.

## 5. Quy trình từng bước

Dụng cụ: DSO152 (que mát ở U15 TP_GND khi đo board cảm biến; ở GND board ECU, ví dụ RPM_PIN_IN1 chân 2, khi đo GPIO33),
đồng hồ vạn năng, máy đo tốc độ độc lập (quang/laser với băng phản quang trên đai ốc trục, hoặc đo âm thanh), laptop với
dashboard. Với DSO152: đọc tần số/chu kỳ từ lưới màn hình (để 2–5 chu kỳ trên màn hình); chỉ số tự động "cyc/fre" trên
tín hiệu nhiễu không tin được (mục 11).

### M0 — Đo trước khi thay bất kỳ linh kiện nào

Mục đích: có số liệu nền để chọn R37 và biết nhiễu đến từ đâu. M0 không có đạt/không đạt, trừ M0.4.

**M0.1 Chuẩn bị.** Kiểm tra D1: nếu đang lắp thì tháo (README bring-up ghi đã tháo, trạng thái hiện tại [CHƯA BIẾT]).
Đo DC bằng đồng hồ: U16 (TP_5V), U14 (TP_VREF), U21 (TP_VTH_RPM), U1 khi đứng yên.
Kỳ vọng: U16 4,94–5,12 V [ĐO trước đây]; U14 2,47–2,53 V [ĐO]; U21 [CHƯA BIẾT]; U1 nghỉ ~2,5–2,6 V [ĐO].

**M0.2 Nhiễu khi đứng yên.** Mọi ngõ ra tắt, ESC starter có pin và đang nhận 1000 µs, cáp ECU nối, trục đứng yên, chờ
≥ 10 s. DSO tại U1: DC 1 V/div, 100 µs/div rồi 50 ms/div — ghi Vpp nhiễu và có hay không dạng sóng tuần hoàn chu kỳ
300–400 µs (tone 2,5–3,3 kHz). Lặp lại tại U2. Firmware: `rpmdetail` vài lần trong 60 s — ghi `REDGE`, `SIG`.

**M0.3 Biên độ nam châm và số chu kỳ mỗi vòng.** Rút pin ESC starter. DSO tại U3 (TP_INA_OUT).
- Số chu kỳ/vòng: quay trục bằng tay khoảng 1 vòng/s, đánh dấu đai ốc để đếm vòng; 200 ms/div. Ghi **số chu kỳ trong 5 vòng**.
- **A_nut** = Vpp tại U3. Đọc với DSO ghép **DC** (200 mV/div, dời vị trí để đưa mức ~2,5 V vào màn hình): U3 nằm trước C15,
  ghép DC, nên đọc đúng ở mọi tốc độ, kể cả quay tay. Nếu DSO không dời được mức DC: đọc ở chế độ AC khi quay khí nén ổn
  định ≥ ~1 400 RPM (≥ 20 Hz). Không đọc A_nut ở chế độ AC khi quay tay (~1 Hz): góc lọc AC của DSO152 chưa biết, A_nut bị
  đọc nhỏ → R37 chọn quá nhỏ → độ lợi quá lớn, LM358 lại bị xén.
Kỳ vọng: 1 chu kỳ/vòng; biên độ gần như không đổi khi đổi tốc độ quay (KMZ10A đo từ trường, không đo tốc độ biến thiên;
giữa nam châm và cảm biến không có vách kim loại). Mức DC tại U3 khi đứng yên: VREF ± ~0,15 V do offset cầu (±7,5 mV × 19,3) [TÍNH], cộng phần do từ trường tĩnh (Trái
Đất, rotor starter đứng yên — xem M0.4b).
Số chu kỳ/vòng là giá trị `ppr` (1 hoặc 2). Nếu 2: cảm biến có thể đang gần bão hòa — ghi chú, và chỉ đặt `ppr 2` khi
dao động ký cho thấy hai xung gần bằng nhau, cách đều (±15 %) mỗi vòng ở nhiều tốc độ; không chắc thì giữ `ppr 1`
(đọc cao gấp đôi = E06 sớm, an toàn; `ppr 2` khi mất một trong hai xung đọc nửa tốc độ và E06 chỉ cắt ở khoảng gấp đôi
giới hạn — xem mục "Cảm biến RPM: chọn `ppr`" trong `PROJECT_CURRENT/README.md`).

**M0.4 Từ trường của starter.**
(a) Starter không cấp điện và tách khỏi trục (nếu cơ cấu cho phép), giữ đúng vị trí lắp: quay riêng rotor starter bằng
tay → biên độ **A_st** tại U3 và số chu kỳ mỗi vòng starter (= số cặp cực **p**).
(b) Dừng rotor starter ở ~8 góc khác nhau → ghi độ dịch DC tại U3 (từ trường tĩnh).
(c) Nếu tách được starter khỏi trục: cho starter chạy bằng ESC (1100–1300 µs), trục đứng yên → biên độ tại U3. Cạnh tại U2,
`REDGE`, `SIG` chỉ ghi lại để tham khảo.
**Đạt (chỉ xét tại U3):** A_nut ≥ 10 × A_st **và** A_nut ≥ 2p × A_st, với A_st = biên độ lớn nhất tại U3 ở (a) và (c).
Cạnh tại U2 ở (c) KHÔNG dùng để đánh giá lúc này [TÍNH]: trước khi sửa, độ lợi sau INA là 21,7–386 lần và trễ chỉ ~70 mV,
nên 5–15 mVpp từ starter tại U3 đã thành 0,1–5,8 Vpp tại U1 và sinh cạnh. Sau M2 (U1 = 1,5–1,8 Vpp) tỉ số trên giữ phần của
starter tại U1 ≤ 0,15–0,18 Vpp (±0,08–0,09 V), trong điểm lật ±0,15–0,17 V của M3 → kiểm "starter chạy một mình không sinh
cạnh" ở M3 (điểm 5) và M4(b).
**Không đạt (tỉ số tại U3):** nhiễu đồng bộ cùng dải tần với tín hiệu — sửa mạch điện tử không loại được. Phải sửa cơ khí/từ trường
trước: đưa cảm biến gần đai ốc hơn và xa starter hơn (mỗi khoảng cách tác động theo lũy thừa 3), xoay KMZ10A cho trục
nhạy hướng về nam châm đai ốc, nam châm từ hóa ngang lớn hơn, bó/xoắn ba dây pha starter tránh xa cảm biến, hoặc đổi
sang đầu đọc quang. Không thuộc phạm vi các bước M1–M4.

**M0.5 Tìm nguồn gốc tone** (chỉ khi M0.2 thấy tone).
(a) Tắt nguồn ECU, rút pin ESC. Rút KMZ10A khỏi U17, cắm cầu giả 4 × 1,2 kΩ: chân 4 (VCC)–1,2k–chân 1–1,2k–chân 2 (GND) và
chân 4–1,2k–chân 3–1,2k–chân 2. Cấp điện lại, quan sát U1/U2 khi đứng yên.
(b) Tắt nguồn ECU. Cắt chân 1 (5V) của cáp; cấp cho board cảm biến nguồn 5 V riêng sạch (ví dụ pin 9 V + 78L05) vào
J_RPM_OUT1 chân 1 phía board cảm biến; GND của nguồn 78L05 nối U15 (TP_GND) của board cảm biến; GND và RPM_OUT vẫn nối qua
cáp. Đo xong: tắt nguồn, bỏ nguồn riêng và **nối lại chân 1 của cáp** trước bước tiếp theo.
Đọc kết quả: tone mất ở (a) → tín hiệu nhiễu đi vào qua cảm biến/dây cảm biến; tone mất ở (b) → nhiễu theo nguồn (làm W1
ngay sau M1); còn ở cả hai → mạch tự dao động (M2–M4 giảm độ lợi vòng nuôi dao động).

**M0.6 Quay có tải, đối chiếu máy đo độc lập.** `rpmreset` và `rpmdetail on` trước khi chạy starter (cả hai bị từ chối khi
starter đang chạy). Starter 1100 / 1200 / 1300 µs, mỗi bước ~10 s, không nhiên liệu, không glow. Ghi: tốc độ trên máy đo
độc lập, `RPM`/`SIG`/`RQ`/`REDGE`, và tổng đếm (cạnh, xung hợp lệ, đoạn bị loại) trong `rpmdetail` ở cuối mỗi bước — số
của từng bước = hiệu hai lần đọc liên tiếp. Đây là số liệu nền để so sánh sau khi sửa.

### M1 — Phía board ECU (không rủi ro)

Thay đổi:
- D1 để trống (hoặc theo mục 7).
- R10 10 kΩ → **2,2 kΩ**.
- Thêm **1 nF** (C0G/NP0) từ GPIO33 xuống GND, đặt SAU R2. Footprint của D1 nằm đúng giữa GPIO33 (phía sau R2) và GND,
  có thể hàn tụ vào đó; nếu muốn lắp thêm diode bảo vệ thì hàn bay.
- **Không** dùng 100 nF: với 11 kΩ, mức cao cần ~1,5 ms để vượt VIH → mất tín hiệu trên ~17 000 RPM (ppr 1) [TÍNH].

Kỳ vọng [TÍNH]: dòng kéo xuống 1,5 mA (LMV393 kéo được, datasheet); hằng số thời gian cạnh xuống ~1 µs, cạnh lên ~3,2 µs
(chu kỳ ở 152 000 RPM là 395 µs).
Đo: DSO tại GPIO33, DC 1 V/div, khi quay tay; 5 µs/div để xem cạnh.
**Đạt:** mức cao ≥ 3,1 V, mức thấp ≤ 0,4 V (VIH/VIL của ESP32: 2,475 / 0,825 V, datasheet), cạnh sạch không rung.
Firmware: chưa đổi gì.

### M2 — Độ lợi

Cần A_nut từ M0.3.
Thay đổi:
- **R37 ≈ 102 kΩ × A_nut** (A_nut tính bằng Vpp) — bảng ở mục 6.
- RP2 về nhỏ nhất (mất điện, đo giữa chân 3 và chân 2 của RP2 ≈ 0 Ω). RP1 về nhỏ nhất (chân 1–chân 2 ≈ 0 Ω).
- Cấp điện, cho tín hiệu **trong dải** (xem dưới), **tăng RP1 trước** (không tăng RP2: tầng B nhân sai số DC của tầng A
  lên tới 12 lần) cho tới khi U1 = **1,5–1,8 Vpp** dạng sin, không bị xén.
- Sau khi cấp điện chờ ~5 s cho tụ C15 ổn định (hằng số thời gian tới ~1 s với R37 lớn) [TÍNH].

Tín hiệu trong dải = tần số ≥ 20 Hz, chọn một:
- quay bằng khí nén, tốc độ ổn định ≥ ~1 400 RPM (23 Hz với ppr 1) đọc trên máy đo độc lập — cùng tốc độ dùng ở M3;
- hoặc cầu giả + nguồn tín hiệu như M4(a), 100–700 Hz, chỉnh để U3 = A_nut.

**Không chỉnh độ lợi khi quay tay (~1 Hz)** [TÍNH]: C15 với R37‖R35 là bộ lọc thông cao có góc 0,15–3,4 Hz tùy R37, nên ở
1 Hz U1 chỉ còn 0,28 / 0,53 / 0,80 / 0,94 / 0,99 lần giá trị trong dải (R37 = 4,7k / 10k / 22k / 47k / 100k). Chỉnh 1,6 Vpp ở
1 Hz với R37 = 4,7k / 10k / 22k cho 5,7 / 3,0 / 2,0 Vpp khi động cơ chạy → LM358 lại bị xén (lỗi P1). Ở ≥ 20 Hz sai lệch
≤ 3 %, kể cả sau W2(a).

Vì sao 1,5–1,8 Vpp: LM358 chỉ lên tới ~V+ − 1,2…1,5 V (datasheet) → còn ~+1,0…1,3 V trên VREF khi +5V = 5,0 V.
Đo: DSO tại U1, DC 0,5 V/div, 20 ms/div khi có tín hiệu trong dải; rồi khi đứng yên.
**Đạt:** U1 là sin 1,5–1,8 Vpp, đỉnh tròn (không phẳng), tâm trong khoảng VREF ± 0,1 V; nhiễu khi đứng yên < 30 mVpp
(nhỏ hơn nhiều so với nửa độ trễ ~0,16 V của M3).
**Không đạt** (luôn đo với tín hiệu trong dải): RP1 tối đa vẫn < 1,5 Vpp → giảm R37 một nấc; đỉnh bị phẳng → giảm RP1;
**đỉnh vẫn phẳng khi RP1 = 0 → tăng R37 một nấc** (A_nut thật lớn hơn số đã đọc — đo lại A_nut theo M0.3).

### W2 — Bỏ sai số DC của tầng B (bắt buộc trước M3)

Thay đổi, chọn một:
- (a) Tụ **4,7 µF** không phân cực (gốm X7R ≥ 10 V hoặc film) nối tiếp với R34 (nhấc chân R34 phía U18 chân 1). Thông cao
  3,4 Hz [TÍNH], nối tiếp với C15 (C15: 0,15–3,4 Hz tùy R37). Hai bộ thông cao nối tiếp: khi U1 = 1,6 Vpp trong dải, ở
  ~1 Hz (quay tay) U1 chỉ còn 0,13–0,45 Vpp [TÍNH], dưới hoặc chỉ nhỉnh hơn độ trễ ~0,31–0,33 V của M3 → sau W2(a) mọi phép kiểm
  U1/U2 làm với tín hiệu trong dải (M2), không quay tay.
- (b) Thay U18 bằng op-amp kép CMOS rail-to-rail cùng sơ đồ chân SOIC-8 (loại MCP6002 / TLV9002 — kiểm datasheet: sơ đồ
  chân, điện áp nguồn tối đa ≥ 5,5 V).

Đo: đồng hồ DC tại U1 và U14, khi đứng yên, sau 10 s.
**Đạt:** |U1 − VREF| ≤ 50 mV ở đúng vị trí RP1/RP2 cuối cùng.
**Không đạt sau (a):** làm (b).

### M3 — Trễ và ngưỡng comparator

Cần: W2 đạt.
Thay đổi:
- R36 470 kΩ → **100 kΩ**.
- Ngắt con chạy RP3 khỏi net VTH_RPM (nhấc chân 2 của RP3, hoặc tháo RP3).
- **10 kΩ** từ VREF tới VTH_RPM — tiện nhất là hàn giữa hai testpoint U14 (TP_VREF) và U21 (TP_VTH_RPM).
- **330 kΩ** từ VTH_RPM xuống GND — có thể hàn song song với C16. Giữ C16 100 nF.

Kỳ vọng [TÍNH]: U21 = VREF × 330/340 ≈ 0,97 × VREF (2,43 V khi VREF = 2,50 V); VREF giảm ~17 mV do tải 340 kΩ (không
sao, VTH bám theo VREF). Điểm lật quy về U1: lên ở VREF + ~0,16 V, xuống ở VREF − ~0,16 V (tính: +0,16…+0,17 /
−0,15…−0,16 V tùy VOL và R10); độ trễ ~0,31–0,33 V ≈ 20 % biên độ U1.
Đo:
1. Đồng hồ: U21 và U14.
2. DSO tại U2 (board ECU đang nối — U2 chỉ có mức logic khi có pull-up R10), đứng yên 60 s, ESC starter có pin: không có cạnh.
3. Quay bằng khí nén ổn định ≥ ~1 400 RPM (tín hiệu trong dải, M2): U2 có đúng 1 xung cho mỗi chu kỳ tại U3, độ rộng
   40–60 % chu kỳ. Không kiểm bằng quay tay (W2(a): U1 ở ~1 Hz quá nhỏ, thiếu xung dù mạch đúng).
4. Firmware: đứng yên → `REDGE=0`, `SIG=NONE`; quay bằng khí nén ổn định ≥ ~1 400 RPM (mục 4) → `SIG=OK`, `RQ` ≥ 90.
5. Nếu tách được starter khỏi trục (như M0.4c): starter chạy bằng ESC 1100–1300 µs, trục đứng yên, 30 s → không có cạnh
   tại U2, `REDGE=0`, `SIG=NONE`.

**Đạt:** điểm 1–4, và điểm 5 khi làm được.
**Không đạt:** rung ở trạng thái nghỉ → kiểm lại nhiễu U1 (M2) và |U1 − VREF| (W2); thiếu xung ở ≥ ~1 400 RPM → đo U1 lúc
đó, < 1,5 Vpp thì quay lại M2; có cạnh ở điểm 5 → kiểm |U1 − VREF| (W2), nhiễu U1 khi starter chạy và đi dây (M4b); nếu
đo lại tỉ số tại U3 của M0.4 mà không đạt → biện pháp cơ khí của M0.4.
Firmware sau bước này: `set rpmedge falling` (cạnh xuống do transistor LMV393 kéo, nhanh hơn), `set ppr <kết quả M0.3>`,
`set rpmfilter` theo mục 9. Kiểm tổng cạnh / tổng xung hợp lệ ≈ 2,0 (mục 4): `rpmreset` khi starter tắt, quay khí, rồi đọc
`rpmdetail`.

### M4 — Giới hạn băng thông trước comparator

Thay đổi:
- **100 pF** (C0G) song song R38+RP1 = giữa U18 chân 2 và chân 1.
- **220 pF** (C0G) song song R33+RP2 = giữa U18 chân 6 và chân 7.
- C19 1 nF → **4,7–6,8 nF** (giữa U20 chân 4 và chân 1).
- Giữ C2 4,7 nF.

Kỳ vọng [TÍNH]: cực tầng A 10,5–31 kHz, tầng B 6,0–36 kHz, đầu vào 17–24 kHz (trở cầu 1,2 kΩ + R41 + R42), C2 ~3,7 kHz.
Tín hiệu còn lại tại comparator: ≥ 0,73 ở 152 000 RPM (2,53 kHz) và ≥ 0,61 ở 200 000 RPM (3,33 kHz) trong trường hợp
xấu nhất (RP1/RP2 tối đa, C19 6,8 nF) → 1,5 Vpp ở U1 còn ≥ 0,9 Vpp, gần 3 lần độ trễ 0,32 V. Gợn ESC 16 kHz còn ≤ 0,15.
Đo (nếu có máy phát tín hiệu, hoặc một board ESP32/Arduino thứ hai phát xung vuông LEDC):
- (a) Cầu giả như M0.5(a) (tắt nguồn khi thay); nguồn tín hiệu qua tụ 1 µF (gốm) + 47 kΩ vào U13 (SENSOR_P); GND của máy
  phát / board phát xung nối U15 (TP_GND) của board cảm biến. Chỉnh biên độ (hoặc điện trở nối tiếp) để U3 ≈ A_nut. Quét
  30 Hz → 3,4 kHz. `rpmreset` trước khi quét.
- (b) Lặp lại (a) khi ESC starter chạy không tải đặt cạnh bàn thử (`rpmreset` trước khi bật starter — bị từ chối khi
  starter chạy; ở mỗi tần số đọc tổng đếm bằng `rpmdetail` ở đầu và cuối, lấy hiệu).
**Đạt:** ở mọi tần số `SIG=OK` và `RPM` = 60 × f / ppr (± 1 %); tổng cạnh / tổng xung hợp lệ ≈ 2,0; U1 không có đỉnh phẳng
ở 700 Hz và 2,5 kHz (DSO tại U1); ở (b) không phát sinh thêm cạnh (số đoạn bị loại ≈ 0).
Không có nguồn tín hiệu thì dải trên tốc độ quay khởi động chưa được kiểm — ghi rõ trong nhật ký.

### W1 — Lọc nguồn board cảm biến (tùy chọn)

Khi nào: ngay sau M1 nếu M0.5(b) cho thấy tone theo nguồn; nếu không thì sau M4.
Thay đổi: cắt +5V giữa J_RPM_OUT1 chân 1 và net +5V của board cảm biến, chèn **22 Ω**; thêm **220 µF** low-ESR (≥ 10 V)
từ +5V xuống GND cạnh C24.
Kỳ vọng [TÍNH]: góc lọc ~27 Hz; sụt 0,13–0,20 V ở 6–9 mA → U16 ≈ 4,8–4,9 V.
Đo: U16 DC; DSO AC tại U16 khi bật/tắt relay glow (pin glow rút), van (không dầu) và khi ghi SD.
**Đạt:** bước nhảy/gợn < 10 mVpp; **sau đó đo lại U1**: vẫn không bị xén (W1 làm giảm khoảng trống của LM358). Nếu bị
xén → giảm RP1 về ~1,5 Vpp hoặc làm W2(b).

## 6. Bảng chọn R37 theo biên độ đo

U1 (Vpp) = A_nut × 2 × (51 kΩ + RP1) / R37 khi RP2 = 0 [TÍNH] — độ lợi trong dải (≥ 20 Hz); ở tần số thấp hơn C15 (và
W2(a)) làm U1 nhỏ đi, xem M2. R37 = 102 kΩ × A_nut cho U1 = 1,0 Vpp khi RP1 = 0; RP1 nâng tiếp lên 1,5–1,8 Vpp.

| A_nut tại U3 (Vpp) | R37 | U1 khi RP1 = RP2 = 0 | RP1 cần cho 1,5 / 1,8 Vpp |
|---|---|---|---|
| 1,2 | 100–120 kΩ | 1,22 / 1,02 Vpp | 11,5–24 kΩ / 24–39 kΩ |
| 0,5 | 47–51 kΩ | 1,09 / 1,00 Vpp | 19,5–25,5 kΩ / 33,6–40,8 kΩ |
| 0,2 | 22 kΩ | 0,93 Vpp | 31,5 kΩ / 48 kΩ |
| 0,1 | 10 kΩ | 1,02 Vpp | 24 kΩ / 39 kΩ |
| 0,05 | 4,7 kΩ (giá trị hiện tại) | 1,09 Vpp | 19,5 kΩ / 33,6 kΩ |

Giá trị nằm giữa hai dòng: chọn điện trở chuẩn gần nhất, kiểm tra RP1 cần = U1_mục_tiêu × R37 / (2 × A_nut) − 51 kΩ phải
nằm trong 0–100 kΩ.

## 7. Quy tắc D1 (và D2/D3)

- **Không bao giờ lắp zener 3,3 V hoặc TVS có điện áp đánh thủng ~3,3 V** ở D1. Qua R10 + R2 chỉ có vài chục tới vài
  trăm µA, zener 3,3 V nằm ở vùng gối mềm và kéo mức cao xuống ~2 V [ĐO: 1,84–2,06 V]. Linh kiện cũ không hỏng — sai là
  ở cấu hình.
- Ngõ ra comparator là open-drain, pull-up duy nhất lên 3V3: không có đường nào đưa 5 V tới GPIO33 khi đi dây đúng.
- Lựa chọn đúng:
  1. Để trống (bảo vệ = R2 + diode kẹp nội của ESP32).
  2. Diode ESD rò thấp: VRWM ≥ 3,6–5 V và IR ≤ 1 µA ở 3,3 V (kiểm datasheet trước khi mua).
  3. BAT54S kẹp về hai đường nguồn: chân chung vào GPIO33 (sau R2), một đầu xuống GND, một đầu lên 3V3 (kiểm sơ đồ chân
     theo datasheet).
- D2/D3 trên ngõ vào RC (cùng loại "TVS/Zener 3.3V", sau R30/R31 3,3 kΩ): cùng quy tắc nếu sau này dùng cổng RC
  (firmware hiện không đọc GPIO34/35).

## 8. Nghiệm thu cuối

Điều kiện: động cơ trên giá, không nhiên liệu, rút pin glow, dashboard nối, ghi SD bật, `rpmreset` và `rpmdetail on` trước
khi bật starter (cả hai bị từ chối khi starter đang chạy), máy đo tốc độ độc lập chiếu vào đai ốc trục.

| Bước | Làm | Đạt khi |
|---|---|---|
| A1 Đứng yên | 60 s, mọi ngõ ra tắt, ESC starter có pin ở 1000 µs; bật/tắt relay glow và van vài lần | `SIG` không bao giờ = `OK`; `RPM=0`; `REDGE=0` (cạnh lẻ khi đóng/ngắt relay phải ghi lại và tìm nguyên nhân) |
| A2 Quay có tải | starter 1100 → 1200 → 1300 → 1400 µs, mỗi bước ≥ 10 s | ở mỗi bước ổn định: `RPM` lệch ≤ ±2 % so với máy đo độc lập; `SIG=OK` ở mọi khung (chỉ cho phép `STALE` ngắn lúc đổi bước); `RQ` ≥ 90; số đoạn bị loại không tăng theo công suất starter; tổng cạnh / tổng xung hợp lệ của từng bước ≈ 2,0 (đọc tổng đếm bằng `rpmdetail` ở ranh giới mỗi bước, số của bước = hiệu hai lần đọc liên tiếp). Bước nào máy đo độc lập < ~1 400 RPM thì `SIG` có thể chưa `OK` (gần ngưỡng bắt, mục 4): ghi lại, không tính là lỗi mạch |
| A3 Trôi dừng | tắt starter | `RPM` giảm đều theo máy đo tới khoảng 350–500 RPM, rồi `SIG` chuyển thẳng `OK` → `NONE` (có thể không thấy `STALE`; dưới dải đo, mục 4); không có `OK` lúc đứng yên |
| A4 Kiểm `ppr` | so sánh A2 | tỉ số firmware/máy đo = 1,00 ± 0,02; nếu ≈ 2 hoặc ≈ 0,5 → quay lại M0.3 / `set ppr` |
| A5 Log SD | mở file CSV của lần chạy | cột `sig` khớp với quan sát; cột `rpm` trống khi không hợp lệ |
| A6 Dải cao | kết quả M4 | đạt, hoặc ghi rõ "chưa kiểm tra trên tốc độ khởi động" |

Chỉ khi A1–A4 đạt mới dùng RPM để ra quyết định khi chạy có nhiên liệu (bảo vệ quá tốc E06, mất tín hiệu E07).

## 9. Cài đặt firmware sau khi sửa

- `set ppr <n>`: số chu kỳ mỗi vòng đo ở M0.3 (dự kiến 1), xác nhận lại ở A4. **Khuyến nghị `set ppr 1`**, trừ khi dao
  động ký cho thấy hai xung gần bằng nhau, cách đều (±15 %) mỗi vòng ở nhiều tốc độ (xem M0.3).
- `set rpmedge falling`.
- `set maxrpm <giới hạn>` trước, rồi `set rpmfilter <µs>`. `rpmfilter` = độ rộng xung tối thiểu: đoạn cao/thấp ngắn hơn
  bị bỏ qua (chống rung cạnh). Firmware nhận 20–250 µs nhưng tự kẹp về **0,30 × 60 000 000 / (maxrpm × 1,15 × ppr)** và
  báo lại, để xung có độ rộng ≥ 30 % chu kỳ vẫn qua được ở 1,15 lần giới hạn quá tốc:

  | maxrpm | ppr 1 | ppr 2 |
  |---|---|---|
  | 152 000 | 102 µs | 51 µs |
  | 160 000 | 97 µs | 48 µs |

  (firmware làm tròn xuống µs nguyên)

  Đặt bằng hoặc thấp hơn giá trị kẹp. Giá trị cũ 450 µs lưu trong NVS sẽ bị kẹp khi khởi động (có thông báo).
- Xác nhận bằng `getcfg`: `PPR=`, `RPM_FILTER=`, `RPM_EDGE=`.
- `set rpmcal on|off` không còn tác dụng (firmware trả lời `RPM CAL: no-op`); `rpmlearn` đã bỏ.

## 10. Giá trị kỳ vọng tại testpoint sau khi sửa

| Điểm đo | Điều kiện | Kỳ vọng |
|---|---|---|
| U16 TP_5V | nghỉ; bật/tắt relay, van | 4,94–5,12 V (4,8–4,9 V nếu có W1); bước nhảy < 10 mVpp nếu có W1 |
| U14 TP_VREF | bất kỳ | ≈ U16/2, trừ ~17 mV do tải của M3; phẳng |
| U21 TP_VTH_RPM | bất kỳ | ≈ 0,97 × VREF |
| U13/U12 SENSOR_P/N | đứng yên | mỗi chân ~2,5 V |
| U3 TP_INA_OUT | quay tay (DSO ghép DC) hoặc quay khí, starter không điện | VREF ± ~0,15 V DC; biên độ = A_nut, đúng `ppr` chu kỳ/vòng |
| U3 | chỉ rotor starter quay | < A_nut/10 và < A_nut/(2p) |
| U1 | tín hiệu trong dải: quay khí ổn định ≥ ~1 400 RPM, hoặc cầu giả + nguồn tín hiệu 100–700 Hz (M2) | sin 1,5–1,8 Vpp, tâm VREF ± 0,05 V; nghỉ < 30 mVpp. Quay tay (~1 Hz) cho U1 nhỏ hơn nhiều (C15, W2(a)) — không dùng để đánh giá |
| U2 TP_RPM_OUT (ECU nối) | starter chạy một mình, tách khỏi trục, trục đứng yên (nếu làm được) | không có cạnh (M3 điểm 5) |
| U2 TP_RPM_OUT (ECU nối) | nghỉ 60 s, ESC starter có pin | không có cạnh |
| GPIO33 | quay | 0 / 3,3 V, mức cao ≥ 3,1 V, mức thấp ≤ 0,4 V, 1 xung mỗi chu kỳ U3 |

## 11. Các chỉ dẫn cũ không còn đúng

`BringUp_Logs/` (file đo/log thô giữ nguyên, chỉ phần diễn giải trong đó không còn đúng):
- `RPM_DSO152_measurements_20260719.txt`: "sóng sin… cảm biến + INA OK" — vết 0,74 Vpp có Vrms 0,03 V (một sin 0,74 Vpp
  phải có ~0,26 V rms → đó là gai thưa, không phải sin); vết 1,21 Vpp / 0,45 Vrms khớp với một sin (~33 Hz như U1 cùng
  lần đo) nhưng chỉ số "cyc 0.2 ms" (5 kHz) khi quay tay là lỗi đo tự động → chưa xác nhận. Không dùng hai số này để chọn
  độ lợi; đo lại ở M0.3. "LM358 bão hòa thành sóng vuông là BÌNH THƯỜNG" — sai, đó chính là lỗi P1.
  "D1 sai/hỏng, lắp lại TVS 3.3V đúng loại" — sai, xem mục 7. Mức nghỉ U1 có hai lần đo khác nhau (2,05–3,15 V và
  2,45–2,68 V): nhiễu nghỉ thay đổi. Lúc đo, GPIO33 nghỉ ở mức cao ổn định (VTH thấp hơn mức nghỉ U1 khi đó).
- `RPM_TEST_STARTER_log_20260719_run2.txt`: "kết luận NHIỄU EMI" cho việc ghim 1500 — không được ủng hộ: các giá trị ổn
  định 1500/750/500/375/300/250/188/136/94 RPM ứng với chu kỳ 40/80/120/160/200/240/320/440/640 ms =
  1/2/3/4/5/6/8/11/16 × 40,0 ms. "1500 ghim cứng" = 1 cạnh mỗi khe 40 ms của bản test khi đó. Riêng 5 dòng khi ESC chạy
  (1250–1300 µs; dòng 74, 80, 84, 85, 88 của file) không thuộc lưới 40 ms: 106 952 / 365 854 / 260 870 / 240 964 RPM
  (hai cạnh cách nhau 0,56 / 0,16 / 0,23 / 0,25 ms) và 1507 RPM; cả năm có 4 cạnh thô thay vì 3, `NOISE=NOISY` → có cạnh
  thừa dưới 1 ms khi ESC chạy — rung cạnh (thiếu trễ, P1) hay nhiễu từ starter/ESC: chưa xác định, kiểm ở M0.4, M0.6, M4(b).
  Phần trôi dừng khi ESC tắt (dòng 93–104) sạch. Chuỗi mạch chưa từng được kiểm trên 1500 RPM. "Thêm tụ lọc tại GPIO33" —
  chỉ ≤ 1 nF (M1).
- Bảng bring-up trong `BringUp_Logs/README.md` đã được sửa theo tài liệu này.

`REFERENCES/Documentation/Legacy_TestV1/COMMISSIONING_GUIDE.md`, Giai đoạn 2 (tài liệu cũ, không sửa trực tiếp) — thay
bằng tài liệu này. Các điểm sai so với netlist:

| Tài liệu cũ nói | Đúng là |
|---|---|
| INA826 "Gain = 1 + 100k/2.7k ≈ 38×, REF=GND, V+ pin6=VREF"; testpoint U3 "×38" | G = 1 + 49,4k/2,7k = 19,3; chân 6 là REF nối VREF; +VS chân 8 = +5V |
| "C15 + R35 + R37 — AC coupling + LPF" | lọc thông CAO 3,4 Hz |
| RP1 = OFFSET, chỉnh tâm sóng về 2,5 V (bước A3) | RP1 nối tiếp R38 trong hồi tiếp tầng A: chỉnh ĐỘ LỢI; độ lợi DC tầng A chỉ 1,05–1,15 → RP1 không dời tâm được |
| A4: vặn RP2 để đạt 1–2 Vpp | độ lợi sau INA tối thiểu 21,7: nếu INA_OUT ≥ ~0,17 Vpp thì luôn xén; các thiết lập đã ghi đều xén → đổi R37 (M2) |
| "1 xung sạch mỗi cực nam châm"; mất 1 cực → RPM bằng nửa | nam châm từ hóa ngang + KMZ10A tuyến tính → 1 chu kỳ/vòng; đo số chu kỳ/vòng ở M0.3 |
| Xén gây xung đôi / RPM giả cao | xung đôi do thiếu trễ so với nhiễu (P1); khi VTH đặt sát mức xén, nhiễu trên đỉnh phẳng cũng gây xung đôi |
| A5: tăng RP3 tới khi mất xung, lùi 1/4 vòng | đặt VTH sát trần LM358 → mất xung ở tốc độ cao; thay bằng M3 (VTH từ VREF) |
| TP_RPM_OUT "Digital 0/5V"; "D1 TVS kẹp không vượt 3.3V, thấy 5V → D1 lỗi" | ngõ ra open-drain, pull-up duy nhất lên 3V3 trên board ECU → 0/3,3 V và chỉ khi nối ECU; 5 V không thể xuất hiện; D1 là nguyên nhân mất xung (mục 7) |
| "Thêm tụ 100nF tại GPIO33" | ≤ 1 nF sau R2, cùng R10 2,2 kΩ (M1); 100 nF cắt tín hiệu trên ~17 000 RPM |
| Nam châm cách ~5 cm, "đã kiểm chứng đủ biên độ" | chủ dự án xác nhận 3–4 cm, không có vách kim loại; biên độ chưa được đo đúng → M0.3 |

`JETENGINE_ECU_DESIGN_REFERENCE.md` mục 5.1 (lọc RC 160 Hz sau INA826) — đã sửa: 160 Hz chỉ còn 0,22 tín hiệu ở tốc độ
không tải (42 000 RPM) và 0,06 ở 152 000 RPM [TÍNH]; dùng M4.

## 12. Còn chưa biết — phải đo

- A_nut, số chu kỳ mỗi vòng (M0.3).
- Loại starter (inrunner/outrunner), số cặp cực p, biên độ từ trường tại cảm biến (M0.4).
- Nguồn gốc tone 2,5–3,3 kHz (M0.5).
- VTH đang đặt (U21 chưa từng được đo) và D1 hiện có lắp hay không (M0.1).
- Linh kiện thực lắp ở U18 (BOM ghi cả LM358 và LMV358; trần 3,82 V khớp LM358).
- Điện trở cầu của KMZ10A đang dùng (datasheet 0,8–1,6 kΩ) — ảnh hưởng nhẹ tới góc lọc C19.
