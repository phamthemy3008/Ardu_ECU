# BringUp_Logs — Nhật ký bring-up phần cứng

Thư mục lưu các log/đo đạc thực tế trong quá trình đưa mạch vào vận hành
(hardware bring-up), dùng làm tham chiếu cho lần sau và cho việc debug.
Các file `.txt` là dữ liệu thô, giữ nguyên; phần "kết luận" viết trong đầu các file đó đã được xem lại
ngày 2026-12-06 — xem mục "Đọc lại" bên dưới và `../RPM_FRONTEND_REWORK.md`.

| File | Nội dung |
|------|---------|
| `RPM_TEST_STARTER_log_20260719.txt` | Log Serial firmware `TEST_STARTER` quét PWM 1000→1220µs, đọc RPM/NOISE/STAB sau khi tháo D1 |
| `RPM_TEST_STARTER_log_20260719_run2.txt` | Run 2: quét rộng 1150→1300µs + coast-down (kết luận "EMI" cho việc ghim 1500 RPM trong file không được số liệu ủng hộ; 5 dòng có cạnh thừa < 1 ms khi ESC chạy — xem dưới) |
| `RPM_DSO152_measurements_20260719.txt` | Số đo DSO152 từng tầng mạch RPM (TP_5V, INA_OUT, LMV358_OUT, RPM_OUT, GPIO33) |

## Bài học chốt lại (bring-up RPM) — sửa ngày 2026-12-06

- **D1 không hỏng — sai là cấu hình.** Mọi zener 3,3 V (hoặc TVS có điện áp đánh thủng ~3,3 V) ở GPIO33 sau pull-up
  R10 10k + R2 1k đều kéo mức cao xuống ~2 V (đo: 1,84–2,06 V, dưới VIH 2,475 V của ESP32); tháo D1 thì GPIO33 lên 3,36 V.
  **Không lắp lại zener/TVS 3,3 V.** Để trống, hoặc diode ESD rò thấp (VRWM ≥ 3,6–5 V, IR ≤ 1 µA), hoặc BAT54S kẹp về
  3V3/GND. Chi tiết: `../RPM_FRONTEND_REWORK.md` mục 7.
- **"RPM ghim 1500 khi ESC chạy = nhiễu EMI" là chẩn đoán chưa được chứng minh.** Các giá trị RPM ổn định trong run 2 ứng
  với chu kỳ là bội số nguyên của 40,0 ms (1500/750/500/375/300/250 RPM = 1/2/3/4/5/6 × 40 ms; 188/136/94 RPM = 8/11/16 × 40 ms):
  đó là giới hạn đếm của bản `TEST_STARTER` khi ấy, kể cả lúc ESC đã tắt — "ghim 1500" không phải tốc độ thật và không phải
  dấu hiệu EMI. Riêng 5 dòng khi ESC đang chạy (1250–1300 µs; dòng 74, 80, 84, 85, 88 của file log) không thuộc lưới này:
  106 952 / 365 854 / 260 870 / 240 964 RPM (hai cạnh cách nhau 0,16–0,56 ms) và 1507 RPM, cả năm có 4 cạnh thô thay vì 3,
  `NOISE=NOISY`. Tức là khi ESC chạy có cạnh thừa dưới 1 ms — có thể là rung cạnh (comparator thiếu trễ) hoặc nhiễu từ
  starter/ESC, nguồn gốc chưa xác định. Mạch chưa từng được kiểm trên 1500 RPM. Đi dây gọn (xoắn RPM_OUT với GND, tách xa dây
  motor) vẫn nên làm, nhưng việc cần làm trước là đo theo `../RPM_FRONTEND_REWORK.md` (M0).
- **Lọc tại GPIO33: tối đa 1 nF**, đặt sau R2, kèm R10 đổi 10k → 2,2k. **Không dùng 100 nF**: với 11 kΩ, mức cao cần
  ~1,5 ms để vượt VIH → mất tín hiệu trên ~17 000 RPM, thấp hơn tốc độ không tải.
- **LM358 (U18, testpoint U1/TP_LMV358_OUT) bị xén thành sóng vuông KHÔNG phải bình thường** — đó là lỗi chính: độ lợi
  419…7439 lần làm mạch thành bộ dò điểm qua 0 với độ trễ chỉ ~70 mV, nhiễu nào cũng thành xung. Sau khi sửa, U1 phải là
  sóng sin 1,5–1,8 Vpp không bị xén (giảm độ lợi bằng R37, xem M2).
- **Trần output U1 chỉ ~3,1–3,8 V dù VCC ≈ 5 V là đặc tính LM358** (tầng ra không rail-to-rail; BOM ghi giá trị LM358, mã
  LMV358 — tên testpoint `TP_LMV358_OUT` dễ gây nhầm). Không vặn RP2 để "kéo cao hơn".
- **Trimpot 3296, 25 vòng**: RP1 = độ lợi tầng A (không phải offset), RP2 = độ lợi tầng B, RP3 = ngưỡng comparator lấy từ
  +5V. Kế hoạch sửa bỏ RP3 và lấy ngưỡng từ VREF (M3).

## Đọc lại các số đo DSO 2026-07-19 (không sửa file gốc)

- INA_OUT "0,74 Vpp sin": Vrms chỉ 0,03 V — một sin 0,74 Vpp phải có ~0,26 V rms → đây là gai thưa, không phải sin.
- INA_OUT "1,21 Vpp, cyc 0,2 ms": Vrms 0,45 V khớp với một sin (~33 Hz như U1 cùng lần đo), nhưng "cyc 0,2 ms" khi quay tay
  là lỗi đo tự động → biên độ nam châm thật chưa được xác nhận; đo lại ở M0.3 trước khi chọn độ lợi.
- U1 khi đứng yên có hai lần đo khác nhau (2,05–3,15 V và 2,45–2,68 V): nhiễu nghỉ thay đổi theo lần đo.
- GPIO33 khi đứng yên ở mức cao ổn định (1,84–1,99 V, có D1): lúc đó ngưỡng VTH thấp hơn mức nghỉ của U1. Giá trị VTH (U21)
  chưa từng được ghi.

Quy trình hiệu chỉnh/sửa mạch RPM: `../RPM_FRONTEND_REWORK.md`. Giai đoạn 2 của
`REFERENCES/Documentation/Legacy_TestV1/COMMISSIONING_GUIDE.md` (tài liệu TestV1 cũ) không còn dùng cho mạch RPM — danh
sách các điểm sai ở mục 11 của tài liệu mới.
Nối đất cặp nhiệt EGT và glow plug: `../EGT_GLOWPLUG_GROUNDING.md`.
