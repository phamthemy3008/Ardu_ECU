# Hướng Dẫn Triển Khai Khối Điều Khiển Motor Đề (Starter Motor)

> **Ghi chú 2026-12-06:** đã sửa cho khớp netlist và phần cứng thực tế: starter là motor **brushless** 3 dây (không cảm
> biến) chạy bằng ESC BLHeli_S; tín hiệu ESC starter ở **GPIO25** (header U4 `ESC_START` chân 3, qua R21 220 Ω), bơm ở
> **GPIO26** (U9 chân 3, qua R20 220 Ω); trên ESP32 dùng LEDC trực tiếp, không dùng thư viện Servo/ESP32Servo. Cách nối
> GND (mục 1.1) đã sửa để tránh vòng đất qua board ECU. Nguyên nhân reset ở ~1465 µs chưa được đo xác nhận: firmware hiện
> in `EV:BOOT|RST=<lý do>` khi khởi động (`RST=BROWNOUT` = sụt áp). Đi dây pha starter xa cảm biến RPM:
> `RPM_FRONTEND_REWORK.md`; nguồn glow plug: `EGT_GLOWPLUG_GROUNDING.md`.

## Mục Tiêu

Xử lý **lỗi reset tại mức xung ~1465µs** của mạch ECU khi khởi động động cơ phản lực Enjet E86, bằng cách đồng bộ hóa **Phần cứng (Hardware)**, **Cài đặt ESC (Configuration)**, và **Phần mềm (Firmware Code)**.

---

## 1. Chuẩn Bị Phần Cứng (Hardware Setup)

### 1.1 Tách Rời Nguồn Điện (Power Isolation) — **BẮT BUỘC**

**Vấn đề gốc rễ**: Khi motor đề chạy ở tốc độ cao và chịu tải nặng (cánh nén), dòng điện tức thời có thể lên tới 30–50A. Nếu dùng chung pin 3S cho cả ESC lẫn vi điều khiển (Arduino/ESP32):
- Dây dẫn từ pin → ESC → GND chung với mạch vi điều khiển sẽ tạo **sụt áp (voltage droop)** hàng chục mV
- Vi điều khiển nhạy cảm với sụt áp, khi VDD xuống dưới ngưỡng brownout (~3V) → **reset**

**Giải pháp**:

| Thành phần | Cấu hình |
|-----------|---------|
| **Pin LiPo 3S khởi động motor đề** | Cấp riêng cho ESC 30A |
| **Nguồn vi điều khiển** | BEC 5V từ pin 2S/3S khác HOẶC sạc dự phòng 5V USB riêng |
| **GND tham chiếu** | ✅ Dây GND (nâu) của rắc servo ESC (U4 chân 1) đã nối GND ESC với GND ECU — **không** nối thêm dây GND riêng từ pin motor tới mạch ECU |
| **Không nối chung VDD** | ❌ Tuyệt đối không dùng chung pin 3S trực tiếp |

**Sơ đồ nối nguồn**:
```
Pin 3S (Motor)
  ├─ Dây (+) → ESC 30A (cực dương IN)
  └─ Dây (-) → ESC GND (cực âm IN)
ESC starter ── rắc servo: GND (nâu) + tín hiệu (vàng) xoắn với nhau → ECU U4 (chân 1, 3); dây đỏ BEC để trống

Pin 5V / BEC (Vi điều khiển)
  ├─ Dây 5V → ECU U10 (5V_LOGIC)
  └─ Dây GND → ECU U10 GND

(Không có dây VDD trực tiếp từ pin 3S motor tới vi điều khiển)
```

**Tránh vòng đất**: dòng starter (hàng chục ampe) phải về pin qua dây âm động lực của ESC, không chia sang dây GND mảnh của
rắc servo và mạch ECU. Vì vậy:
- Không nối thêm dây GND từ pin motor (hoặc từ âm ESC) tới board ECU/UBEC ngoài dây GND của rắc servo.
- Nếu nhiều ESC (starter, bơm) và UBEC dùng chung một pin: nối các cực âm động lực về **một điểm sao** (âm pin hoặc board
  phân phối nguồn), dây ngắn, không đi vòng qua board ECU.
- Pin glow plug: xem `EGT_GLOWPLUG_GROUNDING.md` (với đầu dò EGT nối vỏ, âm pin glow không được chung với âm ESC/ECU).
- Laptop nối USB với ECU cũng nối GND ECU vào GND laptop: khi chạy starter, cho laptop chạy pin (rút sạc) hoặc dùng bộ
  cách ly USB.

### 1.2 Tụ Lọc Nguồn Lớn (Buffer Capacitor) — **KHUYẾN CÁO**

**Mục đích**: Bù áp tức thời khi dòng motor đột ngột tăng, ngăn sụt áp đột ngột.

**Thông số**:
- Loại: **Electrolytic capacitor**
- Dung lượng: **1000µF hoặc lớn hơn** (2200µF tốt nhất)
- Điện áp: **25V** trở lên (vì pin 3S → max ~12.6V)
- Vị trí: **Hàn song song ngay tại 2 cực vào (Âm/Dương) của ESC**

**Cách hàn**:
```
Pin 3S (+) ──────┬──→ ESC IN (+)
                 │
                [C] 1000µF / 25V
                 │
Pin 3S (-) ──────┴──→ ESC IN (-)
```

**Lưu ý an toàn**:
- Kiểm tra cực tính capacitor (+ và -)
- Để dây dẫn càng ngắn càng tốt (< 5cm)
- Không được hàn capacitor ngược cực → nổ

### 1.3 Mạch Lọc Nhiễu Nguồn DC (Power Noise Filter) — **KHUYẾN CÁO**

**Mục đích**: Lọc sạch và làm phẳng điện áp từ pin LiPo trước khi cấp cho UBEC, giảm ripple/noise do motor đề gây ra. Điều này bảo vệ vi điều khiển khỏi nhiễu PWM của motor.

**Thông số mạch**:
- **Loại**: Mạch lọc LC (LC Power Filter)
- **Điện áp hoạt động**: 0–50V DC
- **Dòng tối đa**: 4A
- **Công dụng**: Lọc sạch, làm phẳng điện áp, giảm ù rè, sôi nền

**Sơ đồ nối**:
```
Pin 3S LiPo (0-50V)
    ↓
[Mạch Lọc LC 0-50V 4A]  ← Làm sạch nguồn, giảm ripple
    ↓
UBEC 5V (ổn áp thành 5V)
    ↓
ESP32 VCC (nhận 5V sạch)
```

**Lợi ích**:
- Giảm nhiễu PWM từ motor đề ảnh hưởng đến ESP32
- Làm phẳng điện áp, tránh sụt áp đột ngột
- Bảo vệ UBEC và vi điều khiển khỏi spike điện áp

**Lưu ý**:
- Đặt mạch này **càng gần pin LiPo càng tốt** (dây vào ngắn)
- Màu sắc tụ điện có thể thay đổi theo đợt hàng → công năng không đổi
- Đảm bảo dòng chạy qua mạch không vượt 4A (không vấn đề cho ESP32 + UBEC, chỉ cần lưu ý khi có thêm thiết bị khác)

### 1.4 Mạch Gộp Dây CH340 (Để Cấu Hình ESC) — **CẦN CHUẨN BỊ**

⚠️ **Sửa lại so với hiểu ban đầu**: Chip trên ESC BLHeli_S giao tiếp qua **MỘT dây tín hiệu duy nhất** (1-wire, half-duplex) — **không phải 3 dây GND+TXD+RXD tách biệt**. Vì mạch CH340 là full-duplex (TX và RX riêng), cần **gộp chung TX và RX lại bằng 1 điện trở** để tạo giao tiếp 1 dây tương thích.

**Linh kiện cần**: 1 điện trở **1kΩ – 10kΩ**

**Sơ đồ đấu nối**:
```
       MẠCH USB TTL CH340
     +-------------------+
     |                   |
     |               TX  |------+
     |                   |      |
     |                   |    [ĐIỆN TRỞ] (1k – 10k Ohm)
     |                   |      |
     |               RX  |------+======> CẮM VÀO dây TÍN HIỆU (Trắng/Vàng)
     |                   |               của rắc cắm nhỏ trên ESC
     |                   |
     |              GND  |==============> CẮM VÀO dây MÁT (Đen/Nâu)
     +-------------------+               của rắc cắm nhỏ trên ESC


       PIN LIPO 3S                      ESC BLHeli_S 30A
     +--------------+                  +------------------+
     |   Cực Dương  |(+)==============>(+) Dây Nguồn Đỏ    |
     |   Cực Âm     |(-)==============>(-) Dây Nguồn Đen   |
     +--------------+                  +------------------+
```

**⚠️ 3 Lưu Ý Sống Còn Khi Đấu Nối**:

1. **Vị trí lấy dây tín hiệu**: Dây Trắng (hoặc Vàng) và dây Đen (hoặc Nâu) là 2 sợi nhỏ nằm trên **rắc cắm 3 chân** (rắc cắm vào mạch nhận/mạch test servo) — **không phải dây động lực to nối vào motor**.
2. **Dây đỏ nhỏ trên rắc 3 chân (dây BEC 5V)**: **Để trống, tuyệt đối không cắm vào mạch CH340** — tránh xung đột điện áp làm cháy cổng USB máy tính.
3. **Trình tự cấp nguồn** (bắt buộc đúng thứ tự): Cắm mạch CH340 vào máy tính trước → Mở BLHeliSuite → Bấm Connect → **Sau cùng mới cắm Pin 3S vào ESC** để cấp nguồn cao áp cho chip chạy, rồi mới bấm Read Setup.

Dùng phần mềm **BLHeliSuite** (bản dành cho chip Silabs/Atmel, **không dùng bản BLHeliSuite32**) để đọc/ghi cấu hình ESC.

---

## 2. Cài Đặt ESC BLHeli_S (Configuration)

### 2.1 Chuẩn Bị Mạch Nạp Gộp Chân (1-Wire)

Xem **Mục 1.4** để đấu dây (điện trở gộp TX-RX của CH340, nối vào dây tín hiệu + GND của ESC).

⚠️ **CỰC KỲ QUAN TRỌNG**: **Tháo hoàn toàn bánh răng/củ đề ra khỏi motor** để motor chạy trơn (không tải), đảm bảo an toàn nếu motor quay đột ngột. **Chưa cắm pin vào ESC** ở bước này.

### 2.2 Thao Tác Trên Phần Mềm BLHeliSuite

**Bước 1**: Cắm mạch CH340 vào máy tính qua cổng USB.

**Bước 2**: Tải và mở phần mềm **BLHeliSuite** (dùng bản dành cho chip **Silabs/Atmel**, không dùng bản BLHeliSuite32) — https://github.com/bitdump/BLHeli

**Bước 3**: Trên thanh menu, bấm **Select ATMEL / SILABS Interface**.

**Bước 4**: Chọn dòng **SILABS BLHeli Bootloader (USB/Com)** (thường ở vị trí số 4 hoặc 6).

**Bước 5**: Ở góc dưới bên trái, tại ô **Port**, chọn đúng cổng COM của mạch CH340. Phần **Baud** để mặc định (19200 hoặc 9600).

**Bước 6**: Bấm nút **Connect** ở góc dưới bên trái — nút sẽ chuyển sang trạng thái chờ cấp nguồn.

### 2.3 Cấp Nguồn Và Đọc Thông Số (Read Setup)

**Bước 1**: Cắm nguồn Pin 3S vào ESC (**chỉ sau khi đã bấm Connect ở Bước 2.2.6**). Motor sẽ phát tiếng tít tít báo hiệu đã có nguồn nuôi chip.

**Bước 2**: Bấm nút **Read Setup** (cạnh nút Connect).

**Bước 3**: Nếu đấu dây đúng, phần mềm hiển thị thông báo đã nhận diện ESC (vd: "Found ESC #1..."). Bấm **OK**.

**Bước 4**: Sửa 3 thông số quan trọng — xem **Mục 2.4** dưới đây.

**Bước 5**: Bấm **Write Setup** ở góc dưới để lưu cấu hình mới vào chip ESC.

**Bước 6**: Bấm **Disconnect** và **rút pin ra**.

### 2.4 Ba Thông Số Cần Chỉnh Sửa Trong BLHeliSuite

Sau khi đọc firmware ESC lên, bạn sẽ thấy cửa sổ **Settings** chứa hàng chục tham số. Chỉ cần sửa **3 thông số sau**:

#### Thông Số 1: **Startup Power** (Công suất khởi động)
| Hiện tại | Thay đổi thành | Lý do |
|----------|---|---|
| **0.5 – 1.0** (mặc định drone) | **0.125 – 0.25** | Giảm dòng khởi động, motor không bị "búng" mạnh → tránh sốc dòng, sụt áp |

**Chi tiết**:
- Giá trị thấp = dòng khởi động thấp = tăng tốc từ từ
- Giá trị cao = dòng khởi động cao = tăng tốc nhanh (lý tưởng cho drone nhẹ, nhưng tai hại cho tải nặng)

**Đề xuất**: Chọn **0.125** (thấp nhất) để test an toàn lần đầu. Nếu motor khởi động quá yếu, tăng dần lên 0.25 / 0.375 / 0.5.

#### Thông Số 2: **Motor Timing** (Góc đánh lửa / Phase Advance)
| Hiện tại | Thay đổi thành | Lý do |
|----------|---|---|
| **Medium** | **High** | Chip Silabs tính toán pha chuẩn hơn khi motor kéo tải nặng → chống desync |

**Chi tiết**:
- **Low**: Phase lag lớn → thiếu mô-men xoắn khi tua thấp
- **Medium**: Cân bằng (mặc định drone)
- **High**: Advance chuẩn xác hơn → mô-men xoắn tốt ở tua thấp (lý tưởng cho starter)

**Đề xuất**: Để **High** để có sức mạnh tối đa khi khởi động.

#### Thông Số 3: **Low RPM Power Protect** (Bảo vệ tua thấp)
| Hiện tại | Thay đổi thành | Lý do |
|----------|---|---|
| **Enabled** (mặc định) | **Disabled** (Tắt) | Tắt tính năng này để motor có đủ lực kéo cánh nén khí ở tua thấp |

**Chi tiết**:
- **Enabled** (mặc định): Nếu motor cảm thấy quay nặng ở tua thấp, ESC sẽ tự ngắt để bảo vệ. Điều này **rất hữu ích cho drone** (tránh motor bị khỏa quá tức thì), nhưng **tai hại cho motor đề** (ngắt đột ngột → motor không thể kéo cánh nén).
- **Disabled**: Motor sẽ cố gắng đẩy mạnh nhất có thể, miễn là dòng không vượt giới hạn firmware.

**Đề xuất**: **Disabled** (Tắt) để motor đề có full power.

### 2.5 Các Thông Số Khác (Giữ Mặc Định)

| Thông số | Giữ nguyên | Ghi chú |
|---------|-----|----|
| Max Throttle | 2000µs | Chuẩn |
| Min Throttle | 1000µs | Chuẩn |
| Motor Poles | (Tùy motor đề) | Không thay đổi |
| Battery Type | LiPo (3S) | OK |
| Braking | Enabled hoặc Disabled | Tùy chọn |

### 2.6 Cân Chỉnh Hành Trình Ga (Calibrate ESC) Bằng Tay

Sau khi đã nạp cấu hình chống reset (Mục 2.4), cần thêm bước này để ESC hiểu chính xác mức xung **thấp nhất (1000µs)** và **cao nhất (2000µs)** phát ra từ mạch Arduino/ESP32 — nếu bỏ qua bước này, ESC có thể hiểu sai dải hành trình ga và phản ứng không tuyến tính hoặc không đúng dải PWM mà firmware ECU đang phát.

**Bước 1**: Rút nguồn pin ra khỏi ESC.

**Bước 2**: Trên mạch Arduino/ESP32, nạp đoạn code phát xung ở mức **tối đa kịch ga (2000µs) liên tục**.

**Bước 3**: Cắm nguồn Pin 3S vào ESC → motor phát vài tiếng tít tít báo hiệu đã nhận mức ga cao nhất.

**Bước 4**: **Ngay lập tức (trong vòng 1–2 giây)**, chỉnh code hoặc gạt cần để hạ xung về mức **tối thiểu (1000µs)**.

**Bước 5**: Motor kêu một đoạn nhạc chào ngắn báo hiệu đã lưu xong hành trình ga mới.

Từ lúc này, hành trình ga của ESC đã được đồng bộ chuẩn xác với mạch ECU tự chế.

**✅ Đã tích hợp sẵn vào firmware chính** (`ECU_ManualV1.ino`) — không cần nạp riêng 1 sketch bench cho bước này nữa:
- Lệnh Serial: `esccal start` (giữ 2000µs trên cả ESC bơm và ESC starter tối đa 5 giây rồi về 1000µs, không treo vòng lặp ECU) và `esccal cancel` (hủy giữa chừng, về an toàn ngay; mọi lệnh dừng như `estop`, `alloff` cũng hủy)
- Nút bấm trên dashboard (tab Settings), có bước xác nhận nhắc tháo bánh răng/củ đề trước
- Bị từ chối khi động cơ đang chạy (`ERR:REFUSED|ENGINE_LIVE`), khi đang chốt lỗi hoặc ngay sau dừng khẩn cấp; trong lúc cân chỉnh van luôn đóng, glow tắt và mọi lệnh điều khiển khác bị từ chối
- ⚠️ Chỉ bấm `esccal start` khi **pin ESC đang rút**, rồi cắm pin trong vòng 5 giây. Nếu ESC đã có điện và đã arm, 2000µs là **ga tối đa**: starter quay hết cỡ và bơm bơm hết cỡ — luôn rút pin ESC trước khi gửi `esccal start`; nếu buộc phải cân chỉnh khi ESC đã có điện: tháo củ đề/khớp starter và rút dây motor bơm khỏi ESC bơm (hoặc nhấc ống hút ra khỏi bình và dẫn ống ra vào bình hứng) — không tháo ống dầu ở phía động cơ (van đóng trong lúc cân chỉnh: bơm sẽ phun dầu ra ngoài hoặc ép vào van đóng ở ga tối đa)

---

## 3. Lập Trình Phần Mềm (Firmware Code)

### 3.1 Nguyên Tắc: Thuật Toán Ramping (Tăng Ga Mịn)

**Vấn đề**: Nếu code ghi `escWriteUs(1450)` một cách trực tiếp (nhảy từ 1000µs → 1450µs tức thì), dòng motor sẽ tăng từ 0A → 30–50A trong **vài milisecond**, gây sốc dòng → sụt áp → reset.

**Giải pháp**: Tăng xung **từng chút một** theo thời gian, để dòng tăng dần mà pin kịp cấp.

**Công thức**:
```
Thời gian để tăng từ A µs → B µs với bước ∆ µs mỗi T ms:

Số bước = (B - A) / ∆
Thời gian tổng = số bước × T

Ví dụ:
  Tăng từ 1000µs → 1450µs
  Bước tăng: 1µs
  Khoảng thời gian: 10ms
  → Số bước = 450 / 1 = 450
  → Thời gian = 450 × 10ms = 4500ms = 4.5 giây
```

### 3.2 Đoạn Code Triển Khai

Dưới đây là code Arduino/ESP32 để test thuật toán ramping:

#### **Phiên Bản 1: Dùng Servo library (Đơn giản)** — chỉ cho Arduino AVR

> ⚠️ Không dùng thư viện Servo/ESP32Servo cho ESC trên ESP32 của dự án này: bản ESP32Servo lệch phiên bản với core ESP32 đã
> từng tạo xung PWM sai làm starter giật/khựng trên bàn thử. Trên ESP32 dùng Phiên Bản 2 (LEDC trực tiếp) hoặc
> `escAttach()` / `escWriteUs()` trong `ECU_ManualV1.ino`.

```cpp
#include <Servo.h>

Servo starterMotor;
int currentPWM = 1000;      // Giá trị PWM hiện tại (đơn vị: µs)
int targetPWM = 1450;       // Giá trị PWM đích muốn thử
unsigned long previousMillis = 0;
const int rampInterval = 10; // Cứ mỗi 10ms thì tăng xung 1 lần (1µs)

void setup() {
  Serial.begin(115200);
  
  // Gắn servo vào chân 9 (Arduino AVR)
  starterMotor.attach(9);
  
  // Khởi tạo ESC ở mức 0% ga (1000µs)
  starterMotor.writeMicroseconds(1000);
  Serial.println("ESC initialized at 1000us (0% throttle)");
  
  // Chờ ESC nhận tay ga (~3 giây, ESC phát tiếng nhạc chào)
  delay(3000);
  Serial.println("Ready to ramp up...");
}

void loop() {
  unsigned long currentMillis = millis();
  
  // Kiểm tra khoảng thời gian để tăng xung
  if (currentMillis - previousMillis >= rampInterval) {
    previousMillis = currentMillis;
    
    // Nếu chưa đạt target, tăng thêm 1µs
    if (currentPWM < targetPWM) {
      currentPWM++;
      starterMotor.writeMicroseconds(currentPWM);
      
      // In ra Serial để theo dõi
      Serial.print("PWM: ");
      Serial.print(currentPWM);
      Serial.println("us");
    } else {
      // Đã đạt target: giữ tối đa 10 s rồi về 1000µs và dừng (không giữ mãi)
      Serial.print("Target reached, holding 10 s at ");
      Serial.println(targetPWM);
      delay(10000);
      starterMotor.writeMicroseconds(1000);
      Serial.println("Back to 1000us - done (reset the board to run again)");
      while (true) {
        delay(100);
      }
    }
  }
}
```

#### **Phiên Bản 2: Dùng LEDC (ESP32 native, không cần Servo library)**

> Điều kiện trước khi chạy sketch này: động cơ **khô** (không nhiên liệu, dây motor bơm rút khỏi ESC bơm), **pin glow
> rút**, khu vực cửa hút trống. Sketch giữ mức đích tối đa 10 s rồi tự về 1000µs; gõ `s` + Enter trong Serial Monitor để
> về 1000µs ngay bất cứ lúc nào. Không chạy sketch này khi ECU đang điều khiển động cơ.

```cpp
// ESP32 LEDC PWM trực tiếp (không dùng thư viện Servo/ESP32Servo).
// Core ESP32 >= 3.x: ledcAttach/ledcWrite theo CHÂN; core < 3: ledcSetup + ledcAttachPin + ledcWrite theo KÊNH.
const int MOTOR_PIN = 25;        // ESC starter trên board ECU (U4 chân 3); ESC bơm là GPIO26
const int LEDC_FREQ = 50;        // 50Hz cho servo/ESC
const int LEDC_RES = 16;         // 16-bit resolution
const int LEDC_CH = 0;           // chỉ dùng với core < 3
const int PWM_MIN = 1000;        // µs
const int PWM_MAX = 2000;        // µs
const unsigned long HOLD_MS = 10000;   // giữ mức đích tối đa 10 s

int currentPWM = 1000;
int targetPWM = 1450;
unsigned long previousMillis = 0;
unsigned long holdStart = 0;
bool holding = false, done = false;
const int rampInterval = 10;     // ms

// Hàm chuyển đổi µs → duty cycle LEDC
void writePWM(int microSeconds) {
  if (microSeconds < PWM_MIN) microSeconds = PWM_MIN;
  if (microSeconds > PWM_MAX) microSeconds = PWM_MAX;
  // LEDC 50Hz → 1 chu kỳ = 20ms = 20000µs
  // duty = microSeconds / 20000 × (2^16 - 1): 1000µs → 3276 (5%), 2000µs → 6553 (10%)
  uint32_t duty = (uint32_t)microSeconds * 65535UL / 20000UL;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(MOTOR_PIN, duty);
#else
  ledcWrite(LEDC_CH, duty);
#endif
}

void stopMotor(const char* why) {
  currentPWM = PWM_MIN;
  writePWM(PWM_MIN);
  done = true;
  Serial.print("STOP (");
  Serial.print(why);
  Serial.println(") -> 1000us. Reset the board to run again.");
}

void setup() {
  Serial.begin(115200);

  // Cấu hình LEDC
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(MOTOR_PIN, LEDC_FREQ, LEDC_RES);
#else
  ledcSetup(LEDC_CH, LEDC_FREQ, LEDC_RES);
  ledcAttachPin(MOTOR_PIN, LEDC_CH);
#endif

  // Khởi tạo ESC
  writePWM(1000);
  Serial.println("ESC initialized at 1000us. Send 's' to stop at any time.");

  delay(3000);
  Serial.println("Ready to ramp up...");
}

void loop() {
  // Dừng ngay: 's' qua Serial
  while (Serial.available()) {
    char c = Serial.read();
    if ((c == 's' || c == 'S') && !done) stopMotor("serial 's'");
  }
  if (done) return;

  unsigned long currentMillis = millis();
  if (holding) {
    if (currentMillis - holdStart >= HOLD_MS) stopMotor("10 s hold over");
    return;
  }
  if (currentMillis - previousMillis >= rampInterval) {
    previousMillis = currentMillis;

    if (currentPWM < targetPWM) {
      currentPWM++;
      writePWM(currentPWM);

      Serial.print("PWM: ");
      Serial.print(currentPWM);
      Serial.println("us");
    } else {
      Serial.print("Target reached at ");
      Serial.print(targetPWM);
      Serial.println("us - holding max 10 s");
      holding = true;
      holdStart = currentMillis;
    }
  }
}
```

### 3.3 Hướng Dẫn Test Code

1. **Sửa giá trị `targetPWM`** nếu cần:
   - Lần 1: Test với `targetPWM = 1200` (an toàn, tốc độ thấp)
   - Lần 2: `targetPWM = 1300`
   - Lần 3: `targetPWM = 1400`
   - Lần 4: `targetPWM = 1450` (mục tiêu)

2. **Cấp nguồn** (trước đó: động cơ khô — dây motor bơm rút khỏi ESC bơm, pin glow rút, cửa hút trống; mỗi lần chạy
   sketch tự về 1000µs sau 10 s ở mức đích, `s` + Enter để dừng ngay):
   - Pin 3S cho ESC
   - BEC 5V cho Arduino/ESP32
   - Cắm cáp từ GPIO (Arduino pin 9 / ESP32 GPIO25 = header U4 chân 3 trên board ECU) vào chân tín hiệu ESC

3. **Mở Serial Monitor** ở 115200 baud → xem in log PWM

4. **Quan sát**:
   - Motor quay hay không?
   - RPM có tăng từ từ không?
   - Có bị reset không?
   - Nếu không reset ở 1450µs → **thành công!**

### 3.4 Nếu Vẫn Gặp Lỗi Reset

| Triệu chứng | Nguyên nhân | Cách khắc phục |
|-----------|----------|---|
| Motor không quay | ESC không nhận lệnh | Kiểm tra cáp nối GPIO → ESC, kiểm tra ESC đã khởi tạo thành công |
| Motor quay rồi dừng + reset | Sụt áp → vi điều khiển reset (xác nhận bằng `EV:BOOT\|RST=BROWNOUT` khi ECU khởi động lại) | Kiểm tra tụ lọc 1000µF đã hàn chưa? Kiểm tra pin 3S có đủ dung lượng không? Đo 5 V tại U10 bằng máy hiện sóng |
| Reset ở tua cao nhất | Dòng quá lớn | Giảm `targetPWM` xuống, hoặc tăng `rampInterval` (chậm hơn) |
| Motor khởi động rất yếu | Startup Power ESC quá thấp | Tăng từ 0.125 lên 0.25 / 0.375 trong BLHeliSuite |

---

## 4. Checklist Triển Khai Chi Tiết

### ✅ Giai Đoạn 1: Chuẩn Bị Phần Cứng
- [ ] Chuẩn bị 2 pin LiPo riêng (1 cho ESC motor, 1 cho BEC vi điều khiển)
- [ ] Hàn capacitor 1000µF/25V song song vào 2 cực vào ESC
- [ ] **Nối Mạch Lọc Nhiễu DC 0-50V 4A**: Pin → Mạch lọc → UBEC 5V → ESP32
- [ ] GND: chỉ qua dây GND của rắc servo ESC; nếu các ESC/UBEC chung pin thì nối các cực âm động lực về một điểm sao (mục 1.1) — không nối thêm dây GND từ pin motor tới ECU
- [ ] Chuẩn bị mạch CH340 với jumper 3.3V

### ✅ Giai Đoạn 2: Cấu Hình ESC
- [ ] Tháo bánh răng/củ đề khỏi motor (an toàn khi test)
- [ ] Hàn điện trở 1k–10k gộp chân TX-RX trên mạch CH340
- [ ] Đấu dây tín hiệu (Trắng/Vàng) + GND (Đen/Nâu) từ rắc 3 chân ESC vào CH340 — **không đấu dây BEC 5V (đỏ)**
- [ ] Tải phần mềm BLHeliSuite (bản Silabs/Atmel, không dùng BLHeliSuite32)
- [ ] Cắm CH340 vào máy tính → chọn Select ATMEL/SILABS Interface → SILABS BLHeli Bootloader (USB/Com) → chọn cổng COM → bấm **Connect**
- [ ] **Sau đó mới** cắm Pin 3S vào ESC (đúng thứ tự: Connect trước, cấp nguồn sau)
- [ ] Bấm **Read Setup** → xác nhận nhận diện ESC thành công
- [ ] **Sửa 3 thông số**:
  - [ ] Startup Power: **0.125 – 0.25**
  - [ ] Motor Timing: **High**
  - [ ] Low RPM Power Protect: **Disabled (Tắt)**
- [ ] Bấm **Write Setup** → nghe tiếng nhạc chào → Disconnect → rút pin
- [ ] **Cân chỉnh hành trình ga** (Mục 2.6): phát 2000µs liên tục khi cấp nguồn, hạ về 1000µs trong 1–2 giây, nghe nhạc chào xác nhận lưu thành công

### ✅ Giai Đoạn 3: Viết & Test Code
- [ ] Chọn code Arduino hoặc LEDC (tùy vi điều khiển)
- [ ] Nạp vào Arduino/ESP32
- [ ] Mở Serial Monitor (115200 baud)
- [ ] **Test dần từ thấp lên cao**:
  - [ ] targetPWM = 1200 → không reset?
  - [ ] targetPWM = 1300 → không reset?
  - [ ] targetPWM = 1400 → không reset?
  - [ ] targetPWM = 1450 → không reset? ✅ **Mục tiêu đạt được!**

### ✅ Giai Đoạn 4: Tối Ưu (Optional)
- [ ] Giảm `rampInterval` (tăng tốc độ tăng xung) nếu 4.5 giây quá lâu
- [ ] Giảm `rampInterval` = tăng dòng nhanh hơn = kiểm tra độ ổn định pin
- [ ] Nếu vẫn ổn định → tốt!

---

## 5. Tài Liệu & Link Tham Khảo

- **BLHeliSuite**: https://github.com/bitdump/BLHeli
- **BLHeli_S Firmware Configuration**: https://blhelisuite.blogspot.com/ (blog chính thức)
- **Arduino Servo Library**: https://www.arduino.cc/reference/en/libraries/servo/
- **ESP32 LEDC**: https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/peripherals/ledc.html
- **Pin Specs**: Loại LiPo 3S (11.1V nominal) + High discharge rate (30C+)

---

## 6. Ghi Chú Quan Trọng

⚠️ **An toàn điện**:
- Luôn kiểm tra cực tính pin trước khi cắm
- Không được sơ ý hạ dài dây dẫn (có thể gây chập nháp)
- Capacitor 1000µF có năng lượng → tắt pin trước khi tháo

⚠️ **Test tuần tự**:
- Không cố gắng nhảy thẳng lên 1450µs lần đầu
- Test từ 1100µs → 1150µs → 1200µs → ... từ từ
- Mỗi lần test cách nhau ít nhất 5–10 phút (để pin hạ nhiệt)

⚠️ **Motor Đề**:
- Motor đề trên bản dựng này là motor **brushless 3 dây, không cảm biến** (đã xác nhận), chạy bằng ESC BLHeli_S — đúng loại ESC
- Motor đặt cách cảm biến RPM KMZ10A khoảng 4–5 cm: bó gọn/xoắn ba dây pha và dây nguồn ESC, đi xa cảm biến và cáp RPM

---

## Kết Luận

Bằng cách kết hợp:
1. **Tách rời nguồn** (chống sụt áp)
2. **Tuning ESC** (Startup Power + Timing + Low RPM Protect)
3. **Code ramping mịn** (tăng dòng từ từ)

Bạn sẽ giảm mạnh nguy cơ reset ở ~1465µs (nguyên nhân cần xác nhận bằng `EV:BOOT|RST=...` và đo nguồn) và có một khối điều khiển motor đề ổn định, sẵn sàng cho giai đoạn khởi động động cơ phản lực tiếp theo.

Nếu vẫn gặp khó khăn ở bất kỳ bước nào, hãy báo với mình — chúng ta sẽ debug từng phần một! 🚀
