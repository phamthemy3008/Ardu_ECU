# Làm tiếp từ một môi trường mới (resume guide)

Tài liệu này để người (hoặc phiên trợ lý) làm tiếp có thể bắt đầu chỉ từ repo, không cần gì khác. Nó được viết khi công
việc còn nằm trên nhánh `claude/focused-goldberg-me13z8`; ngày 20/12/2026 nhánh đó được merge vào `main` (PR 44) rồi
xoá theo yêu cầu của chủ repo. Ở các mục dưới, đọc "nhánh" là `main`; việc mới thì làm trên một nhánh mới rồi mở PR,
vì mọi push vào `main` đều kích hoạt tăng version, build firmware và deploy server. Trạng thái và danh sách việc còn lại: xem `README.md` cùng thư mục.

## 1. Chuẩn bị (khoảng 2 phút + thời gian chạy test)

```bash
git fetch origin claude/focused-goldberg-me13z8
git checkout claude/focused-goldberg-me13z8
W=/duong/dan/ngoai/repo/ecuwork          # thư mục làm việc, KHÔNG nằm trong repo
bash review-handoff/tools/restore_workdir.sh "$W"
```

`restore_workdir.sh` tạo lại đúng cấu trúc mà các phiếu việc (`orders/`) dùng:

| Trong thư mục làm việc | Lấy từ |
|---|---|
| `$W/fix/SPEC.md`, `fix/review2/*.md`, `fix/notes/`, `fix/orders/` | bản sao của `review-handoff/` (ký hiệu `SCR/` được đổi thành `$W/`) |
| `$W/fix/review2/work/<nhánh>/` | `review2/work-experiments*.zip` (bản thử và thí nghiệm của người review và người kiểm chứng) |
| `$W/fix/web/harness`, `$W/fix/server` | liên kết tới `review-handoff/web/harness` và `review-handoff/server` (file được git theo dõi) |
| `$W/toolchain/` | `tools/toolchain/install.sh`: arduino-cli 1.6.0 + ESP32 core 3.3.11 (đúng bản CI ghim), chỉ tải từ GitHub |
| `$W/fix/orders/args.json` | tham số khởi chạy cho từng bước, đã điền đường dẫn thật |

Yêu cầu máy: Linux x86_64, `bash`, `git`, `curl`, `tar`, `unzip`, `python3`, `g++`, Node.js 22 và Playwright (Chromium).

### Kiểm tra mốc xuất phát (đỉnh nhánh sau các commit của 20/12/2026; code tại `e8e619d`)

| Lệnh | Kết quả đúng |
|---|---|
| `bash tests/host/run.sh` | `Host tests: 3 suite(s) passed (egt rpm sim), 0 failed` (RPM: 49 PASS / 0 FAIL / 1 INFO và 105 PASS / 0 FAIL / 20 INFO; mô phỏng 118/118 ở cả hai bản build) |
| `$W/toolchain/compile.sh PROJECT_CURRENT/Firmware/ECU_ManualV1 $W/fix/build/base` | 0 cảnh báo, 1.229.200 byte (93 %) |
| như trên với thư mục build khác, thêm `--build-property 'compiler.cpp.extra_flags=-DECU_ENABLE_ARDUINO_OTA=1 "-DECU_OTA_PASSWORD="bench-pass-123""'` | bản bench có ArduinoOTA: 0 cảnh báo, 1.282.416 byte (97 %) |
| `ECU_BOOT_APP0=$W/toolchain/arduino-data/packages/esp32/hardware/esp32/3.3.11/tools/partitions/boot_app0.bin node review-handoff/web/harness/run_all.js` | `TOTAL: 1009 pass, 0 fail in 37 scenarios` (khoảng 13 phút) |
| `CHECK_WORK=$W/fix/servercheck review-handoff/server/check.sh` | với `--slow`: `RESULT: 469 passed, 0 failed` (1 mục SKIP nếu máy không có IPv6) |

Nếu một dòng không khớp thì dừng lại tìm nguyên nhân trước khi sửa bất cứ thứ gì.

## 2. Trình tự các bước

Mỗi bước là một lần chạy script điều phối với tham số lấy từ `$W/fix/orders/args.json` (khóa ở cột 2). Trước khi chạy,
điền các chỗ `FILL IN` trong trường `note` (commit ngay trước bước đó, tên file ghi chú của bước trước).

| # | Khóa trong `args.json` | Script | Được sửa | Chạy sau | Người điều phối kiểm tra xong mới commit |
|---|---|---|---|---|---|
| 1 | `X1` | `tools/wf_orders.js` | `RpmV2.h` + `tests/host/rpm`; `EgtGuard.h` + `tests/host/egt` (hai kỹ sư song song) | — | `tests/host/run.sh`; đọc `open_issues`. Chỉ commit hai module khi TOÀN BỘ `run.sh` xanh, nếu không thì để bước 2 xử lý rồi commit chung |
| 2 | `X2a` | `tools/wf_orders.js` | `ECU_ManualV1.ino`, `tests/host/sim`, `tests/host/run.sh` | 1 | `run.sh` + biên dịch (bản mặc định và bản bench) |
| 2' | `WEBa` (song song với bước 2 nếu còn hạn mức) | `tools/wf_orders.js` | `PROJECT_CURRENT/Tools/index.html`, `review-handoff/web/harness` | — | `run_all.js` của harness |
| 3 | `X2b` | `tools/wf_orders.js` | như bước 2 | 2 | như bước 2 |
| 4 | `WEBb` | `tools/wf_orders.js` | như bước 2' | 2', 3 | `run_all.js` |
| 5 | `SERVER` | `tools/wf_orders.js` | prompt trợ lý trong `server.js`, `review-handoff/server` | 3, 4 | `check.sh --slow`; `git diff` chỉ được đụng phần prompt (và route tải firmware nếu phiếu việc yêu cầu) |
| 6 | `VERIFY_FW`, `VERIFY_WEB`, `VERIFY_SERVER` | `tools/wf_orders.js` (`mode: verify`) | không sửa gì (chỉ đọc) | 1-5 | Gom `new_defects` và các mục chưa `FIXED` thành phiếu việc vòng 2, sửa, rồi kiểm chứng lại đúng các mục đó |
| 7 | `DOCS` | `tools/wf_docs.js` | các `README.md`, CHANGELOG, `PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md` | code đã chốt | xử lý `mismatches` của người kiểm tra |
| 8 | — | — | — | 7 | chạy lại toàn bộ bốn bộ kiểm tra ở mục 1, viết báo cáo cuối, cập nhật mô tả PR |

**Tình trạng (cập nhật 20/12/2026): cả 8 bước đã xong.** Bước 1-5 đã commit, kèm các vòng sửa bổ sung cho
firmware, dashboard và server (phiếu `orders/order-r2-fw-rpm.md`, `order-r2-fw-main.md`, `order-r3-fw-main.md`,
`order-r4-lead.md`, `order-r5-fw-main.md`, `order-server2-lead.md`, `order-r3-fw-rpm.md`, `order-r2-web.md`,
`order-r4-fw-rpm.md`, `order-r3-web.md`, `order-r5-fw-rpm.md`; các vòng này không có khóa trong `args.json` — tham
số khởi chạy có dạng như các khóa `X*` / `VERIFY_*`, với `stages` trỏ tới phiếu tương ứng). Bước 6: mọi phần đã
kiểm chứng, kể cả các phần trước đó chỉ có lượt kiểm tra của lead (dashboard vòng 3, các bản chỉnh prompt server,
module RPM vòng 5 và 6, các đoạn số đo trong README, công cụ đo của lead và bản chuyển thuật toán RPM cũ) - kiểm chứng
ngày 20/12 với các phiếu `orders/order-v6-*.md` và `order-r3-web.md`; các bản sửa sau đó (module RPM vòng 7 và 8, câu chữ):
vòng 7 đã kiểm chứng độc lập (`review2/reverify-v7-rpm.md`); vòng 8 và câu chữ: chỉ có lượt kiểm tra của lead. Bước 7 xong (`54583d1`). Bước 8 xong (kết quả: `README.md` cùng thư
mục). Việc còn lại là của chủ repo: checklist chạy thử trên bàn và các quyết định mở (tăng version, merge và phát hành đã làm
ngày 20/12 theo quyết định của chủ repo). Lượt kiểm chứng cuối theo phiếu `orders/order-v8-final.md` chưa chạy xong —
xem `README.md`.

Sau MỖI lần chạy script:

```bash
python3 review-handoff/tools/save_results.py "$W/fix/notes" <runId>   # kết quả có cấu trúc -> fix/notes/fix-<khóa>.result.json
bash review-handoff/tools/sync_back.sh "$W"                           # ghi chú + báo cáo mới -> review-handoff/ để commit
```

Theo dõi khi đang chạy: `review-handoff/tools/tick.sh <giờ UTC bắt đầu cửa sổ hạn mức> <runId>...` (trạng thái từng
agent, trạng thái git, mức sử dụng); `tools/agentcost.py <runId>` cho chi phí từng agent.

Số đo để lập kế hoạch (đơn vị W của `tools/usage.py`): một kỹ sư sửa firmware 6,5-11M và 45-120 phút; một kỹ sư
dashboard khoảng 7M; một người kiểm chứng 2-3M và 15-30 phút; phần điều phối khoảng 5M mỗi cửa sổ 5 giờ. Giữ mỗi cửa sổ
dưới khoảng 50M (các agent từng bị cắt ở khoảng 62M). Không khởi chạy một kỹ sư sửa file nếu phần hạn mức còn lại của
cửa sổ không đủ cho cả lượt của họ: một lượt bị cắt giữa chừng để lại file sửa dở.

## 3. Quy tắc

- **Checkpoint:** commit + push lên nhánh làm việc (đợt 06–20/12: `claude/focused-goldberg-me13z8`) từng phần ĐÃ XONG và đã kiểm tra, ngay khi
  không còn agent nào đang sửa các file đó. Không bao giờ commit file mà một agent đang sửa. `git add` theo đường dẫn
  cụ thể. Agent không được chạy lệnh git ghi (commit, push, checkout, reset, stash…).
- **Không tăng version** bằng tay trong các commit: CI tự tăng khi có push vào `main` (lần merge 20/12: 8.0 → 8.1). Bộ
  test dashboard dùng chuỗi "8.0" của ECU giả lập và server giả lập của chính nó, không đọc version thật; bộ mô phỏng của
  test host so trường `VER=` với version mà sketch định nghĩa (từ `98bf85a`; trước đó nó ghi cứng "8.0").
- **Không đẩy thẳng lên `main`**: push lên `main` kích hoạt tăng version, build firmware và deploy server. Làm trên một
  nhánh riêng và mở PR nháp; merge khi chủ repo yêu cầu (PR 44 được merge ngày 20/12 theo yêu cầu đó).
- **Repo công khai:** commit message, mô tả PR, tài liệu và comment trong code chỉ mô tả trung tính phần mềm hiện làm
  gì; không ghi tên miền, e-mail, token hay chi tiết hạ tầng; test chỉ dùng `localhost` và `https://ecu.example`;
  không gửi request tới server đang chạy thật.
- **An toàn:** một bản sửa không bao giờ được làm cho nhiên liệu hoặc đánh lửa có thể bật / giữ bật, hoặc làm chậm lệnh
  dừng; cũng không được tạo trip giả hay từ chối lệnh mà người vận hành cần. Xuất PWM cho ESC chỉ qua LEDC trực tiếp
  (`escAttach()` / `escWriteUs()`), không dùng thư viện ESP32Servo (xem `CLAUDE.md` ở gốc repo).
- **Không nới lỏng test để qua:** không bỏ, tắt hay xóa test; nếu kỳ vọng của một test phải đổi vì một quyết định đã
  chốt thì ghi rõ test nào và vì sao.
- Thứ tự ưu tiên khi các tài liệu khác nhau: quyết định trong `review2/curated-final-*.md` → phụ lục A14 của `SPEC.md`
  → hướng dẫn của người kiểm chứng → đề xuất của người review → phần còn lại của `SPEC.md`.

## 4. Khi xong

1. Bốn bộ kiểm tra ở mục 1 đều qua trên code cuối; kết quả kiểm chứng lại không còn mục `NOT_FIXED` /
   `FIX_INTRODUCED_DEFECT` nào chưa xử lý.
2. Báo cáo cuối cho chủ repo: đã sửa gì, hành vi nào thay đổi với người vận hành, các quyết định cần chủ repo chọn,
   các giới hạn còn lại, checklist chạy thử trên bàn phải làm trước khi chạy có nhiên liệu.
3. Cập nhật mô tả PR; hỏi chủ repo về merge (đợt 06–20/12: chủ repo quyết định merge và phát hành ngày 20/12). Thư mục
   `review-handoff/` có thể xoá bằng một commit riêng (nếu muốn giữ bộ test dashboard và bộ kiểm tra server thì chuyển chúng sang `tests/`).
