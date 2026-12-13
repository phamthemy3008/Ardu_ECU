# Notes server2-lead (lead) - commit 0776669

Per item, what changed (all in `AI_SYSTEM_PROMPT` unless stated; 9 text replacements, prompt 41730 -> 42660 chars):
- SV-1: stop-button paragraph: added "Ngoại lệ: nút đã ở mức LOW ngay từ lúc bật nguồn thì KHÔNG được coi là nhấn - nút
  dừng cứng không có tác dụng (không cắt, không báo) cho tới khi ECU thấy nút được nhả ra một lần. Nhấn nút dừng mà
  không có dòng "-> [BUTTON]": kiểm tra nút và dây trước khi chạy tiếp."; the sentence before it now speaks of an input
  that stays LOW "sau đó" (after a press). Firmware basis: `supBtnLow = -1` at boot (never counts until one HIGH
  sample), `initButtonState()` (`btnStable` from the pin, `btnHoldDone = true`).
- SV-2: fuel-advice rule: "khi RPM không hợp lệ hoặc chưa đáng tin (SIG khác OK, hoặc SIG=OK mà RNOISE=UNTRUSTED)".
- SV-3: START row of the stop table: "... PURGE=0, LIVE=1, ECU KHÔNG tự tắt đề: người vận hành tắt bằng nút "Tắt Đề"
  hoặc ⚡ TẮT TOÀN BỘ."; ACK line: "nút chỉ bấm được khi LIVE=0 (nhiên liệu, bugi và đề đều đã tắt; đang thổi làm mát
  thì đợi thổi xong)".
- SV-4: stop commands listed by name; E05 "... bị treo > 800 ms trong lúc nhiên liệu hoặc bugi đang bật"; OTA: "URL mặc
  định để trống: ota check / ota confirm trả EV:OTA_ERR|NO_URL (kể cả khi chưa có Wi-Fi); lần kiểm tra tự động chỉ in
  "no OTA URL set - automatic check skipped"."; tokens "HTTP_<mã> (...) hoặc HTTP_CODE (...)"; command line: "Ô này chặn
  các lệnh bật bơm / van / bugi / đề và coolstop ... Lệnh esccal start (hiệu chuẩn ESC: phát xung 2000 µs ra hai ESC,
  van đóng, chỉ khi LIVE=0) không bị chặn nhưng là thao tác bảo trì: không khuyên dùng khi chẩn đoán."
- SV-5: check.sh: after the HTTP/1.0 assertions ("no redirect", "binary content type") the same file is requested over
  HTTP/1.1: `eq "same file over HTTP/1.1 -> 200"` and `eq "HTTP/1.1: Content-Length = file size, no chunked transfer"`
  comparing "<Content-Length> [<Transfer-Encoding>]" with "<file size> []".
- SV-6: check.sh: when the first growth is >= 40000 kB, three more floods (k = 4 5 6) and the growth R3 - R2 is judged
  against the same bound.
- New / rewritten `has` assertions for every corrected statement (the prompt is compared as the JSON text of the
  system instruction, so quotation marks are written as \").

Lead check before the commit: clean clone of 1c7f753 + the two files: `node --check server.js` OK,
`review-handoff/server/check.sh --slow`: 446 passed, 0 failed (436 before). First attempt: 442 / 3 failed - my three
new assertions with quotation marks did not match the JSON-escaped text; rewritten, no other assertion touched.
NOT done by the lead: no mutation run of the new assertions; SV-5 not tried against a server that streams the file;
SV-6 second measurement not exercised (the first growth was below the bound in both runs).
