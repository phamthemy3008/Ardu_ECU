# Tài Liệu Tham Khảo Thiết Kế ECU Động Cơ Phản Lực (Enjet E86)

> **Ghi chú 2026-12-06:** đây là tài liệu ý tưởng thiết kế ban đầu. Phần cứng thực tế theo netlist
> `PROJECT_CURRENT/Hardware/ECU_JET_20260723.net`; các mục 1.1, 2.1, 2.2, 3.1, 3.2, 4.2, 5.1, 5.2 và 6 đã được sửa cho khớp.
> Firmware `ECU_ManualV1` hiện điều khiển bằng tay (không có chu trình khởi động tự động như mục 4); giới hạn EGT/RPM thực
> tế do lệnh `set egtmax` / `set pegtmax` / `set maxrpm` đặt. Xem thêm `RPM_FRONTEND_REWORK.md` và
> `EGT_GLOWPLUG_GROUNDING.md`.

## Tổng Quan Dự Án

Tự chế hệ thống ECU (Engine Control Unit) cho động cơ phản lực mini **Enjet E86** — một thử thách lớn về cả phần cứng lẫn lập trình phần mềm. Động cơ này quay tối đa **152.000 RPM** và nhiệt độ buồng đốt có thể vượt quá **700°C**.

---

## 1. Khối Điều Khiển Motor Đề (Starter)

### 1.1 Vấn Đề Khởi Động Hiện Tại

Mạch ECU hiện tại gặp vấn đề khi khởi động:
- **Lỗi reset** xảy ra ở mức xung **~1465µs** (motor tải nặng từ cánh nén)
- **Nguyên nhân (giả thuyết)**: ESC BLHeli_S 30A được thiết kế tối ưu cho Drone (phản xạ nhanh, thay đổi tốc độ tức thì), nhưng khi tải là cánh nén (compressor) tải nặng tăng dần theo tốc độ → sốc dòng, sụt áp pin, reset vi điều khiển
- **Chưa được đo xác nhận**: firmware hiện bật lại bộ phát hiện sụt áp (brown-out) và in `EV:BOOT|RST=<lý do>` khi khởi động — xem `RST=BROWNOUT` hay lý do khác trước khi kết luận; đo 5 V tại U10 và 3V3/EN của module ESP32 bằng máy hiện sóng trong lúc tăng ga starter

### 1.2 Cải Thiện ESC Firmware

Cần nạp lại firmware BLHeli_S trên ESC đề bằng mạch CH340 + cáp 3 dây (GND, TXD, RXD):

| Tham số | Giá trị | Lý do |
|---------|---------|------|
| **Startup Power (Công suất khởi động)** | 0.125 – 0.25 (rất thấp) | Motor khởi động từ từ, không bị sốc dòng |
| **Motor Timing** | High | Giữ từ trường tối ưu khi tốc độ thấp |
| **Acceleration** | Slope Medium–High | Tăng ga nhẹ nhàng thay vì bốc |
| **Brake on Stop** | Enabled | Giữ motor dừng lại, tránh quay ngoài ý muốn |

### 1.3 Thuật Toán Tăng Xung PWM (Ramping Log) Trong Firmware ECU

**Bắt buộc**: Không được cho xung PWM nhảy thẳng từ 1000µs lên 1450µs — phải tăng dần từng bước nhỏ:

```
Ví dụ: Tăng mượt từ 1000µs → 1450µs
  Mỗi 10 ms: +1µs
  → Thời gian tổng: (1450 - 1000) × 10 = 4500 ms = 4.5 giây
  
Hoặc thậm chí chậm hơn nữa:
  Mỗi 20 ms: +1µs → 9 giây để lên tới 1450µs
```

**Lợi ích**:
- Motor có thời gian để **thắng lực cản cánh nén khí**
- Dòng điện tăng dần → không sốc, không sụt áp
- Pin cấp nguồn ổn định, vi điều khiển không reset

**Pseudocode**:
```cpp
void startMotor() {
  unsigned long lastStep = millis();
  int targetUs = 1450;
  int currentUs = 1000;
  
  while (currentUs < targetUs) {
    unsigned long now = millis();
    if (now - lastStep >= 10) {  // Mỗi 10ms tăng 1us
      currentUs++;
      escWriteUs(currentUs);
      lastStep = now;
    }
  }
}
```

---

## 2. Các Khối Cảm Biến Bắt Buộc Trên Mạch ECU

### 2.1 Khối Đo Tốc Độ Vòng Quay (RPM Sensor)

**Phần cứng**:
- Loại cảm biến: **cảm biến từ trở AMR KMZ10A** (đang dùng) hoặc **cảm biến quang học (Infrared)**
- Vị trí đặt: **Mũi động cơ** (phía trước cánh nén), nam châm gắn ở đai ốc trục, cách cảm biến ~3–4 cm
- Phương pháp: Đếm số vòng quay (nam châm/vạch sơn trên trục)
- **Mạch xử lý hiện tại**: KMZ10A (U17) + INA826 (U20, G = 19,3) + LM358 (U18, hai tầng khuếch đại; đầu vào ghép AC qua C15, tầng thứ hai ghép DC; RP1/RP2 chỉnh độ lợi) + LMV393 (U19, comparator, ngõ ra open-drain) → cáp → R10 pull-up 3V3 + R2 → GPIO33
- Mạch hiện có độ lợi quá lớn và D1 kẹp sai mức; quy trình đo và sửa: `RPM_FRONTEND_REWORK.md`

**Nhiệm vụ trong ECU**:
1. **Đo RPM liên tục** = cơ sở feedback cho các quyết định điều khiển
2. **Điểm chuyển tiếp động cơ**:
   - Khi RPM đạt **~30.000 RPM** → buồng đốt đã bắt lửa tự duy trì
   - **Ngắt hoàn toàn xung cấp cho motor đề** (ESC nhận 1000µs = 0% throttle)
   - Kích hoạt **ly hợp một chiều** tự nhả (freewheel) → động cơ tự vận hành độc lập
3. **Giám sát an toàn**:
   - Nếu RPM không tăng sau 5–10 giây khởi động → **fail to ignite** → tắt toàn bộ

### 2.2 Khối Đo Nhiệt Độ Buồng Đốt (EGT - Exhaust Gas Temperature)

**Phần cứng**:
- Loại cảm biến: **Nhiệt điện cặp loại K (Thermocouple Type K)**, 2 dây, mối nối nóng nối vỏ (grounded junction — cần xác nhận)
- Phạm vi: 0–1300°C
- IC khuếch đại: **module MAX31855** (U6), giao tiếp SPI: CLK GPIO18, CS GPIO5, DO GPIO19 (mỗi đường qua 100 Ω)
- Vị trí: Ống xả động cơ, gần buồng đốt (vị trí có nhiệt độ cao nhất)
- Với đầu dò nối vỏ và glow plug một cực (dòng về qua thân máy), cách nối nguồn glow quyết định EGT đọc đúng hay báo lỗi: `EGT_GLOWPLUG_GROUNDING.md`

**Nhiệm vụ trong ECU**:
1. **Xác nhận bắt lửa thành công**:
   - Khi mở van nhiên liệu mồi (Bước 3), cảm biến EGT phải báo nhiệt độ tăng lên (>150°C) trong 2–3 giây
   - Nếu không → **tắt toàn bộ**, báo lỗi "Fail to Ignite"
2. **Giám sát Over-Temperature**:
   - Nếu EGT vượt quá **850°C** → **tắt bơm dầu ngay**, giảm tốc độ động cơ
   - Nếu vượt quá **900°C** → **shutdown khẩn cấp** để tránh hủy động cơ
3. **Tối ưu hiệu suất**:
   - Giữ EGT ở **vùng tối ưu 750–820°C** bằng cách điều chỉnh tốc độ bơm dầu

---

## 3. Khối Điều Khiển Bơm Nhiên Liệu (Fuel Pump) và Van Solenoid

### 3.1 Bơm Nhiên Liệu (Fuel Pump)

**Thông số**:
- Loại: Motor brushed (chổi than) nhỏ + hộp số giảm tốc
- Nhiên liệu: Kerosene, Diesel, hoặc Jet-A1
- Điều khiển: **Xung PWM** (tốc độ bơm ∝ duty cycle PWM)

**Mạch điều khiển trên ECU** (theo netlist):
- Bơm chạy qua một **ESC** ngoài (header U9 `ESC_PUMP`: 1 = GND, 2 = BEC 5V để trống, 3 = tín hiệu); ECU phát xung servo 1000–2000 µs (LEDC) từ **GPIO26** qua R20 220 Ω, R22 10 kΩ kéo xuống
- Không có cầu H/MOSFET công suất trên board ECU
- Đo dòng bơm: Có cảm biến dòng (Current Sensor) tùy chọn để báo hiệu tắc dầu (chưa có trên board)

**Thuật toán cấp dầu (Fuel Mapping)**:
```
Tốc độ bơm dầu (%) = f(RPM)
  
Vùng tua thấp (0 – 10.000 RPM):
  Bơm dầu rất ít (0–5%), tránh bị nghẹn
  
Vùng tua trung (10.000 – 30.000 RPM):
  Tăng tuyến tính theo RPM (5% → 50%)
  
Vùng tua cao (30.000 – 152.000 RPM):
  Bơm dầu cao (50% – 100%), tối ưu hoàn toàn
  
⚠️ Lưu ý: Nếu bơm quá nhiều khi tua còn thấp → động cơ bị nghẹn, lửa phụt
```

### 3.2 Cảm Biến Lưu Lượng Nhiên Liệu (Fuel Flow Sensor) — Closed-Loop Feedback

**Phần cứng**:
- Loại cảm biến: **ZJTM-04A-1.2** — turbine flow sensor dùng Hall effect (bánh turbine quay theo dòng chảy, nam châm trên turbine tạo xung mỗi vòng qua cảm biến Hall; KMZ10A của mạch RPM là cảm biến từ trở AMR, khác nguyên lý)
- Điện áp hoạt động: **3.5–24VDC**
- Ngõ ra: **NPN Pulse** (open-collector — bắt buộc phải có điện trở pull-up ngoài, xem sơ đồ dưới)
- Lưu lượng đo được: **0.05–1.5 L/phút**
- Vị trí lắp: **ngay sau bơm nhiên liệu, trước van solenoid dầu chính** — đo lưu lượng thực tế đã bơm ra, không phải suy đoán từ duty cycle PWM

**Dải tần số xung thực tế** (tính theo công thức hiệu chuẩn, xem bên dưới):
```
Tại Q_min = 0.05 L/phút  →  F = 190×0.05 − 5 = 4.5 Hz
Tại Q_max = 1.5  L/phút  →  F = 190×1.5  − 5 = 280 Hz

→ Dải tần số hoạt động: ~4.5 Hz – 280 Hz (tỷ lệ ~62 lần)
```

**Công thức hiệu chuẩn**:
```
F = 190 × Q − 5        (F: tần số Hz, Q: lưu lượng L/phút)

Suy ra dùng cho firmware:
Q = (F + 5) / 190

Số hạng −5: ngưỡng chết (dead-zone offset) — turbine cần lưu lượng tối
thiểu để thắng ma sát vòng bi trước khi bắt đầu quay, nên ở lưu lượng
rất thấp tần số đo được lệch khỏi quan hệ tuyến tính lý thuyết.
```

**GPIO dự kiến ban đầu: `PIN_FLOW = GPIO34`** — input-only, không có pull-up/pull-down nội. **Lưu ý:** trong netlist hiện tại GPIO34 đã nối vào cổng RC (RC chân 4 qua R30 3,3 kΩ + D3), GPIO35 vào RC chân 3. Khi thêm cảm biến lưu lượng phải chọn lại chân và cập nhật netlist; các chân chưa nối: GPIO4, GPIO21; GPIO36/GPIO39 cũng trống (input-only) nhưng cần đọc errata ESP32 trước khi dùng làm ngõ vào ngắt; GPIO0/12/15 là chân strapping, tránh dùng.

**Sơ đồ điện** — ngõ ra open-collector nên kéo lên **3V3** (không kéo lên 5 V), giống RPM_OUT → GPIO33 (R10 kéo lên 3V3 + R2 nối tiếp):

```
   UBEC 5V ──► ZJTM-04A-1.2 VCC          3V3 (ESP32)
                    │                        │
                   GND                  R_pullup (2,2k–10k)
                                             │
               OUT (NPN, open-collector) ────┼──► R_series (1K) ──┬──► GPIO (input)
                                                                  │
                                                     (tùy chọn) BAT54S kẹp về 3V3/GND,
                                                     hoặc diode ESD VRWM ≥ 3,6 V, IR ≤ 1 µA
   GND cảm biến ─────────────► GND chung toàn mạch
```

**Vì sao như vậy**:
- **R_pullup**: Ngõ ra NPN open-collector chỉ kéo được xuống GND (mức LOW) khi transistor dẫn; khi không dẫn, chân OUT thả nổi — bắt buộc điện trở kéo lên để có mức HIGH rõ ràng. Mức HIGH bằng điện áp của điểm kéo lên, không phụ thuộc nguồn 5 V của cảm biến → kéo lên 3V3 thì GPIO không bao giờ thấy 5 V, không cần kẹp áp
- **R_series (1K)**: giới hạn dòng vào diode kẹp nội của ESP32 khi có xung nhiễu trên dây
- **Không dùng zener/TVS 3,3 V** ở chân GPIO: với nguồn kéo lên vài kΩ, zener 3,3 V kéo mức cao xuống dưới ngưỡng VIH (đã đo được ~2 V trên mạch RPM — xem `RPM_FRONTEND_REWORK.md` mục 7)

⚠️ **Không cấp nguồn sensor từ 3.3V ESP32** — dưới ngưỡng tối thiểu 3.5V, sensor sẽ không hoạt động ổn định.

**Firmware — đo CHU KỲ giữa các xung (không đếm xung/cửa sổ cố định)**:

⚠️ Với dải tần **4.5–280 Hz** (chênh lệch ~62 lần giữa min/max), kiểu đếm xung trong cửa sổ cố định (ví dụ 200ms như dùng cho RPM tần số cao) **không phù hợp** — ở lưu lượng thấp (4.5Hz), cửa sổ 200ms chỉ bắt được 0–1 xung, độ phân giải quá thô và nhiễu số đếm rất lớn (sai số ±100% giữa các lần đo).

**Giải pháp đúng**: đo **thời gian giữa 2 xung liên tiếp** (period), rồi suy ra tần số tức thời `F = 1/period` — cách này cho độ phân giải tốt xuyên suốt cả dải tần thấp lẫn cao:

```cpp
#define PIN_FLOW 34   // input-only, external pull-up 10K (không dùng INPUT_PULLUP nội)

volatile unsigned long lastPulseUs = 0;
volatile unsigned long pulsePeriodUs = 0;   // thời gian giữa 2 xung gần nhất
volatile bool newPulse = false;

void IRAM_ATTR flowISR() {
  unsigned long now = micros();
  pulsePeriodUs = now - lastPulseUs;
  lastPulseUs = now;
  newPulse = true;
}

// Trong loop:
if (newPulse) {
  noInterrupts();
  unsigned long period = pulsePeriodUs;
  newPulse = false;
  interrupts();

  float freqHz = 1000000.0 / period;         // F = 1/T
  float flowLpm = (freqHz + 5.0) / 190.0;    // Q = (F+5)/190
}

// Timeout: nếu không có xung mới trong > 1s (tương ứng < ~0.02 L/phút)
// → coi như lưu lượng = 0 (bơm đã dừng hoặc tắc dầu)
if (micros() - lastPulseUs > 1000000UL) {
  flowLpm = 0;
}
```

Nên tái dùng cơ chế chống nhiễu (NOISE reject/debounce) đã có trong `TEST_STARTER.ino` cho RPM để loại bỏ xung giả do rung động cơ khí của turbine, nhưng lưu ý: do tần số ở đây thấp hơn nhiều so với RPM sensor, cần điều chỉnh ngưỡng debounce time cho phù hợp (period tối thiểu hợp lệ ≈ 1/280Hz ≈ 3.57ms — bất kỳ xung nào đến sớm hơn khoảng này nên bị loại bỏ như nhiễu).

**Nâng cấp vòng điều khiển bơm (Closed-Loop)**:
Với Q đo được thực tế, ECU có thể so sánh **Q_target(RPM)** (tra theo fuel-map ở Mục 3.1) với **Q_actual** rồi hiệu chỉnh PWM bơm bằng vòng điều khiển P/PI đơn giản — thay vì chỉ set PWM cố định theo RPM và giả định lưu lượng đúng như tính toán (open-loop). Đây là bước nâng cấp từ open-loop sang closed-loop thực sự cho hệ thống cấp dầu.

### 3.3 Van Solenoid (Solenoid Valve)

**Cần ít nhất 2 van**:

| Van | Chức năng | Điều khiển |
|-----|-----------|-----------|
| **Van mồi (Kero-glow valve)** | Đóng/mở dầu mồi (dầu nhớt bề mặt để bắt lửa dễ hơn) | On/Off từ GPIO |
| **Van dầu chính (Main fuel valve)** | Đóng/mở dầu chính khi khởi động thành công | On/Off từ GPIO |

**Timeline khởi động**:
- **0–3s**: Van mồi MỞ, van chính ĐÓNG
- **3–4s**: Van chính MỞ (sau khi xác nhận bắt lửa từ EGT)
- **Shutdown**: Cả 2 van ĐÓNG

---

## 4. Quy Trình Lập Trình Chu Trình Khởi Động (Start Sequence)

### 4.1 Sơ Đồ Tổng Quát

```
┌─────────────────────────────────────────────────────────────┐
│                    KHỞI ĐỘNG ĐỘNG CƠ PHẢN LỰC              │
└─────────────────────────────────────────────────────────────┘

Bước 1: GlowPlug / Pre-heat (3–5 giây)
  ├─ Bật điện trở sưởi (Glow plug)
  ├─ Làm nóng buồng mồi
  └─ Chuẩn bị điều kiện để dầu bắt lửa dễ dàng

Bước 2: Spin up / Motor Đề Quay (4–5 giây)
  ├─ Cấp xung PWM tăng dần: 1000µs → 1450µs (mỗi 10ms +1µs)
  ├─ Motor đề quay, tạo luồng gió mồi
  ├─ RPM tăng từ 0 → 10.000 RPM
  └─ Theo dõi: Nếu RPM không tăng → FAIL

Bước 3: Ignition / Mở Dầu Mồi (2–3 giây)
  ├─ Mở van dầu mồi (Solenoid valve)
  ├─ Dầu phun vào buồng mồi, bắt lửa từ glow plug
  ├─ Giám sát EGT: phải tăng lên > 150°C trong 2 giây
  └─ Nếu EGT không tăng → FAIL TO IGNITE

Bước 4: Ramp Up / Tăng Ga (10–15 giây)
  ├─ Motor đề tiếp tục nhận xung (tuy có mắc cáp dầu chính)
  ├─ Mở van dầu chính
  ├─ Tăng tốc độ bơm dầu dần dần (0% → 80%)
  ├─ RPM tăng từ 10.000 → 42.000 RPM (tua garanti Enjet E86)
  ├─ Giám sát EGT: giữ trong vùng 750–820°C
  └─ Quá 850°C → cắt bơm; quá 900°C → shutdown

Bước 5: Disconnect / Ngắt Motor Đề (khi RPM > 35.000)
  ├─ Ngắt hoàn toàn xung cấp cho ESC (1000µs = 0% throttle)
  ├─ Tắt điện trở sưởi (Glow plug)
  ├─ Động cơ chính thức tự vận hành (Sustained)
  └─ Chuyển sang chế độ control vòng lặp (closed-loop RPM + EGT)
```

### 4.2 Pseudocode Chu Trình Khởi Động

```cpp
enum StartState {
  IDLE,
  GLOWPLUG,        // Bước 1
  SPINUP,           // Bước 2
  IGNITION,         // Bước 3
  RAMPUP,           // Bước 4
  SUSTAINED,        // Bước 5
  FAIL
};

class StartSequence {
  StartState state = IDLE;
  unsigned long startTime = 0;
  
  void begin() {
    startTime = millis();
    state = GLOWPLUG;
    digitalWrite(GLOW_PIN, HIGH);  // Bật glow plug
  }
  
  void update() {
    unsigned long elapsed = millis() - startTime;
    
    switch (state) {
      case GLOWPLUG:  // 0–3000ms
        if (elapsed >= 3000) {
          state = SPINUP;
          startTime = millis();
          // Bắt đầu tăng xung motor đề từ 1000µs
        }
        break;
        
      case SPINUP:  // 0–4500ms (tăng từ 1000µs→1450µs)
        {
          int targetPwm = 1000 + (elapsed / 10);  // +1µs mỗi 10ms
          targetPwm = min(targetPwm, 1450);
          escWriteUs(targetPwm);
          
          if (getRpm() < 500 && elapsed > 2000) {
            // Motor không quay → FAIL
            state = FAIL;
            break;
          }
          
          if (targetPwm >= 1450) {
            state = IGNITION;
            startTime = millis();
            digitalWrite(FUEL_PRIME_PIN, HIGH);  // Mở van dầu mồi
          }
        }
        break;
        
      case IGNITION:  // 0–3000ms
        {
          float egtTemp = readEGT();
          
          if (egtTemp > 150.0) {
            // Bắt lửa thành công
            state = RAMPUP;
            startTime = millis();
            digitalWrite(FUEL_MAIN_PIN, HIGH);   // Mở van dầu chính
          } else if (elapsed > 3000) {
            // Không bắt lửa → FAIL
            state = FAIL;
          }
        }
        break;
        
      case RAMPUP:  // 0–15000ms
        {
          float egtTemp = readEGT();
          int rpm = getRpm();
          
          // Giám sát EGT (kiểm tra ngưỡng cao trước)
          if (egtTemp > 900.0) {
            state = FAIL;  // Shutdown
            break;
          }
          
          // Điều khiển tốc độ bơm dầu theo RPM — bơm là ESC: xung servo 1000–2000 µs
          int pumpUs = map(rpm, 10000, 42000, 1000, 2000);
          pumpUs = constrain(pumpUs, 1000, 2000);
          if (egtTemp > 850.0) pumpUs = 1000;  // Cắt bơm
          pumpEscWriteUs(pumpUs);
          
          // Khi RPM vượt 35000, ngắt motor đề
          if (rpm > 35000) {
            state = SUSTAINED;
            startTime = millis();
            escWriteUs(1000);  // 0% throttle = ESC off
            digitalWrite(GLOW_PIN, LOW);  // Tắt glow plug
          }
        }
        break;
        
      case SUSTAINED:
        // Động cơ tự vận hành, chuyển sang closed-loop control
        // Giữ EGT trong 750–820°C bằng điều chỉnh bơm dầu/throttle
        break;
        
      case FAIL:
        // Dừng tất cả
        escWriteUs(1000);
        digitalWrite(GLOW_PIN, LOW);
        digitalWrite(FUEL_PRIME_PIN, LOW);
        digitalWrite(FUEL_MAIN_PIN, LOW);
        pumpEscWriteUs(1000);
        break;
    }
  }
};
```

### 4.3 Các Điểm Kiểm Tra An Toàn (Safety Checks)

| Điều kiện | Hành động | Mục đích |
|-----------|----------|---------|
| RPM không tăng sau 2s (Spinup) | → FAIL | Phát hiện motor đề bị tắc/hỏng |
| EGT không tăng sau 3s (Ignition) | → FAIL | Phát hiện lỗi bắt lửa |
| EGT > 850°C | Cắt bơm dầu | Tránh quá nóng |
| EGT > 900°C | Shutdown | Tránh cháy động cơ |
| RPM > 152.000 (quá tua) | Cắt bơm, giảm throttle | Tránh cánh nén bị quá tải |

---

## 5. Các Cải Thiện Phần Cứng Cảm Biến (Optional nhưng Khuyên Dùng)

### 5.1 Bộ Lọc Thông Thấp (Low-Pass Filter) Cho RPM Sensor

**Vấn đề**: Tín hiệu từ cảm biến RPM (KMZ10A) dễ bị nhiễu PWM của motor đề lập lên, gây double-pulse hoặc skip pulse.

**Không dùng lọc RC 150–160 Hz** (gợi ý cũ R = 10 kΩ, C = 100 nF sau INA826): tín hiệu 1 xung/vòng ở 42.000 RPM là 700 Hz,
ở 152.000 RPM là 2,53 kHz — lọc 160 Hz chỉ còn 0,22 và 0,06 biên độ → mất xung từ tốc độ không tải trở lên.

**Giải pháp**: các cực lọc phải nằm trên ~6 kHz và đặt TRƯỚC chỗ tín hiệu bị xén (bước M4 trong `RPM_FRONTEND_REWORK.md`):
100 pF song song R38+RP1, 220 pF song song R33+RP2, C19 4,7–6,8 nF, giữ C2 4,7 nF. Nhiễu chủ yếu được chặn bằng độ lợi
hợp lý và độ trễ comparator ~0,3 V (bước M2, M3), không phải bằng lọc tần số thấp.

### 5.2 Đi Dây Cảm Biến (Cabling Best Practice)

- **Cáp board cảm biến → ECU** (J_RPM_OUT1 ↔ RPM_PIN_IN1: 1 = 5V, 2 = GND, 3 = RPM_OUT, 4 = GND): xoắn RPM_OUT (chân 3) với GND (chân 4)
- **Dây SENSOR_P / SENSOR_N** (nếu KMZ10A nối dây tới header U17 thay vì cắm thẳng): xoắn đôi, càng ngắn càng tốt
- **Tách xa dây nguồn / ba dây pha motor đề / dây glow**: Cách nhau ≥ 10cm (giảm EMI); bó gọn ba dây pha starter
- **Dùng shielding** nếu có thể: nối shield vào GND **chỉ ở đầu ECU**
- **Độ dài dây**: ≤ 1 mét từ board cảm biến đến mạch ECU

---

## 6. Tóm Tắt Checklist Thiết Kế ECU

- [ ] **ESC firmware tuning**: Startup Power 0.125–0.25, Motor Timing High
- [ ] **Thuật toán ramping**: Tăng PWM dần (≥ 10ms/µs) thay vì nhảy đột ngột
- [ ] **RPM sensor**: Đạt nghiệm thu trong `RPM_FRONTEND_REWORK.md` (không xung khi đứng yên, khớp máy đo độc lập khi quay)
- [ ] **EGT sensor**: MAX31855, đã kiểm loại đầu dò và cách nối nguồn glow theo `EGT_GLOWPLUG_GROUNDING.md`
- [ ] **Solenoid valves (×2)**: Van mồi + van dầu chính
- [ ] **Fuel pump control**: PWM điều khiển tốc độ bơm theo RPM
- [ ] **Safety checks**: Fail to ignite, over-temp, over-rpm
- [ ] **Closed-loop control loop**: Giữ EGT ở vùng tối ưu 750–820°C

---

## 7. Tài Liệu Tham Khảo Bổ Sung

- **BLHeli_S firmware**: https://github.com/bitdump/BLHeli (cài đặt param cho startup)
- **Enjet E86 specifications**: RPM max 152.000, nhiệt độ max 700°C+
- **MAX6675/MAX31855 datasheet**: Thermocouple amplifier IC
- **KMZ10A AMR sensor datasheet**: Magnetoresistive sensor characteristics
- **ESP32 PWM/LEDC**: Điều khiển ESC, bơm dầu, solenoid qua GPIO/LEDC
