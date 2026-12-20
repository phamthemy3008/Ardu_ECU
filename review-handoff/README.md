# Gói bàn giao review (review hand-off)

Thư mục này lưu kết quả vòng review cuối của nhánh `claude/focused-goldberg-me13z8` (PR 44; merge vào `main` ngày
20/12/2026, giữ nguyên các commit; sau đó nhánh được xoá theo yêu cầu của chủ repo) và danh sách sửa đã chốt, để không bị
mất và để có thể làm tiếp sau. Nó KHÔNG phải tài liệu vận hành ECU; khi không cần nữa có thể xoá khỏi `main` bằng một
commit riêng.

## Trạng thái của nhánh (cập nhật 20/12/2026; code tại `e8e619d`)

**Cập nhật 20/12/2026 — đoạn này thắng các gạch đầu dòng phía dưới (viết ngày 13/12) ở chỗ khác nhau:**

- **Quyết định của chủ repo ngày 20/12: merge PR 44 vào `main`, phát hành, xoá các nhánh khác.** Các câu "chưa merge",
  "PR nháp", "làm tiếp trên nhánh" ở phía dưới và trong `RESUME.md` mô tả trạng thái trước quyết định đó; từ nay đọc
  "nhánh" là `main`. Mọi push vào `main` kích hoạt CI (test host → tăng version, lần này 8.0 → 8.1 → build
  `firmware.bin` → deploy server). Lượt kiểm chứng độc lập cuối (phiếu `orders/order-v8-final.md`: vòng 8 của module
  RPM và câu chữ viết lại ngày 20/12) bị dừng sau khoảng 7 phút, chưa có báo cáo và không được chạy lại — các phần đó
  chỉ có lượt kiểm tra của lead. Trước khi merge, trạng thái sau khi CI tăng version được chạy thử:
  5 kịch bản của bộ mô phỏng test host ghi cứng `VER=8.0` hỏng; sửa ở `98bf85a` (chỉ có lượt kiểm tra của lead). Kết quả các
  lượt chạy cuối và chi tiết: `review2/docs-carry-forward.md` mục N.13.
- Lượt kiểm chứng độc lập cuối — mục "Chưa làm" trong danh sách dưới — **đã chạy** ở `feb4640` (phiếu
  `orders/order-v6-rpm.md`, `order-v6-lead-measure.md`, `order-v6-text-a.md`, `order-v6-text-b.md`, và
  `order-r3-web.md` ở chế độ `verify`; báo cáo `review2/reverify-r6-fw-rpm.md`, `reverify-v6-lead-measure.md`,
  `reverify-v6-text-a.md`, `reverify-v6-text-b.md`, `reverify-r3-web.md`). Kết quả: **không có lỗi code** trong
  firmware, dashboard, server; 35 điểm sai / thiếu trong câu chữ, con số và cách trình bày dòng test (10 mức trung
  bình, 25 mức thấp) và một chỗ thiếu test của dashboard. Quyết định xử lý: `SPEC.md` phụ lục A25. Các con số đã sửa:
  `review2/docs-carry-forward.md` mục N (**mục N thắng mục M**).
- Các commit của 20/12 (không commit nào đổi hành vi của firmware, dashboard hay server):
  - `feb4640`: `tests/host/rpm/mutate.sh` bỏ một mục cũ khỏi bảng "chấp nhận" (bản đột biến đó vốn bị một test bắt).
  - `c905b9d`: module RPM vòng 7 (`orders/order-r7-fw-rpm.md`, ghi chú `notes/X-r7-fw-rpm.md`): chỉ chú thích trong
    `RpmV2.h` (header bỏ chú thích giống hệt `feb4640`) và dòng test (`policy_tests` khi đó 105 qua / 0 lỗi /
    19 dòng INFO): chú thích ghi các số đo trên lưới rộng (mục N.9), 9 hàng test mới, 7 bản lỗi cấy thử `L01`-`L07`. Đã được kiểm chứng độc lập lần hai (`review2/reverify-v7-rpm.md`): không lỗi code, 5 điểm về test và chú thích, sửa ở `e8e619d`.
  - `e8e619d` (+ README `77fdba6`): sửa theo lượt kiểm chứng thứ hai của vòng 7 (phiếu `orders/order-v7-rpm.md`, báo cáo
    `review2/reverify-v7-rpm.md`; lead tự làm, không qua kỹ sư): hai hàng ghim quy tắc E07 (`P07c`, `P07d`) viết lại
    theo đúng từng lần đánh giá của module (bộ mô phỏng có thêm một điểm quan sát sau mỗi `update()`), chạy cả với vòng
    lặp lệch nhịp, thêm cặp kiểm sát ngưỡng 85 %; hàng mới `P18aw`; `P18aq` siết còn 2,0 s trên ba lưới; 6 bản lỗi cấy
    thử mới `L08`-`L13` (tổng 200; `L13` lọt qua bộ test và được ghi là "chấp nhận" kèm lý do); chú thích `RpmV2.h` và README ghi con số theo từng lưới đo (`policy_tests`
    105 qua / 0 lỗi / 20 dòng INFO). Chi tiết: `review2/docs-carry-forward.md` mục N.12, `SPEC.md` A26.
  - `0d8420f`: bộ test dashboard thêm một kiểm tra trong kịch bản `s31` (1009 kiểm tra / 37 kịch bản).
  - `d285ce0`: bốn câu trong prompt trợ lý của server + chuỗi ghim tương ứng trong `server/check.sh`
    (469 qua / 0 lỗi với `--slow`).
  - `e57f29d`, `6a295c1`, `77fdba6`: `PROJECT_CURRENT/README.md` — đoạn `ppr 1` theo số đo đã kiểm chứng, **quy tắc vận hành mới**.
  - Báo cáo cuối `BAO_CAO_CUOI.md` (bản cập nhật 20/12), hồ sơ này, mô tả PR.
- Bốn bộ kiểm tra chạy cùng lúc trong clone sạch, hai lần: ở `feb4640` (dashboard 1008 / 0; server 467 / 0; test
  host qua, RPM 49 + 102; hai bản compile 1.229.200 / 1.282.416 byte, 0 cảnh báo; đột biến đầy đủ 187 bản = 174 bị bắt / 0 lọt / 13 chấp nhận) và ở
  `7e12dfd` (dashboard 1009 / 0; server 469 / 0; test host qua, RPM 49 + 105; hai bản compile như trên; lượt đột biến bị lead dừng giữa chừng vì file test sắp đổi). Sau `7e12dfd` chỉ còn `e8e619d` đổi file test RPM, chú thích `RpmV2.h` và README:
  bốn bộ chạy lại lần ba trong clone sạch ở `77fdba6` (dashboard 1009 / 0; server 469 / 0; test host qua, RPM 49 + 105 với 20 dòng INFO; hai bản compile không đổi kích thước; đột biến đầy đủ 200 bản = 186 bị bắt / 0 lọt / 14 chấp nhận). Log: `review2/work-experiments-rpm-r7.zip` (`final_logs/`).
- Kiểm chứng độc lập cho chính các bản sửa của 20/12: vòng 7 của module RPM đã kiểm chứng độc lập (`review2/reverify-v7-rpm.md`: 5 điểm, sửa ở `e8e619d`); còn `e8e619d` / `77fdba6`, bốn câu prompt (`d285ce0`), kiểm tra mới của dashboard (`0d8420f`), các đoạn README (`e57f29d`, `6a295c1`) và báo cáo cuối: **chỉ có lượt kiểm tra của lead**.
- **Giới hạn quan trọng nhất** (thay cho câu cuối của mục module RPM bên dưới): ở `set ppr 1`, (1) nhiễu kéo dài khi
  động cơ chưa đạt chuẩn làm E06 không có giá trị để xét (xung thừa ở 50 % số chu kỳ: không cắt trong 10 s ở mọi lần
  chạy mô phỏng); (2) sau một đợt xung đôi đã xác lập mà tín hiệu còn mất xung ngẫu nhiên, E06 trễ **nhiều giây** hoặc
  không đến; (3) động cơ đã đạt chuẩn thì bị cắt ở mọi lần chạy mô phỏng, nhưng muộn tới khoảng 1,9 s; (4) dưới nhiễu thưa kéo dài khi
  chưa đạt chuẩn, thuật toán RPM cũ cắt được trong nhiều trường hợp mà module mới không cắt. Tín hiệu sạch: E06 chậm
  nhất khoảng 45 ms. Quy tắc vận hành: `PROJECT_CURRENT/README.md`; quyết định mở: `BAO_CAO_CUOI.md` mục 5.

**Trạng thái ghi ngày 13/12/2026** (code khi đó tại `527dabb`, tài liệu tại `8489f45`):

- Các bản sửa theo vòng review cuối **đã được thực hiện** và commit theo từng phần, mỗi phần được chạy lại trong một
  bản clone sạch trước khi commit: module RPM và EGT, sketch chính (cổng serial không chặn vòng lặp, nút dừng, bảng
  E-STOP, OTA / WiFi / thẻ SD), dashboard (hai phần), prompt trợ lý của server. Ba mục mức cao của vòng review
  (dán nhiều dòng lệnh làm đứng vòng lặp; RPM 2 xung/vòng cách không đều; kết nối lại cổng serial có thể reset ECU)
  đã được xử lý trong các phần đó.
- Kiểm chứng lại độc lập (`review2/reverify-*.md`, kết quả có cấu trúc trong `notes/reverify-*.result.json`):
  - EGT, sketch chính: xong. Các điểm tìm thêm được sửa ở ba vòng bổ sung (`orders/order-r2-fw-main.md`,
    `order-r3-fw-main.md`, `order-r4-lead.md`). Phần chỉnh ở `a6bb8ea` đã kiểm chứng xong
    (`review2/reverify-r4-lead.md`): việc dừng đạt trong mọi thứ tự chạy của hai nhân đã thử; còn một điểm mức thấp
    về báo cáo (một lần bấm có thể được báo hai lần) và hai chỗ thiếu test. Vòng 5 (`orders/order-r5-fw-main.md`,
    SPEC phụ lục A18) đã xong ở `eab9704`: một dòng trong sketch - đúng phương án người kiểm chứng đã thử trước -
    và các sub-case test mới; lead đã chạy lại trong clone sạch (bộ test host, bốn bản đột biến đều bị bắt, hai
    bản compile).
  - Module RPM (`b0bfdd4`, phiếu `order-r2-fw-rpm.md`): kiểm chứng xong (`review2/reverify-r2-fw-rpm.md`) - mục chính
    mới đạt một phần và có năm điểm mới (hai điểm mức trung bình). Quyết định xử lý: `SPEC.md` phụ lục A17, phiếu
    `orders/order-r3-fw-rpm.md` (vòng 3) - **đã sửa xong ở `a2e18de`**. Lead đã chạy lại trong clone sạch: bộ test
    host (RPM 49 + 92 kiểm tra, mô phỏng 118/118 ở cả hai bản build), hai bản compile (1.228.979 / 1.282.194 byte,
    không cảnh báo), `tests/host/rpm/mutate.sh` đầy đủ (171 bản đột biến: 160 bị bắt, 11 được chấp nhận có lý do,
    0 sống sót). Năm bản đột biến lead tự viết thêm: **hai bản không bị bộ test bắt** và theo cách đọc của lead là
    không tương đương (cả hai nằm trên dòng liên quan tới bảo vệ quá tốc; chi tiết trong `notes/` của vòng kiểm chứng
    và `review2/work-experiments-rpm-r3.zip`, thư mục `lead_r3rpm/`) - cần bổ sung test ghim. Thay đổi hành vi cần
    chủ máy biết: xem `review2/docs-carry-forward.md` mục B.4 (ở `set ppr 2`, nhiễu chèn một xung mỗi chu kỳ khi máy
    chạy trên nửa giới hạn có thể gây E06). Kiểm chứng độc lập vòng 3 **đã xong**
    (`review2/reverify-r3-fw-rpm.md`): các bộ test, hai bản compile và mọi con số của vòng 3 được tái lập; còn hai
    điểm mức trung bình và ba điểm mức thấp. Quyết định xử lý: `SPEC.md` phụ lục A20, phiếu
    `orders/order-r4-fw-rpm.md` (vòng 4) - **đã sửa xong ở `85a7fe9`** (ghi chú `notes/X-r4-fw-rpm.md`): một dòng code
    (ở `set ppr 1`, cặp xung có giá trị gần gấp đôi tốc độ đang chạy không bao giờ được coi là bước tăng tốc - nhiễu
    lúc không tải không còn khóa số đọc), test ghim cho hai dòng bảo vệ quá tốc nói trên và cho các bản đột biến còn
    sống sót, bốn giới hạn được chấp nhận ở `set ppr 2` ghi trong chú thích đầu file và trong
    `review2/docs-carry-forward.md` mục J, K. Lead đã chạy lại trong clone sạch: bộ test host (RPM 49 + 100 kiểm tra,
    mô phỏng 118/118 ở cả hai bản build), hai bản compile (1.229.200 / 1.282.416 byte, không cảnh báo), mười bản đột
    biến lead tự viết (chín bị bắt, một tương đương; hai bản từng lọt ở vòng 3 nay bị bắt). Kết quả của kỹ sư với
    `mutate.sh` đầy đủ: 187 bản, 173 bị bắt, 14 được chấp nhận có lý do, 0 sống sót (lead chạy lại trong clone sạch:
    cùng kết quả). Kiểm chứng độc lập phần thay đổi của vòng 4 **đã xong** (`review2/reverify-r4-fw-rpm.md`): ở
    `set ppr 2` kết quả giống hệt bản trước (40.000 lần chạy so sánh); ở `set ppr 1` (60.000 lần) không mất lần E06
    thật nào, E06 giả và E07 giả đều giảm, nhưng quy tắc mới có cái giá đo được (E06 đến trễ hơn trong một số
    trường hợp nhiều lỗi cùng lúc) và còn ba điểm mức thấp. Quyết định: `SPEC.md` phụ lục A22 (giữ quy tắc, ghi cái
    giá vào tài liệu) và phiếu `orders/order-r5-fw-rpm.md` (vòng 5) - **đã xong ở `bcb1068`** (ghi chú
    `notes/X-r5-fw-rpm.md`): chỉ thêm test và chú thích - header bỏ chú thích giống hệt `85a7fe9`, hai bản compile
    giữ nguyên kích thước; test ghim mới bắt bản đột biến từng được chấp nhận với lý do sai; các dòng INFO ghi giới
    hạn ở `set ppr 1` (số đo trên cả bản header trước và bản hiện tại: `SPEC.md` phụ lục A23,
    `review2/docs-carry-forward.md` mục L). Lead đã chạy lại trong clone sạch: bộ test host (RPM 49 + 101 kiểm tra,
    mô phỏng 118/118 ở cả hai bản build), hai bản compile, mười hai bản đột biến lead tự viết (mười một bị bắt, một
    tương đương). `mutate.sh` đầy đủ tại code cuối: đang chạy khi ghi dòng này (bản đột biến nói trên đã ra khỏi danh
    sách chấp nhận; trong lượt chạy riêng của kỹ sư cho nhóm liên quan: 17 bản, 15 bị bắt, 2 được chấp nhận). Vòng 5
    không có lượt kiểm chứng độc lập riêng. `mutate.sh` đầy đủ sau đó đã chạy xong: 187 = 174 bị bắt / 0 lọt / 13
    chấp nhận. **Giới hạn quan trọng nhất còn lại** (quyết định của chủ máy; phụ lục A24 sửa lại phụ lục A23, số đo ở
    `review2/docs-carry-forward.md` mục M): ở `set ppr 1`, (1) nhiễu KÉO DÀI trong lúc tăng tốc (một xung thừa ở pha
    ngẫu nhiên trong khoảng 30 % số chu kỳ trở lên) khi động cơ chưa đạt chuẩn làm E06 không có giá trị để xét -
    không có gì tự cắt nhiên liệu, chỉ còn `EV:W07`; (2) sau một đợt xung đôi đã xác lập mà tín hiệu lại mất ngẫu
    nhiên từ khoảng 20 % số xung, E06 có thể đến trễ nhiều giây hoặc không đến (xem đoạn cập nhật 20/12 ở trên). Chỉ
    mất xung thì trễ nhiều nhất khoảng 0,2 s tới mức mất 30 % (0,7 s ở 40 %); tín hiệu sạch: chậm nhất khoảng 45 ms. Quy tắc vận hành đã ghi trong
    `PROJECT_CURRENT/README.md`.
  - Server (`71bb7e6`): kiểm chứng xong (`review2/reverify-server.md`), các mục đều đạt; sáu điểm mức thấp về câu
    chữ của prompt và về bộ kiểm tra đã được sửa ở `0776669` (`orders/order-server2-lead.md`,
    `notes/X-server2-lead.md`); phần chỉnh này đã được kiểm lại (`review2/reverify-server2-lead.md`): 6/6 mục đạt,
    bộ kiểm tra 446 qua / 0 lỗi; năm điểm mức thấp mới (câu chữ của prompt chưa theo kịp module RPM vòng 3 và
    dashboard vòng 2; một phép kiểm bộ nhớ trong `check.sh` vẫn qua khi server thử nghiệm đã chết) - lead đã sửa trực
    tiếp ở `9764ee5` (`notes/X-server3-lead.md`): bộ kiểm tra 461 qua / 0 lỗi. Phần chỉnh này chưa có kiểm chứng độc
    lập riêng; bước kiểm tra tài liệu đã đọc lại prompt so với code và báo một câu chưa đúng (cách mô tả tín hiệu
    RPM mập mờ) - lead sửa ở `918bbd8` (`notes/X-server4-lead.md`; thêm một câu về giới hạn ở `set ppr 1`, chú thích
    trung tính): bộ kiểm tra 463 qua / 0 lỗi. Lần chỉnh này cũng chỉ có kiểm tra của lead.
  - Dashboard (`8f08115`): kiểm chứng xong (`review2/reverify-web-a.md`, `reverify-web-b.md`): mọi mục của hai phiếu
    đều đạt, không có điểm mức cao hay trung bình, bộ test 899 kiểm tra / 36 kịch bản qua toàn bộ; trang thật cũng
    đã được chạy với firmware thật trong bản mô phỏng. Mười một điểm mức thấp được gom vào vòng 2
    (`orders/order-r2-web.md`, SPEC phụ lục A19) - **đã sửa xong ở `d44718f`** (11/11 mục; ghi chú
    `notes/X-r2-web.md`); lead đã chạy lại toàn bộ bộ test dashboard trong clone sạch: 985 kiểm tra / 37 kịch bản
    qua toàn bộ. Kiểm chứng độc lập phần thay đổi **đã xong** (`review2/reverify-r2-web.md`): 10/11 mục đạt; một mục
    gây lỗi mới mức thấp ở phần che mật khẩu Wi-Fi trên console và còn thiếu một số test ghim - sửa trong vòng 3
    (`orders/order-r3-web.md`, SPEC phụ lục A21) - **đã sửa xong ở `cc260c8`** (5/5 mục; ghi chú
    `notes/X-r3-web.md`). Lead đã chạy lại trong clone sạch: 1008 kiểm tra / 37 kịch bản qua toàn bộ, bốn bản đột
    biến lead tự viết đều bị bắt, `mask_fuzz.js` (so phần che mật khẩu với cách firmware tách lệnh `set wifi`)
    không tìm thấy khác biệt. Vòng 3 không có lượt kiểm chứng độc lập riêng (thay đổi nhỏ, 26 dòng của trang).
- Tài liệu: **xong** (`54583d1`, `1ef4325`, `cb51cf5`): README, CHANGELOG, checklist chạy thử trên bàn, README của
  test. Một người viết, một người khác soát từng câu so với code (`notes/D2.md`, `review2/docs-check.md`: 28 chỗ
  sửa trong tài liệu; các điểm lệch nhỏ phía code còn để nguyên: `review2/docs-carry-forward.md` mục L.3). Hai đoạn
  số đo về `set ppr 1` trong README do lead thêm sau bước soát.
- Lượt chạy đầy đủ gần nhất của bốn bộ kiểm tra (clone sạch của `1ef4325`): dashboard 1008 kiểm tra / 37 kịch bản qua
  toàn bộ; server 463 qua / 0 lỗi (1 mục bỏ qua vì máy thử không có IPv6); `tests/host/run.sh` qua toàn bộ (EGT 30
  test; RPM 49 + 101 kiểm tra; mô phỏng 118/118 ở cả hai bản build); hai bản compile 1.229.200 / 1.282.416 byte,
  không cảnh báo; `tests/host/rpm/mutate.sh` đầy đủ: 187 đột biến, 174 bị bắt, 0 lọt, 13 chấp nhận có lý do.
  Log: `review2/work-experiments-rpm-r5.zip` (`lead_final/`) và `review2/work-experiments-rpm-r6.zip` (`final_logs/`).
- **Các commit sau lượt chạy đó** (không chạy lại cả bốn bộ; từng phần được kiểm riêng):
  - `e16f957` prompt trợ lý của server (câu về độ trễ E06 sau đợt xung đôi, ý nghĩa của `NOISY`, `EV:W07`): bộ kiểm
    tra server 467 qua / 0 lỗi. Chỉ có kiểm tra của lead.
  - `527dabb` module RPM vòng 6 (`orders/order-r6-fw-rpm.md`, ghi chú `notes/X-r6-fw-rpm.md`, SPEC phụ lục A24): chỉ
    chú thích trong `RpmV2.h` (header bỏ chú thích giống hệt `bcb1068`) và bốn dòng test mới P18al..P18ao;
    `policy_tests` 102 qua / 0 lỗi / 13 dòng INFO; lượt đột biến chọn lọc 59 bản: 46 bị bắt, 0 lọt, 13 chấp nhận.
    Lead kiểm trong clone sạch: `tests/host/run.sh` qua toàn bộ, hai bản compile giữ nguyên kích thước, không cảnh
    báo. Chưa có kiểm chứng độc lập.
  - `8489f45` README: đoạn `ppr 1` viết lại theo số đo (trạng thái sau đợt xung đôi đã xác lập; **nhiễu kéo dài khi
    động cơ chưa đạt chuẩn làm E06 không có giá trị để xét**), ghi chú `NOISY`, giới hạn nút dừng. Chỉ lead kiểm.
- Kiểm chứng độc lập thay đổi nút dừng `eab9704`: **đạt** (`review2/reverify-r5-fw-main.md`); một điểm mức thấp có từ
  trước (một lần nhấn có thể được báo hai lần khi tiếp điểm rung lúc nhả) được ghi thành giới hạn, không sửa code.
- **Chưa làm tính tới 13/12 — đã làm ngày 20/12 (xem đoạn cập nhật ở trên):** lượt kiểm chứng độc lập cuối cho vòng 6, cho công cụ
  đo của lead (`estn.cpp`), cho bản chuyển thuật toán RPM cũ (`estold.cpp`) và bảng so sánh cũ / mới, và cho câu chữ
  README / prompt / báo cáo cuối. Hai phiếu đã soạn sẵn, chạy được ngay bằng chế độ `verify` của `tools/wf_orders.js`:
  `orders/order-v6-measure.md` (key `r6-fw-rpm`) và `orders/order-v6-text.md` (key `v6-text`, bản đồ nguồn
  `notes/X-v6-text.md`). Tóm tắt số đo và quyết định: `review2/docs-carry-forward.md` mục M.
- Báo cáo cuối cho chủ repo: `BAO_CAO_CUOI.md` trong thư mục này (bản 13/12 viết khi nhánh ở `7a54a8e`; **cập nhật
  20/12** sau các lượt kiểm chứng độc lập, code khi đó ở `e8e619d`). Version do CI tăng khi merge (8.0 → 8.1).
- Chưa có thay đổi nào được chạy trên ECU thật hay động cơ thật. **PR đã được merge ngày 20/12 theo quyết định của chủ repo, trước khi
  checklist được làm; chưa nên chạy có nhiên liệu với firmware này** cho tới khi làm xong checklist chạy thử trên bàn
  (`PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md`) và chủ repo trả lời các quyết định mở
  (`BAO_CAO_CUOI.md` mục 5; bản ghi tiếng Anh: `review2/docs-carry-forward.md` mục M.8 và N.7; quyết định số 1: cách
  xử lý việc E06 không cắt được khi tín hiệu RPM nhiễu kéo dài lúc động cơ chưa đạt chuẩn).

## Nội dung

| Đường dẫn | Là gì |
|---|---|
| `SPEC.md` | Đặc tả sửa lỗi và hợp đồng giao thức firmware ↔ dashboard; các phụ lục A14-A26 là những quyết định mới nhất (phụ lục sau thắng phụ lục trước) |
| `review2/<nhánh>.md`, `<nhánh>.verify.md` | Báo cáo của người review và của người kiểm chứng độc lập (bằng chứng, hướng sửa) |
| `review2/curated-final-fw.md`, `-web.md`, `-server.md`, `-docs.md` | **Danh sách sửa đã chốt** cho firmware, dashboard, server, tài liệu |
| `review2/curated-mod-*.md`, `curated-docs.md` | Quyết định của các vòng review trước (RPM, EGT, tài liệu) |
| `orders/` | Phiếu việc chia theo từng phần (thứ tự làm, file được sửa, bộ test phải chạy) |
| `notes/` | Ghi chú của các đợt sửa đã làm (`F6-protocol-table.md` = bảng giao thức hiện tại) |
| `review_final_note.txt` | Các giới hạn đã biết và đã chấp nhận, câu hỏi đặt cho vòng review cuối |
| `HW_DECISIONS.md` | Các quyết định về phần cứng dùng khi sửa tài liệu |
| `web/harness/` | Bộ test dashboard: trang thật + Web Serial giả + ECU giả trong Chromium không giao diện |
| `server/` | Bộ kiểm tra server chạy trên localhost (`check.sh`, dịch vụ AI được thay bằng bản giả) |
| `review2/work-experiments.zip` | Bản thử và thí nghiệm của người review mà các phiếu việc dùng lại (484 file) |
| `review2/work-experiments-web-r1.zip` | Thí nghiệm của hai lượt kiểm chứng dashboard mà phiếu vòng 2 dùng lại |
| `review2/work-experiments-r4.zip` | Thí nghiệm của lượt kiểm chứng sketch tại `a6bb8ea` mà phiếu vòng 5 dùng lại (12 file) |
| `review2/work-experiments-rpm-r2.zip` | Thí nghiệm của lượt kiểm chứng module RPM tại `b0bfdd4` mà phiếu vòng 3 dùng lại (53 file; các biến thể header lưu dạng diff) |
| `review2/work-experiments-rpm-r3.zip`, `-rpm-r3-verify.zip` | Thí nghiệm của kỹ sư, của lead và của lượt kiểm chứng module RPM tại `a2e18de` mà phiếu vòng 4 dùng lại |
| `review2/work-experiments-rpm-r4.zip` | Thí nghiệm của kỹ sư vòng 4 của module RPM (các biến thể header lưu dạng diff so với `85a7fe9`) và file kiểm tra của lead (`lead_r4rpm/`) |
| `review2/work-experiments-rpm-r4-verify.zip`, `-rpm-r5.zip` | Thí nghiệm của lượt kiểm chứng module RPM tại `85a7fe9`; của kỹ sư và của lead ở vòng 5 (`work-r5-rpm/`, `lead_r5rpm/` - có phép đo tách "mất xung" khỏi "xung đôi rồi mất xung"), file kiểm tra của lead cho bản chỉnh prompt server `918bbd8` và cho tài liệu (`lead_server4/`, `lead_docs/`), log của lượt chạy cuối (`lead_final/`) |
| `review2/work-experiments-web-r2.zip`, `-web-r2-verify.zip`, `-web-r3.zip` | Thí nghiệm của dashboard vòng 2, của lượt kiểm chứng vòng 2 và của vòng 3; file kiểm tra của lead cho dashboard vòng 3 và cho bản chỉnh prompt server (`lead_r3web/`, `lead_server3/`) |
| `review2/work-experiments-server2-verify.zip` | Thí nghiệm của lượt kiểm chứng bản chỉnh prompt server tại `0776669` |
| `review2/work-experiments-rpm-r6.zip`, `-rpm-r7.zip` | Công cụ đo và số liệu thô của lead cho các giới hạn ở `set ppr 1` và bản chuyển thuật toán RPM cũ (`lead_noise/`), log của lượt chạy cuối ngày 13/12; của ba lượt kiểm chứng RPM và các lượt kiểm chứng khác ngày 20/12, của kỹ sư vòng 7, công cụ của lead cho vòng 8 và cho phép đo nhanh của quyết định số 1 (c), script sửa tài liệu của lead và log của các lượt chạy bộ kiểm tra ngày 20/12 (`final_logs/`) |
| `RESUME.md`, `tools/` | **Cách làm tiếp từ một môi trường mới**: cài toolchain, dựng lại thư mục làm việc, script điều phối và theo dõi |

Ghi chú khi đọc:

- `SCR/...` trong các file là thư mục làm việc của phiên sửa (nằm ngoài repo); `SCR/fix/` tương ứng với thư mục này.
  `tools/restore_workdir.sh` dựng lại thư mục đó, kể cả `SCR/fix/review2/work/...` (từ file zip) và `SCR/toolchain/`.
- Các báo cáo đánh giá riêng cho server / CI không nằm trong thư mục này; code trên nhánh là bản tham chiếu.
- Các file viết bằng tiếng Anh vì dùng làm đầu vào cho bước sửa tiếp theo.

## Thứ tự làm tiếp (lệnh cụ thể trong `RESUME.md`)

Đã xong: các phiếu `order-fw-rpm.md`, `order-fw-egt.md`, `order-fw-main-a.md`, `order-fw-main-b.md`, `order-web-a.md`,
`order-web-b.md`, `order-server.md` và các vòng bổ sung `order-r2-fw-*.md`, `order-r3-fw-main.md`, `order-r4-lead.md`,
`order-r5-fw-main.md`, `order-server2-lead.md`, `order-r3-fw-rpm.md`, `order-r2-web.md`, `order-r4-fw-rpm.md`,
`order-r3-web.md`, `order-r5-fw-rpm.md`, `order-r6-fw-rpm.md`, `order-r7-fw-rpm.md`, các bản chỉnh prompt server của lead,
tài liệu (`tools/wf_docs.js`), các lượt kiểm chứng cuối (`order-v6-*.md`, `order-v7-*.md`), lượt chạy cuối của bốn bộ kiểm
tra và báo cáo cuối.

Còn lại (việc của chủ repo):

1. Sửa mạch RPM theo trình tự đo trước (`PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md`), rồi làm checklist chạy thử
   trên bàn không nhiên liệu (`PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md`) - chưa ai làm thử checklist này
   trên bo thật.
2. Trả lời các quyết định mở (`BAO_CAO_CUOI.md` mục 5).
3. Tăng version, merge và phát hành: đã làm ngày 20/12 theo quyết định của chủ repo, trước các bước 1–2. Còn lại: đặt
   `ADMIN_TOKEN` cho server (secret của repo hoặc `.env`) nếu chưa có.

## Chạy bộ test dashboard

Cần Node.js và Playwright (Chromium):

    cd review-handoff/web/harness
    node run_all.js

Bộ kiểm tra server: `review-handoff/server/check.sh` (lần đầu chạy `npm ci` vào thư mục tạm; thêm `--slow` để chạy cả
phép thử time-out 45 giây).

Kịch bản `s19_flasher.js` cần file `tools/partitions/boot_app0.bin` của ESP32 Arduino core 3.3.11; nếu core không nằm ở
`~/.arduino15`, đặt biến môi trường `ECU_BOOT_APP0` trỏ tới file đó. Chạy hết khoảng 13 phút.
