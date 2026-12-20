# Báo cáo cuối — đợt sửa ECU (PR số 44, nhánh `claude/focused-goldberg-me13z8`; merge vào `main` ngày 20/12/2026)

Ngày: 13/12/2026; **cập nhật 20/12/2026** (xem khung ngay dưới). Người viết: Claude (điều phối). Code tham chiếu:
commit `77fdba6` (sau đó chỉ còn `98bf85a`, sửa bộ mô phỏng của test host — ghi chú dưới bảng ở mục 1).

> **Cập nhật 20/12/2026 — khác gì so với bản 13/12.** Phần việc bị cắt hôm 13/12 đã được chạy: (1) bốn bộ kiểm tra
> chạy cùng lúc trong một clone sạch ở đỉnh nhánh — đạt cả bốn (mục 1); (2) năm lượt kiểm chứng độc lập cho những
> phần trước đó chỉ có mình tự kiểm. Kết quả: **không tìm thấy lỗi code nào** trong firmware, dashboard, server;
> **nhưng nhiều câu và con số do mình viết về giới hạn của bảo vệ quá tốc là lạc quan hơn sự thật** (mục 7, điểm 9).
> Những chỗ đã sửa mà bạn cần đọc lại: điểm 2 của mục 0 (kể cả **quy tắc vận hành — đã đổi**), mục 4 A–C, quyết định
> số 1 ở mục 5. Thay đổi trong repo ngày 20/12 chỉ gồm câu chữ (README, prompt trợ lý của server, chú thích của
> `RpmV2.h`, báo cáo này), dòng test mới ghi lại các số đo trên lưới rộng, test ghim chặt hơn cho hai quy tắc E07,
> và một kiểm tra mới cho dashboard — **không đổi hành vi** của firmware, dashboard hay server. Sau đó vòng 7 của module RPM được kiểm chứng độc lập lần hai: vẫn không có lỗi code, nhưng lại ra 5 điểm ở test và chú thích do mình viết (mục 7, điểm 10), đã sửa ở vòng 8; **vòng 8 và các câu chữ viết lại sau cùng chỉ có mình tự kiểm**.

> **Quyết định của chủ repo ngày 20/12/2026 — merge và phát hành.** Sau bản cập nhật trên, chủ repo yêu cầu merge PR 44
> vào `main`, tạo bản phát hành và xoá các nhánh khác. Hệ quả cho người đọc báo cáo này:
> (1) thứ tự mà các bản trước khuyến nghị — làm checklist trên bàn rồi mới merge — **không được giữ**; khuyến nghị an
> toàn thì không đổi: **firmware trên `main` kể từ lần merge này chưa từng chạy trên ECU thật; phải làm checklist chạy
> thử trên bàn KHÔNG nhiên liệu trước khi dùng nó với nhiên liệu**;
> (2) mọi push vào `main` kích hoạt CI: test host → tăng version (lần này 8.0 → 8.1) → build `firmware.bin` → deploy lại
> server trên runner của chủ repo (chưa đặt `ADMIN_TOKEN` thì upload firmware và phân tích AI trả 503 cho tới khi đặt);
> (3) lượt kiểm chứng độc lập cuối cùng — cho vòng 8 của module RPM và các câu chữ viết lại ngày 20/12, phiếu
> `review-handoff/orders/order-v8-final.md` — đã được khởi động nhưng bị dừng sau khoảng 7 phút, chưa có báo cáo, và không
> được chạy lại: các phần đó vẫn **chỉ có mình tự kiểm** (danh sách: mục 7, điểm 10);
> (4) merge giữ nguyên các commit của nhánh (không squash), nên mọi commit được nhắc trong báo cáo này vẫn nằm trong lịch sử
> của `main`.

## 0. Kết luận ngắn (đọc phần này trước)

1. **Chưa có dòng code nào của đợt sửa này được chạy trên ECU thật hay động cơ thật.** Mọi con số dưới đây đến từ
   biên dịch, mô phỏng trên máy tính, test tự động và trình duyệt không giao diện. Việc đầu tiên bạn phải làm là
   checklist chạy thử trên bàn KHÔNG nhiên liệu (`PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md`); việc PR đã được merge vào `main` (khung ở đầu báo cáo) không
   thay cho bước này.
2. **Điều quan trọng nhất phải biết trước khi chạy có nhiên liệu:** bảo vệ quá tốc E06 **bị mù** khi tín hiệu RPM có
   nhiễu kéo dài (một xung thừa ở vị trí ngẫu nhiên trong khoảng 30 % số vòng quay trở lên) trong lúc động cơ **chưa
   "đạt chuẩn"** — tức là chưa có 2 s liền RPM hợp lệ, đáng tin từ 30.000 trở lên khi có nhiên liệu: toàn bộ giai đoạn
   khởi động, hoặc khi tín hiệu xấu ngay từ đầu. Khi đó firmware chỉ báo `SIG=LOST`, `RPM=0` và `EV:W07` mỗi 5 s;
   **không có gì tự cắt nhiên liệu** (với xung thừa ở 50 % số vòng: không cắt trong 10 s ở mọi lần chạy mô phỏng).
   Động cơ đã đạt chuẩn thì nhiên liệu bị cắt bởi E07 hoặc E06 ở mọi lần chạy mô phỏng, nhưng **muộn tới khoảng 1,9 s**
   sau khi vượt giới hạn (bản 13/12 ghi 1,5 s — sai); với xung thừa ở từ 30 % số vòng thì phần lớn là dừng nhầm trước
   khi vượt. So với thuật toán RPM cũ: ở giới hạn mặc định cũ (160.000) bản cũ không bao giờ cắt được; bản mới tốt hơn
   khi mất xung, sau đợt xung đôi, khi nhiễu thành từng đợt ngắn và khi tăng tốc nhanh từ tốc độ thấp. **Nhưng dưới
   nhiễu thưa kéo dài khi chưa đạt chuẩn, với giới hạn đặt 40.000–100.000, bản mới kém bản cũ trong một dải rộng** —
   bản cũ cắt được, bản mới không cắt hoặc cắt muộn hơn nhiều (bảng ở mục 4 A; bản 13/12 ghi "trừ đúng một dải" hẹp —
   sai); với nhiễu dày kéo dài thì cả hai đều mù. Mình **không** sửa việc này trong đợt này vì mọi cách sửa đều đổi
   lấy dừng nhầm và đổi hành vi lúc khởi động — đó là quyết định số 1 ở mục 5.
   **Quy tắc vận hành bắt buộc cho tới khi có quyết định: đang có nhiên liệu mà `SIG` khác `OK` hoặc xuất hiện
   `EV:W07` — nếu đang tăng ga thì trả ga hoặc dừng NGAY, không chờ; nếu đang giữ tốc độ thì không tăng ga, và dừng
   nếu kéo dài quá 1–2 giây.** (Bản 13/12 cho phép chờ 1–2 giây trong mọi trường hợp. Như vậy là quá chậm: nếu nhiễu
   bắt đầu cùng lúc mở ga, ở mức tăng tốc 50.000 RPM/s cảnh báo chỉ đến 0,5–1,5 s trước khi vượt giới hạn, ở
   100.000 RPM/s chỉ 0,25–1,2 s.)
3. Phần mềm đã qua bốn bộ kiểm tra (mục 1) và qua các vòng review đối kháng + kiểm chứng độc lập. Các lỗi mức cao
   tìm được đều đã sửa và đã được người kiểm chứng độc lập xác nhận. Các thay đổi nhỏ về sau mà hôm 13/12 chỉ có mình
   tự kiểm thì ngày 20/12 đã được kiểm chứng độc lập: **không có lỗi code nào**, nhưng có 35 điểm sai / thiếu trong
   câu chữ và diễn giải số đo của mình (mục 7, điểm 9) — đã sửa trong bản này. Riêng các bản sửa của chính ngày 20/12: vòng 7 của module RPM đã được kiểm chứng độc lập lần hai (không lỗi code; 5 điểm về test và chú thích — mục 7, điểm 10); vòng 8 sửa các điểm đó và các câu chữ viết lại sau cùng **chỉ có mình tự kiểm**.
4. Module đo RPM là phần yếu nhất và tốn công nhất (4 vòng sửa code + 4 vòng chỉ thêm test và sửa chú thích). Nó
   được thiết kế theo hướng "thà dừng nhầm còn hơn chạy quá tốc", nên **cái giá là có thể dừng máy nhầm (E06/E07) khi
   tín hiệu RPM bẩn**; và như điểm 2 cho thấy, hướng đó vẫn có lỗ hổng. Với mạch KMZ10 hiện tại (khuếch đại rất lớn,
   độ trễ so sánh chỉ 69 mV) mình đánh giá khả năng tín hiệu bẩn là có thật. Sửa mạch theo hướng dẫn quan trọng không
   kém firmware. Tín hiệu sạch: E06 cắt chậm nhất khoảng 45 ms sau khi vượt giới hạn trong mọi thí nghiệm.
5. Dùng `set ppr 1`. Theo tính toán mạch thì kỳ vọng nam châm cho 1 chu kỳ/vòng, nhưng **đây là con số phải đo** (bước
   M0 của tài liệu mạch RPM), chưa ai đo. `set ppr 2` chỉ khi máy hiện sóng cho thấy hai xung gần bằng nhau, cách
   đều, ở nhiều tốc độ — nếu không, ppr 2 vừa dễ dừng nhầm vừa có nguy cơ đọc nửa tốc độ (khi đó E06 mù).
6. Theo quyết định của bạn ngày 20/12, PR 44 được merge vào `main` và phát hành (khung ở đầu báo cáo). Việc đó kích
   hoạt CI: tăng version lên 8.1, build `firmware.bin` mới và deploy lại server của bạn (kết quả của lượt CI đó: ghi chú
   của bản phát hành); chưa đặt `ADMIN_TOKEN` thì hai chức năng upload firmware và phân tích AI của server trả 503.
   Firmware 8.0 có trên `main` trước lần merge không tự nạp bản mới:
   sau khi khởi động có WiFi nó hỏi địa chỉ OTA đã lưu một lần, và chỉ nạp khi nhận `ota confirm` hoặc một lần bấm nút
   ngắn trong 30 s sau thông báo (địa chỉ mặc định của bản đó hiện trả 404). Các quyết định còn mở: mục 5.

## 1. Trạng thái và con số kiểm tra (các lượt chạy 20/12 trong clone sạch; lượt nào ở commit nào: ghi chú dưới bảng)

| Bộ kiểm tra | Kết quả | Ghi chú |
|---|---|---|
| Biên dịch firmware, ESP32 core 3.3.11 (đúng bản CI ghim), `--warnings all` | Đạt, 0 cảnh báo, 1.229.200 byte | bản bench có ArduinoOTA: 1.282.416 byte, 0 cảnh báo; giới hạn flash 1.310.720 byte — **chỉ còn khoảng 2 % cho bản bench** |
| `tests/host/run.sh` (EGT, RPM, mô phỏng toàn bộ firmware) | Đạt: EGT 30 test / 0 lỗi; RPM 49 + 105 kiểm tra / 0 lỗi (21 dòng INFO, phần lớn ghi giới hạn đã biết); mô phỏng 118/118 | mô phỏng 118 kịch bản × 2 bản build |
| Đột biến module RPM (`tests/host/rpm/mutate.sh`) | **Đang chạy khi viết bản này** (200 bản lỗi cấy thử). Đã chạy riêng 19 bản quanh hai quy tắc E07: 18 bị bắt, 1 (`L13`) được chấp nhận có lý do — mục 7, điểm 10. Lượt đầy đủ gần nhất (ở `feb4640`, 187 bản): 174 bị bắt / 0 lọt / 13 chấp nhận | chạy khoảng 80 phút |
| Dashboard, Chromium không giao diện (`review-handoff/web/harness`) | Đạt: 1009 kiểm tra / 0 lỗi trong 37 kịch bản | trang thật + Web Serial giả + ECU giả |
| Server (`review-handoff/server/check.sh --slow`, chỉ localhost) | Đạt: 469 kiểm tra / 0 lỗi, 1 mục bỏ qua vì máy thử không có IPv6 | dịch vụ AI thay bằng bản giả |

Bốn bộ được chạy cùng lúc trong một clone sạch ở commit `77fdba6` — commit cuối cùng có đụng tới code hoặc tài liệu sản phẩm. Sau nó chỉ còn commit `98bf85a` (sửa 8 chỗ trong bộ mô phỏng của test host, xem ngay sau đây) và các commit hồ sơ trong `review-handoff/`. **Chạy thử trạng thái sau khi CI tăng version** (bản sao của đỉnh nhánh + `scripts/bump-version.js`, 8.0 → 8.1), làm trước khi merge: dashboard 1009 / 0, server 469 / 0, compile mặc định 0 cảnh báo và cùng kích thước — nhưng bộ mô phỏng chỉ qua 113 / 118: 5 kịch bản ghi cứng `VER=8.0`. Đây là lỗi của bộ test do mình viết; không sửa thì lượt CI của chính lần merge vẫn qua (CI chạy test trước khi tăng version) nhưng mọi lần push sau đó vào `main` sẽ hỏng ở bước test host. Đã sửa ở `98bf85a`: các kiểm tra so trường `VER=` với version mà sketch định nghĩa. Kiểm tra lại trong clone sạch (chỉ có mình tự kiểm): `tests/host/run.sh` qua toàn bộ ở bản 8.0 và ở bản đã tăng lên 8.1; bốn biến thể firmware in version cố định hoặc sai dạng đều bị bộ mô phỏng bắt. Trước đó cùng ngày bốn bộ đã chạy ở `feb4640` và ở `7e12dfd` (dashboard 1008 rồi 1009 kiểm tra, server 467 rồi 469, RPM 102 rồi 105 kiểm tra; lượt đột biến đầy đủ ở `feb4640`: 187 bản = 174 bị bắt / 0 lọt / 13 chấp nhận; ở `7e12dfd` mình dừng lượt đột biến giữa chừng vì file test sắp đổi). Cách chạy lại nằm trong `review-handoff/RESUME.md` (khoảng 1,5–2 giờ máy).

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
| Module RPM (`RpmV2.h`) | `ed96678` → `b0bfdd4` → `a2e18de` → `85a7fe9` → `bcb1068` → `527dabb` → `c905b9d` → `e8e619d` | Vòng 2, 3, 4 đều có kiểm chứng độc lập. Vòng 4: 2 mục đạt, 1 mục đạt một phần, 3 điểm mới (2 mức thấp, 1 rất nhỏ). Vòng 5 và 6 (chỉ thêm test + sửa chú thích): **kiểm chứng độc lập ngày 20/12** — về code và test thì đạt (header giống hệt `85a7fe9` từng token, file object giống hệt; test chỉ thêm; các test ghim thất bại đúng trên đột biến của người kiểm chứng; không đột biến nào lọt), nhưng có 6 điểm về câu chữ trong chú thích và cách trình bày dòng test (2 mức trung bình). Vòng 7 (`c905b9d`: sửa các câu đó trong chú thích + thêm dòng test cho số đo trên lưới rộng; phần code của header vẫn giống hệt): **kiểm chứng độc lập lần hai ngày 20/12** (`reverify-v7-rpm.md`) — không lỗi code, mọi con số trong chú thích khớp hàng test của nó, nhưng 5 điểm (1 mức trung bình: hai bản lỗi làm yếu quy tắc E07 lọt qua bộ test; 1 câu chú thích khái quát quá rộng). Vòng 8 (`e8e619d`: hai hàng ghim E07 viết lại, hàng `P18aw`, 6 bản lỗi cấy thử mới, chú thích ghi con số theo từng lưới; phần code của header vẫn giống hệt): **chỉ có mình tự kiểm** |
| Dashboard | `d722d6c`, `8f08115`, `d44718f`, `cc260c8`, `0d8420f` | Vòng 1: đạt. Vòng 2 (`d44718f`): 10/11 mục đạt + người kiểm chứng tìm ra một lỗi mới mức thấp; lỗi đó sửa ở vòng 3 (`cc260c8`, 26 dòng). Vòng 3: **kiểm chứng độc lập ngày 20/12** — 5/5 mục đạt (bộ dò riêng 400.000 dòng: 0 lần lộ mật khẩu; 19 đột biến của người kiểm chứng: 18 bị bắt, 1 lọt = thiếu một test, trang thì đúng). Test thiếu đã thêm ở `0d8420f` (chỉ thay đổi bộ test; bản đột biến đó nay làm đúng kiểm tra mới thất bại) — phần này **chỉ có kiểm tra của mình** |
| Server (bảo mật, upload, giới hạn tần suất) | `2beb178`, `71bb7e6`, `0776669`, `d285ce0` | Đạt. Các lần chỉnh câu chữ prompt trợ lý (`9764ee5`, `918bbd8`, `e16f957`): **kiểm chứng độc lập ngày 20/12** — chỉ có câu chữ prompt và hai dòng chú thích thay đổi; bộ kiểm tra chỉ thêm / siết kiểm tra; 4 điểm mức thấp về câu chữ, sửa ở `d285ce0` (4 câu của prompt + chuỗi ghim tương ứng trong bộ kiểm tra): bản sửa **chỉ có mình tự kiểm** |
| Tài liệu | `54583d1`, `1ef4325`, `cb51cf5`, `8489f45`, `e57f29d`, `6a295c1`, `77fdba6` | Một agent viết, một agent khác soát từng câu so với code (28 chỗ sửa; chạy lại 16 kịch bản mô phỏng + 6 kịch bản dashboard để đối chiếu chuỗi thông báo). Các đoạn số đo về `ppr 1` trong README là mình tự viết: **kiểm chứng độc lập ngày 20/12** tìm ra 9 điểm (2 mức trung bình), sửa ở `e57f29d`, `6a295c1`, `77fdba6`: bản sửa **chỉ có mình tự kiểm**. **Chưa ai làm thử checklist trên bo thật** |
| Phép đo của mình ở mục 4 A–C; bản chuyển thuật toán RPM cũ và bảng so sánh cũ / mới | ngoài repo (lưu trong `review-handoff/review2/work-experiments-rpm-r6.zip`) | **Kiểm chứng độc lập ngày 20/12**: mọi con số chạy lại ra đúng từng dòng; bản chuyển trung thành với mã gốc; nhưng 4 điểm về thiết kế thí nghiệm và diễn giải (3 mức trung bình) — mục 7, điểm 9 |
| Báo cáo này, SPEC A24 và hồ sơ bàn giao (bản 13/12) | `2f01a1e` | **Kiểm chứng độc lập ngày 20/12**: 15 điểm (3 mức trung bình), sửa trong bản này: bản sửa **chỉ có mình tự kiểm** |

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
   - *Dừng khẩn cấp* (`estop` / `coolstop`, phím Space, nút 🛑, nhấn ngắn nút cứng, mọi trip E02…E07, mất liên kết): cắt
     bơm, van, bugi; **nếu máy còn nóng thì đề tự chạy thổi làm mát** tới khi nguội hoặc hết thời gian. Dừng khẩn cấp
     do người bấm khi máy nguội không tắt đề đang chạy.
   - *Tắt toàn bộ* (`alloff` / `stop` / `off` / `shutdown`, Shift+Space, nút ⚡ TẮT TOÀN BỘ, giữ nút cứng 3 s): tắt
     hết kể cả đề, **không bao giờ thổi làm mát** dù máy đang nóng (ECU in cảnh báo, dashboard hiện nút "🌀 Thổi làm
     mát (coolstop)" — phải tự bấm).
5. **Nút dừng cứng:** một lần bấm = một dòng `-> [BUTTON]`; giữ 3 s = tắt hết. Nếu chân nút bị LOW ngay từ lúc ECU
   khởi động — cấp nguồn hoặc khởi động lại — (dây chạm mát, nút kẹt) thì firmware coi như KHÔNG có nút cho tới khi
   thấy chân lên HIGH một lần; nút kẹt LOW *sau* khi khởi động thì mọi lần cấp điện lại đều bị cắt ngay và báo E-STOP
   — xem mục 4 và 5.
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
  xung ở vị trí ngẫu nhiên, kéo dài mãi; 2 s sau khi nhiễu bắt đầu, máy tăng tốc 50.000 RPM/s vượt giới hạn; KHÔNG
  mất xung. 32 lần chạy mỗi mức, cửa sổ đo 2 s: xung thừa ở 5 % số vòng: E06 trễ nhiều nhất 68 ms; 10 %: 382 ms; 20 %:
  1,3 s (4 lần trễ hơn 1 s); **30 %: 21/32 lần không có E06 trong 2 s** (chạy tiếp tới 10 s: 16 lần trong số đó cắt
  muộn 2,4–8,1 s, 5 lần không cắt trong 10 s); **50 %: 32/32 lần, và cả 32 lần không cắt trong 10 s**; 75 %: 32/32
  (24 lần không cắt trong 10 s); 100 %: 20/32 (5 lần khác bị E06 giả trước khi vượt). Nhiễu dày hơn (3 xung thừa mỗi
  vòng, xung nhiễu rộng 60–100 µs): không có E06 ở 15–16 trên 16 lần. Cơ chế: module xếp chuỗi xung đó vào loại
  "nhiễu", không có giá trị nào để xét E06 (`RNOISE=NOISY`, `SIG=LOST`, `RPM=0`), và E07 chỉ hoạt động khi động cơ đã
  đạt chuẩn. Cảnh báo duy nhất là `EV:W07` (sau 3 s có nhiên liệu mà không có số đọc đáng tin, lặp lại mỗi 5 s; có ở
  mọi lần chạy).
  **Cảnh báo đến sớm bao nhiêu:** khi nhiễu có trước lúc mở ga 2 s (như thí nghiệm trên) thì `SIG` khác `OK` đã hiện
  1,5–1,9 s trước khi mở ga. Nhưng khi nhiễu bắt đầu **cùng lúc** mở ga thì `SIG` khác `OK` hiện 0,1–0,2 s sau khi mở
  ga — ở mức tăng tốc 50.000 RPM/s tức là chỉ 0,7–1,5 s trước khi vượt giới hạn (ở 20.000 RPM/s: 2,0–3,9 s); `W07` hiện
  0,8–1,6 s (ở 20.000 RPM/s: 2,1–4,0 s) trước khi vượt; và với xung thừa ở 50 % số vòng thì E06 không đến trong 10 s ở
  31–32 trên 32 lần. Đó là trên lưới của bộ test (xung thừa rộng 8 % chu kỳ). Lượt kiểm chứng thứ hai đo thêm với xung
  nhiễu hẹp 100 µs ở 30 % số vòng: `SIG` khác `OK` có thể chỉ đến **0,47 s** trước khi vượt ở 50.000 RPM/s (`W07`:
  0,56 s), 1,75 s ở 20.000 RPM/s; ở 100.000 RPM/s: 0,25–1,2 s. (Các lần cảnh báo ngắn nhất đó sau cùng có E06; trong
  các lần không có E06, cảnh báo ngắn nhất là 0,65 s.) Vì vậy quy tắc vận hành khi đang tăng ga là trả ga / dừng
  **ngay**, không chờ.
  Cùng loại nhiễu với động cơ **đã đạt chuẩn**: nhiên liệu bị cắt bởi E07 hoặc E06 ở **mọi** lần chạy, nhưng muộn. Trên
  lưới của bộ test (giới hạn 80.000 / 100.000, đang chạy 31.000–45.000 RPM, tăng tốc 50.000 và 150.000 RPM/s, 256 lần
  chạy mỗi mức, tổng 1.280): muộn nhất 1,48 s sau khi vượt giới hạn, trễ hơn 1 s ở 16 lần. **Con số 1,48 s chỉ đúng
  cho lưới đó**: cũng với nhiễu có từ trước khi tăng tốc nhưng giới hạn 60.000 và tăng tốc 100.000–200.000 RPM/s (hàng
  test mới `P18aw`, 1.728 lần chạy): muộn nhất **1,77 s**, trễ hơn 1,5 s ở 32 / 39 / 62 trên 576 lần (bản trước của
  báo cáo này và chú thích trong `RpmV2.h` ghi "nhiều nhất 1,5 s khi nhiễu có từ trước" — quá rộng, người kiểm chứng
  thứ hai đo được 1,76 s). Trên ba lưới rộng của người kiểm chứng thứ nhất (185.792 lần chạy, kể cả nhiễu bắt đầu
  **giữa lúc** đang tăng tốc): muộn nhất **1,86 s**; trễ hơn 1,5 s chủ yếu khi tăng tốc 100.000–150.000 RPM/s — ở lưới
  dày nhất quanh trường hợp xấu (nhiễu bắt đầu giữa lúc tăng tốc, xung thừa ở 20–50 % số vòng) là 8.033 trên 68.480 lần
  (khoảng 12 %). Người kiểm chứng thứ hai chạy thêm 228.480 lần trên bốn lưới khác (giới hạn 55.000–152.000, tăng tốc
  20.000–200.000 RPM/s, nhiễu bắt đầu trước hoặc giữa lúc tăng tốc, nhiễu ngắt quãng, nhịp vòng lặp lệch 1–3 ms):
  **không lần nào không bị cắt, muộn nhất 1,87 s**. Lý do: lần đọc hợp lệ cuối cùng chậm hơn tốc độ
  thật (còn dưới 85 % giới hạn nên quy tắc E07 nhanh chưa được kích hoạt), các lần đánh giá `STALE` không được tính vào
  khoảng chờ 1,5 s, và một lần đọc hợp lệ lẻ tẻ giữa lúc nhiễu làm khoảng chờ tính lại từ đầu. Với xung thừa ở từ 30 %
  số vòng trở lên thì đa số lần nhiên liệu bị cắt *trước* cả khi vượt (181 / 250 / 256 trên 256 lần ở mức 30 / 50 /
  100 %; bởi E07 hoặc E06 — ở mức 100 %: 254 lần E07, 2 lần E06) — tức là dừng nhầm do nhiễu. Các con số trên lưới của
  bộ test nằm trong bộ test dưới dạng dòng thông tin (P18al, P18am, P18an; từ vòng 7: P18ap–P18aw cho các lưới rộng,
  cửa sổ 6 s / 10 s và nhiễu bắt đầu cùng lúc mở ga), và hàng `P18aq` bắt buộc mọi lần chạy của ba lưới động cơ đã đạt
  chuẩn (`P18am`, `P18ap`, `P18aw`; 4.448 lần) bị cắt trong 2,0 s; các mức 5 % và 75 %, cửa sổ 10 s và các lưới rộng
  nằm trong hồ sơ kiểm chứng (`review-handoff/review2/reverify-r6-fw-rpm.md`, `reverify-v6-lead-measure.md`,
  `reverify-v7-rpm.md`).
  *So với firmware cũ* (mình chuyển thuật toán RPM cũ sang máy tính và cho chạy cùng chuỗi xung. Ngày 20/12 một người
  kiểm chứng độc lập đã so bản chuyển với mã gốc từng dòng — trung thành, 9 điểm khác không điểm nào đổi kết quả —
  chạy lại mọi bảng ra đúng từng dòng, và đo thêm trên lưới rộng hơn. Bản chuyển mô phỏng trường hợp **thuận lợi nhất
  cho bản cũ**: đề đã tắt hơn 2 s. Khi đề còn chạy thì bản cũ không cắt ở 16/16 lần trong mọi ô đã thử, và trong 2 s
  sau khi tắt đề nó cũng kém hơn rõ):
  ở giới hạn mặc định cũ 160.000 thì bản cũ **không bao giờ cắt được** trong bất kỳ tình huống nào (số đọc đã lọc
  không bao giờ vượt 160.000, và bộ lọc 450 µs chặn mọi xung trên khoảng 133.000 RPM). Với giới hạn đặt thấp hơn
  (số lần KHÔNG cắt trên tổng số lần chạy):

  | Tình huống | Bản cũ: không cắt | Bản mới: không cắt |
  |---|---|---|
  | Tín hiệu sạch, tăng tốc 50.000 RPM/s từ 12.000–15.000 RPM, giới hạn 60.000 | 16/16 (số đọc sụp về 0) | 0/16 (cắt sau 40 ms) |
  | Tín hiệu sạch, tăng tốc 20.000 RPM/s | 0/32 (trễ 0,2–0,3 s) | 0/32 (trễ 0,04 s) |
  | Mất ngẫu nhiên 30 % / 40 % số xung, 20.000 RPM/s | 14/32 / 32/32 | 0/32 / 0/32 (trễ nhiều nhất 0,17 / 0,47 s) |
  | Đợt xung đôi 1 s rồi mất 30 % / 40 % số xung, 20.000 RPM/s (cửa sổ 2 s) | 14/32 / 32/32 | 1/32 / 15/32 |
  | Nhiễu dày kéo dài (3 xung thừa mỗi vòng, xung nhiễu rộng 60–100 µs) | 16/16 | 15–16/16 — **cả hai đều mù** |
  | **Nhiễu thưa kéo dài ở 30 % / 50 % số vòng, giới hạn 60.000, 20.000 RPM/s** | **0/16 / 0/16** (trễ 0,2–0,3 s) | **10/16 / 16/16** |
  | **Như trên, giới hạn 100.000, 30 % số vòng, tăng tốc 20.000 / 50.000 RPM/s** | **2/16 / 2/16** | **7/16 / 11/16** |
  | Như trên, giới hạn 100.000, từ 50 % số vòng | 16/16 | 14–16/16 |

  Tức là: ở giới hạn mặc định cũ, bản cũ không bảo vệ gì; bản mới tốt hơn khi mất xung, sau đợt xung đôi, khi nhiễu
  thành từng đợt ngắn và khi tăng tốc nhanh từ tốc độ thấp. Nhưng **dưới nhiễu thưa kéo dài khi động cơ chưa đạt
  chuẩn, với giới hạn đặt 40.000–100.000, bản mới kém bản cũ trong một dải rộng.** Lưới của người kiểm chứng (16 lần
  chạy mỗi ô; đếm số lần chỉ bản cũ cắt được): giới hạn 40.000 và 60.000, tăng tốc 10.000–30.000 RPM/s: 4–16 lần ở mức
  xung thừa 30–100 % số vòng; giới hạn 80.000, tăng tốc 10.000–50.000 RPM/s: 6–16 lần ở mức 30–50 %; giới hạn 100.000:
  6–9 lần ở mức 30 % (từ 50 % trở lên bản cũ cũng mù, trừ khi đặt `rpmfilter` của bản cũ nhỏ hơn 450 µs). Ở mức 20 %
  cả hai đều cắt, nhưng bản mới muộn hơn 0,5 s trở lên ở 5–8 trên 16 lần (ví dụ tệ nhất 1,7 s so với 0,29 s). Kèm mất
  xung ngẫu nhiên 10–30 % (giới hạn 60.000, 20.000 RPM/s): chỉ bản cũ cắt ở 10–16 trên 16 lần, kể cả ở mức xung thừa
  20 %. Lý do: bản cũ nhận cả xung nhiễu vào phép tính nên đọc cao lên, còn bản mới từ chối đọc. Bản 13/12 của báo cáo
  này viết "chỉ ở giới hạn đặt thấp và tăng tốc chậm … điểm duy nhất" và xếp "nhiễu dày" vào chỗ bản mới tốt hơn —
  **cả hai đều sai** (dòng nhiễu dày sai vì công cụ đo của mình vẽ xung nhiễu hẹp hơn độ rộng xung tối thiểu 40 µs của
  bản mới, nên nhiễu tự biến mất ở tốc độ cao). Xem quyết định số 1.
- **(B) Sau một đợt "xung đôi" đã xác lập mà tín hiệu lại mất xung: E06 trễ nhiều giây hoặc không đến.** "Xung đôi đã
  xác lập" = một xung thừa đều đặn ở giữa chu kỳ kéo dài từ 0,8 s. Sau đợt đó, chuỗi xung đơn còn lại vẫn bị coi là
  mập mờ **bao lâu cũng vậy** chừng nào tốc độ không đổi hoặc đổi chậm (đo tới 3 s sau khi đợt xung đôi kết thúc):
  `SIG=LOST`, `RPM=0`, E06 xét trên giá trị gấp đôi tốc độ thật. Số đọc chỉ hợp lệ lại khi tốc độ tăng rất nhanh so
  với tốc độ hiện tại (hơn khoảng 25 % mỗi 100 ms). Trong thí nghiệm với mức tăng 50.000 RPM/s: từ 10.000–16.000 RPM
  thì thoát khỏi trạng thái đó ở mọi lần; từ 17.000–20.000 RPM thì tùy pha (ở 17.500 RPM 9/48 lần không thoát, ở
  20.000 RPM 38/48 lần); từ khoảng 22.500 RPM trở lên không lần nào thoát. Tăng nhanh hơn cũng không chắc thoát:
  100.000 RPM/s từ 35.000–40.000 RPM vẫn không thoát ở 58/96 lần. (Bản 13/12 ghi "từ khoảng 17.400 RPM trở lên thì
  không" — sai.)
  Hệ quả 1 (an toàn, dừng nhầm): tăng ga từ trạng thái đó thì E06 cắt ở **khoảng nửa giới hạn** (0,50–0,58 × giới
  hạn; tăng 20.000 RPM/s: 32/32 lần; tăng 50.000 RPM/s: 14/32 lần). Các con số của đoạn này đo với xung thừa ở giữa
  đến 68 % chu kỳ; lượt kiểm chứng thứ hai thấy với xung thừa ở 80 % chu kỳ và giới hạn 152.000 thì trạng thái đó
  không lần nào ở lại. Hệ quả 2 (không an toàn): nếu thêm vào đó tín
  hiệu mất ngẫu nhiên một phần số xung thì nhiều lần đánh giá không có giá trị nào để xét E06. Thí nghiệm "đợt xung
  đôi 1 s lúc không tải; 1 s sau tăng tốc 50.000 RPM/s vượt giới hạn; mất ngẫu nhiên p số xung", 32 lần chạy mỗi mức,
  cửa sổ đo 2 s: p = 10 %: trễ nhiều nhất 0,27 s; 20 %: 2 lần trễ hơn 1 s, 1 lần không có E06 trong 2 s (lần đó E06
  đến sau 2,2 s); 30 %: 10 lần trễ hơn 1 s, **8 lần không có E06 trong 2 s** (chạy tiếp: cả 8 lần cắt muộn 2,8–4,3 s);
  40 %: **23 lần không có E06 trong 2 s** (chạy tiếp tới 10 s: 18 lần cắt muộn 3,2–10,1 s, **5 lần không cắt trong
  10 s**). Trên lưới rộng hơn của người kiểm chứng (768 lần chạy mỗi mức, cửa sổ 6 s): 20 %: trễ tới 3,7 s (4,2 s trên
  một lưới rộng hơn nữa của lượt kiểm chứng thứ hai), không lần nào mất; 30 %: trễ tới 6,2 s, 145 lần trễ hơn 2 s, 10 lần không có E06 trong 6 s; 40 %: 238 lần không có E06 trong
  6 s. Con số "tệ nhất khoảng 2 s" ở bản 13/12 chỉ là độ dài cửa sổ đo của mình. Không mất xung: E06 chậm nhất 40 ms
  sau khi vượt (14/32 lần đã cắt sớm ở khoảng nửa giới hạn như trên; trên lưới rộng 2.112 lần chạy của người kiểm
  chứng: chậm nhất 91 ms, không lần nào mất; lượt kiểm chứng thứ hai: 95 ms khi tăng tốc 150.000 RPM/s). (Bộ test có một dòng thông tin cho cùng kịch bản, P18aj, 48 lần chạy ở
  10–30 %, cửa sổ 2 s: 21 lần trễ hơn 100 ms, 7 lần hơn 1 s, 3 lần không có E06; không có quy tắc vòng 4 thì 19 / 6 /
  3.) Động cơ đã đạt chuẩn thì trạng thái `LOST` kéo dài 1,5 s sẽ bị E07 cắt trước.
- **(C) Chỉ mất xung, hoặc nhiễu đã kết thúc rồi mới mất xung** (không có đợt xung đôi trước đó). Chỉ mất xung: E06
  trễ nhiều nhất 0,04 / 0,10 / 0,18 / 0,69 s ở mức mất 10 / 20 / 30 / 40 % số xung; không lần nào mất E06 (96 lần chạy
  mỗi mức; người kiểm chứng đo lại ở mức 40 % trên 1.152 lần chạy với cửa sổ 6 s: vẫn tệ nhất 0,69 s, không lần nào
  mất). Nhiễu ở vị trí ngẫu nhiên kéo dài 1 s rồi **kết thúc**, sau đó mới mất xung: **thường** gần như vậy (trên lưới
  của bộ test: tới 0,37 s ở mức mất 30 %, 0,69 s ở 40 % khi tăng tốc 1 s sau khi nhiễu hết; riêng ô "tăng tốc trong
  0,1 s sau khi nhiễu hết, mất 40 %" có 1 lần trễ 1,5 s và 2 lần không có E06 trên 192 lần), **nhưng không phải luôn
  luôn**: trên lưới rộng của người kiểm chứng (3.456 lần chạy mỗi mức, cửa sổ 6 s), ở mức mất 40 % có 17 lần trễ hơn
  1 s (tệ nhất 5,7 s) và 4 lần không có E06 trong 6 s (tức 0,6 %; lượt kiểm chứng thứ hai, 1.200 lần chạy cho mỗi kiểu
  nhiễu ở mức mất 40 %: 0,8–2,1 % số lần trễ hơn 1 s hoặc không có E06); ở mức mất 30 % tệ nhất 2,8 s; ở 20 % tệ nhất
  1,0 s. Các cơ chế
  đã lần ra: một xung nhiễu mỗi vòng ở vị trí ngẫu nhiên tự nó có thể thành "cặp xung đã xác lập" như ở (B); một giá
  trị nhiễu có thể kéo giá trị tham chiếu lên 1,8 lần, khiến chuỗi sạch sau đó bị coi là "giảm một nửa"; hoặc sau
  nhiễu không còn giá trị ứng viên nào trong hơn 2,5 s. Câu "nhiễu ngẫu nhiên đã kết thúc gần như không để lại gì" ở
  bản 13/12 của báo cáo này là quá lạc quan.
- **(D) Đọc thấp / không cắt được trong các trường hợp khác** (đã ghi trong README, mục "Giới hạn đã biết"): chuỗi
  mất đều 2 trong 3 xung đọc 1/3 tốc độ thật (giữ đều 1 trong 4 xung: đọc 1/4) — `SIG=OK`, không có cảnh báo nào;
  chuỗi mất đều 1 trong 3 xung ngay từ đầu không bao giờ hợp lệ và E06 xét trên 2/3 tốc độ thật, tức chỉ cắt ở 1,5
  lần giới hạn; sau khi ECU khởi động lại lúc rotor đang quay nhanh, số đọc không bao giờ "đáng tin" nên E07 không
  được kích hoạt — nếu khi đó xung cũng mất ở gần giới hạn thì chuỗi RPM không tự cắt nhiên liệu; xung mất hẳn ngay
  dưới 0,85 × giới hạn chỉ được cắt bởi quy tắc E07 chậm (khoảng 1,8–2,0 s sau xung cuối). Ngoài ra **số hiển thị hợp lệ
  chậm hơn tốc độ thật khi máy tăng tốc nhanh**: khoảng 0,85 lần tốc độ thật khi tăng 50.000 RPM/s, 0,65 lần ở 0,13 s
  sau khi bắt đầu tăng 150.000 RPM/s — đừng điều khiển ga sát giới hạn theo con số hiển thị.
- Chuỗi xung đôi đều kéo dài sẽ dừng máy bằng E06 ở khoảng NỬA giới hạn (cố ý: không phân biệt được với tốc độ gấp
  đôi thật).
- Nhiễu lúc không tải không còn khóa số đọc (vòng 4): 0/960 lần E07 trong mô phỏng, trước đó khoảng 65 %. Người
  kiểm chứng độc lập chạy 60.000 lần so sánh với bản trước: **không mất lần E06 thật nào**, E06 giả giảm (3718 →
  3546), E07 trong lúc tín hiệu vẫn còn: bớt 163, thêm 36; ở ppr 2 kết quả giống hệt từng byte (40.000 lần).
- **Cái giá của quy tắc vòng 4 (đã đo):** ở ppr 1, khi không có phép đo sạch, một giá trị ứng viên gần gấp đôi
  (1,8–2,2 lần) số đọc hợp lệ gần nhất luôn bị coi là xung thừa chứ không phải tăng tốc. Nếu máy tăng tốc gấp đôi
  thật đúng lúc tín hiệu bị nhiễu hoặc mất, và chuỗi xung ở tốc độ mới **vẫn còn nhiễu**, số đọc không hợp lệ tới khi
  giá trị tham chiếu cũ hết hạn (2 s) — E07 nếu máy đã đạt chuẩn (hai thí nghiệm: 499 thay vì 492 trên 720 lần chạy;
  122 thay vì 114 trên 180). (Nếu chuỗi xung ở tốc độ mới sạch thì quy tắc này không tham gia; khi đó áp dụng phép
  kiểm bước nhảy chung: số đọc hợp lệ lại khi bước tăng đó hợp lý ở mức 20.000 RPM/s so với tuổi của giá trị tham
  chiếu — khoảng 0,9–1,1 s sau lần đọc hợp lệ cuối ở 15.000 RPM, khoảng 1,3 s ở 25.000 RPM, khoảng 2 s từ 40.000
  RPM.) E06 vẫn xét trên giá trị ứng viên cao hơn nên với tín hiệu sạch không trễ; trên 12.064 lần vượt giới hạn
  trong mô phỏng, E06 đến trễ hơn ở 61 lần (2 lần trễ hơn 100 ms), sớm hơn ở 6 lần; trong họ thí nghiệm nhắm thẳng
  vào quy tắc này (đợt xung đôi lúc không tải rồi tăng tốc kèm mất xung, 5.760 lần chạy) E06 đến trễ hơn ở 18 lần, 10
  lần trong số đó trễ hơn 100 ms, tệ nhất từ 35 ms thành 1.044 ms. Lời giải thích ban đầu của kỹ sư vòng 4 ("ứng viên
  bị từ chối là cặp xung do nhiễu") bị người kiểm chứng bác: đó có lúc chính là tốc độ thật.
- Hiếm (3/96 lần chạy mô phỏng, có từ trước): máy tăng tốc gấp đôi dưới nhiễu kéo dài hơn 2 s, rồi ngay sau đó một
  xung thừa cách đều — chuỗi đó được đọc "hợp lệ" ở gấp đôi tốc độ thật trong khoảng 0,2 s; sau đó số đọc không hợp
  lệ và E06 vẫn xét trên giá trị gấp đôi. Hậu quả là dừng nhầm (E06 ở nửa giới hạn hoặc E07), không che quá tốc.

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
chân LOW từ lúc ECU khởi động (cấp nguồn hoặc khởi động lại) thì nút bị bỏ qua hoàn toàn cho tới khi thấy HIGH; nút kẹt LOW sau đó thì mọi lần cấp điện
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
| 1 | **E06 mù khi nhiễu kéo dài lúc chưa đạt chuẩn (mục 4 A); E06 trễ nhiều giây / không đến sau đợt xung đôi + mất xung (mục 4 B); khi đã đạt chuẩn, nhiên liệu bị cắt muộn tới 1,9 s (mục 4 A)** | **Chưa sửa, và mình không muốn sửa khi chưa có ý kiến của bạn**, vì các cách sửa đều đổi hành vi lúc khởi động hoặc thêm dừng nhầm. Lượt kiểm chứng 20/12 làm bằng chứng nặng hơn bản 13/12: dải mà bản mới kém thuật toán cũ rộng hơn mình đã viết, và các độ trễ dài hơn. Cách (a): *có nhiên liệu mà không có số đọc RPM hợp lệ, đáng tin quá một thời gian đặt trước (ví dụ 1,5–3 s) thì cắt nhiên liệu, kể cả khi chưa đạt chuẩn* — tức là biến cảnh báo `W07` thành trip. Đơn giản, chặn được cả (A) và (B); cái giá: tín hiệu RPM xấu thì **không nổ máy được** cho tới khi sửa mạch; phải quy định ngoại lệ cho lúc mồi nhiên liệu / thử bơm khi rotor đứng yên (không có xung nào); và nếu lấy nguyên điều kiện của `W07` thì cả số đọc đúng nhưng chưa "đáng tin" cũng làm dừng máy (ví dụ sau khi ECU khởi động lại lúc rotor đang quay, hoặc chuỗi đo bắt đầu ở trên 25.000 RPM) — phải thiết kế riêng cho trường hợp đó. Cách (b): *khi không có chuỗi xung nhất quán, lấy tần số xung đếm được làm giá trị xét E06* (đọc cao khi nhiễu chèn xung = dừng sớm — đây chính là lý do thuật toán cũ cắt được trong dải nói ở mục 4 A; không giúp gì khi mất xung); cái giá: một "tone" nhiễu vài kHz như đã thấy trong log cũ sẽ dừng máy ngay. Cách (c), nhỏ, chỉ cho động cơ đã đạt chuẩn: *tính cả các lần đánh giá `STALE` vào khoảng chờ 1,5 s của E07 và không để một lần đọc hợp lệ lẻ tẻ giữa lúc nhiễu làm khoảng chờ tính lại từ đầu* — đo nhanh ngày 20/12 trên hai lưới của hàng test `P18am` / `P18ap` (2.720 lần chạy; mình tự đo, **chưa kiểm chứng độc lập**; công cụ và kết quả trong `work-experiments-rpm-r7.zip`, thư mục `optc`): lần cắt muộn nhất từ 1,86 s xuống 1,58 s khi nhiễu bắt đầu giữa lúc tăng tốc, và từ 1,48 s xuống 0,71 s khi nhiễu có từ trước (chưa đo trên lưới của hàng `P18aw` — giới hạn 60.000, nơi hiện nay muộn nhất là 1,77 s); cái giá: mức nhiễu mà hiện nay máy còn chạy tiếp được thì sẽ làm dừng máy — với xung thừa ở 20 % / 30 % số chu kỳ, E07 dừng máy trước khi có quá tốc ở 242 / 254 trên 256 lần chạy thay vì 49 / 181 (ở 10 %: 4 thay vì 2). Không giúp gì khi động cơ chưa đạt chuẩn. Cách (d): *từ chối lệnh tăng bơm khi có nhiên liệu mà RPM chưa được xác minh* — không dừng máy, chỉ chặn người vận hành tăng ga lúc không có bảo vệ; cái giá: tín hiệu xấu thì không tăng ga được, và không giúp gì nếu máy tự tăng tốc. **Mình vẫn khuyên (a)**, sau khi sửa mạch và có log tín hiệu thật (`rpmdetail on`, log SD); (c) và (d) là phương án bổ sung — (c) lợi ít (0,3 s) mà thêm nhiều dừng nhầm nên mình không khuyên làm riêng; cái giá của (d) mình chưa đo. Mỗi cách cần một vòng thiết kế + test + kiểm chứng độc lập riêng (ước lượng thô: tương đương một vòng RPM trước đây). Trong lúc chờ: quy tắc vận hành ở điểm 2 của mục 0 là bắt buộc. |
| 2 | `set ppr 1` hay `2` | **ppr 1**, trừ khi máy hiện sóng cho thấy hai xung cách đều ở nhiều tốc độ. Số chu kỳ mỗi vòng của nam châm phải đo ở bước M0 (kỳ vọng theo mạch: 1). |
| 3 | Cập nhật qua mạng (OTA) | Nếu bật đăng nhập ở lớp proxy cho cả tên miền thì ECU không đăng nhập được: phải miễn đăng nhập cho đúng đường dẫn `/firmware.bin`, hoặc chấp nhận chỉ nạp qua USB. Mình nghiêng về **chỉ nạp qua USB** cho tới khi mọi thứ ổn định trên bàn. |
| 4 | Từ chối lệnh cấp năng lượng khi chân nút dừng đang LOW | **Chưa làm** (là thay đổi hành vi, cần bạn đồng ý). Nên làm: nút kẹt / dây chạm mát từ lúc ECU khởi động hiện giờ chỉ lộ ra khi bạn bấm thử nút trước mỗi lần chạy. Nếu không làm thì bước "bấm thử nút, phải thấy `-> [BUTTON]`" trong checklist là bắt buộc. |
| 5 | Tăng version + merge vào `main` | **Đã quyết định ngày 20/12: merge và phát hành ngay** (khuyến nghị trước đó của mình là chờ xong checklist trên bàn). Merge kích hoạt tăng version (8.0 → 8.1), build và deploy server trên runner của bạn. Việc còn lại: đặt `ADMIN_TOKEN` (ít nhất 16 ký tự, không khoảng trắng; và `UPLOAD_DIR` nếu cần) — bằng secret `ADMIN_TOKEN` của repo rồi chạy lại workflow deploy, hoặc trực tiếp trong `.env` của server rồi khởi động lại server; chưa đặt thì upload firmware và phân tích AI trả 503. **Checklist trên bàn vẫn phải làm trước khi dùng firmware 8.1 với nhiên liệu.** |
| 6 | Thư mục `review-handoff/` | Đã vào `main` cùng lần merge (các nhánh khác bị xoá theo yêu cầu của bạn, nên `main` là nơi duy nhất còn giữ nó). Khi không cần nữa thì xoá bằng một commit riêng — lưu ý mọi push vào `main` đều kích hoạt tăng version, build và deploy (khoảng 31.000 dòng báo cáo / phiếu việc / công cụ; harness dashboard và bộ kiểm tra server cũng nằm trong đó — nếu muốn giữ hai bộ test này lâu dài thì chuyển sang `tests/` trước khi xoá). |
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
2. **Module RPM cần 4 vòng sửa code + 4 vòng chỉ thêm test / sửa chú thích, và vẫn còn lỗ hổng (mục 4 A, B).** Mỗi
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
7. **Những thay đổi chỉ có mình tự kiểm tính tới 13/12** (dashboard vòng 3 `cc260c8`; câu chữ prompt server `9764ee5`,
   `918bbd8`, `e16f957`; vòng 5 và 6 của module RPM `bcb1068`, `527dabb`; đoạn `ppr 1` của README `8489f45`; các phép đo
   ở mục 4 A–C; bản chuyển thuật toán RPM cũ và bảng so sánh cũ / mới; và chính báo cáo này): hôm 13/12 mình đã soạn
   phiếu kiểm chứng nhưng **không chạy** vì bạn yêu cầu dừng tốn thêm token. **Ngày 20/12 tất cả đã được kiểm chứng độc
   lập** — kết quả ở điểm 9: phần code và test đạt, phần câu chữ và diễn giải của mình thì không.
   **Tính tới lúc viết bản này, phần chỉ có mình tự kiểm là:** vòng 8 của module RPM (`e8e619d`, chỉ test + chú thích); các đoạn README sửa ngày 20/12 (`e57f29d`, `6a295c1`, `77fdba6`); bốn câu của prompt server (`d285ce0`); kiểm tra mới của dashboard (`0d8420f`); phép đo nhanh cho cách (c) ở quyết định số 1; và bản cập nhật 20/12 của chính báo cáo này cùng hồ sơ bàn giao (SPEC A25–A26, mục N); thêm vào đó là bản sửa bộ mô phỏng của test host (`98bf85a`, điểm 11). Lượt kiểm chứng độc lập dự định cho các phần này (phiếu `review-handoff/orders/order-v8-final.md`) đã được khởi động ngày 20/12 nhưng bị dừng sau khoảng 7 phút, chưa có báo cáo, và không được chạy lại trước khi merge.
8. **Checklist chạy thử là bản nháp tốt, chưa phải quy trình đã thử.** Agent viết và agent soát đều để lọt hai chỗ
   đánh số bước sai (mình bắt được khi đọc lại). Mình đã đối chiếu các chuỗi thông báo và khoảng giá trị với
   firmware, nhưng lần đầu làm trên bo thật gần như chắc chắn sẽ có dòng không khớp — ghi lại và coi đó là dữ liệu.
9. **Ngày 20/12: lượt kiểm chứng độc lập bị cắt hôm 13/12 đã chạy (5 người kiểm chứng) và tìm ra 35 điểm sai hoặc
   thiếu trong những gì mình tự viết và tự kiểm** — 10 mức trung bình, 25 mức thấp (một số trùng nhau giữa các người
   kiểm chứng); **không điểm nào là lỗi code** của firmware, dashboard hay server. Nặng nhất: (1) kết luận "bản mới
   chỉ kém thuật toán cũ ở một dải hẹp" — sai, dải đó rộng (mục 4 A); (2) dòng "nhiễu dày: bản mới cắt, bản cũ không"
   là lỗi của công cụ đo của mình (xung nhiễu được vẽ hẹp hơn độ rộng xung tối thiểu nên tự biến mất ở tốc độ cao) —
   thật ra cả hai đều mù; (3) "động cơ đã đạt chuẩn bị cắt muộn nhất khoảng 1,5 s" — thật ra tới 1,86 s; (4) "trễ tệ
   nhất khoảng 2 s" sau đợt xung đôi + mất xung — 2 s chỉ là độ dài cửa sổ đo, thật ra nhiều giây hoặc không đến;
   (5) "nhiễu đã kết thúc gần như không để lại gì" — có trường hợp hiếm trễ nhiều giây hoặc không đến; (6) quy tắc
   vận hành cho phép chờ 1–2 s — quá chậm khi nhiễu bắt đầu cùng lúc mở ga. Điểm chung: **cả sáu đều là mình viết
   lạc quan hơn những gì đã đo, hoặc đo trên lưới quá hẹp rồi khái quát.** Các con số mình đo đều chạy lại ra đúng
   từng dòng — sai ở chỗ thiết kế thí nghiệm và diễn giải, không phải ở phép tính. Tất cả đã sửa trong bản này, trong
   README, prompt trợ lý của server, chú thích của `RpmV2.h` và mô tả PR; các số đo trên lưới rộng đã thành dòng test
   (vòng 7 của module RPM — chỉ thêm test và sửa chú thích). Ngoài ra người kiểm chứng dashboard chỉ ra một chỗ thiếu
   test (trang đúng, nhưng không có test nào bắt được nếu sau này sửa sai) — đã thêm một kiểm tra. Khi tự kiểm vòng 7
   mình còn thấy một lỗ hổng của chính bộ test: bản lỗi cấy thử "quy tắc E07 nhanh cần 3 lần đánh giá thay vì 2" lọt qua
   toàn bộ test (tức là hai con số "lần đánh giá thứ 2" và "1,5 s" của E07 chưa được ghim chặt; code thì đúng như tài
   liệu). Đã thêm hai hàng kiểm (`P07c`, `P07d`) và 7 bản lỗi cấy thử (`L01`–`L07`) vào `mutate.sh`.
10. **Vòng 7 lại được kiểm chứng độc lập (cũng ngày 20/12) và mình lại sai ở ba chỗ** — vẫn không có lỗi code (phần
   code của `RpmV2.h` giống hệt từng token, file object giống hệt từng byte; mọi con số trong chú thích khớp hàng test
   của nó): (1) **hai hàng kiểm `P07c` / `P07d` mà mình vừa thêm là yếu**: chúng so theo các ô 100 ms của bộ mô phỏng
   chứ không theo từng lần đánh giá của module, nên chỉ chính xác khi vòng lặp không lệch nhịp; người kiểm chứng cấy hai
   bản lỗi làm yếu bảo vệ — khoảng chờ E07 1,599 s thay vì 1,5 s (lần cắt muộn nhất thành 1,99 s), và quy tắc E07 nhanh
   chỉ bật từ 86–87,4 % giới hạn thay vì 85 % — **cả hai lọt qua toàn bộ `run.sh`**; (2) câu "nhiều nhất 1,5 s khi nhiễu
   có từ trước lúc tăng tốc" trong chú thích mới của `RpmV2.h` (và trong README) là khái quát từ một lưới hẹp — đo
   được 1,76 s (mục 4 A); (3) số bản lỗi cấy thử ghi trong hai README vẫn là 187 trong khi `mutate.sh` đã có 194 (tự
   mình thấy khi sửa). Ngoài ra vài con số theo lưới được nói như thể tổng quát (0,51–0,56 × → 0,50–0,58 ×; 3,7 s →
   4,2 s; 0,6 % → 0,8–2,1 %; cảnh báo 0,7–1,5 s → từ 0,47 s). Đã sửa (vòng 8, chỉ test + chú thích + README, commit
   `e8e619d` và `77fdba6`): `P07c` / `P07d` viết lại theo đúng từng lần đánh giá và đồng hồ mili giây của module, chạy cả với vòng lặp
   lệch nhịp 0,3–2,5 ms, thêm cặp kiểm ở sát ngưỡng (0,852 × và 0,848 × giới hạn); thêm hàng `P18aw`; siết `P18aq` từ
   2,5 s xuống 2,0 s; thêm 5 bản lỗi cấy thử (`L08`–`L12`: ngưỡng 86 % / 84 %, chu kỳ đánh giá 101 ms, khoảng chờ
   1,599 s, `>=` thay cho `>`) — cả 5 đều bị bắt. Một bản thứ sáu mình tự thử (`L13`: bộ đếm của quy tắc E07 nhanh
   không về 0 ở lần đánh giá không có xung tới) **lọt qua toàn bộ test**; nó chỉ có thể làm E07 đến sớm hơn, không bao
   giờ muộn hơn, và chỉ khác đi trong một chuỗi xung mà không hàng test nào có — mình ghi nó vào bảng "chấp nhận có lý
   do" của `mutate.sh` chứ không viết test ghim (tức là chữ "liên tiếp" của quy tắc E07 nhanh chưa được ghim cho
   chuỗi đó). **Vòng 8 này chỉ có mình tự kiểm, chưa có người kiểm chứng độc lập. Mình đã chạy trong clone sạch: toàn bộ `run.sh`, hai bản compile, 19 bản lỗi của `mutate.sh` quanh hai quy tắc E07, và 12 bản lỗi tự cấy thêm — 8 bị bắt, 4 lọt: 2 bản đổi ngưỡng 85 % thành 85,1 % / 84,9 % (nằm trong khe của cặp kiểm sát ngưỡng, tức ngưỡng chỉ được ghim tới ±0,2 %), 1 bản tương đương về hành vi, và 1 bản là `L13` ở trên.** Bài học lặp lại lần thứ ba: test và câu
   chữ do chính mình viết rồi tự kiểm thì không đáng tin bằng phần đã có người khác kiểm — hãy đọc các phần "chỉ có mình
   tự kiểm" với mức nghi ngờ tương ứng.

11. **Ngày 20/12, ngay trước khi merge: bộ test của chính mình hỏng sau khi tăng version.** Chạy thử trạng thái "sau khi CI
   tăng version lên 8.1" cho thấy 5 trong 118 kịch bản mô phỏng ghi cứng `VER=8.0` (ghi chú dưới bảng ở mục 1). Hồ sơ bàn
   giao của mình từ 13/12 đã ghi "test có kiểm tra giá trị này" mà mình không xử lý, và một lần tìm kiếm của mình ngày
   20/12 kết luận sai rằng test host không phụ thuộc version (tìm thiếu loại file `.inc`). Đã sửa ở `98bf85a`; chỉ có mình tự
   kiểm.

## 8. Việc tiếp theo (theo thứ tự)

1. Đọc mục 0, 3, 4, 5 của báo cáo này và trả lời các quyết định ở mục 5 — trước hết là số 1.
2. Sửa mạch RPM theo trình tự đo trước (mục 6) — ít nhất M0 và M1.
3. Nạp firmware qua USB, làm checklist chạy thử trên bàn không nhiên liệu. Ghi lại mọi dòng không khớp.
4. Chỉ khi checklist đạt: chạy có nhiên liệu, có người thứ hai giữ van tay / bình chữa cháy, so RPM với máy đo độc
   lập, và áp dụng quy tắc ở điểm 2 của mục 0: `SIG` khác `OK` hoặc có `EV:W07` — đang tăng ga thì trả ga / dừng
   ngay; đang giữ tốc độ thì không tăng ga, kéo dài quá 1–2 s thì dừng.
5. Tăng version, merge và phát hành: đã làm ngày 20/12 theo quyết định của bạn, trước các bước 2–4 (khung ở đầu báo
   cáo). Còn lại ở bước này: đặt `ADMIN_TOKEN` cho server. Các bước 1–4 giữ nguyên giá trị và phải xong trước khi chạy
   có nhiên liệu.

## 9. Tìm chi tiết ở đâu

- Mô tả PR 44: tổng quan + con số kiểm tra.
- `review-handoff/README.md`: trạng thái từng phần; `review-handoff/review2/reverify-*.md`: báo cáo kiểm chứng độc
  lập (lượt 20/12: `reverify-r6-fw-rpm.md`, `reverify-v6-lead-measure.md`, `reverify-r3-web.md`,
  `reverify-v6-text-a.md`, `reverify-v6-text-b.md`, `reverify-v7-rpm.md`); `review-handoff/review2/docs-carry-forward.md`:
  mọi giới hạn / thay đổi hành vi đã chốt (mục L, M là phần RPM; **mục N sửa lại M theo các lượt kiểm chứng 20/12**);
  `review-handoff/SPEC.md`: đặc tả và các quyết định (phụ lục A14–A26; A25 và A26 là các bản sửa của 20/12);
  `review-handoff/RESUME.md`: cách dựng lại môi trường và chạy lại bốn bộ kiểm tra;
  `review-handoff/review2/work-experiments-rpm-r6.zip`: công cụ và số liệu thô của phép đo ở mục 4 A–C (kể cả bản
  chuyển thuật toán cũ); `review-handoff/review2/work-experiments-rpm-r7.zip`: công cụ, cấu hình lưới và số liệu thô
  của các người kiểm chứng RPM ngày 20/12 (ba lượt), cùng công cụ của phép đo nhanh cho cách (c) ở quyết định số 1.
- 65 commit trên nhánh (06/12 → 20/12), 326 file thay đổi, khoảng 56.000 dòng thêm / 3.200 dòng bớt so với `main` trước khi merge (hơn một nửa số dòng thêm là hồ sơ review trong `review-handoff/`).
