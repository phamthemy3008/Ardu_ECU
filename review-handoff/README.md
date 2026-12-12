# Gói bàn giao review (review hand-off)

Thư mục này lưu kết quả vòng review cuối của nhánh `claude/focused-goldberg-me13z8` và danh sách sửa đã chốt, để
không bị mất và để có thể làm tiếp sau. Nó KHÔNG phải tài liệu vận hành ECU; trước khi merge vào `main` có thể xoá.

## Trạng thái của nhánh (tại commit `eab9704`, 12/12/2026)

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
    `orders/order-r3-fw-rpm.md` (vòng 3) - **đang làm**; sau đó lead kiểm tra, commit, rồi kiểm chứng độc lập lại.
  - Server (`71bb7e6`): kiểm chứng xong (`review2/reverify-server.md`), các mục đều đạt; sáu điểm mức thấp về câu
    chữ của prompt và về bộ kiểm tra đã được sửa ở `0776669` (`orders/order-server2-lead.md`,
    `notes/X-server2-lead.md`); phần chỉnh này chờ kiểm lại.
  - Dashboard (`8f08115`): kiểm chứng xong (`review2/reverify-web-a.md`, `reverify-web-b.md`): mọi mục của hai phiếu
    đều đạt, không có điểm mức cao hay trung bình, bộ test 899 kiểm tra / 36 kịch bản qua toàn bộ; trang thật cũng
    đã được chạy với firmware thật trong bản mô phỏng. Mười một điểm mức thấp được gom vào vòng 2
    (`orders/order-r2-web.md`, SPEC phụ lục A19) - **chưa làm**.
- Chưa làm: tài liệu (README, CHANGELOG, checklist chạy thử — danh sách phải ghi: `review2/docs-carry-forward.md`),
  lượt chạy cuối của cả bốn bộ kiểm tra, báo cáo cuối. Version chưa tăng.
- Chưa có thay đổi nào được chạy trên động cơ thật. **Chưa nên merge PR và chưa nên chạy có nhiên liệu với firmware
  của nhánh này** cho tới khi các phần kiểm chứng trên kết thúc và các điểm mở được xử lý.

## Nội dung

| Đường dẫn | Là gì |
|---|---|
| `SPEC.md` | Đặc tả sửa lỗi và hợp đồng giao thức firmware ↔ dashboard; các phụ lục A14-A19 là những quyết định mới nhất (phụ lục sau thắng phụ lục trước) |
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
| `RESUME.md`, `tools/` | **Cách làm tiếp từ một môi trường mới**: cài toolchain, dựng lại thư mục làm việc, script điều phối và theo dõi |

Ghi chú khi đọc:

- `SCR/...` trong các file là thư mục làm việc của phiên sửa (nằm ngoài repo); `SCR/fix/` tương ứng với thư mục này.
  `tools/restore_workdir.sh` dựng lại thư mục đó, kể cả `SCR/fix/review2/work/...` (từ file zip) và `SCR/toolchain/`.
- Các báo cáo đánh giá riêng cho server / CI không nằm trong thư mục này; code trên nhánh là bản tham chiếu.
- Các file viết bằng tiếng Anh vì dùng làm đầu vào cho bước sửa tiếp theo.

## Thứ tự làm tiếp (lệnh cụ thể trong `RESUME.md`)

Đã xong: các phiếu `order-fw-rpm.md`, `order-fw-egt.md`, `order-fw-main-a.md`, `order-fw-main-b.md`, `order-web-a.md`,
`order-web-b.md`, `order-server.md` và các vòng bổ sung `order-r2-fw-*.md`, `order-r3-fw-main.md`, `order-r4-lead.md`,
`order-r5-fw-main.md`, `order-server2-lead.md`.

Còn lại:

1. Module RPM vòng 3 (`orders/order-r3-fw-rpm.md`): sửa, lead kiểm tra (clone sạch, `tests/host/run.sh`, hai bản
   compile, `tests/host/rpm/mutate.sh`), commit, rồi kiểm chứng độc lập.
2. Dashboard vòng 2 (`orders/order-r2-web.md`): sửa, lead chạy lại toàn bộ bộ test dashboard trong clone sạch,
   commit, kiểm chứng phần thay đổi. Kiểm lại bản chỉnh prompt server (`0776669`).
3. Tài liệu (`review2/curated-final-docs.md`, `curated-docs.md`, `review2/docs-carry-forward.md`).
4. Chạy lại toàn bộ bốn bộ kiểm tra, viết báo cáo cuối, rồi mới xét tăng version và merge.

## Chạy bộ test dashboard

Cần Node.js và Playwright (Chromium):

    cd review-handoff/web/harness
    node run_all.js

Bộ kiểm tra server: `review-handoff/server/check.sh` (lần đầu chạy `npm ci` vào thư mục tạm; thêm `--slow` để chạy cả
phép thử time-out 45 giây).

Kịch bản `s19_flasher.js` cần file `tools/partitions/boot_app0.bin` của ESP32 Arduino core 3.3.11; nếu core không nằm ở
`~/.arduino15`, đặt biến môi trường `ECU_BOOT_APP0` trỏ tới file đó. Chạy hết khoảng 7-8 phút.
