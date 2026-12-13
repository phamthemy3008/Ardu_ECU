# Báo cáo cuối — đợt sửa ECU (nhánh `claude/focused-goldberg-me13z8`, PR nháp số 44)

Ngày: 13/12/2026. Người viết: Claude (điều phối). Code tham chiếu: commit `7a54a8e`.

## 0. Kết luận ngắn (đọc phần này trước)

1. **Chưa có dòng code nào của đợt sửa này được chạy trên ECU thật hay động cơ thật.** Mọi con số dưới đây đến từ
   biên dịch, mô phỏng trên máy tính, test tự động và trình duyệt không giao diện. Việc đầu tiên bạn phải làm là
   checklist chạy thử trên bàn KHÔNG nhiên liệu (`PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md`), không phải merge.
2. **Điều quan trọng nhất phải biết trước khi chạy có nhiên liệu (mình mới đo trong ngày cuối, sau khi một lượt
   soát độc lập bắt lỗi chính bản nháp báo cáo này):** bảo vệ quá tốc E06 **bị mù** khi tín hiệu RPM có nhiễu kéo dài
   (một xung thừa ở vị trí ngẫu nhiên trong khoảng 30 % số vòng quay trở lên) trong lúc động cơ **chưa "đạt chuẩn"**
   — tức là chưa có 2 s liền RPM hợp lệ, đáng tin từ 30.000 trở lên khi có nhiên liệu: toàn bộ giai đoạn khởi động,
   hoặc khi tín hiệu xấu ngay từ đầu. Khi đó firmware chỉ báo `SIG=LOST`, `RPM=0` và `EV:W07` mỗi 5 s; **không có gì
   tự cắt nhiên liệu**. Động cơ đã đạt chuẩn thì E07 cắt (trong mô phỏng: nhiên liệu bị cắt ở mọi lần chạy, muộn
   nhất khoảng 1,5 s sau khi vượt giới hạn; với nhiễu dày thì phần lớn là dừng nhầm trước khi vượt). So với thuật
   toán RPM cũ: bản mới tốt hơn ở mọi trường hợp mình đo (mất xung,
   xung đôi, nhiễu dày, tăng tốc nhanh), **trừ đúng dải này** — nhiễu thưa kéo dài khi chưa đạt chuẩn, ở đó thuật
   toán cũ cắt được khoảng một nửa số lần còn bản mới không cắt (số liệu ở mục 4). Mình **không** sửa việc này trong
   đợt này vì mọi cách sửa đều đổi lấy dừng nhầm và đổi hành vi lúc khởi động — đó là quyết định số 1 ở mục 5.
   **Quy tắc vận hành bắt buộc cho tới khi có quyết định: đang có nhiên liệu mà `SIG` khác `OK` hoặc xuất hiện
   `EV:W07` thì không tăng ga; quá 1–2 giây thì dừng.**
3. Phần mềm đã qua bốn bộ kiểm tra (mục 1) và qua các vòng review đối kháng + kiểm chứng độc lập. Các lỗi mức cao
   tìm được đều đã sửa và đã được người kiểm chứng độc lập xác nhận. Một số thay đổi nhỏ về sau chỉ có mình tự kiểm
   — liệt kê đủ ở bảng thứ hai của mục 1 và mục 7.
4. Module đo RPM là phần yếu nhất và tốn công nhất (4 vòng sửa code + 2 vòng chỉ thêm test và sửa chú thích). Nó
   được thiết kế theo hướng "thà dừng nhầm còn hơn chạy quá tốc", nên **cái giá là có thể dừng máy nhầm (E06/E07) khi
   tín hiệu RPM bẩn**; và như điểm 2 cho thấy, hướng đó vẫn có lỗ hổng. Với mạch KMZ10 hiện tại (khuếch đại rất lớn,
   độ trễ so sánh chỉ 69 mV) mình đánh giá khả năng tín hiệu bẩn là có thật. Sửa mạch theo hướng dẫn quan trọng không
   kém firmware. Tín hiệu sạch: E06 cắt sau 35–40 ms trong mọi thí nghiệm.
5. Dùng `set ppr 1`. Theo tính toán mạch thì kỳ vọng nam châm cho 1 chu kỳ/vòng, nhưng **đây là con số phải đo** (bước
   M0 của tài liệu mạch RPM), chưa ai đo. `set ppr 2` chỉ khi máy hiện sóng cho thấy hai xung gần bằng nhau, cách
   đều, ở nhiều tốc độ — nếu không, ppr 2 vừa dễ dừng nhầm vừa có nguy cơ đọc nửa tốc độ (khi đó E06 mù).
6. Chưa tăng version, chưa merge, chưa đụng `main`, server đang chạy thật vẫn là code cũ. Các việc đó chờ bạn quyết
   (mục 5).

## 1. Trạng thái và con số kiểm tra (nhánh tại `7a54a8e`)

| Bộ kiểm tra | Kết quả | Ghi chú |
|---|---|---|
| Biên dịch firmware, ESP32 core 3.3.11 (đúng bản CI ghim), `--warnings all` | Đạt, 0 cảnh báo, 1.229.200 byte | bản bench có ArduinoOTA: 1.282.416 byte, 0 cảnh báo; giới hạn flash 1.310.720 byte — **chỉ còn khoảng 2 % cho bản bench** |
| `tests/host/run.sh` (EGT, RPM, mô phỏng toàn bộ firmware) | Đạt: EGT 30 test / 0 lỗi; RPM 49 + 102 kiểm tra / 0 lỗi (14 dòng INFO ghi giới hạn đã biết); mô phỏng 118/118 | mô phỏng 118 kịch bản × 2 bản build |
| Đột biến module RPM (`tests/host/rpm/mutate.sh`) | 187 đột biến: 174 bị bắt, 0 lọt, 13 được chấp nhận có lý do — lượt đầy đủ ở `1ef4325` (phần code của `RpmV2.h` từ đó không đổi). Ở commit RPM cuối chỉ chạy lượt chọn lọc 59 đột biến: 46 bị bắt, 0 lọt, 13 chấp nhận | chạy khoảng 70 phút |
| Dashboard, Chromium không giao diện (`review-handoff/web/harness`) | Đạt: 1008 kiểm tra / 0 lỗi trong 37 kịch bản — chạy ở `1ef4325` (trang dashboard từ đó không đổi) | trang thật + Web Serial giả + ECU giả |
| Server (`review-handoff/server/check.sh --slow`, chỉ localhost) | Đạt: 467 kiểm tra / 0 lỗi, 1 mục bỏ qua vì máy thử không có IPv6 — chạy ngay trước commit `e16f957`; sau lần chỉnh câu chữ cuối cùng chỉ chạy lại bản không có mục chậm: 466 / 0 | dịch vụ AI thay bằng bản giả |

**Lưu ý: bốn bộ này không được chạy lại cùng lúc ở commit cuối.** Lượt chạy đủ cả bốn bộ trong một clone sạch gần nhất là ở
`1ef4325` (dashboard 1008 / 0, server 463 / 0, test host, hai bản compile, đột biến đầy đủ 174 / 0 / 13). Sau đó chỉ có ba
thay đổi, mỗi cái được kiểm riêng: câu chữ prompt server (`e16f957`: bộ kiểm tra server 467 / 0); chú thích + 4 dòng test
RPM (`527dabb`: trong clone sạch `tests/host/run.sh` đạt, header bỏ chú thích giống hệt bản trước, hai bản compile giữ
nguyên kích thước từng byte, 0 cảnh báo); và README. Mình không chạy lại cả bốn bộ ở commit cuối vì bạn yêu cầu dừng
tốn thêm; cách chạy lại nằm trong `review-handoff/RESUME.md` (khoảng 1,5 giờ máy).

Cái các con số này KHÔNG chứng minh:

- Không có gì về phần cứng: mạch RPM, EGT, relay, ESC, nguồn, nhiễu thật, thời gian thật của ESP32 hai nhân.
  Mô phỏng host chạy cùng mã nguồn firmware nhưng với phần cứng giả; lỗi do timing thật, driver thật, nhiễu thật
  sẽ không lộ ra ở đây.
- Mọi con số về RPM (tỉ lệ E06/E07 giả, các giới hạn) là từ chuỗi xung tổng hợp do mình và các agent tự nghĩ ra,
  không phải từ cảm biến thật. Nhiễu thật của mạch có thể giống hoặc không giống các dạng đã thử.
- Dashboard chỉ được chạy trong Chromium không giao diện với cổng serial giả; chưa ai bấm thử trên trình duyệt thật
  nối ECU thật. Một mục (chặn kéo-thả file vào trang) không kiểm được bằng harness, cần thử tay một lần.
- Server chỉ được kiểm trên localhost; mình không gửi request nào tới server thật của bạn.

Mức độ kiểm chứng độc lập (người kiểm chứng không phải người sửa) theo từng phần:

| Phần | Commit | Kiểm chứng độc lập |
|---|---|---|
| EGT (`EgtGuard.h`) | `daeb9a7` | Đạt |
| Sketch chính: serial không chặn, nút dừng, bảng E-STOP, OTA/WiFi/SD | `0e6d234` … `a6bb8ea`, `eab9704` | Bốn vòng đầu (tới `a6bb8ea`): đạt. Vòng 5 (`eab9704`: một dòng code trong đường nút dừng + test): đạt, và đã được kiểm chứng độc lập ngày 13/12 (bộ dò 57.200 lịch xen kẽ giữa vòng lặp và supervisor: 0 lần đầu ra bật lại, 0 lần báo nút trùng hoặc thiếu; 21 đột biến của người kiểm chứng). Bộ quét ngẫu nhiên của lượt đó tìm thêm 1 điểm mức thấp **có từ trước** (hai dòng báo cho một lần nhấn khi tiếp điểm rung lúc nhả) — ghi thành giới hạn ở mục 4, không sửa code |
| Module RPM (`RpmV2.h`) | `ed96678` → `b0bfdd4` → `a2e18de` → `85a7fe9` → `bcb1068` → `527dabb` | Vòng 2, 3, 4 đều có kiểm chứng độc lập. Vòng 4: 2 mục đạt, 1 mục đạt một phần, 3 điểm mới (2 mức thấp, 1 rất nhỏ). Vòng 5 và 6 chỉ thêm test + sửa chú thích (phần code của header giống hệt `85a7fe9`): **chỉ có kiểm tra của mình** trong clone sạch. Ở vòng 6, engineer đã chuyển phép đo của mình vào bộ test (cùng bộ sinh xung, cùng hạt giống) và ra đúng các con số — đó là chạy lại, không phải kiểm chứng độc lập |
| Dashboard | `d722d6c`, `8f08115`, `d44718f`, `cc260c8` | Vòng 1: đạt. Vòng 2 (`d44718f`): 10/11 mục đạt + người kiểm chứng tìm ra một lỗi mới mức thấp; lỗi đó sửa ở vòng 3 (`cc260c8`, 26 dòng), vòng này **chỉ có kiểm tra của mình** |
| Server (bảo mật, upload, giới hạn tần suất) | `2beb178`, `71bb7e6`, `0776669` | Đạt; các lần chỉnh câu chữ prompt trợ lý về sau (`9764ee5`, `918bbd8`, `e16f957`) **chỉ có kiểm tra của mình** — riêng `918bbd8` có một câu sai do chính mình viết (mục 7) |
| Tài liệu | `54583d1`, `1ef4325`, `cb51cf5`, `8489f45` | Một agent viết, một agent khác soát từng câu so với code (28 chỗ sửa; chạy lại 16 kịch bản mô phỏng + 6 kịch bản dashboard để đối chiếu chuỗi thông báo). Các đoạn số đo về `ppr 1` trong README là mình tự viết sau bước soát đó; bản đầu có câu sai (lượt soát báo cáo bắt được); bản hiện tại (`8489f45`) viết theo các dòng test của vòng 6 nhưng **chưa có ai ngoài mình soát lại**. **Chưa ai làm thử checklist trên bo thật** |

## 2. Đã sửa gì

**Firmware (`PROJECT_CURRENT/Firmware/ECU_ManualV1/`)**

- Khởi động và lỗi: mọi output về trạng thái an toàn ngay đầu `setup()` và khi panic; bật lại brown-out detector;
  supervisor trên nhân thứ hai + watchdog.
- Trip có chốt (E02…E07) + lệnh `ack` (bị từ chối khi nhiên liệu đang bật); giữ 1,5 s sau mỗi lần dừng; thổi làm mát
  sau dừng khẩn cấp (bảng quyết định theo nhiệt độ); watchdog liên kết (`hb`): mất trình duyệt / rút cáp thì cắt nhiên
  liệu (E04).
- Lệnh serial có khung kiểm tra; ghi serial không bao giờ chặn vòng lặp điều khiển — lệnh chưa chạy được trả
  `ERR:REFUSED|BUSY`, lệnh dừng luôn được xử lý trước (đây là một trong ba lỗi mức cao của vòng review cuối: dán
  nhiều dòng lệnh từng làm đứng vòng lặp).
- Nút dừng cứng do supervisor tự lấy mẫu (50 ms/lần, hai mẫu LOW liên tiếp là cắt van + đánh lửa + bơm) bất kể vòng
  lặp chính đang làm gì; giữ 3 s là tắt hết.
- Module RPM mới `RpmV2.h`: trạng thái tín hiệu rõ ràng (không còn "giá trị mô hình"), bảo vệ quá tốc E06, mất
  tín hiệu E07, khóa liên động khởi động (không quay thì không cho nhiên liệu + đánh lửa cùng lúc), nhận ra tín hiệu
  2 xung/vòng cách không đều (lỗi mức cao thứ hai của vòng review cuối).
- EGT `EgtGuard.h`: kiểm tra từng khung MAX31855, lọc gai đơn lẻ, EGT không hợp lệ kéo dài thì cắt nhiên liệu (E03)
  và luôn kèm thổi làm mát; báo `FAULT=UNCONFIRMED` khi chưa có mẫu nào được xác nhận.
- Cập nhật qua mạng: URL mặc định rỗng, kiểm MD5, từ chối khi máy nóng (trên 100 °C) hoặc EGT lỗi; ArduinoOTA chỉ
  có trong bản bench (cờ build). Ghi cấu hình NVS/SD bị hoãn khi máy đang chạy.
- Telemetry / log SD mới (build id, cột mới, mỗi lần boot một file).

**Dashboard (`PROJECT_CURRENT/Tools/index.html`)**

- Đường dừng ưu tiên: nút dừng tác động ngay khi nhấn xuống, phím tắt hoạt động cả khi đang hiện hộp thoại.
- Kết nối lại không tự gửi lệnh nào; khi mở cổng, trang nhả RTS rồi DTR theo thứ tự có thời gian chờ để không tự gây
  reset ECU (lỗi mức cao thứ ba của vòng review cuối) — **nhưng** với bo / driver tự kéo RTS trước DTR lúc mở cổng thì
  ECU vẫn có thể reset khi kết nối (giới hạn đã biết; bước 3 của checklist kiểm việc này trên từng máy tính); hỏi lại
  lần hai khi lần cuối máy chưa dừng nguội.
- Giao thức v2 (heartbeat, khung lệnh), hiển thị mã lỗi / lý do từ chối, cảnh báo máy nóng kèm nút làm mát.
- Dòng lệnh nâng cao không bao giờ gửi lệnh cấp năng lượng; lệnh nguy hiểm gõ tay cần xác nhận lần hai.
- Che tên mạng, mật khẩu, địa chỉ, URL trên console và trước khi gửi log đi phân tích.
- Nạp firmware qua USB từ trang; hộp thoại cập nhật qua mạng nói rõ ECU biết gì về file trên server.
- Thư viện bên thứ ba đi kèm trong `vendor/` (không tải từ CDN lúc chạy).

**Server (`server.js`)**

- Upload firmware và phân tích log yêu cầu admin token; kiểm tra file upload; thư mục lưu riêng; giới hạn tần suất
  theo client; header bảo mật; phục vụ file chỉ trong các thư mục định trước.
- `/firmware.bin` trả đúng kiểu ECU cần (MD5, 304 khi không đổi).
- Prompt của trợ lý AI viết lại theo firmware và dashboard hiện tại (mã lỗi, lý do từ chối, nút có thật).

**CI / script**

- Ghim phiên bản ESP32 core; chạy test host trước khi build; chỉ deploy sau khi build thành công, một đường duy
  nhất; `bump-version.js` chỉ sửa các marker version tường minh.

**Test mới (không có trước đợt này)**: test host cho EGT và RPM, mô phỏng toàn bộ firmware (118 kịch bản), bộ đột
biến cho module RPM, harness dashboard (37 kịch bản), bộ kiểm tra server.

**Tài liệu**: `PROJECT_CURRENT/README.md` (tham chiếu lệnh, mã lỗi, telemetry, thay đổi hành vi, giới hạn đã biết);
`PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md` (mới: 11 điều kiện trước + 17 bước, không nhiên liệu);
`tests/host/README.md` (mới); CHANGELOG (mục Unreleased); README gốc. Ba tài liệu phần cứng
(`RPM_FRONTEND_REWORK.md`, `EGT_GLOWPLUG_GROUNDING.md`, `STARTER_MOTOR_IMPLEMENTATION_GUIDE.md`) được sửa cho khớp
firmware — sketch thử ESC trong đó nay dùng LEDC trực tiếp và tự về 1000 µs sau 10 s.

## 3. Hành vi thay đổi mà bạn sẽ thấy khi vận hành

Danh sách đầy đủ (15 mục) nằm trong `PROJECT_CURRENT/README.md`, mục "Thay đổi hành vi trong bản cập nhật này", và
trong checklist chạy thử. Những điểm dễ gây bất ngờ nhất:

1. **Trip có chốt.** Sau E02…E07 phải gõ `ack` (hoặc bấm nút ACK) mới chạy lại được; `ack` bị từ chối khi nhiên liệu
   còn bật. Sau mọi lần dừng, lệnh thêm nhiên liệu / đánh lửa bị từ chối trong 1,5 s.
2. **Mất liên kết là dừng.** Đóng tab, rút cáp USB, trình duyệt treo quá `linktimeout` (mặc định 3 s): ECU cắt nhiên
   liệu (E04). `set linktimeout 0` tắt hẳn cơ chế này — đừng dùng khi có nhiên liệu.
3. **Không quay thì không được vừa đánh lửa vừa cấp nhiên liệu.** `ign on` khi nhiên liệu đang chảy, hoặc bật bơm khi
   bugi đang bật, bị từ chối với `NO_ROTATION` nếu không có bằng chứng trục quay: **đầu ra** đề (giá trị đã qua ramp,
   không phải lệnh vừa gửi) trên 1000 µs, hoặc RPM hợp lệ đáng tin trên 1000. Hệ quả: gửi `ign on` / lệnh bơm trong
   vài ms sau lệnh `starter` có thể bị từ chối vì ramp chưa kịp tăng — gửi lại; và đề chỉ hơi trên 1000 µs (rotor chưa
   chắc quay) đã được tính là "đang quay". EGT không hợp lệ thì lệnh thêm nhiên liệu bị từ chối với `EGT_INVALID`.
4. **Hai kiểu dừng khác nhau — dễ nhầm:**
   - *Dừng khẩn cấp* (`estop` / `coolstop`, phím Space, nút 🛑, nhấn ngắn nút cứng, mọi lỗi E0x, mất liên kết): cắt
     bơm, van, bugi; **nếu máy còn nóng thì đề tự chạy thổi làm mát** tới khi nguội hoặc hết thời gian. Dừng khẩn cấp
     do người bấm khi máy nguội không tắt đề đang chạy.
   - *Tắt toàn bộ* (`alloff` / `stop` / `off` / `shutdown`, Shift+Space, nút ⚡ TẮT TOÀN BỘ, giữ nút cứng 3 s): tắt
     hết kể cả đề, **không bao giờ thổi làm mát** dù máy đang nóng (ECU in cảnh báo, dashboard hiện nút "🌀 Thổi làm
     mát (coolstop)" — phải tự bấm).
5. **Nút dừng cứng:** một lần bấm = một dòng `-> [BUTTON]`; giữ 3 s = tắt hết. Nếu chân nút bị LOW ngay từ lúc
   cấp nguồn (dây chạm mát, nút kẹt) thì firmware coi như KHÔNG có nút cho tới khi thấy chân lên HIGH một lần; nút kẹt
   LOW *sau* khi khởi động thì mọi lần cấp điện lại đều bị cắt ngay và báo E-STOP — xem mục 4 và 5.
6. **RPM hiển thị trạng thái tín hiệu**: `SIG=OK / STALE / LOST / NONE` và `RNOISE=CLEAN / WARN / NOISY / NO_SIGNAL /
   AMBIG / UNTRUSTED`. Khi tín hiệu mập mờ (`AMBIG`) số hiển thị là 0 (`SIG=LOST`); bảo vệ quá tốc khi đó vẫn xét
   trên giá trị ứng viên cao hơn. Khi `RNOISE=NOISY` thì **có thể không có giá trị nào để xét E06** (điểm 2 của mục 0).
7. **Sau khi kết nối**, nếu trang đã thấy dòng khởi động của ECU mà telemetry chưa tới thì hiện "ECU ĐANG KHỞI ĐỘNG"
   tối đa 7 s thay cho băng mất kết nối (nên băng mất kết nối có thể hiện muộn tới 7 s trong trường hợp đó).
8. **Cập nhật qua mạng** phải tự đặt URL (`set ota url …`); mặc định rỗng. Máy nóng hoặc EGT lỗi thì bị từ chối.
9. **Server:** phải có `ADMIN_TOKEN` trong `.env` (ít nhất 16 ký tự, không có khoảng trắng) thì upload firmware /
   phân tích log mới dùng được; thiếu hoặc không hợp lệ thì các API đó trả 503 (xem `.env.example`).

## 4. Giới hạn đã biết và đánh đổi đã chấp nhận

Tất cả số liệu RPM dưới đây là từ mô phỏng với chuỗi xung tổng hợp. Lưu ý khi đọc các con số "trễ": trong mô phỏng
tốc độ dừng tăng ở 1,1 × giới hạn; một động cơ thật đang tăng tốc 20.000–50.000 RPM/s thì mỗi giây trễ là vượt thêm
20.000–50.000 RPM.

**RPM — bảo vệ quá tốc khi tín hiệu xấu (`set ppr 1`), xếp theo mức nghiêm trọng:**

- **(A) Nhiễu kéo dài trong lúc tăng tốc, động cơ chưa đạt chuẩn: E06 mù.** Thí nghiệm: máy chạy 12.000–25.000 RPM
  (dưới ngưỡng đạt chuẩn 30.000), số đọc đang hợp lệ; từ một thời điểm, trong một phần số vòng quay có thêm một
  xung ở vị trí ngẫu nhiên, kéo dài mãi; 1 s sau máy tăng tốc 50.000 RPM/s vượt giới hạn; KHÔNG mất xung. 32 lần
  chạy mỗi mức: xung thừa ở 5 % số vòng: E06 trễ nhiều nhất 68 ms; 10 %: 382 ms; 20 %: 1,3 s (4 lần trễ hơn 1 s);
  **30 %: 21/32 lần không có E06 trong 2 s; 50 % và 75 %: 32/32 lần; 100 %: 20/32** (5 lần khác bị E06 giả
  trước khi vượt). Cơ chế: module xếp chuỗi xung đó vào loại "nhiễu", không có giá trị nào để xét E06
  (`RNOISE=NOISY`, `SIG=LOST`, `RPM=0`), và E07 chỉ hoạt động khi động cơ đã đạt chuẩn. Cảnh báo duy nhất là `EV:W07`
  (sau 3 s có nhiên liệu mà không có số đọc đáng tin, lặp lại mỗi 5 s). Cùng loại nhiễu với động cơ **đã đạt chuẩn**
  (giới hạn 80.000 / 100.000, đang chạy 31.000–45.000 RPM, tăng tốc 50.000 và 150.000 RPM/s, 256 lần chạy mỗi mức,
  tổng 1.280): nhiên liệu bị cắt bởi E07 hoặc E06 ở **mọi** lần chạy, muộn nhất 1,48 s sau khi vượt giới hạn (trễ hơn
  1 s ở 16 lần; trên lưới rộng hơn 2.560 lần chạy: 35 lần, muộn nhất 1,52 s). Lý do trễ hơn 1 s: giữa lúc nhiễu vẫn có
  vài lần đọc hợp lệ, mỗi lần như vậy làm khoảng chờ 1,5 s của E07 tính lại từ đầu. Với xung thừa ở từ 30 % số vòng trở
  lên thì đa số lần E07 cắt *trước* cả khi vượt (181 / 250 / 256 trên 256 lần ở mức 30 / 50 / 100 %) — tức là dừng nhầm
  do nhiễu. Các con số này nay nằm trong bộ test (dòng thông tin P18al, P18am, P18an) ở `527dabb`.
  *So với firmware cũ* (mình tự chuyển thuật toán RPM cũ sang máy tính và cho chạy cùng chuỗi xung; **bản chuyển này và bảng dưới đây chỉ có mình tự kiểm, chưa có kiểm chứng độc lập — coi là định hướng, chưa phải số liệu đã được xác nhận**):
  ở giới hạn mặc định 160.000 thì bản cũ **không bao giờ cắt được** trong bất kỳ tình huống nào (số đọc trên 160.000
  bị loại, và bộ lọc 450 µs chặn mọi xung trên khoảng 133.000 RPM). Với giới hạn đặt thấp hơn:

  | Tình huống | Bản cũ: không cắt | Bản mới: không cắt |
  |---|---|---|
  | Tín hiệu sạch, tăng tốc 50.000 RPM/s, giới hạn 60.000 | 16/16 (số đọc sụp về 0) | 0/16 (cắt sau 40 ms) |
  | Tín hiệu sạch, tăng tốc 20.000 RPM/s | 0/32 (trễ 0,3 s) | 0/32 (trễ 0,04 s) |
  | Mất ngẫu nhiên 30 % / 40 % số xung, 20.000 RPM/s | 14/32 / 32/32 | 0/32 / 0/32 (trễ nhiều nhất 0,17 / 0,47 s) |
  | Đợt xung đôi 1 s rồi mất 30 % / 40 % số xung, 20.000 RPM/s | 14/32 / 32/32 | 1/32 / 15/32 |
  | Nhiễu dày kéo dài (3 xung thừa mỗi vòng) | 32/32 | 0–1/32 |
  | **Nhiễu thưa kéo dài ở 30 % / 50 % số vòng, giới hạn 60.000, 20.000 RPM/s** | **0/16 / 0/16** (trễ 0,2–0,3 s) | **10/16 / 16/16** |
  | Như trên, giới hạn 100.000 | 2/16 / 16/16 | 7/16 / 16/16 |

  Tức là: ở giới hạn mặc định bản cũ không bảo vệ gì; nhưng với **giới hạn đặt thấp và tăng tốc chậm**, bản cũ cắt
  được dưới nhiễu thưa kéo dài (nó nhận cả xung nhiễu vào phép tính nên đọc cao lên) còn bản mới thì không, vì bản
  mới từ chối đọc. Đây là điểm duy nhất mình đo được mà bản mới kém bản cũ — xem quyết định số 1.
- **(B) Sau một đợt "xung đôi" đã xác lập mà tín hiệu lại mất xung: E06 trễ hoặc không đến.** "Xung đôi đã xác lập" =
  một xung thừa đều đặn ở giữa chu kỳ kéo dài từ 0,8 s. Sau đợt đó, chuỗi xung đơn còn lại vẫn bị coi là mập mờ
  **bao lâu cũng vậy** chừng nào tốc độ không đổi hoặc đổi chậm (đo tới 3 s sau khi đợt xung đôi kết thúc): `SIG=LOST`,
  `RPM=0`, E06 xét trên giá trị gấp đôi tốc độ thật. Số đọc chỉ hợp lệ lại khi tốc độ tăng rất nhanh so với tốc độ
  hiện tại (trong thí nghiệm: 50.000 RPM/s từ 12.000–15.000 RPM thì thoát, từ khoảng 17.400 RPM trở lên thì không).
  Hệ quả 1 (an toàn, dừng nhầm): tăng ga từ trạng thái đó thì E06 cắt ở **khoảng nửa giới hạn** (tăng 20.000 RPM/s:
  32/32 lần, ở 0,51 × giới hạn trong các lần mình xem chi tiết; tăng 50.000 RPM/s: 14/32 lần). Hệ quả 2 (không an
  toàn): nếu thêm vào đó tín hiệu mất ngẫu nhiên một phần số xung thì nhiều lần đánh giá không có giá trị nào để xét
  E06. Thí nghiệm "đợt xung đôi 1 s lúc không tải; 1 s sau tăng tốc 50.000 RPM/s vượt giới hạn; mất ngẫu nhiên p số
  xung", 32 lần chạy mỗi mức: p = 10 %: trễ nhiều nhất 0,27 s; 20 %: 2 lần trễ hơn 1 s, **1 lần không cắt trong 2
  s**; 30 %: 10 lần trễ hơn 1 s (tệ nhất khoảng 2 s), **8 lần không cắt**; 40 %: 23 lần không cắt. Không mất xung:
  E06 sau 38–40 ms (hoặc cắt sớm ở nửa giới hạn như trên). (Bộ test ghim cùng kịch bản với 48 lần chạy ở 10–30 %:
  21 lần trễ hơn 100 ms, 7 lần hơn 1 s, 3 lần không có E06; không có quy tắc vòng 4 thì 19 / 6 / 3.) Động cơ đã đạt
  chuẩn thì trạng thái `LOST` kéo dài 1,5 s sẽ bị E07 cắt trước.
- **(C) Chỉ mất xung, hoặc nhiễu đã kết thúc rồi mới mất xung** (không có đợt xung đôi trước đó). Chỉ mất xung: E06
  trễ nhiều nhất 0,04 / 0,10 / 0,18 / 0,69 s ở mức mất 10 / 20 / 30 / 40 % số xung; không lần nào mất E06 (96 lần chạy
  mỗi mức). Nhiễu ở vị trí ngẫu nhiên kéo dài 1 s rồi **kết thúc**, sau đó mới mất xung: gần như vậy (tới 0,37 s ở mức
  mất 30 %, 0,69 s ở 40 % khi tăng tốc 1 s sau khi nhiễu hết), trừ một trường hợp: tăng tốc ngay trong 0,1 s sau khi
  nhiễu hết, với mức mất 40 % — 1 lần trễ 1,5 s và 2 lần không có E06 (cả hai ở dạng nhiễu dày nhất: 2/32 lần chạy
  của ô đó, 2/192 của cả mức). Nhiễu ngẫu nhiên đã kết thúc gần như không để lại gì — khác với đợt xung đôi ở (B).
  Bản nháp trước của báo cáo này và README ghi sai chỗ này ("số đọc không hợp lệ sau nhiễu" nói chung); đã sửa.
- **(D) Đọc thấp / không cắt được trong các trường hợp khác** (đã ghi trong README, mục "Giới hạn đã biết"): chuỗi
  mất đều 2 trong 3 xung đọc 1/3 tốc độ thật; sau khi ECU khởi động lại lúc rotor đang quay nhanh, số đọc không bao
  giờ "đáng tin" nên E07 không được kích hoạt — nếu khi đó xung cũng mất ở gần giới hạn thì chuỗi RPM không tự cắt
  nhiên liệu; xung mất hẳn ngay dưới 0,85 × giới hạn chỉ được cắt bởi quy tắc E07 chậm (khoảng 2 s sau xung cuối).
- Chuỗi xung đôi đều kéo dài sẽ dừng máy bằng E06 ở khoảng NỬA giới hạn (cố ý: không phân biệt được với tốc độ gấp
  đôi thật).
- Nhiễu lúc không tải không còn khóa số đọc (vòng 4): 0/960 lần E07 trong mô phỏng, trước đó khoảng 65 %. Người
  kiểm chứng độc lập chạy 60.000 lần so sánh với bản trước: **không mất lần E06 thật nào**, E06 giả giảm (3718 →
  3546), E07 trong lúc tín hiệu vẫn còn: bớt 163, thêm 36; ở ppr 2 kết quả giống hệt từng byte (40.000 lần).
- **Cái giá của quy tắc vòng 4 (đã đo):** ở ppr 1, một giá trị gần gấp đôi (1,8–2,2 lần) số đọc hợp lệ gần nhất
  luôn bị coi là xung thừa chứ không phải tăng tốc. Nếu máy tăng tốc gấp đôi thật đúng lúc tín hiệu bị nhiễu hoặc
  mất, số đọc không hợp lệ tới khi giá trị tham chiếu cũ hết hạn (2 s) — E07 nếu máy đã đạt chuẩn (hai thí nghiệm:
  499 thay vì 492 trên 720 lần chạy; 122 thay vì 114 trên 180). E06 vẫn xét trên giá trị ứng viên cao hơn nên với
  tín hiệu sạch không trễ; trên 12.064 lần vượt giới hạn trong mô phỏng, E06 đến trễ hơn ở 61 lần (2 lần trễ hơn
  100 ms), sớm hơn ở 6 lần. Lời giải thích ban đầu của kỹ sư vòng 4 ("ứng viên bị từ chối là cặp xung do nhiễu") bị
  người kiểm chứng bác: đó có lúc chính là tốc độ thật.
- Hiếm (3/96 lần chạy mô phỏng, có từ trước): máy tăng tốc gấp đôi dưới nhiễu kéo dài hơn 2 s, rồi ngay sau đó một
  xung thừa cách đều — chuỗi đó được đọc "hợp lệ" ở gấp đôi tốc độ thật và giữ như vậy. Hậu quả là dừng nhầm (E06 ở
  nửa giới hạn hoặc E07), không che quá tốc.

**RPM, `set ppr 2`:**

- Dừng nhầm E06: khi máy chạy **trên nửa giới hạn tốc độ**, một đợt nhiễu chèn đều một xung mỗi chu kỳ dài hơn
  khoảng 30 ms có thể gây E06 (đợt 10 và 20 ms: 0 lần trong mô phỏng; xác suất mỗi đợt khoảng (độ dài − 30 ms) /
  100 ms). Một đợt 10–80 ms mỗi 5 s cho khoảng 1–3 lần dừng nhầm mỗi phút; mỗi giây một đợt thì 10–28 lần mỗi phút.
  Ở 0,30 × giới hạn: 0. Ngay dưới nửa giới hạn (0,35–0,49 ×) với đợt nhiễu dày (từ 1 đợt mỗi giây): khoảng 0,3 lần
  E06 giả mỗi phút — có ở mọi phiên bản; vòng 3 chỉ làm tăng thêm khoảng 0,01 lần mỗi phút. Nhiễu rời rạc (vài gai
  30 µs): 0. Lý do chấp nhận: ở ppr 2 không thể phân biệt "xung thứ hai thật vừa xuất hiện" với "nhiễu chèn xung";
  chọn hướng dừng nhầm thay vì bỏ sót quá tốc.
- Đọc nửa tốc độ: nếu từ đầu chỉ thấy một trong hai xung thì số đọc là một nửa và **E06 mù** (đúng với mọi phiên
  bản, kể cả firmware cũ). Xung thứ hai hiện ra dưới 0,8 s rồi mất thì số đọc quay lại nửa tốc độ.
- Một cặp xung rồi chuỗi xung đều gấp đôi kéo dài mãi: không bao giờ VALID, E07 sau 1,5 s (E06 vẫn hoạt động).
- Nhiễu lúc chạy không tải (0,20–0,25 × giới hạn) có thể khóa số đọc rồi E07 (khoảng 88 % các trường hợp nhiễu kiểu
  đó trong mô phỏng).

**Cả hai cài đặt `ppr`:** hai đợt nhiễu ngắn trong 700 ms khi máy đang tăng tốc từ 30.000 RPM/s trở lên có thể gây
E06 ở khoảng nửa giới hạn (5/10 lần trong mô phỏng). Có từ trước, không sửa.

**Nút dừng cứng**: nhiễu giữ chân nút LOW lâu hơn khoảng 0,2 ms ở hai mẫu liên tiếp (cách 50 ms) sẽ dừng máy;
chân LOW từ lúc cấp nguồn thì nút bị bỏ qua hoàn toàn cho tới khi thấy HIGH; nút kẹt LOW sau đó thì mọi lần cấp điện
lại đều bị cắt và báo E-STOP; một số trường hợp thời gian hiếm (vòng lặp đứng lâu đúng lúc nhả nút) làm thiếu dòng
báo hoặc thiếu ALL-OFF; khi lệnh ghi đầu ra của vòng lặp chính và lần cắt của supervisor chồng nhau, đầu ra bị cắt
có thể có một xung khoảng 1 µs và ESC bơm có thể nhận thêm một khung 50 Hz với độ rộng cũ (giá trị an toàn luôn là
giá trị cuối cùng); một lần nhấn có thể cho **hai** dòng báo E-STOP nếu lần nhấn đó do supervisor báo (vòng lặp chính đang đứng) và một mẫu của supervisor rơi đúng lúc tiếp điểm rung khi nhả: thêm một dòng báo và một dòng log SD, thời gian khóa 1,5 s sau E-STOP được tính lại, không đầu ra nào được cấp điện lại (có từ trước; lượt kiểm chứng độc lập của thay đổi nút dừng ngày 13/12 mới tìm ra, 1 trong 2.000 ca ngẫu nhiên của một hạt giống). Việc cắt nhiên liệu không bị mất trong mọi trường hợp đã thử.

**Dừng**: `stop` / `off` / `shutdown` / TẮT TOÀN BỘ / giữ nút 3 s không thổi làm mát (điểm 4 của mục 3) — máy nóng bị
tắt kiểu này sẽ không được làm mát nếu bạn không bấm `coolstop`.

**Kết nối**: mở cổng serial có thể reset ECU trên bo / driver kéo RTS trước DTR (điểm đã nêu ở mục 2).

**Dashboard**: mạng Wi-Fi mở tên `off` / `disconnect` không nối được từ hộp thoại (trùng lệnh tắt Wi-Fi);
ECU giả của harness không mô phỏng hết firmware (không có dòng EV:A03/A04 khi trip, không mô phỏng `PEGT=ERR`).

**Flash**: bản bench có ArduinoOTA chỉ còn khoảng 28 kB trống. Thêm tính năng nữa sẽ phải đổi bảng phân vùng hoặc
bỏ bớt.

**Mô phỏng với mô hình thời gian UART bật cho mọi kịch bản** (`SIM_UART_ALL=1`): 115/118 — ba kịch bản không qua là
do chính mô hình thời gian (lệnh bị trả BUSY đúng thiết kế), đã ghi tên trong README của test; chế độ mặc định 118/118.

## 5. Việc cần bạn quyết định

| # | Quyết định | Khuyến nghị của mình |
|---|---|---|
| 1 | **E06 mù khi nhiễu kéo dài lúc chưa đạt chuẩn (mục 4 A), và E06 trễ / không đến sau đợt xung đôi + mất xung (mục 4 B)** | **Chưa sửa, và mình không muốn sửa khi chưa có ý kiến của bạn**, vì cả hai cách sửa đều đổi hành vi lúc khởi động. Cách (a): *có nhiên liệu mà số đọc RPM không hợp lệ quá một thời gian đặt trước (ví dụ 1,5–3 s) thì cắt nhiên liệu, kể cả khi chưa đạt chuẩn* — tức là biến cảnh báo `W07` thành trip. Đơn giản, chặn được cả (A) và (B); cái giá: tín hiệu RPM xấu thì **không nổ máy được** cho tới khi sửa mạch, và phải quy định ngoại lệ cho lúc mồi nhiên liệu / thử bơm khi rotor đứng yên (không có xung nào). Cách (b): *khi không có chuỗi xung nhất quán, lấy tần số xung đếm được làm giá trị xét E06* (đọc cao khi nhiễu chèn xung = dừng sớm; không giúp gì khi mất xung); cái giá: một "tone" nhiễu vài kHz như đã thấy trong log cũ sẽ dừng máy ngay. **Mình khuyên (a)**, sau khi sửa mạch và có log tín hiệu thật (`rpmdetail on`, log SD). Mỗi cách cần một vòng thiết kế + test + kiểm chứng độc lập riêng (ước lượng thô: tương đương một vòng RPM trước đây). Trong lúc chờ: quy tắc vận hành ở điểm 2 của mục 0 là bắt buộc. |
| 2 | `set ppr 1` hay `2` | **ppr 1**, trừ khi máy hiện sóng cho thấy hai xung cách đều ở nhiều tốc độ. Số chu kỳ mỗi vòng của nam châm phải đo ở bước M0 (kỳ vọng theo mạch: 1). |
| 3 | Cập nhật qua mạng (OTA) | Nếu bật đăng nhập ở lớp proxy cho cả tên miền thì ECU không đăng nhập được: phải miễn đăng nhập cho đúng đường dẫn `/firmware.bin`, hoặc chấp nhận chỉ nạp qua USB. Mình nghiêng về **chỉ nạp qua USB** cho tới khi mọi thứ ổn định trên bàn. |
| 4 | Từ chối lệnh cấp năng lượng khi chân nút dừng đang LOW | **Chưa làm** (là thay đổi hành vi, cần bạn đồng ý). Nên làm: nút kẹt / dây chạm mát từ lúc cấp nguồn hiện giờ chỉ lộ ra khi bạn bấm thử nút trước mỗi lần chạy. Nếu không làm thì bước "bấm thử nút, phải thấy `-> [BUTTON]`" trong checklist là bắt buộc. |
| 5 | Tăng version + merge vào `main` | **Chưa**, cho tới khi xong checklist trên bàn. Merge vào `main` sẽ kích hoạt tăng version, build và deploy server trên runner của bạn. Trước khi deploy phải đặt `ADMIN_TOKEN` (ít nhất 16 ký tự, không khoảng trắng; và `UPLOAD_DIR` nếu cần) trong `.env` của server. |
| 6 | Thư mục `review-handoff/` | Giữ tới khi merge xong rồi xoá (khoảng 26.000 dòng báo cáo / phiếu việc / công cụ; harness dashboard và bộ kiểm tra server cũng nằm trong đó — nếu muốn giữ hai bộ test này lâu dài thì chuyển sang `tests/` trước khi xoá). |
| 7 | Bộ nhớ flash | Nếu muốn giữ ArduinoOTA lâu dài: đổi bảng phân vùng. Nếu không: bỏ hẳn cờ build đó. |
| 8 | Quy tắc vòng 4 ở ppr 1 ("gần gấp đôi = xung thừa", một dòng code trong `contradicts()`): giữ hay bỏ | **Giữ.** Bỏ thì nhiễu lúc không tải lại khóa số đọc và dừng máy bằng E07 (khoảng 65 % các đợt nhiễu kiểu đó trong mô phỏng); giữ thì trả cái giá ở mục 4. Không tìm thấy lần E06 thật nào bị mất vì quy tắc này. Nếu bạn muốn ưu tiên tuyệt đối cho E06 sớm thì bỏ một dòng đó là quay về hành vi cũ. |

## 6. Phần cứng — khuyến nghị (đo trước, sửa sau)

Chi tiết: `PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md`, `EGT_GLOWPLUG_GROUNDING.md`. Tóm tắt:

- **Mạch RPM (KMZ10A → INA826 → LM358 ×2 → LMV393 → GPIO33):** chuỗi khuếch đại đang bão hòa và làm việc như bộ dò
  qua không với độ trễ chỉ 69 mV; trong 15/71 phiên log có một "tone" 2,5–3,3 kHz chưa rõ nguồn gốc. Trình tự trong
  tài liệu: M0 → M1 → M2 → W2 → M3 → M4 → (W1) → nghiệm thu. (M0) kiểm tra D1 — zener 3,3 V ở chân GPIO; mình **không
  biết** nó có đang lắp hay không: nếu có thì tháo — rồi đo biên độ và số chu kỳ/vòng khi quay tay với đề KHÔNG cấp
  điện; (M1) pull-up 10k → 2,2k, tụ 1 nF sau điện trở nối tiếp (KHÔNG dùng 100 nF); (M2) chọn độ khuếch đại theo biên
  độ đo được; (W2) bước đi dây bắt buộc trước M3 theo tài liệu; (M3) tăng độ trễ so sánh và lấy ngưỡng từ VREF; (M4)
  giới hạn băng thông trước bộ so sánh; (W1, tùy chọn) lọc nguồn cho bo cảm biến. So số RPM hiển thị với một máy đo
  vòng quay độc lập khi chạy thử. Với giới hạn (A) ở mục 4, việc làm sạch tín hiệu này là điều kiện để bảo vệ quá tốc
  có ý nghĩa.
- **EGT / bugi:** bugi một cực (hồi dòng qua thân máy), cặp nhiệt hai dây. Đo thông mạch giữa dây cặp nhiệt và vỏ
  đầu dò: nếu thông (loại nối mát) thì thân máy không được nối với GND của ECU và nguồn bugi không được chung cực
  âm với ECU/ESC — hoặc đổi sang đầu dò cách điện. Chưa xác nhận được bạn đang ở trường hợp nào.
- **Nút dừng:** lọc RC ở chân vào, dây ngắn, xoắn hoặc bọc chống nhiễu.
- **Reset:** tụ trên chân EN; điện trở kéo xuống ở đầu vào driver van / đánh lửa và đường tín hiệu ESC (reset mềm
  không reset LEDC/GPIO — firmware đã ép output an toàn ngay đầu `setup()`, nhưng phần cứng kéo xuống vẫn nên có).
- **Nguồn:** brown-out detector đã bật lại; nếu nguồn sụt khi đề kéo, bạn sẽ thấy `RST=BROWNOUT` — sửa nguồn (tụ
  lớn / BEC riêng cho ECU), đừng tắt detector.
- **ESC:** xuất PWM bằng LEDC trực tiếp (`escAttach()` / `escWriteUs()`), không dùng ESP32Servo (bài học trong `CLAUDE.md`).

## 7. Sự cố và sai sót trong quá trình làm (kể cả của mình)

Mình ghi lại để bạn biết độ tin cậy của kết quả, không phải để kể công.

1. **Một bản sửa của đợt này đã tự gây ra lỗi mức cao.** Ở commit `4d50432`, đường xử lý nút dừng mới có thể bỏ sót
   một lần bấm ngắn 100–150 ms trong một số nhịp vòng lặp hiếm. Người kiểm chứng độc lập bắt được; phải làm lại ở
   `775d300` rồi chỉnh tiếp ở `a6bb8ea`, `eab9704` (tổng cộng 5 vòng cho nút dừng). Bài học: phần nút dừng nhạy với
   thứ tự thời gian của hai nhân — mô phỏng không thay được việc bấm thử trên bo thật.
2. **Module RPM cần 4 vòng sửa code + 2 vòng chỉ thêm test / sửa chú thích, và vẫn còn lỗ hổng (mục 4 A, B).** Mỗi
   vòng sửa một vấn đề lại lộ ra vấn đề khác: vòng 2 đạt một phần + 5 điểm mới; vòng 3 sửa được nhưng sinh hai hành
   vi mới ở ppr 2 (nay là giới hạn được chấp nhận) và để lọt hai bản đột biến trên dòng bảo vệ quá tốc (thiếu test,
   đã bổ sung ở vòng 4); vòng 4 sửa được việc nhiễu khóa số đọc ở ppr 1 nhưng có cái giá đo được (mục 4), và một bản
   đột biến từng được xếp "chấp nhận được" với lý do sai — người kiểm chứng chỉ ra, vòng 5 đã thêm test ghim. Giới
   hạn (A) — nặng nhất — **không do vòng review nào tìm ra**: nó nằm sẵn trong thiết kế từ vòng đầu ("nhiễu thì không
   đọc"), được ghi nhận chung chung là "nhiễu lấn át tín hiệu có thể che quá tốc", và chỉ được đo ra con số (30 % số
   vòng là đủ) trong ngày cuối khi mình kiểm lại một câu trong báo cáo. Hệ quả: **module RPM chưa ở trạng thái
   "xong", mà ở trạng thái "biết rõ nó sai ở đâu"**; tín hiệu sạch thì nó đúng trong mọi thí nghiệm.
3. **Bản nháp báo cáo này có lỗi do mình viết, lượt soát độc lập bắt được**: 4 chỗ sai (số commit; ghi "đạt sau 5
   vòng" cho phần chưa ai kiểm chứng độc lập; "dưới nửa giới hạn: 0" ở ppr 2; "mở cổng không còn làm reset ECU"), 2
   chỗ không có bằng chứng, 12 chỗ dễ hiểu lầm, 8 điểm thiếu. Tất cả đã sửa trong bản này. Nặng nhất: câu "E06 có
   thể trễ tới khoảng 1 s" mà chính mình thêm vào prompt trợ lý của server (`918bbd8`) và README — số đo thật là
   khoảng 2 s hoặc không đến; và câu "điểm yếu là lúc số đọc không hợp lệ sau nhiễu" — phép đo lại cho thấy sai
   (mục 4 B, C). Đã sửa: prompt server ở `e16f957`, README ở `8489f45`, chú thích trong `RpmV2.h` ở `527dabb`.
4. **Dashboard vòng 2 gây một lỗi mới mức thấp** (console hiện mật khẩu Wi-Fi với một dạng lệnh ít gặp); sửa ở vòng 3.
5. **Ước lượng sai.** Mình nói "khoảng 15–20 giờ"; thực tế từ tối thứ Sáu tới Chủ nhật, và mức dùng vượt xa dự tính.
   Ngày 13/12 bạn phải nhắc "lâu quá, tốn token quá" mình mới cắt các vòng kiểm chứng còn lại — lẽ ra mình phải tự
   dừng và hỏi bạn sớm hơn, ngay khi thấy mỗi vòng kiểm chứng lại mở ra một vòng mới.
6. **Vượt hạn mức tuần.** Tối 11/12 phiên này chạm hạn mức tuần (riêng phiên này khoảng 264M đơn vị quy đổi trong
   tuần đó), bị chặn khoảng 21 giờ và làm **lượt chạy 22:30 UTC ngày 11/12 của tác vụ hẹn giờ "Tóm Tắt" của bạn thất
   bại**. Tuần mới (từ 14:00 UTC 12/12) phiên này đã dùng khoảng 156M đơn vị quy đổi (tính tới 07:05 UTC ngày 13/12) — tức một phần lớn hạn mức tuần của bạn đã
   mất trong hai ngày đầu. Nếu các tác vụ khác của bạn trong tuần này bị giới hạn thì đây là nguyên nhân.
7. **Những thay đổi chỉ có mình tự kiểm** (không có người kiểm chứng độc lập riêng): dashboard vòng 3 (`cc260c8`); câu
   chữ prompt server (`9764ee5`, `918bbd8`, `e16f957`); vòng 5 và 6 của module RPM (chỉ test + chú thích: `bcb1068`, `527dabb`); đoạn `ppr 1` của README (`8489f45`); các phép đo ở mục 4 A–C ngoài phần đã thành dòng test; bản chuyển thuật toán RPM cũ và bảng so sánh cũ / mới; và chính báo cáo này sau lần sửa cuối. Mình đã soạn sẵn hai phiếu cho một lượt kiểm chứng độc lập cuối (`review-handoff/orders/order-v6-measure.md`, `order-v6-text.md`) nhưng **không chạy**, vì bạn yêu cầu dừng tốn thêm token. Chúng được chạy lại trong clone sạch và có
   bản đột biến kiểm tra test, nhưng đó vẫn là người viết tự kiểm — và điểm 3 ở trên cho thấy việc tự kiểm của mình
   để lọt lỗi.
8. **Checklist chạy thử là bản nháp tốt, chưa phải quy trình đã thử.** Agent viết và agent soát đều để lọt hai chỗ
   đánh số bước sai (mình bắt được khi đọc lại). Mình đã đối chiếu các chuỗi thông báo và khoảng giá trị với
   firmware, nhưng lần đầu làm trên bo thật gần như chắc chắn sẽ có dòng không khớp — ghi lại và coi đó là dữ liệu.

## 8. Việc tiếp theo (theo thứ tự)

1. Đọc mục 0, 3, 4, 5 của báo cáo này và trả lời các quyết định ở mục 5 — trước hết là số 1.
2. Sửa mạch RPM theo trình tự đo trước (mục 6) — ít nhất M0 và M1.
3. Nạp firmware qua USB, làm checklist chạy thử trên bàn không nhiên liệu. Ghi lại mọi dòng không khớp.
4. Chỉ khi checklist đạt: chạy có nhiên liệu, có người thứ hai giữ van tay / bình chữa cháy, so RPM với máy đo độc
   lập, và áp dụng quy tắc "`SIG` khác `OK` hoặc có `EV:W07` thì không tăng ga, kéo dài thì dừng".
5. Sau đó mới tăng version và merge. Đặt `ADMIN_TOKEN` trước khi deploy server.

## 9. Tìm chi tiết ở đâu

- Mô tả PR 44: tổng quan + con số kiểm tra.
- `review-handoff/README.md`: trạng thái từng phần; `review-handoff/review2/reverify-*.md`: báo cáo kiểm chứng độc
  lập; `review-handoff/review2/docs-carry-forward.md`: mọi giới hạn / thay đổi hành vi đã chốt (mục L và M là phần
  RPM mới nhất); `review-handoff/SPEC.md`: đặc tả và các quyết định (phụ lục A14–A24); `review-handoff/RESUME.md`:
  cách dựng lại môi trường và chạy lại bốn bộ kiểm tra; `review-handoff/review2/work-experiments-rpm-r6.zip`: công cụ
  và số liệu thô của phép đo ở mục 4 A–C (kể cả bản chuyển thuật toán cũ).
- 50 commit trên nhánh (06/12 → 13/12), 300 file thay đổi, khoảng 51.000 dòng thêm / 3.200 dòng bớt so với `main` (khoảng một nửa là hồ sơ review trong `review-handoff/`).
