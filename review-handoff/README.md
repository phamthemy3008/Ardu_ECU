# Gói bàn giao review (review hand-off)

Thư mục này lưu kết quả vòng review cuối của nhánh `claude/focused-goldberg-me13z8` và danh sách sửa đã chốt, để
không bị mất và để có thể làm tiếp sau. Nó KHÔNG phải tài liệu vận hành ECU; trước khi merge vào `main` có thể xoá.

## Trạng thái của nhánh (tại commit `c293472`)

- Các đợt sửa chính (firmware, dashboard, server, CI) đã nằm trong nhánh và đã qua test trên máy chủ build
  (biên dịch bằng toolchain của CI, test host, mô phỏng toàn bộ firmware, test dashboard không giao diện).
- Vòng review cuối (9 nhánh, mỗi phát hiện được kiểm chứng độc lập) đã xong. **Các bản sửa theo vòng review này
  CHƯA được thực hiện.** Ba mục mức cao còn tồn tại:
  1. Dán nhiều dòng lệnh vào serial terminal lúc máy đang chạy có thể làm vòng lặp điều khiển đứng vài giây
     (`review2/fw-boot-safety.md`, mục 1).
  2. Cảm biến RPM cho 2 xung/vòng cách nhau không đều: không có giá trị RPM và không có bảo vệ quá tốc
     (`review2/fw-rpm.md`, mục 1).
  3. Kết nối lại cổng serial từ trình duyệt có thể reset ECU qua mạch auto-reset DTR/RTS của board
     (`review2/regression.md` mục 1, `review2/web-sec.md` mục 1).
- Chưa có thay đổi nào được chạy trên động cơ thật. Version chưa tăng. Tài liệu (README, CHANGELOG, checklist chạy
  thử) chưa cập nhật theo code cuối.
- **Chưa nên merge PR và chưa nên chạy có nhiên liệu với firmware của nhánh này** cho tới khi các mục trong
  `review2/curated-final-*.md` được xử lý và kiểm chứng lại.

## Nội dung

| Đường dẫn | Là gì |
|---|---|
| `SPEC.md` | Đặc tả sửa lỗi và hợp đồng giao thức firmware ↔ dashboard; phụ lục A14 là các quyết định mới nhất |
| `review2/<nhánh>.md`, `<nhánh>.verify.md` | Báo cáo của người review và của người kiểm chứng độc lập (bằng chứng, hướng sửa) |
| `review2/curated-final-fw.md`, `-web.md`, `-server.md`, `-docs.md` | **Danh sách sửa đã chốt** cho firmware, dashboard, server, tài liệu |
| `review2/curated-mod-*.md`, `curated-docs.md` | Quyết định của các vòng review trước (RPM, EGT, tài liệu) |
| `orders/` | Phiếu việc chia theo từng phần (thứ tự làm, file được sửa, bộ test phải chạy) |
| `notes/` | Ghi chú của các đợt sửa đã làm (`F6-protocol-table.md` = bảng giao thức hiện tại) |
| `review_final_note.txt` | Các giới hạn đã biết và đã chấp nhận, câu hỏi đặt cho vòng review cuối |
| `HW_DECISIONS.md` | Các quyết định về phần cứng dùng khi sửa tài liệu |
| `web/harness/` | Bộ test dashboard: trang thật + Web Serial giả + ECU giả trong Chromium không giao diện |

Ghi chú khi đọc:

- `SCR/...` trong các file là thư mục làm việc tạm của phiên sửa; `SCR/fix/` tương ứng với thư mục này. Các đường dẫn
  `SCR/fix/review2/work/...` (thí nghiệm, bản thử) và `SCR/toolchain/...` không nằm trong repo.
- Phần đánh giá riêng cho server / CI không nằm trong thư mục này; code trên nhánh là bản tham chiếu.
- Các file viết bằng tiếng Anh vì dùng làm đầu vào cho bước sửa tiếp theo.

## Thứ tự làm tiếp (theo `orders/`)

1. `order-fw-rpm.md` và `order-fw-egt.md` (hai module, làm song song được).
2. `order-fw-main-a.md` (cổng serial không chặn vòng lặp, nút dừng, bảng E-STOP), sau đó `order-fw-main-b.md`
   (OTA / WiFi / thẻ SD).
3. `order-web-a.md` (kết nối, đường dừng, cảnh báo cho người vận hành), sau đó `order-web-b.md`.
4. Server (`review2/curated-final-server.md`) và tài liệu (`review2/curated-final-docs.md`, `curated-docs.md`).
5. Kiểm chứng lại độc lập từng mục, chạy lại toàn bộ bộ test, rồi mới xét tăng version và merge.

## Chạy bộ test dashboard

Cần Node.js và Playwright (Chromium):

    cd review-handoff/web/harness
    node run_all.js

Kịch bản `s19_flasher.js` cần file `tools/partitions/boot_app0.bin` của ESP32 Arduino core 3.3.11; nếu core không nằm ở
`~/.arduino15`, đặt biến môi trường `ECU_BOOT_APP0` trỏ tới file đó. Chạy hết khoảng 7-8 phút.
